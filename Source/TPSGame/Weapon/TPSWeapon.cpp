// Fill out your copyright notice in the Description page of Project Settings.


#include "Weapon/TPSWeapon.h"
#include "Inventory/TPSInventoryComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Weapon/TPSWeaponBallisticsSubsystem.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "Camera/CameraComponent.h"
#include "Character/TPSPlayerCharacter.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"

ATPSWeapon::ATPSWeapon()
{
	// 발사 요청을 애니메이션이 끝난 뒤 처리 (같은 프레임의 최종 총신 자세로 사격 방향 측정)
	//	- 'TG_PostUpdateWork'	: 캐릭터 메시 애니메이션과 손에 붙은 무기 위치 갱신이 모두 끝난 뒤
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup	  = TG_PostUpdateWork;
	bReplicates					  = true;

	// 무기의 위치/이동은 따로 복제하지 않음
	// 캐릭터의 손에 붙어 있으므로, 'Attachment' 복제로 충분함
	SetReplicatingMovement(false);

	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));

	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	RootComponent = Mesh;
}

void ATPSWeapon::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(ATPSWeapon, CurrentAmmo, COND_OwnerOnly);	// 탄창 수는 본인에게만 보냄
	DOREPLIFETIME(ATPSWeapon, bReloading);								// 재장전 중은 모두에게 보냄
	DOREPLIFETIME_CONDITION(ATPSWeapon, ShotSeed, COND_InitialOnly);	// 사격 시드는 처음 한 번만
}

void ATPSWeapon::BeginPlay()
{
	Super::BeginPlay();

	// 발사 간격
	//	- 'FMath::Max(..., 1.f)'	: 실수로 0을 넣었을 때 0으로 나누는 오류 방지
	TimeBetweenShots = 60.f / FMath::Max(RoundPerMinute, 1.f);

	// 손잡이 -> 총구 거리 (메시 안의 고정 거리라 자세와 무관)
	BarrelLength = static_cast<float>(FVector::Dist(GetMuzzleLocation(), GetActorLocation()));

	// 서버에서만: 탄창을 가득 채우고 사격 시드를 정함 (복제로 모든 화면에 같은 값)
	if (HasAuthority())
	{
		CurrentAmmo			 = MagazineSize;
		ShotSeed			 = FMath::Rand();
		ServerFireBudget	 = ServerFireBurstShots;
		ServerFireBudgetTime = static_cast<float>(GetWorld()->GetTimeSeconds());
	}
}

// 주인 변경 (서버): 새 주인의 발 번호는 0부터 시작하므로 서버 기록도 처음으로
void ATPSWeapon::SetOwner(AActor* NewOwner)
{
	Super::SetOwner(NewOwner);

	LastServerShotIndex = -1;
	ServerFireBudget	= ServerFireBurstShots;

	ServerShotQueue.Reset();
	GetWorldTimerManager().ClearTimer(ServerShotQueueTimer);
}

void ATPSWeapon::SetCurrentAmmo(int32 NewAmmo)
{
	if (HasAuthority()) CurrentAmmo = FMath::Clamp(NewAmmo, 0, MagazineSize);
}

/**
 * 로컬 클라이언트 (쏘는 쪽)
 */
void ATPSWeapon::StartFire()
{
	// 연타로 연사 속도를 넘지 못하도록 마지막 발사 시각 기준으로 첫 발 지연 계산
	//	- 'static_cast'	: C++에서 "의도적으로 타입을 바꾼다"고 명시하는 방법
	const float Now		   = static_cast<float>(GetWorld()->GetTimeSeconds());
	const float FirstDelay = FMath::Max(LastLocalFireTime + TimeBetweenShots - Now, 0.f);

	// 연사 타이머를 예약
	//	- 'FireTimerHandle'					: 나중에 취소할 수 있게 핸들에 저장
	//	- 'this, &ATPSWeapon::LocalFire'	: 이 무기의 'LocalFire' 함수를 실행
	//	- 'TimeBetweenShots'				: 0.1 초마다
	//	- 'true'							: 반복 실행
	//	- 'FirstDelay'						: 첫 실행의 대기 시간
	GetWorldTimerManager().SetTimer(FireTimerHandle, this, &ATPSWeapon::LocalFire, TimeBetweenShots, true, FirstDelay);
}

void ATPSWeapon::StopFire()
{
	// 마우스를 떼면 연사 타이머를 취소
	GetWorldTimerManager().ClearTimer(FireTimerHandle);
}

void ATPSWeapon::Reload()
{
	StopFire();
	ServerReload();		// 서버에서 호출하면 바로 실행됨
}

void ATPSWeapon::LocalFire()
{
	if (bReloading) return;

	if (CurrentAmmo <= 0)
	{
		StopFire();
		Reload();		// 탄창이 비면 자동 재장전

		return;
	}

	if (!GetOwnerController()) return;

	// 무기 준비 전(사격 불가 -> 가능 직후, 총이 올라오는 중)이면 이번 발은 건너뜀 (연사 타이머는 유지 -> 준비되면 다음 타이밍에 발사)
	const ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(GetOwner());

	if (OwnerCharacter && !OwnerCharacter->IsWeaponReady()) return;

	// 실제 발사는 이번 프레임 애니메이션이 끝난 뒤 (Tick, 꺼져 있으면 켬)
	bLocalShotPending = true;

	SetActorTickEnabled(true);
}

void ATPSWeapon::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 반동 (총구 튐은 모든 화면, 조준 이동은 이 컴퓨터가 조종하는 플레이어만)
	APlayerController* PC			   = GetLocalPlayerController();
	const FRotator	   ControlRotation = PC ? PC->GetControlRotation() : FRotator::ZeroRotator;
	const FRotator	   CameraDelta	   = Recoil.Update(RecoilSettings, DeltaSeconds, PC ? &ControlRotation : nullptr);

	if (PC && !CameraDelta.IsNearlyZero()) PC->SetControlRotation(ControlRotation + CameraDelta);

	if (bLocalShotPending)
	{
		bLocalShotPending = false;

		PerformLocalFire();
	}

	// 할 일이 없으면 Tick을 끔 (발사 요청(LocalFire)·다른 화면의 총구 튐(MulticastFireEffects)이 오면 다시 켬)
	if (!bLocalShotPending && Recoil.IsAtRest()) SetActorTickEnabled(false);
}

/**
 * 사격 방향 측정과 전송 (애니메이션이 끝난 뒤)
 *	- 사격 제한: 총구가 장애물에 너무 가까우면 발사 금지 (탄약을 쓰지 않고, 연사 타이머는 유지 -> 벗어나면 바로 다시 발사)
 *	- 판정은 서버의 총알이 맡고, 내 화면에는 서버 응답을 기다리지 않고 화면용 총알을 바로 발사
 *	  (서버(리슨 서버 호스트, AI)는 판정용 총알이 화면에도 보이므로 생략)
 *	- 서버에는 흩뜨리기 전 총신 방향을 보내고(검증용), 화면용 총알은 서버와 같은 발 번호로 흩뜨림
 *	- 반동: 플레이어는 총구 튐 + 조준 이동, AI는 총구 튐만 (다른 화면은 MulticastFireEffects)
 *	- 사격 애니메이션도 내 화면에서 바로
 */
void ATPSWeapon::PerformLocalFire()
{
	FVector BlockPoint;

	if (GetMuzzleBlockState(BlockPoint) == ETPSMuzzleBlockState::TooClose) return;

	FVector ShotOrigin;
	FVector ShotDirection;

	GetShotOriginAndDirection(ShotOrigin, ShotDirection);

	// 쏜 시각을 기록 (연타로 연사 속도를 넘지 않게, StartFire가 사용)
	LastLocalFireTime = static_cast<float>(GetWorld()->GetTimeSeconds());

	const int32 ShotIndex = LocalShotIndex++;

	ServerFire(ShotOrigin, ShotDirection, ShotIndex);

	if (!HasAuthority()) SpawnBullet(ShotOrigin, ApplyDispersion(ShotDirection, ShotIndex), false);

	if (GetLocalPlayerController())
	{
		Recoil.AddShooterShot(RecoilSettings, IsOwnerADS(), GetRecoilScale(), ShotSeed, ShotIndex);
	}
	else
	{
		Recoil.AddBarrelKick(RecoilSettings, IsOwnerADS(), GetRecoilScale(), ShotSeed, ShotIndex);
	}

	if (ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(GetOwner())) OwnerCharacter->PlayFireAnimation();
}

/**
 * 사격 판정 (서버)
 *	- 클라이언트의 요청을 받은 서버가 실행하는 함수, 실제 처리는 'HandleShot'에 맏김
 */
void ATPSWeapon::ServerFire_Implementation(FVector_NetQuantize ShotOrigin, FVector_NetQuantizeNormal ShotDirection, int32 ShotIndex)
{
	HandleShot(ShotOrigin, ShotDirection, ShotIndex);
}

/**
 * 요청 검증과 판정용 총알 발사 (서버)
 *	- 모든 발사: 발사 번호(이전보다 커야 함), 연사 속도(발사 예산, 모자라면 대기열에 넣어 연사 간격대로 발사), 출발점이 캐릭터 근처인지
 *	- 호스트·AI (서버가 직접 조종): 조준 방향과 크게 다르지 않은지만 (쏘는 쪽에서 같은 검사를 이미 함)
 *	- 원격 플레이어: 사격 가능 상태·준비 시간 (유예 포함), 몸 -> 손 -> 총구 경로 (벽 너머 사격),
 *	  조준 기록(최근 조준선 + 지금) 중 받은 방향과 가장 잘 맞는 조준선 기준으로 큰 각도·기대 방향 오차 (늦게·몰려 도착해도 쏜 순간의 조준과 비교)
 *	- 통과하면 정밀도만큼 흩뜨린 방향으로 판정용 총알 발사, 다른 화면에도 같은 방향 전달
 *	- 명중·데미지는 총알이 날아가면서 UTPSWeaponBallisticsSubsystem이 처리
 */
void ATPSWeapon::HandleShot(const FVector& ShotOrigin, const FVector& ShotDirection, int32 ShotIndex)
{
	if (bReloading || CurrentAmmo <= 0) return;

	// 무기를 든 캐릭터를 가져옴
	APawn* OwnerPawn = GetOwnerPawn();

	if (!OwnerPawn) return;

	// 거부 기록 (원인을 Output Log에, 측정·디버깅용)
	auto Reject = [this, ShotIndex](const TCHAR* Reason)
		{
			if (bLogShotValidation) UE_LOG(LogTemp, Warning, TEXT("[TPSShot] #%d rejected: %s"), ShotIndex, Reason);
		};

	// 발 번호 검증 (Reliable이라 정상이면 순서대로 하나씩 도착)
	if (ShotIndex <= LastServerShotIndex)
	{
		Reject(TEXT("ShotIndex"));

		return;
	}

	// 연사 속도 검증 (발사 예산: 지난 계산 이후 시간 / 발사 간격만큼 채워지고 최대 ServerFireBurstShots, 한 발에 1 소모)
	//	- 예산이 있고 대기열이 비어 있으면 바로 발사, 예산이 모자라면 대기열에 넣어 연사 간격대로 발사 (패킷 손실로 몰려 온 발도 사라지지 않음)
	//	- 대기열이 ServerFireQueueTime 분량만큼 차 있으면 거부 (연사 속도를 넘겨 쏠 수 없음)
	RefillServerFireBudget();

	const bool	bFireNow	   = ServerShotQueue.IsEmpty() && ServerFireBudget >= 0.99f;
	const int32 MaxQueuedShots = FMath::Max(FMath::CeilToInt(ServerFireQueueTime / TimeBetweenShots), 1);

	if (!bFireNow && ServerShotQueue.Num() >= MaxQueuedShots)
	{
		Reject(TEXT("FireRate"));

		return;
	}

	// 출발점 검증
	const float OriginDistance = static_cast<float>(FVector::Dist(ShotOrigin, OwnerPawn->GetActorLocation()));

	if (OriginDistance > MaxShotOriginDistance)
	{
		Reject(TEXT("OriginDistance"));

		return;
	}

	const FVector BulletDirection = ShotDirection.GetSafeNormal();

	if (BulletDirection.IsNearlyZero())
	{
		Reject(TEXT("Direction"));

		return;
	}

	// 큰 각도의 cos (두 방향의 내적 = cos(사이 각), 이보다 작으면 너무 다름)
	const float MinCapDot = FMath::Cos(FMath::DegreesToRadians(MaxShotAngleError));

	if (OwnerPawn->IsLocallyControlled())
	{
		// 호스트·AI: 큰 각도만 ('GetBaseAimRotation': 플레이어 = 컨트롤러 회전, AI = 포커스 방향)
		if (FVector::DotProduct(BulletDirection, OwnerPawn->GetBaseAimRotation().Vector()) < MinCapDot)
		{
			Reject(TEXT("AngleCap"));

			return;
		}
	}
	else
	{
		const ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(OwnerPawn);

		// 사격 가능 상태·준비 시간 (달리기·공중·재장전 중, 총이 올라오기 전 발사)
		if (OwnerCharacter && !OwnerCharacter->WasWeaponReadyRecently(ServerFireGraceTime))
		{
			Reject(TEXT("NotReady"));

			return;
		}

		// 사격 경로 (총구를 벽 너머로 내민 사격)
		if (IsShotPathBlocked(OwnerPawn, ShotOrigin, BulletDirection))
		{
			Reject(TEXT("PathBlocked"));

			return;
		}

		// 쏜 순간의 조준선 찾기: 지금 조준 + 최근 조준 기록 중 받은 방향과 가장 잘 맞는 조준선
		//	- BestCapDot	: 조준 방향과 받은 방향이 가장 가까운 cos (큰 각도 검사)
		//	- AngleError	: 기대 방향과의 가장 작은 오차 (방향 검사)
		float BestCapDot = -1.f;
		float AngleError = 180.f;

		auto EvaluateView = [&](const FVector& ViewLocation, const FVector& ViewDirection)
			{
				const FVector Expected = GetExpectedShotDirection(ShotOrigin, BulletDirection, ViewLocation, ViewDirection);

				BestCapDot = FMath::Max(BestCapDot, static_cast<float>(FVector::DotProduct(BulletDirection, ViewDirection)));
				AngleError = FMath::Min(AngleError, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(BulletDirection, Expected)), -1.f, 1.f))));
			};

		FVector CurrentViewLocation;
		FVector CurrentViewDirection;

		GetAimView(CurrentViewLocation, CurrentViewDirection);
		EvaluateView(CurrentViewLocation, CurrentViewDirection);

		const int32 SampleCount = OwnerCharacter ? OwnerCharacter->GetServerAimHistory().Num() : 0;

		if (OwnerCharacter)
		{
			for (const FTPSServerAimSample& Sample : OwnerCharacter->GetServerAimHistory()) EvaluateView(Sample.ViewLocation, Sample.ViewDirection);
		}

		// 큰 각도 (최후 안전장치)
		if (BestCapDot < MinCapDot)
		{
			Reject(TEXT("AngleCap"));

			return;
		}

		// 기대 방향과의 오차 (크로스헤어가 아닌 곳을 겨눈 사격)
		//	- 받은 방향 바로 앞이 장애물이면 거부하지 않음 (벽에 붙어 쏘면 상체 보정이 줄어 총신이 크게 벗어나지만, 탄은 바로 앞 장애물에 맞으므로 이득이 없음)
		const float Tolerance	  = GetShotAngleTolerance();
		const bool	bNearObstacle = IsShotNearObstacle(ShotOrigin, BulletDirection);

		if (bLogShotValidation)
		{
			UE_LOG(LogTemp, Log, TEXT("[TPSShot] #%d %s error=%.2f tol=%.2f (recoil=%.2f turn=%.0f ready=%.2f near=%d hist=%d) origin=%.0fcm"),
				ShotIndex,
				IsOwnerADS() ? TEXT("ADS") : TEXT("Hip"),
				AngleError,
				Tolerance,
				GetRecoilDeviation(),
				OwnerCharacter ? OwnerCharacter->GetServerAimTurnSpeed() : 0.f,
				OwnerCharacter ? OwnerCharacter->GetServerFireReadyElapsed() : 0.f,
				bNearObstacle ? 1 : 0,
				SampleCount,
				OriginDistance);
		}

		if (bEnforceShotDirection && !bNearObstacle && AngleError > Tolerance)
		{
			Reject(TEXT("Direction"));

			return;
		}
	}

	// 통과: 발 번호·탄약은 지금 반영 (대기 중인 발도 탄약을 미리 차지해 탄창보다 많이 쏠 수 없음)
	LastServerShotIndex = ShotIndex;
	--CurrentAmmo;

	if (bFireNow)
	{
		ExecuteServerShot(ShotOrigin, BulletDirection, ShotIndex);

		return;
	}

	// 예산이 모자라면 대기열에 넣고, 예산이 1 찰 시각에 처리 예약
	FTPSQueuedShot& Queued = ServerShotQueue.AddDefaulted_GetRef();

	Queued.Origin	 = ShotOrigin;
	Queued.Direction = BulletDirection;
	Queued.ShotIndex = ShotIndex;

	if (bLogShotValidation) UE_LOG(LogTemp, Log, TEXT("[TPSShot] #%d queued (%d)"), ShotIndex, ServerShotQueue.Num());

	if (!GetWorldTimerManager().IsTimerActive(ServerShotQueueTimer))
	{
		GetWorldTimerManager().SetTimer(ServerShotQueueTimer, this, &ATPSWeapon::ProcessServerShotQueue, FMath::Max((1.f - ServerFireBudget) * TimeBetweenShots, 0.001f), false);
	}
}

/**
 * 발사 예산 채우기 (서버)
 *	- 지난 계산 이후 지난 시간 / 발사 간격만큼 채움, 최대 ServerFireBurstShots (오래 쉬어도 그 이상 몰아 쏠 수 없음)
 */
void ATPSWeapon::RefillServerFireBudget()
{
	const float Now = static_cast<float>(GetWorld()->GetTimeSeconds());

	ServerFireBudget	 = FMath::Min(ServerFireBudget + (Now - ServerFireBudgetTime) / TimeBetweenShots, ServerFireBurstShots);
	ServerFireBudgetTime = Now;
}

/**
 * 검증을 통과한 발의 실제 발사 (서버, 바로 쏘는 발과 대기열의 발 공통)
 *	- 예산 1 소모, 정밀도만큼 흩뜨린 방향으로 판정용 총알 발사, 다른 화면에 화면용 총알·소리 요청 (같은 방향)
 */
void ATPSWeapon::ExecuteServerShot(const FVector& ShotOrigin, const FVector& ShotDirection, int32 ShotIndex)
{
	ServerFireBudget -= 1.f;

	const FVector FinalDirection = ApplyDispersion(ShotDirection, ShotIndex);

	SpawnBullet(ShotOrigin, FinalDirection, true);
	MulticastFireEffects(ShotOrigin, FinalDirection, ShotIndex);
}

/**
 * 발사 대기열 처리 (서버, 타이머)
 *	- 예산을 채우고, 예산이 1 이상인 동안 오래된 발부터 발사
 *	- 남은 발이 있으면 다음 예산이 1 찰 시각에 다시 예약
 *	- 무기를 든 캐릭터가 없으면 (죽음·버림) 대기열을 버림
 */
void ATPSWeapon::ProcessServerShotQueue()
{
	if (!GetOwnerPawn())
	{
		ServerShotQueue.Reset();

		return;
	}

	RefillServerFireBudget();

	int32 FiredCount = 0;

	while (FiredCount < ServerShotQueue.Num() && ServerFireBudget >= 0.99f)
	{
		const FTPSQueuedShot& Shot = ServerShotQueue[FiredCount];

		ExecuteServerShot(Shot.Origin, Shot.Direction, Shot.ShotIndex);

		++FiredCount;
	}

	if (FiredCount > 0) ServerShotQueue.RemoveAt(0, FiredCount, EAllowShrinking::No);

	if (ServerShotQueue.Num() > 0)
	{
		GetWorldTimerManager().SetTimer(ServerShotQueueTimer, this, &ATPSWeapon::ProcessServerShotQueue, FMath::Max((1.f - ServerFireBudget) * TimeBetweenShots, 0.001f), false);
	}
}

/**
 * 재장전 (서버 전용)
 */
void ATPSWeapon::ServerReload_Implementation()
{
	StartReloadOnServer();
}

void ATPSWeapon::StartReloadOnServer()
{
	// 'HasReserveAmmo()'	: 가방에 예비 탄약 검색
	if (bReloading || CurrentAmmo >= MagazineSize || !HasReserveAmmo()) return;

	// 소유 캐릭터가 지금 동작을 시작할 수 없으면 무시 (클라이언트와 공중 판정이 어긋나는 경우 대비)
	const ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(GetOwner());

	if (OwnerCharacter && !OwnerCharacter->CanStartActionNow()) return;

	bReloading = true;

	// 재장전 시간 뒤에 한 번 'FinishReload'를 실행하도록 예약
	//	- 'false'	: 반복하지 않음
	GetWorldTimerManager().SetTimer(ReloadTimerHandle, this, &ATPSWeapon::FinishReload, ReloadTime, false);
}

void ATPSWeapon::FinishReload()
{
	const int32				Needed    = MagazineSize - CurrentAmmo;
	UTPSInventoryComponent* Inventory = GetOwnerInventory();

	// 인벤토리가 없는 적(AI)는 예비 탄약 무한
	const int32 Taken = Inventory ? Inventory->ConsumeAmmo(AmmoType, Needed) : Needed;

	CurrentAmmo += Taken;
	bReloading  =  false;
}

/**
 * 재장전 취소 (서버 전용)
 *	- 완료 예약을 지우고 재장전 상태만 해제 (탄약 변화 없음)
 */
void ATPSWeapon::CancelReload()
{
	if (!HasAuthority() || !bReloading) return;

	GetWorldTimerManager().ClearTimer(ReloadTimerHandle);

	bReloading = false;
}

/**
 * 사격 연출 (서버 + 모든 클라이언트)
 *	- 쏜 사람의 화면(IsLocallyControlled)은 쏠 때 이미 처리했으므로 제외
 *	- 화면용 총알: 서버는 판정용 총알이 이미 있으므로 서버도 제외 (방향은 서버가 정밀도까지 적용한 값)
 *	- 총구 튐·사격 애니메이션: 쏜 사람 화면 외 모두 (리슨 서버 호스트 화면 포함, 발 번호로 같은 튐, 꺼져 있던 Tick을 켬)
 *	- 사격음: 모든 화면
 */
void ATPSWeapon::MulticastFireEffects_Implementation(FVector_NetQuantize ShotOrigin, FVector_NetQuantizeNormal ShotDirection, int32 ShotIndex)
{
	const APawn* OwnerPawn		= GetOwnerPawn();
	const bool	 bShooterScreen = OwnerPawn && OwnerPawn->IsLocallyControlled();

	if (!HasAuthority() && !bShooterScreen) SpawnBullet(ShotOrigin, ShotDirection, false);

	if (!bShooterScreen)
	{
		Recoil.AddBarrelKick(RecoilSettings, IsOwnerADS(), GetRecoilScale(), ShotSeed, ShotIndex);

		SetActorTickEnabled(true);

		if (ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(GetOwner())) OwnerCharacter->PlayFireAnimation();
	}

	if (FireSound) UGameplayStatics::PlaySoundAtLocation(this, FireSound, ShotOrigin);
}

bool ATPSWeapon::HasReserveAmmo() const
{
	const UTPSInventoryComponent* Inventory = GetOwnerInventory();

	return !Inventory || Inventory->GetAmmo(AmmoType) > 0;		// 가방이 없는 경우: 적 AI -> 무한 탄약
}

UTPSInventoryComponent* ATPSWeapon::GetOwnerInventory() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UTPSInventoryComponent>() : nullptr;
}

AController* ATPSWeapon::GetOwnerController() const
{
	const APawn* OwnerPawn = GetOwnerPawn();

	return OwnerPawn ? OwnerPawn->GetController() : nullptr;
}

FVector ATPSWeapon::GetMuzzleLocation() const
{
	// 메시에 'Muzzle' 소켓이 있으면 그 위치를, 없으면 무기 액터의 위치(손 위치)를 반환
	return Mesh->DoesSocketExist(MuzzleSocketName) ? Mesh->GetSocketLocation(MuzzleSocketName) : GetActorLocation();
}

FVector ATPSWeapon::GetMuzzleDirection() const
{
	// 무기 규칙: 모든 총을 총구 +Y, 위 +Z로 통일해서 내보냄
	return Mesh->GetRightVector();
}

FTransform ATPSWeapon::GetLeftHandGripTransform() const
{
	return Mesh->DoesSocketExist(LeftHandSocketName) ? Mesh->GetSocketTransform(LeftHandSocketName) : GetActorTransform();
}

/**
 * 사격 출발점과 방향
 *	- 출발점: 총구, 방향: 총신 (사격 애니메이션·총구 튐이 그대로 탄도에 반영)
 *	- 총신이 조준점을 향하는 것은 리타겟 ABP 상체 보정이 맡음
 */
void ATPSWeapon::GetShotOriginAndDirection(FVector& OutOrigin, FVector& OutDirection) const
{
	OutOrigin	 = GetMuzzleLocation();
	OutDirection = GetMuzzleDirection();
}

/**
 * 영점 적용 조준점
 *	- 영점 거리까지 비행 시간: 공기저항으로 속도가 거리에 따라 v0 x e^(-kx)로 줄어듦 -> t = (e^(kD) - 1) / (k x v0)
 *	- 영점 거리에서의 낙차 = 1/2 x 중력 x t^2 -> 들어 올릴 각도의 tan = 낙차 / 영점 거리
 *	- 출발점 -> 조준점 선에 수직인 위쪽 방향으로 "조준점 거리 x tan"만큼 올림 -> 총신이 그 각도만큼 위를 향함
 */
FVector ATPSWeapon::GetZeroedAimPoint(const FVector& Origin, const FVector& AimPoint) const
{
	const FVector ToAim	   = AimPoint - Origin;
	const float	  Distance = ToAim.Size();

	if (Distance <= KINDA_SMALL_NUMBER || MuzzleVelocity <= 0.f || ZeroDistance <= 0.f) return AimPoint;

	const float FlightTime = DragCoefficient > 0.f
		? (FMath::Exp(DragCoefficient * ZeroDistance) - 1.f) / (DragCoefficient * MuzzleVelocity)
		: ZeroDistance / MuzzleVelocity;

	const float Gravity = FMath::Abs(GetWorld()->GetGravityZ());
	const float TanZero = 0.5f * Gravity * FlightTime * FlightTime / ZeroDistance;

	const FVector Direction = ToAim / Distance;
	const FVector Up		= (FVector::UpVector - Direction * FVector::DotProduct(FVector::UpVector, Direction)).GetSafeNormal();

	return AimPoint + Up * (Distance * TanZero);
}

/**
 * 총신이 겨눌 점 (상체 보정의 목표)
 *	- 출발점 = 지금 총구 (GetBarrelAimPointFrom)
 */
FVector ATPSWeapon::GetBarrelAimPoint(const FVector& AimPoint) const
{
	return GetBarrelAimPointFrom(GetMuzzleLocation(), AimPoint);
}

/**
 * 출발점에서 총신이 겨눌 점 (상체 보정, 서버의 기대 방향 공용)
 *	- 조준점에 영점을 적용한 뒤, 출발점 -> 그 점 방향을 총구 튐 각도만큼 돌림 (좌우 = 월드 위 축, 위아래 = 그 방향의 옆 축, + 위 / + 오른쪽)
 *	- 총구가 실제로 이 점을 향하고 탄도 총신 방향이므로, 총구 튐이 화면과 탄착에 똑같이 나타남
 */
FVector ATPSWeapon::GetBarrelAimPointFrom(const FVector& Origin, const FVector& AimPoint) const
{
	const FVector	 ToTarget   = GetZeroedAimPoint(Origin, AimPoint) - Origin;
	const FVector2D& BarrelKick = Recoil.GetBarrelKick();

	if (BarrelKick.IsNearlyZero()) return Origin + ToTarget;

	FVector Rotated = ToTarget.RotateAngleAxis(BarrelKick.Y, FVector::UpVector);

	const FVector PitchAxis = FVector::CrossProduct(Rotated, FVector::UpVector).GetSafeNormal();

	if (!PitchAxis.IsNearlyZero()) Rotated = Rotated.RotateAngleAxis(BarrelKick.X, PitchAxis);

	return Origin + Rotated;
}

/**
 * 기대 사격 방향 (서버 검증, 주어진 조준선 기준)
 *	- 클라이언트의 총신은 "조준선(카메라 -> 크로스헤어) 위의 어떤 점"을 겨눔, 그 깊이는 서버가 정확히 알 수 없음
 *	  (움직이는 다른 캐릭터의 위치가 화면마다 조금 다르고, 깊이 전환을 부드럽게 함)
 *	- 후보 1: 조준선 위에서 받은 사격선과 가장 가까운 점 (총구보다 50cm 앞 ~ 사거리로 제한)
 *	  두 직선 V + s·D(조준선), O + t·R(사격선)이 가장 가까운 s = (b·e - d) / (1 - b^2), b = D·R, d = D·(V - O), e = R·(V - O)
 *	- 후보 2: 사거리 끝 (사격선이 조준선과 앞에서 만나지 않고 벌어지면 가장 가까운 점이 계산상 뒤쪽이 됨 -> 이때는 먼 쪽이 가장 가까운 방향)
 *	- 두 후보를 겨눈 총신 방향(영점·총구 튐 포함) 중 받은 방향에 더 가까운 쪽 = 기대 방향
 *	- 조준선은 HandleShot이 지금 조준과 서버 조준 기록에서 하나씩 넘김
 */
FVector ATPSWeapon::GetExpectedShotDirection(const FVector& ShotOrigin, const FVector& ShotDirection, const FVector& ViewLocation, const FVector& ViewDirection) const
{
	const FVector W		= ViewLocation - ShotOrigin;
	const double  B		= FVector::DotProduct(ViewDirection, ShotDirection);
	const double  D		= FVector::DotProduct(ViewDirection, W);
	const double  E		= FVector::DotProduct(ShotDirection, W);
	const double  Denom = 1.0 - B * B;

	// 깊이 범위: 총구보다 50cm 앞 ~ 사거리
	const double MinDepth = FMath::Max((ShotOrigin - ViewLocation) | ViewDirection, 0.0) + 50.0;
	const double MaxDepth = FMath::Max(static_cast<double>(Range), MinDepth);
	const double Closest  = Denom > KINDA_SMALL_NUMBER ? (B * E - D) / Denom : MaxDepth;

	const FVector NearPoint = ViewLocation + ViewDirection * FMath::Clamp(Closest, MinDepth, MaxDepth);
	const FVector FarPoint	= ViewLocation + ViewDirection * MaxDepth;
	const FVector NearDir	= (GetBarrelAimPointFrom(ShotOrigin, NearPoint) - ShotOrigin).GetSafeNormal();
	const FVector FarDir	= (GetBarrelAimPointFrom(ShotOrigin, FarPoint) - ShotOrigin).GetSafeNormal();

	return FVector::DotProduct(NearDir, ShotDirection) >= FVector::DotProduct(FarDir, ShotDirection) ? NearDir : FarDir;
}

/**
 * 기대 방향과의 허용 각도 (서버 검증)
 *	- 기본: 조준 ShotAngleToleranceADS / 비조준 ShotAngleToleranceHip
 *	- + 반동 어긋남 (서버도 발 번호로 같은 총구 튐을 재현)
 *	- + 조준 회전 속도 x TurnLagTime
 *	  조준	 : 네트워크 도착 시간 차이 (서버가 아는 조준 회전과 발사 요청이 다른 시점에 도착)
 *	  비조준 : 그 차이 + 상체가 카메라를 늦게 따라오는 시간 (빠르게 돌면 총신이 뒤처짐)
 */
float ATPSWeapon::GetShotAngleTolerance() const
{
	const bool bADS		 = IsOwnerADS();
	float	   Tolerance = (bADS ? ShotAngleToleranceADS : ShotAngleToleranceHip) + GetRecoilDeviation();

	if (const ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(GetOwner()))
	{
		Tolerance += OwnerCharacter->GetServerAimTurnSpeed() * (bADS ? ShotAngleTurnLagTimeADS : ShotAngleTurnLagTimeHip);
	}

	return Tolerance;
}

/**
 * 사격 경로가 막혔는지 (서버 검증, 총구를 벽 너머로 내민 사격)
 *	- 손 위치 = 출발점(총구)에서 사격 방향 반대로 손잡이 -> 총구 거리만큼 (서버 캐릭터 자세와 무관한 추정)
 *	- 1. 몸 중심(손 높이) -> 손, 2. 손 -> 총구 중 하나라도 막히면 막힘
 *	- 다른 캐릭터는 장애물로 보지 않음 (쏘는 쪽 총구 가림 검사와 같음)
 */
bool ATPSWeapon::IsShotPathBlocked(const APawn* OwnerPawn, const FVector& ShotOrigin, const FVector& ShotDirection) const
{
	UWorld* World = GetWorld();

	if (!World || !OwnerPawn) return false;

	const FCollisionQueryParams Params = MakeTraceParams(TEXT("TPSServerShotPathTrace"));

	const FVector Hand	   = ShotOrigin - ShotDirection * BarrelLength;
	const FVector PawnBase = OwnerPawn->GetActorLocation();
	const FVector Body(PawnBase.X, PawnBase.Y, Hand.Z);

	auto IsBlocked = [World, &Params](const FVector& Start, const FVector& End)
		{
			FHitResult Hit;

			return World->LineTraceSingleByChannel(Hit, Start, End, TPS_TRACE_WEAPON, Params) && !IsValid(Cast<APawn>(Hit.GetActor()));
		};

	return IsBlocked(Body, Hand) || IsBlocked(Hand, ShotOrigin);
}

/**
 * 받은 사격 방향 바로 앞이 장애물인지 (서버 검증)
 *	- 총구에서 사격 방향으로 ShotNearObstacleDistance까지 검사, 캐릭터가 아닌 것에 맞으면 장애물
 *	- 벽을 보면서 옆으로 쏘는 조작은 사격 방향 앞이 비어 있으므로 해당 없음 -> 방향 검사를 그대로 받음
 */
bool ATPSWeapon::IsShotNearObstacle(const FVector& ShotOrigin, const FVector& ShotDirection) const
{
	UWorld* World = GetWorld();

	if (!World) return false;

	FHitResult Hit;

	return World->LineTraceSingleByChannel(Hit, ShotOrigin, ShotOrigin + ShotDirection * ShotNearObstacleDistance, TPS_TRACE_WEAPON, MakeTraceParams(TEXT("TPSServerShotNearTrace")))
		&& !IsValid(Cast<APawn>(Hit.GetActor()));
}

// 최종 정밀도 (MOA), 추후 탄약 등급·부착물(총열 등) 배율을 여기서 곱함
float ATPSWeapon::GetAccuracyMOA() const
{
	return AccuracyMOA;
}

/**
 * 정밀도만큼 흩뜨림
 *	- 원뿔 반각 = 탄착군 지름 각도의 절반 (MOA / 60 / 2 도)
 *	- 난수 = (시드, 발 번호)에 반동과 구분되는 값을 섞음 -> 서버·쏜 사람 화면이 같은 방향
 *	- 'VRandCone': 원뿔 안에서 고르게 고른 방향
 */
FVector ATPSWeapon::ApplyDispersion(const FVector& Direction, int32 ShotIndex) const
{
	const float HalfAngle = FMath::DegreesToRadians(GetAccuracyMOA() / 120.f);

	if (HalfAngle <= 0.f) return Direction;

	const uint32		Hash = HashCombine(GetTypeHash(ShotSeed), GetTypeHash(ShotIndex)) ^ 0x4D4F41u;	// 'MOA'
	const FRandomStream Stream(static_cast<int32>(Hash));

	return Stream.VRandCone(Direction, HalfAngle);
}

// 반동으로 총구가 크로스헤어에서 벗어난 정도 (도)
float ATPSWeapon::GetRecoilDeviation() const
{
	return Recoil.GetBarrelKick().Size() + Recoil.GetUnfollowedAimKick();
}

// 조준 중인지 (조준 단계는 다른 플레이어에게도 복제됨, AI는 비조준으로 봄)
bool ATPSWeapon::IsOwnerADS() const
{
	const ATPSPlayerCharacter* Player = Cast<ATPSPlayerCharacter>(GetOwner());

	return Player && Player->GetAimStage() != ETPSAimStage::Hipfire;
}

/**
 * 반동 배율 (X = 수직, Y = 수평)
 *	- 이동 중: 수평 속도 / MovingFullSpeed (0 ~ 1)만큼 1 -> MovingMultiplier로 (몸이 고정되지 않아 반동이 커짐)
 *	- 부착물: 추후 손잡이 등의 수직·수평 배율을 여기서 곱함
 *	- 다른 화면은 복제된 속도를 쓰므로 아주 조금 다를 수 있음 (화면용 총구 튐만, 판정 영향 없음)
 */
FVector2D ATPSWeapon::GetRecoilScale() const
{
	FVector2D Scale = FVector2D::UnitVector;

	if (const APawn* OwnerPawn = GetOwnerPawn())
	{
		const float Speed	  = static_cast<float>(OwnerPawn->GetVelocity().Size2D());
		const float MoveAlpha = RecoilSettings.MovingFullSpeed > 0.f ? FMath::Clamp(Speed / RecoilSettings.MovingFullSpeed, 0.f, 1.f) : 0.f;

		Scale *= FMath::Lerp(1.f, RecoilSettings.MovingMultiplier, MoveAlpha);
	}

	return Scale;
}

// 이 컴퓨터가 조종하는 플레이어의 컨트롤러 (AI·다른 사람이 든 무기면 nullptr)
APlayerController* ATPSWeapon::GetLocalPlayerController() const
{
	const APawn* OwnerPawn = GetOwnerPawn();

	return (OwnerPawn && OwnerPawn->IsLocallyControlled()) ? Cast<APlayerController>(OwnerPawn->GetController()) : nullptr;
}

/**
 * 총알 발사 (탄도 서브시스템에 넘김)
 *	- 초기 속도 = 방향 x 총구 속도
 *	- bAuthoritative: 서버 판정용(데미지) / 화면용(데미지 없음)
 */
void ATPSWeapon::SpawnBullet(const FVector& Origin, const FVector& Direction, bool bAuthoritative)
{
	UTPSWeaponBallisticsSubsystem* Ballistics = GetWorld()->GetSubsystem<UTPSWeaponBallisticsSubsystem>();

	if (!Ballistics) return;

	APawn* OwnerPawn = GetOwnerPawn();
	FTPSWeaponBulletParams Params;

	Params.Shooter				= OwnerPawn;
	Params.Weapon				= this;
	Params.InstigatorController = OwnerPawn ? OwnerPawn->GetController() : nullptr;
	Params.bShooterIsPlayer		= OwnerPawn && OwnerPawn->IsPlayerControlled();
	Params.Damage				= Damage;
	Params.DragCoefficient		= DragCoefficient;
	Params.MaxLifetime			= BulletLifetime;
	Params.bDealDamage			= bAuthoritative;
	Params.bDrawDebug			= bDrawDebugTrace;

	Ballistics->FireBullet(Origin, Direction * MuzzleVelocity, Params);
}

/**
 * 공용 도우미
 */
APawn* ATPSWeapon::GetOwnerPawn() const
{
	return Cast<APawn>(GetOwner());
}

/**
 * 트레이스 설정
 *	- false				: 단순한 충돌 모양으로 검사
 *	- AddIgnoredActor	: 무기 자신과 발사한 사람은 검사에서 제외
 */
FCollisionQueryParams ATPSWeapon::MakeTraceParams(FName TraceTag) const
{
	FCollisionQueryParams Params(TraceTag, false);

	Params.AddIgnoredActor(this);

	if (const APawn* OwnerPawn = GetOwnerPawn()) Params.AddIgnoredActor(OwnerPawn);

	return Params;
}

// 조준점 계산 (블루프린트용)
FVector ATPSWeapon::GetAimPoint() const
{
	FVector UnusedNormal;

	return GetAimPointAndNormal(UnusedNormal);
}

// 조준점 + 맞은 면의 법선
FVector ATPSWeapon::GetAimPointAndNormal(FVector& OutNormal) const
{
	OutNormal = FVector::ZeroVector;

	// 들고 있는 캐릭터가 없으면 총구 방향(+Y)으로 사거리만큼 앞
	if (!GetOwnerPawn()) return GetMuzzleLocation() + GetActorRightVector() * Range;

	FVector ViewLocation;
	FVector ViewDirection;

	GetAimView(ViewLocation, ViewDirection);

	return TraceAimPoint(ViewLocation, ViewDirection, &OutNormal);
}

/**
 * 조준 시점 (GetAimPoint, 캐릭터 AO, 서버 검증 공용)
 *	- 'Controller'			: 내 캐릭터, 서버의 AI, 서버가 보는 원격 플레이어 (서버는 모든 캐릭터의 컨트롤러를 가짐 -> 서버 검증도 클라이언트와 같은 기준)
 *	- 플레이어 위치			: 카메라 컴포넌트 위치 (이번 프레임 값, 'GetPlayerViewPoint'는 카메라 매니저가 모든 Tick 뒤에 갱신해서 이 시점에는 한 프레임 전 값)
 *	- 'GetPlayerViewPoint'	: 카메라 컴포넌트가 없는 경우(AI 등) 위치, AI는 눈 위치
 *	- 'GetControlRotation'	: 이번 프레임 입력이 반영된 조준 회전 (카메라가 이 회전을 따르므로 방향은 이것을 사용, AI는 포커스 방향)
 *	- 'GetPawnViewLocation'	: 캐릭터 눈 높이 위치 (클라이언트 화면의 다른 플레이어)
 *	- 'GetBaseAimRotation'	: 조준 각도, 다른 플레이어도 위아래 각도가 자동으로 복제됨
 */
void ATPSWeapon::GetAimView(FVector& OutLocation, FVector& OutDirection) const
{
	const APawn* OwnerPawn = GetOwnerPawn();

	// 들고 있는 캐릭터가 없으면 총구 기준
	if (!OwnerPawn)
	{
		OutLocation  = GetMuzzleLocation();
		OutDirection = GetActorRightVector();

		return;
	}

	AController* Controller = OwnerPawn->GetController();
	FRotator	 ViewRotation;

	if (Controller)
	{
		if (const UCameraComponent* Camera = OwnerPawn->FindComponentByClass<UCameraComponent>())
		{
			OutLocation = Camera->GetComponentLocation();
		}
		else
		{
			FRotator UnusedRotation;

			Controller->GetPlayerViewPoint(OutLocation, UnusedRotation);
		}

		ViewRotation = Controller->GetControlRotation();
	}
	else
	{
		OutLocation  = OwnerPawn->GetPawnViewLocation();
		ViewRotation = OwnerPawn->GetBaseAimRotation();
	}

	OutDirection = ViewRotation.Vector();
}

/**
 * 조준점 트레이스 (GetAimPoint가 사용)
 *	- 시작점을 캐릭터와 나란한 깊이까지 앞으로 옮겨, 카메라와 캐릭터 사이 물체가 조준점으로 잡히지 않게 함
 *	- 아무것도 맞지 않으면 사거리 끝 지점을 조준점으로 사용 (법선 = 0)
 */
FVector ATPSWeapon::TraceAimPoint(const FVector& ViewLocation, const FVector& ViewDirection, FVector* OutNormal) const
{
	FVector AimPoint = ViewLocation + ViewDirection * Range;

	if (OutNormal) *OutNormal = FVector::ZeroVector;

	const APawn* OwnerPawn = GetOwnerPawn();
	UWorld*		 World	   = GetWorld();

	if (!OwnerPawn || !World) return AimPoint;

	const FCollisionQueryParams Params = MakeTraceParams(TEXT("TPSAimTrace"));

	// '|'				: 내적 (시점에서 조준 방향으로 몇 cm 가면 캐릭터와 나란해지는지)
	//	'FMath::Max'	: 캐릭터가 카메라 뒤에 있는 특이한 경우에도 카메라보다 뒤에서 시작하지 않게 함
	const float   DistToPawn = FMath::Max((OwnerPawn->GetActorLocation() - ViewLocation) | ViewDirection, 0.f);
	const FVector TraceStart = ViewLocation + ViewDirection * DistToPawn;
	FHitResult	  ViewHit;

	if (World->LineTraceSingleByChannel(ViewHit, TraceStart, AimPoint, TPS_TRACE_WEAPON, Params))
	{
		AimPoint = ViewHit.ImpactPoint;

		if (OutNormal) *OutNormal = ViewHit.ImpactNormal;
	}

	return AimPoint;
}

/**
 * 총구 가림 상태
 *	- 1. 손(무기 위치) -> 총구	: 맞으면 총신이 장애물을 뚫은 것 -> TooClose
 *	- 2. 총구 -> 총신 방향으로 MaxDistance까지 : 탄이 실제로 맞힐 곳 (조준점 앞이든 너머든)
 *	     조준점보다 앞에서 막혔고 TooCloseDist 이하 -> TooClose, 카메라에서 볼 때 조준점과 AngleTolerance보다 벌어지면 -> Blocked
 *	- 다른 캐릭터(Pawn)는 장애물로 보지 않음
 */
ETPSMuzzleBlockState ATPSWeapon::GetMuzzleBlockState(FVector& OutBlockPoint) const
{
	const APawn* OwnerPawn = GetOwnerPawn();
	UWorld*		 World	   = GetWorld();

	if (!OwnerPawn || !World) return ETPSMuzzleBlockState::Clear;

	const FCollisionQueryParams Params = MakeTraceParams(TEXT("TPSMuzzleBlockTrace"));

	const FVector MuzzleLocation = GetMuzzleLocation();
	FHitResult	  Hit;

	// 1. 총신 검사
	if (World->LineTraceSingleByChannel(Hit, GetActorLocation(), MuzzleLocation, TPS_TRACE_WEAPON, Params)
		&& !IsValid(Cast<APawn>(Hit.GetActor())))
	{
		OutBlockPoint = Hit.ImpactPoint;

		return ETPSMuzzleBlockState::TooClose;
	}

	// 2. 탄이 실제로 맞힐 곳 (총구에서 총신 방향으로 MaxDistance까지)
	FVector ShotOrigin;
	FVector ShotDirection;

	GetShotOriginAndDirection(ShotOrigin, ShotDirection);

	FVector ViewLocation;
	FVector ViewDirection;

	GetAimView(ViewLocation, ViewDirection);

	const FVector AimPoint	  = TraceAimPoint(ViewLocation, ViewDirection);
	const float	  AimDistance = FVector::Dist(ShotOrigin, AimPoint);

	if (AimDistance <= MuzzleBlockTolerance) return ETPSMuzzleBlockState::Clear;

	const FVector TraceEnd = ShotOrigin + ShotDirection * MuzzleBlockMaxDistance;

	// 검사 거리 안에 아무것도 없거나 다른 캐릭터면 표시 안 함
	if (!World->LineTraceSingleByChannel(Hit, ShotOrigin, TraceEnd, TPS_TRACE_WEAPON, Params) || IsValid(Cast<APawn>(Hit.GetActor())))
	{
		return ETPSMuzzleBlockState::Clear;
	}

	OutBlockPoint = Hit.ImpactPoint;

	// 사격 불가: 조준점보다 앞의 장애물이 총구에 너무 가까움 (조준점 자체를 가까이서 겨누는 것은 해당 없음, 총구가 이미 벽 안이면 1번 검사가 잡음)
	const bool bInFrontOfAim = Hit.Distance < AimDistance - MuzzleBlockTolerance;

	if (bInFrontOfAim && Hit.Distance <= MuzzleTooCloseDistance) return ETPSMuzzleBlockState::TooClose;

	// 카메라에서 볼 때 맞힐 곳과 조준점이 벌어진 각도
	//	- 허용치 = 기본 + 반동 어긋남(지금 총구 튐 + 비조준에서 상체가 못 따라온 조준 이동) (의도한 반동으로 생긴 어긋남은 표시하지 않음, 가라앉으면 기본으로)
	const FVector ToImpact		 = (Hit.ImpactPoint - ViewLocation).GetSafeNormal();
	const FVector ToAim			 = (AimPoint - ViewLocation).GetSafeNormal();
	const float	  ImpactAngle	 = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ToImpact, ToAim), -1.f, 1.f)));
	const float	  AngleTolerance = MuzzleBlockAngleTolerance + GetRecoilDeviation();

	return ImpactAngle > AngleTolerance ? ETPSMuzzleBlockState::Blocked : ETPSMuzzleBlockState::Clear;
}

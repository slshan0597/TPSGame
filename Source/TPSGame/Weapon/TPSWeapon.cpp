// Fill out your copyright notice in the Description page of Project Settings.


#include "Weapon/TPSWeapon.h"
#include "Inventory/TPSInventoryComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "DrawDebugHelpers.h"
#include "TimerManager.h"
#include "Engine/World.h"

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
}

void ATPSWeapon::BeginPlay()
{
	Super::BeginPlay();

	// 발사 간격
	//	- 'FMath::Max(..., 1.f)'	: 실수로 0을 넣었을 때 0으로 나누는 오류 방지
	TimeBetweenShots = 60.f / FMath::Max(RoundPerMinute, 1.f);

	// 서버에서만 탄창을 가득 채움
	if (HasAuthority()) CurrentAmmo = MagazineSize;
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

	// 실제 발사는 이번 프레임 애니메이션이 끝난 뒤 (Tick)
	bLocalShotPending = true;
}

void ATPSWeapon::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bLocalShotPending) return;

	bLocalShotPending = false;

	PerformLocalFire();
}

/**
 * 사격 방향 측정과 전송 (애니메이션이 끝난 뒤)
 *	- 사격 제한: 총구가 장애물에 너무 가까우면 발사 금지 (탄약을 쓰지 않고, 연사 타이머는 유지 -> 벗어나면 바로 다시 발사)
 *	- 명중 판정은 여기서 하지 않고 서버에 맡김
 */
void ATPSWeapon::PerformLocalFire()
{
	FVector BlockPoint;

	if (GetMuzzleBlockState(BlockPoint) == ETPSMuzzleBlockState::TooClose) return;

	FVector ShotOrigin;
	FVector ShotDirection;

	GetShotOriginAndDirection(ShotOrigin, ShotDirection);

	// 쏜 시각을 기록
	LastLocalFireTime = static_cast<float>(GetWorld()->GetTimeSeconds());

	ServerFire(ShotOrigin, ShotDirection);
}

/**
 * 사격 판정 (서버)
 *	- 클라이언트의 요청을 받은 서버가 실행하는 함수, 실제 처리는 'HandleShot'에 맏김
 */
void ATPSWeapon::ServerFire_Implementation(FVector_NetQuantize ShotOrigin, FVector_NetQuantizeNormal ShotDirection)
{
	HandleShot(ShotOrigin, ShotDirection);
}

/**
 * 요청 검증과 명중 판정 (서버)
 *	- 출발점(총구)이 캐릭터 근처인지, 방향이 그 캐릭터의 조준 방향과 크게 다르지 않은지 검사
 *	- 'GetBaseAimRotation'	: 서버가 아는 조준 각도 (플레이어 = 컨트롤러 회전, AI = 포커스 방향)
 *	- 받은 방향 그대로 총구에서 사거리만큼 트레이스 (총구 앞 엄폐물도 여기서 막힘)
 */
void ATPSWeapon::HandleShot(const FVector& ShotOrigin, const FVector& ShotDirection)
{
	if (bReloading || CurrentAmmo <= 0) return;

	// 무기를 든 캐릭터와 게임 월드를 가져옴
	APawn* OwnerPawn = GetOwnerPawn();

	if (!OwnerPawn) return;

	UWorld* World = GetWorld();

	// 연사 속도 검증 (네트워크 지연을 감안하여 약간의 여유를 둠)
	const float Now = static_cast<float>(World->GetTimeSeconds());

	if (Now - LastServerFireTime < TimeBetweenShots * 0.75f) return;	// 네트워크 지연에 따라 100%가 아닌, 75% 정도만 비교

	// 출발점 검증
	if (FVector::DistSquared(ShotOrigin, OwnerPawn->GetActorLocation()) > FMath::Square(MaxShotOriginDistance)) return;

	// 방향 검증 (두 방향의 내적 = cos(사이 각), 허용 각도의 cos보다 작으면 너무 다름)
	const FVector BulletDirection = ShotDirection.GetSafeNormal();
	const FVector AimDirection	  = OwnerPawn->GetBaseAimRotation().Vector();

	if (BulletDirection.IsNearlyZero() || FVector::DotProduct(BulletDirection, AimDirection) < FMath::Cos(FMath::DegreesToRadians(MaxShotAngleError))) return;

	// 갱신
	LastServerFireTime = Now;
	--CurrentAmmo;

	// 트레이스
	//	- 'TraceEnd'	: 사격 방향으로 사거리만큼 간 지점
	const FCollisionQueryParams Params	 = MakeTraceParams(TEXT("TPSWeaponTrace"));
	const FVector				TraceEnd = ShotOrigin + BulletDirection * Range;
	FHitResult					Hit;
	const bool					bHit	 = World->LineTraceSingleByChannel(Hit, ShotOrigin, TraceEnd, TPS_TRACE_WEAPON, Params);

	// 데미지를 입힘
	if (bHit && Hit.GetActor())
	{
		// AI끼리는 서로 피해를 주지 않음 (PvP와 PvE는 허용)
		//	- 맞은 쪽('HitPawn')과 쏜 쪽('OwnerPawn') 둘 다 플레이어가 아닌 경우
		const APawn* HitPawn = Cast<APawn>(Hit.GetActor());
		const bool	 bAIFriendlyFire = HitPawn && !HitPawn->IsPlayerControlled() && !OwnerPawn->IsPlayerControlled();

		if (!bAIFriendlyFire)
		{
			// 언리얼의 기본 데미지 함수로 피해를 줌
			//	- 이 함수가 맞은 액터의 'OnTakeAnyDamage'를 방송 -> 체력 컴포넌트가 그걸 받아 체력을 감소
			//	- 'Hit.GetActor()'				: 맞은 액터
			//	- 'BulletDirection'				: 총알이 날아온 방향
			//	- 'OwnerPawn->GetController()'	: 쏜 사람 (킬 수 집계, AI의 반격 판단 등에 씀)
			//	- 'this'						: 데미지를 준 물체 (해당 무기)
			//	- 'UDamageType::StaticClass()'	: 데미지 종류 (기본값)
			UGameplayStatics::ApplyPointDamage(
				Hit.GetActor(),
				Damage,
				BulletDirection,
				Hit,
				OwnerPawn->GetController(),
				this,
				UDamageType::StaticClass()
			);
		}
	}

	// 이펙트 요청
	//	- 모든 화면에 탄도선과 소리를 표시하라고 방송
	MulticastFireEffects(ShotOrigin, bHit ? FVector(Hit.ImpactPoint) : TraceEnd, bHit);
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
	const int32				Needed	  = MagazineSize - CurrentAmmo;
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
 * 공통
 */
void ATPSWeapon::MulticastFireEffects_Implementation(FVector_NetQuantize MuzzleLocation, FVector_NetQuantize EndPoint, bool bHit)
{
	// 테스트용
	if (bDrawDebugTrace)
	{
		// 총구에서 끝 지점까지 노란 선을 그림
		//	'false'	: 계속 표시 여부
		//	'0.1f'	: 표시 시간
		//	'0'		: 우선순위
		//	'1.f'	: 선 두께
		DrawDebugLine(GetWorld(), MuzzleLocation, EndPoint, FColor::Yellow, false, 0.1f, 0, 1.f);

		if (bHit)
		{
			// 히트 시 탄착 지점에 빨간 점을 표시
			DrawDebugPoint(GetWorld(), EndPoint, 10.f, FColor::Red, false, 1.f);
		}
	}

	if (FireSound) UGameplayStatics::PlaySoundAtLocation(this, FireSound, MuzzleLocation);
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
 *	- 출발점: 총구, 방향: 총신 (애니메이션 흔들림·반동이 그대로 탄도에 반영)
 *	- 총신이 조준점을 향하는 것은 리타겟 ABP 상체 보정이 맡음
 */
void ATPSWeapon::GetShotOriginAndDirection(FVector& OutOrigin, FVector& OutDirection) const
{
	OutOrigin    = GetMuzzleLocation();
	OutDirection = GetMuzzleDirection();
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
	// 들고 있는 캐릭터가 없으면 총구 방향(+Y)으로 사거리만큼 앞
	if (!GetOwnerPawn()) return GetMuzzleLocation() + GetActorRightVector() * Range;

	FVector ViewLocation;
	FVector ViewDirection;

	GetAimView(ViewLocation, ViewDirection);

	return TraceAimPoint(ViewLocation, ViewDirection);
}

/**
 * 조준 시점 (GetAimPoint, 캐릭터 AO 공용)
 *	- 'IsLocallyControlled'	: 이 컴퓨터에서 조종 중인 캐릭터인지 (내 캐릭터 + 서버의 AI)
 *	- 'GetPlayerViewPoint'	: 플레이어는 카메라, AI는 눈 위치 + 포커스 방향
 *	- 'GetPawnViewLocation'	: 캐릭터 눈 높이 위치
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

	if (OwnerPawn->IsLocallyControlled() && Controller)
	{
		Controller->GetPlayerViewPoint(OutLocation, ViewRotation);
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
 * - 아무것도 맞지 않으면 사거리 끝 지점을 조준점으로 사용
 */
FVector ATPSWeapon::TraceAimPoint(const FVector& ViewLocation, const FVector& ViewDirection) const
{
	FVector AimPoint = ViewLocation + ViewDirection * Range;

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
	}

	return AimPoint;
}

/**
 * 총구 가림 상태
 *	- 1. 손(무기 위치) -> 총구	: 맞으면 총신이 장애물을 뚫은 것 -> TooClose
 *	- 2. 총구 -> 총신 방향(조준점 거리만큼) : 조준점보다 앞에서 맞으면 가려진 것 -> 맞은 거리가 TooCloseDist 이하이거나 총구가 이미 안에 있으면 TooClose, 아니면 Blocked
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

	// 2. 사격 방향 검사 (총구에서 총신 방향으로 조준점 거리만큼, 총신이 실제로 맞힐 곳)
	//	- 총신이 조준점을 향하면 "총구 -> 조준점"과 같음
	FVector ShotOrigin;
	FVector ShotDirection;

	GetShotOriginAndDirection(ShotOrigin, ShotDirection);

	const float AimDistance = FVector::Dist(ShotOrigin, GetAimPoint());

	if (AimDistance <= MuzzleBlockTolerance) return ETPSMuzzleBlockState::Clear;

	const FVector TraceEnd = ShotOrigin + ShotDirection * AimDistance;

	if (World->LineTraceSingleByChannel(Hit, ShotOrigin, TraceEnd, TPS_TRACE_WEAPON, Params)
		&& Hit.Distance < AimDistance - MuzzleBlockTolerance
		&& !IsValid(Cast<APawn>(Hit.GetActor())))
	{
		OutBlockPoint = Hit.ImpactPoint;

		// 'bStartPenetrating'	: 트레이스 시작점(총구)이 이미 물체 안에 있음
		if (Hit.bStartPenetrating || Hit.Distance <= MuzzleTooCloseDistance) return ETPSMuzzleBlockState::TooClose;

		// 너무 먼 장애물은 표시하지 않음
		if (Hit.Distance > MuzzleBlockMaxDistance) return ETPSMuzzleBlockState::Clear;

		return ETPSMuzzleBlockState::Blocked;
	}

	return ETPSMuzzleBlockState::Clear;
}
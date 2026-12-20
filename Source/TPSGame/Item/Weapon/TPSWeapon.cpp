// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/TPSWeapon.h"
#include "Inventory/TPSInventoryComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "Item/Weapon/TPSWeaponFXComponent.h"
#include "Net/UnrealNetwork.h"
#include "Item/Ammo/TPSBulletBallisticsSubsystem.h"
#include "Engine/World.h"
#include "Item/Weapon/TPSWeaponAimComponent.h"
#include "Character/Player/TPSPlayerCharacter.h"
#include "GameFramework/PlayerController.h"
#include "Item/Ammo/TPSAmmoFragment.h"
#include "Item/TPSItemData.h"
#include "Item/Weapon/TPSWeaponAmmoComponent.h"
#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Item/Weapon/TPSWeaponMagazineComponent.h"
#include "Item/Weapon/TPSWeaponChamberComponent.h"
#include "Engine/SkeletalMeshSocket.h"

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
	Mesh->SetReceivesDecals(false);		// 벽에 붙어 쏠 때 탄흔이 총에 투영되지 않게

	RootComponent = Mesh;

	// 사격 연출 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 복제하지 않음)
	FXComponent = CreateDefaultSubobject<UTPSWeaponFXComponent>(TEXT("FXComponent"));

	// 조준 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 복제하지 않음)
	AimComponent = CreateDefaultSubobject<UTPSWeaponAimComponent>(TEXT("AimComponent"));

	// 총에 든 탄·재장전 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 각 컴포넌트가 스스로 복제)
	AmmoComponent   = CreateDefaultSubobject<UTPSWeaponAmmoComponent>(TEXT("AmmoComponent"));
	ReloadComponent = CreateDefaultSubobject<UTPSWeaponReloadComponent>(TEXT("ReloadComponent"));

	// 탄창 표시 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 화면용이라 복제하지 않음, 손 탄창은 실행 중에 만들어 캐릭터 손에 붙임)
	MagazineComponent = CreateDefaultSubobject<UTPSWeaponMagazineComponent>(TEXT("MagazineComponent"));

	// 약실 표시 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 화면용이라 복제하지 않음, 탄피·새 탄은 실행 중에 만들어 무기 메시의 약실 소켓에 붙임)
	ChamberComponent = CreateDefaultSubobject<UTPSWeaponChamberComponent>(TEXT("ChamberComponent"));

	// 조정간 기본값 (안전 -> 연사 -> 단발 -> 점사, 무기 BP에서 무기별로 수정, 점사 레버 각도는 임시)
	FireModes =
	{
		FTPSFireModeSetting(ETPSFireMode::Safe,	 0.f),
		FTPSFireModeSetting(ETPSFireMode::Auto,	 12.f),
		FTPSFireModeSetting(ETPSFireMode::Semi,	 24.f),
		FTPSFireModeSetting(ETPSFireMode::Burst, 36.f)
	};
}

void ATPSWeapon::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(ATPSWeapon, LastProcessedShotIndex, COND_OwnerOnly);	// 처리한 발 번호는 본인에게만 (예측 탄 수, 총 상태는 탄약 컴포넌트)
	DOREPLIFETIME_CONDITION(ATPSWeapon, ShotSeed, COND_InitialOnly);				// 사격 시드는 처음 한 번만
	DOREPLIFETIME(ATPSWeapon, FireMode);											// 사격 모드는 모두에게 보냄 (레버 각도)
}

void ATPSWeapon::BeginPlay()
{
	Super::BeginPlay();

	// 발사 간격
	//	- 'FMath::Max(..., 1.f)'	: 실수로 0을 넣었을 때 0으로 나누는 오류 방지
	TimeBetweenShots = 60.f / FMath::Max(RoundPerMinute, 1.f);

	// 손잡이 -> 총구 거리 (메시 안의 고정 거리라 자세와 무관)
	BarrelLength = static_cast<float>(FVector::Dist(GetMuzzleLocation(), GetActorLocation()));

	// 탄약 설정 확인 (탄약 아이템이 없거나 탄약 조각이 없으면 발사하지 않으므로, 설정 실수를 로그로 알림)
	const UTPSAmmoFragment* Ammo = GetAmmoFragment();

	if (!Ammo)
	{
		UE_LOG(LogTemp, Warning, TEXT("[TPSWeapon] %s: Ammo Item has no TPSAmmoFragment, weapon cannot fire"), *GetName());
	}
	else if (Ammo->Caliber == ETPSAmmoType::None)
	{
		UE_LOG(LogTemp, Warning, TEXT("[TPSWeapon] %s: Ammo caliber is None, reload cannot take ammo"), *GetName());
	}

	// 서버에서만: 사격 시드를 정함 (복제로 모든 화면에 같은 값, 처음 탄 상태는 탄약 컴포넌트)
	if (HasAuthority())
	{
		ShotSeed		 = FMath::Rand();
		ServerFireBudget = ServerFireBurstShots;
	}
}

// 주인 변경 (서버): 새 주인의 발 번호는 0부터, 시계도 새 주인 것이므로 서버 기록을 처음으로
void ATPSWeapon::SetOwner(AActor* NewOwner)
{
	Super::SetOwner(NewOwner);

	LastServerShotIndex    = -1;
	LastProcessedShotIndex = -1;
	ServerFireBudget	   = ServerFireBurstShots;
	LastServerFireTime	   = -1000.f;
	ServerClientTimeOffset = TNumericLimits<float>::Max();
	ValidationRecoil	   = FTPSWeaponRecoil();
	ValidationRecoilTime   = -1000.f;
}

/**
 * 서버가 아직 처리하지 않은 내 발 수 (탄약 컴포넌트의 예측 기준)
 *	- 서버(리슨 서버 호스트·AI 포함): 0 (발사 요청이 바로 처리됨)
 *	- 쏜 사람 클라이언트: 내가 보낸 마지막 발 번호(LocalShotIndex - 1) - 서버가 처리한 마지막 발 번호(LastProcessedShotIndex, 거부한 발 포함)
 *	  처리한 발 번호와 총 상태(탄약 컴포넌트)는 서버가 한 발을 처리할 때 같은 프레임에 바뀌어 함께 도착 -> 서버 값이 올 때마다 그 발까지의 결과로 다시 맞춰짐
 *	  (거부된 발은 탄이 줄지 않았으므로 예측 값이 다시 올라옴, 오차가 쌓이지 않음)
 *	- 다른 사람 화면: 0 (쏜 발 번호·처리한 발 번호 모두 없음)
 *	- 지연 동안 마지막 발 뒤에 내 화면에서만 한 발 더 나가는 것(유령 발)·빈 격발이 늦는 것·HUD 탄 수가 늦게 줄어드는 것을 막음
 */
int32 ATPSWeapon::GetPendingShots() const
{
	if (HasAuthority()) return 0;

	return FMath::Max(LocalShotIndex - 1 - LastProcessedShotIndex, 0);
}

/**
 * 장착 (서버): 사격 모드가 안전이면 기본 모드로
 *	- 안전 = 생성 직후·바닥에서 주운 무기 -> 기본 모드, 이미 고른 모드가 있으면(등에 맸다가 다시 듦) 그대로
 *	- 기본 모드가 이 무기에 없으면 안전이 아닌 첫 모드, 그것도 없으면 안전
 */
void ATPSWeapon::OnEquipped()
{
	if (!HasAuthority() || FireMode != ETPSFireMode::Safe) return;

	if (HasFireMode(DefaultFireMode))
	{
		FireMode = DefaultFireMode;

		return;
	}

	for (const FTPSFireModeSetting& Setting : FireModes)
	{
		if (Setting.Mode != ETPSFireMode::Safe)
		{
			FireMode = Setting.Mode;

			return;
		}
	}
}

// 떨어뜨림 (서버): 바닥의 무기는 안전으로 (줍기 단계에서 호출)
void ATPSWeapon::OnDropped()
{
	if (HasAuthority()) FireMode = ETPSFireMode::Safe;
}

/**
 * 사격 모드 변경 (서버, 캐릭터의 ServerCycleFireMode가 호출)
 *	- 모드 목록 순서(= 레버 순서)대로 다음 모드, 끝이면 처음으로, 안전은 건너뜀
 *	- 안전 상태(장착 전·바닥)에서는 바꾸지 않음
 *	- 바뀌면 OnRep_FireMode를 서버에서도 직접 호출 (복제 알림은 클라이언트에서만 불림 -> 리슨 서버 호스트의 조정간 소리)
 */
void ATPSWeapon::CycleFireModeOnServer()
{
	if (!HasAuthority() || FireMode == ETPSFireMode::Safe) return;

	const int32 Count   = FireModes.Num();
	const int32 Current = FireModes.IndexOfByPredicate([this](const FTPSFireModeSetting& Setting) { return Setting.Mode == FireMode; });

	if (Current == INDEX_NONE) return;

	for (int32 Step = 1; Step < Count; ++Step)
	{
		const ETPSFireMode Next = FireModes[(Current + Step) % Count].Mode;

		if (Next == ETPSFireMode::Safe || Next == FireMode) continue;

		const ETPSFireMode OldMode = FireMode;

		FireMode = Next;

		OnRep_FireMode(OldMode);

		return;
	}
}

/**
 * 사격 모드가 바뀜 (모든 화면)
 *	- 조정간 레버는 무기 애님이 매 프레임 FireMode를 읽어 바로 따라감
 *	- 조정간 소리: 사격 모드끼리 바뀔 때만 (장착할 때 안전 -> 기본 모드, 떨어뜨릴 때는 제외), 쏜 사람 화면 전용
 */
void ATPSWeapon::OnRep_FireMode(ETPSFireMode OldMode)
{
	if (OldMode == ETPSFireMode::Safe || FireMode == ETPSFireMode::Safe) return;

	if (FXComponent) FXComponent->PlayFireModeSwitch(GetActorLocation());
}

float ATPSWeapon::GetFireModeAngle(ETPSFireMode Mode) const
{
	for (const FTPSFireModeSetting& Setting : FireModes)
	{
		if (Setting.Mode == Mode) return Setting.SelectorAngle;
	}

	return 0.f;
}

bool ATPSWeapon::HasFireMode(ETPSFireMode Mode) const
{
	return FireModes.ContainsByPredicate([Mode](const FTPSFireModeSetting& Setting) { return Setting.Mode == Mode; });
}

/**
 * 방아쇠 (쏘는 쪽: 로컬 플레이어 / 서버 AI)
 *	- 실제 발사는 Tick의 UpdateTrigger (이번 프레임 애니메이션이 끝난 뒤 사격 방향 측정)
 *	- 누를 때
 *	  쏠 탄이 없으면(약실이 비었거나 탄창 없음) 빈 격발 한 번: 사격 가능 상태 + 마지막 발(또는 이전 빈 격발) 뒤 발사 간격이 지났을 때만
 *	  (노리쇠가 돌아오기 전에는 방아쇠가 걸리지 않음, 검지·방아쇠만 움직이고 소리, 내 화면 전용)
 *	  사격 가능 상태(달리기는 누르는 순간 양보하므로 가능)면 이번 누름에 한 발을 보장 -> 준비 시간 중 놓아도 준비되면 쏨
 *	  공중·상체 동작 중에 누르면 보장하지 않음 (누르고 있으면 가능해질 때 쏨)
 *	  보장한 발이 남은 채 다시 누르면 새 누름으로 세지 않음 (진행 중인 점사는 끝까지, 준비 시간 중 연타해도 한 발)
 *	- 놓을 때: 사격 자세 유지 시간 시작 (달리기·자동 재장전을 미루고, 그 사이 다시 누르면 준비 시간 없이 바로 사격)
 *	- 쏠 탄이 없으면 빈 격발·놓음으로 사격 자세 유지를 늘리지 않음 -> 마지막 발 + 유지 시간이 지나면 클릭과 상관없이 자동 재장전
 */
void ATPSWeapon::StartFire()
{
	if (FireMode == ETPSFireMode::Safe) return;

	const float		   Now			  = static_cast<float>(GetWorld()->GetTimeSeconds());
	ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(GetOwner());
	const bool		   bCanFire		  = OwnerCharacter && OwnerCharacter->CanFireNow();

	bTriggerHeld = true;

	// 방아쇠를 누르고 있는 동안 Tick으로 발사 처리 (쏠 탄이 없어도 켬: 누른 채 재장전이 끝나면 이어서 사격)
	SetActorTickEnabled(true);

	// 이전 누름의 보장한 발이 아직 남았으면 이번 누름은 새로 세지 않음 (진행 중인 점사는 끝까지, 다시 당겨도 발 수가 늘지 않음)
	if (OwedShots > 0) return;

	ShotsThisPress = 0;

	// 쏠 탄이 없으면(약실이 비었거나 탄창 없음) 빈 격발
	if (!AmmoComponent->CanFireRound())
	{
		OwedShots = 0;

		if (bCanFire && Now >= NextShotTime)
		{
			NextShotTime = Now + TimeBetweenShots;

			OwnerCharacter->PlayFireAnimation(true);					// 방아쇠 검지만 (반동 애니메이션 없음)

			if (FXComponent) FXComponent->PlayDryFire(Mesh, GetActorLocation());	// 무기 방아쇠 + 빈 격발 소리
		}

		return;
	}

	// 이번 누름에 보장하는 발 수 (놓아도 쏘는 발, 누른 동안 더 쏘는 것은 GetMaxShotsPerPress까지)
	//	- 점사 + FullBurst(캐릭터의 점사 방아쇠 방식): 점사 발 수 / 그 외: 1발
	const bool bFullBurst = FireMode == ETPSFireMode::Burst
		&& OwnerCharacter
		&& OwnerCharacter->GetBurstTriggerMode() == ETPSBurstTriggerMode::FullBurst;

	OwedShots = bCanFire ? (bFullBurst ? BurstCount : 1) : 0;
}

void ATPSWeapon::StopFire()
{
	if (!bTriggerHeld) return;

	bTriggerHeld = false;

	// 놓은 때부터 사격 자세 유지 (이미 더 늦게까지 유지 중이면 그대로, 쏠 탄이 없으면 마지막 발 기준 그대로)
	if (AmmoComponent->CanFireRound()) FireStanceUntil = FMath::Max(FireStanceUntil, static_cast<float>(GetWorld()->GetTimeSeconds()) + FireStanceHoldTime);
}

/**
 * 이어진 사격의 발 수를 꺼냄 (캐릭터가 사격 자세가 끝나는 순간 호출)
 *	- 사격 자세(방아쇠 누름 / 마지막 발·놓은 때 + FireStanceHoldTime)가 이어지는 동안 쏜 발 수 -> 단발 연타·점사 반복도 이어서 셈
 *	- 꺼내면 0으로 -> 다음 사격은 처음부터 셈
 */
int32 ATPSWeapon::ConsumeStanceShots()
{
	const int32 Shots = StanceShots;

	StanceShots = 0;

	return Shots;
}

void ATPSWeapon::CancelFire()
{
	OwedShots		= 0;
	FireStanceUntil = -1000.f;
}

bool ATPSWeapon::WantsFireStance() const
{
	const float Now = static_cast<float>(GetWorld()->GetTimeSeconds());

	return (bTriggerHeld && AmmoComponent->CanFireRound()) || OwedShots > 0 || Now < FireStanceUntil;
}

int32 ATPSWeapon::GetMaxShotsPerPress() const
{
	switch (FireMode)
	{
	case ETPSFireMode::Semi:  return 1;
	case ETPSFireMode::Burst: return BurstCount;
	case ETPSFireMode::Auto:  return MAX_int32;
	default:				  return 0;	// 안전
	}
}

/**
 * 방아쇠 처리 (Tick, 이번 프레임 애니메이션이 끝난 뒤)
 *	- 쏠 이유: 방아쇠를 누르고 있거나 보장한 발이 남음
 *	- 막는 것: 탄약 설정 없음(BeginPlay에서 경고)·재장전 중·쏠 탄 없음(약실 빔·탄창 없음), 이번 누름의 발 수 제한(모드), 연사 간격, 무기 준비(사격 가능 + 준비 시간)
 *	- 쏠 탄이 없거나 발 수 제한에 닿으면 보장한 발을 지움 (빈 격발은 누를 때만, 재장전은 캐릭터가 사격 자세가 끝난 뒤 자동으로)
 *	- 무기 준비는 매 프레임 확인 -> 준비가 끝난 프레임에 바로 발사
 *	- 연사 간격: 예정 시각보다 한 프레임 안으로 늦었으면 간격을 이어 붙이고(다음 = 예정 시각 + 간격, 프레임 단위 지연이 쌓이지 않음),
 *	  그보다 늦었으면(다시 누름·준비 대기·총구 막힘 등으로 쉬었다 쏨) 지금 + 간격 -> 두 발 사이가 발사 간격보다 크게 줄지 않음
 */
void ATPSWeapon::UpdateTrigger()
{
	if (!bTriggerHeld && OwedShots <= 0) return;

	if (!GetAmmoFragment() || !GetOwnerController() || ReloadComponent->IsReloading()) return;

	if (!AmmoComponent->CanFireRound() || ShotsThisPress >= GetMaxShotsPerPress())
	{
		OwedShots = 0;

		return;
	}

	const float Now = static_cast<float>(GetWorld()->GetTimeSeconds());

	if (Now < NextShotTime) return;

	const ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(GetOwner());

	if (!OwnerCharacter || !OwnerCharacter->IsWeaponReady()) return;

	// 총구가 장애물에 너무 가까우면 쏘지 않고 대기 (보장한 발 유지 -> 벗어나면 바로 발사)
	if (!PerformLocalFire()) return;

	const bool bOnSchedule = Now - NextShotTime < GetWorld()->GetDeltaSeconds();	// 예정 시각보다 늦은 정도가 한 프레임 미만

	NextShotTime	= bOnSchedule ? NextShotTime + TimeBetweenShots : Now + TimeBetweenShots;
	FireStanceUntil = Now + FireStanceHoldTime;
	OwedShots		= FMath::Max(OwedShots - 1, 0);

	++ShotsThisPress;
	++StanceShots;
}

void ATPSWeapon::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 반동 (총구 튐은 모든 화면, 조준 이동은 이 컴퓨터가 조종하는 플레이어만)
	//	- 상체가 따라오는 빠르기는 주인 캐릭터 값 (마네킹 ABP와 같은 값), 주인이 없으면 0 (따라올 상체 없음)
	const ATPSCharacterBase* OwnerCharacter  = Cast<ATPSCharacterBase>(GetOwner());
	const float				 BodyFollowSpeed = OwnerCharacter ? OwnerCharacter->GetAimFollowSpeed() : 0.f;
	APlayerController*		 PC				 = GetLocalPlayerController();
	const FRotator			 ControlRotation = PC ? PC->GetControlRotation() : FRotator::ZeroRotator;
	const FRotator			 CameraDelta	 = Recoil.Update(RecoilSettings, DeltaSeconds, BodyFollowSpeed, PC ? &ControlRotation : nullptr);

	if (PC && !CameraDelta.IsNearlyZero()) PC->SetControlRotation(ControlRotation + CameraDelta);

	UpdateTrigger();

	// 할 일이 없으면 Tick을 끔 (방아쇠를 당기거나(StartFire) 다른 화면의 총구 튐(MulticastFireEffects)이 오면 다시 켬)
	if (!bTriggerHeld && OwedShots <= 0 && Recoil.IsAtRest()) SetActorTickEnabled(false);
}

/**
 * 사격 방향 측정과 전송 (애니메이션이 끝난 뒤)
 *	- 사격 제한: 총구가 장애물에 너무 가까우면 발사 금지 (탄약을 쓰지 않고 false, 방아쇠 상태는 유지 -> 벗어나면 바로 발사)
 *	- 서버에는 캐릭터를 통해 보냄 (상태 변경 요청과 같은 채널), 쏜 시각(이 컴퓨터의 시계)을 함께 보내 서버가 그 시각의 상태로 검사
 *	- 판정은 서버의 총알이 맡고, 내 화면에는 서버 응답을 기다리지 않고 화면용 총알을 바로 발사
 *	  (서버(리슨 서버 호스트, AI)는 판정용 총알이 화면에도 보이므로 생략)
 *	- 서버에는 흩뜨리기 전 총신 방향을 보내고(검증용), 화면용 총알은 서버와 같은 발 번호로 흩뜨림
 *	- 반동: 플레이어는 총구 튐 + 조준 이동, AI는 총구 튐만 (다른 화면은 MulticastFireEffects)
 *	- 사격 애니메이션·연출(사격음 등)도 내 화면에서 바로 (서버 응답을 기다리면 지연만큼 늦고, 멀티캐스트가 빠지면 내 총소리도 빠짐)
 */
bool ATPSWeapon::PerformLocalFire()
{
	ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(GetOwner());

	if (!OwnerCharacter) return false;

	FVector BlockPoint;
	FVector BlockNormal;

	if (AimComponent->GetMuzzleBlockState(BlockPoint, BlockNormal) == ETPSMuzzleBlockState::TooClose) return false;

	FVector ShotOrigin;
	FVector ShotDirection;

	GetShotOriginAndDirection(ShotOrigin, ShotDirection);

	// 쏜 시각을 기록 (서버 검증의 쏜 시각)
	LastLocalFireTime = static_cast<float>(GetWorld()->GetTimeSeconds());

	const int32 ShotIndex = LocalShotIndex++;

	OwnerCharacter->ServerFireWeapon(this, ShotOrigin, ShotDirection, ShotIndex, LastLocalFireTime);

	if (!HasAuthority()) SpawnBullet(ShotOrigin, ApplyDispersion(ShotDirection, ShotIndex), false, ShotIndex);

	if (GetLocalPlayerController())
	{
		Recoil.AddShooterShot(RecoilSettings, IsOwnerADS(), GetRecoilScale(), ShotSeed, ShotIndex);
	}
	else
	{
		Recoil.AddBarrelKick(RecoilSettings, IsOwnerADS(), GetRecoilScale(), ShotSeed, ShotIndex);
	}

	OwnerCharacter->PlayFireAnimation();

	// 쏜 뒤 약실 = 예측 값 (클라이언트: 서버가 아직 처리하지 않은 이번 발까지 반영, 호스트·AI: 방금 처리한 서버 값)
	if (FXComponent)
	{
		FXComponent->PlayFireEffects(Mesh, MuzzleSocketName, ShotOrigin, GetShellMesh(), AmmoComponent->IsChambered());
		FXComponent->PlayFireCameraShake(GetLocalPlayerController(), IsOwnerADS());	// 쏜 사람 화면만 (AI면 컨트롤러가 없어 생략)
	}

	return true;
}

/**
 * 요청 검증과 판정용 총알 발사 (서버, 캐릭터의 ServerFireWeapon이 호출)
 *	- 모든 발: 발 번호(이전보다 커야 함), 연사 속도(쏜 시각 기준 발사 예산), 출발점 거리, 큰 각도
 *	- 호스트·AI (서버가 직접 조종): 쏜 시각 = 지금, 지금 상태로 출발점·큰 각도만 (쏘는 쪽에서 같은 검사를 이미 함)
 *	- 원격 플레이어 (되감기): 쏜 시각 ~ 지금 사이의 서버 상태 기록 + 지금 상태 중에서
 *	  사격 가능·준비 시간이 지난 순간이 있는지, 가장 가까운 캐릭터 위치와 출발점 거리,
 *	  받은 방향과 가장 잘 맞는 조준선 기준 큰 각도·기대 방향 오차, 몸 -> 손 -> 총구 경로 (벽 너머 사격)
 *	  (이웃한 기록 사이의 조준도 나눠서 평가, 총구 튐은 쏜 시각 간격으로 진행한 검증 전용 반동, 허용치는 기록마다 그 순간 기준)
 *	- 통과하면 정밀도만큼 흩뜨린 방향으로 판정용 총알 발사, 다른 화면에도 같은 방향 전달
 *	- 명중·데미지는 총알이 날아가면서 UTPSBulletBallisticsSubsystem이 처리
 */
void ATPSWeapon::HandleShot(const FVector& ShotOrigin, const FVector& ShotDirection, int32 ShotIndex, float ClientTime)
{
	// 처리한 발 번호 기록 (통과·거부 모두, 쏜 사람의 예측 탄 수가 이 발까지 서버 결과로 맞춰짐)
	LastProcessedShotIndex = FMath::Max(LastProcessedShotIndex, ShotIndex);

	if (ReloadComponent->IsReloading() || !AmmoComponent->CanFireRound()) return;

	// 무기를 든 캐릭터를 가져옴
	APawn* OwnerPawn = GetOwnerPawn();

	if (!OwnerPawn) return;

	// 거부 기록 (원인을 Output Log에, 측정·디버깅용)
	auto Reject = [this, ShotIndex](const FString& Reason)
		{
			if (bLogShotValidation) UE_LOG(LogTemp, Warning, TEXT("[TPSShot] #%d rejected: %s"), ShotIndex, *Reason);
		};

	// 발 번호 검증 (Reliable이라 정상이면 순서대로 하나씩 도착)
	if (ShotIndex <= LastServerShotIndex)
	{
		Reject(TEXT("ShotIndex"));

		return;
	}

	const float				 Now			= static_cast<float>(GetWorld()->GetTimeSeconds());
	const ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(OwnerPawn);
	const bool				 bRewind		= OwnerCharacter && !OwnerPawn->IsLocallyControlled();

	// 쏜 시각 (서버 시계 기준)
	//	- 호스트·AI: 지금
	//	- 원격 플레이어: 쏘는 쪽 시계 + 지금까지 관찰한 가장 작은 (서버 시계 - 쏘는 쪽 시계)
	//	  = 가장 짧은 지연으로 도착했다면 서버에 도착했을 시각 (서버가 그 순간의 클라이언트 상태를 반영한 시각), 지금보다 늦지 않음
	//	  시각을 앞당겨 몰아 보내면 차이가 줄어 쏜 시각이 "지금"으로 모임 -> 연사 속도 검사에 걸림
	float FireTime = Now;

	if (bRewind)
	{
		// 숫자가 아닌 값(조작)이면 거부 (시간 차 기록이 오염되지 않게)
		if (!FMath::IsFinite(ClientTime))
		{
			Reject(TEXT("FireTime (invalid)"));

			return;
		}

		ServerClientTimeOffset = FMath::Min(ServerClientTimeOffset, Now - ClientTime);
		FireTime			   = ClientTime + ServerClientTimeOffset;

		if (Now - FireTime > OwnerCharacter->GetServerStateHistoryTime())
		{
			Reject(FString::Printf(TEXT("FireTime (%.0fms)"), (Now - FireTime) * 1000.f));

			return;
		}
	}

	// 연사 속도 검증 (발사 예산: 쏜 시각 간격 / 발사 간격만큼 채워지고 최대 ServerFireBurstShots, 한 발에 1 소모)
	//	- 늦게·몰려 도착해도 쏜 시각은 연사 간격대로라 통과
	const float FireBudget = FMath::Min(ServerFireBudget + FMath::Max(FireTime - LastServerFireTime, 0.f) / TimeBetweenShots, ServerFireBurstShots);

	if (FireBudget < 0.99f)
	{
		Reject(TEXT("FireRate"));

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

	if (!bRewind)
	{
		// 호스트·AI: 출발점·큰 각도만 ('GetBaseAimRotation': 플레이어 = 컨트롤러 회전, AI = 포커스 방향)
		if (FVector::Dist(ShotOrigin, OwnerPawn->GetActorLocation()) > MaxShotOriginDistance)
		{
			Reject(TEXT("OriginDistance"));

			return;
		}

		if (FVector::DotProduct(BulletDirection, OwnerPawn->GetBaseAimRotation().Vector()) < MinCapDot)
		{
			Reject(TEXT("AngleCap"));

			return;
		}
	}
	else
	{
		// 검증 전용 반동 (쏘는 쪽과 같은 시간축: 쏜 시각 간격만큼 총구 튐 스프링을 진행)
		//	- 이번 발의 방향에는 이전 발들의 튐만 들어 있음 (쏘는 쪽도 방향을 잰 뒤에 이번 발의 튐을 더함) -> 평가용 튐을 먼저 저장하고 이번 발의 튐을 더함
		//	- 1초 넘게 쉬었으면 1초만 진행 (그 사이 튐은 이미 가라앉음), 0.05초씩 나눠 진행
		const float RecoilDeltaTime = FMath::Clamp(FireTime - ValidationRecoilTime, 0.f, 1.f);

		for (float Remaining = RecoilDeltaTime; Remaining > KINDA_SMALL_NUMBER; Remaining -= 0.05f)
		{
			ValidationRecoil.Update(RecoilSettings, FMath::Min(Remaining, 0.05f), 0.f, nullptr);	// 총구 튐만 필요 (상체가 못 따라온 양은 쓰지 않음)
		}

		ValidationRecoilTime = FMath::Max(ValidationRecoilTime, FireTime);

		const FVector2D ShotBarrelKick = ValidationRecoil.GetBarrelKick();

		ValidationRecoil.AddBarrelKick(RecoilSettings, IsOwnerADS(), GetRecoilScale(), ShotSeed, ShotIndex);

		// 되감기 구간의 상태: 쏜 시각 - 여유 ~ 지금 사이의 기록 + 지금 상태 (오래된 것부터)
		const float RewindStart = FireTime - ServerRewindMargin;

		TArray<FTPSServerStateSample> States;

		States.Reserve(OwnerCharacter->GetServerStateHistory().Num() + 1);

		for (const FTPSServerStateSample& Sample : OwnerCharacter->GetServerStateHistory())
		{
			if (Sample.Time >= RewindStart) States.Add(Sample);
		}

		FTPSServerStateSample& CurrentState = States.AddDefaulted_GetRef();

		CurrentState.Time		   = Now;
		CurrentState.ActorLocation = OwnerPawn->GetActorLocation();
		CurrentState.ReadyElapsed  = OwnerCharacter->GetServerReadyElapsed();
		CurrentState.AimTurnSpeed  = OwnerCharacter->GetServerAimTurnSpeed();

		AimComponent->GetAimView(CurrentState.ViewLocation, CurrentState.ViewDirection);

		// 평가 결과
		//	- BestReadyElapsed		: 사격 가능 후 지난 시간의 최대값 (사격 불가 = -1)
		//	- OriginDistance		: 출발점과 캐릭터 위치의 가장 가까운 거리
		//	- ClosestActorLocation	: 출발점에 가장 가까웠던 캐릭터 위치 (쏜 순간의 위치, 사격 경로 검사의 몸 위치)
		//	- BestCapDot			: 조준 방향과 받은 방향이 가장 가까운 cos (큰 각도 검사)
		//	- BestMargin			: 오차 - 허용치의 가장 작은 값 (0 이하면 통과), 그때의 AngleError·Tolerance·BestTurnSpeed를 로그에 출력
		float	BestReadyElapsed	 = -1.f;
		float	OriginDistance		 = TNumericLimits<float>::Max();
		FVector ClosestActorLocation = OwnerPawn->GetActorLocation();
		float	BestCapDot			 = -1.f;
		float	BestMargin			 = TNumericLimits<float>::Max();
		float	AngleError			 = 180.f;
		float	Tolerance			 = 0.f;
		float	BestTurnSpeed		 = 0.f;
		int32	EvaluatedCount		 = 0;

		// 조준 하나 평가 (기록 또는 기록 사이를 나눈 조준)
		auto EvaluateAim = [&](const FVector& ViewLocation, const FVector& ViewDirection, const FVector& ActorLocation, float AimTurnSpeed)
			{
				if (ViewDirection.IsNearlyZero()) return;

				const FVector Expected = GetExpectedShotDirection(ShotOrigin, BulletDirection, ViewLocation, ViewDirection, ShotBarrelKick);
				const float	  Distance = static_cast<float>(FVector::Dist(ShotOrigin, ActorLocation));
				const float	  Error    = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(BulletDirection, Expected)), -1.f, 1.f)));
				const float	  Allowed  = GetShotAngleTolerance(AimTurnSpeed, static_cast<float>(ShotBarrelKick.Size()));

				if (Distance < OriginDistance)
				{
					OriginDistance		 = Distance;
					ClosestActorLocation = ActorLocation;
				}

				BestCapDot = FMath::Max(BestCapDot, static_cast<float>(FVector::DotProduct(BulletDirection, ViewDirection)));

				if (Error - Allowed < BestMargin)
				{
					BestMargin	  = Error - Allowed;
					AngleError	  = Error;
					Tolerance	  = Allowed;
					BestTurnSpeed = AimTurnSpeed;
				}

				++EvaluatedCount;
			};

		for (int32 Index = 0; Index < States.Num(); ++Index)
		{
			const FTPSServerStateSample& State = States[Index];

			BestReadyElapsed = FMath::Max(BestReadyElapsed, State.ReadyElapsed);

			// 이전 기록과의 사이 (조준이 ServerRewindInterpStep보다 벌어졌으면 나눠서 평가, 최대 32칸)
			if (Index > 0 && ServerRewindInterpStep > 0.f)
			{
				const FTPSServerStateSample& Previous = States[Index - 1];

				const float Gap   = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Previous.ViewDirection, State.ViewDirection)), -1.f, 1.f)));
				const int32 Steps = FMath::Clamp(FMath::CeilToInt(Gap / ServerRewindInterpStep), 1, 32);

				for (int32 Step = 1; Step < Steps; ++Step)
				{
					const float Alpha = static_cast<float>(Step) / static_cast<float>(Steps);

					EvaluateAim(FMath::Lerp(Previous.ViewLocation, State.ViewLocation, Alpha),
						FMath::Lerp(Previous.ViewDirection, State.ViewDirection, Alpha).GetSafeNormal(),
						FMath::Lerp(Previous.ActorLocation, State.ActorLocation, Alpha),
						FMath::Lerp(Previous.AimTurnSpeed, State.AimTurnSpeed, Alpha));
				}
			}

			EvaluateAim(State.ViewLocation, State.ViewDirection, State.ActorLocation, State.AimTurnSpeed);
		}

		// 사격 가능 상태·준비 시간 (달리기·공중·재장전 중, 총이 올라오기 전 발사)
		if (BestReadyElapsed < 0.f || BestReadyElapsed < ReadyTime - ServerFireGraceTime)
		{
			Reject(TEXT("NotReady"));

			return;
		}

		// 출발점 (쏜 순간의 캐릭터 위치 기준)
		if (OriginDistance > MaxShotOriginDistance)
		{
			Reject(FString::Printf(TEXT("OriginDistance (%.0fcm)"), OriginDistance));

			return;
		}

		// 사격 경로 (총구를 벽 너머로 내민 사격, 몸 위치 = 쏜 순간의 캐릭터 위치)
		if (IsShotPathBlocked(ClosestActorLocation, ShotOrigin, BulletDirection))
		{
			Reject(TEXT("PathBlocked"));

			return;
		}

		// 큰 각도 (최후 안전장치)
		if (BestCapDot < MinCapDot)
		{
			Reject(TEXT("AngleCap"));

			return;
		}

		// 기대 방향과의 오차 (크로스헤어가 아닌 곳을 겨눈 사격)
		//	- 받은 방향 바로 앞이 장애물이면 거부하지 않음 (벽에 붙어 쏘면 상체 보정이 줄어 총신이 크게 벗어나지만, 탄은 바로 앞 장애물에 맞으므로 이득이 없음)
		const bool bNearObstacle = IsShotNearObstacle(ShotOrigin, BulletDirection);

		if (bLogShotValidation)
		{
			UE_LOG(LogTemp, Log, TEXT("[TPSShot] #%d %s error=%.2f tol=%.2f (recoil=%.2f turn=%.0f ready=%.2f near=%d) rewind=%.0fms states=%d/%d origin=%.0fcm"),
				ShotIndex,
				IsOwnerADS() ? TEXT("ADS") : TEXT("Hip"),
				AngleError,
				Tolerance,
				ShotBarrelKick.Size(),
				BestTurnSpeed,
				FMath::Min(BestReadyElapsed, 99.f),
				bNearObstacle ? 1 : 0,
				(Now - FireTime) * 1000.f,
				States.Num(),
				EvaluatedCount,
				OriginDistance);
		}

		if (bEnforceShotDirection && !bNearObstacle && BestMargin > 0.f)
		{
			Reject(TEXT("Direction"));

			return;
		}
	}

	// 통과 (약실 탄 소비 -> 탄창에서 다음 탄 장전, 끊긴 재장전이 있으면 버림: 재장전 대신 사격을 고름)
	LastServerShotIndex = ShotIndex;
	LastServerFireTime  = FMath::Max(LastServerFireTime, FireTime);
	ServerFireBudget	= FireBudget - 1.f;

	AmmoComponent->ConsumeChamberedRound();
	ReloadComponent->ClearSavedPosition();

	// 정밀도만큼 흩뜨린 방향으로 판정용 총알 발사, 다른 화면에 화면용 총알·소리 요청 (같은 방향)
	const FVector FinalDirection = ApplyDispersion(BulletDirection, ShotIndex);

	SpawnBullet(ShotOrigin, FinalDirection, true, ShotIndex);
	MulticastFireEffects(ShotOrigin, FinalDirection, ShotIndex, AmmoComponent->IsChambered());	// 쏜 뒤 약실 (방금 다음 탄을 올렸는지)
}

/**
 * 사격 연출 (서버 + 모든 클라이언트)
 *	- 쏜 사람의 화면(IsLocallyControlled)은 쏠 때 이미 모두 처리했으므로 제외 (서버가 직접 조종하는 호스트·AI는 서버 화면이 쏜 사람 화면)
 *	- 화면용 총알: 서버는 판정용 총알이 이미 있으므로 서버도 제외 (방향은 서버가 정밀도까지 적용한 값)
 *	- 총구 튐·사격 애니메이션: 발 번호로 같은 튐, 꺼져 있던 Tick을 켬
 *	- 사격 연출(사격음·총구 화염 등): FXComponent
 */
void ATPSWeapon::MulticastFireEffects_Implementation(FVector_NetQuantize ShotOrigin, FVector_NetQuantizeNormal ShotDirection, int32 ShotIndex, bool bChambered)
{
	const APawn* OwnerPawn = GetOwnerPawn();

	if (OwnerPawn && OwnerPawn->IsLocallyControlled()) return;

	if (!HasAuthority()) SpawnBullet(ShotOrigin, ShotDirection, false, ShotIndex);

	Recoil.AddBarrelKick(RecoilSettings, IsOwnerADS(), GetRecoilScale(), ShotSeed, ShotIndex);

	SetActorTickEnabled(true);

	if (ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(GetOwner())) OwnerCharacter->PlayFireAnimation();

	if (FXComponent) FXComponent->PlayFireEffects(Mesh, MuzzleSocketName, ShotOrigin, GetShellMesh(), bChambered);
}

bool ATPSWeapon::HasReserveAmmo() const
{
	const UTPSInventoryComponent* Inventory = GetOwnerInventory();

	return !Inventory || Inventory->GetAmmo(GetAmmoType()) > 0;		// 가방이 없는 경우: 적 AI -> 무한 탄약
}

UTPSInventoryComponent* ATPSWeapon::GetOwnerInventory() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UTPSInventoryComponent>() : nullptr;
}

/**
 * 탄약 (탄약 아이템의 탄약 조각에서 읽음)
 *	- 조각은 매번 찾음 (조각 수가 적어 비용이 작고, 저장해 두지 않으므로 초기화 순서와 무관)
 */
const UTPSAmmoFragment* ATPSWeapon::GetAmmoFragment() const
{
	return AmmoItem ? AmmoItem->FindFragment<UTPSAmmoFragment>() : nullptr;
}

ETPSAmmoType ATPSWeapon::GetAmmoType() const
{
	const UTPSAmmoFragment* Ammo = GetAmmoFragment();

	return Ammo ? Ammo->Caliber : ETPSAmmoType::None;
}

float ATPSWeapon::GetMuzzleVelocity() const
{
	const UTPSAmmoFragment* Ammo = GetAmmoFragment();

	return Ammo ? Ammo->MuzzleVelocity * MuzzleVelocityScale : 0.f;
}

UStaticMesh* ATPSWeapon::GetShellMesh() const
{
	const UTPSAmmoFragment* Ammo = GetAmmoFragment();

	return Ammo ? Ammo->ShellMesh.Get() : nullptr;
}

UStaticMesh* ATPSWeapon::GetRoundMesh() const
{
	const UTPSAmmoFragment* Ammo = GetAmmoFragment();

	return Ammo ? Ammo->RoundMesh.Get() : nullptr;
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

FTransform ATPSWeapon::GetHandguardGripTransform() const
{
	return Mesh->DoesSocketExist(HandguardGripSocketName) ? Mesh->GetSocketTransform(HandguardGripSocketName) : GetActorTransform();
}

// 재장전 손 위치 (소켓이 없으면 false)
bool ATPSWeapon::GetMagazineGripTransform(FTransform& OutTransform) const
{
	if (!Mesh->DoesSocketExist(MagazineGripSocketName)) return false;

	OutTransform = Mesh->GetSocketTransform(MagazineGripSocketName);

	return true;
}

bool ATPSWeapon::GetBoltGripTransform(FTransform& OutTransform) const
{
	if (!Mesh->DoesSocketExist(BoltGripSocketName)) return false;

	OutTransform = Mesh->GetSocketTransform(BoltGripSocketName);

	return true;
}

/**
 * 월드 위치·회전 -> 그 소켓의 부모 뼈 기준 값 (왼손 측정 표시용)
 *	- 소켓의 부모 뼈를 찾아 그 뼈의 월드 변환 기준으로 바꿈 = 소켓 Details에 넣으면 소켓이 WorldTransform에 오는 값
 *	- 'GetSocketTransform(뼈 이름)': 소켓이 아닌 뼈 이름도 받아 그 뼈의 월드 변환을 줌
 */
bool ATPSWeapon::GetSocketRelativeTransform(FName SocketName, const FTransform& WorldTransform, FTransform& OutRelative) const
{
	const USkeletalMeshSocket* Socket = Mesh->GetSocketByName(SocketName);

	if (!Socket) return false;

	OutRelative = WorldTransform.GetRelativeTransform(Mesh->GetSocketTransform(Socket->BoneName));

	return true;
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

	// 총구 속도는 무기(배율) x 탄약(기준), 공기저항은 탄약 -> 무기·탄약 조합마다 영점 각도가 맞게 나옴
	const UTPSAmmoFragment* Ammo	 = GetAmmoFragment();
	const float				Velocity = GetMuzzleVelocity();

	if (!Ammo || Distance <= KINDA_SMALL_NUMBER || Velocity <= 0.f || ZeroDistance <= 0.f) return AimPoint;

	// 비행 시간은 탄약이 계산 (공기저항은 탄의 성질, 시작 속도는 무기가 넘김)
	const float FlightTime = Ammo->GetFlightTime(Velocity, ZeroDistance);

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
	return GetBarrelAimPointFrom(GetMuzzleLocation(), AimPoint, Recoil.GetBarrelKick());
}

/**
 * 출발점에서 총신이 겨눌 점 (상체 보정, 서버의 기대 방향 공용)
 *	- 조준점에 영점을 적용한 뒤, 출발점 -> 그 점 방향을 총구 튐 각도만큼 돌림 (좌우 = 월드 위 축, 위아래 = 그 방향의 옆 축, + 위 / + 오른쪽)
 *	- 총구가 실제로 이 점을 향하고 탄도 총신 방향이므로, 총구 튐이 화면과 탄착에 똑같이 나타남
 *	- 튐은 호출하는 쪽이 넘김 (상체 보정 = 지금 반동, 서버 검증 = 쏜 순간의 검증 전용 반동)
 */
FVector ATPSWeapon::GetBarrelAimPointFrom(const FVector& Origin, const FVector& AimPoint, const FVector2D& BarrelKick) const
{
	const FVector ToTarget = GetZeroedAimPoint(Origin, AimPoint) - Origin;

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
 *	- 조준선은 HandleShot이 되감기 구간의 상태 기록과 지금 조준에서 하나씩 넘김
 */
FVector ATPSWeapon::GetExpectedShotDirection(const FVector& ShotOrigin, const FVector& ShotDirection, const FVector& ViewLocation, const FVector& ViewDirection, const FVector2D& BarrelKick) const
{
	const FVector W		= ViewLocation - ShotOrigin;
	const double  B		= FVector::DotProduct(ViewDirection, ShotDirection);
	const double  D		= FVector::DotProduct(ViewDirection, W);
	const double  E		= FVector::DotProduct(ShotDirection, W);
	const double  Denom = 1.0 - B * B;

	// 깊이 범위: 총구보다 50cm 앞 ~ 사거리
	const double MinDepth = FMath::Max((ShotOrigin - ViewLocation) | ViewDirection, 0.0) + 50.0;
	const double MaxDepth = FMath::Max(static_cast<double>(AimComponent->GetAimRange()), MinDepth);
	const double Closest  = Denom > KINDA_SMALL_NUMBER ? (B * E - D) / Denom : MaxDepth;

	const FVector NearPoint = ViewLocation + ViewDirection * FMath::Clamp(Closest, MinDepth, MaxDepth);
	const FVector FarPoint	= ViewLocation + ViewDirection * MaxDepth;
	const FVector NearDir	= (GetBarrelAimPointFrom(ShotOrigin, NearPoint, BarrelKick) - ShotOrigin).GetSafeNormal();
	const FVector FarDir	= (GetBarrelAimPointFrom(ShotOrigin, FarPoint, BarrelKick) - ShotOrigin).GetSafeNormal();

	return FVector::DotProduct(NearDir, ShotDirection) >= FVector::DotProduct(FarDir, ShotDirection) ? NearDir : FarDir;
}

/**
 * 기대 방향과의 허용 각도 (서버 검증, 상태 기록마다 호출)
 *	- 기본: 조준 ShotAngleToleranceADS / 비조준 ShotAngleToleranceHip
 *	- + 쏜 순간의 총구 튐 크기 (검증 전용 반동, 쏜 시각 간격으로 재현)
 *	- + 비조준만: 그 상태의 조준 회전 속도 x ShotAngleTurnLagTimeHip (상체가 카메라를 늦게 따라와 빠르게 돌면 총신이 뒤처짐)
 *	  (도착 시간 차이는 되감기가 맡으므로 조준에는 회전 허용치가 없음)
 */
float ATPSWeapon::GetShotAngleTolerance(float AimTurnSpeed, float RecoilDeviation) const
{
	const bool bADS		 = IsOwnerADS();
	float	   Tolerance = (bADS ? ShotAngleToleranceADS : ShotAngleToleranceHip) + RecoilDeviation;

	if (!bADS) Tolerance += AimTurnSpeed * ShotAngleTurnLagTimeHip;

	return Tolerance;
}

/**
 * 사격 경로가 막혔는지 (서버 검증, 총구를 벽 너머로 내민 사격)
 *	- 손 위치 = 출발점(총구)에서 사격 방향 반대로 손잡이 -> 총구 거리만큼 (서버 캐릭터 자세와 무관한 추정)
 *	- 몸 위치 = 쏜 순간의 캐릭터 위치 (되감기 기록, 서버의 지금 위치는 지연만큼 어긋날 수 있음)
 *	- 1. 몸 중심(손 높이) -> 손, 2. 손 -> 총구 중 하나라도 막히면 막힘
 *	- 다른 캐릭터는 장애물로 보지 않음 (쏘는 쪽 총구 가림 검사와 같음)
 */
bool ATPSWeapon::IsShotPathBlocked(const FVector& BodyLocation, const FVector& ShotOrigin, const FVector& ShotDirection) const
{
	UWorld* World = GetWorld();

	if (!World) return false;

	const FCollisionQueryParams Params = MakeTraceParams(TEXT("TPSServerShotPathTrace"));

	const FVector Hand = ShotOrigin - ShotDirection * BarrelLength;
	const FVector Body(BodyLocation.X, BodyLocation.Y, Hand.Z);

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
 *	- 무기가 정하는 것: 출발점, 초기 속도(방향 x 실제 총구 속도), 쏜 사람, 발 번호, 판정용 여부, 이 화면이 쏜 사람의 화면인지
 *	- 탄약 조각이 정하는 것: 피해량, 공기저항, 예광탄·지나가는 소리·피탄 (탄도 서브시스템이 이 화면에 맞게 고름)
 *	- bAuthoritative: 서버 판정용(데미지) / 화면용(데미지 없음)
 */
void ATPSWeapon::SpawnBullet(const FVector& Origin, const FVector& Direction, bool bAuthoritative, int32 ShotIndex)
{
	UTPSBulletBallisticsSubsystem* Ballistics = GetWorld()->GetSubsystem<UTPSBulletBallisticsSubsystem>();
	const UTPSAmmoFragment*		   Ammo		  = GetAmmoFragment();

	if (!Ballistics || !Ammo) return;

	APawn*			 OwnerPawn = GetOwnerPawn();
	FTPSBulletLaunch Launch;

	Launch.Origin				= Origin;
	Launch.Velocity				= Direction * GetMuzzleVelocity();
	Launch.Shooter				= OwnerPawn;
	Launch.DamageCauser			= this;
	Launch.InstigatorController = OwnerPawn ? OwnerPawn->GetController() : nullptr;
	Launch.ShotIndex			= ShotIndex;
	Launch.MaxLifetime			= BulletLifetime;
	Launch.bShooterIsPlayer		= OwnerPawn && OwnerPawn->IsPlayerControlled();
	Launch.bAuthoritative		= bAuthoritative;
	Launch.bShooterView			= GetLocalPlayerController() != nullptr;
	Launch.bDrawDebug			= bDrawDebugTrace;

	Ballistics->FireBullet(*Ammo, Launch);
}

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

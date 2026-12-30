// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/TPSWeaponAimComponent.h"
#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Item/Weapon/Feed/TPSWeaponAmmoComponent.h"
#include "Item/Weapon/Presentation/TPSWeaponFXComponent.h"
#include "Item/Ammo/TPSAmmoFragment.h"
#include "Bullet/TPSBulletBallisticsSubsystem.h"
#include "Character/TPSCharacterBase.h"
#include "Character/Player/TPSPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

UTPSWeaponFireComponent::UTPSWeaponFireComponent()
{
	// 발사 요청을 애니메이션이 끝난 뒤 처리 (같은 프레임의 최종 총신 자세로 사격 방향 측정)
	//	- 'TG_PostUpdateWork'	: 캐릭터 메시 애니메이션과 손에 붙은 무기 위치 갱신이 모두 끝난 뒤
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup	  = TG_PostUpdateWork;

	// 사격 상태 복제 (무기 액터와 같은 채널 -> 처리한 발 번호가 탄약 컴포넌트의 총 상태와 같은 갱신에 함께 도착해 예측이 맞춰짐)
	SetIsReplicatedByDefault(true);

	// 조정간 기본값 (안전 -> 연사 -> 단발 -> 점사, 무기 BP에서 무기별로 수정, 점사 레버 각도는 임시)
	FireModes =
	{
		FTPSFireModeSetting(ETPSFireMode::Safe,	 0.f),
		FTPSFireModeSetting(ETPSFireMode::Auto,	 12.f),
		FTPSFireModeSetting(ETPSFireMode::Semi,	 24.f),
		FTPSFireModeSetting(ETPSFireMode::Burst, 36.f)
	};
}

void UTPSWeaponFireComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(UTPSWeaponFireComponent, LastProcessedShotIndex, COND_OwnerOnly);	// 처리한 발 번호는 본인에게만 (예측 탄 수, 총 상태는 탄약 컴포넌트)
	DOREPLIFETIME_CONDITION(UTPSWeaponFireComponent, ShotSeed, COND_InitialOnly);				// 사격 시드는 처음 한 번만
	DOREPLIFETIME(UTPSWeaponFireComponent, FireMode);											// 사격 모드는 모두에게 보냄 (레버 각도)
}

void UTPSWeaponFireComponent::BeginPlay()
{
	Super::BeginPlay();

	// 발사 간격
	//	- 'FMath::Max(..., 1.f)'	: 실수로 0을 넣었을 때 0으로 나누는 오류 방지
	TimeBetweenShots = 60.f / FMath::Max(RoundPerMinute, 1.f);

	// 손잡이 -> 총구 거리 (메시 안의 고정 거리라 자세와 무관)
	if (const ATPSWeapon* Weapon = GetWeapon()) BarrelLength = static_cast<float>(FVector::Dist(Weapon->GetMuzzleLocation(), Weapon->GetActorLocation()));

	// 서버에서만: 사격 시드를 정함 (복제로 모든 화면에 같은 값, 처음 탄 상태는 탄약 컴포넌트)
	if (GetOwnerRole() == ROLE_Authority)
	{
		ShotSeed = FMath::Rand();

		ShotValidator.Reset(ValidationSettings);
	}
}

void UTPSWeaponFireComponent::TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaSeconds, TickType, ThisTickFunction);

	// 반동 (총구 튐은 모든 화면, 조준 이동은 이 컴퓨터가 조종하는 플레이어만)
	//	- 상체가 따라오는 빠르기는 주인 캐릭터 값 (마네킹 ABP와 같은 값), 주인이 없으면 0 (따라올 상체 없음)
	const ATPSCharacterBase* OwnerCharacter  = GetOwnerCharacter();
	const float				 BodyFollowSpeed = OwnerCharacter ? OwnerCharacter->GetAimFollowSpeed() : 0.f;
	APlayerController*		 PC				 = GetLocalPlayerController();
	const FRotator			 ControlRotation = PC ? PC->GetControlRotation() : FRotator::ZeroRotator;
	const FRotator			 CameraDelta	 = Recoil.Update(RecoilSettings, DeltaSeconds, BodyFollowSpeed, PC ? &ControlRotation : nullptr);

	if (PC && !CameraDelta.IsNearlyZero()) PC->SetControlRotation(ControlRotation + CameraDelta);

	UpdateTrigger();

	// 할 일이 없으면 Tick을 끔 (방아쇠를 당기거나(StartFire) 다른 화면의 총구 튐(MulticastFireEffects)이 오면 다시 켬)
	if (!bTriggerHeld && OwedShots <= 0 && Recoil.IsAtRest()) SetComponentTickEnabled(false);
}


//======================================================================
// 서버 기록과 예측 (발 번호, 서버 검증)
//======================================================================

// 주인 변경 (서버, 무기의 SetOwner가 호출): 새 주인의 발 번호는 0부터, 시계도 새 주인 것이므로 서버 기록을 처음으로
void UTPSWeaponFireComponent::ResetServerShotRecords()
{
	LastProcessedShotIndex = -1;

	ShotValidator.Reset(ValidationSettings);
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
int32 UTPSWeaponFireComponent::GetPendingShots() const
{
	if (GetOwnerRole() == ROLE_Authority) return 0;

	return FMath::Max(LocalShotIndex - 1 - LastProcessedShotIndex, 0);
}


//======================================================================
// 사격 모드 (조정간)
//======================================================================

/**
 * 장착 (서버): 사격 모드가 안전이면 기본 모드로
 *	- 안전 = 생성 직후·바닥에서 주운 무기 -> 기본 모드, 이미 고른 모드가 있으면(등에 맸다가 다시 듦) 그대로
 *	- 기본 모드가 이 무기에 없으면 안전이 아닌 첫 모드, 그것도 없으면 안전
 */
void UTPSWeaponFireComponent::OnEquipped()
{
	if (GetOwnerRole() != ROLE_Authority || FireMode != ETPSFireMode::Safe) return;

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

// 손에서 떠남 (모든 화면): 방아쇠를 누른 채 넣어도 다시 꺼냈을 때 저절로 쏘지 않게 (다시 눌러야 쏨)
void UTPSWeaponFireComponent::OnUnequipped()
{
	bTriggerHeld = false;
	StanceShots  = 0;

	CancelFire();
}

// 떨어뜨림 (서버): 바닥의 무기는 안전으로 (줍기 단계에서 호출)
void UTPSWeaponFireComponent::OnDropped()
{
	if (GetOwnerRole() == ROLE_Authority) FireMode = ETPSFireMode::Safe;
}

/**
 * 사격 모드 변경 (서버, 캐릭터의 ServerCycleFireMode가 호출)
 *	- 모드 목록 순서(= 레버 순서)대로 다음 모드, 끝이면 처음으로, 안전은 건너뜀
 *	- 안전 상태(장착 전·바닥)에서는 바꾸지 않음
 *	- 바뀌면 OnRep_FireMode를 서버에서도 직접 호출 (복제 알림은 클라이언트에서만 불림 -> 리슨 서버 호스트의 조정간 소리)
 */
void UTPSWeaponFireComponent::CycleFireModeOnServer()
{
	if (GetOwnerRole() != ROLE_Authority || FireMode == ETPSFireMode::Safe) return;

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
void UTPSWeaponFireComponent::OnRep_FireMode(ETPSFireMode OldMode)
{
	if (OldMode == ETPSFireMode::Safe || FireMode == ETPSFireMode::Safe) return;

	const ATPSWeapon*			 Weapon		 = GetWeapon();
	const UTPSWeaponFXComponent* FXComponent = Weapon ? Weapon->GetFXComponent() : nullptr;

	if (FXComponent) FXComponent->PlayFireModeSwitch(Weapon->GetActorLocation());
}

float UTPSWeaponFireComponent::GetFireModeAngle(ETPSFireMode Mode) const
{
	for (const FTPSFireModeSetting& Setting : FireModes)
	{
		if (Setting.Mode == Mode) return Setting.SelectorAngle;
	}

	return 0.f;
}

bool UTPSWeaponFireComponent::HasFireMode(ETPSFireMode Mode) const
{
	return FireModes.ContainsByPredicate([Mode](const FTPSFireModeSetting& Setting) { return Setting.Mode == Mode; });
}


//======================================================================
// 방아쇠 (쏘는 쪽: 언제 몇 발을 쏠지)
//======================================================================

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
void UTPSWeaponFireComponent::StartFire()
{
	const ATPSWeapon* Weapon = GetWeapon();

	if (!Weapon || FireMode == ETPSFireMode::Safe) return;

	const float		   Now			  = static_cast<float>(GetWorld()->GetTimeSeconds());
	ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();
	const bool		   bCanFire		  = OwnerCharacter && OwnerCharacter->CanFireNow();

	bTriggerHeld = true;

	// 방아쇠를 누르고 있는 동안 Tick으로 발사 처리 (쏠 탄이 없어도 켬: 누른 채 재장전이 끝나면 이어서 사격)
	SetComponentTickEnabled(true);

	// 이전 누름의 보장한 발이 아직 남았으면 이번 누름은 새로 세지 않음 (진행 중인 점사는 끝까지, 다시 당겨도 발 수가 늘지 않음)
	if (OwedShots > 0) return;

	ShotsThisPress = 0;

	// 쏠 탄이 없으면(약실이 비었거나 탄창 없음) 빈 격발
	if (!Weapon->GetAmmoComponent()->CanFireRound())
	{
		OwedShots = 0;

		if (bCanFire && Now >= NextShotTime)
		{
			NextShotTime = Now + TimeBetweenShots;

			OwnerCharacter->PlayFireAnimation(true);					// 방아쇠 검지만 (반동 애니메이션 없음)

			if (const UTPSWeaponFXComponent* FXComponent = Weapon->GetFXComponent()) FXComponent->PlayDryFire(Weapon->GetMesh(), Weapon->GetActorLocation());	// 무기 방아쇠 + 빈 격발 소리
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

void UTPSWeaponFireComponent::StopFire()
{
	if (!bTriggerHeld) return;

	bTriggerHeld = false;

	const ATPSWeapon* Weapon = GetWeapon();

	// 놓은 때부터 사격 자세 유지 (이미 더 늦게까지 유지 중이면 그대로, 쏠 탄이 없으면 마지막 발 기준 그대로)
	if (Weapon && Weapon->GetAmmoComponent()->CanFireRound()) FireStanceUntil = FMath::Max(FireStanceUntil, static_cast<float>(GetWorld()->GetTimeSeconds()) + FireStanceHoldTime);
}

/**
 * 이어진 사격의 발 수를 꺼냄 (캐릭터가 사격 자세가 끝나는 순간 호출)
 *	- 사격 자세(방아쇠 누름 / 마지막 발·놓은 때 + FireStanceHoldTime)가 이어지는 동안 쏜 발 수 -> 단발 연타·점사 반복도 이어서 셈
 *	- 꺼내면 0으로 -> 다음 사격은 처음부터 셈
 */
int32 UTPSWeaponFireComponent::ConsumeStanceShots()
{
	const int32 Shots = StanceShots;

	StanceShots = 0;

	return Shots;
}

void UTPSWeaponFireComponent::CancelFire()
{
	OwedShots = 0;
	FireStanceUntil = -1000.f;
}

bool UTPSWeaponFireComponent::WantsFireStance() const
{
	const float		  Now	 = static_cast<float>(GetWorld()->GetTimeSeconds());
	const ATPSWeapon* Weapon = GetWeapon();

	return (bTriggerHeld && Weapon && Weapon->GetAmmoComponent()->CanFireRound()) || OwedShots > 0 || Now < FireStanceUntil;
}

int32 UTPSWeaponFireComponent::GetMaxShotsPerPress() const
{
	switch (FireMode)
	{
	case ETPSFireMode::Semi:  return 1;
	case ETPSFireMode::Burst: return BurstCount;
	case ETPSFireMode::Auto:  return MAX_int32;
	default:				  return 0;	// 안전
	}
}

AController* UTPSWeaponFireComponent::GetOwnerController() const
{
	const ATPSWeapon* Weapon	= GetWeapon();
	const APawn*	  OwnerPawn = Weapon ? Weapon->GetOwnerPawn() : nullptr;

	return OwnerPawn ? OwnerPawn->GetController() : nullptr;
}

/**
 * 방아쇠 처리 (Tick, 이번 프레임 애니메이션이 끝난 뒤)
 *	- 쏠 이유: 방아쇠를 누르고 있거나 보장한 발이 남음
 *	- 막는 것: 탄약 설정 없음(무기 BeginPlay에서 경고)·재장전 중·쏠 탄 없음(약실 빔·탄창 없음), 이번 누름의 발 수 제한(모드), 연사 간격, 무기 준비(사격 가능 + 준비 시간)
 *	- 쏠 탄이 없거나 발 수 제한에 닿으면 보장한 발을 지움 (빈 격발은 누를 때만, 재장전은 캐릭터가 사격 자세가 끝난 뒤 자동으로)
 *	- 무기 준비는 매 프레임 확인 -> 준비가 끝난 프레임에 바로 발사
 *	- 연사 간격: 예정 시각보다 한 프레임 안으로 늦었으면 간격을 이어 붙이고(다음 = 예정 시각 + 간격, 프레임 단위 지연이 쌓이지 않음),
 *	  그보다 늦었으면(다시 누름·준비 대기·총구 막힘 등으로 쉬었다 쏨) 지금 + 간격 -> 두 발 사이가 발사 간격보다 크게 줄지 않음
 */
void UTPSWeaponFireComponent::UpdateTrigger()
{
	if (!bTriggerHeld && OwedShots <= 0) return;

	const ATPSWeapon* Weapon = GetWeapon();

	if (!Weapon || !Weapon->GetAmmoFragment() || !GetOwnerController() || Weapon->GetReloadComponent()->IsReloading()) return;

	if (!Weapon->GetAmmoComponent()->CanFireRound() || ShotsThisPress >= GetMaxShotsPerPress())
	{
		OwedShots = 0;

		return;
	}

	const float Now = static_cast<float>(GetWorld()->GetTimeSeconds());

	if (Now < NextShotTime) return;

	const ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!OwnerCharacter || !OwnerCharacter->IsWeaponReady()) return;

	// 총구가 장애물에 너무 가까우면 쏘지 않음
	//	- 방아쇠를 누르고 있으면 대기 (벗어나면 바로 발사)
	//	- 놓았으면 보장한 발을 취소 (한참 뒤 벗어났을 때 저절로 나가지 않게)
	if (!PerformLocalFire())
	{
		if (!bTriggerHeld) OwedShots = 0;

		return;
	}

	const bool bOnSchedule = Now - NextShotTime < GetWorld()->GetDeltaSeconds();	// 예정 시각보다 늦은 정도가 한 프레임 미만

	NextShotTime	= bOnSchedule ? NextShotTime + TimeBetweenShots : Now + TimeBetweenShots;
	FireStanceUntil = Now + FireStanceHoldTime;
	OwedShots		= FMath::Max(OwedShots - 1, 0);

	++ShotsThisPress;
	++StanceShots;
}


//======================================================================
// 발사 (방향 측정 -> 서버 -> 판정용 총알 -> 다른 화면)
//======================================================================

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
bool UTPSWeaponFireComponent::PerformLocalFire()
{
	ATPSWeapon*		   Weapon		  = GetWeapon();
	ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!Weapon || !OwnerCharacter) return false;

	FVector BlockPoint;
	FVector BlockNormal;

	if (Weapon->GetAimComponent()->GetMuzzleBlockState(BlockPoint, BlockNormal) == ETPSMuzzleBlockState::TooClose) return false;

	FVector ShotOrigin;
	FVector ShotDirection;

	Weapon->GetShotOriginAndDirection(ShotOrigin, ShotDirection);

	// 쏜 시각을 기록 (서버 검증의 쏜 시각)
	LastLocalFireTime = static_cast<float>(GetWorld()->GetTimeSeconds());

	const int32 ShotIndex = LocalShotIndex++;

	OwnerCharacter->ServerFireWeapon(Weapon, ShotOrigin, ShotDirection, ShotIndex, LastLocalFireTime);

	if (GetOwnerRole() != ROLE_Authority) SpawnBullet(ShotOrigin, ApplyDispersion(ShotDirection, ShotIndex), false, ShotIndex);

	if (GetLocalPlayerController())
	{
		Recoil.AddShooterShot(RecoilSettings, GetOwnerAimStage(), GetRecoilScale(), ShotSeed, ShotIndex);
	}
	else
	{
		Recoil.AddBarrelKick(RecoilSettings, GetOwnerAimStage(), GetRecoilScale(), ShotSeed, ShotIndex);
	}

	OwnerCharacter->PlayFireAnimation();

	// 쏜 뒤 약실 = 예측 값 (클라이언트: 서버가 아직 처리하지 않은 이번 발까지 반영, 호스트·AI: 방금 처리한 서버 값)
	if (UTPSWeaponFXComponent* FXComponent = Weapon->GetFXComponent())
	{
		FXComponent->PlayFireEffects(Weapon->GetMesh(), Weapon->GetMuzzleSocketName(), ShotOrigin, Weapon->GetShellMesh(), Weapon->GetAmmoComponent()->IsChambered());

		// 화면 흔들림 (쏜 사람 화면만, 프리룩에서 화면 반동을 꺼 두었으면 생략)
		const ATPSPlayerCharacter* Player = Cast<ATPSPlayerCharacter>(OwnerCharacter);

		if (Player && Player->HasViewRecoil()) FXComponent->PlayFireCameraShake(GetLocalPlayerController(), IsOwnerADS());
	}

	return true;
}

/**
 * 발사 요청 처리 (서버, 캐릭터의 ServerFireWeapon이 호출)
 *	- 받기: 처리한 발 번호 기록, 손에 들고 있지 않음·재장전 중·쏠 탄 없음이면 무시
 *	- 검증: FTPSWeaponShotValidator (발 번호·연사 속도·출발점·큰 각도, 원격 플레이어는 되감기로 준비 시간·경로·기대 방향)
 *	- 통과하면 약실 탄 소비, 정밀도만큼 흩뜨린 방향으로 판정용 총알 발사, 다른 화면에도 같은 방향 전달
 *	- 명중·데미지는 총알이 날아가면서 UTPSBulletBallisticsSubsystem이 처리
 */
void UTPSWeaponFireComponent::HandleShot(const FVector& ShotOrigin, const FVector& ShotDirection, int32 ShotIndex, float ClientTime)
{
	// 처리한 발 번호 기록 (통과·거부 모두, 쏜 사람의 예측 탄 수가 이 발까지 서버 결과로 맞춰짐)
	LastProcessedShotIndex = FMath::Max(LastProcessedShotIndex, ShotIndex);

	ATPSWeapon*				 Weapon			= GetWeapon();
	const ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!Weapon || !OwnerCharacter || OwnerCharacter->GetWeapon() != Weapon)						return;
	if (Weapon->GetReloadComponent()->IsReloading() || !Weapon->GetAmmoComponent()->CanFireRound()) return;
	if (!ShotValidator.Validate(*this, ShotOrigin, ShotDirection, ShotIndex, ClientTime))			return;

	// 통과 (약실 탄 소비 -> 탄창에서 다음 탄 장전)
	Weapon->GetAmmoComponent()->ConsumeChamberedRound();

	// 정밀도만큼 흩뜨린 방향으로 판정용 총알 발사, 다른 화면에 화면용 총알·소리 요청 (같은 방향)
	const FVector FinalDirection = ApplyDispersion(ShotDirection.GetSafeNormal(), ShotIndex);

	SpawnBullet(ShotOrigin, FinalDirection, true, ShotIndex);
	MulticastFireEffects(ShotOrigin, FinalDirection, ShotIndex, Weapon->GetAmmoComponent()->IsChambered());	// 쏜 뒤 약실 (방금 다음 탄을 올렸는지)
}

/**
 * 사격 연출 (서버 + 모든 클라이언트)
 *	- 쏜 사람의 화면(IsLocallyControlled)은 쏠 때 이미 모두 처리했으므로 제외 (서버가 직접 조종하는 호스트·AI는 서버 화면이 쏜 사람 화면)
 *	- 화면용 총알: 서버는 판정용 총알이 이미 있으므로 서버도 제외 (방향은 서버가 정밀도까지 적용한 값)
 *	- 총구 튐·사격 애니메이션: 발 번호로 같은 튐, 꺼져 있던 Tick을 켬
 *	- 사격 연출(사격음·총구 화염 등): FXComponent
 */
void UTPSWeaponFireComponent::MulticastFireEffects_Implementation(FVector_NetQuantize ShotOrigin, FVector_NetQuantizeNormal ShotDirection, int32 ShotIndex, bool bChambered)
{
	const ATPSWeapon* Weapon = GetWeapon();

	if (!Weapon) return;

	const APawn* OwnerPawn = Weapon->GetOwnerPawn();

	if (OwnerPawn && OwnerPawn->IsLocallyControlled()) return;

	if (GetOwnerRole() != ROLE_Authority) SpawnBullet(ShotOrigin, ShotDirection, false, ShotIndex);

	Recoil.AddBarrelKick(RecoilSettings, GetOwnerAimStage(), GetRecoilScale(), ShotSeed, ShotIndex);

	SetComponentTickEnabled(true);

	if (ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter()) OwnerCharacter->PlayFireAnimation();

	if (UTPSWeaponFXComponent* FXComponent = Weapon->GetFXComponent()) FXComponent->PlayFireEffects(Weapon->GetMesh(), Weapon->GetMuzzleSocketName(), ShotOrigin, Weapon->GetShellMesh(), bChambered);
}

/**
 * 총알 발사 (탄도 서브시스템에 넘김)
 *	- 사격 컴포넌트가 정하는 것	: 출발점, 초기 속도(방향 x 실제 총구 속도), 쏜 사람, 발 번호, 판정용 여부, 이 화면이 쏜 사람의 화면인지
 *	- 탄약 조각이 정하는 것		: 피해량, 공기저항, 예광탄·지나가는 소리·피탄 (탄도 서브시스템이 이 화면에 맞게 고름)
 *	- bAuthoritative			: 서버 판정용(데미지) / 화면용(데미지 없음)
 */
void UTPSWeaponFireComponent::SpawnBullet(const FVector& Origin, const FVector& Direction, bool bAuthoritative, int32 ShotIndex)
{
	UTPSBulletBallisticsSubsystem* Ballistics = GetWorld()->GetSubsystem<UTPSBulletBallisticsSubsystem>();
	ATPSWeapon*					   Weapon	  = GetWeapon();
	const UTPSAmmoFragment*		   Ammo		  = Weapon ? Weapon->GetAmmoFragment() : nullptr;

	if (!Ballistics || !Ammo) return;

	APawn*			 OwnerPawn = Weapon->GetOwnerPawn();
	FTPSBulletLaunch Launch;

	Launch.Origin				= Origin;
	Launch.Velocity				= Direction * GetMuzzleVelocity();
	Launch.Shooter				= OwnerPawn;
	Launch.DamageCauser			= Weapon;
	Launch.InstigatorController = OwnerPawn ? OwnerPawn->GetController() : nullptr;
	Launch.ShotIndex			= ShotIndex;
	Launch.MaxLifetime			= BulletLifetime;
	Launch.bShooterIsPlayer		= OwnerPawn && OwnerPawn->IsPlayerControlled();
	Launch.bAuthoritative		= bAuthoritative;
	Launch.bShooterView			= GetLocalPlayerController() != nullptr;
	Launch.bDrawDebug			= bDrawDebugTrace;

	Ballistics->FireBullet(*Ammo, Launch);
}


//======================================================================
// 탄도 (총구 속도, 영점, 정밀도)
//======================================================================

float UTPSWeaponFireComponent::GetMuzzleVelocity() const
{
	const ATPSWeapon* Weapon = GetWeapon();
	const UTPSAmmoFragment* Ammo = Weapon ? Weapon->GetAmmoFragment() : nullptr;

	return Ammo ? Ammo->MuzzleVelocity * MuzzleVelocityScale : 0.f;
}

/**
 * 영점 각도의 tan
 *	- 영점 거리까지 비행 시간: 공기저항으로 속도가 거리에 따라 v0 x e^(-kx)로 줄어듦 -> t = (e^(kD) - 1) / (k x v0)
 *	- 영점 거리에서의 낙차 = 1/2 x 중력 x t^2 -> 들어 올릴 각도의 tan = 낙차 / 영점 거리
 */
float UTPSWeaponFireComponent::GetZeroTangent() const
{
	// 총구 속도는 무기(배율) x 탄약(기준), 공기저항은 탄약 -> 무기·탄약 조합마다 영점 각도가 맞게 나옴
	const ATPSWeapon*		Weapon	 = GetWeapon();
	const UTPSAmmoFragment* Ammo	 = Weapon ? Weapon->GetAmmoFragment() : nullptr;
	const float				Velocity = GetMuzzleVelocity();

	if (!Ammo || Velocity <= 0.f || ZeroDistance <= 0.f) return 0.f;

	// 비행 시간은 탄약이 계산 (공기저항은 탄의 성질, 시작 속도는 사격 컴포넌트가 넘김)
	const float FlightTime = Ammo->GetFlightTime(Velocity, ZeroDistance);
	const float Gravity    = FMath::Abs(GetWorld()->GetGravityZ());

	return 0.5f * Gravity * FlightTime * FlightTime / ZeroDistance;
}

/**
 * 영점 적용 조준점
 *	- 출발점 -> 조준점 선에 수직인 위쪽 방향으로 "조준점 거리 x 영점 각도의 tan"만큼 올림 -> 총신이 그 각도만큼 위를 향함
 */
FVector UTPSWeaponFireComponent::GetZeroedAimPoint(const FVector& Origin, const FVector& AimPoint) const
{
	const FVector ToAim    = AimPoint - Origin;
	const float	  Distance = ToAim.Size();

	if (Distance <= KINDA_SMALL_NUMBER) return AimPoint;

	const FVector Direction = ToAim / Distance;
	const FVector Up		= (FVector::UpVector - Direction * FVector::DotProduct(FVector::UpVector, Direction)).GetSafeNormal();

	return AimPoint + Up * (Distance * GetZeroTangent());
}

/**
 * 정조준에서 탄이 총신보다 위로 나가는 각도 (도)
 *	- 실제 총의 조준기 영점 조절: 조준기를 총신에 대해 이 각도만큼 틀어 두어, 가늠쇠로 겨눈 곳에 영점 거리에서 맞게 함
 *	- 각도 = 총구가 조준기보다 낮은 만큼 + 영점 거리까지의 낙차만큼 + 조준기가 총신보다 위를 보는 만큼
 *	- 상체 보정은 총을 이만큼 덜 들고(조준기가 조준선과 나란함 -> 가늠쇠 끝 = 화면 가운데), 탄은 총신에서 이만큼 위로 나감(무기의 GetShotOriginAndDirection)
 *	  -> 탄이 나가는 방향은 다른 조준 단계와 같은 식이므로 서버 검증은 그대로
 */
float UTPSWeaponFireComponent::GetSightElevation() const
{
	const ATPSWeapon* Weapon = GetWeapon();
	FVector			  SightLocation;

	if (!Weapon || ZeroDistance <= 0.f || !Weapon->GetAimComponent()->IsOwnerScoped() || !Weapon->GetSightLocation(SightLocation)) return 0.f;

	const FVector Up		  = Weapon->GetMesh()->GetUpVector();
	const float	  SightHeight = static_cast<float>(FVector::DotProduct(SightLocation - Weapon->GetMuzzleLocation(), Up));
	const float	  SightSlope  = static_cast<float>(FVector::DotProduct(Weapon->GetSightDirection(), Up));	// 총신 기준으로 위를 보는 정도 (아주 작은 각도라 sin = tan)

	return FMath::RadiansToDegrees(FMath::Atan(SightHeight / ZeroDistance + GetZeroTangent() + SightSlope));
}

/**
 * 총신이 겨눌 점 (상체 보정의 목표)
 *	- 출발점 = 지금 총구 (GetBarrelAimPointFrom)
 *	- 정조준은 조준기에 맞춰 둔 각도만큼 총을 덜 듦 (GetSightElevation)
 */
FVector UTPSWeaponFireComponent::GetBarrelAimPoint(const FVector& AimPoint) const
{
	const ATPSWeapon* Weapon = GetWeapon();

	if (!Weapon) return AimPoint;

	FVector2D BarrelKick = Recoil.GetBarrelKick();

	BarrelKick.X -= GetSightElevation();

	return GetBarrelAimPointFrom(Weapon->GetMuzzleLocation(), AimPoint, BarrelKick);
}

/**
 * 출발점에서 총신이 겨눌 점 (상체 보정, 서버의 기대 방향 공용)
 *	- 조준점에 영점을 적용한 뒤, 출발점 -> 그 점 방향을 총구 튐 각도만큼 돌림 (좌우 = 월드 위 축, 위아래 = 그 방향의 옆 축, + 위 / + 오른쪽)
 *	- 총구가 실제로 이 점을 향하고 탄도 총신 방향이므로, 총구 튐이 화면과 탄착에 똑같이 나타남
 *	- 튐은 호출하는 쪽이 넘김 (상체 보정 = 지금 반동, 서버 검증 = 쏜 순간의 검증 전용 반동)
 */
FVector UTPSWeaponFireComponent::GetBarrelAimPointFrom(const FVector& Origin, const FVector& AimPoint, const FVector2D& BarrelKick) const
{
	const FVector ToTarget = GetZeroedAimPoint(Origin, AimPoint) - Origin;

	if (BarrelKick.IsNearlyZero()) return Origin + ToTarget;

	FVector Rotated = ToTarget.RotateAngleAxis(BarrelKick.Y, FVector::UpVector);

	const FVector PitchAxis = FVector::CrossProduct(Rotated, FVector::UpVector).GetSafeNormal();

	if (!PitchAxis.IsNearlyZero()) Rotated = Rotated.RotateAngleAxis(BarrelKick.X, PitchAxis);

	return Origin + Rotated;
}

// 최종 정밀도 (MOA), 추후 탄약 등급·부착물(총열 등) 배율을 여기서 곱함
float UTPSWeaponFireComponent::GetAccuracyMOA() const
{
	return AccuracyMOA;
}

/**
 * 정밀도만큼 흩뜨림
 *	- 원뿔 반각 = 탄착군 지름 각도의 절반 (MOA / 60 / 2 도)
 *	- 난수 = (시드, 발 번호)에 반동과 구분되는 값을 섞음 -> 서버·쏜 사람 화면이 같은 방향
 *	- 'VRandCone': 원뿔 안에서 고르게 고른 방향
 */
FVector UTPSWeaponFireComponent::ApplyDispersion(const FVector& Direction, int32 ShotIndex) const
{
	const float HalfAngle = FMath::DegreesToRadians(GetAccuracyMOA() / 120.f);

	if (HalfAngle <= 0.f) return Direction;

	const uint32		Hash = HashCombine(GetTypeHash(ShotSeed), GetTypeHash(ShotIndex)) ^ 0x4D4F41u;	// 'MOA'
	const FRandomStream Stream(static_cast<int32>(Hash));

	return Stream.VRandCone(Direction, HalfAngle);
}


//======================================================================
// 반동
//======================================================================

// 반동으로 총구가 크로스헤어에서 벗어난 정도 (도)
float UTPSWeaponFireComponent::GetRecoilDeviation() const
{
	return Recoil.GetBarrelKick().Size() + Recoil.GetUnfollowedAimKick();
}

// 주인의 조준 단계 (다른 플레이어에게도 복제됨, AI는 비조준으로 봄)
ETPSAimStage UTPSWeaponFireComponent::GetOwnerAimStage() const
{
	const ATPSPlayerCharacter* Player = Cast<ATPSPlayerCharacter>(GetOwnerCharacter());

	return Player ? Player->GetAimStage() : ETPSAimStage::Hipfire;
}

// 조준 중인지 (정조준 포함)
bool UTPSWeaponFireComponent::IsOwnerADS() const
{
	return GetOwnerAimStage() != ETPSAimStage::Hipfire;
}

/**
 * 반동 배율 (X = 수직, Y = 수평)
 *	- 이동 중: 수평 속도 / MovingFullSpeed (0 ~ 1)만큼 1 -> MovingMultiplier로 (몸이 고정되지 않아 반동이 커짐)
 *	- 부착물: 추후 손잡이 등의 수직·수평 배율을 여기서 곱함
 *	- 다른 화면은 복제된 속도를 쓰므로 아주 조금 다를 수 있음 (화면용 총구 튐만, 판정 영향 없음)
 */
FVector2D UTPSWeaponFireComponent::GetRecoilScale() const
{
	FVector2D		  Scale  = FVector2D::UnitVector;
	const ATPSWeapon* Weapon = GetWeapon();

	if (const APawn* OwnerPawn = Weapon ? Weapon->GetOwnerPawn() : nullptr)
	{
		const float Speed	  = static_cast<float>(OwnerPawn->GetVelocity().Size2D());
		const float MoveAlpha = RecoilSettings.MovingFullSpeed > 0.f ? FMath::Clamp(Speed / RecoilSettings.MovingFullSpeed, 0.f, 1.f) : 0.f;

		Scale *= FMath::Lerp(1.f, RecoilSettings.MovingMultiplier, MoveAlpha);
	}

	return Scale;
}

// 이 컴퓨터가 조종하는 플레이어의 컨트롤러 (AI·다른 사람이 든 무기면 nullptr)
APlayerController* UTPSWeaponFireComponent::GetLocalPlayerController() const
{
	const ATPSWeapon* Weapon	= GetWeapon();
	const APawn*	  OwnerPawn = Weapon ? Weapon->GetOwnerPawn() : nullptr;

	return (OwnerPawn && OwnerPawn->IsLocallyControlled()) ? Cast<APlayerController>(OwnerPawn->GetController()) : nullptr;
}

// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Movement/TPSCharacterMoveStateComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Character/Movement/TPSCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

UTPSCharacterMoveStateComponent::UTPSCharacterMoveStateComponent()
{
	// 갱신은 캐릭터의 Tick이 호출 (컴포넌트 Tick 없음)
	PrimaryComponentTick.bCanEverTick = false;

	// 달리기 의사(bIsSprinting)를 복제하고 서버로 보냄
	SetIsReplicatedByDefault(true);
}

void UTPSCharacterMoveStateComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(UTPSCharacterMoveStateComponent, bIsSprinting, COND_SkipOwner);	// 본인은 이미 로컬에서 적용함
}


//======================================================================
// 갱신
//======================================================================

/**
 * 달리기·앉기 의사를 현재 상태에 맞춤 (본인 화면, Tick)
 *	- 달리기를 먼저 확인 (토글 달리기가 끝났는지가 슬라이딩·앉기 판단에 쓰임)
 */
void UTPSCharacterMoveStateComponent::RefreshMoveState(float DeltaSeconds)
{
	RefreshSprint(DeltaSeconds);
	RefreshSlideInput(DeltaSeconds);
	RefreshCrouch();
	RefreshHighParkour();
}


//======================================================================
// 달리기 (키 입력 -> 의사 -> 서버 전달, 실제로 달리는지는 IsSprintActive)
//======================================================================

/**
 * 달리기 입력
 *	- 달리기 의사(bIsSprinting)를 조준과 같은 방식으로 로컬 적용 + 서버 전달, 실제로 달리는지는 IsSprintActive
 *	- 홀드(bToggleSprint 끔): 누르고 있는 동안
 *	- 토글(켬): 누르면 켜지고 떼어도 유지, 다시 누르거나 앉거나 달릴 조건이 깨지면 끝 (RefreshSprint)
 *	- 벽 등에 막혀 있으면 켜지 않음 (홀드는 벗어나 움직이면 RefreshSprint가 켬, 토글은 다시 눌러야 함)
 */
void UTPSCharacterMoveStateComponent::OnSprintPressed()
{
	bSprintHeld = true;

	// 토글로 달리는 중에 다시 누름
	if (bToggleSprint && bIsSprinting)
	{
		StopSprint();

		return;
	}

	bSprintOverCrouch = true;	// 앉아 있으면, 실제로 달리기 시작할 때 일어섬 (RefreshCrouch)
	SprintBrokenTime  = 0.f;

	if (!IsForwardBlocked()) SetSprinting(true);
}

void UTPSCharacterMoveStateComponent::OnSprintReleased()
{
	bSprintHeld = false;

	if (!bToggleSprint) StopSprint();
}

/**
 * 달리기 의사 갱신 (본인 화면, Tick)
 *	- 홀드: 키를 누르고 있고 막혀 있지 않은 동안 켬 -> 벽에 막히면 꺼지고, 벗어나 움직이면 저절로 다시 달림
 *	- 토글: 막히면 끝, 그 밖에는 아래 조건
 *	- 키를 뗀 상태에서 달릴 조건(앞으로 이동, 조준/사격·동작 아님)이 SprintToggleGraceTime 동안 깨져 있으면 끝
 *	  -> 멈추거나 조준·사격·재장전을 하고 나면 저절로 다시 달리지 않음 (다시 달리려면 다시 누름)
 *	- 키를 누르고 있는 동안은 홀드처럼 끝내지 않음 (앞으로 이동 키보다 먼저 눌러도 무시되지 않게)
 *	- 점프: 앞으로 이동 중이면 공중에서도 조건이 유지되므로 착지 뒤 계속 달림
 */
void UTPSCharacterMoveStateComponent::RefreshSprint(float DeltaSeconds)
{
	UpdateForwardBlocked(DeltaSeconds);

	if (!bToggleSprint)
	{
		const bool bSprint = bSprintHeld && !IsForwardBlocked();

		if (bIsSprinting != bSprint) SetSprinting(bSprint);

		return;
	}

	if (!bIsSprinting) return;

	SprintBrokenTime = (bSprintHeld || WantsSprint()) ? 0.f : SprintBrokenTime + DeltaSeconds;

	if (SprintBrokenTime > SprintToggleGraceTime || IsForwardBlocked()) StopSprint();
}

/**
 * 앞으로 가려는데 걷기 속도도 나오지 않은 시간 (벽을 밀고 있음)
 *	- 기준: 걷기 최고 속도의 비율, 달리는 중에도 같음 (달리기 속도를 기준으로 하면 달리기를 풀자마자 기준이 낮아져 다시 켜짐)
 *	  앉기·조준처럼 걷기보다 느린 이동은 그 최고 속도를 기준으로
 *	- 0.95가 최대: 더 올리면 달리기가 풀린 뒤 걷기 최고 속도로도 기준을 넘지 못해 다시 달리지 못함
 *	- 공중: 바꾸지 않음 (벽 앞에서 점프했다가 착지해도 그대로) / 파쿠르: 처음부터 다시 셈 (끝나는 순간 속도가 0이므로)
 */
void UTPSCharacterMoveStateComponent::UpdateForwardBlocked(float DeltaSeconds)
{
	constexpr float BlockedRatio = 0.95f;

	const UTPSCharacterMovementComponent* MoveComp = GetOwnerCharacter()->GetCharacterMovement<UTPSCharacterMovementComponent>();

	if (MoveComp->IsFalling()) return;

	const float MinSpeed = FMath::Min(MoveComp->GetMaxSpeed(), DefaultWalkSpeed) * BlockedRatio;
	const bool	bBlocked = IsMovingForward() && !MoveComp->IsParkouring() && MoveComp->Velocity.Size2D() < MinSpeed;

	ForwardBlockedTime = bBlocked ? ForwardBlockedTime + DeltaSeconds : 0.f;
}

// 정지에서 출발하거나 반대로 돌 때도 잠깐 느려지므로(최대 약 0.27초) 이 시간 이상 이어져야 막힌 것
bool UTPSCharacterMoveStateComponent::IsForwardBlocked() const
{
	constexpr float BlockedDelay = 0.35f;

	return ForwardBlockedTime >= BlockedDelay;
}

void UTPSCharacterMoveStateComponent::StopSprint()
{
	bSprintOverCrouch = false;

	if (bIsSprinting) SetSprinting(false);
}

void UTPSCharacterMoveStateComponent::SetSprinting(bool bSprinting)
{
	bIsSprinting = bSprinting;

	if (!GetOwner()->HasAuthority()) ServerSetSprinting(bSprinting);
}

void UTPSCharacterMoveStateComponent::ServerSetSprinting_Implementation(bool bSprinting)
{
	bIsSprinting = bSprinting;
}

// 실제로 달리는 중인지 (UpdateMoveSpeed, 플레이어 캐릭터의 GetMoveState가 사용): 달릴 조건 + 앉아 있지 않음
bool UTPSCharacterMoveStateComponent::IsSprintActive() const
{
	return WantsSprint() && !GetOwnerCharacter()->IsCrouched();
}

/**
 * 달릴 조건이 갖춰졌는지 (IsSprintActive, RefreshCrouch가 사용)
 *	- 조준/사격 키를 누르고 있으면 달리기가 양보 -> 키를 누르는 순간 Default 상태가 되어 규칙상 조준/사격 가능 (캐릭터의 HasCombatInput)
 *	- 상체 동작(재장전 등) 중에는 달리지 않음 (동작이 달리기보다 우선)
 */
bool UTPSCharacterMoveStateComponent::WantsSprint() const
{
	const ATPSCharacterBase* Character = GetOwnerCharacter();

	return bIsSprinting && !Character->HasCombatInput() && Character->GetActionState() == ETPSActionState::None && IsMovingForward();
}

/**
 * 이동 입력 방향이 캐릭터 정면 기준인지 검사
 *	- 'GetCurrentAcceleration'	: 지금 들어온 이동 입력 방향 (서버도 클라이언트 이동 정보로 알고 있음)
 *	- 두 방향의 내적(Dot) = cos(사이 각), cos 값이 클 수록 각도가 작음
 */
bool UTPSCharacterMoveStateComponent::IsMovingForward() const
{
	const ATPSCharacterBase* Character = GetOwnerCharacter();
	const FVector			 InputDir  = Character->GetCharacterMovement()->GetCurrentAcceleration().GetSafeNormal2D();

	if (InputDir.IsNearlyZero()) return false;

	const float CosAngle = FVector::DotProduct(InputDir, Character->GetActorForwardVector().GetSafeNormal2D());

	return CosAngle >= FMath::Cos(FMath::DegreesToRadians(SprintMaxAngle));
}


//======================================================================
// 앉기·점프 (키 입력 -> 의사 -> 엔진 이동 컴포넌트에 요청)
//======================================================================

/**
 * 앉기 입력 (앉기 의사만 바꾸고, 실제 앉기 요청은 RefreshCrouch가 정함)
 *	- 토글(bToggleCrouch 켬): 누를 때마다 반대로, 공중에서는 무시, 천장에 막혀 있으면 일어서지 않고 앉은 채 유지
 *	- 홀드(끔): 누르고 있는 동안 앉음, 천장 아래에서 떼면 표시하고 빠져나올 때 일어섬 (키를 놓은 상태이므로 계속 앉아 있지 않게)
 *	- 슬라이딩 조건이 갖춰졌으면 슬라이딩을 요청하고 앉기 의사도 켬 (끝나면 앉아 있음)
 *	  두 번 누르기 방식(bDoubleTapSlide): 첫 입력은 기다리기만 하고 계속 달림, 시간 안에 다시 누르면 슬라이딩 / 지나면 앉음 (RefreshSlideInput)
 *	- 토글은 슬라이딩 중에 누른 키를 무시 (끝난 뒤 일어서지 않게)
 */
void UTPSCharacterMoveStateComponent::OnCrouchPressed()
{
	bCrouchHeld = true;

	UTPSCharacterMovementComponent* MoveComp = GetOwnerCharacter()->GetCharacterMovement<UTPSCharacterMovementComponent>();

	if (bToggleCrouch && (MoveComp->IsFalling() || MoveComp->WantsToSlide() || MoveComp->IsParkouring())) return;

	if (CanStartSlide())
	{
		if (bDoubleTapSlide && SlideTapTimeLeft <= 0.f)
		{
			SlideTapTimeLeft = SlideDoubleTapTime;

			return;
		}

		MoveComp->RequestSlide();
	}

	ApplyCrouchInput();
}

// 앉기 의사 바꾸기 (앉기 키, 두 번째 입력이 없이 기다리는 시간이 끝났을 때)
void UTPSCharacterMoveStateComponent::ApplyCrouchInput()
{
	SlideTapTimeLeft  = 0.f;
	bSprintOverCrouch = false;	// 달리는 중이면 앉기가 우선 (나중에 누른 쪽)

	if (bToggleSprint) StopSprint();	// 토글 달리기는 앉으면 끝 (일어서도 저절로 달리지 않음)

	if		(!bToggleCrouch || !bCrouchWanted) bCrouchWanted = true;
	else if (TryStandUp())					   bCrouchWanted = false;
}

void UTPSCharacterMoveStateComponent::OnCrouchReleased()
{
	bCrouchHeld = false;

	if (bToggleCrouch) return;

	bCrouchWanted = false;

	TryStandUp();	// 막혀 있으면 표시
}

/**
 * 점프 입력: 앉아 있으면 일어서면서 바로 점프 (천장에 막혀 있으면 표시만)
 *	- 토글: 앉기를 끝냄 (착지해도 서 있음) / 홀드: 앉기 키를 아직 누르고 있으면 착지 뒤 다시 앉음 (RefreshCrouch)
 *	- 엔진은 점프를 먼저 판정하고 그다음 일어서므로, 요청을 여기서 바로 바꿔야 같은 프레임에 점프함
 *	- 슬라이딩 중에는 점프하지 않음
 */
void UTPSCharacterMoveStateComponent::OnJumpPressed()
{
	ATPSCharacterBase*				Character = GetOwnerCharacter();
	UTPSCharacterMovementComponent* MoveComp  = Character->GetCharacterMovement<UTPSCharacterMovementComponent>();

	if (MoveComp->IsFalling() || MoveComp->WantsToSlide() || MoveComp->IsParkouring() || !TryStandUp()) return;

	if (bToggleCrouch) bCrouchWanted = false;

	MoveComp->bWantsToCrouch = false;

	// 앞으로 이동하는 중이고 앞에 넘거나 올라설 것이 있으면 점프 대신 파쿠르
	if (IsMovingForward() && MoveComp->RequestParkour()) return;

	Character->Jump();
}

/**
 * 높은 파쿠르 (본인 화면, Tick)
 *	- 점프한 뒤 앞으로 이동하다 벽에 닿으면 키를 더 누르지 않아도 자동으로 시작
 *	- 점프로 떴는지, 벽에 닿았는지, 잡을 수 있는 높이인지는 FindParkour가 확인 (서버도 같은 판정을 다시 함)
 */
void UTPSCharacterMoveStateComponent::RefreshHighParkour()
{
	UTPSCharacterMovementComponent* MoveComp = GetOwnerCharacter()->GetCharacterMovement<UTPSCharacterMovementComponent>();

	if (MoveComp->IsFalling() && IsMovingForward()) MoveComp->RequestParkour();
}

/**
 * 앉기 요청 갱신 (본인 화면, Tick)
 *	- 우선순위: 공중 > 앉기·달리기 (나중에 누른 쪽) > 서기, 조준·사격·재장전 중에는 달릴 수 없으므로 앉기가 유지됨
 *	- 공중·파쿠르: 자세를 바꾸지 않음, 끝나면 그때의 의사대로 (점프 키를 막 누른 프레임도 같음: 다시 앉으면 점프·파쿠르가 취소됨)
 *	- 슬라이딩: 끝날 때까지 앉은 높이를 유지 (홀드에서 키를 떼거나 달리기 키를 눌러도), 끝나면 그때의 의사대로
 *	- 달리기: 달리기 키를 나중에 눌렀고 실제로 달릴 조건이 갖춰지면 일어섬
 *	  토글은 앉기를 끝냄 / 홀드는 달리는 동안만 일어서고 끝나면 다시 앉음
 *	  천장에 막혀 있으면 표시하고 이번 달리기 키는 앉기를 이기지 못함 (빠져나온 뒤 갑자기 일어서지 않게, 다시 누르면 됨)
 *	- 'bWantsToCrouch'	: 이동 컴포넌트가 다음 이동에서 보고 실제로 앉거나 일어섬
 *	  이동 정보에 실려 서버로 가고, 서버의 결과(bIsCrouched)가 다른 화면에 복제됨 -> 달리기처럼 따로 RPC를 보내지 않음
 */
void UTPSCharacterMoveStateComponent::RefreshCrouch()
{
	const ATPSCharacterBase*		Character = GetOwnerCharacter();
	UTPSCharacterMovementComponent* MoveComp  = Character->GetCharacterMovement<UTPSCharacterMovementComponent>();

	if (MoveComp->IsFalling() || Character->bPressedJump || MoveComp->WantsToParkour()) return;

	if (MoveComp->WantsToSlide())
	{
		MoveComp->bWantsToCrouch = true;

		return;
	}

	bool bSprintWins = bSprintOverCrouch && WantsSprint();

	if (bSprintWins && !TryStandUp())
	{
		bSprintOverCrouch = false;
		bSprintWins		  = false;

		if (bToggleSprint) StopSprint();
	}

	if (bSprintWins && bToggleCrouch) bCrouchWanted = false;

	MoveComp->bWantsToCrouch = bCrouchWanted && !bSprintWins;
}


//======================================================================
// 슬라이딩 조건 (달리는 중 앉기 키 -> 이동 컴포넌트에 요청, 실제 이동은 이동 컴포넌트)
//======================================================================

/**
 * 슬라이딩 조건
 *	- 달리는 중(이동 상태 Sprinting: 땅 위) + 달리기 시작한 뒤 SlideMinSprintTime 지남 + 달리기 속도의 SlideMinSpeedRatio 이상
 *	- 시간 조건: 걷기에서 달리기로 바꾸면 0.15초 만에 최소 속도에 닿으므로 속도만으로는 달리기 직후를 막지 못함
 *	- 속도 조건: 달리기 키를 눌렀지만 벽 등에 막혀 실제로는 느릴 때를 막음
 */
bool UTPSCharacterMoveStateComponent::CanStartSlide() const
{
	const ATPSCharacterBase* Character = GetOwnerCharacter();

	return Character->GetMoveState() == ETPSMoveState::Sprinting
		&& SprintActiveTime >= SlideMinSprintTime
		&& Character->GetVelocity().Size2D() >= SprintSpeed * SlideMinSpeedRatio;
}

/**
 * 달린 시간과 두 번째 입력 대기 (본인 화면, Tick)
 *	- 달린 시간: 달리기가 이어지는 동안 쌓이고 끊기면 0 (점프 중에도 달리기는 이어지므로 착지 뒤 바로 슬라이딩 가능)
 *	- 대기: 시간이 끝나면 앉음 (홀드는 아직 누르고 있을 때만), 토글은 그 사이 공중에 뜨면 취소 (공중에서 앉기 키를 무시하는 것과 같음)
 */
void UTPSCharacterMoveStateComponent::RefreshSlideInput(float DeltaSeconds)
{
	SprintActiveTime = IsSprintActive() ? SprintActiveTime + DeltaSeconds : 0.f;

	if (SlideTapTimeLeft <= 0.f) return;

	if (bToggleCrouch && GetOwnerCharacter()->GetCharacterMovement()->IsFalling())
	{
		SlideTapTimeLeft = 0.f;

		return;
	}

	SlideTapTimeLeft -= DeltaSeconds;

	if (SlideTapTimeLeft <= 0.f && (bToggleCrouch || bCrouchHeld)) ApplyCrouchInput();
}


//======================================================================
// 일어설 자리
//======================================================================

/**
 * 일어설 자리 검사
 *	- 발 위치를 그대로 두고 선 높이의 캡슐이 들어가는지 (위쪽 여유 2cm), 캡슐의 충돌 채널·응답을 그대로 씀
 *	- 엔진도 일어설 때 같은 검사를 하지만, 엔진은 막히면 표시 없이 매 프레임 다시 시도함 -> 누르는 순간 먼저 확인
 */
bool UTPSCharacterMoveStateComponent::CanStandUp() const
{
	const ATPSCharacterBase* Character = GetOwnerCharacter();

	if (!Character->IsCrouched()) return true;

	const UCapsuleComponent* Capsule		 = Character->GetCapsuleComponent();
	const float				 StandHalfHeight = GetDefault<ACharacter>(Character->GetClass())->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 1.f;
	const FVector			 StandLocation   = Character->GetActorLocation() + FVector(0.f, 0.f, StandHalfHeight - Capsule->GetScaledCapsuleHalfHeight());

	FCollisionQueryParams	 QueryParams(SCENE_QUERY_STAT(TPSStandUp), false, Character);
	FCollisionResponseParams ResponseParams;

	Capsule->InitSweepCollisionParams(QueryParams, ResponseParams);

	return !GetWorld()->OverlapBlockingTestByChannel(
		StandLocation,
		FQuat::Identity,
		Capsule->GetCollisionObjectType(),
		FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), StandHalfHeight), QueryParams, ResponseParams);
}

bool UTPSCharacterMoveStateComponent::TryStandUp()
{
	if (CanStandUp()) return true;

	StandBlockedTime = static_cast<float>(GetWorld()->GetTimeSeconds());

	return false;
}

float UTPSCharacterMoveStateComponent::GetTimeSinceStandBlocked() const
{
	return static_cast<float>(GetWorld()->GetTimeSeconds()) - StandBlockedTime;
}


//======================================================================
// 이동 속도
//======================================================================

/**
 * 최고 속도 결정
 *	- 앉아 있는 동안 엔진은 MaxWalkSpeed 대신 MaxWalkSpeedCrouched를 씀
 */
void UTPSCharacterMoveStateComponent::UpdateMoveSpeed(bool bADS)
{
	UCharacterMovementComponent* MoveComp = GetOwnerCharacter()->GetCharacterMovement();

	float Speed = DefaultWalkSpeed;

	if (bADS)				   Speed = ADSWalkSpeed;
	else if (IsSprintActive()) Speed = SprintSpeed;

	MoveComp->MaxWalkSpeed		   = Speed;
	MoveComp->MaxWalkSpeedCrouched = bADS ? FMath::Min(ADSWalkSpeed, CrouchWalkSpeed) : CrouchWalkSpeed;
}

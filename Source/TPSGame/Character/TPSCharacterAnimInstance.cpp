// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/TPSCharacterAnimInstance.h"
#include "Character/TPSCharacterBase.h"
#include "Character/TPSPlayerCharacter.h"
#include "Weapon/TPSWeapon.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "KismetAnimationLibrary.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Character/TPSCharacterWeaponAnimSet.h"

void UTPSCharacterAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	// 캐릭터가 없는 에디터 미리보기에서도 애니메이션이 보이도록 기본 세트로 시작
	AnimSet = DefaultAnimSet;

	CacheReferences();
}

void UTPSCharacterAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	// 초기화 시점에 캐릭터가 없었으면 다시 시도 (에디터 미리보기에서는 계속 없음)
	if (!Character)						  CacheReferences();
	if (!Character || !MovementComponent) return;

	UpdateAnimSet();
	UpdateMovement();
	UpdateJump();
	UpdateRootYawOffset(DeltaSeconds);
	UpdateAimPitch(DeltaSeconds);
	UpdateADSAlpha(DeltaSeconds);
}

void UTPSCharacterAnimInstance::CacheReferences()
{
	Character		  = Cast<ACharacter>(TryGetPawnOwner());
	MovementComponent = Character ? Character->GetCharacterMovement() : nullptr;

	// 처음 찾은 프레임의 방향을 기준으로 (첫 업데이트에서 큰 회전으로 계산되지 않게)
	if (Character) LastActorYaw = Character->GetActorRotation().Yaw;
}

/**
 * 애니메이션 세트 선택
 *	- 무기가 있고 무기에 세트가 지정되어 있으면 그 세트, 아니면 기본 세트
 */
void UTPSCharacterAnimInstance::UpdateAnimSet()
{
	const ATPSCharacterBase*	TPSCharacter = Cast<ATPSCharacterBase>(Character);
	const ATPSWeapon*			Weapon		 = TPSCharacter ? TPSCharacter->GetWeapon() : nullptr;
	UTPSCharacterWeaponAnimSet* WeaponSet	 = Weapon ? Weapon->GetAnimSet() : nullptr;

	AnimSet = WeaponSet ? WeaponSet : DefaultAnimSet.Get();
}

/**
 * 이동 값
 *	- 'Size2D'					: 수평 속도 (위아래 제외)
 *	- 'GetCurrentAcceleration'	: 지금 들어온 이동 입력, 0이면 입력 없음 (미끄러지며 멈추는 중)
 *	- 'CalculateDirection'		: 캐릭터 정면 기준 이동 방향 (-180 ~ 180)
 */
void UTPSCharacterAnimInstance::UpdateMovement()
{
	Velocity	= MovementComponent->Velocity;
	GroundSpeed = Velocity.Size2D();
	bShouldMove = GroundSpeed > MoveSpeedThreshold && !MovementComponent->GetCurrentAcceleration().IsZero();
	bIsFalling  = MovementComponent->IsFalling();
	Direction   = UKismetAnimationLibrary::CalculateDirection(Velocity, Character->GetActorRotation());
}

/**
 * 점프 값 (공중일 때만 계산)
 *	- 'TimeToJumpApex'		: 올라가는 속도 / 중력 = 최고점까지 남은 시간 (내려가는 중이면 0), 땅에 있으면 0
 *	- 'GroundDistance'		: 캡슐을 아래로 쓸어서(Sweep) 처음 닿는 곳까지 이동한 거리 = 캡슐 바닥 ~ 땅, 땅에 있으면 0
 *	- 'LandRecoveryAlpha'	: 내려가는 속도 / 최대 속도, 땅에서는 갱신하지 않아 마지막 공중 프레임(착지 순간)의 값이 남음
 */
void UTPSCharacterAnimInstance::UpdateJump()
{
	TimeToJumpApex = 0.f;
	GroundDistance = 0.f;

	if (!bIsFalling) return;

	// 올라가는 중이면 0 (턱 위로 올라서며 착지하면 충격 없음)
	LandRecoveryAlpha = FMath::Clamp(-Velocity.Z / LandRecoveryMaxFallSpeed, 0.f, 1.f);

	const float GravityZ = MovementComponent->GetGravityZ();	// 중력 배율 포함, 음수

	if (Velocity.Z > 0.f && GravityZ < 0.f) TimeToJumpApex = Velocity.Z / -GravityZ;

	const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
	const FVector			 Start	 = Character->GetActorLocation();
	const FVector			 End	 = Start - FVector(0.f, 0.f, GroundTraceDistance);

	FCollisionQueryParams	 QueryParams(TEXT("TPSGroundDistance"), false, Character);
	FCollisionResponseParams ResponseParams;

	// 캡슐의 충돌 채널과 응답 설정을 그대로 가져옴 -> 캐릭터가 실제로 착지할 수 있는 바닥만 잡힘, Character를 넘겨서 자기 자신은 제외함
	Capsule->InitSweepCollisionParams(QueryParams, ResponseParams);

	FHitResult Hit;
	const bool bHit = GetWorld()->SweepSingleByChannel(Hit, Start, End, Capsule->GetComponentQuat(), Capsule->GetCollisionObjectType(),
		Capsule->GetCollisionShape(), QueryParams, ResponseParams);

	// 캡슐이 출발점에서 닿을 때까지 이동한 거리이므로, 곧 캡슐 바닥과 땅 사이 간격, 1000 안에 땅이 없으면 1000을 사용
	GroundDistance = bHit ? Hit.Distance : GroundTraceDistance;
}

/**
 * 루트 회전 보정 (서 있을 때 발 고정)
 *	- 서 있음					: 캐릭터가 돈 만큼 루트를 반대로 돌림 -> 화면에서 발은 제자리, 상체는 AO Yaw로 카메라 쪽
 *	- 이동/공중					: 0으로 되돌림 -> 하체가 몸 방향으로 정렬
 *	- 회전 애니메이션 재생 중	: 커브가 줄어든 만큼 RootYawOffset도 줄어 하체가 발을 디디며 따라 돎 (ProcessTurnYawCurve)
 *	- 'NormalizeAxis'			: -180 ~ 180으로 정리 (179 -> -179로 넘어갈 때 358도로 계산되지 않게)
 */
void UTPSCharacterAnimInstance::UpdateRootYawOffset(float DeltaSeconds)
{
	const float ActorYaw = Character->GetActorRotation().Yaw;
	const float YawDelta = FRotator::NormalizeAxis(ActorYaw - LastActorYaw);

	LastActorYaw = ActorYaw;

	if (!bShouldMove && !bIsFalling)
	{
		RootYawOffset = FRotator::NormalizeAxis(RootYawOffset - YawDelta);

		ProcessTurnYawCurve();
	}
	else RootYawOffset = FMath::FInterpTo(RootYawOffset, 0.f, DeltaSeconds, RootYawOffsetBlendOutSpeed);

	RootYawOffset = FMath::Clamp(RootYawOffset, -RootYawOffsetLimit, RootYawOffsetLimit);
	AimYaw		  = -RootYawOffset;
}

/**
 * 제자리 회전 애니메이션이 돈 만큼 하체를 따라 돌림
 *	- 회전 애니메이션은 루트가 잠겨 있어 발 디딤만 보여 주고, 실제 회전은 RootYawOffset을 줄여서 함
 *	- 'TurnYawWeight'		: 회전 구간 1, 마무리 구간과 다른 애니메이션은 0 (현재 회전 애니메이션의 가중치)
 *	- 'RemainingTurnYaw'	: 남은 회전량, 가중치로 나눠 블렌드 중에도 원래 값으로 계산
 *	- 이전 프레임 대비 줄어든 양만큼 RootYawOffset에서 뺌 (첫 프레임은 기준만 저장)
 */
void UTPSCharacterAnimInstance::ProcessTurnYawCurve()
{
	const float TurnYawWeight = GetCurveValue(TEXT("TurnYawWeight"));

	if (FMath::IsNearlyZero(TurnYawWeight))
	{
		PreviousRemainingTurnYaw = 0.f;

		return;
	}

	const float RemainingTurnYaw = GetCurveValue(TEXT("RemainingTurnYaw")) / TurnYawWeight;

	if (PreviousRemainingTurnYaw != 0.f) RootYawOffset -= RemainingTurnYaw - PreviousRemainingTurnYaw;

	PreviousRemainingTurnYaw = RemainingTurnYaw;
}

/**
 * 제자리 회전 애니메이션 선택
 *	- RootYawOffset > 0	: 몸이 왼쪽으로 돌아 하체가 오른쪽에 남음 -> 왼쪽으로 돎
 *	- RootYawOffset < 0	: 몸이 오른쪽으로 돌아 하체가 왼쪽에 남음 -> 오른쪽으로 돎
 */
UAnimSequence* UTPSCharacterAnimInstance::SelectTurnInPlaceAnim() const
{
	if (!AnimSet) return nullptr;

	return RootYawOffset > 0.f ? AnimSet->TurnLeft90.Get() : AnimSet->TurnRight90.Get();
}

/**
 * 제자리 회전 시작 조건
 *	- Idle -> Turn In Place 전환, 그리고 회전 중 다음 회전을 이어서 시작할 때 사용
 *	- 'PreviousRemainingTurnYaw == 0'	: 회전 구간이 아님 (회전 애니메이션이 없거나 마무리 동작 중)
 */
bool UTPSCharacterAnimInstance::ShouldTurnInPlace() const
{
	return FMath::Abs(RootYawOffset) > TurnInPlaceStartAngle && PreviousRemainingTurnYaw == 0.f;
}

/**
 * 제자리 회전 재생 속도
 *	- 시작 각도에서 기본 속도, 한계에서 최대 속도, 그 사이는 비율대로
 *	- 회전하며 하체가 따라잡으면 각도가 줄어 속도도 기본으로 돌아옴
 */
float UTPSCharacterAnimInstance::GetTurnInPlacePlayRate() const
{
	return FMath::GetMappedRangeValueClamped(FVector2f(TurnInPlaceStartAngle, RootYawOffsetLimit), FVector2f(TurnInPlacePlayRate, TurnInPlaceMaxPlayRate),
		FMath::Abs(RootYawOffset));
}

/**
 * 위아래 조준 각도 (AO 입력)
 *	- 무기 있음	: 가슴 -> 조준점 방향의 위아래 각도, 사격 불가 상태(달리기·공중 등)면 0, 부드럽게 따라감
 *	- 무기 없음	: 카메라 각도 그대로 (조준 방향 - 캐릭터 방향의 Pitch)
 */
void UTPSCharacterAnimInstance::UpdateAimPitch(float DeltaSeconds)
{
	const ATPSCharacterBase* TPSCharacter = Cast<ATPSCharacterBase>(Character);
	const ATPSWeapon*		 Weapon		  = TPSCharacter ? TPSCharacter->GetWeapon() : nullptr;

	if (!Weapon)
	{
		AimPitch = (Character->GetBaseAimRotation() - Character->GetActorRotation()).GetNormalized().Pitch;

		return;
	}

	// 가슴 -> 조준점 방향을 캐릭터 기준으로 바꾼 뒤, 위쪽 성분(Z)을 각도로
	const FVector ChestLocation  = GetSkelMeshComponent()->GetSocketLocation(ChestBoneName);
	const FVector AimDirection   = (Weapon->GetAimPoint() - ChestLocation).GetSafeNormal();
	const FVector LocalDirection = Character->GetActorTransform().InverseTransformVectorNoScale(AimDirection);

	const float TargetPitch = TPSCharacter->CanFireNow() ? FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(LocalDirection.Z, -1.f, 1.f)))
														 : 0.f;

	AimPitch = FMath::FInterpTo(AimPitch, TargetPitch, DeltaSeconds, AimPitchCorrectionSpeed);
}

/**
 * 조준 자세 가중치 갱신
 *	- 비조준(Hipfire)이 아니면 1 (조준, 정조준 모두 ADS 자세)
 */
void UTPSCharacterAnimInstance::UpdateADSAlpha(float DeltaSeconds)
{
	const ATPSPlayerCharacter* Player = Cast<ATPSPlayerCharacter>(Character);

	if (!Player) return;

	const float Target = (Player->GetAimStage() != ETPSAimStage::Hipfire) ? 1.f : 0.f;

	ADSAlpha = FMath::FInterpTo(ADSAlpha, Target, DeltaSeconds, PoseAlphaInterpSpeed);
}

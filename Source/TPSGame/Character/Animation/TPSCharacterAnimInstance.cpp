// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Animation/TPSCharacterAnimInstance.h"
#include "Character/TPSCharacterBase.h"
#include "Character/Animation/TPSCharacterWeaponAnimSet.h"
#include "Character/Movement/TPSCharacterMovementComponent.h"
#include "Character/Player/TPSPlayerCharacter.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/TPSWeaponAimComponent.h"
#include "Animation/AimOffsetBlendSpace.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "KismetAnimationLibrary.h"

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
	UpdateSlidePose();
	UpdateBodyLean(DeltaSeconds);
	UpdateJump();
	UpdateRootYawOffset(DeltaSeconds);
	UpdateSlideFloor(DeltaSeconds);
	UpdateADSAlpha(DeltaSeconds);
	UpdateHoldPose(DeltaSeconds);
	UpdateParkour();
	UpdateMontageAlphas();
	UpdateFireKick(DeltaSeconds);
	UpdateTriggerFinger(DeltaSeconds);
	UpdateAim(DeltaSeconds);
}

void UTPSCharacterAnimInstance::CacheReferences()
{
	Character		  = Cast<ATPSCharacterBase>(TryGetPawnOwner());
	MovementComponent = Character ? Character->GetCharacterMovement() : nullptr;

	// 처음 찾은 프레임의 방향을 기준으로 (첫 업데이트에서 큰 회전으로 계산되지 않게)
	if (Character)
	{
		LastActorYaw		= Character->GetActorRotation().Yaw;
		SmoothedAimRotation = Character->GetBaseAimRotation();
	}

	// 이 ABP를 쓰는 메시가 캐릭터 이동 다음에 Tick하도록 (같은 프레임의 회전·속도로 계산)
	//	- 엔진은 캐릭터의 기본 메시(Mesh)에만 이 순서를 자동으로 걸어 줌, 숨은 마네킹(AnimSource)은 직접 걸어야 함
	if (MovementComponent) GetSkelMeshComponent()->AddTickPrerequisiteComponent(MovementComponent);

	// 이 메시를 카메라(스프링암) 다음에 갱신 (조준점 계산이 이번 프레임 카메라 위치를 쓰도록)
	//	- 스프링암을 캐릭터 이동 직후(TG_PrePhysics)에 갱신하는 설정은 플레이어 캐릭터가 맡음
	//	- 결과 순서: 캐릭터 이동 -> 스프링암 -> AnimSource -> Mesh(리타겟 ABP가 지정)
	//	- 스프링암이 없는 캐릭터(AI)는 해당 없음
	if (USpringArmComponent* CameraArm = Character ? Character->FindComponentByClass<USpringArmComponent>() : nullptr)
	{
		GetSkelMeshComponent()->AddTickPrerequisiteComponent(CameraArm);
	}
}


//======================================================================
// 1. 애니메이션 세트
//======================================================================

/**
 * 애니메이션 세트 선택
 *	- 손에 든 무기에 세트가 지정되어 있으면 그 세트, 아니면 기본 세트(비무장)
 *	- 꺼내는 중 총이 손에 잡히기 전에는 지금 세트를 유지 (넣기 -> 꺼내기로 이어질 때 비무장을 거치지 않게)
 *	- 'RequestSlotGroupInertialization'	: 직전 자세에서 새 자세로 ArmedBlendTime 동안 섞도록 ABP의 Dead Blending 노드에 요청 (이 그룹의 슬롯 노드가 전달)
 *	  -> 걷기, 앉기, 점프, AO의 애니메이션이 한꺼번에 바뀌어도 온몸이 한 번에 부드럽게 바뀜
 */
void UTPSCharacterAnimInstance::UpdateAnimSet()
{
	const ATPSWeapon*			Weapon	  = Character->GetWeapon();
	UTPSCharacterWeaponAnimSet* WeaponSet = Weapon ? Weapon->GetAnimSet() : nullptr;
	UTPSCharacterWeaponAnimSet* NewSet	  = WeaponSet ? WeaponSet : DefaultAnimSet.Get();

	if (AnimSet == NewSet)															   return;
	if (AnimSet && !Weapon && Character->GetActionState() == ETPSActionState::Drawing) return;

	AnimSet = NewSet;

	RequestSlotGroupInertialization(FAnimSlotGroup::DefaultGroupName, ArmedBlendTime);
}


//======================================================================
// 2. 이동
//======================================================================

/**
 * 이동 값
 *	- 'Size2D'					: 수평 속도 (위아래 제외)
 *	- 'GetCurrentAcceleration'	: 지금 들어온 이동 입력, 0이면 입력 없음 (미끄러지며 멈추는 중)
 *	- 'CalculateDirection'		: 캐릭터 정면 기준 이동 방향 (-180 ~ 180)
 */
void UTPSCharacterAnimInstance::UpdateMovement()
{
	const bool bWasSliding = bIsSliding;

	Velocity	  = MovementComponent->Velocity;
	GroundSpeed   = Velocity.Size2D();
	bIsSliding	  = Character->GetMoveState() == ETPSMoveState::Sliding;
	bIsParkouring = Character->GetMoveState() == ETPSMoveState::Parkour;
	bShouldMove   = GroundSpeed > MoveSpeedThreshold && !MovementComponent->GetCurrentAcceleration().IsZero() && !bIsSliding;

	// 슬라이딩을 시작한 순간의 이동 방향과 일어나기 시작할 속도를 정함 (모든 화면이 속도에서 읽으므로 따로 복제하지 않음)
	if (bIsSliding && !bWasSliding)
	{
		SlideYaw	   = static_cast<float>(Velocity.Rotation().Yaw);
		SlideRiseSpeed = GroundSpeed * SlideRiseSpeedRatio;
	}

	bIsFalling  = MovementComponent->IsFalling() || IsParkourInAir();
	bIsCrouched = Character->IsCrouched();
	Direction   = UKismetAnimationLibrary::CalculateDirection(Velocity, Character->GetActorRotation());
}

/**
 * 슬라이딩 자세 단계
 *	- 0 (없음)		: 슬라이딩 중이 아님 (앉기 자세로 섞음)
 *	- 1 (미끄러짐)	: 슬라이딩을 시작함
 *	- 2 (일어나기)	: SlideRiseSpeed보다 느려짐 -> 슬라이딩이 끝날 때까지 (속도가 흔들려도 1로 돌아가지 않음)
 *	- 발 IK는 엉덩이가 발보다 충분히 높다고 보고 골반을 올리므로, 슬라이딩하는 동안에는 끔
 */
void UTPSCharacterAnimInstance::UpdateSlidePose()
{
	if		(!bIsSliding)					SlidePose = 0;
	else if (GroundSpeed <= SlideRiseSpeed)	SlidePose = 2;
	else if (SlidePose == 0)				SlidePose = 1;

	bFootPlacement = !bIsSliding && !bIsParkouring;	// 파쿠르에서는 공중의 몸을 바닥으로 끌어당기므로 끔
}

/**
 * 슬라이딩 자세를 바닥에 맞춤 (발 IK 대신 자세 전체를 바닥 면에 붙임)
 *	- 'CurrentFloor'			: 이동 컴포넌트가 찾아 둔 바닥 (내 화면, 서버, 다른 화면 모두 갱신됨)
 *	- 'RootNormal'				: 바닥이 향하는 방향 (뒤의 Orientation Warping이 루트를 RootYawOffset만큼 돌리므로 미리 반대로 돌림)
 *	- 'LinePlaneIntersection'	: 루트에서 수직으로 내린 선이 바닥 면과 만나는 점 (캡슐이 떠 있는 만큼 내림)
 *	- 슬라이딩이 끝나면 천천히 0으로 돌아감 (발 IK가 먼저 켜져 경사를 넘겨받은 뒤에 풀려야 발이 뜨거나 묻히지 않음)
 */
void UTPSCharacterAnimInstance::UpdateSlideFloor(float DeltaSeconds)
{
	const float				InterpSpeed = bIsSliding ? 10.f : 5.f;	// 바닥 기울기를 따라가는 빠르기 (슬라이딩 중), 끝난 뒤 푸는 빠르기
	const FFindFloorResult& Floor		= MovementComponent->CurrentFloor;

	FRotator TargetRotation = FRotator::ZeroRotator;
	double	 TargetOffset	= 0.0;

	if (bIsSliding && Floor.IsWalkableFloor())
	{
		const FTransform& MeshTransform = GetSkelMeshComponent()->GetComponentTransform();
		const FVector	  Root			= MeshTransform.GetLocation();
		const FVector	  FloorPoint	= Floor.HitResult.ImpactPoint;
		const FVector	  FloorNormal	= Floor.HitResult.ImpactNormal;
		const FVector	  RootNormal	= MeshTransform.InverseTransformVectorNoScale(FloorNormal).RotateAngleAxis(-RootYawOffset, FVector::UpVector);

		TargetRotation = FQuat::FindBetweenNormals(FVector::UpVector, RootNormal).Rotator();
		TargetOffset   = FMath::LinePlaneIntersection(Root, Root - FVector::UpVector, FloorPoint, FloorNormal).Z - Root.Z;
	}

	SlideFloorRotation = FMath::RInterpTo(SlideFloorRotation, TargetRotation, DeltaSeconds, InterpSpeed);
	SlideFloorOffset.Z = FMath::FInterpTo(SlideFloorOffset.Z, TargetOffset, DeltaSeconds, InterpSpeed);
}

/**
 * 몸의 관성 기울기 (출발하면 앞으로, 멈추면 뒤로, 이동 중 돌면 도는 쪽으로)
 *	- 실제 속도와 천천히 따라가는 속도의 차이만큼 기욺 -> 속도가 일정해지면 저절로 0
 *	- 'FindBetweenNormals'	: 위쪽 방향을 기울어진 방향으로 돌리는 회전
 *	- 골반을 회전시키면서 "골반 높이 * 기울기"만큼 옮김 -> 발을 축으로 온몸이 기욺 (발은 뒤의 발 IK가 제자리에 둠)
 */
void UTPSCharacterAnimInstance::UpdateBodyLean(float DeltaSeconds)
{
	const USkeletalMeshComponent* MeshComp			 = GetSkelMeshComponent();
	const FVector				  HorizontalVelocity = FVector(Velocity.X, Velocity.Y, 0.f);

	// 파쿠르 중에는 속도가 바로 바뀌어도 기울지 않게 빠르게 따라감 (몸의 움직임은 클립이 맡음)
	constexpr float ParkourLeanSpeed = 25.f;

	LeanVelocity = FMath::VInterpTo(LeanVelocity, HorizontalVelocity, DeltaSeconds, bIsParkouring ? ParkourLeanSpeed : BodyLeanSpeed);

	// 기울기 (메시 공간 방향, 크기 = 라디안)
	const float	  RadiansPerSpeed = FMath::DegreesToRadians(BodyLeanAngle) / 100.f;
	const FVector Slope			  = MeshComp->GetComponentTransform().InverseTransformVectorNoScale(HorizontalVelocity - LeanVelocity) * RadiansPerSpeed;

	BodyLean	   = FQuat::FindBetweenNormals(FVector::UpVector, (FVector::UpVector + Slope).GetSafeNormal()).Rotator();
	BodyLeanOffset = Slope * MeshComp->GetSocketTransform(TEXT("pelvis"), RTS_Component).GetLocation().Z;
}


//======================================================================
// 3. 점프
//======================================================================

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

	// 내려가는 중에만 갱신 (올라가는 동안은 앞 착지의 값 유지 -> 착지하자마자 다시 뛸 때 몸이 튀지 않음)
	if (Velocity.Z < 0.f) LandRecoveryAlpha = FMath::Clamp(-Velocity.Z / LandRecoveryMaxFallSpeed, 0.f, 1.f);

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
	const bool bHit = GetWorld()->SweepSingleByChannel(
		Hit,
		Start,
		End,
		Capsule->GetComponentQuat(),
		Capsule->GetCollisionObjectType(),
		Capsule->GetCollisionShape(),
		QueryParams,
		ResponseParams);

	// 캡슐이 출발점에서 닿을 때까지 이동한 거리이므로, 곧 캡슐 바닥과 땅 사이 간격, 1000 안에 땅이 없으면 1000을 사용
	GroundDistance = bHit ? Hit.Distance : GroundTraceDistance;
}


//======================================================================
// 4. 회전 (발 고정, 제자리 회전)
//======================================================================

/**
 * 루트 회전 보정 (화면에서 하체를 부드럽게 돌림)
 *	- 캐릭터(캡슐)는 카메라 방향으로 즉시 회전 -> 루트는 항상 캐릭터가 돈 만큼 반대로 돌려 둠 (하체가 즉시 돌지 않음)
 *	- 서 있음			: 그대로 유지 (발 고정), 뒤처짐이 크면 제자리 회전 애니메이션이 줄여 줌 (ProcessTurnYawCurve)
 *	- 이동/공중			: 0으로 부드럽게 줄임 -> 하체가 빠르게 출발해 가까워질수록 느려지며 캐릭터 방향에 도착
 *	- 슬라이딩			: 미끄러지는 방향으로 부드럽게 돌린 뒤 고정 -> 카메라를 돌리면 상체만 따라감
 *						  끝나면 그 각도에서 위의 규칙으로 이어짐 (캐릭터를 돌리지 않으므로 끝나는 순간 튀지 않음)
 *	- 'NormalizeAxis'	: -180 ~ 180으로 정리 (179 -> -179로 넘어갈 때 358도로 계산되지 않게)
 */
void UTPSCharacterAnimInstance::UpdateRootYawOffset(float DeltaSeconds)
{
	const float ActorYaw	 = Character->GetActorRotation().Yaw;
	const float YawDelta	 = FRotator::NormalizeAxis(ActorYaw - LastActorYaw);
	const float TargetOffset = bIsSliding ? FRotator::NormalizeAxis(SlideYaw - ActorYaw) : 0.f;	// 하체가 향할 각도 (캐릭터 방향 기준)

	LastActorYaw  = ActorYaw;
	RootYawOffset = FRotator::NormalizeAxis(RootYawOffset - YawDelta);

	if (!bShouldMove && !bIsFalling && !bIsSliding && Character->CanTurnBody()) ProcessTurnYawCurve();
	else																		RootYawOffset = FMath::FInterpTo(RootYawOffset, TargetOffset, DeltaSeconds, RootYawOffsetBlendOutSpeed);

	RootYawOffset = FMath::Clamp(RootYawOffset, -RootYawOffsetLimit, RootYawOffsetLimit);
}

/**
 * 제자리 회전 애니메이션이 돈 만큼 하체를 따라 돌림
 *	- 회전 애니메이션은 루트가 잠겨 있어 발 디딤만 보여 주고, 실제 회전은 RootYawOffset을 줄여서 함
 *	- 'TurnYawWeight'		: 회전 구간 1, 마무리 구간과 다른 애니메이션은 0 (현재 회전 애니메이션의 가중치), 재시작 판단용으로 저장
 *	- 'RemainingTurnYaw'	: 남은 회전량, 가중치로 나눠 블렌드 중에도 원래 값으로 계산
 *	- 이전 프레임 대비 줄어든 양만큼 RootYawOffset에서 뺌 (첫 프레임은 기준만 저장)
 */
void UTPSCharacterAnimInstance::ProcessTurnYawCurve()
{
	CurrentTurnYawWeight = GetCurveValue(TEXT("TurnYawWeight"));

	if (FMath::IsNearlyZero(CurrentTurnYawWeight))
	{
		PreviousRemainingTurnYaw = 0.f;

		return;
	}

	const float RemainingTurnYaw = GetCurveValue(TEXT("RemainingTurnYaw")) / CurrentTurnYawWeight;

	if (PreviousRemainingTurnYaw != 0.f) RootYawOffset -= RemainingTurnYaw - PreviousRemainingTurnYaw;

	PreviousRemainingTurnYaw = RemainingTurnYaw;
}

/**
 * 제자리 회전 시작 조건
 *	- Idle -> Turn In Place 전환, 그리고 회전 중 다음 회전을 이어서 시작할 때 사용
 *	- 'CurrentTurnYawWeight == 0'	: 회전 구간이 아님 (회전 애니메이션이 없거나 가중치가 0인 마무리 구간)
 *	  남은 회전량이 0이어도 가중치가 남아 있으면 재시작하지 않음
 *	  (이전 애니메이션의 가중치가 남은 채 새 애니메이션과 섞이면 커브 계산이 깨져 하체가 반대로 튐, Lyra도 마무리 구간에서만 재시작)
 */
bool UTPSCharacterAnimInstance::ShouldTurnInPlace() const
{
	return FMath::Abs(RootYawOffset) > TurnInPlaceStartAngle && FMath::IsNearlyZero(CurrentTurnYawWeight);
}

/**
 * 제자리 회전 애니메이션 선택
 *	- RootYawOffset > 0	: 몸이 왼쪽으로 돌아 하체가 오른쪽에 남음 -> 왼쪽으로 돎
 *	- RootYawOffset < 0	: 몸이 오른쪽으로 돌아 하체가 왼쪽에 남음 -> 오른쪽으로 돎
 *	- 앉아 있으면 앉기용 (회전 커브 이름이 같아 하체를 돌리는 계산은 서 있을 때와 공용)
 */
UAnimSequence* UTPSCharacterAnimInstance::SelectTurnInPlaceAnim() const
{
	if (!AnimSet) return nullptr;

	const bool bTurnLeft = RootYawOffset > 0.f;

	if (bIsCrouched) return bTurnLeft ? AnimSet->CrouchTurnLeft90.Get() : AnimSet->CrouchTurnRight90.Get();

	return bTurnLeft ? AnimSet->TurnLeft90.Get() : AnimSet->TurnRight90.Get();
}

/**
 * 제자리 회전 재생 속도
 *	- 시작 각도에서 기본 속도, 한계에서 최대 속도, 그 사이는 비율대로
 *	- 회전하며 하체가 따라잡으면 각도가 줄어 속도도 기본으로 돌아옴
 */
float UTPSCharacterAnimInstance::GetTurnInPlacePlayRate() const
{
	return FMath::GetMappedRangeValueClamped(
		FVector2f(TurnInPlaceStartAngle, RootYawOffsetLimit),
		FVector2f(TurnInPlacePlayRate, TurnInPlaceMaxPlayRate),
		FMath::Abs(RootYawOffset));
}


//======================================================================
// 5. 상체 자세 (조준 자세, 총 잡는 자세, 걷기 흔들림)
//======================================================================

/**
 * 조준 자세 가중치 갱신
 *	- 무장으로 조준하면 1 (조준, 정조준 모두 ADS 자세), 비무장은 조준해도 시점만 바뀌고 자세는 그대로라 0
 */
void UTPSCharacterAnimInstance::UpdateADSAlpha(float DeltaSeconds)
{
	const ATPSPlayerCharacter* Player = Cast<ATPSPlayerCharacter>(Character);

	if (!Player) return;

	const float Target = (Player->IsArmed() && Player->IsADS()) ? 1.f : 0.f;

	ADSAlpha = FMath::FInterpTo(ADSAlpha, Target, DeltaSeconds, PoseAlphaInterpSpeed);
}

/**
 * 무장 비율, 총 잡는 자세와 걷기 흔들림 가중치 갱신 (UpdateADSAlpha 다음에 호출)
 *	- ArmedAlpha		: 무장 1, 비무장 0, ArmedBlendTime 동안 일정하게 (꺼내기는 시작할 때부터 올림 -> 꺼내기가 끝날 때 1이 되어 상체 조준 보정이 바로 켜짐)
 *	- UnarmedHoldAlpha	: 비무장으로 걷는 동안 클립 위에 가운데 자세를 덮어 팔 흔들림을 UnarmedSwayScale만큼으로 줄임
 *						  멈춤·달리기·공중·슬라이딩은 0 (클립의 팔 그대로)
 *	- HoldPoseAlpha		: 서기의 팔·머리, 무장은 달리는 중(이동 상태 Sprinting)이면 0, 아니면 1 / 비무장은 UnarmedHoldAlpha와 같은 목표
 *						  무장은 점프·낙하 중에는 갱신하지 않음 (달리며 점프했다가 착지할 때 걷기용 자세가 잠깐 나오지 않게 마지막 값 유지)
 *	- CrouchHoldAlpha	: 앉기의 팔·머리, 무장은 1 (슬라이딩에서도 총을 잡고 있음) / 비무장은 UnarmedHoldAlpha
 *	- SwayAlpha			: 총 잡는 자세의 걷기 흔들림, 무장으로 땅에서 이동 중일 때만 켜고(출발·정지 때 부드럽게) 비조준·조준 세기를 ADSAlpha로 섞음
 *	- HoldSpineAlpha	: 허리, 걷는 동안 WalkTorsoScale만큼 줄여 걷기 클립의 숙임을 일부 따름
 */
void UTPSCharacterAnimInstance::UpdateHoldPose(float DeltaSeconds)
{
	const bool	bArmed			  = Character->IsArmed();
	const bool	bDrawing		  = Character->GetActionState() == ETPSActionState::Drawing;
	const bool	bSprinting		  = Character->GetMoveState() == ETPSMoveState::Sprinting;
	const float MoveTarget		  = (bShouldMove && !bIsFalling) ? 1.f : 0.f;
	const float UnarmedHoldTarget = bSprinting ? 0.f : MoveTarget * (1.f - UnarmedSwayScale);

	ArmedAlpha		 = FMath::FInterpConstantTo(ArmedAlpha, (bArmed || bDrawing) ? 1.f : 0.f, DeltaSeconds, 1.f / FMath::Max(ArmedBlendTime, KINDA_SMALL_NUMBER));
	MoveAlpha		 = FMath::FInterpTo(MoveAlpha, MoveTarget, DeltaSeconds, PoseAlphaInterpSpeed);
	UnarmedHoldAlpha = FMath::FInterpTo(UnarmedHoldAlpha, UnarmedHoldTarget, DeltaSeconds, PoseAlphaInterpSpeed);

	if (!bArmed || !bIsFalling || bIsParkouring)
	{
		const float ArmedHoldTarget = bSprinting ? 0.f : 1.f;

		HoldPoseAlpha = FMath::FInterpTo(HoldPoseAlpha, bArmed ? ArmedHoldTarget : UnarmedHoldTarget, DeltaSeconds, PoseAlphaInterpSpeed);
	}

	CrouchHoldAlpha = FMath::Lerp(UnarmedHoldAlpha, 1.f, ArmedAlpha);
	SwayAlpha		= MoveAlpha * ArmedAlpha * FMath::Lerp(HipfireSwayScale, ADSSwayScale, ADSAlpha);
	HoldSpineAlpha	= HoldPoseAlpha * (1.f - MoveAlpha * WalkTorsoScale);
}


//======================================================================
// 6. 몽타주 덮기 (상체 동작, 사격 반동)
//======================================================================

/**
 * 상체 동작을 덮을지 갱신
 *	- 'CalcSlotMontageLocalWeight'	: 이 슬롯에서 재생 중인 몽타주의 비율 (엔진이 몽타주를 먼저 갱신하므로 이번 프레임 값)
 *	- 슬롯 노드가 계산되어야 채워지는 GetSlotMontageGlobalWeight는 쓰지 않음 (0으로 꺼 두면 다시 켜지지 않음)
 */
void UTPSCharacterAnimInstance::UpdateMontageAlphas()
{
	UpperBodyAlpha	  = (CalcSlotMontageLocalWeight(UpperBodySlotName) > 0.f) ? 1.f : 0.f;
	FullBodyAlpha	  = FMath::Clamp(CalcSlotMontageLocalWeight(FullBodySlotName), 0.f, 1.f);
	FullBodyHoldAlpha = FullBodyAlpha * ArmedAlpha;
	FireAlpha		  = (CalcSlotMontageLocalWeight(FireSlotName) > 0.f) ? 1.f : 0.f;
}

//======================================================================
// 7. 사격 (사격 애니메이션, 튕김 신호, 방아쇠 검지)
//======================================================================

/**
 * 사격 애니메이션
 *	- 애니메이션 세트의 Fire(Additive)를 상체 Additive 슬롯에 몽타주로 재생
 *	- 연사 중에는 한 발마다 처음부터 다시 재생 (이전 재생은 FireBlendInTime 동안 빠짐)
 *	- 'PlaySlotAnimationAsDynamicMontage'	: 애니메이션 시퀀스를 몽타주 에셋 없이 슬롯에 바로 재생
 *	- 방아쇠 검지: 애니메이션이 없어도 사격 시각은 기록 (모든 화면에서 발마다 호출되므로 다른 화면도 같게 보임)
 *	- 빈 격발(bDryFire): 방아쇠 검지만 굽힘 (반동이 없으므로 Fire 재생 안 함, 쏜 사람 화면에서만 호출)
 */
void UTPSCharacterAnimInstance::PlayFireAnimation(bool bDryFire)
{
	TimeSinceLastFire = 0.f;

	if (bDryFire || !AnimSet || !AnimSet->Fire) return;

	// 몸의 2차 흔들림 신호 (발마다 위아래로 번갈아)
	FireKickSign	= -FireKickSign;
	PendingFireKick = FireKickSign;

	PlaySlotAnimationAsDynamicMontage(AnimSet->Fire.Get(), FireSlotName, FireBlendInTime, FireBlendOutTime);
}

/**
 * 사격 튕김 신호 갱신
 *	- 이번 프레임 값을 먼저 내보내고 나서 줄임 -> 쏜 직후 값이 빠지지 않고, 더해지는 힘의 합이 프레임 속도와 관계없이 같음
 */
void UTPSCharacterAnimInstance::UpdateFireKick(float DeltaSeconds)
{
	FireKick = PendingFireKick;
	PendingFireKick = FMath::FInterpTo(PendingFireKick, 0.f, DeltaSeconds, FireKickOutSpeed);
}

/**
 * 방아쇠 검지
 *	- 사격: 사격 직후 ~ 마지막 발 뒤 TriggerFingerHoldTime 동안 1 (빠르게), 그 뒤 0 (천천히)
 *	- 덮어쓰는 가중치 = max(사격, 조준) -> 비조준 대기는 0 (원래 자세 그대로)
 *	- 굽힘 = max(사격, 조준 x (1 - ADSFingerExtend)) -> 조준 대기는 검지를 비조준의 ADSFingerExtend만큼 폄, 쏘면 방아쇠
 *	- 사격 애니메이션은 Additive라 검지 변화량이 0 (원본이 처음부터 굽은 상태) -> 쏠 때 검지를 따로 가져가야 함
 *	- UpdateADSAlpha 다음에 호출 (이번 프레임 조준 가중치 사용)
 */
void UTPSCharacterAnimInstance::UpdateTriggerFinger(float DeltaSeconds)
{
	TimeSinceLastFire += DeltaSeconds;

	const bool bOnTrigger = TimeSinceLastFire < TriggerFingerHoldTime;

	FireFingerAlpha    = FMath::FInterpTo(FireFingerAlpha, bOnTrigger ? 1.f : 0.f, DeltaSeconds, bOnTrigger ? TriggerFingerInSpeed : TriggerFingerOutSpeed);
	TriggerFingerAlpha = FMath::Max(FireFingerAlpha, ADSAlpha);
	TriggerFingerCurl  = FMath::Max(FireFingerAlpha, ADSAlpha * (1.f - ADSFingerExtend));
}


//======================================================================
// 8. 조준 (AO 입력, 부드러운 조준점)
//======================================================================

/**
 * 조준 (AO 입력, 부드러운 조준점)
 *	- 카메라 방향(상하·좌우)과 조준점 깊이를 부드럽게 따라가는 조준점을 하나 계산
 *	  AO와 리타겟 ABP의 상체 보정이 같은 조준점을 봄 -> 상체 보정이 AO 지연을 메우지 않아 멈출 때 반동 없음
 *	- 깊이는 "총구 깊이부터 조준점까지 거리"의 역수로 보간: 총신이 꺾이는 시차 각도가 이 역수에 비례 -> 장애물 <-> 먼 배경 전환이 양방향 같은 모양으로 변함
 *	  (시점부터 거리로 하면 캐릭터 가까운 장애물에서 가까운 -> 먼 전환이 처음 몇 프레임에 몰리고, 거리 그대로 보간하면 한쪽 방향이 1프레임에 이동)
 *	  조준점이 다른 면으로 넘어갈 때만 부드럽게, 바닥처럼 이어진 면을 따라 바뀔 때는 그대로 따라감 (늦으면 조준점이 면 뒤에 찍혀 총구 가림이 잘못 뜸)
 *	- 상하: 가슴 -> 부드러운 조준점의 위아래 각도, 사격 불가 상태(달리기·공중 등)면 0 (켜고 끌 때만 서서히)
 *	        SpinePitchLimit까지는 AO에 넣지 않음 -> 리타겟 ABP의 상체 조준 보정이 허리로 채움
 *	        넣기·꺼내기: 상체 조준 보정이 꺼지고 켜지는 동안 그 몫을 AO가 넘겨받고 돌려줌 (SpinePitchShare) -> 위아래를 보며 넣고 꺼내도 상체 각도가 이어짐
 *	- 좌우: 부드러운 조준 Yaw - 캐릭터 Yaw (발 고정분은 ABP의 Orientation Warping 노드가 허리뼈로 되돌림)
 *	        캐릭터는 카메라 방향으로 즉시 돌기 때문에 이 차이 = 조준이 부드럽게 늦게 따라오는 양
 *	- 몸 방향이 고정된 동작(파쿠르 등) 중과 끝난 뒤 사격 준비 시간 동안은 몸 방향 그대로 (몸이 이미 부드럽게 카메라 쪽으로 돌고 있으므로 또 늦추지 않음)
 *	- 비무장: 조준점과 상체 보정 없이 부드러운 방향의 위아래·좌우를 모두 AO로 (카메라를 상체와 머리가 부드럽게 따라감)
 *	- 조준(ADS): 부드러운 방향을 ADSAlpha만큼 실제 카메라 방향 쪽으로 섞음 -> 조준하면 총신이 크로스헤어에 바로 붙음 (깊이 보간은 유지)
 */
void UTPSCharacterAnimInstance::UpdateAim(float DeltaSeconds)
{
	const ATPSWeapon* Weapon = Character->GetWeapon();

	// 1. 조준 방향을 부드럽게 따라감 (무장·비무장 공용)
	FVector ViewLocation;
	FVector ViewDirection;

	Character->GetAimView(ViewLocation, ViewDirection);

	const FRotator ViewRotation = ViewDirection.Rotation();

	BodyTurnRemaining = Character->CanTurnBody() ? FMath::Max(BodyTurnRemaining - DeltaSeconds, 0.f) : Character->GetReadyTime();

	if (BodyTurnRemaining > 0.f) SmoothedAimRotation = FRotator(ViewRotation.Pitch, Character->GetActorRotation().Yaw, 0.0);
	else						 SmoothedAimRotation = FMath::RInterpTo(SmoothedAimRotation, ViewRotation, DeltaSeconds, Character->GetAimFollowSpeed());

	// 조준(ADS) 중에는 실제 카메라 방향 쪽으로 섞음 (부드러운 조준 계산은 그대로 두고 결과만 섞음 -> 켜고 끌 때 ADSAlpha 빠르기로 부드럽게 전환)
	const FRotator AimRotation = FQuat::Slerp(SmoothedAimRotation.Quaternion(), ViewRotation.Quaternion(), ADSAlpha).Rotator();

	// 2. 좌우: 조준 방향이 캐릭터보다 늦은 만큼, 상하: 켜고 끄는 가중치
	AimYaw		  = FRotator::NormalizeAxis(AimRotation.Yaw - Character->GetActorRotation().Yaw);
	AimPitchAlpha = FMath::FInterpTo(AimPitchAlpha, Character->CanAimUpperBody() ? 1.f : 0.f, DeltaSeconds, PoseAlphaInterpSpeed);

	// 상체 조준 보정이 맡는 비율: 넣을 때는 보정이 꺼지는 시간(사격 준비 시간과 같음)에 맞춰 줄이고, 꺼낸 뒤에는 보정이 켜지는 것보다 천천히 늘림
	const bool	bSpineAims = Weapon && !Character->IsSwitchingWeapon();
	const float ShareTime  = bSpineAims ? SpinePitchReturnTime : Character->GetReadyTime();

	SpinePitchShare = FMath::FInterpConstantTo(SpinePitchShare, bSpineAims ? 1.f : 0.f, DeltaSeconds, 1.f / FMath::Max(ShareTime, KINDA_SMALL_NUMBER));

	// 비조준 AO: 넣는 동안에는 비무장 AO (총 AO는 겨누려고 팔을 몸통보다 많이 돌리므로 등으로 간 손이 몸에서 떨어짐)
	//	- 도중에 취소되면 상체 조준 보정이 각도를 다 돌려받은 뒤에 총 AO로 (AO가 맡은 각도가 없을 때 바꿔야 팔이 튀지 않음)
	if		(Character->GetActionState() == ETPSActionState::Stowing) bUseUnarmedAimOffset = true;
	else if (!Weapon || SpinePitchShare >= 1.f)						  bUseUnarmedAimOffset = false;

	const UTPSCharacterWeaponAnimSet* AimSet = bUseUnarmedAimOffset ? DefaultAnimSet.Get() : AnimSet.Get();

	HipfireAimOffset = AimSet ? AimSet->HipfireAimOffset.Get() : nullptr;

	// 비무장: 겨눌 총구가 없으므로 조준점 없이 카메라의 위아래 각도 전부를 AO가 맡음
	if (!Weapon)
	{
		bHasSmoothedAim = false;
		AimPitch		= FRotator::NormalizeAxis(AimRotation.Pitch) * AimPitchAlpha;

		return;
	}

	// 3. 조준점 깊이를 부드럽게 따라감 (처음에는 바로 맞춤)
	// 깊이 기준 = 총구 깊이 (시점에서 조준 방향으로 총구까지), 조준점 깊이는 그 뒤로 얼마나 먼지로 (최소 = 조준 컴포넌트 MinAimDepth, 서버 검증과 같은 값)
	FVector		  AimHitNormal;
	const FVector AimHitPoint	= Weapon->GetAimComponent()->GetAimPointAndNormal(AimHitNormal);
	const float	  MuzzleDepth	= FMath::Max(FVector::DotProduct(Weapon->GetMuzzleLocation() - ViewLocation, ViewDirection), 0.f);
	const float	  AimDepth		= FVector::Dist(ViewLocation, AimHitPoint) - MuzzleDepth;
	const float	  TargetInverse = 1.f / FMath::Max(AimDepth, Weapon->GetAimComponent()->GetMinAimDepth());

	if (bHasSmoothedAim)
	{
		// 같은 면이 이어지는지 (이번 조준점이 이전 프레임에 맞은 면 위에 있는지, 둘 다 허공이면 같은 면)
		const bool bSameSurface = PreviousAimHitNormal.IsZero()
			? AimHitNormal.IsZero()
			: !AimHitNormal.IsZero() && FMath::Abs(FVector::DotProduct(AimHitPoint - PreviousAimHitPoint, PreviousAimHitNormal)) <= AimSurfaceTolerance;

		// 같은 면이면 깊이 변화를 그대로 따라가고, 면이 바뀌었으면(튐) 그 차이를 남은 오차에 더해 부드럽게 줄임
		float Remaining = InverseAimDistance - PreviousTargetInverse;

		if (!bSameSurface) Remaining += PreviousTargetInverse - TargetInverse;

		Remaining		   = FMath::FInterpTo(Remaining, 0.f, DeltaSeconds, AimDepthSmoothingSpeed);
		InverseAimDistance = FMath::Max(TargetInverse + Remaining, 1.e-6f);
	}
	else
	{
		InverseAimDistance = TargetInverse;
		bHasSmoothedAim    = true;
	}

	PreviousTargetInverse = TargetInverse;
	PreviousAimHitPoint   = AimHitPoint;
	PreviousAimHitNormal  = AimHitNormal;

	SmoothedAimPoint = ViewLocation + AimRotation.Vector() * (MuzzleDepth + 1.f / InverseAimDistance);

	// 4. 상하: 가슴 -> 부드러운 조준점 방향을 캐릭터 기준으로 바꾼 뒤, 위쪽 성분(Z)을 각도로
	const FVector ChestLocation  = GetSkelMeshComponent()->GetSocketLocation(ChestBoneName);
	const FVector LocalDirection = Character->GetActorTransform().InverseTransformVectorNoScale((SmoothedAimPoint - ChestLocation).GetSafeNormal());
	const float	  RawPitch		 = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(LocalDirection.Z, -1.f, 1.f)));

	SpinePitch = FMath::Clamp(RawPitch, -SpinePitchLimit, SpinePitchLimit) * SpinePitchShare;
	AimPitch   = (RawPitch - SpinePitch) * AimPitchAlpha;
}

bool UTPSCharacterAnimInstance::GetSmoothedAimPoint(FVector& OutAimPoint) const
{
	if (!bHasSmoothedAim) return false;

	OutAimPoint = SmoothedAimPoint;

	return true;
}


//======================================================================
// 9. 파쿠르 (전신 클립 재생, 턱을 짚는 왼손)
//======================================================================

/**
 * 파쿠르가 시작·끝나는 순간 클립을 재생·정지
 *	- 이동 상태(모든 화면에 있음)가 바뀌는 것만 봄 -> 재생을 알리는 RPC가 없고, 서버와 맞추느라 다시 계산해도 다시 재생하지 않음
 *	- 지금 클립 시간에서 이동과 같은 배율로 재생 -> 몸의 이동과 손발이 맞음
 *	- 끝나면 클립이 이어서 재생되며 섞여 나감
 *	- 높은 담장을 넘으면 떨어지기 전부터 낙하 자세로 섞음 (떨어지는 시간이 짧아, 떨어진 뒤에 섞으면 너무 급하거나 낙하 자세가 보이지 않음)
 */
void UTPSCharacterAnimInstance::UpdateParkour()
{
	if (!bIsParkouring && !ParkourMontage) return;

	constexpr float DropBlendLead = 0.2f;	// 떨어지기 이만큼 전부터 (초)
	constexpr float DropBlendTime = 0.4f;	// 이 시간 동안 섞음 (초)

	const UTPSCharacterMovementComponent* MoveComp = CastChecked<UTPSCharacterMovementComponent>(MovementComponent);
	const FTPSParkourTarget&			  Parkour  = MoveComp->GetParkour();

	if (!ParkourMontage)
	{
		const FTPSParkourClip* Clip = MoveComp->GetParkourClip();

		if (Clip) ParkourMontage = PlaySlotAnimationAsDynamicMontage(Clip->Animation.Get(), FullBodySlotName, ParkourBlendInTime, ParkourBlendOutTime, Parkour.PlayRate, 1, -1.f, MoveComp->GetParkourTime());
	}
	else if (!bIsParkouring)
	{
		// 이미 섞여 나가는 중이면 그대로 이어짐
		Montage_Stop(ParkourBlendOutTime, ParkourMontage);

		ParkourMontage = nullptr;
	}
	else if (Parkour.bInAir && Parkour.bDropAtEnd && GetParkourClipTime() >= Parkour.EndTime - DropBlendLead * Parkour.PlayRate)
	{
		Montage_Stop(DropBlendTime, ParkourMontage);
	}
}

/**
 * 지금 파쿠르 클립의 시간
 *	- 'Montage_GetPosition'은 멈춘 몽타주면 섞여 나가는 중이어도 0을 돌려줌 -> 막 시작한 것으로 계산되어 총을 쥔 손이 처음 자리로 튐
 *	- 'GetInstanceForMontage'는 섞여 나가는 중인 것도 찾음
 */
float UTPSCharacterAnimInstance::GetParkourClipTime() const
{
	const FAnimMontageInstance* Instance = GetInstanceForMontage(ParkourMontage);

	return Instance ? Instance->GetPosition() : 0.f;
}

/**
 * 파쿠르 클립 밑에서 공중 자세를 유지할지
 *	- 이동 컴포넌트는 파쿠르 중에 낙하가 아니므로, 그대로 두면 클립 밑의 스테이트 머신이 착지 -> 서기로 넘어가 있다가 끝날 때 섞임
 *	- 턱을 지나기 전: 공중에서 잡았으면 / 지난 뒤: 넘고 떨어질 것이면
 *	- 클립 시간은 몽타주에서 읽음 (다른 화면은 이동 컴포넌트의 파쿠르 시간을 모름)
 */
bool UTPSCharacterAnimInstance::IsParkourInAir() const
{
	if (!bIsParkouring) return false;

	const UTPSCharacterMovementComponent* MoveComp = CastChecked<UTPSCharacterMovementComponent>(MovementComponent);
	const FTPSParkourTarget&			  Parkour  = MoveComp->GetParkour();
	const FTPSParkourClip*				  Clip	   = MoveComp->GetParkourClip();

	const bool bPastLedge = Clip && ParkourMontage && GetParkourClipTime() >= Clip->LedgeTime;

	return bPastLedge ? Parkour.bDropAtEnd : Parkour.bInAir;
}

/**
 * 턱을 짚은 왼손
 *	- 좌우·앞뒤: 클립의 손 위치 그대로 (이번 프레임 마네킹 자세), 얇은 담장이면 몸 전체가 이미 뒤에 있음 (파쿠르 대상의 HandGap)
 *	- 높이: 실제 턱의 높이 -> 턱이 클립보다 높거나 낮아도, 보이는 캐릭터의 팔 길이가 달라도 손이 턱을 향함
 *	- 세기: 짚는 시간 앞뒤로 FadeTime 동안 켜고 끔 (클립 시간)
 */
float UTPSCharacterAnimInstance::GetLedgeHand(FVector& OutLocation) const
{
	if (!bIsParkouring || !ParkourMontage) return 0.f;

	constexpr float FadeTime = 0.1f;

	const UTPSCharacterMovementComponent* MoveComp = CastChecked<UTPSCharacterMovementComponent>(MovementComponent);
	const FTPSParkourClip*				  Clip	   = MoveComp->GetParkourClip();

	if (!Clip) return 0.f;

	const FTPSParkourTarget& Parkour = MoveComp->GetParkour();

	const float Time  = GetParkourClipTime();
	const float Alpha = FMath::Clamp(FMath::Min(Time - Clip->HandStartTime, Clip->HandEndTime - Time) / FadeTime + 1.f, 0.f, 1.f);

	OutLocation   = GetSkelMeshComponent()->GetSocketLocation(TEXT("hand_l"));
	OutLocation.Z = Parkour.LedgeLocation.Z + LedgeHandHeight;

	return Alpha;
}

/**
 * 총을 눕혀 쥔 오른손 (높은 파쿠르)
 *	- 옮겨 간 정도: 시작하는 순간부터 고르게, 왼손이 짚은 조금 뒤에 턱에 도착 (총이 순식간에 옮겨지지 않게)
 *	- 세기: 손을 뗄 때까지 1, 뗀 뒤에는 파쿠르가 끝날 때까지 천천히 0 (바로 풀면 숙인 몸을 따라 총구가 아래로 향해 턱에 박힘)
 */
float UTPSCharacterAnimInstance::GetFlatWeaponAlpha(float& OutProgress) const
{
	OutProgress = 0.f;

	if (!bIsParkouring || !ParkourMontage) return 0.f;

	const UTPSCharacterMovementComponent* MoveComp = CastChecked<UTPSCharacterMovementComponent>(MovementComponent);
	const FTPSParkourTarget&			  Parkour  = MoveComp->GetParkour();
	const FTPSParkourClip*				  Clip	   = MoveComp->GetParkourClip();

	if (!Clip || !Parkour.bInAir) return 0.f;

	const float Time	   = GetParkourClipTime();
	const float ArriveTime = FMath::Lerp(Clip->HandStartTime, Clip->HandEndTime, 0.2f);

	OutProgress = FMath::Clamp((Time - Parkour.StartTime) / FMath::Max(ArriveTime - Parkour.StartTime, 0.01f), 0.f, 1.f);

	return FMath::Clamp((Parkour.EndTime - Time) / FMath::Max(Parkour.EndTime - Clip->HandEndTime, 0.01f), 0.f, 1.f);
}

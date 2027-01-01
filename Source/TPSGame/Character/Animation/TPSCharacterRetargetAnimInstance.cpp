// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Animation/TPSCharacterRetargetAnimInstance.h"
#include "Character/TPSCharacterBase.h"
#include "Character/Animation/TPSCharacterAnimInstance.h"
#include "Character/Movement/TPSCharacterMovementComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/TPSWeaponAimComponent.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Item/Weapon/Feed/TPSWeaponMagazineComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "HAL/IConsoleManager.h"

void UTPSCharacterRetargetAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	Character = Cast<ATPSCharacterBase>(TryGetPawnOwner());
}

void UTPSCharacterRetargetAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	// 생성 순서에 따라 초기화 때 캐릭터가 없을 수 있음
	if (!Character) Character = Cast<ATPSCharacterBase>(TryGetPawnOwner());

	const ATPSWeapon*				 Weapon = Character ? Character->GetWeapon() : nullptr;
	const UTPSCharacterAnimInstance* Source = Character ? Character->GetSourceAnimInstance() : nullptr;

	// 무장 비율 (숨은 마네킹이 없으면 무기가 있는지로 바로 정함)
	if (Character) ArmedAlpha = Source ? Source->GetArmedAlpha() : (Weapon ? 1.f : 0.f);

	// 땅에서 이동 중인 비율 (숨은 마네킹이 없으면 0)
	MoveAlpha = Source ? Source->GetMoveAlpha() : 0.f;

	UpdateSpineAim(DeltaSeconds, Weapon);
	UpdateLeftHandIK(Weapon);
	UpdateLedgeHandIK(Weapon);
	UpdateRecoilRoll(DeltaSeconds, Weapon);
}


//======================================================================
// 1. 상체 조준 보정 (TPS Spine Aim 노드 입력)
//======================================================================

/**
 * 상체 조준 보정 노드 입력 (계산은 AnimGraph의 TPS Spine Aim 노드가 이번 프레임 자세로)
 *	- 켜기/끄기: 사격 가능 여부를 SpineBlendTime 동안 0-1로 (노드의 Alpha)
 *	- 무기를 꺼낼 때: 총 잡는 자세가 다 잡힌 뒤에 켬 (팔이 내려가 있는 동안 켜면 아래를 향한 총구를 조준점에 맞추느라 허리가 크게 젖혀짐)
 *	- 무기를 넣을 때: 마지막 보정 각도 그대로 SpineBlendTime 동안 풀림 (총이 등으로 돌아가는 동안 계속 겨누면 허리가 총을 따라 꺾임)
 *	- 목표: 마네킹 ABP의 부드러운 조준점 (AO와 같은 목표 -> 반동 없음), 없으면 실제 조준점, 무기의 사격 컴포넌트가 영점·총구 튐을 적용
 *	- 총구: 오른손 뼈 기준 위치·방향 (총이 오른손에 붙어 있어 이 관계는 자세와 무관 -> 직전 프레임 값으로 읽어도 정확)
 *	- 조준점·몸 오른쪽 축은 메시 컴포넌트 공간 (메시의 -90° 배치와 무관)
 */
void UTPSCharacterRetargetAnimInstance::UpdateSpineAim(float DeltaSeconds, const ATPSWeapon* Weapon)
{
	const USkeletalMeshComponent* MeshComp = GetSkelMeshComponent();

	// 캐릭터가 없으면(에디터 미리보기) 바로 해제
	if (!MeshComp || !Character)
	{
		SpineBlend = 0.f;
		SpineAlpha = 0.f;

		return;
	}

	// 1. 켜기/끄기 가중치 (상체가 위아래를 따라가는 상태가 바뀌어도 자세 전환 동안 서서히, 비무장이거나 넣고 꺼내는 중이면 0으로)
	//	- 천천히 시작해 천천히 끝남 (일정한 빠르기로 켜면 꺼낸 직후 총이 덜 올라온 만큼 허리가 갑자기 젖혀졌다 멈춤)
	const float TargetAlpha  = (ArmedAlpha >= 1.f && !Character->IsSwitchingWeapon() && Character->CanAimUpperBody()) ? 1.f : 0.f;
	const float TargetWeight = Character->CanAimWeapon() ? 1.f : 0.f;
	const float BlendSpeed   = 1.f / FMath::Max(SpineBlendTime, KINDA_SMALL_NUMBER);

	// 겨누는 비율: 재장전 중에는 0 (위아래 각도만 따라감), 손이 총으로 돌아올 때 다시 1
	//	- 꺼져 있었으면 바로 맞추고, 꺼지는 동안에는 그대로 둠 (달리기·착지·꺼내기에서 켜고 꺼지는 움직임이 달라지지 않게)
	if		(SpineBlend <= 0.f)	AimBlend = TargetWeight;
	else if (TargetAlpha > 0.f) AimBlend = FMath::FInterpConstantTo(AimBlend, TargetWeight, DeltaSeconds, BlendSpeed);

	SpineAimWeight = FMath::SmoothStep(0.f, 1.f, AimBlend);

	SpineBlend = FMath::FInterpConstantTo(SpineBlend, TargetAlpha, DeltaSeconds, BlendSpeed);
	SpineAlpha = FMath::SmoothStep(0.f, 1.f, SpineBlend);
	bSpineHold = TargetAlpha <= 0.f && (bSpineHold || Character->GetActionState() == ETPSActionState::Stowing);

	// 무기를 넣었으면 마지막 입력 그대로 풀림
	if (SpineAlpha <= 0.f || !Weapon) return;

	// 2. 목표: 부드러운 조준점 (없으면 실제 조준점) -> 사격 컴포넌트가 영점·총구 튐을 적용한 총신 목표점
	const UTPSCharacterAnimInstance* Source = Character->GetSourceAnimInstance();

	FVector AimPointWorld;

	if (!Source || !Source->GetSmoothedAimPoint(AimPointWorld)) AimPointWorld = Weapon->GetAimComponent()->GetAimPoint();

	AimPointWorld = Weapon->GetFireComponent()->GetBarrelAimPoint(AimPointWorld);

	// 3. 노드 입력
	const FTransform& CompTM = MeshComp->GetComponentTransform();
	const FTransform  HandTM = MeshComp->GetSocketTransform(RightHandBoneName);

	SpineAimPoint		 = CompTM.InverseTransformPosition(AimPointWorld);
	SpineMuzzleLocation  = HandTM.InverseTransformPosition(Weapon->GetMuzzleLocation());
	SpineMuzzleDirection = HandTM.InverseTransformVectorNoScale(Weapon->GetMuzzleDirection()).GetSafeNormal();
	SpineBodyRight		 = CompTM.InverseTransformVectorNoScale(Character->GetActorRightVector()).GetSafeNormal();
	SpineFollowPitch	 = Source ? Source->GetSpinePitch() : 0.f;
}


//======================================================================
// 2. 왼손 IK
//======================================================================

// 재장전 왼손 IK 켜기/끄기 (비교용, 콘솔: TPS.LeftHandIK.Reload 0 = 탄창을 쥐는 자리·노리쇠 손잡이 목표 끔 -> 애니메이션 그대로, 1 = 켬)
//	- 평소 총열 덮개 IK(상체 동작 몽타주 가중치)는 그대로
static TAutoConsoleVariable<int32> CVarLeftHandReloadIK(
	TEXT("TPS.LeftHandIK.Reload"),
	1,
	TEXT("Reload left hand IK targets (MagazineGrip, BoltGrip). 0 = off (animation as is), 1 = on"),
	ECVF_Cheat);

/**
 * 왼손 IK
 *	- 목표 세 개를 가중치로 섞음
 *	  총열 덮개		: 1 - 상체 동작 몽타주 가중치 (살아 있을 때)
 *	  탄창을 쥐는 자리	: 재장전 몽타주 커브 MagazineGripCurveName
 *	  노리쇠 손잡이		: 재장전 몽타주 커브 BoltGripCurveName
 *	- 위치·회전 모두 같은 가중치 (IK 세기 = 가중치 합, 최대 1, 모두 0이면 애니메이션 그대로)
 *	  위치 = 소켓 위치의 가중치 평균 (오른손 뼈 기준: 총은 오른손에 붙어 있어 이 값은 자세와 무관)
 *	  회전 = 소켓 회전을 가중치로 섞은 값 x 손잡이 기준 손 회전 LeftHandGripRotation (리그 값, 세 목표 공통)
 *	  -> 손 방향은 소켓 회전으로 정함 (소켓 Details의 Relative Rotation을 바꾸면 손이 따라 돎)
 *	- 몽타주 가중치·커브는 몽타주가 재생되는 숨은 마네킹에서 읽음 (마네킹이 먼저 계산되므로 이번 프레임 값)
 *	  몽타주 Blend In/Out 동안 커브도 함께 섞임 -> IK도 몽타주와 같은 속도로 넘어감
 *	- 소켓이 없는 재장전 목표는 가중치 0, 숨은 마네킹이 없으면 몽타주·커브 0 (총열 덮개만)
 *	- 무기를 꺼내고 넣을 때: IK 세기를 무장 비율만큼만 (넣은 뒤에는 마지막 목표에서 서서히 풀림)
 */
void UTPSCharacterRetargetAnimInstance::UpdateLeftHandIK(const ATPSWeapon* Weapon)
{
	const USkeletalMeshComponent* MeshComp = GetSkelMeshComponent();

	// 캐릭터가 없거나(에디터 미리보기) 사망하면 바로 해제
	if (!MeshComp || !Character || Character->IsDead())
	{
		LeftHandIKAlpha = 0.f;

		return;
	}

	// 무기를 넣었으면 마지막 목표에서 서서히 풀림
	if (!Weapon)
	{
		LeftHandIKAlpha = FMath::Min(LeftHandIKAlpha, ArmedAlpha);

		return;
	}

	// 1. 가중치 (재장전 목표는 콘솔 TPS.LeftHandIK.Reload가 1일 때만, 커브 값은 측정 표시용으로 항상 읽음)
	const UTPSCharacterAnimInstance* Source = Character->GetSourceAnimInstance();

	FTransform MagazineGripTM;
	FTransform BoltGripTM;

	const bool bHasMagazineGrip = Weapon->GetMagazineGripTransform(MagazineGripTM);
	const bool bHasBoltGrip		= Weapon->GetBoltGripTransform(BoltGripTM);
	const bool bReloadTargets	= CVarLeftHandReloadIK.GetValueOnAnyThread() != 0;

	const float MagazineGripCurve = (Source && bHasMagazineGrip) ? FMath::Clamp(Source->GetCurveValue(MagazineGripCurveName), 0.f, 1.f) : 0.f;
	const float BoltGripCurve	  = (Source && bHasBoltGrip) ? FMath::Clamp(Source->GetCurveValue(BoltGripCurveName), 0.f, 1.f) : 0.f;

	// 몽타주 자체의 비율 (그래프에서 슬롯을 어떻게 섞는지와 무관 -> 재장전 중 앉고 일어설 때도 왼손이 총열 덮개로 끌려가지 않음)
	const float ActionWeight	   = Source ? FMath::Clamp(Source->CalcSlotMontageLocalWeight(ActionSlotName), 0.f, 1.f) : 0.f;
	const float FullBodyWeight	   = Source ? Source->GetFullBodyAlpha() : 0.f;	// 전신 동작(파쿠르)만큼 총을 놓음
	const float GripWeight		   = FMath::Max(1.f - ActionWeight - FullBodyWeight, 0.f);
	const float MagazineGripWeight = bReloadTargets ? MagazineGripCurve : 0.f;
	const float BoltGripWeight	   = bReloadTargets ? BoltGripCurve : 0.f;
	const float TotalWeight		   = GripWeight + MagazineGripWeight + BoltGripWeight;

	LeftHandIKAlpha = FMath::Min(TotalWeight, 1.f) * ArmedAlpha;

	// 가중치 확인용 글자 (커브가 실제로 읽히는지, 내 캐릭터만: 모든 캐릭터가 같은 줄에 쓰므로 섞이지 않게)
	if (bDrawLeftHandIKDebug && GEngine && Character->IsLocallyControlled())
	{
		GEngine->AddOnScreenDebugMessage(7002, 0.f, FColor::Cyan,
			FString::Printf(TEXT("LeftHandIK  HandguardGrip=%.2f  MagazineGrip=%.2f  BoltGrip=%.2f  Alpha=%.2f"), GripWeight, MagazineGripWeight, BoltGripWeight, LeftHandIKAlpha));
	}

	const FTransform GripTM			  = Weapon->GetHandguardGripTransform();
	const FQuat		 GripRotationQuat = LeftHandGripRotation.Quaternion();

	// 2. 측정 표시 (IK 세기가 0이어도 표시)
	if (bShowLeftHandGripCapture) ShowLeftHandCapture(Weapon, MagazineGripCurve, BoltGripCurve, MagazineGripWeight);

	if (TotalWeight <= 0.f) return;

	// 3. 목표 위치: 가중치 평균 -> 오른손 뼈 기준
	const FTransform RightHandTM = MeshComp->GetSocketTransform(RightHandBoneName);

	const FVector TargetLocation = (GripTM.GetLocation() * GripWeight
		+ MagazineGripTM.GetLocation() * MagazineGripWeight
		+ BoltGripTM.GetLocation() * BoltGripWeight) / TotalWeight;

	LeftHandIKLocation = RightHandTM.InverseTransformPosition(TargetLocation);

	// 4. 목표 회전: 소켓 회전을 가중치로 섞음 (앞에서부터 누적 가중치 비율로 Slerp = 가중 평균) x 손잡이 기준 손 회전 -> 컴포넌트 공간
	FQuat SocketQuat  = GripTM.GetRotation();
	float BlendWeight = GripWeight;

	auto BlendRotation = [&SocketQuat, &BlendWeight](const FQuat& Quat, float Weight)
		{
			if (Weight <= 0.f) return;

			BlendWeight += Weight;
			SocketQuat  =  FQuat::Slerp(SocketQuat, Quat, Weight / BlendWeight);
		};

	BlendRotation(MagazineGripTM.GetRotation(), MagazineGripWeight);
	BlendRotation(BoltGripTM.GetRotation(), BoltGripWeight);

	LeftHandIKRotation = (MeshComp->GetComponentQuat().Inverse() * SocketQuat * GripRotationQuat).Rotator();

	// 5. 확인용 표시 (직전 프레임 최종 자세)
	if (bDrawLeftHandIKDebug)
	{
		const UWorld* World = GetWorld();

		DrawDebugSphere(World, TargetLocation, 3.f, 8, FColor::Green);								// 최종 목표
		DrawDebugSphere(World, MeshComp->GetSocketLocation(LeftHandBoneName), 3.f, 8, FColor::Red);	// 실제 왼손 뼈

		if (MagazineGripWeight > 0.f) DrawDebugSphere(World, MagazineGripTM.GetLocation(), 2.f, 8, FColor::Blue);	// 탄창을 쥐는 자리
		if (BoltGripWeight > 0.f)	  DrawDebugSphere(World, BoltGripTM.GetLocation(), 2.f, 8, FColor::Cyan);		// 노리쇠 손잡이
	}
}


/**
 * 턱을 짚는 손 (파쿠르)
 *	- 목표 위치와 세기는 마네킹 애님 인스턴스가 클립의 손 위치로 계산
 *	- 보이는 캐릭터는 팔이 마네킹보다 짧아 같은 자세로는 손이 턱에 닿지 않음 -> 닿을 만큼 몸을 내림 (LedgeBodyOffset)
 *	  시작한 바닥에서 떠 있는 높이까지만 내림 (발이 바닥에 묻히지 않게)
 *	- 팔 길이: 메시의 기본 자세에서 읽음 (캐릭터가 바뀌어도 맞음)
 *	- 어깨: 직전 프레임 자세에서 그때 내린 만큼을 되돌린 위치
 *	- 오른손(높은 파쿠르만): 왼손을 좌우로 뒤집은 자리에 (두 손 클립은 양손이 같은 때 좌우 같은 거리를 짚음)
 *	  무장이면 총을 눕혀 쥔 채로, 비무장이면 왼손과 같은 세기로 위치만 맞추고 손 방향은 클립 그대로
 */
void UTPSCharacterRetargetAnimInstance::UpdateLedgeHandIK(const ATPSWeapon* Weapon)
{
	const UTPSCharacterAnimInstance* Source = Character ? Character->GetSourceAnimInstance() : nullptr;

	FVector		HandLocation = FVector::ZeroVector;
	const float	Alpha		 = Source ? Source->GetLedgeHand(HandLocation) : 0.f;

	if (Alpha > 0.f)
	{
		constexpr double ReachRatio = 1.05;	// 팔 길이의 이 비율까지는 몸을 내리지 않음 (나머지는 IK 노드가 팔을 조금 늘림)
		constexpr double MaxDrop	= 12.0;	// 몸을 내리는 최대 거리 (cm)

		const USkeletalMeshComponent*		  MeshComp = GetSkelMeshComponent();
		const UTPSCharacterMovementComponent* MoveComp = Character->GetCharacterMovement<UTPSCharacterMovementComponent>();

		// 팔 길이와 어깨
		const FName				  ForearmName  = MeshComp->GetParentBone(LeftHandBoneName);
		const FName				  UpperArmName = MeshComp->GetParentBone(ForearmName);
		const FReferenceSkeleton& RefSkeleton  = MeshComp->GetSkeletalMeshAsset()->GetRefSkeleton();

		auto GetBoneLength = [&RefSkeleton](FName BoneName) { return RefSkeleton.GetRefBonePose()[RefSkeleton.FindBoneIndex(BoneName)].GetTranslation().Size(); };

		const double  Reach	   = (GetBoneLength(ForearmName) + GetBoneLength(LeftHandBoneName)) * ReachRatio;
		const FVector Shoulder = MeshComp->GetSocketTransform(UpperArmName, RTS_Component).GetLocation() - LedgeBodyOffset * LedgeHandIKAlpha;

		LedgeHandIKLocation = MeshComp->GetComponentTransform().InverseTransformPosition(HandLocation);

		// 어깨가 손보다 높아도 되는 한계 = 팔 길이와 수평 거리로 만든 직각삼각형의 높이
		const FVector ToHand	= LedgeHandIKLocation - Shoulder;
		const double  MaxHeight = FMath::Sqrt(FMath::Max(FMath::Square(Reach) - ToHand.SizeSquared2D(), 0.0));
		const double  Lift		= FMath::Max(MoveComp->GetActorFeetLocation().Z - MoveComp->GetParkour().StartLocation.Z, 0.0);

		LedgeBodyOffset.Z = -FMath::Clamp(-ToHand.Z - MaxHeight, 0.0, FMath::Min(MaxDrop, Lift));
	}

	LedgeHandIKAlpha = Alpha;

	// 오른손 (높은 파쿠르가 아니면 0)
	const bool	bWasActive = LedgeRightHandRotationAlpha > 0.f;
	float		Progress   = 0.f;
	const float FlatAlpha  = Source ? Source->GetFlatWeaponAlpha(Progress) : 0.f;

	LedgeRightHandRotationAlpha = Weapon ? FlatAlpha : 0.f;

	if (FlatAlpha <= 0.f)
	{
		LedgeRightHandIKAlpha = 0.f;

		return;
	}

	const USkeletalMeshComponent* MeshComp = GetSkelMeshComponent();

	// 짚을 자리: 왼손의 자리를 몸 가운데에서 좌우로 뒤집음
	const FVector BodyRight			= Character->GetActorRightVector();
	const double  LeftHandSide		= FVector::DotProduct(HandLocation - Character->GetActorLocation(), BodyRight);
	const FVector RightHandLocation = HandLocation - BodyRight * (LeftHandSide * 2.0);
	const FVector LedgeLocation		= MeshComp->GetComponentTransform().InverseTransformPosition(RightHandLocation);

	// 비무장: 왼손과 함께 짚고 뗌
	if (!Weapon)
	{
		LedgeRightHandIKLocation = LedgeLocation;
		LedgeRightHandIKAlpha	 = Alpha;

		return;
	}

	// 무장: 시작한 순간의 손에서 턱까지 고르게 옮김 (숙이는 상체를 따라 총이 흔들리지 않음), 도착한 뒤에는 왼손과 함께 뗌
	if (!bWasActive) LedgeRightHandStart = MeshComp->GetSocketTransform(RightHandBoneName, RTS_Component);

	LedgeRightHandIKLocation = FMath::Lerp(LedgeRightHandStart.GetLocation(), LedgeLocation, static_cast<double>(Progress));
	LedgeRightHandIKAlpha	 = Progress < 1.f ? 1.f : Alpha;

	// 방향: 총구(+Y)는 장애물 쪽, 총 윗면(+Z)은 왼쪽 -> 그렇게 놓인 총을 쥔 손의 회전 (손과 총의 관계는 자세와 무관)
	const FVector Forward	   = -Character->GetCharacterMovement<UTPSCharacterMovementComponent>()->GetParkour().WallNormal;
	const FVector Left		   = FVector::CrossProduct(Forward, FVector::UpVector);
	const FQuat	  FlatWeapon   = FRotationMatrix::MakeFromYZ(Forward, Left).ToQuat();
	const FQuat	  HandInWeapon = Weapon->GetActorQuat().Inverse() * MeshComp->GetSocketQuaternion(RightHandBoneName);
	const FQuat	  FlatHand	   = MeshComp->GetComponentQuat().Inverse() * FlatWeapon * HandInWeapon;

	LedgeRightHandIKRotation = FQuat::Slerp(LedgeRightHandStart.GetRotation(), FlatHand, Progress).Rotator();
}


//======================================================================
// 3. 정조준 반동의 기울기
//======================================================================

/**
 * 정조준 사격 때 총이 총신을 축으로 기우는 회전 (AnimGraph의 Transform (Modify) Bone이 오른손에 더함)
 *	- 방향: 부드럽게 이어지는 무작위 값('PerlinNoise1D', -1 ~ 1)으로 좌우를 천천히 오감 (발마다 튀면 멀미가 남)
 *	- 크기: 총구가 위로 튄 만큼, 커질 때는 빠르게 줄어들 때는 천천히 -> 연사 중에 유지되고 멈추면 풀림
 *	- 총신을 축으로 돌리므로 총이 향하는 방향은 그대로
 *	- 총신 방향은 직전 프레임 값 (한 프레임 차이는 작은 기울기에서 드러나지 않음)
 */
void UTPSCharacterRetargetAnimInstance::UpdateRecoilRoll(float DeltaSeconds, const ATPSWeapon* Weapon)
{
	constexpr float RiseSpeed   = 20.f;	// 기우는 빠르기
	constexpr float WanderSpeed = 1.5f;	// 방향이 바뀌는 빠르기 (클수록 급함)
	constexpr float WanderGain  = 1.5f;	// 노이즈가 대부분 작은 값이라 키움 (-1 ~ 1을 넘는 값은 자름)

	const USkeletalMeshComponent* MeshComp = GetSkelMeshComponent();

	// 무기가 없으면(에디터 미리보기 포함) 바로 해제
	if (!MeshComp || !Weapon)
	{
		RecoilRollKick	   = 0.f;
		RecoilRollRotation = FRotator::ZeroRotator;

		return;
	}

	const float Kick  = Weapon->GetAimComponent()->IsOwnerScoped() ? FMath::Max(Weapon->GetFireComponent()->GetBarrelRise(), 0.f) : 0.f;
	const float Speed = Kick > RecoilRollKick ? RiseSpeed : RecoilRollReturnSpeed;

	RecoilRollKick = FMath::Lerp(RecoilRollKick, Kick, 1.f - FMath::Exp(-Speed * DeltaSeconds));

	// 지금 기우는 방향 (-1 ~ 1)
	const float Time   = static_cast<float>(GetWorld()->GetTimeSeconds() * WanderSpeed);
	const float Wander = FMath::Clamp(FMath::PerlinNoise1D(Time) * WanderGain, -1.f, 1.f);

	// 총신을 축으로 한 회전
	const FVector Barrel = MeshComp->GetComponentTransform().InverseTransformVectorNoScale(Weapon->GetMuzzleDirection()).GetSafeNormal();

	RecoilRollRotation = FQuat(Barrel, FMath::DegreesToRadians(RecoilRollKick * RecoilRollScale * Wander)).Rotator();
}


//======================================================================
// 확인·측정 표시 (디버깅)
//======================================================================

/**
 * 소켓 측정 표시 (직전 프레임 최종 자세, 내 캐릭터만, 값만 보여 줌)
 *	- 총열 덮개 기준 손 회전: 회전 노드가 없거나 꺼진 상태에서 ADS Idle로 서서 읽은 값을 LeftHandGripRotation에 입력
 *	- MagazineGrip·BoltGrip: 지금 손을 그대로 재현하는 소켓 값 (부모 뼈 기준 = 소켓 Details의 Relative Location / Rotation X·Y·Z)
 *	  콘솔 TPS.LeftHandIK.Reload 0(애니메이션 손) + TPS.Reload.Hold로 멈춘 순간에 읽어 소켓에 넣으면 1로 켰을 때 같은 손
 *	- 손 탄창 소켓 (캐릭터 MagazineSocketName, 왼손 뼈 기준): 손 탄창이 지금 총의 탄창 자리에 정확히 겹치는 값
 *	  탄창을 쥐는 IK가 다 켜진 순간(MagOut·MagIn, MagazineGrip 가중치 1)에 재면 두 순간 모두 바꿔치기가 튀지 않음
 */
void UTPSCharacterRetargetAnimInstance::ShowLeftHandCapture(const ATPSWeapon* Weapon, float MagazineGripCurve, float BoltGripCurve, float MagazineGripWeight) const
{
	const USkeletalMeshComponent* MeshComp = GetSkelMeshComponent();

	if (!GEngine || !MeshComp || !Character->IsLocallyControlled()) return;

	const FTransform HandTM   = MeshComp->GetSocketTransform(LeftHandBoneName);
	const FRotator	 Captured = (Weapon->GetHandguardGripTransform().GetRotation().Inverse() * HandTM.GetRotation()).Rotator();

	GEngine->AddOnScreenDebugMessage(7001, 0.f, FColor::Yellow,
		FString::Printf(TEXT("LeftHandGripRotation  P=%.2f  Y=%.2f  R=%.2f"), Captured.Pitch, Captured.Yaw, Captured.Roll));

	// 소켓 값 한 줄 (Label: 소켓 이름과 지금 가중치)
	auto ShowSocket = [](int32 Key, const FString& Label, const FTransform& Relative)
		{
			const FVector  Location = Relative.GetLocation();
			const FRotator Rotation = Relative.Rotator();

			GEngine->AddOnScreenDebugMessage(Key, 0.f, FColor::Yellow,
				FString::Printf(TEXT("%s  Location X=%.2f Y=%.2f Z=%.2f  Rotation X=%.2f Y=%.2f Z=%.2f"),
					*Label, Location.X, Location.Y, Location.Z, Rotation.Roll, Rotation.Pitch, Rotation.Yaw));
		};

	// 손 회전 = 소켓 회전 x LeftHandGripRotation -> 소켓 회전 = 손 회전 x LeftHandGripRotation의 역
	const FTransform SocketTarget(HandTM.GetRotation() * LeftHandGripRotation.Quaternion().Inverse(), HandTM.GetLocation());

	const FName MagazineGripName = Weapon->GetMagazineGripSocketName();
	const FName BoltGripName	 = Weapon->GetBoltGripSocketName();

	FTransform Relative;

	if (Weapon->GetSocketRelativeTransform(MagazineGripName, SocketTarget, Relative)) ShowSocket(7003, FString::Printf(TEXT("%s (curve %.2f)"), *MagazineGripName.ToString(), MagazineGripCurve), Relative);
	if (Weapon->GetSocketRelativeTransform(BoltGripName, SocketTarget, Relative))	  ShowSocket(7004, FString::Printf(TEXT("%s (curve %.2f)"), *BoltGripName.ToString(), BoltGripCurve), Relative);

	// 손 탄창 소켓
	const FName						   HandMagazineName   = Character->GetMagazineSocketName();
	const UTPSWeaponMagazineComponent* MagazineComp		  = Weapon->GetMagazineComponent();
	const USkeletalMeshSocket*		   HandMagazineSocket = MeshComp->GetSocketByName(HandMagazineName);

	FTransform GunMagazineTM;

	if (MagazineComp && HandMagazineSocket && MagazineComp->GetGunMagazineTransform(GunMagazineTM))
	{
		ShowSocket(7005, FString::Printf(TEXT("%s (hand, MagazineGrip %.2f)"), *HandMagazineName.ToString(), MagazineGripWeight),
			GunMagazineTM.GetRelativeTransform(MeshComp->GetSocketTransform(HandMagazineSocket->BoneName)));
	}
}

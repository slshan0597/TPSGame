// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/AnimNode_TPSCharacterSpine.h"

void FAnimNode_TPSCharacterSpine::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
	Super::Initialize_AnyThread(Context);

	CurrentDistanceAlpha = -1.f;
}

void FAnimNode_TPSCharacterSpine::UpdateInternal(const FAnimationUpdateContext& Context)
{
	Super::UpdateInternal(Context);

	DeltaTime = Context.GetDeltaTime();
}

void FAnimNode_TPSCharacterSpine::InitializeBoneReferences(const FBoneContainer& RequiredBones)
{
	HandBone.Initialize(RequiredBones);
	PivotBone.Initialize(RequiredBones);

	for (FBoneReference& Bone : SpineBones) Bone.Initialize(RequiredBones);
}

bool FAnimNode_TPSCharacterSpine::IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones)
{
	if (SpineBones.IsEmpty() || !HandBone.IsValidToEvaluate(RequiredBones) || !PivotBone.IsValidToEvaluate(RequiredBones)) return false;

	for (const FBoneReference& Bone : SpineBones)
	{
		if (!Bone.IsValidToEvaluate(RequiredBones)) return false;
	}

	return true;
}

/**
 * 상체 조준 보정 (이번 프레임 자세 기준, 누적 없음)
 *	1. 이번 프레임 총구: 오른손 뼈 x 손 기준 총구
 *	2. 목표 방향: 총구가 가슴에서 옆으로 떨어진 만큼 조준점도 옮겨 놓고 가슴에서 겨눔 (가까워도 떨리지 않음)
 *	3. 비틀기(좌우, 축 = 몸 오른쪽 축과 총 방향에 수직) -> 숙이기(상하)
 *	4. 안전 한도
 *	5. 가까운 조준점일수록 약하게 (약화 값은 시간에 따라 부드럽게, 깊이 보간의 빠른 구간이 이 거리에 걸려도 툭 바뀌지 않게)
 *	6. 허리 뼈마다 같은 회전을 자기 위치 중심으로 차례로 적용 (부모가 움직인 만큼 자식에 반영) -> 총 방향 회전 = 목표 회전
 */
void FAnimNode_TPSCharacterSpine::EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms)
{
	const FBoneContainer& BoneContainer = Output.Pose.GetPose().GetBoneContainer();

	// 1. 이번 프레임 총구
	const FTransform HandTM    = Output.Pose.GetComponentSpaceTransform(HandBone.GetCompactPoseIndex(BoneContainer));
	const FVector	 Chest	   = Output.Pose.GetComponentSpaceTransform(PivotBone.GetCompactPoseIndex(BoneContainer)).GetLocation();
	const FVector	 Muzzle    = HandTM.TransformPosition(MuzzleLocationInHand);
	const FVector	 MuzzleDir = HandTM.TransformVectorNoScale(MuzzleDirectionInHand).GetSafeNormal();

	// 2. 목표 방향
	const FVector Offset	 = Muzzle - Chest;
	const FVector SideOffset = Offset - MuzzleDir * FVector::DotProduct(Offset, MuzzleDir);
	const FVector ToTarget	 = AimPoint - SideOffset - Chest;
	const FVector TargetDir  = ToTarget.GetSafeNormal();

	if (TargetDir.IsNearlyZero() || MuzzleDir.IsNearlyZero()) return;

	// 3. 비틀기 -> 숙이기
	const FVector TwistAxis		= FVector::CrossProduct(BodyRight.GetSafeNormal(), MuzzleDir).GetSafeNormal();
	const FVector TargetOnPlane = (TargetDir - TwistAxis * FVector::DotProduct(TargetDir, TwistAxis)).GetSafeNormal();

	FQuat Desired;

	if (!TwistAxis.IsNearlyZero() && !TargetOnPlane.IsNearlyZero())
	{
		const FQuat Twist = FQuat::FindBetweenNormals(MuzzleDir, TargetOnPlane);
		const FQuat Bend  = FQuat::FindBetweenNormals(TargetOnPlane, TargetDir);

		Desired = Bend * Twist;		// 비틀기 먼저, 다음 숙이기
	}
	else
	{
		// 총이 몸의 옆 방향과 평행하거나 목표가 비틀기 축 방향인 비정상 자세: 가장 짧은 회전
		Desired = FQuat::FindBetweenNormals(MuzzleDir, TargetDir);
	}

	// 4. 안전 한도
	const double MaxRadians = FMath::DegreesToRadians(MaxAngle);

	if (Desired.GetAngle() > MaxRadians) Desired = FQuat(Desired.GetRotationAxis(), MaxRadians);

	// 5. 가까운 조준점일수록 약하게 (처음에는 바로 맞춤)
	const float TargetDistanceAlpha = FMath::GetMappedRangeValueClamped(FVector2f(NearDistance, FarDistance), FVector2f(0.f, 1.f), ToTarget.Size());

	CurrentDistanceAlpha = CurrentDistanceAlpha < 0.f
		? TargetDistanceAlpha
		: FMath::FInterpTo(CurrentDistanceAlpha, TargetDistanceAlpha, DeltaTime, DistanceBlendSpeed);

	if (CurrentDistanceAlpha <= 0.f) return;

	// 뼈 하나 몫 (같은 회전을 뼈 수만큼 차례로 더하면 전체 보정)
	const FQuat BoneRotation = FQuat::Slerp(FQuat::Identity, Desired, CurrentDistanceAlpha / SpineBones.Num());

	// 6. 허리 뼈에 차례로 적용
	//	- 'A * B'		: A를 적용한 뒤 B를 적용
	//	- PivotRotation	: 뼈 위치를 중심으로 회전 (원점으로 옮김 -> 회전 -> 제자리로)
	//	- Accumulated	: 앞의(부모) 뼈들이 돈 만큼, 다음 뼈의 원래 자세에 먼저 반영
	FTransform Accumulated = FTransform::Identity;

	for (const FBoneReference& Bone : SpineBones)
	{
		const FCompactPoseBoneIndex BoneIndex	  = Bone.GetCompactPoseIndex(BoneContainer);
		const FTransform			BoneTM		  = Output.Pose.GetComponentSpaceTransform(BoneIndex) * Accumulated;
		const FVector				Pivot		  = BoneTM.GetLocation();
		const FTransform			PivotRotation = FTransform(-Pivot) * FTransform(BoneRotation) * FTransform(Pivot);

		OutBoneTransforms.Add(FBoneTransform(BoneIndex, BoneTM * PivotRotation));

		Accumulated = Accumulated * PivotRotation;
	}
}

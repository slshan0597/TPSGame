// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Animation/AnimNode_TPSCharacterSpine.h"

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
 *	2. 허리를 돌리면 가슴과 총도 옮겨 감 -> 옮겨 간 자리에서 다시 겨누기를 SolveCount번 반복 (한 번만 하면 크게 숙일수록 총구가 조준점을 벗어남)
 *	3. 목표 방향: 총구가 가슴에서 옆으로 떨어진 만큼 조준점도 옮겨 놓고 가슴에서 겨눔 (가까워도 떨리지 않음)
 *	4. 비틀기(좌우, 축 = 몸 오른쪽 축과 총 방향에 수직) -> 숙이기(상하)
 *	5. 안전 한도, 유지(bHold) 중이면 계산한 값 대신 마지막 보정 각도를 씀
 *	6. 허리 뼈마다 같은 회전을 자기 위치 중심으로 차례로 적용 (부모가 움직인 만큼 자식에 반영) -> 총 방향 회전 = 목표 회전
 */
void FAnimNode_TPSCharacterSpine::EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms)
{
	const FBoneContainer& BoneContainer = Output.Pose.GetPose().GetBoneContainer();

	// 1. 이번 프레임 총구
	const FTransform HandTM    = Output.Pose.GetComponentSpaceTransform(HandBone.GetCompactPoseIndex(BoneContainer));
	const FVector	 Chest     = Output.Pose.GetComponentSpaceTransform(PivotBone.GetCompactPoseIndex(BoneContainer)).GetLocation();
	const FVector	 Muzzle    = HandTM.TransformPosition(MuzzleLocationInHand);
	const FVector	 MuzzleDir = HandTM.TransformVectorNoScale(MuzzleDirectionInHand).GetSafeNormal();

	if (MuzzleDir.IsNearlyZero()) return;

	const FVector Offset	 = Muzzle - Chest;
	const FVector SideOffset = Offset - MuzzleDir * FVector::DotProduct(Offset, MuzzleDir);
	const FVector TwistAxis  = FVector::CrossProduct(BodyRight.GetSafeNormal(), MuzzleDir).GetSafeNormal();
	const double  MaxRadians = FMath::DegreesToRadians(MaxAngle);

	// 겨누지 않을 때의 회전: 몸의 오른쪽 축으로 위아래만 (위를 보면 뒤로 젖힘)
	const FQuat FollowRotation(BodyRight.GetSafeNormal(), -FMath::DegreesToRadians(FollowPitch));

	// 2. 반복 (Accumulated: 직전 계산에서 허리가 돈 만큼 가슴·총이 옮겨 간 변환)
	constexpr int32 SolveCount  = 3;
	FTransform		Accumulated = FTransform::Identity;

	for (int32 SolveIndex = 0; SolveIndex < SolveCount; ++SolveIndex)
	{
		// 3. 목표 방향
		const FVector MovedChest	  = Accumulated.TransformPosition(Chest);
		const FVector MovedSideOffset = Accumulated.TransformVectorNoScale(SideOffset);
		const FVector TargetDir		  = (AimPoint - MovedSideOffset - MovedChest).GetSafeNormal();

		if (TargetDir.IsNearlyZero()) break;

		// 4. 비틀기 -> 숙이기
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

		// 5. 안전 한도, 겨누는 비율 (재장전 중에는 총이 기울어 있어 총에 맞추면 허리가 비틀림 -> 위아래 각도만)
		if (Desired.GetAngle() > MaxRadians) Desired = FQuat(Desired.GetRotationAxis(), MaxRadians);
		if (AimWeight < 1.f)				 Desired = FQuat::Slerp(FollowRotation, Desired, AimWeight);

		if (bHold) Desired		= LastRotation;
		else	   LastRotation = Desired;

		// 뼈 하나 몫 (같은 회전을 뼈 수만큼 차례로 더하면 전체 보정)
		const FQuat BoneRotation = FQuat::Slerp(FQuat::Identity, Desired, 1.f / SpineBones.Num());

		// 6. 허리 뼈에 차례로 적용 (매번 원래 자세에서 다시 계산, 마지막 결과만 남음)
		//	- 'A * B'		: A를 적용한 뒤 B를 적용
		//	- PivotRotation	: 뼈 위치를 중심으로 회전 (원점으로 옮김 -> 회전 -> 제자리로)
		//	- Accumulated	: 앞의(부모) 뼈들이 돈 만큼, 다음 뼈의 원래 자세에 먼저 반영
		Accumulated = FTransform::Identity;
		OutBoneTransforms.Reset();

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
}

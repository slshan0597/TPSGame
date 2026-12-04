// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/TPSCharacterRetargetAnimInstance.h"
#include "Character/TPSCharacterBase.h"
#include "Weapon/TPSWeapon.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Character/TPSCharacterAnimInstance.h"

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

	const ATPSWeapon* Weapon = Character ? Character->GetWeapon() : nullptr;

	UpdateSpineAim(DeltaSeconds, Weapon);
	UpdateLeftHandIK(DeltaSeconds, Weapon);
}

/**
 * 상체 조준 보정 (매 프레임 직접 계산, 누적 없음, 총 방향이 목표 방향과 정확히 일치)
 *	- 직전 프레임에 적용한 보정을 되돌려 "보정 전" 총 방향을 구함
 *	  (허리 뼈 회전은 컴포넌트 공간에서 차례로 더해지므로 총 방향은 정확히 "보정 전체 x 원래 방향")
 *	- 회전은 두 단계: 상체 비틀기(척추를 따라 좌우) -> 숙이기/젖히기(상하)
 *	  비틀기 축은 몸의 오른쪽 축과 총 방향에 모두 수직 (= 총을 든 상체의 위쪽 축)
 *	  총은 상체와 거의 직각이라 위/아래 끝에서도 각도가 튀지 않고, 몸이 옆으로 기울지 않음
 *	- 목표 기준: 가슴 + 총구 옆 오프셋만큼 옮긴 조준점 (가까워도 떨리지 않음)
 *	- 모든 계산은 메시 컴포넌트 공간 (메시의 -90° 배치와 무관)
 */
void UTPSCharacterRetargetAnimInstance::UpdateSpineAim(float DeltaSeconds, const ATPSWeapon* Weapon)
{
	const USkeletalMeshComponent* MeshComp = GetSkelMeshComponent();

	// 무기가 없으면(에디터 미리보기 포함) 바로 해제
	if (!MeshComp || !Weapon)
	{
		SpineAlpha		  = 0.f;
		SpineCorrection   = FQuat::Identity;
		SpineBoneRotation = FRotator::ZeroRotator;

		return;
	}

	// 1. 켜기/끄기 가중치 (사격 가능 상태가 바뀌어도 자세 전환 동안 서서히)
	const float TargetAlpha = Character->CanFireNow() ? 1.f : 0.f;

	SpineAlpha = FMath::FInterpConstantTo(SpineAlpha, TargetAlpha, DeltaSeconds, 1.f / FMath::Max(SpineBlendTime, KINDA_SMALL_NUMBER));

	FQuat TargetCorrection = FQuat::Identity;

	if (SpineAlpha > 0.f)
	{
		// 2. 컴포넌트 공간 값 (직전 프레임 최종 자세 기준)
		//	- 목표: 마네킹 ABP의 부드러운 조준점 (AO와 같은 목표 -> AO 지연을 메우지 않아 반동 없음), 없으면 실제 조준점
		FVector AimPointWorld;

		if (!GetSourceSmoothedAimPoint(AimPointWorld)) AimPointWorld = Weapon->GetAimPoint();

		// 영점: 영점 거리에서 크로스헤어에 맞도록 총신을 살짝 위로
		AimPointWorld = Weapon->GetZeroedAimPoint(AimPointWorld);

		const FTransform& CompTM	= MeshComp->GetComponentTransform();
		const FVector	  Chest		= CompTM.InverseTransformPosition(MeshComp->GetSocketLocation(SpinePivotBoneName));
		const FVector	  Muzzle	= CompTM.InverseTransformPosition(Weapon->GetMuzzleLocation());
		const FVector	  MuzzleDir = CompTM.InverseTransformVectorNoScale(Weapon->GetMuzzleDirection()).GetSafeNormal();
		const FVector	  AimPoint  = CompTM.InverseTransformPosition(AimPointWorld);
		const FVector	  BodyRight = CompTM.InverseTransformVectorNoScale(Character->GetActorRightVector()).GetSafeNormal();

		// 3. 직전 보정을 되돌린 "보정 전" 총 방향과 가슴 -> 총구 벡터
		const FQuat	  Undo		 = SpineCorrection.Inverse();
		const FVector BaseDir	 = Undo.RotateVector(MuzzleDir);
		const FVector BaseOffset = Undo.RotateVector(Muzzle - Chest);

		// 4. 목표 방향: 총구가 가슴에서 옆으로 떨어진 만큼 조준점도 옮겨 놓고 가슴에서 겨눔
		const FVector SideOffset = BaseOffset - BaseDir * FVector::DotProduct(BaseOffset, BaseDir);
		const FVector ToTarget	 = AimPoint - SideOffset - Chest;
		const FVector TargetDir  = ToTarget.GetSafeNormal();

		if (!TargetDir.IsNearlyZero() && !BaseDir.IsNearlyZero())
		{
			// 5. 상체 비틀기 축 (몸의 오른쪽 축과 총 방향에 모두 수직)
			const FVector TwistAxis		= FVector::CrossProduct(BodyRight, BaseDir).GetSafeNormal();
			const FVector TargetOnPlane = (TargetDir - TwistAxis * FVector::DotProduct(TargetDir, TwistAxis)).GetSafeNormal();

			FQuat Desired;

			if (!TwistAxis.IsNearlyZero() && !TargetOnPlane.IsNearlyZero())
			{
				// 6. 비틀기(좌우): 총 방향 -> 목표 방향을 비틀기 축에 수직인 면에 내린 방향
				const FQuat Twist = FQuat::FindBetweenNormals(BaseDir, TargetOnPlane);

				// 7. 숙이기/젖히기(상하): 비튼 총 방향 -> 목표 방향
				const FQuat Bend = FQuat::FindBetweenNormals(TargetOnPlane, TargetDir);

				Desired = Bend * Twist;		// 비틀기 먼저, 다음 숙이기
			}
			else
			{
				// 총이 몸의 옆 방향과 평행하거나 목표가 비틀기 축 방향인 비정상 자세: 가장 짧은 회전
				Desired = FQuat::FindBetweenNormals(BaseDir, TargetDir);
			}

			// 8. 안전 한도 (정상 범위에서는 걸리지 않음)
			const double MaxAngle = FMath::DegreesToRadians(SpineMaxAngle);

			if (Desired.GetAngle() > MaxAngle) Desired = FQuat(Desired.GetRotationAxis(), MaxAngle);

			// 9. 가중치: 켜기/끄기 x 가까운 조준점일수록 약하게
			const float DistanceAlpha = FMath::GetMappedRangeValueClamped(FVector2f(SpineNearDistance, SpineFarDistance), FVector2f(0.f, 1.f), ToTarget.Size());

			TargetCorrection = FQuat::Slerp(FQuat::Identity, Desired, SpineAlpha * DistanceAlpha);
		}
	}

	// 10. 목표 회전을 부드럽게 따라감 (조준점이 순간 이동해도 툭 튀지 않게, 누적이 아니라 목표값을 따라감)
	SpineCorrection = FQuat::Slerp(SpineCorrection, TargetCorrection, FMath::Clamp(DeltaSeconds * SpineCorrectionSpeed, 0.f, 1.f));

	SpineCorrection.Normalize();

	// 11. 뼈 하나 몫 (같은 회전을 뼈 수만큼 차례로 더하면 전체 보정이 됨)
	SpineBoneRotation = FQuat::Slerp(FQuat::Identity, SpineCorrection, 1.f / SpineBoneCount).Rotator();
}

/**
 * 왼손 IK
 *	- 켜는 조건: 살아 있음 + 무장 + 상체 동작 없음 (재장전/줍기/교체 중에는 끔, 달리기/점프는 켬)
 *	- 위치: 총의 왼손 손잡이 소켓을 오른손 뼈 기준으로 (총은 오른손에 붙어 있어 이 값은 자세와 무관)
 *	- 회전: 손잡이 소켓 회전 x 손잡이 기준 손 회전 (ADS Idle에서 측정), 애니메이션마다 다른 손 방향을 총에 맞춤
 *	- 켜고 끄는 속도는 LeftHandIKBlendTime (0이면 즉시)
 */
void UTPSCharacterRetargetAnimInstance::UpdateLeftHandIK(float DeltaSeconds, const ATPSWeapon* Weapon)
{
	const USkeletalMeshComponent* MeshComp = GetSkelMeshComponent();

	// 무기가 없으면(에디터 미리보기 포함) 바로 해제
	if (!MeshComp || !Weapon)
	{
		LeftHandIKAlpha = 0.f;

		return;
	}

	// 1. 켜기/끄기 가중치
	const bool	bHandOnWeapon = !Character->IsDead() && Character->GetActionState() == ETPSActionState::None;
	const float TargetAlpha   = bHandOnWeapon ? 1.f : 0.f;

	LeftHandIKAlpha = LeftHandIKBlendTime > 0.f
		? FMath::FInterpConstantTo(LeftHandIKAlpha, TargetAlpha, DeltaSeconds, 1.f / LeftHandIKBlendTime)
		: TargetAlpha;

	// 2. 목표 위치: 손잡이 소켓을 오른손 뼈 기준으로
	const FTransform GripTM		 = Weapon->GetLeftHandGripTransform();
	const FTransform RightHandTM = MeshComp->GetSocketTransform(RightHandBoneName);

	LeftHandIKLocation = RightHandTM.InverseTransformPosition(GripTM.GetLocation());

	// 3. 목표 회전: 손잡이 소켓 회전 x 손잡이 기준 손 회전 -> 컴포넌트 공간
	const FQuat GripQuat = GripTM.GetRotation();
	const FQuat CompQuat = MeshComp->GetComponentQuat();

	LeftHandIKRotation = (CompQuat.Inverse() * GripQuat * LeftHandGripRotation.Quaternion()).Rotator();

	// 4. 확인용 표시 (직전 프레임 최종 자세)
	if (bDrawLeftHandIKDebug)
	{
		const UWorld* World = GetWorld();

		DrawDebugSphere(World, GripTM.GetLocation(), 3.f, 8, FColor::Green);						// 목표
		DrawDebugSphere(World, MeshComp->GetSocketLocation(LeftHandBoneName), 3.f, 8, FColor::Red);	// 실제 왼손 뼈
	}

	// 5. 손잡이 기준 회전 측정 (회전 지정 노드가 없거나 꺼진 상태에서, ADS Idle로 서서 읽은 값을 LeftHandGripRotation에 입력)
	if (bShowLeftHandGripCapture && GEngine)
	{
		const FRotator Captured = (GripQuat.Inverse() * MeshComp->GetSocketQuaternion(LeftHandBoneName)).Rotator();

		GEngine->AddOnScreenDebugMessage(7001, 0.f, FColor::Yellow,
			FString::Printf(TEXT("LeftHandGripRotation  P=%.2f  Y=%.2f  R=%.2f"), Captured.Pitch, Captured.Yaw, Captured.Roll));
	}
}

/**
 * 마네킹 ABP의 부드러운 조준점
 *	- 마네킹(AnimSource)이 먼저 계산되므로(Tick 순서) 이번 프레임 값
 *	- 마네킹 메시는 태그로 한 번 찾아 저장
 */
bool UTPSCharacterRetargetAnimInstance::GetSourceSmoothedAimPoint(FVector& OutAimPoint)
{
	if (!SourceAnimInstance.IsValid() && Character)
	{
		if (const USkeletalMeshComponent* SourceMesh = Character->FindComponentByTag<USkeletalMeshComponent>(SourceMeshTag))
		{
			SourceAnimInstance = Cast<UTPSCharacterAnimInstance>(SourceMesh->GetAnimInstance());
		}
	}

	return SourceAnimInstance.IsValid() && SourceAnimInstance->GetSmoothedAimPoint(OutAimPoint);
}

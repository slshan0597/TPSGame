// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/TPSCharacterRetargetAnimInstance.h"
#include "Character/TPSCharacterBase.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/TPSWeaponAimComponent.h"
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
 * 상체 조준 보정 노드 입력 (계산은 AnimGraph의 TPS Spine Aim 노드가 이번 프레임 자세로)
 *	- 켜기/끄기: 사격 가능 여부를 SpineBlendTime 동안 0-1로 (노드의 Alpha)
 *	- 목표: 마네킹 ABP의 부드러운 조준점 (AO와 같은 목표 -> 반동 없음), 없으면 실제 조준점, 무기가 영점·총구 튐을 적용
 *	- 총구: 오른손 뼈 기준 위치·방향 (총이 오른손에 붙어 있어 이 관계는 자세와 무관 -> 직전 프레임 값으로 읽어도 정확)
 *	- 조준점·몸 오른쪽 축은 메시 컴포넌트 공간 (메시의 -90° 배치와 무관)
 */
void UTPSCharacterRetargetAnimInstance::UpdateSpineAim(float DeltaSeconds, const ATPSWeapon* Weapon)
{
	const USkeletalMeshComponent* MeshComp = GetSkelMeshComponent();

	// 무기가 없으면(에디터 미리보기 포함) 바로 해제
	if (!MeshComp || !Weapon)
	{
		SpineAlpha = 0.f;

		return;
	}

	// 1. 켜기/끄기 가중치 (사격 가능 상태가 바뀌어도 자세 전환 동안 서서히)
	const float TargetAlpha = Character->CanFireNow() ? 1.f : 0.f;

	SpineAlpha = FMath::FInterpConstantTo(SpineAlpha, TargetAlpha, DeltaSeconds, 1.f / FMath::Max(SpineBlendTime, KINDA_SMALL_NUMBER));

	if (SpineAlpha <= 0.f) return;

	// 2. 목표: 부드러운 조준점 (없으면 실제 조준점) -> 무기가 영점·총구 튐을 적용한 총신 목표점
	FVector AimPointWorld;

	if (!GetSourceSmoothedAimPoint(AimPointWorld)) AimPointWorld = Weapon->GetAimComponent()->GetAimPoint();

	AimPointWorld = Weapon->GetBarrelAimPoint(AimPointWorld);

	// 3. 노드 입력
	const FTransform& CompTM = MeshComp->GetComponentTransform();
	const FTransform  HandTM = MeshComp->GetSocketTransform(RightHandBoneName);

	SpineAimPoint		 = CompTM.InverseTransformPosition(AimPointWorld);
	SpineMuzzleLocation  = HandTM.InverseTransformPosition(Weapon->GetMuzzleLocation());
	SpineMuzzleDirection = HandTM.InverseTransformVectorNoScale(Weapon->GetMuzzleDirection()).GetSafeNormal();
	SpineBodyRight		 = CompTM.InverseTransformVectorNoScale(Character->GetActorRightVector()).GetSafeNormal();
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

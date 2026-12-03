// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "TPSCharacterRetargetAnimInstance.generated.h"

class ATPSCharacterBase;
class ATPSWeapon;
class UTPSCharacterAnimInstance;

/**
 * 리타겟(외부 캐릭터 메시) ABP의 부모 클래스
 *	- 상체 조준 보정: 실제 총구 방향이 조준점을 향하도록 허리 뼈들에 나눠 줄 회전을 매 프레임 계산
 *	- 왼손 IK: 총의 손잡이 위치를 오른손 기준으로 계산, 상태(무장 + 상체 동작 없음)에 따라 켜고 끔
 *	- 큰 움직임은 마네킹 ABP(AO, 발 고정)가 맡고, 여기서는 남은 작은 오차와 손 위치만 맞춤
 *	- AnimGraph(Transform (Modify) Bone, Two Bone IK)는 이 값들을 읽기만 함
 */
UCLASS()
class TPSGAME_API UTPSCharacterRetargetAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation()			   override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	// 상체 조준 보정 결과 (뼈 하나에 더할 컴포넌트 공간 회전, 허리 뼈 노드 공용)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") FRotator SpineBoneRotation = FRotator::ZeroRotator;

	// 왼손 IK (Two Bone IK 입력)
	//	- 위치: 오른손 뼈 기준 (Effector Location Space = Bone Space, 대상 = RightHandBoneName)
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") FVector  LeftHandIKLocation = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") float    LeftHandIKAlpha	   = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") FRotator LeftHandIKRotation = FRotator::ZeroRotator;	// 손 회전 (컴포넌트 공간, Transform (Modify) Bone = Replace Existing)

	// 조절 값 (다른 뼈대로 복제할 때는 뼈 이름과 개수만 바꿈)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") FName SpinePivotBoneName = TEXT("CC_Base_Spine02");	// 회전 기준(가슴) 뼈

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim", meta = (ClampMin = "1")) int32 SpineBoneCount = 3;		// 보정을 나눠 받는 뼈 수 (AnimGraph의 Transform (Modify) Bone 노드 수)

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") float SpineMaxAngle		= 60.f;					// 보정 회전 전체의 안전 한도 (뼈 합계, 정상 범위에서는 걸리지 않게)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") float SpineCorrectionSpeed = 10.f;					// 목표 회전을 따라가는 속도
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") float SpineBlendTime		= 0.2f;					// 켜고 끄는 시간 (상태 전환 블렌드와 같게)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") float SpineNearDistance	= 40.f;					// 조준점이 이 거리 이하면 보정 0
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") float SpineFarDistance		= 80.f;					// 조준점이 이 거리 이상이면 보정 100%
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") FName SourceMeshTag		= TEXT("AnimSource");	// 마네킹(애니메이션 원본) 메시의 태그 (부드러운 조준점을 읽음)

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FName	RightHandBoneName	 = TEXT("CC_Base_R_Hand");	// 왼손 위치의 기준 뼈 (총이 붙은 손)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FName	LeftHandBoneName	 = TEXT("CC_Base_L_Hand");	// 확인용 표시에서 실제 손 위치를 읽을 뼈
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") float	LeftHandIKBlendTime  = 0.2f;					// 켜고 끄는 시간 (0이면 즉시, 9단계에서 동작 애니메이션을 보고 결정)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FRotator LeftHandGripRotation = FRotator::ZeroRotator;	// 손잡이 소켓 기준 왼손 뼈 회전 (ADS Idle에서 측정한 값)

	// 디버깅
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Debug") bool bDrawLeftHandIKDebug	   = false;	// 확인용 표시 (초록 = IK 목표, 빨강 = 실제 왼손 뼈 위치)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Debug") bool bShowLeftHandGripCapture = false;	// 현재 왼손의 손잡이 기준 회전을 화면에 표시 (LeftHandGripRotation 측정용)

private:
	void UpdateSpineAim(float DeltaSeconds, const ATPSWeapon* Weapon);
	void UpdateLeftHandIK(float DeltaSeconds, const ATPSWeapon* Weapon);

	// 마네킹 ABP의 부드러운 조준점 (없으면 false)
	bool GetSourceSmoothedAimPoint(FVector& OutAimPoint);

	TWeakObjectPtr<const UTPSCharacterAnimInstance> SourceAnimInstance;

	UPROPERTY(Transient) TObjectPtr<ATPSCharacterBase> Character;

	FQuat SpineCorrection = FQuat::Identity;	// 직전 프레임에 적용한 보정 전체 (뼈 합계, 컴포넌트 공간)
	float SpineAlpha	  = 0.f;				// 켜기/끄기 가중치 (사격 가능 여부를 SpineBlendTime 동안 0-1로)
};

// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "TPSCharacterRetargetAnimInstance.generated.h"

class ATPSCharacterBase;

/**
 * 리타겟(외부 캐릭터 메시) ABP의 부모 클래스
 *	- 상체 조준 보정: 실제 총구 방향이 조준점을 향하도록 허리 뼈들에 나눠 줄 회전을 매 프레임 계산
 *	- 큰 움직임은 마네킹 ABP(AO, 발 고정)가 맡고, 여기서는 남은 작은 오차만 메움
 *	- AnimGraph(Transform (Modify) Bone 노드들)는 SpineBoneRotation을 읽기만 함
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

	// 조절 값 (다른 뼈대로 복제할 때는 뼈 이름과 개수만 바꿈)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") FName SpinePivotBoneName = TEXT("CC_Base_Spine02");	// 회전 기준(가슴) 뼈

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim", meta = (ClampMin = "1")) int32 SpineBoneCount = 3;		// 보정을 나눠 받는 뼈 수 (AnimGraph의 Transform (Modify) Bone 노드 수)

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") float SpineMaxAngle		= 60.f;		// 보정 회전 전체의 안전 한도 (뼈 합계, 정상 범위에서는 걸리지 않게)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") float SpineCorrectionSpeed = 10.f;		// 목표 회전을 따라가는 속도
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") float SpineBlendTime		= 0.2f;		// 켜고 끄는 시간 (상태 전환 블렌드와 같게)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") float SpineNearDistance	= 40.f;		// 조준점이 이 거리 이하면 보정 0
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") float SpineFarDistance		= 80.f;		// 조준점이 이 거리 이상이면 보정 100%

private:
	void UpdateSpineAim(float DeltaSeconds);

	UPROPERTY(Transient) TObjectPtr<ATPSCharacterBase> Character;

	FQuat SpineCorrection = FQuat::Identity;	// 직전 프레임에 적용한 보정 전체 (뼈 합계, 컴포넌트 공간)
	float SpineAlpha	  = 0.f;				// 켜기/끄기 가중치 (사격 가능 여부를 SpineBlendTime 동안 0-1로)
};
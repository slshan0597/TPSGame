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
 *	- 상체 조준 보정: AnimGraph의 TPS Spine Aim 노드(FAnimNode_TPSCharacterSpine)에 넘길 입력을 매 프레임 계산 (보정 계산은 노드가 이번 프레임 자세로)
 *	- 왼손 IK: 총의 총열 덮개·탄창을 쥐는 자리·노리쇠 손잡이 위치를 오른손 기준으로 계산, 상체 동작 몽타주 가중치와 재장전 몽타주 커브로 섞음
 *	- 큰 움직임은 마네킹 ABP(AO, 발 고정)가 맡고, 여기서는 남은 작은 오차와 손 위치만 맞춤
 *	- AnimGraph(TPS Spine Aim, Two Bone IK)는 이 값들을 읽기만 함
 */
UCLASS()
class TPSGAME_API UTPSCharacterRetargetAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation()			   override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	// 상체 조준 보정 노드 입력 (TPS Spine Aim 노드의 핀과 연결)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") FVector SpineAimPoint		  = FVector::ZeroVector;	// 조준점 (컴포넌트 공간, 영점 적용)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") FVector SpineMuzzleLocation  = FVector::ZeroVector;	// 총구 위치 (오른손 뼈 기준)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") FVector SpineMuzzleDirection = FVector::ForwardVector;	// 총구 방향 (오른손 뼈 기준)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") FVector SpineBodyRight		  = FVector::RightVector;	// 몸의 오른쪽 축 (컴포넌트 공간)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") float	 SpineAlpha			  = 0.f;					// 켜기/끄기 가중치 (사격 가능 여부를 SpineBlendTime 동안 0-1로, 노드의 Alpha)

	// 왼손 IK
	//	- LeftHandIKLocation		: 목표 위치 (오른손 뼈 기준, Two Bone IK의 Effector Location Space = Bone Space, 대상 = RightHandBoneName)
	//	- LeftHandIKAlpha			: IK 세기 (목표 가중치 합, Two Bone IK의 Alpha)
	//	- LeftHandIKRotation		: 손 회전 (컴포넌트 공간, Transform (Modify) Bone = Replace Existing)
	//	- LeftHandIKRotationAlpha	: 손 회전 세기 (총열 덮개 가중치만, 회전 노드의 Alpha: 탄창·노리쇠를 잡는 손목 방향은 애니메이션 그대로)
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") FVector  LeftHandIKLocation		= FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") float    LeftHandIKAlpha			= 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") FRotator LeftHandIKRotation		= FRotator::ZeroRotator;
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") float    LeftHandIKRotationAlpha = 0.f;

	// 조절 값 (뼈 이름·각도·거리는 TPS Spine Aim 노드 디테일에서)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") float SpineBlendTime = 0.2f;				// 켜고 끄는 시간 (상태 전환 블렌드와 같게)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") FName SourceMeshTag  = TEXT("AnimSource");	// 마네킹(애니메이션 원본) 메시의 태그 (부드러운 조준점을 읽음)

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FName RightHandBoneName	   = TEXT("CC_Base_R_Hand");	// 총이 붙은 손 (왼손 위치·총구 위치의 기준 뼈)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FName LeftHandBoneName	   = TEXT("CC_Base_L_Hand");	// 확인용 표시에서 실제 손 위치를 읽을 뼈
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FName ActionSlotName		   = TEXT("UpperBody");			// 상체 동작 몽타주 슬롯 (이 슬롯의 몽타주 가중치만큼 손잡이 IK를 끔)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FName MagazineGripCurveName = TEXT("MagazineGrip");		// 탄창을 쥐는 자리 가중치 커브 (재장전 몽타주, 이름 = 목표 무기 소켓 이름)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FName BoltGripCurveName	   = TEXT("BoltGrip");			// 노리쇠 손잡이 가중치 커브 (재장전 몽타주, 이름 = 목표 무기 소켓 이름)

	// 손잡이 소켓 기준 왼손 뼈 회전 (ADS Idle에서 측정한 값, CC_Base 리그 전용이므로 다른 리그는 ABP에서 다시 측정해 덮어쓸 것)
	// FRotator 인자 순서는 (Pitch, Yaw, Roll)이고, 에디터 Details의 X / Y / Z는 Roll / Pitch / Yaw로 표시됨
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FRotator LeftHandGripRotation = FRotator(64.85f, 97.85f, -40.65f);

	// 디버깅
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Debug") bool bDrawLeftHandIKDebug	   = false;	// 확인용 표시 (초록 = 최종 목표, 빨강 = 실제 왼손 뼈, 파랑 = 탄창을 쥐는 자리, 하늘 = 노리쇠 손잡이, 화면 글자 = 가중치)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Debug") bool bShowLeftHandGripCapture = false;	// 현재 왼손의 총열 덮개 소켓 기준 회전을 화면에 표시 (LeftHandGripRotation 측정용)

private:
	void UpdateSpineAim(float DeltaSeconds, const ATPSWeapon* Weapon);
	void UpdateLeftHandIK(float DeltaSeconds, const ATPSWeapon* Weapon);

	// 숨은 마네킹(애니메이션 원본)의 마네킹 ABP (태그로 한 번 찾아 저장, 없으면 nullptr)
	const UTPSCharacterAnimInstance* GetSourceAnimInstance();

	// 마네킹 ABP의 부드러운 조준점 (없으면 false)
	bool GetSourceSmoothedAimPoint(FVector& OutAimPoint);

	TWeakObjectPtr<const UTPSCharacterAnimInstance> SourceAnimInstance;

	UPROPERTY(Transient) TObjectPtr<ATPSCharacterBase> Character;
};

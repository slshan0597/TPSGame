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
 *	- 왼손 IK: 총의 총열 덮개·탄창을 쥐는 자리·노리쇠 손잡이 소켓으로 손 위치(오른손 기준)·회전을 계산, 상체 동작 몽타주 가중치와 재장전 몽타주 커브로 섞음
 *	- 큰 움직임은 마네킹 ABP(AO, 발 고정)가 맡고, 여기서는 남은 작은 오차와 손 위치만 맞춤
 *	- AnimGraph(TPS Spine Aim, Two Bone IK)는 이 값들을 읽기만 함
 */
UCLASS()
class TPSGAME_API UTPSCharacterRetargetAnimInstance : public UAnimInstance
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 초기화와 갱신 (엔진이 부르는 순서)
	//~=====================================================================

public:
	virtual void NativeInitializeAnimation()			   override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	//~ [상태] ABP가 읽는 값
	// 무장 비율 (마네킹 ABP의 값, 비무장 0, 무장 1 -> 리타게터의 오른손 위치 보정(총 잡는 자세용), 왼손 IK, 상체 조준 보정, 에디터 미리보기는 1)
	UPROPERTY(BlueprintReadOnly, Category = "Retarget") float ArmedAlpha = 1.f;

	// 땅에서 이동 중인 비율 (마네킹 ABP의 값 -> Leg IK 노드의 Soft Alpha, 걷고 달릴 때만 다리가 끝까지 펴지지 않게)
	UPROPERTY(BlueprintReadOnly, Category = "Retarget") float MoveAlpha = 0.f;

private:
	//~ [상태]
	UPROPERTY(Transient) TObjectPtr<ATPSCharacterBase> Character;


	//~=====================================================================
	//~ 1. 상체 조준 보정 (TPS Spine Aim 노드 입력)
	//~=====================================================================

protected:
	//~ [상태] ABP가 읽는 값
	// 상체 조준 보정 노드 입력 (TPS Spine Aim 노드의 핀과 연결)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") FVector SpineAimPoint		  = FVector::ZeroVector;	// 조준점 (컴포넌트 공간, 영점 적용)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") FVector SpineMuzzleLocation  = FVector::ZeroVector;	// 총구 위치 (오른손 뼈 기준)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") FVector SpineMuzzleDirection = FVector::ForwardVector;	// 총구 방향 (오른손 뼈 기준)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") FVector SpineBodyRight		  = FVector::RightVector;	// 몸의 오른쪽 축 (컴포넌트 공간)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") float	 SpineAlpha			  = 0.f;					// 켜기/끄기 가중치 (사격 가능 여부를 SpineBlendTime 동안 0-1로, 노드의 Alpha)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") bool	 bSpineHold			  = false;					// 마지막 보정 각도를 유지한 채 끔 (무기를 넣을 때)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") float	 SpineFollowPitch	  = 0.f;					// 총과 상관없이 따라갈 위아래 각도 (도)
	UPROPERTY(BlueprintReadOnly, Category = "Spine Aim") float	 SpineAimWeight		  = 1.f;					// 겨누는 비율 (재장전 중 0 = 위아래 각도만 따라감)

	//~ [설정]
	// 조절 값 (뼈 이름·각도·거리는 TPS Spine Aim 노드 디테일에서)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Spine Aim") float SpineBlendTime = 0.2f;	// 켜고 끄는 시간 (상태 전환 블렌드와 같게)

private:
	//~ [동작]
	void UpdateSpineAim(float DeltaSeconds, const ATPSWeapon* Weapon);

	//~ [상태]
	float SpineBlend = 0.f;	// 켜기/끄기 진행 비율 (SpineBlendTime 동안 일정하게 0-1, SpineAlpha는 이 값을 부드럽게 바꾼 것)
	float AimBlend   = 1.f;	// 겨누기 진행 비율 (같은 방식, SpineAimWeight)


	//~=====================================================================
	//~ 2. 왼손 IK
	//~=====================================================================

protected:
	//~ [상태] ABP가 읽는 값
	// 왼손 IK
	//	- LeftHandIKLocation	: 목표 위치 (오른손 뼈 기준, Two Bone IK의 Effector Location Space = Bone Space, 대상 = RightHandBoneName)
	//	- LeftHandIKAlpha		: IK 세기 (목표 가중치 합, Two Bone IK와 회전 노드 Transform (Modify) Bone의 Alpha 공용)
	//	- LeftHandIKRotation	: 손 회전 (컴포넌트 공간, Transform (Modify) Bone = Replace Existing)
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") FVector  LeftHandIKLocation = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") float    LeftHandIKAlpha    = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") FRotator LeftHandIKRotation = FRotator::ZeroRotator;

	// 턱을 짚는 왼손 (파쿠르, 위치만 맞추고 손 방향은 클립 그대로)
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") FVector LedgeHandIKLocation = FVector::ZeroVector;	// 목표 위치 (컴포넌트 공간)
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") float   LedgeHandIKAlpha    = 0.f;					// IK 세기
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") FVector LedgeBodyOffset	   = FVector::ZeroVector;	// 팔이 턱에 닿도록 몸을 내리는 양 (컴포넌트 공간)

	// 턱을 짚는 오른손 (높은 파쿠르만, 무장이면 총을 눕혀 쥔 채로)
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") FVector	LedgeRightHandIKLocation	= FVector::ZeroVector;		// 목표 위치 (컴포넌트 공간)
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") float	LedgeRightHandIKAlpha		= 0.f;						// 위치 세기
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") FRotator LedgeRightHandIKRotation	= FRotator::ZeroRotator;	// 총이 눕는 손 회전 (컴포넌트 공간)
	UPROPERTY(BlueprintReadOnly, Category = "Hand IK") float	LedgeRightHandRotationAlpha = 0.f;						// 회전 세기 (손을 뗀 뒤에도 천천히 풀림)

	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FName RightHandBoneName	   = TEXT("CC_Base_R_Hand");	// 총이 붙은 손 (왼손 위치·총구 위치의 기준 뼈)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FName LeftHandBoneName	   = TEXT("CC_Base_L_Hand");	// 확인용 표시에서 실제 손 위치를 읽을 뼈
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FName ActionSlotName		   = TEXT("UpperBody");			// 상체 동작 몽타주 슬롯 (이 슬롯의 몽타주 가중치만큼 손잡이 IK를 끔)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FName MagazineGripCurveName = TEXT("MagazineGrip");		// 탄창을 쥐는 자리 가중치 커브 (재장전 몽타주, 이름 = 목표 무기 소켓 이름)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FName BoltGripCurveName	   = TEXT("BoltGrip");			// 노리쇠 손잡이 가중치 커브 (재장전 몽타주, 이름 = 목표 무기 소켓 이름)

	// 손잡이 소켓 기준 왼손 뼈 회전 (ADS Idle에서 총열 덮개 기준으로 측정한 값, 세 목표 공통: 손 회전 = 소켓 회전 x 이 값, CC_Base 리그 전용이므로 다른 리그는 ABP에서 다시 측정해 덮어쓸 것)
	// FRotator 인자 순서는 (Pitch, Yaw, Roll)이고, 에디터 Details의 X / Y / Z는 Roll / Pitch / Yaw로 표시됨
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Hand IK") FRotator LeftHandGripRotation = FRotator(64.85f, 97.85f, -40.65f);

private:
	//~ [동작]
	void UpdateLeftHandIK(const ATPSWeapon* Weapon);

	// 턱을 짚는 손 (파쿠르: 왼손, 높은 파쿠르는 오른손도)
	void UpdateLedgeHandIK(const ATPSWeapon* Weapon);

	//~ [상태]
	FTransform LedgeRightHandStart = FTransform::Identity;	// 높은 파쿠르를 시작한 순간의 오른손 (컴포넌트 공간, 여기서 턱까지 옮김)


	//~=====================================================================
	//~ 3. 정조준 반동의 기울기
	//~=====================================================================

protected:
	//~ [상태] ABP가 읽는 값
	UPROPERTY(BlueprintReadOnly, Category = "Recoil Roll") FRotator RecoilRollRotation = FRotator::ZeroRotator;	// 오른손에 더할 회전 (컴포넌트 공간, 총신이 축)

	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Recoil Roll", meta = (ClampMin = "0")) float RecoilRollScale		= 6.f;	// 총구가 위로 1도 튈 때 기우는 최대 각도 (도, 0 = 끔)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Recoil Roll", meta = (ClampMin = "0")) float RecoilRollReturnSpeed = 3.f;	// 돌아오는 빠르기 (작을수록 연사 중 기운 채로 유지됨)

private:
	//~ [동작]
	void UpdateRecoilRoll(float DeltaSeconds, const ATPSWeapon* Weapon);

	//~ [상태]
	float RecoilRollKick = 0.f;	// 기울기에 쓰는 총구 튐 (도, 빠르게 오르고 천천히 내려감)


	//~=====================================================================
	//~ 확인·측정 표시 (디버깅)
	//~=====================================================================

protected:
	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Debug") bool bDrawLeftHandIKDebug	   = false;	// 확인용 표시 (초록 = 최종 목표, 빨강 = 실제 왼손 뼈, 파랑 = 탄창을 쥐는 자리, 하늘 = 노리쇠 손잡이, 화면 글자 = 가중치)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Debug") bool bShowLeftHandGripCapture = false;	// 측정 표시 (총열 덮개 기준 왼손 회전 = LeftHandGripRotation 측정용, 지금 손을 그대로 재현하는 MagazineGrip·BoltGrip 소켓 값)

private:
	//~ [동작]
	// 소켓 측정 표시 (bShowLeftHandGripCapture, 값만 보여 줌, MagazineGripCurve·BoltGripCurve: 재장전 몽타주 커브 값, MagazineGripWeight: 실제로 적용된 탄창 목표 가중치)
	void ShowLeftHandCapture(const ATPSWeapon* Weapon, float MagazineGripCurve, float BoltGripCurve, float MagazineGripWeight) const;
};

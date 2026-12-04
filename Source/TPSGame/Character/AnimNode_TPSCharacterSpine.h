// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "BoneControllers/AnimNode_SkeletalControlBase.h"
#include "AnimNode_TPSCharacterSpine.generated.h"

/**
 * 상체 조준 보정 노드 (리타겟 ABP의 AnimGraph에서 이번 프레임 자세로 계산)
 *	- 입력 자세(리타겟 직후, 보정 전)의 오른손 뼈 x 손 기준 총구 -> 이번 프레임 총구 위치·방향 (총은 오른손에 붙어 있어 손 기준 관계는 일정)
 *	- 총 방향이 조준점을 향하도록 상체를 비틀기(좌우) -> 숙이기(상하)로 돌리고, 허리 뼈들에 나눠 적용
 *	- 매 프레임 바로 맞춤 (총신 고정), 부드러움은 목표(마네킹 ABP의 부드러운 조준점)가 맡음
 *	- 켜기/끄기는 노드의 Alpha 핀
 *	- 모든 값은 메시 컴포넌트 공간
 */
USTRUCT(BlueprintInternalUseOnly)
struct TPSGAME_API FAnimNode_TPSCharacterSpine : public FAnimNode_SkeletalControlBase
{
	GENERATED_BODY()

	// 입력 (ABP 변수와 연결)
	//	- 'PinShownByDefault'	: AnimGraph 노드에 핀으로 표시
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input", meta = (PinShownByDefault)) FVector AimPoint			  = FVector::ZeroVector;	// 조준점 (컴포넌트 공간, 영점 적용)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input", meta = (PinShownByDefault)) FVector MuzzleLocationInHand  = FVector::ZeroVector;	// 총구 위치 (오른손 뼈 기준)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input", meta = (PinShownByDefault)) FVector MuzzleDirectionInHand = FVector::ForwardVector;	// 총구 방향 (오른손 뼈 기준)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input", meta = (PinShownByDefault)) FVector BodyRight			  = FVector::RightVector;	// 몸의 오른쪽 축 (컴포넌트 공간)

	// 설정 (뼈대마다 다름, 노드 디테일에서 지정)
	UPROPERTY(EditAnywhere, Category = "Settings") FBoneReference		  HandBone;						// 총이 붙은 오른손 뼈
	UPROPERTY(EditAnywhere, Category = "Settings") FBoneReference		  PivotBone;					// 보정 기준 (가슴)
	UPROPERTY(EditAnywhere, Category = "Settings") TArray<FBoneReference> SpineBones;					// 회전을 나눌 허리 뼈 (부모 -> 자식 순서)
	UPROPERTY(EditAnywhere, Category = "Settings") float				  MaxAngle			 = 60.f;	// 안전 한도 (정상 범위에서는 걸리지 않음)
	UPROPERTY(EditAnywhere, Category = "Settings") float				  NearDistance		 = 40.f;	// 조준점이 이 거리보다 가까우면 보정 없음
	UPROPERTY(EditAnywhere, Category = "Settings") float				  FarDistance		 = 80.f;	// 이 거리부터 보정 전부
	UPROPERTY(EditAnywhere, Category = "Settings") float				  DistanceBlendSpeed = 10.f;	// 가까운 거리 약화가 바뀌는 빠르기 (조준점 깊이가 급하게 바뀌어도 보정 세기는 부드럽게)

	virtual void EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms) override;
	virtual bool IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones)								  override;
	virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context)												  override;
	virtual void UpdateInternal(const FAnimationUpdateContext& Context)															  override;

private:
	virtual void InitializeBoneReferences(const FBoneContainer& RequiredBones) override;

	float DeltaTime			   = 0.f;	// 이번 프레임 시간 (UpdateInternal에서 저장, 평가에서 사용)
	float CurrentDistanceAlpha = -1.f;	// 현재 거리 약화 값 (음수 = 처음, 바로 맞춤)
};

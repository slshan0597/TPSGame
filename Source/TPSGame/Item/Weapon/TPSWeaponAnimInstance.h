// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "TPSWeaponAnimInstance.generated.h"

class ATPSWeapon;

/**
 * 무기 애니메이션 (무기 메시 애님 블루프린트의 부모)
 *	- 조정간 레버 회전, 발사 시 노리쇠 왕복·방아쇠 당김 값을 계산 (뼈 이동은 애님 블루프린트)
 */
UCLASS()
class TPSGAME_API UTPSWeaponAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	// 한 발 쏨 (노리쇠 왕복 시작, 방아쇠 당김, 무기 FX 컴포넌트가 호출, bDryFire: 빈 격발이면 방아쇠만)
	void NotifyFired(bool bDryFire = false);

	// 노리쇠가 끝까지 후퇴하는 데 걸리는 시간 (발사 간격 x BoltRearwardRatio, 무기 FX 컴포넌트가 노리쇠 소리·탄피 시점으로 사용)
	float GetBoltRearwardTime() const;

protected:
	virtual void NativeInitializeAnimation()			   override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	// 노리쇠 왕복 시간 (발사 간격에 대한 비율, 두 값의 합은 1 이하: 다음 발 전에 원위치)
	UPROPERTY(EditDefaultsOnly, Category = "Bolt", meta = (ClampMin = "0.01", ClampMax = "1.0")) float BoltRearwardRatio = 0.3f;	// 후퇴
	UPROPERTY(EditDefaultsOnly, Category = "Bolt", meta = (ClampMin = "0.01", ClampMax = "1.0")) float BoltReturnRatio	 = 0.5f;	// 복귀

	// 방아쇠 시간 (발사 간격에 대한 비율)
	//	- Pull		: 당기는 시간
	//	- Hold		: 마지막 발 뒤 당긴 채 유지하는 시간 (1보다 커야 연사 중 계속 당긴 상태)
	//	- Release	: 놓는 시간
	UPROPERTY(EditDefaultsOnly, Category = "Trigger", meta = (ClampMin = "0.01")) float TriggerPullRatio	= 0.2f;
	UPROPERTY(EditDefaultsOnly, Category = "Trigger", meta = (ClampMin = "0.01")) float TriggerHoldRatio	= 1.5f;
	UPROPERTY(EditDefaultsOnly, Category = "Trigger", meta = (ClampMin = "0.01")) float TriggerReleaseRatio = 0.5f;

	// 애님 그래프가 읽는 값 (무기 리그 규칙: 메시 축 기준 -> 노드의 공간은 Component Space)
	//	- BoltOffset		: 노리쇠 이동량 (메시 -Y)
	//	- SelectorRotation	: 조정간 레버 회전 (메시 X축 = Roll, + = 내림)
	//	- TriggerRotation	: 방아쇠 회전 (메시 X축 = Roll, + = 당김)
	UPROPERTY(BlueprintReadOnly, Category = "Bolt")		FVector  BoltOffset		  = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category = "FireMode") FRotator SelectorRotation = FRotator::ZeroRotator;
	UPROPERTY(BlueprintReadOnly, Category = "Trigger")	FRotator TriggerRotation  = FRotator::ZeroRotator;

private:
	UPROPERTY() TObjectPtr<ATPSWeapon> Weapon;

	float BoltCycleTime		   = -1.f;		// 노리쇠 왕복 경과 시간 (음수 = 멈춤)
	float TriggerTimeSinceShot = 1000.f;	// 마지막 발 뒤 지난 시간
	float TriggerAlpha		   = 0.f;		// 방아쇠 당김 정도 (0 = 놓음, 1 = 끝까지 당김)

	void UpdateBolt(float DeltaSeconds);
	void UpdateSelector();
	void UpdateTrigger(float DeltaSeconds);
};

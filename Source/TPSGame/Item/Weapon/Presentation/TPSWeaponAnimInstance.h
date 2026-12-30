// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Item/Weapon/TPSWeaponTypes.h"
#include "TPSWeaponAnimInstance.generated.h"

class ATPSWeapon;

/**
 * 무기 애니메이션 (무기 메시 애님 블루프린트의 부모)
 *	- 조정간 레버 회전, 발사 시 노리쇠 왕복·방아쇠 당김, 재장전 노리쇠 후퇴·대기·전진 값을 계산 (뼈 이동은 애님 블루프린트)
 *	- 노리쇠에 실린 것(탄피·새 탄)도 노리쇠 위치와 같은 계산에서 정함 (약실 컴포넌트가 그림)
 */
UCLASS()
class TPSGAME_API UTPSWeaponAnimInstance : public UAnimInstance
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (매 프레임: 조정간 -> 노리쇠 -> 방아쇠)
	//~=====================================================================

protected:
	virtual void NativeInitializeAnimation()			   override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

private:
	//~ [상태]
	UPROPERTY() TObjectPtr<ATPSWeapon> Weapon;


	//~=====================================================================
	//~ 발사 알림
	//~=====================================================================

public:
	//~ [이벤트]
	// 발사 알림 (무기 FX 컴포넌트가 호출)
	//	- NotifyFired	: 한 발 쏨 (노리쇠 왕복 시작 + 방아쇠 당김), bChambered = 쏜 뒤 약실에 다음 탄이 올라왔는지 (노리쇠가 복귀하며 새 탄을 싣는지)
	//	- NotifyDryFire	: 빈 격발 (방아쇠만, 노리쇠는 그대로)
	void NotifyFired(bool bChambered);
	void NotifyDryFire();


	//~=====================================================================
	//~ 조정간 레버
	//~=====================================================================

protected:
	//~ [상태] ABP가 읽는 값
	// 조정간 레버 회전 (메시 X축 = Roll, + = 내림, 노드의 공간은 Component Space)
	UPROPERTY(BlueprintReadOnly, Category = "FireMode") FRotator SelectorRotation = FRotator::ZeroRotator;

private:
	//~ [동작]
	void UpdateSelector();


	//~=====================================================================
	//~ 노리쇠 (사격 왕복, 재장전, 노리쇠에 실린 것)
	//~=====================================================================

public:
	//~ [조회]
	// 노리쇠에 실린 것 (약실 컴포넌트가 매 프레임 읽음, UpdateBolt가 노리쇠 위치와 함께 정함)
	ETPSBoltLoad GetBoltLoad() const { return BoltLoad; }

	// 노리쇠가 끝까지 후퇴하는 데 걸리는 시간 (발사 간격 x BoltRearwardRatio, 무기 FX 컴포넌트가 노리쇠 소리·탄피 시점으로 사용)
	float GetBoltRearwardTime() const;

protected:
	//~ [상태] ABP가 읽는 값
	// 노리쇠 이동량 (메시 -Y, 노드의 공간은 Component Space)
	UPROPERTY(BlueprintReadOnly, Category = "Bolt") FVector BoltOffset = FVector::ZeroVector;

	//~ [설정]
	// 노리쇠 왕복 시간 (발사 간격에 대한 비율, 두 값의 합은 1 이하: 다음 발 전에 원위치)
	UPROPERTY(EditDefaultsOnly, Category = "Bolt", meta = (ClampMin = "0.01", ClampMax = "1.0")) float BoltRearwardRatio = 0.3f;	// 후퇴
	UPROPERTY(EditDefaultsOnly, Category = "Bolt", meta = (ClampMin = "0.01", ClampMax = "1.0")) float BoltReturnRatio	 = 0.5f;	// 복귀

	// 재장전 노리쇠 (재장전 컴포넌트의 GetBoltHold = 몽타주 ReloadBoltPull ~ ReloadBoltRelease 구간, 거리는 사격과 같은 무기의 BoltTravel)
	//	- ReloadBoltPullRatio	: 구간 길이 중 끝까지 후퇴하는 데 쓰는 비율 (나머지 = 대기)
	//							  재장전 시간을 바꿔도 같은 비율 -> 손동작 빠르기와 함께 변하고 항상 구간 안에 들어감
	//							  재개 등으로 남은 시간이 모자라면 BoltRelease 전에 끝까지 가도록 더 빠르게
	//	- ReloadBoltReleaseTime	: 놓았을 때 튕겨 돌아오는 시간 (초, 구간을 벗어나거나 재장전이 취소되면 이 빠르기로 앞으로)
	UPROPERTY(EditDefaultsOnly, Category = "Bolt", meta = (ClampMin = "0.05", ClampMax = "1.0")) float ReloadBoltPullRatio	 = 0.5f;
	UPROPERTY(EditDefaultsOnly, Category = "Bolt", meta = (ClampMin = "0.01"))					 float ReloadBoltReleaseTime = 0.05f;

private:
	//~ [동작]
	void UpdateBolt(float DeltaSeconds);

	//~ [상태]
	float		 BoltCycleTime		 = -1.f;				// 노리쇠 왕복 경과 시간 (음수 = 멈춤)
	bool		 bFireCycleChambered = false;				// 이번 사격 왕복의 복귀 때 새 탄을 싣는지 (발사 알림 값)
	ETPSBoltLoad BoltLoad			 = ETPSBoltLoad::None;	// 노리쇠에 실린 것 (UpdateBolt가 정함)
	float		 ReloadBoltAlpha	 = 0.f;					// 재장전 노리쇠 위치 (0 = 앞, 1 = 끝까지 후퇴)


	//~=====================================================================
	//~ 방아쇠
	//~=====================================================================

protected:
	//~ [상태] ABP가 읽는 값
	// 방아쇠 회전 (메시 X축 = Roll, + = 당김, 노드의 공간은 Component Space)
	UPROPERTY(BlueprintReadOnly, Category = "Trigger") FRotator TriggerRotation = FRotator::ZeroRotator;

	//~ [설정]
	// 방아쇠 시간 (발사 간격에 대한 비율)
	//	- Pull		: 당기는 시간
	//	- Hold		: 마지막 발 뒤 당긴 채 유지하는 시간 (1보다 커야 연사 중 계속 당긴 상태)
	//	- Release	: 놓는 시간
	UPROPERTY(EditDefaultsOnly, Category = "Trigger", meta = (ClampMin = "0.01")) float TriggerPullRatio	= 0.2f;
	UPROPERTY(EditDefaultsOnly, Category = "Trigger", meta = (ClampMin = "0.01")) float TriggerHoldRatio	= 1.5f;
	UPROPERTY(EditDefaultsOnly, Category = "Trigger", meta = (ClampMin = "0.01")) float TriggerReleaseRatio = 0.5f;

private:
	//~ [동작]
	void UpdateTrigger(float DeltaSeconds);

	//~ [상태]
	float TriggerTimeSinceShot = 1000.f;	// 마지막 발 뒤 지난 시간
	float TriggerAlpha		   = 0.f;		// 방아쇠 당김 정도 (0 = 놓음, 1 = 끝까지 당김)
};

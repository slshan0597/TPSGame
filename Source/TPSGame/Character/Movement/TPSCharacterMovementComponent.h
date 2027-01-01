// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/Movement/TPSCharacterParkourComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TPSCharacterMovementComponent.generated.h"

/**
 * 플레이어 이동 컴포넌트 (엔진의 캐릭터 이동 + 슬라이딩)
 *	- 역할: 정해진 슬라이딩을 실제로 움직임 (시작 검사, 방향 고정, 시간에 따른 감속, 끝, 서버와 맞추기)
 *	- 언제 슬라이딩할지(키, 달린 시간, 두 번 누르기)는 이동 상태 컴포넌트(MoveStateComponent)가 정하고 RequestSlide로 요청
 *	- 슬라이딩은 앉기 위에 얹힘: 캡슐 높이·천장 검사·카메라 높이는 앉기 그대로
 *	- 이동 예측: 슬라이딩 의사는 앉기처럼 이동 정보에 실려 서버로 가고, 본인과 서버가 같은 계산을 함 (별도 RPC 없음)
 *	- 설정: 캐릭터 BP의 컴포넌트 패널에서 이 컴포넌트(CharacterMovement)를 선택해 지정
 */
UCLASS()
class TPSGAME_API UTPSCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

	// 지난 이동을 저장하고 다시 계산할 때 슬라이딩 상태를 읽고 씀 (cpp 안의 이동 예측 클래스)
	friend class FSavedMove_TPSCharacter;


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	UTPSCharacterMovementComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;


	//~=====================================================================
	//~ 슬라이딩
	//~=====================================================================

public:
	//~ [동작]
	// 슬라이딩 요청 (본인 화면, 다음 이동에서 시작 검사 후 시작)
	void RequestSlide();

	//~ [조회]
	// 슬라이딩 중인지 (모든 화면)
	bool IsSliding() const { return SlideTimeRemaining > 0.f || bReplicatedSliding; }

	// 요청했거나 슬라이딩 중인지 (본인 화면, 키 입력 판단용)
	bool WantsToSlide() const { return bWantsToSlide; }

	// 미끄러지는 방향 (월드 Yaw, 본인·서버)
	float GetSlideYaw() const { return static_cast<float>(SlideStartVelocity.Rotation().Yaw); }

protected:
	//~ [이벤트]
	// 이동 직전: 슬라이딩 시작·취소 (이어서 엔진이 앉기를 처리)
	virtual void UpdateCharacterStateBeforeMovement(float DeltaSeconds) override;

	// 이동 직후: 벽에 막혔으면 끝
	virtual void UpdateCharacterStateAfterMovement(float DeltaSeconds) override;

	// 이동 상태가 바뀜: 땅에서 벗어나면 끝 (낙하, 사망)
	virtual void OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode) override;

	//~ [동작]
	// 이번 이동의 속도: 슬라이딩 중이면 남은 시간으로 정함 (방향키와 마찰은 무시)
	virtual void CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration) override;

	//~ [설정]
	// 시작 속도(달리기 최고 속도 x 배율, 이동 상태 컴포넌트)에서 끝 속도까지 정해진 시간 동안 고르게 줄어듦 (거리 = 두 속도의 평균 x 시간)
	UPROPERTY(EditDefaultsOnly, Category = "Slide", meta = (ClampMin = "0"))	float SlideEndSpeed = 0.f;		// 끝 속도 (300 = 앉아 걷기로 이어짐)
	UPROPERTY(EditDefaultsOnly, Category = "Slide", meta = (ClampMin = "0.1"))	float SlideDuration = 1.2f;		// 시간 (초)

private:
	//~ [동작]
	void StartSlide();
	void EndSlide();

	//~ [조회]
	// 시작할 수 있는지 (본인·서버 공용: 땅 위 + 시작 속도의 절반 이상)
	bool CanStartSlide() const;

	// 시작 속도 (이동 상태 컴포넌트에서 읽음)
	float GetSlideStartSpeed() const;

	// 남은 시간에 해당하는 속도
	float GetSlideSpeedAt(float TimeRemaining) const;

	//~ [상태]
	// 슬라이딩 의사 (요청부터 끝까지 켜짐, 이동 정보에 실려 서버로 감)
	bool bWantsToSlide = false;

	// 남은 시간 (0 = 슬라이딩 아님)과 시작하는 순간의 속도 (방향과 빠르기, 본인·서버)
	float	SlideTimeRemaining = 0.f;
	FVector SlideStartVelocity = FVector::ForwardVector;

	// 다른 화면용 슬라이딩 여부 (서버가 정함)
	UPROPERTY(Replicated) bool bReplicatedSliding = false;


	//~=====================================================================
	//~ 모서리 착지 (상자·턱의 모서리에 걸쳤을 때 올라설지 미끄러질지)
	//~=====================================================================

protected:
	//~ [이벤트]
	// 설 수 있는 거리(중심에서 9cm) 밖에 걸쳤을 때 미끄러질지 검사할지 (엔진이 바닥을 찾을 때 호출), 올라서는 중이면 검사하지 않고 바닥으로 인정
	virtual bool ShouldComputePerchResult(const FHitResult& InHit, bool bCheckRadius = true) const override;

	//~ [설정]
	// 올라서는 중일 때 캡슐 중심에서 모서리까지 이 거리(cm) 안이면 올라섬 (30 = 발이 모서리보다 약 18cm 낮은 것까지, 캡슐 반지름 34보다 작게)
	UPROPERTY(EditDefaultsOnly, Category = "Edge Landing", meta = (ClampMin = "0", ClampMax = "33")) float EdgeLandingRadius = 30.f;

private:
	//~ [조회]
	// 걸친 모서리 위로 올라서는 중인지
	bool IsClimbingEdge(const FHitResult& EdgeHit) const;


	//~=====================================================================
	//~ 파쿠르 (판정과 경로는 파쿠르 컴포넌트, 여기서는 그 경로대로 캡슐을 옮김)
	//~=====================================================================

public:
	//~ [동작]
	// 파쿠르 요청 (본인 화면, 앞에 할 수 있는 것이 없으면 false, 다음 이동에서 시작)
	bool RequestParkour();

	//~ [조회]
	// 파쿠르 중인지 (모든 화면: 이동 모드는 엔진이 복제함, 커스텀 이동 모드는 파쿠르에만 씀)
	bool IsParkouring() const { return MovementMode == MOVE_Custom; }

	// 파쿠르를 요청했거나 하는 중인지 (본인 화면)
	bool WantsToParkour() const { return bWantsToParkour || IsParkouring(); }

	// 지금(마지막) 파쿠르의 대상과 클립 (모든 화면)
	const FTPSParkourTarget& GetParkour()	  const { return Parkour; }
	const FTPSParkourClip*	 GetParkourClip() const;

	// 지금 클립 시간 (다른 화면은 시작 시간만 앎)
	float GetParkourTime() const;

protected:
	//~ [이벤트]
	// 커스텀 이동 모드의 이동 (엔진이 호출): 경로를 따라 옮기고, 끝나면 걷기 또는 낙하로
	virtual void PhysCustom(float DeltaTime, int32 Iterations) override;

private:
	//~ [동작]
	void StartParkour();

	//~ [조회]
	const UTPSCharacterParkourComponent* GetParkourComponent() const;

	//~ [상태]
	// 파쿠르 의사 (요청한 이동 하나에만 실려 서버로 감)
	bool bWantsToParkour = false;

	// 지금 하는 파쿠르의 대상 (본인과 서버가 각자 판정, 다른 화면은 서버의 것을 받아 같은 동작을 재생)
	UPROPERTY(Replicated) FTPSParkourTarget Parkour;

	// 클립 시간 (본인·서버)
	float ParkourTime = 0.f;


	//~=====================================================================
	//~ 이동 예측 (본인이 먼저 움직이고 서버가 확인, 다르면 지난 이동을 다시 계산)
	//~=====================================================================

public:
	// 저장할 이동의 종류를 슬라이딩이 포함된 것으로 바꿈
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;

protected:
	// 이동 정보에서 슬라이딩 의사를 꺼냄 (서버, 다시 계산할 때의 본인)
	virtual void UpdateFromCompressedFlags(uint8 Flags) override;

	// 다시 계산하는 동안 바뀐 의사를 원래대로 (같은 프레임에 막 누른 요청이 사라지지 않게)
	virtual bool ClientUpdatePositionAfterServerUpdate() override;
};

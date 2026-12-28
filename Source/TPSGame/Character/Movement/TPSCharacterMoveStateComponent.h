// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/TPSCharacterComponent.h"
#include "TPSCharacterMoveStateComponent.generated.h"

/**
 * 캐릭터 이동 상태 (플레이어 캐릭터가 기본 컴포넌트로 가짐)
 *	- 달리기·앉기·점프 키 입력을 받아 의사로 기록하고, 우선순위에 따라 실제로 무엇을 할지 정함 (토글/홀드 포함)
 *	  우선순위: 공중 > 앉기·달리기 (나중에 누른 쪽) > 서기, 조준·사격·상체 동작 중에는 달리기가 양보
 *	- 상태에 맞는 최고 속도를 이동 컴포넌트에 적용
 *	- 동기화: 달리기 의사만 복제 + 서버 전달, 앉기·점프는 엔진의 이동 정보에 실려 감
 *	- 실제 이동(캡슐 높이, 점프, 속도 계산)은 엔진 이동 컴포넌트가 맡음
 *	- 갱신은 캐릭터의 Tick이 호출 (컴포넌트 Tick 없음 -> 캐릭터 Tick 안의 순서가 그대로)
 *	- 설정: 캐릭터 BP의 컴포넌트 패널에서 이 컴포넌트(MoveStateComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS))
class TPSGAME_API UTPSCharacterMoveStateComponent : public UTPSCharacterComponent
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	UTPSCharacterMoveStateComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;


	//~=====================================================================
	//~ 갱신
	//~=====================================================================

public:
	//~ [동작]
	// 달리기·앉기 의사를 현재 상태에 맞추고, 공중에서 잡을 턱을 찾음 (본인 화면, 캐릭터의 Tick이 호출)
	void RefreshMoveState(float DeltaSeconds);


	//~=====================================================================
	//~ 달리기 (키 입력 -> 의사 -> 서버 전달, 실제로 달리는지는 IsSprintActive)
	//~=====================================================================

public:
	//~ [이벤트] 키 입력 (플레이어 캐릭터의 SetupPlayerInputComponent가 연결)
	void OnSprintPressed();
	void OnSprintReleased();

	//~ [조회]
	// 실제로 달리는 중인지 (달리기 의사 + 앉지 않음 + 조준/사격 키·상태 아님 + 앞으로 이동), 벽에 막히면 달리기 의사가 꺼짐
	UFUNCTION(BlueprintPure, Category = "Movement") bool IsSprintActive() const;

protected:
	//~ [설정]
	// 달리기가 허용되는 이동 각도 (정면 기준)
	UPROPERTY(EditDefaultsOnly, Category = "Movement") float SprintMaxAngle = 60.f;

	// 달리기 키 방식 (켬: 한 번 누르면 떼어도 계속 달림, 끔: 누르고 있는 동안만 달리기, 추후 게임 옵션에서 플레이어가 고른 값으로)
	UPROPERTY(EditDefaultsOnly, Category = "Input") bool bToggleSprint = false;

	// 토글 달리기가 끝나기까지 (달릴 조건이 이 시간(초) 동안 깨져 있으면 끝, 빠르게 돌거나 방향 키를 바꾸는 순간에 끊기지 않게)
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0")) float SprintToggleGraceTime = 0.15f;

private:
	//~ [동작]
	// 달리기 의사를 키와 막힘에 맞춤 (토글이면 끝낼지 확인)
	void RefreshSprint(float DeltaSeconds);

	// 앞으로 가려는데 움직이지 못한 시간을 셈
	void UpdateForwardBlocked(float DeltaSeconds);

	// 달리기 의사를 끝냄 (홀드: 키를 뗌, 토글: 다시 누름·앉기·달릴 조건이 깨짐)
	void StopSprint();

	// 달리기 의사를 로컬에 적용하고 서버로 전송
	void SetSprinting(bool bSprinting);

	UFUNCTION(Server, Reliable)
	void ServerSetSprinting(bool bSprinting);

	//~ [조회]
	// 달릴 조건이 갖춰졌는지 (자세 제외: 달리기 키 + 조준/사격·동작 아님 + 앞으로 이동)
	bool WantsSprint() const;

	// 앞쪽(+/- SprintMaxAngle)으로 이동 입력 중인지 확인
	bool IsMovingForward() const;

	// 앞으로 가려는데 벽 등에 막혀 있는지 (본인 컴퓨터 전용)
	bool IsForwardBlocked() const;

	//~ [상태]
	// 달리기 의사 (본인은 바로 적용, 서버를 거쳐 다른 화면에 복제)
	UPROPERTY(Replicated) bool bIsSprinting = false;

	// 달리기 키 누름 상태와, 토글로 달리는 중 달릴 조건이 깨져 있던 시간 (본인 컴퓨터 전용)
	bool  bSprintHeld	   = false;
	float SprintBrokenTime = 0.f;

	// 앞으로 가려는데 움직이지 못한 시간 (초, 본인 컴퓨터 전용, 다른 화면에는 달리기 의사로 전달됨)
	float ForwardBlockedTime = 0.f;

	// 달리기 키를 앉기 키보다 나중에 눌렀는지 (앉기와 달리기는 나중에 누른 쪽이 우선, 본인 컴퓨터 전용)
	bool bSprintOverCrouch = false;


	//~=====================================================================
	//~ 앉기·점프 (키 입력 -> 의사 -> 엔진 이동 컴포넌트에 요청)
	//~=====================================================================

public:
	//~ [이벤트] 키 입력 (플레이어 캐릭터의 SetupPlayerInputComponent가 연결)
	void OnCrouchPressed();
	void OnCrouchReleased();
	void OnJumpPressed();

protected:
	//~ [설정]
	// 앉기 키 방식 (켬: 누를 때마다 앉기/일어서기, 끔: 누르고 있는 동안만 앉기, 추후 게임 옵션에서 플레이어가 고른 값으로)
	UPROPERTY(EditDefaultsOnly, Category = "Input") bool bToggleCrouch = true;

private:
	//~ [동작]
	// 앉기 의사를 바꿈 (토글: 반대로, 홀드: 켬)
	void ApplyCrouchInput();

	// 앉기 의사와 현재 상태(공중, 슬라이딩, 달리기)로 실제 앉기 요청을 정함
	void RefreshCrouch();

	// 점프한 뒤 공중에서 앞에 잡고 오를 턱이 있으면 파쿠르를 요청
	void RefreshHighParkour();

	//~ [상태]
	// 앉기 의사 (토글: 누를 때마다 바뀌고 점프·달리기가 끝냄 / 홀드: 앉기 키를 누르고 있는 동안 켜짐, 본인 컴퓨터 전용)
	bool bCrouchWanted = false;


	//~=====================================================================
	//~ 슬라이딩 조건 (달리는 중 앉기 키 -> 이동 컴포넌트에 요청, 실제 이동은 이동 컴포넌트)
	//~=====================================================================

protected:
	//~ [설정]
	// 앉기 키 방식 (끔: 달리는 중 한 번 누르면 바로 슬라이딩, 켬: 두 번 누르면 슬라이딩·한 번이면 앉기, 추후 게임 옵션에서 플레이어가 고른 값으로)
	UPROPERTY(EditDefaultsOnly, Category = "Input") bool bDoubleTapSlide = false;

	// 두 번 누르기 방식에서 두 번째 입력을 기다리는 시간 (초, 지나면 앉음)
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0.05")) float SlideDoubleTapTime = 0.25f;

	// 슬라이딩에 필요한 달린 시간 (초)과 속도 (달리기 속도 SprintSpeed의 비율, 0.875 = 800이면 700)
	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0"))				    float SlideMinSprintTime = 0.5f;
	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0", ClampMax = "1")) float SlideMinSpeedRatio = 0.875f;

private:
	//~ [동작]
	// 달린 시간을 재고, 두 번째 입력을 기다리는 시간이 끝나면 앉음
	void RefreshSlideInput(float DeltaSeconds);

	//~ [조회]
	// 지금 앉기 키를 누르면 슬라이딩할 수 있는지 (달리는 중 + 달린 시간 + 속도)
	bool CanStartSlide() const;

	//~ [상태] 본인 컴퓨터 전용
	float SprintActiveTime = 0.f;	// 달리기가 이어진 시간 (점프해도 이어짐)
	float SlideTapTimeLeft = 0.f;	// 두 번째 입력을 기다리는 남은 시간 (0 = 기다리지 않음)
	bool  bCrouchHeld	   = false;	// 앉기 키 누름 상태 (홀드 방식에서 기다린 뒤 아직 누르고 있을 때만 앉기 위해)


	//~=====================================================================
	//~ 일어설 자리
	//~=====================================================================

public:
	//~ [조회]
	// 선 자세의 캡슐이 들어갈 자리가 있는지 (서 있으면 항상 가능)
	bool CanStandUp() const;

	// 천장에 막혀 일어서지 못한 뒤 지난 시간 (HUD 표시용, 본인 화면만)
	float GetTimeSinceStandBlocked() const;

private:
	//~ [동작]
	// 일어설 수 있는지 확인하고, 막혀 있으면 HUD 표시 시각을 기록 (일어서려고 할 때 호출)
	bool TryStandUp();

	//~ [상태]
	// 마지막으로 천장에 막혀 일어서지 못한 시각 (HUD 표시용, 본인 컴퓨터 전용)
	float StandBlockedTime = -1000.f;


	//~=====================================================================
	//~ 이동 속도
	//~=====================================================================

public:
	//~ [동작]
	// 상태와 이동 방향에 맞는 최고 속도를 이동 컴포넌트에 적용 (모든 화면, 캐릭터의 Tick이 호출, bADS: 조준 중인지)
	void UpdateMoveSpeed(bool bADS);

	//~ [조회]
	// 걷기 최고 속도 (플레이어 캐릭터가 이동 컴포넌트의 처음 값으로 씀)
	float GetDefaultWalkSpeed() const { return DefaultWalkSpeed; }

	// 슬라이딩 시작 속도 = 달리기 최고 속도 x 배율 (이동 컴포넌트가 시작할 때 읽음)
	float GetSlideStartSpeed() const { return SprintSpeed * SlideStartSpeedRatio; }

protected:
	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Movement") float DefaultWalkSpeed = 400.f;
	UPROPERTY(EditDefaultsOnly, Category = "Movement") float ADSWalkSpeed	  = 200.f;
	UPROPERTY(EditDefaultsOnly, Category = "Movement") float SprintSpeed	  = 800.f;
	UPROPERTY(EditDefaultsOnly, Category = "Movement") float CrouchWalkSpeed  = 300.f;	// 앉아 걷기 (조준 중에는 ADSWalkSpeed와 비교해 느린 쪽)

	// 슬라이딩 시작 속도 배율 (달리기 최고 속도 SprintSpeed 기준)
	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0")) float SlideStartSpeedRatio = 1.25f;
};

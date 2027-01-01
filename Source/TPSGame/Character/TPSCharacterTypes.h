// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "TPSCharacterTypes.generated.h"

/**
 * 조준 단계 (어떤 시점으로 보고, 무장이면 총을 어떻게 겨누는지, 하나만 선택됨)
 *	- 사격은 단계가 아니라 그 위에 얹히는 동작
 *	- Hipfire	: 비조준
 *	- ADS		: 조준 (어깨 너머 시점)
 *	- Scope		: 정조준 (총의 조준기로 보는 시점, 비무장은 눈의 자리, 상체 애니메이션·속도·조준 이동은 ADS 공용, 총구 튐은 전용 배율)
 */
UENUM(BlueprintType)
enum class ETPSAimStage : uint8
{
	Hipfire,
	ADS,
	Scope
};

/**
 * 캐릭터 이동 상태 (조준/사격 규칙을 정하는 기준)
 *	- 여러 상태가 겹치면 GetMoveState의 우선순위로 하나만 고름
 *	- 새 상태는 여기에 값을 추가하고, GetMoveState 판정 + MoveStateRules 규칙을 한 줄씩 추가
 *	- 앉기는 여기에 없음: 할 수 있는 것이 서 있을 때와 같은 자세라서 엔진의 IsCrouched로 확인 (규칙이 달라지면 그때 추가)
 */
UENUM(BlueprintType)
enum class ETPSMoveState : uint8
{
	Default,
	Sprinting,
	InAir,
	Sliding,
	Parkour
};

/**
 * 이동 상태별 행동 규칙
 *	- 그 상태에서 "가능한 것"만 정의 (상태 전환 우선순위는 입력 쪽에서 처리, ex_ 조준/사격 키를 누르면 달리기가 양보)
 *	- 상체 보정(AO 상하, 총구 보정)은 사격 가능 상태를 따름
 *	- 몸 전체를 쓰는 동작은 bCanTurnBody를 끔: 몸은 동작이 정한 방향, 카메라는 제한 없이 돌고, 끝난 뒤 몸이 부드럽게 카메라 쪽으로
 *	  (슬라이딩은 켜 둠: 상체는 카메라를 따라가고 하체만 미끄러지는 방향)
 */
USTRUCT(BlueprintType)
struct FTPSActionRules
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rules") bool bCanADS			   = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rules") bool bCanFire		   = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rules") bool bCanStartAction    = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rules") bool bCanSwitchFireMode = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rules") bool bCanTurnBody	   = true;	// 몸이 카메라를 따라 도는지
};

/**
 * 상체 동작 (조준 단계 대신 상체를 차지하는 동작, 하나만 선택됨)
 *	- 동작 중에는 조준/사격/상체 보정 불가, 달리기보다 우선
 *	- 공중에서는 시작 불가, 진행 중에 공중에 뜨면 중단 (InterruptAction)
 *	- Stowing (무기 넣기), Drawing (무기 꺼내기)	: 장비 컴포넌트가 진행, 중단하면 체크포인트 전에는 취소, 뒤에는 완료
 *	- 줍기(Pickup)는 추후 값 추가
 */
UENUM(BlueprintType)
enum class ETPSActionState : uint8
{
	None,
	Reloading,
	Stowing,
	Drawing
};

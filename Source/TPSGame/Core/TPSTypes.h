// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "TPSTypes.generated.h"

/**
 * 무기 전용 트레이스 채널
 *	- Project Settings > Engine > Collision 에서 "첫 번째"로 추가한 Trace Channel(이름: Weapon)이 ECC_GameTraceChannel1 에 해당함
 */
#define TPS_TRACE_WEAPON ECC_GameTraceChannel1
#define TPS_TRACE_AIM	 ECC_GameTraceChannel2	// 조준점 (캐릭터는 캡슐로 받음 -> 팔다리 사이로 조준점이 뒤쪽 벽으로 튀지 않음, 월드 물체는 Weapon과 같이 Block)

 /**
  * 면 종류 (피지컬 머티리얼의 Surface Type, 피탄·탄흔·발걸음 공용)
  *	- Project Settings > Engine > Physics > Physical Surface 에 등록한 순서 = 번호 (에셋에 번호로 저장되므로 순서는 바꾸지 않고 뒤에 추가만)
  *	- 피지컬 머티리얼이 없는 면 = SurfaceType_Default (콘크리트·돌로 취급)
  */
#define TPS_SURFACE_DEFAULT	SurfaceType_Default
#define TPS_SURFACE_METAL	SurfaceType1
#define TPS_SURFACE_WOOD	SurfaceType2
#define TPS_SURFACE_DIRT	SurfaceType3
#define TPS_SURFACE_GRASS	SurfaceType4
#define TPS_SURFACE_WATER	SurfaceType5
#define TPS_SURFACE_GLASS	SurfaceType6
#define TPS_SURFACE_FLESH	SurfaceType7

/**
 * 플레이어별 레이드 결과
 */
UENUM(BlueprintType)
enum class ETPSRaidStatus : uint8
{
	InRaid,
	Extracted,
	KilledInAction,
	MissingInAction
};

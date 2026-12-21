// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "TPSAmmoTypes.generated.h"

/**
 * 탄약 구경 (인벤토리 수량과 무기 장전의 기준, 탄약 아이템의 탄약 조각이 하나를 가짐)
 *	- 새 구경은 뒤에 추가 (값 이름은 'Ammo + 구경', 표시 이름은 실제 표기)
 *	- 값 이름을 바꾸면 Config/DefaultEngine.ini 의 [CoreRedirects]에 EnumRedirects 추가 (저장된 BP 값 유지)
 */
UENUM(BlueprintType)
enum class ETPSAmmoType : uint8
{
	None,
	Ammo545x39 UMETA(DisplayName = "5.45x39mm")
};

// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Item/TPSItemFragment.h"
#include "Core/TPSTypes.h"
#include "TPSAmmoFragment.generated.h"

class UStaticMesh;

/**
 * 탄약 조각 (탄약 아이템에 붙임, ex_ 'DA_Ammo_545x39')
 *	- 탄 자체의 성질만 가짐: 구경, 피해량, 기준 총구 속도, 공기저항, 탄피 모양
 *	- 무기가 장전한 탄약 아이템에서 이 조각을 찾아 사용
 *	- 실제 총구 속도 = 기준 총구 속도 x 무기의 총구 속도 배율 (총열 길이 차이)
 *	- 예광탄·궤적·피탄 효과는 현재 탄약과 무관하게 공용 (무기의 FX 컴포넌트)
 *	- 기본값 = 5.45x39mm 근사 (기존 무기 값)
 */
UCLASS()
class TPSGAME_API UTPSAmmoFragment : public UTPSItemFragment
{
	GENERATED_BODY()

public:
	// 구경 (인벤토리 수량 조회·재장전의 기준)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo")
	ETPSAmmoType Caliber = ETPSAmmoType::None;

	// 피해량 (한 발, 부위 배율은 추후)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo", meta = (ClampMin = "0"))
	float Damage = 15.f;

	// 기준 총구 속도 (cm/s, 880 m/s, 탄약 제원의 측정 총열 기준)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo", meta = (ClampMin = "1"))
	float MuzzleVelocity = 88000.f;

	// 공기저항 계수 (1/cm, 탄두 모양의 성질, 감속 = 계수 x 속도^2, 거리 x에서 속도 = 총구 속도 x e^(-계수 x 거리), 300m에서 약 74%)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo", meta = (ClampMin = "0"))
	float DragCoefficient = 0.00001f;

	// 탄피 메시 (탄피 배출 나이아가라의 User 파라미터 'ShellMesh'로 전달, 비면 나이아가라에 지정된 기본 메시)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo")
	TObjectPtr<UStaticMesh> ShellMesh;
};

// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Chaos/ChaosEngineInterface.h"
#include "TPSWeaponImpactSet.generated.h"

class UNiagaraSystem;
struct FHitResult;

/**
 * 면 종류 하나의 피탄 효과
 *	- System	: 피탄 Niagara 시스템 (사용자 파라미터 Hit Normal·Hit Direction·Hit Velocity를 채워 생성)
 *	- 탄흔(데칼)·소리는 이후 단계에서 추가
 */
USTRUCT(BlueprintType)
struct FTPSWeaponImpactEffect
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact")
	TObjectPtr<UNiagaraSystem> System;
};

/**
 * 탄 종류별 피탄 효과 표 (면 종류 -> 효과)
 *	- 무기 FXComponent에서 지정, 총알이 맞은 순간 탄도 서브시스템이 PlayImpact 호출
 *	- 면 종류 = 맞은 면의 피지컬 머티리얼 Surface Type, 표에 없는 면(피지컬 머티리얼이 없는 면 포함)은 DefaultEffect
 *	- 각 화면이 자기 총알이 맞은 곳에 생성 (서버 = 판정용, 클라이언트 = 화면용, 데디케이티드 서버 = 없음)
 */
UCLASS(BlueprintType)
class TPSGAME_API UTPSWeaponImpactSet : public UDataAsset
{
	GENERATED_BODY()

public:
	// 피탄 효과 생성 (맞은 곳·맞은 면 방향은 Hit, Direction = 날아온 방향, 길이 1)
	void PlayImpact(const UObject* WorldContextObject, const FHitResult& Hit, const FVector& Direction) const;

protected:
	// 표에 없는 면의 효과 (콘크리트·돌)
	UPROPERTY(EditDefaultsOnly, Category = "Impact")
	FTPSWeaponImpactEffect DefaultEffect;

	// 면 종류별 효과
	UPROPERTY(EditDefaultsOnly, Category = "Impact")
	TMap<TEnumAsByte<EPhysicalSurface>, FTPSWeaponImpactEffect> SurfaceEffects;

	// 효과의 Hit Velocity 크기 (cm/s, 실제 총알 속도가 아닌 연출용 값, 면을 따라 쓸려 나가는 세기 -> 비스듬히 맞을수록 큼, 정면이면 0)
	UPROPERTY(EditDefaultsOnly, Category = "Impact", meta = (ClampMin = "0"))
	float HitSpeed = 300.f;

	// 효과를 면 바깥으로 띄우는 거리 (cm, 표면에서 시작한 파편이 면과 겹쳐 뒤로 새지 않게)
	UPROPERTY(EditDefaultsOnly, Category = "Impact", meta = (ClampMin = "0"))
	float SurfaceOffset = 1.f;

private:
	// 면 종류의 효과 (표에 없거나 시스템이 비었으면 DefaultEffect)
	const FTPSWeaponImpactEffect& GetEffect(EPhysicalSurface Surface) const;
};

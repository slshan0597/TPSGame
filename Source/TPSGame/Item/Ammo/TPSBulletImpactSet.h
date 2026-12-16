// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Chaos/ChaosEngineInterface.h"
#include "TPSBulletImpactSet.generated.h"

class UNiagaraSystem;
class UMaterialInterface;
class USoundBase;

/**
 * 면 종류 하나의 오래 남는 탄흔
 *	- Material		: 탄흔 데칼 머티리얼 (효과의 짧은 탄흔과 같은 것, 비어 있으면 오래 남는 탄흔 없음 -> 유리·수면·살)
 *	- Size			: 기준 크기 (cm, 전체 크기 = Niagara Decal Size와 같은 기준)
 *	- SizeVariation	: 크기 무작위 폭 (비율, 0.25 = ±25%)
 *	- 효과의 짧은 탄흔도 같은 크기·회전을 받음 (사용자 파라미터 Decal Size·Decal Rotation)
 */
USTRUCT(BlueprintType)
struct FTPSBulletImpactDecal
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact")
	TObjectPtr<UMaterialInterface> Material;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact", meta = (ClampMin = "0"))
	float Size = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact", meta = (ClampMin = "0", ClampMax = "1"))
	float SizeVariation = 0.1f;
};

/**
 * 면 종류 하나의 피탄 연출 (세 연출은 서로 독립, 빈 칸은 그 연출 없음)
 *	- System	: 피탄 Niagara 시스템 (사용자 파라미터 Hit Normal·Hit Direction·Hit Velocity·Decal Size·Decal Rotation을 채워 생성)
 *	- Decal		: 오래 남는 탄흔 (Material이 비어 있으면 탄흔 없음 -> 유리·물·살)
 *	- Sound		: 피탄 소리 (사운드 큐: 여러 소리 중 무작위, 감쇠·Concurrency는 큐 설정, 맞은 곳에서 3D)
 */
USTRUCT(BlueprintType)
struct FTPSBulletImpactEffect
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact")
	TObjectPtr<UNiagaraSystem> System;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact")
	FTPSBulletImpactDecal Decal;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact")
	TObjectPtr<USoundBase> Sound;
};

/**
 * 탄 종류별 피탄 표 (면 종류 -> 효과·탄흔·소리), 데이터만 가짐
 *	- 탄약 조각(UTPSAmmoFragment의 ImpactSet)에서 지정, 총알이 맞은 순간 피탄 서브시스템(UTPSBulletImpactSubsystem)이 이 표로 연출
 *	- 면 종류 = 맞은 면의 피지컬 머티리얼 Surface Type
 *	  표에 있는 면은 그 줄 그대로 (빈 칸 = 그 연출 없음), 표에 없는 면(피지컬 머티리얼이 없는 면 포함)은 DefaultEffect
 *	- 맞을 때마다의 화면 연출만 맡음: 물체의 상태 변화(유리 깨짐·체력 등)는 그 물체가 서버 데미지로 처리해 복제, 관통·도탄은 탄도 서브시스템
 *	- 각 화면이 자기 총알이 맞은 곳에 생성 (서버 = 판정용, 클라이언트 = 화면용, 데디케이티드 서버 = 없음)
 */
UCLASS(BlueprintType)
class TPSGAME_API UTPSBulletImpactSet : public UDataAsset
{
	GENERATED_BODY()

	friend class UTPSBulletImpactSubsystem;		// 설정 값은 피탄 서브시스템만 읽음

public:
	// 면 종류의 연출 (표에 있으면 그 줄 그대로, 없으면 DefaultEffect)
	const FTPSBulletImpactEffect& GetEffect(EPhysicalSurface Surface) const;

protected:
	// 표에 없는 면의 효과 (콘크리트·돌)
	UPROPERTY(EditDefaultsOnly, Category = "Impact")
	FTPSBulletImpactEffect DefaultEffect;

	// 면 종류별 효과
	UPROPERTY(EditDefaultsOnly, Category = "Impact")
	TMap<TEnumAsByte<EPhysicalSurface>, FTPSBulletImpactEffect> SurfaceEffects;

	// 효과의 Hit Velocity 크기 (cm/s, 실제 총알 속도가 아닌 연출용 값, 면을 따라 쓸려 나가는 세기 -> 비스듬히 맞을수록 큼, 정면이면 0)
	UPROPERTY(EditDefaultsOnly, Category = "Impact", meta = (ClampMin = "0"))
	float HitSpeed = 300.f;

	// 효과를 면 바깥으로 띄우는 거리 (cm, 표면에서 시작한 파편이 면과 겹쳐 뒤로 새지 않게)
	UPROPERTY(EditDefaultsOnly, Category = "Impact", meta = (ClampMin = "0"))
	float SurfaceOffset = 1.f;

	// 탄흔이 남는 시간 (초, 피격 시점부터, 0 = 상한으로만 지움)
	UPROPERTY(EditDefaultsOnly, Category = "Impact|Decal", meta = (ClampMin = "0"))
	float DecalLifeSpan = 60.f;

	// 수명이 끝난 뒤 흐려지는 시간 (초)
	UPROPERTY(EditDefaultsOnly, Category = "Impact|Decal", meta = (ClampMin = "0"))
	float DecalFadeOutTime = 3.f;

	// 탄흔 머티리얼의 Decal Color 입력 (MI_BulletHole: 가운데 빛 = RGB x A, 0 = 빛 없는 검은 구멍, 빛은 효과의 짧은 탄흔이 맡음)
	UPROPERTY(EditDefaultsOnly, Category = "Impact|Decal")
	FLinearColor DecalColor = FLinearColor(0.f, 0.f, 0.f, 0.f);

	// 그리는 순서 (작을수록 먼저 = 밑, 효과의 짧은 탄흔보다 밑에 깔리게 음수)
	UPROPERTY(EditDefaultsOnly, Category = "Impact|Decal")
	int32 DecalSortOrder = -1;

	// 화면에서 이 크기보다 작으면 숨김 (0 = 멀어도 숨기지 않음, 효과의 짧은 탄흔과 같음)
	UPROPERTY(EditDefaultsOnly, Category = "Impact|Decal", meta = (ClampMin = "0"))
	float DecalFadeScreenSize = 0.f;
};

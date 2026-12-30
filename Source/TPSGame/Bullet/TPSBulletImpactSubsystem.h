// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "TPSBulletImpactSubsystem.generated.h"

class  UTPSBulletImpactSet;
class  UDecalComponent;
struct FTPSBulletImpactEffect;
struct FHitResult;

/**
 * 피탄 연출 서브시스템 (월드마다 하나, 각 화면)
 *	- 총알이 맞은 곳에 피탄 효과(Niagara)와 오래 남는 탄흔(데칼)을 생성하고 피탄 소리를 재생 (피탄 표의 빈 칸은 생략)
 *	- 탄흔은 효과의 짧은 탄흔과 같은 크기·회전으로 그 밑에 깔림 -> 효과(빛나다 식는 구멍)가 사라지면 같은 모양의 구멍이 남음
 *	- 탄흔 수명은 피탄 표, 개수는 월드 상한(TPS.ImpactDecal.Max, 넘으면 오래된 것부터 흐리게 지움)
 *	- 연출만 맡음 (판정·데미지·관통은 탄도 서브시스템)
 */
UCLASS()
class TPSGAME_API UTPSBulletImpactSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	//~ [동작]
	// 피탄 연출 (맞은 곳·맞은 면 방향은 Hit, Direction = 날아온 방향, 길이 1)
	void PlayImpact(const UTPSBulletImpactSet& ImpactSet, const FHitResult& Hit, const FVector& Direction);

private:
	//~ [동작]
	// 피탄 효과 생성 (탄흔 크기·회전을 사용자 파라미터로 넘김 -> 효과의 짧은 탄흔이 같은 모양)
	void SpawnEffect(const UTPSBulletImpactSet& ImpactSet, const FTPSBulletImpactEffect& Effect, const FVector& Location, const FVector& Normal, const FVector& Direction, float DecalSize, float DecalAngle) const;

	// 오래 남는 탄흔 생성 (맞은 컴포넌트에 붙임, 캐릭터이거나 머티리얼이 없으면 nullptr)
	UDecalComponent* SpawnDecal(const UTPSBulletImpactSet& ImpactSet, const FTPSBulletImpactEffect& Effect, const FHitResult& Hit, const FVector& Location, const FVector& Normal, float DecalSize, float DecalAngle) const;

	// 탄흔 등록 (상한을 넘으면 오래된 것부터 흐리게 지움)
	void AddDecal(UDecalComponent* Decal);

	//~ [상태]
	TArray<TWeakObjectPtr<UDecalComponent>> Decals;	// 남아 있는 탄흔 (생성 순서, 앞이 오래된 것)
};

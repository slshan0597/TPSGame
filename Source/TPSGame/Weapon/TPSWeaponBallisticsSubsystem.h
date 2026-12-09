// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Engine/HitResult.h"
#include "TPSWeaponBallisticsSubsystem.generated.h"

class AController;
class UNiagaraSystem;
class UNiagaraComponent;
class UTPSWeaponImpactSet;

/**
 * 총알 설정 (발사하는 무기가 채워서 넘김)
 */
struct FTPSWeaponBulletParams
{
	TWeakObjectPtr<AActor>		Shooter;					// 쏜 캐릭터 (트레이스에서 제외)
	TWeakObjectPtr<AActor>		Weapon;						// 데미지를 준 물체
	TWeakObjectPtr<AController> InstigatorController;		// 쏜 사람 (킬 수 집계, AI 반격 판단)

	bool  bShooterIsPlayer = false;	// AI끼리 피해를 주지 않기 위한 판단
	float Damage		   = 0.f;
	float DragCoefficient  = 0.f;	// 공기저항 계수 (1/cm)
	float MaxLifetime	   = 3.f;	// 이 시간이 지나면 제거 (초)
	bool  bDealDamage	   = false;	// 서버 판정용 총알만 true (클라이언트 화면용은 데미지 없음)
	bool  bDrawDebug	   = false;	// 경로 디버그 표시

	TWeakObjectPtr<UNiagaraSystem>		TracerSystem;	// 예광탄 (모든 화면, 주기에 맞는 발만, 비어 있으면 없음)
	TWeakObjectPtr<UNiagaraSystem>		TrailSystem;	// 궤적 (쏜 사람 화면만, 비어 있으면 없음)
	TWeakObjectPtr<UTPSWeaponImpactSet> ImpactSet;		// 피탄 효과 표 (이 컴퓨터 화면에 보이는 총알만, 비어 있으면 없음)
};

/**
 * 무기 탄도 서브시스템 (월드마다 하나)
 *	- 날아가는 총알을 모두 관리 (액터가 아닌 가벼운 데이터)
 *	- 매 프레임 중력·공기저항으로 속도를 바꾸고, 이동한 구간만 트레이스
 *	- 서버: 판정용 총알 (명중 시 데미지) / 클라이언트: 화면용 총알 (같은 계산, 데미지 없음)
 *	- 무기와 쏜 사람이 사라져도 이미 날아간 총알은 계속 날아감
 */
UCLASS()
class TPSGAME_API UTPSWeaponBallisticsSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// 총알 발사 (출발점, 초기 속도 = 방향 x 총구 속도)
	void FireBullet(const FVector& Origin, const FVector& Velocity, const FTPSWeaponBulletParams& Params);

	virtual void	Tick(float DeltaTime) override;
	virtual TStatId GetStatId()			  const override;

private:
	struct FTPSBullet
	{
		FVector							  Location = FVector::ZeroVector;
		FVector							  Velocity = FVector::ZeroVector;
		float							  Age	   = 0.f;
		FTPSWeaponBulletParams			  Params;
		TWeakObjectPtr<UNiagaraComponent> Tracer;	// 예광탄 (총알 위치를 따라감)
		TWeakObjectPtr<UNiagaraComponent> Trail;	// 궤적 (총알 위치를 따라감)
	};

	struct FTPSBulletHit
	{
		FTPSWeaponBulletParams Params;
		FHitResult			   Hit;
		FVector				   Direction = FVector::ZeroVector;
	};

	struct FTPSTracerStop
	{
		TWeakObjectPtr<UNiagaraComponent> Tracer;
		FVector							  Location = FVector::ZeroVector;	// 끝 위치 (탄착점 또는 마지막 위치)
	};

	// 한 총알을 이번 프레임만큼 이동 (명중하면 OutHit을 채우고 true, 계속 날아가면 false)
	bool StepBullet(FTPSBullet& Bullet, float DeltaTime, FHitResult& OutHit) const;

	// 명중 처리 (판정용 총알만 데미지)
	void ApplyHit(const FTPSBulletHit& BulletHit) const;

	// 예광탄·궤적 컴포넌트 생성 (총구, 진행 방향, 풀링, 시스템이 없으면 nullptr)
	UNiagaraComponent* SpawnTrailComponent(UNiagaraSystem* System, const FVector& Origin, const FVector& Velocity) const;

	// 예광탄·궤적 끝내기 (다음 Tick에 끝 위치로 옮기고, 그다음 Tick에 끔 -> 마지막 구간까지 그려짐)
	void StopTracer(FTPSBullet& Bullet, const FVector& EndLocation);

	TArray<FTPSBullet>						  Bullets;
	TArray<FTPSTracerStop>					  StoppingTracers;	// 이번 프레임에 끝난 예광탄·궤적 (다음 Tick에서 끝 위치로 옮김)
	TArray<TWeakObjectPtr<UNiagaraComponent>> EndingTracers;	// 끝 위치로 옮긴 예광탄·궤적 (다음 Tick에서 끔)
};

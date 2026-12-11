// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Engine/HitResult.h"
#include "TPSBulletBallisticsSubsystem.generated.h"

class AController;
class UNiagaraSystem;
class UNiagaraComponent;
class UTPSAmmoFragment;

/**
 * 총알 발사 정보 (쏘는 쪽이 채워서 넘김)
 *	- 탄의 성질(피해량·공기저항)과 효과(예광탄·궤적·지나가는 소리·피탄)는 넘기지 않음 -> 탄약 조각에서 탄도 서브시스템이 정함
 */
struct FTPSBulletLaunch
{
	FVector Origin	 = FVector::ZeroVector;	// 출발점 (총구)
	FVector Velocity = FVector::ZeroVector;	// 초기 속도 (방향 x 실제 총구 속도, cm/s)

	TWeakObjectPtr<AActor>		Shooter;				// 쏜 캐릭터 (트레이스에서 제외)
	TWeakObjectPtr<AActor>		DamageCauser;			// 데미지를 준 물체 (무기 등, 트레이스에서 제외)
	TWeakObjectPtr<AController> InstigatorController;	// 쏜 사람 (킬 수 집계, AI 반격 판단)

	int32 ShotIndex		   = 0;		// 발 번호 (예광탄 주기, 모든 화면에서 같은 값)
	float MaxLifetime	   = 3.f;	// 이 시간이 지나면 제거 (초)
	bool  bShooterIsPlayer = false;	// AI끼리 피해를 주지 않기 위한 판단
	bool  bAuthoritative   = false;	// 서버 판정용 총알 (데미지), 아니면 화면용
	bool  bShooterView	   = false;	// 이 화면이 쏜 사람의 화면 (궤적 표시, 지나가는 소리 제외)
	bool  bDrawDebug	   = false;	// 경로 디버그 표시
};

/**
 * 총알 탄도 서브시스템 (월드마다 하나)
 *	- 날아가는 총알을 모두 관리 (액터가 아닌 가벼운 데이터)
 *	- 쏘는 쪽은 탄약 조각과 발사 정보만 넘기고, 탄의 성질·효과는 여기서 탄약 조각으로 정함
 *	- 매 프레임 중력·공기저항으로 속도를 바꾸고, 이동한 구간만 트레이스
 *	- 서버: 판정용 총알 (명중 시 데미지) / 클라이언트: 화면용 총알 (같은 계산, 데미지 없음)
 *	- 무기와 쏜 사람이 사라져도 이미 날아간 총알은 계속 날아감
 */
UCLASS()
class TPSGAME_API UTPSBulletBallisticsSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// 총알 발사 (탄약 조각: 탄의 성질·효과, 발사 정보: 출발점·초기 속도·쏜 사람·발 번호 등)
	void FireBullet(const UTPSAmmoFragment& Ammo, const FTPSBulletLaunch& Launch);

	virtual void	Tick(float DeltaTime) override;
	virtual TStatId GetStatId()			  const override;

private:
	/**
	 * 총알 단계
	 *	- Flying	: 날아가는 중
	 *	- Stopping	: 이번 프레임에 끝남 (명중·수명) -> 다음 Tick에서 예광탄·궤적을 끝 위치로 옮김 (마지막 구간이 그려짐)
	 *	- Ending	: 끝 위치로 옮김 -> 다음 Tick에서 예광탄·궤적을 끔 (남은 꼬리가 사라지면 풀로 반환)
	 *	- Done		: 목록에서 제거
	 */
	enum class EBulletPhase : uint8
	{
		Flying,
		Stopping,
		Ending,
		Done
	};

	/**
	 * 날아가는 총알 하나
	 *	- 탄약 값(피해량·공기저항·피탄 표·소리)은 복사하지 않고 탄약 조각에서 바로 읽음
	 */
	struct FTPSBullet
	{
		FTPSBulletLaunch					   Launch;	// 발사 정보 (쏜 사람, 판정용 여부 등)
		TWeakObjectPtr<const UTPSAmmoFragment> Ammo;	// 탄약 조각 (탄의 성질·효과)
		FVector								   Location		 = FVector::ZeroVector;
		FVector								   Velocity		 = FVector::ZeroVector;
		float								   Age			 = 0.f;
		EBulletPhase						   Phase		 = EBulletPhase::Flying;
		bool								   bFlybyPending = false;	// 지나가는 소리를 낼 총알인데 아직 재생 안 함
		TWeakObjectPtr<UNiagaraComponent>	   Tracer;					// 예광탄 (총알 위치를 따라감)
		TWeakObjectPtr<UNiagaraComponent>	   Trail;					// 궤적 (총알 위치를 따라감)
	};

	// 한 총알을 이번 프레임만큼 이동 (명중하면 OutHit을 채우고 true, 계속 날아가면 false)
	bool StepBullet(FTPSBullet& Bullet, const UTPSAmmoFragment& Ammo, float DeltaTime, FHitResult& OutHit) const;

	// 명중 데미지 (판정용 총알만)
	void ApplyHit(const FTPSBullet& Bullet, const FHitResult& Hit) const;

	// 예광탄·궤적 컴포넌트 생성 (총구, 진행 방향, 풀링, 시스템이 없으면 nullptr)
	UNiagaraComponent* SpawnTrailComponent(UNiagaraSystem* System, const FVector& Origin, const FVector& Velocity) const;

	// 총알 끝내기 (끝 위치 기록, 예광탄·궤적이 있으면 Stopping, 없으면 바로 Done)
	static void FinishBullet(FTPSBullet& Bullet, const FVector& EndLocation);

	// 지나가는 소리 (이번 프레임 구간 Start -> End에서 듣는 위치와 가장 가까운 점을 지나고, 그 거리가 탄약의 FlybyRadius 안이면 그 점에서 한 번 재생)
	void TryPlayFlyby(FTPSBullet& Bullet, const UTPSAmmoFragment& Ammo, const FVector& Start, const FVector& End, const FVector& ListenerLocation) const;

	// 이 화면의 듣는 위치 (거리 판정 기준: 조종 중인 캐릭터의 눈 높이, 캐릭터가 없으면 카메라, 로컬 플레이어가 없으면 false: 데디케이티드 서버 등)
	bool GetListenerLocation(FVector& OutLocation) const;

	TArray<FTPSBullet> Bullets;
};

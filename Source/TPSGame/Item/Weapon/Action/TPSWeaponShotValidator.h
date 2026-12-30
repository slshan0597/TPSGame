// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Item/Weapon/Action/TPSWeaponRecoil.h"
#include "TPSWeaponShotValidator.generated.h"

class UTPSWeaponFireComponent;

/**
 * 서버 사격 검증 설정 (사격 컴포넌트가 가지고, 무기 BP의 FireComponent → Weapon → Validation에서 지정)
 *	- 모든 발: 발 번호, 연사 속도(쏜 시각 기준 발사 예산), 출발점 거리, 큰 각도(최후 안전장치)
 *	- 원격 플레이어만 (서버가 직접 조종하는 호스트·AI는 쏘는 쪽 검사를 그대로 믿음): 쏜 시각, 사격 가능 상태·준비 시간, 사격 경로, 기대 방향과의 오차
 *	- 쏜 시각		: 쏘는 쪽 시계 + 서버가 관찰한 가장 작은 시간 차(= 가장 짧은 지연) -> 서버 시계 기준, 상태 기록 시간(조준 동기화 컴포넌트의 ServerStateHistoryTime)보다 오래되면 거부
 *	- 되감기 구간	: 쏜 시각 - ServerRewindMargin ~ 지금 (서버는 클라이언트의 상태를 도착한 뒤 반영하므로, 쏜 순간의 상태는 쏜 시각 이후 기록에 있음)
 *	- ServerFireBurstShots		: 발사 예산 최대치 (쏜 시각 간격 / 발사 간격만큼 채워지고 한 발에 1 소모, 쏘는 쪽 프레임 단위 오차와 지연 변화를 흡수)
 *	- ServerRewindMargin		: 되감기 구간 앞쪽 여유 (이동 정보와 발사 요청의 도착 시간 차이, 프레임 오차)
 *	- ServerRewindInterpStep	: 이웃한 상태 기록의 조준이 이 각도(도)보다 벌어지면 그 사이를 나눠서 평가 (네트워크에서 합쳐져 서버에 도착하지 않은 중간 조준 보완)
 *	- ServerFireGraceTime		: 준비 시간 유예 (사격 가능이 된 뒤 캐릭터의 ReadyTime - 이 값 이상 지났으면 준비됨)
 *	- ShotAngleTolerance		: 기대 방향과의 허용 오차 = 기본(조준 / 비조준) + 쏜 순간의 총구 튐(검증 전용 반동) + (비조준만) 조준 회전 속도 x ShotAngleTurnLagTimeHip
 *									(비조준 상체가 카메라를 늦게 따라오는 시간, 상태 기록마다 그 순간의 회전 속도로 따로 계산해 하나라도 허용치 안이면 통과)
 *	- ShotNearObstacleDistance	: 받은 사격 방향 바로 앞 이 거리 안이 장애물이면 방향 검사 생략 (탄은 바로 앞 장애물에 맞아 방향 이득이 없음, 안전장치)
 *	- bEnforceShotDirection		: 방향 오차로 실제 거부할지 (허용치 측정 중에는 끄고 로그만)
 *	- bLogShotValidation		: 원격 플레이어의 발마다 검사 값과 거부 원인을 Output Log에 출력 (측정·디버깅용)
 */
USTRUCT(BlueprintType)
struct TPSGAME_API FTPSWeaponShotValidationSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Validation") float MaxShotOriginDistance	= 300.f;	// 총구가 캐릭터에서 이 거리보다 멀면 거부
	UPROPERTY(EditAnywhere, Category = "Validation") float MaxShotAngleError		= 60.f;		// 사격 방향이 조준 방향과 이 각도보다 다르면 거부
	UPROPERTY(EditAnywhere, Category = "Validation") float ServerFireBurstShots		= 2.f;
	UPROPERTY(EditAnywhere, Category = "Validation") float ServerRewindMargin		= 0.05f;
	UPROPERTY(EditAnywhere, Category = "Validation") float ServerRewindInterpStep	= 1.f;
	UPROPERTY(EditAnywhere, Category = "Validation") float ServerFireGraceTime		= 0.15f;
	UPROPERTY(EditAnywhere, Category = "Validation") float ShotAngleToleranceADS	= 3.f;
	UPROPERTY(EditAnywhere, Category = "Validation") float ShotAngleToleranceHip	= 6.f;
	UPROPERTY(EditAnywhere, Category = "Validation") float ShotAngleTurnLagTimeHip	= 0.12f;
	UPROPERTY(EditAnywhere, Category = "Validation") float ShotNearObstacleDistance = 300.f;
	UPROPERTY(EditAnywhere, Category = "Validation") bool  bEnforceShotDirection	= true;
	UPROPERTY(EditAnywhere, Category = "Validation") bool  bLogShotValidation		= false;
};

/**
 * 서버 사격 검증 (사격 컴포넌트가 가짐, 서버 전용: 발사 요청 한 발을 받아들일지 판단)
 *	- 사격 컴포넌트의 HandleShot이 받기(재장전 중·쏠 탄 없음 무시) -> Validate -> 통과하면 실행(탄 소비·판정용 총알·다른 화면 연출)
 *	- 쏘는 쪽 계산을 서버에서 다시 함 -> 연사 간격·반동 설정·시드·조준 여부·총신 조준점·손잡이~총구 거리는 사격 컴포넌트의 값을, 준비 시간은 캐릭터의 값을 그대로 읽음
 *	  (복사하지 않음: 서버가 재현하는 값은 설정 하나를 양쪽이 읽게, 사격 컴포넌트가 friend로 허용)
 *	- 되감기 기록은 캐릭터의 조준 동기화 컴포넌트 (UTPSCharacterAimSyncComponent)
 *	- 서버 기록: 마지막 발 번호, 발사 예산, 마지막으로 받아들인 쏜 시각, 시계 차, 검증 전용 반동 (주인이 바뀌면 Reset)
 */
struct TPSGAME_API FTPSWeaponShotValidator
{
public:
	//~ [동작]
	// 서버 기록 초기화 (사격 컴포넌트의 BeginPlay(서버)·ResetServerShotRecords가 호출, 발사 예산은 최대치로)
	void Reset(const FTPSWeaponShotValidationSettings& Settings);

	// 발사 요청 한 발 검증 (통과하면 true + 이 발을 서버 기록에 반영, 거부 원인은 bLogShotValidation이면 Output Log, ClientTime: 쏜 시각, 쏘는 쪽 시계 / 호스트·AI는 무시)
	bool Validate(const UTPSWeaponFireComponent& Fire, const FVector& ShotOrigin, const FVector& ShotDirection, int32 ShotIndex, float ClientTime);

private:
	//~ [조회]
	// 검사 (Validate가 호출)
	//	- GetExpectedShotDirection	: 받은 출발점에서 기대되는 사격 방향 (조준선 위에서 받은 방향과 가장 가까운 점을 겨눈 총신, 조준선은 되감기 구간의 상태 기록 중 하나, BarrelKick: 쏜 순간의 총구 튐)
	//	- GetShotAngleTolerance		: 기대 방향과의 허용 각도 (AimTurnSpeed: 그 상태의 조준 회전 속도, RecoilDeviation: 쏜 순간의 총구 튐 크기)
	//	- IsShotPathBlocked			: 몸 -> 손 -> 총구 경로가 막혔는지 (총구를 벽 너머로 내민 사격, BodyLocation: 쏜 순간의 캐릭터 위치)
	//	- IsShotNearObstacle		: 받은 사격 방향 바로 앞(ShotNearObstacleDistance 안)이 장애물(캐릭터 제외)인지
	FVector GetExpectedShotDirection(const UTPSWeaponFireComponent& Fire, const FVector& ShotOrigin, const FVector& ShotDirection, const FVector& ViewLocation, const FVector& ViewDirection, const FVector2D& BarrelKick) const;
	float	GetShotAngleTolerance(const UTPSWeaponFireComponent& Fire, float AimTurnSpeed, float RecoilDeviation)																										   const;
	bool	IsShotPathBlocked(const UTPSWeaponFireComponent& Fire, const FVector& BodyLocation, const FVector& ShotOrigin, const FVector& ShotDirection)																   const;
	bool	IsShotNearObstacle(const UTPSWeaponFireComponent& Fire, const FVector& ShotOrigin, const FVector& ShotDirection)																							   const;

	//~ [상태]
	int32 LastServerShotIndex	 = -1;								// 서버가 마지막으로 받은 발 번호 (같은 요청 반복·조작 차단)
	float ServerFireBudget		 = 0.f;								// 서버 발사 예산 (쏜 시각 간격만큼 채워지고 한 발에 1 소모, 최대 ServerFireBurstShots)
	float LastServerFireTime	 = -1000.f;							// 서버가 마지막으로 받아들인 발의 쏜 시각 (서버 시계)
	float ServerClientTimeOffset = TNumericLimits<float>::Max();	// 서버 시계 - 쏘는 쪽 시계의 가장 작은 값 (= 가장 짧은 지연, 쏜 시각을 서버 시계로 바꿀 때 더함)

	FTPSWeaponRecoil ValidationRecoil;					// 검증 전용 반동 (원격 플레이어의 쏜 시각 간격으로 진행 -> 쏜 순간의 총구 튐 재현, 화면용 반동은 사격 컴포넌트가 받아들인 시각 기준)
	float			 ValidationRecoilTime = -1000.f;	// 검증 전용 반동을 마지막으로 진행한 쏜 시각
};

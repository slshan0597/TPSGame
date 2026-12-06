// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "TPSWeaponRecoil.generated.h"

/**
 * 무기 반동 설정 (무기 BP의 Class Defaults -> Weapon|Recoil, 기본값 = 비조준 기준)
 *	- 카메라 반동 : 크로스헤어(컨트롤러 회전)가 튐, 쏜 사람 화면만 (플레이어가 마우스로 제어)
 *	- 총구 튐	  : 총구가 크로스헤어보다 잠깐 더 튀었다 복귀, 모든 화면 (총신 목표점에 더함 -> 탄도 그대로 따라감, 연사 배율 없음)
 *	- 연사		  : 연사가 길어질수록 한 발 카메라 반동이 SustainedScale까지 줄어듦 (방향은 유지, 오름세·흔들림이 점점 줄어듦)
 *	- 회복		  : 쏘는 중에도 항상, 남은 회복량에 비례 (많이 올라갈수록 빨리 돌아옴, 손을 떼면 멈춤 없이 이어서)
 *	- 조준(ADS)	  : 카메라·총구에 각자의 배율 (기본: 조준은 카메라가 크고 총구가 작음 = 견착해서 제어, 비조준은 반대 = 총이 손에서 튐)
 *	                두 배율을 같게 하면 자세별 성격은 같고 크기만 다른 방식
 *	- 수직(위쪽)·수평(좌우) 축 배율은 무기가 넘김 (추후 손잡이 등 부착물)
 */
USTRUCT(BlueprintType)
struct TPSGAME_API FTPSWeaponRecoilSettings
{
	GENERATED_BODY()

	// 카메라 반동 (한 발, 비조준)
	UPROPERTY(EditAnywhere, Category = "Recoil") float CameraPitch			   = 0.7f;	// 위쪽 (도)
	UPROPERTY(EditAnywhere, Category = "Recoil") float CameraYawDrift		   = 0.25f;	// 좌우 흐름 최대 (도, 연사마다 -값 ~ +값 중 무작위 방향 -> 왼쪽 위 / 위 / 오른쪽 위)
	UPROPERTY(EditAnywhere, Category = "Recoil") int32 CameraYawDriftStartShot = 3;		// 연사 중 몇 번째 발부터 흐름 (0부터)
	UPROPERTY(EditAnywhere, Category = "Recoil") float CameraYawRandom		   = 0.25f;	// 좌우 무작위 (± 도)
	UPROPERTY(EditAnywhere, Category = "Recoil") float CameraKickSpeed		   = 40.f;	// 적용 빠르기 (클수록 즉시, 툭 튀는 느낌)
	UPROPERTY(EditAnywhere, Category = "Recoil") float CameraADSMultiplier	   = 1.2f;	// 조준 중 카메라 반동 배율

	// 연사
	UPROPERTY(EditAnywhere, Category = "Recoil") float BurstResetTime = 0.3f;	// 이 시간(초) 동안 안 쏘면 연사 끝 (흐름 방향·연사 배율 처음부터)
	UPROPERTY(EditAnywhere, Category = "Recoil") float SustainedScale = 0.25f;	// 연사가 길어지면 카메라 반동이 이 배율까지 줄어듦 (0 ~ 1)
	UPROPERTY(EditAnywhere, Category = "Recoil") float SustainedShots = 6.f;	// 줄어드는 빠르기 (이 발 수쯤에서 남은 차이의 약 63%, 작을수록 빨리)

	// 회복
	UPROPERTY(EditAnywhere, Category = "Recoil") float RecoveryRatio = 0.7f;	// 위쪽 반동 중 회복되는 비율 (0 ~ 1, 나머지는 영구적으로 올라감)
	UPROPERTY(EditAnywhere, Category = "Recoil") float RecoverySpeed = 5.f;		// 회복 빠르기 (초당 남은 회복량에 곱하는 비율)

	// 총구 튐 (한 발, 비조준)
	UPROPERTY(EditAnywhere, Category = "Recoil") float BarrelPitch		   = 1.2f;	// 위쪽 (도)
	UPROPERTY(EditAnywhere, Category = "Recoil") float BarrelYawRandom	   = 0.8f;	// 좌우 무작위 (± 도)
	UPROPERTY(EditAnywhere, Category = "Recoil") float BarrelRecoverySpeed = 15.f;	// 0으로 돌아오는 빠르기 (비조준 상체가 카메라를 따라오는 빠르기와 비슷하게)
	UPROPERTY(EditAnywhere, Category = "Recoil") float BarrelADSMultiplier = 0.5f;	// 조준 중 총구 튐 배율
};

/**
 * 무기 반동 상태와 계산 (무기가 하나 가짐)
 *	- 무작위 값은 (시드, 발 번호, 축)으로 만듦 -> 서버·다른 화면도 같은 값 (축: 0 = 총구 좌우, 1 = 카메라 좌우, 2 = 흐름 방향)
 *	- AxisScale: X = 수직(위쪽), Y = 수평(좌우) 배율 (부착물)
 */
struct TPSGAME_API FTPSWeaponRecoil
{
public:
	// 쏜 사람 화면 (플레이어): 연사 판단 + 카메라 반동 + 총구 튐, CurrentPitch = 지금 카메라 위아래 각도 (-180 ~ 180)
	void AddShooterShot(const FTPSWeaponRecoilSettings& Settings, bool bADS, const FVector2D& AxisScale, int32 Seed, int32 ShotIndex, float Now, float CurrentPitch);

	// 다른 화면, 서버 AI: 총구 튐만
	void AddBarrelKick(const FTPSWeaponRecoilSettings& Settings, bool bADS, const FVector2D& AxisScale, int32 Seed, int32 ShotIndex);

	// 매 프레임: 총구 튐 감소, (bApplyCamera면) 카메라 반동 적용·회복 -> 컨트롤러 회전에 더할 값
	FRotator Update(const FTPSWeaponRecoilSettings& Settings, float DeltaSeconds, bool bApplyCamera, float CurrentPitch);

	// 지금 총구 튐 (X = 위아래, Y = 좌우, 도)
	const FVector2D& GetBarrelKick() const { return BarrelKick; }

	// 최근 카메라 반동 중 상체가 아직 못 따라온 양 (도, 비조준만)
	float GetUnfollowedCameraKick() const { return UnfollowedCameraKick; }

private:
	static float Random(int32 Seed, int32 ShotIndex, int32 Axis);

	// 연사
	float LastShotTime		  = -1000.f;	// 직전 발 시각 (연사 판단)
	int32 BurstShotIndex	  = 0;			// 이번 연사에서 다음 발의 순번
	int32 BurstFirstShotIndex = 0;			// 이번 연사 첫 발 번호 (흐름 방향 무작위의 기준)

	// 카메라
	FRotator PendingCamera		  = FRotator::ZeroRotator;	// 아직 적용하지 않은 카메라 반동
	float	 RecoverablePitch	  = 0.f;					// 남은 회복량 (도)
	float	 RecoveryFloorPitch   = 0.f;					// 회복 하한 (회복량이 비어 있을 때 쏜 첫 발의 카메라 각도)
	float	 UnfollowedCameraKick = 0.f;					// 상체가 아직 못 따라온 카메라 반동 (도)
	bool	 bTrackUnfollowedKick = false;					// 마지막 발이 비조준인지 (조준은 상체가 카메라에 바로 붙어 못 따라온 양이 없음)

	// 총구
	FVector2D BarrelKick = FVector2D::ZeroVector;
};

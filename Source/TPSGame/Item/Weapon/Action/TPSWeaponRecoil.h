// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/TPSCharacterTypes.h"
#include "TPSWeaponRecoil.generated.h"

/**
 * 무기 반동 설정 (무기 BP의 사격 컴포넌트(FireComponent) -> Weapon|Recoil)
 *	- 실제 총처럼 발마다 툭 튀고, 몸이 받아내 되돌리는 방식 (총구 튐 = 통통 튀는 스프링, 조준 이동 = 툭 밀리고 천천히 돌아옴)
 *	- 총구 튐 (빠른 스프링)	 : 총이 손 안에서 튀었다 자리 잡음, 크로스헤어보다 총구·탄도가 잠깐 벗어남, 모든 화면
 *	- 조준 이동 (툭 밀리고 천천히 돌아옴) : 사수의 조준(크로스헤어·카메라)이 밀렸다 돌아옴, 쏜 사람 화면만
 *	  한 발 튐을 "튀는 빠르기"로 적용하고, 동시에 "돌아오는 빠르기"로 원위치를 향함 (과감쇠 스프링과 같은 모양)
 *	  연사하면 "밀리는 양 = 돌아오는 양"인 높이에서 저절로 멈춤 (약 한 발 튐 x 초당 발수 / 돌아오는 빠르기)
 *	  연사 긴장: 첫 발은 툭 튀고, 연사가 이어지면 사수가 버티듯 튀는 빠르기가 느려져 카메라가 발마다 덜컥이지 않음 (멀미 방지, 오르는 높이는 같음)
 *	- 총구 튐 충격 단위: 도/초 (발마다 그만큼의 속도를 더함), 강도(Stiffness): 클수록 빨리 돌아옴, 감쇠(Damping): 1 미만이면 살짝 지나쳤다 자리 잡음
 *	- 자세 배율: 조준은 견착해서 통제가 좋아 둘 다 작게, 비조준은 총구 튐이 큼 (확대 화면에서 크게 보이는 것은 FOV가 처리)
 *	- 수직(위쪽)·수평(좌우) 배율은 사격 컴포넌트가 넘김 (이동 중 배율 x 추후 손잡이 등 부착물)
 */
USTRUCT(BlueprintType)
struct TPSGAME_API FTPSWeaponRecoilSettings
{
	GENERATED_BODY()

	// 총구 튐 (빠른 스프링, 한 발)
	UPROPERTY(EditAnywhere, Category = "Recoil") float BarrelPitchImpulse = 60.f;	// 위쪽 충격 (도/초)
	UPROPERTY(EditAnywhere, Category = "Recoil") float BarrelYawImpulse   = 25.f;	// 좌우 무작위 충격 (± 도/초)
	UPROPERTY(EditAnywhere, Category = "Recoil") float BarrelStiffness	  = 30.f;	// 되돌아오는 강도 (클수록 빨리 복귀, 30 = 약 0.2초)
	UPROPERTY(EditAnywhere, Category = "Recoil") float BarrelDamping	  = 0.45f;	// 감쇠 (1 미만: 살짝 아래로 지나쳤다 자리 잡음)

	// 조준 이동 (한 발)
	UPROPERTY(EditAnywhere, Category = "Recoil") float AimPitchKick			 = 1.f;		// 위쪽 튐 (도, 돌아오는 힘이 없을 때 한 발에 올라가는 각도)
	UPROPERTY(EditAnywhere, Category = "Recoil") float AimYawKick			 = 0.3f;	// 좌우 무작위 튐 (± 도)
	UPROPERTY(EditAnywhere, Category = "Recoil") float AimYawBias			 = 0.03f;	// 좌우 치우침 (도, + 오른쪽, 무기·자세 특성)
	UPROPERTY(EditAnywhere, Category = "Recoil") float AimRiseSpeed			 = 30.f;	// 첫 발 튀는 빠르기 (클수록 툭, 30 = 약 0.02초에 절반)
	UPROPERTY(EditAnywhere, Category = "Recoil") float AimSustainedRiseSpeed = 15.f;	// 연사 중 튀는 빠르기 (작을수록 발마다 덜컥임 없이 매끄럽게 오름)
	UPROPERTY(EditAnywhere, Category = "Recoil") float AimTensionPerShot	 = 0.6f;	// 연사 한 발마다 긴장이 남은 차이의 이 비율만큼 오름 (0 ~ 1, 긴장 1 = 연사 중 빠르기)
	UPROPERTY(EditAnywhere, Category = "Recoil") float AimTensionRelaxSpeed  = 1.f;		// 긴장이 풀리는 빠르기 (초당 비율)
	UPROPERTY(EditAnywhere, Category = "Recoil") float AimBurstWindow		 = 0.3f;	// 직전 발에서 이 시간(초) 안에 쏘면 연사로 봄 (긴장이 오름)
	UPROPERTY(EditAnywhere, Category = "Recoil") float AimPitchRecoverySpeed = 3.f;		// 위아래가 돌아오는 빠르기 (연사 때 멈추는 높이와 회복 시간, 3 = 약 0.3초에 63%)
	UPROPERTY(EditAnywhere, Category = "Recoil") float AimYawRecoverySpeed	 = 1.5f;	// 좌우가 돌아오는 빠르기 (느릴수록 연사 중 좌우로 흘러다님)
	UPROPERTY(EditAnywhere, Category = "Recoil") float PermanentClimb		 = 0.1f;	// 회복되지 않는 위쪽 이동 (도/발, 0 = 완전히 원위치)

	// 자세 배율
	UPROPERTY(EditAnywhere, Category = "Recoil") float HipBarrelMultiplier	 = 1.6f;	// 비조준 총구 튐 (견착이 안 되어 총이 크게 튐)
	UPROPERTY(EditAnywhere, Category = "Recoil") float HipAimMultiplier		 = 1.f;		// 비조준 조준 이동
	UPROPERTY(EditAnywhere, Category = "Recoil") float ADSBarrelMultiplier	 = 0.6f;	// 조준 총구 튐 (어깨·뺨 고정)
	UPROPERTY(EditAnywhere, Category = "Recoil") float ADSAimMultiplier		 = 0.8f;	// 조준·정조준 조준 이동
	UPROPERTY(EditAnywhere, Category = "Recoil") float ScopeBarrelMultiplier = 0.3f;	// 정조준 총구 튐 (총을 눈앞에 붙여 가장 단단히 고정)

	// 이동 중 (몸이 고정되지 않아 반동이 커짐, 사격 컴포넌트가 캐릭터 속도로 계산해 수직·수평 배율에 곱함)
	UPROPERTY(EditAnywhere, Category = "Recoil") float MovingMultiplier = 1.2f;		// 이동 중 반동 배율 (총구 튐·조준 이동 모두)
	UPROPERTY(EditAnywhere, Category = "Recoil") float MovingFullSpeed	= 400.f;	// 이 속도(cm/s) 이상이면 이동 배율 전부 (정지 0 ~ 이 속도 사이는 비례, 느린 조준 걷기는 덜 커짐)
};

/**
 * 무기 반동 상태와 계산 (사격 컴포넌트가 화면용, 서버 사격 검증(FTPSWeaponShotValidator)이 검증용으로 하나씩 가짐)
 *	- 무작위 값은 (시드, 발 번호, 축)으로 만듦 -> 서버·다른 화면도 같은 값
 *	  (축: 0 = 총구 좌우, 1 = 조준 좌우, 2 = 총구 위쪽 세기, 3 = 조준 위쪽 세기)
 *	- AxisScale: X = 수직(위쪽), Y = 수평(좌우) 배율 (사격 컴포넌트가 계산: 이동 중 배율 x 부착물)
 *	- 반동이 모두 멈추면 IsAtRest() = true (사격 컴포넌트가 Tick을 끔)
 *	- 각도·속도는 FVector2D (X = 위아래, Y = 좌우, 도·도/초, + 위 / + 오른쪽, UE5의 FVector2D는 double)
 */
struct TPSGAME_API FTPSWeaponRecoil
{
public:
	//~ [동작]
	// 쏜 사람 화면 (플레이어): 총구 튐 + 조준 이동
	void AddShooterShot(const FTPSWeaponRecoilSettings& Settings, ETPSAimStage AimStage, const FVector2D& AxisScale, int32 Seed, int32 ShotIndex);

	// 다른 화면, 서버 AI: 총구 튐만
	void AddBarrelKick(const FTPSWeaponRecoilSettings& Settings, ETPSAimStage AimStage, const FVector2D& AxisScale, int32 Seed, int32 ShotIndex);

	/**
	 * 매 프레임: 총구 튐·조준 이동 진행 -> 컨트롤러 회전에 더할 값
	 *	- BodyFollowSpeed: 비조준 상체가 카메라를 따라오는 빠르기 (주인 캐릭터의 AimFollowSpeed, 0 이하면 따라올 상체가 없음 -> 못 따라온 양을 바로 0으로)
	 *	- ControlRotation: 이 컴퓨터가 조종하는 플레이어의 지금 컨트롤러 회전 (아니면 nullptr -> 총구 튐만 진행)
	 */
	FRotator Update(const FTPSWeaponRecoilSettings& Settings, float DeltaSeconds, float BodyFollowSpeed, const FRotator* ControlRotation);

	//~ [조회]
	// 지금 총구 튐 (X = 위아래, Y = 좌우, 도)
	const FVector2D& GetBarrelKick() const { return BarrelAngle; }

	// 최근 조준 이동 중 비조준 상체가 아직 못 따라온 양 (도)
	float GetUnfollowedAimKick() const { return UnfollowedAimKick; }

	// 반동이 모두 멈췄는지 (총구 튐·조준 이동·상체가 못 따라온 양이 모두 0)
	bool IsAtRest() const;

private:
	//~ [동작]
	// 조준 이동 상태 초기화 (조종하는 플레이어가 없을 때: 무기를 버림·주인 사망·다른 사람이 주움 -> 남은 반동이 다음 주인에게 가지 않게)
	void ResetAim();

	// 스프링 한 축 진행 (작은 단계로 나눠 계산 -> 프레임 시간과 무관하게 안정)
	static void StepSpring(double& Angle, double& Velocity, double Target, double Stiffness, double Damping, double DeltaSeconds);

	//~ [조회]
	// 반동 무작위 값 (-1 ~ 1, 같은 입력이면 어느 컴퓨터에서나 같은 값)
	static float Random(int32 Seed, int32 ShotIndex, int32 Axis);

	// 플레이어가 반동 반대 방향으로 직접 움직인 만큼 반동 이동량에서 뺌 (자동 회복과 겹쳐 원래 점을 지나치지 않게)
	static double ConsumeCompensation(double Offset, double Input);

	//~ [상태]
	// 총구 튐
	FVector2D BarrelAngle	 = FVector2D::ZeroVector;
	FVector2D BarrelVelocity = FVector2D::ZeroVector;

	// 조준 이동 (쏜 사람만)
	FVector2D AimOffset			= FVector2D::ZeroVector;	// 반동으로 원래 조준에서 벗어난 양 (적용된 것)
	FVector2D AimPending		= FVector2D::ZeroVector;	// 아직 적용하지 않은 튐
	double	  AimAnchorPitch	= 0.0;						// 돌아갈 위아래 위치 (회복되지 않는 이동이 쌓임)
	float	  AimTension		= 0.f;						// 연사 긴장 (0 = 첫 발 빠르기, 1 = 연사 중 빠르기)
	float	  TimeSinceLastShot = 1000.f;					// 직전 발 뒤로 지난 시간 (연사 판단, 다 돌아오면 초기화 -> Tick이 꺼져 있던 시간과 무관)
	FRotator  LastControl		= FRotator::ZeroRotator;	// 지난 프레임 반동 적용 직후 컨트롤러 회전 (플레이어 입력 계산)
	bool	  bHasLastControl	= false;

	// 비조준 상체가 못 따라온 양
	float UnfollowedAimKick    = 0.f;
	bool  bTrackUnfollowedKick = false;		// 마지막 발이 비조준인지 (조준은 상체가 카메라에 바로 붙음)
};

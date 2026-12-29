// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/Action/TPSWeaponRecoil.h"

/**
 * 반동 무작위 값 (-1 ~ 1)
 *	- (시드, 발 번호 x 4 + 축)을 섞은 수로 난수 생성기를 만들어 한 번 뽑음 -> 같은 입력이면 어느 컴퓨터에서나 같은 값
 *	- x 4: 축 0 ~ 3이 다른 발의 축과 겹치지 않게
 */
float FTPSWeaponRecoil::Random(int32 Seed, int32 ShotIndex, int32 Axis)
{
	const FRandomStream Stream(static_cast<int32>(HashCombine(GetTypeHash(Seed), GetTypeHash(ShotIndex * 4 + Axis))));

	return Stream.FRandRange(-1.f, 1.f);
}

/**
 * 스프링 한 축 진행 (감쇠 스프링)
 *	- 가속도 = -강도^2 x (위치 - 목표) - 2 x 감쇠 x 강도 x 속도
 *	- 속도를 먼저 갱신하고 그 속도로 위치 갱신 (반암시적 오일러, 단순하고 안정적)
 *	- 1/240초 이하 단계로 나눔 (최대 16단계, 프레임이 크게 끊겨도 튀지 않음)
 *	- double: UE5의 FVector2D 성분이 double이라 그대로 넘김
 */
void FTPSWeaponRecoil::StepSpring(double& Angle, double& Velocity, double Target, double Stiffness, double Damping, double DeltaSeconds)
{
	if (DeltaSeconds <= 0.0) return;

	const int32	 Steps = FMath::Clamp(FMath::CeilToInt(DeltaSeconds * 240.0), 1, 16);
	const double Step  = DeltaSeconds / Steps;

	for (int32 i = 0; i < Steps; ++i)
	{
		const double Acceleration = -Stiffness * Stiffness * (Angle - Target) - 2.0 * Damping * Stiffness * Velocity;

		Velocity += Acceleration * Step;
		Angle	 += Velocity * Step;
	}
}

/**
 * 플레이어 보정
 *	- 반동 이동량(Offset)과 반대 방향으로 입력이 있으면, 그 크기만큼(최대 Offset까지) 이동량을 줄인 값을 반환
 *	- 예: 반동으로 2도 올라간 상태에서 마우스로 1.5도 내림 -> 남은 이동량 0.5도 (스프링은 0.5도만 더 되돌림)
 */
double FTPSWeaponRecoil::ConsumeCompensation(double Offset, double Input)
{
	if (Offset * Input >= 0.0) return Offset;		// 같은 방향이거나 둘 중 하나가 0

	const double Consumed = FMath::Min(FMath::Abs(Input), FMath::Abs(Offset));

	return Offset - FMath::Sign(Offset) * Consumed;
}

// 반동이 모두 멈췄는지
bool FTPSWeaponRecoil::IsAtRest() const
{
	return BarrelAngle.IsZero() && BarrelVelocity.IsZero() && AimOffset.IsZero() && AimPending.IsZero() && UnfollowedAimKick == 0.f;
}

/**
 * 조준 이동 상태 초기화
 *	- 남은 이동량·대기 튐·돌아갈 위치·연사 긴장·입력 기준을 모두 처음으로 (총구 튐은 모든 화면용이라 유지)
 */
void FTPSWeaponRecoil::ResetAim()
{
	AimOffset		  = FVector2D::ZeroVector;
	AimPending		  = FVector2D::ZeroVector;
	AimAnchorPitch	  = 0.0;
	AimTension		  = 0.f;
	TimeSinceLastShot = 1000.f;
	bHasLastControl   = false;
}

/**
 * 총구 튐 (모든 화면)
 *	- 속도에 충격을 더함: 위쪽 = 충격 x (1 ± 10% 무작위), 좌우 = ± 충격 무작위
 *	- 배율 = 축 배율 x 자세 배율 (비조준 HipBarrelMultiplier / 조준 ADSBarrelMultiplier / 정조준 ScopeBarrelMultiplier)
 */
void FTPSWeaponRecoil::AddBarrelKick(const FTPSWeaponRecoilSettings& Settings, ETPSAimStage AimStage, const FVector2D& AxisScale, int32 Seed, int32 ShotIndex)
{
	float StageMultiplier = Settings.HipBarrelMultiplier;

	if		(AimStage == ETPSAimStage::ADS)	  StageMultiplier = Settings.ADSBarrelMultiplier;
	else if (AimStage == ETPSAimStage::Scope) StageMultiplier = Settings.ScopeBarrelMultiplier;

	const FVector2D Scale = AxisScale * StageMultiplier;

	BarrelVelocity.X += Settings.BarrelPitchImpulse * (1.f + 0.1f * Random(Seed, ShotIndex, 2)) * Scale.X;
	BarrelVelocity.Y += Settings.BarrelYawImpulse * Random(Seed, ShotIndex, 0) * Scale.Y;
}

/**
 * 쏜 사람 화면의 한 발
 *	- 총구 튐 + 조준 이동의 대기 튐에 더함 (위쪽 = 튐 x (1 ± 10% 무작위), 좌우 = 치우침 + ± 튐 무작위)
 *	- 연사 긴장: 직전 발에서 AimBurstWindow 안이면 남은 차이의 AimTensionPerShot만큼 오름 (연사 첫 발은 그대로 -> 툭 튐)
 *	- 회복되지 않는 위쪽 이동은 돌아갈 위치(AimAnchorPitch)를 올림 -> 부드럽게 그 높이에 자리 잡음
 *	- 배율 = 축 배율 x 자세 배율 (비조준 HipAimMultiplier / 조준 ADSAimMultiplier)
 */
void FTPSWeaponRecoil::AddShooterShot(const FTPSWeaponRecoilSettings& Settings, ETPSAimStage AimStage, const FVector2D& AxisScale, int32 Seed, int32 ShotIndex)
{
	const bool bADS = AimStage != ETPSAimStage::Hipfire;	// 조준 이동은 조준·정조준 공용

	AddBarrelKick(Settings, AimStage, AxisScale, Seed, ShotIndex);

	bTrackUnfollowedKick = !bADS;

	if (TimeSinceLastShot < Settings.AimBurstWindow) AimTension += (1.f - AimTension) * Settings.AimTensionPerShot;

	TimeSinceLastShot = 0.f;

	const FVector2D Scale = AxisScale * (bADS ? Settings.ADSAimMultiplier : Settings.HipAimMultiplier);

	AimPending.X   += Settings.AimPitchKick * (1.f + 0.1f * Random(Seed, ShotIndex, 3)) * Scale.X;
	AimPending.Y   += (Settings.AimYawBias + Settings.AimYawKick * Random(Seed, ShotIndex, 1)) * Scale.Y;
	AimAnchorPitch += Settings.PermanentClimb * Scale.X;
}

/**
 * 매 프레임
 *	- 모두 멈춰 있으면 계산하지 않고 바로 반환 (입력 기준도 지움 -> 다음 발에서 새로 시작)
 *	- 총구 튐: 빠른 스프링으로 0을 향해 (모든 화면), 비조준 상체가 못 따라온 양은 BodyFollowSpeed로 줄어듦 (0 이하면 바로 0), 아주 작아지면 0으로
 *	- 조종하는 플레이어가 없으면 조준 이동 상태 초기화 (ResetAim)
 *	- 조준 이동 (ControlRotation이 있을 때, 이 컴퓨터가 조종하는 플레이어)
 *	  1. 플레이어 입력 = 지금 회전 - 지난 프레임 반동 적용 직후 회전 -> 반동 반대 방향 입력만큼 이동량에서 뺌 (되돌아갈 위치도 그 아래로)
 *	  2. 튐 적용: 대기 튐의 (1 - e^(-튀는 빠르기 x 시간))만큼, 튀는 빠르기 = 첫 발 빠르기 ~ 연사 중 빠르기를 긴장으로 섞은 값
 *	  3. 돌아옴: 이동량이 돌아갈 위치(위아래 = 회복되지 않는 이동, 좌우 = 0)를 향해 e^(-돌아오는 빠르기 x 시간)로 줄어듦
 *	     -> 2 + 3의 이번 프레임 변화량을 컨트롤러 회전에 더함
 *	  4. 다 돌아오면 이동량·돌아갈 위치·연사 긴장을 처음으로 정리 (화면 변화 없음, 값이 끝없이 쌓이지 않게, 이 뒤 Tick이 꺼져도 다음 발은 첫 발로)
 *	- 모두 지수 비율 -> 프레임 시간과 무관
 */
FRotator FTPSWeaponRecoil::Update(const FTPSWeaponRecoilSettings& Settings, float DeltaSeconds, float BodyFollowSpeed, const FRotator* ControlRotation)
{
	if (IsAtRest())
	{
		bHasLastControl = false;

		return FRotator::ZeroRotator;
	}

	// 총구 튐
	StepSpring(BarrelAngle.X, BarrelVelocity.X, 0.0, Settings.BarrelStiffness, Settings.BarrelDamping, DeltaSeconds);
	StepSpring(BarrelAngle.Y, BarrelVelocity.Y, 0.0, Settings.BarrelStiffness, Settings.BarrelDamping, DeltaSeconds);

	if (BarrelAngle.IsNearlyZero(0.0001) && BarrelVelocity.IsNearlyZero(0.001))
	{
		BarrelAngle    = FVector2D::ZeroVector;
		BarrelVelocity = FVector2D::ZeroVector;
	}

	UnfollowedAimKick = BodyFollowSpeed > 0.f ? UnfollowedAimKick * FMath::Exp(-BodyFollowSpeed * DeltaSeconds) : 0.f;

	if (UnfollowedAimKick < 0.001f) UnfollowedAimKick = 0.f;

	if (!ControlRotation)
	{
		ResetAim();

		return FRotator::ZeroRotator;
	}

	// 1. 플레이어 보정
	if (bHasLastControl)
	{
		const double InputPitch = FRotator::NormalizeAxis(ControlRotation->Pitch - LastControl.Pitch);
		const double InputYaw	= FRotator::NormalizeAxis(ControlRotation->Yaw - LastControl.Yaw);

		AimOffset.X    = ConsumeCompensation(AimOffset.X, InputPitch);
		AimOffset.Y    = ConsumeCompensation(AimOffset.Y, InputYaw);
		AimAnchorPitch = FMath::Min(AimAnchorPitch, FMath::Max(AimOffset.X, 0.0));
	}

	const FVector2D Previous = AimOffset;

	// 2. 튐 적용 (연사 긴장으로 빠르기 조절)
	TimeSinceLastShot += DeltaSeconds;
	AimTension		  *= FMath::Exp(-Settings.AimTensionRelaxSpeed * DeltaSeconds);

	const float		RiseSpeed = FMath::Lerp(Settings.AimRiseSpeed, Settings.AimSustainedRiseSpeed, AimTension);
	const FVector2D Applied   = AimPending * (1.f - FMath::Exp(-RiseSpeed * DeltaSeconds));

	AimPending -= Applied;
	AimOffset  += Applied;

	// 3. 돌아옴
	AimOffset.X = AimAnchorPitch + (AimOffset.X - AimAnchorPitch) * FMath::Exp(-Settings.AimPitchRecoverySpeed * DeltaSeconds);
	AimOffset.Y = AimOffset.Y * FMath::Exp(-Settings.AimYawRecoverySpeed * DeltaSeconds);

	const FVector2D Delta = AimOffset - Previous;

	if (bTrackUnfollowedKick) UnfollowedAimKick += Delta.Size();

	const FRotator CameraDelta(Delta.X, Delta.Y, 0.f);

	LastControl		= *ControlRotation + CameraDelta;
	bHasLastControl = true;

	// 4. 다 돌아오면 정리
	if (FMath::Abs(AimOffset.X - AimAnchorPitch) < 0.001 && FMath::Abs(AimOffset.Y) < 0.001 && AimPending.IsNearlyZero(0.001)) ResetAim();

	return CameraDelta;
}

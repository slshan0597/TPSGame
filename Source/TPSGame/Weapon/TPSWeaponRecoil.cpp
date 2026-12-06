// Fill out your copyright notice in the Description page of Project Settings.


#include "Weapon/TPSWeaponRecoil.h"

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
 * 총구 튐 (모든 화면)
 *	- 배율 = 축 배율 x (조준이면 BarrelADSMultiplier)
 *	- 연사 배율 없음 -> 오래 쏴도 탄이 벗어나는 정도는 같음
 */
void FTPSWeaponRecoil::AddBarrelKick(const FTPSWeaponRecoilSettings& Settings, bool bADS, const FVector2D& AxisScale, int32 Seed, int32 ShotIndex)
{
	const FVector2D Scale = AxisScale * (bADS ? Settings.BarrelADSMultiplier : 1.f);

	BarrelKick.X += Settings.BarrelPitch * Scale.X;
	BarrelKick.Y += Settings.BarrelYawRandom * Random(Seed, ShotIndex, 0) * Scale.Y;
}

/**
 * 쏜 사람 화면의 한 발
 *	- 연사 판단: 직전 발 뒤로 BurstResetTime이 지났으면 새 연사 (순번 0, 첫 발 번호 저장)
 *	- 카메라 배율 = 축 배율 x (조준이면 CameraADSMultiplier)
 *	- 연사 배율 = 지속 배율 + (1 - 지속 배율) x e^(-순번 / SustainedShots) -> 첫 발 1, 길어질수록 SustainedScale
 *	- 흐름 = (시드, 연사 첫 발 번호)로 정한 -1 ~ 1 x CameraYawDrift -> 연사마다 왼쪽 위 / 위 / 오른쪽 위, 같은 연사 안에서는 같음
 *	- 위쪽·좌우 모두에 연사 배율 -> 방향(기울기)은 유지되고 크기만 줄어듦
 *	- 회복량이 비어 있으면 지금 카메라 각도를 회복 하한으로, 위쪽 반동의 RecoveryRatio만큼을 회복량에 더함
 */
void FTPSWeaponRecoil::AddShooterShot(const FTPSWeaponRecoilSettings& Settings, bool bADS, const FVector2D& AxisScale, int32 Seed, int32 ShotIndex, float Now, float CurrentPitch)
{
	AddBarrelKick(Settings, bADS, AxisScale, Seed, ShotIndex);

	if (Now - LastShotTime > Settings.BurstResetTime)
	{
		BurstShotIndex		= 0;
		BurstFirstShotIndex = ShotIndex;
	}

	LastShotTime		 = Now;
	bTrackUnfollowedKick = !bADS;

	const int32 BurstIndex = BurstShotIndex++;

	if (RecoverablePitch <= KINDA_SMALL_NUMBER) RecoveryFloorPitch = CurrentPitch;

	const FVector2D Scale	= AxisScale * (bADS ? Settings.CameraADSMultiplier : 1.f);
	const float		Sustain = Settings.SustainedScale + (1.f - Settings.SustainedScale) * FMath::Exp(-BurstIndex / FMath::Max(Settings.SustainedShots, 0.1f));
	const float		Drift	= (BurstIndex >= Settings.CameraYawDriftStartShot) ? Settings.CameraYawDrift * Random(Seed, BurstFirstShotIndex, 2) : 0.f;
	const float		Pitch	= Settings.CameraPitch * Sustain * Scale.X;
	const float		Yaw		= (Drift + Settings.CameraYawRandom * Random(Seed, ShotIndex, 1)) * Sustain * Scale.Y;

	PendingCamera	 += FRotator(Pitch, Yaw, 0.f);
	RecoverablePitch += Pitch * Settings.RecoveryRatio;
}

/**
 * 매 프레임
 *	- 총구 튐·상체가 못 따라온 카메라 반동: BarrelRecoverySpeed로 0을 향해 줄어듦 (모든 화면)
 *	- 카메라 반동 (bApplyCamera, 이 컴퓨터가 조종하는 플레이어): 남은 반동을 CameraKickSpeed 비율로 적용
 *	  비조준이면 적용한 만큼 상체가 못 따라온 양에 더함 (비조준 상체는 카메라를 부드럽게 늦게 따라옴)
 *	- 회복: 쏘는 중에도 매 프레임 남은 회복량 x RecoverySpeed 비율만큼 아래로
 *	  회복 하한보다 아래로는 회복하지 않음 (플레이어가 이미 마우스로 눌러 잡은 만큼은 회복량에서 뺌, 아직 적용 전인 반동은 포함)
 *	- 좌우는 회복하지 않음
 *	- 감소·적용은 모두 지수 비율 (1 - e^(-빠르기 x 시간)) -> 프레임 시간과 무관
 */
FRotator FTPSWeaponRecoil::Update(const FTPSWeaponRecoilSettings& Settings, float DeltaSeconds, bool bApplyCamera, float CurrentPitch)
{
	const float BarrelDecay = FMath::Exp(-Settings.BarrelRecoverySpeed * DeltaSeconds);

	BarrelKick			 *= BarrelDecay;
	UnfollowedCameraKick *= BarrelDecay;

	if (!bApplyCamera) return FRotator::ZeroRotator;

	// 카메라 반동 적용
	const FRotator Kick = PendingCamera * (1.f - FMath::Exp(-Settings.CameraKickSpeed * DeltaSeconds));

	PendingCamera -= Kick;

	if (bTrackUnfollowedKick) UnfollowedCameraKick += FMath::Sqrt(FMath::Square(Kick.Pitch) + FMath::Square(Kick.Yaw));

	FRotator Delta = Kick;

	// 회복
	if (RecoverablePitch > 0.f)
	{
		const float AboveFloor = FMath::Max(CurrentPitch + Delta.Pitch + PendingCamera.Pitch - RecoveryFloorPitch, 0.f);

		RecoverablePitch = FMath::Min(RecoverablePitch, AboveFloor);

		const float Recover = RecoverablePitch * (1.f - FMath::Exp(-Settings.RecoverySpeed * DeltaSeconds));

		RecoverablePitch -= Recover;
		Delta.Pitch		 -= Recover;
	}

	return Delta;
}

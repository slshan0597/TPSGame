// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/TPSWeaponAnimInstance.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"

/**
 * 무기 애니메이션 (무기 메시의 애님 블루프린트 부모)
 *	- 조정간 레버: 현재 사격 모드의 각도 (복제된 모드 -> 모든 화면 같은 자세)
 *	- 노리쇠: 발사 알림을 받으면 후퇴 -> 복귀 (시간은 발사 간격 비율), 재장전 중 BoltPull ~ BoltRelease 구간에서 후퇴 -> 대기 -> 전진 (후퇴는 구간 비율)
 *	- 방아쇠: 발사 알림을 받으면 당기고, 마지막 발 뒤 잠시 유지한 뒤 놓음 (시간은 발사 간격 비율, 빈 격발도 방아쇠만 당김)
 *	- 값만 계산하고, 실제 뼈 이동은 애님 블루프린트의 Transform (Modify) Bone 노드
 */
void UTPSWeaponAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	Weapon = Cast<ATPSWeapon>(GetOwningActor());
}

void UTPSWeaponAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	if (!Weapon) Weapon = Cast<ATPSWeapon>(GetOwningActor());
	if (!Weapon) return;

	UpdateSelector();
	UpdateBolt(DeltaSeconds);
	UpdateTrigger(DeltaSeconds);
}

// 발사 알림 (방아쇠는 항상 당김, 노리쇠는 실제로 쐈을 때만 왕복)
void UTPSWeaponAnimInstance::NotifyFired(bool bDryFire)
{
	TriggerTimeSinceShot = 0.f;

	if (!bDryFire) BoltCycleTime = 0.f;
}

// 노리쇠가 끝까지 후퇴하는 시간 (노리쇠 위치 계산과 무기 FX 컴포넌트의 노리쇠 소리·탄피 시점이 같은 값을 씀)
float UTPSWeaponAnimInstance::GetBoltRearwardTime() const
{
	return Weapon ? FMath::Max(Weapon->GetTimeBetweenShots() * BoltRearwardRatio, KINDA_SMALL_NUMBER) : 0.f;
}

// 레버 회전 = 메시 X축(Roll)으로 현재 모드 각도 (무기 리그 규칙, + = 내림)
void UTPSWeaponAnimInstance::UpdateSelector()
{
	SelectorRotation = FRotator(0.f, 0.f, Weapon->GetFireModeAngle(Weapon->GetFireMode()));
}

/**
 * 노리쇠 위치 (사격 왕복과 재장전 중 큰 값)
 *	- 사격 왕복: 후퇴 구간 0 -> 1 (발사 간격 x BoltRearwardRatio), 복귀 구간 1 -> 0 (발사 간격 x BoltReturnRatio), 다음 발이 오면 처음부터
 *	- 재장전: 노리쇠가 뒤에 있어야 하면(재장전 컴포넌트의 GetBoltHold) 뒤로, 아니면 ReloadBoltReleaseTime 동안 1 -> 0, 끝에 닿으면 유지
 *	  후퇴 빠르기 = 1 / (구간 길이 x ReloadBoltPullRatio), 남은 거리를 BoltRelease까지 남은 시간 안에 못 가면 그만큼 더 빠르게
 *	  -> 어떤 경우(재장전 시간 변경·재개)에도 BoltRelease 전에 끝까지 후퇴
 *	  지금 위치에서 움직이므로 취소되면 그 자리에서 앞으로, 재개되면 다시 뒤로
 *	- 재장전 중에는 쏠 수 없어 둘이 겹치지 않음, 큰 값을 써서 서로 덮어쓰지 않음
 */
void UTPSWeaponAnimInstance::UpdateBolt(float DeltaSeconds)
{
	// 사격 왕복
	float FireAlpha = 0.f;

	if (BoltCycleTime >= 0.f)
	{
		BoltCycleTime += DeltaSeconds;

		const float Interval	 = Weapon->GetTimeBetweenShots();
		const float RearwardTime = GetBoltRearwardTime();
		const float ReturnTime	 = FMath::Max(Interval * BoltReturnRatio, KINDA_SMALL_NUMBER);

		if		(BoltCycleTime < RearwardTime)				FireAlpha	  = BoltCycleTime / RearwardTime;
		else if (BoltCycleTime < RearwardTime + ReturnTime)	FireAlpha	  = 1.f - (BoltCycleTime - RearwardTime) / ReturnTime;
		else												BoltCycleTime = -1.f;
	}

	// 재장전 (후퇴 -> 대기 -> 전진)
	const UTPSWeaponReloadComponent* Reload = Weapon->GetReloadComponent();

	float Span			= 0.f;
	float TimeToRelease = 0.f;

	if (Reload && Reload->GetBoltHold(Span, TimeToRelease))
	{
		const float PullDuration = FMath::Max(Span * ReloadBoltPullRatio, KINDA_SMALL_NUMBER);
		const float PullRate	 = FMath::Max(1.f / PullDuration, (1.f - ReloadBoltAlpha) / FMath::Max(TimeToRelease, KINDA_SMALL_NUMBER));

		ReloadBoltAlpha = FMath::Min(ReloadBoltAlpha + DeltaSeconds * PullRate, 1.f);
	}
	else
	{
		ReloadBoltAlpha = FMath::Max(ReloadBoltAlpha - DeltaSeconds / ReloadBoltReleaseTime, 0.f);
	}

	BoltOffset = FVector(0.f, -Weapon->GetBoltTravel() * FMath::Max(FireAlpha, ReloadBoltAlpha), 0.f);	// 메시 -Y = 뒤 (무기 리그 규칙)
}

/**
 * 방아쇠
 *	- 마지막 발 뒤 유지 시간 안: 당김 쪽으로 (발사 간격 x TriggerPullRatio 동안 0 -> 1)
 *	- 유지 시간이 지나면: 놓음 쪽으로 (발사 간격 x TriggerReleaseRatio 동안 1 -> 0)
 *	- 지금 위치에서 움직이므로 연사 중에는 계속 당긴 상태 (다른 화면은 버튼 상태를 모르고 발사 사건만 받음)
 */
void UTPSWeaponAnimInstance::UpdateTrigger(float DeltaSeconds)
{
	TriggerTimeSinceShot += DeltaSeconds;

	const float Interval	= Weapon->GetTimeBetweenShots();
	const float PullTime	= FMath::Max(Interval * TriggerPullRatio,    KINDA_SMALL_NUMBER);
	const float ReleaseTime = FMath::Max(Interval * TriggerReleaseRatio, KINDA_SMALL_NUMBER);

	if (TriggerTimeSinceShot < Interval * TriggerHoldRatio) TriggerAlpha = FMath::Min(TriggerAlpha + DeltaSeconds / PullTime,	 1.f);
	else												    TriggerAlpha = FMath::Max(TriggerAlpha - DeltaSeconds / ReleaseTime, 0.f);

	TriggerRotation = FRotator(0.f, 0.f, Weapon->GetTriggerPullAngle() * TriggerAlpha);	// 메시 X축(Roll), + = 당김 (무기 리그 규칙)
}

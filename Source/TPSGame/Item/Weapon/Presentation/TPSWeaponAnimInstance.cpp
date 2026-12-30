// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/Presentation/TPSWeaponAnimInstance.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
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


//======================================================================
// 발사 알림
//======================================================================

// 발사 알림: 방아쇠 당김 + 노리쇠 왕복 (복귀 때 실을 탄 = 쏜 뒤 약실 상태)
void UTPSWeaponAnimInstance::NotifyFired(bool bChambered)
{
	TriggerTimeSinceShot = 0.f;
	BoltCycleTime		 = 0.f;
	bFireCycleChambered  = bChambered;
}

// 빈 격발: 방아쇠만 (노리쇠는 그대로)
void UTPSWeaponAnimInstance::NotifyDryFire()
{
	TriggerTimeSinceShot = 0.f;
}


//======================================================================
// 조정간 레버
//======================================================================

// 레버 회전 = 메시 X축(Roll)으로 현재 모드 각도 (무기 리그 규칙, + = 내림)
void UTPSWeaponAnimInstance::UpdateSelector()
{
	const UTPSWeaponFireComponent* FireComponent = Weapon->GetFireComponent();

	SelectorRotation = FRotator(0.f, 0.f, FireComponent->GetFireModeAngle(FireComponent->GetFireMode()));
}


//======================================================================
// 노리쇠 (사격 왕복, 재장전, 노리쇠에 실린 것)
//======================================================================

/**
 * 노리쇠 위치와 노리쇠에 실린 것 (사격 왕복과 재장전 중 큰 값)
 *	- 사격 왕복: 후퇴 구간 0 -> 1 (발사 간격 x BoltRearwardRatio), 복귀 구간 1 -> 0 (발사 간격 x BoltReturnRatio), 다음 발이 오면 처음부터
 *	- 재장전: 노리쇠가 뒤에 있어야 하면(재장전 컴포넌트의 GetBoltHold) 뒤로, 아니면 ReloadBoltReleaseTime 동안 1 -> 0, 끝에 닿으면 유지
 *	  후퇴 빠르기 = 1 / (구간 길이 x ReloadBoltPullRatio), 남은 거리를 BoltRelease까지 남은 시간 안에 못 가면 그만큼 더 빠르게
 *	  -> 어떤 경우(재장전 시간 변경·재개)에도 BoltRelease 전에 끝까지 후퇴
 *	  지금 위치에서 움직이므로 취소되면 그 자리에서 앞으로, 재개되면 다시 뒤로
 *	- 재장전 중에는 쏠 수 없어 둘이 겹치지 않음, 큰 값을 써서 서로 덮어쓰지 않음
 *	- 노리쇠에 실린 것 (약실 탄 표시)
 *		- 멈춰 있음		: 없음 (약실의 탄은 닫힌 노리쇠·몸체에 가려짐)
 *		- 사격 후퇴		: 탄피 (후퇴가 끝나는 순간 무기 FX 컴포넌트가 탄피 배출을 시작 -> 같은 순간 사라져 이어짐)
 *		- 사격 복귀		: 쏜 뒤 약실에 다음 탄이 올라왔으면 새 탄, 아니면(탄창의 마지막 발) 없음
 *		- 재장전 노리쇠	: BoltRelease 뒤 새 탄창에 탄이 있으면 새 탄(재장전 컴포넌트 IsBoltFeeding), 당김·대기·취소로 닫힘은 없음
 *						  (BoltPull이 있는 재장전 = 빈 탄창 재장전 = 약실이 비어 있음)
 */
void UTPSWeaponAnimInstance::UpdateBolt(float DeltaSeconds)
{
	// 사격 왕복
	float FireAlpha		= 0.f;
	bool  bFireRearward = false;

	if (BoltCycleTime >= 0.f)
	{
		BoltCycleTime += DeltaSeconds;

		const float Interval	 = Weapon->GetFireComponent()->GetTimeBetweenShots();
		const float RearwardTime = GetBoltRearwardTime();
		const float ReturnTime	 = FMath::Max(Interval * BoltReturnRatio, KINDA_SMALL_NUMBER);

		if (BoltCycleTime < RearwardTime)
		{
			FireAlpha	  = BoltCycleTime / RearwardTime;
			bFireRearward = true;
		}
		else if (BoltCycleTime < RearwardTime + ReturnTime)
		{
			FireAlpha = 1.f - (BoltCycleTime - RearwardTime) / ReturnTime;
		}
		else
		{
			BoltCycleTime = -1.f;
		}
	}

	// 재장전 (후퇴 -> 대기 -> 전진, 재장전 고정 중에는 그 자리에 멈춤: 노리쇠 손잡이 소켓이 멈춘 손동작과 같은 장면에 있게)
	const UTPSWeaponReloadComponent* Reload = Weapon->GetReloadComponent();

	float Span			= 0.f;
	float TimeToRelease = 0.f;

	if (Reload && Reload->IsHeld())
	{
		// 그대로
	}
	else if (Reload && Reload->GetBoltHold(Span, TimeToRelease))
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

	// 노리쇠에 실린 것 (노리쇠를 움직이는 쪽 기준)
	if		(FireAlpha <= 0.f && ReloadBoltAlpha <= 0.f) BoltLoad = ETPSBoltLoad::None;
	else if (FireAlpha >= ReloadBoltAlpha)				 BoltLoad = bFireRearward ? ETPSBoltLoad::Case : (bFireCycleChambered ? ETPSBoltLoad::Round : ETPSBoltLoad::None);
	else												 BoltLoad = (Reload && Reload->IsBoltFeeding()) ? ETPSBoltLoad::Round : ETPSBoltLoad::None;
}

// 노리쇠가 끝까지 후퇴하는 시간 (노리쇠 위치 계산과 무기 FX 컴포넌트의 노리쇠 소리·탄피 시점이 같은 값을 씀)
float UTPSWeaponAnimInstance::GetBoltRearwardTime() const
{
	return Weapon ? FMath::Max(Weapon->GetFireComponent()->GetTimeBetweenShots() * BoltRearwardRatio, KINDA_SMALL_NUMBER) : 0.f;
}


//======================================================================
// 방아쇠
//======================================================================

/**
 * 방아쇠
 *	- 마지막 발 뒤 유지 시간 안: 당김 쪽으로 (발사 간격 x TriggerPullRatio 동안 0 -> 1)
 *	- 유지 시간이 지나면: 놓음 쪽으로 (발사 간격 x TriggerReleaseRatio 동안 1 -> 0)
 *	- 지금 위치에서 움직이므로 연사 중에는 계속 당긴 상태 (다른 화면은 버튼 상태를 모르고 발사 사건만 받음)
 */
void UTPSWeaponAnimInstance::UpdateTrigger(float DeltaSeconds)
{
	TriggerTimeSinceShot += DeltaSeconds;

	const float Interval	= Weapon->GetFireComponent()->GetTimeBetweenShots();
	const float PullTime	= FMath::Max(Interval * TriggerPullRatio, KINDA_SMALL_NUMBER);
	const float ReleaseTime = FMath::Max(Interval * TriggerReleaseRatio, KINDA_SMALL_NUMBER);

	if (TriggerTimeSinceShot < Interval * TriggerHoldRatio) TriggerAlpha = FMath::Min(TriggerAlpha + DeltaSeconds / PullTime, 1.f);
	else												    TriggerAlpha = FMath::Max(TriggerAlpha - DeltaSeconds / ReleaseTime, 0.f);

	TriggerRotation = FRotator(0.f, 0.f, Weapon->GetTriggerPullAngle() * TriggerAlpha);	// 메시 X축(Roll), + = 당김 (무기 리그 규칙)
}

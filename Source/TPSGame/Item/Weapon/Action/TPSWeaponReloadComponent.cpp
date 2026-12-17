// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/TPSWeaponAmmoComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Character/TPSCharacterWeaponAnimSet.h"
#include "Animation/AnimMontage.h"
#include "Net/UnrealNetwork.h"

namespace
{
	// 몽타주가 없고 재장전 시간도 0일 때의 재장전 시간 (몽타주를 지정하지 않은 무기, 시작할 때 Output Log 경고)
	constexpr float FallbackReloadTime = 2.f;
}

/**
 * 시각표 읽기 (몽타주의 노티파이 이름별 위치)
 *	- 'GetTriggerTime'	: 노티파이가 몽타주에서 일어나는 시각 (초)
 *	- 이름마다 하나씩 찍음 (같은 이름이 여러 개면 마지막으로 읽은 것)
 */
void FTPSReloadTimeline::Read(const UAnimMontage* Montage)
{
	static const FName MagOutName(TEXT("ReloadMagOut"));
	static const FName MagGrabName(TEXT("ReloadMagGrab"));
	static const FName MagInName(TEXT("ReloadMagIn"));
	static const FName BoltStartName(TEXT("ReloadBoltStart"));
	static const FName BoltName(TEXT("ReloadBolt"));
	static const FName TacticalEndName(TEXT("ReloadTacticalEnd"));

	*this = FTPSReloadTimeline();

	if (!Montage) return;

	Length = Montage->GetPlayLength();

	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		const float Time = Event.GetTriggerTime();

		if		(Event.NotifyName == MagOutName)	  MagOut	  = Time;
		else if (Event.NotifyName == MagGrabName)	  MagGrab	  = Time;
		else if (Event.NotifyName == MagInName)		  MagIn		  = Time;
		else if (Event.NotifyName == BoltStartName)	  BoltStart   = Time;
		else if (Event.NotifyName == BoltName)		  Bolt		  = Time;
		else if (Event.NotifyName == TacticalEndName) TacticalEnd = Time;
	}
}

UTPSWeaponReloadComponent::UTPSWeaponReloadComponent()
{
	// 재장전 동안만 Tick (서버에서 진행 시간 계산, 시작할 때 켜고 끝·취소에 끔)
	PrimaryComponentTick.bCanEverTick		   = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	SetIsReplicatedByDefault(true);
}

void UTPSWeaponReloadComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UTPSWeaponReloadComponent, bReloading);	// 재장전 중은 모두에게 (캐릭터의 상체 동작 상태)
}

ATPSWeapon* UTPSWeaponReloadComponent::GetWeapon() const
{
	return Cast<ATPSWeapon>(GetOwner());
}

UTPSWeaponAmmoComponent* UTPSWeaponReloadComponent::GetAmmoComponent() const
{
	const ATPSWeapon* Weapon = GetWeapon();

	return Weapon ? Weapon->GetAmmoComponent() : nullptr;
}

UAnimMontage* UTPSWeaponReloadComponent::GetReloadMontage(bool bTactical) const
{
	const ATPSWeapon*				  Weapon  = GetWeapon();
	const UTPSCharacterWeaponAnimSet* AnimSet = Weapon ? Weapon->GetAnimSet() : nullptr;

	if (!AnimSet) return nullptr;

	return bTactical ? AnimSet->TacticalReloadMontage.Get() : AnimSet->EmptyReloadMontage.Get();
}

bool UTPSWeaponReloadComponent::CanReload() const
{
	const ATPSWeapon*			   Weapon = GetWeapon();
	const UTPSWeaponAmmoComponent* Ammo   = GetAmmoComponent();

	if (bReloading || !Weapon || !Ammo)						 return false;
	if (!Ammo->HasMagazine())								 return true;
	if (!Ammo->IsChambered() && Ammo->GetMagazineAmmo() > 0) return true;

	return Ammo->GetMagazineAmmo() < Ammo->GetMagazineSize() && Weapon->HasReserveAmmo();
}

void UTPSWeaponReloadComponent::RequestReload()
{
	ATPSWeapon* Weapon = GetWeapon();

	if (!Weapon || !CanReload()) return;

	// 보장한 발·사격 자세 유지 취소 (방아쇠를 누르고 있으면 재장전이 끝난 뒤 이어서 사격)
	Weapon->CancelFire();

	// 재장전 요청은 캐릭터를 통해 (발사 요청과 같은 채널, 서버에서 호출하면 바로 실행됨)
	if (ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(Weapon->GetOwner())) OwnerCharacter->ServerReloadWeapon(Weapon);
}

/**
 * 재장전 시작 (서버 전용, 캐릭터의 ServerReloadWeapon이 호출)
 *	- 서버 값으로 다시 확인 (쏜 사람의 예측과 어긋난 경우, 클라이언트와 공중 판정이 어긋나는 경우 대비)
 *	- 몽타주: 약실에 탄이 있으면 전술, 없으면 빈 탄창
 *	- 끝 시각: 전술은 ReloadTacticalEnd(없으면 몽타주 끝), 빈 탄창은 몽타주 끝 / 진행 속도: 끝 시각 / 재장전 시간 (0이면 1)
 *	- 단계 시각: 노티파이 ± 허용 시간, 노티파이가 없으면 끝에서, 앞 단계보다 앞서지 않게 (분리 -> 결합 -> 장전 순서 보장)
 *	- 시작 위치와 할 단계: 지금 총 상태 (클래스 설명의 시작 규칙), 할 단계는 시각이 시작 위치보다 앞이어도 첫 진행에서 바로 실행
 *	  (지난 단계를 시각으로 판단하지 않음 -> 노티파이 위치·허용 시간과 무관하게 끝 상태가 항상 맞음)
 */
void UTPSWeaponReloadComponent::StartReload()
{
	if (GetOwnerRole() != ROLE_Authority || !CanReload()) return;

	const ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(GetWeapon()->GetOwner());

	if (OwnerCharacter && !OwnerCharacter->CanStartActionNow()) return;

	const UTPSWeaponAmmoComponent* Ammo = GetAmmoComponent();

	bTacticalReload = Ammo->IsChambered();

	FTPSReloadTimeline Timeline;

	Timeline.Read(GetReloadMontage(bTacticalReload));

	// 끝 시각과 진행 속도
	const float ClipEnd		   = (bTacticalReload && Timeline.TacticalEnd >= 0.f) ? Timeline.TacticalEnd : Timeline.Length;
	const float ConfiguredTime = bTacticalReload ? TacticalReloadTime : EmptyReloadTime;

	if (ClipEnd > 0.f)
	{
		EndTime  = ClipEnd;
		PlayRate = ConfiguredTime > 0.f ? ClipEnd / ConfiguredTime : 1.f;
	}
	else
	{
		EndTime  = ConfiguredTime > 0.f ? ConfiguredTime : FallbackReloadTime;
		PlayRate = 1.f;

		UE_LOG(LogTemp, Warning, TEXT("[TPSReload] %s: %s reload montage missing, all steps at end"), *GetNameSafe(GetOwner()), bTacticalReload ? TEXT("Tactical") : TEXT("Empty"));
	}

	// 단계 시각
	auto StepAt = [this](float NotifyTime, float Offset) { return NotifyTime >= 0.f ? FMath::Clamp(NotifyTime + Offset, 0.f, EndTime) : EndTime; };

	StepTimes[StepRemove]  = StepAt(Timeline.MagOut, StateTolerance);
	StepTimes[StepInsert]  = FMath::Max(StepAt(Timeline.MagIn, -StateTolerance), StepTimes[StepRemove]);
	StepTimes[StepChamber] = FMath::Max(StepAt(Timeline.Bolt, -StateTolerance), StepTimes[StepInsert]);

	// 시작 위치와 할 단계 (지금 총 상태)
	//	- 탄창 없음	: 새 탄창을 잡는 순간부터, 결합 -> 장전
	//	- 노리쇠만	: 노리쇠 구간부터, 장전만 (탄창에 탄 있음 + 약실 빔)
	//	- 그 외		: 처음부터, 분리 -> 결합 -> 장전 (장전은 약실이 차 있으면 아무것도 하지 않음)
	const bool bNoMagazine = !Ammo->HasMagazine();
	const bool bBoltOnly   = !bNoMagazine && !Ammo->IsChambered() && Ammo->GetMagazineAmmo() > 0;

	float StartTime = 0.f;

	if (bNoMagazine)
	{
		StartTime = Timeline.MagGrab >= 0.f ? Timeline.MagGrab : FMath::Max(Timeline.MagOut, 0.f);
	}
	else if (bBoltOnly)
	{
		StartTime = Timeline.BoltStart >= 0.f ? Timeline.BoltStart : StepTimes[StepChamber];
	}

	Progress = FMath::Clamp(StartTime, 0.f, EndTime);

	bStepDone[StepRemove]  = bNoMagazine || bBoltOnly;
	bStepDone[StepInsert]  = bBoltOnly;
	bStepDone[StepChamber] = false;

	bReloading = true;

	SetComponentTickEnabled(true);

	LogReload(TEXT("Start"));

	if (bLogReload) UE_LOG(LogTemp, Log, TEXT("[TPSReload]   steps: remove %.2f, insert %.2f, chamber %.2f"), StepTimes[StepRemove], StepTimes[StepInsert], StepTimes[StepChamber]);
}

// 진행 (서버, 재장전 동안만): 진행 시간을 더하고 지난 단계를 순서대로 실행, 끝 시각에 닿으면 완료
void UTPSWeaponReloadComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bReloading)
	{
		SetComponentTickEnabled(false);

		return;
	}

	Progress += DeltaTime * PlayRate;

	for (int32 Step = 0; Step < StepCount; ++Step)
	{
		if (bStepDone[Step] || StepTimes[Step] > Progress) continue;

		bStepDone[Step] = true;

		ApplyStep(Step);
	}

	if (Progress >= EndTime) FinishReload();
}

// 단계 실행: 탄약 컴포넌트가 상태를 바꿈 (분리 시 남은 탄은 가방으로, 결합은 가방에서, 장전은 약실이 비었을 때만)
void UTPSWeaponReloadComponent::ApplyStep(int32 Step)
{
	UTPSWeaponAmmoComponent* Ammo = GetAmmoComponent();

	if (!Ammo) return;

	switch (Step)
	{
	case StepRemove:  Ammo->RemoveMagazine(); LogReload(TEXT("RemoveMagazine")); break;
	case StepInsert:  Ammo->InsertMagazine(); LogReload(TEXT("InsertMagazine")); break;
	case StepChamber: Ammo->ChamberRound();	  LogReload(TEXT("ChamberRound"));	 break;
	default:																	 break;
	}
}

/**
 * 재장전 완료 (서버)
 *	- 모든 단계는 끝 시각까지 실행됨 (노티파이가 없는 단계도 끝에서) -> 진행 상태만 해제
 */
void UTPSWeaponReloadComponent::FinishReload()
{
	bReloading = false;

	SetComponentTickEnabled(false);

	LogReload(TEXT("Finish"));
}

/**
 * 재장전 취소 (서버 전용)
 *	- 진행만 멈추고 총 상태는 그대로 (분리됐으면 탄창 없음, 결합됐으면 탄창 있음) -> 다시 시작할 때 시작 규칙이 이어 줌
 */
void UTPSWeaponReloadComponent::CancelReload()
{
	if (GetOwnerRole() != ROLE_Authority || !bReloading) return;

	bReloading = false;

	SetComponentTickEnabled(false);

	LogReload(TEXT("Cancel"));
}

void UTPSWeaponReloadComponent::LogReload(const TCHAR* Event) const
{
	if (!bLogReload) return;

	const UTPSWeaponAmmoComponent* Ammo = GetAmmoComponent();

	UE_LOG(LogTemp, Log, TEXT("[TPSReload] %s %s at %.2f / %.2f (rate %.2f) | magazine %s %d, chambered %d"),
		bTacticalReload ? TEXT("Tactical") : TEXT("Empty"),
		Event,
		Progress,
		EndTime,
		PlayRate,
		(Ammo && Ammo->HasMagazine()) ? TEXT("in") : TEXT("out"),
		Ammo ? Ammo->GetMagazineAmmo() : 0,
		(Ammo && Ammo->IsChambered()) ? 1 : 0);
}

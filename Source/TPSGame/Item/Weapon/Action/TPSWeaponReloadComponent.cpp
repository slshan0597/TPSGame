// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Item/Weapon/Feed/TPSWeaponAmmoComponent.h"
#include "Item/Weapon/Feed/TPSWeaponMagazineComponent.h"
#include "Item/Weapon/Presentation/TPSWeaponFXComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Character/Animation/TPSCharacterWeaponAnimSet.h"
#include "Character/Presentation/TPSCharacterVoiceComponent.h"
#include "Inventory/TPSInventoryComponent.h"
#include "Animation/AnimMontage.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "HAL/IConsoleManager.h"
#include "Net/UnrealNetwork.h"

namespace
{
	// 몽타주가 없고 재장전 시간도 0일 때의 재장전 시간 (몽타주를 지정하지 않은 무기, 시작할 때 Output Log 경고)
	constexpr float FallbackReloadTime = 2.f;

	// 시작 정보를 이보다 늦게 받은 화면 = 재장전 도중 보이기 시작한 화면·큰 렉 (초, 실제 시간, 일반 지연은 이보다 짧음)
	constexpr float LateStartTime = 0.5f;
}

// 재장전 고정 (개발용, 콘솔: TPS.Reload.Hold MagIn = MagIn 순간에서 멈춤, None 또는 빈 값 = 끔 -> 그 자리부터 이어서 진행)
//	- 키워드 = ETPSReloadEvent 이름 (MagOut·MagDrop·MagStow·MagGrab·MagIn·BoltPull·BoltRelease)
//	- 멈춘 동안 게임은 계속 진행 (왼손 IK·디버그 표시가 매 프레임 다시 계산됨 -> 소켓 값을 바꾸면 바로 보임)
static TAutoConsoleVariable<FString> CVarReloadHold(
	TEXT("TPS.Reload.Hold"),
	TEXT(""),
	TEXT("Hold reload at a keyword moment (MagOut, MagDrop, MagStow, MagGrab, MagIn, BoltPull, BoltRelease). None or empty = off"),
	ECVF_Cheat);


//======================================================================
// 시각표 (재장전 몽타주의 노티파이)
//======================================================================

/**
 * 시각표 읽기
 *	- 'Reload'로 시작하는 노티파이만 (뒷부분을 키워드 enum의 이름으로 해석, 키워드가 아니면 None)
 *	- 'GetTriggerTime'	: 노티파이가 몽타주에서 일어나는 시각 (초)
 *	- 'StableSort'		: 시각 순, 같은 시각은 키워드 순 (분리 -> 버리기처럼 같은 순간의 노티파이도 진행 순서대로)
 */
void FTPSReloadTimeline::Read(const UAnimMontage* Montage)
{
	static const FString Prefix(TEXT("Reload"));

	Events.Reset();

	Length = 0.f;

	if (!Montage) return;

	Length = Montage->GetPlayLength();

	const UEnum* EventEnum = StaticEnum<ETPSReloadEvent>();

	for (const FAnimNotifyEvent& Notify : Montage->Notifies)
	{
		const FString Name = Notify.NotifyName.ToString();

		if (!Name.StartsWith(Prefix, ESearchCase::CaseSensitive)) continue;

		const int64 Value = EventEnum->GetValueByNameString(Name.RightChop(Prefix.Len()));

		FTPSReloadTimelineEvent& Item = Events.AddDefaulted_GetRef();

		Item.Time  = Notify.GetTriggerTime();
		Item.Event = Value != INDEX_NONE ? static_cast<ETPSReloadEvent>(Value) : ETPSReloadEvent::None;
	}

	Events.StableSort([](const FTPSReloadTimelineEvent& A, const FTPSReloadTimelineEvent& B)
		{
			return A.Time != B.Time ? A.Time < B.Time : A.Event < B.Event;
		});
}

const FTPSReloadTimelineEvent* FTPSReloadTimeline::Find(ETPSReloadEvent Event) const
{
	return Events.FindByPredicate([Event](const FTPSReloadTimelineEvent& Item) { return Item.Event == Event; });
}

int32 FTPSReloadTimeline::FindIndex(ETPSReloadEvent Event) const
{
	return Events.IndexOfByPredicate([Event](const FTPSReloadTimelineEvent& Item) { return Item.Event == Event; });
}


//======================================================================
// 생성과 엔진 이벤트
//======================================================================

UTPSWeaponReloadComponent::UTPSWeaponReloadComponent()
{
	// 재장전 동안만 Tick (모든 화면: 진행 위치로 이벤트 처리, 시작할 때 켜고 끝·취소에 끔)
	PrimaryComponentTick.bCanEverTick		   = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	SetIsReplicatedByDefault(true);
}

void UTPSWeaponReloadComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UTPSWeaponReloadComponent, bReloading);								// 재장전 중은 모두에게 (캐릭터의 상체 동작 상태)
	DOREPLIFETIME(UTPSWeaponReloadComponent, ReloadPlay);								// 시작 정보도 모두에게 (몽타주·소리)
	DOREPLIFETIME_CONDITION(UTPSWeaponReloadComponent, bInterrupted, COND_OwnerOnly);	// 끊긴 재장전은 본인에게만 (재장전 가능·끊긴 재장전 판단: 재개될 때까지 조준·사격 막음)
}

// 진행 (모든 화면, 재장전 동안만): 재장전 고정 확인 -> 진행 위치까지 지난 이벤트를 처리, 서버는 끝 위치에 닿으면 완료 (고정 중에는 고정 위치에 머묾)
void UTPSWeaponReloadComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bReloading)
	{
		SetComponentTickEnabled(false);

		return;
	}

	UpdateHold();

	const float Position = GetPlayPosition();

	ProcessEvents(Position);

	if (GetOwnerRole() == ROLE_Authority && Position >= EndTime) FinishReload();
}


//======================================================================
// 요청과 판단 (지금 재장전할 것이 있는지)
//======================================================================

void UTPSWeaponReloadComponent::RequestReload()
{
	ATPSWeapon* Weapon = GetWeapon();

	if (!Weapon || !CanReload()) return;

	// 보장한 발·사격 자세 유지 취소 (방아쇠를 누르고 있으면 재장전이 끝난 뒤 이어서 사격)
	Weapon->GetFireComponent()->CancelFire();

	// 재장전 요청은 캐릭터를 통해 (발사 요청과 같은 채널, 서버에서 호출하면 바로 실행됨)
	if (ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter()) OwnerCharacter->ServerReloadWeapon(Weapon);
}

bool UTPSWeaponReloadComponent::CanReload() const
{
	const ATPSWeapon*			   Weapon = GetWeapon();
	const UTPSWeaponAmmoComponent* Ammo   = GetAmmoComponent();

	if (bReloading || !Weapon || !Ammo)						 return false;
	if (bInterrupted)										 return true;
	if (!Ammo->HasMagazine())								 return true;
	if (!Ammo->IsChambered() && Ammo->GetMagazineAmmo() > 0) return true;

	return Ammo->GetMagazineAmmo() < Ammo->GetMagazineSize() && Weapon->HasReserveAmmo();
}

// 자동 재장전 (플레이어 캐릭터가 요청): 쏠 탄이 없을 때만 (끊긴 재장전은 서버가 착지할 때 직접 재개하므로 요청하지 않음)
bool UTPSWeaponReloadComponent::WantsAutoReload() const
{
	const UTPSWeaponAmmoComponent* Ammo = GetAmmoComponent();

	return Ammo && CanReload() && !HasInterruptedReload() && !Ammo->CanFireRound();
}


//======================================================================
// 시작·취소·완료 (서버)
//======================================================================

/**
 * 재장전 시작·재개 (서버 전용, 캐릭터의 ServerReloadWeapon이 호출, 끊긴 재장전은 착지할 때 캐릭터의 ResumeAction이 호출)
 *	- 서버 값으로 다시 확인 (쏜 사람의 예측과 어긋난 경우, 클라이언트와 공중 판정이 어긋나는 경우 대비)
 *	- 처음이든 재개든 총 상태만 보고 정함 (재개는 시작 보이스만 생략)
 *	  몽타주	: 약실에 탄이 있으면 전술 / 없으면 빈 탄창 (약실은 BoltRelease에서만 바뀌므로 끊긴 재장전도 같은 몽타주)
 *	  시작 위치	: 총 상태에 맞는 단계 (FindStartPosition)
 *	- 진행 속도: 몽타주 길이 / 재장전 시간 (0이면 1), 몽타주가 없으면 재장전 시간 뒤 한 번에 (Output Log 경고)
 *	- 분리·결합 키워드(MagOut·MagIn)가 빠진 몽타주는 경고 (빠진 변경은 다음 상태 키워드 또는 끝에서, BoltRelease는 전술에 없으므로 경고 안 함)
 */
void UTPSWeaponReloadComponent::StartReload()
{
	if (GetOwnerRole() != ROLE_Authority || !CanReload()) return;

	const ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (OwnerCharacter && !OwnerCharacter->CanStartActionNow()) return;

	const bool bResume   = bInterrupted;
	const bool bTactical = GetAmmoComponent()->IsChambered();

	const UAnimMontage* Montage = GetReloadMontage(bTactical);

	Timeline.Read(Montage);

	// 끝 위치와 진행 속도
	const float ConfiguredTime = bTactical ? TacticalReloadTime : EmptyReloadTime;
	float		PlayRate	   = 1.f;

	if (Timeline.Length > 0.f)
	{
		EndTime  = Timeline.Length;
		PlayRate = ConfiguredTime > 0.f ? Timeline.Length / ConfiguredTime : 1.f;
	}
	else
	{
		EndTime = ConfiguredTime > 0.f ? ConfiguredTime : FallbackReloadTime;

		UE_LOG(LogTemp, Warning, TEXT("[TPSReload] %s: %s reload montage missing, all state changes at end"), *GetNameSafe(GetOwner()), bTactical ? TEXT("Tactical") : TEXT("Empty"));
	}

	if (Montage && (!Timeline.Contains(ETPSReloadEvent::MagOut) || !Timeline.Contains(ETPSReloadEvent::MagIn)))
	{
		UE_LOG(LogTemp, Warning, TEXT("[TPSReload] %s: %s is missing ReloadMagOut / ReloadMagIn (missing state changes at the next state keyword or the end)"), *GetNameSafe(GetOwner()), *GetNameSafe(Montage));
	}

	bReloading = true;

	ReloadPlay.bTactical	   = bTactical;
	ReloadPlay.bResumed		   = bResume;
	ReloadPlay.StartPosition   = FindStartPosition();
	ReloadPlay.PlayRate		   = PlayRate;
	ReloadPlay.ServerStartTime = GetServerTime();

	// 손 탄창 탄 수
	//	- 빼낼 탄창: 지금 탄창 탄 (탄창이 없으면 0)
	//	- 새 탄창: MagOut에서 빼낸 탄이 가방으로 돌아간 뒤 MagIn에서 탄창 크기만큼 꺼내므로 min(탄창 크기, 예비 + 빼낸 탄), 인벤토리가 없는 AI는 가득
	const ATPSWeapon*			   Weapon	 = GetWeapon();
	const UTPSWeaponAmmoComponent* Ammo		 = GetAmmoComponent();
	const UTPSInventoryComponent*  Inventory = Weapon->GetOwnerInventory();

	const int32 OldAmmo = Ammo->HasMagazine() ? Ammo->GetMagazineAmmo() : 0;
	const int32 Reserve = Inventory ? Inventory->GetAmmo(Weapon->GetAmmoType()) : Ammo->GetMagazineSize();

	ReloadPlay.OldMagazineAmmo = static_cast<uint8>(FMath::Clamp(OldAmmo, 0, 255));
	ReloadPlay.NewMagazineAmmo = static_cast<uint8>(FMath::Clamp(FMath::Min(Ammo->GetMagazineSize(), Reserve + OldAmmo), 0, 255));

	bInterrupted = false;

	UpdatePlayback();
	LogReload(bResume ? TEXT("Resume") : TEXT("Start"));

	if (bLogReload)
	{
		const UEnum* EventEnum = StaticEnum<ETPSReloadEvent>();
		FString		 List;

		for (const FTPSReloadTimelineEvent& Item : Timeline.Events)
		{
			List += FString::Printf(TEXT(" %s %.2f"), *EventEnum->GetNameStringByValue(static_cast<int64>(Item.Event)), Item.Time);
		}

		UE_LOG(LogTemp, Log, TEXT("[TPSReload]   events:%s"), *List);
	}
}

/**
 * 재장전 끊기 (서버 전용, 점프·낙하·파쿠르·사망)
 *	- 지금 위치까지의 이벤트를 먼저 처리 (이동 처리 중 끊기면 이번 프레임 Tick 전일 수 있음)
 *	- 총 상태를 바꾸는 마지막 단계를 지났으면 남은 손동작은 버리고 완료
 *	- 아니면 이어서 할 것으로 표시 (총 상태는 그 순간 그대로, 착지하면 총 상태에 맞는 단계부터)
 *	  예비 탄약이 없어 빈 탄창을 꽂은 뒤면 더 할 것이 없으므로 표시하지 않음 ('CanReload'는 재장전 중이면 false이므로 진행을 먼저 해제)
 */
void UTPSWeaponReloadComponent::CancelReload()
{
	if (GetOwnerRole() != ROLE_Authority || !bReloading) return;

	const float Position = FMath::Min(GetPlayPosition(), EndTime);

	ProcessEvents(Position);

	if (Position >= EndTime || !HasPendingStateChange())
	{
		FinishReload();

		return;
	}

	bReloading	 = false;
	bInterrupted = CanReload();

	UpdatePlayback();
	LogReload(TEXT("Cancel"));
}

/**
 * 재장전 그만두기 (서버 전용, 무기를 넣을 때 장비 컴포넌트가 호출)
 *	- 끊기와 달리 이어서 할 것으로 표시하지 않음: 탄창을 빼기 전이면 취소, 뺀 뒤면 총 상태만 남음
 *	- 다시 꺼내 재장전을 시작하면 총 상태에 맞는 단계부터 (FindStartPosition), 총 상태가 모두 바뀐 뒤면 할 것이 없으므로 완료와 같음
 */
void UTPSWeaponReloadComponent::AbandonReload()
{
	if (GetOwnerRole() != ROLE_Authority) return;

	bInterrupted = false;

	if (!bReloading) return;

	ProcessEvents(FMath::Min(GetPlayPosition(), EndTime));

	bReloading = false;

	UpdatePlayback();
	LogReload(TEXT("Abandon"));
}

/**
 * 재장전 완료 (서버)
 *	- 시각표에 없는 상태 키워드의 변경 (이미 그 상태면 변화 없음)
 *	  MagIn·BoltRelease가 둘 다 없으면 결합 (BoltRelease가 있으면 그쪽에서 결합하므로 두 번 갈아 끼우지 않음)
 *	  BoltRelease가 없으면 약실 장전 (전술은 이미 장전돼 있어 변화 없음)
 *	- 끊긴 재장전 기록을 지우고 진행 해제
 */
void UTPSWeaponReloadComponent::FinishReload()
{
	if (!Timeline.Contains(ETPSReloadEvent::MagIn) && !Timeline.Contains(ETPSReloadEvent::BoltRelease)) ApplyStateChange(ETPSReloadEvent::MagIn);
	if (!Timeline.Contains(ETPSReloadEvent::BoltRelease))												ApplyStateChange(ETPSReloadEvent::BoltRelease);

	bInterrupted = false;
	bReloading   = false;

	UpdatePlayback();
	LogReload(TEXT("Finish"));
}

/**
 * 시작할 위치 (서버, 시각표를 읽은 뒤): 총 상태를 보고 이미 된 단계를 건너뜀 (처음 시작과 재개가 같은 기준)
 *	- 탄창 없음					: 새 탄창을 잡으러 가는 단계 (다음 이벤트 = MagGrab)
 *	- 탄창에 탄 있음 + 약실 빔	: 노리쇠를 당기러 가는 단계 (다음 이벤트 = BoltPull)
 *	- 그 외						: 처음부터
 *	- 단계의 시작 = 다음 이벤트의 바로 앞 이벤트 (앞 단계가 끝난 순간), 시각표에 다음 이벤트가 없으면 처음부터
 */
float UTPSWeaponReloadComponent::FindStartPosition() const
{
	const UTPSWeaponAmmoComponent* Ammo		 = GetAmmoComponent();
	ETPSReloadEvent				   NextEvent = ETPSReloadEvent::None;

	if		(!Ammo->HasMagazine())								  NextEvent = ETPSReloadEvent::MagGrab;
	else if (!Ammo->IsChambered() && Ammo->GetMagazineAmmo() > 0) NextEvent = ETPSReloadEvent::BoltPull;

	if (NextEvent == ETPSReloadEvent::None) return 0.f;

	const int32 Index = Timeline.FindIndex(NextEvent);

	return Index > 0 ? Timeline.Events[Index - 1].Time : 0.f;
}

/**
 * 총 상태를 바꾸는 마지막 단계가 아직 남았는지 (서버)
 *	- 마지막 단계 = MagIn·BoltRelease 중 시각표에서 뒤에 있는 것 (전술은 BoltRelease가 없으므로 MagIn)
 *	- 둘 다 없으면 변경이 모두 끝에서 일어나므로 항상 남은 것으로 봄
 */
bool UTPSWeaponReloadComponent::HasPendingStateChange() const
{
	const int32 LastIndex = FMath::Max(Timeline.FindIndex(ETPSReloadEvent::MagIn), Timeline.FindIndex(ETPSReloadEvent::BoltRelease));

	return LastIndex == INDEX_NONE || ProcessedEvent < LastIndex;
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


//======================================================================
// 진행 (모든 화면: 진행 위치까지 지난 이벤트를 처리)
//======================================================================

void UTPSWeaponReloadComponent::OnRep_Reloading()  { UpdatePlayback(); }
void UTPSWeaponReloadComponent::OnRep_ReloadPlay() { UpdatePlayback(); }

/**
 * 진행 시작·정지 (모든 화면: 서버는 시작·완료·취소에서 직접, 클라이언트는 복제 알림에서)
 *	- 재장전 아님 -> Tick 끔 + 버리기 전이던 탄창을 떨어뜨림 + 몽타주 정지 (몽타주의 Blend Out 시간, 이미 끝났으면 아무것도 하지 않음)
 *	- 재장전 중 + 아직 시작하지 않은 시작 정보 -> 시각표, 처리한 이벤트, Tick, 시작 보이스(새 재장전을 처음부터 시작할 때만), 몽타주
 *	  시작 위치까지의 이벤트는 이미 된 일 (총 상태가 그 단계를 지남) -> 처리한 것으로 표시, 그 뒤는 끊기기 전에 한 것도 다시 함 (새 탄창을 다시 잡는 등 손동작을 다시 하므로)
 *	  시작 정보를 LateStartTime보다 늦게 받은 화면(재장전 도중 보이기 시작·큰 렉): 이미 지난 이벤트를 건너뜀 (지난 소리가 한꺼번에 나지 않게, 일반 지연은 그대로 처리)
 *	  몽타주 재생 위치 = 진행 위치 (지연만큼 앞에서, 서버의 상태 변경 시각과 맞춤)
 *	- 두 값은 같은 갱신에 함께 도착할 수 있고 알림 순서는 정해지지 않으므로, 어느 알림에서 불려도 두 값을 함께 보고 판단
 */
void UTPSWeaponReloadComponent::UpdatePlayback()
{
	ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();
	UAnimMontage*	   Montage		  = GetReloadMontage(ReloadPlay.bTactical);

	if (!bReloading)
	{
		SetComponentTickEnabled(false);

		HoldPosition = -1.f;
		bHeld		 = false;

		DropHeldMagazine();

		if (OwnerCharacter && Montage) OwnerCharacter->StopActionMontage(Montage);

		return;
	}

	if (FMath::IsNearlyEqual(PlayedStartTime, ReloadPlay.ServerStartTime)) return;

	PlayedStartTime = ReloadPlay.ServerStartTime;
	ProcessedEvent	= INDEX_NONE;
	HoldPosition	= -1.f;
	HoldDelay		= 0.f;
	bHeld			= false;

	Timeline.Read(Montage);

	if (ReloadPlay.StartPosition > 0.f) SkipEvents(ReloadPlay.StartPosition);

	const float Position = GetPlayPosition();

	if (GetOwnerRole() != ROLE_Authority && GetServerTime() - ReloadPlay.ServerStartTime > LateStartTime) SkipEvents(Position);

	SetComponentTickEnabled(true);

	if (!ReloadPlay.bResumed && ReloadPlay.StartPosition <= 0.f && GetNetMode() != NM_DedicatedServer)
	{
		if (UTPSCharacterVoiceComponent* Voice = OwnerCharacter ? OwnerCharacter->GetVoiceComponent() : nullptr) Voice->PlayReloadStart();
	}

	if (OwnerCharacter && Montage && Position < Montage->GetPlayLength()) OwnerCharacter->PlayActionMontage(Montage, ReloadPlay.PlayRate, Position);
}

void UTPSWeaponReloadComponent::ProcessEvents(float Position)
{
	while (Timeline.Events.IsValidIndex(ProcessedEvent + 1) && Timeline.Events[ProcessedEvent + 1].Time <= Position)
	{
		++ProcessedEvent;

		HandleEvent(ProcessedEvent);
	}
}

void UTPSWeaponReloadComponent::SkipEvents(float Position)
{
	while (Timeline.Events.IsValidIndex(ProcessedEvent + 1) && Timeline.Events[ProcessedEvent + 1].Time <= Position) ++ProcessedEvent;
}

// 이벤트 하나: 서버는 총 상태 변경, 모든 화면은 연출 (소리·보이스·탄창)
void UTPSWeaponReloadComponent::HandleEvent(int32 Index)
{
	const ETPSReloadEvent Event = Timeline.Events[Index].Event;

	if (GetOwnerRole() == ROLE_Authority)
	{
		ApplyStateChange(Event);
		LogReload(*StaticEnum<ETPSReloadEvent>()->GetNameStringByValue(static_cast<int64>(Event)));
	}

	PlayEventFX(Event);
}

/**
 * 키워드의 총 상태 변경 (서버, 탄약 컴포넌트의 각 함수는 이미 그 상태면 아무것도 하지 않음)
 *	- MagOut		: 분리 (남은 탄은 가방으로)
 *	- MagIn			: 탄창이 아직 있으면 먼저 분리 (MagOut이 빠진 몽타주) -> 결합 (가방에서)
 *	- BoltRelease	: 탄창이 없으면 먼저 결합 (MagIn이 빠진 몽타주) -> 약실이 비었으면 장전
 */
void UTPSWeaponReloadComponent::ApplyStateChange(ETPSReloadEvent Event)
{
	UTPSWeaponAmmoComponent* Ammo = GetAmmoComponent();

	if (!Ammo) return;

	switch (Event)
	{
	case ETPSReloadEvent::MagOut:	   Ammo->RemoveMagazine();						   break;
	case ETPSReloadEvent::MagIn:	   Ammo->RemoveMagazine(); Ammo->InsertMagazine(); break;
	case ETPSReloadEvent::BoltRelease: Ammo->InsertMagazine(); Ammo->ChamberRound();   break;
	default:																		   break;
	}
}

/**
 * 키워드의 연출 (모든 화면, 화면이 없는 전용 서버는 생략)
 *	- 무기 소리: 무기 FX 컴포넌트의 키워드별 소리 (내 화면 2D / 다른 화면 무기 위치 3D)
 *	- 탄창 연출: 무기 탄창 컴포넌트 (MagDrop = 손 탄창을 물리 탄창으로 버림)
 *	- 보이스: 캐릭터 보이스 컴포넌트의 키워드별 보이스 (내 화면 전용)
 *	- 이벤트 처리 규칙을 그대로 따름: 재생마다 한 번, 중간 단계부터 시작하거나 늦게 받은 화면은 지난 이벤트를 하지 않음
 */
void UTPSWeaponReloadComponent::PlayEventFX(ETPSReloadEvent Event) const
{
	if (GetNetMode() == NM_DedicatedServer) return;

	const ATPSWeapon* Weapon = GetWeapon();

	if (!Weapon) return;

	if (UTPSWeaponFXComponent* FX = Weapon->GetFXComponent()) FX->PlayReloadSound(Event);

	if (UTPSWeaponMagazineComponent* Magazine = Weapon->GetMagazineComponent()) Magazine->HandleReloadEvent(Event);

	if (const ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter())
	{
		if (UTPSCharacterVoiceComponent* Voice = OwnerCharacter->GetVoiceComponent()) Voice->PlayReloadEvent(Event);
	}
}

/**
 * 빼낸 탄창 떨어뜨리기 (모든 화면, 재장전이 멈출 때)
 *	- MagOut을 지났고 MagDrop은 지나지 않음 = 버릴 탄창이 아직 손에 있음 -> MagDrop을 지금 처리 (손에서 그냥 사라지지 않게)
 *	- MagDrop이 없는 몽타주(전술)는 탄창을 가방에 넣으므로 떨어뜨리지 않음
 *	- 총에 탄창이 있으면 무시 (클라이언트는 끊긴 것을 편도 지연만큼 늦게 받아, 서버보다 앞서 MagOut을 지났을 수 있음)
 */
void UTPSWeaponReloadComponent::DropHeldMagazine()
{
	const UTPSWeaponAmmoComponent* Ammo		 = GetAmmoComponent();
	const int32					   OutIndex  = Timeline.FindIndex(ETPSReloadEvent::MagOut);
	const int32					   DropIndex = Timeline.FindIndex(ETPSReloadEvent::MagDrop);

	if (!Ammo || Ammo->HasMagazine() || OutIndex == INDEX_NONE || ProcessedEvent < OutIndex || ProcessedEvent >= DropIndex) return;

	ProcessedEvent = DropIndex;

	PlayEventFX(ETPSReloadEvent::MagDrop);
}

float UTPSWeaponReloadComponent::GetServerTime() const
{
	const AGameStateBase* GameState = GetWorld()->GetGameState();

	return GameState ? static_cast<float>(GameState->GetServerWorldTimeSeconds()) : static_cast<float>(GetWorld()->GetTimeSeconds());
}

/**
 * 진행 위치 (재장전 고정 중이면 고정 위치 -> 이벤트·노리쇠·탄창 표시·완료가 모두 그 순간에 머묾)
 *	- 고정 중: 고정 위치 값 그대로 (멈춘 시간을 빼는 계산은 실수 오차로 키워드 시각의 바로 앞·뒤를 오가므로 쓰지 않음 -> 표시가 깜빡이지 않음)
 *	- 고정 위치에 닿기 전: 고정 위치를 넘지 않게 (이번 프레임 UpdateHold 전에 읽는 쪽도 같은 순간)
 *	- 고정 위치는 UpdateHold가 Tick에서 정한 값만 읽음 (한 프레임에 여러 번 읽혀도 콘솔 값을 다시 해석하지 않음)
 */
float UTPSWeaponReloadComponent::GetPlayPosition() const
{
	const float Position = GetElapsedPosition();

	if (HoldPosition < 0.f) return Position;

	return bHeld ? HoldPosition : FMath::Min(Position, HoldPosition);
}


//======================================================================
// 노리쇠·탄창 표시 (다른 컴포넌트가 매 프레임 읽음)
//======================================================================

/**
 * 노리쇠가 뒤에 있어야 하는지 (모든 화면, 무기 애님 인스턴스가 매 프레임 읽음)
 *	- 재장전 중 + 시각표에 BoltPull·BoltRelease가 모두 있음 + 진행 위치가 BoltPull 이상 ~ BoltRelease 미만
 *	- 기억하는 값 없이 지금 진행 위치로만 판단 -> 취소(재장전 아님 = false)·재개·늦게 받은 화면이 모두 같은 답
 *	- 구간 길이·남은 시간은 실제 시간 (몽타주 시간 / 진행 속도) -> 재장전 시간을 바꿔도 손동작과 같은 비율
 *	- 같은 키워드가 여러 개면 처음 것
 */
bool UTPSWeaponReloadComponent::GetBoltHold(float& OutSpan, float& OutTimeToRelease) const
{
	OutSpan			 = 0.f;
	OutTimeToRelease = 0.f;

	if (!bReloading || ReloadPlay.PlayRate <= 0.f) return false;

	const FTPSReloadTimelineEvent* Pull    = Timeline.Find(ETPSReloadEvent::BoltPull);
	const FTPSReloadTimelineEvent* Release = Timeline.Find(ETPSReloadEvent::BoltRelease);

	if (!Pull || !Release) return false;

	const float Position = GetPlayPosition();

	if (Position < Pull->Time || Position >= Release->Time) return false;

	OutSpan			 = (Release->Time - Pull->Time) / ReloadPlay.PlayRate;
	OutTimeToRelease = (Release->Time - Position) / ReloadPlay.PlayRate;

	return true;
}

/**
 * 재장전 노리쇠가 새 탄을 밀어 넣는 중인지 (모든 화면)
 *	- 서버는 BoltRelease에서 약실이 비었으면 새 탄창의 탄을 올림 -> 새 탄창 탄 수(시작 정보, 모두에게 복제)가 0보다 크면 탄이 실림
 *	- 진행 위치로만 판단 (GetBoltHold와 같은 방식) -> 취소·재개·늦게 받은 화면이 모두 같은 답
 */
bool UTPSWeaponReloadComponent::IsBoltFeeding() const
{
	if (!bReloading || ReloadPlay.NewMagazineAmmo <= 0) return false;

	const FTPSReloadTimelineEvent* Release = Timeline.Find(ETPSReloadEvent::BoltRelease);

	return Release && GetPlayPosition() >= Release->Time;
}

/**
 * 탄창을 총에 보일지 + 손 탄창의 탄 수 (모든 화면, 탄창 컴포넌트가 매 프레임 읽음)
 *	- 재장전 아님: 총 = 탄창 장착 상태 (모두에게 복제), 손 = 없음 (공중에서 탄창을 뺀 채 끊기면 둘 다 없음)
 *	- 재장전 중 : 진행 위치까지 지난 키워드를 시각표 순서대로 적용 (같은 시각은 키워드 순 -> 분리·버리기가 같은 순간이어도 손 없음)
 *		- 하나도 안 지났으면 총 상태 그대로 (MagOut 전)
 *		- MagOut: 손 = 빼낸 탄창 / MagGrab: 손 = 새 탄창 (탄 수는 시작 정보, 다른 화면도 같은 값)
 *		- 키워드가 빠진 몽타주: 다음 탄창 키워드까지 이전 표시 유지 (MagGrab이 없으면 새 탄창은 MagIn에서 바로 총에)
 *	- 기억하는 값 없이 지금 진행 위치로만 판단 -> 취소·재개·늦게 받은 화면이 모두 같은 답 (GetBoltHold와 같은 방식)
 *	- 이벤트 처리와 같은 기준 (시각 <= 진행 위치 = 지남)
 */
void UTPSWeaponReloadComponent::GetMagazineDisplay(bool& bOutInGun, int32& OutHandAmmo) const
{
	const UTPSWeaponAmmoComponent* Ammo = GetAmmoComponent();

	bOutInGun   = Ammo && Ammo->HasMagazine();
	OutHandAmmo = INDEX_NONE;

	if (!bReloading) return;

	const float Position = GetPlayPosition();

	for (const FTPSReloadTimelineEvent& Item : Timeline.Events)
	{
		if (Item.Time > Position) break;

		switch (Item.Event)
		{
		case ETPSReloadEvent::MagOut:  bOutInGun   = false; OutHandAmmo = ReloadPlay.OldMagazineAmmo; break;
		case ETPSReloadEvent::MagDrop:
		case ETPSReloadEvent::MagStow: OutHandAmmo = INDEX_NONE;									  break;
		case ETPSReloadEvent::MagGrab: OutHandAmmo = ReloadPlay.NewMagazineAmmo;				      break;
		case ETPSReloadEvent::MagIn:   bOutInGun   = true;  OutHandAmmo = INDEX_NONE;				  break;
		default:																					  break;
		}
	}
}


//======================================================================
// 개발용 (재장전 고정, 로그)
//======================================================================

float UTPSWeaponReloadComponent::GetElapsedPosition() const
{
	return ReloadPlay.StartPosition + FMath::Max(GetServerTime() - ReloadPlay.ServerStartTime - HoldDelay, 0.f) * ReloadPlay.PlayRate;
}

/**
 * 콘솔 TPS.Reload.Hold의 고정 위치 (UpdateHold에서만 호출)
 *	- 재장전 중 + 키워드가 이 몽타주의 시각표에 있음 (같은 키워드가 여러 개면 처음 것) -> 그 시각
 *	- 이미 지난 키워드는 고정하지 않음 (도중에 켜도 되돌아가지 않고, 풀린 뒤 같은 키워드로 다시 멈추지 않음), 고정 중이면 그대로
 */
float UTPSWeaponReloadComponent::FindHoldPosition() const
{
	const FString Keyword = CVarReloadHold.GetValueOnGameThread();

	if (!bReloading || Keyword.IsEmpty()) return -1.f;

	const int64 Value = StaticEnum<ETPSReloadEvent>()->GetValueByNameString(Keyword);

	if (Value == INDEX_NONE || static_cast<ETPSReloadEvent>(Value) == ETPSReloadEvent::None) return -1.f;

	const ETPSReloadEvent HoldEvent = static_cast<ETPSReloadEvent>(Value);
	const int32			  Index		= Timeline.FindIndex(HoldEvent);

	if (Index == INDEX_NONE || (!bHeld && Index <= ProcessedEvent)) return -1.f;

	return Timeline.Events[Index].Time;
}

/**
 * 재장전 고정 갱신 (Tick에서 이벤트 처리 전)
 *	- 고정 위치를 이번 Tick에 한 번 정함 (HoldPosition)
 *	- 고정 위치에 닿으면: 넘은 만큼을 멈춘 시간에 더함 -> 진행 위치가 고정 위치에 머묾, 처음 닿은 순간 몽타주를 그 위치에 맞추고 멈춤
 *	- 풀리면(콘솔 None, 다른 키워드): 멈춘 시간이 쌓여 있으므로 고정 위치부터 이어짐, 몽타주도 그 자리부터 이어서 재생
 */
void UTPSWeaponReloadComponent::UpdateHold()
{
	HoldPosition = FindHoldPosition();

	const float Elapsed = GetElapsedPosition();
	const bool  bHold	= HoldPosition >= 0.f && Elapsed >= HoldPosition && ReloadPlay.PlayRate > 0.f;

	if (bHold) HoldDelay += (Elapsed - HoldPosition) / ReloadPlay.PlayRate;

	if (bHold == bHeld) return;

	bHeld = bHold;

	ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();
	UAnimMontage*	   Montage		  = GetReloadMontage(ReloadPlay.bTactical);

	if (OwnerCharacter && Montage) OwnerCharacter->SetActionMontagePaused(Montage, bHeld, GetPlayPosition());
}

void UTPSWeaponReloadComponent::LogReload(const TCHAR* What) const
{
	if (!bLogReload) return;

	const UTPSWeaponAmmoComponent* Ammo = GetAmmoComponent();

	UE_LOG(LogTemp, Log, TEXT("[TPSReload] %s %s at %.2f / %.2f (rate %.2f) | interrupted %d | magazine %s %d, chambered %d"),
		ReloadPlay.bTactical ? TEXT("Tactical") : TEXT("Empty"),
		What,
		GetPlayPosition(),
		EndTime,
		ReloadPlay.PlayRate,
		bInterrupted ? 1 : 0,
		(Ammo && Ammo->HasMagazine()) ? TEXT("in") : TEXT("out"),
		Ammo ? Ammo->GetMagazineAmmo() : 0,
		(Ammo && Ammo->IsChambered()) ? 1 : 0);
}

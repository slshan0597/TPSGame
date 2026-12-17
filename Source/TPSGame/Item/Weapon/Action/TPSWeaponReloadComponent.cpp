// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/TPSWeaponAmmoComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Engine/World.h"

UTPSWeaponReloadComponent::UTPSWeaponReloadComponent()
{
	// 지금은 타이머로 완료 (9-2에서 재장전 동안만 Tick을 켜 진행 시간 계산)
	PrimaryComponentTick.bCanEverTick = false;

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
 *	- 재장전 시간: 시작할 때 약실에 탄이 있으면 전술, 없으면 빈 탄창
 */
void UTPSWeaponReloadComponent::StartReload()
{
	if (GetOwnerRole() != ROLE_Authority || !CanReload()) return;

	const ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(GetWeapon()->GetOwner());

	if (OwnerCharacter && !OwnerCharacter->CanStartActionNow()) return;

	const float ReloadTime = GetAmmoComponent()->IsChambered() ? TacticalReloadTime : EmptyReloadTime;

	bReloading = true;

	// 재장전 시간 뒤에 한 번 'FinishReload'를 실행하도록 예약 ('false': 반복하지 않음)
	GetWorld()->GetTimerManager().SetTimer(FinishTimerHandle, this, &UTPSWeaponReloadComponent::FinishReload, ReloadTime, false);
}

/**
 * 재장전 완료 (서버)
 *	- 노리쇠만: 탄창에 탄이 있고 약실만 비었으면 탄창은 그대로 두고 약실만 장전
 *	- 그 외: 탄창 분리(남은 탄은 가방으로) -> 새 탄창 결합 -> 약실이 비었으면 장전
 *	  (전술 29+1 -> 30+1, 빈 탄창 0+0 -> 29+1)
 */
void UTPSWeaponReloadComponent::FinishReload()
{
	bReloading = false;

	UTPSWeaponAmmoComponent* Ammo = GetAmmoComponent();

	if (!Ammo) return;

	const bool bBoltOnly = Ammo->HasMagazine() && !Ammo->IsChambered() && Ammo->GetMagazineAmmo() > 0;

	if (!bBoltOnly)
	{
		Ammo->RemoveMagazine();
		Ammo->InsertMagazine();
	}

	Ammo->ChamberRound();
}

/**
 * 재장전 취소 (서버 전용)
 *	- 완료 예약을 지우고 재장전 상태만 해제 (지금은 총 상태 변화 없음, 9-2에서 구간별 처리)
 */
void UTPSWeaponReloadComponent::CancelReload()
{
	if (GetOwnerRole() != ROLE_Authority || !bReloading) return;

	GetWorld()->GetTimerManager().ClearTimer(FinishTimerHandle);

	bReloading = false;
}

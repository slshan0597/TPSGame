// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/Feed/TPSWeaponAmmoComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Inventory/TPSInventoryComponent.h"
#include "Net/UnrealNetwork.h"

UTPSWeaponAmmoComponent::UTPSWeaponAmmoComponent()
{
	// 매 프레임 할 일이 없음 (무기·재장전 컴포넌트가 필요할 때 호출)
	PrimaryComponentTick.bCanEverTick = false;

	// 총 상태 복제 (무기 액터와 같은 채널 -> 무기의 처리한 발 번호와 같은 갱신에 함께 도착해 예측이 맞춰짐)
	SetIsReplicatedByDefault(true);
}

void UTPSWeaponAmmoComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UTPSWeaponAmmoComponent, bHasMagazine);							// 탄창 장착 여부는 모두에게 (탄창 표시)
	DOREPLIFETIME_CONDITION(UTPSWeaponAmmoComponent, MagazineAmmo, COND_OwnerOnly);	// 탄창 탄 수는 본인에게만
	DOREPLIFETIME_CONDITION(UTPSWeaponAmmoComponent, bChambered, COND_OwnerOnly);	// 약실도 본인에게만 (예측)
}

void UTPSWeaponAmmoComponent::BeginPlay()
{
	Super::BeginPlay();

	if (GetOwnerRole() != ROLE_Authority) return;

	bHasMagazine = true;
	MagazineAmmo = MagazineSize;
	bChambered   = true;
}

ATPSWeapon* UTPSWeaponAmmoComponent::GetWeapon() const
{
	return Cast<ATPSWeapon>(GetOwner());
}

int32 UTPSWeaponAmmoComponent::GetPendingShots() const
{
	const ATPSWeapon* Weapon = GetWeapon();

	return Weapon ? Weapon->GetPendingShots() : 0;
}

/**
 * 총에 든 탄 (탄창 + 약실, 예측)
 *	- 한 발 쏘면 약실 탄을 쓰고 탄창에서 다음 탄이 올라오므로, 쏜 발 수만큼 총에 든 탄이 줄어듦
 */
int32 UTPSWeaponAmmoComponent::GetCurrentAmmo() const
{
	return FMath::Max(MagazineAmmo + (bChambered ? 1 : 0) - GetPendingShots(), 0);
}

/**
 * 약실 장전 (예측)
 *	- 처리 대기 중인 발이 없으면 복제 값 그대로
 *	- 있으면: 쏜 뒤 총에 탄이 남았으면 다음 탄이 올라와 있음 (탄창이 있어야 쏠 수 있으므로 쏜 뒤에도 탄창 있음)
 */
bool UTPSWeaponAmmoComponent::IsChambered() const
{
	if (GetPendingShots() == 0) return bChambered;

	return bHasMagazine && GetCurrentAmmo() > 0;
}

int32 UTPSWeaponAmmoComponent::GetMagazineAmmo() const
{
	return FMath::Max(GetCurrentAmmo() - (IsChambered() ? 1 : 0), 0);
}

bool UTPSWeaponAmmoComponent::CanFireRound() const
{
	return bHasMagazine && IsChambered();
}

// 한 발 발사: 약실을 비우고, 쏜 반동으로 노리쇠가 탄창의 다음 탄을 올림
void UTPSWeaponAmmoComponent::ConsumeChamberedRound()
{
	if (GetOwnerRole() != ROLE_Authority) return;

	bChambered = false;

	ChamberRound();
}

// 탄창 분리: 남은 탄은 가방으로 (전술 재장전은 빼는 탄창의 탄을 넣어 둠, 빈 탄창은 0발이라 변화 없음)
void UTPSWeaponAmmoComponent::RemoveMagazine()
{
	if (GetOwnerRole() != ROLE_Authority || !bHasMagazine) return;

	const ATPSWeapon*		Weapon	  = GetWeapon();
	UTPSInventoryComponent* Inventory = Weapon ? Weapon->GetOwnerInventory() : nullptr;

	if (Inventory) Inventory->AddAmmo(Weapon->GetAmmoType(), MagazineAmmo);

	bHasMagazine = false;
	MagazineAmmo = 0;
}

// 새 탄창 결합: 가방에서 탄창 크기만큼 (부족하면 있는 만큼, 0이면 빈 탄창, 인벤토리가 없는 AI는 가득)
void UTPSWeaponAmmoComponent::InsertMagazine()
{
	if (GetOwnerRole() != ROLE_Authority || bHasMagazine) return;

	const ATPSWeapon*		Weapon	  = GetWeapon();
	UTPSInventoryComponent* Inventory = Weapon ? Weapon->GetOwnerInventory() : nullptr;

	MagazineAmmo = Inventory ? Inventory->ConsumeAmmo(Weapon->GetAmmoType(), MagazineSize) : MagazineSize;
	bHasMagazine = true;
}

// 약실 장전: 약실이 비었고 탄창에 탄이 있으면 한 발 올림
void UTPSWeaponAmmoComponent::ChamberRound()
{
	if (GetOwnerRole() != ROLE_Authority || bChambered || !bHasMagazine || MagazineAmmo <= 0) return;

	--MagazineAmmo;
	bChambered = true;
}

void UTPSWeaponAmmoComponent::SetState(bool bNewHasMagazine, int32 NewMagazineAmmo, bool bNewChambered)
{
	if (GetOwnerRole() != ROLE_Authority) return;

	bHasMagazine = bNewHasMagazine;
	MagazineAmmo = bNewHasMagazine ? FMath::Clamp(NewMagazineAmmo, 0, MagazineSize) : 0;
	bChambered   = bNewChambered;
}

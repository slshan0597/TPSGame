// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/TPSWeaponComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Character/TPSCharacterBase.h"

ATPSWeapon* UTPSWeaponComponent::GetWeapon() const
{
	return Cast<ATPSWeapon>(GetOwner());
}

ATPSCharacterBase* UTPSWeaponComponent::GetOwnerCharacter() const
{
	const ATPSWeapon* Weapon = GetWeapon();

	return Weapon ? Cast<ATPSCharacterBase>(Weapon->GetOwner()) : nullptr;
}

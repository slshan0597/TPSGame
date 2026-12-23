// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/TPSCharacterComponent.h"
#include "Character/TPSCharacterBase.h"

ATPSCharacterBase* UTPSCharacterComponent::GetOwnerCharacter() const
{
	return Cast<ATPSCharacterBase>(GetOwner());
}

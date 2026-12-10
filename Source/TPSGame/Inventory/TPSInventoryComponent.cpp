// Fill out your copyright notice in the Description page of Project Settings.


#include "Inventory/TPSInventoryComponent.h"
#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

UTPSInventoryComponent::UTPSInventoryComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	SetIsReplicatedByDefault(true);
}

void UTPSInventoryComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// 다른 플레이어의 가방 내용은 보낼 필요가 없음
	//	- 'COND_OwnerOnly'	: 본인만 전달 받음
	DOREPLIFETIME_CONDITION(UTPSInventoryComponent, AmmoStacks, COND_OwnerOnly);
}

void UTPSInventoryComponent::BeginPlay()
{
	Super::BeginPlay();

	if (GetOwner() && GetOwner()->HasAuthority())
	{
		// 시작 시 탄약 지급
		for (const FTPSAmmoStack& Stack : StartingAmmo) AddAmmo(Stack.AmmoType, Stack.Count);
	}
}

/**
 * 탄약
 */
int32 UTPSInventoryComponent::GetAmmo(ETPSAmmoType Type) const
{
	for (const FTPSAmmoStack& Stack : AmmoStacks)
		if (Stack.AmmoType == Type)
			return Stack.Count;

	return 0;
}

void UTPSInventoryComponent::AddAmmo(ETPSAmmoType Type, int32 Count)
{
	if (Type == ETPSAmmoType::None || Count <= 0) return;

	for (FTPSAmmoStack& Stack : AmmoStacks)
	{
		// 같은 종류의 탄약이 이미 존재하면 개수만 늘리고 종료
		if (Stack.AmmoType == Type)
		{
			Stack.Count += Count;

			return;
		}
	}

	// 처음 얻는 종류면 새 항목을 만들어 목록에 추가
	FTPSAmmoStack NewStack;

	NewStack.AmmoType = Type;
	NewStack.Count	  = Count;

	AmmoStacks.Add(NewStack);
}

int32 UTPSInventoryComponent::ConsumeAmmo(ETPSAmmoType Type, int32 Wanted)
{
	for (FTPSAmmoStack& Stack : AmmoStacks)
	{
		// 탄약을 꺼낸 만큼 줄이고, 꺼낸 개수를 반환
		if (Stack.AmmoType == Type)
		{
			const int32 Taken = FMath::Clamp(Wanted, 0, Stack.Count);

			Stack.Count -= Taken;

			return Taken;
		}
	}

	return 0;	// 해당 종류의 탄약이 아예 없으면 0을 반환
}

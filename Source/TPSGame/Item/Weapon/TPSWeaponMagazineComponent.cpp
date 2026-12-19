// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/TPSWeaponMagazineComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

UTPSWeaponMagazineComponent::UTPSWeaponMagazineComponent()
{
	// 매 프레임 표시 확인 (재장전 진행 위치·총 상태가 바뀌는 순간을 놓치지 않게, 바뀔 때만 적용하므로 가벼움)
	PrimaryComponentTick.bCanEverTick = true;
}

void UTPSWeaponMagazineComponent::BeginPlay()
{
	Super::BeginPlay();

	if (GetNetMode() == NM_DedicatedServer) SetComponentTickEnabled(false);
}

ATPSWeapon* UTPSWeaponMagazineComponent::GetWeapon() const
{
	return Cast<ATPSWeapon>(GetOwner());
}

void UTPSWeaponMagazineComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const ATPSWeapon*				 Weapon = GetWeapon();
	const UTPSWeaponReloadComponent* Reload = Weapon ? Weapon->GetReloadComponent() : nullptr;

	if (!Reload) return;

	bool bInGun  = true;
	bool bInHand = false;

	Reload->GetMagazineDisplay(bInGun, bInHand);

	SetGunMagazineVisible(bInGun);
	SetHandMagazineVisible(bInHand);
}

/**
 * 총의 탄창 (무기 메시의 탄창 뼈)
 *	- 'HideBoneByName'	: 그 뼈(와 자식 뼈)에 붙은 정점을 화면에서 접음 (뼈·소켓 위치는 그대로, LOD가 바뀌어도 유지)
 *	- 'PBO_None'		: 뼈에 붙은 물리 바디는 건드리지 않음 (무기 메시는 충돌 없음)
 */
void UTPSWeaponMagazineComponent::SetGunMagazineVisible(bool bVisible)
{
	if (bVisible == bGunMagazineVisible) return;

	const ATPSWeapon*		Weapon	   = GetWeapon();
	USkeletalMeshComponent* WeaponMesh = Weapon ? Weapon->GetMesh() : nullptr;

	if (!WeaponMesh || WeaponMesh->GetBoneIndex(MagazineBoneName) == INDEX_NONE) return;

	bGunMagazineVisible = bVisible;

	if (bVisible) WeaponMesh->UnHideBoneByName(MagazineBoneName);
	else		  WeaponMesh->HideBoneByName(MagazineBoneName, PBO_None);
}

/**
 * 손의 탄창 (캐릭터 메시의 손 탄창 소켓에 붙인 탄창 메시)
 *	- 처음 보일 때 생성: 무기가 소유 (무기가 사라지면 함께), 충돌·데칼 없음
 *	- 보일 때마다 지금 주인 캐릭터 메시의 소켓에 붙어 있는지 확인 ('SnapToTargetNotIncludingScale': 소켓 위치·회전에 맞춤)
 *	- 탄창 메시·주인 캐릭터·소켓 중 하나라도 없으면 보이지 않음
 */
void UTPSWeaponMagazineComponent::SetHandMagazineVisible(bool bVisible)
{
	if (!bVisible)
	{
		if (HandMagazine) HandMagazine->SetVisibility(false);

		return;
	}

	const ATPSWeapon*		 Weapon			= GetWeapon();
	const ATPSCharacterBase* OwnerCharacter = Weapon ? Cast<ATPSCharacterBase>(Weapon->GetOwner()) : nullptr;
	USkeletalMeshComponent*  HandMesh		= OwnerCharacter ? OwnerCharacter->GetMesh() : nullptr;
	const FName				 SocketName		= OwnerCharacter ? OwnerCharacter->GetMagazineSocketName() : NAME_None;

	if (!MagazineMesh || !HandMesh || !HandMesh->DoesSocketExist(SocketName))
	{
		if (HandMagazine) HandMagazine->SetVisibility(false);

		return;
	}

	if (!HandMagazine)
	{
		HandMagazine = NewObject<UStaticMeshComponent>(GetOwner(), TEXT("HandMagazine"));

		HandMagazine->SetStaticMesh(MagazineMesh);
		HandMagazine->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		HandMagazine->SetGenerateOverlapEvents(false);
		HandMagazine->SetReceivesDecals(false);
		HandMagazine->RegisterComponent();
	}

	if (HandMagazine->GetAttachParent() != HandMesh || HandMagazine->GetAttachSocketName() != SocketName)
	{
		HandMagazine->AttachToComponent(HandMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, SocketName);
	}

	HandMagazine->SetVisibility(true);
}

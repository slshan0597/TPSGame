// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/TPSWeaponComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Character/TPSCharacterBase.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

ATPSWeapon* UTPSWeaponComponent::GetWeapon() const
{
	return Cast<ATPSWeapon>(GetOwner());
}

ATPSCharacterBase* UTPSWeaponComponent::GetOwnerCharacter() const
{
	const ATPSWeapon* Weapon = GetWeapon();

	return Weapon ? Cast<ATPSCharacterBase>(Weapon->GetOwner()) : nullptr;
}

/**
 * 표시용 메시 만들기 (총 탄창·손 탄창·맨 위 탄·약실 탄 공용)
 *	- 붙일 곳과 자리를 먼저 정하고 등록 ('SetupAttachment' 후 'RegisterComponent'): 등록되는 순간부터 그 자리에 있음
 *	  등록한 뒤에 붙이면 첫 프레임에 다른 자리에서 옮겨진 것으로 기록돼 모션 블러가 생김
 */
UStaticMeshComponent* UTPSWeaponComponent::CreateDisplayMesh(AActor* Owner, UStaticMesh* StaticMesh, USceneComponent* Parent, FName SocketName, const FTransform& RelativeTransform, bool bVisible)
{
	if (!Owner || !StaticMesh || !Parent) return nullptr;

	UStaticMeshComponent* DisplayMesh = NewObject<UStaticMeshComponent>(Owner);

	DisplayMesh->SetStaticMesh(StaticMesh);
	DisplayMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DisplayMesh->SetGenerateOverlapEvents(false);
	DisplayMesh->SetReceivesDecals(false);
	DisplayMesh->SetVisibility(bVisible);
	DisplayMesh->SetupAttachment(Parent, SocketName);
	DisplayMesh->SetRelativeTransform(RelativeTransform);
	DisplayMesh->RegisterComponent();

	return DisplayMesh;
}

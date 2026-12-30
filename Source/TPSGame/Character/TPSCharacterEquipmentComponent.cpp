// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/TPSCharacterEquipmentComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

UTPSCharacterEquipmentComponent::UTPSCharacterEquipmentComponent()
{
	// 바뀔 때만 일함 (매 프레임 할 일 없음)
	PrimaryComponentTick.bCanEverTick = false;

	// 가진 무기와 손에 든 무기를 복제, 꺼내기·넣기 요청(RPC)도 복제하는 컴포넌트에서만 동작
	SetIsReplicatedByDefault(true);
}

void UTPSCharacterEquipmentComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UTPSCharacterEquipmentComponent, WeaponSlots);
	DOREPLIFETIME(UTPSCharacterEquipmentComponent, CurrentWeapon);
}


//======================================================================
// 무기 칸 (가진 무기)
//======================================================================

ATPSWeapon* UTPSCharacterEquipmentComponent::SpawnAndEquipWeapon(TSubclassOf<ATPSWeapon> WeaponClass)
{
	ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!OwnerCharacter || !OwnerCharacter->HasAuthority() || !WeaponClass) return nullptr;

	// 생성 설정
	//	- 액터를 생성할 때 함께 넘길 설정 묶음
	FActorSpawnParameters Params;

	Params.Owner						  = OwnerCharacter;	// 무기의 주인 = 이 캐릭터 (본인에게만 복제하는 무기 상태(탄창·약실·처리한 발 번호)를 이 캐릭터의 플레이어가 받음)
	Params.Instigator					  = OwnerCharacter;	// 무기를 사용한 캐릭터, "이 무기가 일으킨 일은 이 캐릭터의 책임"이라는 표시
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;	// 생성 위치에 다른 물체가 겹쳐 있어도 "무조건 생성"

	// 무기 생성
	ATPSWeapon* Weapon = GetWorld()->SpawnActor<ATPSWeapon>(WeaponClass, OwnerCharacter->GetActorTransform(), Params);

	if (Weapon)
	{
		WeaponSlots.Add(Weapon);

		SetCurrentWeapon(Weapon);
	}

	return Weapon;
}

void UTPSCharacterEquipmentComponent::DestroyWeapons()
{
	if (GetOwnerRole() != ROLE_Authority) return;

	for (ATPSWeapon* Weapon : WeaponSlots)
	{
		if (Weapon) Weapon->Destroy();
	}
}


//======================================================================
// 손에 든 무기 (꺼내기·넣기)
//======================================================================

/**
 * 꺼내기·넣기 요청 (서버에서 호출하면 바로 실행됨)
 *	- 넣을 때: 방아쇠를 먼저 놓음 (서버가 넣기 전까지 더 쏘지 않게)
 *	- 꺼낼 때: 첫 번째 칸의 무기 (칸을 골라 꺼내는 것은 무기 교체 단계에서)
 */
void UTPSCharacterEquipmentComponent::RequestToggleWeapon()
{
	const ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!OwnerCharacter || !OwnerCharacter->CanSwitchWeaponNow()) return;

	if (CurrentWeapon)
	{
		CurrentWeapon->GetFireComponent()->OnUnequipped();

		ServerEquipWeapon(nullptr);
	}
	else if (!WeaponSlots.IsEmpty() && WeaponSlots[0])
	{
		ServerEquipWeapon(WeaponSlots[0]);
	}
}

/**
 * 손에 들 무기 변경 (서버)
 *	- 가진 무기만 받음, 이동 상태는 다시 검사하지 않음 (쏘는 쪽과 순간적으로 어긋나 정상 요청을 거부할 수 있음, 막아서 얻는 보안 이득도 없음)
 */
void UTPSCharacterEquipmentComponent::ServerEquipWeapon_Implementation(ATPSWeapon* Weapon)
{
	const ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!OwnerCharacter || OwnerCharacter->IsDead() || Weapon == CurrentWeapon) return;
	if (Weapon && !WeaponSlots.Contains(Weapon))								return;

	SetCurrentWeapon(Weapon);
}

/**
 * 손에 든 무기 변경 (서버)
 *	- 넣는 무기: 재장전 중이면 취소 (총 상태와 멈춘 위치는 무기가 기억)
 *	- 꺼낸 무기: 사격 모드가 안전이면 기본 모드로, 끊긴 재장전이 있으면 멈춘 위치부터 이어서 (착지할 때와 같음)
 */
void UTPSCharacterEquipmentComponent::SetCurrentWeapon(ATPSWeapon* Weapon)
{
	if (CurrentWeapon) CurrentWeapon->GetReloadComponent()->CancelReload();

	CurrentWeapon = Weapon;

	UpdateWeaponPlacement();

	if (!CurrentWeapon) return;

	CurrentWeapon->GetFireComponent()->OnEquipped();

	UTPSWeaponReloadComponent* Reload = CurrentWeapon->GetReloadComponent();

	if (Reload->HasInterruptedReload()) Reload->StartReload();
}

void UTPSCharacterEquipmentComponent::OnRep_Weapons() { UpdateWeaponPlacement(); }

/**
 * 가진 무기를 제자리에 둠 (모든 화면: 서버는 SetCurrentWeapon에서 직접, 클라이언트는 복제 알림에서)
 *	- 든 무기: 손 소켓 / 나머지: 몸 소켓 + 방아쇠·사격 자세 취소, 표시 옵션이 꺼져 있으면 숨김
 *	- 지금 값만 보고 정함 -> 여러 번 불려도 결과가 같음 (무기가 캐릭터보다 늦게 도착하면 도착한 뒤 다시 불림)
 *	- 엔진도 부착과 숨김을 복제하지만, 든 무기가 바뀌는 순간과 맞추기 위해 각 화면이 직접 옮김
 *	- 'SnapToTargetNotIncludingScale'	: 붙이는 규칙 (위치/회전은 소켓에 맞춤, 무기 자신의 크기는 유지)
 *	- 'SetActorHiddenInGame'			: 무기와 무기에 딸린 메시(탄창·탄)를 함께 숨김
 */
void UTPSCharacterEquipmentComponent::UpdateWeaponPlacement()
{
	const ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!OwnerCharacter) return;

	for (ATPSWeapon* Weapon : WeaponSlots)
	{
		if (!Weapon) continue;

		const bool bInHand = Weapon == CurrentWeapon;

		if (!bInHand) Weapon->GetFireComponent()->OnUnequipped();

		Weapon->AttachToComponent(OwnerCharacter->GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, bInHand ? WeaponSocketName : StowedWeaponSocketName);
		Weapon->SetActorHiddenInGame(!bInHand && !bShowStowedItems);
	}
}

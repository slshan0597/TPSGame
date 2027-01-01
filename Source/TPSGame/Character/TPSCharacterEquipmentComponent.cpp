// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/TPSCharacterEquipmentComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

UTPSCharacterEquipmentComponent::UTPSCharacterEquipmentComponent()
{
	// 바뀔 때만 일함 (매 프레임 할 일 없음, 넣기·꺼내기 시간은 타이머로)
	PrimaryComponentTick.bCanEverTick = false;

	// 가진 무기와 손에 든 무기를 복제, 꺼내기·넣기 요청(RPC)도 복제하는 컴포넌트에서만 동작
	SetIsReplicatedByDefault(true);
}

void UTPSCharacterEquipmentComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UTPSCharacterEquipmentComponent, WeaponSlots);
	DOREPLIFETIME(UTPSCharacterEquipmentComponent, CurrentWeapon);
	DOREPLIFETIME(UTPSCharacterEquipmentComponent, SwitchState);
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

		TargetWeapon = Weapon;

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
// 무기 전환 (넣기 -> 꺼내기)
//======================================================================

/**
 * 꺼내기·넣기 요청 (서버에서 호출하면 바로 실행됨)
 *	- 넣기·꺼내기 중과 끝난 뒤 SwitchInterval 동안은 무시 (연타해도 비무장·무장 자세가 한 번씩 끝까지 보이게)
 *	- 지금 시작할 수 없을 때: 빈손으로 공중·파쿠르 중이면 요청함 (서버가 기억했다가 착지하면 꺼냄), 그 외(무기를 들고 있음, 슬라이딩)는 무시
 *	- 넣을 때: 방아쇠를 먼저 놓음 (서버가 넣기를 시작하기 전까지 더 쏘지 않게)
 */
void UTPSCharacterEquipmentComponent::RequestToggleWeapon()
{
	const ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!OwnerCharacter || OwnerCharacter->IsDead() || SwitchState != ETPSActionState::None) return;

	// 방금 끝난 동작의 자세가 보일 때까지
	if (GetWorld()->GetTimeSeconds() - SwitchEndTime < SwitchInterval) return;

	const bool bCanWait = !CurrentWeapon && !OwnerCharacter->GetCharacterMovement()->IsMovingOnGround();

	if (!OwnerCharacter->CanSwitchWeaponNow() && !bCanWait) return;

	// 쏜 발 수는 남겨 둠 (사격 자세가 끝나며 사격 종료 보이스·총구 연기에 쓰임, 총이 손을 떠날 때 UpdateWeaponPlacement가 지움)
	if (CurrentWeapon)
	{
		CurrentWeapon->GetFireComponent()->StopFire();
		CurrentWeapon->GetFireComponent()->CancelFire();
	}

	ServerToggleWeapon();
}

/**
 * 꺼내기·넣기 전환 (서버): 원하는 무기만 바꾸고, 진행은 StartNextSwitch
 *	- 원하는 무기가 있으면 비무장으로, 비무장이면 첫 번째 칸의 무기로 (칸을 골라 꺼내는 것은 무기 교체 단계에서)
 *	- 넣기·꺼내기 중이면 무시 (요청한 쪽이 아직 모르고 보냈을 수 있음)
 */
void UTPSCharacterEquipmentComponent::ServerToggleWeapon_Implementation()
{
	if (WeaponSlots.IsEmpty() || SwitchState != ETPSActionState::None) return;

	TargetWeapon = TargetWeapon ? nullptr : WeaponSlots[0].Get();

	StartNextSwitch();
}

/**
 * 끊기 (서버): 무기는 지금 있는 곳에 두고 동작만 멈춤
 *	- 체크포인트 전	: 취소 (원하는 무기는 남아 있으므로 착지하면 ResumeSwitch가 처음부터 다시 시작)
 *	- 체크포인트 뒤	: 완료 (이미 원하는 무기와 같으므로 다시 할 것이 없음)
 */
void UTPSCharacterEquipmentComponent::InterruptSwitch()
{
	if (SwitchState != ETPSActionState::None) SetSwitchState(ETPSActionState::None);
}

void UTPSCharacterEquipmentComponent::ResumeSwitch()
{
	if (SwitchState == ETPSActionState::None && CurrentWeapon != TargetWeapon) StartNextSwitch();
}

/**
 * 다음 동작 (서버)
 *	- 손에 든 무기가 원하는 무기와 다르면: 든 것이 있으면 넣기, 없으면 꺼내기
 *	- 땅이 아니면 시작하지 않음 (착지하면 ResumeSwitch가 다시 부름)
 *	- 이동 상태 규칙은 요청한 쪽에서만 봄 (서버와 순간적으로 어긋나 정상 요청을 거부할 수 있음, 막아서 얻는 보안 이득도 없음)
 */
void UTPSCharacterEquipmentComponent::StartNextSwitch()
{
	const ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	const bool bCanStart = OwnerCharacter && !OwnerCharacter->IsDead() && OwnerCharacter->GetCharacterMovement()->IsMovingOnGround();

	ETPSActionState NextState = ETPSActionState::None;

	if (bCanStart && CurrentWeapon != TargetWeapon) NextState = CurrentWeapon ? ETPSActionState::Stowing : ETPSActionState::Drawing;

	SetSwitchState(NextState);
}

/**
 * 동작 바꾸기 (서버)
 *	- 넣기를 시작할 때 재장전 중이면 그만둠 (같은 상체 동작이라 함께 할 수 없음, 총 상태는 무기가 기억, 다시 꺼내면 총 상태에 맞는 단계부터)
 *	- 'SetTimer': 정한 시간 뒤 함수를 한 번 호출 (같은 핸들에 다시 예약하면 앞의 예약은 사라짐)
 */
void UTPSCharacterEquipmentComponent::SetSwitchState(ETPSActionState NewState)
{
	FTimerManager& TimerManager = GetWorld()->GetTimerManager();

	SwitchState = NewState;

	TimerManager.ClearTimer(SwitchTimer);

	if (SwitchState == ETPSActionState::Stowing) CurrentWeapon->GetReloadComponent()->AbandonReload();

	if (SwitchState != ETPSActionState::None) TimerManager.SetTimer(SwitchTimer, this, &UTPSCharacterEquipmentComponent::PassCheckpoint, SwitchTime * SwitchCheckpoint);

	PlaySwitchMotion();
}

/**
 * 체크포인트 (서버): 무기가 손과 몸 사이를 옮겨 감
 *	- 넣기: 빈손으로 / 꺼내기: 원하는 무기를 손에
 *	- 남은 시간 뒤 StartNextSwitch: 원하는 무기가 되었으면 끝, 아니면 이어서 다음 동작
 */
void UTPSCharacterEquipmentComponent::PassCheckpoint()
{
	SetCurrentWeapon(SwitchState == ETPSActionState::Drawing ? TargetWeapon.Get() : nullptr);

	GetWorld()->GetTimerManager().SetTimer(SwitchTimer, this, &UTPSCharacterEquipmentComponent::StartNextSwitch, SwitchTime * (1.f - SwitchCheckpoint));
}

void UTPSCharacterEquipmentComponent::OnRep_SwitchState() { PlaySwitchMotion(); }

/**
 * 동작의 몽타주와 소리 (모든 화면: 서버는 SetSwitchState에서 직접, 클라이언트는 복제 알림에서)
 *	- 받은 순간부터 처음부터 재생: 총이 손과 몸 사이를 옮겨 가는 것도 같은 지연으로 도착하므로 손동작과 맞음
 *	- 넣기 -> 꺼내기처럼 이어지면 새 몽타주의 Blend In 시간 동안 섞임
 *	- 소리: 넣기는 시작할 때, 꺼내기는 총이 손에 잡힐 때 (UpdateWeaponPlacement)
 */
void UTPSCharacterEquipmentComponent::PlaySwitchMotion()
{
	ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!OwnerCharacter) return;

	if (SwitchState == ETPSActionState::None)
	{
		SwitchEndTime = GetWorld()->GetTimeSeconds();

		OwnerCharacter->StopActionMontage(StowMontage);
		OwnerCharacter->StopActionMontage(DrawMontage);

		return;
	}

	const bool	  bStowing = SwitchState == ETPSActionState::Stowing;
	UAnimMontage* Montage  = bStowing ? StowMontage.Get() : DrawMontage.Get();

	if (Montage) OwnerCharacter->PlayActionMontage(Montage, Montage->GetPlayLength() / SwitchTime, 0.f);

	if (bStowing) OwnerCharacter->PlayMotionFX();
}


//======================================================================
// 손에 든 무기 (손과 몸 사이의 위치)
//======================================================================

/**
 * 손에 든 무기 변경 (서버)
 *	- 꺼낸 무기: 사격 모드가 안전이면 기본 모드로
 */
void UTPSCharacterEquipmentComponent::SetCurrentWeapon(ATPSWeapon* Weapon)
{
	if (CurrentWeapon == Weapon) return;

	CurrentWeapon = Weapon;

	UpdateWeaponPlacement();

	if (CurrentWeapon) CurrentWeapon->GetFireComponent()->OnEquipped();
}

void UTPSCharacterEquipmentComponent::OnRep_Weapons() { UpdateWeaponPlacement(); }

/**
 * 가진 무기를 제자리에 둠 (모든 화면: 서버는 SetCurrentWeapon에서 직접, 클라이언트는 복제 알림에서)
 *	- 든 무기: 손 소켓 / 나머지: 몸 소켓 + 방아쇠·사격 자세 취소, 표시 옵션이 꺼져 있으면 숨김
 *	- 지금 값만 보고 정함 -> 여러 번 불려도 결과가 같음 (무기가 캐릭터보다 늦게 도착하면 도착한 뒤 다시 불림)
 *	- 넣기·꺼내기의 체크포인트에서 불리면 몽타주를 Blend Out 시간 동안 풀며 다음 자세로, 꺼내기는 몸 움직임 소리(옷·장비 + 무기 흔들림)도
 *	- 엔진도 부착과 숨김을 복제하지만, 든 무기가 바뀌는 순간과 맞추기 위해 각 화면이 직접 옮김
 *	- 'SnapToTargetNotIncludingScale'	: 붙이는 규칙 (위치/회전은 소켓에 맞춤, 무기 자신의 크기는 유지)
 *	- 'SetActorHiddenInGame'			: 무기와 무기에 딸린 메시(탄창·탄)를 함께 숨김
 */
void UTPSCharacterEquipmentComponent::UpdateWeaponPlacement()
{
	ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!OwnerCharacter) return;

	for (ATPSWeapon* Weapon : WeaponSlots)
	{
		if (!Weapon) continue;

		const bool bInHand = Weapon == CurrentWeapon;

		if (!bInHand) Weapon->GetFireComponent()->OnUnequipped();

		Weapon->AttachToComponent(OwnerCharacter->GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, bInHand ? WeaponSocketName : StowedWeaponSocketName);
		Weapon->SetActorHiddenInGame(!bInHand && !bShowStowedItems);
	}

	if (SwitchState == ETPSActionState::Stowing && !CurrentWeapon) OwnerCharacter->StopActionMontage(StowMontage);

	if (SwitchState == ETPSActionState::Drawing && CurrentWeapon)
	{
		OwnerCharacter->StopActionMontage(DrawMontage);
		OwnerCharacter->PlayMotionFX();
	}
}

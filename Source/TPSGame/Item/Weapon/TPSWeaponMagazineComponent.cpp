// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/TPSWeaponMagazineComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"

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
	TrackHandMagazine(bInHand, DeltaTime);
}

void UTPSWeaponMagazineComponent::HandleReloadEvent(ETPSReloadEvent Event)
{
	if (Event == ETPSReloadEvent::MagDrop) DropMagazine();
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

/**
 * 손 탄창 속도 (월드 기준, 버릴 때 물리 탄창의 처음 속도)
 *	- 손에 보이는 동안 매 프레임: 이동 속도 = 위치 변화 / 시간, 회전 속도 = 회전 변화(최단 회전)의 축 x 각도 / 시간
 *	- 손에 들기 시작한 첫 프레임은 0부터 (이전 자리가 없음)
 *	- 손에서 사라져도 마지막 값을 유지 (버리는 프레임에 이 Tick이 먼저 돌아 손 탄창을 숨겨도 그 직전 속도로 버림)
 */
void UTPSWeaponMagazineComponent::TrackHandMagazine(bool bInHand, float DeltaTime)
{
	if (!bInHand || !HandMagazine || !HandMagazine->IsVisible())
	{
		bHasLastHandTransform = false;

		return;
	}

	const FTransform Current = HandMagazine->GetComponentTransform();

	if (bHasLastHandTransform && DeltaTime > KINDA_SMALL_NUMBER)
	{
		FQuat Delta = Current.GetRotation() * LastHandTransform.GetRotation().Inverse();

		if (Delta.W < 0.f) Delta = FQuat(-Delta.X, -Delta.Y, -Delta.Z, -Delta.W);	// 같은 회전의 짧은 쪽

		FVector		 Axis  = FVector::UpVector;
		FQuat::FReal Angle = 0.0;

		Delta.ToAxisAndAngle(Axis, Angle);

		HandLinearVelocity  = (Current.GetLocation() - LastHandTransform.GetLocation()) / DeltaTime;
		HandAngularVelocity = Axis * (FMath::RadiansToDegrees(Angle) / DeltaTime);
	}
	else
	{
		HandLinearVelocity  = FVector::ZeroVector;
		HandAngularVelocity = FVector::ZeroVector;
	}

	LastHandTransform	  = Current;
	bHasLastHandTransform = true;
}

/**
 * 탄창 버림 (MagDrop, 모든 화면이 각자 = 탄피와 같은 규칙, 복제 없음)
 *	- 위치·회전: 손 탄창 그대로 (같은 프레임에 손 탄창은 숨겨지므로 손에서 빠져나가는 것처럼 보임)
 *	- 엔진의 스태틱 메시 액터를 이 화면에만 생성 (복제 끔, 무기가 사라져도 남음, DroppedLifeSpan초 뒤 사라짐)
 *	- 물리: 강체 시뮬레이션, 질량 DroppedMass, 처음 속도 = 놓인 순간 손 탄창의 이동·회전 속도 x DroppedVelocityScale, CCD(작고 빨라 얇은 바닥을 뚫지 않게)
 *	  모양·마찰·반발은 탄창 메시 에셋의 Simple Collision·Simple Collision Physical Material
 *	- 충돌: 물리 전용(트레이스는 모두 통과: 총알·조준·발소리 선을 막지 않음)
 *	  바닥·벽(WorldStatic·WorldDynamic)·물리 물체(다른 버린 탄창·시체 PhysicsBody)와 부딪힘, 살아 있는 캐릭터(Pawn)는 통과 (탄피와 같음)
 */
void UTPSWeaponMagazineComponent::DropMagazine()
{
	UWorld* World = GetWorld();

	if (!World || !MagazineMesh || !HandMagazine) return;

	FActorSpawnParameters Params;

	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AStaticMeshActor* Dropped = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), HandMagazine->GetComponentTransform(), Params);

	if (!Dropped) return;

	Dropped->SetReplicates(false);
	Dropped->SetMobility(EComponentMobility::Movable);
	Dropped->SetLifeSpan(DroppedLifeSpan);

	UStaticMeshComponent* Body = Dropped->GetStaticMeshComponent();

	Body->SetStaticMesh(MagazineMesh);
	Body->SetReceivesDecals(false);
	Body->SetGenerateOverlapEvents(false);

	Body->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
	Body->SetCollisionObjectType(ECC_PhysicsBody);
	Body->SetCollisionResponseToAllChannels(ECR_Ignore);
	Body->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Body->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	Body->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);

	Body->SetUseCCD(true);
	Body->SetMassOverrideInKg(NAME_None, DroppedMass, true);
	Body->SetSimulatePhysics(true);
	Body->SetPhysicsLinearVelocity(HandLinearVelocity * DroppedVelocityScale);
	Body->SetPhysicsAngularVelocityInDegrees(HandAngularVelocity * DroppedVelocityScale);
}

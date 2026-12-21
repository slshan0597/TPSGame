// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/Feed/TPSWeaponMagazineComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"

UTPSWeaponMagazineComponent::UTPSWeaponMagazineComponent()
{
	// 매 프레임 표시 확인 (재장전 진행 위치·총 상태가 바뀌는 순간을 놓치지 않게, 바뀔 때만 적용하므로 가벼움)
	PrimaryComponentTick.bCanEverTick = true;
}

// 전용 서버는 화면이 없으므로 Tick 끔·총 탄창 메시를 만들지 않음
void UTPSWeaponMagazineComponent::BeginPlay()
{
	Super::BeginPlay();

	if (GetNetMode() == NM_DedicatedServer)
	{
		SetComponentTickEnabled(false);

		return;
	}

	CreateGunMagazine();
}

ATPSWeapon* UTPSWeaponMagazineComponent::GetWeapon() const
{
	return Cast<ATPSWeapon>(GetOwner());
}

/**
 * 총의 탄창 만들기 (시작할 때 한 번)
 *	- 탄창 메시를 무기 메시의 탄창 뼈에 붙임 (뼈를 따라 움직임, 무기 소유 -> 무기와 함께 사라짐, 충돌·데칼 없음)
 *	- 자리: 탄창 메시 규칙 (기준점 = 탄창 뼈 위치, 축 = 무기 메시 축)
 *	  -> 뼈 기준 위치 0, 회전 = 탄창 뼈의 메시 기준 회전(기본 자세)의 역 ('GetComposedRefPoseMatrix': 기본 자세에서 그 뼈의 메시 기준 변환)
 *	- 'SetupAttachment' 후 'RegisterComponent': 등록되는 순간부터 붙을 자리에 있음 (등록한 뒤에 붙이면 첫 프레임에 다른 자리에서 옮겨진 것으로 기록돼 모션 블러가 생김)
 *	- 무기 메시의 원래 탄창 모양은 여기서 한 번만 숨기고 다시 건드리지 않음 (재장전 중 뼈 숨기기·다시 보이기는 그 프레임에 모션 블러가 크게 생김)
 *	- 탄창 메시·탄창 뼈가 없으면 만들지 않음 -> 무기 메시의 탄창이 항상 보임 (재장전 중에도)
 */
void UTPSWeaponMagazineComponent::CreateGunMagazine()
{
	const ATPSWeapon*		Weapon	   = GetWeapon();
	USkeletalMeshComponent* WeaponMesh = Weapon ? Weapon->GetMesh() : nullptr;
	const USkeletalMesh*	MeshAsset  = WeaponMesh ? WeaponMesh->GetSkeletalMeshAsset() : nullptr;

	if (!MagazineMesh || !MeshAsset || WeaponMesh->GetBoneIndex(MagazineBoneName) == INDEX_NONE) return;

	const FQuat BoneRotation = MeshAsset->GetComposedRefPoseMatrix(MagazineBoneName).ToQuat();

	GunMagazine = NewObject<UStaticMeshComponent>(GetOwner(), TEXT("GunMagazine"));

	GunMagazine->SetStaticMesh(MagazineMesh);
	GunMagazine->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GunMagazine->SetGenerateOverlapEvents(false);
	GunMagazine->SetReceivesDecals(false);
	GunMagazine->SetupAttachment(WeaponMesh, MagazineBoneName);
	GunMagazine->SetRelativeRotation(BoneRotation.Inverse());
	GunMagazine->RegisterComponent();

	WeaponMesh->HideBoneByName(MagazineBoneName, PBO_None);
}

/**
 * 탄창 표시 (매 프레임, 바뀔 때만 적용)
 *	- 재장전 컴포넌트의 GetMagazineDisplay로 총·손 탄창을 보일지 정함
 *	- 재장전 고정 중(개발용 콘솔 TPS.Reload.Hold)에는 총·손 탄창을 둘 다 보임
 *	  -> 바꿔치기 순간(MagOut·MagIn)에 손 탄창 소켓이 총 탄창과 겹치는지 비교 (손 탄창 탄 수는 마지막으로 손에 있던 값)
 */
void UTPSWeaponMagazineComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const ATPSWeapon*				 Weapon = GetWeapon();
	const UTPSWeaponReloadComponent* Reload = Weapon ? Weapon->GetReloadComponent() : nullptr;

	if (!Reload) return;

	bool  bInGun   = true;
	int32 HandAmmo = INDEX_NONE;

	Reload->GetMagazineDisplay(bInGun, HandAmmo);

	if (HandAmmo != INDEX_NONE) HandMagazineAmmo = HandAmmo;

	const bool bCompare = Reload->IsHeld();
	const bool bInHand  = HandAmmo != INDEX_NONE || bCompare;

	SetGunMagazineVisible(bInGun || bCompare);
	SetHandMagazineVisible(bInHand);
	ShowRounds(HandMagazine, HandRounds, HandMagazineAmmo);
	TrackHandMagazine(bInHand, DeltaTime);
}

void UTPSWeaponMagazineComponent::HandleReloadEvent(ETPSReloadEvent Event)
{
	if (Event == ETPSReloadEvent::MagDrop) DropMagazine();
}

// 총에 끼워진 탄창 메시 자리 (총 탄창 메시의 월드 자리 = 탄창 뼈 위치 + 무기 메시 방향, 총 탄창 메시가 없으면 false)
bool UTPSWeaponMagazineComponent::GetGunMagazineTransform(FTransform& OutTransform) const
{
	if (!GunMagazine) return false;

	OutTransform = GunMagazine->GetComponentTransform();

	return true;
}

// 총의 탄창 (총 탄창 메시를 보이거나 숨김, 같은 값이면 엔진이 아무것도 하지 않음, 총 탄창 메시가 없으면 무기 메시의 탄창이 항상 보임)
void UTPSWeaponMagazineComponent::SetGunMagazineVisible(bool bVisible)
{
	if (GunMagazine) GunMagazine->SetVisibility(bVisible);
}

/**
 * 손의 탄창 (캐릭터 메시의 손 탄창 소켓에 붙인 탄창 메시)
 *	- 처음 보일 때 생성: 무기가 소유 (무기가 사라지면 함께), 충돌·데칼 없음, 맨 위 탄도 함께 (탄창에 붙음)
 *	  붙일 곳(손 소켓)을 먼저 정하고 등록 -> 처음부터 손에 있음 (등록한 뒤 붙이면 첫 프레임에 다른 자리에서 옮겨진 것으로 기록돼 모션 블러가 생김)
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
		HandMagazine->SetupAttachment(HandMesh, SocketName);
		HandMagazine->RegisterComponent();

		CreateRounds(GetOwner(), HandMagazine, HandRounds);
	}

	if (HandMagazine->GetAttachParent() != HandMesh || HandMagazine->GetAttachSocketName() != SocketName)
	{
		HandMagazine->AttachToComponent(HandMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, SocketName);
	}

	HandMagazine->SetVisibility(true);
}

/**
 * 맨 위 탄 만들기 (MaxVisibleRounds개)
 *	- 탄 메시: 무기가 장전하는 탄약 조각의 RoundMesh (없으면 만들지 않음 -> 맨 위 탄 없음)
 *	- 탄창(Magazine) 자체에 붙임 (자리는 ShowRounds가 탄 수에 따라 소켓 기준으로 정함: 같은 탄이 홀짝에 따라 좌우를 오가므로 소켓에 고정하지 않음)
 *	  붙일 곳을 먼저 정하고 등록 (손 탄창과 같은 이유)
 *	- Owner 소유 (손 탄창 = 무기, 버린 탄창 = 버린 액터 -> 함께 사라짐), 충돌·데칼 없음, 처음엔 숨김
 */
void UTPSWeaponMagazineComponent::CreateRounds(AActor* Owner, UStaticMeshComponent* Magazine, TArray<TObjectPtr<UStaticMeshComponent>>& OutRounds) const
{
	OutRounds.Reset();

	const ATPSWeapon* Weapon	= GetWeapon();
	UStaticMesh*	  RoundMesh = Weapon ? Weapon->GetRoundMesh() : nullptr;

	if (!Owner || !Magazine || !RoundMesh) return;

	for (int32 Index = 0; Index < MaxVisibleRounds; ++Index)
	{
		UStaticMeshComponent* Round = NewObject<UStaticMeshComponent>(Owner);

		Round->SetStaticMesh(RoundMesh);
		Round->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Round->SetGenerateOverlapEvents(false);
		Round->SetReceivesDecals(false);
		Round->SetVisibility(false);
		Round->SetupAttachment(Magazine);
		Round->RegisterComponent();

		OutRounds.Add(Round);
	}
}

/**
 * 맨 위 탄 표시 (두 줄 엇갈림 탄창: 입구 근처에 드러나는 탄만)
 *	- 보이는 수 = min(탄 수, 만든 탄 수), 탄창이 안 보이면 0
 *	- 위에서 Index번째 탄 (0 = 맨 위)
 *		- 좌우: 번갈아 (맨 위 탄 쪽 = 탄 수가 홀수면 왼쪽, 짝수면 오른쪽, 한 발 쓸 때마다 바뀜)
 *		- 높이: 그 쪽 소켓에서 Index x RoundDrop 아래 (소켓 -Z) -> 같은 쪽 탄끼리는 2 x RoundDrop 간격
 *	- 자리 = 탄창 메시의 소켓 값 (메시 기준 = 탄창 컴포넌트 기준), 소켓이 없는 쪽의 탄은 숨김
 */
void UTPSWeaponMagazineComponent::ShowRounds(UStaticMeshComponent* Magazine, const TArray<TObjectPtr<UStaticMeshComponent>>& Rounds, int32 Ammo) const
{
	const UStaticMesh* Mesh		= Magazine ? Magazine->GetStaticMesh() : nullptr;
	const int32		   Count    = (Magazine && Magazine->IsVisible()) ? FMath::Clamp(Ammo, 0, Rounds.Num()) : 0;
	const bool		   bTopLeft = Ammo % 2 == 1;

	for (int32 Index = 0; Index < Rounds.Num(); ++Index)
	{
		UStaticMeshComponent* Round = Rounds[Index];

		if (!Round) continue;

		const bool				 bLeft  = (Index % 2 == 0) == bTopLeft;
		const UStaticMeshSocket* Socket = (Mesh && Index < Count) ? Mesh->FindSocket(bLeft ? RoundLeftSocketName : RoundRightSocketName) : nullptr;

		if (!Socket)
		{
			Round->SetVisibility(false);

			continue;
		}

		const FTransform SocketTransform(Socket->RelativeRotation, Socket->RelativeLocation);

		Round->SetRelativeLocationAndRotation(SocketTransform.TransformPosition(FVector(0.f, 0.f, -RoundDrop * Index)), SocketTransform.GetRotation());
		Round->SetVisibility(true);
	}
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
 *	- 맨 위 탄: 손 탄창에 탄이 있었으면 버린 탄창에도 같은 탄 (버린 액터 소유, 충돌 없음, 보통 빈 탄창 재장전이라 0발)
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

	if (HandMagazineAmmo > 0)
	{
		TArray<TObjectPtr<UStaticMeshComponent>> Rounds;

		CreateRounds(Dropped, Body, Rounds);
		ShowRounds(Body, Rounds, HandMagazineAmmo);
	}

	Body->SetUseCCD(true);
	Body->SetMassOverrideInKg(NAME_None, DroppedMass, true);
	Body->SetSimulatePhysics(true);
	Body->SetPhysicsLinearVelocity(HandLinearVelocity * DroppedVelocityScale);
	Body->SetPhysicsAngularVelocityInDegrees(HandAngularVelocity * DroppedVelocityScale);
}

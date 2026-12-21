// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/Feed/TPSWeaponChamberComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Presentation/TPSWeaponAnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

UTPSWeaponChamberComponent::UTPSWeaponChamberComponent()
{
	// 매 프레임 노리쇠에 실린 것을 확인 (바뀔 때만 적용하므로 가벼움)
	//	- 기본 Tick 그룹(TG_DuringPhysics): 무기 메시의 애니메이션(노리쇠 계산)이 끝난 뒤 -> 같은 프레임 값
	PrimaryComponentTick.bCanEverTick = true;
}

void UTPSWeaponChamberComponent::BeginPlay()
{
	Super::BeginPlay();

	if (GetNetMode() == NM_DedicatedServer) SetComponentTickEnabled(false);
}

ATPSWeapon* UTPSWeaponChamberComponent::GetWeapon() const
{
	return Cast<ATPSWeapon>(GetOwner());
}

void UTPSWeaponChamberComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const ATPSWeapon*			  Weapon	 = GetWeapon();
	const USkeletalMeshComponent* WeaponMesh = Weapon ? Weapon->GetMesh() : nullptr;
	const UTPSWeaponAnimInstance* WeaponAnim = WeaponMesh ? Cast<UTPSWeaponAnimInstance>(WeaponMesh->GetAnimInstance()) : nullptr;
	const ETPSBoltLoad			  Load		 = WeaponAnim ? WeaponAnim->GetBoltLoad() : ETPSBoltLoad::None;

	if (Load == CurrentLoad) return;

	CurrentLoad = Load;

	if (Load != ETPSBoltLoad::None && !bMeshesCreated) CreateMeshes();

	if (ChamberCase)  ChamberCase->SetVisibility(Load == ETPSBoltLoad::Case);
	if (ChamberRound) ChamberRound->SetVisibility(Load == ETPSBoltLoad::Round);
}

/**
 * 탄피·새 탄 만들기 (처음 노리쇠에 무언가 실릴 때 한 번)
 *	- 새 탄: 약실 소켓 그대로 (소켓 = 약실에 든 완성탄 자리)
 *	- 탄피: 바닥이 완성탄 바닥(노리쇠 면)과 같은 자리에 오게 앞뒤(소켓 Y)만 옮김
 *	  옮기는 거리 = 완성탄 뒤끝 - 탄피 뒤끝, 뒤끝 = 메시 경계 중심 Y - 경계 반 길이 Y
 *	  탄약 메시 규칙: 탄두(탄피 입구)가 +Y, 바닥이 -Y (탄창의 맨 위 탄 소켓도 이 규칙으로 회전 0)
 */
void UTPSWeaponChamberComponent::CreateMeshes()
{
	bMeshesCreated = true;

	const ATPSWeapon* Weapon = GetWeapon();

	if (!Weapon) return;

	UStaticMesh* RoundMesh = Weapon->GetRoundMesh();
	UStaticMesh* ShellMesh = Weapon->GetShellMesh();

	float CaseOffset = 0.f;

	if (RoundMesh && ShellMesh)
	{
		const FBoxSphereBounds RoundBounds = RoundMesh->GetBounds();
		const FBoxSphereBounds ShellBounds = ShellMesh->GetBounds();

		CaseOffset = static_cast<float>((RoundBounds.Origin.Y - RoundBounds.BoxExtent.Y) - (ShellBounds.Origin.Y - ShellBounds.BoxExtent.Y));
	}

	ChamberRound = CreateMeshComponent(RoundMesh, FVector::ZeroVector);
	ChamberCase  = CreateMeshComponent(ShellMesh, FVector(0.f, CaseOffset, 0.f));
}

/**
 * 메시 컴포넌트 하나
 *	- 무기 메시의 약실 소켓에 붙임 ('SnapToTargetNotIncludingScale': 소켓 위치·회전에 맞춘 뒤 소켓 기준 RelativeLocation)
 *	- 무기 소유 (무기가 사라지면 함께), 충돌·데칼 없음, 처음엔 숨김
 */
UStaticMeshComponent* UTPSWeaponChamberComponent::CreateMeshComponent(UStaticMesh* StaticMesh, const FVector& RelativeLocation) const
{
	const ATPSWeapon*		Weapon	   = GetWeapon();
	USkeletalMeshComponent* WeaponMesh = Weapon ? Weapon->GetMesh() : nullptr;

	if (!StaticMesh || !WeaponMesh || !WeaponMesh->DoesSocketExist(ChamberSocketName)) return nullptr;

	UStaticMeshComponent* MeshComponent = NewObject<UStaticMeshComponent>(GetOwner());

	MeshComponent->SetStaticMesh(StaticMesh);
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MeshComponent->SetGenerateOverlapEvents(false);
	MeshComponent->SetReceivesDecals(false);
	MeshComponent->SetVisibility(false);
	MeshComponent->RegisterComponent();
	MeshComponent->AttachToComponent(WeaponMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, ChamberSocketName);
	MeshComponent->SetRelativeLocation(RelativeLocation);

	return MeshComponent;
}

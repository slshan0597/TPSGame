// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/TPSWeaponAimComponent.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Item/Weapon/Feed/TPSWeaponAmmoComponent.h"
#include "Item/Weapon/Feed/TPSWeaponChamberComponent.h"
#include "Item/Weapon/Feed/TPSWeaponMagazineComponent.h"
#include "Item/Weapon/Presentation/TPSWeaponFXComponent.h"
#include "Item/Ammo/TPSAmmoFragment.h"
#include "Item/TPSItemData.h"
#include "Inventory/TPSInventoryComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMeshSocket.h"
#include "GameFramework/Pawn.h"

ATPSWeapon::ATPSWeapon()
{
	// 무기 자체는 매 프레임 할 일이 없음 (사격의 매 프레임 처리는 사격 컴포넌트의 Tick)
	//	- 복제는 켬 (복제하는 컴포넌트(사격·탄약·재장전)가 무기 액터를 통해 복제됨)
	PrimaryActorTick.bCanEverTick = false;
	bReplicates					  = true;

	// 무기의 위치/이동은 따로 복제하지 않음
	// 캐릭터의 손에 붙어 있으므로, 'Attachment' 복제로 충분함
	SetReplicatingMovement(false);

	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));

	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetReceivesDecals(false);		// 벽에 붙어 쏠 때 탄흔이 총에 투영되지 않게

	// 화면에 보일 때만 애니메이션 계산 (노리쇠·방아쇠·조정간은 화면용, 넣어서 숨긴 무기는 계산하지 않음)
	//	- 안 보인 뒤 1초까지는 엔진이 계속 계산 -> 넣는 순간 움직이던 노리쇠도 제자리로 돌아간 뒤 멈춤
	//	- 총구·손잡이·조준기 소켓은 총에 고정된 자리라 계산하지 않아도 위치가 맞음
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;

	RootComponent = Mesh;

	// 사격 연출 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 복제하지 않음)
	FXComponent = CreateDefaultSubobject<UTPSWeaponFXComponent>(TEXT("FXComponent"));

	// 조준 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 복제하지 않음)
	AimComponent = CreateDefaultSubobject<UTPSWeaponAimComponent>(TEXT("AimComponent"));

	// 총에 든 탄·재장전 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 각 컴포넌트가 스스로 복제)
	AmmoComponent   = CreateDefaultSubobject<UTPSWeaponAmmoComponent>(TEXT("AmmoComponent"));
	ReloadComponent = CreateDefaultSubobject<UTPSWeaponReloadComponent>(TEXT("ReloadComponent"));

	// 탄창 표시 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 화면용이라 복제하지 않음, 손 탄창은 실행 중에 만들어 캐릭터 손에 붙임)
	MagazineComponent = CreateDefaultSubobject<UTPSWeaponMagazineComponent>(TEXT("MagazineComponent"));

	// 약실 표시 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 화면용이라 복제하지 않음, 탄피·새 탄은 실행 중에 만들어 무기 메시의 약실 소켓에 붙임)
	ChamberComponent = CreateDefaultSubobject<UTPSWeaponChamberComponent>(TEXT("ChamberComponent"));

	// 사격 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 스스로 복제, 조정간 기본값은 이 컴포넌트의 생성자)
	FireComponent = CreateDefaultSubobject<UTPSWeaponFireComponent>(TEXT("FireComponent"));
}

// 컴포넌트들의 시작(발사 간격·총열 길이·사격 시드 등)은 Super::BeginPlay 안에서 각 컴포넌트의 BeginPlay가 함
void ATPSWeapon::BeginPlay()
{
	Super::BeginPlay();

	// 탄약 설정 확인 (탄약 아이템이 없거나 탄약 조각이 없으면 발사하지 않으므로, 설정 실수를 로그로 알림)
	const UTPSAmmoFragment* Ammo = GetAmmoFragment();

	if (!Ammo)
	{
		UE_LOG(LogTemp, Warning, TEXT("[TPSWeapon] %s: Ammo Item has no TPSAmmoFragment, weapon cannot fire"), *GetName());
	}
	else if (Ammo->Caliber == ETPSAmmoType::None)
	{
		UE_LOG(LogTemp, Warning, TEXT("[TPSWeapon] %s: Ammo caliber is None, reload cannot take ammo"), *GetName());
	}
}

// 주인 변경 (서버): 사격 컴포넌트의 서버 기록을 처음으로 (새 주인의 발 번호는 0부터, 시계도 새 주인 것)
void ATPSWeapon::SetOwner(AActor* NewOwner)
{
	Super::SetOwner(NewOwner);

	if (FireComponent) FireComponent->ResetServerShotRecords();
}


//======================================================================
// 탄약 (예비 탄약과 장전하는 탄)
//======================================================================

bool ATPSWeapon::HasReserveAmmo() const
{
	const UTPSInventoryComponent* Inventory = GetOwnerInventory();

	return !Inventory || Inventory->GetAmmo(GetAmmoType()) > 0;		// 가방이 없는 경우: 적 AI -> 무한 탄약
}

UTPSInventoryComponent* ATPSWeapon::GetOwnerInventory() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UTPSInventoryComponent>() : nullptr;
}

/**
 * 탄약 (탄약 아이템의 탄약 조각에서 읽음)
 *	- 조각은 매번 찾음 (조각 수가 적어 비용이 작고, 저장해 두지 않으므로 초기화 순서와 무관)
 */
const UTPSAmmoFragment* ATPSWeapon::GetAmmoFragment() const
{
	return AmmoItem ? AmmoItem->FindFragment<UTPSAmmoFragment>() : nullptr;
}

ETPSAmmoType ATPSWeapon::GetAmmoType() const
{
	const UTPSAmmoFragment* Ammo = GetAmmoFragment();

	return Ammo ? Ammo->Caliber : ETPSAmmoType::None;
}

UStaticMesh* ATPSWeapon::GetShellMesh() const
{
	const UTPSAmmoFragment* Ammo = GetAmmoFragment();

	return Ammo ? Ammo->ShellMesh.Get() : nullptr;
}

UStaticMesh* ATPSWeapon::GetRoundMesh() const
{
	const UTPSAmmoFragment* Ammo = GetAmmoFragment();

	return Ammo ? Ammo->RoundMesh.Get() : nullptr;
}


//======================================================================
// 총구·손·조준기 자리 (무기 메시의 소켓)
//======================================================================

FVector ATPSWeapon::GetMuzzleLocation() const
{
	// 메시에 'Muzzle' 소켓이 있으면 그 위치를, 없으면 무기 액터의 위치(손 위치)를 반환
	return Mesh->DoesSocketExist(MuzzleSocketName) ? Mesh->GetSocketLocation(MuzzleSocketName) : GetActorLocation();
}

FVector ATPSWeapon::GetMuzzleDirection() const
{
	// 무기 규칙: 모든 총을 총구 +Y, 위 +Z로 통일해서 내보냄
	return Mesh->GetRightVector();
}

FTransform ATPSWeapon::GetHandguardGripTransform() const
{
	return Mesh->DoesSocketExist(HandguardGripSocketName) ? Mesh->GetSocketTransform(HandguardGripSocketName) : GetActorTransform();
}

// 재장전 손 위치 (소켓이 없으면 false)
bool ATPSWeapon::GetMagazineGripTransform(FTransform& OutTransform) const
{
	if (!Mesh->DoesSocketExist(MagazineGripSocketName)) return false;

	OutTransform = Mesh->GetSocketTransform(MagazineGripSocketName);

	return true;
}

bool ATPSWeapon::GetBoltGripTransform(FTransform& OutTransform) const
{
	if (!Mesh->DoesSocketExist(BoltGripSocketName)) return false;

	OutTransform = Mesh->GetSocketTransform(BoltGripSocketName);

	return true;
}

// 정조준할 때 눈의 위치 (소켓이 없으면 false)
bool ATPSWeapon::GetSightLocation(FVector& OutLocation) const
{
	if (!Mesh->DoesSocketExist(SightSocketName)) return false;

	OutLocation = Mesh->GetSocketLocation(SightSocketName);

	return true;
}

FVector ATPSWeapon::GetSightDirection() const
{
	return Mesh->DoesSocketExist(SightSocketName) ? Mesh->GetSocketTransform(SightSocketName).GetUnitAxis(EAxis::X) : GetMuzzleDirection();
}

/**
 * 월드 위치·회전 -> 그 소켓의 부모 뼈 기준 값 (왼손 측정 표시용)
 *	- 소켓의 부모 뼈를 찾아 그 뼈의 월드 변환 기준으로 바꿈 = 소켓 Details에 넣으면 소켓이 WorldTransform에 오는 값
 *	- 'GetSocketTransform(뼈 이름)': 소켓이 아닌 뼈 이름도 받아 그 뼈의 월드 변환을 줌
 */
bool ATPSWeapon::GetSocketRelativeTransform(FName SocketName, const FTransform& WorldTransform, FTransform& OutRelative) const
{
	const USkeletalMeshSocket* Socket = Mesh->GetSocketByName(SocketName);

	if (!Socket) return false;

	OutRelative = WorldTransform.GetRelativeTransform(Mesh->GetSocketTransform(Socket->BoneName));

	return true;
}

/**
 * 사격 출발점과 방향
 *	- 출발점: 총구, 방향: 총신 (사격 애니메이션·총구 튐이 그대로 탄도에 반영)
 *	- 총신이 조준점을 향하는 것은 리타겟 ABP 상체 보정이 맡음
 *	- 정조준: 조준기를 조준선에 맞춰 총을 들고 있으므로, 조준기를 영점에 맞춰 둔 각도만큼 위로 나감 (AK12 약 0.12도, 다른 조준 단계는 0)
 */
void ATPSWeapon::GetShotOriginAndDirection(FVector& OutOrigin, FVector& OutDirection) const
{
	OutOrigin    = GetMuzzleLocation();
	OutDirection = GetMuzzleDirection();

	const FVector PitchAxis = FVector::CrossProduct(OutDirection, FVector::UpVector).GetSafeNormal();

	if (!PitchAxis.IsNearlyZero()) OutDirection = OutDirection.RotateAngleAxis(FireComponent->GetSightElevation(), PitchAxis);
}


//======================================================================
// 공용 도우미
//======================================================================

APawn* ATPSWeapon::GetOwnerPawn() const
{
	return Cast<APawn>(GetOwner());
}

/**
 * 트레이스 설정
 *	- false				: 단순한 충돌 모양으로 검사
 *	- AddIgnoredActor	: 무기 자신과 발사한 사람은 검사에서 제외
 */
FCollisionQueryParams ATPSWeapon::MakeTraceParams(FName TraceTag) const
{
	FCollisionQueryParams Params(TraceTag, false);

	Params.AddIgnoredActor(this);

	if (const APawn* OwnerPawn = GetOwnerPawn()) Params.AddIgnoredActor(OwnerPawn);

	return Params;
}

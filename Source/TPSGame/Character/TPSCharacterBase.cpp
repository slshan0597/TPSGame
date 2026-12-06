// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/TPSCharacterBase.h"
#include "Core/TPSTypes.h"
#include "Character/TPSHealthComponent.h"
#include "Weapon/TPSWeapon.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"
#include "Character/TPSCharacterAnimInstance.h"

ATPSCharacterBase::ATPSCharacterBase()
{
	PrimaryActorTick.bCanEverTick = false;

	HealthComponent = CreateDefaultSubobject<UTPSHealthComponent>(TEXT("HealthComponent"));

	// 총알 판정은 캡슐로만 받음
	// 메시는 무시해서 한 발이 두번 맞는 상황을 방지
	GetCapsuleComponent()->SetCollisionResponseToChannel(TPS_TRACE_WEAPON, ECR_Block);
	GetMesh()->SetCollisionResponseToChannel(TPS_TRACE_WEAPON, ECR_Ignore);

	// 이동 상태별 기본 규칙
	//	- Default	: 모두 허용 (구조체 기본값)
	//	- InAir		: 조준/사격/상체 동작 모두 불가 (공중 사격을 허용하려면 BP에서 체크 필요)
	FTPSActionRules AirRules;

	AirRules.bCanADS		 = false;
	AirRules.bCanFire		 = false;
	AirRules.bCanStartAction = false;

	MoveStateRules.Add(ETPSMoveState::Default, FTPSActionRules());
	MoveStateRules.Add(ETPSMoveState::InAir,   AirRules);
}

void ATPSCharacterBase::BeginPlay()
{
	Super::BeginPlay();

	// 체력 컴포넌트의 사망 알림('OnDeath')에 이 캐릭터의 'HandleDeath' 함수를 연결, 체력이 0이 되면 자동으로 연결된 함수가 호출됨
	// 조건 없이 서버와 모든 클라이언트에 연결, 래그돌은 모든 화면에서 보여야 하기 때문
	HealthComponent->OnDeath.AddDynamic(this, &ATPSCharacterBase::HandleDeath);

	// 무기는 서버에서만 생성하고, 복제를 통해 클라이언트에 나타남
	if (HasAuthority() && DefaultWeaponClass) SpawnAndEquipWeapon(DefaultWeaponClass);
}

/**
 * 사망 여부 확인
 */
bool ATPSCharacterBase::IsDead() const
{
	return HealthComponent && HealthComponent->IsDead();
}

/**
 * 사망 처리
 *  - 사망 알림이 오면 호출되는 함수
 *  - 매개 변수 형식은 'FTPSOnDeath' 델리게이트 형식에 맞춤 (나중에 사용)
 */
void ATPSCharacterBase::HandleDeath(AActor* Victim, AController* KillerController)
{
	// 래그돌 연출	: 서버와 모든 클라이언트에서 실행
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GetMesh()->SetCollisionProfileName(TEXT("Ragdoll"));						// 캐릭터 메시의 충돌 설정을 엔진 기본 프로필인 'Ragdoll'로 변경
	GetMesh()->SetCollisionResponseToChannel(TPS_TRACE_WEAPON, ECR_Ignore);
	GetMesh()->SetSimulatePhysics(true);										// 메시에 물리 시뮬레이션을 활성화

	// 게임 로직	: 서버에서만 실행
	if (HasAuthority())
	{
		// 이 캐릭터가 'CorpseLifeSpan'초(기본 60초) 뒤에 자동으로 삭제되도록 예약
		SetLifeSpan(CorpseLifeSpan);
	}
}

void ATPSCharacterBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ATPSCharacterBase, CurrentWeapon);
}

void ATPSCharacterBase::Destroyed()
{
	if (HasAuthority() && CurrentWeapon) CurrentWeapon->Destroy();

	Super::Destroyed();
}

void ATPSCharacterBase::StartFire()
{
	if (!IsDead() && CurrentWeapon) CurrentWeapon->StartFire();
}

void ATPSCharacterBase::StopFire()
{
	if (CurrentWeapon) CurrentWeapon->StopFire();
}

void ATPSCharacterBase::Reload()
{
	if (CurrentWeapon && CanStartActionNow()) CurrentWeapon->Reload();
}

ATPSWeapon* ATPSCharacterBase::SpawnAndEquipWeapon(TSubclassOf<ATPSWeapon> WeaponClass)
{
	if (!HasAuthority() || !WeaponClass) return nullptr;

	// 생성 설정
	//	- 액터를 생성할 때 함꼐 넘길 설정 묶음
	FActorSpawnParameters Params;

	Params.Owner						  = this;		// 무기의 'Server RPC'가 이 캐릭터(플레이어 컨트롤러)를 통해 전달됨
	Params.Instigator					  = this;		// 무기를 사용한 캐릭터, "이 무기가 일으킨 일은 이 캐릭터의 책임"이라는 표시
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;	// 생성 위치에 다른 물체가 겹처 있어도 "무조건 생성"

	// 무기 생성
	ATPSWeapon* Weapon = GetWorld()->SpawnActor<ATPSWeapon>(WeaponClass, GetActorTransform(), Params);

	if (Weapon)
	{
		// 무기를 캐릭터 메시의 소캣(손)에 붙임
		//	- 'GetMesh()'						: 캐릭터의 스켈레탈 메시
		//	- 'SnapToTargetNotIncludingScale'	: 붙이는 규칙 (위치/회전은 소켓에 맞춤, 무기 자신의 크기는 유지)
		//	- 'WeaponSocketName'				: 붙일 위치 (기본 값은 오른손 뼈 'hand_r')
		Weapon->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, WeaponSocketName);

		CurrentWeapon = Weapon;
	}

	return Weapon;
}

/**
 * 이동 상태와 행동 규칙
 *	- 현재 이동 상태 (공통: 공중 > 기본)
 */
ETPSMoveState ATPSCharacterBase::GetMoveState() const
{
	if (GetCharacterMovement()->IsFalling()) return ETPSMoveState::InAir;

	return ETPSMoveState::Default;
}

const FTPSActionRules& ATPSCharacterBase::GetCurrentRules() const
{
	static const FTPSActionRules DefaultRules;		// 현재 표에 없는 상태 = 모두 허용

	const FTPSActionRules* Found = MoveStateRules.Find(GetMoveState());

	return Found ? *Found : DefaultRules;
}

bool ATPSCharacterBase::CanADSNow() const
{
	return IsUpperBodyFree() && GetCurrentRules().bCanADS;
}

bool ATPSCharacterBase::CanFireNow() const
{
	return IsUpperBodyFree() && GetCurrentRules().bCanFire;
}

bool ATPSCharacterBase::IsWeaponReady() const
{
	return CanFireNow() && WeaponReadyRemaining <= 0.f;
}

/**
 * 무기 준비 시간
 *	- 사격 불가 동안은 준비 시간을 가득 채워 두고, 사격 가능이 되면 그때부터 줄임
 *	- 사격 불가 -> 가능 전환(달리기 멈춤, 착지, 재장전 끝 등) 직후에는 총이 아직 올라오는 중이라 총신이 조준과 다른 곳을 향함 -> 준비 시간 동안 발사 금지
 */
void ATPSCharacterBase::UpdateWeaponReady(float DeltaSeconds)
{
	if (!CanFireNow()) WeaponReadyRemaining = CurrentWeapon ? CurrentWeapon->GetReadyTime() : 0.f;
	else			   WeaponReadyRemaining = FMath::Max(WeaponReadyRemaining - DeltaSeconds, 0.f);
}

/**
 * 무장 여부와 상체 동작
 *	- 재장전	: 무기의 재장전 상태 (서버에서 정하고 모두에게 복제됨)
 */
bool ATPSCharacterBase::IsArmed() const
{
	return CurrentWeapon != nullptr;
}

ETPSActionState ATPSCharacterBase::GetActionState() const
{
	if (CurrentWeapon && CurrentWeapon->IsReloading()) return ETPSActionState::Reloading;

	return ETPSActionState::None;
}

bool ATPSCharacterBase::IsUpperBodyFree() const
{
	return !IsDead() && IsArmed() && GetActionState() == ETPSActionState::None;
}


bool ATPSCharacterBase::CanStartActionNow() const
{
	return !IsDead() && GetActionState() == ETPSActionState::None && GetCurrentRules().bCanStartAction;
}

/**
 * 이동 모드 변경 (엔진이 호출)
 *	- 공중에 뜨는 순간(점프/낙하) 진행 중인 상체 동작을 중단
 *	- 재장전 상태는 서버가 관리하므로 서버에서만 처리, 결과는 복제됨
 */
void ATPSCharacterBase::OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PrevMovementMode, PreviousCustomMode);

	if (HasAuthority() && GetCharacterMovement()->IsFalling()) InterruptAction();
}

/**
 * 진행 중인 상체 동작 중단 (서버 전용)
 *	- 현재	: 재장전 취소 (탄약 변화 없음)
 *	- 추후	: 무기 교체 시에도 호출, 애니메이션 진행도에 따라 완료/취소 결정
 */
void ATPSCharacterBase::InterruptAction()
{
	if (CurrentWeapon) CurrentWeapon->CancelReload();
}

/**
 * 사격 애니메이션
 *	- 캐릭터의 스켈레탈 메시 중 마네킹 ABP(UTPSCharacterAnimInstance)를 쓰는 메시에 전달
 *	  (플레이어: 숨은 마네킹 AnimSource, 리타겟 메시는 그 결과를 복사)
 */
void ATPSCharacterBase::PlayFireAnimation()
{
	TArray<USkeletalMeshComponent*> Meshes;

	GetComponents(Meshes);

	for (USkeletalMeshComponent* MeshComp : Meshes)
	{
		if (UTPSCharacterAnimInstance* AnimInstance = Cast<UTPSCharacterAnimInstance>(MeshComp->GetAnimInstance()))
		{
			AnimInstance->PlayFireAnimation();
		}
	}
}

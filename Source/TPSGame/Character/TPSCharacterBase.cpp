// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/TPSCharacterBase.h"
#include "Character/TPSCharacterAimSyncComponent.h"
#include "Character/TPSCharacterEquipmentComponent.h"
#include "Character/Animation/TPSCharacterAnimInstance.h"
#include "Character/Presentation/TPSCharacterFXComponent.h"
#include "Character/Presentation/TPSCharacterVoiceComponent.h"
#include "Character/Status/TPSCharacterHealthComponent.h"
#include "Core/TPSTypes.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Item/Weapon/Presentation/TPSWeaponFXComponent.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"

ATPSCharacterBase::ATPSCharacterBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;

	HealthComponent = CreateDefaultSubobject<UTPSCharacterHealthComponent>(TEXT("HealthComponent"));

	// 캐릭터 연출·보이스 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 복제하지 않음)
	FXComponent    = CreateDefaultSubobject<UTPSCharacterFXComponent>(TEXT("FXComponent"));
	VoiceComponent = CreateDefaultSubobject<UTPSCharacterVoiceComponent>(TEXT("VoiceComponent"));

	// 조준 동기화 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 다른 화면 조준 시점을 복제)
	AimSyncComponent = CreateDefaultSubobject<UTPSCharacterAimSyncComponent>(TEXT("AimSyncComponent"));

	// 장비 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 가진 무기와 손에 든 무기를 복제)
	EquipmentComponent = CreateDefaultSubobject<UTPSCharacterEquipmentComponent>(TEXT("EquipmentComponent"));

	// 총알 판정은 메시의 피직스 에셋(부위별 바디)으로 받음
	//	- 캡슐은 무시: 몸을 감싼 캡슐이 먼저 맞으면 팔·다리 사이 빈 곳도 명중이 됨
	//	- 맞은 바디의 피지컬 머티리얼(PM_Flesh) -> 피탄 효과, 뼈 이름(Hit.BoneName) -> 이후 부위별 데미지
	//	- 사망하면 HandleDeath에서 메시도 무시 (시체가 총알을 막지 않음)
	GetCapsuleComponent()->SetCollisionResponseToChannel(TPS_TRACE_WEAPON, ECR_Ignore);
	GetMesh()->SetCollisionResponseToChannel(TPS_TRACE_WEAPON, ECR_Block);

	// 조준점은 캡슐로 받음 (판정과 반대)
	//	- 팔·다리 사이로 조준점이 뒤쪽 벽으로 튀어 조준 깊이·상체 보정이 출렁이지 않게
	//	- 사망하면 캡슐은 충돌을 끄고 메시도 무시 (시체가 조준점을 막지 않음, 총알과 같게)
	GetCapsuleComponent()->SetCollisionResponseToChannel(TPS_TRACE_AIM, ECR_Block);
	GetMesh()->SetCollisionResponseToChannel(TPS_TRACE_AIM, ECR_Ignore);

	// 탄흔이 몸에 투영되지 않게 (벽 탄흔 투영 범위 안을 지나가도 몸에 찍히지 않음)
	GetMesh()->SetReceivesDecals(false);

	// 이동 상태별 기본 규칙
	//	- Default	: 모두 허용 (구조체 기본값)
	//	- InAir		: 조준/사격/상체 동작 모두 불가 (공중 사격을 허용하려면 BP에서 체크 필요)
	FTPSActionRules AirRules;

	AirRules.bCanADS		 = false;
	AirRules.bCanFire		 = false;
	AirRules.bCanStartAction = false;

	MoveStateRules.Add(ETPSMoveState::Default, FTPSActionRules());
	MoveStateRules.Add(ETPSMoveState::InAir, AirRules);
}

void ATPSCharacterBase::BeginPlay()
{
	Super::BeginPlay();

	// 서버: 화면에 안 보여도 메시 뼈를 매 프레임 갱신
	//	- 총알 판정 = 피직스 에셋 바디라서 바디가 애니메이션 자세를 따라가야 함 (데디케이티드 서버는 아무것도 그리지 않음)
	//	- 클라이언트는 BP 값(Always Tick Pose) 유지: 안 보이는 캐릭터의 뼈 갱신 비용 절약, 화면용 총알은 판정 없음
	if (HasAuthority()) GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	// 체력 컴포넌트의 사망 알림('OnDeath')에 이 캐릭터의 'HandleDeath' 함수를 연결, 체력이 0이 되면 자동으로 연결된 함수가 호출됨
	// 조건 없이 서버와 모든 클라이언트에 연결, 래그돌은 모든 화면에서 보여야 하기 때문
	HealthComponent->OnDeath.AddDynamic(this, &ATPSCharacterBase::HandleDeath);

	// 무기는 서버에서만 생성하고, 복제를 통해 클라이언트에 나타남
	if (HasAuthority() && DefaultWeaponClass) EquipmentComponent->SpawnAndEquipWeapon(DefaultWeaponClass);
}

void ATPSCharacterBase::Destroyed()
{
	if (HasAuthority()) EquipmentComponent->DestroyWeapons();

	Super::Destroyed();
}


//======================================================================
// 체력·사망
//======================================================================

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
	GetMesh()->SetCollisionProfileName(TEXT("Ragdoll"));					// 캐릭터 메시의 충돌 설정을 엔진 기본 프로필인 'Ragdoll'로 변경
	GetMesh()->SetCollisionResponseToChannel(TPS_TRACE_WEAPON, ECR_Ignore);	// 시체는 총알을 막지 않음
	GetMesh()->SetCollisionResponseToChannel(TPS_TRACE_AIM, ECR_Ignore);	// 시체는 조준점도 막지 않음 (Ragdoll 프로필은 새 채널을 기본값 Block으로 둠)
	GetMesh()->SetSimulatePhysics(true);									// 메시에 물리 시뮬레이션을 활성화

	// 게임 로직	: 서버에서만 실행
	if (HasAuthority())
	{
		// 진행 중인 상체 동작 중단 (재장전 등, 총 상태는 그 순간 그대로)
		InterruptAction();

		// 이 캐릭터가 'CorpseLifeSpan'초(기본 60초) 뒤에 자동으로 삭제되도록 예약
		SetLifeSpan(CorpseLifeSpan);
	}
}

/**
 * 사망 여부 확인
 */
bool ATPSCharacterBase::IsDead() const
{
	return HealthComponent && HealthComponent->IsDead();
}


//======================================================================
// 상태와 행동 판단 (이동 상태 + 상체 동작 -> 지금 할 수 있는 것)
//======================================================================

/**
 * 무기 준비 시간
 *	- 사격 불가 동안은 준비 시간을 가득 채워 두고, 사격 가능이 되면 그때부터 줄임
 *	- 사격 불가 -> 가능 전환(달리기 멈춤, 착지, 재장전 끝 등) 직후에는 총이 아직 올라오는 중이라 총신이 조준과 다른 곳을 향함 -> 준비 시간 동안 발사 금지
 */
void ATPSCharacterBase::UpdateWeaponReady(float DeltaSeconds)
{
	if (!CanFireNow()) WeaponReadyRemaining = ReadyTime;
	else			   WeaponReadyRemaining = FMath::Max(WeaponReadyRemaining - DeltaSeconds, 0.f);
}

// 현재 이동 상태 (공통: 공중 > 기본)
ETPSMoveState ATPSCharacterBase::GetMoveState() const
{
	if (GetCharacterMovement()->IsFalling()) return ETPSMoveState::InAir;

	return ETPSMoveState::Default;
}

/**
 * 현재 상체 동작 (모두 서버에서 정하고 모두에게 복제됨)
 *	- 넣기·꺼내기	: 장비 컴포넌트의 무기 전환 상태
 *	- 재장전		: 무기 재장전 컴포넌트의 재장전 상태
 */
ETPSActionState ATPSCharacterBase::GetActionState() const
{
	if (EquipmentComponent && EquipmentComponent->GetSwitchState() != ETPSActionState::None) return EquipmentComponent->GetSwitchState();

	if (GetWeapon() && GetWeapon()->GetReloadComponent()->IsReloading()) return ETPSActionState::Reloading;

	return ETPSActionState::None;
}

// 끊긴 재장전: 서버가 끊을 때 남긴 표시 (서버·본인 화면만 앎, 다른 화면에는 복제하지 않음)
bool ATPSCharacterBase::HasInterruptedAction() const
{
	return GetWeapon() && GetWeapon()->GetReloadComponent()->HasInterruptedReload();
}

const FTPSActionRules& ATPSCharacterBase::GetCurrentRules() const
{
	static const FTPSActionRules DefaultRules;		// 현재 표에 없는 상태 = 모두 허용

	const FTPSActionRules* Found = MoveStateRules.Find(GetMoveState());

	return Found ? *Found : DefaultRules;
}

// 조준·사격 공통 조건: 살아 있음 + 상체 동작 없음 + 끊긴 동작 없음 (끊긴 재장전은 재개되어 끝날 때까지 상체가 그 동작 중)
bool ATPSCharacterBase::IsUpperBodyFree() const
{
	return !IsDead() && GetActionState() == ETPSActionState::None && !HasInterruptedAction();
}

bool ATPSCharacterBase::CanADSNow() const
{
	return IsUpperBodyFree() && GetCurrentRules().bCanADS;
}

bool ATPSCharacterBase::CanFireNow() const
{
	return IsArmed() && IsUpperBodyFree() && GetCurrentRules().bCanFire;
}

// 자세만 먼저 겨눔 (재장전이 끝난 뒤에 켜면 총이 내려갔다가 다시 올라옴), 사격은 재장전이 끝나야 가능 (CanFireNow)
bool ATPSCharacterBase::CanAimWeapon() const
{
	if (CanFireNow()) return true;

	return IsArmed() && !IsDead() && GetCurrentRules().bCanFire && GetWeapon()->GetReloadComponent()->IsReturning();
}

bool ATPSCharacterBase::CanStartActionNow() const
{
	return !IsDead() && GetActionState() == ETPSActionState::None && GetCurrentRules().bCanStartAction;
}

bool ATPSCharacterBase::IsWeaponReady() const
{
	return CanFireNow() && WeaponReadyRemaining <= 0.f;
}


//======================================================================
// 무기 (가진 무기와 손에 든 무기는 장비 컴포넌트)
//======================================================================

ATPSWeapon* ATPSCharacterBase::GetWeapon() const
{
	return EquipmentComponent ? EquipmentComponent->GetCurrentWeapon() : nullptr;
}

bool ATPSCharacterBase::IsArmed() const
{
	return GetWeapon() != nullptr;
}

bool ATPSCharacterBase::CanSwitchWeaponNow() const
{
	return !IsDead() && !IsSwitchingWeapon() && GetCurrentRules().bCanStartAction;
}


//======================================================================
// 사격·재장전 요청 (조작 -> 서버로 전달 -> 무기 컴포넌트가 실행)
//======================================================================

void ATPSCharacterBase::StartFire()
{
	if (!IsDead() && GetWeapon()) GetWeapon()->GetFireComponent()->StartFire();
}

void ATPSCharacterBase::StopFire()
{
	if (GetWeapon()) GetWeapon()->GetFireComponent()->StopFire();
}

void ATPSCharacterBase::Reload()
{
	if (GetWeapon() && CanStartActionNow()) GetWeapon()->GetReloadComponent()->RequestReload();
}

/**
 * 사격 모드 변경 요청 (서버에서 호출하면 바로 실행됨)
 *	- 상체가 비어 있고(IsUpperBodyFree: 살아 있음·상체 동작 없음) 쏘는 중이 아니며, 이동 상태 규칙이 허용할 때만
 *	  -> 서 있음·걷기·조준·달리기·공중·슬라이딩: 가능
 *	  -> 재장전·쏘는 중(방아쇠 누름 또는 보장한 발 남음)·파쿠르: 무시
 *	- 쏘는 중에 막는 이유: 쏘는 도중 발 수 제한이 바뀌지 않게
 *	  (서버가 모드를 정해 핑만큼 늦게 바뀌므로, 쏘는 도중 바뀌면 어느 발부터 새 모드인지가 지연에 따라 달라짐)
 *	- 쏘는 쪽에서만 막음 (방아쇠 상태는 쏘는 쪽만 알고, 이동 상태는 서버와 순간적으로 어긋날 수 있어 서버 검사는 정상 요청을 거부할 수 있음, 막아서 얻는 보안 이득도 없음)
 */
void ATPSCharacterBase::CycleFireMode()
{
	if (!GetWeapon() || !IsUpperBodyFree() || !GetCurrentRules().bCanSwitchFireMode || GetWeapon()->GetFireComponent()->IsTriggerActive()) return;

	ServerCycleFireMode(GetWeapon());
}

/**
 * 무기 요청 (서버)
 *	- 재장전·사격 모드: 받은 무기가 지금 든 무기일 때만 무기에 넘김
 *	- 발사: 내 무기면 넘김 (손에 들고 있는지는 사격 컴포넌트가 발 번호를 기록한 뒤 확인)
 */
void ATPSCharacterBase::ServerFireWeapon_Implementation(ATPSWeapon* Weapon, FVector_NetQuantize ShotOrigin, FVector_NetQuantizeNormal ShotDirection, int32 ShotIndex, float ClientTime)
{
	if (Weapon && Weapon->GetOwner() == this) Weapon->GetFireComponent()->HandleShot(ShotOrigin, ShotDirection, ShotIndex, ClientTime);
}

void ATPSCharacterBase::ServerReloadWeapon_Implementation(ATPSWeapon* Weapon)
{
	if (Weapon && Weapon == GetWeapon()) Weapon->GetReloadComponent()->StartReload();
}

void ATPSCharacterBase::ServerCycleFireMode_Implementation(ATPSWeapon* Weapon)
{
	if (Weapon && Weapon == GetWeapon() && !IsDead()) Weapon->GetFireComponent()->CycleFireModeOnServer();
}


//======================================================================
// 상체 동작 (재장전 등: 중단·재개, 몽타주)
//======================================================================

/**
 * 진행 중인 상체 동작 중단 (서버 전용, 공중에 뜰 때·사망)
 *	- 무기 전환	: 하던 넣기·꺼내기를 멈춤 (체크포인트 전이면 취소하고 착지하면 처음부터, 뒤면 완료)
 *	- 재장전	: 끊기 (총 상태는 그 순간 그대로, 이어서 할 것으로 표시 -> 착지하면 재개, 마지막 단계 뒤면 완료)
 *	- 무기를 넣을 때는 부르지 않음 (장비 컴포넌트가 재장전을 그만둠, 이어서 할 것으로 표시하지 않음)
 */
void ATPSCharacterBase::InterruptAction()
{
	EquipmentComponent->InterruptSwitch();

	if (GetWeapon()) GetWeapon()->GetReloadComponent()->CancelReload();
}

/**
 * 끊긴 상체 동작 재개 (서버 전용, 착지 등)
 *	- 무기 전환	: 끊긴 넣기·꺼내기가 남아 있으면 이어서 시작
 *	- 재장전	: 끊긴 재장전이 있으면 총 상태에 맞는 단계부터 재개 (재장전 컴포넌트의 StartReload가 동작 시작 가능 여부를 다시 확인, 사망이면 무시)
 *	- 무기를 넣어 그만둔 재장전은 여기서 재개하지 않음 (다시 꺼내면 총 상태에 맞는 단계부터 새로 시작)
 */
void ATPSCharacterBase::ResumeAction()
{
	EquipmentComponent->ResumeSwitch();

	if (GetWeapon() && HasInterruptedAction()) GetWeapon()->GetReloadComponent()->StartReload();
}

/**
 * 상체 동작 몽타주
 *	- 'Montage_Play'	: 속도, 반환 값 종류, 시작 위치, 다른 몽타주를 모두 멈출지 (false: 같은 그룹의 몽타주만 교체)
 */
void ATPSCharacterBase::PlayActionMontage(UAnimMontage* Montage, float PlayRate, float StartPosition)
{
	UTPSCharacterAnimInstance* AnimInstance = GetSourceAnimInstance();

	if (Montage && AnimInstance) AnimInstance->Montage_Play(Montage, PlayRate, EMontagePlayReturnType::MontageLength, StartPosition, false);
}

void ATPSCharacterBase::StopActionMontage(UAnimMontage* Montage)
{
	UTPSCharacterAnimInstance* AnimInstance = GetSourceAnimInstance();

	if (Montage && AnimInstance) AnimInstance->Montage_Stop(Montage->BlendOut.GetBlendTime(), Montage);
}

/**
 * 동작 몽타주 멈춤·이어서 재생 (재장전 고정이 사용, 그 몽타주가 활성인 메시만)
 *	- 위치를 Position에 맞춘 뒤 'Montage_Pause' / 'Montage_Resume' (재생 속도를 바꾸지 않음)
 *	  속도를 0으로 바꿨다가 되돌리면 엔진의 자동 Blend Out 판단(남은 시간 / 재생 속도)이 어긋나, 풀리는 순간 몽타주가 끝난 것으로 처리될 수 있음
 *	- 'Montage_IsActive': 멈춘 몽타주도 활성으로 봄 ('Montage_IsPlaying'은 멈춘 몽타주를 재생 중이 아닌 것으로 봄)
 */
void ATPSCharacterBase::SetActionMontagePaused(UAnimMontage* Montage, bool bPaused, float Position)
{
	UTPSCharacterAnimInstance* AnimInstance = GetSourceAnimInstance();

	if (!Montage || !AnimInstance || !AnimInstance->Montage_IsActive(Montage)) return;

	AnimInstance->Montage_SetPosition(Montage, Position);

	if (bPaused) AnimInstance->Montage_Pause(Montage);
	else		 AnimInstance->Montage_Resume(Montage);
}


//======================================================================
// 이동 이벤트 (공중에 뜸·점프·착지)
//======================================================================

/**
 * 이동 모드 변경 (엔진이 호출)
 *	- 땅에서 벗어나는 순간(점프/낙하/파쿠르): 진행 중인 상체 동작을 중단
 *	- 땅에 돌아온 순간(착지 등): 끊긴 상체 동작을 재개
 *	- 재장전 상태는 서버가 관리하므로 서버에서만 처리, 결과는 복제됨
 *	  (클라이언트 요청 없이 서버가 바로 재개 -> 착지 판정이 화면마다 조금 어긋나도 요청이 거절되지 않음, AI도 같음)
 */
void ATPSCharacterBase::OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PrevMovementMode, PreviousCustomMode);

	if (!HasAuthority()) return;

	if (GetCharacterMovement()->IsMovingOnGround()) ResumeAction();
	else											InterruptAction();
}

/**
 * 점프 시작 (엔진이 호출: 점프 입력이 실제 점프가 된 순간, 공중에서 눌러 무시된 점프는 호출되지 않음)
 *	- 보이스·몸 움직임(옷·장비·무기 흔들림)에 알림 (모두 내 화면 전용이라 서버·다른 화면에서 불려도 재생 안 됨)
 *	- 점프 전용 효과음 없음
 */
void ATPSCharacterBase::OnJumped_Implementation()
{
	Super::OnJumped_Implementation();

	if (VoiceComponent) VoiceComponent->PlayJump();

	PlayMotionFX();
}

/**
 * 착지 (엔진이 호출: 공중에서 땅에 닿은 순간)
 *	- 아직 이동 속도가 정리되기 전이라 수직 속도 = 떨어지던 속도 (아래 방향이 -라서 부호를 바꿔 씀)
 *	- 몸 움직임: LandMinFallSpeed 이상 / 보이스: LandVoiceMinFallSpeed 이상 (제자리 점프 착지부터)
 *	- 착지 발소리는 캐릭터 FX 컴포넌트의 걸음 감지가 냄 (착지 전용 효과음 없음)
 */
void ATPSCharacterBase::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);

	const float FallSpeed = static_cast<float>(-GetCharacterMovement()->Velocity.Z);

	if (FallSpeed < LandMinFallSpeed) return;

	if (VoiceComponent && FallSpeed >= LandVoiceMinFallSpeed) VoiceComponent->PlayLand();

	PlayMotionFX();
}


//======================================================================
// 조준 (조준을 따라오는 빠르기, 조준 동기화)
//======================================================================

/**
 * 조준 시점 (무기의 조준점, 조준 시점 복제, 서버 검증 공용)
 *	- 'Controller'			: 내 캐릭터, 서버의 AI, 서버가 보는 원격 플레이어 (서버는 모든 캐릭터의 컨트롤러를 가짐 -> 서버 검증도 클라이언트와 같은 기준)
 *	- 플레이어 위치			: GetCameraLocation (정조준이면 총의 조준기 뒤, 비무장은 눈의 자리, 이번 프레임 값, 'GetPlayerViewPoint'는 카메라 매니저가 모든 Tick 뒤에 갱신해서 이 시점에는 한 프레임 전 값)
 *	- 'GetPlayerViewPoint'	: 카메라 컴포넌트가 없는 경우(AI 등) 위치, AI는 눈 위치
 *	- 'GetControlRotation'	: 이번 프레임 입력이 반영된 조준 회전 (카메라가 이 회전을 따르므로 방향은 이것을 사용, AI는 포커스 방향)
 *	- 컨트롤러 없음			: 클라이언트 화면의 다른 플레이어 -> 서버가 복제한 조준 시점 (쏜 사람 화면과 같은 조준선 -> 같은 조준점·자세)
 *	- 'GetPawnViewLocation'	: 캐릭터 눈 높이 위치 (복제된 조준 시점을 아직 받지 못했을 때)
 *	- 'GetBaseAimRotation'	: 조준 각도, 위아래 각도가 1바이트로 자동 복제됨 (복제된 조준 시점을 아직 받지 못했을 때)
 */
void ATPSCharacterBase::GetAimView(FVector& OutLocation, FVector& OutDirection) const
{
	const AController* OwnerController = GetController();
	FRotator		   ViewRotation;

	if (OwnerController)
	{
		if (!GetCameraLocation(OutLocation))
		{
			FRotator UnusedRotation;

			OwnerController->GetPlayerViewPoint(OutLocation, UnusedRotation);
		}

		ViewRotation = OwnerController->GetControlRotation();
	}
	else if (!AimSyncComponent->GetProxyAimView(OutLocation, ViewRotation))
	{
		OutLocation  = GetPawnViewLocation();
		ViewRotation = GetBaseAimRotation();
	}

	OutDirection = ViewRotation.Vector();
}

/**
 * 조준 방향 = 컨트롤러의 시점 (조준 시점과 같은 기준)
 *	- 엔진 기본값은 플레이어에게 화면 카메라의 방향을 돌려줌 -> 프리룩처럼 화면만 돌리면 실제 조준과 달라짐
 *	- 컨트롤러가 없으면(다른 화면의 플레이어) 엔진 기본값 (몸 방향 + 복제된 상하 각도)
 */
FRotator ATPSCharacterBase::GetBaseAimRotation() const
{
	const AController* OwnerController = GetController();

	return OwnerController ? OwnerController->GetControlRotation() : Super::GetBaseAimRotation();
}


//======================================================================
// 애니메이션 원본 (마네킹 ABP)
//======================================================================

/**
 * 마네킹 ABP의 애님 인스턴스
 *	- 플레이어: 숨은 마네킹 AnimSource의 ABP (보이는 메시의 리타겟 ABP가 그 결과를 복사)
 *	- 이 캐릭터의 사격·상체 동작 애니메이션은 모두 여기로 감
 */
UTPSCharacterAnimInstance* ATPSCharacterBase::GetSourceAnimInstance() const
{
	const USkeletalMeshComponent* SourceMesh = GetAnimSourceMesh();

	return SourceMesh ? Cast<UTPSCharacterAnimInstance>(SourceMesh->GetAnimInstance()) : nullptr;
}

// 사격 애니메이션 (bDryFire: 빈 격발이면 방아쇠 검지만, 반동 애니메이션 없음)
void ATPSCharacterBase::PlayFireAnimation(bool bDryFire)
{
	if (UTPSCharacterAnimInstance* AnimInstance = GetSourceAnimInstance()) AnimInstance->PlayFireAnimation(bDryFire);
}


//======================================================================
// 연출 (소리·몸 움직임)
//======================================================================

/**
 * 사격 자세가 끝남 (플레이어 캐릭터가 사격 상태가 꺼지는 순간 호출)
 *	- 끝나는 경우: 마지막 발(또는 놓은 때) 뒤 사격 자세 유지 시간이 지남 / 점프·재장전 등으로 사격 자세가 취소됨
 *	- 이어진 사격의 발 수를 무기의 사격 컴포넌트에서 꺼내(0으로) FireReleaseMinShots발 이상이면 사격 종료 보이스 (오래 쏜 뒤 숨을 내쉼) + 총구 연기
 *	- 보이스는 내 화면 전용, 연기는 내 화면에 바로 재생하고 서버를 거쳐 다른 화면에도 표시
 */
void ATPSCharacterBase::OnFireStanceEnded()
{
	if (!GetWeapon() || GetWeapon()->GetFireComponent()->ConsumeStanceShots() < FireReleaseMinShots) return;

	if (VoiceComponent) VoiceComponent->PlayFireRelease();

	if (GetWeapon()->GetFXComponent()) GetWeapon()->GetFXComponent()->PlayBarrelSmoke();

	ServerBarrelSmoke();
}

// 서버 (발 수는 쏜 사람 쪽에서 이미 확인함)
void ATPSCharacterBase::ServerBarrelSmoke_Implementation()
{
	MulticastBarrelSmoke();
}

// 모든 화면 (쏜 사람 화면은 OnFireStanceEnded에서 이미 재생)
void ATPSCharacterBase::MulticastBarrelSmoke_Implementation()
{
	if (!IsLocallyControlled() && GetWeapon() && GetWeapon()->GetFXComponent()) GetWeapon()->GetFXComponent()->PlayBarrelSmoke();
}

/**
 * 몸이 크게 움직임
 *	- 캐릭터 FX: 옷·장비 소리 / 들고 있는 무기의 FX: 흔들림 소리 (같은 순간)
 *	- 겹침(같은 순간 여러 사건, 걸음과 겹침): 각 사운드 큐의 Concurrency가 하나만 남김
 *	- 모두 내 화면 전용 (서버·다른 화면에서 불려도 재생 안 됨)
 */
void ATPSCharacterBase::PlayMotionFX()
{
	if (FXComponent) FXComponent->PlayMovement();

	if (GetWeapon() && GetWeapon()->GetFXComponent()) GetWeapon()->GetFXComponent()->PlaySway(GetWeapon()->GetActorLocation());
}

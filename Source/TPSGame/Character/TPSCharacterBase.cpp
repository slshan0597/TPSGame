// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/TPSCharacterBase.h"
#include "Core/TPSTypes.h"
#include "Character/Status/TPSCharacterHealthComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/TPSWeaponAimComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"
#include "Character/Animation/TPSCharacterAnimInstance.h"
#include "Character/Presentation/TPSCharacterFXComponent.h"
#include "Character/Presentation/TPSCharacterVoiceComponent.h"
#include  "Item/Weapon/Presentation/TPSWeaponFXComponent.h"
#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Animation/AnimMontage.h"

ATPSCharacterBase::ATPSCharacterBase()
{
	PrimaryActorTick.bCanEverTick = false;

	HealthComponent = CreateDefaultSubobject<UTPSCharacterHealthComponent>(TEXT("HealthComponent"));

	// 캐릭터 연출·보이스 컴포넌트 (위치가 없는 컴포넌트라 부착 불필요, 복제하지 않음)
	FXComponent    = CreateDefaultSubobject<UTPSCharacterFXComponent>(TEXT("FXComponent"));
	VoiceComponent = CreateDefaultSubobject<UTPSCharacterVoiceComponent>(TEXT("VoiceComponent"));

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
	MoveStateRules.Add(ETPSMoveState::InAir,   AirRules);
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

	// 서버: 클라이언트 이동을 처리할 때마다 상태 기록 (사격 검증 되감기)
	if (HasAuthority()) OnCharacterMovementUpdated.AddDynamic(this, &ATPSCharacterBase::HandleServerMovementUpdated);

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

void ATPSCharacterBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ATPSCharacterBase, CurrentWeapon);
	DOREPLIFETIME_CONDITION(ATPSCharacterBase, RepAimView, COND_SkipOwner);	// 쏜 사람 본인은 자기 카메라를 씀
}

void ATPSCharacterBase::Destroyed()
{
	if (HasAuthority() && CurrentWeapon) CurrentWeapon->Destroy();

	Super::Destroyed();
}

void ATPSCharacterBase::StartFire()
{
	if (!IsDead() && CurrentWeapon) CurrentWeapon->GetFireComponent()->StartFire();
}

void ATPSCharacterBase::StopFire()
{
	if (CurrentWeapon) CurrentWeapon->GetFireComponent()->StopFire();
}

void ATPSCharacterBase::Reload()
{
	if (CurrentWeapon && CanStartActionNow()) CurrentWeapon->GetReloadComponent()->RequestReload();
}

/**
 * 사격 모드 변경 요청 (서버에서 호출하면 바로 실행됨)
 *	- 사격 가능 상태(CanFireNow: 살아 있음·무장·상체 동작 없음 + 이동 상태 규칙)이면서 쏘는 중이 아닐 때만
 *	  -> 서 있음·걷기·조준·사격 자세 유지·총이 올라오는 준비 시간: 가능
 *	  -> 달리기·공중·재장전·쏘는 중(방아쇠 누름 또는 보장한 발 남음): 무시
 *	- 쏘는 중에 막는 이유: 쏘는 도중 발 수 제한이 바뀌지 않게
 *	  (서버가 모드를 정해 핑만큼 늦게 바뀌므로, 쏘는 도중 바뀌면 어느 발부터 새 모드인지가 지연에 따라 달라짐)
 *	- 쏘는 쪽에서만 막음 (방아쇠 상태는 쏘는 쪽만 알고, 이동 상태는 서버와 순간적으로 어긋날 수 있어 서버 검사는 정상 요청을 거부할 수 있음, 막아서 얻는 보안 이득도 없음)
 */
void ATPSCharacterBase::CycleFireMode()
{
	if (!CurrentWeapon || !CanFireNow() || CurrentWeapon->GetFireComponent()->IsTriggerActive()) return;

	ServerCycleFireMode(CurrentWeapon);
}

ATPSWeapon* ATPSCharacterBase::SpawnAndEquipWeapon(TSubclassOf<ATPSWeapon> WeaponClass)
{
	if (!HasAuthority() || !WeaponClass) return nullptr;

	// 생성 설정
	//	- 액터를 생성할 때 함꼐 넘길 설정 묶음
	FActorSpawnParameters Params;

	Params.Owner						  = this;	// 무기의 주인 = 이 캐릭터 (본인에게만 복제하는 무기 상태(탄창·약실·처리한 발 번호)를 이 캐릭터의 플레이어가 받음)
	Params.Instigator					  = this;	// 무기를 사용한 캐릭터, "이 무기가 일으킨 일은 이 캐릭터의 책임"이라는 표시
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;	// 생성 위치에 다른 물체가 겹처 있어도 "무조건 생성"

	// 무기 생성
	ATPSWeapon* Weapon = GetWorld()->SpawnActor<ATPSWeapon>(WeaponClass, GetActorTransform(), Params);

	if (Weapon)
	{
		// 무기를 캐릭터 메시의 소캣(손)에 붙임
		//	- 'GetMesh()'						: 캐릭터의 스켈레탈 메시
		//	- 'SnapToTargetNotIncludingScale'	: 붙이는 규칙 (위치/회전은 소켓에 맞춤, 무기 자신의 크기는 유지)
		//	- 'WeaponSocketName'				: 붙일 위치 (기본 값은 오른손 뼈의 무기 소켓 'Weapon')
		Weapon->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, WeaponSocketName);

		CurrentWeapon = Weapon;

		Weapon->GetFireComponent()->OnEquipped();	// 사격 모드가 안전이면 기본 모드로
	}

	return Weapon;
}

/**
 * 무기 요청 (서버)
 *	- 받은 무기가 지금 든 무기일 때만 무기에 넘김
 */
void ATPSCharacterBase::ServerFireWeapon_Implementation(ATPSWeapon* Weapon, FVector_NetQuantize ShotOrigin, FVector_NetQuantizeNormal ShotDirection, int32 ShotIndex, float ClientTime)
{
	if (Weapon && Weapon == CurrentWeapon) Weapon->GetFireComponent()->HandleShot(ShotOrigin, ShotDirection, ShotIndex, ClientTime);
}

void ATPSCharacterBase::ServerReloadWeapon_Implementation(ATPSWeapon* Weapon)
{
	if (Weapon && Weapon == CurrentWeapon) Weapon->GetReloadComponent()->StartReload();
}

void ATPSCharacterBase::ServerCycleFireMode_Implementation(ATPSWeapon* Weapon)
{
	if (Weapon && Weapon == CurrentWeapon && !IsDead()) Weapon->GetFireComponent()->CycleFireModeOnServer();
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
	if (!CanFireNow()) WeaponReadyRemaining = CurrentWeapon ? CurrentWeapon->GetFireComponent()->GetReadyTime() : 0.f;
	else			   WeaponReadyRemaining = FMath::Max(WeaponReadyRemaining - DeltaSeconds, 0.f);
}

/**
 * 서버 사격 검증 상태 (서버의 Tick에서 매 프레임)
 *	- 사격 가능 시작 시각: 사격 불가 -> 가능이 되면 기록 (처음 한 번은 이미 준비된 것으로 봄 -> 쏘는 쪽 준비 시간의 시작값 0과 같음)
 *	- 조준 회전 속도: 지난 프레임과 조준 방향의 각도 차 / 시간, 부드럽게 (클라이언트 회전 정보가 프레임마다 고르게 오지 않음)
 *	- 상태 기록: 조준선(무기의 조준 시점과 같은 기준), 캐릭터 위치, 사격 가능 후 지난 시간, 조준 회전 속도
 *	  (최근 ServerStateHistoryTime초, 원격 플레이어의 발사 요청을 쏜 시각의 상태로 검사)
 */
void ATPSCharacterBase::UpdateServerFireState(float DeltaSeconds)
{
	const float Now		 = static_cast<float>(GetWorld()->GetTimeSeconds());
	const bool	bCanFire = CanFireNow();

	if (!bServerFireStateInitialized)
	{
		bServerFireStateInitialized = true;
		ServerFireAllowedSince		= -1000.f;
		LastServerAimRotation		= GetBaseAimRotation();
	}
	else if (bCanFire && !bServerCanFire)
	{
		ServerFireAllowedSince = Now;
	}

	bServerCanFire = bCanFire;

	// 조준 회전 속도
	const FRotator AimRotation = GetBaseAimRotation();

	if (DeltaSeconds > 0.f)
	{
		const float Dot		 = FMath::Clamp(static_cast<float>(FVector::DotProduct(AimRotation.Vector(), LastServerAimRotation.Vector())), -1.f, 1.f);
		const float RawSpeed = FMath::RadiansToDegrees(FMath::Acos(Dot)) / DeltaSeconds;

		ServerAimTurnSpeed += (RawSpeed - ServerAimTurnSpeed) * (1.f - FMath::Exp(-10.f * DeltaSeconds));
	}

	LastServerAimRotation = AimRotation;

	// 상태 기록, 오래된 것은 앞에서부터 제거
	if (CurrentWeapon)
	{
		FTPSServerStateSample& Sample = ServerStateHistory.AddDefaulted_GetRef();

		Sample.Time			 = Now;
		Sample.ActorLocation = GetActorLocation();
		Sample.ReadyElapsed  = bCanFire ? Now - ServerFireAllowedSince : -1.f;
		Sample.AimTurnSpeed  = ServerAimTurnSpeed;

		CurrentWeapon->GetAimComponent()->GetAimView(Sample.ViewLocation, Sample.ViewDirection);

		ServerCameraOffset = GetControlRotation().UnrotateVector(Sample.ViewLocation - Sample.ActorLocation);
	}

	int32 ExpiredCount = 0;

	while (ExpiredCount < ServerStateHistory.Num() && Now - ServerStateHistory[ExpiredCount].Time > ServerStateHistoryTime) ++ExpiredCount;

	if (ExpiredCount > 0) ServerStateHistory.RemoveAt(0, ExpiredCount, EAllowShrinking::No);
}

/**
 * 이동마다 상태 기록 (서버, 원격 플레이어)
 *	- 서버는 클라이언트 이동을 처리하기 직전에 그 이동의 조준 회전을 컨트롤러에 적용 -> 이 시점의 컨트롤러 회전 = 그 이동 순간의 조준
 *	- 카메라 컴포넌트는 프레임마다 한 번 갱신되므로, 조준 시점 = 캐릭터 위치 + 컨트롤러 회전으로 돌린 카메라 오프셋 (Tick에서 갱신)
 *	- 사격 가능 여부는 Tick 기준 값을 그대로 사용 (시작 시각은 Tick에서 기록)
 */
void ATPSCharacterBase::HandleServerMovementUpdated(float DeltaSeconds, FVector OldLocation, FVector OldVelocity)
{
	if (IsLocallyControlled() || !CurrentWeapon || !bServerFireStateInitialized) return;

	const float	   Now			   = static_cast<float>(GetWorld()->GetTimeSeconds());
	const FRotator ControlRotation = GetControlRotation();

	FTPSServerStateSample& Sample = ServerStateHistory.AddDefaulted_GetRef();

	Sample.Time			 = Now;
	Sample.ActorLocation = GetActorLocation();
	Sample.ViewDirection = ControlRotation.Vector();
	Sample.ViewLocation  = Sample.ActorLocation + ControlRotation.RotateVector(ServerCameraOffset);
	Sample.ReadyElapsed  = (bServerCanFire && CanFireNow()) ? Now - ServerFireAllowedSince : -1.f;
	Sample.AimTurnSpeed  = ServerAimTurnSpeed;
}

/**
 * 다른 화면에 보낼 조준 시점 (서버)
 *	- 서버는 모든 캐릭터의 컨트롤러를 가지므로 GetAimView = 실제 카메라 위치 + 조준 회전 (호스트는 자기 카메라, 원격 플레이어는 서버의 카메라)
 *	- 조준(ADS) 카메라는 쏜 사람 컴퓨터에서만 당겨지지만 스프링암 길이가 바뀌면 카메라가 조준선 위에서만 움직이므로 조준선은 같음
 *	- 카메라 위치는 조준 회전 기준 오프셋으로 보냄 (캐릭터가 돌아도 값이 거의 그대로 -> 바뀔 때만 전송되는 복제에 유리)
 */
void ATPSCharacterBase::UpdateReplicatedAimView()
{
	if (!CurrentWeapon) return;

	FVector ViewLocation;
	FVector ViewDirection;

	CurrentWeapon->GetAimComponent()->GetAimView(ViewLocation, ViewDirection);

	RepAimView.ViewOffset = ViewDirection.Rotation().UnrotateVector(ViewLocation - GetActorLocation());
	RepAimView.Direction  = ViewDirection;
}

/**
 * 받은 조준 시점을 부드럽게 따라감 (클라이언트 화면의 다른 플레이어)
 *	- 처음 받으면 바로 맞추고, 이후에는 ProxyAimInterpSpeed로 따라감 (복제는 Tick보다 드물게 오므로 계단을 메움)
 *	- 'RInterpTo'	: 각도를 짧은 쪽으로 보간 (179° -> -179°가 358° 회전이 되지 않게)
 */
void ATPSCharacterBase::UpdateProxyAimView(float DeltaSeconds)
{
	if (RepAimView.Direction.IsZero()) return;

	const FRotator TargetRotation = RepAimView.Direction.Rotation();

	if (!bHasProxyAimView)
	{
		ProxyAimRotation   = TargetRotation;
		ProxyAimViewOffset = RepAimView.ViewOffset;
		bHasProxyAimView   = true;

		return;
	}

	ProxyAimRotation   = FMath::RInterpTo(ProxyAimRotation, TargetRotation, DeltaSeconds, ProxyAimInterpSpeed);
	ProxyAimViewOffset = FMath::VInterpTo(ProxyAimViewOffset, RepAimView.ViewOffset, DeltaSeconds, ProxyAimInterpSpeed);
}

bool ATPSCharacterBase::GetProxyAimView(FVector& OutLocation, FRotator& OutRotation) const
{
	if (!bHasProxyAimView) return false;

	OutRotation = ProxyAimRotation;
	OutLocation = GetActorLocation() + ProxyAimRotation.RotateVector(ProxyAimViewOffset);

	return true;
}

/**
 * 지금 사격 가능이 된 뒤 지난 시간 (서버 검증, -1 = 사격 불가)
 *	- 지난 Tick에 사격 불가였으면 이번에 막 가능해진 것이므로 아직 준비 안 됨으로 봄 (시작 시각이 다음 Tick에 기록됨)
 */
float ATPSCharacterBase::GetServerReadyElapsed() const
{
	if (!bServerCanFire || !CanFireNow()) return -1.f;

	return static_cast<float>(GetWorld()->GetTimeSeconds()) - ServerFireAllowedSince;
}

/**
 * 무장 여부와 상체 동작
 *	- 재장전	: 무기 재장전 컴포넌트의 재장전 상태 (서버에서 정하고 모두에게 복제됨)
 */
bool ATPSCharacterBase::IsArmed() const
{
	return CurrentWeapon != nullptr;
}

ETPSActionState ATPSCharacterBase::GetActionState() const
{
	if (CurrentWeapon && CurrentWeapon->GetReloadComponent()->IsReloading()) return ETPSActionState::Reloading;

	return ETPSActionState::None;
}

// 끊긴 재장전: 서버가 취소할 때 저장한 멈춘 위치 (서버·본인 화면만 앎, 다른 화면에는 복제하지 않음)
bool ATPSCharacterBase::HasInterruptedAction() const
{
	return CurrentWeapon && CurrentWeapon->GetReloadComponent()->HasInterruptedReload();
}

// 조준·사격 공통 조건: 살아 있음 + 무장 + 상체 동작 없음 + 끊긴 동작 없음 (끊긴 재장전은 재개되어 끝날 때까지 상체가 그 동작 중)
bool ATPSCharacterBase::IsUpperBodyFree() const
{
	return !IsDead() && IsArmed() && GetActionState() == ETPSActionState::None && !HasInterruptedAction();
}

bool ATPSCharacterBase::CanStartActionNow() const
{
	return !IsDead() && GetActionState() == ETPSActionState::None && GetCurrentRules().bCanStartAction;
}

/**
 * 이동 모드 변경 (엔진이 호출)
 *	- 공중에 뜨는 순간(점프/낙하): 진행 중인 상체 동작을 중단
 *	- 그 외(착지 등): 끊긴 상체 동작을 멈춘 위치부터 재개 (사격 키 상태와 무관, 사격은 재개된 동작이 끝난 뒤)
 *	- 재장전 상태는 서버가 관리하므로 서버에서만 처리, 결과는 복제됨
 *	  (클라이언트 요청 없이 서버가 바로 재개 -> 착지 판정이 화면마다 조금 어긋나도 요청이 거절되지 않음, AI도 같음)
 */
void ATPSCharacterBase::OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PrevMovementMode, PreviousCustomMode);

	if (!HasAuthority()) return;

	if (GetCharacterMovement()->IsFalling()) InterruptAction();
	else									 ResumeAction();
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

/**
 * 몸이 크게 움직임
 *	- 캐릭터 FX: 옷·장비 소리 / 들고 있는 무기의 FX: 흔들림 소리 (같은 순간)
 *	- 겹침(같은 순간 여러 사건, 걸음과 겹침): 각 사운드 큐의 Concurrency가 하나만 남김
 *	- 모두 내 화면 전용 (서버·다른 화면에서 불려도 재생 안 됨)
 */
void ATPSCharacterBase::PlayMotionFX()
{
	if (FXComponent) FXComponent->PlayMovement();

	if (CurrentWeapon && CurrentWeapon->GetFXComponent()) CurrentWeapon->GetFXComponent()->PlaySway(CurrentWeapon->GetActorLocation());
}

/**
 * 사격 자세가 끝남 (플레이어 캐릭터가 사격 상태가 꺼지는 순간 호출)
 *	- 끝나는 경우: 마지막 발(또는 놓은 때) 뒤 사격 자세 유지 시간이 지남 / 점프·재장전 등으로 사격 자세가 취소됨
 *	- 이어진 사격의 발 수를 무기의 사격 컴포넌트에서 꺼내(0으로) FireReleaseMinShots발 이상이면 사격 종료 보이스 (오래 쏜 뒤 숨을 내쉼)
 *	- 보이스는 내 화면 전용
 */
void ATPSCharacterBase::OnFireStanceEnded()
{
	const int32 StanceShots = CurrentWeapon ? CurrentWeapon->GetFireComponent()->ConsumeStanceShots() : 0;

	if (VoiceComponent && StanceShots >= FireReleaseMinShots) VoiceComponent->PlayFireRelease();
}

/**
 * 진행 중인 상체 동작 중단 (서버 전용, 공중에 뜰 때·사망)
 *	- 현재	: 재장전 취소 (총 상태는 그 순간 그대로, 다시 시작할 때 재장전 컴포넌트가 총 상태로 몽타주·시작 위치를 정함)
 *	- 추후	: 무기 교체 시에도 호출
 */
void ATPSCharacterBase::InterruptAction()
{
	if (CurrentWeapon) CurrentWeapon->GetReloadComponent()->CancelReload();
}

/**
 * 끊긴 상체 동작 재개 (서버 전용, 착지 등)
 *	- 현재	: 끊긴 재장전이 있으면 멈춘 위치부터 재개 (재장전 컴포넌트의 StartReload가 동작 시작 가능 여부를 다시 확인, 사망이면 무시)
 *	- 추후	: 무기 교체 등으로 끊긴 경우는 그 기능에서 다시 검토
 */
void ATPSCharacterBase::ResumeAction()
{
	if (CurrentWeapon && HasInterruptedAction()) CurrentWeapon->GetReloadComponent()->StartReload();
}

/**
 * 사격 애니메이션
 *	- 캐릭터의 스켈레탈 메시 중 마네킹 ABP(UTPSCharacterAnimInstance)를 쓰는 메시에 전달
 *	  (플레이어: 숨은 마네킹 AnimSource, 리타겟 메시는 그 결과를 복사)
 *	- bDryFire: 빈 격발이면 방아쇠 검지만 (반동 애니메이션 없음)
 */
void ATPSCharacterBase::PlayFireAnimation(bool bDryFire)
{
	TArray<USkeletalMeshComponent*> Meshes;

	GetComponents(Meshes);

	for (USkeletalMeshComponent* MeshComp : Meshes)
	{
		if (UTPSCharacterAnimInstance* AnimInstance = Cast<UTPSCharacterAnimInstance>(MeshComp->GetAnimInstance()))
		{
			AnimInstance->PlayFireAnimation(bDryFire);
		}
	}
}

/**
 * 상체 동작 몽타주
 *	- 사격 애니메이션과 같이 마네킹 ABP(UTPSCharacterAnimInstance)를 쓰는 메시에 재생 (플레이어: 숨은 마네킹 AnimSource, 리타겟 메시는 결과를 복사)
 *	- 'Montage_Play'	: 속도, 반환 값 종류, 시작 위치, 다른 몽타주를 모두 멈출지 (false: 같은 그룹의 몽타주만 교체)
 */
void ATPSCharacterBase::PlayActionMontage(UAnimMontage* Montage, float PlayRate, float StartPosition)
{
	if (!Montage) return;

	TArray<USkeletalMeshComponent*> Meshes;

	GetComponents(Meshes);

	for (USkeletalMeshComponent* MeshComp : Meshes)
	{
		if (UTPSCharacterAnimInstance* AnimInstance = Cast<UTPSCharacterAnimInstance>(MeshComp->GetAnimInstance()))
		{
			AnimInstance->Montage_Play(Montage, PlayRate, EMontagePlayReturnType::MontageLength, StartPosition, false);
		}
	}
}

void ATPSCharacterBase::StopActionMontage(UAnimMontage* Montage)
{
	if (!Montage) return;

	TArray<USkeletalMeshComponent*> Meshes;

	GetComponents(Meshes);

	for (USkeletalMeshComponent* MeshComp : Meshes)
	{
		if (UTPSCharacterAnimInstance* AnimInstance = Cast<UTPSCharacterAnimInstance>(MeshComp->GetAnimInstance()))
		{
			AnimInstance->Montage_Stop(Montage->BlendOut.GetBlendTime(), Montage);
		}
	}
}

/**
 * 동작 몽타주 멈춤·이어서 재생 (재장전 고정이 사용, 그 몽타주가 활성인 메시만)
 *	- 위치를 Position에 맞춘 뒤 'Montage_Pause' / 'Montage_Resume' (재생 속도를 바꾸지 않음)
 *	  속도를 0으로 바꿨다가 되돌리면 엔진의 자동 Blend Out 판단(남은 시간 / 재생 속도)이 어긋나, 풀리는 순간 몽타주가 끝난 것으로 처리될 수 있음
 *	- 'Montage_IsActive': 멈춘 몽타주도 활성으로 봄 ('Montage_IsPlaying'은 멈춘 몽타주를 재생 중이 아닌 것으로 봄)
 */
void ATPSCharacterBase::SetActionMontagePaused(UAnimMontage* Montage, bool bPaused, float Position)
{
	if (!Montage) return;

	TArray<USkeletalMeshComponent*> Meshes;

	GetComponents(Meshes);

	for (USkeletalMeshComponent* MeshComp : Meshes)
	{
		UTPSCharacterAnimInstance* AnimInstance = Cast<UTPSCharacterAnimInstance>(MeshComp->GetAnimInstance());

		if (!AnimInstance || !AnimInstance->Montage_IsActive(Montage)) continue;

		AnimInstance->Montage_SetPosition(Montage, Position);

		if (bPaused) AnimInstance->Montage_Pause(Montage);
		else		 AnimInstance->Montage_Resume(Montage);
	}
}

// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Player/TPSPlayerCharacter.h"
#include "Inventory/TPSInventoryComponent.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputActionValue.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Character/TPSCharacterAimSyncComponent.h"
#include "Character/Presentation/TPSCharacterFXComponent.h"
#include "Character/Presentation/TPSCharacterVoiceComponent.h"

ATPSPlayerCharacter::ATPSPlayerCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	GetCapsuleComponent()->InitCapsuleSize(30.f, 84.f);		// 캐릭터 충돌 캡슐의 크기 (반지름: 30cm, 절반 높이: 84cm (전체 약 1.7m))

	// 캐릭터 메시 배치: 캡슐 바닥에 발이 닿게 절반 높이만큼 내리고, 메시 정면(+Y)을 캐릭터 정면(+X)으로 돌림
	GetMesh()->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -84.f), FRotator(0.f, -90.f, 0.f));

	BaseEyeHeight	  = 68.f;	// 눈 높이 (캡슐 중심 기준, 카메라가 없을 때의 시점·복제 조준 시점을 받기 전 기준)
	CrouchedEyeHeight = 48.f;	// 앉았을 때 눈 높이 (줄어든 캡슐 중심 기준)

	// 캐릭터(캡슐)는 카메라 좌우 방향으로 즉시 회전 (사격·판정 기준)
	//	- 화면의 하체는 애님 인스턴스가 부드럽게 따라 돌림 (RootYawOffset), 상체는 부드러운 조준을 따라감 (AO)
	bUseControllerRotationPitch = false;	// 위/아래 기울기
	bUseControllerRotationYaw	= true;		// 좌/우 회전 (컨트롤러 Yaw를 그대로 적용)
	bUseControllerRotationRoll	= false;	// 옆으로 기울기

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();

	MoveComp->bOrientRotationToMovement		= false;	// 이동 방향으로 자동 회전 안 함
	MoveComp->bUseControllerDesiredRotation = false;	// 회전은 위의 컨트롤러 Yaw가 맡음
	MoveComp->MaxWalkSpeed					= DefaultWalkSpeed;

	// 앉기 (엔진 내장 기능: 캡슐 높이 변경, 이동 예측, 머리 위가 막히면 앉은 채 유지, 다른 화면 복제)
	MoveComp->GetNavAgentPropertiesRef().bCanCrouch = true;		// 앉기 허용 (엔진 기본값은 꺼짐)
	MoveComp->bCanWalkOffLedgesWhenCrouching		= true;		// 앉은 채 턱에서 내려갈 수 있음 (엔진 기본값은 턱 끝에서 멈춤)
	MoveComp->SetCrouchedHalfHeight(60.f);						// 앉았을 때 캡슐 절반 높이 (전체 1.2m, 서 있을 때 84 = 1.68m)

	// CreateDefaultSubobject	: 생성자에서 컴포넌트를 만들 때 쓰는 언리얼 전용 함수
	// TEXT("CameraBoom")		: 블루프린트의 Component 패널에 표시될 이름
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));

	CameraBoom->SetupAttachment(RootComponent);						// 스프링암을 캐릭터의 루트 컴포넌트(캡슐)에 부착
	CameraBoom->TargetArmLength			= DefaultArmLength;
	CameraBoom->bUsePawnControlRotation = true;						// 마우스 방향(컨트롤러 회전)을 따라 회전
	CameraBoom->SocketOffset			= FVector(0.f, 60.f, 60.f);	// 스프링암 끝(카메라 위치, 오른쪽 어깨 너머 시점)
	CameraBoom->bEnableCameraLag		= true;						// 카메라 Follow 보간(캐릭터를 부드럽게 따라감)
	CameraBoom->CameraLagSpeed			= 20.f;						// 보간 속도

	// 스프링암을 프레임 앞쪽(캐릭터 이동 직후)에 갱신 -> 애니메이션이 조준점을 계산할 때 이번 프레임 카메라 위치를 씀
	//	- 기본값(TG_PostPhysics)이면 애니메이션보다 늦게 갱신되어, 애니메이션 시점의 카메라 위치가 지난 프레임 값이 됨 (방향은 이번 프레임이라 어긋남)
	//	- 캐릭터 이동 다음이라는 순서는 BeginPlay에서 지정
	CameraBoom->PrimaryComponentTick.TickGroup = TG_PrePhysics;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));

	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);		// 카메라를 스프링 암의 끝부분(소켓)에 부착
	FollowCamera->bUsePawnControlRotation = false;
	FollowCamera->SetFieldOfView(DefaultFOV);

	// 애니메이션 원본 메시 (숨은 마네킹)
	//	- 마네킹 ABP(이동·제자리 회전·사격·조준)를 실제로 계산하는 곳, 보이는 메시(Mesh)의 리타겟 ABP가 이 포즈를 복사함
	//	- 코드는 GetAnimSourceMesh로, 리타겟 ABP(Find Component By Tag)는 태그 'AnimSource'로 찾음
	//	- 메시 에셋·ABP는 블루프린트에서 지정
	AnimSourceMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("AnimSource"));

	AnimSourceMesh->SetupAttachment(RootComponent);																		// 캡슐에 부착
	AnimSourceMesh->SetRelativeLocationAndRotation(GetMesh()->GetRelativeLocation(), GetMesh()->GetRelativeRotation());	// 보이는 메시와 같은 배치
	AnimSourceMesh->SetVisibility(false);																				// 그리지 않음
	AnimSourceMesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);								// 총알·조준 판정은 보이는 메시의 피직스 에셋과 캡슐이 맡음
	AnimSourceMesh->ComponentTags.Add(TEXT("AnimSource"));

	// 그려지지 않아도 모든 머신에서 매 프레임 포즈·뼈 갱신 (리타겟 원본이므로 클라이언트도 필요)
	//	- 직접 만든 스켈레탈 메시의 엔진 기본값과 같은 값이지만 의도를 고정하기 위해 명시
	//	- 보이는 메시(ACharacter 기본값 AlwaysTickPose)는 서버에서만 바꿈 (TPSCharacterBase::BeginPlay)
	AnimSourceMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	// 인벤토리
	InventoryComponent = CreateDefaultSubobject<UTPSInventoryComponent>(TEXT("InventoryComponent"));

	// 달리기 규칙: 조준/사격 불가 (조준/사격 키를 누르면 달리기가 먼저 풀림 -> IsSprintActive)
	FTPSActionRules SprintRules;

	SprintRules.bCanADS  = false;
	SprintRules.bCanFire = false;

	MoveStateRules.Add(ETPSMoveState::Sprinting, SprintRules);
}

void ATPSPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();

	// 중력
	const float Gravity = FMath::Abs(GetWorld()->GetGravityZ());	// 월드 기본 중력 (디폴트: 980)

	MoveComp->GravityScale  = GravityMultiplier;
	MoveComp->JumpZVelocity = FMath::Sqrt(2.f * Gravity * GravityMultiplier * JumpHeight);	// 높이 = 속도^2 / (2 * 중력)

	// 스프링암은 캐릭터 이동 다음에 갱신 (이번 프레임에 이동한 위치를 따라감)
	CameraBoom->AddTickPrerequisiteComponent(MoveComp);

	// 클라이언트 화면의 다른 플레이어는 카메라를 쓰지 않음 (조준 시점은 서버가 복제) -> 스프링암의 매 프레임 충돌 검사를 끔
	//	- 서버는 원격 플레이어의 사격 검증에 카메라 위치를 쓰므로 그대로, 이 컴퓨터가 조종하게 되면 PawnClientRestart에서 다시 켬
	//	- 관전 기능을 만들면 관전하는 캐릭터도 켜야 함
	if (GetLocalRole() == ROLE_SimulatedProxy) CameraBoom->SetComponentTickEnabled(false);

	// 걸음 알림 연결 (달리기 숨소리, 판단은 HandleStep에서 본인 화면만)
	if (FXComponent) FXComponent->OnStep.AddUObject(this, &ATPSPlayerCharacter::HandleStep);
}

/**
 * 멀티 플레이 복제 설정
 *  - "이 클래스의 어떤 변수를 다른 플레이어에게 전송할 지" 엔진에 알려주는 함수
 *  - 헤더에서 'Replicated'를 붙인 변수는 여기에 꼭 등록해야 함
 */
void ATPSPlayerCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// 본인은 이미 로컬에서 적용했으므로 다른 사람에게만 전송
	// 'COND_SkipOwner' : "본인에게는 보내지 않는다"는 조건
	DOREPLIFETIME_CONDITION(ATPSPlayerCharacter, AimStage,	   COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ATPSPlayerCharacter, bIsFiring,    COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ATPSPlayerCharacter, bIsSprinting, COND_SkipOwner);
}

/**
 * 입력 매핑 등록
 *  - 플레이어가 이 캐릭터를 "조종하기 시작할 때(빙의할 때)" 호출되는 함수
 */
void ATPSPlayerCharacter::PawnClientRestart()
{
	Super::PawnClientRestart();

	// 내가 조종하는 캐릭터는 카메라를 씀 (BeginPlay에서 껐을 수 있음)
	CameraBoom->SetComponentTickEnabled(true);

	// 로컬 플레이어 입력 매핑 등록
	// 이 캐릭터를 조종하는 컨트롤러를 가져와, 플레이어 컨트롤러가 맞는지 확인
	// 'Cast<>'	: 불러온 객체의 타입이 맞으면 해당 타입으로 형변환하여 반환, 아니면 'nullptr' 반환
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		// 내 컴퓨터의 플레이어('LocalPlayer')가 가진 '입력 관리자'를 호출
		if (UEnhancedInputLocalPlayerSubsystem* SubSystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
		{
			SubSystem->ClearAllMappings();

			// 블루프린트에서 지정한 'IMC_Default (어떤 키가 어떤 액션인지 정해둔 표)'를 등록
			if (DefaultMappingContext) SubSystem->AddMappingContext(DefaultMappingContext, 0);

			// 카메라(위) 각도 제한
			if (PC->PlayerCameraManager) PC->PlayerCameraManager->ViewPitchMax = CameraPitchMax;
		}

		// 소리 듣는 기준 (방향은 카메라, 거리 감쇠는 캐릭터 눈 높이)
		//	- 'SetAudioListenerAttenuationOverride'	: 거리 감쇠 계산 위치만 이 컴포넌트 + 오프셋으로 옮김 (좌우 방향은 카메라 그대로)
		//	- 캡슐 중심 + 눈 높이 = GetPawnViewLocation과 같은 점 (탄도 서브시스템의 지나가는 소리 판정과 같은 기준)
		//	- 이 캐릭터가 사라지면 엔진이 카메라 기준으로 되돌림 (약한 참조), 새 캐릭터를 조종하면 여기서 다시 지정
		PC->SetAudioListenerAttenuationOverride(GetRootComponent(), FVector(0.f, 0.f, BaseEyeHeight));
	}
}

/**
 * 키와 함수 연결
 *  - 엔진이 캐릭터를 조종하기 시작할 때 자동으로 호출
 */
void ATPSPlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(PlayerInputComponent);

	if (!EIC) return;

	EIC->BindAction(MoveAction,     ETriggerEvent::Triggered, this, &ATPSPlayerCharacter::Move);
	EIC->BindAction(LookAction,     ETriggerEvent::Triggered, this, &ATPSPlayerCharacter::Look);
	EIC->BindAction(JumpAction,		ETriggerEvent::Started,   this, &ATPSPlayerCharacter::OnJumpPressed);
	EIC->BindAction(JumpAction,     ETriggerEvent::Completed, this, &ACharacter::StopJumping);
	EIC->BindAction(ADSAction,	    ETriggerEvent::Started,	  this, &ATPSPlayerCharacter::OnADSPressed);
	EIC->BindAction(ADSAction,	    ETriggerEvent::Completed, this, &ATPSPlayerCharacter::OnADSReleased);
	EIC->BindAction(FireAction,     ETriggerEvent::Started,	  this, &ATPSPlayerCharacter::OnFirePressed);
	EIC->BindAction(FireAction,     ETriggerEvent::Completed, this, &ATPSPlayerCharacter::OnFireReleased);
	EIC->BindAction(ReloadAction,   ETriggerEvent::Started,	  this, &ATPSPlayerCharacter::OnReloadPressed);
	EIC->BindAction(SprintAction,   ETriggerEvent::Started,   this, &ATPSPlayerCharacter::OnSprintPressed);
	EIC->BindAction(SprintAction,   ETriggerEvent::Completed, this, &ATPSPlayerCharacter::OnSprintReleased);
	EIC->BindAction(FireModeAction, ETriggerEvent::Started,   this, &ATPSPlayerCharacter::OnFireModePressed);
	EIC->BindAction(CrouchAction,	ETriggerEvent::Started,   this, &ATPSPlayerCharacter::OnCrouchPressed);
	EIC->BindAction(CrouchAction,	ETriggerEvent::Completed, this, &ATPSPlayerCharacter::OnCrouchReleased);
}

void ATPSPlayerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 상태와 이동 방향에 따른 최고 속도(서버/클라이언트 모두 계산)
	UpdateMoveSpeed();

	// 앉기 카메라 높이 (서버도 계산: 원격 플레이어의 사격 검증이 서버의 카메라 위치를 씀)
	UpdateCrouchCamera(DeltaSeconds);

	// 서버: 원격 플레이어의 사격 검증 상태 (발사 요청이 사격 가능 상태·준비 시간을 지켰는지 판단할 기록, 호스트 자신은 되감기를 하지 않으므로 기록하지 않음)
	if (HasAuthority() && !IsLocallyControlled()) AimSyncComponent->UpdateServerFireState(DeltaSeconds);

	// 다른 화면 자세 동기화 (서버: 조준 시점을 보냄, 클라이언트 화면의 다른 플레이어: 받은 조준 시점을 따라감)
	if		(HasAuthority())		 AimSyncComponent->UpdateReplicatedAimView();
	else if (!IsLocallyControlled()) AimSyncComponent->UpdateProxyAimView(DeltaSeconds);

	if (!IsLocallyControlled()) return;

	// 토글 달리기를 끝낼지 확인 (앉기보다 먼저)
	RefreshSprint(DeltaSeconds);

	// 앉기 의사와 현재 상태로 앉기 요청을 맞춤 (착지·달리기 시작과 끝 포함)
	RefreshCrouch();

	// 무기 준비 시간 (사격 상태보다 먼저)
	UpdateWeaponReady(DeltaSeconds);

	// 상태가 바뀌면(점프/착지 등) 조준/사격 상태를 맞춤
	RefreshCombatState();

	// 자동 재장전 조건이 충족되는 순간 재장전
	TryAutoReload();

	// 몸이 크게 움직이는 순간 (달리기 자세 시작·끝, 앉기·일어서기) -> 옷·장비·무기 흔들림 소리
	UpdateMotionFX();

	// 조준 시 카메라 줌 보간 (본인 화면에서만)
	const float TargetArm = IsADS() ? ADSArmLength : DefaultArmLength;
	const float TargetFOV = IsADS() ? ADSFOV	   : DefaultFOV;

	// 현재 스프링암 길이 보간
	// 'FMath::FInterpTo(현재값, 목표값, 지난 시간, 속도)	: 보간 함수
	CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, TargetArm, DeltaSeconds, ADSInterpSpeed);

	// 시야각 보간
	FollowCamera->SetFieldOfView(FMath::FInterpTo(FollowCamera->FieldOfView, TargetFOV, DeltaSeconds, ADSInterpSpeed));
}

/**
 * 이동
 */
void ATPSPlayerCharacter::Move(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();	// 마우스의 이동량

	if (!Controller) return;

	// 컨트롤러(카메라가 보는 방향)의 회전에서 "좌우 방향(Yaw)만" 추출
	const FRotator YawRotation(0.f, Controller->GetControlRotation().Yaw, 0.f);

	// 'FRotationMatrix(...).GetUnitAxis(Exis::X)'	: 이 회전에서 앞쪽을 가리키는 길이 1짜리 방향을 구하는 식
	// 'AddMovementInput'							: 실제로 위치를 바꾸지 않고 요청만 쌓아둠, 실제 이동은 'CharacterMovement'에서 충돌 계산 후 처리
	AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X), Axis.Y);	// 카메라 기준 "앞 방향(X축)"으로 'Axis.Y'만큼 이동 입력
	AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y), Axis.X);	// 카메라 기준 "오른쪽 방향(Y축)"으로 'Axis.X'만큼 이동 입력
}

/**
 * 시점 회전
 */
void ATPSPlayerCharacter::Look(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();

	AddControllerYawInput(Axis.X);		// "좌우(X)"는 컨트롤러의 "Yaw"에 저장
	AddControllerPitchInput(Axis.Y);	// "상하(Y)"는 컨트롤러의 "Pitch"에 저장
}

/**
 * 조준 입력 처리
 *  - 누름 상태만 기록하고, 실제 조준 여부는 RefreshCombatState가 현재 규칙으로 결정
 */
void ATPSPlayerCharacter::OnADSPressed()
{
	bADSHeld = true;

	RefreshCombatState();
}

void ATPSPlayerCharacter::OnADSReleased()
{
	bADSHeld = false;

	RefreshCombatState();
}

void ATPSPlayerCharacter::SetCombatState(ETPSAimStage NewAimStage, bool bFiring)
{
	// 사격 자세가 끝나는 순간 (사격 상태 켜짐 -> 꺼짐) -> 이어진 사격이 길었으면 사격 종료 보이스
	if (bIsFiring && !bFiring) OnFireStanceEnded();

	AimStage  = NewAimStage;
	bIsFiring = bFiring;

	// 이동 속도/회전 방식이 서버와 다르면 위치 보정으로 끊김이 생기므로 서버에도 적용
	// 'HasAuthority()'	: "이 컴퓨터가 서버인지" 묻는 함수
	// 클라이언트일 경우 서버에도 같은 상태로 전달 (속도는 양쪽 Tick의 UpdateMoveSpeed가 반영)
	if (!HasAuthority()) ServerSetCombatState(NewAimStage, bFiring);
}

// 클라이언트가 보낸 요청을 서버에서 실행하는 함수
// 구현에는 이름 뒤에 '_Implementation'을 붙이는 게 언리얼의 규칙
// 서버에서 해당 변수들이 바뀌면, 앞에서 등록한 복제 설정에 따라 다른 플레이어에게 자동으로 전송
void ATPSPlayerCharacter::ServerSetCombatState_Implementation(ETPSAimStage NewAimStage, bool bFiring)
{
	AimStage  = NewAimStage;
	bIsFiring = bFiring;
}

/**
 * 사격/재장전
 */
 // 누름 상태를 먼저 켬 -> 달리기가 양보해 방아쇠가 사격 가능 상태에서 당겨짐 (한 발 보장)
void ATPSPlayerCharacter::OnFirePressed()
{
	bFireHeld = true;

	StartFire();
	RefreshCombatState();
}

void ATPSPlayerCharacter::OnFireReleased()
{
	bFireHeld = false;

	StopFire();
	RefreshCombatState();
}

void ATPSPlayerCharacter::OnReloadPressed()
{
	Reload();
}

// 사격 모드 변경 (서버가 다음 모드로 바꾸고 복제, 레버·HUD·조정간 소리는 복제가 도착하면)
void ATPSPlayerCharacter::OnFireModePressed() { CycleFireMode(); }

/**
 * 달리기 입력
 *	- 달리기 의사(bIsSprinting)를 조준과 같은 방식으로 로컬 적용 + 서버 전달, 실제로 달리는지는 IsSprintActive
 *	- 홀드(bToggleSprint 끔): 누르고 있는 동안
 *	- 토글(켬): 누르면 켜지고 떼어도 유지, 다시 누르거나 앉거나 달릴 조건이 깨지면 끝 (RefreshSprint)
 */
void ATPSPlayerCharacter::OnSprintPressed()
{
	bSprintHeld = true;

	// 토글로 달리는 중에 다시 누름
	if (bToggleSprint && bIsSprinting)
	{
		StopSprint();

		return;
	}

	bSprintOverCrouch = true;	// 앉아 있으면, 실제로 달리기 시작할 때 일어섬 (RefreshCrouch)
	SprintBrokenTime  = 0.f;

	SetSprinting(true);
}

void ATPSPlayerCharacter::OnSprintReleased()
{
	bSprintHeld = false;

	if (!bToggleSprint) StopSprint();
}

void ATPSPlayerCharacter::StopSprint()
{
	bSprintOverCrouch = false;

	if (bIsSprinting) SetSprinting(false);
}

/**
 * 토글 달리기 끝내기 (본인 화면, Tick)
 *	- 키를 뗀 상태에서 달릴 조건(앞으로 이동, 조준/사격·동작 아님)이 SprintToggleGraceTime 동안 깨져 있으면 끝
 *	  -> 멈추거나 조준·사격·재장전을 하고 나면 저절로 다시 달리지 않음 (다시 달리려면 다시 누름)
 *	- 키를 누르고 있는 동안은 홀드처럼 끝내지 않음 (앞으로 이동 키보다 먼저 눌러도 무시되지 않게)
 *	- 점프: 앞으로 이동 중이면 공중에서도 조건이 유지되므로 착지 뒤 계속 달림
 */
void ATPSPlayerCharacter::RefreshSprint(float DeltaSeconds)
{
	if (!bToggleSprint || !bIsSprinting) return;

	SprintBrokenTime = (bSprintHeld || WantsSprint()) ? 0.f : SprintBrokenTime + DeltaSeconds;

	if (SprintBrokenTime > SprintToggleGraceTime) StopSprint();
}

void ATPSPlayerCharacter::SetSprinting(bool bSprinting)
{
	bIsSprinting = bSprinting;

	if (!HasAuthority()) ServerSetSprinting(bSprinting);
}

void ATPSPlayerCharacter::ServerSetSprinting_Implementation(bool bSprinting)
{
	bIsSprinting = bSprinting;
}

/**
 * 앉기 입력 (앉기 의사만 바꾸고, 실제 앉기 요청은 RefreshCrouch가 정함)
 *	- 토글(bToggleCrouch 켬): 누를 때마다 반대로, 공중에서는 무시, 천장에 막혀 있으면 일어서지 않고 앉은 채 유지
 *	- 홀드(끔): 누르고 있는 동안 앉음, 천장 아래에서 떼면 표시하고 빠져나올 때 일어섬 (키를 놓은 상태이므로 계속 앉아 있지 않게)
 */
void ATPSPlayerCharacter::OnCrouchPressed()
{
	if (bToggleCrouch && GetCharacterMovement()->IsFalling()) return;

	bSprintOverCrouch = false;	// 달리는 중이면 앉기가 우선 (나중에 누른 쪽)

	if (bToggleSprint) StopSprint();	// 토글 달리기는 앉으면 끝 (일어서도 저절로 달리지 않음)

	if		(!bToggleCrouch || !bCrouchWanted) bCrouchWanted = true;
	else if (TryStandUp())					   bCrouchWanted = false;
}

void ATPSPlayerCharacter::OnCrouchReleased()
{
	if (bToggleCrouch) return;

	bCrouchWanted = false;

	TryStandUp();	// 막혀 있으면 표시
}

/**
 * 점프 입력: 앉아 있으면 일어서면서 바로 점프 (천장에 막혀 있으면 표시만)
 *	- 토글: 앉기를 끝냄 (착지해도 서 있음) / 홀드: 앉기 키를 아직 누르고 있으면 착지 뒤 다시 앉음 (RefreshCrouch)
 *	- 엔진은 점프를 먼저 판정하고 그다음 일어서므로, 요청을 여기서 바로 바꿔야 같은 프레임에 점프함
 */
void ATPSPlayerCharacter::OnJumpPressed()
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();

	if (MoveComp->IsFalling() || !TryStandUp()) return;

	if (bToggleCrouch) bCrouchWanted = false;

	MoveComp->bWantsToCrouch = false;

	Jump();
}

/**
 * 점프 가능 조건 (엔진이 점프할 때 호출, 본인·서버)
 *	- 엔진 기본값 = 앉아 있지 않음 + 점프 가능 -> 앉아 있어도 일어설 자리가 있으면 가능
 */
bool ATPSPlayerCharacter::CanJumpInternal_Implementation() const
{
	return JumpIsAllowedInternal() && CanStandUp();
}

/**
 * 앉기 요청 갱신 (본인 화면, Tick)
 *	- 우선순위: 공중 > 앉기·달리기 (나중에 누른 쪽) > 서기, 조준·사격·재장전 중에는 달릴 수 없으므로 앉기가 유지됨
 *	- 공중: 자세를 바꾸지 않음, 착지하면 그때의 의사대로 (점프를 막 누른 프레임도 같음: 다시 앉으면 점프가 취소됨)
 *	- 달리기: 달리기 키를 나중에 눌렀고 실제로 달릴 조건이 갖춰지면 일어섬
 *	  토글은 앉기를 끝냄 / 홀드는 달리는 동안만 일어서고 끝나면 다시 앉음
 *	  천장에 막혀 있으면 표시하고 이번 달리기 키는 앉기를 이기지 못함 (빠져나온 뒤 갑자기 일어서지 않게, 다시 누르면 됨)
 *	- 'bWantsToCrouch'	: 이동 컴포넌트가 다음 이동에서 보고 실제로 앉거나 일어섬
 *	  이동 정보에 실려 서버로 가고, 서버의 결과(bIsCrouched)가 다른 화면에 복제됨 -> 달리기처럼 따로 RPC를 보내지 않음
 */
void ATPSPlayerCharacter::RefreshCrouch()
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();

	if (MoveComp->IsFalling() || bPressedJump) return;

	bool bSprintWins = bSprintOverCrouch && WantsSprint();

	if (bSprintWins && !TryStandUp())
	{
		bSprintOverCrouch = false;
		bSprintWins		  = false;

		if (bToggleSprint) StopSprint();
	}

	if (bSprintWins && bToggleCrouch) bCrouchWanted = false;

	MoveComp->bWantsToCrouch = bCrouchWanted && !bSprintWins;
}

/**
 * 일어설 자리 검사
 *	- 발 위치를 그대로 두고 선 높이의 캡슐이 들어가는지 (위쪽 여유 2cm), 캡슐의 충돌 채널·응답을 그대로 씀
 *	- 엔진도 일어설 때 같은 검사를 하지만, 엔진은 막히면 표시 없이 매 프레임 다시 시도함 -> 누르는 순간 먼저 확인
 */
bool ATPSPlayerCharacter::CanStandUp() const
{
	if (!IsCrouched()) return true;

	const UCapsuleComponent* Capsule		 = GetCapsuleComponent();
	const float				 StandHalfHeight = GetDefault<ACharacter>(GetClass())->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 1.f;
	const FVector			 StandLocation	 = GetActorLocation() + FVector(0.f, 0.f, StandHalfHeight - Capsule->GetScaledCapsuleHalfHeight());

	FCollisionQueryParams	 QueryParams(SCENE_QUERY_STAT(TPSStandUp), false, this);
	FCollisionResponseParams ResponseParams;

	Capsule->InitSweepCollisionParams(QueryParams, ResponseParams);

	return !GetWorld()->OverlapBlockingTestByChannel(StandLocation, FQuat::Identity, Capsule->GetCollisionObjectType(),
		FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), StandHalfHeight), QueryParams, ResponseParams);
}

bool ATPSPlayerCharacter::TryStandUp()
{
	if (CanStandUp()) return true;

	StandBlockedTime = static_cast<float>(GetWorld()->GetTimeSeconds());

	return false;
}

float ATPSPlayerCharacter::GetTimeSinceStandBlocked() const
{
	return static_cast<float>(GetWorld()->GetTimeSeconds()) - StandBlockedTime;
}

/**
 * 앉기 시작·끝 (캡슐 높이가 바뀐 직후 엔진이 호출, 본인·서버·다른 화면 모두)
 *	- 엔진은 캡슐 중심이 내려간 만큼 캐릭터의 기본 메시(Mesh)만 올려 발을 바닥에 둠 -> 숨은 마네킹(AnimSource)도 같은 높이로
 *	- 'GetBaseTranslationOffset'		: 엔진이 방금 정한 메시 기준 위치 (다른 화면의 네트워크 보간이 섞이지 않은 값)
 *	- 'SetRelativeLocation_Direct'		: 상대 위치 값만 바로 저장 (엔진이 Mesh에 하는 방식과 같음)
 *	  이동 계산 중에는 자식의 실제 위치 갱신이 미뤄져 있어, 'SetRelativeLocation'은 이미 그 자리에 있는 것으로 보고 값을 저장하지 않음
 *	  -> 숨은 마네킹이 바닥에 묻히고 발 IK가 발을 끌어올려, 보이는 캐릭터의 발이 공중에 뜸
 *	- 'UpdateComponentToWorld'			: 저장한 값으로 실제 위치를 바로 다시 계산 (이동 없이 앉기 복제만 도착한 다른 화면에서도 맞게)
 *	- 카메라는 캡슐 중심을 따라 한 번에 내려가므로 그만큼 되돌림 (이후 Tick에서 부드럽게 내려감)
 */
void ATPSPlayerCharacter::OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnStartCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);

	MatchCapsuleHeight();
}

void ATPSPlayerCharacter::OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnEndCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);

	MatchCapsuleHeight();
}

void ATPSPlayerCharacter::MatchCapsuleHeight()
{
	AnimSourceMesh->SetRelativeLocation_Direct(GetBaseTranslationOffset());
	AnimSourceMesh->UpdateComponentToWorld();

	UpdateCrouchCamera(0.f);
}

/**
 * 앉기 카메라 높이
 *	- 내려간 양(CurrentCrouchCameraDrop)을 목표(앉음 = CrouchCameraDrop, 서 있음 = 0)로 부드럽게 옮김
 *	- 'TargetOffset'	: 스프링암 시작점을 옮기는 값 (월드 기준), 캡슐 중심이 내려간 양은 되돌리고 위에서 구한 양만 내림
 *	  -> 캡슐 높이가 한 번에 바뀌어도 카메라는 튀지 않음
 */
void ATPSPlayerCharacter::UpdateCrouchCamera(float DeltaSeconds)
{
	CurrentCrouchCameraDrop = FMath::FInterpTo(CurrentCrouchCameraDrop, IsCrouched() ? CrouchCameraDrop : 0.f, DeltaSeconds, CrouchCameraInterpSpeed);

	const float StandHalfHeight = GetDefault<ACharacter>(GetClass())->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float CapsuleDrop		= StandHalfHeight - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();

	CameraBoom->TargetOffset.Z = CapsuleDrop - CurrentCrouchCameraDrop;
}

/**
 * 최고 속도 결정
 *	- 앉아 있는 동안 엔진은 MaxWalkSpeed 대신 MaxWalkSpeedCrouched를 씀
 */
void ATPSPlayerCharacter::UpdateMoveSpeed()
{
	float Speed = DefaultWalkSpeed;

	if		(IsADS())		   Speed = ADSWalkSpeed;
	else if (IsSprintActive()) Speed = SprintSpeed;

	GetCharacterMovement()->MaxWalkSpeed		 = Speed;
	GetCharacterMovement()->MaxWalkSpeedCrouched = IsADS() ? FMath::Min(ADSWalkSpeed, CrouchWalkSpeed) : CrouchWalkSpeed;
}

/**
 * 조준/사격 상태 갱신
 *	- 조준 = 조준 키 누름 && 현재 상태 규칙상 가능
 *	- 사격 = 무기의 사격 컴포넌트가 사격 자세를 원함(방아쇠 누름 + 탄 있음 / 보장한 발 / 사격 자세 유지) && 현재 상태 규칙상 가능
 *	- 사격이 불가능해지면(공중·상체 동작 등 높은 우선순위) 보장한 발과 사격 자세 유지를 취소
 *	  (방아쇠를 계속 누르고 있으면 착지 등으로 다시 가능해질 때 자동 복귀)
 *	- 방아쇠 당김·놓음은 입력(OnFirePressed·OnFireReleased)이 StartFire·StopFire로 무기의 사격 컴포넌트에 직접 전달
 *	- 바뀐게 없으면 아무것도 하지 않음 (서버 전송 절약)
 */
void ATPSPlayerCharacter::RefreshCombatState()
{
	ATPSWeapon* Weapon = GetWeapon();

	if (Weapon && !CanFireNow()) Weapon->GetFireComponent()->CancelFire();

	const ETPSAimStage WantStage = (bADSHeld && CanADSNow()) ? ETPSAimStage::ADS : ETPSAimStage::Hipfire;
	const bool		   bWantFire = Weapon && Weapon->GetFireComponent()->WantsFireStance() && CanFireNow();

	if (WantStage == AimStage && bWantFire == bIsFiring) return;

	SetCombatState(WantStage, bWantFire);
}

/**
 * 자동 재장전 (본인 화면에서만, Tick)
 *	- 조건: 동작 시작 가능 + 사격 상태 아님(사격 자세 유지 시간이 끝남) + 재장전 컴포넌트의 WantsAutoReload (쏠 탄이 없을 때 = 약실 빔·탄창 없음)
 *	- 재장전 중 취소(점프 등)는 여기서 재개하지 않음: 서버가 착지하는 순간 멈춘 위치부터 재개 (캐릭터 베이스 ResumeAction, 그때까지 조준·사격 불가)
 *	- 동작 시작 가능 여부는 수동 재장전(Reload)과 같은 판정 -> 달리기 중에도 재장전이 우선 (재장전 중에는 달리기가 양보)
 *	- 마지막 발 뒤 사격 자세 유지 동안은 기다림 (그 사이 다시 당기면 빈 격발)
 *	- 조건이 충족되는 순간에만 시도 (매 프레임 시도하면 서버 응답 전까지 요청이 반복됨)
 *	- 예: 마지막 발 뒤 자세 유지가 끝남, 줍기 등 다른 동작이 끝남, 탄약을 주움
 */
void ATPSPlayerCharacter::TryAutoReload()
{
	const ATPSWeapon* Weapon = GetWeapon();

	const bool bCanAutoReload = Weapon
		&& CanStartActionNow()
		&& !bIsFiring
		&& Weapon->GetReloadComponent()->WantsAutoReload();

	const bool bBecameAble = bCanAutoReload && !bCouldAutoReload;

	bCouldAutoReload = bCanAutoReload;

	if (bBecameAble) Reload();
}

/**
 * 몸 움직임 연출 감지 (본인 화면, Tick)
 *	- 달리기 자세 시작·끝: 달리기 키가 아니라 실제 달리기 자세(이동 상태 Sprinting) 기준 (총을 내리고 드는 순간)
 *	- 앉기·일어서기: 실제로 자세가 바뀐 순간 (천장에 막혀 못 일어서면 소리 없음)
 *	- 점프·착지는 캐릭터 베이스, 걸음은 캐릭터 FX (조준 진입·해제, 시점 회전은 행동이 아니라 소리 없음)
 */
void ATPSPlayerCharacter::UpdateMotionFX()
{
	const bool bSprintPose = GetMoveState() == ETPSMoveState::Sprinting;
	const bool bCrouchPose = IsCrouched();

	if (bSprintPose != bWasSprintPose || bCrouchPose != bWasCrouchPose) PlayMotionFX();

	bWasSprintPose = bSprintPose;
	bWasCrouchPose = bCrouchPose;
}

/**
 * 걸음마다 (캐릭터 FX의 걸음 감지가 알림, 모든 화면에서 불림)
 *	- 본인 화면에서만 판단 (숨소리는 내 화면 전용 보이스)
 *	- 실제 달리기 자세일 때 SprintBreathEverySteps 걸음마다 숨 한 번, 숨 번호 = 걸음 수 / 간격
 *	- 달리지 않는 걸음은 세지 않음 -> 다시 달리면 박자·순서가 이어짐
 */
void ATPSPlayerCharacter::HandleStep()
{
	if (!IsLocallyControlled())						return;
	if (GetMoveState() != ETPSMoveState::Sprinting) return;

	if (SprintStepCount % SprintBreathEverySteps == 0 && VoiceComponent) VoiceComponent->PlaySprintBreath(SprintStepCount / SprintBreathEverySteps);

	++SprintStepCount;
}

/**
 * 이동 입력 방향이 캐릭터 정면 기준인지 검사
 *	- 'GetCurrentAcceleration'	: 지금 들어온 이동 입력 방향 (서버도 클라이언트 이동 정보로 알고 있음)
 *	- 두 방향의 내적(Dot) = cos(사이 각), cos 값이 클 수록 각도가 작음
 */
bool ATPSPlayerCharacter::IsMovingForward() const
{
	const FVector InputDir = GetCharacterMovement()->GetCurrentAcceleration().GetSafeNormal2D();

	if (InputDir.IsNearlyZero()) return false;

	const float CosAngle = FVector::DotProduct(InputDir, GetActorForwardVector().GetSafeNormal2D());

	return CosAngle >= FMath::Cos(FMath::DegreesToRadians(SprintMaxAngle));
}

/**
 * 달릴 조건이 갖춰졌는지 (IsSprintActive, RefreshCrouch가 사용)
 *	- 조준/사격 키를 누르고 있으면 달리기가 양보 -> 키를 누르는 순간 Default 상태가 되어 규칙상 조준/사격 가능
 *	- 누름 상태는 본인 컴퓨터만 알고, 서버/다른 플레이어는 복제된 실제 상태(AimStage, bIsFiring)로 판정
 *	- 상체 동작(재장전 등) 중에는 달리지 않음 (동작이 달리기보다 우선)
 */
bool ATPSPlayerCharacter::WantsSprint() const
{
	const bool bCombatInput = bADSHeld || bFireHeld || IsADS() || bIsFiring;
	const bool bInAction	= GetActionState() != ETPSActionState::None;

	return bIsSprinting && !bCombatInput && !bInAction && IsMovingForward();
}

// 실제로 달리는 중인지 (UpdateMoveSpeed, GetMoveState가 사용): 달릴 조건 + 앉아 있지 않음
bool ATPSPlayerCharacter::IsSprintActive() const
{
	return WantsSprint() && !IsCrouched();
}

// 이동 상태 (우선순위: 공통 상태(공중) > 달리기 > 기본)
//	- 새 상태가 생기면 우선순위에 맞는 위치에 판정 한 줄을 추가
ETPSMoveState ATPSPlayerCharacter::GetMoveState() const
{
	const ETPSMoveState BaseState = Super::GetMoveState();

	if (BaseState != ETPSMoveState::Default) return BaseState;
	if (IsSprintActive())					 return ETPSMoveState::Sprinting;

	return ETPSMoveState::Default;
}

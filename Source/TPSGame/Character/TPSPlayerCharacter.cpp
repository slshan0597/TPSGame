// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/TPSPlayerCharacter.h"
#include "Inventory/TPSInventoryComponent.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Components/CapsuleComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputActionValue.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

ATPSPlayerCharacter::ATPSPlayerCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.f);		// 캐릭터 충돌 캡슐의 크기 (반지름: 42cm, 절반 높이: 96cm (전체 약 1.9m))

	// 컨트롤러 회전은 카메라에만 적용
	bUseControllerRotationPitch = false;	// 위/아래 기울기
	bUseControllerRotationYaw   = false;	// 좌/우 회전
	bUseControllerRotationRoll  = false;	// 옆으로 기울기

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();

	//MoveComp->bOrientRotationToMovement = true;							// 캐릭터가 움직이는 방향을 바라보도록 자동으로 회전

	// 캐릭터는 항상 카메라(컨트롤러) 방향을 바라보도록 설정 (배틀그라운드 방식)
	//	- 'bUseControllerDesiredRotation'	: 카메라 방향으로 'RotationRate' 속도로 따라서 회전 (즉시 고정보다 부드럽게 회전)
	//	- 회전 속도는 "BP의 Character Movement -> Rotation Rate(Z)"에서 조정
	MoveComp->bOrientRotationToMovement		= false;
	MoveComp->bUseControllerDesiredRotation = true;
	MoveComp->RotationRate					= FRotator(0.f, 900.f, 0.f);	// 회전 속도
	MoveComp->MaxWalkSpeed					= DefaultWalkSpeed;

	// CreateDefaultSubobject	: 생성자에서 컴포넌트를 만들 때 쓰는 언리얼 전용 함수
	// TEXT("CameraBoom")		: 블루프린트의 Component 패널에 표시될 이름
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));

	CameraBoom->SetupAttachment(RootComponent);						// 스프링암을 캐릭터의 루트 컴포넌트(캡슐)에 부착
	CameraBoom->TargetArmLength			= DefaultArmLength;
	CameraBoom->bUsePawnControlRotation = true;						// 마우스 방향(컨트롤러 회전)을 따라 회전
	CameraBoom->SocketOffset			= FVector(0.f, 60.f, 60.f);	// 스프링암 끝(카메라 위치, 오른쪽 어깨 너머 시점)
	CameraBoom->bEnableCameraLag		= true;						// 카메라 Follow 보간(캐릭터를 부드럽게 따라감)
	CameraBoom->CameraLagSpeed			= 20.f;						// 보간 속도

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));

	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);		// 카메라를 스프링 암의 끝부분(소켓)에 부착
	FollowCamera->bUsePawnControlRotation = false;
	FollowCamera->SetFieldOfView(DefaultFOV);

	InventoryComponent = CreateDefaultSubobject<UTPSInventoryComponent>(TEXT("InventoryComponent"));

	// 달리기 규칙: 조준/사격은 가능(누르면 달리기가 풀림), 달리는 동안 조준 자세는 끔
	FTPSActionRules SprintRules;

	SprintRules.bUseAimPose = false;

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
	DOREPLIFETIME_CONDITION(ATPSPlayerCharacter, bIsAiming,    COND_SkipOwner);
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

	EIC->BindAction(MoveAction,   ETriggerEvent::Triggered, this, &ATPSPlayerCharacter::Move);
	EIC->BindAction(LookAction,   ETriggerEvent::Triggered, this, &ATPSPlayerCharacter::Look);
	EIC->BindAction(JumpAction,   ETriggerEvent::Started,   this, &ACharacter::Jump);
	EIC->BindAction(JumpAction,   ETriggerEvent::Completed, this, &ACharacter::StopJumping);
	EIC->BindAction(AimAction,    ETriggerEvent::Started,   this, &ATPSPlayerCharacter::OnAimPressed);
	EIC->BindAction(AimAction,    ETriggerEvent::Completed, this, &ATPSPlayerCharacter::OnAimReleased);
	EIC->BindAction(FireAction,   ETriggerEvent::Started,	this, &ATPSPlayerCharacter::OnFirePressed);
	EIC->BindAction(FireAction,   ETriggerEvent::Completed, this, &ATPSPlayerCharacter::OnFireReleased);
	EIC->BindAction(ReloadAction, ETriggerEvent::Started,	this, &ATPSPlayerCharacter::OnReloadPressed);
	EIC->BindAction(SprintAction, ETriggerEvent::Started,   this, &ATPSPlayerCharacter::OnSprintPressed);
	EIC->BindAction(SprintAction, ETriggerEvent::Completed, this, &ATPSPlayerCharacter::OnSprintReleased);
}

void ATPSPlayerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 상태와 이동 방향에 따른 최고 속도(서버/클라이언트 모두 계산)
	UpdateMoveSpeed();

	if (!IsLocallyControlled()) return;

	// 상태가 바뀌면(점프/착지 등) 조준/사격 상태를 맞춤
	RefreshCombatState();

	// 조준 시 카메라 줌 보간 (본인 화면에서만)
	const float TargetArm = bIsAiming ? AimArmLength : DefaultArmLength;
	const float TargetFOV = bIsAiming ? AimFOV		 : DefaultFOV;

	// 현재 스프링암 길이 보간
	// 'FMath::FInterpTo(현재값, 목표값, 지난 시간, 속도)	: 보간 함수
	CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, TargetArm, DeltaSeconds, AimInterpSpeed);

	// 시야각 보간
	FollowCamera->SetFieldOfView(FMath::FInterpTo(FollowCamera->FieldOfView, TargetFOV, DeltaSeconds, AimInterpSpeed));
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
void ATPSPlayerCharacter::OnAimPressed()
{
	bAimHeld = true;

	RefreshCombatState();
}

void ATPSPlayerCharacter::OnAimReleased()
{
	bAimHeld = false;

	RefreshCombatState();
}

void ATPSPlayerCharacter::SetCombatState(bool bAiming, bool bFiring)
{
	bIsAiming = bAiming;
	bIsFiring = bFiring;

	UpdateRotationMode();

	// 이동 속도/회전 방식이 서버와 다르면 위치 보정으로 끊김이 생기므로 서버에도 적용
	// 'HasAuthority()'	: "이 컴퓨터가 서버인지" 묻는 함수
	// 클라이언트일 경우 서버에도 같은 상태로 전달
	if (!HasAuthority()) ServerSetCombatState(bAiming, bFiring);
}

// 클라이언트가 보낸 요청을 서버에서 실행하는 함수
// 구현에는 이름 뒤에 '_Implementation'을 붙이는 게 언리얼의 규칙
// 서버에서 해당 변수들이 바뀌면, 앞에서 등록한 복제 설정에 따라 다른 플레이어에게 자동으로 전송
void ATPSPlayerCharacter::ServerSetCombatState_Implementation(bool bAiming, bool bFiring)
{
	bIsAiming = bAiming;
	bIsFiring = bFiring;

	UpdateRotationMode();
}

// 다른 플레이어의 컴퓨터에서 조준 상태가 복제되어 도착했을 때 자동으로 호출되는 함수
// 헤더의 'ReplicatedUsing = OnRep_CombatState'가 해당 연결을 생성
void ATPSPlayerCharacter::OnRep_CombatState()
{
	UpdateRotationMode();
}

/**
 * 회전 방식과 속도 갱신
 *	- 기존 회전 방식(방향 입력에 따라 회전) -> 생성자에서 고정(항상 카메라 방향) 방식으로 변경
 *	- 속도는 'Tick'의 'UpdateMoveSpeed'에서 처리
 *	- 조준/사격 상태가 바뀌는 즉시 속도에 반영되도록 여기서도 호출
 */
void ATPSPlayerCharacter::UpdateRotationMode()
{
	//const bool bStrafe = bIsAiming || bIsFiring;

	////// 즉시 회전
	////bUseControllerRotationYaw = bStrafe;

	//// 조준/사격 중에는 카메라 방향으로 "회전 속도(RotationRate)에 맞춰" 부드럽게 회전
	//bUseControllerRotationYaw = false;

	//GetCharacterMovement()->bUseControllerDesiredRotation = bStrafe;

	//// 스트레이프 모드일 때는 캐릭터가 "카메라의 방향을 바라보고" A, D를 누르면 옆걸음으로 이동
	//// 평소에는 "반대로 이동하는 방향을 바라봄"
	//// 두 설정은 항상 반대 값이어야 함
	//GetCharacterMovement()->bOrientRotationToMovement = !bStrafe;
	//GetCharacterMovement()->MaxWalkSpeed = bIsAiming ? AimWalkSpeed : DefaultWalkSpeed;

	UpdateMoveSpeed();
}

/**
 * 사격/재장전
 */
void ATPSPlayerCharacter::OnFirePressed()
{
	bFireHeld = true;

	RefreshCombatState();
}

void ATPSPlayerCharacter::OnFireReleased()
{
	bFireHeld = false;

	RefreshCombatState();
}

void ATPSPlayerCharacter::OnReloadPressed()
{
	Reload();
}

/**
 * 달리기 입력
 *	- 조준과 같은 방식으로 로컬 적용 + 서버 전달
 */
void ATPSPlayerCharacter::OnSprintPressed()  { SetSprinting(true); }
void ATPSPlayerCharacter::OnSprintReleased() { SetSprinting(false); }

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
 * 최고 속도 결정
 */
void ATPSPlayerCharacter::UpdateMoveSpeed()
{
	float Speed = DefaultWalkSpeed;

	if		(bIsAiming)		   Speed = AimWalkSpeed;
	else if (IsSprintActive()) Speed = SprintSpeed;

	GetCharacterMovement()->MaxWalkSpeed = Speed;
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
 * 조준/사격 상태 갱신
 *	- 실제 상태 = 누름 상태 && 현재 상태 규칙상 가능
 *	- 점프하면 자동으로 조준 해제 + 사격 중지, 착지 후 버튼을 계속 누르고 있으면 자동 복귀
 *	- 바뀐게 없으면 아무것도 하지 않음 (서버 전송 절약)
 */
void ATPSPlayerCharacter::RefreshCombatState()
{
	const bool bWantAim  = bAimHeld  && CanAimNow();
	const bool bWantFire = bFireHeld && CanFireNow();

	if (bWantAim == bIsAiming && bWantFire == bIsFiring) return;

	const bool bFireChanged = (bWantFire != bIsFiring);

	SetCombatState(bWantAim, bWantFire);

	if (bFireChanged)
	{
		if (bWantFire) StartFire();
		else		   StopFire();
	}
}

// 실제로 달리는 중인지 (UpdateMoveSpeed와 같은 조건)
bool ATPSPlayerCharacter::IsSprintActive() const
{
	return bIsSprinting && !bIsAiming && !bIsFiring && IsMovingForward();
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
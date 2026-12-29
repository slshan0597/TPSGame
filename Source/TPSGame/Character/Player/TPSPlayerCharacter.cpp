// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Player/TPSPlayerCharacter.h"
#include "Character/TPSCharacterAimSyncComponent.h"
#include "Character/Movement/TPSCharacterMovementComponent.h"
#include "Character/Movement/TPSCharacterMoveStateComponent.h"
#include "Character/Movement/TPSCharacterParkourComponent.h"
#include "Character/Presentation/TPSCharacterFXComponent.h"
#include "Character/Presentation/TPSCharacterVoiceComponent.h"
#include "Inventory/TPSInventoryComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/TPSWeaponAimComponent.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Item/Weapon/Action/TPSWeaponReloadComponent.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputActionValue.h"
#include "Net/UnrealNetwork.h"

// 엔진 이동 컴포넌트를 슬라이딩이 있는 것으로 바꿈
ATPSPlayerCharacter::ATPSPlayerCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UTPSCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;

	GetCapsuleComponent()->InitCapsuleSize(34.f, 84.f);		// 캐릭터 충돌 캡슐의 크기 (반지름: 34cm, 절반 높이: 84cm (전체 약 1.7m))

	// 캐릭터 메시 배치: 캡슐 바닥에 발이 닿게 절반 높이만큼 내리고, 메시 정면(+Y)을 캐릭터 정면(+X)으로 돌림
	GetMesh()->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -84.f), FRotator(0.f, -90.f, 0.f));

	BaseEyeHeight	  = 68.f;	// 눈 높이 (캡슐 중심 기준, 카메라가 없을 때의 시점·복제 조준 시점을 받기 전 기준)
	CrouchedEyeHeight = 48.f;	// 앉았을 때 눈 높이 (줄어든 캡슐 중심 기준)

	// 캐릭터(캡슐)는 카메라 좌우 방향으로 즉시 회전 (사격·판정 기준)
	//	- 화면의 하체는 애님 인스턴스가 부드럽게 따라 돌림 (RootYawOffset), 상체는 부드러운 조준을 따라감 (AO)
	bUseControllerRotationPitch = false;	// 위/아래 기울기
	bUseControllerRotationYaw	= true;		// 좌/우 회전 (컨트롤러 Yaw를 그대로 적용)
	bUseControllerRotationRoll	= false;	// 옆으로 기울기

	// 이동 상태 (달리기·앉기·점프의 우선순위와 이동 속도, 달리기 의사를 복제)
	MoveStateComponent = CreateDefaultSubobject<UTPSCharacterMoveStateComponent>(TEXT("MoveStateComponent"));

	// 파쿠르 판정 (앞의 장애물을 재서 할 수 있는 동작을 찾음)
	ParkourComponent = CreateDefaultSubobject<UTPSCharacterParkourComponent>(TEXT("ParkourComponent"));

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();

	MoveComp->bOrientRotationToMovement		= false;	// 이동 방향으로 자동 회전 안 함
	MoveComp->bUseControllerDesiredRotation = false;	// 회전은 위의 컨트롤러 Yaw가 맡음
	MoveComp->MaxWalkSpeed					= MoveStateComponent->GetDefaultWalkSpeed();

	// 공중 조작: 공중에서 방향키로 붙는 가속도의 비율 (엔진 기본값 0.05는 거의 움직이지 않아, 제자리 점프로 옆 턱에 올라설 수 없음)
	MoveComp->AirControl = 0.35f;

	// 모서리: 캡슐의 둥근 옆면만 걸친 곳은 바닥으로 보지 않음 (절벽 끝에 매달리듯 서거나, 점프 높이보다 높은 곳에 올라서지 않게)
	MoveComp->PerchRadiusThreshold = 25.f;	// 캡슐 가장자리에서 제외할 거리 (반지름 34 - 25 = 중심에서 9cm 안에 닿아야 섬)
	MoveComp->PerchAdditionalHeight = 0.f;	// 걸어 올라가는 높이보다 깊은 턱에는 걸쳐 서지 않음 (엔진 기본값 40)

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

	// 달리기 규칙: 조준/사격 불가 (조준/사격 키를 누르면 달리기가 먼저 풀림 -> 이동 상태 컴포넌트의 IsSprintActive)
	FTPSActionRules SprintRules;

	SprintRules.bCanADS  = false;
	SprintRules.bCanFire = false;

	MoveStateRules.Add(ETPSMoveState::Sprinting, SprintRules);

	// 슬라이딩 규칙: 사격만 가능 (조준·재장전은 불가)
	FTPSActionRules SlideRules;

	SlideRules.bCanADS		   = false;
	SlideRules.bCanStartAction = false;

	MoveStateRules.Add(ETPSMoveState::Sliding, SlideRules);

	// 파쿠르 규칙: 모두 불가 (손과 몸을 다 쓰는 동작)
	FTPSActionRules ParkourRules;

	ParkourRules.bCanADS		    = false;
	ParkourRules.bCanFire			= false;
	ParkourRules.bCanStartAction    = false;
	ParkourRules.bCanSwitchFireMode = false;
	ParkourRules.bCanTurnBody		= false;

	MoveStateRules.Add(ETPSMoveState::Parkour, ParkourRules);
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

	// 달리기·앉기·점프는 이동 상태 컴포넌트가 직접 받음 (달리기를 누를 때만 정조준을 먼저 풂)
	UTPSCharacterMoveStateComponent* MoveState = MoveStateComponent.Get();

	EIC->BindAction(MoveAction,		ETriggerEvent::Triggered, this,		 &ATPSPlayerCharacter::Move);
	EIC->BindAction(LookAction,		ETriggerEvent::Triggered, this,		 &ATPSPlayerCharacter::Look);
	EIC->BindAction(JumpAction,		ETriggerEvent::Started,   MoveState, &UTPSCharacterMoveStateComponent::OnJumpPressed);
	EIC->BindAction(JumpAction,		ETriggerEvent::Completed, this,		 &ACharacter::StopJumping);
	EIC->BindAction(ADSAction,		ETriggerEvent::Started,   this,		 &ATPSPlayerCharacter::OnADSPressed);
	EIC->BindAction(ADSAction,		ETriggerEvent::Completed, this,		 &ATPSPlayerCharacter::OnADSReleased);
	EIC->BindAction(FireAction,		ETriggerEvent::Started,   this,		 &ATPSPlayerCharacter::OnFirePressed);
	EIC->BindAction(FireAction,		ETriggerEvent::Completed, this,		 &ATPSPlayerCharacter::OnFireReleased);
	EIC->BindAction(ReloadAction,	ETriggerEvent::Started,   this,		 &ATPSPlayerCharacter::OnReloadPressed);
	EIC->BindAction(SprintAction,	ETriggerEvent::Started,   this,		 &ATPSPlayerCharacter::OnSprintPressed);
	EIC->BindAction(SprintAction,	ETriggerEvent::Completed, MoveState, &UTPSCharacterMoveStateComponent::OnSprintReleased);
	EIC->BindAction(FireModeAction, ETriggerEvent::Started,   this,		 &ATPSPlayerCharacter::OnFireModePressed);
	EIC->BindAction(CrouchAction,	ETriggerEvent::Started,   MoveState, &UTPSCharacterMoveStateComponent::OnCrouchPressed);
	EIC->BindAction(CrouchAction,	ETriggerEvent::Completed, MoveState, &UTPSCharacterMoveStateComponent::OnCrouchReleased);
}

/**
 * 매 프레임 (순서 중요: 앞 단계의 결과를 뒤 단계가 씀)
 *	1. 모든 화면: 이동 속도, 앉기 카메라
 *	2. 조준 동기화: 서버는 기록·전송, 다른 화면은 받은 값을 따라감
 *	3. 본인 화면: 키 입력 의사를 현재 상태에 맞춤 (달리기·앉기 -> 무기 준비 -> 조준·사격 -> 자동 재장전)
 *	4. 본인 화면: 연출과 카메라
 */
void ATPSPlayerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 1. 상태와 이동 방향에 따른 최고 속도 (서버/클라이언트 모두 계산)
	MoveStateComponent->UpdateMoveSpeed(IsADS());

	// 앉기 카메라 높이 (서버도 계산: 원격 플레이어의 사격 검증이 서버의 카메라 위치를 씀)
	UpdateCrouchCamera(DeltaSeconds);

	// 2. 서버: 다른 화면에 보낼 조준 시점 (호스트 자신 포함)
	if (HasAuthority()) AimSyncComponent->UpdateReplicatedAimView();

	// 이 컴퓨터가 조종하지 않는 캐릭터는 여기까지
	if (!IsLocallyControlled())
	{
		if (HasAuthority())
		{
			// 서버의 원격 플레이어: 사격 검증 기록 (사격 가능 상태·준비 시간·조준 시점)
			AimSyncComponent->UpdateServerFireState(DeltaSeconds);

			// 조준 카메라 길이도 쏜 사람 화면과 같게 (등 뒤가 벽이면 스프링암 길이에 따라 조준선이 달라짐)
			UpdateADSCamera(DeltaSeconds);
		}
		else
		{
			// 클라이언트 화면의 다른 플레이어: 받은 조준 시점을 따라감
			AimSyncComponent->UpdateProxyAimView(DeltaSeconds);
		}

		return;
	}

	// 3. 달리기·앉기 의사와 현재 상태로 실제 달리기·앉기 요청을 맞춤 (착지·달리기 시작과 끝 포함)
	MoveStateComponent->RefreshMoveState(DeltaSeconds);

	// 무기 준비 시간 (사격 상태보다 먼저)
	UpdateWeaponReady(DeltaSeconds);

	// 상태가 바뀌면(점프/착지 등) 조준/사격 상태를 맞춤
	RefreshCombatState();

	// 자동 재장전 조건이 충족되는 순간 재장전
	TryAutoReload();

	// 4. 몸이 크게 움직이는 순간 (달리기 자세 시작·끝, 앉기·일어서기) -> 옷·장비·무기 흔들림 소리
	UpdateMotionFX();

	// 조준 카메라 (줌)
	UpdateADSCamera(DeltaSeconds);

	// 정조준 중 내 머리 숨기기
	UpdateHeadVisibility();

	// 슬라이딩 중 카메라 좌우 각도 제한
	UpdateViewLimit();

	// 파쿠르 판정 확인용 표시 (콘솔 TPS.Parkour.Debug 1일 때만)
	ParkourComponent->DrawDebug();
}

/**
 * 몸(캡슐)을 카메라 방향으로 돌림 (엔진이 매 프레임 호출, 본인·서버)
 *	- 몸 방향이 고정된 동작(규칙의 bCanTurnBody 끔) 중에는 돌리지 않음: 몸 방향은 그 동작이 정함 (파쿠르: 이동 컴포넌트가 장애물 쪽으로)
 *	- 끝난 뒤에는 그때의 각도 차이를 사격 준비 시간 동안 줄임 (한 번에 돌리면 상체가 튐, 다 돌았을 때 쏠 수 있게 됨)
 *	  각도와 상관없이 같은 시간 안에, 그동안 카메라가 움직여도 지금 카메라 방향에 도착함, 하체는 평소처럼 RootYawOffset이 늦게 따라가게 함
 */
void ATPSPlayerCharacter::FaceRotation(FRotator NewControlRotation, float DeltaTime)
{
	if (!CanTurnBody())
	{
		BodyYawOffset   = static_cast<float>(FRotator::NormalizeAxis(GetActorRotation().Yaw - NewControlRotation.Yaw));
		BodyTurnElapsed = DeltaTime;	// 이 프레임의 이동에서 끝날 수 있으므로 이 프레임부터 셈 (사격 준비 시간과 같은 순간에 끝남)

		return;
	}

	const float TurnTime = GetReadyTime();

	if (BodyTurnElapsed < TurnTime)
	{
		BodyTurnElapsed += DeltaTime;

		NewControlRotation.Yaw += BodyYawOffset * (1.f - FMath::SmoothStep(0.f, TurnTime, BodyTurnElapsed));
	}

	Super::FaceRotation(NewControlRotation, DeltaTime);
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
	DOREPLIFETIME_CONDITION(ATPSPlayerCharacter, AimStage, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ATPSPlayerCharacter, bIsFiring, COND_SkipOwner);
}


//======================================================================
// 입력 (이동·시점)
//======================================================================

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


//======================================================================
// 이동 상태 (달리기·앉기·점프 판단은 이동 상태 컴포넌트)
//======================================================================

// 이동 상태 (우선순위: 공통 상태(공중) > 파쿠르 > 슬라이딩 > 달리기 > 기본)
//	- 새 상태가 생기면 우선순위에 맞는 위치에 판정 한 줄을 추가
ETPSMoveState ATPSPlayerCharacter::GetMoveState() const
{
	const ETPSMoveState					  BaseState = Super::GetMoveState();
	const UTPSCharacterMovementComponent* MoveComp  = GetCharacterMovement<UTPSCharacterMovementComponent>();

	if (BaseState != ETPSMoveState::Default)  return BaseState;
	if (MoveComp->IsParkouring())			  return ETPSMoveState::Parkour;
	if (MoveComp->IsSliding())				  return ETPSMoveState::Sliding;
	if (MoveStateComponent->IsSprintActive()) return ETPSMoveState::Sprinting;

	return ETPSMoveState::Default;
}

/**
 * 점프 가능 조건 (엔진이 점프할 때 호출, 본인·서버)
 *	- 엔진 기본값 = 앉아 있지 않음 + 점프 가능 -> 앉아 있어도 일어설 자리가 있으면 가능
 */
bool ATPSPlayerCharacter::CanJumpInternal_Implementation() const
{
	return JumpIsAllowedInternal() && MoveStateComponent->CanStandUp();
}


//======================================================================
// 앉기 높이 맞춤 (캡슐 높이가 바뀐 순간 숨은 마네킹과 카메라)
//======================================================================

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


//======================================================================
// 조준·사격 상태 (키 입력 -> 규칙 확인 -> 적용 -> 서버 전달)
//======================================================================

/**
 * 조준 입력 처리
 *  - 누름 상태와 정조준 의사만 기록하고, 실제 조준 단계는 RefreshCombatState가 현재 규칙으로 결정
 *	- 누름: 바로 조준 시작 (짧게 누를지 기다리지 않음), 정조준 중이었으면 정조준을 끔
 *	- 뗌: ScopeTapTime 안에 떼면 정조준, 정조준을 끄려고 누른 것이면 다시 켜지 않음
 */
void ATPSPlayerCharacter::OnADSPressed()
{
	ScopeTapDeadline = bScopeWanted ? 0.f : static_cast<float>(GetWorld()->GetTimeSeconds()) + ScopeTapTime;
	bScopeWanted	 = false;
	bADSHeld		 = true;

	RefreshCombatState();
}

void ATPSPlayerCharacter::OnADSReleased()
{
	if (GetWorld()->GetTimeSeconds() <= ScopeTapDeadline) bScopeWanted = true;

	bADSHeld = false;

	RefreshCombatState();
}

/**
 * 달리기 입력
 *	- 조준 중에는 달리기가 양보하므로, 켜진 채 유지되는 정조준은 먼저 풀어야 달릴 수 있음 (나중에 누른 쪽이 우선)
 */
void ATPSPlayerCharacter::OnSprintPressed()
{
	bScopeWanted = false;

	RefreshCombatState();

	MoveStateComponent->OnSprintPressed();
}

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

/**
 * 조준/사격 상태 갱신
 *	- 조준 = 조준 키 누름 && 현재 상태 규칙상 가능 / 정조준 = 정조준 의사 && 현재 상태 규칙상 가능 (조준보다 우선)
 *	- 조준할 수 없게 되면(공중·슬라이딩·파쿠르·재장전·무기 없음 등) 정조준 의사를 버림 -> 다시 짧게 눌러야 정조준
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
	if (!CanADSNow())			 bScopeWanted = false;

	ETPSAimStage WantStage = ETPSAimStage::Hipfire;

	if (CanADSNow())
	{
		if		(bScopeWanted) WantStage = ETPSAimStage::Scope;
		else if (bADSHeld)	   WantStage = ETPSAimStage::ADS;
	}

	const bool bWantFire = Weapon && Weapon->GetFireComponent()->WantsFireStance() && CanFireNow();

	if (WantStage == AimStage && bWantFire == bIsFiring) return;

	SetCombatState(WantStage, bWantFire);
}

void ATPSPlayerCharacter::SetCombatState(ETPSAimStage NewAimStage, bool bFiring)
{
	// 사격 자세가 끝나는 순간 (사격 상태 켜짐 -> 꺼짐) -> 이어진 사격이 길었으면 사격 종료 보이스
	if (bIsFiring && !bFiring) OnFireStanceEnded();

	// 정조준에 들어가거나 나오는 순간 -> 시점이 옮겨 가는 동안 겨누던 곳을 유지
	//	- 조준할 수 없는 이동(점프·슬라이딩·파쿠르)으로 풀릴 때는 제외: 가까운 벽 앞에서 시점이 옆으로 크게 돌아감
	const bool bScopeChanged = IsScoped() != (NewAimStage == ETPSAimStage::Scope);

	if (bScopeChanged && GetCurrentRules().bCanADS) StartAimKeep();

	AimStage  = NewAimStage;
	bIsFiring = bFiring;

	// 이동 속도/회전 방식이 서버와 다르면 위치 보정으로 끊김이 생기므로 서버에도 적용
	// 'HasAuthority()'	: "이 컴퓨터가 서버인지" 묻는 함수
	// 클라이언트일 경우 서버에도 같은 상태로 전달 (속도는 양쪽 Tick의 이동 상태 컴포넌트 UpdateMoveSpeed가 반영)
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
 * 조준·사격 중인지 (이동 상태 컴포넌트의 WantsSprint가 사용, 켜져 있으면 달리기가 양보)
 *	- 누름 상태는 본인 컴퓨터만 알고, 서버/다른 플레이어는 복제된 실제 상태(AimStage, bIsFiring)로 판정
 */
bool ATPSPlayerCharacter::HasCombatInput() const
{
	return bADSHeld || bFireHeld || IsADS() || bIsFiring;
}


//======================================================================
// 재장전·사격 모드
//======================================================================

void ATPSPlayerCharacter::OnReloadPressed()
{
	Reload();
}

// 사격 모드 변경 (서버가 다음 모드로 바꾸고 복제, 레버·HUD·조정간 소리는 복제가 도착하면)
void ATPSPlayerCharacter::OnFireModePressed() { CycleFireMode(); }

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


//======================================================================
// 카메라
//======================================================================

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
 * 조준 카메라 (본인 화면 + 서버의 원격 플레이어, Tick)
 *	- 조준하면 스프링암 길이와 시야각을 줄임 (줌), 부드럽게 보간
 *	- 정조준이면 시점을 옮겨 갈 정도(ScopeAlpha)도 갱신, 실제로 옮기는 것은 CalcCamera
 *	- 서버도 계산하는 이유: 등 뒤가 벽이면 엔진이 카메라를 당기면서 옆·위로 벗어난 거리도 같은 비율로 줄임
 *	  -> 스프링암 길이가 다르면 조준선이 달라지므로, 사격 검증의 조준 시점이 쏜 사람 화면과 어긋남
 */
void ATPSPlayerCharacter::UpdateADSCamera(float DeltaSeconds)
{
	const float TargetArm = IsADS() ? ADSArmLength : DefaultArmLength;
	const float TargetFOV = IsADS() ? ADSFOV : DefaultFOV;

	// 현재 스프링암 길이 보간
	// 'FMath::FInterpTo(현재값, 목표값, 지난 시간, 속도)	: 보간 함수
	CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, TargetArm, DeltaSeconds, ADSInterpSpeed);

	// 시야각 보간
	FollowCamera->SetFieldOfView(FMath::FInterpTo(FollowCamera->FieldOfView, TargetFOV, DeltaSeconds, ADSInterpSpeed));

	// 정조준 시점 (ScopeBlendTime 동안 일정한 빠르기로, 조준기 소켓이 없는 무기는 어깨 너머 그대로)
	const ATPSWeapon* Weapon = GetWeapon();
	FVector			  SightLocation;

	const bool bUseSight = IsScoped() && Weapon && Weapon->GetSightLocation(SightLocation);

	ScopeAlpha = FMath::FInterpConstantTo(ScopeAlpha, bUseSight ? 1.f : 0.f, DeltaSeconds, 1.f / FMath::Max(ScopeBlendTime, KINDA_SMALL_NUMBER));
}

/**
 * 화면에 쓸 카메라 (엔진의 카메라 관리자가 애니메이션이 끝난 뒤 호출)
 *	- 평소: FollowCamera 그대로 (Super)
 *	- 정조준: 위치만 총의 조준기 뒤로 옮김, 방향은 그대로 마우스 방향 -> 반동은 화면이 아니라 총이 튀는 것으로 보임
 *	- 여기서 옮기는 이유: 총의 위치는 애니메이션이 끝나야 정해짐, 카메라 컴포넌트는 그보다 먼저 갱신되어 총과 한 프레임 어긋남
 *	- 'PerspectiveNearClipPlane'	: 이보다 가까운 것은 그리지 않음 (엔진 기본값 10cm는 눈앞의 총이 잘려 속이 보임), 매 프레임 기본값에서 시작하므로 되돌릴 필요 없음
 */
void ATPSPlayerCharacter::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
	Super::CalcCamera(DeltaTime, OutResult);

	if (ScopeAlpha > 0.f)
	{
		constexpr float ScopeNearClip = 1.f;

		GetCameraLocation(OutResult.Location);

		OutResult.PerspectiveNearClipPlane = ScopeNearClip;
	}

	if (!IsLocallyControlled()) return;

	KeepAimPoint(DeltaTime, OutResult);
	UpdateScopeEye(DeltaTime, OutResult);	// 겨누던 곳 계산에 들어가지 않게 그 뒤에
	UpdateScopeBlur(OutResult);
}

/**
 * 카메라 위치 (화면 = CalcCamera, 조준 시점 = 무기 조준 컴포넌트의 GetAimView)
 *	- 두 곳이 같은 위치를 써야 화면 가운데와 총이 겨누는 곳이 맞음, 서버도 같은 식으로 계산해 사격을 검증
 */
bool ATPSPlayerCharacter::GetCameraLocation(FVector& OutLocation) const
{
	const ATPSWeapon* Weapon = GetWeapon();
	FVector			  SightLocation;

	OutLocation = FollowCamera->GetComponentLocation();

	if (ScopeAlpha > 0.f && Weapon && Weapon->GetSightLocation(SightLocation))
	{
		OutLocation = FMath::Lerp(OutLocation, SightLocation, static_cast<double>(FMath::SmoothStep(0.f, 1.f, ScopeAlpha)));
	}

	return true;
}

/**
 * 겨누던 곳 유지 시작 (정조준에 들어가거나 나오는 순간, 조준 단계가 바뀌기 직전)
 *	- 지금 화면 가운데에 보이는 것까지의 거리를 기억
 *	- 시점이 다 옮겨 간 뒤에도 총 자세가 자리 잡을 때까지(SettleTime) 이어서 유지
 *	- 캐릭터 앞 MinDistance보다 가까우면 그 거리로 봄 (벽에 붙어 있을 때 시점이 크게 돌지 않게)
 */
void ATPSPlayerCharacter::StartAimKeep()
{
	const ATPSWeapon* Weapon = GetWeapon();

	if (!Weapon) return;

	constexpr float	 SettleTime  = 0.2f;
	constexpr double MinDistance = 100.0;	// 총구가 나와 있는 거리쯤 (이보다 가까운 것은 겨눌 수 없음)

	FVector ViewLocation;
	FVector ViewDirection;

	Weapon->GetAimComponent()->GetAimView(ViewLocation, ViewDirection);

	const double MinDepth = FVector::DotProduct(GetActorLocation() - ViewLocation, ViewDirection) + MinDistance;

	AimKeepDepth	= FMath::Max(static_cast<double>(Weapon->GetAimComponent()->GetViewDepth()), MinDepth);
	AimKeepTimeLeft = ScopeBlendTime + SettleTime;
}

/**
 * 겨누던 곳 유지 (본인 화면, 화면을 그리기 전마다)
 *	- 카메라가 어깨 너머와 조준기 뒤 사이를 옮겨 가면, 보는 방향이 같아도 화면 가운데가 다른 곳을 가리킴
 *	- 겨누던 곳 = 지금 보는 방향에서 지난 프레임의 카메라 자리로 본 화면 가운데 (그사이 움직인 마우스는 이미 들어 있음)
 *	- 새 카메라 자리에서도 그곳이 화면 가운데에 오는 방향을 구해 시점(컨트롤러 회전)을 돌림
 *	  카메라 자리(Offset)는 시점과 함께 도므로, 앞으로 뻗은 거리(Ahead)를 먼저 구한 뒤 상하 -> 좌우 순서로 구함
 *	- 바뀐 시점은 마우스로 돌린 것과 똑같이 서버로 전달됨
 */
void ATPSPlayerCharacter::KeepAimPoint(float DeltaTime, FMinimalViewInfo& InOutView)
{
	const FVector  Origin		= GetActorLocation();
	const FRotator ViewRotation = Controller->GetControlRotation();
	const FVector  Offset		= ViewRotation.UnrotateVector(InOutView.Location - Origin);

	if (AimKeepTimeLeft > 0.f)
	{
		AimKeepTimeLeft -= DeltaTime;

		const FVector ToPoint	   = ViewRotation.RotateVector(LastCameraOffset + FVector(AimKeepDepth, 0.0, 0.0));
		const double  AheadSquared = ToPoint.SizeSquared() - FMath::Square(Offset.Y) - FMath::Square(Offset.Z);

		// 겨누던 곳이 카메라보다 앞에 있을 때만
		if (AheadSquared > FMath::Square(FMath::Max(Offset.X, 0.0)))
		{
			const double Ahead = FMath::Sqrt(AheadSquared);
			const double Pitch = FMath::Asin(FMath::Clamp(ToPoint.Z / FMath::Sqrt(AheadSquared + FMath::Square(Offset.Z)), -1.0, 1.0)) - FMath::Atan2(Offset.Z, Ahead);
			const double Yaw   = FMath::Atan2(ToPoint.Y, ToPoint.X) - FMath::Atan2(Offset.Y, Ahead * FMath::Cos(Pitch) - Offset.Z * FMath::Sin(Pitch));

			const FRotator NewRotation = FRotator(FMath::RadiansToDegrees(Pitch), FMath::RadiansToDegrees(Yaw), 0.0);

			Controller->SetControlRotation(NewRotation);

			InOutView.Location = Origin + NewRotation.RotateVector(Offset);
			InOutView.Rotation = NewRotation;
			AimKeepDepth	   = Ahead - Offset.X;
		}
	}

	LastCameraOffset = Offset;
}

/**
 * 정조준에서 총이 움직여 보이게 함 (본인 화면, 화면을 그리기 전마다)
 *	- 카메라가 총에 붙어 있으면 총이 움직여도 화면의 총은 멈춰 보임 -> 눈의 자리를 총과 조금 다르게 둠
 *	- 좌우·위아래: 눈이 조준기 자리를 늦게 따라감, 멈추면 차이가 0이 되어 제자리로
 *	  자리는 발에서, 보는 방향 기준으로 잼 -> 이동한 거리와 앉을 때 바뀌는 캡슐 높이는 들어가지 않음
 *	  아주 조금만: 눈이 1mm 벗어나면 고리가 화면에서 약 17픽셀 움직여, 더 크면 가늠쇠가 고리에 가려짐
 *	- 앞뒤: 쏠 때 총구 튐에 비례해 총이 눈 쪽으로 밀려옴 (사격 애니메이션에는 뒤로 미는 동작이 거의 없음)
 *	  밀릴 때는 빠르게, 돌아올 때는 천천히 -> 연사 중에는 밀린 채로 유지되고 멈추면 돌아옴 (총구 튐은 발마다 0까지 돌아와, 그대로 쓰면 초당 10번 앞뒤로 오가 멀미가 남)
 *	  똑바로 오지 않고 ScopePushAngle 안에서 상하좌우로 떠다니며 밀려옴 (밀려온 거리 x 각도의 'Tan' = 비켜난 거리 -> 쏘지 않으면 0)
 *	- 'PerlinNoise1D'	: 튀지 않고 부드럽게 이어지는 무작위 값 (-1 ~ 1)
 *	- 'Tanh'	: 작은 값은 그대로, 커질수록 한계에 부드럽게 다가감 (한계에서 툭 멈추지 않게)
 *	- 화면만 옮김: 조준 계산과 서버 검증이 쓰는 GetCameraLocation에는 넣지 않음
 */
void ATPSPlayerCharacter::UpdateScopeEye(float DeltaTime, FMinimalViewInfo& InOutView)
{
	constexpr double MaxPush	 = 5.0;		// 앞뒤 한계 (cm)
	constexpr double MaxSide	 = 0.15;	// 좌우·위아래 한계 (cm)
	constexpr double PushSpeed   = 20.0;	// 밀려오는 빠르기
	constexpr double WanderSpeed = 1.5;		// 비켜나는 방향이 바뀌는 빠르기 (클수록 급함)
	constexpr double WanderGain  = 1.5;		// 노이즈가 대부분 작은 값이라 키움 (넘는 값은 원 안으로 자름)

	const ATPSWeapon* Weapon = GetWeapon();
	FVector			  SightLocation;

	if (!Weapon || !Weapon->GetSightLocation(SightLocation)) return;

	const FVector Sight = InOutView.Rotation.UnrotateVector(SightLocation - GetCharacterMovement()->GetActorFeetLocation());

	ScopeEye = FMath::Lerp(ScopeEye, Sight, 1.0 - FMath::Exp(-static_cast<double>(ScopeEyeFollowSpeed) * DeltaTime));

	const double Push	   = MaxPush * FMath::Tanh(FMath::Max(static_cast<double>(Weapon->GetFireComponent()->GetBarrelRise()), 0.0) * ScopeRecoilPush / MaxPush);
	const double PushRatio = Push > ScopePush ? PushSpeed : static_cast<double>(ScopePushReturnSpeed);

	ScopePush = FMath::Lerp(ScopePush, Push, 1.0 - FMath::Exp(-PushRatio * DeltaTime));

	// 밀려오며 비켜나는 방향 (크기 1인 원 안을 부드럽게 떠다님, 두 축은 노이즈의 서로 먼 곳을 읽어 따로 움직임)
	const float	  Time   = static_cast<float>(GetWorld()->GetTimeSeconds() * WanderSpeed);
	const FVector Wander = (FVector(0.0, FMath::PerlinNoise1D(Time), FMath::PerlinNoise1D(Time + 100.5f)) * WanderGain).GetClampedToMaxSize(1.0);

	const double  PushSide = ScopePush * FMath::Tan(FMath::DegreesToRadians(static_cast<double>(ScopePushAngle)));
	const FVector Side	   = (ScopeEye - Sight) * ScopeEyeSideScale + Wander * PushSide;
	const FVector Visible(
		ScopePush,
		MaxSide * FMath::Tanh(Side.Y / MaxSide),
		MaxSide * FMath::Tanh(Side.Z / MaxSide));

	InOutView.Location += InOutView.Rotation.RotateVector(Visible * ScopeAlpha);
}

/**
 * 정조준에서 눈앞의 가늠자·총몸을 흐리게 함 (본인 화면, 화면을 그리기 전마다)
 *	- 엔진의 피사계 심도: 초점 거리에서 벗어난 만큼 흐려짐 -> 거리에 따라 저절로 정해져 모델·머티리얼은 그대로
 *	- 초점 1.2m: 가늠쇠(약 60cm)와 먼 곳이 똑같이 조금만 흐려지는 거리 (가늠자의 약 1/9)
 *	- 'DepthOfFieldFocalDistance'	: 초점 거리 (cm, 엔진 기본값 0 = 끔), 매 프레임 기본값에서 시작하므로 되돌릴 필요 없음
 *	- 'DepthOfFieldFstop'			: 조리개 (작을수록 많이 흐림), 흐림이 세기에 비례하도록 나눔
 *	- 엔진의 후처리 품질이 Low면 꺼지고, 낮을수록 최대 흐림이 작아짐
 */
void ATPSPlayerCharacter::UpdateScopeBlur(FMinimalViewInfo& InOutView) const
{
	constexpr float FocalDistance = 120.f;	// 초점 거리 (cm)
	constexpr float BaseFstop	  = 15.f;	// 세기 1의 조리개

	const float Strength = ScopeBlurStrength * ScopeAlpha;

	if (Strength <= KINDA_SMALL_NUMBER) return;

	FPostProcessSettings& Settings = InOutView.PostProcessSettings;

	Settings.bOverride_DepthOfFieldFocalDistance = true;
	Settings.DepthOfFieldFocalDistance			 = FocalDistance;
	Settings.bOverride_DepthOfFieldFstop		 = true;
	Settings.DepthOfFieldFstop					 = BaseFstop / Strength;
}

/**
 * 정조준 중 내 머리 숨기기 (본인 화면, Tick)
 *	- 카메라가 얼굴 앞에 있어 머리카락이 화면을 가림 -> 시점을 절반 넘게 옮겨 간 동안 머리 뼈를 숨김 (바뀔 때만 적용)
 *	- 'HideBoneByName'	: 이 뼈와 그 아래 뼈를 그리지 않음 (다른 화면은 각자의 메시라 그대로, 서버는 숨긴 뼈도 계속 계산하므로 피격 판정도 그대로)
 */
void ATPSPlayerCharacter::UpdateHeadVisibility()
{
	const bool bHide = ScopeAlpha > 0.5f;

	if (GetMesh()->IsBoneHiddenByName(HeadBoneName) == bHide) return;

	if (bHide) GetMesh()->HideBoneByName(HeadBoneName, PBO_None);
	else	   GetMesh()->UnHideBoneByName(HeadBoneName);
}

/**
 * 슬라이딩 중 카메라 좌우 각도 제한 (본인 화면, Tick)
 *	- 미끄러지는 방향 기준 좌우 MaxViewYaw까지 (상체가 카메라를 따라 돌아갈 수 있는 범위)
 *	- 엔진의 카메라 관리자가 마우스 회전을 이 범위 안으로 자름, 그 외에는 엔진 기본값(제한 없음)으로 되돌림
 */
void ATPSPlayerCharacter::UpdateViewLimit()
{
	const APlayerController* PC			   = Cast<APlayerController>(GetController());
	APlayerCameraManager*	 CameraManager = PC ? PC->PlayerCameraManager.Get() : nullptr;

	if (!CameraManager) return;

	const UTPSCharacterMovementComponent* MoveComp = GetCharacterMovement<UTPSCharacterMovementComponent>();
	const APlayerCameraManager*			  Defaults = GetDefault<APlayerCameraManager>(CameraManager->GetClass());

	const bool	bSliding = MoveComp->IsSliding();
	const float	SlideYaw = MoveComp->GetSlideYaw();

	CameraManager->ViewYawMin = bSliding ? SlideYaw - MaxViewYaw : Defaults->ViewYawMin;
	CameraManager->ViewYawMax = bSliding ? SlideYaw + MaxViewYaw : Defaults->ViewYawMax;
}


//======================================================================
// 연출 (몸 움직임 소리, 달리기 숨소리)
//======================================================================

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
 * 몸 움직임 연출 감지 (본인 화면, Tick)
 *	- 달리기 자세 시작·끝: 달리기 키가 아니라 실제 달리기 자세(이동 상태 Sprinting) 기준 (총을 내리고 드는 순간)
 *	- 앉기·일어서기	: 실제로 자세가 바뀐 순간 (천장에 막혀 못 일어서면 소리 없음)
 *	- 슬라이딩 시작		: 보이스 (미끄러지는 소리는 남에게도 들려야 해서 모든 화면에서 도는 캐릭터 FX가 맡음)
 *	- 파쿠르			: 시작할 때 몸 움직임, 보이스는 낮은 파쿠르면 시작할 때, 높은 파쿠르면 손이 턱에 닿아 밀어 올릴 때 (직전의 점프 보이스와 겹치지 않게)
 *	- 점프·착지는 캐릭터 베이스, 걸음과 손 짚는 소리는 캐릭터 FX (조준 진입·해제, 시점 회전은 행동이 아니라 소리 없음)
 */
void ATPSPlayerCharacter::UpdateMotionFX()
{
	const UTPSCharacterMovementComponent* MoveComp = GetCharacterMovement<UTPSCharacterMovementComponent>();
	const FTPSParkourClip* ParkourClip = MoveComp->GetParkourClip();

	const bool bSprintPose	 = GetMoveState() == ETPSMoveState::Sprinting;
	const bool bSlidePose	 = GetMoveState() == ETPSMoveState::Sliding;
	const bool bCrouchPose	 = IsCrouched();
	const bool bParkourPose  = GetMoveState() == ETPSMoveState::Parkour;
	const bool bParkourVoice = bParkourPose && ParkourClip && (!MoveComp->GetParkour().bInAir || MoveComp->GetParkourTime() >= ParkourClip->HandStartTime);
	const bool bParkourStart = bParkourPose && !bWasParkourPose;

	if (bSprintPose != bWasSprintPose || bCrouchPose != bWasCrouchPose || bParkourStart) PlayMotionFX();

	if (bSlidePose && !bWasSlidePose && VoiceComponent)		  VoiceComponent->PlaySlide();
	if (bParkourVoice && !bWasParkourVoice && VoiceComponent) VoiceComponent->PlayParkour(MoveComp->GetParkour());

	bWasSprintPose	 = bSprintPose;
	bWasSlidePose	 = bSlidePose;
	bWasCrouchPose	 = bCrouchPose;
	bWasParkourPose  = bParkourPose;
	bWasParkourVoice = bParkourVoice;
}

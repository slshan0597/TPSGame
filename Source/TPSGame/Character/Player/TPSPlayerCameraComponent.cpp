// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Player/TPSPlayerCameraComponent.h"
#include "Character/Movement/TPSCharacterMovementComponent.h"
#include "Character/Player/TPSPlayerCharacter.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/TPSWeaponAimComponent.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/CapsuleComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"

UTPSPlayerCameraComponent::UTPSPlayerCameraComponent()
{
	// 캐릭터의 Tick이 순서에 맞춰 부름 (컴포넌트 Tick 없음)
	PrimaryComponentTick.bCanEverTick = false;
}

ATPSPlayerCharacter* UTPSPlayerCameraComponent::GetOwnerPlayer() const
{
	return Cast<ATPSPlayerCharacter>(GetOwner());
}


//======================================================================
// 1. 어깨 너머 카메라 (앉기 높이, 조준 줌, 좌우 각도 제한)
//======================================================================

/**
 * 앉기 카메라 높이
 *	- 내려간 양(CurrentCrouchCameraDrop)을 목표(앉음 = CrouchCameraDrop, 서 있음 = 0)로 부드럽게 옮김
 *	- 'TargetOffset'	: 스프링암 시작점을 옮기는 값 (월드 기준), 캡슐 중심이 내려간 양은 되돌리고 위에서 구한 양만 내림
 *	  -> 캡슐 높이가 한 번에 바뀌어도 카메라는 튀지 않음
 */
void UTPSPlayerCameraComponent::UpdateCrouchCamera(float DeltaSeconds)
{
	const ATPSPlayerCharacter* Player = GetOwnerPlayer();

	CurrentCrouchCameraDrop = FMath::FInterpTo(CurrentCrouchCameraDrop, Player->IsCrouched() ? CrouchCameraDrop : 0.f, DeltaSeconds, CrouchCameraInterpSpeed);

	const float StandHalfHeight = GetDefault<ACharacter>(Player->GetClass())->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float CapsuleDrop		= StandHalfHeight - Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();

	Player->GetCameraBoom()->TargetOffset.Z = CapsuleDrop - CurrentCrouchCameraDrop;
}

/**
 * 조준 카메라 (본인 화면 + 서버의 원격 플레이어, Tick)
 *	- 조준하면 스프링암 길이와 시야각을 줄임 (줌), 부드럽게 보간, 비무장은 시야각을 줄이지 않음
 *	- 정조준이면 시점을 옮겨 갈 정도(ScopeAlpha)도 갱신, 실제로 옮기는 것은 CalcView
 *	- 서버도 계산하는 이유: 등 뒤가 벽이면 엔진이 카메라를 당기면서 옆·위로 벗어난 거리도 같은 비율로 줄임
 *	  -> 스프링암 길이가 다르면 조준선이 달라지므로, 사격 검증의 조준 시점이 쏜 사람 화면과 어긋남
 */
void UTPSPlayerCameraComponent::UpdateADSCamera(float DeltaSeconds)
{
	const ATPSPlayerCharacter* Player		= GetOwnerPlayer();
	USpringArmComponent*	   CameraBoom	= Player->GetCameraBoom();
	UCameraComponent*		   FollowCamera = Player->GetFollowCamera();

	const float TargetArm = Player->IsADS() ? ADSArmLength : DefaultArmLength;
	const float TargetFOV = (Player->IsADS() && Player->IsArmed()) ? ADSFOV : DefaultFOV;

	// 현재 스프링암 길이 보간
	// 'FMath::FInterpTo(현재값, 목표값, 지난 시간, 속도)	: 보간 함수
	CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, TargetArm, DeltaSeconds, ADSInterpSpeed);

	// 시야각 보간
	FollowCamera->SetFieldOfView(FMath::FInterpTo(FollowCamera->FieldOfView, TargetFOV, DeltaSeconds, ADSInterpSpeed));

	// 정조준 시점 (ScopeBlendTime 동안 일정한 빠르기로, 조준기 소켓이 없는 무기는 어깨 너머 그대로)
	FVector ScopeLocation;

	const bool bUseScope = Player->IsScoped() && GetScopeLocation(ScopeLocation);

	ScopeAlpha = FMath::FInterpConstantTo(ScopeAlpha, bUseScope ? 1.f : 0.f, DeltaSeconds, 1.f / FMath::Max(ScopeBlendTime, KINDA_SMALL_NUMBER));
}

/**
 * 슬라이딩 중 카메라 좌우 각도 제한 (본인 화면, Tick)
 *	- 미끄러지는 방향 기준 좌우 MaxViewYaw까지 (상체가 카메라를 따라 돌아갈 수 있는 범위)
 *	- 엔진의 카메라 관리자가 마우스 회전을 이 범위 안으로 자름, 그 외에는 엔진 기본값(제한 없음)으로 되돌림
 */
void UTPSPlayerCameraComponent::UpdateViewLimit()
{
	const ATPSPlayerCharacter* Player		 = GetOwnerPlayer();
	const APlayerController*   PC			 = Cast<APlayerController>(Player->GetController());
	APlayerCameraManager*	   CameraManager = PC ? PC->PlayerCameraManager.Get() : nullptr;

	if (!CameraManager) return;

	const UTPSCharacterMovementComponent* MoveComp = Player->GetCharacterMovement<UTPSCharacterMovementComponent>();
	const APlayerCameraManager*			  Defaults = GetDefault<APlayerCameraManager>(CameraManager->GetClass());

	const bool	bSliding = MoveComp->IsSliding();
	const float	SlideYaw = MoveComp->GetSlideYaw();

	CameraManager->ViewYawMin = bSliding ? SlideYaw - MaxViewYaw : Defaults->ViewYawMin;
	CameraManager->ViewYawMax = bSliding ? SlideYaw + MaxViewYaw : Defaults->ViewYawMax;
}


//======================================================================
// 2. 화면과 조준에 쓰는 카메라 위치
//======================================================================

/**
 * 화면에 쓸 카메라 (캐릭터의 CalcCamera가 호출: 엔진의 카메라 관리자가 애니메이션이 끝난 뒤 부름)
 *	- 평소: 받은 값(FollowCamera) 그대로
 *	- 정조준: 위치만 총의 조준기 뒤(비무장은 눈의 자리)로 옮김, 방향은 그대로 마우스 방향 -> 반동은 화면이 아니라 총이 튀는 것으로 보임
 *	- 여기서 옮기는 이유: 총과 눈의 위치는 애니메이션이 끝나야 정해짐, 카메라 컴포넌트는 그보다 먼저 갱신되어 한 프레임 어긋남
 *	- 'PerspectiveNearClipPlane'	: 이보다 가까운 것은 그리지 않음 (엔진 기본값 10cm는 눈앞의 총이 잘려 속이 보임), 매 프레임 기본값에서 시작하므로 되돌릴 필요 없음
 */
void UTPSPlayerCameraComponent::CalcView(float DeltaTime, FMinimalViewInfo& InOutView)
{
	const ATPSPlayerCharacter* Player = GetOwnerPlayer();

	UpdateHeadBob(DeltaTime);

	if (ScopeAlpha > 0.f)
	{
		constexpr float ScopeNearClip = 1.f;

		GetCameraLocation(InOutView.Location);

		InOutView.PerspectiveNearClipPlane = ScopeNearClip;
	}

	if (!Player->IsLocallyControlled()) return;

	UpdateShadowPose();
	KeepAimPoint(DeltaTime, InOutView);
	UpdateScopeEye(DeltaTime, InOutView);	// 겨누던 곳 계산에 들어가지 않게 그 뒤에
	UpdateScopeBlur(InOutView);
	UpdateFreeLook(InOutView);				// 위 계산은 모두 원래 시점 기준이라 마지막에
}

/**
 * 카메라 위치 (화면 = CalcView, 조준 시점 = 무기 조준 컴포넌트의 GetAimView)
 *	- 두 곳이 같은 위치를 써야 화면 가운데와 총이 겨누는 곳이 맞음, 서버도 같은 식으로 계산해 사격을 검증
 */
void UTPSPlayerCameraComponent::GetCameraLocation(FVector& OutLocation) const
{
	FVector ScopeLocation;

	OutLocation = GetOwnerPlayer()->GetFollowCamera()->GetComponentLocation();

	if (ScopeAlpha > 0.f && GetScopeLocation(ScopeLocation))
	{
		OutLocation = FMath::Lerp(OutLocation, ScopeLocation, static_cast<double>(FMath::SmoothStep(0.f, 1.f, ScopeAlpha)));
	}
}

/**
 * 정조준 시점의 위치
 *	- 무장	: 총의 조준기 뒤
 *	- 비무장	: 목 뼈에서 눈까지 (EyeOffset, 보는 방향과 함께 돎), 걸을 때의 흔들림은 UpdateHeadBob이 구한 만큼 뺌
 */
bool UTPSPlayerCameraComponent::GetScopeLocation(FVector& OutLocation) const
{
	const ATPSPlayerCharacter* Player = GetOwnerPlayer();

	if (const ATPSWeapon* Weapon = Player->GetWeapon()) return Weapon->GetSightLocation(OutLocation);

	OutLocation = Player->GetCharacterMovement()->GetActorFeetLocation()
		+ Player->GetActorRotation().RotateVector(GetNeckOffset() - HeadBobCut)
		+ Player->GetControlRotation().RotateVector(EyeOffset);

	return true;
}

// 머리 뼈 대신 목 뼈(머리의 부모): 정조준 중에는 머리 뼈를 숨기는데, 엔진은 숨긴 뼈의 위치를 계산하지 않음
FVector UTPSPlayerCameraComponent::GetNeckOffset() const
{
	const ATPSPlayerCharacter*    Player = GetOwnerPlayer();
	const USkeletalMeshComponent* Mesh   = Player->GetMesh();

	return Player->GetActorRotation().UnrotateVector(Mesh->GetSocketLocation(Mesh->GetParentBone(HeadBoneName)) - Player->GetCharacterMovement()->GetActorFeetLocation());
}

/**
 * 비무장 정조준에서 걸을 때의 머리 흔들림 줄이기 (화면을 그리기 전마다)
 *	- 걸으면 머리가 걸음마다 약 8cm 오르내려, 눈을 그대로 붙이면 멀미가 남
 *	- 평소 자리(NeckRest)가 목을 천천히 따라감 -> 거기서 벗어난 만큼이 흔들림, 그중 HeadBobScale만큼만 남기고 뺌
 *	- 'Tanh'	: 흔들림 같은 작은 움직임은 대부분 빼고, 앉기 같은 큰 움직임은 MaxBob까지만 뺌 -> 카메라가 몸을 늦게 따라가지 않음
 *	- 정조준이 아니면 흔들림 0에서 다시 시작
 */
void UTPSPlayerCameraComponent::UpdateHeadBob(float DeltaTime)
{
	constexpr double RestFollowSpeed = 2.0;		// 평소 자리가 목을 따라가는 빠르기 (걸음보다 느리게)
	constexpr double MaxBob			 = 10.0;	// 흔들림으로 보는 한계 (cm)

	const FVector Neck = GetNeckOffset();

	NeckRest = ScopeAlpha > 0.f ? FMath::Lerp(NeckRest, Neck, 1.0 - FMath::Exp(-RestFollowSpeed * DeltaTime)) : Neck;

	const FVector Bob = Neck - NeckRest;

	HeadBobCut = Bob.GetSafeNormal() * (MaxBob * FMath::Tanh(Bob.Size() / MaxBob) * (1.0 - HeadBobScale));
}


//======================================================================
// 3. 정조준: 겨누던 곳 유지
//======================================================================

/**
 * 겨누던 곳 유지 시작 (정조준에 들어가거나 나오는 순간, 조준 단계가 바뀌기 직전)
 *	- 지금 화면 가운데에 보이는 것까지의 거리를 기억
 *	- 시점이 다 옮겨 간 뒤에도 총 자세가 자리 잡을 때까지(SettleTime) 이어서 유지
 *	- 캐릭터 앞 MinDistance보다 가까우면 그 거리로 봄 (벽에 붙어 있을 때 시점이 크게 돌지 않게)
 */
void UTPSPlayerCameraComponent::StartAimKeep()
{
	const ATPSPlayerCharacter* Player = GetOwnerPlayer();
	const ATPSWeapon*		   Weapon = Player->GetWeapon();

	if (!Weapon) return;

	constexpr float	 SettleTime  = 0.2f;
	constexpr double MinDistance = 100.0;	// 총구가 나와 있는 거리쯤 (이보다 가까운 것은 겨눌 수 없음)

	FVector ViewLocation;
	FVector ViewDirection;

	Weapon->GetAimComponent()->GetAimView(ViewLocation, ViewDirection);

	const double MinDepth = FVector::DotProduct(Player->GetActorLocation() - ViewLocation, ViewDirection) + MinDistance;

	AimKeepDepth    = FMath::Max(static_cast<double>(Weapon->GetAimComponent()->GetViewDepth()), MinDepth);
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
void UTPSPlayerCameraComponent::KeepAimPoint(float DeltaTime, FMinimalViewInfo& InOutView)
{
	const ATPSPlayerCharacter* Player	  = GetOwnerPlayer();
	AController*			   Controller = Player->GetController();

	const FVector  Origin		= Player->GetActorLocation();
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


//======================================================================
// 4. 정조준: 화면 표현 (총의 움직임, 흐림, 머리 숨기기)
//======================================================================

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
void UTPSPlayerCameraComponent::UpdateScopeEye(float DeltaTime, FMinimalViewInfo& InOutView)
{
	const ATPSPlayerCharacter* Player = GetOwnerPlayer();

	constexpr double MaxPush	 = 5.0;		// 앞뒤 한계 (cm)
	constexpr double MaxSide	 = 0.15;	// 좌우·위아래 한계 (cm)
	constexpr double PushSpeed   = 20.0;	// 밀려오는 빠르기
	constexpr double WanderSpeed = 1.5;		// 비켜나는 방향이 바뀌는 빠르기 (클수록 급함)
	constexpr double WanderGain  = 1.5;		// 노이즈가 대부분 작은 값이라 키움 (넘는 값은 원 안으로 자름)

	const ATPSWeapon* Weapon = Player->GetWeapon();
	FVector			  SightLocation;

	if (!Weapon || !Weapon->GetSightLocation(SightLocation)) return;

	const FVector Sight = InOutView.Rotation.UnrotateVector(SightLocation - Player->GetCharacterMovement()->GetActorFeetLocation());

	ScopeEye = FMath::Lerp(ScopeEye, Sight, 1.0 - FMath::Exp(-static_cast<double>(ScopeEyeFollowSpeed) * DeltaTime));

	const double Push	   = MaxPush * FMath::Tanh(FMath::Max(static_cast<double>(Weapon->GetFireComponent()->GetBarrelRise()), 0.0) * ScopeRecoilPush / MaxPush);
	const double PushRatio = Push > ScopePush ? PushSpeed : static_cast<double>(ScopePushReturnSpeed);

	ScopePush = FMath::Lerp(ScopePush, Push, 1.0 - FMath::Exp(-PushRatio * DeltaTime));

	// 밀려오며 비켜나는 방향 (크기 1인 원 안을 부드럽게 떠다님, 두 축은 노이즈의 서로 먼 곳을 읽어 따로 움직임)
	const float	  Time	 = static_cast<float>(GetWorld()->GetTimeSeconds() * WanderSpeed);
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
void UTPSPlayerCameraComponent::UpdateScopeBlur(FMinimalViewInfo& InOutView) const
{
	constexpr float FocalDistance = 120.f;	// 초점 거리 (cm)
	constexpr float BaseFstop	  = 15.f;	// 세기 1의 조리개

	const float Strength = ScopeBlurStrength * ScopeAlpha;

	// 비무장은 눈앞에 총이 없으므로 끔
	if (Strength <= KINDA_SMALL_NUMBER || !GetOwnerPlayer()->IsArmed()) return;

	FPostProcessSettings& Settings = InOutView.PostProcessSettings;

	Settings.bOverride_DepthOfFieldFocalDistance = true;
	Settings.DepthOfFieldFocalDistance			 = FocalDistance;
	Settings.bOverride_DepthOfFieldFstop		 = true;
	Settings.DepthOfFieldFstop					 = BaseFstop / Strength;
}

/**
 * 정조준 중 내 머리 숨기기 (본인 화면, Tick)
 *	- 카메라가 얼굴 앞에 있어 머리카락이 화면을 가림 -> 시점을 절반 넘게 옮겨 간 동안 머리 뼈를 숨김 (바뀔 때만 적용)
 *	- 'HideBoneByName'		: 이 뼈와 그 아래 뼈를 그리지 않음 (다른 화면은 각자의 메시라 그대로, 서버는 숨긴 뼈도 계속 계산하므로 피격 판정도 그대로)
 *	- 숨긴 뼈는 그림자에서도 사라짐 -> 그동안 그림자용 메시가 머리까지 있는 그림자를 만듦
 *	- 'SetCastHiddenShadow'	: 화면에 그리지 않는 메시도 그림자를 만들게 함
 */
void UTPSPlayerCameraComponent::UpdateHeadVisibility()
{
	USkeletalMeshComponent* Mesh  = GetOwnerPlayer()->GetMesh();
	const bool				bHide = ScopeAlpha > 0.5f;

	if (Mesh->IsBoneHiddenByName(HeadBoneName) == bHide) return;

	if (!ShadowMesh) CreateShadowMesh();

	if (bHide) Mesh->HideBoneByName(HeadBoneName, PBO_None);
	else	   Mesh->UnHideBoneByName(HeadBoneName);

	ShadowMesh->SetCastHiddenShadow(bHide);
}

/**
 * 그림자용 메시 만들기 (본인 화면에서 처음 정조준할 때 한 번)
 *	- 내 몸과 같은 메시를 같은 자리에 붙이고 화면에는 그리지 않음
 *	- 'UPoseableMeshComponent'	: 다른 메시의 자세를 복사해 쓰는 메시 (자세를 따라가기만 하는 Leader Pose는 뼈 숨김까지 따라가 머리가 같이 사라짐)
 *	- 'AlwaysTickPoseAndRefreshBones'	: 숨긴 머리 뼈도 계속 계산하게 함 (클라이언트는 숨긴 뼈의 계산을 멈춰 복사할 머리 자세가 굳음)
 */
void UTPSPlayerCameraComponent::CreateShadowMesh()
{
	USkeletalMeshComponent* Mesh = GetOwnerPlayer()->GetMesh();

	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	ShadowMesh = NewObject<UPoseableMeshComponent>(GetOwner(), TEXT("ScopeShadowMesh"));

	ShadowMesh->PrimaryComponentTick.bCanEverTick = false;	// 자세는 UpdateShadowPose가 복사
	ShadowMesh->SetupAttachment(Mesh);
	ShadowMesh->SetSkinnedAssetAndUpdate(Mesh->GetSkeletalMeshAsset());
	ShadowMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ShadowMesh->SetHiddenInGame(true);
	ShadowMesh->RegisterComponent();
}

// 그림자용 메시에 내 몸의 자세 복사 (정조준 중, 애니메이션이 끝난 뒤라 이번 프레임의 자세)
void UTPSPlayerCameraComponent::UpdateShadowPose()
{
	if (!ShadowMesh || !ShadowMesh->bCastHiddenShadow) return;

	ShadowMesh->CopyPoseFromSkeletalComponent(GetOwnerPlayer()->GetMesh());
	ShadowMesh->RefreshBoneTransforms(nullptr);
}


//======================================================================
// 5. 프리룩 (몸과 조준은 그대로 두고 카메라만 회전)
//======================================================================

void UTPSPlayerCameraComponent::StartFreeLook()
{
	bFreeLook		 = true;
	FreeLookBase	 = GetOwnerPlayer()->GetControlRotation().GetNormalized();	// 컨트롤러의 상하 각은 0~360도라 -180~180도로
	FreeLookRotation = FRotator::ZeroRotator;
}

void UTPSPlayerCameraComponent::AddFreeLook(const FRotator& Delta)
{
	FreeLookRotation.Pitch += Delta.Pitch;
	FreeLookRotation.Yaw	= FRotator::NormalizeAxis(FreeLookRotation.Yaw + Delta.Yaw);
}

/**
 * 프리룩 화면 (본인 화면, 화면을 그리기 전마다)
 *	- 화면만 돌림: 시점(컨트롤러 회전)과 스프링암은 그대로 -> 몸·이동·조준점·서버 사격 검증·다른 화면이 바뀌지 않음
 *	- 자리: 스프링암과 같은 식 (시작점은 그대로, 팔 길이와 어깨 쪽으로 벗어난 거리만 돌린 방향으로)
 *	  'GetUnfixedCameraPosition' : 벽에 당겨지기 전의 스프링암 끝 (캐릭터를 늦게 따라오는 거리가 이미 들어 있음)
 *	- 벽: 스프링암이 재는 벽은 원래 방향이므로, 돌린 자리까지 같은 크기·채널로 다시 재서 당김
 *	- 반동: 시점은 사격 반동으로 계속 올라가므로, 시작할 때의 시점을 기준으로 돌려 화면만 가만히 둠 (옵션을 켜면 지금 시점을 따라감)
 *	- 상하: 기준 시점과 합친 각도가 카메라 관리자의 제한 안에 있게
 */
void UTPSPlayerCameraComponent::UpdateFreeLook(FMinimalViewInfo& InOutView)
{
	if (!bFreeLook) return;

	const ATPSPlayerCharacter* Player	  = GetOwnerPlayer();
	const USpringArmComponent* CameraBoom = Player->GetCameraBoom();
	const APlayerController*   PC		  = Cast<APlayerController>(Player->GetController());
	const FRotator			   Base		  = bFreeLookRecoil ? InOutView.Rotation : FreeLookBase;

	if (PC && PC->PlayerCameraManager)
	{
		const double PitchMin = static_cast<double>(PC->PlayerCameraManager->ViewPitchMin) - Base.Pitch;
		const double PitchMax = static_cast<double>(PC->PlayerCameraManager->ViewPitchMax) - Base.Pitch;

		FreeLookRotation.Pitch = FMath::Clamp(FreeLookRotation.Pitch, PitchMin, PitchMax);
	}

	const FRotator NewRotation = (Base + FreeLookRotation).GetNormalized();

	// 돌린 카메라 자리 (벽을 재기 전)
	const FVector Arm		= CameraBoom->SocketOffset - FVector::ForwardVector * CameraBoom->TargetArmLength;
	const FVector ArmOrigin = CameraBoom->GetComponentLocation() + CameraBoom->TargetOffset;
	const FVector Target	= CameraBoom->GetUnfixedCameraPosition() - InOutView.Rotation.RotateVector(Arm) + NewRotation.RotateVector(Arm);

	// 벽에 막히면 그 앞까지 당김
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(TPSFreeLook), false, Player);
	FHitResult					Hit;

	const bool bHit = GetWorld()->SweepSingleByChannel(Hit, ArmOrigin, Target, FQuat::Identity, CameraBoom->ProbeChannel, FCollisionShape::MakeSphere(CameraBoom->ProbeSize), Params);

	InOutView.Location = bHit ? Hit.Location : Target;
	InOutView.Rotation = NewRotation;
}

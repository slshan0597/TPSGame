// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/TPSCharacterBase.h"
#include "TPSPlayerCharacter.generated.h"

class  USpringArmComponent;
class  UCameraComponent;
class  UInputMappingContext;
class  UInputAction;
struct FInputActionValue;
class  UTPSInventoryComponent;
class  USkeletalMeshComponent;
class  UTPSCharacterMoveStateComponent;
class  UTPSCharacterParkourComponent;

/**
 * 3인칭 숄더뷰 플레이어 캐릭터
 *	- 키 입력, 카메라, 조준·사격 상태, 자동 재장전, 숨은 마네킹(애니메이션 원본)
 *	- 달리기·앉기·점프의 우선순위와 이동 속도는 이동 상태 컴포넌트(MoveStateComponent)
 */
UCLASS()
class TPSGAME_API ATPSPlayerCharacter : public ATPSCharacterBase
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	ATPSPlayerCharacter(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay()															 override;
	virtual void PawnClientRestart()													 override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)		 override;
	virtual void Tick(float DeltaSeconds)												 override;
	virtual void FaceRotation(FRotator NewControlRotation, float DeltaTime = 0.f)		 override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;


	//~=====================================================================
	//~ 입력 (키 에셋, 이동·시점)
	//~=====================================================================

protected:
	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputMappingContext> DefaultMappingContext;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 MoveAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 LookAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 SprintAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 CrouchAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 JumpAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 ADSAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 FireAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 ReloadAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 FireModeAction;	// 사격 모드 변경 (B)

private:
	//~ [이벤트] 키 입력 (SetupPlayerInputComponent가 연결)
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);


	//~=====================================================================
	//~ 이동 상태 (달리기·앉기·점프 판단은 이동 상태 컴포넌트)
	//~=====================================================================

public:
	//~ [조회]
	// 플레이어 전용 상태(슬라이딩, 달리기)를 덧붙임
	virtual ETPSMoveState GetMoveState() const override;

	// 이동 상태 (HUD가 달리기·일어서기 불가 표시에 사용)
	UTPSCharacterMoveStateComponent* GetMoveStateComponent() const { return MoveStateComponent; }

	// 파쿠르 판정과 경로 (이동 컴포넌트가 사용)
	const UTPSCharacterParkourComponent* GetParkourComponent() const { return ParkourComponent; }

protected:
	//~ [조회]
	// 점프 가능 조건 (엔진 기본값은 앉아 있으면 불가 -> 일어설 자리가 있으면 앉아서도 가능, 서버도 같은 조건으로 판정)
	virtual bool CanJumpInternal_Implementation() const override;

	//~ [컴포넌트]
	// 이동 상태 (달리기·앉기·점프 우선순위와 이동 속도, 설정은 캐릭터 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components|Movement") TObjectPtr<UTPSCharacterMoveStateComponent> MoveStateComponent;

	// 파쿠르 판정 (앞의 장애물에서 할 수 있는 동작을 찾음, 설정은 캐릭터 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components|Movement") TObjectPtr<UTPSCharacterParkourComponent> ParkourComponent;

	//~ [설정]
	// 점프 높이 (및 중력 배율)
	UPROPERTY(EditDefaultsOnly, Category = "Movement") float GravityMultiplier = 2.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Movement") float JumpHeight		   = 120.f;


	//~=====================================================================
	//~ 앉기 높이 맞춤 (캡슐 높이가 바뀐 순간 숨은 마네킹과 카메라)
	//~=====================================================================

public:
	//~ [이벤트]
	// 앉기 시작·끝 (캡슐 높이가 바뀐 직후 엔진이 호출, 모든 화면): 숨은 마네킹과 카메라 높이를 캡슐에 맞춤
	virtual void OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;
	virtual void OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)	 override;

private:
	//~ [동작]
	// 캡슐 높이가 바뀐 직후 숨은 마네킹과 카메라를 맞춤 (앉기 시작·끝 공용)
	void MatchCapsuleHeight();


	//~=====================================================================
	//~ 조준·사격 상태 (키 입력 -> 규칙 확인 -> 적용 -> 서버 전달)
	//~=====================================================================

public:
	//~ [조회]
	UFUNCTION(BlueprintPure, Category = "Aim") ETPSAimStage GetAimStage() const { return AimStage; }
	UFUNCTION(BlueprintPure, Category = "Aim") bool		    IsADS()		  const { return AimStage != ETPSAimStage::Hipfire; }	// 조준 중인지 (정조준 포함)
	UFUNCTION(BlueprintPure, Category = "Aim") bool		    IsScoped()	  const { return AimStage == ETPSAimStage::Scope; }		// 정조준 중인지
	UFUNCTION(BlueprintPure, Category = "Aim") bool		    IsFiring()	  const { return bIsFiring; }

	// 조준·사격 키를 누르고 있거나 그 상태인지
	virtual bool HasCombatInput() const override;

protected:
	//~ [설정]
	// 조준 키를 이 시간 안에 떼면 정조준 (초, 더 길게 누르면 누르는 동안만 조준)
	UPROPERTY(EditDefaultsOnly, Category = "Aim", meta = (ClampMin = "0")) float ScopeTapTime = 0.2f;

private:
	//~ [이벤트] 키 입력 (SetupPlayerInputComponent가 연결)
	void OnADSPressed();
	void OnADSReleased();
	void OnFirePressed();
	void OnFireReleased();
	void OnSprintPressed();

	//~ [동작]
	// 누름 상태 + 현재 규칙으로 실제 조준/사격 상태를 갱신 (바뀔 때만 적용)
	void RefreshCombatState();

	// 조준·사격 상태를 로컬에 적용하고 서버로 전송
	void SetCombatState(ETPSAimStage NewAimStage, bool bFiring);

	UFUNCTION(Server, Reliable)
	void ServerSetCombatState(ETPSAimStage NewAimStage, bool bFiring);

	//~ [상태]
	// 조준·사격 상태 (본인은 바로 적용, 서버를 거쳐 다른 화면에 복제)
	UPROPERTY(Replicated) ETPSAimStage AimStage  = ETPSAimStage::Hipfire;
	UPROPERTY(Replicated) bool		   bIsFiring = false;

	// 버튼 누름 상태 (본인 컴퓨터 전용, 복제 안함)
	bool bADSHeld  = false;
	bool bFireHeld = false;

	// 정조준 의사 (키를 떼어도 유지, 조준할 수 없게 되면 꺼짐)와 이 시각까지 조준 키를 떼면 정조준 (본인 컴퓨터 전용)
	bool  bScopeWanted	   = false;
	float ScopeTapDeadline = 0.f;


	//~=====================================================================
	//~ 재장전·사격 모드
	//~=====================================================================

private:
	//~ [이벤트] 키 입력 (SetupPlayerInputComponent가 연결)
	void OnReloadPressed();
	void OnFireModePressed();

	//~ [동작]
	// 자동 재장전 (동작 시작 가능 + 사격 상태 아님 + 쏠 탄 없음 + 재장전할 것이 있음이 충족되는 순간 시도)
	void TryAutoReload();

	//~ [상태]
	// 직전 프레임의 자동 재장전 조건 충족 여부 (충족되는 순간을 알기 위해, 본인 컴퓨터 전용)
	bool bCouldAutoReload = false;


	//~=====================================================================
	//~ 카메라
	//~=====================================================================

public:
	//~ [이벤트]
	// 화면에 쓸 카메라 (엔진이 애니메이션이 끝난 뒤, 화면을 그리기 전에 호출): 정조준이면 총의 조준기 뒤로 옮김
	virtual void CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult) override;

	//~ [조회]
	// 카메라 위치 (어깨 너머와 조준기 뒤를 ScopeAlpha로 섞은 위치, 화면과 조준 계산·서버 검증이 같은 값을 씀)
	virtual bool GetCameraLocation(FVector& OutLocation) const override;

protected:
	//~ [컴포넌트]
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera") TObjectPtr<USpringArmComponent> CameraBoom;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera") TObjectPtr<UCameraComponent>    FollowCamera;

	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float DefaultArmLength = 300.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float ADSArmLength		= 150.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float DefaultFOV		= 90.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float ADSFOV			= 65.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float ADSInterpSpeed   = 12.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0")) float ScopeBlendTime = 0.1f;	// 어깨 너머 시점과 정조준 시점 사이를 옮겨 가는 시간 (초)

	// 정조준에서 총이 움직여 보이는 정도 (내 화면만, 탄착에는 영향 없음)
	//	- EyeFollowSpeed	: 눈이 총을 따라가는 빠르기 (클수록 걸음 같은 느린 움직임이 덜 보이고, 사격 같은 빠른 움직임은 남음)
	//	- EyeSideScale		: 좌우·위아래 움직임 배율 (0 = 끔)
	//	- RecoilPush		: 쏠 때 총이 눈 쪽으로 밀려오는 거리 (총구 튐 1도에 몇 cm, 0 = 끔)
	//	- PushAngle			: 밀려올 때 상하좌우로 벗어나는 최대 각도 (도, 가늠자 기준, 0 = 똑바로)
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0")) float ScopeEyeFollowSpeed  = 30.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0")) float ScopeEyeSideScale    = 0.1f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0")) float ScopeRecoilPush	   = 10.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0")) float ScopePushAngle	   = 2.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0")) float ScopePushReturnSpeed = 4.f;

	// 정조준에서 눈앞의 가늠자·총몸이 흐려지는 세기 (0 = 끔, 1 = 가로 2560 화면에서 가늠자가 약 10픽셀 번짐)
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0")) float ScopeBlurStrength = 0.65f;

	// 정조준 중 내 화면에서 숨길 뼈 (이 뼈와 그 아래 전부: 얼굴, 머리카락)
	UPROPERTY(EditDefaultsOnly, Category = "Camera") FName HeadBoneName = TEXT("CC_Base_Head");

	UPROPERTY(EditDefaultsOnly, Category = "Camera") float CameraPitchMax = 80.f;	// 카메라(위)의 최대 각도
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float MaxViewYaw	  = 90.f;	// 슬라이딩 중 카메라 좌우 최대 각도 (미끄러지는 방향 기준)

	// 앉기 카메라 (서 있을 때 높이에서 CrouchCameraDrop만큼 부드럽게 내려감, 캡슐이 줄어드는 양과 무관한 최종 높이 차이)
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0")) float CrouchCameraDrop		= 40.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0")) float CrouchCameraInterpSpeed = 10.f;

private:
	//~ [동작]
	// 앉기 카메라 높이 갱신 (Tick: 부드럽게 이동, 앉기 시작·끝: DeltaSeconds 0으로 캡슐이 바뀐 만큼만 되돌림)
	void UpdateCrouchCamera(float DeltaSeconds);

	// 조준 카메라 (본인 화면 + 서버의 원격 플레이어, Tick: 조준하면 스프링암 길이와 시야각을 줄임)
	void UpdateADSCamera(float DeltaSeconds);

	// 정조준 중 내 머리 숨기기 (본인 화면, Tick)
	void UpdateHeadVisibility();

	// 정조준에 들어가고 나올 때 겨누던 곳 유지 (본인 화면)
	//	- StartAimKeep	: 조준 단계가 바뀌는 순간, 겨누던 곳까지의 거리를 재고 시작
	//	- KeepAimPoint	: 화면을 그리기 전마다, 카메라가 옮겨 간 만큼 시점을 돌림 (정해진 시간 동안만)
	void StartAimKeep();
	void KeepAimPoint(float DeltaTime, FMinimalViewInfo& InOutView);

	// 정조준에서 눈이 총을 늦게 따라가게 함 (본인 화면, 화면을 그리기 전마다)
	void UpdateScopeEye(float DeltaTime, FMinimalViewInfo& InOutView);

	// 정조준에서 눈앞의 가늠자·총몸을 흐리게 함 (본인 화면, 화면을 그리기 전마다)
	void UpdateScopeBlur(FMinimalViewInfo& InOutView) const;

	// 슬라이딩 중 카메라 좌우 각도 제한 (본인 화면, Tick)
	void UpdateViewLimit();

	//~ [상태]
	// 지금 카메라가 내려간 양 (0 = 서 있을 때 높이 ~ CrouchCameraDrop, 서버도 같은 값으로 계산 -> 사격 검증의 조준 시점이 맞음)
	float CurrentCrouchCameraDrop = 0.f;

	// 정조준 시점으로 옮겨 간 정도 (0 = 어깨 너머, 1 = 조준기 뒤)
	float ScopeAlpha = 0.f;

	// 겨누던 곳 유지: 남은 시간, 카메라에서 그곳까지의 거리, 지난 프레임의 카메라 자리 (캐릭터 중심에서, 보는 방향 기준)
	float	AimKeepTimeLeft  = 0.f;
	double	AimKeepDepth	 = 0.0;
	FVector LastCameraOffset = FVector::ZeroVector;

	// 총을 늦게 따라가는 눈의 자리 (발에서, 보는 방향 기준), 반동으로 총이 밀려와 있는 거리 (cm)
	FVector ScopeEye  = FVector::ZeroVector;
	double	ScopePush = 0.0;

	// 고정된 몸 방향과 카메라의 좌우 각도 차이, 고정이 풀린 뒤 지난 시간 (본인·서버가 각각 계산)
	float BodyYawOffset   = 0.f;
	float BodyTurnElapsed = 0.f;


	//~=====================================================================
	//~ 애니메이션 원본 (숨은 마네킹)
	//~=====================================================================

public:
	//~ [조회]
	// 마네킹 ABP는 숨은 마네킹이 돌림
	virtual USkeletalMeshComponent* GetAnimSourceMesh() const override { return AnimSourceMesh; }

protected:
	//~ [컴포넌트]
	// 애니메이션 원본 메시 (숨은 마네킹, 메시 에셋·ABP는 블루프린트에서 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components") TObjectPtr<USkeletalMeshComponent> AnimSourceMesh;


	//~=====================================================================
	//~ 인벤토리
	//~=====================================================================

public:
	//~ [조회]
	UFUNCTION(BlueprintPure, Category = "Inventory")
	UTPSInventoryComponent* GetInventory() const { return InventoryComponent; }

protected:
	//~ [컴포넌트]
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components") TObjectPtr<UTPSInventoryComponent> InventoryComponent;


	//~=====================================================================
	//~ 연출 (몸 움직임 소리, 달리기 숨소리)
	//~=====================================================================

protected:
	//~ [설정]
	// 달리기 숨소리 간격 (실제 달리기 자세일 때 몇 걸음마다 숨 한 번)
	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "1")) int32 SprintBreathEverySteps = 3;

private:
	//~ [이벤트]
	// 걸음마다 (캐릭터 FX의 걸음 알림에 연결, 달리기 숨소리)
	void HandleStep();

	//~ [동작]
	// 몸 움직임 연출 감지 (본인 화면, Tick: 달리기 자세 시작·끝, 앉기·일어서기)
	void UpdateMotionFX();

	//~ [상태]
	// 직전 프레임에 달리기 자세였는지 (몸 움직임 연출 감지, 본인 컴퓨터 전용)
	bool bWasSprintPose = false;

	// 직전 프레임에 앉아 있었는지 (몸 움직임 연출 감지, 본인 컴퓨터 전용)
	bool bWasCrouchPose = false;

	// 직전 프레임에 슬라이딩 중이었는지 (슬라이딩 보이스, 본인 컴퓨터 전용)
	bool bWasSlidePose = false;

	// 직전 프레임에 파쿠르 중이었는지, 기합을 낼 때가 지났는지 (본인 컴퓨터 전용)
	bool bWasParkourPose  = false;
	bool bWasParkourVoice = false;

	// 달린 걸음 수 (숨 간격·숨 번호, 달리는 걸음에서만 늘고 초기화하지 않음 -> 다시 달리면 박자·순서가 이어짐, 본인 컴퓨터 전용)
	int32 SprintStepCount = 0;
};

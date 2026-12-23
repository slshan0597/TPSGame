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

/**
 * 3인칭 숄더뷰 플레이어 캐릭터
 */
UCLASS()
class TPSGAME_API ATPSPlayerCharacter : public ATPSCharacterBase
{
	GENERATED_BODY()

public:
	ATPSPlayerCharacter();

	virtual void BeginPlay()															 override;
	virtual void Tick(float DeltaSeconds)												 override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)		 override;
	virtual void PawnClientRestart()													 override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// 앉기 시작·끝 (캡슐 높이가 바뀐 직후 엔진이 호출, 모든 화면): 숨은 마네킹과 카메라 높이를 캡슐에 맞춤
	virtual void OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;
	virtual void OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)	 override;

	UFUNCTION(BlueprintPure, Category = "Aim") ETPSAimStage GetAimStage() const { return AimStage; }
	UFUNCTION(BlueprintPure, Category = "Aim") bool		    IsADS()		  const { return AimStage == ETPSAimStage::ADS; }
	UFUNCTION(BlueprintPure, Category = "Aim") bool		    IsFiring()	  const { return bIsFiring; }

	UFUNCTION(BlueprintPure, Category = "Movement") bool IsSprinting() const { return bIsSprinting;  }

	// 실제로 달리는 중인지 (달리기 키 + 앉지 않음 + 조준/사격 키·상태 아님 + 앞으로 이동)
	UFUNCTION(BlueprintPure, Category = "Movement") bool IsSprintActive() const;

	// 걷기 최고 속도 (HUD 임시 처리용: 달리기 판정인데 실제 속도가 이보다 느린지 확인)
	float GetDefaultWalkSpeed() const { return DefaultWalkSpeed; }

	// 천장에 막혀 일어서지 못한 뒤 지난 시간 (HUD 표시용, 본인 화면만)
	float GetTimeSinceStandBlocked() const;

	// 플레이어 전용 상태(달리기)를 덧붙임
	virtual ETPSMoveState GetMoveState() const override;

	// 마네킹 ABP는 숨은 마네킹이 돌림
	virtual USkeletalMeshComponent* GetAnimSourceMesh() const override { return AnimSourceMesh; }

	UFUNCTION(BlueprintPure, Category = "Inventory")
	UTPSInventoryComponent* GetInventory() const { return InventoryComponent; }

protected:
	// 점프 가능 조건 (엔진 기본값은 앉아 있으면 불가 -> 일어설 자리가 있으면 앉아서도 가능, 서버도 같은 조건으로 판정)
	virtual bool CanJumpInternal_Implementation() const override;

	// 카메라
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera") TObjectPtr<USpringArmComponent> CameraBoom;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera") TObjectPtr<UCameraComponent>    FollowCamera;

	UPROPERTY(EditDefaultsOnly, Category = "Camera") float DefaultArmLength = 300.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float ADSArmLength		= 150.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float DefaultFOV		= 90.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float ADSFOV			= 65.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float ADSInterpSpeed	= 12.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float CameraPitchMax	= 80.f;		// 카메라(위)의 최대 각도

	// 앉기 카메라 (서 있을 때 높이에서 CrouchCameraDrop만큼 부드럽게 내려감, 캡슐이 줄어드는 양과 무관한 최종 높이 차이)
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0")) float CrouchCameraDrop		= 40.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0")) float CrouchCameraInterpSpeed = 10.f;

	// 애니메이션 원본 메시 (숨은 마네킹, 메시 에셋·ABP는 블루프린트에서 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components") TObjectPtr<USkeletalMeshComponent> AnimSourceMesh;

	// 인벤토리
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components") TObjectPtr<UTPSInventoryComponent> InventoryComponent;

	UPROPERTY(EditDefaultsOnly, Category = "Movement") float DefaultWalkSpeed = 400.f;
	UPROPERTY(EditDefaultsOnly, Category = "Movement") float ADSWalkSpeed	  = 200.f;
	UPROPERTY(EditDefaultsOnly, Category = "Movement") float SprintSpeed	  = 800.f;
	UPROPERTY(EditDefaultsOnly, Category = "Movement") float CrouchWalkSpeed  = 300.f;	// 앉아 걷기 (조준 중에는 ADSWalkSpeed와 비교해 느린 쪽)

	// 달리기가 허용되는 이동 각도 (정면 기준)
	UPROPERTY(EditDefaultsOnly, Category = "Movement") float SprintMaxAngle = 60.f;

	// 달리기 숨소리 간격 (실제 달리기 자세일 때 몇 걸음마다 숨 한 번)
	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "1")) int32 SprintBreathEverySteps = 3;

	// 점프 높이 (및 중력 배율)
	UPROPERTY(EditDefaultsOnly, Category = "Movement") float GravityMultiplier = 2.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Movement") float JumpHeight		   = 150.f;

	// 입력
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputMappingContext> DefaultMappingContext;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 MoveAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 LookAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 JumpAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 ADSAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 FireAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 ReloadAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 SprintAction;
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 FireModeAction;	// 사격 모드 변경 (B)
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 CrouchAction;

	// 앉기 키 방식 (켬: 누를 때마다 앉기/일어서기, 끔: 누르고 있는 동안만 앉기, 추후 게임 옵션에서 플레이어가 고른 값으로)
	UPROPERTY(EditDefaultsOnly, Category = "Input") bool bToggleCrouch = true;

	// 달리기 키 방식 (켬: 한 번 누르면 떼어도 계속 달림, 끔: 누르고 있는 동안만 달리기, 추후 게임 옵션에서 플레이어가 고른 값으로)
	UPROPERTY(EditDefaultsOnly, Category = "Input") bool bToggleSprint = false;

	// 토글 달리기가 끝나기까지 (달릴 조건이 이 시간(초) 동안 깨져 있으면 끝, 빠르게 돌거나 방향 키를 바꾸는 순간에 끊기지 않게)
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0")) float SprintToggleGraceTime = 0.15f;

private:
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void OnADSPressed();
	void OnADSReleased();
	void OnFirePressed();
	void OnFireReleased();
	void OnReloadPressed();
	void OnSprintPressed();
	void OnSprintReleased();
	void OnFireModePressed();
	void OnJumpPressed();
	void OnCrouchPressed();
	void OnCrouchReleased();

	// 앉기 의사와 현재 상태(공중, 달리기)로 실제 앉기 요청을 정함 (본인 화면, Tick)
	void RefreshCrouch();

	// 선 자세의 캡슐이 들어갈 자리가 있는지 (서 있으면 항상 가능)
	bool CanStandUp() const;

	// 일어설 수 있는지 확인하고, 막혀 있으면 HUD 표시 시각을 기록 (일어서려고 할 때 호출)
	bool TryStandUp();

	// 캡슐 높이가 바뀐 직후 숨은 마네킹과 카메라를 맞춤 (앉기 시작·끝 공용)
	void MatchCapsuleHeight();

	// 앉기 카메라 높이 갱신 (Tick: 부드럽게 이동, 앉기 시작·끝: DeltaSeconds 0으로 캡슐이 바뀐 만큼만 되돌림)
	void UpdateCrouchCamera(float DeltaSeconds);

	// 동기화 (상태를 로컬에 적용하고 서버로 전송)
	void SetCombatState(ETPSAimStage NewAimStage, bool bFiring);
	void SetSprinting(bool bSprinting);

	// 달리기 의사를 끝냄 (홀드: 키를 뗌, 토글: 다시 누름·앉기·달릴 조건이 깨짐)
	void StopSprint();

	// 토글 달리기를 끝낼지 확인 (본인 화면, Tick)
	void RefreshSprint(float DeltaSeconds);

	// 누름 상태 + 현재 규칙으로 실제 조준/사격 상태를 갱신 (바뀔 때만 적용)
	void RefreshCombatState();

	// 상태와 이동 방향에 맞는 최고 속도 적용 (매 프레임)
	void UpdateMoveSpeed();

	// 달릴 조건이 갖춰졌는지 (자세 제외: 달리기 키 + 조준/사격·동작 아님 + 앞으로 이동)
	bool WantsSprint() const;

	// 앞쪽(+/- SprintMaxAngle)으로 이동 입력 중인지 확인
	bool IsMovingForward() const;

	// 자동 재장전 (동작 시작 가능 + 사격 상태 아님 + 쏠 탄 없음 + 재장전할 것이 있음이 충족되는 순간 시도)
	void TryAutoReload();

	// 몸 움직임 연출 감지 (본인 화면, Tick: 달리기 자세 시작·끝, 앉기·일어서기)
	void UpdateMotionFX();

	// 걸음마다 (캐릭터 FX의 걸음 알림에 연결, 달리기 숨소리)
	void HandleStep();

	UFUNCTION(Server, Reliable)
	void ServerSetCombatState(ETPSAimStage NewAimStage, bool bFiring);

	UFUNCTION(Server, Reliable)
	void ServerSetSprinting(bool bSprinting);

	UPROPERTY(Replicated) ETPSAimStage AimStage		= ETPSAimStage::Hipfire;
	UPROPERTY(Replicated) bool		   bIsFiring	= false;
	UPROPERTY(Replicated) bool		   bIsSprinting = false;

	// 버튼 누름 상태 (본인 컴퓨터 전용, 복제 안함)
	bool bADSHeld  = false;
	bool bFireHeld = false;

	// 앉기 의사 (토글: 누를 때마다 바뀌고 점프·달리기가 끝냄 / 홀드: 앉기 키를 누르고 있는 동안 켜짐, 본인 컴퓨터 전용)
	bool bCrouchWanted = false;

	// 달리기 키를 앉기 키보다 나중에 눌렀는지 (앉기와 달리기는 나중에 누른 쪽이 우선, 본인 컴퓨터 전용)
	bool bSprintOverCrouch = false;

	// 달리기 키 누름 상태와, 토글로 달리는 중 달릴 조건이 깨져 있던 시간 (본인 컴퓨터 전용)
	bool  bSprintHeld	   = false;
	float SprintBrokenTime = 0.f;

	// 마지막으로 천장에 막혀 일어서지 못한 시각 (HUD 표시용, 본인 컴퓨터 전용)
	float StandBlockedTime = -1000.f;

	// 직전 프레임의 자동 재장전 조건 충족 여부 (충족되는 순간을 알기 위해, 본인 컴퓨터 전용)
	bool bCouldAutoReload = false;

	// 직전 프레임에 달리기 자세였는지 (몸 움직임 연출 감지, 본인 컴퓨터 전용)
	bool bWasSprintPose = false;

	// 직전 프레임에 앉아 있었는지 (몸 움직임 연출 감지, 본인 컴퓨터 전용)
	bool bWasCrouchPose = false;

	// 지금 카메라가 내려간 양 (0 = 서 있을 때 높이 ~ CrouchCameraDrop, 서버도 같은 값으로 계산 -> 사격 검증의 조준 시점이 맞음)
	float CurrentCrouchCameraDrop = 0.f;

	// 달린 걸음 수 (숨 간격·숨 번호, 달리는 걸음에서만 늘고 초기화하지 않음 -> 다시 달리면 박자·순서가 이어짐, 본인 컴퓨터 전용)
	int32 SprintStepCount = 0;
};

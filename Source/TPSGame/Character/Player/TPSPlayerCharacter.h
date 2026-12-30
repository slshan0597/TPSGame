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
class  UTPSPlayerCameraComponent;

/**
 * 3인칭 숄더뷰 플레이어 캐릭터
 *	- 키 입력, 조준·사격 상태, 자동 재장전, 숨은 마네킹(애니메이션 원본)
 *	- 달리기·앉기·점프의 우선순위와 이동 속도는 이동 상태 컴포넌트(MoveStateComponent)
 *	- 카메라의 설정과 계산은 카메라 컴포넌트(PlayerCameraComponent)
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

private:
	//~ [상태]
	// 고정된 몸 방향과 카메라의 좌우 각도 차이, 고정이 풀린 뒤 지난 시간 (FaceRotation이 사용, 본인·서버가 각각 계산)
	float BodyYawOffset   = 0.f;
	float BodyTurnElapsed = 0.f;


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
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 FireModeAction;	// 사격 모드 변경
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 FreeLookAction;	// 프리룩 (누르는 동안)
	UPROPERTY(EditDefaultsOnly, Category = "Input") TObjectPtr<UInputAction>		 HolsterAction;		// 무기 꺼내기·넣기

private:
	//~ [이벤트] 키 입력 (SetupPlayerInputComponent가 연결)
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void OnFreeLookPressed();
	void OnFreeLookReleased();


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
	//~ 재장전·사격 모드·꺼내기와 넣기
	//~=====================================================================

private:
	//~ [이벤트] 키 입력 (SetupPlayerInputComponent가 연결)
	void OnReloadPressed();
	void OnFireModePressed();
	void OnHolsterPressed();

	//~ [동작]
	// 자동 재장전 (동작 시작 가능 + 사격 상태 아님 + 쏠 탄 없음 + 재장전할 것이 있음이 충족되는 순간 시도)
	void TryAutoReload();

	//~ [상태]
	// 직전 프레임의 자동 재장전 조건 충족 여부 (충족되는 순간을 알기 위해, 본인 컴퓨터 전용)
	bool bCouldAutoReload = false;


	//~=====================================================================
	//~ 카메라 (설정과 계산은 카메라 컴포넌트)
	//~=====================================================================

public:
	//~ [이벤트]
	// 화면에 쓸 카메라 (엔진이 애니메이션이 끝난 뒤, 화면을 그리기 전에 호출)
	virtual void CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult) override;

	//~ [조회]
	// 카메라 위치 (조준 계산·서버 검증이 쓰는 원래 시점, 프리룩으로 돌린 화면은 들어가지 않음)
	virtual bool GetCameraLocation(FVector& OutLocation) const override;

	// 프리룩 중인지 (HUD가 크로스헤어를 숨길 때 사용, 본인 화면만)
	bool IsFreeLooking() const;

	// 사격 반동으로 화면이 움직이는지 (프리룩 옵션으로 꺼질 수 있음, 본인 화면만)
	bool HasViewRecoil() const;

	// 카메라 컴포넌트가 값을 넣는 스프링암과 카메라
	USpringArmComponent* GetCameraBoom()   const { return CameraBoom; }
	UCameraComponent*	 GetFollowCamera() const { return FollowCamera; }

protected:
	//~ [컴포넌트]
	// 카메라 설정과 계산 (설정은 캐릭터 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera") TObjectPtr<UTPSPlayerCameraComponent> PlayerCameraComponent;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera") TObjectPtr<USpringArmComponent>		 CameraBoom;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera") TObjectPtr<UCameraComponent>			 FollowCamera;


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

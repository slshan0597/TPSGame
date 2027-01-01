// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "TPSCharacterAnimInstance.generated.h"

class ATPSCharacterBase;
class UCharacterMovementComponent;
class UTPSCharacterWeaponAnimSet;
class UAimOffsetBlendSpace;
class UAnimMontage;
class UAnimSequence;

/**
 * 마네킹(애니메이션 원본) ABP의 부모 클래스
 *	- 이동 값(속도, 방향, 이동 여부, 낙하)과 조준 값(상하 각도, 상체 자세 가중치)을 매 프레임 계산
 *	- AnimGraph(스테이트 머신, 블렌드 스페이스, AO)는 ABP에서 이 값들을 읽기만 함
 */
UCLASS()
class TPSGAME_API UTPSCharacterAnimInstance : public UAnimInstance
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 초기화와 갱신 (엔진이 부르는 순서)
	//~=====================================================================

public:
	virtual void NativeInitializeAnimation()			   override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	//~ [상태] ABP가 읽는 값
	// 참조
	UPROPERTY(BlueprintReadOnly, Category = "Components") TObjectPtr<ATPSCharacterBase>			  Character;
	UPROPERTY(BlueprintReadOnly, Category = "Components") TObjectPtr<UCharacterMovementComponent> MovementComponent;

private:
	//~ [동작]
	// 캐릭터/무브먼트 컴포넌트 참조 가져오기
	void CacheReferences();


	//~=====================================================================
	//~ 1. 애니메이션 세트
	//~=====================================================================

protected:
	//~ [상태] ABP가 읽는 값
	// 애니메이션 세트 (ABP 노드의 애니메이션 핀이 읽음, 현재 무기의 세트 또는 기본 세트)
	UPROPERTY(BlueprintReadOnly, Category = "Animation") TObjectPtr<UTPSCharacterWeaponAnimSet> AnimSet;

	//~ [설정]
	// 비무장일 때와 에디터 미리보기용 (비무장 세트)
	UPROPERTY(EditDefaultsOnly, Category = "Settings") TObjectPtr<UTPSCharacterWeaponAnimSet> DefaultAnimSet;

	// 세트가 바뀔 때(무장 <-> 비무장) 온몸의 자세를 섞는 시간 (초)
	//	- 넣은 뒤 팔이 내려오는 시간, 꺼내는 중 총을 잡은 뒤 총 든 자세가 되는 시간, 무장 비율(ArmedAlpha)이 바뀌는 시간
	UPROPERTY(EditDefaultsOnly, Category = "Settings", meta = (ClampMin = "0")) float ArmedBlendTime = 0.4f;

private:
	//~ [동작]
	void UpdateAnimSet();


	//~=====================================================================
	//~ 2. 이동
	//~=====================================================================

protected:
	//~ [상태] ABP가 읽는 값
	// 이동 (스테이트 머신, 블렌드 스페이스 입력)
	UPROPERTY(BlueprintReadOnly, Category = "Movement") FVector Velocity	  = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category = "Movement") float	GroundSpeed   = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Movement") float	Direction	  = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Movement") bool	bShouldMove   = false;
	UPROPERTY(BlueprintReadOnly, Category = "Movement") bool	bIsFalling	  = false;	// 공중 자세를 쓰는지 (점프·낙하, 공중에서 잡거나 넘은 뒤 떨어지는 파쿠르 포함)
	UPROPERTY(BlueprintReadOnly, Category = "Movement") bool	bIsCrouched   = false;	// 앉아 있는지 (서기·앉기 하체를 섞는 기준)
	UPROPERTY(BlueprintReadOnly, Category = "Movement") bool	bIsSliding    = false;	// 슬라이딩 중인지 (켜져 있으면 bShouldMove는 꺼짐)
	UPROPERTY(BlueprintReadOnly, Category = "Movement") bool	bIsParkouring = false;	// 파쿠르 중인지 (전신 클립 재생)

	// 슬라이딩 자세 (단계별 클립을 고르는 번호, 발 IK 켜기/끄기)
	UPROPERTY(BlueprintReadOnly, Category = "Movement") int32	SlidePose	   = 0;		// 0 = 없음, 1 = 내려앉아 미끄러짐, 2 = 일어나기
	UPROPERTY(BlueprintReadOnly, Category = "Movement") bool	bFootPlacement = true;	// 발 IK(Foot Placement)를 쓰는지 (슬라이딩 자세에서는 골반을 들어 올리므로 끔)

	// 슬라이딩 자세를 바닥에 맞춤 (메시 공간, 루트 뼈에 더함, 슬라이딩이 아니면 0)
	UPROPERTY(BlueprintReadOnly, Category = "Movement") FRotator SlideFloorRotation = FRotator::ZeroRotator;	// 바닥 기울기만큼 회전
	UPROPERTY(BlueprintReadOnly, Category = "Movement") FVector	 SlideFloorOffset	= FVector::ZeroVector;		// 실제 바닥까지 내림

	// 몸의 관성 (속도가 바뀐 쪽으로 온몸이 기욺, 메시 공간, 발 IK 앞에서 골반에 더함)
	UPROPERTY(BlueprintReadOnly, Category = "Movement") FRotator BodyLean		= FRotator::ZeroRotator;	// 골반 회전
	UPROPERTY(BlueprintReadOnly, Category = "Movement") FVector	 BodyLeanOffset = FVector::ZeroVector;		// 골반 이동 (발을 축으로 기울도록)

	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float MoveSpeedThreshold  = 0.01f;	// 이 속도보다 빨라야 이동 중 (기존 BP 값 = 0.01)
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float BodyLeanAngle		 = 1.f;		// 몸이 기우는 세기 (속도 차이 100cm/s마다 각도, 0 = 끔)
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float BodyLeanSpeed		 = 6.f;		// 기울기가 돌아오는 빠르기 (작을수록 오래 남음)
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float SlideRiseSpeedRatio = 0.25f;	// 슬라이딩이 시작한 순간 속도의 이 비율보다 느려지면 일어나기 시작 (클수록 일찍, 0.25 = 멈추기 약 0.3초 전)

private:
	//~ [상태]
	FVector LeanVelocity   = FVector::ZeroVector;	// 실제 속도를 천천히 따라가는 속도 (실제 속도와의 차이 = 기울기)
	float	SlideRiseSpeed = 0.f;					// 일어나기 시작할 속도 (슬라이딩을 시작할 때 실제 속도 x SlideRiseSpeedRatio로 계산)

	//~ [동작]
	void UpdateMovement();

	// 슬라이딩 자세 단계 갱신
	void UpdateSlidePose();

	// 슬라이딩 자세를 바닥 기울기와 높이에 맞춤
	void UpdateSlideFloor(float DeltaSeconds);

	// 몸의 관성 기울기 갱신
	void UpdateBodyLean(float DeltaSeconds);


	//~=====================================================================
	//~ 3. 점프
	//~=====================================================================

protected:
	//~ [상태] ABP가 읽는 값
	// 점프 (공중 상태 전환, 착지 거리 맞추기 입력, 땅에 있으면 0)
	UPROPERTY(BlueprintReadOnly, Category = "Jump") float TimeToJumpApex	= 0.f;	// 최고점까지 남은 시간 (올라가는 중일 때만)
	UPROPERTY(BlueprintReadOnly, Category = "Jump") float GroundDistance	= 0.f;	// 캡슐 바닥 ~ 땅까지 거리
	UPROPERTY(BlueprintReadOnly, Category = "Jump") float LandRecoveryAlpha = 0.f;	// 착지 충격 세기 (공중에서 내려가는 속도로 갱신, 땅에서는 착지 순간 값 유지, 0 ~ 1)

	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float GroundTraceDistance	  = 1000.f;	// 땅까지 거리를 재는 최대 거리 (못 찾으면 이 값)
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float LandRecoveryMaxFallSpeed = 1200.f;	// 이 속도 이상으로 떨어지면 착지 충격 100% (평지 점프 약 686)

private:
	//~ [동작]
	void UpdateJump();


	//~=====================================================================
	//~ 4. 회전 (발 고정, 제자리 회전)
	//~=====================================================================

protected:
	//~ [조회] ABP가 호출
	// 제자리 회전 애니메이션 선택 (Turn In Place 상태에 들어갈 때 ABP가 호출, 하체가 남아 있는 쪽으로 돎, 앉아 있으면 앉기용)
	UFUNCTION(BlueprintPure, Category = "Rotation", meta = (BlueprintThreadSafe))
	UAnimSequence* SelectTurnInPlaceAnim() const;

	// 제자리 회전을 (다시) 시작할지 (하체가 시작 각도보다 뒤처졌고, 지금 회전 구간이 아님)
	UFUNCTION(BlueprintPure, Category = "Rotation", meta = (BlueprintThreadSafe))
	bool ShouldTurnInPlace() const;

	// 제자리 회전 재생 속도 (하체가 많이 뒤처질수록 빠르게)
	UFUNCTION(BlueprintPure, Category = "Rotation", meta = (BlueprintThreadSafe))
	float GetTurnInPlacePlayRate() const;

	//~ [상태] ABP가 읽는 값
	// 회전 (캐릭터는 카메라 방향으로 즉시 회전, 화면의 하체는 루트를 반대로 돌려 두고 부드럽게 따라옴)
	UPROPERTY(BlueprintReadOnly, Category = "Rotation") float RootYawOffset = 0.f;	// 루트 뼈를 캐릭터 회전 반대로 돌린 각도 (하체가 아직 덜 돈 만큼)

	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float RootYawOffsetLimit			= 90.f;	// 발을 제자리에 둘 수 있는 최대 각도 (AO 좌우 샘플 ±90), 넘으면 발이 끌려감
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float RootYawOffsetBlendOutSpeed = 10.f;	// 움직이거나 공중에 뜨면 하체가 몸 방향으로 돌아오는 속도
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float TurnInPlaceStartAngle		= 75.f;	// 서 있을 때 하체가 이만큼 뒤처지면 제자리 회전 시작 (RootYawOffsetLimit보다 15도 이상 작게, 가까우면 빠르게 돌릴 때 발이 끌림)
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float TurnInPlacePlayRate		= 1.5f;	// 제자리 회전 기본 재생 속도 (시작 각도에서)
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float TurnInPlaceMaxPlayRate		= 2.0f;	// 하체가 한계까지 뒤처졌을 때 재생 속도 (빨리 따라잡기)

private:
	//~ [동작]
	void UpdateRootYawOffset(float DeltaSeconds);

	// 제자리 회전 애니메이션이 돈 만큼 하체를 따라 돌림 (UpdateRootYawOffset이 호출)
	void ProcessTurnYawCurve();

	//~ [상태]
	float LastActorYaw			   = 0.f;	// 이전 프레임의 캐릭터 방향 (이번 프레임에 돈 각도 계산용)
	float PreviousRemainingTurnYaw = 0.f;	// 이전 프레임의 남은 회전량 (회전 애니메이션이 이번 프레임에 돈 각도 계산용, 회전 중이 아니면 0)
	float CurrentTurnYawWeight	   = 0.f;	// 이번 프레임 회전 애니메이션 가중치 (0이면 회전 구간이 아님 -> 제자리 회전 시작·재시작 가능)
	float SlideYaw				   = 0.f;	// 슬라이딩을 시작한 순간의 이동 방향 (월드 Yaw, 끝날 때까지 하체가 향할 방향)


	//~=====================================================================
	//~ 5. 상체 자세 (조준 자세, 총 잡는 자세, 걷기 흔들림)
	//~=====================================================================

public:
	//~ [조회] 리타겟 애님 인스턴스가 사용
	// 무장 비율 (오른손 위치 보정, 왼손 IK, 상체 조준 보정을 켜고 끄는 데 씀)
	float GetArmedAlpha() const { return ArmedAlpha; }

	// 땅에서 이동 중인 비율 (걷고 달릴 때만 다리가 끝까지 펴지지 않게 하는 데 씀)
	float GetMoveAlpha() const { return MoveAlpha; }

protected:
	//~ [상태] ABP가 읽는 값
	// 조준(ADS) 단계 (비조준(Hipfire)이 아닐 때 1, 정조준(Scope)도 ADS 자세 공용)
	UPROPERTY(BlueprintReadOnly, Category = "Aim") float ADSAlpha = 0.f;

	// 무장 비율 (비무장 0, 무장 1, ArmedBlendTime 동안 일정하게 바뀜 -> 덮을 상체 자세 선택, 리타겟 ABP의 오른손 위치 보정, 왼손 IK, 상체 조준 보정)
	UPROPERTY(BlueprintReadOnly, Category = "Aim") float ArmedAlpha = 0.f;

	// 상체 자세를 서기·걷기의 팔·머리에 덮는 가중치
	//	- 무장: 총 잡는 자세 (비조준 Idle <-> 조준 ADSPose), 달리는 중에는 0 (달리기 클립의 팔 동작 유지), 그 외 1
	//	- 비무장: 걷기 클립의 가운데 자세, 걷는 동안 흔들림을 줄이는 만큼만 (UnarmedHoldAlpha와 같은 목표)
	UPROPERTY(BlueprintReadOnly, Category = "Aim") float HoldPoseAlpha = 1.f;

	// 상체 자세를 허리에 덮는 가중치 (걸을 때 WalkTorsoScale만큼 줄여 걷기 클립의 몸통 숙임을 남김, 멈추면 HoldPoseAlpha와 같음)
	UPROPERTY(BlueprintReadOnly, Category = "Aim") float HoldSpineAlpha = 1.f;

	// 총 잡는 자세에 더하는 걷기 흔들림 세기 (비무장이거나 멈춰 있거나 공중이면 0)
	UPROPERTY(BlueprintReadOnly, Category = "Aim") float SwayAlpha = 0.f;

	// 상체 자세를 앉기의 팔·머리에 덮는 가중치 (무장은 1, 비무장은 앉아 걷는 동안 흔들림을 줄이는 만큼만)
	UPROPERTY(BlueprintReadOnly, Category = "Aim") float CrouchHoldAlpha = 0.f;

	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float PoseAlphaInterpSpeed = 10.f;	// 상체 자세 가중치가 0-1로 바뀌는 속도

	// 서서 걸을 때 걷기 클립의 몸통(숙임)을 따르는 비율 (0 = 대기 몸통 그대로, 1 = 걷기 클립 몸통 그대로)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Sway", meta = (ClampMin = "0", ClampMax = "1")) float WalkTorsoScale = 0.6f;

	// 걷기 상체 흔들림 세기 (1 = 걷기 클립의 움직임 그대로)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Sway", meta = (ClampMin = "0", ClampMax = "1")) float UnarmedSwayScale = 0.5f;	// 비무장 (서기·앉기 공통, 걷기 클립의 팔이 흔들리는 폭)

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Sway", meta = (ClampMin = "0")) float HipfireSwayScale = 0.5f;	// 비조준
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Sway", meta = (ClampMin = "0")) float ADSSwayScale		= 0.5f;	// 조준

private:
	//~ [동작]
	// 조준 자세 가중치 갱신
	void UpdateADSAlpha(float DeltaSeconds);

	// 무장 비율, 총 잡는 자세(팔·머리, 허리)와 걷기 흔들림 가중치 갱신
	void UpdateHoldPose(float DeltaSeconds);

	//~ [상태]
	float MoveAlpha		   = 0.f;	// 땅에서 이동 중이면 1 (출발·정지 때 부드럽게, 흔들림 세기 계산용)
	float UnarmedHoldAlpha = 0.f;	// 비무장으로 걷는 동안 가운데 자세를 덮는 비율 (흔들림을 줄이는 만큼, 멈춤·달리기·공중·슬라이딩은 0)


	//~=====================================================================
	//~ 6. 몽타주 덮기 (상체 동작, 사격 반동)
	//~=====================================================================

protected:
	//~ [상태] ABP가 읽는 값
	// 상체 동작(재장전 등 UpperBody 슬롯 몽타주)을 덮을지 (몽타주가 섞여 있으면 1, 없으면 0 = 섞기 계산을 건너뜀)
	//	- 들어가고 빠지는 비율은 슬롯이 이미 섞으므로 0과 1만 씀
	UPROPERTY(BlueprintReadOnly, Category = "Action") float UpperBodyAlpha = 0.f;

	// 전신 동작(파쿠르)의 비율 (그만큼 왼손을 총에서 놓음)
	UPROPERTY(BlueprintReadOnly, Category = "Action") float FullBodyAlpha = 0.f;

	// 전신 동작 중 오른팔에 총 잡는 자세를 덮는 가중치 (전신 동작의 비율 x 무장 비율 -> 비무장이면 클립의 팔 그대로)
	UPROPERTY(BlueprintReadOnly, Category = "Action") float FullBodyHoldAlpha = 0.f;

	// 사격 반동(UpperBodyAdditive 슬롯)을 허리 위에 더할지 (사격 몽타주가 섞여 있으면 1, 없으면 0 = 섞기 계산을 건너뜀)
	UPROPERTY(BlueprintReadOnly, Category = "Action") float FireAlpha = 0.f;

	//~ [설정]
	// 상체 동작 몽타주 슬롯 (재장전 등, 마네킹 ABP의 상체 덮기 슬롯 이름)
	UPROPERTY(EditDefaultsOnly, Category = "Settings") FName UpperBodySlotName = TEXT("UpperBody");

	// 전신 동작 몽타주 슬롯 (파쿠르)
	UPROPERTY(EditDefaultsOnly, Category = "Settings") FName FullBodySlotName = TEXT("DefaultSlot");

private:
	//~ [동작]
	// 상체 동작을 덮을지, 전신 동작의 비율, 사격 반동을 더할지 갱신
	void UpdateMontageAlphas();


	//~=====================================================================
	//~ 7. 사격 (사격 애니메이션, 튕김 신호, 방아쇠 검지)
	//~=====================================================================

public:
	//~ [동작]
	// 사격 애니메이션 재생 (한 발마다 호출, 애니메이션 세트에 Fire가 없으면 무시, bDryFire: 빈 격발이면 방아쇠 검지만)
	void PlayFireAnimation(bool bDryFire = false);

protected:
	//~ [상태] ABP가 읽는 값
	// 사격 순간의 튕김 신호 (쏜 순간 1 또는 -1에서 빠르게 0으로, 캐릭터 전용 ABP가 몸의 2차 흔들림에 씀)
	//	- 발마다 부호를 바꿈: 한 방향으로만 밀면 연사 중 돌아올 시간이 없어 흔들리지 않고 처진 채 머묾
	UPROPERTY(BlueprintReadOnly, Category = "Fire") float FireKick = 0.f;

	// 오른손 검지 (ABP가 검지 뼈만 섞음)
	//	- TriggerFingerAlpha	: 검지를 블렌드 결과로 덮어쓰는 가중치 (사격 중 또는 조준 중 1, 비조준 대기 0 = 원래 자세)
	//	- TriggerFingerCurl		: 굽힘 정도 (0 = 편 검지(Idle), 1 = 방아쇠에 건 검지(ADSPose)), 조준 대기는 1 - ADSFingerExtend
	UPROPERTY(BlueprintReadOnly, Category = "Fire") float TriggerFingerAlpha = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Fire") float TriggerFingerCurl  = 0.f;

	//~ [설정]
	// 사격 애니메이션 (애니메이션 세트의 Fire를 이 슬롯에 재생)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Fire") FName FireSlotName	   = TEXT("UpperBodyAdditive");	// 마네킹 ABP의 상체 Additive 슬롯 이름
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Fire") float FireBlendInTime  = 0.f;						// 섞여 들어가는 시간 (연사 중 다시 재생될 때도)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Fire") float FireBlendOutTime = 0.1f;						// 끝날 때 빠지는 시간

	// 사격 튕김 신호가 0으로 돌아가는 빠르기 (클수록 짧고 약하게 튕김)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Fire", meta = (ClampMin = "1")) float FireKickOutSpeed = 25.f;

	// 방아쇠 검지 (비조준 대기 자세는 검지를 펴 둠, 쏘는 동안만 방아쇠에 검)
	//	- HoldTime	: 마지막 발 뒤 방아쇠에 걸어 두는 시간 (초)
	//	- InSpeed	: 방아쇠로 가는 빠르기 (쏘는 순간 바로 걸리게 빠르게)
	//	- OutSpeed	: 다시 펴는 빠르기
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Fire", meta = (ClampMin = "0")) float TriggerFingerHoldTime = 0.2f;
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Fire", meta = (ClampMin = "0")) float TriggerFingerInSpeed  = 20.f;
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Fire", meta = (ClampMin = "0")) float TriggerFingerOutSpeed = 10.f;

	// 조준 중 쏘지 않을 때 검지를 펴는 비율 (비조준 대기의 편 검지 = 1, 0 = 방아쇠에 건 채)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Fire", meta = (ClampMin = "0", ClampMax = "1")) float ADSFingerExtend = 0.5f;

private:
	//~ [동작]
	// 사격 튕김 신호 갱신
	void UpdateFireKick(float DeltaSeconds);

	// 방아쇠 검지 가중치 갱신
	void UpdateTriggerFinger(float DeltaSeconds);

	//~ [상태]
	float PendingFireKick	= 0.f;		// 다음 갱신에서 내보낼 튕김 신호 (PlayFireAnimation에서 1 또는 -1)
	float FireKickSign		= 1.f;		// 마지막 발의 방향 (발마다 뒤집음, 첫 발은 아래)
	float TimeSinceLastFire = 1000.f;	// 마지막 사격 애니메이션 뒤 지난 시간 (PlayFireAnimation에서 0, 처음에는 쏘지 않은 상태)
	float FireFingerAlpha	= 0.f;		// 사격으로 방아쇠에 거는 정도 (사격 직후 1, 유지 시간 뒤 0)


	//~=====================================================================
	//~ 8. 조준 (AO 입력, 부드러운 조준점)
	//~=====================================================================

public:
	//~ [조회]
	// 부드럽게 따라가는 조준점 (월드, AO와 리타겟 ABP 상체 보정이 같이 씀, 무기가 없으면 false)
	bool GetSmoothedAimPoint(FVector& OutAimPoint) const;

	// 위아래 각도 중 허리가 맡는 몫 (도, 위가 +, 재장전 중 리타겟 ABP의 상체 보정이 따라감)
	float GetSpinePitch() const { return SpinePitch; }

protected:
	//~ [상태] ABP가 읽는 값
	// AO 상하 입력
	UPROPERTY(BlueprintReadOnly, Category = "Aim") float AimPitch = 0.f;

	// 비조준 AO (지금 세트의 것, 무기를 넣는 동안에는 비무장 세트의 것)
	UPROPERTY(BlueprintReadOnly, Category = "Aim") TObjectPtr<UAimOffsetBlendSpace> HipfireAimOffset;

	// AO 좌우 입력 = 부드러운 조준 Yaw - 캐릭터 Yaw (발 고정분은 ABP의 Orientation Warping 노드가 처리)
	UPROPERTY(BlueprintReadOnly, Category = "Rotation") float AimYaw = 0.f;

	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Settings") FName ChestBoneName			= TEXT("spine_05");	// 조준 방향을 재는 가슴 뼈 (마네킹)
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float AimDepthSmoothingSpeed = 15.f;				// 조준점이 다른 면으로 넘어갈 때(가까운 물체 <-> 먼 배경) 깊이를 따라가는 속도 (같은 면 위에서는 즉시 따라감)
	UPROPERTY(EditDefaultsOnly, Category = "Settings") float AimSurfaceTolerance	= 10.f;				// 조준점이 이전 프레임에 맞은 면에서 이 거리(cm) 안이면 같은 면으로 보고 깊이를 즉시 따라감 (벗어나면 튐으로 보고 부드럽게)

	// 상하 조준에서 허리가 혼자 맡는 각도 (이 각도까지는 어깨·총·머리가 한 덩어리로 돎, 넘는 만큼만 AO가 맡아 허리가 과하게 젖혀지지 않음)
	//	- 허리 회전은 리타겟 ABP의 TPS Spine Aim이 채움 -> 리타겟 메시가 없는 캐릭터는 0으로 둘 것
	UPROPERTY(EditDefaultsOnly, Category = "Settings", meta = (ClampMin = "0", ClampMax = "90")) float SpinePitchLimit = 50.f;

	// 무기를 꺼낸 뒤 AO가 맡던 상하 각도를 허리가 넘겨받는 시간 (길면 허리가 두 번에 나눠 젖혀지고, 짧으면 한 번에 빠르게 젖혀짐)
	UPROPERTY(EditDefaultsOnly, Category = "Settings", meta = (ClampMin = "0")) float SpinePitchReturnTime = 0.25f;

private:
	//~ [동작]
	void UpdateAim(float DeltaSeconds);

	//~ [상태]
	// 부드러운 조준
	FRotator SmoothedAimRotation   = FRotator::ZeroRotator;	// 카메라 방향을 부드럽게 따라가는 조준 방향
	FVector	 SmoothedAimPoint	   = FVector::ZeroVector;	// 시점 + 부드러운 방향 x (총구 깊이 + 부드러운 깊이)
	float	 InverseAimDistance    = 0.f;					// 1 / (총구 깊이부터 조준점까지 거리), 역수로 보간해야 깊이가 바뀔 때 총신 각도가 양방향 같은 모양으로 변함
	float	 PreviousTargetInverse = 0.f;					// 직전 프레임의 목표 깊이(역수), 남은 차이 계산과 면이 바뀔 때 깊이 차이 계산용
	float	 AimPitchAlpha		   = 0.f;					// AO 상하 가중치 (상체가 조준을 따르는 상태면 1, 켜고 끌 때만 서서히)
	bool	 bUseUnarmedAimOffset  = false;					// 비조준 AO로 비무장 세트의 것을 쓰는지 (넣기 시작 ~ 상체 조준 보정이 각도를 다 돌려받을 때까지)
	float	 SpinePitchShare	   = 1.f;					// 상하 각도 중 SpinePitchLimit까지를 상체 조준 보정에 맡기는 비율 (무장 1, 비무장·넣기·꺼내기 0 = 전부 AO가 맡음)
	float	 SpinePitch			   = 0.f;					// 그 비율로 허리가 맡은 각도 (도, 위가 +)
	bool	 bHasSmoothedAim	   = false;					// 무기가 있고 부드러운 조준이 계산됨
	float	 BodyTurnRemaining	   = 0.f;					// 조준이 몸 방향을 그대로 따르는 남은 시간 (몸 방향이 고정된 동작 중에는 계속 가득, 끝난 뒤 줄어듦)

	// 이전 프레임 조준 트레이스가 맞은 점과 면의 법선 (같은 면이 이어지는지 판단, 법선 0 = 맞은 곳 없음)
	FVector PreviousAimHitPoint  = FVector::ZeroVector;
	FVector PreviousAimHitNormal = FVector::ZeroVector;


	//~=====================================================================
	//~ 9. 파쿠르 (전신 클립 재생, 턱을 짚는 왼손)
	//~=====================================================================

public:
	//~ [조회] 리타겟 애님 인스턴스가 사용
	// 전신 동작의 비율 (그만큼 왼손을 총에서 놓음)
	float GetFullBodyAlpha() const { return FullBodyAlpha; }

	// 턱을 짚은 왼손의 위치 (월드)와 세기 (짚지 않으면 0)
	float GetLedgeHand(FVector& OutLocation) const;

	// 총을 눕혀 쥔 오른손의 세기 (두 손으로 짚는 높은 파쿠르만, 아니면 0)와 턱까지 옮겨 간 정도 (0 = 시작한 자리, 1 = 턱)
	float GetFlatWeaponAlpha(float& OutProgress) const;

protected:
	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Parkour") float ParkourBlendInTime  = 0.2f;	// 파쿠르 클립이 섞여 들어가는 시간
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Parkour") float ParkourBlendOutTime = 0.3f;	// 끝난 뒤 걷기·낙하로 섞이는 시간
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Parkour") float LedgeHandHeight	 = 3.f;		// 짚었을 때 손목 뼈가 턱에서 떠 있는 높이 (cm)

private:
	//~ [동작]
	// 파쿠르가 시작·끝나는 순간 클립을 재생·정지
	void UpdateParkour();

	//~ [조회]
	// 파쿠르 클립 밑에서 공중 자세를 유지할지 (클립이 빠질 때 바로 낙하로 이어지게)
	bool IsParkourInAir() const;

	// 지금 파쿠르 클립의 시간 (멈춰서 섞여 나가는 중에도 이어짐)
	float GetParkourClipTime() const;

	//~ [상태]
	// 재생 중인 파쿠르 (없으면 nullptr)
	UPROPERTY(Transient) TObjectPtr<UAnimMontage> ParkourMontage;
};

// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "TPSCharacterWeaponAnimSet.generated.h"

class UAnimSequence;
class UBlendSpace;
class UAimOffsetBlendSpace;
class UAnimMontage;

/**
 * 캐릭터가 무기 타입별로 쓰는 애니메이션 세트
 *	- 무기 타입의 부모 BP(예: BP_Rifle)에서 지정하고, 같은 타입의 무기가 함께 사용
 *	- AnimInstance가 현재 무기의 세트를 고르고, ABP 노드의 애니메이션 핀이 이 값을 읽음
 *	- 항목은 ABP에서 실제로 쓰는 단계에서 추가 (사격, 회전, 앉기, 장전 등)
 */
UCLASS(BlueprintType)
class TPSGAME_API UTPSCharacterWeaponAnimSet : public UDataAsset
{
	GENERATED_BODY()

public:
	// 이동
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Locomotion") TObjectPtr<UBlendSpace>	  Locomotion;			// 걷기/뛰기 블렌드 스페이스
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Locomotion") TObjectPtr<UBlendSpace>	  LocomotionNeutral;	// 걷기 방향별 가운데 자세 (한 프레임 고정, 상체 흔들림 = 걷기 - 이 자세)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Locomotion") TObjectPtr<UAnimSequence> Idle;					// 대기 (비조준)

	// 앉기 (마네킹 ABP의 Crouch Locomotion이 사용)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Crouch") TObjectPtr<UBlendSpace>	  CrouchLocomotion;			// 앉아 걷기 블렌드 스페이스
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Crouch") TObjectPtr<UBlendSpace>	  CrouchLocomotionNeutral;	// 앉아 걷기 방향별 가운데 자세 (한 프레임 고정, 비무장 팔 흔들림을 줄이는 기준)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Crouch") TObjectPtr<UAnimSequence> CrouchIdle;				// 앉은 대기 (비조준)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Crouch") TObjectPtr<UAnimSequence> CrouchTurnLeft90;			// 앉은 채 하체가 왼쪽으로 90도 따라 돎 (루트 잠금 + 회전 커브)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Crouch") TObjectPtr<UAnimSequence> CrouchTurnRight90;		// 앉은 채 하체가 오른쪽으로 90도 따라 돎

	// 조준
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Aim") TObjectPtr<UAnimSequence>		  ADSPose;			// 조준 상체 자세
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Aim") TObjectPtr<UAimOffsetBlendSpace> HipfireAimOffset;	// 비조준 AO
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Aim") TObjectPtr<UAimOffsetBlendSpace> ADSAimOffset;		// 조준 AO

	// 점프
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Jump") TObjectPtr<UAnimSequence> JumpStart;				// 점프 시작 (도약 순간)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Jump") TObjectPtr<UAnimSequence> JumpStartLoop;			// 상승 중 반복
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Jump") TObjectPtr<UAnimSequence> JumpApex;				// 최고점
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Jump") TObjectPtr<UAnimSequence> JumpFallLoop;			// 낙하 반복
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Jump") TObjectPtr<UAnimSequence> JumpLand;				// 착지 (땅에 닿기 전에 재생, GroundDistance 커브로 거리 맞추기)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Jump") TObjectPtr<UAnimSequence> JumpRecoveryAdditive;	// 착지 직후 지금 자세 위에 더하는 충격 (Additive)

	// 제자리 회전 (루트 잠금 + RemainingTurnYaw / TurnYawWeight 커브)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rotation") TObjectPtr<UAnimSequence> TurnLeft90;		// 하체가 왼쪽으로 90도 따라 돎
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rotation") TObjectPtr<UAnimSequence> TurnRight90;	// 하체가 오른쪽으로 90도 따라 돎

	// 사격 (Additive, 마네킹 ABP의 상체 Additive 슬롯으로 한 발마다 재생)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fire") TObjectPtr<UAnimSequence> Fire;	// 사격 반동 (Mesh Space Additive)

	/**
	 * 재장전 (무기의 재장전 컴포넌트가 노티파이 위치를 시각표로 읽음, 9-3부터 상체 슬롯으로 재생)
	 *	- TacticalReloadMontage	: 전술 재장전 (약실에 탄 있음, 탄창을 버리지 않음)
	 *	- EmptyReloadMontage	: 빈 탄창 재장전 (약실 빔, 노리쇠 포함)
	 *	- 노티파이 이름: ReloadMagOut·ReloadMagDrop·ReloadMagStow·ReloadMagGrab·ReloadMagIn·ReloadBoltStart·ReloadBolt·ReloadTacticalEnd
	 *	- 두 칸에 같은 몽타주를 넣고 노리쇠 전에 ReloadTacticalEnd를 찍으면 하나로 통일
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload") TObjectPtr<UAnimMontage> TacticalReloadMontage;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload") TObjectPtr<UAnimMontage> EmptyReloadMontage;
};

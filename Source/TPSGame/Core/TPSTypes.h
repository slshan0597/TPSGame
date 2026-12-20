// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "TPSTypes.generated.h"

/**
 * 무기 전용 트레이스 채널
 *	- Project Settings > Engine > Collision 에서 "첫 번째"로 추가한 Trace Channel(이름: Weapon)이 ECC_GameTraceChannel1 에 해당함
 */
#define TPS_TRACE_WEAPON ECC_GameTraceChannel1
#define TPS_TRACE_AIM	 ECC_GameTraceChannel2	// 조준점 (캐릭터는 캡슐로 받음 -> 팔다리 사이로 조준점이 뒤쪽 벽으로 튀지 않음, 월드 물체는 Weapon과 같이 Block)

 /**
  * 면 종류 (피지컬 머티리얼의 Surface Type, 피탄·탄흔·발걸음 공용)
  *	- Project Settings > Engine > Physics > Physical Surface 에 등록한 순서 = 번호 (에셋에 번호로 저장되므로 순서는 바꾸지 않고 뒤에 추가만)
  *	- 피지컬 머티리얼이 없는 면 = SurfaceType_Default (콘크리트·돌로 취급)
  */
#define TPS_SURFACE_DEFAULT	SurfaceType_Default
#define TPS_SURFACE_METAL	SurfaceType1
#define TPS_SURFACE_WOOD	SurfaceType2
#define TPS_SURFACE_DIRT	SurfaceType3
#define TPS_SURFACE_GRASS	SurfaceType4
#define TPS_SURFACE_WATER	SurfaceType5
#define TPS_SURFACE_GLASS	SurfaceType6
#define TPS_SURFACE_FLESH	SurfaceType7

  /**
   * 탄약 구경 (인벤토리 수량과 무기 장전의 기준, 탄약 아이템의 탄약 조각이 하나를 가짐)
   *	- 새 구경은 뒤에 추가 (값 이름은 'Ammo + 구경', 표시 이름은 실제 표기)
   *	- 값 이름을 바꾸면 Config/DefaultEngine.ini 의 [CoreRedirects]에 EnumRedirects 추가 (저장된 BP 값 유지)
   */
UENUM(BlueprintType)
enum class ETPSAmmoType : uint8
{
	None,
	Ammo545x39 UMETA(DisplayName = "5.45x39mm")
};

/**
 * 사격 모드 (조정간)
 *	- 무기마다 가진 모드와 레버 순서는 무기의 FireModes 배열로 정함
 */
UENUM(BlueprintType)
enum class ETPSFireMode : uint8
{
	Safe,	// 안전
	Semi,	// 단발
	Burst,	// 점사 (발 수는 무기의 BurstCount)
	Auto	// 연사
};

/**
 * 점사 방아쇠 방식 (플레이어 설정, 추후 게임 옵션에서 바꿈)
 *	- FullBurst		: 한 번 클릭으로 점사 발 수를 모두 발사 (놓아도 끝까지, 점프 등 높은 우선순위만 끊음)
 *	- HoldUpToCount	: 연사처럼 누른 동안만 발사, 한 번 누름에 최대 점사 발 수
 */
UENUM(BlueprintType)
enum class ETPSBurstTriggerMode : uint8
{
	FullBurst		UMETA(DisplayName = "Full Burst"),
	HoldUpToCount	UMETA(DisplayName = "Hold Up To Count")
};

/**
 * 조정간 한 칸
 *	- Mode			: 이 칸의 사격 모드
 *	- SelectorAngle	: 이 칸일 때 레버 회전 각도 (도, 안전 위치 기준, 메시 X축, + = 레버 내림)
 */
USTRUCT(BlueprintType)
struct FTPSFireModeSetting
{
	GENERATED_BODY()

	FTPSFireModeSetting() = default;
	FTPSFireModeSetting(ETPSFireMode InMode, float InSelectorAngle) : Mode(InMode), SelectorAngle(InSelectorAngle) {}

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FireMode")
	ETPSFireMode Mode = ETPSFireMode::Safe;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FireMode")
	float SelectorAngle = 0.f;
};

/**
 * 플레이어별 레이드 결과
 */
UENUM(BlueprintType)
enum class ETPSRaidStatus : uint8
{
	InRaid,
	Extracted,
	KilledInAction,
	MissingInAction
};

USTRUCT(BlueprintType)
struct FTPSAmmoStack
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ammo")
	ETPSAmmoType AmmoType = ETPSAmmoType::Ammo545x39;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ammo", meta = (ClampMin = "0"))
	int32 Count = 0;
};

/**
 * 총구 가림 상태
 */
UENUM(BlueprintType)
enum class ETPSMuzzleBlockState : uint8
{
	Clear,		// 가림 없음
	Blocked,	// 탄이 맞을 곳이 크로스헤어와 다름 (총구 5m 안, 사격 가능, 'O' 표시)
	TooClose	// 장애물이 너무 가깝거나 총신이 뚫음 (사격 불가, 'X' 표시)
};

/**
 * 조준 단계 (무장 상태에서 상체가 총을 어떻게 겨누는지, 하나만 선택됨)
 *	- 사격은 단계가 아니라 그 위에 얹히는 동작
 *	- 정조준(Scope)은 추후 값 추가 (상체 애니메이션은 ADS 공용, 카메라/속도만 다름)
 */
UENUM(BlueprintType)
enum class ETPSAimStage : uint8
{
	Hipfire,
	ADS
};

/**
 * 캐릭터 이동 상태 (조준/사격 규칙을 정하는 기준)
 *	- 여러 상태가 겹치면 GetMoveState의 우선순위로 하나만 고름
 *	- 새 상태는 여기에 값을 추가하고, GetMoveState 판정 + MoveStateRules 규칙을 한 줄씩 추가
 */
UENUM(BlueprintType)
enum class ETPSMoveState : uint8
{
	Default,
	Sprinting,
	InAir
};

/**
 * 이동 상태별 행동 규칙
 *	- 그 상태에서 "가능한 것"만 정의 (상태 전환 우선순위는 입력 쪽에서 처리, ex_ 조준/사격 키를 누르면 달리기가 양보)
 *	- 상체 보정(AO 상하, 총구 보정)은 사격 가능 상태를 따름
 */
USTRUCT(BlueprintType)
struct FTPSActionRules
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rules") bool bCanADS			= true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rules") bool bCanFire		= true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rules") bool bCanStartAction = true;
};

/**
 * 상체 동작 (조준 단계 대신 상체를 차지하는 동작, 하나만 선택됨)
 *	- 동작 중에는 조준/사격/상체 보정 불가, 달리기보다 우선
 *	- 공중에서는 시작 불가, 진행 중에 공중에 뜨면 중단 (InterruptAction)
 *	- 줍기(Pickup), 무기 교체(Swap)는 추후 값 추가
 */
UENUM(BlueprintType)
enum class ETPSActionState : uint8
{
	None,
	Reloading
};

/**
 * 재장전 키워드 (재장전 몽타주의 노티파이 이름 = 'Reload' + 키워드, 예: ReloadMagOut)
 *	- 'Reload'로 시작하는 노티파이 = 재장전 이벤트, 뒷부분이 키워드와 정확히 같을 때만 역할을 함 (총 상태 변경·소리·보이스·연출 시점)
 *	- 값 순서 = 재장전 진행 순서 (같은 시각의 이벤트는 이 순서로 처리)
 *	- 키워드 추가는 여기에만 (노티파이 이름 해석·소리·보이스 맵이 이 enum을 씀), 값 이름을 바꾸면 몽타주 노티파이와 BP 맵도 함께
 */
UENUM(BlueprintType)
enum class ETPSReloadEvent : uint8
{
	None,			// 키워드 아님 (역할 없음)
	MagOut,			// 탄창 분리 (서버: 남은 탄을 가방으로)
	MagDrop,		// 빼낸 탄창 버림 (연출)
	MagStow,		// 빼낸 탄창 보관 (연출)
	MagGrab,		// 새 탄창 잡음 (연출)
	MagIn,			// 새 탄창 결합 (서버: 가방에서 탄창으로)
	BoltPull,		// 노리쇠 당김 시작 (연출)
	BoltRelease		// 노리쇠 놓음 (서버: 약실이 비었으면 장전)
};

/**
 * 노리쇠에 실린 것 (약실 탄 표시: 무기 애님 인스턴스가 노리쇠 움직임과 함께 정하고 약실 컴포넌트가 그림)
 *	- 노리쇠가 멈춰 있으면 None (약실의 탄은 닫힌 노리쇠·몸체에 가려짐)
 */
UENUM(BlueprintType)
enum class ETPSBoltLoad : uint8
{
	None,	// 없음 (멈춤, 빈 약실로 오가는 노리쇠)
	Case,	// 탄피 (사격 후 후퇴: 추출기가 끌고 나옴, 후퇴 끝에서 배출)
	Round	// 새 탄 (사격 후 복귀·재장전 BoltRelease 뒤 전진: 탄창에서 밀어 넣음)
};

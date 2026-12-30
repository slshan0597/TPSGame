// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "TPSWeaponTypes.generated.h"

/**
 * 총기 종류 (무기 BP에서 지정, HUD에 표시)
 *	- 새 종류는 뒤에 추가 (HUD에 보일 글자는 ATPSHUD::DrawWeaponStatus에 함께 추가)
 */
UENUM(BlueprintType)
enum class ETPSWeaponType : uint8
{
	AssaultRifle UMETA(DisplayName = "Assault Rifle")	// 돌격소총
};

/**
 * 사격 모드 (조정간)
 *	- 무기마다 가진 모드와 레버 순서는 사격 컴포넌트의 FireModes 배열로 정함
 */
UENUM(BlueprintType)
enum class ETPSFireMode : uint8
{
	Safe,	// 안전
	Semi,	// 단발
	Burst,	// 점사 (발 수는 사격 컴포넌트의 BurstCount)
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

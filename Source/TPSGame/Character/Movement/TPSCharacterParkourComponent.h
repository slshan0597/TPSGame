// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/TPSCharacterComponent.h"
#include "CollisionShape.h"
#include "TPSCharacterParkourComponent.generated.h"

struct FHitResult;

/**
 * 파쿠르 동작 종류 (장애물의 높이와 두께로 고름)
 */
UENUM()
enum class ETPSParkourType : uint8
{
	None,
	Hurdle,		// 넘기 (얇고 낮음)
	Mantle,		// 올라서기 (가슴 높이까지)
	Climb		// 매달려 오르기 (그보다 높음)
};

/**
 * 파쿠르 대상 (앞의 장애물을 잰 결과)
 */
struct FTPSParkourTarget
{
	ETPSParkourType Type = ETPSParkourType::None;

	FVector LedgeLocation = FVector::ZeroVector;	// 턱의 앞 모서리 (캐릭터 정면이 닿는 곳, 손을 짚을 높이)
	FVector WallNormal	  = FVector::ForwardVector;	// 장애물 앞면이 향하는 방향 (수평, 캐릭터 쪽)
	FVector LandLocation  = FVector::ZeroVector;	// 끝나는 자리의 바닥 (떨어지는 경우 턱 너머의 떨어지기 시작하는 자리)

	float Height = 0.f;		// 발바닥부터 턱까지 (cm)
	float Depth  = 0.f;		// 턱의 두께 (cm, 넘을 수 있는 두께보다 크면 더 재지 않고 그 값보다 크게만 둠)

	bool bRunning	  = false;	// 달려와서 하는 동작인지 (달리기용 클립)
	bool bCrouchAtEnd = false;	// 끝나는 자리의 천장이 낮아 앉아야 하는지
	bool bDropAtEnd   = false;	// 건너편에 바닥이 없거나 높이 올라가 넘는 경우 (넘은 뒤 낙하)
};

/**
 * 파쿠르 판정 (플레이어 캐릭터가 기본 컴포넌트로 가짐)
 *	- 앞의 장애물을 재서 넘기·올라서기·매달려 오르기 중 하나를 고르고, 턱과 끝나는 자리를 정함
 *	- 값만 계산하고 캐릭터를 움직이지 않음
 *	- 레벨에 표시를 붙일 필요 없음: 캐릭터(캡슐)를 막는 모든 물체가 대상
 *	- 하지 않는 것: 계단·경사, 움직이는 물체, 다른 캐릭터, 둥근 면
 *	- 확인: 콘솔 TPS.Parkour.Debug 1
 *	- 설정: 캐릭터 BP의 컴포넌트 패널에서 이 컴포넌트(ParkourComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS))
class TPSGAME_API UTPSCharacterParkourComponent : public UTPSCharacterComponent
{
	GENERATED_BODY()

public:
	UTPSCharacterParkourComponent();

	//~ [조회]
	// 지금 위치와 방향에서 할 수 있는 파쿠르를 찾음 (없으면 false)
	bool FindParkour(FTPSParkourTarget& OutTarget) const;

	//~ [동작]
	// 확인용 표시 (본인 화면, 캐릭터의 Tick이 호출, 콘솔 TPS.Parkour.Debug 1일 때만)
	void DrawDebug() const;

protected:
	//~ [설정] 동작을 고르는 기준 (cm, 발바닥 기준, 45 이하는 이동 컴포넌트가 걸어서 올라감)
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float MaxHurdleHeight = 125.f;	// 넘기: 이 높이까지
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float MaxHurdleDepth  = 60.f;	// 넘기: 이 두께까지 (두꺼우면 올라서기)
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float MaxMantleHeight = 150.f;	// 올라서기: 이 높이까지 (높으면 매달려 오르기)
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float MaxClimbHeight  = 250.f;	// 매달려 오르기: 이 높이까지 (높으면 하지 않음)

	//~ [설정] 시작 조건
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float RunMinSpeed = 500.f;	// 이 속도부터 달려와서 하는 동작 (걷기 400, 달리기 800)
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float WalkReach	 = 100.f;	// 걷기·제자리: 캐릭터 중심에서 장애물까지 최대 거리
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float RunReach	 = 200.f;	// 달리기: 캐릭터 중심에서 장애물까지 최대 거리

	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0", ClampMax = "80")) float MaxFacingAngle = 45.f;	// 장애물 정면에서 비스듬해도 되는 최대 각도

private:
	//~ [조회]
	// 막힌 면 바로 위의 턱 (FreeHeight: 비어 있기 시작한 칸의 가운데 높이)
	bool FindLedge(const FHitResult& Front, const FVector& Feet, float FreeHeight, FTPSParkourTarget& OutTarget) const;

	// 동작 종류와 끝나는 자리 (턱을 찾은 뒤)
	bool FindLanding(const FVector& Feet, FTPSParkourTarget& OutTarget) const;

	// 캐릭터(캡슐)를 막는 것이 있는지 쓸어 봄 (Shape를 비우면 선)
	bool Sweep(FHitResult& OutHit, const FVector& Start, const FVector& End, const FCollisionShape& Shape = FCollisionShape(), const FQuat& Rotation = FQuat::Identity) const;

	// 이 바닥 위에 절반 높이 HalfHeight의 캡슐이 들어가는지
	bool FitsAt(const FVector& Floor, const FVector& FloorNormal, float HalfHeight) const;

	// 선 자세의 캡슐 절반 높이 (앉아 있어도 선 높이)
	float GetStandHalfHeight() const;
};

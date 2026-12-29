// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/TPSCharacterComponent.h"
#include "CollisionShape.h"
#include "TPSCharacterParkourComponent.generated.h"

class  UAnimSequence;
struct FHitResult;

/**
 * 파쿠르 동작 종류 (장애물의 두께로 고름)
 */
UENUM()
enum class ETPSParkourType : uint8
{
	None,
	Hurdle,	// 넘기 (얇음)
	Mantle	// 올라서기 (두꺼움)
};

/**
 * 파쿠르 동작 하나의 클립과 시간 (시간은 모두 클립 안의 초)
 *	- 몸의 이동 경로는 클립의 루트 뼈에서 읽음 (거리·높이를 따로 적지 않음)
 *	- 시작부터 끝까지를 파쿠르 시간(WalkDuration, RunDuration, HighDuration)에 맞춰 늘리거나 줄임 (클립 에셋의 Rate Scale은 1로 둠)
 */
USTRUCT()
struct FTPSParkourClip
{
	GENERATED_BODY()

	FTPSParkourClip() = default;
	FTPSParkourClip(float InStartTime, float InLedgeTime, float InEndTime, float InHandStartTime, float InHandEndTime, float InHandDepth = 0.f)
		: StartTime(InStartTime), LedgeTime(InLedgeTime), EndTime(InEndTime), HandStartTime(InHandStartTime), HandEndTime(InHandEndTime), HandDepth(InHandDepth)
	{
	}

	UPROPERTY(EditDefaultsOnly, Category = "Parkour") TObjectPtr<UAnimSequence> Animation;	// 숨은 마네킹용 클립 (비우면 이 동작을 하지 않음)

	UPROPERTY(EditDefaultsOnly, Category = "Parkour") float StartTime	  = 0.f;	// 시작
	UPROPERTY(EditDefaultsOnly, Category = "Parkour") float LedgeTime	  = 0.f;	// 몸이 턱의 앞 모서리를 지나는 순간
	UPROPERTY(EditDefaultsOnly, Category = "Parkour") float EndTime		  = 0.f;	// 끝 (멈춰 섬, 높은 담장은 담장을 벗어난 순간)
	UPROPERTY(EditDefaultsOnly, Category = "Parkour") float HandStartTime = 0.f;	// 왼손이 턱을 짚는 순간
	UPROPERTY(EditDefaultsOnly, Category = "Parkour") float HandEndTime   = 0.f;	// 왼손이 턱에서 떨어지는 순간
	UPROPERTY(EditDefaultsOnly, Category = "Parkour") float HandDepth	  = 0.f;	// 짚은 왼손의 가장 안쪽이 턱의 앞 모서리에서 들어간 거리 (cm, 손가락이 앞을 향하면 손끝, 뒤를 향하면 손목, 넘기만 씀)
};

/**
 * 파쿠르 대상 (앞의 장애물을 잰 결과)
 */
USTRUCT()
struct FTPSParkourTarget
{
	GENERATED_BODY()

	UPROPERTY() ETPSParkourType Type = ETPSParkourType::None;

	UPROPERTY() FVector StartLocation = FVector::ZeroVector;	// 시작한 순간의 발 위치
	UPROPERTY() FVector LedgeLocation = FVector::ZeroVector;	// 턱의 앞 모서리 (캐릭터 정면이 닿는 곳, 손을 짚을 높이)
	UPROPERTY() FVector WallNormal	  = FVector::ForwardVector;	// 장애물 앞면이 향하는 방향 (수평, 캐릭터 쪽)
	UPROPERTY() FVector LandLocation  = FVector::ZeroVector;	// 끝나는 자리의 바닥 (떨어지는 경우 턱 너머의 떨어지기 시작하는 자리)

	UPROPERTY() float Depth		  = 0.f;	// 턱의 두께 (cm, 넘을 수 있는 두께보다 크면 더 재지 않고 그 값보다 크게만 둠)
	UPROPERTY() float HandGap	  = 0.f;	// 얇은 담장에서 몸을 클립보다 뒤에 두는 거리 (cm, 손이 담장 위에 놓이게)
	UPROPERTY() float StartYaw	  = 0.f;	// 시작한 순간의 몸 방향 (월드 Yaw)
	UPROPERTY() float StartTime   = 0.f;	// 클립의 시작 위치 (초)
	UPROPERTY() float EndTime     = 0.f;	// 클립의 끝 위치 (초, 넘은 뒤 떨어지면 내려오는 도중)
	UPROPERTY() float PlayRate	  = 1.f;	// 재생 배율 (파쿠르 시간에 맞춰 자동으로 정함, 이동과 재생이 같은 값을 씀)
	UPROPERTY() float StartSpeedZ = 0.f;	// 공중에서 잡은 순간의 상하 속도 (cm/s, 땅에서는 0)
	UPROPERTY() float HangZ		  = 0.f;	// 손이 턱에 닿을 때의 발 높이 (월드 Z, 땅에서는 시작한 높이 그대로)

	UPROPERTY() bool bInAir		= false;	// 점프한 뒤 공중에서 잡은 것인지 (두 손을 쓰는 클립)
	UPROPERTY() bool bRunning   = false;	// 달려와서 하는 동작인지 (달리기용 클립)
	UPROPERTY() bool bDropAtEnd = false;	// 건너편 바닥이 없거나 너무 깊은지 (넘은 뒤 낙하)
};

/**
 * 파쿠르 판정과 이동 경로 (플레이어 캐릭터가 기본 컴포넌트로 가짐)
 *	- 앞의 장애물을 재서 넘기·올라서기 중 하나를 고르고, 턱과 끝나는 자리를 정함
 *	- 클립의 루트 이동을 실제 장애물 크기에 맞춰 시간마다의 발 위치를 알려 줌
 *	- 값만 계산하고 캐릭터를 움직이지 않음 (이동은 이동 컴포넌트)
 *	- 레벨에 표시를 붙일 필요 없음: 캐릭터(캡슐)를 막는 모든 물체가 대상
 *	- 하지 않는 것: 계단·경사, 움직이는 물체, 다른 캐릭터, 둥근 면
 *	- 확인: 콘솔 TPS.Parkour.Debug 1
 *	- 설정: 캐릭터 BP의 컴포넌트 패널에서 이 컴포넌트(ParkourComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS))
class TPSGAME_API UTPSCharacterParkourComponent : public UTPSCharacterComponent
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	UTPSCharacterParkourComponent();


	//~=====================================================================
	//~ 판정 (앞의 장애물 -> 할 수 있는 동작과 끝나는 자리)
	//~=====================================================================

public:
	//~ [조회]
	// 지금 위치와 방향에서 할 수 있는 파쿠르를 찾음 (없으면 false)
	bool FindParkour(FTPSParkourTarget& OutTarget) const;

protected:
	//~ [설정] 동작을 고르는 기준 (cm, 발바닥 기준, 45 이하는 이동 컴포넌트가 걸어서 올라감)
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float MaxLowHeight	= 120.f;	// 땅에서: 이 높이까지 (높으면 점프)
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float HighHeight		= 106.f;	// 점프한 뒤 공중에서: 발에서 턱까지의 기준 높이 (두 손 클립의 턱 높이, 어디서 잡아도 여기로 맞춘 뒤 오름)
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float HighTolerance	= 30.f;		// 기준 높이에서 위아래로 이만큼 안에 들어왔을 때만 잡음 (크면 더 많이 잡지만 몸이 더 크게 끌려감)
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float MaxHurdleDepth = 60.f;		// 넘기: 이 두께까지 (두꺼우면 올라서기)

	//~ [설정] 시작 조건
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float RunMinSpeed = 500.f;	// 이 속도부터 달려와서 하는 동작 (걷기 400, 달리기 800)
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float WalkReach	 = 100.f;	// 걷기·제자리: 캐릭터 중심에서 장애물까지 최대 거리
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float RunReach	 = 200.f;	// 달리기: 캐릭터 중심에서 장애물까지 최대 거리
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0")) float HighReach	 = 60.f;	// 점프한 뒤 공중에서: 캐릭터 중심에서 장애물까지 최대 거리 (벽에 닿으면 정면 34, 비스듬히 48)

	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0", ClampMax = "80")) float MaxFacingAngle = 45.f;	// 장애물 정면에서 비스듬해도 되는 최대 각도

private:
	//~ [조회]
	// 동작 종류와 끝나는 자리 (턱을 찾은 뒤)
	bool FindLanding(FTPSParkourTarget& OutTarget) const;


	//~=====================================================================
	//~ 클립과 이동 경로 (동작에 쓸 클립 -> 시간마다의 발 위치와 몸 방향)
	//~=====================================================================

public:
	//~ [조회]
	// 이 대상에 쓸 클립 (애니메이션을 지정하지 않았으면 nullptr = 하지 않음)
	const FTPSParkourClip* GetClip(const FTPSParkourTarget& Target) const;

	// 클립 시간 Time일 때의 발 위치
	FVector GetFeetAt(const FTPSParkourTarget& Target, float Time) const;

	// 클립 시간 Time일 때의 몸 방향
	FRotator GetRotationAt(const FTPSParkourTarget& Target, float Time) const;

protected:
	//~ [설정] 파쿠르 시간 (초, 시작부터 끝까지, 클립을 이 시간에 맞춰 재생)
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0.1")) float WalkDuration = 1.f;		// 걷기·제자리
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0.1")) float RunDuration	= 0.75f;	// 달리기
	UPROPERTY(EditDefaultsOnly, Category = "Parkour", meta = (ClampMin = "0.1")) float HighDuration = 1.f;		// 공중에서 잡고 오르기

	//~ [설정] 동작별 클립 (시작, 턱, 끝, 왼손 짚음, 왼손 뗌, 왼손이 들어간 거리), 공중에서는 왼손을 짚을 때까지 몸을 기준 높이로 옮김
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Clip") FTPSParkourClip HurdleRun  = FTPSParkourClip(0.44f, 0.80f, 1.04f, 0.73f, 0.90f, 26.f);	// 달려와서 넘기
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Clip") FTPSParkourClip HurdleWalk = FTPSParkourClip(0.66f, 1.07f, 1.60f, 0.87f, 1.27f, 24.f);	// 걷다가·제자리에서 넘기
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Clip") FTPSParkourClip MantleRun  = FTPSParkourClip(0.30f, 0.68f, 0.80f, 0.55f, 0.60f);			// 달려와서 올라서기
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Clip") FTPSParkourClip MantleWalk = FTPSParkourClip(0.25f, 0.75f, 1.13f, 0.35f, 0.50f);			// 걷다가·제자리에서 올라서기
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Clip") FTPSParkourClip HurdleHigh = FTPSParkourClip(0.12f, 0.49f, 0.68f, 0.27f, 0.42f, 18.f);	// 공중에서 잡고 넘기 (끝 = 담장을 벗어난 순간)
	UPROPERTY(EditDefaultsOnly, Category = "Parkour|Clip") FTPSParkourClip MantleHigh = FTPSParkourClip(0.58f, 0.93f, 1.10f, 0.70f, 0.87f);			// 공중에서 잡고 올라서기

private:
	//~ [조회]
	// 달려와서 하는 동작의 클립을 시작할 위치 (이미 가까이 있으면 달려오는 구간을 건너뜀)
	float FindStartTime(const FTPSParkourClip& Clip, double StartDistance) const;

	// 넘은 뒤 떨어질 때 클립을 끝낼 위치 (턱에서 DropHeight만큼 내려온 순간)
	float FindDropTime(const FTPSParkourClip& Clip, double DropHeight) const;


	//~=====================================================================
	//~ 충돌 검사 (캡슐의 충돌 채널·응답을 그대로 씀)
	//~=====================================================================

private:
	//~ [조회]
	// 캐릭터(캡슐)를 막는 것이 있는지 쓸어 봄 (Shape를 비우면 선)
	bool Sweep(FHitResult& OutHit, const FVector& Start, const FVector& End, const FCollisionShape& Shape = FCollisionShape(), const FQuat& Rotation = FQuat::Identity) const;

	// 이 바닥 위에 선 캡슐이 들어가는지
	bool FitsStanding(const FVector& Floor, const FVector& FloorNormal) const;

	// 선 자세의 캡슐 절반 높이 (앉아 있어도 선 높이)
	float GetStandHalfHeight() const;


	//~=====================================================================
	//~ 확인용 표시
	//~=====================================================================

public:
	//~ [동작]
	// 확인용 표시 (본인 화면, 캐릭터의 Tick이 호출, 콘솔 TPS.Parkour.Debug 1일 때만)
	void DrawDebug() const;
};

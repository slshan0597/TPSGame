// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Item/Weapon/TPSWeaponComponent.h"
#include "Item/Weapon/TPSWeaponTypes.h"
#include "TPSWeaponAimComponent.generated.h"

/**
 * 조준점 트레이스 결과 (조준 컴포넌트 내부, 호출한 프레임 안에서만 사용)
 *	- Point		: 조준점 (총신이 겨눌 곳, 총구 가림 비교 기준), 아무것도 안 맞으면 사거리 끝
 *	- Normal	: 조준점 면의 법선 (아무것도 안 맞으면 0, 캐릭터 AO가 같은 면 판단)
 *	- Target	: 조준 대상 (총구 가림이 "조준한 대상에 맞는지" 비교)
 *				  캐릭터는 크로스헤어 정중앙이 몸(피직스 에셋)에 맞았을 때만, 캡슐만 맞았으면(팔·다리 사이) 없음, 월드 물체는 그 물체, 아무것도 없으면 nullptr
 */
struct FTPSAimTraceResult
{
	FVector		  Point  = FVector::ZeroVector;
	FVector		  Normal = FVector::ZeroVector;
	const AActor* Target = nullptr;
};

/**
 * 무기 조준 (무기가 기본 컴포넌트로 가짐, 계산만 하고 복제하지 않음)
 *	- 조준선			: 조준 시점(카메라·컨트롤러, 다른 화면은 복제된 조준 시점) + 조준점 트레이스
 *							-> 캐릭터 AO·상체 보정(조준점), 조준 시점 복제·서버 상태 기록, 서버 검증(조준선·사거리)이 사용
 *	- 총구 가림			: 조준점과 총신이 실제로 맞힐 곳을 비교 -> HUD 표시, 사격 제한(TooClose)
 *	- 다른 곳이 맡는 것	: 무기 = 총구 위치·사격 방향, 사격 컴포넌트 = 총신이 겨눌 점(영점·총구 튐)·반동·탄도·서버 검증
 *	- 설정				: 무기 BP의 컴포넌트 패널에서 이 컴포넌트(AimComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSWeaponAimComponent : public UTPSWeaponComponent
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	UTPSWeaponAimComponent();


	//~=====================================================================
	//~ 조준선과 조준점
	//~=====================================================================

public:
	//~ [조회]
	/**
	 * 조준점 계산 (상체 조준, 총구 가림 표시 공용)
	 *	- 내 캐릭터·서버의 AI·서버가 보는 원격 플레이어	: 카메라 위치 + 컨트롤러 회전 기준
	 *	- 클라이언트 화면의 다른 플레이어					: 서버가 복제한 조준 시점 기준 (쏜 사람 화면과 같은 조준선)
	 *	- 'BlueprintPure = false'							: 실행 핀이 있는 노드로 만듦 (호출할 때마다 트레이스가 실행되므로 한 번만 부르고 변수로 저장해서 사용)
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Aim")
	FVector GetAimPoint() const;

	// 조준점 + 맞은 면의 법선 (아무것도 맞지 않으면 법선 = 0, 캐릭터 AO가 같은 면이 이어지는지 판단할 때 사용)
	FVector GetAimPointAndNormal(FVector& OutNormal) const;

	// 들고 있는 캐릭터가 정조준 중인지 (조준 단계는 다른 화면에도 복제됨, 사격 컴포넌트도 사용)
	bool IsOwnerScoped() const;

	// 화면 가운데에 보이는 것까지의 거리 (cm, 조준 시점부터, 정조준에서도 실제로 잰 거리, 호출할 때마다 트레이스)
	float GetViewDepth() const;

	// 조준 시점 (위치 + 방향), GetAimPoint의 트레이스 기준과 같음 (캐릭터 AO의 부드러운 조준, 조준 시점 복제, 서버 검증도 사용)
	void GetAimView(FVector& OutLocation, FVector& OutDirection) const;

	// 조준점을 찾는 최대 거리 (서버 검증의 기대 방향 깊이 범위도 사용)
	float GetAimRange() const { return AimRange; }

	// 총구 앞 최소 조준 깊이 (캐릭터 상체 보정이 겨누는 점, 서버 검증의 기대 방향 깊이 범위가 같은 값을 사용)
	float GetMinAimDepth() const { return MinAimDepth; }

protected:
	//~ [설정]
	// 조준점을 찾는 최대 거리 (먼 목표도 실제 지점을 찾아야 총신이 정확히 향함, 총알 사거리는 탄도로 결정)
	UPROPERTY(EditDefaultsOnly, Category = "Aim") float AimRange = 100000.f;

	// 총구 앞 최소 조준 깊이 (cm)
	//	- 조준점이 총구 앞으로 이보다 가까우면(벽·캐릭터에 붙음) 이 깊이의 점을 겨눔 -> 근접에서 총신이 과하게 꺾이지 않음
	//	- 서버 검증도 같은 값으로 기대 방향을 계산 (값이 다르면 원격 플레이어의 근접 사격이 방향 오차로 거부됨)
	//	- 앉아서 발밑을 보면 총구와 바닥 사이가 약 14cm까지 줄어듦 -> 이보다 많이 크면 총이 바닥 속을 겨눠 크로스헤어와 어긋남
	UPROPERTY(EditDefaultsOnly, Category = "Aim", meta = (ClampMin = "1")) float MinAimDepth = 15.f;

	// 조준점 확인용 표시 (내 캐릭터만, 조준점을 정한 층: 초록 = 외부, 노랑 = 캡슐, 빨강 = 몸)
	UPROPERTY(EditDefaultsOnly, Category = "Aim|Debug") bool bDrawAimPointDebug = false;

private:
	//~ [조회]
	// 시점 위치/방향에서 조준점·법선·조준 대상을 찾는 트레이스 (몸 -> 캡슐 -> 외부)
	FTPSAimTraceResult TraceAimPoint(const FVector& ViewLocation, const FVector& ViewDirection) const;


	//~=====================================================================
	//~ 총구 가림 (조준점과 총신이 실제로 맞힐 곳 비교)
	//~=====================================================================

public:
	//~ [조회]
	/**
	 * 총구 가림 상태 (HUD 표시, 사격 제한 공용)
	 *	- Blocked / TooClose면 탄이 맞을 위치를 OutBlockPoint, 맞을 면의 법선을 OutBlockNormal로 반환
	 *	- 호출할 때마다 트레이스 최대 3번 (총신 + 조준점 + 사격 방향)
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Aim")
	ETPSMuzzleBlockState GetMuzzleBlockState(FVector& OutBlockPoint, FVector& OutBlockNormal) const;

protected:
	//~ [설정]
	// 총구 가림 판정 (총신이 실제로 맞힐 곳 기준)
	//	- Tolerance			: 조준점보다 이만큼 이상 앞에서 막혀야 "앞에 장애물"로 봄 (조준점 표면 자체는 장애물이 아님)
	//	- TooCloseDistance	: 앞의 장애물이 총구에서 이 거리 안이면 사격 불가
	//	- MaxDistance		: 총구에서 총신 방향으로 이 거리까지만 검사 (더 먼 곳은 카메라·총구 위치 차이로 생기는 어긋남이 작아 표시하지 않음)
	//	- AngleTolerance	: 맞힐 곳이 카메라에서 볼 때 조준점과 이 각도(도)보다 벌어지면 표시 (비스듬한 면의 아주 작은 총신 오차는 무시, 반동으로 생긴 어긋남은 더해서 제외)
	UPROPERTY(EditDefaultsOnly, Category = "Aim|Muzzle Block") float MuzzleBlockTolerance	   = 10.f;
	UPROPERTY(EditDefaultsOnly, Category = "Aim|Muzzle Block") float MuzzleTooCloseDistance    = 15.f;
	UPROPERTY(EditDefaultsOnly, Category = "Aim|Muzzle Block") float MuzzleBlockMaxDistance    = 500.f;
	UPROPERTY(EditDefaultsOnly, Category = "Aim|Muzzle Block") float MuzzleBlockAngleTolerance = 0.5f;
};

// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/TPSCharacterComponent.h"
#include "TPSCharacterAimSyncComponent.generated.h"

// 서버 상태 기록 한 칸 (원격 플레이어의 발사 요청을 쏜 시각의 상태로 검사하기 위해 서버가 매 Tick + 클라이언트 이동을 처리할 때마다 저장)
struct FTPSServerStateSample
{
	float	Time		  = 0.f;
	FVector ViewLocation  = FVector::ZeroVector;	// 조준 시점 (카메라 위치)
	FVector ViewDirection = FVector::ForwardVector;	// 조준 방향 (컨트롤러 회전)
	FVector ActorLocation = FVector::ZeroVector;	// 캐릭터 위치 (출발점 거리 검사)
	float	ReadyElapsed  = -1.f;					// 사격 가능이 된 뒤 지난 시간 (초, -1 = 사격 불가)
	float	AimTurnSpeed  = 0.f;					// 조준 회전 속도 (도/초, 비조준 허용치)
};

// 다른 화면에 보내는 조준 시점 (서버가 매 Tick 갱신, 쏜 사람 본인은 받지 않음)
//	- 'FVector_NetQuantize10'		: 0.1cm 단위로 줄여서 전송
//	- 'FVector_NetQuantizeNormal'	: 길이 1인 방향을 성분마다 16비트로 전송 (약 0.002°)
USTRUCT()
struct FTPSRepAimView
{
	GENERATED_BODY()

	UPROPERTY() FVector_NetQuantize10	  ViewOffset = FVector_NetQuantize10(FVector::ZeroVector);		// 카메라 위치 - 캐릭터 위치 (조준 회전 기준)
	UPROPERTY() FVector_NetQuantizeNormal Direction = FVector_NetQuantizeNormal(FVector::ZeroVector);	// 조준 방향 (0이면 아직 받지 못함)
};

/**
 * 캐릭터 조준 동기화 (캐릭터가 기본 컴포넌트로 가짐, 서버가 아는 이 캐릭터의 조준을 기록하고 다른 화면에 전달)
 *	- 서버 사격 검증 기록	: 서버가 매 Tick + 원격 플레이어의 이동마다 조준선·위치·사격 가능 후 지난 시간·조준 회전 속도를 기록
 *							  -> 무기의 사격 검증(사격 컴포넌트의 FTPSWeaponShotValidator)이 원격 플레이어의 발사 요청을 쏜 시각의 상태로 검사 (되감기)
 *	- 다른 화면 조준 시점	: 서버가 조준 시점을 보내고(쏜 사람 본인 제외), 클라이언트 화면의 다른 플레이어는 받은 값을 부드럽게 따라감
 *							  -> 무기의 조준 컴포넌트(GetAimView)가 사용
 *	- 갱신은 캐릭터의 Tick이 호출 (컴포넌트 Tick 없음 -> 캐릭터 Tick 안의 순서가 그대로), 이동마다 기록은 BeginPlay에서 캐릭터의 이동 알림에 연결
 *	- 무기와 따로 둠: 기록하는 값이 모두 캐릭터의 것(카메라·컨트롤러 회전, 위치, 사격 가능 상태) -> 무기를 바꿔도 기록이 이어짐
 *	- 설정: 캐릭터 BP의 컴포넌트 패널에서 이 컴포넌트(AimSyncComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSCharacterAimSyncComponent : public UTPSCharacterComponent
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	UTPSCharacterAimSyncComponent();

protected:
	virtual void BeginPlay() override;

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;


	//~=====================================================================
	//~ 서버 사격 검증 기록 (서버)
	//~=====================================================================

public:
	//~ [동작]
	// 사격 검증 상태 기록 (캐릭터의 Tick이 호출: 사격 가능 시작 시각·조준 회전 속도·상태 기록)
	void UpdateServerFireState(float DeltaSeconds);

	//~ [조회]
	/**
	 * 서버 사격 검증 (서버가 매 Tick 기록, 원격 플레이어의 발사 요청을 쏜 시각의 상태로 검사 = 되감기)
	 *	- GetServerReadyElapsed		: 지금 사격 가능이 된 뒤 지난 시간 (초, -1 = 사격 불가)
	 *	- GetServerAimTurnSpeed		: 지금 조준 회전 속도 (도/초)
	 *	- GetServerStateHistory		: 최근 ServerStateHistoryTime초의 상태 기록 (오래된 것부터)
	 *	- GetServerStateHistoryTime	: 되감을 수 있는 최대 시간 (이보다 오래전에 쏜 발은 거부)
	 */
	float GetServerReadyElapsed()	  const;
	float GetServerAimTurnSpeed()	  const { return ServerAimTurnSpeed; }
	float GetServerStateHistoryTime() const { return ServerStateHistoryTime; }

	const TArray<FTPSServerStateSample>& GetServerStateHistory() const { return ServerStateHistory; }

protected:
	//~ [설정]
	// 서버 상태 기록 시간 (초, 되감을 수 있는 최대 시간 = 발사 요청이 이만큼 늦게 도착해도 쏜 시각의 상태로 검사)
	//	- 길수록 심한 지연에도 정상 사격이 통과하지만, 쉬었다가 과거 시각으로 몰아 보내는 조작 여지도 커짐
	UPROPERTY(EditDefaultsOnly, Category = "AimSync|Validation")
	float ServerStateHistoryTime = 1.f;

private:
	//~ [이벤트]
	// 서버가 클라이언트의 이동 하나를 처리할 때마다 엔진이 호출 (캐릭터의 OnCharacterMovementUpdated, 원격 플레이어의 상태 기록)
	//	- 이동 정보가 늦게·몰려 도착해 한 프레임에 여러 개 처리돼도 각각의 조준이 기록됨
	UFUNCTION()
	void HandleServerMovementUpdated(float DeltaSeconds, FVector OldLocation, FVector OldVelocity);

	//~ [상태]
	// 서버 사격 검증 상태 (서버 전용)
	bool	 bServerFireStateInitialized = false;
	bool	 bServerCanFire				 = false;					// 지난 Tick의 사격 가능 여부
	float	 ServerFireAllowedSince		 = -1000.f;					// 사격 가능이 된 시각
	FRotator LastServerAimRotation		 = FRotator::ZeroRotator;
	float	 ServerAimTurnSpeed			 = 0.f;
	FVector	 ServerCameraOffset			 = FVector::ZeroVector;		// 조준 시점 - 캐릭터 위치 (컨트롤러 회전 기준, Tick마다 갱신, 이동마다 기록할 때 조준 시점 계산)

	TArray<FTPSServerStateSample> ServerStateHistory;	// 최근 상태 기록 (오래된 것부터)


	//~=====================================================================
	//~ 다른 화면 조준 시점 (서버가 보냄 -> 다른 화면이 따라감)
	//~=====================================================================

public:
	//~ [동작]
	// 서버: 다른 화면에 보낼 조준 시점 (캐릭터의 Tick이 호출)
	void UpdateReplicatedAimView();

	// 클라이언트 화면의 다른 플레이어: 받은 조준 시점을 부드럽게 따라감 (캐릭터의 Tick이 호출)
	void UpdateProxyAimView(float DeltaSeconds);

	//~ [조회]
	// 클라이언트 화면의 다른 플레이어 조준 시점 (서버가 복제한 값을 부드럽게 따라간 것, 무기의 GetAimView가 사용, 아직 받지 못했으면 false)
	bool GetProxyAimView(FVector& OutLocation, FRotator& OutRotation) const;

protected:
	//~ [설정]
	// 다른 화면에서 받은 조준 시점을 따라가는 속도 (복제 간격의 계단을 메움, 클수록 빠르고 덜 부드러움)
	UPROPERTY(EditDefaultsOnly, Category = "AimSync|Replication")
	float ProxyAimInterpSpeed = 20.f;

private:
	//~ [상태]
	UPROPERTY(Replicated) FTPSRepAimView RepAimView;	// 서버가 보내는 값

	FRotator ProxyAimRotation   = FRotator::ZeroRotator;	// 받은 조준 방향을 부드럽게 따라간 값 (클라이언트)
	FVector	 ProxyAimViewOffset = FVector::ZeroVector;		// 받은 카메라 오프셋을 부드럽게 따라간 값 (클라이언트)
	bool	 bHasProxyAimView	= false;					// 처음 받은 값으로 맞췄는지
};

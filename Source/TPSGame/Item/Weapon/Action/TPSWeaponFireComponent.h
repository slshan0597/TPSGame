// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Item/Weapon/TPSWeaponComponent.h"
#include "Item/Weapon/TPSWeaponTypes.h"
#include "Item/Weapon/Action/TPSWeaponRecoil.h"
#include "Item/Weapon/Action/TPSWeaponShotValidator.h"
#include "Engine/NetSerialization.h"
#include "TPSWeaponFireComponent.generated.h"

class AController;
class APlayerController;

/**
 * 사격 (무기가 기본 컴포넌트로 가짐, 서버 권한 방식)
 *	- 연사 타이밍과 사격 방향(총구 위치 + 총신 방향)은 발사하는 쪽(로컬 플레이어 / 서버 AI)에서 계산
 *	- 사격 방향은 이번 프레임 애니메이션이 끝난 뒤 측정 (Tick, TG_PostUpdateWork)
 *	- 서버는 받은 위치·방향을 검증한 뒤(FTPSWeaponShotValidator) 판정용 총알 발사, 탄약 차감 (비행·명중·데미지는 UTPSBulletBallisticsSubsystem)
 *	- 화면용 총알: 쏜 사람은 즉시, 다른 사람은 Multicast로 받아서 발사 (데미지 없음)
 *	- 복제: 사격 모드(모두)·처리한 발 번호(본인)·사격 시드(처음 한 번), 무기 액터의 일부라 탄약 컴포넌트의 총 상태와 같은 갱신에 도착
 *	- 설정: 무기 BP의 컴포넌트 패널에서 이 컴포넌트(FireComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSWeaponFireComponent : public UTPSWeaponComponent
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	UTPSWeaponFireComponent();

	virtual void TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps)							   const override;

protected:
	virtual void BeginPlay() override;


	//~=====================================================================
	//~ 서버 기록과 예측 (발 번호, 서버 검증)
	//~=====================================================================

public:
	//~ [동작]
	// 서버 검증 기록(발 번호·발사 예산·시계 차·검증 전용 반동) 초기화 (무기의 주인이 바뀌면 무기의 SetOwner가 호출)
	void ResetServerShotRecords();

	//~ [조회]
	// 서버가 아직 처리하지 않은 내 발 수 (탄약 컴포넌트의 예측, 쏜 사람 클라이언트, 서버(호스트·AI 포함)와 다른 사람 화면은 0)
	int32 GetPendingShots() const;

protected:
	//~ [설정]
	// 서버 검증 (설정 설명은 FTPSWeaponShotValidationSettings, 'ShowOnlyInnerProperties': 구조체 안 항목을 바로 펼쳐 표시)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation", meta = (ShowOnlyInnerProperties))
	FTPSWeaponShotValidationSettings ValidationSettings;

private:
	//~ [상태]
	UPROPERTY(Replicated) int32	LastProcessedShotIndex = -1;	// 서버가 처리한(통과·거부 모두) 마지막 발 번호 (쏜 사람에게만, 예측 탄 수의 기준)
	UPROPERTY(Replicated) int32	ShotSeed			   = 0;		// 사격 무작위 시드 (반동·정밀도, 서버가 정해 처음 한 번 복제)

	int32 LocalShotIndex = 0;	// 쏜 발 수 (다음 발 번호, 쏜 사람 쪽)
	float BarrelLength	 = 0.f;	// 손잡이(무기 위치) -> 총구 거리 (서버의 사격 경로 검사, 무기 고유값)

	// 서버 사격 검증 (서버 기록과 판정, 쏘는 쪽 계산을 다시 하므로 이 컴포넌트의 설정·계산 함수를 직접 읽게 friend로 허용)
	FTPSWeaponShotValidator ShotValidator;

	friend struct FTPSWeaponShotValidator;


	//~=====================================================================
	//~ 사격 모드 (조정간)
	//~=====================================================================

public:
	//~ [동작]
	// 장착 / 떨어뜨림 (서버 전용, 캐릭터가 호출)
	//	- OnEquipped	: 사격 모드가 안전이면 기본 모드로 (등에 맸다가 다시 들면 고른 모드 유지)
	//	- OnUnequipped	: 손에서 떠나면 방아쇠·사격 자세를 처음으로 (모든 화면, 장비 컴포넌트가 호출)
	//	- OnDropped		: 바닥에 떨어뜨리면 안전으로 (줍기 단계에서 호출)
	void OnEquipped();
	void OnUnequipped();
	void OnDropped();

	// 사격 모드를 목록 순서대로 다음 모드로 (서버, 캐릭터의 ServerCycleFireMode가 호출, 안전은 건너뜀)
	void CycleFireModeOnServer();

	//~ [조회]
	// 사격 모드 (조정간)
	//	- GetFireModeAngle	: 해당 모드의 레버 각도 (이 무기에 없는 모드면 0)
	UFUNCTION(BlueprintPure, Category = "Weapon|FireMode")
	ETPSFireMode GetFireMode() const { return FireMode; }

	float GetFireModeAngle(ETPSFireMode Mode) const;

protected:
	//~ [설정]
	// 조정간 (레버 회전 규칙은 무기의 무기 리그 규칙)
	//	- FireModes			: 이 무기에 있는 모드와 레버 순서 (배열 순서 = 레버 순서, 없는 모드는 넣지 않음), 칸마다 레버 각도 (도, 메시 X축, + = 내림)
	//	- DefaultFireMode	: 장착할 때 모드 (목록에 없으면 안전이 아닌 첫 모드)
	//	- BurstCount		: 점사 발 수 (점사가 있는 무기만 사용)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|FireMode") TArray<FTPSFireModeSetting> FireModes;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|FireMode") ETPSFireMode				  DefaultFireMode = ETPSFireMode::Auto;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon|FireMode", meta = (ClampMin = "2", ClampMax = "3")) int32 BurstCount = 3;

private:
	//~ [이벤트]
	// 사격 모드가 바뀜 (클라이언트: 복제 알림, 서버: CycleFireModeOnServer가 직접 호출, OldMode: 바뀌기 전 모드)
	UFUNCTION()
	void OnRep_FireMode(ETPSFireMode OldMode);

	//~ [조회]
	// 이 무기에 있는 모드인지
	bool HasFireMode(ETPSFireMode Mode) const;

	//~ [상태]
	// 현재 사격 모드 (서버가 정함, 모두에게 복제 -> 레버 각도, 생성 직후·바닥은 안전)
	UPROPERTY(ReplicatedUsing = OnRep_FireMode) ETPSFireMode FireMode = ETPSFireMode::Safe;


	//~=====================================================================
	//~ 방아쇠 (쏘는 쪽: 언제 몇 발을 쏠지)
	//~=====================================================================

public:
	//~ [동작]
	/**
	 * 방아쇠 (조작 주체: 로컬 플레이어 / 서버 AI)
	 *	- StartFire			: 방아쇠 당김 (누를 때 한 번). 사격 가능 상태에서 누르면 그 누름은 최소 한 발 보장 (점사 + FullBurst면 점사 발 수)
	 *						  쏠 탄이 없으면(약실이 비었거나 탄창 없음) 빈 격발 한 번 (마지막 발·이전 빈 격발 뒤 발사 간격이 지났을 때만)
	 *	- StopFire			: 방아쇠 놓음. 사격 자세 유지 시간 시작
	 *	- CancelFire		: 높은 우선순위 상태(공중·상체 동작·사망 등)로 사격이 불가능해졌을 때 보장한 발과 사격 자세 유지를 취소
	 *						  (방아쇠를 계속 누르고 있으면 다시 가능해질 때 이어서 사격)
	 *	- WantsFireStance	: 사격 자세가 필요한지 (방아쇠 누름 + 탄 있음 / 보장한 발 남음 / 사격 자세 유지 시간 안)
	 *						  -> 캐릭터의 사격 상태·달리기 양보·자동 재장전 대기
	 *	- IsTriggerActive	: 쏘는 중인지 (방아쇠를 누르고 있거나 보장한 발이 남음, 놓은 뒤 사격 자세 유지 시간은 제외)
	 *						  -> 쏘는 동안 사격 모드 변경 막기
	 */
	void StartFire();
	void StopFire();
	void CancelFire();
	bool WantsFireStance() const;
	bool IsTriggerActive() const { return bTriggerHeld || OwedShots > 0; }

	// 이어진 사격의 발 수를 꺼내고 0으로 (사격 자세가 유지되는 동안 쏜 발, 모드·누름과 무관)
	//	- 캐릭터가 사격 자세가 끝나는 순간 꺼내 사격 종료 보이스를 판단
	int32 ConsumeStanceShots();

	//~ [조회]
	// 발사 간격 (무기 애니메이션의 노리쇠·방아쇠가 사용)
	float GetTimeBetweenShots() const { return TimeBetweenShots; }

protected:
	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Stats") float RoundPerMinute		= 600.f;	// 분당 발사 수
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Stats") float FireStanceHoldTime = 0.3f;		// 마지막 발(또는 방아쇠를 놓은 때) 뒤 사격 자세 유지 시간 (이 동안 달리기·자동 재장전을 미루고, 다시 누르면 준비 시간 없이 바로 사격)

private:
	//~ [동작]
	// 방아쇠 처리 (Tick에서 호출, 이번 프레임 애니메이션이 끝난 뒤): 쏠 이유·발 수 제한·연사 간격·준비 상태를 확인해 발사
	void UpdateTrigger();

	//~ [조회]
	// 한 번 누름에 쏠 수 있는 최대 발 수 (단발 1, 점사 BurstCount, 연사 제한 없음, 안전 0)
	int32 GetMaxShotsPerPress() const;

	AController* GetOwnerController() const;

	//~ [상태]
	float TimeBetweenShots = 0.1f;

	// 방아쇠 상태 (쏘는 쪽 전용, 복제 안 함)
	//	- bTriggerHeld		: 방아쇠를 누르고 있음
	//	- ShotsThisPress	: 이번 누름에 쏜 발 수 (단발·점사 제한)
	//	- OwedShots			: 이번 누름에 보장한, 아직 못 쏜 발 수 (준비 시간 중 놓아도 쏨)
	//	- NextShotTime		: 다음 발(빈 격발 포함)을 쏠 수 있는 시각 (연사 간격, 연타로 연사 속도를 넘지 않게)
	//	- FireStanceUntil	: 사격 자세를 유지하는 시각 (마지막 발 + FireStanceHoldTime, 탄이 있을 때는 놓은 때 + FireStanceHoldTime)
	//	- StanceShots		: 이어진 사격의 발 수 (사격 자세가 유지되는 동안, 캐릭터가 사격 자세가 끝날 때 꺼내 감)
	bool  bTriggerHeld	  = false;
	int32 ShotsThisPress  = 0;
	int32 OwedShots		  = 0;
	float NextShotTime	  = -1000.f;
	float FireStanceUntil = -1000.f;
	int32 StanceShots	  = 0;


	//~=====================================================================
	//~ 발사 (방향 측정 -> 서버 -> 판정용 총알 -> 다른 화면)
	//~=====================================================================

public:
	//~ [동작]
	// 발사 요청 검증 후 판정용 총알 발사 (서버, 캐릭터의 ServerFireWeapon이 호출, ClientTime: 쏜 시각, 쏘는 쪽 시계 / 호스트·AI는 무시)
	void HandleShot(const FVector& ShotOrigin, const FVector& ShotDirection, int32 ShotIndex, float ClientTime);

protected:
	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Ballistics") float BulletLifetime = 3.f;	// 총알이 사라지기까지 시간 (초)

	// 총알 경로 디버그 표시
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|FX") bool bDrawDebugTrace = false;

private:
	//~ [동작]
	// 사격 방향을 측정해 서버로 보냄 (UpdateTrigger에서 호출, 실제로 쐈으면 true / 총구가 장애물에 너무 가까우면 false)
	bool PerformLocalFire();

	/**
	 * 네트워크 함수 (RPC - Remote Procedure Call)
	 *	- 호출은 한 컴퓨터에서 하지만, 실제 실행은 서버나 다른 클라이언트에서 일어남
	 *	- 발사·재장전 요청(클라이언트 -> 서버)은 캐릭터의 ServerFireWeapon·ServerReloadWeapon (상태 변경 요청과 같은 채널이라 순서가 보장됨)
	 *	- 컴포넌트의 RPC는 컴포넌트가 복제될 때만 동작 (생성자의 SetIsReplicatedByDefault)
	 */

	 // 'NetMulticast'	: 서버에서 호출하면 서버 자신과 접속한 모든 클라이언트에서 실행
	 // 'Unreliable'		: 도착을 보장하지 않음, 대신 빠르고 네트워크 부담이 적음 (화면용이라 빠져도 판정에는 영향 없음)
	 // bChambered		: 쏜 뒤 약실에 다음 탄이 올라왔는지 (다른 화면의 노리쇠가 복귀하며 새 탄을 싣는지, 약실 상태는 본인에게만 복제되므로 발마다 함께 보냄)
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastFireEffects(FVector_NetQuantize ShotOrigin, FVector_NetQuantizeNormal ShotDirection, int32 ShotIndex, bool bChambered);

	// 총알 발사 (bAuthoritative: 서버 판정용 = 데미지, 아니면 화면용, ShotIndex: 발 번호 -> 예광탄 주기)
	void SpawnBullet(const FVector& Origin, const FVector& Direction, bool bAuthoritative, int32 ShotIndex);

	//~ [상태]
	float LastLocalFireTime = -1000.f;


	//~=====================================================================
	//~ 탄도 (총구 속도, 영점, 정밀도)
	//~=====================================================================

public:
	//~ [조회]
	// 총신이 겨눌 점 (상체 보정의 목표) = 조준점 + 영점 + 총구 튐
	FVector GetBarrelAimPoint(const FVector& AimPoint) const;

	// 영점 거리 (cm, 정조준에서 겨누는 거리로 조준 컴포넌트가 사용)
	float GetZeroDistance() const { return ZeroDistance; }

	// 정조준에서 탄이 총신보다 위로 나가는 각도 (도, 조준기를 영점에 맞춰 둔 각도, 정조준이 아니면 0)
	float GetSightElevation() const;

protected:
	//~ [설정]
	// 탄도 (탄 자체의 값(기준 총구 속도·공기저항)은 탄약 조각, 여기는 총의 값)
	//	- MuzzleVelocityScale	: 총구 속도 배율 (실제 총구 속도 = 탄약 기준 총구 속도 x 이 값, 총열이 기준보다 짧으면 1보다 작게, 1 = 탄약 측정 기준 총열)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Ballistics", meta = (ClampMin = "0.1")) float MuzzleVelocityScale = 1.f;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Ballistics") float ZeroDistance = 10000.f;	// 영점 거리 (cm, 100m: 이 거리에서 크로스헤어에 맞음, 가까우면 약간 위, 멀면 아래)

	// 정밀도 (총·탄 자체의 오차, 반동과 별개)
	//	- 탄착군 지름 각도 (MOA: 1/60도, 100m에서 약 2.9cm), 사격 방향을 이 원뿔 안에서 흩뜨림
	//	- 서버가 시드 + 발 번호로 적용 -> 쏜 사람 화면도 같은 값, 조작으로 없앨 수 없음
	//	- 추후 탄약 등급·부착물(총열 등) 배율을 GetAccuracyMOA에서 곱함
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Ballistics") float AccuracyMOA = 2.f;

private:
	//~ [조회]
	// 실제 총구 속도 (cm/s, 탄약 기준 총구 속도 x 총구 속도 배율, 탄약 설정이 없으면 0)
	float GetMuzzleVelocity() const;

	// 영점 거리까지의 낙차를 메우려고 들어 올릴 각도의 tan (탄약이 없으면 0)
	float GetZeroTangent() const;

	// 영점을 적용한 조준점 (출발점 -> 조준점 방향을 영점 거리에서 크로스헤어에 맞도록 위로 올림)
	FVector GetZeroedAimPoint(const FVector& Origin, const FVector& AimPoint) const;

	// 출발점에서 총신이 겨눌 점 (영점 + 총구 튐 BarrelKick, GetBarrelAimPoint는 출발점 = 지금 총구, 튐 = 지금 반동)
	FVector GetBarrelAimPointFrom(const FVector& Origin, const FVector& AimPoint, const FVector2D& BarrelKick) const;

	// 정밀도
	//	- GetAccuracyMOA	: 최종 정밀도 (무기 x 추후 탄약·부착물 배율)
	//	- ApplyDispersion	: 사격 방향을 정밀도 원뿔 안에서 흩뜨림 (시드 + 발 번호 -> 서버·쏜 사람 화면이 같은 값)
	float	GetAccuracyMOA()										   const;
	FVector ApplyDispersion(const FVector& Direction, int32 ShotIndex) const;


	//~=====================================================================
	//~ 반동
	//~=====================================================================

public:
	//~ [조회]
	// 반동으로 총구가 크로스헤어에서 벗어난 정도 (도, 총구 튐 + 비조준 상체가 못 따라온 조준 이동, 적응형 크로스헤어·총구 가림 판정 공용)
	UFUNCTION(BlueprintPure, Category = "Weapon|Recoil")
	float GetRecoilDeviation() const;

	// 지금 총구가 위로 튄 각도 (도, 정조준에서 총이 눈 쪽으로 밀려오는 거리와 기우는 크기에 사용)
	float GetBarrelRise() const { return static_cast<float>(Recoil.GetBarrelKick().X); }

protected:
	//~ [설정]
	// 반동 (설정 설명은 FTPSWeaponRecoilSettings, 'ShowOnlyInnerProperties': 구조체 안 항목을 바로 펼쳐 표시)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Recoil", meta = (ShowOnlyInnerProperties))
	FTPSWeaponRecoilSettings RecoilSettings;

private:
	//~ [조회]
	// 반동 입력
	//	- GetOwnerAimStage			: 주인의 조준 단계 (다른 플레이어에게도 복제됨, AI는 비조준으로 봄)
	//	- IsOwnerADS				: 조준 중인지 (정조준 포함)
	//	- GetRecoilScale			: 수직(X)·수평(Y) 배율 = 이동 중 배율 x 부착물 (추후 손잡이 등)
	//	- GetLocalPlayerController	: 이 컴퓨터가 조종하는 플레이어의 컨트롤러 (조준 이동 대상, AI·다른 사람이면 nullptr)
	ETPSAimStage	   GetOwnerAimStage()		  const;
	bool			   IsOwnerADS()				  const;
	FVector2D		   GetRecoilScale()			  const;
	APlayerController* GetLocalPlayerController() const;

	//~ [상태]
	FTPSWeaponRecoil Recoil;	// 반동 상태와 계산 (총구 튐·조준 이동)
};

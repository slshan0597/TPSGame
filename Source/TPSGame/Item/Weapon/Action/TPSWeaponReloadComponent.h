// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TPSWeaponReloadComponent.generated.h"

class ATPSWeapon;
class UTPSWeaponAmmoComponent;
class UAnimMontage;

/**
 * 재장전 시각표 (재장전 몽타주의 노티파이 위치, 몽타주 시간 초, 노티파이가 없으면 -1)
 *	- 노티파이는 실행하지 않고 위치만 읽음 (애니메이션과 단계 시각을 몽타주 한 곳에서 맞춤)
 *	- 연출용 노티파이(ReloadMagDrop·ReloadMagStow)는 9-5에서 읽음
 */
struct FTPSReloadTimeline
{
	float MagOut	  = -1.f;	// ReloadMagOut		: 탄창이 총에서 빠지는 순간
	float MagGrab	  = -1.f;	// ReloadMagGrab	: 새 탄창을 잡는 순간 (탄창 없는 총의 재개 위치)
	float MagIn		  = -1.f;	// ReloadMagIn		: 탄창이 총에 끼워지는 순간
	float BoltStart   = -1.f;	// ReloadBoltStart	: 노리쇠 구간 시작 (약실만 빈 총의 재개 위치)
	float Bolt		  = -1.f;	// ReloadBolt		: 노리쇠 후퇴 끝 (전진 시작)
	float TacticalEnd = -1.f;	// ReloadTacticalEnd: 전술 재장전의 끝 (전술·빈 탄창 통일 몽타주용)
	float Length	  = 0.f;	// 몽타주 길이 (몽타주가 없으면 0)

	void Read(const UAnimMontage* Montage);
};

/**
 * 재장전 시작 정보 (서버가 시작할 때 정하고 모두에게 복제 -> 각 화면이 같은 몽타주를 같은 위치에서 재생)
 *	- 받은 화면의 재생 위치 = StartPosition + (지금 서버 시각 - ServerStartTime) x PlayRate
 */
USTRUCT()
struct FTPSReloadPlay
{
	GENERATED_BODY()

	UPROPERTY() bool  bTactical		  = false;	// 전술 몽타주인지 (아니면 빈 탄창)
	UPROPERTY() float StartPosition   = 0.f;	// 시작 위치 (몽타주 시간 초)
	UPROPERTY() float PlayRate		  = 1.f;	// 진행 속도 (= 몽타주 재생 속도)
	UPROPERTY() float ServerStartTime = -1.f;	// 시작한 서버 시각 (게임 스테이트의 서버 시계, 새 재장전 구분에도 사용)
};

/**
 * 무기 재장전 (무기가 기본 컴포넌트로 가짐, 서버가 진행하고 재장전 중 여부·시작 정보를 복제 -> 각 화면이 몽타주 재생)
 *	- 요청	: 조작 주체(로컬 플레이어 / 서버 AI)가 RequestReload -> 사격 취소 + 캐릭터의 ServerReloadWeapon -> 서버에서 StartReload
 *	- 시작	: 지금 총 상태로 몽타주와 시작 위치를 정함 (취소된 재장전의 종류를 따로 저장하지 않음)
 *			  탄창 있음·약실 있음 -> 전술 처음 / 탄창 빔·약실 없음 -> 빈 탄창 처음
 *			  탄창 없음 -> 약실 있으면 전술, 없으면 빈 탄창, ReloadMagGrab부터 (없으면 ReloadMagOut)
 *			  탄창에 탄 있음·약실 없음 -> 빈 탄창 ReloadBoltStart부터 (노리쇠만)
 *			  재개 위치는 몽타주 Blend In 시간만큼 앞에서 (블렌드가 끝나는 순간 = 잡는 순간·노리쇠 구간 시작, 앞 구간 경계보다 앞서지 않게)
 *	- 진행	: 진행 시간(몽타주 위치)을 재장전 동안만 Tick으로 더하며 단계 시각을 지나는 순간 총 상태 변경 (서버)
 *			  분리 = ReloadMagOut + 허용 시간, 결합 = ReloadMagIn - 허용 시간, 장전 = ReloadBolt - 허용 시간 (노티파이가 없으면 끝에서)
 *	- 취소	: 캐릭터의 InterruptAction (공중·사망), 진행만 멈추고 총 상태는 그 순간 그대로 -> 다시 시작할 때 시작 규칙이 이어 줌
 *	- 설정	: 무기 BP의 컴포넌트 패널에서 이 컴포넌트(ReloadComponent)를 선택해 지정, 몽타주는 애님 세트
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSWeaponReloadComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTPSWeaponReloadComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps)							const override;

	/**
	 * 재장전 요청 (조작 주체: 로컬 플레이어 / 서버 AI, 캐릭터의 Reload가 호출)
	 *	- 할 것이 없으면 무시, 있으면 보장한 발·사격 자세 유지를 취소하고 서버로 요청 (서버에서 호출하면 바로 실행)
	 *	- 방아쇠를 누르고 있으면 재장전이 끝난 뒤 이어서 사격
	 */
	void RequestReload();

	/**
	 * 서버 처리
	 *	- StartReload	: 재장전 시작 (캐릭터의 ServerReloadWeapon이 호출)
	 *	- CancelReload	: 재장전 취소 (캐릭터의 InterruptAction이 호출)
	 */
	void StartReload();
	void CancelReload();

	/**
	 * 상태
	 *	- IsReloading	: 재장전 중인지 (모두에게 복제 -> 캐릭터의 상체 동작 상태)
	 *	- CanReload		: 지금 재장전할 것이 있는지 (재장전 중 아님 + 총 상태 + 예비 탄약, 쏜 사람 화면은 예측 값 기준)
	 *		- 탄창 없음					: 가능 (예비 탄약이 없으면 빈 탄창이라도 결합)
	 *		- 탄창에 탄 있음 + 약실 빔	: 가능 (노리쇠만)
	 *		- 그 외						: 탄창이 가득 차지 않았고 예비 탄약이 있을 때
	 */
	UFUNCTION(BlueprintPure, Category = "Reload") bool IsReloading() const { return bReloading; }

	bool CanReload() const;

protected:
	/**
	 * 재장전 시간 (초, 0 = 몽타주 그대로)
	 *	- 전술: 처음 ~ ReloadTacticalEnd(없으면 몽타주 끝) / 빈 탄창: 몽타주 전체
	 *	- 값이 있으면 진행 속도를 비례 조절 (시각표도 같은 비율, 9-3부터 몽타주 재생 속도도 같음)
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Reload", meta = (ClampMin = "0")) float TacticalReloadTime = 0.f;
	UPROPERTY(EditDefaultsOnly, Category = "Reload", meta = (ClampMin = "0")) float EmptyReloadTime    = 0.f;

	/**
	 * 상태 확정 허용 시간 (몽타주 시간 초)
	 *	- 분리는 빼는 순간보다 이만큼 늦게, 결합·장전은 끼우는 순간·노리쇠 순간보다 이만큼 일찍 확정
	 *	- 화면은 손이 닿는 실제 순간에 움직이고 상태 확정만 늦거나 빠름 -> 빼는 순간 직후의 취소는 "분리 전"(처음부터), 끼우기 직전의 취소는 "결합됨"
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Reload", meta = (ClampMin = "0")) float StateTolerance = 0.1f;

	// 재장전 시작·단계·완료·취소를 Output Log에 출력 (서버, 측정·디버깅용)
	UPROPERTY(EditDefaultsOnly, Category = "Reload|Debug") bool bLogReload = false;

private:
	// 재장전 단계 (서버에서 총 상태를 바꾸는 순서)
	static constexpr int32 StepRemove  = 0;	// 탄창 분리
	static constexpr int32 StepInsert  = 1;	// 새 탄창 결합
	static constexpr int32 StepChamber = 2;	// 약실 장전
	static constexpr int32 StepCount   = 3;

	ATPSWeapon*				 GetWeapon()		const;
	UTPSWeaponAmmoComponent* GetAmmoComponent() const;

	// 재장전 몽타주 (무기의 애님 세트, 없으면 nullptr)
	UAnimMontage* GetReloadMontage(bool bTactical) const;

	// 단계 실행 (탄약 컴포넌트의 분리·결합·장전)
	void ApplyStep(int32 Step);

	// 재장전 완료 (진행이 끝 시각에 닿음)
	void FinishReload();

	// 로그 (재장전 종류·진행 시간·총 상태)
	void LogReload(const TCHAR* Event) const;

	// 몽타주 재생·정지 (모든 화면, 재장전 상태와 시작 정보를 보고 판단)
	void UpdateReloadMontage();

	UFUNCTION() void OnRep_Reloading();
	UFUNCTION() void OnRep_ReloadPlay();

	UPROPERTY(ReplicatedUsing = OnRep_Reloading)  bool			 bReloading = false;
	UPROPERTY(ReplicatedUsing = OnRep_ReloadPlay) FTPSReloadPlay ReloadPlay;

	// 이 화면에서 마지막으로 재생한 재장전의 서버 시작 시각 (같은 재장전을 두 번 재생하지 않게)
	float PlayedStartTime = -1.f;

	// 진행 (서버 전용, 복제 안 함)
	//	- bTacticalReload		: 이번 재장전이 전술인지 (시작할 때 약실 기준, 몽타주 선택)
	//	- Progress				: 진행 시간 = 몽타주 위치 (초)
	//	- EndTime				: 끝 시각 (몽타주 위치)
	//	- PlayRate				: 진행 속도 (몽타주 시간 / 실제 시간)
	//	- StepTimes·bStepDone	: 단계 시각과 지났는지
	bool  bTacticalReload	   = false;
	float Progress			   = 0.f;
	float EndTime			   = 0.f;
	float PlayRate			   = 1.f;
	float StepTimes[StepCount] = {};
	bool  bStepDone[StepCount] = {};
};

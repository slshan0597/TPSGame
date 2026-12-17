// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TPSWeaponReloadComponent.generated.h"

class ATPSWeapon;
class UTPSWeaponAmmoComponent;

/**
 * 무기 재장전 (무기가 기본 컴포넌트로 가짐, 서버가 진행하고 재장전 중 여부만 복제)
 *	- 요청		: 조작 주체(로컬 플레이어 / 서버 AI)가 RequestReload -> 사격 취소 + 캐릭터의 ServerReloadWeapon -> 서버에서 StartReload
 *	- 시작 규칙	: 지금 총 상태로 판단 (약실에 탄 있음 = 전술 재장전, 약실 빔 = 빈 탄창 재장전)
 *	- 진행		: 지금은 재장전 시간 뒤 한 번에 완료 (9-2에서 단계별 시각표로)
 *	- 총 상태	: 탄약 컴포넌트의 분리·결합·장전을 호출 (탄 수 계산은 탄약 컴포넌트)
 *	- 취소		: 캐릭터의 InterruptAction (공중 등), 지금은 진행만 해제하고 총 상태 변화 없음 (9-2에서 구간별 처리)
 *	- 설정		: 무기 BP의 컴포넌트 패널에서 이 컴포넌트(ReloadComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSWeaponReloadComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTPSWeaponReloadComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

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
	// 재장전 시간 (초, 전술: 시작할 때 약실에 탄 있음 / 빈 탄창: 약실 빔, 9-3에서 몽타주 길이 규칙으로 바뀜)
	UPROPERTY(EditDefaultsOnly, Category = "Reload", meta = (ClampMin = "0.1")) float TacticalReloadTime = 2.f;
	UPROPERTY(EditDefaultsOnly, Category = "Reload", meta = (ClampMin = "0.1")) float EmptyReloadTime	 = 2.5f;

private:
	ATPSWeapon*				 GetWeapon()		const;
	UTPSWeaponAmmoComponent* GetAmmoComponent() const;

	// 재장전 완료 (서버, 타이머): 탄창 교체(노리쇠만이면 생략) + 약실 장전
	void FinishReload();

	UPROPERTY(Replicated) bool bReloading = false;

	// 타이머 핸들
	//	- 언리얼의 타이머는 "몇 초 뒤에, 또는 몇 초마다 함수를 실행"하라는 예약 기능
	//	- 핸들은 그 예약을 가리키는 "번호표", 후에 이 번호표로 예약을 취소할 수 있음
	FTimerHandle FinishTimerHandle;	// 재장전 완료 예약
};

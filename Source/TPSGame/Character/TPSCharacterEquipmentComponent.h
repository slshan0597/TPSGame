// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/TPSCharacterComponent.h"
#include "Character/TPSCharacterTypes.h"
#include "TPSCharacterEquipmentComponent.generated.h"

class ATPSWeapon;
class UAnimMontage;

/**
 * 캐릭터 장비 (캐릭터가 기본 컴포넌트로 가짐, 가진 무기와 지금 손에 든 무기)
 *	- 무기 칸		: 가진 무기 (손에 들지 않아도 그대로 있음, 탄 수·사격 모드는 무기가 스스로 기억)
 *	- 손에 든 무기	: 무기 칸의 무기 중 하나, 없으면 비무장 (사격·재장전·HUD·상체 보정은 모두 캐릭터의 GetWeapon으로 이 값만 봄)
 *	- 넣어 둔 무기	: 몸의 소켓에 붙임, 몸에 표시하는 옵션(bShowStowedItems)이 꺼져 있으면 숨김
 *	- 무기 전환		: 넣기 -> 꺼내기를 차례로 진행 (들고 있지 않으면 넣기를, 꺼낼 무기가 없으면 꺼내기를 건너뜀)
 *	- 동기화		: 서버가 정하고 복제, 바뀌면 모든 화면이 같은 함수(UpdateWeaponPlacement)로 무기를 손과 몸 사이에서 옮김
 *	- 설정			: 캐릭터 BP의 컴포넌트 패널에서 이 컴포넌트(EquipmentComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS))
class TPSGAME_API UTPSCharacterEquipmentComponent : public UTPSCharacterComponent
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	UTPSCharacterEquipmentComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;


	//~=====================================================================
	//~ 무기 칸 (가진 무기)
	//~=====================================================================

public:
	//~ [동작]
	// 무기를 생성해서 칸에 넣고 손에 듦 (서버 전용)
	ATPSWeapon* SpawnAndEquipWeapon(TSubclassOf<ATPSWeapon> WeaponClass);

	// 가진 무기를 모두 없앰 (서버 전용, 캐릭터가 사라질 때)
	void DestroyWeapons();

private:
	//~ [상태]
	// 가진 무기 (서버가 정하고 복제)
	UPROPERTY(ReplicatedUsing = OnRep_Weapons)
	TArray<TObjectPtr<ATPSWeapon>> WeaponSlots;


	//~=====================================================================
	//~ 무기 전환 (넣기 -> 꺼내기)
	//~=====================================================================

public:
	//~ [동작]
	// 꺼내기·넣기 요청 (조작 주체가 호출, 들고 있으면 넣고 비무장이면 꺼냄, 넣기·꺼내기가 끝나고 SwitchInterval이 지날 때까지는 무시)
	void RequestToggleWeapon();

	/**
	 * 끊기·이어 가기 (서버, 캐릭터의 InterruptAction·ResumeAction이 호출)
	 *	- InterruptSwitch	: 하던 넣기·꺼내기를 멈춤 (공중·파쿠르·사망, 체크포인트 전이면 취소, 뒤면 완료)
	 *	- ResumeSwitch		: 취소된 넣기·꺼내기나 빈손으로 공중에서 요청한 꺼내기를 처음부터 시작 (착지 등)
	 */
	void InterruptSwitch();
	void ResumeSwitch();

	//~ [조회]
	// 지금 하는 동작 (None, Stowing, Drawing 중 하나, 캐릭터의 상체 동작 상태가 사용)
	ETPSActionState GetSwitchState() const { return SwitchState; }

protected:
	//~ [설정]
	// 넣기·꺼내기 공통 (이후 수류탄 등 다른 장비도 같은 값)
	//	- SwitchTime		: 동작 하나의 시간 (초, 몽타주를 이 시간에 맞춰 빠르거나 느리게 재생)
	//	- SwitchCheckpoint	: 장비가 손과 몸 사이를 옮겨 가는 순간 (SwitchTime에서의 비율)
	//		- 앞부분: 손이 장비가 있는 자리로 감, 끊기면 취소 (착지하면 처음부터)
	//		- 뒷부분: 몽타주가 풀리며 다음 자세로 (비무장 또는 총 든 자세), 끊기면 완료
	UPROPERTY(EditDefaultsOnly, Category = "Equipment|Switch", meta = (ClampMin = "0.1"))					float SwitchTime	   = 0.5f;
	UPROPERTY(EditDefaultsOnly, Category = "Equipment|Switch", meta = (ClampMin = "0.1", ClampMax = "0.9")) float SwitchCheckpoint = 0.5f;

	// 넣기·꺼내기가 끝난 뒤 다시 전환할 수 있을 때까지 (초, 팔이 내려오거나 총을 든 자세가 보인 뒤에 다음 동작이 시작되게, 전환 입력만 막음)
	UPROPERTY(EditDefaultsOnly, Category = "Equipment|Switch", meta = (ClampMin = "0")) float SwitchInterval = 0.1f;

	// 동작 몽타주 (상체 슬롯, 등에 넣고 꺼냄, 끝나면 마지막 자세로 기다리도록 Enable Auto Blend Out 끔)
	UPROPERTY(EditDefaultsOnly, Category = "Equipment|Switch") TObjectPtr<UAnimMontage> StowMontage;
	UPROPERTY(EditDefaultsOnly, Category = "Equipment|Switch") TObjectPtr<UAnimMontage> DrawMontage;

private:
	//~ [이벤트]
	// 전환 동작이 바뀜 (클라이언트: 복제 알림)
	UFUNCTION()
	void OnRep_SwitchState();

	//~ [동작]
	// 꺼내기·넣기 전환을 서버에 요청
	UFUNCTION(Server, Reliable)
	void ServerToggleWeapon();

	/**
	 * 진행 (서버)
	 *	- StartNextSwitch	: 손에 든 무기와 원하는 무기를 비교해 다음 동작을 시작 (같거나 땅이 아니면 동작 없음)
	 *	- SetSwitchState	: 동작을 바꾸고 체크포인트를 예약
	 *	- PassCheckpoint	: 무기가 손과 몸 사이를 옮겨 감, 남은 시간 뒤 StartNextSwitch
	 */
	void StartNextSwitch();
	void SetSwitchState(ETPSActionState NewState);
	void PassCheckpoint();

	// 지금 동작의 몽타주와 소리 (모든 화면)
	void PlaySwitchMotion();

	//~ [상태]
	// 지금 하는 동작 (서버가 정하고 복제)
	UPROPERTY(ReplicatedUsing = OnRep_SwitchState)
	ETPSActionState SwitchState = ETPSActionState::None;

	// 마지막 입력으로 원하는 무기 (서버만 앎, 비무장이면 nullptr, 손에 든 무기가 이 값과 같아질 때까지 전환)
	UPROPERTY()
	TObjectPtr<ATPSWeapon> TargetWeapon;

	// 다음 순간 예약 (서버, 체크포인트 / 동작 끝 중 하나)
	FTimerHandle SwitchTimer;

	// 마지막 넣기·꺼내기가 끝난 시각 (각 화면의 월드 시각, 다음 전환 입력을 받을 때 확인)
	double SwitchEndTime = -1.0;


	//~=====================================================================
	//~ 손에 든 무기 (손과 몸 사이의 위치)
	//~=====================================================================

public:
	//~ [조회]
	// 지금 손에 든 무기 (비무장이면 nullptr)
	ATPSWeapon* GetCurrentWeapon() const { return CurrentWeapon; }

protected:
	//~ [설정]
	// 넣어 둔 무기 등 몸에 붙는 아이템을 캐릭터에 표시할지 (끔: 붙어 있지만 그리지 않음, 모든 화면이 같음, 이후 홀스터·가방 등도 이 값을 따름)
	UPROPERTY(EditDefaultsOnly, Category = "Equipment")
	bool bShowStowedItems = false;

	// 무기를 붙일 캐릭터 소켓 이름
	//	- WeaponSocketName			: 손에 든 무기 (오른손 뼈)
	//	- StowedWeaponSocketName	: 넣어 둔 무기 (등 뼈)
	UPROPERTY(EditDefaultsOnly, Category = "Equipment") FName WeaponSocketName		 = TEXT("Weapon");
	UPROPERTY(EditDefaultsOnly, Category = "Equipment") FName StowedWeaponSocketName = TEXT("StowedWeapon");

private:
	//~ [이벤트]
	// 가진 무기·손에 든 무기가 바뀜 (클라이언트: 복제 알림)
	UFUNCTION()
	void OnRep_Weapons();

	//~ [동작]
	// 손에 든 무기를 바꿈 (서버)
	void SetCurrentWeapon(ATPSWeapon* Weapon);

	// 가진 무기를 제자리에 둠 (모든 화면, 든 무기는 손에, 나머지는 몸에)
	void UpdateWeaponPlacement();

	//~ [상태]
	// 손에 든 무기 (서버가 정하고 복제, 비무장이면 nullptr)
	UPROPERTY(ReplicatedUsing = OnRep_Weapons)
	TObjectPtr<ATPSWeapon> CurrentWeapon;
};

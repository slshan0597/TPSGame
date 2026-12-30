// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/TPSCharacterComponent.h"
#include "TPSCharacterEquipmentComponent.generated.h"

class ATPSWeapon;

/**
 * 캐릭터 장비 (캐릭터가 기본 컴포넌트로 가짐, 가진 무기와 지금 손에 든 무기)
 *	- 무기 칸		: 가진 무기 (손에 들지 않아도 그대로 있음, 탄 수·사격 모드는 무기가 스스로 기억)
 *	- 손에 든 무기	: 무기 칸의 무기 중 하나, 없으면 비무장 (사격·재장전·HUD·상체 보정은 모두 캐릭터의 GetWeapon으로 이 값만 봄)
 *	- 넣어 둔 무기	: 몸의 소켓에 붙임, 몸에 표시하는 옵션(bShowStowedItems)이 꺼져 있으면 숨김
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
	//~ 손에 든 무기 (꺼내기·넣기)
	//~=====================================================================

public:
	//~ [동작]
	// 꺼내기·넣기 요청 (조작 주체가 호출, 들고 있으면 넣고 비무장이면 꺼냄)
	void RequestToggleWeapon();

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
	// 손에 들 무기를 서버에 요청 (nullptr = 비무장)
	UFUNCTION(Server, Reliable)
	void ServerEquipWeapon(ATPSWeapon* Weapon);

	// 손에 든 무기를 바꿈 (서버)
	void SetCurrentWeapon(ATPSWeapon* Weapon);

	// 가진 무기를 제자리에 둠 (모든 화면, 든 무기는 손에, 나머지는 몸에)
	void UpdateWeaponPlacement();

	//~ [상태]
	// 손에 든 무기 (서버가 정하고 복제, 비무장이면 nullptr)
	UPROPERTY(ReplicatedUsing = OnRep_Weapons)
	TObjectPtr<ATPSWeapon> CurrentWeapon;
};

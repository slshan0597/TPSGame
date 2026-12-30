// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Item/Weapon/TPSWeaponComponent.h"
#include "TPSWeaponAmmoComponent.generated.h"

/**
 * 총에 든 탄 (무기가 기본 컴포넌트로 가짐, 서버가 바꾸고 복제)
 *	- 총 상태	: 탄창 장착 여부·탄창 탄 수·약실 탄 여부 (탄종은 무기의 탄약 아이템, 예비 탄약은 주인의 인벤토리)
 *	- 사격		: 사격 컴포넌트가 쏠 수 있는지 묻고(탄창 있음 + 약실 장전), 서버가 발사를 받아들이면 한 발 소비
 *	- 재장전	: 재장전 컴포넌트가 분리·결합·장전을 호출 (이 컴포넌트는 재장전 과정을 모름)
 *	- 예측		: 쏜 사람 클라이언트는 서버가 아직 처리하지 않은 내 발(사격 컴포넌트의 GetPendingShots)까지 반영
 *	- 복제		: 탄창 장착 여부는 모두에게(탄창 표시: 재장전이 아닐 때 총의 탄창), 탄창 탄 수·약실은 본인에게만
 *	- 설정		: 무기 BP의 컴포넌트 패널에서 이 컴포넌트(AmmoComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSWeaponAmmoComponent : public UTPSWeaponComponent
{
	GENERATED_BODY()

public:
	UTPSWeaponAmmoComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	// 처음 상태 (서버): 탄창 가득 + 약실 장전 = 탄창 크기 + 1
	virtual void BeginPlay() override;

public:
	//~ [조회]
	/**
	 * 총 상태 (쏜 사람 클라이언트는 예측 값)
	 *	- HasMagazine		: 탄창이 꽂혀 있는지
	 *	- GetMagazineAmmo	: 탄창 안 탄 수
	 *	- IsChambered		: 약실에 탄이 있는지
	 *	- GetCurrentAmmo	: 총에 든 탄 = 탄창 + 약실 (최대 탄창 크기 + 1)
	 *	- GetMagazineSize	: 탄창 크기
	 *	- CanFireRound		: 지금 한 발 쏠 수 있는지 (탄창 있음 + 약실 장전, 탄창이 없으면 사격 불가)
	 */
	UFUNCTION(BlueprintPure, Category = "Ammo") bool  HasMagazine()		const { return bHasMagazine; }
	UFUNCTION(BlueprintPure, Category = "Ammo") int32 GetMagazineAmmo() const;
	UFUNCTION(BlueprintPure, Category = "Ammo") bool  IsChambered()		const;
	UFUNCTION(BlueprintPure, Category = "Ammo") int32 GetCurrentAmmo()	const;
	UFUNCTION(BlueprintPure, Category = "Ammo") int32 GetMagazineSize() const { return MagazineSize; }

	bool CanFireRound() const;

	//~ [동작]
	/**
	 * 총 상태 변경 (서버 전용)
	 *	- ConsumeChamberedRound	: 한 발 발사 (약실을 비우고 탄창에서 다음 탄을 올림)
	 *	- RemoveMagazine		: 탄창 분리 (남은 탄은 가방으로, 인벤토리가 없는 AI는 버림)
	 *	- InsertMagazine		: 새 탄창 결합 (가방에서 탄창 크기만큼, 부족하면 있는 만큼, 인벤토리가 없는 AI는 가득)
	 *	- ChamberRound			: 약실이 비었으면 탄창에서 한 발 올림 (노리쇠)
	 *	- SetState				: 상태를 직접 지정 (추후 바닥의 무기를 주웠을 때 등, 탄 수는 탄창 크기 안으로 맞춤)
	 */
	void ConsumeChamberedRound();
	void RemoveMagazine();
	void InsertMagazine();
	void ChamberRound();
	void SetState(bool bNewHasMagazine, int32 NewMagazineAmmo, bool bNewChambered);

protected:
	//~ [설정]
	// 탄창 크기
	UPROPERTY(EditDefaultsOnly, Category = "Ammo", meta = (ClampMin = "1")) int32 MagazineSize = 30;

private:
	//~ [조회]
	// 서버가 아직 처리하지 않은 내 발 수 (사격 컴포넌트의 값, 서버는 0)
	int32 GetPendingShots() const;

	//~ [상태]
	UPROPERTY(Replicated) bool	bHasMagazine = true;
	UPROPERTY(Replicated) int32 MagazineAmmo = 0;
	UPROPERTY(Replicated) bool	bChambered   = false;
};

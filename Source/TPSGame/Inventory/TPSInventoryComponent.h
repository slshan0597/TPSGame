// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Item/Ammo/TPSAmmoTypes.h"
#include "TPSInventoryComponent.generated.h"

/**
 * 구경 하나의 탄약 수량 (인벤토리의 예비 탄약 한 줄, 시작 탄약 설정에도 사용)
 */
USTRUCT(BlueprintType)
struct FTPSAmmoStack
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ammo")
	ETPSAmmoType AmmoType = ETPSAmmoType::Ammo545x39;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ammo", meta = (ClampMin = "0"))
	int32 Count = 0;
};

/**
 * 플레이어 인벤토리 - 현재는 탄약 종류별 수량만 관리 (칸 단위 아이템은 인벤토리 단계에서 추가, 보류표 참고)
 *	- 수정은 서버에서만 이루어짐, 내용은 소유자(본인)에게만 복제됨
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSInventoryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTPSInventoryComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

public:
	//~ [조회]
	// 이 구경의 예비 탄약 수 (없으면 0)
	int32 GetAmmo(ETPSAmmoType Type) const;

	//~ [동작]
	// 예비 탄약 넣기 / 꺼내기 (서버, 꺼내기는 실제로 꺼낸 수를 돌려줌)
	void  AddAmmo(ETPSAmmoType Type, int32 Count);
	int32 ConsumeAmmo(ETPSAmmoType Type, int32 Wanted);

protected:
	//~ [설정]
	// 레이드 시작 시 지급할 탄약
	UPROPERTY(EditDefaultsOnly, Category = "Inventory")
	TArray<FTPSAmmoStack> StartingAmmo;

private:
	//~ [상태]
	UPROPERTY(Replicated) TArray<FTPSAmmoStack> AmmoStacks;
};

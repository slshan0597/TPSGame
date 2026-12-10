// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/TPSTypes.h"
#include "TPSInventoryComponent.generated.h"

/**
 * 플레이어 인벤토리 - 현재는 탄약 종류별 수량만 관리 (칸 단위 아이템은 인벤토리 단계에서 추가, 보류표 참고)
 *	- 수정은 서버에서만 이루어짐, 내용은 소유자(본인)에게만 복제됨
 */
UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class TPSGAME_API UTPSInventoryComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	UTPSInventoryComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// 탄약
	int32 GetAmmo(ETPSAmmoType Type) const;
	void  AddAmmo(ETPSAmmoType Type, int32 Count);
	int32 ConsumeAmmo(ETPSAmmoType Type, int32 Wanted);

protected:
	virtual void BeginPlay() override;

	// 레이드 시작 시 지급할 탄약
	UPROPERTY(EditDefaultsOnly, Category = "Inventory")
	TArray<FTPSAmmoStack> StartingAmmo;

private:
	UPROPERTY(Replicated) TArray<FTPSAmmoStack> AmmoStacks;
};

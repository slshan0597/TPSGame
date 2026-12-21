// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TPSWeaponComponent.generated.h"

class ATPSWeapon;
class ATPSCharacterBase;

/**
 * 무기 컴포넌트 공통 부모 (직접 쓰지 않음)
 *	- 무기와 무기를 든 캐릭터를 찾는 함수만 가짐 (Tick·복제·하는 일은 각 컴포넌트가 정함, 생성자에서 아무것도 설정하지 않음)
 *	- 대상: Action(재장전·사격) · Feed(탄약·탄창·약실) · Presentation(FX) · 조준
 */
UCLASS(Abstract)
class TPSGAME_API UTPSWeaponComponent : public UActorComponent
{
	GENERATED_BODY()

protected:
	// 이 컴포넌트를 가진 무기 (없으면 nullptr)
	ATPSWeapon* GetWeapon() const;

	// 무기를 든 캐릭터 (무기나 주인이 없으면 nullptr)
	ATPSCharacterBase* GetOwnerCharacter() const;
};

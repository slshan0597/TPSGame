// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TPSCharacterComponent.generated.h"

class ATPSCharacterBase;

/**
 * 캐릭터 컴포넌트 공통 부모 (직접 쓰지 않음)
 *	- 이 컴포넌트를 가진 캐릭터를 찾는 함수만 가짐 (Tick·복제·하는 일은 각 컴포넌트가 정함, 생성자에서 아무것도 설정하지 않음)
 *	- 대상: Movement(이동 상태) · Status(체력) · Presentation(FX·보이스) · 장비 · 조준 동기화
 */
UCLASS(Abstract)
class TPSGAME_API UTPSCharacterComponent : public UActorComponent
{
	GENERATED_BODY()

protected:
	// 이 컴포넌트를 가진 캐릭터 (없으면 nullptr)
	ATPSCharacterBase* GetOwnerCharacter() const;
};

// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TPSWeaponComponent.generated.h"

class ATPSWeapon;
class ATPSCharacterBase;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * 무기 컴포넌트 공통 부모 (직접 쓰지 않음)
 *	- 무기와 무기를 든 캐릭터를 찾는 함수, 표시용 메시를 만드는 함수만 가짐 (Tick·복제·하는 일은 각 컴포넌트가 정함, 생성자에서 아무것도 설정하지 않음)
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

	// 표시용 스태틱 메시를 만들어 Parent의 소켓(또는 뼈)에 붙임 (Owner 소유, 충돌·데칼 없음, 메시나 붙일 곳이 없으면 nullptr)
	static UStaticMeshComponent* CreateDisplayMesh(AActor* Owner, UStaticMesh* StaticMesh, USceneComponent* Parent, FName SocketName, const FTransform& RelativeTransform, bool bVisible);
};

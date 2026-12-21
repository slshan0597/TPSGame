// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Item/Weapon/TPSWeaponTypes.h"
#include "TPSWeaponChamberComponent.generated.h"

class ATPSWeapon;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * 약실 표시 (무기가 기본 컴포넌트로 가짐, 화면용이라 복제하지 않음, 전용 서버는 Tick 끔)
 *	- 노리쇠가 움직이는 동안 노리쇠에 실린 것을 그림: 탄피(사격 후 후퇴) / 새 탄(사격 후 복귀, 재장전 BoltRelease 뒤 전진)
 *	- 무엇이 실렸는지는 무기 애님 인스턴스의 GetBoltLoad (노리쇠 위치와 같은 계산) -> 매 프레임 확인하고 바뀔 때만 적용
 *	- 노리쇠가 멈춰 있으면 그리지 않음 (약실의 탄은 닫힌 노리쇠·몸체에 가려지는 자리)
 *	- 탄피는 후퇴가 끝나는 순간 사라지고, 같은 순간 무기 FX 컴포넌트가 탄피 배출(나이아가라)을 시작 -> 같은 탄피가 튀어나가는 것처럼 이어짐
 *	- 메시: 탄약 조각의 RoundMesh(새 탄)·ShellMesh(탄피), 자리: 무기 메시의 약실 소켓 (Bolt 뼈 -> 노리쇠를 따라 움직임)
 *	- 설정: 무기 BP의 컴포넌트 패널에서 이 컴포넌트(ChamberComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSWeaponChamberComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTPSWeaponChamberComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	// 전용 서버는 화면이 없으므로 Tick 끔
	virtual void BeginPlay() override;

	// 약실 소켓 이름 (무기 메시, Bolt 뼈, 노리쇠가 닫혔을 때 약실에 든 완성탄 자리, 소켓이 없으면 그리지 않음)
	UPROPERTY(EditDefaultsOnly, Category = "Chamber")
	FName ChamberSocketName = TEXT("Chamber");

private:
	ATPSWeapon* GetWeapon() const;

	// 처음 노리쇠에 무언가 실릴 때 탄피·새 탄 메시 컴포넌트를 만듦 (한 번)
	void CreateMeshes();

	// 메시 컴포넌트 하나 (무기 소유, 약실 소켓에 붙임 + 소켓 기준 위치, 충돌·데칼 없음, 처음엔 숨김, 메시·소켓이 없으면 nullptr)
	UStaticMeshComponent* CreateMeshComponent(UStaticMesh* StaticMesh, const FVector& RelativeLocation) const;

	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> ChamberCase;	// 탄피
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> ChamberRound;	// 새 탄

	ETPSBoltLoad CurrentLoad	= ETPSBoltLoad::None;	// 지금 보이는 것
	bool		 bMeshesCreated = false;				// 메시 컴포넌트를 만들었는지 (탄약 메시·소켓이 없어도 다시 시도하지 않음)
};

// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TPSWeaponMagazineComponent.generated.h"

class ATPSWeapon;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * 탄창 표시 (무기가 기본 컴포넌트로 가짐, 화면용이라 복제하지 않음, 전용 서버는 Tick 끔)
 *	- 탄창은 둘로 나눠 표시
 *		- 총의 탄창: 무기 메시의 탄창 뼈를 숨기거나 보임 (위치는 그대로, 'HideBoneByName'은 화면 표시만 접어 소켓 위치에 영향 없음)
 *		- 손의 탄창: 별도 탄창 메시를 캐릭터 손 소켓에 붙여 보이거나 숨김 (손을 따라 움직임)
 *	- 어느 쪽을 보일지는 재장전 컴포넌트의 GetMagazineDisplay (진행 위치 기준) -> 매 프레임 확인하고 바뀔 때만 적용
 *	- 손 탄창은 처음 보일 때 만들고(무기 소유 -> 무기와 함께 사라짐), 보일 때마다 지금 주인 캐릭터 메시의 소켓에 붙어 있는지 확인 (주인이 바뀌어도 맞춤)
 *	- 설정: 무기 BP의 컴포넌트 패널에서 이 컴포넌트(MagazineComponent)를 선택해 지정, 손 소켓 이름은 캐릭터(MagazineSocketName)
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSWeaponMagazineComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTPSWeaponMagazineComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	// 전용 서버는 화면이 없으므로 Tick 끔
	virtual void BeginPlay() override;

	// 손 탄창 메시 (탄창 단독 메시, 총의 탄창과 같은 모양, 없으면 손 탄창을 보이지 않음)
	UPROPERTY(EditDefaultsOnly, Category = "Magazine")
	TObjectPtr<UStaticMesh> MagazineMesh;

	// 총의 탄창 뼈 이름 (무기 메시, 이 뼈에 붙은 탄창 모양을 숨김, 뼈가 없으면 총의 탄창은 항상 보임)
	UPROPERTY(EditDefaultsOnly, Category = "Magazine")
	FName MagazineBoneName = TEXT("Magazine");

private:
	ATPSWeapon* GetWeapon() const;

	// 총의 탄창 / 손의 탄창 표시 (바뀔 때만 적용)
	void SetGunMagazineVisible(bool bVisible);
	void SetHandMagazineVisible(bool bVisible);

	// 손 탄창 (처음 보일 때 생성)
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> HandMagazine;

	bool bGunMagazineVisible = true;	// 지금 총의 탄창을 보이는 중인지 (메시는 처음에 보이는 상태)
};

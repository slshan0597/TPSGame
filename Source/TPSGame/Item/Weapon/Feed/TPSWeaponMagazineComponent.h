// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Item/Weapon/TPSWeaponComponent.h"
#include "Item/Weapon/TPSWeaponTypes.h"
#include "TPSWeaponMagazineComponent.generated.h"

class AActor;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * 탄창 표시 (무기가 기본 컴포넌트로 가짐, 화면용이라 복제하지 않음, 전용 서버는 Tick 끔)
 *	- 탄창은 둘로 나눠 표시
 *		- 총의 탄창: 시작할 때 탄창 메시를 무기 메시의 탄창 뼈에 붙여 두고 보이거나 숨김 (무기 메시의 원래 탄창 모양은 시작할 때 한 번만 숨김)
 *		  재장전 중에 뼈를 숨기거나 다시 보이면 그 프레임에 모션 블러가 크게 생기므로, 바꿔치기는 두 탄창 모두 스태틱 메시 켜고 끄기로만
 *		- 손의 탄창: 별도 탄창 메시를 캐릭터 손 소켓에 붙여 보이거나 숨김 (손을 따라 움직임)
 *	- 어느 쪽을 보일지·손 탄창 탄 수는 재장전 컴포넌트의 GetMagazineDisplay (진행 위치 기준) -> 매 프레임 확인하고 바뀔 때만 적용
 *	- 손 탄창은 처음 보일 때 만들고(무기 소유 -> 무기와 함께 사라짐), 보일 때마다 지금 주인 캐릭터 메시의 소켓에 붙어 있는지 확인 (주인이 바뀌어도 맞춤)
 *	- 맨 위 탄: 탄창 입구 근처에 드러나는 탄만 그림 (두 줄 엇갈림 탄창: 위에서부터 min(탄 수, MaxVisibleRounds)개, 좌우 번갈아, 맨 위 탄의 좌우는 탄 수의 홀짝), 몸통 안·옆면 창 속은 그리지 않음
 *	- 버린 탄창: 재장전 컴포넌트가 MagDrop 이벤트를 알리면 손 탄창 자리에서 물리 탄창을 떨어뜨림 (모든 화면이 각자, 복제 없음, DroppedLifeSpan초 뒤 사라짐)
 *	- 설정: 무기 BP의 컴포넌트 패널에서 이 컴포넌트(MagazineComponent)를 선택해 지정, 손 소켓 이름은 캐릭터(MagazineSocketName)
 *	  탄 메시는 탄약 조각(RoundMesh), 맨 위 탄 자리는 탄창 메시 소켓(RoundLeft·RoundRight)
 *	  물리 모양·마찰·반발은 탄창 메시 에셋의 Simple Collision과 Simple Collision Physical Material
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSWeaponMagazineComponent : public UTPSWeaponComponent
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	UTPSWeaponMagazineComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	// 화면이 있는 곳: 총 탄창 메시를 만듦 / 전용 서버: 화면이 없으므로 Tick 끔·만들지 않음
	virtual void BeginPlay() override;


	//~=====================================================================
	//~ 총의 탄창 (무기 메시의 탄창 뼈에 붙은 탄창)
	//~=====================================================================

public:
	//~ [조회]
	// 총에 끼워진 탄창 메시 자리 (월드, 총 탄창 메시의 자리 = 탄창 뼈 위치 + 무기 메시 방향, 총 탄창 메시가 없으면 false, 리타겟 ABP의 손 탄창 소켓 측정이 사용)
	bool GetGunMagazineTransform(FTransform& OutTransform) const;

protected:
	//~ [설정]
	// 탄창 메시 (탄창 단독 메시, 총 탄창·손 탄창·버린 탄창 모두 이 메시)
	//	- 메시 규칙: 기준점 = 총의 탄창 뼈 위치, 축 = 무기 메시 축 (총구 +Y, 위 +Z) -> 탄창 뼈 위치에 무기 방향으로 두면 무기 메시의 원래 탄창과 겹침
	//	- 없으면 총의 탄창은 무기 메시 그대로 항상 보이고, 손 탄창은 보이지 않음
	UPROPERTY(EditDefaultsOnly, Category = "Magazine")
	TObjectPtr<UStaticMesh> MagazineMesh;

	// 총의 탄창 뼈 이름 (무기 메시, 총 탄창 메시를 이 뼈에 붙이고 원래 탄창 모양은 숨김, 뼈가 없으면 총의 탄창은 무기 메시 그대로 항상 보임)
	UPROPERTY(EditDefaultsOnly, Category = "Magazine")
	FName MagazineBoneName = TEXT("Magazine");

private:
	//~ [동작]
	// 총의 탄창 메시를 만들어 무기 메시의 탄창 뼈에 붙임 (시작할 때 한 번, 화면이 있는 곳만)
	void CreateGunMagazine();

	// 총의 탄창 표시 (바뀔 때만 적용)
	void SetGunMagazineVisible(bool bVisible);

	//~ [상태]
	// 총의 탄창 (시작할 때 생성, 무기 메시의 탄창 뼈에 붙음)
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> GunMagazine;


	//~=====================================================================
	//~ 손의 탄창 (재장전 중 캐릭터 손에 붙은 탄창)
	//~=====================================================================

private:
	//~ [동작]
	// 손의 탄창 표시 (바뀔 때만 적용)
	void SetHandMagazineVisible(bool bVisible);

	//~ [상태]
	// 손 탄창과 그 맨 위 탄 (처음 보일 때 생성)
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent>		  HandMagazine;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> HandRounds;

	int32 HandMagazineAmmo = 0;	// 손 탄창의 탄 수 (손에 보이는 동안 갱신, 손에서 사라져도 유지 -> 버린 탄창의 맨 위 탄)


	//~=====================================================================
	//~ 맨 위 탄 (탄창 입구 근처에 드러나는 탄)
	//~=====================================================================

protected:
	//~ [설정]
	// 맨 위 탄 (탄창 입구 근처에 드러나는 탄)
	//	- RoundLeftSocketName / RoundRightSocketName	: 탄창 메시의 맨 위 탄 자리 (좌우 입구, 소켓이 없으면 그쪽 탄을 보이지 않음)
	//	- RoundDrop										: 아래 탄이 바로 위 탄보다 낮은 거리 (cm, 소켓 -Z 방향, 두 줄 엇갈림 간격 -> 같은 쪽 탄끼리는 2배)
	//	- MaxVisibleRounds								: 보이는 탄의 최대 수 (위에서부터, 탄 수가 적으면 그만큼만)
	UPROPERTY(EditDefaultsOnly, Category = "Magazine|Round") FName RoundLeftSocketName  = TEXT("RoundLeft");
	UPROPERTY(EditDefaultsOnly, Category = "Magazine|Round") FName RoundRightSocketName = TEXT("RoundRight");

	UPROPERTY(EditDefaultsOnly, Category = "Magazine|Round", meta = (ClampMin = "0"))				  float RoundDrop		 = 0.8f;
	UPROPERTY(EditDefaultsOnly, Category = "Magazine|Round", meta = (ClampMin = "1", ClampMax = "5")) int32 MaxVisibleRounds = 3;

private:
	//~ [동작]
	// 맨 위 탄
	//	- CreateRounds	: 탄 메시 컴포넌트를 MaxVisibleRounds개 만들어 탄창에 붙임 (Owner 소유, 충돌 없음, 처음엔 숨김, 탄 메시가 없으면 만들지 않음)
	//	- ShowRounds	: 탄창의 탄 수에 맞게 위에서부터 보이고 소켓 기준 자리로 옮김 (탄창이 안 보이면 모두 숨김)
	void CreateRounds(AActor* Owner, UStaticMeshComponent* Magazine, TArray<TObjectPtr<UStaticMeshComponent>>& OutRounds) const;
	void ShowRounds(UStaticMeshComponent* Magazine, const TArray<TObjectPtr<UStaticMeshComponent>>& Rounds, int32 Ammo)	  const;


	//~=====================================================================
	//~ 버린 탄창 (손 탄창 자리에서 떨어지는 물리 탄창)
	//~=====================================================================

public:
	//~ [이벤트]
	// 재장전 이벤트 (재장전 컴포넌트가 이벤트를 처리할 때 호출, 모든 화면, 재생마다 한 번): MagDrop = 탄창 버림
	void HandleReloadEvent(ETPSReloadEvent Event);

protected:
	//~ [설정]
	// 버린 탄창
	//	- DroppedLifeSpan		: 사라지는 시간 (초, 고정)
	//	- DroppedMass			: 질량 (kg, 빈 AK-12 폴리머 탄창 약 0.18kg)
	//	- DroppedVelocityScale	: 처음 속도 배율 (놓인 순간 손 탄창의 이동·회전 속도에 곱함, 1 = 손 속도 그대로)
	//							  손 속도에 왼손 IK 보정이 꺼지는 빠른 움직임이 섞여 세게 나가므로 줄여 둠
	UPROPERTY(EditDefaultsOnly, Category = "Magazine|Drop", meta = (ClampMin = "0.1"))  float DroppedLifeSpan	   = 3.f;
	UPROPERTY(EditDefaultsOnly, Category = "Magazine|Drop", meta = (ClampMin = "0.01")) float DroppedMass		   = 0.18f;
	UPROPERTY(EditDefaultsOnly, Category = "Magazine|Drop", meta = (ClampMin = "0"))	float DroppedVelocityScale = 0.5f;

private:
	//~ [동작]
	// 손 탄창 속도 (손에 보이는 동안 매 프레임 위치·회전 변화로 계산, 버릴 때 처음 속도)
	void TrackHandMagazine(bool bInHand, float DeltaTime);

	// 손 탄창 자리에서 물리 탄창을 떨어뜨림 (손 탄창이 한 번도 없었으면 생략, 손 탄창에 탄이 있었으면 버린 탄창에도 맨 위 탄)
	void DropMagazine();

	//~ [상태]
	// 손 탄창 속도 계산 (월드 기준)
	FTransform LastHandTransform;
	FVector	   HandLinearVelocity	 = FVector::ZeroVector;	// cm/s
	FVector	   HandAngularVelocity   = FVector::ZeroVector;	// 도/s
	bool	   bHasLastHandTransform = false;
};

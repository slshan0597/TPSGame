// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Item/Ammo/TPSAmmoTypes.h"
#include "Item/Weapon/TPSWeaponTypes.h"
#include "TPSWeapon.generated.h"

class  USkeletalMeshComponent;
class  UTPSWeaponFXComponent;
class  UTPSWeaponAimComponent;
class  UTPSWeaponAmmoComponent;
class  UTPSWeaponReloadComponent;
class  UTPSWeaponFireComponent;
class  UTPSWeaponMagazineComponent;
class  UTPSWeaponChamberComponent;
class  UTPSInventoryComponent;
class  UTPSItemData;
class  UTPSAmmoFragment;
class  UStaticMesh;
class  UTPSCharacterWeaponAnimSet;
class  APawn;
struct FCollisionQueryParams;

/**
 * 무기 (부품을 묶는 틀)
 *	- 무기가 가진 것: 메시·소켓, 탄약 아이템·애님 세트, 무기 리그 값(노리쇠·방아쇠)
 *	- 기능은 부품 컴포넌트가 맡음 (공통 부모 UTPSWeaponComponent)
 *	  Action: 사격(UTPSWeaponFireComponent)·재장전 / Feed: 총에 든 탄·탄창·약실 / Presentation: 사격 연출 / 조준
 *	- 사격(서버 권한 방식, 발사·검증·반동·탄도)은 사격 컴포넌트 설명 참고
 */
UCLASS()
class TPSGAME_API ATPSWeapon : public AActor
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	ATPSWeapon();

	virtual void SetOwner(AActor* NewOwner) override;	// 주인이 바뀌면 사격 컴포넌트의 서버 검증 기록 초기화

protected:
	virtual void BeginPlay() override;


	//~=====================================================================
	//~ 무기 정보 (표시 이름, 총기 종류)
	//~=====================================================================

public:
	//~ [조회]
	const FText&   GetDisplayName() const { return DisplayName; }
	ETPSWeaponType GetWeaponType()  const { return WeaponType; }

protected:
	//~ [설정]
	// 사용자에게 보여 주는 이름 (무기마다 지정, ex_ 'Default Weapon')
	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	FText DisplayName;

	// 총기 종류
	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	ETPSWeaponType WeaponType = ETPSWeaponType::AssaultRifle;


	//~=====================================================================
	//~ 부품 (무기 메시와 기능별 컴포넌트)
	//~=====================================================================

public:
	//~ [조회]
	// 무기 메시 (탄창 컴포넌트가 탄창 뼈를 숨기고 보임)
	USkeletalMeshComponent* GetMesh() const { return Mesh; }

	// 사격 (방아쇠·사격 모드·발사·서버 검증·반동, UTPSWeaponFireComponent)
	UTPSWeaponFireComponent* GetFireComponent() const { return FireComponent; }

	// 재장전 (UTPSWeaponReloadComponent)
	UTPSWeaponReloadComponent* GetReloadComponent() const { return ReloadComponent; }

	// 총에 든 탄 (탄창·약실, UTPSWeaponAmmoComponent)
	UTPSWeaponAmmoComponent* GetAmmoComponent() const { return AmmoComponent; }

	// 탄창 표시 (총·손·버린 탄창, UTPSWeaponMagazineComponent, 재장전 컴포넌트가 이벤트를 알림)
	UTPSWeaponMagazineComponent* GetMagazineComponent() const { return MagazineComponent; }

	// 조준 (조준 시점·조준점·총구 가림, UTPSWeaponAimComponent)
	UTPSWeaponAimComponent* GetAimComponent() const { return AimComponent; }

	// 사격 연출 (사격음·총구 화염·흔들림 소리 등, UTPSWeaponFXComponent, 캐릭터가 흔들림 소리를 알릴 때 사용)
	UTPSWeaponFXComponent* GetFXComponent() const { return FXComponent; }

protected:
	//~ [컴포넌트]
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	TObjectPtr<USkeletalMeshComponent> Mesh;

	// 사격 (방아쇠·사격 모드·발사·서버 검증·반동·탄도, 설정은 무기 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon|Action")
	TObjectPtr<UTPSWeaponFireComponent> FireComponent;

	// 재장전 (설정은 무기 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon|Action")
	TObjectPtr<UTPSWeaponReloadComponent> ReloadComponent;

	// 총에 든 탄 (탄창·약실, 설정은 무기 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon|Feed")
	TObjectPtr<UTPSWeaponAmmoComponent> AmmoComponent;

	// 탄창 표시 (총·손 탄창, 설정은 무기 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon|Feed")
	TObjectPtr<UTPSWeaponMagazineComponent> MagazineComponent;

	// 약실 표시 (노리쇠에 실린 탄피·새 탄, 설정은 무기 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon|Feed")
	TObjectPtr<UTPSWeaponChamberComponent> ChamberComponent;

	// 조준 (조준 시점·조준점·총구 가림, 설정은 무기 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	TObjectPtr<UTPSWeaponAimComponent> AimComponent;

	// 사격 연출 (사격음, 총구 화염 등, 설정은 무기 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon|Presentation")
	TObjectPtr<UTPSWeaponFXComponent> FXComponent;


	//~=====================================================================
	//~ 탄약 (예비 탄약과 장전하는 탄)
	//~=====================================================================

public:
	//~ [조회]
	/**
	 * 예비 탄약 (탄약·재장전 컴포넌트가 사용)
	 *	- HasReserveAmmo	: 예비 탄약이 있는지 (인벤토리가 본인에게 복제되므로 본인 화면에서도 사용 가능, 인벤토리가 없는 AI는 무한)
	 *	- GetOwnerInventory	: 주인의 인벤토리 (AI는 없음 -> nullptr)
	 */
	bool					HasReserveAmmo()	const;
	UTPSInventoryComponent* GetOwnerInventory() const;

	UFUNCTION(BlueprintPure, Category = "Weapon") ETPSAmmoType	GetAmmoType() const;	// 장전하는 탄약의 구경 (탄약 설정이 없으면 None)
	UFUNCTION(BlueprintPure, Category = "Weapon") UTPSItemData* GetAmmoItem() const { return AmmoItem; }

	// 탄약 조각 (탄약 아이템의 UTPSAmmoFragment, 없으면 nullptr, 사격 컴포넌트가 탄도·영점에 사용)
	const UTPSAmmoFragment* GetAmmoFragment() const;

	// 탄약 메시 (장전하는 탄약 조각의 값, 없으면 nullptr)
	//	- GetRoundMesh	: 완성탄 (탄창 컴포넌트의 맨 위 탄, 약실 컴포넌트의 새 탄)
	//	- GetShellMesh	: 탄피 (무기 FX 컴포넌트의 탄피 배출 -> nullptr이면 나이아가라 기본 메시, 약실 컴포넌트의 탄피)
	UStaticMesh* GetRoundMesh() const;
	UStaticMesh* GetShellMesh() const;

protected:
	//~ [설정]
	// 이 무기가 장전하는 탄약 아이템 (탄약 조각 UTPSAmmoFragment가 붙은 데이터 에셋, ex_ 'DA_Ammo_545x39')
	//	- 구경·피해량·기준 총구 속도·공기저항·탄피 메시는 탄약 조각에서 읽음
	//	- 없거나 탄약 조각이 없으면 발사하지 않음 (시작 시 Output Log 경고)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	TObjectPtr<UTPSItemData> AmmoItem;


	//~=====================================================================
	//~ 총구·손·조준기 자리 (무기 메시의 소켓)
	//~=====================================================================

public:
	//~ [조회]
	// 총구 위치/방향 (상체 조준 보정, 총구 가림 판정 공용)
	//	- 위치: 'Muzzle' 소켓이 없으면 무기 액터 위치
	//	- 방향: 무기 규칙상 총구 방향 = 메시의 +Y
	FVector GetMuzzleLocation()	 const;
	FVector GetMuzzleDirection() const;

	// 총구 소켓 이름 (사격 연출이 총구 화염을 붙임)
	FName GetMuzzleSocketName() const { return MuzzleSocketName; }

	// 총열 덮개 손잡이 위치 (월드, 평소 왼손 IK 목표, 소켓이 없으면 무기 액터 위치)
	FTransform GetHandguardGripTransform() const;

	// 재장전 손 위치 (월드, 왼손 IK 목표, 소켓이 없으면 false = 그 목표를 쓰지 않고 애니메이션 그대로)
	//	- GetMagazineGripTransform	: 총에 끼워진 탄창을 쥐는 자리 (MagazineGripSocketName)
	//	- GetBoltGripTransform		: 노리쇠 손잡이 (BoltGripSocketName)
	bool GetMagazineGripTransform(FTransform& OutTransform) const;
	bool GetBoltGripTransform(FTransform& OutTransform)		const;

	// 정조준할 때 눈의 위치 (월드, 조준기 뒤쪽, 소켓이 없으면 false = 어깨 너머 시점 그대로)
	bool GetSightLocation(FVector& OutLocation) const;

	// 조준기가 보는 방향 (월드, 소켓의 X축: 가늠자 가운데 -> 가늠쇠 끝, 소켓이 없으면 총구 방향)
	FVector GetSightDirection() const;

	// 재장전 손 위치 소켓 이름 (리타겟 ABP의 측정 표시가 소켓 값을 계산할 때)
	FName GetMagazineGripSocketName() const { return MagazineGripSocketName; }
	FName GetBoltGripSocketName()	  const { return BoltGripSocketName; }

	// 월드 위치·회전을 그 소켓의 부모 뼈 기준 값으로 바꿈 (= 스켈레톤 에디터 소켓 Details의 Relative Location·Rotation, 왼손 측정 표시용, 소켓이 없으면 false)
	bool GetSocketRelativeTransform(FName SocketName, const FTransform& WorldTransform, FTransform& OutRelative) const;

	// 사격 출발점(총구)과 방향(총신, 총구 튐이 탄도에 반영)
	void GetShotOriginAndDirection(FVector& OutOrigin, FVector& OutDirection) const;

protected:
	//~ [설정]
	// 총구 소켓 이름 (메시에 소켓이 없으면 액터 위치에서 발사)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	FName MuzzleSocketName = TEXT("Muzzle");

	// 정조준할 때 눈의 위치 소켓 이름 (Root 뼈, 위치 = 가늠자 가운데와 가늠쇠 끝을 잇는 선 위에서 가늠자 뒤, X축 = 그 선이 향하는 방향)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	FName SightSocketName = TEXT("Sight");

	/**
	 * 왼손 손 위치 소켓 이름 (왼손 IK 목표, 위치 기준: 잡았을 때 왼손 뼈가 있어야 할 자리)
	 *	- 무기 소켓 이름 규칙: 총의 부품·자리, 손이 쥐는 자리는 "쥐는 부품 + Grip" ('Socket' 접미사 없음, 무기 뼈 이름과 겹치지 않게)
	 *	- HandguardGripSocketName	: 총열 덮개 (평소, Root 뼈)
	 *	- MagazineGripSocketName	: 총에 끼워진 탄창 (재장전, Magazine 뼈: 탄창을 잡는 자리, 뼈를 숨겨도 소켓 위치는 그대로)
	 *	- BoltGripSocketName		: 노리쇠 손잡이 (재장전, Bolt 뼈: 노리쇠가 움직이면 함께)
	 *	- 재장전 목표는 재장전 몽타주 커브(이름 = 소켓 이름)가 켜는 구간에서만, 소켓이 없으면 애니메이션 그대로
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Weapon") FName HandguardGripSocketName = TEXT("HandguardGrip");
	UPROPERTY(EditDefaultsOnly, Category = "Weapon") FName MagazineGripSocketName  = TEXT("MagazineGrip");
	UPROPERTY(EditDefaultsOnly, Category = "Weapon") FName BoltGripSocketName	   = TEXT("BoltGrip");


	//~=====================================================================
	//~ 애니메이션 (캐릭터 애님 세트와 무기 리그 값)
	//~=====================================================================

public:
	//~ [조회]
	UFUNCTION(BlueprintPure, Category = "Weapon") UTPSCharacterWeaponAnimSet* GetAnimSet()	const { return AnimSet; }

	// 노리쇠·방아쇠 (무기 애니메이션이 사용, 발사 간격은 사격 컴포넌트)
	float GetBoltTravel()		const { return BoltTravel; }
	float GetTriggerPullAngle() const { return TriggerPullAngle; }

protected:
	//~ [설정]
	// 이 무기를 들었을 때 캐릭터가 쓰는 애니메이션 세트 (무기 타입 공용, 타입 부모 BP에서 지정)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	TObjectPtr<UTPSCharacterWeaponAnimSet> AnimSet;

	/**
	 * 무기 리그 규칙 (모든 무기 공통, 움직임은 뼈 축이 아니라 메시 축 기준)
	 *	- 메시 축	: 총구 +Y, 위 +Z
	 *	- Bolt		: 노리쇠, 메시 -Y(뒤)로 이동
	 *	- Safety	: 조정간 레버, 뼈 위치(축 핀)에서 메시 X축으로 회전, +각도 = 레버 내림 (안전 -> 연사 -> 단발 순으로 커짐, 칸별 각도는 사격 컴포넌트의 FireModes)
	 *	- Trigger	: 방아쇠, 뼈 위치(축 핀)에서 메시 X축으로 회전, +각도 = 당김 (아래쪽 끝이 뒤로)
	 *	- Magazine 등은 추가할 때 같은 방식으로 정함
	 */

	 // 노리쇠 최대 후퇴 거리 (cm, 메시 -Y 방향)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Animation", meta = (ClampMin = "0")) float BoltTravel = 10.f;

	// 방아쇠 당김 각도 (도, 메시 X축, + = 당김)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Animation") float TriggerPullAngle = 18.f;


	//~=====================================================================
	//~ 공용 도우미
	//~=====================================================================

public:
	//~ [조회]
	// 공용 도우미 (조준 컴포넌트도 사용)
	//	- GetOwnerPawn		: 무기를 든 캐릭터 (없으면 nullptr)
	//	- MakeTraceParams	: 무기 자신과 주인을 제외한 트레이스 설정
	APawn*				  GetOwnerPawn()				  const;
	FCollisionQueryParams MakeTraceParams(FName TraceTag) const;
};

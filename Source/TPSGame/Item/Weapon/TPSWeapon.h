// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/TPSTypes.h"
#include "Item/Weapon/TPSWeaponTypes.h"
#include "Item/Weapon/Action/TPSWeaponRecoil.h"
#include "TPSWeapon.generated.h"

class  USkeletalMeshComponent;
class  UTPSWeaponFXComponent;
class  UTPSWeaponAimComponent;
class  UTPSWeaponAmmoComponent;
class  UTPSWeaponReloadComponent;
class  UTPSWeaponMagazineComponent;
class  UTPSWeaponChamberComponent;
class  UTPSInventoryComponent;
class  UTPSItemData;
class  UTPSAmmoFragment;
class  UStaticMesh;
class  UTPSCharacterWeaponAnimSet;
class  APawn;
class  APlayerController;
struct FCollisionQueryParams;

/**
 * 투사체 무기 (서버 권한 방식)
 *	- 연사 타이밍과 사격 방향(총구 위치 + 총신 방향)은 발사하는 쪽(로컬 플레이어 / 서버 AI)에서 계산
 *	- 사격 방향은 이번 프레임 애니메이션이 끝난 뒤 측정 (Tick, TG_PostUpdateWork)
 *	- 서버는 받은 위치·방향을 검증한 뒤 판정용 총알 발사, 탄약 차감 (비행·명중·데미지는 UTPSBulletBallisticsSubsystem)
 *	- 화면용 총알: 쏜 사람은 즉시, 다른 사람은 Multicast로 받아서 발사 (데미지 없음)
 */
UCLASS()
class TPSGAME_API ATPSWeapon : public AActor
{
	GENERATED_BODY()

public:
	ATPSWeapon();

	virtual void Tick(float DeltaSeconds)												 override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void SetOwner(AActor* NewOwner)												 override;	// 주인이 바뀌면 서버 검증 기록(발 번호·발사 예산·시계 차·검증 전용 반동) 초기화

	// 사격 출발점(총구)과 방향(총신, 총구 튐이 탄도에 반영)
	void GetShotOriginAndDirection(FVector& OutOrigin, FVector& OutDirection) const;

	// 사격 불가 -> 가능이 된 뒤 발사할 수 있기까지의 시간 (총이 올라오는 동안)
	float GetReadyTime() const { return ReadyTime; }

	// 총신이 겨눌 점 (상체 보정의 목표) = 조준점 + 영점 + 총구 튐
	FVector GetBarrelAimPoint(const FVector& AimPoint) const;

	// 반동으로 총구가 크로스헤어에서 벗어난 정도 (도, 총구 튐 + 비조준 상체가 못 따라온 조준 이동, 적응형 크로스헤어·총구 가림 판정 공용)
	UFUNCTION(BlueprintPure, Category = "Weapon|Recoil")
	float GetRecoilDeviation() const;

	/**
	 * 방아쇠 (조작 주체: 로컬 플레이어 / 서버 AI)
	 *	- StartFire			: 방아쇠 당김 (누를 때 한 번). 사격 가능 상태에서 누르면 그 누름은 최소 한 발 보장 (점사 + FullBurst면 점사 발 수)
	 *						  쏠 탄이 없으면(약실이 비었거나 탄창 없음) 빈 격발 한 번 (마지막 발·이전 빈 격발 뒤 발사 간격이 지났을 때만)
	 *	- StopFire			: 방아쇠 놓음. 사격 자세 유지 시간 시작
	 *	- CancelFire		: 높은 우선순위 상태(공중·상체 동작·사망 등)로 사격이 불가능해졌을 때 보장한 발과 사격 자세 유지를 취소
	 *						  (방아쇠를 계속 누르고 있으면 다시 가능해질 때 이어서 사격)
	 *	- WantsFireStance	: 사격 자세가 필요한지 (방아쇠 누름 + 탄 있음 / 보장한 발 남음 / 사격 자세 유지 시간 안)
	 *						  -> 캐릭터의 사격 상태·달리기 양보·자동 재장전 대기
	 *	- IsTriggerActive	: 쏘는 중인지 (방아쇠를 누르고 있거나 보장한 발이 남음, 놓은 뒤 사격 자세 유지 시간은 제외)
	 *						  -> 쏘는 동안 사격 모드 변경 막기
	 */
	void StartFire();
	void StopFire();
	void CancelFire();
	bool WantsFireStance() const;
	bool IsTriggerActive() const { return bTriggerHeld || OwedShots > 0; }

	// 이어진 사격의 발 수를 꺼내고 0으로 (사격 자세가 유지되는 동안 쏜 발, 모드·누름과 무관)
	//	- 캐릭터가 사격 자세가 끝나는 순간 꺼내 사격 종료 보이스를 판단
	int32 ConsumeStanceShots();

	// 서버 처리 (캐릭터의 ServerFireWeapon·ServerCycleFireMode가 호출, 재장전은 재장전 컴포넌트)
	//	- HandleShot			: 발사 요청 검증 후 판정용 총알 발사 (ClientTime: 쏜 시각, 쏘는 쪽 시계 / 호스트·AI는 무시)
	//	- CycleFireModeOnServer	: 사격 모드를 목록 순서대로 다음 모드로 (안전은 건너뜀)
	void HandleShot(const FVector& ShotOrigin, const FVector& ShotDirection, int32 ShotIndex, float ClientTime);
	void CycleFireModeOnServer();

	/**
	 * 탄 예측·예비 탄약 (탄약·재장전 컴포넌트가 사용)
	 *	- GetPendingShots	: 서버가 아직 처리하지 않은 내 발 수 (쏜 사람 클라이언트, 서버(호스트·AI 포함)와 다른 사람 화면은 0)
	 *	- HasReserveAmmo	: 예비 탄약이 있는지 (인벤토리가 본인에게 복제되므로 본인 화면에서도 사용 가능, 인벤토리가 없는 AI는 무한)
	 *	- GetOwnerInventory	: 주인의 인벤토리 (AI는 없음 -> nullptr)
	 */
	int32					GetPendingShots()	const;
	bool					HasReserveAmmo()	const;
	UTPSInventoryComponent* GetOwnerInventory() const;

	UFUNCTION(BlueprintPure, Category = "Weapon") ETPSAmmoType				  GetAmmoType()		const;	// 장전하는 탄약의 구경 (탄약 설정이 없으면 None)
	UFUNCTION(BlueprintPure, Category = "Weapon") UTPSItemData*				  GetAmmoItem()		const { return AmmoItem; }
	UFUNCTION(BlueprintPure, Category = "Weapon") UTPSCharacterWeaponAnimSet* GetAnimSet()		const { return AnimSet; }

	// 총에 든 탄 (탄창·약실, UTPSWeaponAmmoComponent)
	UTPSWeaponAmmoComponent* GetAmmoComponent() const { return AmmoComponent; }

	// 재장전 (UTPSWeaponReloadComponent)
	UTPSWeaponReloadComponent* GetReloadComponent() const { return ReloadComponent; }

	// 탄창 표시 (총·손·버린 탄창, UTPSWeaponMagazineComponent, 재장전 컴포넌트가 이벤트를 알림)
	UTPSWeaponMagazineComponent* GetMagazineComponent() const { return MagazineComponent; }

	// 조준 (조준 시점·조준점·총구 가림, UTPSWeaponAimComponent)
	UTPSWeaponAimComponent* GetAimComponent() const { return AimComponent; }

	// 사격 연출 (사격음·총구 화염·흔들림 소리 등, UTPSWeaponFXComponent, 캐릭터가 흔들림 소리를 알릴 때 사용)
	UTPSWeaponFXComponent* GetFXComponent() const { return FXComponent; }

	// 무기 메시 (탄창 컴포넌트가 탄창 뼈를 숨기고 보임)
	USkeletalMeshComponent* GetMesh() const { return Mesh; }

	// 탄약 메시 (장전하는 탄약 조각의 값, 없으면 nullptr)
	//	- GetRoundMesh	: 완성탄 (탄창 컴포넌트의 맨 위 탄, 약실 컴포넌트의 새 탄)
	//	- GetShellMesh	: 탄피 (무기 FX 컴포넌트의 탄피 배출 -> nullptr이면 나이아가라 기본 메시, 약실 컴포넌트의 탄피)
	UStaticMesh* GetRoundMesh() const;
	UStaticMesh* GetShellMesh() const;

	// 공용 도우미 (조준 컴포넌트도 사용)
	//	- GetOwnerPawn		: 무기를 든 캐릭터 (없으면 nullptr)
	//	- MakeTraceParams	: 무기 자신과 주인을 제외한 트레이스 설정
	APawn*				  GetOwnerPawn()				  const;
	FCollisionQueryParams MakeTraceParams(FName TraceTag) const;

	// 총구 위치/방향 (상체 조준 보정, 총구 가림 판정 공용)
	//	- 위치: 'Muzzle' 소켓이 없으면 무기 액터 위치
	//	- 방향: 무기 규칙상 총구 방향 = 메시의 +Y
	FVector GetMuzzleLocation()	 const;
	FVector GetMuzzleDirection() const;

	// 총열 덮개 손잡이 위치 (월드, 평소 왼손 IK 목표, 소켓이 없으면 무기 액터 위치)
	FTransform GetHandguardGripTransform() const;

	// 재장전 손 위치 (월드, 왼손 IK 목표, 소켓이 없으면 false = 그 목표를 쓰지 않고 애니메이션 그대로)
	//	- GetMagazineGripTransform	: 총에 끼워진 탄창을 쥐는 자리 (MagazineGripSocketName)
	//	- GetBoltGripTransform		: 노리쇠 손잡이 (BoltGripSocketName)
	bool GetMagazineGripTransform(FTransform& OutTransform) const;
	bool GetBoltGripTransform(FTransform& OutTransform)		const;

	// 재장전 손 위치 소켓 이름 (리타겟 ABP의 측정 표시가 소켓 값을 계산할 때)
	FName GetMagazineGripSocketName() const { return MagazineGripSocketName; }
	FName GetBoltGripSocketName()	  const { return BoltGripSocketName; }

	// 월드 위치·회전을 그 소켓의 부모 뼈 기준 값으로 바꿈 (= 스켈레톤 에디터 소켓 Details의 Relative Location·Rotation, 왼손 측정 표시용, 소켓이 없으면 false)
	bool GetSocketRelativeTransform(FName SocketName, const FTransform& WorldTransform, FTransform& OutRelative) const;

	// 장착 / 떨어뜨림 (서버 전용)
	//	- OnEquipped	: 사격 모드가 안전이면 기본 모드로 (등에 맸다가 다시 들면 고른 모드 유지)
	//	- OnDropped		: 바닥에 떨어뜨리면 안전으로 (줍기 단계에서 호출)
	void OnEquipped();
	void OnDropped();

	// 사격 모드 (조정간)
	//	- GetFireModeAngle	: 해당 모드의 레버 각도 (이 무기에 없는 모드면 0)
	UFUNCTION(BlueprintPure, Category = "Weapon|FireMode")
	ETPSFireMode GetFireMode() const { return FireMode; }

	float GetFireModeAngle(ETPSFireMode Mode) const;

	// 노리쇠·방아쇠 (무기 애니메이션이 사용)
	float GetBoltTravel()		const { return BoltTravel; }
	float GetTriggerPullAngle() const { return TriggerPullAngle; }
	float GetTimeBetweenShots() const { return TimeBetweenShots; }

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	TObjectPtr<USkeletalMeshComponent> Mesh;

	// 사격 연출 (사격음, 총구 화염 등, 설정은 무기 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon|Presentation")
	TObjectPtr<UTPSWeaponFXComponent> FXComponent;

	// 조준 (조준 시점·조준점·총구 가림, 설정은 무기 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	TObjectPtr<UTPSWeaponAimComponent> AimComponent;

	// 총에 든 탄 (탄창·약실, 설정은 무기 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon|Feed")
	TObjectPtr<UTPSWeaponAmmoComponent> AmmoComponent;

	// 재장전 (설정은 무기 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon|Action")
	TObjectPtr<UTPSWeaponReloadComponent> ReloadComponent;

	// 탄창 표시 (총·손 탄창, 설정은 무기 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon|Feed")
	TObjectPtr<UTPSWeaponMagazineComponent> MagazineComponent;

	// 약실 표시 (노리쇠에 실린 탄피·새 탄, 설정은 무기 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon|Feed")
	TObjectPtr<UTPSWeaponChamberComponent> ChamberComponent;

	// 총구 소켓 이름 (메시에 소켓이 없으면 액터 위치에서 발사)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	FName MuzzleSocketName = TEXT("Muzzle");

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

	// 이 무기를 들었을 때 캐릭터가 쓰는 애니메이션 세트 (무기 타입 공용, 타입 부모 BP에서 지정)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	TObjectPtr<UTPSCharacterWeaponAnimSet> AnimSet;

	// 이 무기가 장전하는 탄약 아이템 (탄약 조각 UTPSAmmoFragment가 붙은 데이터 에셋, ex_ 'DA_Ammo_545x39')
	//	- 구경·피해량·기준 총구 속도·공기저항·탄피 메시는 탄약 조각에서 읽음
	//	- 없거나 탄약 조각이 없으면 발사하지 않음 (시작 시 Output Log 경고)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	TObjectPtr<UTPSItemData> AmmoItem;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Stats") float RoundPerMinute		= 600.f;	// 분당 발사 수
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Stats") float ReadyTime			= 0.2f;		// 사격 불가 -> 가능 후 발사까지 (달리기 멈춤, 착지 등, 총이 올라오는 시간)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Stats") float FireStanceHoldTime = 0.3f;		// 마지막 발(또는 방아쇠를 놓은 때) 뒤 사격 자세 유지 시간 (이 동안 달리기·자동 재장전을 미루고, 다시 누르면 준비 시간 없이 바로 사격)

	// 탄도 (탄 자체의 값(기준 총구 속도·공기저항)은 탄약 조각, 여기는 총의 값)
	//	- MuzzleVelocityScale	: 총구 속도 배율 (실제 총구 속도 = 탄약 기준 총구 속도 x 이 값, 총열이 기준보다 짧으면 1보다 작게, 1 = 탄약 측정 기준 총열)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Ballistics", meta = (ClampMin = "0.1")) float MuzzleVelocityScale = 1.f;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Ballistics") float BulletLifetime = 3.f;		// 총알이 사라지기까지 시간 (초)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Ballistics") float ZeroDistance	 = 10000.f;	// 영점 거리 (cm, 100m: 이 거리에서 크로스헤어에 맞음, 가까우면 약간 위, 멀면 아래)

	// 정밀도 (총·탄 자체의 오차, 반동과 별개)
	//	- 탄착군 지름 각도 (MOA: 1/60도, 100m에서 약 2.9cm), 사격 방향을 이 원뿔 안에서 흩뜨림
	//	- 서버가 시드 + 발 번호로 적용 -> 쏜 사람 화면도 같은 값, 조작으로 없앨 수 없음
	//	- 추후 탄약 등급·부착물(총열 등) 배율을 GetAccuracyMOA에서 곱함
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Ballistics") float AccuracyMOA = 2.f;

	// 반동 (설정 설명은 FTPSWeaponRecoilSettings, 'ShowOnlyInnerProperties': 구조체 안 항목을 바로 펼쳐 표시)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Recoil", meta = (ShowOnlyInnerProperties))
	FTPSWeaponRecoilSettings RecoilSettings;

	/**
	 * 무기 리그 규칙 (모든 무기 공통, 움직임은 뼈 축이 아니라 메시 축 기준)
	 *	- 메시 축	: 총구 +Y, 위 +Z
	 *	- Bolt		: 노리쇠, 메시 -Y(뒤)로 이동
	 *	- Safety	: 조정간 레버, 뼈 위치(축 핀)에서 메시 X축으로 회전, +각도 = 레버 내림 (안전 -> 연사 -> 단발 순으로 커짐)
	 *	- Trigger	: 방아쇠, 뼈 위치(축 핀)에서 메시 X축으로 회전, +각도 = 당김 (아래쪽 끝이 뒤로)
	 *	- Magazine 등은 추가할 때 같은 방식으로 정함
	 */
	 // 조정간
	 //	- FireModes			: 이 무기에 있는 모드와 레버 순서 (배열 순서 = 레버 순서, 없는 모드는 넣지 않음), 칸마다 레버 각도 (도, 메시 X축, + = 내림)
	 //	- DefaultFireMode	: 장착할 때 모드 (목록에 없으면 안전이 아닌 첫 모드)
	 //	- BurstCount		: 점사 발 수 (점사가 있는 무기만 사용)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|FireMode") TArray<FTPSFireModeSetting> FireModes;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|FireMode") ETPSFireMode				  DefaultFireMode = ETPSFireMode::Auto;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon|FireMode", meta = (ClampMin = "2", ClampMax = "3")) int32 BurstCount = 3;

	// 노리쇠 최대 후퇴 거리 (cm, 메시 -Y 방향)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Animation", meta = (ClampMin = "0")) float BoltTravel = 10.f;

	// 방아쇠 당김 각도 (도, 메시 X축, + = 당김)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Animation") float TriggerPullAngle = 18.f;

	// 총알 경로 디버그 표시
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|FX") bool bDrawDebugTrace = false;

	// 서버 검증 (원격 플레이어의 발은 쏜 시각의 서버 상태 기록으로 검사 = 되감기)
	//	- 모든 발: 발 번호, 연사 속도(쏜 시각 기준 발사 예산), 출발점 거리, 큰 각도(최후 안전장치)
	//	- 원격 플레이어만 (서버가 직접 조종하는 호스트·AI는 쏘는 쪽 검사를 그대로 믿음): 쏜 시각, 사격 가능 상태·준비 시간, 사격 경로, 기대 방향과의 오차
	//	- 쏜 시각		: 쏘는 쪽 시계 + 서버가 관찰한 가장 작은 시간 차(= 가장 짧은 지연) -> 서버 시계 기준, 캐릭터의 상태 기록 시간보다 오래되면 거부
	//	- 되감기 구간	: 쏜 시각 - ServerRewindMargin ~ 지금 (서버는 클라이언트의 상태를 도착한 뒤 반영하므로, 쏜 순간의 상태는 쏜 시각 이후 기록에 있음)
	//	- ServerFireBurstShots		: 발사 예산 최대치 (쏜 시각 간격 / 발사 간격만큼 채워지고 한 발에 1 소모, 쏘는 쪽 프레임 단위 오차와 지연 변화를 흡수)
	//	- ServerRewindMargin		: 되감기 구간 앞쪽 여유 (이동 정보와 발사 요청의 도착 시간 차이, 프레임 오차)
	//	- ServerRewindInterpStep	: 이웃한 상태 기록의 조준이 이 각도(도)보다 벌어지면 그 사이를 나눠서 평가 (네트워크에서 합쳐져 서버에 도착하지 않은 중간 조준 보완)
	//	- ServerFireGraceTime		: 준비 시간 유예 (사격 가능이 된 뒤 ReadyTime - 이 값 이상 지났으면 준비됨)
	//	- ShotAngleTolerance		: 기대 방향과의 허용 오차 = 기본(조준 / 비조준) + 쏜 순간의 총구 튐(검증 전용 반동) + (비조준만) 조준 회전 속도 x ShotAngleTurnLagTimeHip
	//									(비조준 상체가 카메라를 늦게 따라오는 시간, 상태 기록마다 그 순간의 회전 속도로 따로 계산해 하나라도 허용치 안이면 통과)
	//	- ShotNearObstacleDistance	: 받은 사격 방향 바로 앞 이 거리 안이 장애물이면 방향 검사 생략 (벽에 붙어 쏘면 총신이 크게 벗어나지만 탄은 바로 앞 벽에 맞음)
	//	- bEnforceShotDirection		: 방향 오차로 실제 거부할지 (허용치 측정 중에는 끄고 로그만)
	//	- bLogShotValidation		: 원격 플레이어의 발마다 검사 값과 거부 원인을 Output Log에 출력 (측정·디버깅용)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") float MaxShotOriginDistance    = 300.f;	// 총구가 캐릭터에서 이 거리보다 멀면 거부
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") float MaxShotAngleError		   = 60.f;	// 사격 방향이 조준 방향과 이 각도보다 다르면 거부
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") float ServerFireBurstShots	   = 2.f;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") float ServerRewindMargin	   = 0.05f;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") float ServerRewindInterpStep   = 1.f;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") float ServerFireGraceTime	   = 0.15f;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") float ShotAngleToleranceADS    = 3.f;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") float ShotAngleToleranceHip    = 6.f;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") float ShotAngleTurnLagTimeHip  = 0.12f;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") float ShotNearObstacleDistance = 300.f;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") bool  bEnforceShotDirection    = true;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") bool  bLogShotValidation	   = false;

private:
	// 방아쇠 처리 (Tick에서 호출, 이번 프레임 애니메이션이 끝난 뒤): 쏠 이유·발 수 제한·연사 간격·준비 상태를 확인해 발사
	void UpdateTrigger();

	// 사격 방향을 측정해 서버로 보냄 (UpdateTrigger에서 호출, 실제로 쐈으면 true / 총구가 장애물에 너무 가까우면 false)
	bool PerformLocalFire();

	// 한 번 누름에 쏠 수 있는 최대 발 수 (단발 1, 점사 BurstCount, 연사 제한 없음, 안전 0)
	int32 GetMaxShotsPerPress() const;

	// 총알 발사 (bAuthoritative: 서버 판정용 = 데미지, 아니면 화면용, ShotIndex: 발 번호 -> 예광탄 주기)
	void SpawnBullet(const FVector& Origin, const FVector& Direction, bool bAuthoritative, int32 ShotIndex);

	AController* GetOwnerController() const;

	// 탄약
	//	- GetAmmoFragment	: 탄약 아이템의 탄약 조각 (없으면 nullptr)
	//	- GetMuzzleVelocity	: 실제 총구 속도 (cm/s, 탄약 기준 총구 속도 x 총구 속도 배율, 탄약 설정이 없으면 0)
	const UTPSAmmoFragment* GetAmmoFragment()   const;
	float					GetMuzzleVelocity() const;

	// 영점을 적용한 조준점 (출발점 -> 조준점 방향을 영점 거리에서 크로스헤어에 맞도록 위로 올림)
	FVector GetZeroedAimPoint(const FVector& Origin, const FVector& AimPoint) const;

	// 출발점에서 총신이 겨눌 점 (영점 + 총구 튐 BarrelKick, GetBarrelAimPoint는 출발점 = 지금 총구, 튐 = 지금 반동)
	FVector GetBarrelAimPointFrom(const FVector& Origin, const FVector& AimPoint, const FVector2D& BarrelKick) const;

	// 서버 검증
	//	- GetExpectedShotDirection	: 받은 출발점에서 기대되는 사격 방향 (조준선 위에서 받은 방향과 가장 가까운 점을 겨눈 총신, 조준선은 되감기 구간의 상태 기록 중 하나, BarrelKick: 쏜 순간의 총구 튐)
	//	- GetShotAngleTolerance		: 기대 방향과의 허용 각도 (AimTurnSpeed: 그 상태의 조준 회전 속도, RecoilDeviation: 쏜 순간의 총구 튐 크기)
	//	- IsShotPathBlocked			: 몸 -> 손 -> 총구 경로가 막혔는지 (총구를 벽 너머로 내민 사격, BodyLocation: 쏜 순간의 캐릭터 위치)
	//	- IsShotNearObstacle		: 받은 사격 방향 바로 앞(ShotNearObstacleDistance 안)이 장애물(캐릭터 제외)인지
	FVector GetExpectedShotDirection(const FVector& ShotOrigin, const FVector& ShotDirection, const FVector& ViewLocation, const FVector& ViewDirection, const FVector2D& BarrelKick) const;
	float	GetShotAngleTolerance(float AimTurnSpeed, float RecoilDeviation)																										  const;
	bool	IsShotPathBlocked(const FVector& BodyLocation, const FVector& ShotOrigin, const FVector& ShotDirection)																	  const;
	bool	IsShotNearObstacle(const FVector& ShotOrigin, const FVector& ShotDirection)																								  const;

	// 정밀도
	//	- GetAccuracyMOA	: 최종 정밀도 (무기 x 추후 탄약·부착물 배율)
	//	- ApplyDispersion	: 사격 방향을 정밀도 원뿔 안에서 흩뜨림 (시드 + 발 번호 -> 서버·쏜 사람 화면이 같은 값)
	float	GetAccuracyMOA()										   const;
	FVector ApplyDispersion(const FVector& Direction, int32 ShotIndex) const;

	// 반동 입력
	//	- IsOwnerADS				: 조준 중인지 (조준 단계는 다른 플레이어에게도 복제됨, AI는 비조준으로 봄)
	//	- GetRecoilScale			: 수직(X)·수평(Y) 배율 = 이동 중 배율 x 부착물 (추후 손잡이 등)
	//	- GetLocalPlayerController	: 이 컴퓨터가 조종하는 플레이어의 컨트롤러 (조준 이동 대상, AI·다른 사람이면 nullptr)
	bool			   IsOwnerADS()				  const;
	FVector2D		   GetRecoilScale()			  const;
	APlayerController* GetLocalPlayerController() const;

	/**
	 * 네트워크 함수 (RPC - Remote Procedure Call)
	 *	- 호출은 한 컴퓨터에서 하지만, 실제 실행은 서버나 다른 클라이언트에서 일어남
	 *	- 발사·재장전 요청(클라이언트 -> 서버)은 캐릭터의 ServerFireWeapon·ServerReloadWeapon (상태 변경 요청과 같은 채널이라 순서가 보장됨)
	 */

	// 'NetMulticast'	: 서버에서 호출하면 서버 자신과 접속한 모든 클라이언트에서 실행
	// 'Unreliable'		: 도착을 보장하지 않음, 대신 빠르고 네트워크 부담이 적음 (화면용이라 빠져도 판정에는 영향 없음)
	// bChambered		: 쏜 뒤 약실에 다음 탄이 올라왔는지 (다른 화면의 노리쇠가 복귀하며 새 탄을 싣는지, 약실 상태는 본인에게만 복제되므로 발마다 함께 보냄)
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastFireEffects(FVector_NetQuantize ShotOrigin, FVector_NetQuantizeNormal ShotDirection, int32 ShotIndex, bool bChambered);

	UPROPERTY(Replicated) int32	LastProcessedShotIndex = -1;	// 서버가 처리한(통과·거부 모두) 마지막 발 번호 (쏜 사람에게만, 예측 탄 수의 기준)
	UPROPERTY(Replicated) int32	ShotSeed			   = 0;		// 사격 무작위 시드 (반동·정밀도, 서버가 정해 처음 한 번 복제)

	// 현재 사격 모드 (서버가 정함, 모두에게 복제 -> 레버 각도, 생성 직후·바닥은 안전)
	UPROPERTY(ReplicatedUsing = OnRep_FireMode) ETPSFireMode FireMode = ETPSFireMode::Safe;

	// 이 무기에 있는 모드인지
	bool HasFireMode(ETPSFireMode Mode) const;

	// 사격 모드가 바뀜 (클라이언트: 복제 알림, 서버: CycleFireModeOnServer가 직접 호출, OldMode: 바뀌기 전 모드)
	UFUNCTION()
	void OnRep_FireMode(ETPSFireMode OldMode);

	int32 LocalShotIndex	  = 0;		// 쏜 발 수 (다음 발 번호, 쏜 사람 쪽)
	int32 LastServerShotIndex = -1;		// 서버가 마지막으로 받은 발 번호 (같은 요청 반복·조작 차단)
	float BarrelLength		  = 0.f;	// 손잡이(무기 위치) -> 총구 거리 (서버의 사격 경로 검사, 무기 고유값)

	FTPSWeaponRecoil Recoil;							// 반동 상태와 계산 (총구 튐·조준 이동)
	FTPSWeaponRecoil ValidationRecoil;					// 서버 검증 전용 반동 (원격 플레이어의 쏜 시각 간격으로 진행 -> 쏜 순간의 총구 튐 재현, 화면용 Recoil은 받아들인 시각 기준)
	float			 ValidationRecoilTime = -1000.f;	// 검증 전용 반동을 마지막으로 진행한 쏜 시각

	float TimeBetweenShots		 = 0.1f;
	float LastLocalFireTime		 = -1000.f;
	float ServerFireBudget		 = 0.f;								// 서버 발사 예산 (쏜 시각 간격만큼 채워지고 한 발에 1 소모, 최대 ServerFireBurstShots)
	float LastServerFireTime	 = -1000.f;							// 서버가 마지막으로 받아들인 발의 쏜 시각 (서버 시계)
	float ServerClientTimeOffset = TNumericLimits<float>::Max();	// 서버 시계 - 쏘는 쪽 시계의 가장 작은 값 (= 가장 짧은 지연, 쏜 시각을 서버 시계로 바꿀 때 더함)

	// 방아쇠 상태 (쏘는 쪽 전용, 복제 안 함)
	//	- bTriggerHeld		: 방아쇠를 누르고 있음
	//	- ShotsThisPress	: 이번 누름에 쏜 발 수 (단발·점사 제한)
	//	- OwedShots			: 이번 누름에 보장한, 아직 못 쏜 발 수 (준비 시간 중 놓아도 쏨)
	//	- NextShotTime		: 다음 발(빈 격발 포함)을 쏠 수 있는 시각 (연사 간격, 연타로 연사 속도를 넘지 않게)
	//	- FireStanceUntil	: 사격 자세를 유지하는 시각 (마지막 발 + FireStanceHoldTime, 탄이 있을 때는 놓은 때 + FireStanceHoldTime)
	//	- StanceShots		: 이어진 사격의 발 수 (사격 자세가 유지되는 동안, 캐릭터가 사격 자세가 끝날 때 꺼내 감)
	bool  bTriggerHeld	  = false;
	int32 ShotsThisPress  = 0;
	int32 OwedShots		  = 0;
	float NextShotTime	  = -1000.f;
	float FireStanceUntil = -1000.f;
	int32 StanceShots	  = 0;
};

// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/TPSTypes.h"
#include "Weapon/TPSWeaponRecoil.h"
#include "TPSWeapon.generated.h"

class  USkeletalMeshComponent;
class  USoundBase;
class  UTPSItemData;
class  UTPSInventoryComponent;
class  UTPSCharacterWeaponAnimSet;
class  APawn;
class  APlayerController;
struct FCollisionQueryParams;

/**
 * 투사체 무기 (서버 권한 방식)
 *	- 연사 타이밍과 사격 방향(총구 위치 + 총신 방향)은 발사하는 쪽(로컬 플레이어 / 서버 AI)에서 계산
 *	- 사격 방향은 이번 프레임 애니메이션이 끝난 뒤 측정 (Tick, TG_PostUpdateWork)
 *	- 서버는 받은 위치·방향을 검증한 뒤 판정용 총알 발사, 탄약 차감 (비행·명중·데미지는 UTPSWeaponBallisticsSubsystem)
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

	// 사격 출발점(총구)과 방향(총신, 총구 튐이 탄도에 반영)
	void GetShotOriginAndDirection(FVector& OutOrigin, FVector& OutDirection) const;

	// 사격 불가 -> 가능이 된 뒤 발사할 수 있기까지의 시간 (총이 올라오는 동안)
	float GetReadyTime() const { return ReadyTime; }

	// 총신이 겨눌 점 (상체 보정의 목표) = 조준점 + 영점 + 총구 튐
	FVector GetBarrelAimPoint(const FVector& AimPoint) const;

	// 반동으로 총구가 크로스헤어에서 벗어난 정도 (도, 총구 튐 + 비조준 상체가 못 따라온 카메라 반동, 적응형 크로스헤어·총구 가림 판정 공용)
	UFUNCTION(BlueprintPure, Category = "Weapon|Recoil")
	float GetRecoilDeviation() const;

	void StartFire();
	void StopFire();
	void Reload();
	void CancelReload();	// 서버 전용, 탄약 변화 없음

	// 바닥의 무기를 주웠을 때 장전된 탄 수 설정 (서버 전용)
	void SetCurrentAmmo(int32 NewAmmo);

	// 예비 탄약이 있는지 확인 (인벤토리가 본인에게 복제되므로 본인 화면에서도 사용 가능)
	bool HasReserveAmmo() const;

	UFUNCTION(BlueprintPure, Category = "Weapon") int32						  GetCurrentAmmo()  const { return CurrentAmmo; }
	UFUNCTION(BlueprintPure, Category = "Weapon") int32						  GetMagazineSize() const { return MagazineSize; }
	UFUNCTION(BlueprintPure, Category = "Weapon") bool						  IsReloading()		const { return bReloading; }
	UFUNCTION(BlueprintPure, Category = "Weapon") ETPSAmmoType				  GetAmmoType()		const { return AmmoType; }
	UFUNCTION(BlueprintPure, Category = "Weapon") UTPSItemData*				  GetItemData()		const { return ItemData; }
	UFUNCTION(BlueprintPure, Category = "Weapon") UTPSCharacterWeaponAnimSet* GetAnimSet()		const { return AnimSet; }

	/**
	 * 조준점 계산 (상체 조준, 총구 가림 표시 공용)
	 *	- 내 캐릭터(+ 서버의 AI)	: 카메라 위치/방향 기준
	 *	- 다른 플레이어				: 눈 위치 + 복제된 조준 각도 기준 (근사)
	 *	- 'BlueprintPure = false'	: 실행 핀이 있는 노드로 만듦 (호출할 때마다 트레이스가 실행되므로 한 번만 부르고 변수로 저장해서 사용)
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Weapon|Aim")
	FVector GetAimPoint() const;

	// 조준점 + 맞은 면의 법선 (아무것도 맞지 않으면 법선 = 0, 캐릭터 AO가 같은 면이 이어지는지 판단할 때 사용)
	FVector GetAimPointAndNormal(FVector& OutNormal) const;

	// 조준 시점 (위치 + 방향), GetAimPoint의 트레이스 기준과 같음 (캐릭터 AO의 부드러운 조준도 사용)
	void GetAimView(FVector& OutLocation, FVector& OutDirection) const;

	/**
	 * 총구 가림 상태 (HUD 표시, 사격 제한 공용)
	 *	- Blocked / TooClose면 탄이 맞을 위치를 OutBlockPoint로 반환
	 *	- 호출할 때마다 트레이스 최대 3번 (조준점 + 총신 + 사격 방향)
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Weapon|Aim")
	ETPSMuzzleBlockState GetMuzzleBlockState(FVector& OutBlockPoint) const;

	// 총구 위치/방향 (상체 조준 보정, 총구 가림 판정 공용)
	//	- 위치: 'Muzzle' 소켓이 없으면 무기 액터 위치
	//	- 방향: 무기 규칙상 총구 방향 = 메시의 +Y
	FVector GetMuzzleLocation()	 const;
	FVector GetMuzzleDirection() const;

	// 왼손 손잡이 위치 (월드, 왼손 IK 목표, 소켓이 없으면 무기 액터 위치)
	FTransform GetLeftHandGripTransform() const;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	TObjectPtr<USkeletalMeshComponent> Mesh;

	// 총구 소켓 이름 (메시에 소켓이 없으면 액터 위치에서 발사)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	FName MuzzleSocketName = TEXT("Muzzle");

	// 왼손 손잡이 소켓 이름 (왼손 IK 목표)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	FName LeftHandSocketName = TEXT("LeftHand");

	// 이 무기를 나타내는 아이템 (드롭, 가치 계산용)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	TObjectPtr<UTPSItemData> ItemData;

	// 이 무기를 들었을 때 캐릭터가 쓰는 애니메이션 세트 (무기 타입 공용, 타입 부모 BP에서 지정)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	TObjectPtr<UTPSCharacterWeaponAnimSet> AnimSet;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon")
	ETPSAmmoType AmmoType = ETPSAmmoType::Rifle;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Stats") float Damage			= 20.f;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Stats") float Range			= 100000.f;	// 조준점을 찾는 최대 거리 (먼 목표도 실제 지점을 찾아야 총신이 정확히 향함, 총알 사거리는 탄도로 결정)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Stats") float RoundPerMinute = 600.f;	// 분당 발사 수
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Stats") int32 MagazineSize	= 30;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Stats") float ReloadTime		= 2.f;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Stats") float ReadyTime		= 0.25f;	// 사격 불가 -> 가능 후 발사까지 (달리기 멈춤, 착지 등, 총이 올라오는 시간)

	// 탄도 (실제 총알, 기본값 = 5.45x39mm 근사)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Ballistics") float MuzzleVelocity  = 88000.f;	// 총구 속도 (cm/s, 880 m/s)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Ballistics") float DragCoefficient = 0.00001f;	// 공기저항 계수 (1/cm, 속도^2에 비례해 감속, 300m에서 약 650 m/s)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Ballistics") float BulletLifetime  = 3.f;		// 총알이 사라지기까지 시간 (초)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Ballistics") float ZeroDistance	  = 10000.f;	// 영점 거리 (cm, 100m: 이 거리에서 크로스헤어에 맞음, 가까우면 약간 위, 멀면 아래)

	// 반동 (설정 설명은 FTPSWeaponRecoilSettings, 'ShowOnlyInnerProperties': 구조체 안 항목을 바로 펼쳐 표시)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Recoil", meta = (ShowOnlyInnerProperties))
	FTPSWeaponRecoilSettings RecoilSettings;

	UPROPERTY(EditDefaultsOnly, Category = "Weapon|FX") TObjectPtr<USoundBase> FireSound;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|FX") bool				   bDrawDebugTrace = true;

	// 총구 가림 판정 (총신이 실제로 맞힐 곳 기준)
	//	- Tolerance			: 조준점보다 이만큼 이상 앞에서 막혀야 "앞에 장애물"로 봄 (조준점 표면 자체는 장애물이 아님)
	//	- TooCloseDistance	: 앞의 장애물이 총구에서 이 거리 안이면 사격 불가
	//	- MaxDistance		: 총구에서 총신 방향으로 이 거리까지만 검사 (더 먼 곳은 표시하지 않음)
	//	- AngleTolerance	: 맞힐 곳이 카메라에서 볼 때 조준점과 이 각도(도)보다 벌어지면 표시 (비스듬한 면의 아주 작은 총신 오차는 무시, 반동으로 생긴 어긋남은 더해서 제외)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Aim") float MuzzleBlockTolerance		 = 10.f;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Aim") float MuzzleTooCloseDistance	 = 30.f;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Aim") float MuzzleBlockMaxDistance	 = 500.f;
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Aim") float MuzzleBlockAngleTolerance = 0.5f;

	// 서버 검증 (총신은 부드러운 조준·사격 애니메이션·반동·총구 옆 오프셋만큼 조준 방향과 다를 수 있어 여유를 둠)
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") float MaxShotOriginDistance = 300.f;	// 총구가 캐릭터에서 이 거리보다 멀면 거부
	UPROPERTY(EditDefaultsOnly, Category = "Weapon|Validation") float MaxShotAngleError		= 60.f;		// 사격 방향이 조준 방향과 이 각도보다 다르면 거부

private:
	// 발사 요청 (로컬 연사 타이머에서 호출, 실제 발사는 이번 프레임 애니메이션이 끝난 뒤 Tick에서)
	void LocalFire();

	// 사격 방향을 측정해 서버로 보냄 (Tick에서 호출)
	void PerformLocalFire();

	// 요청 검증 후 판정용 총알 발사 (서버)
	void HandleShot(const FVector& ShotOrigin, const FVector& ShotDirection, int32 ShotIndex);

	// 총알 발사 (bAuthoritative: 서버 판정용 = 데미지, 아니면 화면용)
	void SpawnBullet(const FVector& Origin, const FVector& Direction, bool bAuthoritative);

	void StartReloadOnServer();
	void FinishReload();

	UTPSInventoryComponent* GetOwnerInventory()  const;
	AController*			GetOwnerController() const;

	// 공용 도우미
	//	- GetOwnerPawn		: 무기를 든 캐릭터 (없으면 nullptr)
	//	- MakeTraceParams	: 무기 자신과 주인을 제외한 트레이스 설정
	APawn*				  GetOwnerPawn()				  const;
	FCollisionQueryParams MakeTraceParams(FName TraceTag) const;

	// 시점 위치/방향에서 조준점을 찾는 트레이스 (GetAimPoint가 사용, OutNormal을 주면 맞은 면의 법선도 반환)
	FVector TraceAimPoint(const FVector& ViewLocation, const FVector& ViewDirection, FVector* OutNormal = nullptr) const;

	// 영점을 적용한 조준점 (총구 -> 조준점 방향을 영점 거리에서 크로스헤어에 맞도록 위로 올림)
	FVector GetZeroedAimPoint(const FVector& AimPoint) const;

	// 반동 입력
	//	- IsOwnerADS				: 조준 중인지 (조준 단계는 다른 플레이어에게도 복제됨, AI는 비조준으로 봄)
	//	- GetRecoilAxisScale		: 수직(X)·수평(Y) 축 배율 (지금은 1, 추후 손잡이 등 부착물의 배율을 곱함)
	//	- GetLocalPlayerController	: 이 컴퓨터가 조종하는 플레이어의 컨트롤러 (카메라 반동 대상, AI·다른 사람이면 nullptr)
	bool			   IsOwnerADS()				  const;
	FVector2D		   GetRecoilAxisScale()		  const;
	APlayerController* GetLocalPlayerController() const;

	/**
	 * 네트워크 함수 (RPC - Remote Procedure Call)
	 *	- 클라이언트가 호출하면 서버에서 실행되는 함수
	 *	- 호출은 자신의 컴퓨터(클라이언트)에서 하지만, 실제 실행은 서버나 다른 클라이언트에서 일어남
	 */
	 // 'Reliable'	: 네트워크가 불안정해도 반드시 도착을 보장
	 //	- ShotIndex	: 쏜 발 번호 (반동 무작위 값을 서버·다른 화면이 같게 재현)
	UFUNCTION(Server, Reliable)
	void ServerFire(FVector_NetQuantize ShotOrigin, FVector_NetQuantizeNormal ShotDirection, int32 ShotIndex);

	UFUNCTION(Server, Reliable)
	void ServerReload();

	// 'NetMulticast'	: 서버에서 호출하면 서버 자신과 접속한 모든 클라이언트에서 실행
	// 'Unreliable'		: 도착을 보장하지 않음, 대신 빠르고 네트워크 부담이 적음 (화면용이라 빠져도 판정에는 영향 없음)
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastFireEffects(FVector_NetQuantize ShotOrigin, FVector_NetQuantizeNormal ShotDirection, int32 ShotIndex);

	UPROPERTY(Replicated) int32 CurrentAmmo = 0;
	UPROPERTY(Replicated) bool  bReloading  = false;
	UPROPERTY(Replicated) int32 RecoilSeed  = 0;	// 반동 무작위 시드 (서버가 정해 처음 한 번 복제)

	int32			 LocalShotIndex = 0;	// 쏜 발 수 (다음 발 번호, 쏜 사람 쪽)
	FTPSWeaponRecoil Recoil;				// 반동 상태와 계산 (카메라 반동·회복·총구 튐)

	// 타이머 핸들
	//	- 언리얼의 타이머는 "몇 초 뒤에, 또는 몇 초마다 함수를 실행"하라는 예약 기능
	//	- 핸들은 그 예약을 가리키는 "번호표", 후에 이 번호표로 예약을 취소할 수 있음
	FTimerHandle FireTimerHandle;		// 연사 예약
	FTimerHandle ReloadTimerHandle;		// 재장전 완료 예약

	float TimeBetweenShots	 = 0.1f;
	float LastLocalFireTime  = -1000.f;
	float LastServerFireTime = -1000.f;

	bool bLocalShotPending = false;		// 이번 프레임에 발사 요청이 있음 (Tick에서 처리)
};

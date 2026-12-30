// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Item/Weapon/TPSWeaponComponent.h"
#include "Item/Weapon/TPSWeaponTypes.h"
#include "TPSWeaponFXComponent.generated.h"

class USoundBase;
class UNiagaraSystem;
class UNiagaraComponent;
class USkeletalMeshComponent;
class UCameraShakeBase;
class APlayerController;
class UStaticMesh;

/**
 * 무기 사격 연출 (무기가 기본 컴포넌트로 가짐, 화면용이라 복제하지 않음)
 *	- 사격 컴포넌트가 한 발마다 PlayFireEffects 호출: 쏜 사람 화면은 PerformLocalFire에서 즉시, 다른 화면은 MulticastFireEffects에서
 *	- 연출: 사격음, 총구 화염, 노리쇠 알림 (모든 화면) -> 노리쇠가 끝까지 후퇴한 시점에 탄피 배출 (모든 화면)·노리쇠 소리 (쏜 사람 화면만)
 *	  카메라 흔들림 (쏜 사람 화면만, PlayFireCameraShake)
 *	- 무기 흔들림 소리: 캐릭터가 몸이 크게 움직일 때·매 걸음 알림 (PlaySway, 같은 큐, 겹침은 큐의 Concurrency), 쏜 사람 화면만
 *	- 설정: 무기 BP의 컴포넌트 패널에서 이 컴포넌트(FXComponent)를 선택해 지정
 *	- 총의 효과만 가짐 (총알의 효과인 예광탄·지나가는 소리·피탄은 탄약 조각, 탄도 서브시스템이 처리)
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSWeaponFXComponent : public UTPSWeaponComponent
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트
	//~=====================================================================

public:
	UTPSWeaponFXComponent();


	//~=====================================================================
	//~ 사격 (발마다: 사격음, 총구 화염, 노리쇠, 탄피, 카메라 흔들림)
	//~=====================================================================

public:
	//~ [동작]
	/**
	 * 사격 연출 한 발
	 *	- WeaponMesh		: 총구 소켓이 있는 무기 메시
	 *	- MuzzleSocketName	: 총구 소켓 이름 (총구 화염이 붙는 곳)
	 *	- ShotOrigin		: 총구 위치 (사격음 위치)
	 *	- ShellMesh			: 탄피 메시 (무기가 장전한 탄약의 값, nullptr이면 나이아가라에 지정된 기본 메시)
	 *	- bChambered		: 쏜 뒤 약실에 다음 탄이 올라왔는지 (노리쇠가 복귀하며 새 탄을 싣는지, 쏜 사람 = 예측 값, 다른 화면 = 서버 값)
	 */
	void PlayFireEffects(USkeletalMeshComponent* WeaponMesh, FName MuzzleSocketName, const FVector& ShotOrigin, UStaticMesh* ShellMesh, bool bChambered);

	// 사격 카메라 흔들림 (쏜 사람 화면만, 사격 컴포넌트가 쏜 사람의 발사 처리에서 호출, bADS: 조준 중이면 조준 배율)
	void PlayFireCameraShake(APlayerController* ShooterController, bool bADS) const;

protected:
	//~ [설정]
	// 사격음 (발마다 재생, 사운드 큐로 여러 소리 중 무작위)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Sound")
	TObjectPtr<USoundBase> FireSound;

	// 노리쇠 소리 (발마다 노리쇠가 끝까지 후퇴한 시점, 내 화면 전용)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Sound")
	TObjectPtr<USoundBase> BoltSound;

	// 총구 화염 (한 발마다 총구 소켓에 붙여 생성, 풀링)
	//	- MuzzleFlashRotation	: 소켓 기준 회전 보정 (Niagara 시스템이 앞으로 보는 축을 총열 방향에 맞춤, AK12 Muzzle 소켓은 +X가 총열 방향)
	UPROPERTY(EditDefaultsOnly, Category = "FX|MuzzleFlash")
	TObjectPtr<UNiagaraSystem> MuzzleFlashSystem;

	UPROPERTY(EditDefaultsOnly, Category = "FX|MuzzleFlash")
	FRotator MuzzleFlashRotation = FRotator::ZeroRotator;

	UPROPERTY(EditDefaultsOnly, Category = "FX|ShellEject")
	TObjectPtr<UNiagaraSystem> ShellEjectSystem;

	UPROPERTY(EditDefaultsOnly, Category = "FX|ShellEject")
	FName ShellEjectSocketName = TEXT("Eject");

	// 사격 카메라 흔들림 (화면만 흔듦, 조준 방향·판정은 그대로)
	//	- FireCameraShake	: 흔들림 에셋 (CameraShakeBase 블루프린트, Single Instance 권장: 연사 때 쌓이지 않음)
	//	- ScaleHip / ScaleADS	: 비조준 / 조준 배율 (조준은 어깨에 붙여 덜 흔들림)
	UPROPERTY(EditDefaultsOnly, Category = "FX|CameraShake")
	TSubclassOf<UCameraShakeBase> FireCameraShake;

	UPROPERTY(EditDefaultsOnly, Category = "FX|CameraShake", meta = (ClampMin = "0")) float FireCameraShakeScaleHip = 1.f;
	UPROPERTY(EditDefaultsOnly, Category = "FX|CameraShake", meta = (ClampMin = "0")) float FireCameraShakeScaleADS = 0.25f;

private:
	//~ [동작]
	// 노리쇠가 끝까지 후퇴한 시점 (노리쇠 소리 + 탄피)
	void PlayBoltRearward(USkeletalMeshComponent* WeaponMesh, UStaticMesh* ShellMesh) const;

	void SpawnShellEject(USkeletalMeshComponent* WeaponMesh, UStaticMesh* ShellMesh) const;


	//~=====================================================================
	//~ 사격 종료 후 총구 연기
	//~=====================================================================

public:
	//~ [동작]
	// 사격 종료 후 총구 연기 (캐릭터가 이어진 사격이 끝날 때 호출, 모든 화면, 다시 쏘면 PlayFireEffects가 멈춤)
	void PlayBarrelSmoke();

protected:
	//~ [설정]
	// 사격 종료 후 총구 연기 (총구 소켓에 붙여 생성, 최소 발 수는 캐릭터의 FireReleaseMinShots)
	UPROPERTY(EditDefaultsOnly, Category = "FX|BarrelSmoke")
	TObjectPtr<UNiagaraSystem> BarrelSmokeSystem;

private:
	//~ [상태]
	TWeakObjectPtr<UNiagaraComponent> BarrelSmoke;	// 나오고 있는 총구 연기 (다시 쏘면 멈추기 위해)


	//~=====================================================================
	//~ 그 밖의 소리 (빈 격발, 조정간, 흔들림, 재장전)
	//~=====================================================================

public:
	//~ [동작]
	// 빈 격발 (탄창이 빈 채 방아쇠를 당김, 쏜 사람 화면만 = 사격 컴포넌트가 방아쇠를 당길 때 호출)
	//	- WeaponMesh	: 무기 애님 인스턴스가 있는 무기 메시 (방아쇠만 당김, 노리쇠는 그대로)
	//	- Location		: 무기 위치
	void PlayDryFire(USkeletalMeshComponent* WeaponMesh, const FVector& Location) const;

	// 조정간 소리 (사격 모드끼리 바뀔 때, 사격 컴포넌트의 OnRep_FireMode가 호출, 쏜 사람 화면 전용, Location: 무기 위치)
	void PlayFireModeSwitch(const FVector& Location) const;

	// 무기 흔들림 소리 (캐릭터가 몸이 크게 움직일 때·매 걸음 호출, 쏜 사람 화면 전용, Location: 무기 위치, VolumeMultiplier: 음량 배율)
	void PlaySway(const FVector& Location, float VolumeMultiplier = 1.f) const;

	// 재장전 소리 (재장전 컴포넌트가 재장전 이벤트를 지날 때 호출, 모든 화면, 키워드에 소리가 없으면 아무것도 하지 않음)
	void PlayReloadSound(ETPSReloadEvent Event) const;

protected:
	//~ [설정]
	// 빈 격발 소리 (탄창이 빈 채 방아쇠를 당길 때, 누를 때마다 한 번, 내 화면 전용)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Sound")
	TObjectPtr<USoundBase> DryFireSound;

	// 조정간 소리 (사격 모드끼리 바뀔 때, 내 화면 전용)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Sound")
	TObjectPtr<USoundBase> FireModeSound;

	// 무기 흔들림 소리 (몸이 크게 움직일 때·걸을 때 총이 덜그럭거리는 소리, 내 화면 전용, 겹침은 큐의 Concurrency: 무기별 하나)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Sound")
	TObjectPtr<USoundBase> SwaySound;

	// 재장전 소리 (키워드별, 모든 화면: 내 화면 2D / 다른 화면 무기 위치 3D, 들리는 거리는 소리의 Attenuation)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Sound")
	TMap<ETPSReloadEvent, TObjectPtr<USoundBase>> ReloadSounds;
};

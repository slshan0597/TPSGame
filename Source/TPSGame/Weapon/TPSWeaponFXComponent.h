// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TPSWeaponFXComponent.generated.h"

class USoundBase;
class UNiagaraSystem;
class USkeletalMeshComponent;
class UCameraShakeBase;
class APlayerController;
class UTPSWeaponImpactSet;
class UStaticMesh;

/**
 * 무기 사격 연출 (무기가 기본 컴포넌트로 가짐, 화면용이라 복제하지 않음)
 *	- 무기가 한 발마다 PlayFireEffects 호출: 쏜 사람 화면은 PerformLocalFire에서 즉시, 다른 화면은 MulticastFireEffects에서
 *	- 연출: 사격음, 총구 화염, 노리쇠 알림, 탄피 배출 (모든 화면) / 카메라 흔들림 (쏜 사람 화면만, PlayFireCameraShake)
 *	- 설정: 무기 BP의 컴포넌트 패널에서 이 컴포넌트(FXComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSWeaponFXComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTPSWeaponFXComponent();

	/**
	 * 사격 연출 한 발
	 *	- WeaponMesh		: 총구 소켓이 있는 무기 메시
	 *	- MuzzleSocketName	: 총구 소켓 이름 (총구 화염이 붙는 곳)
	 *	- ShotOrigin		: 총구 위치 (사격음 위치)
	 *	- ShellMesh			: 탄피 메시 (무기가 장전한 탄약의 값, nullptr이면 나이아가라에 지정된 기본 메시)
	 */
	void PlayFireEffects(USkeletalMeshComponent* WeaponMesh, FName MuzzleSocketName, const FVector& ShotOrigin, UStaticMesh* ShellMesh) const;

	// 사격 카메라 흔들림 (쏜 사람 화면만, 무기가 쏜 사람의 발사 처리에서 호출, bADS: 조준 중이면 조준 배율)
	void PlayFireCameraShake(APlayerController* ShooterController, bool bADS) const;

	// 이 발의 예광탄 (발 번호가 주기에 맞으면 시스템, 아니면 nullptr, 모든 화면에서 같은 발 번호 -> 같은 결과)
	UNiagaraSystem* GetTracerSystem(int32 ShotIndex) const;

	// 궤적 (쏜 사람 화면의 모든 발, 쏜 사람인지는 무기가 판단)
	UNiagaraSystem* GetTrailSystem() const;

	// 피탄 효과 표 (모든 화면, 탄도 서브시스템이 총알이 맞은 순간 사용)
	UTPSWeaponImpactSet* GetImpactSet() const;

protected:
	// 사격음 (발마다 재생, 사운드 큐로 여러 소리 중 무작위)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Sound")
	TObjectPtr<USoundBase> FireSound;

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

	// 예광탄·궤적 (탄도를 따라가는 꼬리, 위치가 움직이면 꼬리를 남기는 시스템, 탄도 서브시스템이 매 프레임 옮김)
	//	- TracerSystem		: 예광탄 (빛나는 줄, 모든 화면, 주기에 맞는 발만)
	//	- TrailSystem		: 궤적 (희미한 줄, 쏜 사람 화면만, 모든 발)
	//	- TracerInterval	: N발마다 예광탄 (발 번호 % N == 0, 첫 발 포함, 0 = 예광탄 없음)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Tracer")
	TObjectPtr<UNiagaraSystem> TracerSystem;

	UPROPERTY(EditDefaultsOnly, Category = "FX|Tracer")
	TObjectPtr<UNiagaraSystem> TrailSystem;

	UPROPERTY(EditDefaultsOnly, Category = "FX|Tracer", meta = (ClampMin = "0")) int32 TracerInterval = 3;

	// 피탄 효과 표 (면 종류별 효과, 현재 탄약과 무관하게 공용, 탄약별로 달라야 하면 탄약 조각으로 옮김)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Impact")
	TObjectPtr<UTPSWeaponImpactSet> ImpactSet;

private:
	void SpawnShellEject(USkeletalMeshComponent* WeaponMesh, UStaticMesh* ShellMesh) const;
};

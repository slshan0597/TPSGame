// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TPSWeaponFXComponent.generated.h"

class USoundBase;
class UNiagaraSystem;
class USkeletalMeshComponent;

/**
 * 무기 사격 연출 (무기가 기본 컴포넌트로 가짐, 화면용이라 복제하지 않음)
 *	- 무기가 한 발마다 PlayFireEffects 호출: 쏜 사람 화면은 PerformLocalFire에서 즉시, 다른 화면은 MulticastFireEffects에서
 *	- 현재: 사격음, 총구 화염 / 추후: 탄피 배출, 카메라 셰이크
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
	 */
	void PlayFireEffects(USkeletalMeshComponent* WeaponMesh, FName MuzzleSocketName, const FVector& ShotOrigin) const;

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

private:
	void SpawnShellEject(USkeletalMeshComponent* WeaponMesh) const;
};

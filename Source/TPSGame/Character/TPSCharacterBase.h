// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Core/TPSTypes.h"
#include "TPSCharacterBase.generated.h"

class UTPSHealthComponent;
class ATPSWeapon;

/**
 * 플레이어와 적의 공통 부모 클래스
 *  - 체력, 사망
 *  - 무기 생성/장착, 사격 입력 전달
 *  - 사망 시 무기와 루트 드롭
 */
UCLASS(Abstract)	// 레벨에 직접 놓지 않고 상속을 통해서만 사용
class TPSGAME_API ATPSCharacterBase : public ACharacter
{
	GENERATED_BODY()

public:
	ATPSCharacterBase();

	UFUNCTION(BlueprintPure, Category = "Health")
	UTPSHealthComponent* GetHealthComponent() const { return HealthComponent; }

	UFUNCTION(BlueprintPure, Category = "Health")
	bool IsDead() const;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Destroyed()															 override;

	// 조작 주체(로컬 플레이어 또는 서버의 AI)에서 호출
	UFUNCTION(BlueprintCallable, Category = "Combat") void StartFire();
	UFUNCTION(BlueprintCallable, Category = "Combat") void StopFire();
	UFUNCTION(BlueprintCallable, Category = "Combat") void Reload();

	UFUNCTION(BlueprintCallable, Category = "Combat")
	ATPSWeapon* GetWeapon() const { return CurrentWeapon; }

	// 무기를 들고 있는지 (무장 해제 = 무기 없음, 무기 넣기 기능은 추후 개발)
	UFUNCTION(BlueprintPure, Category = "Combat") bool IsArmed() const;

	// 현재 상체 동작 (무기 상태에서 계산)
	UFUNCTION(BlueprintPure, Category = "Combat") ETPSActionState GetActionState() const;

	// 현재 이동 상태 (자식 클래스에서 상태를 덧붙임)
	UFUNCTION(BlueprintPure, Category = "Movement")
	virtual ETPSMoveState GetMoveState() const;

	// 현재 상태의 규칙으로 판단
	UFUNCTION(BlueprintPure, Category = "Aim") bool CanADSNow()	 const;
	UFUNCTION(BlueprintPure, Category = "Aim") bool CanFireNow() const;

	// 사격 가능 + 무기 준비 시간 경과 (실제 발사 판단, 자세와 사격 상태(bIsFiring)는 CanFireNow 기준으로 바로 바뀜)
	UFUNCTION(BlueprintPure, Category = "Aim") bool IsWeaponReady() const;

	// 상체 동작(재장전 등)을 지금 시작할 수 있는지
	UFUNCTION(BlueprintPure, Category = "Combat") bool CanStartActionNow() const;

	// 사격 애니메이션 재생 (무기가 한 발마다 호출, 마네킹 ABP에 전달)
	void PlayFireAnimation();

	// 무기를 생성해서 손에 장착 (서버 전용)
	ATPSWeapon* SpawnAndEquipWeapon(TSubclassOf<ATPSWeapon> WeaponClass);

protected:
	virtual void BeginPlay() override;

	// 이동 모드가 바뀔 때 엔진이 호출 (공중에 뜨면 진행 중인 동작 중단)
	virtual void OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode = 0) override;

	// 진행 중인 상체 동작 중단 (서버 전용, 현재: 재장전 취소/추후: 무기 교체에서도 사용)
	void InterruptAction();

	// 체력 컴포넌트의 OnDeath에 연결, 서버와 모든 클라이언트에서 호출됨
	UFUNCTION()
	virtual void HandleDeath(AActor* Victim, AController* KillerController);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTPSHealthComponent> HealthComponent;

	// 시체가 사라지기까지의 시간(초)
	UPROPERTY(EditDefaultsOnly, Category = "Health")
	float CorpseLifeSpan = 60.f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	TSubclassOf<ATPSWeapon> DefaultWeaponClass;

	// 무기를 붙일 스켈레탈 메시 소켓(또는 본) 이름
	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	FName WeaponSocketName = TEXT("hand_r");

	// 이동 상태별 행동 규칙 (Class Defaults에서 수정 가능, 표에 없는 상태는 모두 허용)
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Rules")
	TMap<ETPSMoveState, FTPSActionRules> MoveStateRules;

	// 현재 상태의 규칙
	const FTPSActionRules& GetCurrentRules() const;

	// 조준 단계에서 쓸 수 있는 공통 조건 (살아 있음 + 무장 + 동작 없음)
	bool IsUpperBodyFree() const;

	// 무기 준비 시간 갱신 (조작 주체의 Tick에서 호출)
	void UpdateWeaponReady(float DeltaSeconds);

	UPROPERTY(Replicated, VisibleInstanceOnly, BlueprintReadOnly, Category = "Combat")
	TObjectPtr<ATPSWeapon> CurrentWeapon;

private:
	float WeaponReadyRemaining = 0.f;	// 발사까지 남은 준비 시간 (사격 불가 동안은 가득, 사격 가능이 되면 줄어듦)
};

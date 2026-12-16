// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TPSCharacterFXComponent.generated.h"

class USoundBase;

/**
 * 캐릭터 연출 (캐릭터가 기본 컴포넌트로 가짐, 화면용이라 복제하지 않음)
 *	- 효과음(SFX)과 이후 발소리·옷·장비 소리·캐릭터 파티클 (보이스는 캐릭터 보이스 컴포넌트)
 *	- 캐릭터가 상태가 바뀔 때 호출 (점프·착지 등), 어느 화면에서 불려도 됨 -> 누구에게 들릴지는 공용 재생 함수가 거름
 *	- 소리 규칙: 효과음은 내 화면 전용 2D (남에게는 발소리만 3D, 발소리는 이후 단계), 볼륨 묶음 SCL_SFX
 *	- 설정: 캐릭터 BP의 컴포넌트 패널에서 이 컴포넌트(FXComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSCharacterFXComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTPSCharacterFXComponent();

	// 점프 시작 (캐릭터의 OnJumped가 호출)
	void PlayJump() const;

	// 착지 (캐릭터의 Landed가 호출, bHard: 강한 착지인지 = 캐릭터가 떨어진 속도로 판단)
	void PlayLand(bool bHard) const;

protected:
	UPROPERTY(EditDefaultsOnly, Category = "FX|Jump")
	TObjectPtr<USoundBase> JumpSound;

	UPROPERTY(EditDefaultsOnly, Category = "FX|Land")
	TObjectPtr<USoundBase> LandLightSound;

	UPROPERTY(EditDefaultsOnly, Category = "FX|Land")
	TObjectPtr<USoundBase> LandHardSound;

private:
	// 효과음 재생 (내 화면 전용 2D)
	void PlaySFX(USoundBase* Sound) const;
};

// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "UObject/ObjectKey.h"
#include "Core/TPSTypes.h"
#include "TPSCharacterVoiceComponent.generated.h"

class USoundBase;

/**
 * 캐릭터 보이스 한 종류
 *	- Sound			: 보이스 (사운드 큐: 여러 목소리 중 무작위, Sound Class(SCL_Voice)·Concurrency·우선순위(Priority)는 큐 설정)
 *	- MinInterval	: 이 보이스를 낸 뒤 다시 낼 수 있기까지의 시간 (초, 0 = 매번) -> 자주 일어나는 행동에서 같은 목소리가 반복되지 않게
 */
USTRUCT(BlueprintType)
struct FTPSCharacterVoice
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Voice")
	TObjectPtr<USoundBase> Sound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Voice", meta = (ClampMin = "0"))
	float MinInterval = 0.f;
};

/**
 * 캐릭터 보이스 (캐릭터가 기본 컴포넌트로 가짐, 화면용이라 복제하지 않음)
 *	- 캐릭터가 상태가 바뀔 때 호출 (점프·착지 등), 어느 화면에서 불려도 됨 -> 내 화면 전용 2D (공용 재생 함수가 거름)
 *	- 규칙
 *	  한 번에 하나 + 우선순위: 큐의 Concurrency(주인별 최대 1, Stop Lowest Priority)와 큐의 Priority
 *	  -> 같거나 높은 보이스는 지금 보이스를 끊고 나오고, 낮은 보이스는 나오지 않음 (사망 > 처치 > 재장전 > 피격 > 사격 종료 > 기타)
 *	  같은 보이스의 반복: 종류마다 최소 간격(MinInterval)
 *	- 효과음은 캐릭터 FX 컴포넌트 (볼륨 묶음도 다름: 보이스 SCL_Voice / 효과음 SCL_SFX)
 *	- 설정: 캐릭터 BP의 컴포넌트 패널에서 이 컴포넌트(VoiceComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSCharacterVoiceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTPSCharacterVoiceComponent();

	// 점프 시작 (캐릭터의 OnJumped가 호출)
	void PlayJump();

	// 착지 (캐릭터의 Landed가 호출, bHard: 강한 착지인지 = 캐릭터가 떨어진 속도로 판단)
	void PlayLand(bool bHard);

	// 사격 종료 (캐릭터의 OnFireStanceEnded가 호출: 오래 이어 쏜 사격 자세가 끝나는 순간)
	void PlayFireRelease();

	// 달리기 숨 한 번 (플레이어 캐릭터가 달리는 동안 몇 걸음마다 호출)
	//	- BreathIndex: 몇 번째 숨인지 (0부터, 달리기를 멈춰도 이어짐) -> 배열 순서대로, 끝까지 가면 처음으로
	void PlaySprintBreath(int32 BreathIndex);

	// 재장전 (무기의 재장전 컴포넌트가 호출)
	//	- PlayReloadStart	: 재장전을 처음부터 시작할 때 (재개는 제외)
	//	- PlayReloadEvent	: 재장전 이벤트를 지날 때 (키워드에 보이스가 없으면 아무것도 하지 않음)
	void PlayReloadStart();
	void PlayReloadEvent(ETPSReloadEvent Event);

protected:
	UPROPERTY(EditDefaultsOnly, Category = "Voice|Jump")
	FTPSCharacterVoice JumpVoice;

	// 착지 보이스 (일반 / 강한, 낼지·어느 쪽인지는 캐릭터가 떨어진 속도로 판단)
	UPROPERTY(EditDefaultsOnly, Category = "Voice|Land")
	FTPSCharacterVoice LandVoice;

	UPROPERTY(EditDefaultsOnly, Category = "Voice|Land")
	FTPSCharacterVoice LandHardVoice;

	// 사격 종료 보이스 (오래 이어 쏜 사격 자세가 끝날 때, 몇 발 이상인지는 캐릭터가 판단)
	UPROPERTY(EditDefaultsOnly, Category = "Voice|Fire")
	FTPSCharacterVoice FireReleaseVoice;

	// 달리기 숨소리 (숨 하나씩 자른 웨이브를 재생 순서대로, 몇 걸음마다·몇 번째인지는 플레이어 캐릭터가 판단)
	//	- 큐를 거치지 않으므로 Sound Class(SCL_Voice)·Concurrency(SCON_Character_Voice)·우선순위(Priority)는 웨이브마다 지정
	UPROPERTY(EditDefaultsOnly, Category = "Voice|Sprint")
	TArray<TObjectPtr<USoundBase>> SprintBreathSounds;

	// 재장전 보이스 (시작: 처음 시작만, 효과음 없이 / 키워드별: 재장전 이벤트마다, 비워 둔 칸은 소리 없음)
	UPROPERTY(EditDefaultsOnly, Category = "Voice|Reload")
	FTPSCharacterVoice ReloadStartVoice;

	UPROPERTY(EditDefaultsOnly, Category = "Voice|Reload")
	TMap<ETPSReloadEvent, FTPSCharacterVoice> ReloadEventVoices;

private:
	// 보이스 재생 (내 화면 전용 2D, 최소 간격 안이면 생략, 우선순위는 큐의 Concurrency가 판단)
	void PlayVoice(const FTPSCharacterVoice& Voice);

	TMap<FObjectKey, double> LastVoiceTimes;	// 보이스(사운드)별 마지막으로 낸 시각
};

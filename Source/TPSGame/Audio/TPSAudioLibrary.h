// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TPSAudioLibrary.generated.h"

class USoundBase;
class UAudioComponent;

/**
 * 효과음 공용 재생 (모든 효과음이 이 함수를 거침)
 *	- 내 소리	: 소리를 낸 액터가 이 화면에서 조종 중인 내 캐릭터(또는 그 캐릭터가 가진 무기 등)면 2D (감쇠·방향 없음)
 *	- 그 외		: 다른 사람에게도 들리는 소리면 3D (감쇠·공간감 등은 사운드 큐에 지정한 설정 그대로)
 *				  내 화면 전용 소리(보이스 등)면 재생하지 않음
 *	- 데디케이티드 서버는 엔진이 재생하지 않음
 */
UCLASS()
class TPSGAME_API UTPSAudioLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// 효과음 재생
	//	- Sound				: 소리
	//	- Location			: 3D로 재생할 때 위치
	//	- Source			: 소리를 낸 액터 (없으면 월드 소리로 보고 3D)
	//	- bAudibleToOthers	: 다른 사람 화면에서도 들리는 소리인지 (false = 내 화면 전용, 보이스 등)
	//	- PriorityOverride	: 0 이상이면 사운드 에셋의 Priority 대신 이 값 (내 화면 2D에만 적용: 보이스 우선순위를 BP에서 관리), 음수 = 에셋 값
	//	- VolumeMultiplier	: 음량 배율 (1 = 에셋 그대로)
	UFUNCTION(BlueprintCallable, Category = "TPS|Audio", meta = (WorldContext = "WorldContextObject"))
	static void PlaySound(const UObject* WorldContextObject, USoundBase* Sound, FVector Location, const AActor* Source, bool bAudibleToOthers = true, float PriorityOverride = -1.f, float VolumeMultiplier = 1.f);

	// 액터를 따라다니는 효과음 재생 (이어지는 소리: 슬라이딩 등, 내 소리면 2D, 그 외는 액터에 붙은 3D)
	//	- 재생한 소리를 돌려줌 -> 부른 쪽이 도중에 끌 수 있음 (끝나면 저절로 삭제, 재생하지 않았으면 nullptr)
	static UAudioComponent* PlaySoundAttached(const AActor* Source, USoundBase* Sound);

	// 소리를 낸 액터가 이 화면에서 조종 중인 내 캐릭터인지 (주인을 따라 올라가며 확인: 무기 -> 캐릭터)
	UFUNCTION(BlueprintPure, Category = "TPS|Audio")
	static bool IsLocalSource(const AActor* Source);
};

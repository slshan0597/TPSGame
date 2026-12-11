// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "TPSAudioSettings.generated.h"

class USoundAttenuation;

/**
 * 소리 공용 설정 (Project Settings -> Game -> TPS Audio, Config/DefaultGame.ini에 저장)
 *	- CommonAttenuation	: 3D 소리의 공용 감쇠 (거리 외 설정: 공간감·공기 흡수·가림·리버브 보내기·우선순위 등)
 *						  각 소리의 거리(감쇠의 Attenuation (Volume) 묶음)는 사운드 큐의 감쇠에서 가져옴, 큐에 감쇠가 없으면 이 에셋의 거리
 *	- 범주별로 나눌 필요가 생기면 여기에 항목을 추가
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "TPS Audio"))
class TPSGAME_API UTPSAudioSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = "Attenuation")
	TSoftObjectPtr<USoundAttenuation> CommonAttenuation;
};

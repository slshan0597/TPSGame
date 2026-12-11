// Fill out your copyright notice in the Description page of Project Settings.


#include "Audio/TPSAudioLibrary.h"
#include "Audio/TPSAudioSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"
#include "GameFramework/Pawn.h"

/**
 * 효과음 재생
 *	- 내 소리: 2D
 *	- 그 외: 3D로 재생한 뒤 감쇠를 합쳐서 적용
 *	  공용 감쇠 에셋의 설정을 바탕으로, 거리 묶음(FBaseAttenuationSettings 부분: 감쇠 곡선·모양·반경·감소 거리 등)만 큐의 감쇠로 바꿈
 *	  큐에 감쇠가 없으면 공용 에셋의 거리 그대로, 공용 에셋이 지정되지 않았으면 큐 설정 그대로
 *	- 'AdjustAttenuation': 이 소리에만 감쇠 설정을 덮어씀 (에셋은 바뀌지 않음)
 */
void UTPSAudioLibrary::PlaySound(const UObject* WorldContextObject, USoundBase* Sound, FVector Location, const AActor* Source)
{
	if (!Sound) return;

	if (IsLocalSource(Source))
	{
		UGameplayStatics::PlaySound2D(WorldContextObject, Sound);

		return;
	}

	UAudioComponent* Audio = UGameplayStatics::SpawnSoundAtLocation(WorldContextObject, Sound, Location);

	if (!Audio) return;

	const USoundAttenuation* Common = GetDefault<UTPSAudioSettings>()->CommonAttenuation.LoadSynchronous();

	if (!Common) return;

	FSoundAttenuationSettings Settings = Common->Attenuation;

	if (const FSoundAttenuationSettings* SoundSettings = Sound->GetAttenuationSettingsToApply())
	{
		static_cast<FBaseAttenuationSettings&>(Settings) = *SoundSettings;

		Settings.bAttenuate = SoundSettings->bAttenuate;
	}

	Audio->AdjustAttenuation(Settings);
}

/**
 * 내 소리인지
 *	- 소리를 낸 액터부터 주인(Owner)을 따라 올라가 처음 만나는 캐릭터(Pawn)로 판단
 *	- 이 컴퓨터가 조종하는 플레이어 캐릭터만 (서버의 AI도 이 컴퓨터가 조종하므로 플레이어인지 함께 확인)
 */
bool UTPSAudioLibrary::IsLocalSource(const AActor* Source)
{
	for (const AActor* Actor = Source; Actor; Actor = Actor->GetOwner())
	{
		if (const APawn* Pawn = Cast<APawn>(Actor)) return Pawn->IsLocallyControlled() && Pawn->IsPlayerControlled();
	}

	return false;
}

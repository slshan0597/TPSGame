// Fill out your copyright notice in the Description page of Project Settings.


#include "Audio/TPSAudioLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "GameFramework/Pawn.h"

/**
 * 효과음 재생
 *	- 내 소리: 2D
 *	- 그 외: 다른 사람에게도 들리는 소리면 위치에서 3D (사운드 큐의 감쇠 설정 그대로), 내 화면 전용 소리면 재생하지 않음
 *	- 'PlaySoundAtLocation': 위치를 지정해 한 번 재생하고, 끝나면 엔진이 알아서 정리 (재생 뒤에 따로 조절할 일이 없어 컴포넌트를 받지 않음)
 */
void UTPSAudioLibrary::PlaySound(const UObject* WorldContextObject, USoundBase* Sound, FVector Location, const AActor* Source, bool bAudibleToOthers)
{
	if (!Sound) return;

	if (IsLocalSource(Source))
	{
		UGameplayStatics::PlaySound2D(WorldContextObject, Sound);

		return;
	}

	if (bAudibleToOthers) UGameplayStatics::PlaySoundAtLocation(WorldContextObject, Sound, Location);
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

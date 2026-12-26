// Fill out your copyright notice in the Description page of Project Settings.


#include "Audio/TPSAudioLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "GameFramework/Pawn.h"

/**
 * 효과음 재생
 *	- 내 소리: 2D
 *	- 그 외: 다른 사람에게도 들리는 소리면 위치에서 3D (사운드 큐의 감쇠 설정 그대로), 내 화면 전용 소리면 재생하지 않음
 *	- 'PlaySoundAtLocation': 위치를 지정해 한 번 재생하고, 끝나면 엔진이 알아서 정리 (재생 뒤에 따로 조절할 일이 없어 컴포넌트를 받지 않음)
 *	- 소리를 낸 액터(Source)를 엔진에 주인(OwningActor)으로 넘김 -> 사운드 Concurrency의 주인별 제한(Limit To Owner)이 동작 (총마다 연사 겹침 제한)
 *	- 2D 재생은 UI 소리가 아님 (엔진 기본값은 UI 소리 = 게임 일시정지와 무관하게 재생되는 소리)
 *	- 우선순위 덮어쓰기(PriorityOverride 0 이상, 내 소리만)
 *	  재생 전에 값을 넣어야 해서 오디오 컴포넌트를 만든 뒤 재생 ('CreateSound2D': 재생하지 않은 2D 컴포넌트, 재생이 끝나면 자동 삭제)
 *	  'bOverridePriority': 사운드 에셋의 Priority 대신 컴포넌트의 Priority 사용
 *	  이 경로는 주인이 없음 -> 쓰는 곳은 보이스뿐이고, 한 화면의 보이스는 내 캐릭터 것뿐이라 Concurrency 결과는 같음
 */
void UTPSAudioLibrary::PlaySound(const UObject* WorldContextObject, USoundBase* Sound, FVector Location, const AActor* Source, bool bAudibleToOthers, float PriorityOverride, float VolumeMultiplier)
{
	if (!Sound) return;

	if (IsLocalSource(Source))
	{
		if (PriorityOverride < 0.f)
		{
			UGameplayStatics::PlaySound2D(WorldContextObject, Sound, VolumeMultiplier, 1.f, 0.f, nullptr, Source, false);

			return;
		}

		if (UAudioComponent* AudioComponent = UGameplayStatics::CreateSound2D(WorldContextObject, Sound, VolumeMultiplier, 1.f, 0.f, nullptr, false, true))
		{
			AudioComponent->bIsUISound		  = false;
			AudioComponent->bOverridePriority = true;
			AudioComponent->Priority		  = PriorityOverride;

			AudioComponent->Play();
		}

		return;
	}

	if (bAudibleToOthers) UGameplayStatics::PlaySoundAtLocation(WorldContextObject, Sound, Location, FRotator::ZeroRotator, VolumeMultiplier, 1.f, 0.f, nullptr, nullptr, Source);
}

/**
 * 액터를 따라다니는 효과음 재생
 *	- 내 소리: 2D (UI 소리가 아니도록 재생 전에 설정)
 *	- 그 외: 액터의 루트에 붙은 3D (감쇠는 사운드 큐 설정 그대로), 액터가 사라지면 함께 멈춤
 */
UAudioComponent* UTPSAudioLibrary::PlaySoundAttached(const AActor* Source, USoundBase* Sound)
{
	if (!Sound || !Source) return nullptr;

	if (!IsLocalSource(Source)) return UGameplayStatics::SpawnSoundAttached(Sound, Source->GetRootComponent(), NAME_None, FVector::ZeroVector, EAttachLocation::KeepRelativeOffset, true);

	UAudioComponent* AudioComponent = UGameplayStatics::CreateSound2D(Source, Sound);

	if (AudioComponent)
	{
		AudioComponent->bIsUISound = false;

		AudioComponent->Play();
	}

	return AudioComponent;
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

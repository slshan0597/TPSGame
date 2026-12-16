// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/TPSCharacterFXComponent.h"
#include "Sound/SoundBase.h"
#include "GameFramework/Actor.h"
#include "Audio/TPSAudioLibrary.h"

UTPSCharacterFXComponent::UTPSCharacterFXComponent()
{
	// 매 프레임 할 일이 없음 (캐릭터가 상태가 바뀔 때 호출)
	PrimaryComponentTick.bCanEverTick = false;
}

void UTPSCharacterFXComponent::PlayJump() const
{
	PlaySFX(JumpSound.Get());
}

void UTPSCharacterFXComponent::PlayLand(bool bHard) const
{
	PlaySFX(bHard ? LandHardSound.Get() : LandLightSound.Get());
}

// 효과음 재생: 소리를 낸 액터 = 캐릭터 (내 캐릭터면 2D, 아니면 재생 안 함)
void UTPSCharacterFXComponent::PlaySFX(USoundBase* Sound) const
{
	const AActor* Owner = GetOwner();

	if (!Sound || !Owner) return;

	UTPSAudioLibrary::PlaySound(this, Sound, Owner->GetActorLocation(), Owner, false);
}

// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Presentation/TPSCharacterVoiceComponent.h"
#include "Character/Movement/TPSCharacterParkourComponent.h"
#include "Sound/SoundBase.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Audio/TPSAudioLibrary.h"

UTPSCharacterVoiceComponent::UTPSCharacterVoiceComponent()
{
	// 매 프레임 할 일이 없음 (캐릭터가 상태가 바뀔 때 호출)
	//	- 보이스 최소 간격은 구조체 기본값 0 (매번 재생), 반복이 거슬리는 보이스만 BP에서 올림
	PrimaryComponentTick.bCanEverTick = false;
}


//======================================================================
// 점프·착지
//======================================================================

void UTPSCharacterVoiceComponent::PlayJump()
{
	PlayVoice(JumpVoice);
}

void UTPSCharacterVoiceComponent::PlayLand()
{
	PlayVoice(LandVoice);
}


//======================================================================
// 슬라이딩
//======================================================================

void UTPSCharacterVoiceComponent::PlaySlide()
{
	PlayVoice(SlideVoice);
}


//======================================================================
// 파쿠르
//======================================================================

void UTPSCharacterVoiceComponent::PlayParkour(const FTPSParkourTarget& Parkour)
{
	if		(Parkour.bInAir)							PlayVoice(ParkourHighVoice);
	else if (Parkour.Type == ETPSParkourType::Hurdle)	PlayVoice(ParkourHurdleVoice);
	else												PlayVoice(ParkourMantleVoice);
}


//======================================================================
// 사격
//======================================================================

void UTPSCharacterVoiceComponent::PlayFireRelease()
{
	PlayVoice(FireReleaseVoice);
}


//======================================================================
// 달리기
//======================================================================

/**
 * 달리기 숨 한 번
 *	- 번호 순서대로 (08 다음은 다시 01), 번호는 캐릭터가 넘김 (사운드 큐는 지난 재생을 기억하지 못해 순서를 정할 수 없음)
 *	- 재생 규칙은 다른 보이스와 같음 (최소 간격 없음, 우선순위는 SprintBreathPriority)
 */
void UTPSCharacterVoiceComponent::PlaySprintBreath(int32 BreathIndex)
{
	if (SprintBreathSounds.IsEmpty()) return;

	FTPSCharacterVoice Voice(SprintBreathPriority);

	Voice.Sound = SprintBreathSounds[BreathIndex % SprintBreathSounds.Num()];

	PlayVoice(Voice);
}


//======================================================================
// 재장전
//======================================================================

void UTPSCharacterVoiceComponent::PlayReloadStart()
{
	PlayVoice(ReloadStartVoice);
}

void UTPSCharacterVoiceComponent::PlayReloadEvent(ETPSReloadEvent Event)
{
	if (const FTPSCharacterVoice* Voice = ReloadEventVoices.Find(Event)) PlayVoice(*Voice);
}


//======================================================================
// 재생 (위의 모든 보이스가 거침)
//======================================================================

/**
 * 보이스 재생
 *	- 같은 보이스를 MinInterval 안에 다시 내지 않음 (보이스마다 마지막으로 낸 시각)
 *	- 우선순위 = 보이스의 Priority (공용 재생 함수가 사운드 에셋의 Priority 대신 씀)
 *	- 한 번에 하나·끊을지 여부는 큐의 Concurrency가 재생 순간에 판단 (같거나 높은 보이스가 지금 보이스를 끊음, 낮은 보이스는 생략)
 *	  재생 여부는 그 순간 알 수 없어, 우선순위에 막혀 나오지 않은 보이스도 최소 간격은 시작됨
 *	- 소리를 낸 액터 = 캐릭터 (내 캐릭터면 2D, 아니면 재생 안 함)
 */
void UTPSCharacterVoiceComponent::PlayVoice(const FTPSCharacterVoice& Voice)
{
	const AActor* Owner = GetOwner();

	if (!Voice.Sound || !Owner) return;

	const double	 Now = GetWorld()->GetTimeSeconds();
	const FObjectKey Key(Voice.Sound.Get());

	if (const double* LastTime = LastVoiceTimes.Find(Key))
	{
		if (Now - *LastTime < Voice.MinInterval) return;
	}

	LastVoiceTimes.Add(Key, Now);

	UTPSAudioLibrary::PlaySound(this, Voice.Sound.Get(), Owner->GetActorLocation(), Owner, false, Voice.Priority);
}

// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Presentation/TPSCharacterFXComponent.h"
#include "Sound/SoundBase.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "AnimationRuntime.h"
#include "Audio/TPSAudioLibrary.h"
#include "Core/TPSTypes.h"
#include "Character/TPSCharacterBase.h"
#include "Item/Weapon/TPSWeapon.h"
#include  "Item/Weapon/Presentation/TPSWeaponFXComponent.h"

UTPSCharacterFXComponent::UTPSCharacterFXComponent()
{
	// 매 프레임 발 높이를 확인 (걸음 감지)
	//	- 'TG_PostUpdateWork'	: 이번 프레임 애니메이션이 끝난 뒤 (발 뼈 위치가 이번 프레임 자세)
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup	  = TG_PostUpdateWork;
}

/**
 * 걸음 감지 준비
 *	- 화면이 없는 전용 서버는 소리를 내지 않으므로 끔
 *	- 발 높이를 읽을 메시: 캐릭터의 GetAnimSourceMesh (플레이어 = 숨은 마네킹, 따로 없으면 캐릭터 메시)
 *	- 기본 자세(레퍼런스 포즈)의 발 높이를 기준으로 삼음 -> 메시마다 발 뼈 높이가 달라도 같은 기준값(FootLiftHeight·FootPlantHeight) 사용
 *	- 발 뼈가 없으면 끔
 */
void UTPSCharacterFXComponent::BeginPlay()
{
	Super::BeginPlay();

	const ATPSCharacterBase* Character = GetOwnerCharacter();
	USkeletalMeshComponent*  Mesh	   = Character ? Character->GetAnimSourceMesh() : nullptr;
	const USkinnedAsset*	 MeshAsset = Mesh ? Mesh->GetSkinnedAsset() : nullptr;

	if (GetNetMode() == NM_DedicatedServer || !MeshAsset)
	{
		SetComponentTickEnabled(false);

		return;
	}

	const FReferenceSkeleton& RefSkeleton  = MeshAsset->GetRefSkeleton();
	const FName				  FootBones[2] = { LeftFootBone, RightFootBone };

	for (int32 Index = 0; Index < 2; ++Index)
	{
		const int32 BoneIndex = RefSkeleton.FindBoneIndex(FootBones[Index]);

		if (BoneIndex == INDEX_NONE)
		{
			SetComponentTickEnabled(false);

			return;
		}

		FootRestHeight[Index] = static_cast<float>(FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, BoneIndex).GetLocation().Z);
	}

	StepMesh = Mesh;
}

/**
 * 걸음 감지 (매 프레임, 애니메이션이 끝난 뒤)
 *	- 발 높이 = 지금 발 뼈 높이 - 기본 자세의 발 높이 (메시 기준이라 경사·캐릭터 위치와 무관)
 *	- 닿아 있던 발이 FootLiftHeight 위로 올라가면 들림, 들린 발이 FootPlantHeight 아래로 내려오면 닿음 = 걸음
 *	- 걷기·달리기·제자리 회전 등 애니메이션 종류와 무관 (발이 실제로 들렸다 내려오면 걸음)
 *	- 공중에서는 두 발을 닿음으로 둠 (공중에서는 걸음으로 세지 않음, 착지 소리도 이 걸음 감지의 발소리가 맡음)
 */
void UTPSCharacterFXComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const ATPSCharacterBase* Character = GetOwnerCharacter();
	USkeletalMeshComponent*  Mesh	   = StepMesh.Get();

	if (!Character || !Mesh) return;

	const bool	bOnGround	 = Character->GetCharacterMovement()->IsMovingOnGround();
	const FName FootBones[2] = { LeftFootBone, RightFootBone };

	for (int32 Index = 0; Index < 2; ++Index)
	{
		const float Height = static_cast<float>(Mesh->GetBoneLocation(FootBones[Index], EBoneSpaces::ComponentSpace).Z) - FootRestHeight[Index];

		// 기준값 조정용 표시 (내 캐릭터만, 발마다 한 줄)
		if (bDebugStep && GEngine && Character->IsLocallyControlled())
		{
			GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()) * 2 + Index, 0.f, bFootPlanted[Index] ? FColor::Green : FColor::Yellow,
				FString::Printf(TEXT("%s %.1f"), *FootBones[Index].ToString(), Height));
		}

		if (!bOnGround)
		{
			bFootPlanted[Index] = true;
		}
		else if (bFootPlanted[Index])
		{
			if (Height > FootLiftHeight) bFootPlanted[Index] = false;
		}
		else if (Height < FootPlantHeight)
		{
			bFootPlanted[Index] = true;

			PlayStep(Mesh->GetBoneLocation(FootBones[Index]));
		}
	}
}


//======================================================================
// 걸음 감지 (발이 땅에 닿는 순간 -> PlayStep)
//======================================================================

/**
 * 걸음 한 번 (매 걸음, 모든 화면에서 불림)
 *	- 발소리: 바닥 면 종류별, 남에게도 3D (PlayFootstep)
 *	- 옷·장비 소리 + 주인 캐릭터가 들고 있는 무기의 흔들림 (큰 움직임과 같은 큐, 내 화면 전용 -> 다른 화면에서는 재생 안 됨)
 *	- 겹침: 각 사운드 큐의 Concurrency (캐릭터·무기별로 개수 제한, 새 소리가 오래된 소리를 짧게 줄이며 교체)
 */
void UTPSCharacterFXComponent::PlayStep(const FVector& FootLocation) const
{
	PlayFootstep(FootLocation);

	PlaySFX(MovementSound.Get());

	const ATPSCharacterBase* Character = GetOwnerCharacter();
	const ATPSWeapon*		 Weapon    = Character ? Character->GetWeapon() : nullptr;

	if (Weapon && Weapon->GetFXComponent()) Weapon->GetFXComponent()->PlaySway(Weapon->GetActorLocation());

	// 걸음 알림 (캐릭터의 달리기 숨소리 등)
	OnStep.Broadcast();
}


//======================================================================
// 발소리 (바닥 면 종류별)
//======================================================================

/**
 * 발소리
 *	- 발 뼈 20cm 위에서 발 뼈 아래 FootTraceDistance까지 선을 쏴 바닥을 찾음 (캐릭터 자신은 무시)
 *	  피탄과 같은 채널(TPS_TRACE_WEAPON)·단순 충돌 판정 -> 피탄과 같은 면이 같은 면 종류로 판정됨
 *	- 면 종류 = 바닥의 피지컬 머티리얼 Surface Type (없으면 기본 = 콘크리트·돌)
 *	  표에 있는 면은 그 칸 그대로 (빈 칸 = 소리 없음), 표에 없는 면·바닥을 못 찾으면 FootstepSound
 *	- 공용 재생 함수: 내 캐릭터면 2D, 아니면 바닥 위치에서 3D (다른 사람에게도 들리는 소리)
 */
void UTPSCharacterFXComponent::PlayFootstep(const FVector& FootLocation) const
{
	const AActor* Owner = GetOwner();

	if (!Owner) return;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(TPSFootstepTrace), false, Owner);

	Params.bReturnPhysicalMaterial = true;	// 바닥의 피지컬 머티리얼 (면 종류)

	const FVector Start = FootLocation + FVector(0.f, 0.f, 20.f);
	const FVector End   = FootLocation - FVector(0.f, 0.f, FootTraceDistance);

	FHitResult Hit;

	const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Start, End, TPS_TRACE_WEAPON, Params);

	USoundBase* Sound = FootstepSound.Get();

	if (bHit)
	{
		const UPhysicalMaterial* PhysMaterial = Hit.PhysMaterial.Get();
		const EPhysicalSurface	 Surface	  = PhysMaterial ? PhysMaterial->SurfaceType.GetValue() : SurfaceType_Default;

		if (const TObjectPtr<USoundBase>* SurfaceSound = SurfaceFootstepSounds.Find(Surface)) Sound = SurfaceSound->Get();
	}

	UTPSAudioLibrary::PlaySound(this, Sound, bHit ? FVector(Hit.ImpactPoint) : FootLocation, Owner);
}


//======================================================================
// 옷·장비 소리
//======================================================================

void UTPSCharacterFXComponent::PlayMovement() const
{
	PlaySFX(MovementSound.Get());
}


//======================================================================
// 재생
//======================================================================

// 효과음 재생: 소리를 낸 액터 = 캐릭터 (내 캐릭터면 2D, 아니면 재생 안 함)
void UTPSCharacterFXComponent::PlaySFX(USoundBase* Sound) const
{
	const AActor* Owner = GetOwner();

	if (!Sound || !Owner) return;

	UTPSAudioLibrary::PlaySound(this, Sound, Owner->GetActorLocation(), Owner, false);
}

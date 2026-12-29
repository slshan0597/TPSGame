// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Presentation/TPSCharacterFXComponent.h"
#include "Sound/SoundBase.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "AnimationRuntime.h"
#include "Audio/TPSAudioLibrary.h"
#include "Core/TPSTypes.h"
#include "Character/TPSCharacterBase.h"
#include "Character/Animation/TPSCharacterAnimInstance.h"
#include "Character/Movement/TPSCharacterMovementComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Presentation/TPSWeaponFXComponent.h"

UTPSCharacterFXComponent::UTPSCharacterFXComponent()
{
	// 매 프레임 발 높이를 확인 (걸음 감지)
	//	- 'TG_PostUpdateWork'	: 이번 프레임 애니메이션이 끝난 뒤 (발 뼈 위치가 이번 프레임 자세)
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup	  = TG_PostUpdateWork;

	// 면 종류별 먼지 색 (A = 진하기, 0 = 먼지 없음)
	SurfaceDustColors.Add(TPS_SURFACE_METAL, FLinearColor(0.f, 0.f, 0.f, 0.f));
	SurfaceDustColors.Add(TPS_SURFACE_WATER, FLinearColor(0.f, 0.f, 0.f, 0.f));
	SurfaceDustColors.Add(TPS_SURFACE_GLASS, FLinearColor(0.f, 0.f, 0.f, 0.f));
	SurfaceDustColors.Add(TPS_SURFACE_WOOD,  FLinearColor(0.92f, 0.86f, 0.77f, 0.7f));
	SurfaceDustColors.Add(TPS_SURFACE_DIRT,  FLinearColor(0.82f, 0.69f, 0.55f, 1.f));
	SurfaceDustColors.Add(TPS_SURFACE_GRASS, FLinearColor(0.8f, 0.76f, 0.62f, 0.8f));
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
 *	- 발 높이 = 발 뼈 높이 - 발 아래 실제 바닥 높이 - 기본 자세의 발 높이 (경사·계단에서도 평지와 같은 순간에 판정)
 *	- 바닥을 못 찾으면(허공이거나 발이 높이 들림) 들린 것으로 봄
 *	- 닿아 있던 발이 FootLiftHeight 위로 올라가면 들림, 들린 발이 FootPlantHeight 아래로 내려오면 닿음 = 걸음
 *	- 걷기·달리기·제자리 회전 등 애니메이션 종류와 무관 (발이 실제로 들렸다 내려오면 걸음)
 *	- 공중에서는 두 발을 닿음으로 둠 (공중에서는 걸음으로 세지 않음, 착지 소리도 이 걸음 감지의 발소리가 맡음)
 *	- 슬라이딩 중에도 두 발을 닿음으로 둠 (일어나며 발을 옮기는 동작을 걸음으로 세지 않음)
 *	- 땅에 닿는 순간의 시각과 떨어지던 속도를 기억 (착지 걸음의 크기)
 *	- 뜨는 순간과 땅에 닿는 순간에 발밑 먼지
 */
void UTPSCharacterFXComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const ATPSCharacterBase* Character = GetOwnerCharacter();
	USkeletalMeshComponent*  Mesh	   = StepMesh.Get();

	if (!Character || !Mesh) return;

	const UCharacterMovementComponent* MoveComp    = Character->GetCharacterMovement();
	const bool						   bOnGround   = MoveComp->IsMovingOnGround();
	const bool						   bParkouring = Character->GetMoveState() == ETPSMoveState::Parkour;

	// 점프·착지 순간 (다른 화면의 캐릭터도 감지되도록 이동 상태의 변화로 판단)
	//	- 점프 먼지: 위로 뜰 때만 (턱에서 그냥 떨어지면 없음)
	//	- 착지 먼지: 떨어진 속도에 따른 크기, LandSpeedRange보다 느리면 없음 (착지 걸음 크기와 같은 기준)
	//	- 파쿠르: 몸이 오르내리는 것을 점프·착지로 보지 않음
	if (bParkouring)
	{
		LastFallSpeed = 0.f;
	}
	else if (!bOnGround)
	{
		if (bWasOnGround && MoveComp->Velocity.Z > 0.f) PlayDustAtFeet(DustBurst.Get(), JumpDustScale);

		LastFallSpeed = FMath::Max(static_cast<float>(-MoveComp->Velocity.Z), 0.f);
	}
	else if (!bWasOnGround)
	{
		LandedTime = static_cast<float>(GetWorld()->GetTimeSeconds());

		if (LastFallSpeed >= LandSpeedRange.X)
		{
			PlayDustAtFeet(LandDust.Get(), static_cast<float>(FMath::GetMappedRangeValueClamped(LandSpeedRange, LandDustScaleRange, static_cast<double>(LastFallSpeed))));
		}
	}

	bWasOnGround = bOnGround;

	const bool bSliding = Character->GetMoveState() == ETPSMoveState::Sliding;

	UpdateSlide(bSliding);
	UpdateLedgeHand();

	// 공중·슬라이딩은 걸음으로 세지 않음, 파쿠르는 발이 땅이나 턱에 실제로 닿으면 걸음
	if ((!bOnGround && !bParkouring) || bSliding)
	{
		bFootPlanted[0] = true;
		bFootPlanted[1] = true;

		return;
	}

	const FName FootBones[2] = { LeftFootBone, RightFootBone };

	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FVector FootLocation = Mesh->GetBoneLocation(FootBones[Index]);

		FHitResult	GroundHit;
		const bool	bHasGround = FindGround(FootLocation, GroundHit);
		const float Height	   = bHasGround ? static_cast<float>(FootLocation.Z - GroundHit.ImpactPoint.Z) - FootRestHeight[Index] : FootTraceDistance;

		// 기준값 조정용 표시 (내 캐릭터만, 발마다 한 줄: 발 높이, 지금 걸음 크기)
		if (bDebugStep && GEngine && Character->IsLocallyControlled())
		{
			GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()) * 2 + Index, 0.f, bFootPlanted[Index] ? FColor::Green : FColor::Yellow,
				FString::Printf(TEXT("%s %.1f  volume %.2f"), *FootBones[Index].ToString(), Height, GetStepVolume()));
		}

		if (bFootPlanted[Index])
		{
			if (Height > FootLiftHeight) bFootPlanted[Index] = false;
		}
		else if (Height < FootPlantHeight)
		{
			bFootPlanted[Index] = true;

			PlayStep(GroundHit);
		}
	}
}


//======================================================================
// 걸음 감지 (발이 땅에 닿는 순간 -> PlayStep)
//======================================================================

/**
 * 발 아래 바닥 찾기
 *	- 발 뼈 20cm 위에서 발 뼈 아래 FootTraceDistance까지 선을 쏨 (캐릭터 자신은 무시)
 *	- 피탄과 같은 채널(TPS_TRACE_WEAPON)·단순 충돌 판정 -> 피탄과 같은 면이 같은 면 종류로 판정됨
 */
bool UTPSCharacterFXComponent::FindGround(const FVector& FootLocation, FHitResult& OutHit) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TPSFootstepTrace), false, GetOwner());

	Params.bReturnPhysicalMaterial = true;	// 바닥의 피지컬 머티리얼 (면 종류)

	const FVector Start = FootLocation + FVector(0.f, 0.f, 20.f);
	const FVector End	= FootLocation - FVector(0.f, 0.f, FootTraceDistance);

	return GetWorld()->LineTraceSingleByChannel(OutHit, Start, End, TPS_TRACE_WEAPON, Params);
}

/**
 * 지금 걸음의 크기 (음량 배율)
 *	- 이동: 수평 속도로 정하고 앉아 있으면 CrouchStepVolume을 곱함 (제자리 회전은 속도 0 -> 가장 작은 크기)
 *	- 착지: 땅에 닿은 뒤 LandStepTime 안이고 떨어진 속도가 충분하면, 떨어진 속도로 정한 크기와 비교해 큰 쪽
 *	- 속도·앉기는 모든 화면에 이미 있는 값 -> 복제 없이 같은 크기
 */
float UTPSCharacterFXComponent::GetStepVolume() const
{
	const ATPSCharacterBase* Character = GetOwnerCharacter();

	if (!Character) return 1.f;

	float Volume = static_cast<float>(FMath::GetMappedRangeValueClamped(StepSpeedRange, StepVolumeRange, Character->GetVelocity().Size2D()));

	if (Character->IsCrouched()) Volume *= CrouchStepVolume;

	const bool bLanding = GetWorld()->GetTimeSeconds() - LandedTime <= LandStepTime && LastFallSpeed >= LandSpeedRange.X;

	if (bLanding) Volume = FMath::Max(Volume, static_cast<float>(FMath::GetMappedRangeValueClamped(LandSpeedRange, LandVolumeRange, static_cast<double>(LastFallSpeed))));

	return Volume;
}

/**
 * 걸음 한 번 (매 걸음, 모든 화면에서 불림)
 *	- 발소리: 바닥 면 종류별, 남에게도 3D (PlayFootstep)
 *	- 옷·장비 소리 + 주인 캐릭터가 들고 있는 무기의 흔들림 (큰 움직임과 같은 큐, 내 화면 전용 -> 다른 화면에서는 재생 안 됨)
 *	- 크기: 세 소리 모두 GetStepVolume
 *	- 먼지: 달리는 걸음과 달려서 하는 파쿠르만, 발이 닿은 자리에
 *	- 겹침: 각 사운드 큐의 Concurrency (캐릭터·무기별로 개수 제한, 새 소리가 오래된 소리를 짧게 줄이며 교체)
 */
void UTPSCharacterFXComponent::PlayStep(const FHitResult& GroundHit) const
{
	const float Volume = GetStepVolume();

	PlayFootstep(GroundHit, Volume);
	PlaySFX(MovementSound.Get(), Volume);

	const ATPSCharacterBase* Character = GetOwnerCharacter();
	const ATPSWeapon*		 Weapon    = Character ? Character->GetWeapon() : nullptr;

	if (Weapon && Weapon->GetFXComponent()) Weapon->GetFXComponent()->PlaySway(Weapon->GetActorLocation(), Volume);

	const UTPSCharacterMovementComponent* MoveComp = Character ? Cast<UTPSCharacterMovementComponent>(Character->GetCharacterMovement()) : nullptr;

	const bool bRunningParkour = MoveComp && MoveComp->IsParkouring() && MoveComp->GetParkour().bRunning;

	if (Character && (bRunningParkour || Character->GetMoveState() == ETPSMoveState::Sprinting)) PlayDust(DustBurst.Get(), GroundHit, StepDustScale);

	// 걸음 알림 (캐릭터의 달리기 숨소리 등)
	OnStep.Broadcast();
}


//======================================================================
// 발소리 (바닥 면 종류별)
//======================================================================

/**
 * 발소리
 *	- 면 종류 = 바닥의 피지컬 머티리얼 Surface Type (없으면 기본 = 콘크리트·돌)
 *	  표에 있는 면은 그 칸 그대로 (빈 칸 = 소리 없음), 표에 없는 면은 FootstepSound
 *	- 공용 재생 함수: 내 캐릭터면 2D, 아니면 바닥 위치에서 3D (다른 사람에게도 들리는 소리)
 */
void UTPSCharacterFXComponent::PlayFootstep(const FHitResult& GroundHit, float VolumeMultiplier) const
{
	const UPhysicalMaterial* PhysMaterial = GroundHit.PhysMaterial.Get();
	const EPhysicalSurface	 Surface	  = PhysMaterial ? PhysMaterial->SurfaceType.GetValue() : SurfaceType_Default;

	USoundBase* Sound = FootstepSound.Get();

	if (const TObjectPtr<USoundBase>* SurfaceSound = SurfaceFootstepSounds.Find(Surface)) Sound = SurfaceSound->Get();

	UTPSAudioLibrary::PlaySound(this, Sound, GroundHit.ImpactPoint, GetOwner(), true, -1.f, VolumeMultiplier);
}


//======================================================================
// 먼지 (바닥 면 종류별 색, 달리기·점프·착지·슬라이딩 공용)
//======================================================================

/**
 * 먼지 한 번
 *	- 비활성 생성 -> 사용자 파라미터 -> 활성화 (첫 먼지부터 맞는 색과 크기)
 *	- 걸음마다 생기므로 AutoRelease 풀링 (다 사라지면 엔진이 거두어 다음에 재사용)
 */
void UTPSCharacterFXComponent::PlayDust(UNiagaraSystem* System, const FHitResult& GroundHit, float Scale) const
{
	const FLinearColor Color = GetDustColor(GroundHit);

	if (!System || Color.A <= 0.f) return;

	UNiagaraComponent* Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		this,
		System,
		GroundHit.ImpactPoint,
		FRotator::ZeroRotator,
		FVector::OneVector,
		false,
		false,
		ENCPoolMethod::AutoRelease);

	if (!Component) return;

	Component->SetVariableLinearColor(TEXT("Dust Color"), Color);
	Component->SetVariableFloat(TEXT("Dust Scale"), Scale);
	Component->Activate(true);
}

// 발밑에서 먼지 한 번 (보이는 메시의 원점 = 발바닥 높이, 뜬 직후에도 아래의 바닥을 찾음)
void UTPSCharacterFXComponent::PlayDustAtFeet(UNiagaraSystem* System, float Scale) const
{
	const ATPSCharacterBase* Character = GetOwnerCharacter();
	FHitResult				 GroundHit;

	if (Character && FindGround(Character->GetMesh()->GetComponentLocation(), GroundHit)) PlayDust(System, GroundHit, Scale);
}

// 면 종류 = 바닥의 피지컬 머티리얼 Surface Type (발소리와 같은 판정), 표에 없는 면은 DustColor
FLinearColor UTPSCharacterFXComponent::GetDustColor(const FHitResult& GroundHit) const
{
	const UPhysicalMaterial* PhysMaterial = GroundHit.PhysMaterial.Get();
	const FLinearColor*		 SurfaceColor = PhysMaterial ? SurfaceDustColors.Find(PhysMaterial->SurfaceType) : nullptr;

	return SurfaceColor ? *SurfaceColor : DustColor;
}

/**
 * 슬라이딩 먼지 시작
 *	- 바닥 면 종류는 발소리와 같은 방법으로 찾음 (시작할 때 한 번, 바닥을 못 찾으면 기본 색)
 *	- 보이는 메시에 붙임: 메시의 원점이 발바닥 높이라 앉은 캡슐 높이와 상관없이 바닥에서 나옴
 *	- 비활성으로 만든 뒤 색을 넣고 켬 (첫 먼지부터 맞는 색)
 */
UNiagaraComponent* UTPSCharacterFXComponent::SpawnSlideDust()
{
	const ATPSCharacterBase* Character = GetOwnerCharacter();
	USkeletalMeshComponent*  Mesh	   = Character ? Character->GetMesh() : nullptr;

	if (!SlideDust || !Mesh) return nullptr;

	FHitResult GroundHit;

	FindGround(Mesh->GetComponentLocation(), GroundHit);

	SlideDustColor = GetDustColor(GroundHit);

	if (SlideDustColor.A <= 0.f) return nullptr;

	UNiagaraComponent* Component = UNiagaraFunctionLibrary::SpawnSystemAttached(SlideDust, Mesh, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, true, false);

	if (Component)
	{
		Component->SetVariableLinearColor(TEXT("Dust Color"), SlideDustColor);
		Component->Activate(true);
	}

	return Component;
}


//======================================================================
// 옷·장비 소리
//======================================================================

void UTPSCharacterFXComponent::PlayMovement() const
{
	PlaySFX(MovementSound.Get());
}


//======================================================================
// 슬라이딩
//======================================================================

/**
 * 슬라이딩 소리와 먼지 (매 프레임, 모든 화면)
 *	- 시작: 미끄러지는 소리와 먼지를 캐릭터에 붙이고, 그 순간의 속도를 기억
 *	- 슬라이딩 중: 소리 크기 = 지금 속도 / 시작한 순간의 속도 -> 느려지는 만큼 작아져 멈추는 순간 0
 *				   먼지 진하기 = 그 비율이 DustFullSpeedRatio 이상이면 원래대로, 그 아래부터 옅어져 멈추는 순간 0
 *				   (새로 나오는 먼지에만 적용: 색은 먼지가 나오는 순간에 정해짐 -> 먼저 나온 먼지는 자기 수명대로 사라짐)
 *				   먼지 양은 Niagara가 움직인 거리로 정함
 *	- 끝: 벽·낙하로 도중에 끝나면 소리가 아직 크므로 StopFadeTime 동안 줄이며 끔 (끝까지 미끄러졌으면 이미 0)
 *		  먼지는 새로 만들기만 멈춤 (남은 먼지가 사라지면 컴포넌트도 저절로 삭제)
 */
void UTPSCharacterFXComponent::UpdateSlide(bool bSliding)
{
	constexpr float StopFadeTime	   = 0.25f;
	constexpr float DustFullSpeedRatio = 0.67f;
	const float		Speed			   = static_cast<float>(GetOwner()->GetVelocity().Size2D());

	if (bSliding && !bWasSliding)
	{
		SlideAudio		   = UTPSAudioLibrary::PlaySoundAttached(GetOwner(), SlideSound.Get());
		SlideDustComponent = SpawnSlideDust();
		SlideFullSpeed	   = FMath::Max(Speed, 1.f);
	}

	if (bSliding)
	{
		const float SpeedRatio = FMath::Min(Speed / SlideFullSpeed, 1.f);

		if (SlideAudio.IsValid()) SlideAudio->SetVolumeMultiplier(SpeedRatio);

		if (SlideDustComponent.IsValid())
		{
			FLinearColor Color = SlideDustColor;

			Color.A *= FMath::Min(SpeedRatio / DustFullSpeedRatio, 1.f);

			SlideDustComponent->SetVariableLinearColor(TEXT("Dust Color"), Color);
		}
	}
	else if (bWasSliding)
	{
		if (SlideAudio.IsValid())		  SlideAudio->FadeOut(StopFadeTime, 0.f);
		if (SlideDustComponent.IsValid()) SlideDustComponent->Deactivate();
	}

	bWasSliding = bSliding;
}


//======================================================================
// 파쿠르
//======================================================================

/**
 * 손 짚는 소리 (매 프레임, 모든 화면)
 *	- 짚는 순간: 애님 인스턴스가 왼손을 턱에 붙이는 세기가 1이 되는 때 (모든 화면에 이미 있는 값 -> 노티파이·복제 없음)
 *	- 소리: 짚은 면의 재질별 발소리를 LedgeHandVolume 크기로 (남에게도 3D)
 *	- 높은 파쿠르는 눕힌 총도 턱에 얹히므로 무기 흔들림 소리도 함께 (내 화면 전용)
 */
void UTPSCharacterFXComponent::UpdateLedgeHand()
{
	const ATPSCharacterBase*		 Character = GetOwnerCharacter();
	const UTPSCharacterAnimInstance* Source    = Character ? Character->GetSourceAnimInstance() : nullptr;

	FVector	   HandLocation = FVector::ZeroVector;
	const bool bPlanted		= Source && Source->GetLedgeHand(HandLocation) >= 1.f;

	if (bPlanted && !bLedgeHandPlanted)
	{
		FHitResult LedgeHit;

		if (!FindGround(HandLocation, LedgeHit)) LedgeHit.ImpactPoint = HandLocation;

		PlayFootstep(LedgeHit, LedgeHandVolume);

		const ATPSWeapon* Weapon   = Character->GetWeapon();
		float			  Progress = 0.f;

		if (Source->GetFlatWeaponAlpha(Progress) > 0.f && Weapon && Weapon->GetFXComponent()) Weapon->GetFXComponent()->PlaySway(Weapon->GetActorLocation());
	}

	bLedgeHandPlanted = bPlanted;
}


//======================================================================
// 재생
//======================================================================

// 효과음 재생: 소리를 낸 액터 = 캐릭터 (내 캐릭터면 2D, 아니면 재생 안 함)
void UTPSCharacterFXComponent::PlaySFX(USoundBase* Sound, float VolumeMultiplier) const
{
	const AActor* Owner = GetOwner();

	if (!Sound || !Owner) return;

	UTPSAudioLibrary::PlaySound(this, Sound, Owner->GetActorLocation(), Owner, false, -1.f, VolumeMultiplier);
}

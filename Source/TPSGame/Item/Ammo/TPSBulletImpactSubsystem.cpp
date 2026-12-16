// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Ammo/TPSBulletImpactSubsystem.h"
#include "Item/Ammo/TPSBulletImpactSet.h"
#include "Engine/HitResult.h"
#include "Components/PrimitiveComponent.h"
#include "Components/DecalComponent.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "HAL/IConsoleManager.h"
#include "Audio/TPSAudioLibrary.h"

// 오래 남는 탄흔 수 상한 (이 화면의 월드 전체, 넘으면 오래된 것부터 흐리게 지움, 이후 그래픽 설정에서 변경)
static TAutoConsoleVariable<int32> CVarTPSImpactDecalMax(
	TEXT("TPS.ImpactDecal.Max"),
	1000,
	TEXT("Maximum number of bullet impact decals kept in the world. Oldest ones fade out first."));

// 상한을 넘어 지울 때 흐려지는 시간 (초)
static constexpr float ImpactDecalRemoveFadeTime = 0.5f;

/**
 * 피탄 연출
 *	- 면 종류: 맞은 면의 피지컬 머티리얼 Surface Type (없으면 Default)
 *	- 위치: 맞은 곳에서 면 바깥으로 SurfaceOffset (표면에서 시작한 파편이 면과 겹쳐 뒤로 새지 않게), 방향: 맞은 면 방향(+X)
 *	- 탄흔 크기(기준 x (1 ± 무작위 폭))와 회전(0 ~ 360도)을 한 번 정해 효과와 탄흔에 똑같이 사용
 *	- 효과·탄흔·소리는 각각 비어 있으면 생략 (SpawnEffect·SpawnDecal·공용 재생 함수가 빈 값이면 바로 돌아감)
 *	- 소리: 맞은 곳의 소리라 쏜 사람과 무관 -> 소리를 낸 액터 없음(nullptr) = 모든 화면에서 맞은 곳 3D (사운드 큐의 감쇠·Concurrency 그대로)
 */
void UTPSBulletImpactSubsystem::PlayImpact(const UTPSBulletImpactSet& ImpactSet, const FHitResult& Hit, const FVector& Direction)
{
	const UPhysicalMaterial*	  PhysMaterial = Hit.PhysMaterial.Get();
	const EPhysicalSurface		  Surface	   = PhysMaterial ? PhysMaterial->SurfaceType.GetValue() : SurfaceType_Default;
	const FTPSBulletImpactEffect& Effect	   = ImpactSet.GetEffect(Surface);

	const FVector Normal   = Hit.ImpactNormal;
	const FVector Location = Hit.ImpactPoint + Normal * ImpactSet.SurfaceOffset;

	const float DecalSize  = Effect.Decal.Size * (1.f + FMath::FRandRange(-Effect.Decal.SizeVariation, Effect.Decal.SizeVariation));
	const float DecalAngle = FMath::FRandRange(0.f, 360.f);

	SpawnEffect(ImpactSet, Effect, Location, Normal, Direction, DecalSize, DecalAngle);
	AddDecal(SpawnDecal(ImpactSet, Effect, Hit, Location, Normal, DecalSize, DecalAngle));

	UTPSAudioLibrary::PlaySound(this, Effect.Sound.Get(), Hit.ImpactPoint, nullptr);
}

/**
 * 피탄 효과 생성
 *	- 비활성 생성 -> 사용자 파라미터 -> 활성화 (값이 들어간 상태로 첫 프레임 시작, AutoRelease 풀링)
 *	- Hit Normal = 맞은 면 방향, Hit Direction = 날아온 방향
 *	- Hit Velocity = 날아온 방향에서 면 안쪽 성분을 뺀 것(면을 따라가는 성분) x HitSpeed
 *	  (파편 속도에 그대로 더해지므로, 안쪽 성분이 있으면 정면 사격에서 느린 파편이 면을 뚫고 뒤로 감)
 *	- Decal Size·Decal Rotation = 효과의 짧은 탄흔 크기(전체 크기, cm)·회전(도), 이 파라미터가 없는 효과는 무시
 */
void UTPSBulletImpactSubsystem::SpawnEffect(const UTPSBulletImpactSet& ImpactSet, const FTPSBulletImpactEffect& Effect, const FVector& Location, const FVector& Normal, const FVector& Direction, float DecalSize, float DecalAngle) const
{
	if (!Effect.System) return;

	UNiagaraComponent* Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		this,
		Effect.System,
		Location,
		Normal.Rotation(),
		FVector::OneVector,
		false,
		false,
		ENCPoolMethod::AutoRelease);

	if (!Component) return;

	Component->SetVariableVec3(TEXT("Hit Normal"), Normal);
	Component->SetVariableVec3(TEXT("Hit Direction"), Direction);
	Component->SetVariableVec3(TEXT("Hit Velocity"), FVector::VectorPlaneProject(Direction, Normal) * ImpactSet.HitSpeed);
	Component->SetVariableFloat(TEXT("Decal Size"), DecalSize);
	Component->SetVariableFloat(TEXT("Decal Rotation"), DecalAngle);
	Component->Activate(true);
}

/**
 * 오래 남는 탄흔 생성
 *	- 맞은 컴포넌트(뼈 이름 포함)에 붙임 -> 움직이는 물체를 따라가고, 물체가 사라지면 함께 사라짐
 *	- 캐릭터(Pawn)에는 남기지 않음 (이후 피 효과로 대체)
 *	- 효과의 짧은 탄흔과 같은 위치·면 방향·회전·크기 (Niagara Decal Size = 전체 크기, 데칼 컴포넌트 크기 = 절반 크기)
 *	- 색 = DecalColor (빛 없는 검은 구멍), 정렬 = DecalSortOrder (효과의 짧은 탄흔보다 밑), 화면 크기 숨김 = DecalFadeScreenSize
 *	- 피격 후 DecalLifeSpan 뒤 DecalFadeOutTime 동안 흐려지고 컴포넌트만 삭제
 *	  ('SetFadeOut' 세 번째 인자 false: true면 주인 액터(맞은 벽)까지 삭제)
 */
UDecalComponent* UTPSBulletImpactSubsystem::SpawnDecal(const UTPSBulletImpactSet& ImpactSet, const FTPSBulletImpactEffect& Effect, const FHitResult& Hit, const FVector& Location, const FVector& Normal, float DecalSize, float DecalAngle) const
{
	USceneComponent* HitComponent = Hit.GetComponent();

	if (!Effect.Decal.Material || DecalSize <= 0.f || !HitComponent) return nullptr;

	if (Cast<APawn>(Hit.GetActor())) return nullptr;

	FRotator Rotation = Normal.Rotation();

	Rotation.Roll = DecalAngle;

	UDecalComponent* Decal = UGameplayStatics::SpawnDecalAttached(
		Effect.Decal.Material,
		FVector(DecalSize * 0.5f),
		HitComponent,
		Hit.BoneName,
		Location,
		Rotation,
		EAttachLocation::KeepWorldPosition,
		0.f);

	if (!Decal) return nullptr;

	Decal->SetDecalColor(ImpactSet.DecalColor);
	Decal->SetSortOrder(ImpactSet.DecalSortOrder);
	Decal->SetFadeScreenSize(ImpactSet.DecalFadeScreenSize);

	if (ImpactSet.DecalLifeSpan > 0.f) Decal->SetFadeOut(ImpactSet.DecalLifeSpan, ImpactSet.DecalFadeOutTime, false);

	return Decal;
}

/**
 * 탄흔 등록과 개수 제한
 *	- 이미 사라진 탄흔(수명 끝, 붙은 물체 삭제)은 목록에서 정리
 *	- 상한(TPS.ImpactDecal.Max)을 넘으면 앞(오래된 것)부터 짧게 흐리게 한 뒤 삭제 (주인 액터는 지우지 않음)
 */
void UTPSBulletImpactSubsystem::AddDecal(UDecalComponent* Decal)
{
	if (!Decal) return;

	Decals.RemoveAll([](const TWeakObjectPtr<UDecalComponent>& Handle) { return !Handle.IsValid(); });
	Decals.Add(Decal);

	const int32 ExcessCount = Decals.Num() - FMath::Max(CVarTPSImpactDecalMax.GetValueOnGameThread(), 0);

	if (ExcessCount <= 0) return;

	for (int32 i = 0; i < ExcessCount; ++i)
	{
		if (UDecalComponent* OldDecal = Decals[i].Get()) OldDecal->SetFadeOut(0.f, ImpactDecalRemoveFadeTime, false);
	}

	Decals.RemoveAt(0, ExcessCount, EAllowShrinking::No);
}

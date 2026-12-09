// Fill out your copyright notice in the Description page of Project Settings.


#include "Weapon/TPSWeaponImpactSet.h"
#include "Engine/HitResult.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

/**
 * 피탄 효과 생성
 *	- 면 종류: 맞은 면의 피지컬 머티리얼 Surface Type (없으면 Default)
 *	- 맞은 곳에서 면 바깥으로 SurfaceOffset만큼 띄워 맞은 면 방향(+X)으로 비활성 생성 -> 사용자 파라미터 -> 활성화 (값이 들어간 상태로 첫 프레임 시작, AutoRelease 풀링)
 *	- Hit Normal = 맞은 면 방향, Hit Direction = 날아온 방향
 *	- Hit Velocity = 날아온 방향에서 면 안쪽 성분을 뺀 것(면을 따라가는 성분) x HitSpeed
 *	  (파편 속도에 그대로 더해지므로, 안쪽 성분이 있으면 정면 사격에서 느린 파편이 면을 뚫고 뒤로 감)
 */
void UTPSWeaponImpactSet::PlayImpact(const UObject* WorldContextObject, const FHitResult& Hit, const FVector& Direction) const
{
	const UPhysicalMaterial*	  PhysMaterial = Hit.PhysMaterial.Get();
	const EPhysicalSurface		  Surface	   = PhysMaterial ? PhysMaterial->SurfaceType.GetValue() : SurfaceType_Default;
	const FTPSWeaponImpactEffect& Effect	   = GetEffect(Surface);

	if (!Effect.System) return;

	const FVector Normal	   = Hit.ImpactNormal;
	const FVector AlongSurface = FVector::VectorPlaneProject(Direction, Normal);

	UNiagaraComponent* Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		WorldContextObject,
		Effect.System,
		Hit.ImpactPoint + Normal * SurfaceOffset,
		Normal.Rotation(),
		FVector::OneVector,
		false,
		false,
		ENCPoolMethod::AutoRelease);

	if (!Component) return;

	Component->SetVariableVec3(TEXT("Hit Normal"), Normal);
	Component->SetVariableVec3(TEXT("Hit Direction"), Direction);
	Component->SetVariableVec3(TEXT("Hit Velocity"), AlongSurface * HitSpeed);
	Component->Activate(true);
}

const FTPSWeaponImpactEffect& UTPSWeaponImpactSet::GetEffect(EPhysicalSurface Surface) const
{
	const FTPSWeaponImpactEffect* Effect = SurfaceEffects.Find(Surface);

	return (Effect && Effect->System) ? *Effect : DefaultEffect;
}

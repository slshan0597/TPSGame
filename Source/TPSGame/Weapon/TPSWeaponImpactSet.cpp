// Fill out your copyright notice in the Description page of Project Settings.


#include "Weapon/TPSWeaponImpactSet.h"

const FTPSWeaponImpactEffect& UTPSWeaponImpactSet::GetEffect(EPhysicalSurface Surface) const
{
	const FTPSWeaponImpactEffect* Effect = SurfaceEffects.Find(Surface);

	return (Effect && Effect->System) ? *Effect : DefaultEffect;
}

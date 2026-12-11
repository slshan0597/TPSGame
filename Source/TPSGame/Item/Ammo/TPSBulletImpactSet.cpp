// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Ammo/TPSBulletImpactSet.h"

const FTPSBulletImpactEffect& UTPSBulletImpactSet::GetEffect(EPhysicalSurface Surface) const
{
	const FTPSBulletImpactEffect* Effect = SurfaceEffects.Find(Surface);

	return (Effect && Effect->System) ? *Effect : DefaultEffect;
}

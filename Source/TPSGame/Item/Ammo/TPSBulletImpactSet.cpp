// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Ammo/TPSBulletImpactSet.h"

// 표에 있는 면은 그 줄 그대로 (빈 칸 = 그 연출 없음 -> 탄흔 없는 면·효과 없는 면을 표현), 없는 면만 기본
const FTPSBulletImpactEffect& UTPSBulletImpactSet::GetEffect(EPhysicalSurface Surface) const
{
	const FTPSBulletImpactEffect* Effect = SurfaceEffects.Find(Surface);

	return Effect ? *Effect : DefaultEffect;
}

// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Ammo/TPSAmmoFragment.h"

float UTPSAmmoFragment::GetFlightTime(float Velocity, float Distance) const
{
	if (Velocity <= 0.f) return 0.f;

	return DragCoefficient > 0.f ? (FMath::Exp(DragCoefficient * Distance) - 1.f) / (DragCoefficient * Velocity)
		: Distance / Velocity;
}

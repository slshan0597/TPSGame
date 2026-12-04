// Fill out your copyright notice in the Description page of Project Settings.


#include "Weapon/TPSWeaponBallisticsSubsystem.h"
#include "Core/TPSTypes.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"

void UTPSWeaponBallisticsSubsystem::FireBullet(const FVector& Origin, const FVector& Velocity, const FTPSWeaponBulletParams& Params)
{
	FTPSBullet& Bullet = Bullets.AddDefaulted_GetRef();

	Bullet.Location = Origin;
	Bullet.Velocity = Velocity;
	Bullet.Params	= Params;
}

/**
 * 모든 총알 이동
 *	- 뒤에서부터 돌며 끝난 총알을 제거 ('RemoveAtSwap': 순서와 상관없이 마지막 원소와 바꿔 빠르게 제거)
 *	- 명중 처리(데미지)는 이동이 모두 끝난 뒤 (데미지로 다른 일이 일어나도 총알 목록이 바뀌는 중이 아니게)
 */
void UTPSWeaponBallisticsSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	TArray<FTPSBulletHit> Hits;

	for (int32 i = Bullets.Num() - 1; i >= 0; --i)
	{
		FTPSBullet& Bullet = Bullets[i];
		FHitResult	Hit;

		if (StepBullet(Bullet, DeltaTime, Hit))
		{
			Hits.Add({ Bullet.Params, Hit, Bullet.Velocity.GetSafeNormal() });
			Bullets.RemoveAtSwap(i);
		}
		else if (Bullet.Age >= Bullet.Params.MaxLifetime)
		{
			Bullets.RemoveAtSwap(i);
		}
	}

	for (const FTPSBulletHit& BulletHit : Hits) ApplyHit(BulletHit);
}

TStatId UTPSWeaponBallisticsSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTPSWeaponBallisticsSubsystem, STATGROUP_Tickables);
}

/**
 * 총알 한 프레임 이동
 *	- 가속도 = 중력(월드 기본 중력) + 공기저항(-계수 x 속력 x 속도, 속도^2에 비례해 진행 반대 방향)
 *	- 속도를 먼저 바꾸고 그 속도로 이동 (짧은 시간 간격에서 충분히 정확)
 *	- 이번 프레임에 이동한 구간(시작 -> 끝)만 트레이스 -> 빠른 총알도 벽을 건너뛰지 않음
 */
bool UTPSWeaponBallisticsSubsystem::StepBullet(FTPSBullet& Bullet, float DeltaTime, FHitResult& OutHit) const
{
	UWorld* World = GetWorld();

	const FVector Gravity(0.f, 0.f, World->GetGravityZ());
	const FVector Drag = -Bullet.Params.DragCoefficient * Bullet.Velocity.Size() * Bullet.Velocity;

	Bullet.Velocity += (Gravity + Drag) * DeltaTime;
	Bullet.Age		+= DeltaTime;

	const FVector Start = Bullet.Location;
	const FVector End	= Start + Bullet.Velocity * DeltaTime;

	FCollisionQueryParams QueryParams(TEXT("TPSBulletTrace"), false);

	if (AActor* Shooter = Bullet.Params.Shooter.Get()) QueryParams.AddIgnoredActor(Shooter);
	if (AActor* Weapon	= Bullet.Params.Weapon.Get())  QueryParams.AddIgnoredActor(Weapon);

	const bool bHit = World->LineTraceSingleByChannel(OutHit, Start, End, TPS_TRACE_WEAPON, QueryParams);

	// 디버그: 서버 판정용 = 노랑, 클라이언트 화면용 = 하늘색, 명중 = 빨간 점
	if (Bullet.Params.bDrawDebug)
	{
		const FColor Color = Bullet.Params.bDealDamage ? FColor::Yellow : FColor::Cyan;

		DrawDebugLine(World, Start, bHit ? FVector(OutHit.ImpactPoint) : End, Color, false, 1.f, 0, 1.f);

		if (bHit) DrawDebugPoint(World, OutHit.ImpactPoint, 10.f, FColor::Red, false, 1.f);
	}

	if (bHit) return true;

	Bullet.Location = End;

	return false;
}

/**
 * 명중 처리
 *	- 판정용 총알만 데미지 (클라이언트 화면용은 멈추기만 함)
 *	- AI끼리는 서로 피해를 주지 않음 (PvP와 PvE는 허용)
 *	- 'ApplyPointDamage': 맞은 액터의 'OnTakeAnyDamage' 방송 -> 체력 컴포넌트가 체력 감소
 */
void UTPSWeaponBallisticsSubsystem::ApplyHit(const FTPSBulletHit& BulletHit) const
{
	const FTPSWeaponBulletParams& Params   = BulletHit.Params;
	AActor*						  HitActor = BulletHit.Hit.GetActor();

	if (!Params.bDealDamage || !HitActor) return;

	const APawn* HitPawn = Cast<APawn>(HitActor);

	if (HitPawn && !HitPawn->IsPlayerControlled() && !Params.bShooterIsPlayer) return;

	UGameplayStatics::ApplyPointDamage(
		HitActor,
		Params.Damage,
		BulletHit.Direction,
		BulletHit.Hit,
		Params.InstigatorController.Get(),
		Params.Weapon.Get(),
		UDamageType::StaticClass());
}

// Fill out your copyright notice in the Description page of Project Settings.


#include "Bullet/TPSBulletBallisticsSubsystem.h"
#include "Bullet/TPSBulletImpactSet.h"
#include "Bullet/TPSBulletImpactSubsystem.h"
#include "Item/Ammo/TPSAmmoFragment.h"
#include "Audio/TPSAudioLibrary.h"
#include "Core/TPSTypes.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"


//======================================================================
// 엔진 이벤트
//======================================================================

/**
 * 모든 총알 처리 (단계별)
 *	- Stopping	: 뒤따라오는 예광탄이 끝 위치에 닿으면 -> Ending
 *	- Ending	: 예광탄 끄기 -> Done
 *	- Flying	: 이동 -> 첫 이동이면 예광탄 생성 -> 예광탄 이동 -> 지나가는 소리 -> 명중·수명이면 끝내기
 *	- 명중 데미지는 이동이 모두 끝난 뒤 (데미지로 다른 일이 일어나도 총알 목록을 도는 중이 아니게), 그 뒤 Done 제거
 */
void UTPSBulletBallisticsSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	const bool bHasScreen = GetWorld()->GetNetMode() != NM_DedicatedServer;

	// 이 화면의 듣는 위치 (지나가는 소리, 프레임마다 한 번)
	FVector	   ListenerLocation;
	const bool bHasListener = GetListenerLocation(ListenerLocation);

	// 이번 프레임에 명중한 총알 (목록 번호, 맞은 곳)
	TArray<TPair<int32, FHitResult>> Hits;

	for (int32 i = 0; i < Bullets.Num(); ++i)
	{
		FTPSBullet& Bullet = Bullets[i];

		if (Bullet.Phase == EBulletPhase::Stopping)
		{
			Bullet.Age += DeltaTime;

			if (MoveTracer(Bullet, Bullet.Location)) Bullet.Phase = EBulletPhase::Ending;

			continue;
		}

		if (Bullet.Phase == EBulletPhase::Ending)
		{
			if (UNiagaraComponent* Tracer = Bullet.Tracer.Get()) Tracer->Deactivate();

			Bullet.Phase = EBulletPhase::Done;

			continue;
		}

		if (Bullet.Phase != EBulletPhase::Flying) continue;

		const UTPSAmmoFragment* Ammo = Bullet.Ammo.Get();

		if (!Ammo)
		{
			FinishBullet(Bullet, Bullet.Location);

			continue;
		}

		const bool	  bFirstStep = Bullet.Age <= 0.f;
		const FVector Start		 = Bullet.Location;
		FHitResult	  Hit;
		const bool	  bHit		 = StepBullet(Bullet, *Ammo, DeltaTime, Hit);
		const FVector End		 = bHit ? FVector(Hit.ImpactPoint) : Bullet.Location;

		if (bFirstStep && bHasScreen) StartTracer(Bullet, *Ammo);

		MoveTracer(Bullet, End);

		if (Bullet.bFlybyPending && bHasListener) TryPlayFlyby(Bullet, *Ammo, Start, End, ListenerLocation);

		if (bHit)
		{
			// 피탄 연출 (이 화면의 총알이 맞은 곳, 효과·탄흔은 피탄 서브시스템)
			if (bHasScreen && Ammo->ImpactSet)
			{
				if (UTPSBulletImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UTPSBulletImpactSubsystem>()) Impacts->PlayImpact(*Ammo->ImpactSet, Hit, Bullet.Velocity.GetSafeNormal());
			}

			Hits.Emplace(i, Hit);
			FinishBullet(Bullet, End);
		}
		else if (Bullet.Age >= Bullet.Launch.MaxLifetime)
		{
			FinishBullet(Bullet, End);
		}
	}

	for (const TPair<int32, FHitResult>& Pair : Hits) ApplyHit(Bullets[Pair.Key], Pair.Value);

	Bullets.RemoveAll([](const FTPSBullet& Bullet) { return Bullet.Phase == EBulletPhase::Done; });
}

TStatId UTPSBulletBallisticsSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTPSBulletBallisticsSubsystem, STATGROUP_Tickables);
}


//======================================================================
// 발사
//======================================================================

/**
 * 총알 발사
 *	- 효과는 화면이 있는 컴퓨터만 (데디케이티드 서버 제외), 이 화면에 맞게 고름
 *	  예광탄			: 예광탄인 발 (탄약의 예광탄 주기, 모든 화면에서 같은 발 번호 -> 같은 결과)
 *	  지나가는 소리		: 쏜 사람이 아닌 화면, 모든 발 (실제 탄은 모두 지나가는 소리를 냄, 겹침은 사운드 큐의 Concurrency가 제한)
 *	- 예광탄은 총알이 처음 이동할 때 Tick에서 생성 (StartTracer)
 */
void UTPSBulletBallisticsSubsystem::FireBullet(const UTPSAmmoFragment& Ammo, const FTPSBulletLaunch& Launch)
{
	FTPSBullet& Bullet = Bullets.AddDefaulted_GetRef();

	Bullet.Launch	= Launch;
	Bullet.Ammo		= &Ammo;
	Bullet.Location = Launch.Origin;
	Bullet.Velocity = Launch.Velocity;

	if (GetWorld()->GetNetMode() == NM_DedicatedServer) return;

	Bullet.bFlybyPending = !Launch.bShooterView && Ammo.FlybySound != nullptr;
}


//======================================================================
// 이동과 명중
//======================================================================

/**
 * 총알 한 프레임 이동
 *	- 가속도 = 중력(월드 기본 중력) + 공기저항(-계수 x 속력 x 속도, 속도^2에 비례해 진행 반대 방향, 계수는 탄약)
 *	- 속도를 먼저 바꾸고 그 속도로 이동 (짧은 시간 간격에서 충분히 정확)
 *	- 이번 프레임에 이동한 구간(시작 -> 끝)만 트레이스 -> 빠른 총알도 벽을 건너뛰지 않음
 */
bool UTPSBulletBallisticsSubsystem::StepBullet(FTPSBullet& Bullet, const UTPSAmmoFragment& Ammo, float DeltaTime, FHitResult& OutHit) const
{
	UWorld* World = GetWorld();

	const FVector Gravity(0.f, 0.f, World->GetGravityZ());
	const FVector Drag = -Ammo.DragCoefficient * Bullet.Velocity.Size() * Bullet.Velocity;

	Bullet.Velocity += (Gravity + Drag) * DeltaTime;
	Bullet.Age += DeltaTime;

	const FVector Start = Bullet.Location;
	const FVector End	= Start + Bullet.Velocity * DeltaTime;

	FCollisionQueryParams QueryParams(TEXT("TPSBulletTrace"), false);

	QueryParams.bReturnPhysicalMaterial = true;	// 맞은 면의 피지컬 머티리얼 (피탄·탄흔을 면 종류별로 고름)

	if (AActor* Shooter = Bullet.Launch.Shooter.Get())	    QueryParams.AddIgnoredActor(Shooter);
	if (AActor* Causer  = Bullet.Launch.DamageCauser.Get()) QueryParams.AddIgnoredActor(Causer);

	const bool bHit = World->LineTraceSingleByChannel(OutHit, Start, End, TPS_TRACE_WEAPON, QueryParams);

	// 디버그: 서버 판정용 = 노랑, 클라이언트 화면용 = 하늘색, 명중 = 빨간 점
	if (Bullet.Launch.bDrawDebug)
	{
		const FColor Color = Bullet.Launch.bAuthoritative ? FColor::Yellow : FColor::Cyan;

		DrawDebugLine(World, Start, bHit ? FVector(OutHit.ImpactPoint) : End, Color, false, 1.f, 0, 1.f);

		if (bHit) DrawDebugPoint(World, OutHit.ImpactPoint, 10.f, FColor::Red, false, 1.f);
	}

	if (bHit) return true;

	Bullet.Location = End;

	return false;
}

/**
 * 명중 데미지
 *	- 판정용 총알만 (클라이언트 화면용은 멈추기만 함)
 *	- AI끼리는 서로 피해를 주지 않음 (PvP와 PvE는 허용)
 *	- 피해량은 탄약, 방향은 맞은 순간의 진행 방향
 *	- 'ApplyPointDamage': 맞은 액터의 'OnTakeAnyDamage' 방송 -> 체력 컴포넌트가 체력 감소
 */
void UTPSBulletBallisticsSubsystem::ApplyHit(const FTPSBullet& Bullet, const FHitResult& Hit) const
{
	const UTPSAmmoFragment* Ammo	 = Bullet.Ammo.Get();
	AActor*					HitActor = Hit.GetActor();

	if (!Bullet.Launch.bAuthoritative || !Ammo || !HitActor) return;

	const APawn* HitPawn = Cast<APawn>(HitActor);

	if (HitPawn && !HitPawn->IsPlayerControlled() && !Bullet.Launch.bShooterIsPlayer) return;

	UGameplayStatics::ApplyPointDamage(
		HitActor,
		Ammo->Damage,
		Bullet.Velocity.GetSafeNormal(),
		Hit,
		Bullet.Launch.InstigatorController.Get(),
		Bullet.Launch.DamageCauser.Get(),
		UDamageType::StaticClass());
}

/**
 * 총알 끝내기 (명중 = 탄착점, 수명 끝 = 마지막 위치)
 *	- 예광탄이 있으면 Stopping (다음 Tick에 끝 위치로, 그다음 Tick에 끔), 없으면 바로 Done
 */
void UTPSBulletBallisticsSubsystem::FinishBullet(FTPSBullet& Bullet, const FVector& EndLocation)
{
	Bullet.Location		 = EndLocation;
	Bullet.bFlybyPending = false;
	Bullet.Phase		 = Bullet.Tracer.IsValid() ? EBulletPhase::Stopping : EBulletPhase::Done;
}


//======================================================================
// 예광탄
//======================================================================

// 예광탄이 총구에서 총알 속력까지 가속하는 시간 (초, 화면용, 판정과 무관)
//	- 총알은 한 프레임에 약 15m를 가서, 그대로 따라가면 총구 근처의 움직임이 보이지 않음
//	- 가속이 끝난 뒤에는 총알과 같은 속력이고, 이 시간의 절반만큼 늦게 도착
static constexpr double TracerEaseTime = 0.1;

/**
 * 예광탄 생성 (총알이 처음 이동한 프레임, 위치·길이는 MoveTracer가 정함)
 */
void UTPSBulletBallisticsSubsystem::StartTracer(FTPSBullet& Bullet, const UTPSAmmoFragment& Ammo) const
{
	if (!Ammo.TracerSystem || !Ammo.IsTracerShot(Bullet.Launch.ShotIndex)) return;

	Bullet.Tracer = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		this,
		Ammo.TracerSystem.Get(),
		Bullet.Launch.Origin,
		Bullet.Launch.Velocity.Rotation(),
		FVector::OneVector,
		false,
		true,
		ENCPoolMethod::AutoRelease);
}

/**
 * 예광탄 이동
 *	- 앞 끝	: 총구에서 TracerEaseTime 동안 가속, 그 뒤 총알과 같은 속력 (발사 후 시간으로 계산해 프레임 속도와 무관, 총알이 도달한 위치를 넘지 않음)
 *	- 길이	: TracerLength, 총구 뒤로 나오지 않음
 *	- 컴포넌트 위치 = 꼬리, 앞 끝은 진행 방향(X)으로 길이만큼 앞 (나이아가라 User 파라미터 'TracerTip')
 */
bool UTPSBulletBallisticsSubsystem::MoveTracer(const FTPSBullet& Bullet, const FVector& End)
{
	UNiagaraComponent*		Tracer = Bullet.Tracer.Get();
	const UTPSAmmoFragment* Ammo   = Bullet.Ammo.Get();

	if (!Tracer || !Ammo) return true;

	const FVector& Origin	 = Bullet.Launch.Origin;
	const FVector  Direction = (End - Origin).GetSafeNormal();
	const double   Traveled  = FVector::Dist(Origin, End);
	const double   Speed	 = Bullet.Launch.Velocity.Size();
	const double   Time		 = Bullet.Age;
	const double   Eased	 = Time < TracerEaseTime ? Speed * Time * Time / (2.0 * TracerEaseTime) : Speed * (Time - TracerEaseTime * 0.5);
	const double   Head		 = FMath::Min(Traveled, Eased);
	const double   Length	 = FMath::Min<double>(Head, Ammo->TracerLength);

	Tracer->SetVariableVec3(TEXT("TracerTip"), FVector(Length, 0.0, 0.0));
	Tracer->SetWorldLocationAndRotation(Origin + Direction * (Head - Length), Direction.Rotation());

	return Head >= Traveled;
}


//======================================================================
// 지나가는 소리
//======================================================================

/**
 * 지나가는 소리
 *	- 듣는 위치를 구간 Start -> End에 수직으로 내린 위치의 비율 T (0 = Start, 1 = End)
 *	  0 <= T < 1	: 이번 프레임에 가장 가까운 지점을 지나감 -> 그 지점과의 거리가 FlybyRadius 안이면 재생
 *	  T < 0			: 이미 멀어지는 중 (듣는 위치가 총구 뒤 등) -> 재생 안 함
 *	  T >= 1		: 아직 다가오는 중 -> 다음 프레임에 다시 판단 (그 전에 명중해 끝났으면 지나가지 않았으므로 재생 안 함)
 *	- 구간 전체를 검사하므로 총알이 한 프레임에 크게 이동해도 건너뛰지 않음
 *	- 소리 위치 = 가장 가까운 지점 (공용 재생 함수: 사운드 큐의 감쇠 설정 그대로 3D)
 */
void UTPSBulletBallisticsSubsystem::TryPlayFlyby(FTPSBullet& Bullet, const UTPSAmmoFragment& Ammo, const FVector& Start, const FVector& End, const FVector& ListenerLocation) const
{
	const FVector Segment  = End - Start;
	const double  LengthSq = Segment.SizeSquared();

	if (LengthSq <= KINDA_SMALL_NUMBER) return;

	const double T = FVector::DotProduct(ListenerLocation - Start, Segment) / LengthSq;

	if (T < 0.0 || T >= 1.0) return;

	const FVector Closest = Start + Segment * T;

	if (FVector::DistSquared(Closest, ListenerLocation) > FMath::Square(static_cast<double>(Ammo.FlybyRadius))) return;

	Bullet.bFlybyPending = false;

	UTPSAudioLibrary::PlaySound(this, Ammo.FlybySound.Get(), Closest, Bullet.Launch.Shooter.Get());	// 쏜 사람 (내 총알은 이미 제외 -> 항상 3D)
}

/**
 * 이 화면의 듣는 위치 (거리 판정 기준)
 *	- 첫 번째 플레이어 컨트롤러가 이 컴퓨터의 플레이어일 때만 (데디케이티드 서버의 컨트롤러는 원격 플레이어 것이라 제외)
 *	- 조종 중인 캐릭터가 있으면 눈 높이 ('GetPawnViewLocation' = 캡슐 중심 + BaseEyeHeight)
 *	  -> 플레이어 캐릭터가 지정한 소리 거리 감쇠 기준(SetAudioListenerAttenuationOverride)과 같은 점
 *	- 캐릭터가 없으면 (관전 등) 실제 소리를 듣는 위치 ('GetAudioListenerPosition', 카메라)
 */
bool UTPSBulletBallisticsSubsystem::GetListenerLocation(FVector& OutLocation) const
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();

	if (!PC || !PC->IsLocalController()) return false;

	if (const APawn* Pawn = PC->GetPawn())
	{
		OutLocation = Pawn->GetPawnViewLocation();

		return true;
	}

	FVector FrontDirection;
	FVector RightDirection;

	PC->GetAudioListenerPosition(OutLocation, FrontDirection, RightDirection);

	return true;
}

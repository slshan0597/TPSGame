// Fill out your copyright notice in the Description page of Project Settings.


#include "Weapon/TPSWeaponAimComponent.h"
#include "Weapon/TPSWeapon.h"
#include "Character/TPSCharacterBase.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "Engine/World.h"

UTPSWeaponAimComponent::UTPSWeaponAimComponent()
{
	// 호출될 때만 계산 (매 프레임 할 일 없음)
	PrimaryComponentTick.bCanEverTick = false;
}

ATPSWeapon* UTPSWeaponAimComponent::GetWeapon() const
{
	return Cast<ATPSWeapon>(GetOwner());
}

// 조준점 계산 (블루프린트용)
FVector UTPSWeaponAimComponent::GetAimPoint() const
{
	FVector UnusedNormal;

	return GetAimPointAndNormal(UnusedNormal);
}

// 조준점 + 맞은 면의 법선
FVector UTPSWeaponAimComponent::GetAimPointAndNormal(FVector& OutNormal) const
{
	OutNormal = FVector::ZeroVector;

	const ATPSWeapon* Weapon = GetWeapon();

	if (!Weapon) return FVector::ZeroVector;

	// 들고 있는 캐릭터가 없으면 총구 방향(+Y)으로 사거리만큼 앞
	if (!Weapon->GetOwnerPawn()) return Weapon->GetMuzzleLocation() + Weapon->GetActorRightVector() * AimRange;

	FVector ViewLocation;
	FVector ViewDirection;

	GetAimView(ViewLocation, ViewDirection);

	FHitResult	  AimHit;
	const FVector AimPoint = TraceAimPoint(ViewLocation, ViewDirection, &AimHit);

	if (AimHit.bBlockingHit) OutNormal = AimHit.ImpactNormal;

	return AimPoint;
}

/**
 * 조준 시점 (GetAimPoint, 캐릭터 AO, 조준 시점 복제, 서버 검증 공용)
 *	- 'Controller'			: 내 캐릭터, 서버의 AI, 서버가 보는 원격 플레이어 (서버는 모든 캐릭터의 컨트롤러를 가짐 -> 서버 검증도 클라이언트와 같은 기준)
 *	- 플레이어 위치			: 카메라 컴포넌트 위치 (이번 프레임 값, 'GetPlayerViewPoint'는 카메라 매니저가 모든 Tick 뒤에 갱신해서 이 시점에는 한 프레임 전 값)
 *	- 'GetPlayerViewPoint'	: 카메라 컴포넌트가 없는 경우(AI 등) 위치, AI는 눈 위치
 *	- 'GetControlRotation'	: 이번 프레임 입력이 반영된 조준 회전 (카메라가 이 회전을 따르므로 방향은 이것을 사용, AI는 포커스 방향)
 *	- 컨트롤러 없음			: 클라이언트 화면의 다른 플레이어 -> 서버가 복제한 조준 시점 (쏜 사람 화면과 같은 조준선 -> 같은 조준점·자세)
 *	- 'GetPawnViewLocation'	: 캐릭터 눈 높이 위치 (복제된 조준 시점을 아직 받지 못했을 때)
 *	- 'GetBaseAimRotation'	: 조준 각도, 위아래 각도가 1바이트로 자동 복제됨 (복제된 조준 시점을 아직 받지 못했을 때)
 */
void UTPSWeaponAimComponent::GetAimView(FVector& OutLocation, FVector& OutDirection) const
{
	OutLocation  = FVector::ZeroVector;
	OutDirection = FVector::ForwardVector;

	const ATPSWeapon* Weapon = GetWeapon();

	if (!Weapon) return;

	const APawn* OwnerPawn = Weapon->GetOwnerPawn();

	// 들고 있는 캐릭터가 없으면 총구 기준
	if (!OwnerPawn)
	{
		OutLocation  = Weapon->GetMuzzleLocation();
		OutDirection = Weapon->GetActorRightVector();

		return;
	}

	AController* Controller = OwnerPawn->GetController();
	FRotator	 ViewRotation;

	if (Controller)
	{
		if (const UCameraComponent* Camera = OwnerPawn->FindComponentByClass<UCameraComponent>())
		{
			OutLocation = Camera->GetComponentLocation();
		}
		else
		{
			FRotator UnusedRotation;

			Controller->GetPlayerViewPoint(OutLocation, UnusedRotation);
		}

		ViewRotation = Controller->GetControlRotation();
	}
	else
	{
		const ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(OwnerPawn);

		if (!OwnerCharacter || !OwnerCharacter->GetProxyAimView(OutLocation, ViewRotation))
		{
			OutLocation  = OwnerPawn->GetPawnViewLocation();
			ViewRotation = OwnerPawn->GetBaseAimRotation();
		}
	}

	OutDirection = ViewRotation.Vector();
}

/**
 * 조준점 트레이스 (GetAimPoint가 사용)
 *	- 시작점을 캐릭터와 나란한 깊이까지 앞으로 옮겨, 카메라와 캐릭터 사이 물체가 조준점으로 잡히지 않게 함
 *	- 아무것도 맞지 않으면 사거리 끝 지점을 조준점으로 사용 (OutHit.bBlockingHit = false)
 *	- 조준 채널(TPS_TRACE_AIM): 캐릭터는 캡슐로 받음 (팔·다리 사이로 조준점이 튀지 않게), 판정은 총알 채널의 피직스 에셋
 *	- OutHit: 조준 대상(GetActor)·법선 (총구 가림 판정이 "조준한 캐릭터에 맞는지" 비교, 캐릭터 AO가 같은 면 판단)
 */
FVector UTPSWeaponAimComponent::TraceAimPoint(const FVector& ViewLocation, const FVector& ViewDirection, FHitResult* OutHit) const
{
	FVector	   AimPoint = ViewLocation + ViewDirection * AimRange;
	FHitResult ViewHit;

	const ATPSWeapon* Weapon	= GetWeapon();
	const APawn*	  OwnerPawn = Weapon ? Weapon->GetOwnerPawn() : nullptr;
	UWorld*			  World		= GetWorld();

	if (OwnerPawn && World)
	{
		const FCollisionQueryParams Params = Weapon->MakeTraceParams(TEXT("TPSAimTrace"));

		// '|'				: 내적 (시점에서 조준 방향으로 몇 cm 가면 캐릭터와 나란해지는지)
		//	'FMath::Max'	: 캐릭터가 카메라 뒤에 있는 특이한 경우에도 카메라보다 뒤에서 시작하지 않게 함
		const float   DistToPawn = FMath::Max((OwnerPawn->GetActorLocation() - ViewLocation) | ViewDirection, 0.f);
		const FVector TraceStart = ViewLocation + ViewDirection * DistToPawn;

		// 조준 채널: 캐릭터는 캡슐, 월드 물체는 총알과 같음
		if (World->LineTraceSingleByChannel(ViewHit, TraceStart, AimPoint, TPS_TRACE_AIM, Params)) AimPoint = ViewHit.ImpactPoint;
	}

	if (OutHit) *OutHit = ViewHit;

	return AimPoint;
}

/**
 * 총구 가림 상태
 *	- 1. 손(무기 위치) -> 총구					: 월드 물체에 맞으면 총신이 장애물을 뚫은 것 -> TooClose (캐릭터는 제외)
 *	- 2. 총구 -> 총신 방향으로 MaxDistance까지	: 탄이 실제로 맞힐 곳 (조준점 앞이든 너머든)
 *	     캐릭터		: 조준한 캐릭터면 Clear (조준은 캡슐, 판정은 피직스 에셋이라 생기는 차이는 묵인), 다른 캐릭터면 항상 Blocked (각도 검사·TooClose 없음)
 *	     월드 물체	: 조준점보다 앞에서 막혔고 TooCloseDist 이하 -> TooClose, 카메라에서 볼 때 조준점과 AngleTolerance보다 벌어지면 -> Blocked
 *	- 캐릭터는 TooClose(사격 불가)로 보지 않음 (적이 총구 앞으로 붙기만 해도 쏠 수 없게 되는 것 방지, 캡슐이 몸보다 넓음)
 */
ETPSMuzzleBlockState UTPSWeaponAimComponent::GetMuzzleBlockState(FVector& OutBlockPoint, FVector& OutBlockNormal) const
{
	OutBlockPoint  = FVector::ZeroVector;
	OutBlockNormal = FVector::ZeroVector;

	const ATPSWeapon* Weapon	= GetWeapon();
	const APawn*	  OwnerPawn = Weapon ? Weapon->GetOwnerPawn() : nullptr;
	UWorld*			  World		= GetWorld();

	if (!OwnerPawn || !World) return ETPSMuzzleBlockState::Clear;

	const FCollisionQueryParams Params = Weapon->MakeTraceParams(TEXT("TPSMuzzleBlockTrace"));

	const FVector MuzzleLocation = Weapon->GetMuzzleLocation();
	FHitResult	  Hit;

	// 1. 총신 검사
	if (World->LineTraceSingleByChannel(Hit, Weapon->GetActorLocation(), MuzzleLocation, TPS_TRACE_WEAPON, Params)
		&& !IsValid(Cast<APawn>(Hit.GetActor())))
	{
		OutBlockPoint  = Hit.ImpactPoint;
		OutBlockNormal = Hit.ImpactNormal;

		return ETPSMuzzleBlockState::TooClose;
	}

	// 2. 탄이 실제로 맞힐 곳 (총구에서 총신 방향으로 MaxDistance까지)
	FVector ShotOrigin;
	FVector ShotDirection;

	Weapon->GetShotOriginAndDirection(ShotOrigin, ShotDirection);

	FVector ViewLocation;
	FVector ViewDirection;

	GetAimView(ViewLocation, ViewDirection);

	FHitResult	  AimHit;
	const FVector AimPoint	  = TraceAimPoint(ViewLocation, ViewDirection, &AimHit);
	const float	  AimDistance = FVector::Dist(ShotOrigin, AimPoint);

	if (AimDistance <= MuzzleBlockTolerance) return ETPSMuzzleBlockState::Clear;

	const FVector TraceEnd = ShotOrigin + ShotDirection * MuzzleBlockMaxDistance;

	// 검사 거리 안에 아무것도 없으면 표시 안 함
	if (!World->LineTraceSingleByChannel(Hit, ShotOrigin, TraceEnd, TPS_TRACE_WEAPON, Params)) return ETPSMuzzleBlockState::Clear;

	OutBlockPoint  = Hit.ImpactPoint;
	OutBlockNormal = Hit.ImpactNormal;

	// 캐릭터: 조준한 캐릭터인지만 비교
	if (IsValid(Cast<APawn>(Hit.GetActor())))
	{
		return (Hit.GetActor() == AimHit.GetActor()) ? ETPSMuzzleBlockState::Clear : ETPSMuzzleBlockState::Blocked;
	}

	// 사격 불가: 조준점보다 앞의 장애물이 총구에 너무 가까움 (조준점 자체를 가까이서 겨누는 것은 해당 없음, 총구가 이미 벽 안이면 1번 검사가 잡음)
	const bool bInFrontOfAim = Hit.Distance < AimDistance - MuzzleBlockTolerance;

	if (bInFrontOfAim && Hit.Distance <= MuzzleTooCloseDistance) return ETPSMuzzleBlockState::TooClose;

	// 카메라에서 볼 때 맞힐 곳과 조준점이 벌어진 각도
	//	- 허용치 = 기본 + 반동 어긋남(지금 총구 튐 + 비조준에서 상체가 못 따라온 조준 이동) (의도한 반동으로 생긴 어긋남은 표시하지 않음, 가라앉으면 기본으로)
	const FVector ToImpact		 = (Hit.ImpactPoint - ViewLocation).GetSafeNormal();
	const FVector ToAim			 = (AimPoint - ViewLocation).GetSafeNormal();
	const float	  ImpactAngle	 = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ToImpact, ToAim), -1.f, 1.f)));
	const float	  AngleTolerance = MuzzleBlockAngleTolerance + Weapon->GetRecoilDeviation();

	return ImpactAngle > AngleTolerance ? ETPSMuzzleBlockState::Blocked : ETPSMuzzleBlockState::Clear;
}

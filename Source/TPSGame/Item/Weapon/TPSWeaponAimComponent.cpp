// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/TPSWeaponAimComponent.h"
#include "Core/TPSTypes.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Character/TPSCharacterAimSyncComponent.h"
#include "Character/Player/TPSPlayerCharacter.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Components/CapsuleComponent.h"
#include "DrawDebugHelpers.h"

UTPSWeaponAimComponent::UTPSWeaponAimComponent()
{
	// 호출될 때만 계산 (매 프레임 할 일 없음)
	PrimaryComponentTick.bCanEverTick = false;
}


//======================================================================
// 조준선과 조준점
//======================================================================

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

	// 정조준: 앞의 물체를 재지 않고 조준선 위의 영점 거리를 겨눔
	//	- 총신이 조준선과 거의 나란해져 가늠쇠가 항상 화면 가운데에 있고, 물체를 지나가도 총이 움직이지 않음
	//	- 영점 거리에서 정확히 맞고, 가까울수록 총구와 조준기의 높이 차이만큼 아래에 맞음 (실제 총과 같음)
	if (IsOwnerScoped()) return ViewLocation + ViewDirection * Weapon->GetFireComponent()->GetZeroDistance();

	const FTPSAimTraceResult Aim = TraceAimPoint(ViewLocation, ViewDirection);

	OutNormal = Aim.Normal;

	return Aim.Point;
}

bool UTPSWeaponAimComponent::IsOwnerScoped() const
{
	const ATPSWeapon*		   Weapon = GetWeapon();
	const ATPSPlayerCharacter* Player = Weapon ? Cast<ATPSPlayerCharacter>(Weapon->GetOwnerPawn()) : nullptr;

	return Player && Player->IsScoped();
}

float UTPSWeaponAimComponent::GetViewDepth() const
{
	FVector ViewLocation;
	FVector ViewDirection;

	GetAimView(ViewLocation, ViewDirection);

	return static_cast<float>(FVector::Dist(ViewLocation, TraceAimPoint(ViewLocation, ViewDirection).Point));
}

/**
 * 조준 시점 (GetAimPoint, 캐릭터 AO, 조준 시점 복제, 서버 검증 공용)
 *	- 'Controller'			: 내 캐릭터, 서버의 AI, 서버가 보는 원격 플레이어 (서버는 모든 캐릭터의 컨트롤러를 가짐 -> 서버 검증도 클라이언트와 같은 기준)
 *	- 플레이어 위치			: 캐릭터의 GetCameraLocation (정조준이면 총의 조준기 뒤, 이번 프레임 값, 'GetPlayerViewPoint'는 카메라 매니저가 모든 Tick 뒤에 갱신해서 이 시점에는 한 프레임 전 값)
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

	const ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(OwnerPawn);

	if (Controller)
	{
		if (!OwnerCharacter || !OwnerCharacter->GetCameraLocation(OutLocation))
		{
			FRotator UnusedRotation;

			Controller->GetPlayerViewPoint(OutLocation, UnusedRotation);
		}

		ViewRotation = Controller->GetControlRotation();
	}
	else
	{
		if (!OwnerCharacter || !OwnerCharacter->GetAimSyncComponent()->GetProxyAimView(OutLocation, ViewRotation))
		{
			OutLocation  = OwnerPawn->GetPawnViewLocation();
			ViewRotation = OwnerPawn->GetBaseAimRotation();
		}
	}

	OutDirection = ViewRotation.Vector();
}

/**
 * 조준점 트레이스 (GetAimPoint가 사용)
 *	- 조준점은 총신이 겨눌 곳(상체 보정·AO)과 총구 가림 비교 기준일 뿐, 실제 명중은 총알(탄도 서브시스템, 총알 채널 = 피직스 에셋만)이 판정
 *	- 시작점을 캐릭터와 나란한 깊이까지 앞으로 옮겨, 카메라와 캐릭터 사이 물체가 조준점으로 잡히지 않게 함
 *	- 같은 조준선(크로스헤어 정중앙)으로 두 번 검사
 *	  1. 조준 채널	: 사거리 끝까지, 캐릭터는 캡슐, 월드 물체
 *	  2. 총알 채널	: 몸(피직스 에셋, 캡슐 밖으로 나온 팔·다리 포함), 처음 맞은 것이 캐릭터일 때만
 *					  끝 = 조준 채널이 맞은 곳까지 (캡슐이면 캡슐 뒤쪽 몸까지 지름만큼 더, 벽이면 벽까지)
 *	- 결과
 *	  몸	: 조준점 = 몸 표면, 대상 = 그 캐릭터 (캡슐 앞면을 겨누면 카메라·총구 위치 차이로 총신이 몸을 빗나감)
 *	  캡슐	: 조준점 = 캡슐 충돌점, 대상 없음 (팔·다리 사이: 뒤 배경으로 튀지 않게 깊이만 캡슐, 몸을 조준한 것은 아님)
 *	  외부	: 조준점 = 맞은 곳, 대상 = 그 물체 / 아무것도 없으면 사거리 끝, 대상 없음
 *	- 깊이 변화는 몸 <-> 캡슐 앞면(수십 cm)뿐이라 거리와 관계없이 상시 사용해도 조준이 출렁이지 않음
 */
FTPSAimTraceResult UTPSWeaponAimComponent::TraceAimPoint(const FVector& ViewLocation, const FVector& ViewDirection) const
{
	const FVector TraceEnd = ViewLocation + ViewDirection * AimRange;

	FTPSAimTraceResult Result;

	Result.Point = TraceEnd;

	const ATPSWeapon* Weapon	= GetWeapon();
	const APawn*	  OwnerPawn = Weapon ? Weapon->GetOwnerPawn() : nullptr;
	UWorld*			  World		= GetWorld();

	if (!OwnerPawn || !World) return Result;

	// '|'				: 내적 (시점에서 조준 방향으로 몇 cm 가면 캐릭터와 나란해지는지)
	//	'FMath::Max'	: 캐릭터가 카메라 뒤에 있는 특이한 경우에도 카메라보다 뒤에서 시작하지 않게 함
	const float   DistToPawn = FMath::Max((OwnerPawn->GetActorLocation() - ViewLocation) | ViewDirection, 0.f);
	const FVector TraceStart = ViewLocation + ViewDirection * DistToPawn;

	// 확인용 표시의 층 (조준점을 정한 곳: 0 = 외부, 1 = 캡슐, 2 = 몸)
	int32 Layer = 0;

	// 1. 조준 채널: 캐릭터는 캡슐, 월드 물체는 총알과 같음
	FHitResult ViewHit;
	FVector	   BodyTraceEnd = TraceEnd;

	if (World->LineTraceSingleByChannel(ViewHit, TraceStart, TraceEnd, TPS_TRACE_AIM, Weapon->MakeTraceParams(TEXT("TPSAimTrace"))))
	{
		Result.Point  = ViewHit.ImpactPoint;
		Result.Normal = ViewHit.ImpactNormal;
		BodyTraceEnd  = ViewHit.ImpactPoint;

		// 캐릭터 캡슐: 깊이만 (대상은 몸에 맞았을 때만), 몸 검사는 캡슐 뒤쪽 몸까지
		if (const ACharacter* CapsuleTarget = Cast<ACharacter>(ViewHit.GetActor()))
		{
			Layer		 =  1;
			BodyTraceEnd += ViewDirection * (CapsuleTarget->GetCapsuleComponent()->GetScaledCapsuleRadius() * 2.f);
		}
		else
		{
			Result.Target = ViewHit.GetActor();
		}
	}

	// 2. 총알 채널: 몸 (처음 맞은 것이 캐릭터일 때만, 벽이 먼저면 몸 아님)
	FHitResult BodyHit;

	if (World->LineTraceSingleByChannel(BodyHit, TraceStart, BodyTraceEnd, TPS_TRACE_WEAPON, Weapon->MakeTraceParams(TEXT("TPSAimBodyTrace")))
		&& IsValid(Cast<APawn>(BodyHit.GetActor())))
	{
		Result.Point  = BodyHit.ImpactPoint;
		Result.Normal = BodyHit.ImpactNormal;
		Result.Target = BodyHit.GetActor();
		Layer		  = 2;
	}

	// 확인용 표시 (내 캐릭터만, 이번 프레임만)
	if (bDrawAimPointDebug && OwnerPawn->IsLocallyControlled())
	{
		const FColor Color = (Layer == 2) ? FColor::Red : (Layer == 1) ? FColor::Yellow : FColor::Green;

		DrawDebugPoint(World, Result.Point, 10.f, Color, false, 0.f);
	}

	return Result;
}


//======================================================================
// 총구 가림 (조준점과 총신이 실제로 맞힐 곳 비교)
//======================================================================

/**
 * 총구 가림 상태 (검사 범위: 총구에서 MuzzleBlockMaxDistance)
 *	- 1. 손(무기 위치) -> 총구							: 월드 물체에 맞으면 총신이 장애물을 뚫은 것 -> TooClose (캐릭터는 제외)
 *	- 2. 총구 -> 총신 방향으로 MuzzleBlockMaxDistance	: 탄이 실제로 맞힐 곳 (조준점 앞이든 너머든)
 *	     캐릭터		: 조준 대상(크로스헤어 정중앙의 몸)과 같으면 Clear (같은 몸 안의 좌표 차이 묵인), 다르면 항상 Blocked (각도 검사·TooClose 없음)
 *					  크로스헤어가 팔·다리 사이(캡슐만)인데 그 캐릭터 몸에 맞는 것도 Blocked (몸을 조준하지 않았는데 맞음)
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

	// 2. 탄이 실제로 맞힐 곳 (총구에서 총신 방향으로 MuzzleBlockMaxDistance까지)
	FVector ShotOrigin;
	FVector ShotDirection;

	Weapon->GetShotOriginAndDirection(ShotOrigin, ShotDirection);

	FVector ViewLocation;
	FVector ViewDirection;

	GetAimView(ViewLocation, ViewDirection);

	const FTPSAimTraceResult Aim		 = TraceAimPoint(ViewLocation, ViewDirection);
	const FVector			 AimPoint	 = Aim.Point;
	const float				 AimDistance = FVector::Dist(ShotOrigin, AimPoint);

	if (AimDistance <= MuzzleBlockTolerance) return ETPSMuzzleBlockState::Clear;

	const FVector TraceEnd = ShotOrigin + ShotDirection * MuzzleBlockMaxDistance;

	// 검사 거리 안에 아무것도 없으면 표시 안 함
	if (!World->LineTraceSingleByChannel(Hit, ShotOrigin, TraceEnd, TPS_TRACE_WEAPON, Params)) return ETPSMuzzleBlockState::Clear;

	OutBlockPoint  = Hit.ImpactPoint;
	OutBlockNormal = Hit.ImpactNormal;

	// 캐릭터: 조준 대상(크로스헤어 정중앙의 몸)과 같은지만 비교
	if (IsValid(Cast<APawn>(Hit.GetActor())))
	{
		return (Hit.GetActor() == Aim.Target) ? ETPSMuzzleBlockState::Clear : ETPSMuzzleBlockState::Blocked;
	}

	// 정조준: 겨눈 물체에 그대로 맞으면 가려지지 않은 것 (가까울수록 원래 몇 cm 아래에 맞으므로 아래의 각도로는 판단하지 않음)
	if (Hit.GetActor() == Aim.Target && IsOwnerScoped()) return ETPSMuzzleBlockState::Clear;

	// 사격 불가: 조준점보다 앞의 장애물이 총구에 너무 가까움 (조준점 자체를 가까이서 겨누는 것은 해당 없음, 총구가 이미 벽 안이면 1번 검사가 잡음)
	const bool bInFrontOfAim = Hit.Distance < AimDistance - MuzzleBlockTolerance;

	if (bInFrontOfAim && Hit.Distance <= MuzzleTooCloseDistance) return ETPSMuzzleBlockState::TooClose;

	// 카메라에서 볼 때 맞힐 곳과 조준점이 벌어진 각도
	//	- 허용치 = 기본 + 반동 어긋남(지금 총구 튐 + 비조준에서 상체가 못 따라온 조준 이동) (의도한 반동으로 생긴 어긋남은 표시하지 않음, 가라앉으면 기본으로)
	const FVector ToImpact		 = (Hit.ImpactPoint - ViewLocation).GetSafeNormal();
	const FVector ToAim		     = (AimPoint - ViewLocation).GetSafeNormal();
	const float	  ImpactAngle	 = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ToImpact, ToAim), -1.f, 1.f)));
	const float	  AngleTolerance = MuzzleBlockAngleTolerance + Weapon->GetFireComponent()->GetRecoilDeviation();

	return ImpactAngle > AngleTolerance ? ETPSMuzzleBlockState::Blocked : ETPSMuzzleBlockState::Clear;
}

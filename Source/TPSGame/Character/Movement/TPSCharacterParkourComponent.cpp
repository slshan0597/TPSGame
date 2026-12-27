// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Movement/TPSCharacterParkourComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Components/CapsuleComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"

// 확인용 표시 (콘솔: TPS.Parkour.Debug 1)
static TAutoConsoleVariable<int32> CVarParkourDebug(
	TEXT("TPS.Parkour.Debug"),
	0,
	TEXT("Show the parkour found in front of the local player. 0 = off, 1 = on"),
	ECVF_Cheat);

// 장애물을 아래에서 위로 훑는 한 칸의 높이 (cm, 칸이 서로 붙어 있어 가는 가로 봉도 놓치지 않음)
static constexpr float ParkourSliceHeight = 10.f;

UTPSCharacterParkourComponent::UTPSCharacterParkourComponent()
{
	// 필요할 때만 계산 (컴포넌트 Tick 없음)
	PrimaryComponentTick.bCanEverTick = false;
}


//======================================================================
// 판정
//======================================================================

/**
 * 할 수 있는 파쿠르 찾기
 *	- 정면으로 얇은 칸을 아래에서 위로 하나씩 밀어 봄: 막힌 칸 = 장애물 앞면, 그 위의 비어 있는 칸 = 턱
 *	- 턱마다 올라가거나 넘을 자리가 있는지 확인하고, 없으면 더 위의 턱을 봄 (두 줄 난간은 아래 줄 위가 좁으므로 윗줄에서 찾음)
 *	- 비어 있음 = 막히지 않음 또는 앞면보다 TopDepth 이상 안쪽에서 막힘 (층이 진 상자)
 *	- 몸 높이 안에 막는 것이 없으면 대상이 아님 (머리 위의 들보로 뛰어오르지 않게)
 */
bool UTPSCharacterParkourComponent::FindParkour(FTPSParkourTarget& OutTarget) const
{
	OutTarget = FTPSParkourTarget();

	const ATPSCharacterBase*		   Character = GetOwnerCharacter();
	const UCharacterMovementComponent* MoveComp  = Character ? Character->GetCharacterMovement() : nullptr;

	if (!MoveComp || !MoveComp->IsMovingOnGround()) return false;

	constexpr float TopDepth = 30.f;

	const bool			  bRunning	  = Character->GetVelocity().Size2D() >= RunMinSpeed;
	const float			  Reach		  = bRunning ? RunReach : WalkReach;
	const float			  StandHeight = GetStandHalfHeight() * 2.f;
	const FVector		  Feet		  = Character->GetActorLocation() - FVector(0.f, 0.f, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const FVector		  Forward	  = Character->GetActorForwardVector().GetSafeNormal2D();
	const FCollisionShape Slice		  = FCollisionShape::MakeBox(FVector(1.f, 10.f, ParkourSliceHeight * 0.5f));

	FHitResult Front;

	for (float Bottom = MoveComp->MaxStepHeight; Bottom < MaxClimbHeight + ParkourSliceHeight; Bottom += ParkourSliceHeight)
	{
		if (!Front.bBlockingHit && Bottom + ParkourSliceHeight > StandHeight) return false;

		const float	  Middle = Bottom + ParkourSliceHeight * 0.5f;
		const FVector Start  = Feet + FVector(0.f, 0.f, Middle);

		FHitResult Hit;
		const bool bBlocked = Sweep(Hit, Start, Start + Forward * Reach, Slice, Forward.ToOrientationQuat());

		// 캐릭터 바로 위가 막힘 (천장)
		if (Hit.bStartPenetrating) return false;

		if (bBlocked && (!Front.bBlockingHit || Hit.Distance < Front.Distance + TopDepth))
		{
			Front = Hit;

			continue;
		}

		if (!Front.bBlockingHit) continue;

		FTPSParkourTarget Target;

		Target.bRunning = bRunning;

		if (FindLedge(Front, Feet, Middle, Target) && FindLanding(Feet, Target))
		{
			OutTarget = Target;

			return true;
		}
	}

	return false;
}

/**
 * 막힌 면 바로 위의 턱
 *	- 앞면이 거의 수직이고 캐릭터가 마주 보고 있어야 함, 캐릭터·움직이는 물체는 제외
 *	- 턱 위치: 캐릭터 정면이 앞면과 만나는 곳, 높이는 그 안쪽 3cm에서 아래로 재어 정함
 *	- 앞면 바로 앞에서 걸어 올라갈 수 있는 높이(MaxStepHeight) 안에 디딜 곳이 있으면 계단으로 보고 하지 않음
 */
bool UTPSCharacterParkourComponent::FindLedge(const FHitResult& Front, const FVector& Feet, float FreeHeight, FTPSParkourTarget& OutTarget) const
{
	const ATPSCharacterBase*		   Character = GetOwnerCharacter();
	const UCharacterMovementComponent* MoveComp  = Character->GetCharacterMovement();
	const UPrimitiveComponent*		   Obstacle  = Front.GetComponent();

	if (!Obstacle || Cast<APawn>(Front.GetActor()))											 return false;
	if (Obstacle->IsSimulatingPhysics() || !Obstacle->GetComponentVelocity().IsNearlyZero()) return false;

	// 앞면의 기울기 (0.34 = 수직에서 약 20도)와 마주 보는 각도
	const FVector Forward	= Character->GetActorForwardVector().GetSafeNormal2D();
	const FVector Normal	= Front.ImpactNormal.GetSafeNormal2D();
	const double  FacingDot = FVector::DotProduct(Forward, -Normal);

	if (FMath::Abs(Front.ImpactNormal.Z) > 0.34)						 return false;
	if (FacingDot < FMath::Cos(FMath::DegreesToRadians(MaxFacingAngle))) return false;

	// 캐릭터 정면이 앞면과 만나는 곳
	FVector Edge = Feet + Forward * (FVector::DotProduct(Feet - Front.ImpactPoint, Normal) / FacingDot);

	// 윗면 높이 (비어 있는 칸의 가운데에서 바로 아래 막힌 칸의 바닥까지)
	const FVector TopStart = Edge - Normal * 3.f + FVector(0.f, 0.f, FreeHeight);
	const FVector TopEnd   = TopStart - FVector(0.f, 0.f, ParkourSliceHeight * 1.5f + 1.f);

	FHitResult Top;

	if (!Sweep(Top, TopStart, TopEnd) || Top.bStartPenetrating)	return false;
	if (Top.ImpactNormal.Z < MoveComp->GetWalkableFloorZ())		return false;

	Edge.Z = Top.ImpactPoint.Z;

	const float Height = static_cast<float>(Edge.Z - Feet.Z);

	if (Height > MaxClimbHeight) return false;

	// 계단
	const FVector StepStart = Edge + Normal * 5.f;

	FHitResult Step;

	if (Sweep(Step, StepStart, StepStart - FVector(0.f, 0.f, MoveComp->MaxStepHeight))) return false;

	OutTarget.LedgeLocation = Edge;
	OutTarget.WallNormal	= Normal;
	OutTarget.Height		= Height;

	return true;
}

/**
 * 동작 종류와 끝나는 자리
 *	- 두께: 건너편에서 캐릭터 쪽으로 선을 쏘아 뒷면을 찾음 (MaxHurdleDepth 안에 없으면 두꺼운 것)
 *	- 지나갈 공간: 앉은 크기의 캡슐로 "앞에서 턱 위로 -> 턱을 지나 안쪽(두꺼움) 또는 건너편(얇음)으로" 쓸어 봄 (창문, 천장, 뒤의 벽)
 *	- 두꺼움: 안쪽에 섬 / 얇고 낮음: 넘어서 건너편 바닥에, 바닥이 없으면 낙하 / 얇고 높음: 올라간 뒤 건너편으로 낙하
 *	- 끝나는 자리에 선 캡슐이 안 들어가면 앉은 채로 끝냄, 앉은 캡슐도 안 들어가면 하지 않음
 */
bool UTPSCharacterParkourComponent::FindLanding(const FVector& Feet, FTPSParkourTarget& OutTarget) const
{
	const ATPSCharacterBase*		   Character		= GetOwnerCharacter();
	const UCharacterMovementComponent* MoveComp			= Character->GetCharacterMovement();
	const FVector					   Normal			= OutTarget.WallNormal;
	const FVector					   Ledge			= OutTarget.LedgeLocation;
	const float						   Radius			= Character->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float						   CrouchHalfHeight = MoveComp->GetCrouchedHalfHeight();
	const FCollisionShape			   Body				= FCollisionShape::MakeCapsule(Radius, CrouchHalfHeight);

	// 두께 (윗면에서 3cm 아래)
	const float	  DepthRange = MaxHurdleDepth + 1.f;
	const FVector DepthEnd	 = Ledge - FVector(0.f, 0.f, 3.f);

	FHitResult Back;
	const bool bThin = Sweep(Back, DepthEnd - Normal * DepthRange, DepthEnd) && !Back.bStartPenetrating;

	OutTarget.Depth = bThin ? DepthRange - Back.Distance : DepthRange;

	// 지나갈 공간
	const float	  BodyHeight = CrouchHalfHeight + 2.f;
	const FVector Above		 = Ledge + Normal * (Radius + 5.f) + FVector(0.f, 0.f, BodyHeight);
	const FVector Below		 = FVector(Above.X, Above.Y, Feet.Z + MoveComp->MaxStepHeight + BodyHeight);
	const FVector Beyond	 = Ledge - Normal * (bThin ? OutTarget.Depth + Radius + 5.f : Radius + 10.f) + FVector(0.f, 0.f, BodyHeight);

	FHitResult Hit;

	if (Sweep(Hit, Below, Above, Body))	 return false;
	if (Sweep(Hit, Above, Beyond, Body)) return false;

	// 동작 종류
	const bool bHurdle = bThin && OutTarget.Height <= MaxHurdleHeight;

	OutTarget.Type = bHurdle ? ETPSParkourType::Hurdle : OutTarget.Height <= MaxMantleHeight ? ETPSParkourType::Mantle : ETPSParkourType::Climb;

	// 끝나는 자리의 바닥
	FHitResult Floor;

	if (bThin)
	{
		const FVector LowestFloor = FVector(Beyond.X, Beyond.Y, Feet.Z - MoveComp->MaxStepHeight + CrouchHalfHeight);

		OutTarget.bDropAtEnd   = !bHurdle || !Sweep(Floor, Beyond, LowestFloor, Body) || Floor.ImpactNormal.Z < MoveComp->GetWalkableFloorZ();
		OutTarget.LandLocation = OutTarget.bDropAtEnd ? FVector(Beyond.X, Beyond.Y, Ledge.Z) : Floor.Location - FVector(0.f, 0.f, CrouchHalfHeight);
	}
	else
	{
		const FVector LowestFloor = FVector(Beyond.X, Beyond.Y, Ledge.Z - MoveComp->MaxStepHeight);

		if (!Sweep(Floor, Beyond, LowestFloor) || Floor.ImpactNormal.Z < MoveComp->GetWalkableFloorZ()) return false;

		OutTarget.LandLocation = Floor.ImpactPoint;
	}

	if (OutTarget.bDropAtEnd) return true;

	// 선 자세 -> 앉은 자세
	OutTarget.bCrouchAtEnd = !FitsAt(OutTarget.LandLocation, Floor.ImpactNormal, GetStandHalfHeight());

	return !OutTarget.bCrouchAtEnd || FitsAt(OutTarget.LandLocation, Floor.ImpactNormal, CrouchHalfHeight);
}


//======================================================================
// 충돌 검사 (캡슐의 충돌 채널·응답을 그대로 씀 -> 캐릭터를 실제로 막는 것만 잡힘)
//======================================================================

// 'SweepSingleByChannel'	: 도형을 시작점에서 끝점까지 밀어 처음 막히는 곳을 찾음 (크기가 없는 도형이면 엔진이 선으로 검사)
bool UTPSCharacterParkourComponent::Sweep(FHitResult& OutHit, const FVector& Start, const FVector& End, const FCollisionShape& Shape, const FQuat& Rotation) const
{
	const UCapsuleComponent* Capsule = GetOwnerCharacter()->GetCapsuleComponent();

	FCollisionQueryParams	 QueryParams(SCENE_QUERY_STAT(TPSParkour), false, GetOwner());
	FCollisionResponseParams ResponseParams;

	Capsule->InitSweepCollisionParams(QueryParams, ResponseParams);

	return GetWorld()->SweepSingleByChannel(OutHit, Start, End, Rotation, Capsule->GetCollisionObjectType(), Shape, QueryParams, ResponseParams);
}

/**
 * 캡슐이 들어갈 자리
 *	- 경사에서는 캡슐 아래의 둥근 부분이 닿으므로, 바닥 기울기만큼 띄워서 검사 (평지 2cm)
 */
bool UTPSCharacterParkourComponent::FitsAt(const FVector& Floor, const FVector& FloorNormal, float HalfHeight) const
{
	const UCapsuleComponent* Capsule = GetOwnerCharacter()->GetCapsuleComponent();
	const float				 Radius  = Capsule->GetScaledCapsuleRadius();
	const double			 Gap	 = Radius * (1.0 / FMath::Max(FloorNormal.Z, 0.1) - 1.0) + 2.0;

	FCollisionQueryParams	 QueryParams(SCENE_QUERY_STAT(TPSParkour), false, GetOwner());
	FCollisionResponseParams ResponseParams;

	Capsule->InitSweepCollisionParams(QueryParams, ResponseParams);

	return !GetWorld()->OverlapBlockingTestByChannel(
		Floor + FVector(0.0, 0.0, HalfHeight + Gap),
		FQuat::Identity,
		Capsule->GetCollisionObjectType(),
		FCollisionShape::MakeCapsule(Radius, HalfHeight),
		QueryParams,
		ResponseParams);
}

float UTPSCharacterParkourComponent::GetStandHalfHeight() const
{
	return GetDefault<ACharacter>(GetOwner()->GetClass())->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
}


//======================================================================
// 확인용 표시
//======================================================================

/**
 * 지금 할 수 있는 파쿠르 표시 (값만 보여 줌)
 *	- 화면 글자: 동작 이름, 높이, 두께 (RUN = 달려와서, CROUCH = 앉아서 끝남, DROP = 넘은 뒤 낙하)
 *	- 초록 선 = 턱, 흰 캡슐 = 끝나는 자리, 주황 캡슐과 화살표 = 떨어지기 시작하는 자리
 */
void UTPSCharacterParkourComponent::DrawDebug() const
{
	if (CVarParkourDebug.GetValueOnGameThread() == 0 || !GEngine) return;

	constexpr uint64 MessageKey = 7100;

	FTPSParkourTarget Target;

	if (!FindParkour(Target))
	{
		GEngine->AddOnScreenDebugMessage(MessageKey, 0.f, FColor::Silver, TEXT("PARKOUR  -"));

		return;
	}

	const TCHAR* Name = Target.Type == ETPSParkourType::Hurdle ? TEXT("HURDLE") : Target.Type == ETPSParkourType::Mantle ? TEXT("MANTLE") : TEXT("CLIMB");

	GEngine->AddOnScreenDebugMessage(MessageKey, 0.f, FColor::Green,
		FString::Printf(TEXT("PARKOUR  %s%s  Height %.0f  Depth %s%.0f%s%s"),
			Name,
			Target.bRunning ? TEXT(" RUN") : TEXT(""),
			Target.Height,
			Target.Depth > MaxHurdleDepth ? TEXT("over ") : TEXT(""),
			FMath::Min(Target.Depth, MaxHurdleDepth),
			Target.bCrouchAtEnd ? TEXT("  CROUCH") : TEXT(""),
			Target.bDropAtEnd ? TEXT("  DROP") : TEXT("")));

	const UWorld*  World	  = GetWorld();
	const FVector  Side		  = FVector::CrossProduct(FVector::UpVector, Target.WallNormal) * 30.f;
	const float	   Radius	  = GetOwnerCharacter()->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float	   HalfHeight = Target.bCrouchAtEnd ? GetOwnerCharacter()->GetCharacterMovement()->GetCrouchedHalfHeight() : GetStandHalfHeight();
	const FVector  LandCenter = Target.LandLocation + FVector(0.f, 0.f, HalfHeight + 2.f);
	const FColor   LandColor  = Target.bDropAtEnd ? FColor::Orange : FColor::White;

	DrawDebugLine(World, Target.LedgeLocation - Side, Target.LedgeLocation + Side, FColor::Green, false, -1.f, 0, 3.f);
	DrawDebugCapsule(World, LandCenter, HalfHeight, Radius, FQuat::Identity, LandColor);

	if (Target.bDropAtEnd) DrawDebugDirectionalArrow(World, Target.LandLocation, Target.LandLocation - FVector(0.f, 0.f, 60.f), 30.f, LandColor, false, -1.f, 0, 2.f);
}

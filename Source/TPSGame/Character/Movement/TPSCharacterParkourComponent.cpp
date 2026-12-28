// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Movement/TPSCharacterParkourComponent.h"
#include "Animation/AnimSequence.h"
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

// 클립의 루트 위치 (Y = 앞으로 간 거리, Z = 높이)
static FVector GetClipRoot(const FTPSParkourClip& Clip, float Time)
{
	return Clip.Animation->ExtractRootTrackTransform(FAnimExtractContext(static_cast<double>(Time)), nullptr).GetTranslation();
}

// 시작한 자리·방향과 클립의 차이를 없앤 정도 (0 = 시작한 그대로, 1 = AlignTime부터 클립에 맞음)
static float GetAlignAlpha(const FTPSParkourClip& Clip, const FTPSParkourTarget& Target, float Time)
{
	return FMath::Clamp((Time - Target.StartTime) / (Clip.AlignTime - Target.StartTime), 0.f, 1.f);
}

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

	for (float Bottom = MoveComp->MaxStepHeight; Bottom < MaxLowHeight + ParkourSliceHeight; Bottom += ParkourSliceHeight)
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

		Target.StartLocation = Feet;
		Target.StartYaw		 = static_cast<float>(Character->GetActorRotation().Yaw);
		Target.bRunning		 = bRunning;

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

	if (Height > MaxLowHeight) return false;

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
 *	- 두꺼움: 안쪽에 섬 / 얇음: 넘어서 건너편 바닥에, 바닥이 턱에서 MaxLandDepth 안에 없으면 내려오는 도중에 끝내고 낙하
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

	// 동작 종류와 클립
	OutTarget.Type = bThin ? ETPSParkourType::Hurdle : ETPSParkourType::Mantle;

	const FTPSParkourClip* Clip = GetClip(OutTarget);

	if (!Clip) return false;

	OutTarget.StartTime = Clip->StartTime;
	OutTarget.EndTime   = Clip->EndTime;

	// 턱에서 끝나는 자리까지의 거리: 클립이 나아가는 거리, 막혀 있으면 막히는 곳까지 줄임 (MinDistance: 몸이 턱에서 벗어나는 최소 거리)
	const FVector Edge		   = GetClipRoot(*Clip, Clip->LedgeTime);
	const float	  ClipDistance = static_cast<float>(GetClipRoot(*Clip, Clip->EndTime).Y - Edge.Y);
	const float	  MinDistance  = bThin ? OutTarget.Depth + Radius + 5.f : Radius + 10.f;
	float		  Distance	   = FMath::Max(ClipDistance, bThin ? MinDistance + Radius : MinDistance);

	// 지나갈 공간
	const FVector BodyOffset = FVector(0.f, 0.f, CrouchHalfHeight + 2.f);
	const FVector Above		 = Ledge + Normal * (Radius + 5.f) + BodyOffset;
	const FVector Below		 = FVector(Above.X, Above.Y, Feet.Z + MoveComp->MaxStepHeight + BodyOffset.Z);

	FHitResult Hit;

	if (Sweep(Hit, Below, Above, Body)) return false;

	if (Sweep(Hit, Above, Ledge - Normal * Distance + BodyOffset, Body))
	{
		Distance = static_cast<float>(FVector::DotProduct(Ledge - Hit.Location, Normal)) - 1.f;

		if (Distance < MinDistance) return false;
	}

	FVector Beyond = Ledge - Normal * Distance + BodyOffset;

	// 끝나는 자리의 바닥
	FHitResult Floor;

	if (bThin)
	{
		constexpr float MaxLandDepth = 150.f;
		const FVector   LowestFloor  = FVector(Beyond.X, Beyond.Y, Ledge.Z - MaxLandDepth + CrouchHalfHeight);

		// 디딜 바닥이 없음: 몸이 턱을 벗어나 내려오는 도중에 끝내고 떨어짐
		if (!Sweep(Floor, Beyond, LowestFloor, Body) || Floor.ImpactNormal.Z < MoveComp->GetWalkableFloorZ())
		{
			OutTarget.bDropAtEnd = true;
			OutTarget.EndTime	 = FindDropTime(*Clip);

			const FVector End = GetClipRoot(*Clip, OutTarget.EndTime);

			OutTarget.LandLocation = Ledge - Normal * FMath::Clamp(static_cast<float>(End.Y - Edge.Y), MinDistance, Distance) + FVector(0.0, 0.0, End.Z - Edge.Z);

			return true;
		}

		OutTarget.LandLocation = FVector(Beyond.X, Beyond.Y, Floor.Location.Z - CrouchHalfHeight);
	}
	else
	{
		// 윗면이 클립이 나아가는 거리보다 짧으면, 설 수 있는 곳까지 조금씩 당김
		while (!Sweep(Floor, Beyond, FVector(Beyond.X, Beyond.Y, Ledge.Z - MoveComp->MaxStepHeight))
			|| Floor.ImpactNormal.Z < MoveComp->GetWalkableFloorZ()
			|| !FitsAt(Floor.ImpactPoint, Floor.ImpactNormal, CrouchHalfHeight))
		{
			if (Distance <= MinDistance) return false;

			Distance = FMath::Max(Distance - 20.f, MinDistance);
			Beyond   = Ledge - Normal * Distance + BodyOffset;
		}

		OutTarget.LandLocation = Floor.ImpactPoint;
	}

	// 선 자세 -> 앉은 자세
	OutTarget.bCrouchAtEnd = !FitsAt(OutTarget.LandLocation, Floor.ImpactNormal, GetStandHalfHeight());

	return !OutTarget.bCrouchAtEnd || FitsAt(OutTarget.LandLocation, Floor.ImpactNormal, CrouchHalfHeight);
}


//======================================================================
// 클립과 이동 경로
//======================================================================

const FTPSParkourClip* UTPSCharacterParkourComponent::GetClip(const FTPSParkourTarget& Target) const
{
	const FTPSParkourClip* Clip = nullptr;

	if		(Target.Type == ETPSParkourType::Hurdle) Clip = Target.bRunning ? &HurdleRun : &HurdleWalk;
	else if (Target.Type == ETPSParkourType::Mantle) Clip = Target.bRunning ? &MantleRun : &MantleWalk;

	return Clip && Clip->Animation ? Clip : nullptr;
}

/**
 * 넘은 뒤 떨어질 때 클립을 끝낼 위치
 *	- 턱을 넘어 절반쯤 내려온 순간 (가장 빠르게 내려오는 때라 낙하로 끊김 없이 이어짐, 더 뒤는 클립이 착지하느라 느려짐)
 */
float UTPSCharacterParkourComponent::FindDropTime(const FTPSParkourClip& Clip) const
{
	constexpr float TimeStep   = 0.01f;
	const double	HalfHeight = GetClipRoot(Clip, Clip.LedgeTime).Z * 0.5;
	float			Time	   = Clip.LedgeTime;

	while (Time < Clip.EndTime && GetClipRoot(Clip, Time).Z > HalfHeight) Time += TimeStep;

	return FMath::Min(Time, Clip.EndTime);
}

/**
 * 클립 시간 Time일 때의 발 위치
 *	- 턱을 지나기 전: 거리는 클립 그대로, 높이는 실제 턱 높이에 맞춘 비율
 *	  클립보다 가까이 있으면 제자리에서 준비하다가, 클립이 지금 자리를 지나는 순간부터 함께 나아감 (몸이 벽 안으로 먼저 들어가지 않게)
 *	  클립보다 멀리 있는 거리와 좌우 차이는 AlignTime까지 고르게 없앰 -> 비스듬히 시작해도 장애물 정면으로 넘음
 *	- 턱을 지난 뒤: 턱에서 끝나는 자리까지, 클립에서 나아간 비율만큼
 *	  높이는 넘기면 클립이 내려오는 모양 그대로, 올라서기면 나아간 비율대로 (윗면이 기울어 있어도 맞게)
 */
FVector UTPSCharacterParkourComponent::GetFeetAt(const FTPSParkourTarget& Target, float Time) const
{
	const FTPSParkourClip* Clip = GetClip(Target);

	if (!Clip) return Target.StartLocation;

	const FVector FloorGap = FVector(0.f, 0.f, 2.f);	// 걷는 캡슐이 바닥에서 떠 있는 높이
	const FVector Ledge    = Target.LedgeLocation + FloorGap;
	const FVector Land	   = Target.LandLocation + FloorGap;
	const FVector Edge	   = GetClipRoot(*Clip, Clip->LedgeTime);
	const FVector Root	   = GetClipRoot(*Clip, Time);

	if (Time < Clip->LedgeTime)
	{
		const FVector ToStart		= Target.StartLocation - Ledge;
		const double  StartDistance = FVector::DotProduct(ToStart, Target.WallNormal);
		const double  FarDistance	= FMath::Max(StartDistance - (Edge.Y - GetClipRoot(*Clip, Target.StartTime).Y), 0.0);
		const double  OffsetScale	= 1.0 - GetAlignAlpha(*Clip, Target, Time);
		const double  Distance		= FMath::Min(Edge.Y - Root.Y, StartDistance) + FarDistance * OffsetScale;

		FVector Feet = Ledge + Target.WallNormal * Distance + (ToStart - Target.WallNormal * StartDistance) * OffsetScale;

		Feet.Z = FMath::Lerp(Target.StartLocation.Z, Ledge.Z, FMath::Clamp(Root.Z / FMath::Max(Edge.Z, 1.0), 0.0, 1.0));

		return Feet;
	}

	const FVector End		 = GetClipRoot(*Clip, Target.EndTime);
	const double  Progress   = FMath::Clamp((Root.Y - Edge.Y) / FMath::Max(End.Y - Edge.Y, 1.0), 0.0, 1.0);
	const double  HeightLeft = Target.Type == ETPSParkourType::Hurdle ? FMath::Clamp((Root.Z - End.Z) / FMath::Max(Edge.Z - End.Z, 1.0), 0.0, 1.0) : 1.0 - Progress;

	FVector Feet = FMath::Lerp(Ledge, Land, Progress);

	Feet.Z = FMath::Lerp(Land.Z, Ledge.Z, HeightLeft);

	return Feet;
}

/**
 * 클립 시간 Time일 때의 몸 방향
 *	- 턱을 지나기 전: 시작한 방향 -> 장애물 정면 (AlignTime까지)
 *	- 턱을 지난 뒤: 장애물 정면 -> 카메라 방향 (끝나는 순간 몸이 카메라 쪽으로 튀지 않게)
 */
FRotator UTPSCharacterParkourComponent::GetRotationAt(const FTPSParkourTarget& Target, float Time, float ViewYaw) const
{
	const FTPSParkourClip* Clip = GetClip(Target);
	const FRotator		   View = FRotator(0.f, ViewYaw, 0.f);

	if (!Clip) return View;

	const FRotator Wall = (-Target.WallNormal).Rotation();

	if (Time < Clip->LedgeTime) return FMath::Lerp(FRotator(0.f, Target.StartYaw, 0.f), Wall, GetAlignAlpha(*Clip, Target, Time));

	return FMath::Lerp(Wall, View, FMath::Clamp((Time - Clip->LedgeTime) / (Target.EndTime - Clip->LedgeTime), 0.f, 1.f));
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

	const TCHAR* Name = Target.Type == ETPSParkourType::Hurdle ? TEXT("HURDLE") : TEXT("MANTLE");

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

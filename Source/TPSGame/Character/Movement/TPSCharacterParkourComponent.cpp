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

// 시작한 자리·방향과 클립의 차이를 없앤 정도 (0 = 시작한 그대로, 1 = 턱에서 클립에 맞음)
static float GetAlignAlpha(const FTPSParkourClip& Clip, const FTPSParkourTarget& Target, float Time)
{
	return FMath::Clamp((Time - Target.StartTime) / (Clip.LedgeTime - Target.StartTime), 0.f, 1.f);
}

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
 *	- 앞면: 걸어 올라갈 수 없는 높이부터 최대 높이까지를 한 번에 앞으로 밀어 봄, 거의 수직이고 캐릭터가 마주 보고 있어야 함
 *	- 윗면: 앞면의 바로 안쪽을 최대 높이에서 아래로 재어 턱의 높이를 정함 (더 높은 벽은 재기 시작한 곳이 막혀 있어 제외됨)
 *	- 앞면 바로 앞에서 걸어 올라갈 수 있는 높이(MaxStepHeight) 안에 디딜 곳이 있으면 계단으로 보고 하지 않음
 *	- 캐릭터·움직이는 물체는 제외
 */
bool UTPSCharacterParkourComponent::FindParkour(FTPSParkourTarget& OutTarget) const
{
	OutTarget = FTPSParkourTarget();

	const ATPSCharacterBase*		   Character = GetOwnerCharacter();
	const UCharacterMovementComponent* MoveComp  = Character ? Character->GetCharacterMovement() : nullptr;

	if (!MoveComp || !MoveComp->IsMovingOnGround()) return false;

	const bool	  bRunning	= Character->GetVelocity().Size2D() >= RunMinSpeed;
	const FVector Feet		= Character->GetActorLocation() - FVector(0.f, 0.f, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const FVector Forward	= Character->GetActorForwardVector().GetSafeNormal2D();
	const float	  HalfRange = (MaxLowHeight - MoveComp->MaxStepHeight) * 0.5f;

	// 앞면
	const FVector FrontStart = Feet + FVector(0.f, 0.f, MoveComp->MaxStepHeight + HalfRange);
	const FVector FrontEnd	 = FrontStart + Forward * (bRunning ? RunReach : WalkReach);

	FHitResult Front;

	if (!Sweep(Front, FrontStart, FrontEnd, FCollisionShape::MakeBox(FVector(1.f, 10.f, HalfRange)), Forward.ToOrientationQuat()) || Front.bStartPenetrating) return false;

	const UPrimitiveComponent* Obstacle = Front.GetComponent();

	if (!Obstacle || Cast<APawn>(Front.GetActor()))											 return false;
	if (Obstacle->IsSimulatingPhysics() || !Obstacle->GetComponentVelocity().IsNearlyZero()) return false;

	// 앞면의 기울기 (0.34 = 수직에서 약 20도)와 마주 보는 각도
	const FVector Normal	= Front.ImpactNormal.GetSafeNormal2D();
	const double  FacingDot = FVector::DotProduct(Forward, -Normal);

	if (FMath::Abs(Front.ImpactNormal.Z) > 0.34)						 return false;
	if (FacingDot < FMath::Cos(FMath::DegreesToRadians(MaxFacingAngle))) return false;

	// 윗면 (캐릭터 정면이 앞면과 만나는 곳에서 3cm 안쪽)
	FVector Edge = Feet + Forward * (FVector::DotProduct(Feet - Front.ImpactPoint, Normal) / FacingDot);

	const FVector TopStart = Edge - Normal * 3.f + FVector(0.f, 0.f, MaxLowHeight);
	const FVector TopEnd   = Edge - Normal * 3.f + FVector(0.f, 0.f, MoveComp->MaxStepHeight);

	FHitResult Hit;

	if (!Sweep(Hit, TopStart, TopEnd) || Hit.bStartPenetrating || Hit.ImpactNormal.Z < MoveComp->GetWalkableFloorZ()) return false;

	Edge.Z = Hit.ImpactPoint.Z;

	// 계단
	const FVector StepStart = Edge + Normal * 5.f;

	if (Sweep(Hit, StepStart, StepStart - FVector(0.f, 0.f, MoveComp->MaxStepHeight))) return false;

	FTPSParkourTarget Target;

	Target.StartLocation = Feet;
	Target.StartYaw		 = static_cast<float>(Character->GetActorRotation().Yaw);
	Target.LedgeLocation = Edge;
	Target.WallNormal	 = Normal;
	Target.bRunning		 = bRunning;

	if (!FindLanding(Target)) return false;

	OutTarget = Target;

	return true;
}

/**
 * 동작 종류와 끝나는 자리
 *	- 두께: 건너편에서 캐릭터 쪽으로 선을 쏘아 뒷면을 찾음 (MaxHurdleDepth 안에 없으면 두꺼운 것)
 *	- 지나갈 공간: 앉은 크기의 캡슐로 턱 앞에서 안쪽(두꺼움) 또는 건너편(얇음)으로 쓸어 봄 (창문, 천장, 뒤의 벽)
 *	- 두꺼움: 안쪽에 섬 / 얇음: 넘어서 건너편 바닥에, 바닥이 턱에서 MaxLandDepth 안에 없으면 내려오는 도중에 끝내고 낙하
 *	- 끝나는 자리에 선 캡슐이 안 들어가면 하지 않음
 */
bool UTPSCharacterParkourComponent::FindLanding(FTPSParkourTarget& OutTarget) const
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
	OutTarget.PlayRate  = (Clip->EndTime - Clip->StartTime) / (OutTarget.bRunning ? RunDuration : WalkDuration);

	// 턱에서 끝나는 자리까지의 거리: 클립이 나아가는 거리, 막혀 있으면 막히는 곳까지 줄임 (MinDistance: 몸이 턱에서 벗어나는 최소 거리)
	const FVector Edge		   = GetClipRoot(*Clip, Clip->LedgeTime);
	const float	  ClipDistance = static_cast<float>(GetClipRoot(*Clip, Clip->EndTime).Y - Edge.Y);
	const float	  MinDistance  = bThin ? OutTarget.Depth + Radius + 5.f : Radius + 10.f;
	float		  Distance	   = FMath::Max(ClipDistance, bThin ? MinDistance + Radius : MinDistance);

	// 지나갈 공간
	const FVector BodyOffset = FVector(0.f, 0.f, CrouchHalfHeight + 2.f);
	const FVector Above		 = Ledge + Normal * (Radius + 5.f) + BodyOffset;

	FHitResult Hit;

	if (Sweep(Hit, Above, Ledge - Normal * Distance + BodyOffset, Body))
	{
		Distance = static_cast<float>(FVector::DotProduct(Ledge - Hit.Location, Normal)) - 1.f;

		if (Distance < MinDistance) return false;
	}

	// 끝나는 자리의 바닥
	FHitResult Floor;

	if (bThin)
	{
		constexpr float MaxLandDepth = 150.f;

		const FVector Beyond	  = Ledge - Normal * Distance + BodyOffset;
		const FVector LowestFloor = FVector(Beyond.X, Beyond.Y, Ledge.Z - MaxLandDepth + CrouchHalfHeight);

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

		return FitsStanding(OutTarget.LandLocation, Floor.ImpactNormal);
	}

	auto CanStandOnTop = [&](float TopDistance)
		{
			const FVector TopStart = Ledge - Normal * TopDistance + BodyOffset;
			const FVector TopEnd   = FVector(TopStart.X, TopStart.Y, Ledge.Z - MoveComp->MaxStepHeight);

			return Sweep(Floor, TopStart, TopEnd) && Floor.ImpactNormal.Z >= MoveComp->GetWalkableFloorZ() && FitsStanding(Floor.ImpactPoint, Floor.ImpactNormal);
		};

	// 윗면이 클립이 나아가는 거리보다 짧으면 턱 바로 안쪽에 섬
	if (!CanStandOnTop(Distance) && !CanStandOnTop(MinDistance)) return false;

	OutTarget.LandLocation = Floor.ImpactPoint;

	return true;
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
 *	  클립보다 멀리 있는 거리와 좌우 차이는 턱까지 고르게 없앰 -> 비스듬히 시작해도 장애물 정면으로 넘음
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
 *	- 턱을 지나기 전: 시작한 방향 -> 장애물 정면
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
 * 선 캡슐이 들어갈 자리
 *	- 경사에서는 캡슐 아래의 둥근 부분이 닿으므로, 바닥 기울기만큼 띄워서 검사 (평지 2cm)
 */
bool UTPSCharacterParkourComponent::FitsStanding(const FVector& Floor, const FVector& FloorNormal) const
{
	const float	  Radius	 = GetOwnerCharacter()->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float	  HalfHeight = GetStandHalfHeight();
	const double  Gap		 = Radius * (1.0 / FMath::Max(FloorNormal.Z, 0.1) - 1.0) + 2.0;
	const FVector Center	 = Floor + FVector(0.0, 0.0, HalfHeight + Gap);

	FHitResult Hit;

	return !Sweep(Hit, Center, Center + FVector(0.0, 0.0, 1.0), FCollisionShape::MakeCapsule(Radius, HalfHeight));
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
 *	- 화면 글자: 동작 이름, 높이, 두께 (RUN = 달려와서, DROP = 넘은 뒤 낙하)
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
		FString::Printf(TEXT("PARKOUR  %s%s  Height %.0f  Depth %s%.0f%s"),
			Name,
			Target.bRunning ? TEXT(" RUN") : TEXT(""),
			Target.LedgeLocation.Z - Target.StartLocation.Z,
			Target.Depth > MaxHurdleDepth ? TEXT("over ") : TEXT(""),
			FMath::Min(Target.Depth, MaxHurdleDepth),
			Target.bDropAtEnd ? TEXT("  DROP") : TEXT("")));

	const UWorld*  World	  = GetWorld();
	const FVector  Side		  = FVector::CrossProduct(FVector::UpVector, Target.WallNormal) * 30.f;
	const float	   Radius	  = GetOwnerCharacter()->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float	   HalfHeight = GetStandHalfHeight();
	const FVector  LandCenter = Target.LandLocation + FVector(0.f, 0.f, HalfHeight + 2.f);
	const FColor   LandColor  = Target.bDropAtEnd ? FColor::Orange : FColor::White;

	DrawDebugLine(World, Target.LedgeLocation - Side, Target.LedgeLocation + Side, FColor::Green, false, -1.f, 0, 3.f);
	DrawDebugCapsule(World, LandCenter, HalfHeight, Radius, FQuat::Identity, LandColor);

	if (Target.bDropAtEnd) DrawDebugDirectionalArrow(World, Target.LandLocation, Target.LandLocation - FVector(0.f, 0.f, 60.f), 30.f, LandColor, false, -1.f, 0, 2.f);
}

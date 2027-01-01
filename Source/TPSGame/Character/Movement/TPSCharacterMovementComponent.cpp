// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/Movement/TPSCharacterMovementComponent.h"
#include "Character/Movement/TPSCharacterMoveStateComponent.h"
#include "Character/Player/TPSPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Net/UnrealNetwork.h"

//======================================================================
// 이동 예측용 저장 (이동 하나마다 슬라이딩 의사·남은 시간·시작 속도를 함께 기억)
//======================================================================

/**
 * 저장된 이동 하나
 *	- SetMoveFor		: 이동하기 전의 상태를 저장
 *	- PrepMoveFor		: 서버와 달라 다시 계산할 때, 그 이동 직전의 상태로 되돌림
 *	- GetCompressedFlags: 슬라이딩 의사를 엔진이 비워 둔 칸(FLAG_Custom_0)에 실어 서버로 보냄
 *	- CanCombineWith	: 슬라이딩 중에는 이동을 합치지 않음 (합치면 남은 시간을 두 번 줄이게 됨)
 */
class FSavedMove_TPSCharacter : public FSavedMove_Character
{
	using Super = FSavedMove_Character;

public:
	virtual void Clear() override
	{
		Super::Clear();

		bWantsToSlide	   = false;
		SlideTimeRemaining = 0.f;
		SlideStartVelocity = FVector::ForwardVector;

		bWantsToParkour = false;
		bParkouring	    = false;
		Parkour		    = FTPSParkourTarget();
		ParkourTime		= 0.f;
	}

	virtual void SetMoveFor(ACharacter* C, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData) override
	{
		Super::SetMoveFor(C, InDeltaTime, NewAccel, ClientData);

		const UTPSCharacterMovementComponent* MoveComp = C->GetCharacterMovement<UTPSCharacterMovementComponent>();

		bWantsToSlide	   = MoveComp->bWantsToSlide;
		SlideTimeRemaining = MoveComp->SlideTimeRemaining;
		SlideStartVelocity = MoveComp->SlideStartVelocity;

		bWantsToParkour = MoveComp->bWantsToParkour;
		bParkouring		= MoveComp->IsParkouring();
		Parkour			= MoveComp->Parkour;
		ParkourTime		= MoveComp->ParkourTime;
	}

	virtual void PrepMoveFor(ACharacter* C) override
	{
		Super::PrepMoveFor(C);

		UTPSCharacterMovementComponent* MoveComp = C->GetCharacterMovement<UTPSCharacterMovementComponent>();

		MoveComp->SlideTimeRemaining = SlideTimeRemaining;
		MoveComp->SlideStartVelocity = SlideStartVelocity;

		MoveComp->Parkour	  = Parkour;
		MoveComp->ParkourTime = ParkourTime;

		// 요청한 이동은 그때의 몸 방향으로 다시 판정 (지금은 이미 장애물 쪽으로 돌아가 있음)
		if (bWantsToParkour) C->SetActorRotation(StartRotation);
	}

	// 의사를 엔진이 비워 둔 칸에 실음 (슬라이딩 0, 파쿠르 1)
	virtual uint8 GetCompressedFlags() const override
	{
		uint8 Flags = Super::GetCompressedFlags();

		if (bWantsToSlide)	 Flags |= FLAG_Custom_0;
		if (bWantsToParkour) Flags |= FLAG_Custom_1;

		return Flags;
	}

	// 파쿠르 중에도 이동을 합치지 않음 (합치면 클립 시간을 두 번 셈)
	virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* InCharacter, float MaxDelta) const override
	{
		return !bWantsToSlide && !bParkouring && Super::CanCombineWith(NewMove, InCharacter, MaxDelta);
	}

private:
	bool	bWantsToSlide	   = false;
	float	SlideTimeRemaining = 0.f;
	FVector SlideStartVelocity = FVector::ForwardVector;

	bool			  bWantsToParkour = false;
	bool			  bParkouring	  = false;
	FTPSParkourTarget Parkour;
	float			  ParkourTime	  = 0.f;
};

/**
 * 저장된 이동 목록 (새 이동을 위의 종류로 만듦)
 */
class FNetworkPredictionData_Client_TPSCharacter : public FNetworkPredictionData_Client_Character
{
public:
	explicit FNetworkPredictionData_Client_TPSCharacter(const UCharacterMovementComponent& ClientMovement)
		: FNetworkPredictionData_Client_Character(ClientMovement)
	{
	}

	virtual FSavedMovePtr AllocateNewMove() override { return FSavedMovePtr(new FSavedMove_TPSCharacter()); }
};


//======================================================================
// 생성과 엔진 이벤트 (엔진이 부르는 순서)
//======================================================================

UTPSCharacterMovementComponent::UTPSCharacterMovementComponent()
{
	// 슬라이딩 여부를 다른 화면에 복제
	SetIsReplicatedByDefault(true);
}

void UTPSCharacterMovementComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(UTPSCharacterMovementComponent, bReplicatedSliding, COND_SimulatedOnly);	// 본인은 직접 계산하므로 다른 화면에만
	DOREPLIFETIME_CONDITION(UTPSCharacterMovementComponent, Parkour, COND_SimulatedOnly);
}


//======================================================================
// 슬라이딩
//======================================================================

/**
 * 슬라이딩 요청 (이동 상태 컴포넌트가 키 조건을 확인한 뒤 호출)
 *	- 앉기도 함께 요청 -> 같은 이동에서 슬라이딩이 시작되고 캡슐이 낮아짐
 */
void UTPSCharacterMovementComponent::RequestSlide()
{
	bWantsToSlide  = true;
	bWantsToCrouch = true;
}

/**
 * 이동 직전 (본인·서버가 같은 이동에서 실행)
 *	- 의사가 켜져 있으면 시작 검사 후 시작, 시작할 수 없으면 의사를 끔 (앉기 요청은 남아 그냥 앉음)
 *	- 의사가 꺼졌으면 끝 (본인이 먼저 끝냈으면 서버도 따라 끝냄)
 */
void UTPSCharacterMovementComponent::UpdateCharacterStateBeforeMovement(float DeltaSeconds)
{
	const bool bSlidingNow = SlideTimeRemaining > 0.f;

	if		(bSlidingNow && !bWantsToSlide)						EndSlide();
	else if (!bSlidingNow && bWantsToSlide && CanStartSlide())	StartSlide();
	else if (!bSlidingNow)										bWantsToSlide = false;

	Super::UpdateCharacterStateBeforeMovement(DeltaSeconds);

	// 엔진이 앉기를 처리한 뒤에 시작 (앉아 있다가 요청하면 같은 이동에서 일어선 다음 시작함)
	if (bWantsToParkour) StartParkour();
}

/**
 * 시작 검사
 *	- 달린 시간·최소 속도는 키를 누른 쪽(이동 상태 컴포넌트)이 이미 확인함
 *	- 여기서는 서버도 함께 보는 최소한의 조건만: 땅 위 + 시작 속도의 절반 이상
 *	  -> 시작하면 빨라지므로 걷는 속도로는 시작하지 못하게 막음, 키 조건보다 낮아 지연으로 서버의 속도가 조금 달라도 거부되지 않음
 */
bool UTPSCharacterMovementComponent::CanStartSlide() const
{
	constexpr float MinSpeedRatio = 0.5f;

	return IsMovingOnGround() && Velocity.Size2D() >= GetSlideStartSpeed() * MinSpeedRatio;
}

float UTPSCharacterMovementComponent::GetSlideStartSpeed() const
{
	return CastChecked<ATPSPlayerCharacter>(CharacterOwner)->GetMoveStateComponent()->GetSlideStartSpeed();
}

/**
 * 시작: 지금 이동하는 방향 x (달리기 최고 속도 x 배율)
 *	- 캐릭터(캡슐)는 돌리지 않음, 하체를 미끄러지는 방향으로 돌리는 것은 애님 인스턴스 (UpdateRootYawOffset)
 */
void UTPSCharacterMovementComponent::StartSlide()
{
	SlideStartVelocity = Velocity.GetSafeNormal2D() * GetSlideStartSpeed();
	SlideTimeRemaining = SlideDuration;

	if (CharacterOwner->HasAuthority()) bReplicatedSliding = true;
}

void UTPSCharacterMovementComponent::EndSlide()
{
	SlideTimeRemaining = 0.f;
	bWantsToSlide	   = false;

	if (CharacterOwner->HasAuthority()) bReplicatedSliding = false;
}

float UTPSCharacterMovementComponent::GetSlideSpeedAt(float TimeRemaining) const
{
	return FMath::Lerp(SlideEndSpeed, static_cast<float>(SlideStartVelocity.Size2D()), TimeRemaining / SlideDuration);
}

/**
 * 이번 이동의 속도 (땅에서 이동할 때마다 엔진이 호출)
 *	- 슬라이딩: 남은 시간으로 속도를 정함, 방향키(Acceleration)·마찰·감속은 쓰지 않음
 *	- 구간의 가운데 시점 속도를 씀 -> 프레임이 달라도 거리가 같음
 *	- 마지막 구간은 슬라이딩이 끝난 뒤 남는 시간만큼 끝 속도로 채움
 */
void UTPSCharacterMovementComponent::CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration)
{
	if (SlideTimeRemaining <= 0.f || DeltaTime < MIN_TICK_TIME || !IsMovingOnGround())
	{
		Super::CalcVelocity(DeltaTime, Friction, bFluid, BrakingDeceleration);

		return;
	}

	const float SlideTime	 = FMath::Min(DeltaTime, SlideTimeRemaining);
	const float MiddleSpeed  = GetSlideSpeedAt(SlideTimeRemaining - SlideTime * 0.5f);
	const float AverageSpeed = (MiddleSpeed * SlideTime + SlideEndSpeed * (DeltaTime - SlideTime)) / DeltaTime;

	Velocity		   =  SlideStartVelocity.GetSafeNormal2D() * AverageSpeed;
	SlideTimeRemaining -= SlideTime;

	if (SlideTimeRemaining <= UE_KINDA_SMALL_NUMBER) EndSlide();
}

/**
 * 이동 직후: 벽에 막혔는지
 *	- 엔진은 이동이 끝나면 Velocity를 실제로 움직인 거리로 다시 계산함 -> 가야 할 속도의 절반보다 느리면 막힌 것
 *	- 비스듬히 닿으면 벽을 따라 미끄러지므로 계속함
 */
void UTPSCharacterMovementComponent::UpdateCharacterStateAfterMovement(float DeltaSeconds)
{
	Super::UpdateCharacterStateAfterMovement(DeltaSeconds);

	constexpr float BlockedSpeedRatio = 0.5f;

	if (SlideTimeRemaining > 0.f && Velocity.Size2D() < GetSlideSpeedAt(SlideTimeRemaining) * BlockedSpeedRatio) EndSlide();
}

// 땅에서 벗어나면 끝 (낙하: 그 순간의 속도로 떨어지고, 앉은 자세는 이동 상태 컴포넌트의 앉기 의사대로 / 사망: 이동 꺼짐)
void UTPSCharacterMovementComponent::OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);

	if (SlideTimeRemaining > 0.f && !IsMovingOnGround()) EndSlide();
}


//======================================================================
// 모서리 착지
//======================================================================

/**
 * 설 수 있는 거리 밖에 걸쳤을 때 미끄러질지 검사할지
 *	- 엔진은 중심에서 9cm(캡슐 반지름 - PerchRadiusThreshold) 밖에 걸치면 중심 쪽에 디딜 곳을 더 찾고, 없으면 미끄러지게 함
 *	- 착지와 서 있기가 이 검사를 같이 쓰므로, 값을 키우지 않고 올라서는 중일 때만 건너뜀 -> 낭떠러지에서 떨어지는 기준은 그대로
 */
bool UTPSCharacterMovementComponent::ShouldComputePerchResult(const FHitResult& InHit, bool bCheckRadius) const
{
	return Super::ShouldComputePerchResult(InHit, bCheckRadius) && !IsClimbingEdge(InHit);
}

/**
 * 걸친 모서리 위로 올라서는 중인지
 *	- 위로 올라가는 중이면 아님 (점프가 중간에 끊기지 않게)
 *	- 모서리가 EdgeLandingRadius 안에 있고, 그쪽으로 이동 키를 누르고 있어야 함 (벗어나는 중이거나 키를 떼면 엔진 기준대로 떨어짐)
 *	- 모서리 안쪽에 설 자리가 있어야 함 (벽에서 조금 튀어나온 곳에 매달리지 않게)
 *	- 위치와 입력만으로 정함 -> 본인과 서버가 같은 이동에서 같은 결과
 */
bool UTPSCharacterMovementComponent::IsClimbingEdge(const FHitResult& EdgeHit) const
{
	if (Velocity.Z > 0.0 || !IsWalkable(EdgeHit)) return false;

	const FVector ToEdge	= EdgeHit.ImpactPoint - EdgeHit.Location;
	const FVector Direction = ToEdge.GetSafeNormal2D();

	if (ToEdge.Size2D() > EdgeLandingRadius || FVector::DotProduct(Acceleration, Direction) <= 0.0) return false;

	// 올라선 자리: 모서리에서 설 수 있는 거리(9cm)만큼 떨어진 곳, 바닥에 닿지 않게 살짝 띄움
	const FCollisionShape Capsule		= GetPawnCapsuleCollisionShape(SHRINK_None);
	const FVector		  StandFeet		= EdgeHit.ImpactPoint - Direction * GetValidPerchRadius();
	const FVector		  StandLocation = StandFeet + FVector(0.f, 0.f, Capsule.GetCapsuleHalfHeight() + MAX_FLOOR_DIST);

	FCollisionQueryParams	 QueryParams(SCENE_QUERY_STAT(EdgeLanding), false, CharacterOwner);
	FCollisionResponseParams ResponseParams;

	InitCollisionParams(QueryParams, ResponseParams);

	return !GetWorld()->OverlapBlockingTestByChannel(StandLocation, FQuat::Identity, UpdatedComponent->GetCollisionObjectType(), Capsule, QueryParams, ResponseParams);
}


//======================================================================
// 파쿠르
//======================================================================

const UTPSCharacterParkourComponent* UTPSCharacterMovementComponent::GetParkourComponent() const
{
	return CastChecked<ATPSPlayerCharacter>(CharacterOwner)->GetParkourComponent();
}

const FTPSParkourClip* UTPSCharacterMovementComponent::GetParkourClip() const
{
	return GetParkourComponent()->GetClip(Parkour);
}

float UTPSCharacterMovementComponent::GetParkourTime() const
{
	return CharacterOwner->GetLocalRole() == ROLE_SimulatedProxy ? Parkour.StartTime : ParkourTime;
}

/**
 * 파쿠르 요청 (이동 상태 컴포넌트가 점프 키를 처리할 때와, 점프한 뒤 공중에 있는 동안 물어봄)
 *	- 여기서는 할 수 있는지만 확인하고, 실제 시작은 다음 이동에서 서버와 같은 순서로
 */
bool UTPSCharacterMovementComponent::RequestParkour()
{
	FTPSParkourTarget Target;

	bWantsToParkour = GetParkourComponent()->FindParkour(Target);

	return bWantsToParkour;
}

/**
 * 시작 (본인·서버가 같은 이동에서 실행)
 *	- 서버도 직접 판정하므로 본인이 보낸 것은 "지금 하겠다"는 의사뿐 (위치·대상을 믿고 받지 않음)
 */
void UTPSCharacterMovementComponent::StartParkour()
{
	bWantsToParkour = false;

	FTPSParkourTarget Target;

	if (IsCrouching() || !GetParkourComponent()->FindParkour(Target)) return;

	Parkour		= Target;
	ParkourTime = Target.StartTime;

	SetMovementMode(MOVE_Custom);
}

/**
 * 경로를 따라 이동
 *	- 위치를 시간으로 바로 정함 -> 프레임이 달라도 본인과 서버의 경로가 같음
 *	- 충돌 검사 없이 옮김: 지나갈 공간은 시작할 때 이미 확인했고, 턱에 닿는 동작이라 검사하면 걸림
 *	- 발 위치에 캡슐의 절반 높이를 더함
 *	- 끝나면 앞으로 가던 속도를 없앰, 떨어지는 경우에는 내려가던 속도만 남김 (모두 없애면 공중에서 한 번 멈춤)
 *	- 다른 화면: 엔진이 복제된 속도로 위치를 이어 줄 때 불림 -> 속도만큼만 옮김
 */
void UTPSCharacterMovementComponent::PhysCustom(float DeltaTime, int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME) return;

	if (CharacterOwner->GetLocalRole() == ROLE_SimulatedProxy)
	{
		MoveUpdatedComponent(Velocity * DeltaTime, UpdatedComponent->GetComponentQuat(), false);

		return;
	}

	const UTPSCharacterParkourComponent* ParkourComponent = GetParkourComponent();

	// 서버만 파쿠르로 판정한 드문 경우 (본인은 대상을 모름): 떨어지는 상태로 두고 서버의 위치를 따름
	if (Parkour.Type == ETPSParkourType::None)
	{
		SetMovementMode(MOVE_Falling);
		StartNewPhysics(DeltaTime, Iterations);

		return;
	}

	// ParkourTime은 클립 시간이므로, 실제 시간에 재생 배율을 곱해 더함
	const float TimeLeft = FMath::Max((Parkour.EndTime - ParkourTime) / Parkour.PlayRate, 0.f);
	const float Step	 = FMath::Min(DeltaTime, TimeLeft);

	ParkourTime += Step * Parkour.PlayRate;

	// 몸 방향도 여기서 정함 (카메라를 따라 도는 것은 파쿠르 중에 멈춤, 플레이어 캐릭터의 FaceRotation)
	const FVector  NewFeet	   = ParkourComponent->GetFeetAt(Parkour, ParkourTime);
	const FRotator NewRotation = ParkourComponent->GetRotationAt(Parkour, ParkourTime);
	const FVector  NewLocation = NewFeet + FVector(0.f, 0.f, CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const FVector  Delta	   = NewLocation - UpdatedComponent->GetComponentLocation();

	if (Step > UE_KINDA_SMALL_NUMBER) Velocity = Delta / Step;

	MoveUpdatedComponent(Delta, NewRotation, false);

	if (DeltaTime < TimeLeft) return;

	Velocity = FVector(0.0, 0.0, Parkour.bDropAtEnd ? Velocity.Z : 0.0);

	SetMovementMode(Parkour.bDropAtEnd ? MOVE_Falling : MOVE_Walking);
	StartNewPhysics(DeltaTime - Step, Iterations);
}

//======================================================================
// 이동 예측 (본인이 먼저 움직이고 서버가 확인, 다르면 지난 이동을 다시 계산)
//======================================================================

FNetworkPredictionData_Client* UTPSCharacterMovementComponent::GetPredictionData_Client() const
{
	if (!ClientPredictionData)
	{
		UTPSCharacterMovementComponent* MutableThis = const_cast<UTPSCharacterMovementComponent*>(this);

		MutableThis->ClientPredictionData = new FNetworkPredictionData_Client_TPSCharacter(*this);
	}

	return ClientPredictionData;
}

void UTPSCharacterMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
	Super::UpdateFromCompressedFlags(Flags);

	bWantsToSlide   = (Flags & FSavedMove_Character::FLAG_Custom_0) != 0;
	bWantsToParkour = (Flags & FSavedMove_Character::FLAG_Custom_1) != 0;
}

bool UTPSCharacterMovementComponent::ClientUpdatePositionAfterServerUpdate()
{
	const bool bRealWantsToSlide   = bWantsToSlide;
	const bool bRealWantsToParkour = bWantsToParkour;
	const bool bResult			   = Super::ClientUpdatePositionAfterServerUpdate();

	bWantsToSlide	= bRealWantsToSlide;
	bWantsToParkour = bRealWantsToParkour;

	return bResult;
}

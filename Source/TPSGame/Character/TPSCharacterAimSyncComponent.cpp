// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/TPSCharacterAimSyncComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/TPSWeaponAimComponent.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

UTPSCharacterAimSyncComponent::UTPSCharacterAimSyncComponent()
{
	// 갱신은 캐릭터의 Tick이 호출 (컴포넌트 Tick 없음)
	PrimaryComponentTick.bCanEverTick = false;

	// 다른 화면 조준 시점(RepAimView)을 복제
	SetIsReplicatedByDefault(true);
}

void UTPSCharacterAimSyncComponent::BeginPlay()
{
	Super::BeginPlay();

	ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	// 서버: 클라이언트 이동을 처리할 때마다 상태 기록 (사격 검증 되감기)
	if (OwnerCharacter && OwnerCharacter->HasAuthority()) OwnerCharacter->OnCharacterMovementUpdated.AddDynamic(this, &UTPSCharacterAimSyncComponent::HandleServerMovementUpdated);
}

void UTPSCharacterAimSyncComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(UTPSCharacterAimSyncComponent, RepAimView, COND_SkipOwner);	// 쏜 사람 본인은 자기 카메라를 씀
}


//======================================================================
// 서버 사격 검증 기록 (서버)
//======================================================================

/**
 * 서버 사격 검증 상태 (서버의 Tick에서 매 프레임)
 *	- 사격 가능 시작 시각: 사격 불가 -> 가능이 되면 기록 (처음 한 번은 이미 준비된 것으로 봄 -> 쏘는 쪽 준비 시간의 시작값 0과 같음)
 *	- 조준 회전 속도: 지난 프레임과 조준 방향의 각도 차 / 시간, 부드럽게 (클라이언트 회전 정보가 프레임마다 고르게 오지 않음)
 *	- 상태 기록: 조준선(무기의 조준 시점과 같은 기준), 캐릭터 위치, 사격 가능 후 지난 시간, 조준 회전 속도
 *	  (최근 ServerStateHistoryTime초, 원격 플레이어의 발사 요청을 쏜 시각의 상태로 검사)
 */
void UTPSCharacterAimSyncComponent::UpdateServerFireState(float DeltaSeconds)
{
	ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!OwnerCharacter) return;

	const float Now		 = static_cast<float>(GetWorld()->GetTimeSeconds());
	const bool	bCanFire = OwnerCharacter->CanFireNow();

	if (!bServerFireStateInitialized)
	{
		bServerFireStateInitialized = true;
		ServerFireAllowedSince		= -1000.f;
		LastServerAimRotation		= OwnerCharacter->GetBaseAimRotation();
	}
	else if (bCanFire && !bServerCanFire)
	{
		ServerFireAllowedSince = Now;
	}

	bServerCanFire = bCanFire;

	// 조준 회전 속도
	const FRotator AimRotation = OwnerCharacter->GetBaseAimRotation();

	if (DeltaSeconds > 0.f)
	{
		const float Dot		 = FMath::Clamp(static_cast<float>(FVector::DotProduct(AimRotation.Vector(), LastServerAimRotation.Vector())), -1.f, 1.f);
		const float RawSpeed = FMath::RadiansToDegrees(FMath::Acos(Dot)) / DeltaSeconds;

		ServerAimTurnSpeed += (RawSpeed - ServerAimTurnSpeed) * (1.f - FMath::Exp(-10.f * DeltaSeconds));
	}

	LastServerAimRotation = AimRotation;

	// 상태 기록, 오래된 것은 앞에서부터 제거
	if (ATPSWeapon* Weapon = OwnerCharacter->GetWeapon())
	{
		FTPSServerStateSample& Sample = ServerStateHistory.AddDefaulted_GetRef();

		Sample.Time			 = Now;
		Sample.ActorLocation = OwnerCharacter->GetActorLocation();
		Sample.ReadyElapsed  = bCanFire ? Now - ServerFireAllowedSince : -1.f;
		Sample.AimTurnSpeed  = ServerAimTurnSpeed;

		Weapon->GetAimComponent()->GetAimView(Sample.ViewLocation, Sample.ViewDirection);

		ServerCameraOffset = OwnerCharacter->GetControlRotation().UnrotateVector(Sample.ViewLocation - Sample.ActorLocation);
	}

	int32 ExpiredCount = 0;

	while (ExpiredCount < ServerStateHistory.Num() && Now - ServerStateHistory[ExpiredCount].Time > ServerStateHistoryTime) ++ExpiredCount;

	if (ExpiredCount > 0) ServerStateHistory.RemoveAt(0, ExpiredCount, EAllowShrinking::No);
}

/**
 * 이동마다 상태 기록 (서버, 원격 플레이어)
 *	- 서버는 클라이언트 이동을 처리하기 직전에 그 이동의 조준 회전을 컨트롤러에 적용 -> 이 시점의 컨트롤러 회전 = 그 이동 순간의 조준
 *	- 카메라 컴포넌트는 프레임마다 한 번 갱신되므로, 조준 시점 = 캐릭터 위치 + 컨트롤러 회전으로 돌린 카메라 오프셋 (Tick에서 갱신)
 *	- 사격 가능 여부는 Tick 기준 값을 그대로 사용 (시작 시각은 Tick에서 기록)
 */
void UTPSCharacterAimSyncComponent::HandleServerMovementUpdated(float DeltaSeconds, FVector OldLocation, FVector OldVelocity)
{
	const ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!OwnerCharacter || OwnerCharacter->IsLocallyControlled() || !OwnerCharacter->GetWeapon() || !bServerFireStateInitialized) return;

	const float	   Now			   = static_cast<float>(GetWorld()->GetTimeSeconds());
	const FRotator ControlRotation = OwnerCharacter->GetControlRotation();

	FTPSServerStateSample& Sample = ServerStateHistory.AddDefaulted_GetRef();

	Sample.Time			 = Now;
	Sample.ActorLocation = OwnerCharacter->GetActorLocation();
	Sample.ViewDirection = ControlRotation.Vector();
	Sample.ViewLocation  = Sample.ActorLocation + ControlRotation.RotateVector(ServerCameraOffset);
	Sample.ReadyElapsed  = (bServerCanFire && OwnerCharacter->CanFireNow()) ? Now - ServerFireAllowedSince : -1.f;
	Sample.AimTurnSpeed  = ServerAimTurnSpeed;
}

/**
 * 지금 사격 가능이 된 뒤 지난 시간 (서버 검증, -1 = 사격 불가)
 *	- 지난 Tick에 사격 불가였으면 이번에 막 가능해진 것이므로 아직 준비 안 됨으로 봄 (시작 시각이 다음 Tick에 기록됨)
 */
float UTPSCharacterAimSyncComponent::GetServerReadyElapsed() const
{
	const ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!OwnerCharacter || !bServerCanFire || !OwnerCharacter->CanFireNow()) return -1.f;

	return static_cast<float>(GetWorld()->GetTimeSeconds()) - ServerFireAllowedSince;
}


//======================================================================
// 다른 화면 조준 시점 (서버가 보냄 -> 다른 화면이 따라감)
//======================================================================

/**
 * 다른 화면에 보낼 조준 시점 (서버)
 *	- 서버는 모든 캐릭터의 컨트롤러를 가지므로 GetAimView = 실제 카메라 위치 + 조준 회전 (호스트는 자기 카메라, 원격 플레이어는 서버의 카메라)
 *	- 조준(ADS) 카메라 길이는 서버도 똑같이 계산 (캐릭터의 UpdateADSCamera, 등 뒤가 벽이면 길이에 따라 조준선이 달라짐)
 *	- 카메라 위치는 조준 회전 기준 오프셋으로 보냄 (캐릭터가 돌아도 값이 거의 그대로 -> 바뀔 때만 전송되는 복제에 유리)
 */
void UTPSCharacterAimSyncComponent::UpdateReplicatedAimView()
{
	ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();
	ATPSWeapon*		   Weapon		  = OwnerCharacter ? OwnerCharacter->GetWeapon() : nullptr;

	if (!Weapon) return;

	FVector ViewLocation;
	FVector ViewDirection;

	Weapon->GetAimComponent()->GetAimView(ViewLocation, ViewDirection);

	RepAimView.ViewOffset = ViewDirection.Rotation().UnrotateVector(ViewLocation - OwnerCharacter->GetActorLocation());
	RepAimView.Direction  = ViewDirection;
}

/**
 * 받은 조준 시점을 부드럽게 따라감 (클라이언트 화면의 다른 플레이어)
 *	- 처음 받으면 바로 맞추고, 이후에는 ProxyAimInterpSpeed로 따라감 (복제는 Tick보다 드물게 오므로 계단을 메움)
 *	- 'RInterpTo'	: 각도를 짧은 쪽으로 보간 (179° -> -179°가 358° 회전이 되지 않게)
 */
void UTPSCharacterAimSyncComponent::UpdateProxyAimView(float DeltaSeconds)
{
	if (RepAimView.Direction.IsZero()) return;

	const FRotator TargetRotation = RepAimView.Direction.Rotation();

	if (!bHasProxyAimView)
	{
		ProxyAimRotation   = TargetRotation;
		ProxyAimViewOffset = RepAimView.ViewOffset;
		bHasProxyAimView   = true;

		return;
	}

	ProxyAimRotation   = FMath::RInterpTo(ProxyAimRotation, TargetRotation, DeltaSeconds, ProxyAimInterpSpeed);
	ProxyAimViewOffset = FMath::VInterpTo(ProxyAimViewOffset, RepAimView.ViewOffset, DeltaSeconds, ProxyAimInterpSpeed);
}

bool UTPSCharacterAimSyncComponent::GetProxyAimView(FVector& OutLocation, FRotator& OutRotation) const
{
	const ATPSCharacterBase* OwnerCharacter = GetOwnerCharacter();

	if (!bHasProxyAimView || !OwnerCharacter) return false;

	OutRotation = ProxyAimRotation;
	OutLocation = OwnerCharacter->GetActorLocation() + ProxyAimRotation.RotateVector(ProxyAimViewOffset);

	return true;
}

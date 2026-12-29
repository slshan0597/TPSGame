// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/Action/TPSWeaponShotValidator.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/TPSWeaponAimComponent.h"
#include "Character/TPSCharacterBase.h"
#include "Character/TPSCharacterAimSyncComponent.h"
#include "Core/TPSTypes.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"

void FTPSWeaponShotValidator::Reset(const FTPSWeaponShotValidationSettings& Settings)
{
	LastServerShotIndex	   = -1;
	ServerFireBudget	   = Settings.ServerFireBurstShots;
	LastServerFireTime	   = -1000.f;
	ServerClientTimeOffset = TNumericLimits<float>::Max();
	ValidationRecoil	   = FTPSWeaponRecoil();
	ValidationRecoilTime   = -1000.f;
}

/**
 * 발사 요청 검증 (서버, 사격 컴포넌트의 HandleShot이 호출)
 *	- 모든 발: 발 번호(이전보다 커야 함), 연사 속도(쏜 시각 기준 발사 예산), 출발점 거리, 큰 각도
 *	- 호스트·AI (서버가 직접 조종): 쏜 시각 = 지금, 지금 상태로 출발점·큰 각도만 (쏘는 쪽에서 같은 검사를 이미 함)
 *	- 원격 플레이어 (되감기): 쏜 시각 ~ 지금 사이의 서버 상태 기록 + 지금 상태 중에서
 *	  사격 가능·준비 시간이 지난 순간이 있는지, 가장 가까운 캐릭터 위치와 출발점 거리,
 *	  받은 방향과 가장 잘 맞는 조준선 기준 큰 각도·기대 방향 오차, 몸 -> 손 -> 총구 경로 (벽 너머 사격)
 *	  (이웃한 기록 사이의 조준도 나눠서 평가, 총구 튐은 쏜 시각 간격으로 진행한 검증 전용 반동, 허용치는 기록마다 그 순간 기준)
 *	- 통과하면 발 번호·쏜 시각·발사 예산을 기록
 */
bool FTPSWeaponShotValidator::Validate(const UTPSWeaponFireComponent& Fire, const FVector& ShotOrigin, const FVector& ShotDirection, int32 ShotIndex, float ClientTime)
{
	const FTPSWeaponShotValidationSettings& Settings = Fire.ValidationSettings;
	const ATPSWeapon*						Weapon   = Fire.GetWeapon();

	if (!Weapon) return false;

	// 무기를 든 캐릭터를 가져옴
	APawn* OwnerPawn = Weapon->GetOwnerPawn();

	if (!OwnerPawn) return false;

	// 거부 기록 (원인을 Output Log에, 측정·디버깅용)
	auto Reject = [&Settings, ShotIndex](const FString& Reason)
		{
			if (Settings.bLogShotValidation) UE_LOG(LogTemp, Warning, TEXT("[TPSShot] #%d rejected: %s"), ShotIndex, *Reason);
		};

	// 발 번호 검증 (Reliable이라 정상이면 순서대로 하나씩 도착)
	if (ShotIndex <= LastServerShotIndex)
	{
		Reject(TEXT("ShotIndex"));

		return false;
	}

	const float				 Now			= static_cast<float>(Fire.GetWorld()->GetTimeSeconds());
	const ATPSCharacterBase* OwnerCharacter = Cast<ATPSCharacterBase>(OwnerPawn);
	const bool				 bRewind		= OwnerCharacter && !OwnerPawn->IsLocallyControlled();

	// 쏜 시각 (서버 시계 기준)
	//	- 호스트·AI: 지금
	//	- 원격 플레이어: 쏘는 쪽 시계 + 지금까지 관찰한 가장 작은 (서버 시계 - 쏘는 쪽 시계)
	//	  = 가장 짧은 지연으로 도착했다면 서버에 도착했을 시각 (서버가 그 순간의 클라이언트 상태를 반영한 시각), 지금보다 늦지 않음
	//	  시각을 앞당겨 몰아 보내면 차이가 줄어 쏜 시각이 "지금"으로 모임 -> 연사 속도 검사에 걸림
	float FireTime = Now;

	if (bRewind)
	{
		// 숫자가 아닌 값(조작)이면 거부 (시간 차 기록이 오염되지 않게)
		if (!FMath::IsFinite(ClientTime))
		{
			Reject(TEXT("FireTime (invalid)"));

			return false;
		}

		ServerClientTimeOffset = FMath::Min(ServerClientTimeOffset, Now - ClientTime);
		FireTime			   = ClientTime + ServerClientTimeOffset;

		if (Now - FireTime > OwnerCharacter->GetAimSyncComponent()->GetServerStateHistoryTime())
		{
			Reject(FString::Printf(TEXT("FireTime (%.0fms)"), (Now - FireTime) * 1000.f));

			return false;
		}
	}

	// 연사 속도 검증 (발사 예산: 쏜 시각 간격 / 발사 간격만큼 채워지고 최대 ServerFireBurstShots, 한 발에 1 소모)
	//	- 늦게·몰려 도착해도 쏜 시각은 연사 간격대로라 통과
	const float FireBudget = FMath::Min(ServerFireBudget + FMath::Max(FireTime - LastServerFireTime, 0.f) / Fire.TimeBetweenShots, Settings.ServerFireBurstShots);

	if (FireBudget < 0.99f)
	{
		Reject(TEXT("FireRate"));

		return false;
	}

	const FVector BulletDirection = ShotDirection.GetSafeNormal();

	if (BulletDirection.IsNearlyZero())
	{
		Reject(TEXT("Direction"));

		return false;
	}

	// 큰 각도의 cos (두 방향의 내적 = cos(사이 각), 이보다 작으면 너무 다름)
	const float MinCapDot = FMath::Cos(FMath::DegreesToRadians(Settings.MaxShotAngleError));

	if (!bRewind)
	{
		// 호스트·AI: 출발점·큰 각도만 ('GetBaseAimRotation': 플레이어 = 컨트롤러 회전, AI = 포커스 방향)
		if (FVector::Dist(ShotOrigin, OwnerPawn->GetActorLocation()) > Settings.MaxShotOriginDistance)
		{
			Reject(TEXT("OriginDistance"));

			return false;
		}

		if (FVector::DotProduct(BulletDirection, OwnerPawn->GetBaseAimRotation().Vector()) < MinCapDot)
		{
			Reject(TEXT("AngleCap"));

			return false;
		}
	}
	else
	{
		// 검증 전용 반동 (쏘는 쪽과 같은 시간축: 쏜 시각 간격만큼 총구 튐 스프링을 진행)
		//	- 이번 발의 방향에는 이전 발들의 튐만 들어 있음 (쏘는 쪽도 방향을 잰 뒤에 이번 발의 튐을 더함) -> 평가용 튐을 먼저 저장하고 이번 발의 튐을 더함
		//	- 1초 넘게 쉬었으면 1초만 진행 (그 사이 튐은 이미 가라앉음), 0.05초씩 나눠 진행
		const float RecoilDeltaTime = FMath::Clamp(FireTime - ValidationRecoilTime, 0.f, 1.f);

		for (float Remaining = RecoilDeltaTime; Remaining > KINDA_SMALL_NUMBER; Remaining -= 0.05f)
		{
			ValidationRecoil.Update(Fire.RecoilSettings, FMath::Min(Remaining, 0.05f), 0.f, nullptr);	// 총구 튐만 필요 (상체가 못 따라온 양은 쓰지 않음)
		}

		ValidationRecoilTime = FMath::Max(ValidationRecoilTime, FireTime);

		const FVector2D ShotBarrelKick = ValidationRecoil.GetBarrelKick();

		ValidationRecoil.AddBarrelKick(Fire.RecoilSettings, Fire.GetOwnerAimStage(), Fire.GetRecoilScale(), Fire.ShotSeed, ShotIndex);

		// 되감기 구간의 상태: 쏜 시각 - 여유 ~ 지금 사이의 기록 + 지금 상태 (오래된 것부터)
		const float RewindStart = FireTime - Settings.ServerRewindMargin;

		TArray<FTPSServerStateSample>		 States;
		const UTPSCharacterAimSyncComponent* AimSync = OwnerCharacter->GetAimSyncComponent();

		States.Reserve(AimSync->GetServerStateHistory().Num() + 1);

		for (const FTPSServerStateSample& Sample : AimSync->GetServerStateHistory())
		{
			if (Sample.Time >= RewindStart) States.Add(Sample);
		}

		FTPSServerStateSample& CurrentState = States.AddDefaulted_GetRef();

		CurrentState.Time		   = Now;
		CurrentState.ActorLocation = OwnerPawn->GetActorLocation();
		CurrentState.ReadyElapsed  = AimSync->GetServerReadyElapsed();
		CurrentState.AimTurnSpeed  = AimSync->GetServerAimTurnSpeed();

		Weapon->GetAimComponent()->GetAimView(CurrentState.ViewLocation, CurrentState.ViewDirection);

		// 평가 결과
		//	- BestReadyElapsed		: 사격 가능 후 지난 시간의 최대값 (사격 불가 = -1)
		//	- OriginDistance		: 출발점과 캐릭터 위치의 가장 가까운 거리
		//	- ClosestActorLocation	: 출발점에 가장 가까웠던 캐릭터 위치 (쏜 순간의 위치, 사격 경로 검사의 몸 위치)
		//	- BestCapDot			: 조준 방향과 받은 방향이 가장 가까운 cos (큰 각도 검사)
		//	- BestMargin			: 오차 - 허용치의 가장 작은 값 (0 이하면 통과), 그때의 AngleError·Tolerance·BestTurnSpeed를 로그에 출력
		float	BestReadyElapsed	 = -1.f;
		float	OriginDistance		 = TNumericLimits<float>::Max();
		FVector ClosestActorLocation = OwnerPawn->GetActorLocation();
		float	BestCapDot			 = -1.f;
		float	BestMargin			 = TNumericLimits<float>::Max();
		float	AngleError			 = 180.f;
		float	Tolerance			 = 0.f;
		float	BestTurnSpeed		 = 0.f;
		int32	EvaluatedCount		 = 0;

		// 조준 하나 평가 (기록 또는 기록 사이를 나눈 조준)
		auto EvaluateAim = [&](const FVector& ViewLocation, const FVector& ViewDirection, const FVector& ActorLocation, float AimTurnSpeed)
			{
				if (ViewDirection.IsNearlyZero()) return;

				const FVector Expected = GetExpectedShotDirection(Fire, ShotOrigin, BulletDirection, ViewLocation, ViewDirection, ShotBarrelKick);
				const float	  Distance = static_cast<float>(FVector::Dist(ShotOrigin, ActorLocation));
				const float	  Error	   = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(BulletDirection, Expected)), -1.f, 1.f)));
				const float	  Allowed  = GetShotAngleTolerance(Fire, AimTurnSpeed, static_cast<float>(ShotBarrelKick.Size()));

				if (Distance < OriginDistance)
				{
					OriginDistance		 = Distance;
					ClosestActorLocation = ActorLocation;
				}

				BestCapDot = FMath::Max(BestCapDot, static_cast<float>(FVector::DotProduct(BulletDirection, ViewDirection)));

				if (Error - Allowed < BestMargin)
				{
					BestMargin	  = Error - Allowed;
					AngleError	  = Error;
					Tolerance	  = Allowed;
					BestTurnSpeed = AimTurnSpeed;
				}

				++EvaluatedCount;
			};

		for (int32 Index = 0; Index < States.Num(); ++Index)
		{
			const FTPSServerStateSample& State = States[Index];

			BestReadyElapsed = FMath::Max(BestReadyElapsed, State.ReadyElapsed);

			// 이전 기록과의 사이 (조준이 ServerRewindInterpStep보다 벌어졌으면 나눠서 평가, 최대 32칸)
			if (Index > 0 && Settings.ServerRewindInterpStep > 0.f)
			{
				const FTPSServerStateSample& Previous = States[Index - 1];

				const float Gap   = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Previous.ViewDirection, State.ViewDirection)), -1.f, 1.f)));
				const int32 Steps = FMath::Clamp(FMath::CeilToInt(Gap / Settings.ServerRewindInterpStep), 1, 32);

				for (int32 Step = 1; Step < Steps; ++Step)
				{
					const float Alpha = static_cast<float>(Step) / static_cast<float>(Steps);

					EvaluateAim(FMath::Lerp(Previous.ViewLocation, State.ViewLocation, Alpha),
						FMath::Lerp(Previous.ViewDirection, State.ViewDirection, Alpha).GetSafeNormal(),
						FMath::Lerp(Previous.ActorLocation, State.ActorLocation, Alpha),
						FMath::Lerp(Previous.AimTurnSpeed, State.AimTurnSpeed, Alpha));
				}
			}

			EvaluateAim(State.ViewLocation, State.ViewDirection, State.ActorLocation, State.AimTurnSpeed);
		}

		// 사격 가능 상태·준비 시간 (달리기·공중·재장전 중, 총이 올라오기 전 발사)
		if (BestReadyElapsed < 0.f || BestReadyElapsed < OwnerCharacter->GetReadyTime() - Settings.ServerFireGraceTime)
		{
			Reject(TEXT("NotReady"));

			return false;
		}

		// 출발점 (쏜 순간의 캐릭터 위치 기준)
		if (OriginDistance > Settings.MaxShotOriginDistance)
		{
			Reject(FString::Printf(TEXT("OriginDistance (%.0fcm)"), OriginDistance));

			return false;
		}

		// 사격 경로 (총구를 벽 너머로 내민 사격, 몸 위치 = 쏜 순간의 캐릭터 위치)
		if (IsShotPathBlocked(Fire, ClosestActorLocation, ShotOrigin, BulletDirection))
		{
			Reject(TEXT("PathBlocked"));

			return false;
		}

		// 큰 각도 (최후 안전장치)
		if (BestCapDot < MinCapDot)
		{
			Reject(TEXT("AngleCap"));

			return false;
		}

		// 기대 방향과의 오차 (크로스헤어가 아닌 곳을 겨눈 사격)
		//	- 받은 방향 바로 앞이 장애물이면 거부하지 않음 (탄은 바로 앞 장애물에 맞으므로 방향을 속여도 이득이 없음, 근접 조준은 MinAimDepth를 클라이언트와 공유해 오차가 없고 이 예외는 안전장치)
		const bool bNearObstacle = IsShotNearObstacle(Fire, ShotOrigin, BulletDirection);

		if (Settings.bLogShotValidation)
		{
			UE_LOG(LogTemp, Log, TEXT("[TPSShot] #%d %s error=%.2f tol=%.2f (recoil=%.2f turn=%.0f ready=%.2f near=%d) rewind=%.0fms states=%d/%d origin=%.0fcm"),
				ShotIndex,
				Fire.IsOwnerADS() ? TEXT("ADS") : TEXT("Hip"),
				AngleError,
				Tolerance,
				ShotBarrelKick.Size(),
				BestTurnSpeed,
				FMath::Min(BestReadyElapsed, 99.f),
				bNearObstacle ? 1 : 0,
				(Now - FireTime) * 1000.f,
				States.Num(),
				EvaluatedCount,
				OriginDistance);
		}

		if (Settings.bEnforceShotDirection && !bNearObstacle && BestMargin > 0.f)
		{
			Reject(TEXT("Direction"));

			return false;
		}
	}

	// 통과 기록
	LastServerShotIndex = ShotIndex;
	LastServerFireTime  = FMath::Max(LastServerFireTime, FireTime);
	ServerFireBudget    = FireBudget - 1.f;

	return true;
}

/**
 * 기대 사격 방향 (서버 검증, 주어진 조준선 기준)
 *	- 클라이언트의 총신은 "조준선(카메라 -> 크로스헤어) 위의 어떤 점"을 겨눔, 그 깊이는 서버가 정확히 알 수 없음
 *	  (움직이는 다른 캐릭터의 위치가 화면마다 조금 다르고, 깊이 전환을 부드럽게 함)
 *	- 후보 1: 조준선 위에서 받은 사격선과 가장 가까운 점 (총구보다 MinAimDepth 앞 ~ 사거리로 제한, 클라이언트 상체 보정과 같은 값)
 *	  두 직선 V + s·D(조준선), O + t·R(사격선)이 가장 가까운 s = (b·e - d) / (1 - b^2), b = D·R, d = D·(V - O), e = R·(V - O)
 *	- 후보 2: 사거리 끝 (사격선이 조준선과 앞에서 만나지 않고 벌어지면 가장 가까운 점이 계산상 뒤쪽이 됨 -> 이때는 먼 쪽이 가장 가까운 방향)
 *	- 두 후보를 겨눈 총신 방향(영점·총구 튐 포함) 중 받은 방향에 더 가까운 쪽 = 기대 방향
 *	- 조준선은 Validate가 되감기 구간의 상태 기록과 지금 조준에서 하나씩 넘김
 */
FVector FTPSWeaponShotValidator::GetExpectedShotDirection(const UTPSWeaponFireComponent& Fire, const FVector& ShotOrigin, const FVector& ShotDirection, const FVector& ViewLocation, const FVector& ViewDirection, const FVector2D& BarrelKick) const
{
	const FVector W		= ViewLocation - ShotOrigin;
	const double  B		= FVector::DotProduct(ViewDirection, ShotDirection);
	const double  D		= FVector::DotProduct(ViewDirection, W);
	const double  E		= FVector::DotProduct(ShotDirection, W);
	const double  Denom = 1.0 - B * B;

	// 깊이 범위: 총구보다 MinAimDepth 앞 ~ 사거리 (조준 컴포넌트 값, 클라이언트 상체 보정과 같음)
	const ATPSWeapon* Weapon   = Fire.GetWeapon();
	const double	  MinAim   = Weapon ? static_cast<double>(Weapon->GetAimComponent()->GetMinAimDepth()) : 0.0;
	const double	  MinDepth = FMath::Max((ShotOrigin - ViewLocation) | ViewDirection, 0.0) + MinAim;
	const double	  AimRange = Weapon ? static_cast<double>(Weapon->GetAimComponent()->GetAimRange()) : 0.0;
	const double	  MaxDepth = FMath::Max(AimRange, MinDepth);
	const double	  Closest  = Denom > KINDA_SMALL_NUMBER ? (B * E - D) / Denom : MaxDepth;

	const FVector NearPoint = ViewLocation + ViewDirection * FMath::Clamp(Closest, MinDepth, MaxDepth);
	const FVector FarPoint  = ViewLocation + ViewDirection * MaxDepth;
	const FVector NearDir	= (Fire.GetBarrelAimPointFrom(ShotOrigin, NearPoint, BarrelKick) - ShotOrigin).GetSafeNormal();
	const FVector FarDir	= (Fire.GetBarrelAimPointFrom(ShotOrigin, FarPoint, BarrelKick) - ShotOrigin).GetSafeNormal();

	return FVector::DotProduct(NearDir, ShotDirection) >= FVector::DotProduct(FarDir, ShotDirection) ? NearDir : FarDir;
}

/**
 * 기대 방향과의 허용 각도 (서버 검증, 상태 기록마다 호출)
 *	- 기본: 조준 ShotAngleToleranceADS / 비조준 ShotAngleToleranceHip
 *	- + 쏜 순간의 총구 튐 크기 (검증 전용 반동, 쏜 시각 간격으로 재현)
 *	- + 비조준만: 그 상태의 조준 회전 속도 x ShotAngleTurnLagTimeHip (상체가 카메라를 늦게 따라와 빠르게 돌면 총신이 뒤처짐)
 *	  (도착 시간 차이는 되감기가 맡으므로 조준에는 회전 허용치가 없음)
 */
float FTPSWeaponShotValidator::GetShotAngleTolerance(const UTPSWeaponFireComponent& Fire, float AimTurnSpeed, float RecoilDeviation) const
{
	const bool bADS		 = Fire.IsOwnerADS();
	float	   Tolerance = (bADS ? Fire.ValidationSettings.ShotAngleToleranceADS : Fire.ValidationSettings.ShotAngleToleranceHip) + RecoilDeviation;

	if (!bADS) Tolerance += AimTurnSpeed * Fire.ValidationSettings.ShotAngleTurnLagTimeHip;

	return Tolerance;
}

/**
 * 사격 경로가 막혔는지 (서버 검증, 총구를 벽 너머로 내민 사격)
 *	- 손 위치 = 출발점(총구)에서 사격 방향 반대로 손잡이 -> 총구 거리만큼 (서버 캐릭터 자세와 무관한 추정)
 *	- 몸 위치 = 쏜 순간의 캐릭터 위치 (되감기 기록, 서버의 지금 위치는 지연만큼 어긋날 수 있음)
 *	- 1. 몸 중심(손 높이) -> 손, 2. 손 -> 총구 중 하나라도 막히면 막힘
 *	- 다른 캐릭터는 장애물로 보지 않음 (쏘는 쪽 총구 가림 검사와 같음)
 */
bool FTPSWeaponShotValidator::IsShotPathBlocked(const UTPSWeaponFireComponent& Fire, const FVector& BodyLocation, const FVector& ShotOrigin, const FVector& ShotDirection) const
{
	UWorld*			  World  = Fire.GetWorld();
	const ATPSWeapon* Weapon = Fire.GetWeapon();

	if (!World || !Weapon) return false;

	const FCollisionQueryParams Params = Weapon->MakeTraceParams(TEXT("TPSServerShotPathTrace"));

	const FVector Hand = ShotOrigin - ShotDirection * Fire.BarrelLength;
	const FVector Body(BodyLocation.X, BodyLocation.Y, Hand.Z);

	auto IsBlocked = [World, &Params](const FVector& Start, const FVector& End)
		{
			FHitResult Hit;

			return World->LineTraceSingleByChannel(Hit, Start, End, TPS_TRACE_WEAPON, Params) && !IsValid(Cast<APawn>(Hit.GetActor()));
		};

	return IsBlocked(Body, Hand) || IsBlocked(Hand, ShotOrigin);
}

/**
 * 받은 사격 방향 바로 앞이 장애물인지 (서버 검증)
 *	- 총구에서 사격 방향으로 ShotNearObstacleDistance까지 검사, 캐릭터가 아닌 것에 맞으면 장애물
 *	- 벽을 보면서 옆으로 쏘는 조작은 사격 방향 앞이 비어 있으므로 해당 없음 -> 방향 검사를 그대로 받음
 */
bool FTPSWeaponShotValidator::IsShotNearObstacle(const UTPSWeaponFireComponent& Fire, const FVector& ShotOrigin, const FVector& ShotDirection) const
{
	UWorld*			  World  = Fire.GetWorld();
	const ATPSWeapon* Weapon = Fire.GetWeapon();

	if (!World || !Weapon) return false;

	FHitResult Hit;

	return World->LineTraceSingleByChannel(Hit, ShotOrigin, ShotOrigin + ShotDirection * Fire.ValidationSettings.ShotNearObstacleDistance, TPS_TRACE_WEAPON, Weapon->MakeTraceParams(TEXT("TPSServerShotNearTrace")))
		&& !IsValid(Cast<APawn>(Hit.GetActor()));
}

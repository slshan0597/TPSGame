// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Character/TPSCharacterTypes.h"
#include "Item/Weapon/TPSWeaponTypes.h"
#include "TPSCharacterBase.generated.h"

class UTPSCharacterHealthComponent;
class UTPSCharacterFXComponent;
class UTPSCharacterVoiceComponent;
class ATPSWeapon;
class UAnimMontage;

// 서버 상태 기록 한 칸 (원격 플레이어의 발사 요청을 쏜 시각의 상태로 검사하기 위해 서버가 매 Tick + 클라이언트 이동을 처리할 때마다 저장)
struct FTPSServerStateSample
{
	float	Time		  = 0.f;
	FVector ViewLocation  = FVector::ZeroVector;	// 조준 시점 (카메라 위치)
	FVector ViewDirection = FVector::ForwardVector;	// 조준 방향 (컨트롤러 회전)
	FVector ActorLocation = FVector::ZeroVector;	// 캐릭터 위치 (출발점 거리 검사)
	float	ReadyElapsed  = -1.f;					// 사격 가능이 된 뒤 지난 시간 (초, -1 = 사격 불가)
	float	AimTurnSpeed  = 0.f;					// 조준 회전 속도 (도/초, 비조준 허용치)
};

// 다른 화면에 보내는 조준 시점 (서버가 매 Tick 갱신, 쏜 사람 본인은 받지 않음)
//	- 'FVector_NetQuantize10'		: 0.1cm 단위로 줄여서 전송
//	- 'FVector_NetQuantizeNormal'	: 길이 1인 방향을 성분마다 16비트로 전송 (약 0.002°)
USTRUCT()
struct FTPSRepAimView
{
	GENERATED_BODY()

	UPROPERTY() FVector_NetQuantize10	  ViewOffset = FVector_NetQuantize10(FVector::ZeroVector);		// 카메라 위치 - 캐릭터 위치 (조준 회전 기준)
	UPROPERTY() FVector_NetQuantizeNormal Direction  = FVector_NetQuantizeNormal(FVector::ZeroVector);	// 조준 방향 (0이면 아직 받지 못함)
};

/**
 * 플레이어와 적의 공통 부모 클래스
 *  - 체력, 사망
 *  - 무기 생성/장착, 사격 입력 전달
 *  - 사망 시 무기와 루트 드롭
 */
UCLASS(Abstract)	// 레벨에 직접 놓지 않고 상속을 통해서만 사용
class TPSGAME_API ATPSCharacterBase : public ACharacter
{
	GENERATED_BODY()

public:
	ATPSCharacterBase();

	UFUNCTION(BlueprintPure, Category = "Health")
	UTPSCharacterHealthComponent* GetHealthComponent() const { return HealthComponent; }

	UFUNCTION(BlueprintPure, Category = "Health")
	bool IsDead() const;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Destroyed()															 override;

	// 조작 주체(로컬 플레이어 또는 서버의 AI)에서 호출
	UFUNCTION(BlueprintCallable, Category = "Combat") void StartFire();
	UFUNCTION(BlueprintCallable, Category = "Combat") void StopFire();
	UFUNCTION(BlueprintCallable, Category = "Combat") void Reload();
	UFUNCTION(BlueprintCallable, Category = "Combat") void CycleFireMode();	// 사격 모드 변경 요청 (사격 가능 상태 + 쏘는 중 아님일 때만, 서버가 목록 순서대로 다음 모드로)

	UFUNCTION(BlueprintCallable, Category = "Combat")
	ATPSWeapon* GetWeapon() const { return CurrentWeapon; }

	// 손에 든 탄창을 붙일 소켓 이름 (무기의 탄창 컴포넌트가 손 탄창을 붙임)
	FName GetMagazineSocketName() const { return MagazineSocketName; }

	// 무기를 들고 있는지 (무장 해제 = 무기 없음, 무기 넣기 기능은 추후 개발)
	UFUNCTION(BlueprintPure, Category = "Combat") bool IsArmed() const;

	// 현재 상체 동작 (무기 상태에서 계산)
	UFUNCTION(BlueprintPure, Category = "Combat") ETPSActionState GetActionState() const;

	// 끊긴 상체 동작이 남아 있는지 (현재: 공중에서 취소된 재장전, 재개될 때까지 조준·사격 불가)
	bool HasInterruptedAction() const;

	// 현재 이동 상태 (자식 클래스에서 상태를 덧붙임)
	UFUNCTION(BlueprintPure, Category = "Movement")
	virtual ETPSMoveState GetMoveState() const;

	// 현재 상태의 규칙으로 판단
	UFUNCTION(BlueprintPure, Category = "Aim") bool CanADSNow()	 const;
	UFUNCTION(BlueprintPure, Category = "Aim") bool CanFireNow() const;

	// 사격 가능 + 무기 준비 시간 경과 (실제 발사 판단, 자세와 사격 상태(bIsFiring)는 CanFireNow 기준으로 바로 바뀜)
	UFUNCTION(BlueprintPure, Category = "Aim") bool IsWeaponReady() const;

	// 상체 동작(재장전 등)을 지금 시작할 수 있는지
	UFUNCTION(BlueprintPure, Category = "Combat") bool CanStartActionNow() const;

	// 조준이 카메라를 따라오는 빠르기 (마네킹 ABP의 부드러운 조준, 무기 반동의 "비조준 상체가 못 따라온 양" 공용)
	float GetAimFollowSpeed() const { return AimFollowSpeed; }

	// 점사 방아쇠 방식 (무기의 사격 컴포넌트가 방아쇠를 당길 때 읽음)
	ETPSBurstTriggerMode GetBurstTriggerMode() const { return BurstTriggerMode; }

	/**
	 * 서버 사격 검증 (서버가 매 Tick 기록, 원격 플레이어의 발사 요청을 쏜 시각의 상태로 검사 = 되감기)
	 *	- GetServerReadyElapsed		: 지금 사격 가능이 된 뒤 지난 시간 (초, -1 = 사격 불가)
	 *	- GetServerAimTurnSpeed		: 지금 조준 회전 속도 (도/초)
	 *	- GetServerStateHistory		: 최근 ServerStateHistoryTime초의 상태 기록 (오래된 것부터)
	 *	- GetServerStateHistoryTime	: 되감을 수 있는 최대 시간 (이보다 오래전에 쏜 발은 거부)
	 */
	float GetServerReadyElapsed()	  const;
	float GetServerAimTurnSpeed()	  const { return ServerAimTurnSpeed; }
	float GetServerStateHistoryTime() const { return ServerStateHistoryTime; }

	const TArray<FTPSServerStateSample>& GetServerStateHistory() const { return ServerStateHistory; }

	// 사격 애니메이션 재생 (무기의 사격 컴포넌트가 한 발마다 호출, 마네킹 ABP에 전달, bDryFire: 빈 격발이면 방아쇠 검지만)
	void PlayFireAnimation(bool bDryFire = false);

	/**
	 * 상체 동작 몽타주 (재장전 등, 마네킹 ABP를 쓰는 메시에서 재생, 모든 화면)
	 *	- PlayActionMontage		: PlayRate 속도로 StartPosition(몽타주 시간 초)부터 재생 (재생 위치 = 동작 진행 시간)
	 *	- StopActionMontage		: 그 몽타주를 몽타주의 Blend Out 시간으로 정지
	 *	- SetActionMontagePaused: 그 몽타주를 Position에 맞추고 멈추거나(bPaused) 이어서 재생 (재장전 고정, 재생 속도는 건드리지 않음)
	 */
	void PlayActionMontage(UAnimMontage* Montage, float PlayRate, float StartPosition);
	void StopActionMontage(UAnimMontage* Montage);
	void SetActionMontagePaused(UAnimMontage* Montage, bool bPaused, float Position);

	// 캐릭터 보이스 (무기의 재장전 컴포넌트가 재장전 보이스에 사용)
	UTPSCharacterVoiceComponent* GetVoiceComponent() const { return VoiceComponent; }

	// 클라이언트 화면의 다른 플레이어 조준 시점 (서버가 복제한 값을 부드럽게 따라간 것, 무기의 GetAimView가 사용, 아직 받지 못했으면 false)
	bool GetProxyAimView(FVector& OutLocation, FRotator& OutRotation) const;

	// 무기를 생성해서 손에 장착 (서버 전용)
	ATPSWeapon* SpawnAndEquipWeapon(TSubclassOf<ATPSWeapon> WeaponClass);

	/**
	 * 무기 요청 (클라이언트 -> 서버, 조작 주체가 무기를 통해 호출)
	 *	- 상태 변경 요청(조준·사격·달리기)과 같은 캐릭터 채널로 보내 순서가 보장됨 (Reliable은 같은 액터 안에서만 순서를 지킴)
	 *	- 받은 무기가 지금 든 무기일 때만 처리 (추후 무기 교체 중 도착한 요청 무시)
	 *	- ServerFireWeapon		: 사격 출발점·방향, 발 번호, 쏜 시각(쏘는 쪽 시계)
	 *	- ServerReloadWeapon	: 재장전 시작
	 *	- ServerCycleFireMode	: 사격 모드를 다음 모드로 ("다음으로" 요청이라 연타해도 누른 횟수만큼 넘어감)
	 */
	UFUNCTION(Server, Reliable)
	void ServerFireWeapon(ATPSWeapon* Weapon, FVector_NetQuantize ShotOrigin, FVector_NetQuantizeNormal ShotDirection, int32 ShotIndex, float ClientTime);

	UFUNCTION(Server, Reliable)
	void ServerReloadWeapon(ATPSWeapon* Weapon);

	UFUNCTION(Server, Reliable)
	void ServerCycleFireMode(ATPSWeapon* Weapon);

protected:
	virtual void BeginPlay() override;

	// 이동 모드가 바뀔 때 엔진이 호출 (공중에 뜨면 진행 중인 동작 중단, 착지 등이면 끊긴 동작 재개)
	virtual void OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode = 0) override;

	// 점프가 실제로 시작될 때 엔진이 호출 (보이스·몸 움직임에 알림)
	virtual void OnJumped_Implementation() override;

	// 땅에 닿을 때 엔진이 호출 (떨어지던 속도로 몸 움직임·보이스를 낼지 판단, 착지 발소리는 FX 컴포넌트의 걸음 감지)
	virtual void Landed(const FHitResult& Hit) override;

	// 몸이 크게 움직임 (옷·장비 소리 + 들고 있는 무기의 흔들림 소리, 겹침은 각 사운드 큐의 Concurrency)
	//	- 점프·착지(여기), 달리기 자세 시작·끝(플레이어 캐릭터)
	void PlayMotionFX();

	// 사격 자세가 끝남 (플레이어 캐릭터가 사격 상태가 꺼지는 순간 호출): 이어진 사격이 FireReleaseMinShots발 이상이면 사격 종료 보이스
	void OnFireStanceEnded();

	// 진행 중인 상체 동작 중단 (서버 전용, 현재: 재장전 취소/추후: 무기 교체에서도 사용)
	void InterruptAction();

	// 끊긴 상체 동작 재개 (서버 전용, 착지 등 동작을 다시 시작할 수 있게 되는 순간, 현재: 끊긴 재장전)
	void ResumeAction();

	// 체력 컴포넌트의 OnDeath에 연결, 서버와 모든 클라이언트에서 호출됨
	UFUNCTION()
	virtual void HandleDeath(AActor* Victim, AController* KillerController);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components|Status")
	TObjectPtr<UTPSCharacterHealthComponent> HealthComponent;

	// 캐릭터 연출 (옷·장비 소리·발소리, 이후 파티클, 설정은 캐릭터 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components|Presentation")
	TObjectPtr<UTPSCharacterFXComponent> FXComponent;

	// 캐릭터 보이스 (우선순위·최소 간격, 설정은 캐릭터 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components|Presentation")
	TObjectPtr<UTPSCharacterVoiceComponent> VoiceComponent;

	// 착지 판단 (떨어지던 속도 cm/s, 캐릭터가 판단)
	//	- LandMinFallSpeed		: 이 이상이면 착지 몸 움직임(옷·장비·무기 흔들림) (미만 = 계단·턱, 연출 없음)
	//	- LandVoiceMinFallSpeed	: 이 이상이면 착지 보이스 (제자리 점프 착지부터, 미만 = 낮은 턱에서 내려옴 등)
	//	- 참고 (중력 2배 기준): 제자리 점프 착지 = 점프 시작 속도 약 770 (점프 높이 150), 900 = 약 2m 낙하, 1200 = 약 3.7m 낙하
	//	- 강한 착지(보이스·연출)는 낙하 피해와 함께 다시 추가
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Land", meta = (ClampMin = "0")) float LandMinFallSpeed		 = 300.f;
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Land", meta = (ClampMin = "0")) float LandVoiceMinFallSpeed = 700.f;

	// 시체가 사라지기까지의 시간(초)
	UPROPERTY(EditDefaultsOnly, Category = "Health")
	float CorpseLifeSpan = 60.f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	TSubclassOf<ATPSWeapon> DefaultWeaponClass;

	// 캐릭터 소켓 이름 규칙: 붙는 물건 이름만 (어느 손인지는 소켓의 부모 뼈가 정함, 'Socket' 접미사 없음, 같은 메시의 뼈 이름과 겹치지 않게)
	//	- WeaponSocketName		: 무기를 붙일 소켓 (오른손 뼈)
	//	- MagazineSocketName	: 손에 든 탄창을 붙일 소켓 (왼손 뼈, 재장전 중 손 탄창, 소켓이 없으면 손 탄창을 보이지 않음)
	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	FName WeaponSocketName = TEXT("Weapon");

	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	FName MagazineSocketName = TEXT("Magazine");

	// 이동 상태별 행동 규칙 (Class Defaults에서 수정 가능, 표에 없는 상태는 모두 허용)
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Rules")
	TMap<ETPSMoveState, FTPSActionRules> MoveStateRules;

	// 조준(상하·좌우)이 카메라를 따라오는 빠르기 (클수록 빠르고 덜 부드러움)
	//	- 마네킹 ABP: 부드러운 조준 방향 (AO, 상체 보정 목표)
	//	- 무기 반동: 비조준에서 상체가 아직 못 따라온 조준 이동이 줄어드는 빠르기 (적응형 크로스헤어, 총구 가림 판정)
	//	- 두 곳이 같은 값을 써야 크로스헤어 벌어짐이 실제 총구 어긋남과 맞음
	UPROPERTY(EditDefaultsOnly, Category = "Aim")
	float AimFollowSpeed = 20.f;

	// 서버 상태 기록 시간 (초, 되감을 수 있는 최대 시간 = 발사 요청이 이만큼 늦게 도착해도 쏜 시각의 상태로 검사)
	//	- 길수록 심한 지연에도 정상 사격이 통과하지만, 쉬었다가 과거 시각으로 몰아 보내는 조작 여지도 커짐
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Validation")
	float ServerStateHistoryTime = 1.f;

	// 다른 화면에서 받은 조준 시점을 따라가는 속도 (복제 간격의 계단을 메움, 클수록 빠르고 덜 부드러움)
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Replication")
	float ProxyAimInterpSpeed = 20.f;

	// 점사 방아쇠 방식 (지금은 기본값, 추후 게임 옵션에서 플레이어가 고른 값으로 바꿈, AI는 기본값)
	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	ETPSBurstTriggerMode BurstTriggerMode = ETPSBurstTriggerMode::FullBurst;

	// 사격 종료 보이스를 낼 최소 발 수 (이어진 사격 = 사격 자세가 유지되는 동안 쏜 발, 모드·누름과 무관)
	//	- 마지막 발(또는 놓은 때) 뒤 사격 컴포넌트의 FireStanceHoldTime 안에 다시 쏘면 이어서 셈
	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "1"))
	int32 FireReleaseMinShots = 5;

	// 현재 상태의 규칙
	const FTPSActionRules& GetCurrentRules() const;

	// 조준 단계에서 쓸 수 있는 공통 조건 (살아 있음 + 무장 + 동작 없음 + 끊긴 동작 없음)
	bool IsUpperBodyFree() const;

	// 무기 준비 시간 갱신 (조작 주체의 Tick에서 호출)
	void UpdateWeaponReady(float DeltaSeconds);

	// 서버 사격 검증 상태 갱신 (서버의 Tick에서 호출, 사격 가능 시작 시각·조준 회전 속도·상태 기록)
	void UpdateServerFireState(float DeltaSeconds);

	// 서버가 클라이언트의 이동 하나를 처리할 때마다 엔진이 호출 (OnCharacterMovementUpdated, 원격 플레이어의 상태 기록)
	//	- 이동 정보가 늦게·몰려 도착해 한 프레임에 여러 개 처리돼도 각각의 조준이 기록됨
	UFUNCTION()
	void HandleServerMovementUpdated(float DeltaSeconds, FVector OldLocation, FVector OldVelocity);

	// 서버: 다른 화면에 보낼 조준 시점 갱신 (서버의 Tick에서 호출)
	void UpdateReplicatedAimView();

	// 클라이언트의 다른 플레이어: 받은 조준 시점을 부드럽게 따라감 (Tick에서 호출)
	void UpdateProxyAimView(float DeltaSeconds);

	UPROPERTY(Replicated, VisibleInstanceOnly, BlueprintReadOnly, Category = "Combat")
	TObjectPtr<ATPSWeapon> CurrentWeapon;

private:
	float WeaponReadyRemaining = 0.f;	// 발사까지 남은 준비 시간 (사격 불가 동안은 가득, 사격 가능이 되면 줄어듦)

	// 서버 사격 검증 상태 (서버 전용)
	bool	 bServerFireStateInitialized = false;
	bool	 bServerCanFire				 = false;					// 지난 Tick의 사격 가능 여부
	float	 ServerFireAllowedSince		 = -1000.f;					// 사격 가능이 된 시각
	FRotator LastServerAimRotation		 = FRotator::ZeroRotator;
	float	 ServerAimTurnSpeed			 = 0.f;
	FVector	 ServerCameraOffset			 = FVector::ZeroVector;		// 조준 시점 - 캐릭터 위치 (컨트롤러 회전 기준, Tick마다 갱신, 이동마다 기록할 때 조준 시점 계산)

	TArray<FTPSServerStateSample> ServerStateHistory;	// 최근 상태 기록 (오래된 것부터)

	// 다른 화면 조준 시점
	UPROPERTY(Replicated) FTPSRepAimView RepAimView;	// 서버가 보내는 값

	FRotator ProxyAimRotation	= FRotator::ZeroRotator;	// 받은 조준 방향을 부드럽게 따라간 값 (클라이언트)
	FVector	 ProxyAimViewOffset = FVector::ZeroVector;		// 받은 카메라 오프셋을 부드럽게 따라간 값 (클라이언트)
	bool	 bHasProxyAimView	= false;					// 처음 받은 값으로 맞췄는지
};

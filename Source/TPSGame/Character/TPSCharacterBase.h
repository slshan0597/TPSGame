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
class UTPSCharacterAimSyncComponent;
class UTPSCharacterEquipmentComponent;
class ATPSWeapon;
class UAnimMontage;
class UTPSCharacterAnimInstance;

/**
 * 플레이어와 적의 공통 부모 클래스
 *  - 체력·사망 (체력 컴포넌트, 사망하면 래그돌)
 *  - 조작 주체의 무기 요청을 서버로 전달 (사격·재장전·사격 모드)
 *  - 이동 상태별 행동 규칙, 상체 동작 판단·중단·재개, 상체 동작 몽타주, 점프·착지 연출
 *  - 컴포넌트: 체력(Status), 연출·보이스(Presentation), 장비(가진 무기·손에 든 무기), 조준 동기화(서버 사격 검증 기록·다른 화면 조준 시점)
 *  - 사망 시 무기·소지품 드롭은 줍기·드롭 단계에서 추가
 */
UCLASS(Abstract)	// 레벨에 직접 놓지 않고 상속을 통해서만 사용
class TPSGAME_API ATPSCharacterBase : public ACharacter
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	// ObjectInitializer: 자식 캐릭터가 엔진 이동 컴포넌트를 다른 클래스로 바꿀 때 씀 (플레이어: 슬라이딩이 있는 이동 컴포넌트)
	ATPSCharacterBase(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

protected:
	virtual void BeginPlay() override;

public:
	virtual void Destroyed() override;


	//~=====================================================================
	//~ 체력·사망
	//~=====================================================================

public:
	//~ [조회]
	UFUNCTION(BlueprintPure, Category = "Health")
	bool IsDead() const;

	UFUNCTION(BlueprintPure, Category = "Health")
	UTPSCharacterHealthComponent* GetHealthComponent() const { return HealthComponent; }

protected:
	//~ [이벤트]
	// 체력 컴포넌트의 OnDeath에 연결, 서버와 모든 클라이언트에서 호출됨
	UFUNCTION()
	virtual void HandleDeath(AActor* Victim, AController* KillerController);

	//~ [컴포넌트]
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components|Status")
	TObjectPtr<UTPSCharacterHealthComponent> HealthComponent;

	//~ [설정]
	// 시체가 사라지기까지의 시간(초)
	UPROPERTY(EditDefaultsOnly, Category = "Health")
	float CorpseLifeSpan = 60.f;


	//~=====================================================================
	//~ 상태와 행동 판단 (이동 상태 + 상체 동작 -> 지금 할 수 있는 것)
	//~=====================================================================

public:
	//~ [조회]
	// 현재 이동 상태 (자식 클래스에서 상태를 덧붙임)
	UFUNCTION(BlueprintPure, Category = "Movement")
	virtual ETPSMoveState GetMoveState() const;

	// 조준·사격 중인지 (달리기가 양보하는 기준, 키 입력이 있는 플레이어 캐릭터가 덮어씀)
	virtual bool HasCombatInput() const { return false; }

	// 현재 상체 동작 (장비 컴포넌트의 무기 전환과 무기의 재장전 상태에서 계산)
	UFUNCTION(BlueprintPure, Category = "Combat") ETPSActionState GetActionState() const;

	// 무기를 넣거나 꺼내는 중인지
	bool IsSwitchingWeapon() const { return GetActionState() == ETPSActionState::Stowing || GetActionState() == ETPSActionState::Drawing; }

	// 끊긴 상체 동작이 남아 있는지 (현재: 공중에서 취소된 재장전, 재개될 때까지 조준·사격 불가)
	bool HasInterruptedAction() const;

	// 현재 상태의 규칙으로 판단
	UFUNCTION(BlueprintPure, Category = "Aim") bool CanADSNow()	 const;
	UFUNCTION(BlueprintPure, Category = "Aim") bool CanFireNow() const;

	// 상체 동작(재장전 등)을 지금 시작할 수 있는지
	UFUNCTION(BlueprintPure, Category = "Combat") bool CanStartActionNow() const;

	// 사격 가능 + 무기 준비 시간 경과 (실제 발사 판단, 자세와 사격 상태(bIsFiring)는 CanFireNow 기준으로 바로 바뀜)
	UFUNCTION(BlueprintPure, Category = "Aim") bool IsWeaponReady() const;

	// 몸이 카메라를 따라 도는지 (꺼지는 상태 = 몸 전체를 쓰는 동작, 몸 방향은 그 동작이 정함)
	bool CanTurnBody() const { return GetCurrentRules().bCanTurnBody; }

	// 총을 조준점에 겨누는 자세인지 (사격할 수 있을 때 + 재장전 끝에 손이 총으로 돌아오는 동안 -> 돌아오는 동작과 상체 보정이 하나로 이어짐)
	bool CanAimWeapon() const;

	// 상체가 카메라의 위아래를 따라가는지 (무장이면 사격할 수 있을 때, 비무장이거나 상체 동작 중(재장전·넣기·꺼내기)이면 사격이 막히지 않은 이동 상태일 때 -> 달리기·공중 등에서는 정면)
	bool CanAimUpperBody() const { return (IsArmed() && GetActionState() == ETPSActionState::None) ? CanFireNow() : GetCurrentRules().bCanFire; }

protected:
	//~ [동작]
	// 무기 준비 시간 갱신 (조작 주체의 Tick에서 호출)
	void UpdateWeaponReady(float DeltaSeconds);

	//~ [조회]
	// 현재 상태의 규칙
	const FTPSActionRules& GetCurrentRules() const;

	// 조준·사격 공통 조건 (살아 있음 + 동작 없음 + 끊긴 동작 없음, 무장은 사격만 필요)
	bool IsUpperBodyFree() const;

	//~ [설정]
	// 이동 상태별 행동 규칙 (Class Defaults에서 수정 가능, 표에 없는 상태는 모두 허용)
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Rules")
	TMap<ETPSMoveState, FTPSActionRules> MoveStateRules;

private:
	//~ [상태]
	float WeaponReadyRemaining = 0.f;	// 발사까지 남은 준비 시간 (사격 불가 동안은 가득, 사격 가능이 되면 줄어듦)


	//~=====================================================================
	//~ 무기 (가진 무기와 손에 든 무기는 장비 컴포넌트)
	//~=====================================================================

public:
	//~ [조회]
	// 지금 손에 든 무기 (비무장이면 nullptr)
	UFUNCTION(BlueprintCallable, Category = "Combat")
	ATPSWeapon* GetWeapon() const;

	// 무기를 손에 들고 있는지 (비무장이어도 가진 무기는 장비 컴포넌트에 그대로 있음)
	UFUNCTION(BlueprintPure, Category = "Combat") bool IsArmed() const;

	// 꺼내기·넣기를 지금 시작할 수 있는지 (넣기·꺼내기 중, 공중·파쿠르·슬라이딩이면 불가, 재장전 중에는 가능: 재장전을 그만두고 넣음)
	bool CanSwitchWeaponNow() const;

	// 손에 든 탄창을 붙일 소켓 이름 (무기의 탄창 컴포넌트가 손 탄창을 붙임)
	FName GetMagazineSocketName() const { return MagazineSocketName; }

protected:
	//~ [컴포넌트]
	// 장비 (가진 무기·손에 든 무기·몸에 표시 옵션, 설정은 캐릭터 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTPSCharacterEquipmentComponent> EquipmentComponent;

	//~ [설정]
	// 처음에 들고 시작하는 무기
	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	TSubclassOf<ATPSWeapon> DefaultWeaponClass;

	// 캐릭터 소켓 이름 규칙: 붙는 물건 이름만 (몸의 어디인지는 소켓의 부모 뼈가 정함, 'Socket' 접미사 없음, 같은 메시의 뼈 이름과 겹치지 않게)
	//	- MagazineSocketName	: 손에 든 탄창을 붙일 소켓 (왼손 뼈, 재장전 중 손 탄창, 소켓이 없으면 손 탄창을 보이지 않음)
	//	- 무기 소켓은 장비 컴포넌트
	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	FName MagazineSocketName = TEXT("Magazine");


	//~=====================================================================
	//~ 사격·재장전 요청 (조작 -> 서버로 전달 -> 무기 컴포넌트가 실행)
	//~=====================================================================

public:
	//~ [동작] 조작
	// 조작 주체(로컬 플레이어 또는 서버의 AI)에서 호출
	UFUNCTION(BlueprintCallable, Category = "Combat") void StartFire();
	UFUNCTION(BlueprintCallable, Category = "Combat") void StopFire();
	UFUNCTION(BlueprintCallable, Category = "Combat") void Reload();
	UFUNCTION(BlueprintCallable, Category = "Combat") void CycleFireMode();	// 사격 모드 변경 요청 (상체 동작 없음 + 쏘는 중 아님일 때만, 서버가 목록 순서대로 다음 모드로)

	//~ [동작] 서버 요청
	/**
	 * 무기 요청 (클라이언트 -> 서버, 조작 주체가 무기를 통해 호출)
	 *	- 상태 변경 요청(조준·사격·달리기)과 같은 캐릭터 채널로 보내 순서가 보장됨 (Reliable은 같은 액터 안에서만 순서를 지킴)
	 *	- 재장전·사격 모드는 받은 무기가 지금 든 무기일 때만 처리, 발사는 내 무기면 넘김 (넣은 뒤 도착한 발도 발 번호를 처리해야 쏜 사람의 예측 탄 수가 맞음)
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

	//~ [조회]
	// 점사 방아쇠 방식 (무기의 사격 컴포넌트가 방아쇠를 당길 때 읽음)
	ETPSBurstTriggerMode GetBurstTriggerMode() const { return BurstTriggerMode; }

protected:
	//~ [설정]
	// 점사 방아쇠 방식 (지금은 기본값, 추후 게임 옵션에서 플레이어가 고른 값으로 바꿈, AI는 기본값)
	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	ETPSBurstTriggerMode BurstTriggerMode = ETPSBurstTriggerMode::FullBurst;


	//~=====================================================================
	//~ 상체 동작 (재장전 등: 중단·재개, 몽타주)
	//~=====================================================================

public:
	//~ [동작]
	/**
	 * 상체 동작 몽타주 (재장전 등, 마네킹 ABP를 쓰는 메시에서 재생, 모든 화면)
	 *	- PlayActionMontage		: PlayRate 속도로 StartPosition(몽타주 시간 초)부터 재생 (재생 위치 = 동작 진행 시간)
	 *	- StopActionMontage		: 그 몽타주를 몽타주의 Blend Out 시간으로 정지
	 *	- SetActionMontagePaused: 그 몽타주를 Position에 맞추고 멈추거나(bPaused) 이어서 재생 (재장전 고정, 재생 속도는 건드리지 않음)
	 */
	void PlayActionMontage(UAnimMontage* Montage, float PlayRate, float StartPosition);
	void StopActionMontage(UAnimMontage* Montage);
	void SetActionMontagePaused(UAnimMontage* Montage, bool bPaused, float Position);

protected:
	//~ [동작]
	// 진행 중인 상체 동작 중단 (서버 전용, 재장전은 취소, 무기 전환은 체크포인트 전이면 취소)
	void InterruptAction();

	// 끊긴 상체 동작 재개 (서버 전용, 착지 등 동작을 다시 시작할 수 있게 되는 순간, 취소된 무기 전환과 끊긴 재장전)
	void ResumeAction();


	//~=====================================================================
	//~ 이동 이벤트 (공중에 뜸·점프·착지)
	//~=====================================================================

protected:
	//~ [이벤트]
	// 이동 모드가 바뀔 때 엔진이 호출 (공중에 뜨면 진행 중인 동작 중단, 착지 등이면 끊긴 동작 재개)
	virtual void OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode = 0) override;

	// 점프가 실제로 시작될 때 엔진이 호출 (보이스·몸 움직임에 알림)
	virtual void OnJumped_Implementation() override;

	// 땅에 닿을 때 엔진이 호출 (떨어지던 속도로 몸 움직임·보이스를 낼지 판단, 착지 발소리는 FX 컴포넌트의 걸음 감지)
	virtual void Landed(const FHitResult& Hit) override;

	//~ [설정]
	// 착지 판단 (떨어지던 속도 cm/s, 캐릭터가 판단)
	//	- LandMinFallSpeed		: 이 이상이면 착지 몸 움직임(옷·장비·무기 흔들림) (미만 = 계단·턱, 연출 없음)
	//	- LandVoiceMinFallSpeed	: 이 이상이면 착지 보이스 (제자리 점프 착지부터, 미만 = 낮은 턱에서 내려옴 등)
	//	- 참고 (중력 2배 기준): 제자리 점프 착지 = 점프 시작 속도 약 686 (점프 높이 120), 900 = 약 2m 낙하, 1200 = 약 3.7m 낙하
	//	- 강한 착지(보이스·연출)는 낙하 피해와 함께 다시 추가
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Land", meta = (ClampMin = "0")) float LandMinFallSpeed		 = 300.f;
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Land", meta = (ClampMin = "0")) float LandVoiceMinFallSpeed = 620.f;


	//~=====================================================================
	//~ 조준 (조준을 따라오는 빠르기, 조준 동기화)
	//~=====================================================================

public:
	//~ [조회]
	// 조준 시점 (어디서 어느 쪽을 보는지, 비무장에서도 사용: 무기의 조준점, 조준 시점 복제, 서버 검증 기록)
	void GetAimView(FVector& OutLocation, FVector& OutDirection) const;

	// 카메라 위치 (이번 프레임, 조준 시점이 사용, 카메라가 없는 캐릭터(AI)는 false)
	virtual bool GetCameraLocation(FVector& OutLocation) const { return false; }

	// 조준 방향 (서버 사격 검증, 조준 회전 속도, 무기가 없을 때의 상하 조준이 사용)
	virtual FRotator GetBaseAimRotation() const override;

	// 조준이 카메라를 따라오는 빠르기 (마네킹 ABP의 부드러운 조준, 무기 반동의 "비조준 상체가 못 따라온 양" 공용)
	float GetAimFollowSpeed() const { return AimFollowSpeed; }

	// 사격 준비 시간 (본인 화면의 발사 제한, 서버 검증, 몸 방향이 고정된 동작 뒤의 상체 회전 공용)
	float GetReadyTime() const { return ReadyTime; }

	// 조준 동기화 (무기의 사격 검증이 서버 검증 기록에 사용)
	UTPSCharacterAimSyncComponent* GetAimSyncComponent() const { return AimSyncComponent; }

protected:
	//~ [컴포넌트]
	// 조준 동기화 (서버 사격 검증 기록 + 다른 화면 조준 시점, 설정은 캐릭터 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTPSCharacterAimSyncComponent> AimSyncComponent;

	//~ [설정]
	// 조준(상하·좌우)이 카메라를 따라오는 빠르기 (클수록 빠르고 덜 부드러움)
	//	- 마네킹 ABP: 부드러운 조준 방향 (AO, 상체 보정 목표)
	//	- 무기 반동: 비조준에서 상체가 아직 못 따라온 조준 이동이 줄어드는 빠르기 (적응형 크로스헤어, 총구 가림 판정)
	//	- 두 곳이 같은 값을 써야 크로스헤어 벌어짐이 실제 총구 어긋남과 맞음
	UPROPERTY(EditDefaultsOnly, Category = "Aim")
	float AimFollowSpeed = 20.f;

	// 사격 준비 시간 (초): 쏠 수 없던 상태가 끝난 뒤 총이 조준 자세로 올라와 쏠 수 있기까지 (달리기 멈춤, 착지, 재장전 끝 등)
	//	- 몸 방향이 고정된 동작(규칙의 bCanTurnBody 끔) 뒤에는 상체도 이 시간 안에 카메라 방향까지 돎 -> 다 돌았을 때 쏠 수 있게 됨
	UPROPERTY(EditDefaultsOnly, Category = "Aim", meta = (ClampMin = "0.05"))
	float ReadyTime = 0.2f;


	//~=====================================================================
	//~ 애니메이션 원본 (마네킹 ABP)
	//~=====================================================================

public:
	//~ [조회]
	// 마네킹 ABP를 돌리는 메시 (기본: 캐릭터 메시, 숨은 마네킹이 따로 있는 캐릭터는 덮어씀)
	virtual USkeletalMeshComponent* GetAnimSourceMesh() const { return GetMesh(); }

	// 마네킹 ABP의 애님 인스턴스 (사격·상체 동작 몽타주, 리타겟 ABP, 캐릭터 전용 ABP가 사용, 없으면 nullptr)
	UFUNCTION(BlueprintPure, Category = "Animation")
	UTPSCharacterAnimInstance* GetSourceAnimInstance() const;

	//~ [동작]
	// 사격 애니메이션 재생 (무기의 사격 컴포넌트가 한 발마다 호출, 마네킹 ABP에 전달, bDryFire: 빈 격발이면 방아쇠 검지만)
	void PlayFireAnimation(bool bDryFire = false);


	//~=====================================================================
	//~ 연출 (소리·몸 움직임)
	//~=====================================================================

public:
	//~ [조회]
	// 캐릭터 보이스 (무기의 재장전 컴포넌트가 재장전 보이스에 사용)
	UTPSCharacterVoiceComponent* GetVoiceComponent() const { return VoiceComponent; }

	//~ [동작]
	// 몸이 크게 움직임 (옷·장비 소리 + 들고 있는 무기의 흔들림 소리, 겹침은 각 사운드 큐의 Concurrency)
	//	- 점프·착지(여기), 달리기 자세 시작·끝, 앉기·일어서기(플레이어 캐릭터), 무기 넣기·꺼내기(장비 컴포넌트)
	void PlayMotionFX();

protected:
	//~ [이벤트]
	// 사격 자세가 끝남 (플레이어 캐릭터가 사격 상태가 꺼지는 순간 호출): 이어진 사격이 FireReleaseMinShots발 이상이면 사격 종료 보이스 + 총구 연기
	void OnFireStanceEnded();

	//~ [동작]
	// 사격 종료 후 총구 연기를 다른 화면에도 표시 (쏜 사람 -> 서버 -> 모든 화면, 쏜 사람 화면은 이미 재생했으므로 제외)
	//	- 'Unreliable'	: 화면용이라 빠져도 판정에는 영향 없음
	UFUNCTION(Server, Unreliable)		void ServerBarrelSmoke();
	UFUNCTION(NetMulticast, Unreliable) void MulticastBarrelSmoke();

	//~ [컴포넌트]
	// 캐릭터 연출 (옷·장비 소리·발소리, 이후 파티클, 설정은 캐릭터 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components|Presentation")
	TObjectPtr<UTPSCharacterFXComponent> FXComponent;

	// 캐릭터 보이스 (우선순위·최소 간격, 설정은 캐릭터 BP에서 이 컴포넌트를 선택해 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components|Presentation")
	TObjectPtr<UTPSCharacterVoiceComponent> VoiceComponent;

	//~ [설정]
	// 사격 종료 보이스와 총구 연기를 낼 최소 발 수 (이어진 사격 = 사격 자세가 유지되는 동안 쏜 발, 모드·누름과 무관)
	//	- 마지막 발(또는 놓은 때) 뒤 사격 컴포넌트의 FireStanceHoldTime 안에 다시 쏘면 이어서 셈
	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "1"))
	int32 FireReleaseMinShots = 5;
};

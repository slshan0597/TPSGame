// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Item/Weapon/TPSWeaponComponent.h"
#include "Item/Weapon/TPSWeaponTypes.h"
#include "TPSWeaponReloadComponent.generated.h"

class UTPSWeaponAmmoComponent;
class UAnimMontage;

// 재장전 이벤트 하나 (몽타주 시각 + 키워드)
struct FTPSReloadTimelineEvent
{
	float			Time  = 0.f;
	ETPSReloadEvent Event = ETPSReloadEvent::None;
};

/**
 * 재장전 시각표 (재장전 몽타주의 'Reload' 노티파이 = 재장전 이벤트 목록)
 *	- 노티파이 이름 = 'Reload' + 키워드(ETPSReloadEvent), 'Reload'로 시작하는 노티파이만 읽음, 키워드가 아니면 역할 없음(None)
 *	- 순서: 시각 순, 같은 시각은 키워드 순 (재장전 진행 순서)
 *	- 노티파이는 실행하지 않고 위치만 읽음 (각 화면이 진행 위치로 직접 처리 -> 재개할 때 이미 지난 이벤트를 다시 처리하지 않음)
 */
struct FTPSReloadTimeline
{
	TArray<FTPSReloadTimelineEvent> Events;

	float Length = 0.f;	// 몽타주 길이 (몽타주가 없으면 0)

	void Read(const UAnimMontage* Montage);

	// 키워드의 이벤트 (같은 키워드가 여러 개면 처음 것, 없으면 nullptr)
	const FTPSReloadTimelineEvent* Find(ETPSReloadEvent Event) const;

	bool Contains(ETPSReloadEvent Event) const { return Find(Event) != nullptr; }
};

/**
 * 재장전 시작 정보 (서버가 시작할 때 정하고 모두에게 복제 -> 각 화면이 같은 몽타주를 같은 위치에서 재생·처리)
 *	- 받은 화면의 진행 위치 = StartPosition + (지금 서버 시각 - ServerStartTime) x PlayRate
 */
USTRUCT()
struct FTPSReloadPlay
{
	GENERATED_BODY()

	UPROPERTY() bool  bTactical		  = false;	// 전술 몽타주인지 (아니면 빈 탄창, 재개할 때도 이 값으로 같은 몽타주)
	UPROPERTY() bool  bResumed		  = false;	// 끊긴 재장전의 재개인지 (시작 위치까지의 이벤트는 이미 처리됨)
	UPROPERTY() uint8 ReloadId		  = 0;		// 재장전 번호 (서버가 처음 시작할 때마다 1씩, 재개는 그대로 -> 각 화면이 같은 재장전의 이어짐인지 구분, 0~255 반복)
	UPROPERTY() uint8 OldMagazineAmmo = 0;		// 빼낼 탄창의 탄 수 (처음 시작할 때의 탄창 탄, 재개는 그대로 -> 손 탄창 맨 위 탄 표시, 다른 화면은 탄 수를 모름)
	UPROPERTY() uint8 NewMagazineAmmo = 0;		// 꽂을 탄창의 탄 수 (min(탄창 크기, 예비 탄약 + 빼낼 탄창 탄), MagIn의 실제 결합과 같은 계산, 재개는 그대로)
	UPROPERTY() float StartPosition   = 0.f;	// 시작 위치 (몽타주 시간 초, 재개면 멈춘 위치, 처음이면 총 상태에 맞는 단계)
	UPROPERTY() float PlayRate		  = 1.f;	// 진행 속도 (= 몽타주 재생 속도)
	UPROPERTY() float ServerStartTime = -1.f;	// 시작한 서버 시각 (게임 스테이트의 서버 시계, 새 재장전 구분에도 사용)
};

/**
 * 무기 재장전 (무기가 기본 컴포넌트로 가짐, 서버가 진행·상태 변경, 시작 정보를 복제 -> 각 화면이 같은 위치로 몽타주·소리)
 *	- 요청				: 조작 주체(로컬 플레이어 / 서버 AI)가 RequestReload -> 사격 취소 + 캐릭터의 ServerReloadWeapon -> 서버에서 StartReload
 *	- 진행				: 진행 위치(몽타주 위치) = 시작 위치 + 서버 시작 뒤 지난 시간 x 속도, 재장전 동안 모든 화면이 Tick
 *							재장전 이벤트를 지날 때 한 번씩: 서버는 총 상태 변경(MagOut 분리, MagIn 결합, BoltRelease 약실 장전), 모든 화면은 소리·보이스
 *	- 취소				: 캐릭터의 InterruptAction (공중·사망), 멈춘 위치까지의 이벤트를 처리하고 그 위치를 저장 (총 상태는 그 순간 그대로, 재개될 때까지 조준·사격 불가)
 *	- 그만둠			: 장비 컴포넌트가 무기를 넣을 때, 위치를 저장하지 않고 총 상태만 남김 -> 다시 시작하면 총 상태에 맞는 단계부터
 *	- 재개				: 저장 위치가 있으면 같은 몽타주를 그 위치부터 (그 위치까지의 이벤트는 처리된 것으로 봄, 착지하면 캐릭터의 ResumeAction이 서버에서 바로), 없으면 총 상태에 맞는 단계부터 (FindStartPosition)
 *							(처음 시작: 약실에 탄이 있으면 전술, 없으면 빈 탄창, 시작 보이스는 처음부터 시작할 때만)
 *	- 완료				: 몽타주 끝 (시각표에 없는 상태 키워드의 변경도 이때)
 *	- 저장 위치를 지움	: 시작·재개 (다시 끊기면 새로 저장), 완료, 그만둠 (추후 줍기로 총 상태가 바뀔 때도)
 *	- 설정				: 무기 BP의 컴포넌트 패널에서 이 컴포넌트(ReloadComponent)를 선택해 지정, 몽타주는 애님 세트, 키워드는 ETPSReloadEvent
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSWeaponReloadComponent : public UTPSWeaponComponent
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	UTPSWeaponReloadComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps)							const override;


	//~=====================================================================
	//~ 요청과 판단 (지금 재장전할 것이 있는지)
	//~=====================================================================

public:
	//~ [동작]
	/**
	 * 재장전 요청 (조작 주체: 로컬 플레이어 / 서버 AI, 캐릭터의 Reload가 호출)
	 *	- 할 것이 없으면 무시, 있으면 보장한 발·사격 자세 유지를 취소하고 서버로 요청 (서버에서 호출하면 바로 실행)
	 *	- 방아쇠를 누르고 있으면 재장전이 끝난 뒤 이어서 사격
	 */
	void RequestReload();

	//~ [조회]
	/**
	 * 판단
	 *	- CanReload				: 지금 재장전할 것이 있는지 (재장전 중 아님 + 아래 중 하나, 쏜 사람 화면은 예측 값 기준)
	 *		- 끊긴 재장전 있음			: 가능 (재개, 총 상태와 무관)
	 *		- 탄창 없음					: 가능 (예비 탄약이 없으면 빈 탄창이라도 결합)
	 *		- 탄창에 탄 있음 + 약실 빔	: 가능 (노리쇠를 당기는 단계부터)
	 *		- 그 외						: 탄창이 가득 차지 않았고 예비 탄약이 있을 때
	 *	- WantsAutoReload		: 자동으로 재장전할지 (CanReload + 끊긴 재장전 없음 + 쏠 탄 없음, 플레이어 캐릭터가 사용, 끊긴 재장전은 서버가 착지할 때 재개)
	 *	- HasInterruptedReload	: 끊긴 재장전이 남아 있는지 (서버·본인 화면, 캐릭터가 재개될 때까지 조준·사격을 막음)
	 */
	bool CanReload()			const;
	bool WantsAutoReload()		const;
	bool HasInterruptedReload() const { return SavedPosition >= 0.f; }


	//~=====================================================================
	//~ 시작·취소·완료 (서버)
	//~=====================================================================

public:
	//~ [동작]
	/**
	 * 서버 처리
	 *	- StartReload	: 재장전 시작·재개 (캐릭터의 ServerReloadWeapon이 호출, 끊긴 재장전은 캐릭터의 ResumeAction이 호출)
	 *	- CancelReload	: 재장전 취소 (캐릭터의 InterruptAction이 호출, 멈춘 위치를 저장 -> 재개될 때까지 끊긴 재장전)
	 *	- AbandonReload	: 재장전 그만두기 (장비 컴포넌트가 무기를 넣을 때 호출, 멈춘 위치를 남기지 않음)
	 */
	void StartReload();
	void CancelReload();
	void AbandonReload();

	//~ [조회]
	// 재장전 중인지 (모두에게 복제 -> 캐릭터의 상체 동작 상태)
	UFUNCTION(BlueprintPure, Category = "Reload") bool IsReloading() const { return bReloading; }

protected:
	//~ [설정]
	/**
	 * 재장전 시간 (초, 0 = 몽타주 길이 그대로)
	 *	- 처음 ~ 몽타주 끝을 이 시간에 맞게 늘이거나 줄임 (노티파이 시각·몽타주 재생 속도 모두 같은 비율)
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Reload", meta = (ClampMin = "0")) float TacticalReloadTime = 0.f;
	UPROPERTY(EditDefaultsOnly, Category = "Reload", meta = (ClampMin = "0")) float EmptyReloadTime    = 0.f;

private:
	//~ [동작]
	// 재장전 완료 (서버, 진행이 몽타주 끝에 닿음)
	void FinishReload();

	//~ [조회]
	// 처음 시작할 위치 (총 상태에 맞는 단계의 시작, 몽타주 시간 초)
	float FindStartPosition() const;

	UTPSWeaponAmmoComponent* GetAmmoComponent() const;

	// 재장전 몽타주 (무기의 애님 세트, 없으면 nullptr)
	UAnimMontage* GetReloadMontage(bool bTactical) const;

	//~ [상태]
	UPROPERTY(ReplicatedUsing = OnRep_Reloading)  bool			 bReloading = false;
	UPROPERTY(ReplicatedUsing = OnRep_ReloadPlay) FTPSReloadPlay ReloadPlay;

	// 끊긴 재장전의 멈춘 위치 (몽타주 시간 초, 서버가 취소할 때 저장, 본인에게 복제 -> 재장전 가능·끊긴 재장전 판단(조준·사격 막음), 음수 = 없음)
	UPROPERTY(Replicated) float SavedPosition = -1.f;


	//~=====================================================================
	//~ 진행 (모든 화면: 진행 위치까지 지난 이벤트를 처리)
	//~=====================================================================

private:
	//~ [이벤트]
	UFUNCTION() void OnRep_Reloading();
	UFUNCTION() void OnRep_ReloadPlay();

	//~ [동작]
	// 진행 시작·정지 (모든 화면: 새 시작 정보면 시각표를 읽고 몽타주 재생, 재장전이 끝나면 정지)
	void UpdatePlayback();

	/**
	 * 이벤트 처리 (시각표 순서대로, ProcessedEvent 다음부터)
	 *	- ProcessEvents	: Position까지 지난 이벤트를 처리 (서버: 상태 변경, 모든 화면: 소리·보이스)
	 *	- SkipEvents	: Position까지의 이벤트를 처리한 것으로만 표시 (재개·늦게 받은 화면)
	 *	- HandleEvent	: 이벤트 하나
	 */
	void ProcessEvents(float Position);
	void SkipEvents(float Position);
	void HandleEvent(int32 Index);

	// 키워드의 총 상태 변경 (서버, 이미 그 상태면 아무것도 하지 않음)
	void ApplyStateChange(ETPSReloadEvent Event);

	// 키워드의 연출 (모든 화면, 전용 서버 제외: 무기 소리·보이스·탄창 연출)
	void PlayEventFX(ETPSReloadEvent Event) const;

	//~ [조회]
	// 서버 시각 (게임 스테이트의 서버 시계, 없으면 월드 시각) / 진행 위치 (몽타주 시간 초, 시작 정보로 계산, 재장전 고정 중이면 고정 위치)
	float GetServerTime()	const;
	float GetPlayPosition() const;

	//~ [상태]
	// 이 화면의 진행 (복제 안 함)
	//	- Timeline			: 지금 몽타주의 시각표
	//	- ProcessedEvent	: 이 재장전에서 처리한 마지막 이벤트 번호 (같은 재장전의 재개면 이어서 씀)
	//	- PlayedStartTime	: 마지막으로 시작한 재장전의 서버 시작 시각 (같은 재장전을 두 번 시작하지 않게)
	//	- PlayedReloadId	: 마지막으로 시작한 재장전 번호 (재개가 이 재장전의 이어짐인지 판단)
	//	- EndTime			: 끝 위치 (서버 전용, 몽타주 끝, 몽타주가 없으면 재장전 시간)
	FTPSReloadTimeline Timeline;
	int32			   ProcessedEvent  = INDEX_NONE;
	float			   PlayedStartTime = -1.f;
	uint8			   PlayedReloadId  = 0;
	float			   EndTime		   = 0.f;


	//~=====================================================================
	//~ 노리쇠·탄창 표시 (다른 컴포넌트가 매 프레임 읽음)
	//~=====================================================================

public:
	//~ [조회]
	// 노리쇠가 뒤에 있어야 하는지 (모든 화면, 무기 애님 인스턴스가 매 프레임 읽어 노리쇠를 후퇴·대기·전진)
	//	- 재장전 중 + 진행 위치가 BoltPull 이상 ~ BoltRelease 미만 (둘 중 하나라도 없으면 false)
	//	- true면 OutSpan = BoltPull ~ BoltRelease 길이, OutTimeToRelease = BoltRelease까지 남은 시간 (실제 시간 초, 재장전 속도 반영)
	bool GetBoltHold(float& OutSpan, float& OutTimeToRelease) const;

	// 재장전 노리쇠가 새 탄을 밀어 넣는 중인지 (모든 화면, 무기 애님 인스턴스가 노리쇠에 실린 것을 정할 때 읽음)
	//	- 재장전 중 + 진행 위치가 BoltRelease 이상 + 새 탄창에 탄 있음 (BoltRelease가 없으면 false, 취소되면 재장전 아님 = false)
	bool IsBoltFeeding() const;

	// 탄창을 총에 보일지 + 손 탄창의 탄 수 (모든 화면, 탄창 컴포넌트가 매 프레임 읽음, OutHandAmmo = INDEX_NONE이면 손에 없음)
	//	- 재장전 아님	: 총 = 탄창 장착 상태, 손 = 없음
	//	- 재장전 중		: 진행 위치까지 지난 키워드를 순서대로 적용 (하나도 안 지났으면 총 상태 그대로)
	//					  MagOut 총 숨김·손 = 빼낸 탄창 탄 수 / MagDrop·MagStow 손 없음 / MagGrab 손 = 새 탄창 탄 수 / MagIn 총 보임·손 없음
	void GetMagazineDisplay(bool& bOutInGun, int32& OutHandAmmo) const;


	//~=====================================================================
	//~ 개발용 (재장전 고정, 로그)
	//~=====================================================================

public:
	//~ [조회]
	// 재장전 고정 중인지 (개발용 콘솔 TPS.Reload.Hold, 무기 애님 인스턴스가 노리쇠도 그 자리에 멈춤)
	bool IsHeld() const { return bHeld; }

protected:
	//~ [설정]
	// 재장전 시작·이벤트·완료·취소를 Output Log에 출력 (서버, 측정·디버깅용)
	UPROPERTY(EditDefaultsOnly, Category = "Reload|Debug") bool bLogReload = false;

private:
	//~ [동작]
	/**
	 * 재장전 고정 (개발용, 콘솔 TPS.Reload.Hold <키워드>: 그 키워드 순간에 재장전을 멈춘 채 게임은 계속 진행 -> 왼손 소켓 조정)
	 *	- GetElapsedPosition	: 고정을 적용하기 전 진행 위치 (시작 위치 + (서버 시작 뒤 지난 시간 - 고정으로 멈춘 시간) x 속도)
	 *	- FindHoldPosition		: 콘솔 키워드의 고정 위치 (시각표 시각, 꺼짐·키워드 없음·이미 지난 키워드면 음수, 콘솔 값을 읽으므로 UpdateHold에서만)
	 *	- UpdateHold			: 매 Tick 고정 위치를 한 번 정해 두고(HoldPosition), 닿으면 넘은 만큼을 멈춘 시간에 쌓아 붙잡고 몽타주를 멈춤, 풀리면 그 자리부터 원래 속도로
	 */
	float GetElapsedPosition() const;
	float FindHoldPosition()   const;
	void  UpdateHold();

	// 로그 (재장전 종류·진행 위치·저장 위치·총 상태)
	void LogReload(const TCHAR* What) const;

	//~ [상태]
	// 재장전 고정 (이 화면, 재장전 시작·끝에서 초기화)
	//	- HoldPosition	: 고정할 진행 위치 (UpdateHold가 매 Tick 정함, 음수 = 없음 -> 진행 위치를 읽는 쪽은 콘솔 값을 읽지 않음)
	//	- HoldDelay		: 고정으로 멈춘 시간 (실제 시간 초, 진행 위치 계산에서 뺌)
	//	- bHeld			: 지금 고정 중인지
	float HoldPosition = -1.f;
	float HoldDelay    = 0.f;
	bool  bHeld		   = false;
};

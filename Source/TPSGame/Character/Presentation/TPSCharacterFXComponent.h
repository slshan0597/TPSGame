// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/TPSCharacterComponent.h"
#include "Chaos/ChaosEngineInterface.h"
#include "TPSCharacterFXComponent.generated.h"

class  USoundBase;
class  UAudioComponent;
class  UNiagaraSystem;
class  UNiagaraComponent;
class  USkeletalMeshComponent;
struct FHitResult;

// 걸음 알림 (발이 땅에 닿을 때마다, 모든 화면, 캐릭터가 달리기 숨소리 등에 씀)
DECLARE_MULTICAST_DELEGATE(FTPSOnStep);

/**
 * 캐릭터 연출 (캐릭터가 기본 컴포넌트로 가짐, 화면용이라 복제하지 않음)
 *	- 효과음(SFX): 옷·장비·발소리 (보이스는 캐릭터 보이스 컴포넌트, 점프·착지 전용 효과음 없음: 착지는 걸음 감지의 발소리)
 *	- 먼지		: 달리는 걸음·점프·착지·슬라이딩, 바닥 면 종류별 색 (모든 화면)
 *	- 캐릭터가 몸이 크게 움직일 때 호출 (점프·착지·달리기 자세), 어느 화면에서 불려도 됨 -> 누구에게 들릴지는 공용 재생 함수가 거름
 *	- 걸음		: 발 뼈 높이로 발이 땅에 닿는 순간을 직접 감지 (애니메이션마다 노티파이를 두지 않음, 걷기·달리기·제자리 회전 공용)
 *				  -> 발소리(바닥 면 종류별) + 옷·장비 소리 + 무기 흔들림
 *	- 소리 규칙	: 효과음은 내 화면 전용 2D, 발소리만 남에게도 바닥 위치에서 3D (정보 파악용), 볼륨 묶음 SCL_SFX
 *	- 설정		: 캐릭터 BP의 컴포넌트 패널에서 이 컴포넌트(FXComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSCharacterFXComponent : public UTPSCharacterComponent
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	UTPSCharacterFXComponent();

protected:
	// 걸음 감지 준비 (발 높이를 읽을 메시, 기본 자세의 발 높이)
	virtual void BeginPlay() override;

public:
	// 걸음 감지 (매 프레임, 애니메이션이 끝난 뒤)
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;


	//~=====================================================================
	//~ 걸음 감지 (발이 땅에 닿는 순간 -> PlayStep)
	//~=====================================================================

public:
	//~ [이벤트] 다른 클래스가 연결
	// 걸음 알림 (발이 땅에 닿을 때마다 방송, 듣는 쪽이 필요한 것을 판단: 플레이어 캐릭터의 달리기 숨소리)
	FTPSOnStep OnStep;

protected:
	//~ [설정]
	// 걸음 (발이 땅에 닿는 순간 = 발 뼈가 들렸다가 내려옴, 땅 위에 있을 때만)
	//	- 소리: 매 걸음 발소리(FX|Footstep) + 옷·장비(MovementSound) + 들고 있는 무기의 흔들림 (큰 움직임과 같은 큐)
	//	- LeftFootBone / RightFootBone	: 발 뼈 이름 (캐릭터의 GetAnimSourceMesh 기준, 플레이어 = 숨은 마네킹)
	//	- FootLiftHeight	: 발이 기본 자세보다 이만큼(cm) 올라가면 "들림"
	//	- FootPlantHeight	: 들린 발이 이만큼(cm) 아래로 내려오면 "닿음" = 걸음 (두 값의 차이 = 발이 떨려도 반복되지 않는 여유)
	//	- bDebugStep		: 내 캐릭터의 발 높이를 화면에 표시 (기준값 조정용, 초록 = 닿음, 노랑 = 들림)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Step") FName LeftFootBone  = TEXT("foot_l");
	UPROPERTY(EditDefaultsOnly, Category = "FX|Step") FName RightFootBone = TEXT("foot_r");

	UPROPERTY(EditDefaultsOnly, Category = "FX|Step", meta = (ClampMin = "0")) float FootLiftHeight  = 6.f;
	UPROPERTY(EditDefaultsOnly, Category = "FX|Step", meta = (ClampMin = "0")) float FootPlantHeight = 3.f;

	UPROPERTY(EditDefaultsOnly, Category = "FX|Step") bool bDebugStep = false;

	// 걸음 크기 (발소리·옷·장비·무기 흔들림 공통 음량 배율, 모든 화면에서 같은 식으로 계산)
	//	- StepSpeedRange -> StepVolumeRange	: 이동 속도(cm/s)에 따른 크기 (X = 느릴 때, Y = 빠를 때, 그 사이는 비율대로)
	//	- CrouchStepVolume					: 앉아 있으면 추가로 곱함
	UPROPERTY(EditDefaultsOnly, Category = "FX|Step|Volume") FVector2D StepSpeedRange  = FVector2D(200.0, 800.0);
	UPROPERTY(EditDefaultsOnly, Category = "FX|Step|Volume") FVector2D StepVolumeRange = FVector2D(0.4, 1.0);

	UPROPERTY(EditDefaultsOnly, Category = "FX|Step|Volume", meta = (ClampMin = "0")) float CrouchStepVolume = 0.8f;

	// 착지 크기 (땅에 닿은 뒤 LandStepTime초 안의 걸음, 이동 속도로 정한 크기와 비교해 큰 쪽)
	//	- LandSpeedRange -> LandVolumeRange	: 떨어진 속도(cm/s)에 따른 크기 (X보다 느리면 착지로 보지 않음 = 계단·낮은 턱)
	//	- 참고: 평지 점프 착지 약 686
	UPROPERTY(EditDefaultsOnly, Category = "FX|Step|Volume") FVector2D LandSpeedRange  = FVector2D(300.0, 900.0);
	UPROPERTY(EditDefaultsOnly, Category = "FX|Step|Volume") FVector2D LandVolumeRange = FVector2D(0.6, 1.2);

	UPROPERTY(EditDefaultsOnly, Category = "FX|Step|Volume", meta = (ClampMin = "0")) float LandStepTime = 0.3f;

private:
	//~ [동작]
	// 발 아래 바닥 찾기 (걸음 판정과 발소리 재질이 함께 사용, 못 찾으면 false)
	bool FindGround(const FVector& FootLocation, FHitResult& OutHit) const;

	// 지금 걸음의 크기 (이동 속도·앉기·착지)
	float GetStepVolume() const;

	// 걸음 한 번 (발소리 + 옷·장비 소리 + 무기 흔들림, GroundHit: 발이 닿은 바닥)
	void PlayStep(const FHitResult& GroundHit) const;

	//~ [상태]
	TWeakObjectPtr<USkeletalMeshComponent> StepMesh;	// 발 높이를 읽는 메시

	float FootRestHeight[2] = { 0.f, 0.f };		// 기본 자세의 발 높이 (왼발·오른발, 메시 기준 cm)
	bool  bFootPlanted[2]   = { true, true };	// 발이 땅에 닿아 있는지 (왼발·오른발)
	bool  bWasOnGround		= true;				// 이전 프레임에 땅 위였는지 (착지 순간 감지)
	float LastFallSpeed		= 0.f;				// 마지막으로 공중에 있을 때 떨어지던 속도
	float LandedTime		= -1000.f;			// 땅에 닿은 시각


	//~=====================================================================
	//~ 발소리 (바닥 면 종류별)
	//~=====================================================================

protected:
	//~ [설정]
	// 발소리 (매 걸음, 내 화면은 2D, 다른 화면은 바닥 위치에서 3D, 감쇠·Concurrency는 큐 설정)
	//	- 바닥 면 종류 = 발 뼈에서 아래로 찾은 바닥의 피지컬 머티리얼 Surface Type (피탄과 같은 채널·판정)
	//	- FootstepSound			: 표에 없는 면(피지컬 머티리얼이 없는 콘크리트·돌 포함)·바닥을 못 찾았을 때의 발소리
	//	- SurfaceFootstepSounds	: 면 종류별 발소리 (표에 있는 면은 그 칸 그대로, 빈 칸 = 소리 없음, 피탄 표와 같은 규칙)
	//	- FootTraceDistance		: 바닥을 찾는 거리 (cm, 발 뼈 20cm 위에서 시작해 발 뼈 아래로 이 거리까지)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Footstep") TObjectPtr<USoundBase> FootstepSound;

	UPROPERTY(EditDefaultsOnly, Category = "FX|Footstep")
	TMap<TEnumAsByte<EPhysicalSurface>, TObjectPtr<USoundBase>> SurfaceFootstepSounds;

	UPROPERTY(EditDefaultsOnly, Category = "FX|Footstep", meta = (ClampMin = "0")) float FootTraceDistance = 50.f;

private:
	//~ [동작]
	// 발소리 (바닥 면 종류로 고름, 남에게도 3D)
	void PlayFootstep(const FHitResult& GroundHit, float VolumeMultiplier) const;


	//~=====================================================================
	//~ 먼지 (바닥 면 종류별 색, 달리기·점프·착지·슬라이딩 공용)
	//~=====================================================================

protected:
	//~ [설정]
	// 먼지 색 (A = 진하기, 0이면 먼지 없음)
	//	- DustColor			: 표에 없는 면(콘크리트·돌)의 색
	//	- SurfaceDustColors	: 면 종류별 색
	UPROPERTY(EditDefaultsOnly, Category = "FX|Dust") FLinearColor DustColor = FLinearColor(1.f, 1.f, 1.f, 1.f);

	UPROPERTY(EditDefaultsOnly, Category = "FX|Dust")
	TMap<TEnumAsByte<EPhysicalSurface>, FLinearColor> SurfaceDustColors;

	// 달리기·점프 먼지 (그 자리에 한 번)
	//	- DustBurst		: 먼지 시스템 (사용자 파라미터 Dust Color·Dust Scale을 채워 생성)
	//	- StepDustScale	: 달리는 걸음마다의 크기
	//	- JumpDustScale	: 점프하는 순간의 크기
	UPROPERTY(EditDefaultsOnly, Category = "FX|Dust") TObjectPtr<UNiagaraSystem> DustBurst;

	UPROPERTY(EditDefaultsOnly, Category = "FX|Dust", meta = (ClampMin = "0")) float StepDustScale = 0.3f;
	UPROPERTY(EditDefaultsOnly, Category = "FX|Dust", meta = (ClampMin = "0")) float JumpDustScale = 0.5f;

	// 착지 먼지 (발밑에서 주변으로 한 번 퍼짐)
	//	- LandDust				: 먼지 시스템 (사용자 파라미터 Dust Color·Dust Scale을 채워 생성)
	//	- LandDustScaleRange	: 크기 (떨어진 속도 LandSpeedRange에 따라, 그보다 느리면 먼지 없음)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Dust") TObjectPtr<UNiagaraSystem> LandDust;
	UPROPERTY(EditDefaultsOnly, Category = "FX|Dust") FVector2D					 LandDustScaleRange = FVector2D(0.3, 0.5);

	// 슬라이딩 먼지 (캐릭터에 붙어 움직인 거리만큼 계속 나옴, 사용자 파라미터 Dust Color를 채워 생성)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Dust") TObjectPtr<UNiagaraSystem> SlideDust;

private:
	//~ [동작]
	// 먼지 한 번 (GroundHit: 먼지가 날 바닥)
	void PlayDust(UNiagaraSystem* System, const FHitResult& GroundHit, float Scale) const;

	// 발밑에서 먼지 한 번 (점프·착지, 캐릭터 바로 아래 바닥을 찾아 재생)
	void PlayDustAtFeet(UNiagaraSystem* System, float Scale) const;

	// 슬라이딩 먼지 시작 (색을 골라 SlideDustColor에 기억, 먼지가 없는 면이면 nullptr, 켜고 끄는 때는 UpdateSlide가 정함)
	UNiagaraComponent* SpawnSlideDust();

	//~ [조회]
	// 바닥 면 종류에 맞는 먼지 색 (바닥을 못 찾았으면 기본 색)
	FLinearColor GetDustColor(const FHitResult& GroundHit) const;


	//~=====================================================================
	//~ 옷·장비 소리
	//~=====================================================================

public:
	//~ [동작]
	// 옷·장비 소리 (몸이 크게 움직일 때, 캐릭터의 PlayMotionFX가 호출, 무기 흔들림 소리와 같은 순간)
	void PlayMovement() const;

protected:
	//~ [설정]
	// 옷·장비 소리 (몸이 크게 움직일 때 + 매 걸음, 사운드 큐: 여러 소리 중 무작위, 겹침은 큐의 Concurrency: 캐릭터별 하나)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Movement")
	TObjectPtr<USoundBase> MovementSound;


	//~=====================================================================
	//~ 슬라이딩
	//~=====================================================================

protected:
	//~ [설정]
	// 미끄러지는 소리 (시작할 때 재생하고 속도에 맞춰 작아짐, 내 화면은 2D, 다른 화면은 캐릭터를 따라다니는 3D)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Slide") TObjectPtr<USoundBase> SlideSound;

private:
	//~ [동작]
	// 슬라이딩 시작·끝 감지, 소리 크기, 먼지 켜고 끄기 (모든 화면, 걸음 감지와 같은 Tick)
	void UpdateSlide(bool bSliding);

	//~ [상태]
	bool  bWasSliding	 = false;	// 이전 프레임에 슬라이딩 중이었는지
	float SlideFullSpeed = 0.f;		// 소리가 가장 클 때의 속도 (슬라이딩을 시작한 순간 실제로 잰 속도)

	TWeakObjectPtr<UAudioComponent>	  SlideAudio;			// 재생 중인 미끄러지는 소리 (크기를 바꾸고 끝날 때 끄기 위해)
	TWeakObjectPtr<UNiagaraComponent> SlideDustComponent;	// 나오고 있는 먼지 (진하기를 바꾸고 끝날 때 멈추기 위해)

	FLinearColor SlideDustColor = FLinearColor::White;		// 이번 슬라이딩 먼지의 원래 색 (바닥 면 종류, 속도에 맞춰 진하기를 줄이는 기준)


	//~=====================================================================
	//~ 파쿠르 (손 짚는 소리, 발소리는 걸음 감지가 맡음)
	//~=====================================================================

protected:
	//~ [설정]
	// 손 짚는 소리의 크기 (짚은 면의 재질별 발소리를 이 배율로 재생)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Parkour", meta = (ClampMin = "0")) float LedgeHandVolume = 0.5f;

private:
	//~ [동작]
	// 손이 턱에 닿는 순간 감지 (모든 화면, 걸음 감지와 같은 Tick)
	void UpdateLedgeHand();

	//~ [상태]
	bool bLedgeHandPlanted = false;	// 이전 프레임에 손을 짚고 있었는지


	//~=====================================================================
	//~ 재생
	//~=====================================================================

private:
	//~ [동작]
	// 효과음 재생 (내 화면 전용 2D, VolumeMultiplier: 음량 배율)
	void PlaySFX(USoundBase* Sound, float VolumeMultiplier = 1.f) const;
};

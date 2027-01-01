// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/TPSCharacterComponent.h"
#include "TPSPlayerCameraComponent.generated.h"

class  ATPSPlayerCharacter;
class  UMaterialInterface;
struct FMinimalViewInfo;

/**
 * 플레이어 카메라 (플레이어 캐릭터에만 붙임)
 *	- 어깨 너머 카메라(앉기 높이, 조준 줌), 정조준 시점, 정조준의 화면 표현, 프리룩
 *	- 스프링암과 카메라 컴포넌트는 캐릭터가 가짐, 여기서는 값을 정해 넣음
 *	- Tick을 쓰지 않음: 캐릭터의 Tick과 CalcCamera가 순서에 맞춰 부름
 */
UCLASS()
class TPSGAME_API UTPSPlayerCameraComponent : public UTPSCharacterComponent
{
	GENERATED_BODY()

public:
	UTPSPlayerCameraComponent();

private:
	// 이 컴포넌트를 가진 플레이어 캐릭터
	ATPSPlayerCharacter* GetOwnerPlayer() const;


	//~=====================================================================
	//~ 1. 어깨 너머 카메라 (앉기 높이, 조준 줌, 좌우 각도 제한)
	//~=====================================================================

public:
	//~ [동작]
	// 앉기 카메라 높이 갱신 (Tick: 부드럽게 이동, 앉기 시작·끝: DeltaSeconds 0으로 캡슐이 바뀐 만큼만 되돌림)
	void UpdateCrouchCamera(float DeltaSeconds);

	// 조준 카메라 (본인 화면 + 서버의 원격 플레이어, Tick: 조준하면 스프링암 길이를 줄임)
	void UpdateADSCamera(float DeltaSeconds);

	// 슬라이딩 중 카메라 좌우 각도 제한 (본인 화면, Tick)
	void UpdateViewLimit();

	//~ [조회]
	// 캐릭터가 스프링암·카메라를 만들 때와 조종을 시작할 때 쓰는 값
	float GetDefaultArmLength() const { return DefaultArmLength; }
	float GetDefaultFOV()		const { return DefaultFOV; }
	float GetCameraPitchMax()	const { return CameraPitchMax; }

protected:
	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float DefaultArmLength = 300.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float ADSArmLength		= 165.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float DefaultFOV		= 90.f;	// 모든 상태에서 같음 (조준할 때 바뀌면 총과 물체의 크기가 달라져 거리를 가늠하기 어려움)
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float ADSInterpSpeed	= 12.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float CameraPitchMax	= 80.f;	// 카메라(위)의 최대 각도
	UPROPERTY(EditDefaultsOnly, Category = "Camera") float MaxViewYaw		= 90.f;	// 슬라이딩 중 카메라 좌우 최대 각도 (미끄러지는 방향 기준)

	// 앉기 카메라 (서 있을 때 높이에서 CrouchCameraDrop만큼 부드럽게 내려감, 캡슐이 줄어드는 양과 무관한 최종 높이 차이)
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0")) float CrouchCameraDrop		= 40.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0")) float CrouchCameraInterpSpeed = 10.f;

private:
	//~ [상태]
	// 지금 카메라가 내려간 양 (0 = 서 있을 때 높이 ~ CrouchCameraDrop, 서버도 같은 값으로 계산 -> 사격 검증의 조준 시점이 맞음)
	float CurrentCrouchCameraDrop = 0.f;


	//~=====================================================================
	//~ 2. 화면과 조준에 쓰는 카메라 위치
	//~=====================================================================

public:
	//~ [동작]
	// 화면에 쓸 카메라 (캐릭터의 CalcCamera가 호출): 정조준이면 총의 조준기 뒤(비무장은 눈의 자리)로 옮김
	void CalcView(float DeltaTime, FMinimalViewInfo& InOutView);

	//~ [조회]
	// 카메라 위치 (어깨 너머와 정조준 시점을 ScopeAlpha로 섞은 위치, 화면과 조준 계산·서버 검증이 같은 값을 씀)
	void GetCameraLocation(FVector& OutLocation) const;

protected:
	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0")) float ScopeBlendTime = 0.1f;	// 어깨 너머 시점과 정조준 시점 사이를 옮겨 가는 시간 (초)

	// 비무장 정조준
	//	- EyeOffset		: 카메라 자리 (목 뼈에서, 보는 방향의 앞 / 오른쪽 / 위, cm), 머리 가운데의 눈높이
	//	- HeadBobScale	: 걸을 때 화면이 머리를 따라 흔들리는 비율 (0 = 거의 안 흔들림, 1 = 머리 그대로)
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope") FVector EyeOffset = FVector(0.0, 0.0, 8.8);

	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0", ClampMax = "1")) float HeadBobScale = 0.3f;

private:
	//~ [동작]
	// 비무장 정조준에서 걸을 때의 머리 흔들림을 줄임 (화면을 그리기 전마다)
	void UpdateHeadBob(float DeltaTime);

	//~ [조회]
	// 정조준 시점의 위치 (무장 = 총의 조준기 뒤, 비무장 = 눈의 자리), 조준기 소켓이 없는 무기면 false
	bool GetScopeLocation(FVector& OutLocation) const;

	// 목 뼈 위치 (발에서, 몸 방향 기준)
	FVector GetNeckOffset() const;

	//~ [상태]
	// 정조준 시점으로 옮겨 간 정도 (0 = 어깨 너머, 1 = 정조준 시점)
	float ScopeAlpha = 0.f;

	// 목의 평소 자리, 거기서 벗어난 만큼 중 카메라에서 뺄 양 (발에서, 몸 방향 기준)
	FVector NeckRest   = FVector::ZeroVector;
	FVector HeadBobCut = FVector::ZeroVector;


	//~=====================================================================
	//~ 3. 정조준: 겨누던 곳 유지 (본인 화면)
	//~=====================================================================

public:
	//~ [동작]
	// 조준 단계가 바뀌는 순간, 겨누던 곳까지의 거리를 재고 시작
	void StartAimKeep();

private:
	//~ [동작]
	// 화면을 그리기 전마다, 카메라가 옮겨 간 만큼 시점을 돌림 (정해진 시간 동안만)
	void KeepAimPoint(float DeltaTime, FMinimalViewInfo& InOutView);

	//~ [상태]
	// 남은 시간, 카메라에서 겨누던 곳까지의 거리, 지난 프레임의 카메라 자리 (캐릭터 중심에서, 보는 방향 기준)
	float	AimKeepTimeLeft  = 0.f;
	double	AimKeepDepth	 = 0.0;
	FVector LastCameraOffset = FVector::ZeroVector;


	//~=====================================================================
	//~ 4. 정조준: 화면 표현 (총의 움직임, 흐림, 머리 숨기기, 본인 화면)
	//~=====================================================================

public:
	//~ [동작]
	// 정조준 중 내 머리 숨기기 (Tick)
	void UpdateHeadVisibility();

protected:
	//~ [설정]
	// 정조준에서 총이 움직여 보이는 정도 (내 화면만, 탄착에는 영향 없음)
	//	- EyeFollowSpeed	: 눈이 총을 따라가는 빠르기 (클수록 걸음 같은 느린 움직임이 덜 보이고, 사격 같은 빠른 움직임은 남음)
	//	- EyeSideScale		: 좌우·위아래 움직임 배율 (0 = 끔)
	//	- RecoilPush		: 쏠 때 총이 눈 쪽으로 밀려오는 거리 (총구 튐 1도에 몇 cm, 0 = 끔)
	//	- PushAngle			: 밀려올 때 상하좌우로 벗어나는 최대 각도 (도, 가늠자 기준, 0 = 똑바로)
	//	- PushReturnSpeed	: 밀려온 총이 돌아가는 빠르기 (작을수록 연사 중 밀린 채로 유지됨)
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0")) float ScopeEyeFollowSpeed  = 30.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0")) float ScopeEyeSideScale    = 0.1f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0")) float ScopeRecoilPush	   = 6.5f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0")) float ScopePushAngle	   = 2.f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0")) float ScopePushReturnSpeed = 4.f;

	// 정조준에서 눈앞의 가늠자·총몸이 흐려지는 세기 (0 = 끔, 1 = 가로 2560 화면에서 가늠자가 약 10픽셀 번짐)
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope", meta = (ClampMin = "0")) float ScopeBlurStrength = 0.65f;

	// 정조준 중 내 화면에서 숨길 부분 (그림자는 그대로)
	//	- ScopeHiddenSlots		: 숨길 머티리얼 칸 이름 (캐릭터 메시의 Material Slots, 얼굴과 앞머리)
	//	- ScopeShadowMaterial	: 그동안 그 칸에 넣을 머티리얼 (화면에는 그리지 않고 그림자만 만듦)
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope") TArray<FName>				  ScopeHiddenSlots = { TEXT("M_Asuka_Face"), TEXT("M_Asuka_Hair_Front") };
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope") TObjectPtr<UMaterialInterface> ScopeShadowMaterial;

	// 머리 뼈 (비무장 정조준의 눈 자리를 재는 목 뼈를 찾는 데 씀: 머리의 부모)
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Scope") FName HeadBoneName = TEXT("CC_Base_Head");

private:
	//~ [동작]
	// 눈이 총을 늦게 따라가게 함 (화면을 그리기 전마다)
	void UpdateScopeEye(float DeltaTime, FMinimalViewInfo& InOutView);

	// 눈앞의 가늠자·총몸을 흐리게 함 (화면을 그리기 전마다)
	void UpdateScopeBlur(FMinimalViewInfo& InOutView) const;

	//~ [상태]
	// 총을 늦게 따라가는 눈의 자리 (발에서, 보는 방향 기준), 반동으로 총이 밀려와 있는 거리 (cm)
	FVector ScopeEye  = FVector::ZeroVector;
	double	ScopePush = 0.0;

	// 지금 얼굴과 앞머리를 숨겼는지 (바뀔 때만 머티리얼을 바꾸기 위해)
	bool bHeadHidden = false;


	//~=====================================================================
	//~ 5. 프리룩 (몸과 조준은 그대로 두고 카메라만 회전, 본인 화면)
	//~=====================================================================

public:
	//~ [동작]
	// 시작·끝 (끝내면 바로 원래 카메라로)
	void StartFreeLook();
	void StopFreeLook() { bFreeLook = false; }

	// 마우스로 돌린 만큼 카메라를 돌림 (프리룩 중 시점 대신 받음)
	void AddFreeLook(const FRotator& Delta);

	//~ [조회]
	bool IsFreeLooking() const { return bFreeLook; }

	// 사격 반동으로 화면이 움직이는지 (사격 컴포넌트가 화면 흔들림을 재생할 때 확인)
	bool HasViewRecoil() const { return !bFreeLook || bFreeLookRecoil; }

protected:
	//~ [설정]
	// 프리룩 중에도 사격 반동으로 화면이 올라가고 흔들릴지 (끔 = 화면만 가만히, 상체와 총의 반동은 항상 그대로)
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Free Look") bool bFreeLookRecoil = false;

private:
	//~ [동작]
	// 돌린 카메라 자리와 방향을 화면에 적용 (화면을 그리기 전마다)
	void UpdateFreeLook(FMinimalViewInfo& InOutView);

	//~ [상태]
	// 프리룩 중인지, 시작할 때의 시점, 거기서 마우스로 돌린 각도
	bool	 bFreeLook		  = false;
	FRotator FreeLookBase	  = FRotator::ZeroRotator;
	FRotator FreeLookRotation = FRotator::ZeroRotator;
};

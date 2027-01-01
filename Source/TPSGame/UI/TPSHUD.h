// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "Item/Weapon/TPSWeaponTypes.h"
#include "TPSHUD.generated.h"

class UFont;
class ATPSPlayerCharacter;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * 'Canvas'로 그리는 간단한 HUD ('UMG'로 교체하기 전까지 사용)
 */
UCLASS()
class TPSGAME_API ATPSHUD : public AHUD
{
	GENERATED_BODY()


	//~=====================================================================
	//~ 생성과 엔진 이벤트 (엔진이 부르는 순서)
	//~=====================================================================

public:
	ATPSHUD();

	virtual void BeginPlay()			  override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void DrawHUD()				  override;


	//~=====================================================================
	//~ 크로스헤어
	//~=====================================================================

private:
	//~ [동작]
	// 무장: 벌어지는 십자 / 비무장: 가운데 점
	void DrawCrosshair(float CenterX, float CenterY, bool bAiming, float DeviationAngle);
	void DrawCenterDot(float CenterX, float CenterY);


	//~=====================================================================
	//~ 총구 가림 표시 (월드에 놓는 O / X)
	//~=====================================================================

protected:
	//~ [컴포넌트]
	// 총구 가림 표시 (월드에 놓는 평면, 앞의 물체에 가려지고 맞은 면을 따라 눕힘, 메시·머티리얼은 블루프린트에서 지정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Muzzle Marker")
	TObjectPtr<UStaticMeshComponent> MuzzleMarker;

	//~ [설정]
	UPROPERTY(EditDefaultsOnly, Category = "Muzzle Marker") float		 MarkerPixelSize    = 20.f;					// 화면에서의 크기 (픽셀, 거리·시야각과 무관하게 일정)
	UPROPERTY(EditDefaultsOnly, Category = "Muzzle Marker") float		 MarkerCameraOffset = 5.f;					// 착탄 지점에서 카메라 쪽으로 당기는 거리 (cm, 피직스 에셋이 피부보다 안쪽이어도 보이게)
	UPROPERTY(EditDefaultsOnly, Category = "Muzzle Marker") FLinearColor BlockedColor		= FLinearColor::White;	// Blocked (O)
	UPROPERTY(EditDefaultsOnly, Category = "Muzzle Marker") FLinearColor TooCloseColor		= FLinearColor::Red;	// TooClose (X, 사격 불가)

private:
	//~ [동작]
	// 총구 가림 표시 배치 (Tick, 애니메이션·카메라 이동 뒤)
	void UpdateMuzzleMarker();

	//~ [상태]
	// 표시 머티리얼 (Shape: 0 = O, 1 = X / Color)
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> MarkerMaterial;

	// 마지막으로 적용한 표시 상태 (바뀔 때만 머티리얼 값 변경)
	ETPSMuzzleBlockState MarkerState = ETPSMuzzleBlockState::Clear;


	//~=====================================================================
	//~ 상태 글자 (체력, 탄약, 사격 모드, 재장전, 일어서기 불가)
	//~=====================================================================

protected:
	//~ [설정]
	// 일어서기 불가 표시 시간 (초, 천장 아래에서 일어서려고 한 순간부터)
	UPROPERTY(EditDefaultsOnly, Category = "Notice", meta = (ClampMin = "0")) float StandBlockedNoticeTime = 1.f;

private:
	//~ [동작]
	// 체력 (왼쪽 아래)
	void DrawHealth(ATPSPlayerCharacter* Player, UFont* Font);

	// 무기 (오른쪽 아래: 이름·종류, 사격 모드, 탄약 / 재장전 중이면 화면 가운데 문구)
	void DrawWeaponStatus(ATPSPlayerCharacter* Player, UFont* Font);

	// 글자를 화면 가로 가운데에 그림
	void DrawCenteredText(const FString& Text, const FLinearColor& Color, float Y, UFont* Font, float Scale);
};

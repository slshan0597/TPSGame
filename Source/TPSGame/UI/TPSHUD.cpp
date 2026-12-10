// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/TPSHUD.h"
#include "Core/TPSTypes.h"
#include "Character/TPSPlayerCharacter.h"
#include "Character/TPSHealthComponent.h"
#include "Inventory/TPSInventoryComponent.h"
#include "Weapon/TPSWeapon.h"
#include "Weapon/TPSWeaponAimComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"

/**
 * 그리기 (매 프레임마다 엔진에 의해 호출됨)
 */
void ATPSHUD::DrawHUD()
{
	Super::DrawHUD();

	if (!Canvas) return;

	UFont*				 Font	= GEngine->GetMediumFont();
	ATPSPlayerCharacter* Player = Cast<ATPSPlayerCharacter>(GetOwningPawn());

	if (!Player || Player->IsDead()) return;

	// 크로스헤어와 상태 정보를 그림
	//	'Canvas->ClipX, ClipY'	: 화면의 가로/세로 크기(픽셀) -> 절반을 곱하면 화면 정중앙 좌표
	//							: 화면 좌표는 왼쪽 위가 (0,0), 아래로 갈 수록 Y가 증가
	const ATPSWeapon* Weapon = Player->GetWeapon();

	DrawCrosshair(Canvas->ClipX * 0.5f, Canvas->ClipY * 0.5f, Player->IsADS(), Weapon ? Weapon->GetRecoilDeviation() : 0.f);
	DrawMuzzleBlockMarker(Player);
	DrawPlayerStatus(Player, Font);
}

/**
 * 크로스헤어 (적응형)
 *	- 가운데 빈 간격 = 기본(조준 4 / 비조준 8) + 반동으로 총구가 크로스헤어에서 벗어난 각도를 화면 픽셀로 바꾼 값
 *	  -> 쏘면 벌어지고 반동이 가라앉으면 원래대로 (탄이 크로스헤어에서 벗어날 수 있는 정도, 실제 탄착은 총구 방향)
 *	- 각도 -> 픽셀: 화면 가로 절반 x tan(각도) / tan(가로 시야각의 절반) (조준 중 시야각 변화도 반영)
 */
void ATPSHUD::DrawCrosshair(float CenterX, float CenterY, bool bAiming, float DeviationAngle)
{
	// 'Gap'			: 중심에서 선이 시작하는 거리
	// 'Len'			: 선 하나의 길이
	// 'FLinearColor'	: 정규화된 RGBA
	const float		   FOV	  = (PlayerOwner && PlayerOwner->PlayerCameraManager) ? PlayerOwner->PlayerCameraManager->GetFOVAngle() : 90.f;
	const float		   Spread = Canvas->ClipX * 0.5f * FMath::Tan(FMath::DegreesToRadians(DeviationAngle)) / FMath::Tan(FMath::DegreesToRadians(FOV * 0.5f));
	const float		   Gap	  = (bAiming ? 4.f : 8.f) + Spread;		// 조준 시 크로스헤어가 좁아짐, 반동만큼 벌어짐
	const float		   Len	  = 10.f;
	const FLinearColor Color  = FLinearColor::White;

	// 가운데를 비워 둔('Gap' 만큼) 십자가 선('Len' 길이)을 그림
	//		|
	//	-		-
	//		|
	DrawLine(CenterX - Gap - Len, CenterY,			   CenterX - Gap,		CenterY,			 Color, 2.f);	// 왼쪽
	DrawLine(CenterX + Gap,		  CenterY,			   CenterX + Gap + Len, CenterY,			 Color, 2.f);	// 오른쪽
	DrawLine(CenterX,			  CenterY - Gap - Len, CenterX,				CenterY - Gap,		 Color, 2.f);	// 위
	DrawLine(CenterX,			  CenterY + Gap,	   CenterX,				CenterY + Gap + Len, Color, 2.f);	// 아래
}

/**
 * 총구 가림 표시 (무기가 준비된 상태에서만)
 *	- Blocked	: 막힌 지점에 흰색 'O'
 *	- TooClose	: 막힌 지점에 빨간색 'X'
 *	- 달리기/공중/재장전 등 사격 불가 상태는 총을 내려 총구 방향이 조준과 무관하므로 표시하지 않음 (검사도 생략)
 *	- 임시: 달리기 판정이지만 실제 속도가 걷기 속도보다 느린 경우(벽에 막힘 등)는 표시 (달리기 판정이 입력 기준이라 생기는 문제, 판정 개선 시 제거)
 */
void ATPSHUD::DrawMuzzleBlockMarker(ATPSPlayerCharacter* Player)
{
	const ATPSWeapon* Weapon = Player->GetWeapon();

	const bool bSlowSprint = Player->IsSprintActive() && Player->GetVelocity().Size2D() < Player->GetDefaultWalkSpeed();	// 임시

	if (!Weapon || !(Player->IsWeaponReady() || bSlowSprint)) return;

	FVector					   BlockPoint;
	const ETPSMuzzleBlockState State = Weapon->GetAimComponent()->GetMuzzleBlockState(BlockPoint);

	if (State == ETPSMuzzleBlockState::Clear) return;

	// 'Project'	: 월드 좌표 -> 화면 좌표, 카메라 뒤면 Z가 0
	const FVector Screen = Project(BlockPoint);

	if (Screen.Z <= 0.f) return;

	const float Size = 8.f;

	if (State == ETPSMuzzleBlockState::TooClose)
	{
		const FLinearColor Color = FLinearColor::Red;

		DrawLine(Screen.X - Size, Screen.Y - Size, Screen.X + Size, Screen.Y + Size, Color, 2.f);	// '\'
		DrawLine(Screen.X - Size, Screen.Y + Size, Screen.X + Size, Screen.Y - Size, Color, 2.f);	// '/'
	}
	else
	{
		// 원을 16개의 짧은 선으로 그림
		const FLinearColor Color	= FLinearColor::White;
		const int32		   Segments = 16;

		for (int32 i = 0; i < Segments; ++i)
		{
			const float A0 = 2.f * PI * i / Segments;
			const float A1 = 2.f * PI * (i + 1) / Segments;

			DrawLine(
				Screen.X + FMath::Cos(A0) * Size,
				Screen.Y + FMath::Sin(A0) * Size,
				Screen.X + FMath::Cos(A1) * Size,
				Screen.Y + FMath::Sin(A1) * Size,
				Color,
				2.f);
		}
	}
}

// 글자를 화면 "가로 가운데"에 그리는 도우미 함수
void ATPSHUD::DrawCenteredText(const FString& Text, const FLinearColor& Color, float Y, UFont* Font, float Scale)
{
	float Width = 0.f, Height = 0.f;

	// 해당 폰트와 스케일로 글자를 그렸을 때의 너비와 높이를 미리 잼
	GetTextSize(Text, Width, Height, Font, Scale);

	// 화면 중앙에서 글자 너비의 절반만큼 왼쪽에서 시작 -> 글자의 가운데가 화면 중앙에 옴
	DrawText(Text, Color, Canvas->ClipX * 0.5f - Width * 0.5f, Y, Font, Scale);
}

// 체력과 탄약
void ATPSHUD::DrawPlayerStatus(ATPSPlayerCharacter* Player, UFont* Font)
{
	const float Bottom = Canvas->ClipY - 80.f;

	// 체력 표시
	if (const UTPSHealthComponent* Health = Player->GetHealthComponent())
	{
		// 현재 체력 비율
		const float Ratio = (Health->GetMaxHealth() > 0.f) ? (Health->GetHealth() / Health->GetMaxHealth()) : 0.f;

		DrawText(
			FString::Printf(TEXT("HP  %.0f / %.0f"), Health->GetHealth(), Health->GetMaxHealth()),	// 글자, '%.0f' : 소수점을 제거하여 출력
			FLinearColor::LerpUsingHSV(FLinearColor::Red, FLinearColor::Green, Ratio),				// 색, 체력 비율에 따른 그라데이션 효과
			40.f,		// X
			Bottom,		// Y
			Font,		// 폰트
			1.5f		// 크기 배율
		);
	}

	// 탄약 표시
	if (const ATPSWeapon* Weapon = Player->GetWeapon())
	{
		const UTPSInventoryComponent* Inventory = Player->GetInventory();
		const int32					  Reserve	= Inventory ? Inventory->GetAmmo(Weapon->GetAmmoType()) : 0;
		const FString				  AmmoText  = FString::Printf(TEXT("%d / %d  %s"), Weapon->GetCurrentAmmo(), Reserve, TPSAmmoTypeName(Weapon->GetAmmoType()));

		// 화면 오른쪽 아래에 노란색으로 그림
		// X를 "화면 너비 - 340"으로 정해서, 화면 크기가 달라도 오른쪽 가장자리에서 일정한 위치에 표시
		DrawText(AmmoText, FLinearColor::Yellow, Canvas->ClipX - 340.f, Bottom, Font, 1.5f);

		// 재장전 중이면 화면 가운데보다 조금 아래(세로 60%)에 따로 표시
		if (Player->GetActionState() == ETPSActionState::Reloading)
		{
			DrawCenteredText(TEXT("RELOADING..."), FLinearColor::Yellow, Canvas->ClipY * 0.6f, Font, 1.5f);
		}
	}
}

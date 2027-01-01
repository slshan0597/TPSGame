// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/TPSHUD.h"
#include "Character/TPSCharacterTypes.h"
#include "Character/Movement/TPSCharacterMoveStateComponent.h"
#include "Character/Player/TPSPlayerCharacter.h"
#include "Character/Status/TPSCharacterHealthComponent.h"
#include "Inventory/TPSInventoryComponent.h"
#include "Item/TPSItemData.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/TPSWeaponAimComponent.h"
#include "Item/Weapon/Action/TPSWeaponFireComponent.h"
#include "Item/Weapon/Feed/TPSWeaponAmmoComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/CollisionProfile.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"

ATPSHUD::ATPSHUD()
{
	// 총구 가림 표시는 애니메이션(총구 위치)·카메라 이동이 끝난 뒤 배치 (DrawHUD는 월드를 그린 뒤라 한 프레임 늦음)
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup	  = TG_PostUpdateWork;

	// HUD 액터는 기본적으로 숨김 -> 컴포넌트가 화면에 그려지도록 해제 (표시 여부는 컴포넌트 Visibility로)
	SetHidden(false);

	MuzzleMarker  = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MuzzleMarker"));
	RootComponent = MuzzleMarker;

	MuzzleMarker->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	MuzzleMarker->SetCastShadow(false);
	MuzzleMarker->SetReceivesDecals(false);
	MuzzleMarker->SetVisibility(false);
}

void ATPSHUD::BeginPlay()
{
	Super::BeginPlay();

	// 상태(O / X)·색을 바꿀 수 있도록 머티리얼 인스턴스 생성 (블루프린트에서 지정한 머티리얼 기준)
	if (MuzzleMarker->GetMaterial(0)) MarkerMaterial = MuzzleMarker->CreateAndSetMaterialInstanceDynamic(0);
}

void ATPSHUD::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateMuzzleMarker();
}

/**
 * 그리기 (매 프레임마다 엔진에 의해 호출됨)
 */
void ATPSHUD::DrawHUD()
{
	Super::DrawHUD();

	if (!Canvas) return;

	UFont* Font = GEngine->GetMediumFont();
	ATPSPlayerCharacter* Player = Cast<ATPSPlayerCharacter>(GetOwningPawn());

	if (!Player || Player->IsDead()) return;

	// 크로스헤어와 상태 정보를 그림
	//	'Canvas->ClipX, ClipY'	: 화면의 가로/세로 크기(픽셀) -> 절반을 곱하면 화면 정중앙 좌표
	//							: 화면 좌표는 왼쪽 위가 (0,0), 아래로 갈 수록 Y가 증가
	const ATPSWeapon* Weapon = Player->GetWeapon();

	// 크로스헤어: 무장은 십자, 비무장은 점 (넣고 꺼낼 때는 손에 든 무기가 바뀌는 체크포인트에 전환)
	//	- 그리지 않을 때: 프리룩(화면 가운데가 조준점이 아님), 정조준(무장은 총의 조준기로 겨눔, 비무장도 같게)
	if (!Player->IsFreeLooking() && !Player->IsScoped())
	{
		const float CenterX = Canvas->ClipX * 0.5f;
		const float CenterY = Canvas->ClipY * 0.5f;

		if (Weapon) DrawCrosshair(CenterX, CenterY, Player->IsADS(), Weapon->GetFireComponent()->GetRecoilDeviation());
		else		DrawCenterDot(CenterX, CenterY);
	}

	DrawHealth(Player, Font);
	DrawWeaponStatus(Player, Font);

	// 일어서기 불가 (천장에 막힘, 재장전 표시(세로 60%) 아래)
	if (Player->GetMoveStateComponent()->GetTimeSinceStandBlocked() < StandBlockedNoticeTime)
	{
		DrawCenteredText(TEXT("CAN'T STAND UP"), FLinearColor::Red, Canvas->ClipY * 0.66f, Font, 1.5f);
	}
}


//======================================================================
// 크로스헤어
//======================================================================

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
	DrawLine(CenterX - Gap - Len, CenterY, CenterX - Gap, CenterY, Color, 2.f);	// 왼쪽
	DrawLine(CenterX + Gap, CenterY, CenterX + Gap + Len, CenterY, Color, 2.f);	// 오른쪽
	DrawLine(CenterX, CenterY - Gap - Len, CenterX, CenterY - Gap, Color, 2.f);	// 위
	DrawLine(CenterX, CenterY + Gap, CenterX, CenterY + Gap + Len, Color, 2.f);	// 아래
}

// 비무장 크로스헤어 (화면 가운데 점)
void ATPSHUD::DrawCenterDot(float CenterX, float CenterY)
{
	constexpr float DotSize = 4.f;	// 점의 크기 (픽셀)

	DrawRect(FLinearColor::White, CenterX - DotSize * 0.5f, CenterY - DotSize * 0.5f, DotSize, DotSize);
}


//======================================================================
// 총구 가림 표시 (월드에 놓는 O / X)
//======================================================================

/**
 * 총구 가림 표시 (무기가 준비된 상태에서만)
 *	- Blocked	: 탄이 맞을 곳에 흰색 'O' / TooClose : 빨간색 'X' (머티리얼 Shape·Color)
 *	- 월드에 놓는 평면: 맞은 면의 법선을 따라 눕히고, 앞에 있는 물체(다리·엄폐물)에 가려짐
 *	- 위치: 착탄 지점에서 카메라 쪽으로 MarkerCameraOffset (카메라를 향한 선 위라 화면 위치는 그대로, 깊이만 앞으로)
 *	- 크기: 화면에서 MarkerPixelSize 픽셀 (깊이 x 2 x tan(시야각 절반) / 화면 너비 = 픽셀 하나의 월드 크기)
 *	- 실제로 쏠 수 있을 때만 표시: 달리기·공중·파쿠르·재장전 등 사격 불가 상태와 그 뒤의 준비 시간에는 총구 방향이 조준과 무관함 (검사도 생략)
 */
void ATPSHUD::UpdateMuzzleMarker()
{
	ETPSMuzzleBlockState State = ETPSMuzzleBlockState::Clear;
	FVector				 BlockPoint;
	FVector				 BlockNormal;
	FVector				 ViewLocation;
	FVector				 ViewDirection;

	const ATPSPlayerCharacter* Player = Cast<ATPSPlayerCharacter>(GetOwningPawn());
	const ATPSWeapon*		   Weapon = Player ? Player->GetWeapon() : nullptr;

	if (Weapon && !Player->IsDead() && Player->IsWeaponReady() && !Player->IsFreeLooking())
	{
		const UTPSWeaponAimComponent* Aim = Weapon->GetAimComponent();

		State = Aim->GetMuzzleBlockState(BlockPoint, BlockNormal);

		Aim->GetAimView(ViewLocation, ViewDirection);
	}

	int32 ViewportWidth  = 0;
	int32 ViewportHeight = 0;

	if (PlayerOwner) PlayerOwner->GetViewportSize(ViewportWidth, ViewportHeight);

	const UStaticMesh* MarkerMesh = MuzzleMarker->GetStaticMesh();

	if (State == ETPSMuzzleBlockState::Clear || ViewportWidth <= 0 || !MarkerMesh)
	{
		MuzzleMarker->SetVisibility(false);

		return;
	}

	// 모양·색 (상태가 바뀔 때만)
	if (State != MarkerState && MarkerMaterial)
	{
		const bool bTooClose = (State == ETPSMuzzleBlockState::TooClose);

		MarkerMaterial->SetScalarParameterValue(TEXT("Shape"), bTooClose ? 1.f : 0.f);
		MarkerMaterial->SetVectorParameterValue(TEXT("Color"), bTooClose ? TooCloseColor : BlockedColor);
	}

	MarkerState = State;

	// 위치: 카메라 쪽으로 당김 (착탄 지점과 카메라 사이 거리의 절반을 넘지 않게)
	const FVector ToView   = ViewLocation - BlockPoint;
	const FVector Location = BlockPoint + ToView.GetSafeNormal() * FMath::Min(MarkerCameraOffset, static_cast<float>(ToView.Size()) * 0.5f);

	// 방향: 평면의 위(+Z)를 맞은 면의 법선으로 (법선이 없으면 카메라를 향함)
	const FVector Normal = BlockNormal.IsNearlyZero() ? -ViewDirection : BlockNormal;

	// 크기: 화면에서 일정한 픽셀
	const float FOV		  = (PlayerOwner && PlayerOwner->PlayerCameraManager) ? PlayerOwner->PlayerCameraManager->GetFOVAngle() : 90.f;
	const float Depth	  = FMath::Max(static_cast<float>(FVector::DotProduct(Location - ViewLocation, ViewDirection)), 1.f);
	const float WorldSize = 2.f * Depth * FMath::Tan(FMath::DegreesToRadians(FOV * 0.5f)) * MarkerPixelSize / ViewportWidth;
	const float MeshSize  = FMath::Max(static_cast<float>(MarkerMesh->GetBounds().BoxExtent.X) * 2.f, 1.f);	// 엔진 Plane = 100cm

	MuzzleMarker->SetWorldLocationAndRotation(Location, FRotationMatrix::MakeFromZ(Normal).Rotator());
	MuzzleMarker->SetWorldScale3D(FVector(WorldSize / MeshSize));
	MuzzleMarker->SetVisibility(true);
}


//======================================================================
// 상태 글자 (체력, 탄약, 사격 모드, 재장전, 일어서기 불가)
//======================================================================

// 체력 (왼쪽 아래)
void ATPSHUD::DrawHealth(ATPSPlayerCharacter* Player, UFont* Font)
{
	const UTPSCharacterHealthComponent* Health = Player->GetHealthComponent();

	if (!Health) return;

	// 현재 체력 비율
	const float Ratio = (Health->GetMaxHealth() > 0.f) ? (Health->GetHealth() / Health->GetMaxHealth()) : 0.f;

	DrawText(
		FString::Printf(TEXT("HP  %.0f / %.0f"), Health->GetHealth(), Health->GetMaxHealth()),	// 글자, '%.0f' : 소수점을 제거하여 출력
		FLinearColor::LerpUsingHSV(FLinearColor::Red, FLinearColor::Green, Ratio),				// 색, 체력 비율에 따른 그라데이션 효과
		40.f,					// X
		Canvas->ClipY - 80.f,	// Y
		Font,					// 폰트
		1.5f					// 크기 배율
	);
}

/**
 * 무기 (오른쪽 아래, 위에서부터 이름·종류 -> 사격 모드 -> 탄약)
 *	- X를 "화면 너비 - 340"으로 정해서, 화면 크기가 달라도 오른쪽 가장자리에서 일정한 위치에 표시
 *	- 재장전 중이면 화면 가운데보다 조금 아래(세로 60%)에 따로 표시
 */
void ATPSHUD::DrawWeaponStatus(ATPSPlayerCharacter* Player, UFont* Font)
{
	const ATPSWeapon* Weapon = Player->GetWeapon();

	if (!Weapon) return;

	const float Left   = Canvas->ClipX - 340.f;
	const float Bottom = Canvas->ClipY - 80.f;

	// 무기 이름 (비어 있으면 클래스 이름 -> 무기 BP에 이름을 넣지 않은 것을 알 수 있게)
	const FString WeaponName = Weapon->GetDisplayName().IsEmpty() ? Weapon->GetClass()->GetName() : Weapon->GetDisplayName().ToString();

	// 총기 종류
	const TCHAR* TypeText = TEXT("");

	switch (Weapon->GetWeaponType())
	{
	case ETPSWeaponType::AssaultRifle: TypeText = TEXT("ASSAULT RIFLE"); break;
	default:															 break;
	}

	// 사격 모드
	const TCHAR* FireModeText = TEXT("SAFE");

	switch (Weapon->GetFireComponent()->GetFireMode())
	{
	case ETPSFireMode::Semi:  FireModeText = TEXT("SEMI");  break;
	case ETPSFireMode::Burst: FireModeText = TEXT("BURST"); break;
	case ETPSFireMode::Auto:  FireModeText = TEXT("AUTO");  break;
	default:												break;
	}

	// 총에 든 탄 (탄창 + 약실)
	//	- 탄창 크기보다 많으면 넘친 만큼 '+' (ex_ '30+1'), 아니면 탄 수만 (ex_ '30', '0')
	//	- 탄창이 없으면 '-' (사격 불가)
	const UTPSWeaponAmmoComponent* Ammo		  = Weapon->GetAmmoComponent();
	const int32					   Loaded	  = Ammo->GetCurrentAmmo();
	const int32					   Size		  = Ammo->GetMagazineSize();
	const FString				   LoadedText = !Ammo->HasMagazine() ? FString(TEXT("-"))
		: Loaded > Size ? FString::Printf(TEXT("%d+%d"), Size, Loaded - Size)
		: FString::FromInt(Loaded);

	// 예비 탄약
	const UTPSInventoryComponent* Inventory = Player->GetInventory();
	const int32					  Reserve   = Inventory ? Inventory->GetAmmo(Weapon->GetAmmoType()) : 0;

	// 탄약 이름: 탄약 아이템의 표시 이름 (비어 있으면 에셋 이름, 탄약 아이템이 없으면 '-')
	const UTPSItemData* AmmoItem = Weapon->GetAmmoItem();
	const FString		AmmoName = !AmmoItem ? FString(TEXT("-"))
		: AmmoItem->DisplayName.IsEmpty() ? AmmoItem->GetName()
		: AmmoItem->DisplayName.ToString();

	DrawText(FString::Printf(TEXT("%s  %s"), *WeaponName, TypeText), FLinearColor::Yellow, Left, Bottom - 70.f, Font, 1.2f);
	DrawText(FireModeText, FLinearColor::Yellow, Left, Bottom - 35.f, Font, 1.2f);
	DrawText(FString::Printf(TEXT("%s / %d  %s"), *LoadedText, Reserve, *AmmoName), FLinearColor::Yellow, Left, Bottom, Font, 1.5f);

	if (Player->GetActionState() == ETPSActionState::Reloading)
	{
		DrawCenteredText(TEXT("RELOADING..."), FLinearColor::Yellow, Canvas->ClipY * 0.6f, Font, 1.5f);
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

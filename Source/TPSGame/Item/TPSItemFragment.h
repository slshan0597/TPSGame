// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "TPSItemFragment.generated.h"

/**
 * 아이템 조각(Fragment)의 부모
 *	- 아이템 데이터 에셋('UTPSItemData')에 붙이는 "부품"
 *	- 아이템 종류마다 필요한 고유 데이터는 이 클래스를 상속한 조각으로 만들고, 그 조각을 쓰는 패키지에 둠
 *	- ex) 탄약 조각(UTPSAmmoFragment) -> Item/Ammo 폴더
 *
 *	- 'Abstract'			: 이 부모 자체는 에디터 드롭다운에 나오지 않음 (자식 조각만 고를 수 있음)
 *	- 'DefaultToInstanced'	: 이 타입의 변수는 "다른 에셋 참조"가 아니라 "소유한 객체"로 취급됨
 *	- 'EditInlineNew'		: 에디터의 배열 칸에서 클래스를 골라 그 자리에서 새 객체를 만들고 값을 바로 편집할 수 있음
 *	- 'CollapseCategories'	: 조각 안의 Category 묶음을 펼치지 않고 한 덩어리로 보여 줌
 */
UCLASS(Abstract, DefaultToInstanced, EditInlineNew, CollapseCategories)
class TPSGAME_API UTPSItemFragment : public UObject
{
	GENERATED_BODY()
};

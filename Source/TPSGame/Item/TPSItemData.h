// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Item/TPSItemFragment.h"
#include "TPSItemData.generated.h"

/**
 * 아이템 정의(데이터 에셋)
 *	- 에디터에서 'Data Asset'으로 만들어 아이템 종류마다 하나씩 둠 (ex_ 'DA_Ammo_545x39')
 *	- 모든 아이템의 공통 정보만 직접 가지고, 종류별 고유 정보는 조각(Fragment)으로 붙임
 *	- 현재는 뼈대만 둠 (줍기 메시·가치·겹침 수 등은 해당 단계에서 추가, 작업 문서 보류표 참고)
 */
UCLASS(BlueprintType)		// 'BlueprintType'	: 블루프린트에서 이 타입의 변수를 만들 수 있게 함
class TPSGAME_API UTPSItemData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// 사용자에게 보여 주는 이름
	//	- 'FText'	: 다국어 번역을 지원하는 표시용 글자
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item")
	FText DisplayName;

	/**
	 * 조각(Fragment) 목록
	 *	- 아이템 종류별 고유 데이터는 상속이 아닌 이 배열에 조각을 붙여서 표현함
	 *	- 'Instanced'	: 각 원소가 다른 에셋을 가리키는 참조가 아니라, 이 데이터 에셋 안에 직접 만들어져 함께 저장되는 객체가 됨
	 *					: 에디터에서 '+' 후 드롭다운으로 조각 클래스를 고르면 그 자리에서 값을 편집할 수 있음
	 */
	UPROPERTY(EditDefaultsOnly, Instanced, BlueprintReadOnly, Category = "Item")
	TArray<TObjectPtr<UTPSItemFragment>> Fragments;

	// 원하는 종류의 조각을 찾아서 반환, 없으면 'nullptr'
	//	- ex) const UTPSWeaponAmmoFragment* Ammo = Item->FindFragment<UTPSWeaponAmmoFragment>();
	template<typename T>
	const T* FindFragment() const
	{
		static_assert(TIsDerivedFrom<T, UTPSItemFragment>::Value, "T must derive from UTPSItemFragment");

		for (const UTPSItemFragment* Fragment : Fragments)
			if (const T* Typed = Cast<T>(Fragment))
				return Typed;

		return nullptr;
	}
};

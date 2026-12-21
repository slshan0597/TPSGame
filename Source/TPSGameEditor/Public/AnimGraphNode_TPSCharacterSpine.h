// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "AnimGraphNode_SkeletalControlBase.h"
#include "Character/Animation/AnimNode_TPSCharacterSpine.h"
#include "AnimGraphNode_TPSCharacterSpine.generated.h"

/**
 * 상체 조준 보정 노드의 AnimGraph 편집용 껍데기 (에디터 전용, 실제 계산은 FAnimNode_TPSCharacterSpine)
 */
UCLASS()
class TPSGAMEEDITOR_API UAnimGraphNode_TPSCharacterSpine : public UAnimGraphNode_SkeletalControlBase
{
	GENERATED_BODY()

public:
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText()							   const override;

protected:
	virtual		  FText							 GetControllerDescription() const override;
	virtual const FAnimNode_SkeletalControlBase* GetNode()				    const override { return &Node; }

private:
	UPROPERTY(EditAnywhere, Category = "Settings")
	FAnimNode_TPSCharacterSpine Node;
};

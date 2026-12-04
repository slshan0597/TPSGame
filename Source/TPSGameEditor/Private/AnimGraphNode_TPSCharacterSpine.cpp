// Fill out your copyright notice in the Description page of Project Settings.


#include "AnimGraphNode_TPSCharacterSpine.h"

// 'LOCTEXT'	: 에디터에 표시할 문자열 (번역 가능한 텍스트), 이 파일에서 쓸 이름 공간을 지정
#define LOCTEXT_NAMESPACE "AnimGraphNode_TPSCharacterSpine"

FText UAnimGraphNode_TPSCharacterSpine::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("NodeTitle", "TPS Spine Aim");
}

FText UAnimGraphNode_TPSCharacterSpine::GetTooltipText() const
{
	return LOCTEXT("NodeTooltip", "총 방향이 조준점을 향하도록 상체를 돌림 (이번 프레임 자세 기준)");
}

FText UAnimGraphNode_TPSCharacterSpine::GetControllerDescription() const
{
	return LOCTEXT("ControllerDescription", "TPS Spine Aim");
}

#undef LOCTEXT_NAMESPACE

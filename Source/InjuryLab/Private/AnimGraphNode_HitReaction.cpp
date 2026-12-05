#include "AnimGraphNode_HitReaction.h"
#if WITH_EDITORONLY_DATA
#define LOCTEXT_NAMESPACE "InjuryLabAnimNode"

FText UAnimGraphNode_HitReaction::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
    return LOCTEXT("HitReactionNodeTitle", "Hit Reaction");
}

FText UAnimGraphNode_HitReaction::GetTooltipText() const
{
    return LOCTEXT("HitReactionNodeTooltip", "按受击方向偏移多根骨骼，偏移量来自所在 Actor 的 Hit Reaction 组件。");
}

FString UAnimGraphNode_HitReaction::GetNodeCategory() const
{
    return TEXT("InjuryLab");
}

#undef LOCTEXT_NAMESPACE
#endif

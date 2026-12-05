#pragma once
#include "CoreMinimal.h"
#include "AnimGraphNode_SkeletalControlBase.h"
#include "HitReactionAnimNode.h"
#include "AnimGraphNode_HitReaction.generated.h"

// 动画图里的“受击反应”节点：一个节点接管所有受击骨骼的偏移。
UCLASS()
class UAnimGraphNode_HitReaction : public UAnimGraphNode_SkeletalControlBase
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category=Settings)
    FAnimNode_HitReaction Node;

    // 基类把 GetNode 声明成纯虚，必须实现，否则加节点时直接崩。
    virtual const FAnimNode_SkeletalControlBase* GetNode() const override { return &Node; }
    virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
    virtual FText GetTooltipText() const override;
    virtual FString GetNodeCategory() const override;
};
#pragma once
#include "CoreMinimal.h"
#if WITH_EDITORONLY_DATA
#include "AnimGraphNode_SkeletalControlBase.h"
#include "HitReactionAnimNode.h"
#endif
#include "AnimGraphNode_HitReaction.generated.h"
#if WITH_EDITORONLY_DATA

/**
 * 动画图里的“受击反应”节点：一个节点接管所有受击骨骼的偏移。
 *
 * 为什么放在运行时模块而不是编辑器模块：
 * 编辑器打开工程时，资产会在 InjuryLabEditor 模块加载前就读进来（实测早 300ms 左右），
 * 那时 /Script/InjuryLabEditor 还不存在，节点引用解析失败（VerifyImport 警告）→ 节点被丢弃、下次打开就消失。
 * 运行时模块一定是第一个加载的，放在这里的类永远能被解析到。
 * 用 WITH_EDITORONLY_DATA 包住，打包时整块不参与编译。
 */
UCLASS()
class INJURYLAB_API UAnimGraphNode_HitReaction : public UAnimGraphNode_SkeletalControlBase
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
#endif

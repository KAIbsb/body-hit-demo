#pragma once
#include "CoreMinimal.h"
#include "BoneControllers/AnimNode_SkeletalControlBase.h"
#include "HitReactionAnimNode.generated.h"

/**
 * 受击反应动画节点：一个节点处理所有参与受击偏移的骨骼，不需要每根骨骼一个 Modify Bone。
 * 偏移量由所在 Actor 上的 UHitReactionComponent 提供，弹簧状态在游戏线程更新，这里只在更新阶段拷一份给求值线程。
 */
USTRUCT(BlueprintInternalUseOnly)
struct INJURYLAB_API FAnimNode_HitReaction : public FAnimNode_SkeletalControlBase
{
    GENERATED_BODY()
    // 参与受击偏移的骨骼。命中哪根就动哪根，没命中的保持在 0。
    UPROPERTY(EditAnywhere, Category="Bones", meta=(DisplayName="参与骨骼"))
    TArray<FBoneReference> Bones;

    // 腿部 IK：命中腿时躯干/髋会动，但脚保持站立位置，只让膝盖顶出。
    UPROPERTY(EditAnywhere, Category="Legs")
    bool bKeepFeetPlanted = true;
    // 脚允许被带动的比例：0 = 完全钉住，1 = 完全跟随骨骼旋转。
    UPROPERTY(EditAnywhere, Category="Legs", meta=(ClampMin="0", ClampMax="1"))
    float FootSlip = 0.1f;
    UPROPERTY(EditAnywhere, Category="Legs") FBoneReference LeftThigh;
    UPROPERTY(EditAnywhere, Category="Legs") FBoneReference LeftCalf;
    UPROPERTY(EditAnywhere, Category="Legs") FBoneReference LeftFoot;
    UPROPERTY(EditAnywhere, Category="Legs") FBoneReference RightThigh;
    UPROPERTY(EditAnywhere, Category="Legs") FBoneReference RightCalf;
    UPROPERTY(EditAnywhere, Category="Legs") FBoneReference RightFoot;

    FAnimNode_HitReaction();

    virtual void InitializeBoneReferences(const FBoneContainer& RequiredBones) override;
    virtual bool IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones) override;
    virtual void UpdateInternal(const FAnimationUpdateContext& Context) override;
    virtual void EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms) override;
private:
    // 游戏线程写、求值线程读，因此必须是纯值类型的副本。
    TArray<FRotator> CachedRotations;
    FRotator OffsetForBone(FName BoneName) const;
    // 用双骨骼 IK 把踝关节拉回站立位置，膝盖朝原弯膝平面顶出。
    void SolveLeg(FComponentSpacePoseContext& Output, const FBoneReference& Thigh, const FBoneReference& Calf, const FBoneReference& Foot, TArray<FBoneTransform>& OutBoneTransforms) const;
};
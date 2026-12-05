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

    // 初始化时自动补齐默认人形骨骼（头、颈 1/2、脊柱 1-5、锁骨、上肢、下肢、脚掌）。
    // 老资产里存的骨骼表可能不完整，开着这个就不用逐个动画蓝图手动加。
    UPROPERTY(EditAnywhere, Category="Bones", meta=(DisplayName="自动补齐人形骨骼"))
    bool bAppendDefaultHumanoidBones = true;

    // 腿部 IK：命中腿时脚踩在原地，改成“膝盖弯曲、身体微沉”，而不是整条腿摆动。
    UPROPERTY(EditAnywhere, Category="Legs", meta=(DisplayName="启用腿部 IK"))
    bool bKeepFeetPlanted = true;
    // 屈膝角度 = 弹簧角度 × 该倍率。腿直着站着时膝盖没有弯曲余地，所以需要放大。
    UPROPERTY(EditAnywhere, Category="Legs", meta=(DisplayName="屈膝倍率", ClampMin="0.0", ClampMax="5.0"))
    float LegBendScale = 1.8f;
    // 单次受击最多弯多少度；太大就会出现明显下蹲。
    UPROPERTY(EditAnywhere, Category="Legs", meta=(DisplayName="最大屈膝角度", ClampMin="0.0", ClampMax="90.0"))
    float MaxLegBendDegrees = 35.f;
    // 屈膝造成的“缩短”由髋下沉和脚跟抬起分摊：0 = 脚完全钉在原点，髋扛全部；1 = 髋不动，脚抬全部。
    UPROPERTY(EditAnywhere, Category="Legs", meta=(DisplayName="髋下沉占比", ClampMin="0.0", ClampMax="1.0"))
    float HipDropShare = 0.4f;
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
    TArray<float> CachedAngles;
    TArray<FVector> CachedPoles;
    FRotator OffsetForBone(FName BoneName) const;
    float AngleForBone(FName BoneName) const;
    FVector PoleForBone(FName BoneName) const;
    // 命中腿时用双骨骼 IK 把脚钉在原地，膝盖朝冲击方向顶出，缺的腿长由髋下沉和脚跟抬起补。
    void SolveLeg(FComponentSpacePoseContext& Output, const FBoneReference& Thigh, const FBoneReference& Calf, const FBoneReference& Foot, TArray<FBoneTransform>& OutBoneTransforms) const;
};
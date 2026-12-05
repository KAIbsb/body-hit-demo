#include "HitReactionAnimNode.h"
#include "HitReactionComponent.h"
#include "Animation/AnimInstanceProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"

FAnimNode_HitReaction::FAnimNode_HitReaction()
{
    // 默认覆盖人形常用骨骼；命中哪根就动哪根，多余的节点开销可以忽略。
    const TCHAR* Defaults[] = {
        TEXT("head"), TEXT("neck_01"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"),
        TEXT("clavicle_l"), TEXT("clavicle_r"), TEXT("upperarm_l"), TEXT("upperarm_r"),
        TEXT("lowerarm_l"), TEXT("lowerarm_r"), TEXT("hand_l"), TEXT("hand_r"),
        TEXT("thigh_l"), TEXT("thigh_r"), TEXT("calf_l"), TEXT("calf_r"), TEXT("foot_l"), TEXT("foot_r") };
    for (const TCHAR* Name : Defaults)
    {
        FBoneReference& Ref = Bones.AddDefaulted_GetRef();
        Ref.BoneName = FName(Name);
    }
    LeftThigh.BoneName = TEXT("thigh_l");
    LeftCalf.BoneName = TEXT("calf_l");
    LeftFoot.BoneName = TEXT("foot_l");
    RightThigh.BoneName = TEXT("thigh_r");
    RightCalf.BoneName = TEXT("calf_r");
    RightFoot.BoneName = TEXT("foot_r");
}

FRotator FAnimNode_HitReaction::OffsetForBone(FName BoneName) const
{
    for (int32 Index = 0; Index < Bones.Num() && Index < CachedRotations.Num(); ++Index)
        if (Bones[Index].BoneName == BoneName) return CachedRotations[Index];
    return FRotator::ZeroRotator;
}

void FAnimNode_HitReaction::InitializeBoneReferences(const FBoneContainer& RequiredBones)
{
    for (FBoneReference& Bone : Bones) Bone.Initialize(RequiredBones);
    CachedRotations.SetNumZeroed(Bones.Num());
}

bool FAnimNode_HitReaction::IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones)
{
    for (const FBoneReference& Bone : Bones)
        if (Bone.IsValidToEvaluate(RequiredBones)) return true;
    return false;
}

void FAnimNode_HitReaction::UpdateInternal(const FAnimationUpdateContext& Context)
{
    // 弹簧状态由游戏线程的组件持有，这里拷一份，求值线程只读自己的副本。
    const UHitReactionComponent* Component = nullptr;
    if (Context.AnimInstanceProxy)
    {
        if (const USkeletalMeshComponent* Mesh = Context.AnimInstanceProxy->GetSkelMeshComponent())
            if (const AActor* Owner = Mesh->GetOwner())
                Component = Owner->FindComponentByClass<UHitReactionComponent>();
    }
    CachedRotations.SetNum(Bones.Num());
    for (int32 Index = 0; Index < Bones.Num(); ++Index)
    {
        CachedRotations[Index] = Component && Bones[Index].IsValidToEvaluate()
            ? Component->GetBoneRotationOffset(Bones[Index].BoneName)
            : FRotator::ZeroRotator;
    }
}

void FAnimNode_HitReaction::EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms)
{
    const FBoneContainer& RequiredBones = Output.Pose.GetPose().GetBoneContainer();
    // 腿骨由下面的 IK 处理，这里只做直连偏移。
    const FName LegBones[] = { LeftThigh.BoneName, LeftCalf.BoneName, LeftFoot.BoneName,
                               RightThigh.BoneName, RightCalf.BoneName, RightFoot.BoneName };
    for (int32 Index = 0; Index < Bones.Num(); ++Index)
    {
        const FCompactPoseBoneIndex BoneIndex = Bones[Index].GetCompactPoseIndex(RequiredBones);
        if (BoneIndex.GetInt() < 0 || Index >= CachedRotations.Num()) continue;
        const FRotator& Offset = CachedRotations[Index];
        if (Offset.IsNearlyZero()) continue;
        bool bLegBone = false;
        for (const FName& LegBone : LegBones) bLegBone |= (Bones[Index].BoneName == LegBone);
        if (bLegBone) continue;
        FTransform BoneTransform = Output.Pose.GetComponentSpaceTransform(BoneIndex);
        BoneTransform.SetRotation(FQuat(Offset) * BoneTransform.GetRotation());
        OutBoneTransforms.Add(FBoneTransform(BoneIndex, BoneTransform));
    }
    if (bKeepFeetPlanted)
    {
        SolveLeg(Output, LeftThigh, LeftCalf, LeftFoot, OutBoneTransforms);
        SolveLeg(Output, RightThigh, RightCalf, RightFoot, OutBoneTransforms);
    }
    // 父骨骼排在子骨骼前面，避免子骨骼的变换被父骨骼覆盖。
    OutBoneTransforms.Sort(FCompareBoneTransformIndex());
}

void FAnimNode_HitReaction::SolveLeg(FComponentSpacePoseContext& Output, const FBoneReference& Thigh, const FBoneReference& Calf, const FBoneReference& Foot, TArray<FBoneTransform>& OutBoneTransforms) const
{
    const FBoneContainer& RequiredBones = Output.Pose.GetPose().GetBoneContainer();
    const FCompactPoseBoneIndex ThighIndex = Thigh.GetCompactPoseIndex(RequiredBones);
    const FCompactPoseBoneIndex CalfIndex = Calf.GetCompactPoseIndex(RequiredBones);
    const FCompactPoseBoneIndex FootIndex = Foot.GetCompactPoseIndex(RequiredBones);
    if (ThighIndex.GetInt() < 0 || CalfIndex.GetInt() < 0 || FootIndex.GetInt() < 0) return;

    const FQuat ThighOffset(OffsetForBone(Thigh.BoneName));
    const FQuat CalfOffset(OffsetForBone(Calf.BoneName));
    if (ThighOffset.IsIdentity() && CalfOffset.IsIdentity()) return;

    const FTransform ThighXform = Output.Pose.GetComponentSpaceTransform(ThighIndex);
    const FTransform CalfXform = Output.Pose.GetComponentSpaceTransform(CalfIndex);
    const FTransform FootXform = Output.Pose.GetComponentSpaceTransform(FootIndex);
    const FVector Hip = ThighXform.GetLocation();
    const FVector Knee0 = CalfXform.GetLocation();
    const FVector Ankle0 = FootXform.GetLocation();
    const float UpperLength = (Knee0 - Hip).Size();
    const float LowerLength = (Ankle0 - Knee0).Size();
    if (UpperLength < KINDA_SMALL_NUMBER || LowerLength < KINDA_SMALL_NUMBER) return;

    // 先算不做 IK 时踝会被带到哪里，再按 FootSlip 混合出目标位置：0 完全钉住，1 完全跟随。
    const FVector KneeDriven = Hip + ThighOffset.RotateVector(Knee0 - Hip);
    const FVector AnkleDriven = KneeDriven + CalfOffset.RotateVector(ThighOffset.RotateVector(Ankle0 - Knee0));
    const FVector Target = FMath::Lerp(Ankle0, AnkleDriven, FMath::Clamp(FootSlip, 0.f, 1.f));

    // 双骨骼 IK：髋固定，把踝拉回 Target，膝盖沿原弯膝平面顶出。
    FVector ToTarget = Target - Hip;
    float Distance = ToTarget.Size();
    if (Distance < KINDA_SMALL_NUMBER) return;
    Distance = FMath::Clamp(Distance, FMath::Abs(UpperLength - LowerLength) + 0.01f, UpperLength + LowerLength - 0.01f);
    const FVector Axis = ToTarget.GetSafeNormal();
    FVector Pole = (Knee0 - Hip) - Axis * ((Knee0 - Hip) | Axis);
    if (Pole.SizeSquared() < KINDA_SMALL_NUMBER) Pole = FVector::CrossProduct(Axis, FVector::UpVector);
    if (Pole.SizeSquared() < KINDA_SMALL_NUMBER) Pole = FVector::CrossProduct(Axis, FVector::RightVector);
    Pole = Pole.GetSafeNormal();
    const float AlongAxis = (UpperLength * UpperLength - LowerLength * LowerLength + Distance * Distance) / (2.f * Distance);
    const float Height = FMath::Sqrt(FMath::Max(0.f, UpperLength * UpperLength - AlongAxis * AlongAxis));
    const FVector Knee = Hip + Axis * AlongAxis + Pole * Height;
    const FVector Ankle = Hip + Axis * Distance;

    // 用“原方向 → 新方向”的最小旋转套到原旋转上，保留骨骼自身的扭转。
    const FQuat ThighDelta = FQuat::FindBetweenNormals((Knee0 - Hip).GetSafeNormal(), (Knee - Hip).GetSafeNormal());
    FTransform NewThigh = ThighXform;
    NewThigh.SetRotation(ThighDelta * ThighXform.GetRotation());
    const FQuat CalfDelta = FQuat::FindBetweenNormals((Ankle0 - Knee0).GetSafeNormal(), (Ankle - Knee).GetSafeNormal());
    FTransform NewCalf = CalfXform;
    NewCalf.SetRotation(CalfDelta * CalfXform.GetRotation());
    NewCalf.SetLocation(Knee);
    FTransform NewFoot = FootXform;
    NewFoot.SetLocation(Ankle);

    OutBoneTransforms.Add(FBoneTransform(ThighIndex, NewThigh));
    OutBoneTransforms.Add(FBoneTransform(CalfIndex, NewCalf));
    OutBoneTransforms.Add(FBoneTransform(FootIndex, NewFoot));
}
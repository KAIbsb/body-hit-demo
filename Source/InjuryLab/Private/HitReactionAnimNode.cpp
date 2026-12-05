#include "HitReactionAnimNode.h"
#include "HitReactionComponent.h"
#include "Animation/AnimInstanceProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"

FAnimNode_HitReaction::FAnimNode_HitReaction()
{
    // 默认覆盖人形常用骨骼；命中哪根就动哪根，多余的节点开销可以忽略。
    const TCHAR* Defaults[] = {
        TEXT("head"), TEXT("neck_01"), TEXT("neck_02"),
        // UE5 Manny 的脊柱是 5 节：只写 3 节会导致打胸部（spine_04/05）完全没有反应。
        TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05"),
        TEXT("clavicle_l"), TEXT("clavicle_r"), TEXT("upperarm_l"), TEXT("upperarm_r"),
        TEXT("lowerarm_l"), TEXT("lowerarm_r"), TEXT("hand_l"), TEXT("hand_r"),
        TEXT("thigh_l"), TEXT("thigh_r"), TEXT("calf_l"), TEXT("calf_r"),
        TEXT("foot_l"), TEXT("foot_r"), TEXT("ball_l"), TEXT("ball_r") };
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

float FAnimNode_HitReaction::AngleForBone(FName BoneName) const
{
    for (int32 Index = 0; Index < Bones.Num() && Index < CachedAngles.Num(); ++Index)
        if (Bones[Index].BoneName == BoneName) return CachedAngles[Index];
    return 0.f;
}

FVector FAnimNode_HitReaction::PoleForBone(FName BoneName) const
{
    for (int32 Index = 0; Index < Bones.Num() && Index < CachedPoles.Num(); ++Index)
        if (Bones[Index].BoneName == BoneName) return CachedPoles[Index];
    return FVector::ForwardVector;
}

void FAnimNode_HitReaction::InitializeBoneReferences(const FBoneContainer& RequiredBones)
{
    // 老资产里存的是早期那份不完整的骨骼表（缺 spine_04/05），这里自动补齐默认人形骨骼，
    // 免得每个用到的动画蓝图都要手动往数组里加。
    if (bAppendDefaultHumanoidBones)
    {
        const TCHAR* Defaults[] = {
            TEXT("head"), TEXT("neck_01"), TEXT("neck_02"),
            TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05"),
            TEXT("clavicle_l"), TEXT("clavicle_r"), TEXT("upperarm_l"), TEXT("upperarm_r"),
            TEXT("lowerarm_l"), TEXT("lowerarm_r"), TEXT("hand_l"), TEXT("hand_r"),
            TEXT("thigh_l"), TEXT("thigh_r"), TEXT("calf_l"), TEXT("calf_r"),
            TEXT("foot_l"), TEXT("foot_r"), TEXT("ball_l"), TEXT("ball_r") };
        for (const TCHAR* Name : Defaults)
        {
            const FName BoneName(Name);
            const bool bPresent = Bones.ContainsByPredicate([BoneName](const FBoneReference& Ref) { return Ref.BoneName == BoneName; });
            if (!bPresent) Bones.AddDefaulted_GetRef().BoneName = BoneName;
        }
    }
    for (FBoneReference& Bone : Bones) Bone.Initialize(RequiredBones);
    CachedRotations.SetNumZeroed(Bones.Num());
    CachedAngles.SetNumZeroed(Bones.Num());
    CachedPoles.Init(FVector::ForwardVector, Bones.Num());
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
    CachedAngles.SetNum(Bones.Num());
    CachedPoles.SetNum(Bones.Num());
    for (int32 Index = 0; Index < Bones.Num(); ++Index)
    {
        const bool bValid = Component && Bones[Index].IsValidToEvaluate();
        CachedRotations[Index] = bValid ? Component->GetBoneRotationOffset(Bones[Index].BoneName) : FRotator::ZeroRotator;
        CachedAngles[Index] = bValid ? Component->GetBoneAngleDegrees(Bones[Index].BoneName) : 0.f;
        CachedPoles[Index] = bValid ? Component->GetBoneImpactDirection(Bones[Index].BoneName) : FVector::ForwardVector;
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

    const FTransform ThighXform = Output.Pose.GetComponentSpaceTransform(ThighIndex);
    const FTransform CalfXform = Output.Pose.GetComponentSpaceTransform(CalfIndex);
    const FTransform FootXform = Output.Pose.GetComponentSpaceTransform(FootIndex);

    const float ThighAngle = AngleForBone(Thigh.BoneName);
    const float CalfAngle = AngleForBone(Calf.BoneName);
    const float SpringAngle = FMath::Max(FMath::Abs(ThighAngle), FMath::Abs(CalfAngle));
    if (SpringAngle < 0.2f)
    {
        // 只打到脚：没有屈膝可言，脚自己转一下即可。
        const FRotator FootOffset = OffsetForBone(Foot.BoneName);
        if (FootOffset.IsNearlyZero()) return;
        FTransform NewFoot = FootXform;
        NewFoot.SetRotation(FQuat(FootOffset) * FootXform.GetRotation());
        OutBoneTransforms.Add(FBoneTransform(FootIndex, NewFoot));
        return;
    }

    const FVector Hip0 = ThighXform.GetLocation();
    const FVector Knee0 = CalfXform.GetLocation();
    const FVector Ankle0 = FootXform.GetLocation();
    const float UpperLength = (Knee0 - Hip0).Size();
    const float LowerLength = (Ankle0 - Knee0).Size();
    if (UpperLength < KINDA_SMALL_NUMBER || LowerLength < KINDA_SMALL_NUMBER) return;
    const float StraightLength = UpperLength + LowerLength;
    const float StandDistance = (Ankle0 - Hip0).Size();
    if (StandDistance < KINDA_SMALL_NUMBER) return;

    // 站立时腿基本是直的，膝盖几乎没有弯曲自由度：要保持脚不动，就必须让髋微沉 / 脚跟微抬来“腾出”腿长。
    const float BendDegrees = FMath::Clamp(SpringAngle * LegBendScale, 0.f, MaxLegBendDegrees);
    if (BendDegrees < 0.5f) return;
    const float BendRadians = FMath::DegreesToRadians(BendDegrees);
    const float NeededDistance = FMath::Sqrt(UpperLength * UpperLength + LowerLength * LowerLength
                                             + 2.f * UpperLength * LowerLength * FMath::Cos(BendRadians));
    const float Compression = FMath::Max(0.f, StandDistance - NeededDistance);
    if (Compression < 0.02f)
    {
        // 一点余量都没有（腿完全伸直且不允许下沉），退回刚性旋转，至少还有反馈。
        const FRotator ThighOffset = OffsetForBone(Thigh.BoneName);
        if (ThighOffset.IsNearlyZero()) return;
        FTransform NewThigh = ThighXform;
        NewThigh.SetRotation(FQuat(ThighOffset) * ThighXform.GetRotation());
        OutBoneTransforms.Add(FBoneTransform(ThighIndex, NewThigh));
        return;
    }

    // 缩短量分摊：一部分髋下沉（躯干带着一起下去一点），一部分脚跟抬起。两者都只在竖直方向，脚不会横向滑走。
    const float Share = FMath::Clamp(HipDropShare, 0.f, 1.f);
    const FVector Up = FVector::UpVector;
    const FVector Hip = Hip0 - Up * Compression * Share;
    const FVector Ankle = Ankle0 + Up * Compression * (1.f - Share);
    FVector ToAnkle = Ankle - Hip;
    const float Distance = ToAnkle.Size();
    if (Distance < KINDA_SMALL_NUMBER) return;
    const FVector Axis = ToAnkle / Distance;

    // 膝盖朝冲击方向顶出（子弹把膝盖顶弯），退化时用原弯膝平面、再退化用角色右方向。
    FVector Pole = PoleForBone(FMath::Abs(ThighAngle) >= FMath::Abs(CalfAngle) ? Thigh.BoneName : Calf.BoneName);
    Pole -= Axis * (Pole | Axis);
    if (Pole.SizeSquared() < KINDA_SMALL_NUMBER)
    {
        Pole = (Knee0 - Hip0) - Axis * ((Knee0 - Hip0) | Axis);
        if (Pole.SizeSquared() < KINDA_SMALL_NUMBER) Pole = FVector::CrossProduct(Axis, Up);
        if (Pole.SizeSquared() < KINDA_SMALL_NUMBER) Pole = FVector::CrossProduct(Axis, FVector::RightVector);
    }
    Pole = Pole.GetSafeNormal();

    const float AlongAxis = (UpperLength * UpperLength - LowerLength * LowerLength + Distance * Distance) / (2.f * Distance);
    const float Height = FMath::Sqrt(FMath::Max(0.f, UpperLength * UpperLength - AlongAxis * AlongAxis));
    const FVector Knee = Hip + Axis * AlongAxis + Pole * Height;

    // 用“原方向 → 新方向”的最小旋转套到原旋转上，保留骨骼自身的扭转。
    const FQuat ThighDelta = FQuat::FindBetweenNormals((Knee0 - Hip0).GetSafeNormal(), (Knee - Hip).GetSafeNormal());
    FTransform NewThigh = ThighXform;
    NewThigh.SetRotation(ThighDelta * ThighXform.GetRotation());
    NewThigh.SetLocation(Hip);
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

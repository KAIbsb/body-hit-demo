#include "HitReactionComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"

UHitReactionComponent::UHitReactionComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = true;
    RegionScale.Add(EInjuryRegion::Head, 0.6f);
    RegionScale.Add(EInjuryRegion::Torso, 0.5f);
    RegionScale.Add(EInjuryRegion::LeftArm, 1.f);
    RegionScale.Add(EInjuryRegion::RightArm, 1.f);
    RegionScale.Add(EInjuryRegion::LeftLeg, 1.f);
    RegionScale.Add(EInjuryRegion::RightLeg, 1.f);
}

USkeletalMeshComponent* UHitReactionComponent::GetTargetMesh() const
{
    return GetOwner() ? GetOwner()->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
}

float UHitReactionComponent::ScaleForBone(FName BoneName) const
{
    // 静态解析，靶人不需要挂 Injury 组件也能按部位调力度。
    const EInjuryRegion Region = UInjuryComponent::ResolveRegionByBoneName(BoneName);
    const float* Scale = RegionScale.Find(Region);
    return Scale ? FMath::Max(0.f, *Scale) : 1.f;
}

void UHitReactionComponent::ApplyHitFromTrace(const FHitResult& Hit, float Strength)
{
    // 冲击方向取射击方向：从射线起点指向命中点，也就是“把人往弹道方向推”。
    FVector Direction = Hit.TraceStart.IsNearlyZero() ? -Hit.ImpactNormal : (Hit.Location - Hit.TraceStart);
    if (Direction.IsNearlyZero()) Direction = -Hit.ImpactNormal;
    ApplyHit(Hit.BoneName, Direction, Strength);
}

FName UHitReactionComponent::FirstChildOf(const USkeletalMeshComponent& Mesh, FName BoneName)
{
    if (const FName* Cached = FirstChildCache.Find(BoneName)) return *Cached;
    FName Child = NAME_None;
    for (int32 Index = 0; Index < Mesh.GetNumBones(); ++Index)
    {
        const FName Candidate = Mesh.GetBoneName(Index);
        if (Mesh.GetParentBone(Candidate) == BoneName) { Child = Candidate; break; }
    }
    FirstChildCache.Add(BoneName, Child);
    return Child;
}

FVector UHitReactionComponent::BoneDirection(const USkeletalMeshComponent& Mesh, FName BoneName)
{
    const FVector Head = Mesh.GetBoneTransform(BoneName, RTS_Component).GetLocation();
    const FName Child = FirstChildOf(Mesh, BoneName);
    if (!Child.IsNone())
    {
        const FVector Tip = Mesh.GetBoneTransform(Child, RTS_Component).GetLocation();
        if (!(Tip - Head).IsNearlyZero()) return (Tip - Head).GetSafeNormal();
    }
    // 叶骨骼没有子骨，用父骨指向自己的方向。
    const FName Parent = Mesh.GetParentBone(BoneName);
    if (!Parent.IsNone())
    {
        const FVector ParentHead = Mesh.GetBoneTransform(Parent, RTS_Component).GetLocation();
        if (!(Head - ParentHead).IsNearlyZero()) return (Head - ParentHead).GetSafeNormal();
    }
    return Mesh.GetForwardVector();
}

void UHitReactionComponent::ApplyHit(FName BoneName, FVector WorldDirection, float Strength)
{
    USkeletalMeshComponent* Mesh = GetTargetMesh();
    if (!Mesh || BoneName.IsNone() || Mesh->GetBoneIndex(BoneName) == INDEX_NONE) return;
    FVector Direction = WorldDirection.GetSafeNormal();
    UE_LOG(LogTemp, Warning, TEXT("HitReaction: ApplyHit bone=%s dir=%s strength=%.2f"), *BoneName.ToString(), *Direction.ToString(), Strength);
    if (Direction.IsNearlyZero() || Strength <= 0.f) return;
    // 用骨骼解剖方向（头→子骨骼）与冲击方向叉乘：绕此轴转正角，骨头就会朝弹道方向甩。
    // 不能用 GetBoneAxis(X)，镜像骨骼的轴标签在左右两侧相反，会得到 180° 反向的结果。
    const FVector DirComponent = Mesh->GetComponentTransform().InverseTransformVectorNoScale(Direction).GetSafeNormal();
    FVector Axis = FVector::CrossProduct(BoneDirection(*Mesh, BoneName), DirComponent);
    if (Axis.SizeSquared() < KINDA_SMALL_NUMBER)
        Axis = FVector::CrossProduct(Mesh->GetRightVector(), Direction);
    if (Axis.SizeSquared() < KINDA_SMALL_NUMBER) return;
    Axis = Axis.GetSafeNormal();

    const float Angle = FMath::Clamp(MaxAngleDegrees * 0.5f * Strength * ScaleForBone(BoneName), 0.f, MaxAngleDegrees);
    UE_LOG(LogTemp, Warning, TEXT("HitReaction: bone=%s axis=%s angle=%.1f"), *BoneName.ToString(), *Axis.ToString(), Angle);
    PushSpring(BoneName, Axis, Angle, 0.f, DirComponent);

    // 沿父链往上带，每层再乘一次 ParentShare：打手肘会顺带带到上臂和锁骨。
    float Share = FMath::Clamp(ParentShare, 0.f, 1.f);
    FName ParentBone = Mesh->GetParentBone(BoneName);
    for (int32 Level = 0; Level < ParentLevels && Share > 0.01f && !ParentBone.IsNone(); ++Level)
    {
        PushSpring(ParentBone, Axis, Angle * Share, 0.f, DirComponent);
        Share *= FMath::Clamp(ParentShare, 0.f, 1.f);
        ParentBone = Mesh->GetParentBone(ParentBone);
    }
}

void UHitReactionComponent::PushSpring(FName BoneName, const FVector& AxisComponent, float Angle, float Velocity, const FVector& ImpactDirection)
{
    FHitReactionSpring& Spring = Springs.FindOrAdd(BoneName);
    Spring.Axis = AxisComponent;
    Spring.ImpactDirection = ImpactDirection;
    Spring.Angle = FMath::Clamp(Spring.Angle + Angle, -MaxAngleDegrees, MaxAngleDegrees);
    Spring.Velocity += Velocity;
}

void UHitReactionComponent::ResetReactions()
{
    Springs.Reset();
}

float UHitReactionComponent::GetBoneAngleDegrees(FName BoneName) const
{
    const FHitReactionSpring* Spring = Springs.Find(BoneName);
    return Spring ? Spring->Angle : 0.f;
}

FVector UHitReactionComponent::GetBoneImpactDirection(FName BoneName) const
{
    const FHitReactionSpring* Spring = Springs.Find(BoneName);
    return Spring ? Spring->ImpactDirection : FVector::ForwardVector;
}

bool UHitReactionComponent::IsBoneReacting(FName BoneName) const
{
    const FHitReactionSpring* Spring = Springs.Find(BoneName);
    return Spring && !FMath::IsNearlyZero(Spring->Angle, 0.05f);
}

FRotator UHitReactionComponent::GetBoneRotationOffset(FName BoneName) const
{
    const FHitReactionSpring* Spring = Springs.Find(BoneName);
    if (!Spring || FMath::IsNearlyZero(Spring->Angle, 0.01f)) return FRotator::ZeroRotator;
    return FQuat(Spring->Axis, FMath::DegreesToRadians(Spring->Angle)).Rotator();
}

void UHitReactionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    if (Springs.Num() == 0) return;
    const float Damping = 2.f * FMath::Sqrt(FMath::Max(1.f, Stiffness)) * FMath::Clamp(DampingRatio, 0.05f, 2.f);
    // 固定小步长积分，避免高刚度时震荡发散。
    const float Step = FMath::Clamp(DeltaTime, 0.f, 0.05f);
    const int32 Steps = FMath::Max(1, FMath::CeilToInt(Step / 0.008f));
    const float Sub = Step / Steps;
    TArray<FName> Finished;
    for (TPair<FName, FHitReactionSpring>& Pair : Springs)
    {
        FHitReactionSpring& Spring = Pair.Value;
        for (int32 i = 0; i < Steps; ++i)
        {
            const float Accel = -FMath::Max(1.f, Stiffness) * Spring.Angle - Damping * Spring.Velocity;
            Spring.Velocity += Accel * Sub;
            Spring.Angle += Spring.Velocity * Sub;
        }
        Spring.Angle = FMath::Clamp(Spring.Angle, -MaxAngleDegrees, MaxAngleDegrees);
        if (FMath::IsNearlyZero(Spring.Angle, 0.05f) && FMath::IsNearlyZero(Spring.Velocity, 0.5f))
            Finished.Add(Pair.Key);
    }
    for (const FName& Bone : Finished) Springs.Remove(Bone);
}
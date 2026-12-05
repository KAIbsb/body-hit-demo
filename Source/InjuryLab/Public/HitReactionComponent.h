#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "InjuryComponent.h"
#include "HitReactionComponent.generated.h"

// 单根骨骼的受击偏移：绕一个固定轴做阻尼弹簧，松手后自己回到 0。
USTRUCT()
struct FHitReactionSpring
{
    GENERATED_BODY()
    // 旋转轴，组件空间；跟随角色朝向，不会因为角色转身而错位。
    UPROPERTY() FVector Axis = FVector::ForwardVector;
    UPROPERTY() float Angle = 0.f;
    UPROPERTY() float Velocity = 0.f;
    // 冲击方向，组件空间；腿部 IK 用它决定膝盖往哪边顶。
    UPROPERTY() FVector ImpactDirection = FVector::ForwardVector;
};

/**
 * 靶人的局部受击反馈：命中时把冲击方向换算成关节的偏移角，再按弹簧慢慢回到原姿势。
 * 只改动画表现，不动碰撞、物理或角色移动；动画蓝图用 GetBoneRotationOffset 驱动 Modify Bone。
 */
UCLASS(ClassGroup=(Injury), BlueprintType, meta=(BlueprintSpawnableComponent))
class INJURYLAB_API UHitReactionComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UHitReactionComponent();
    // 弹簧刚度：越大回弹越快，默认姿态约 0.6~1 秒内恢复。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HitReaction", meta=(ClampMin="1", DisplayName="刚度")) float Stiffness = 20.f;
    // 阻尼比：1 为临界阻尼不来回摆，小于 1 会轻微晃一下。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HitReaction", meta=(ClampMin="0.05", ClampMax="2", DisplayName="阻尼比")) float DampingRatio = 0.5f;
    // 单次受击的最大偏移角。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HitReaction", meta=(ClampMin="1", ClampMax="90", DisplayName="最大偏移角度")) float MaxAngleDegrees = 45.f;
    // 父骨骼分到的比例：给肩、腹这类部位带一点躯干扭转。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HitReaction", meta=(ClampMin="0", ClampMax="1", DisplayName="父骨分担比例")) float ParentShare = 0.3f;
    // 向上联动的层数：2 表示父骨骼与祖父骨骼依次分担，每层再乘一次 ParentShare。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HitReaction", meta=(ClampMin="0", ClampMax="4", DisplayName="联动层数")) int32 ParentLevels = 2;
    // 各部位强度倍率；头部与躯干偏硬，四肢更明显。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HitReaction", meta=(DisplayName="部位倍率")) TMap<EInjuryRegion, float> RegionScale;

    // 用射线命中结果直接触发：方向取射击方向（从枪口指向命中点）。
    UFUNCTION(BlueprintCallable, Category="HitReaction") void ApplyHitFromTrace(const FHitResult& Hit, float Strength = 1.f);
    // 指定骨骼、世界空间冲击方向触发；同一骨骼重复命中会叠加速度。
    UFUNCTION(BlueprintCallable, Category="HitReaction") void ApplyHit(FName BoneName, FVector WorldDirection, float Strength = 1.f);
    // 组件空间的旋转偏移，接动画蓝图的 Modify Bone：叠加到现有旋转即可。
    UFUNCTION(BlueprintPure, Category="HitReaction") FRotator GetBoneRotationOffset(FName BoneName) const;
    UFUNCTION(BlueprintPure, Category="HitReaction") bool IsBoneReacting(FName BoneName) const;
    // 当前弹簧角度（度，带符号）与该骨骼受到的冲击方向（组件空间），供动画节点算腿部 IK。
    UFUNCTION(BlueprintPure, Category="HitReaction") float GetBoneAngleDegrees(FName BoneName) const;
    UFUNCTION(BlueprintPure, Category="HitReaction") FVector GetBoneImpactDirection(FName BoneName) const;
    UFUNCTION(BlueprintCallable, Category="HitReaction") void ResetReactions();
    UFUNCTION(BlueprintPure, Category="HitReaction") class USkeletalMeshComponent* GetTargetMesh() const;

protected:
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
private:
    UPROPERTY() TMap<FName, FHitReactionSpring> Springs;
    void PushSpring(FName BoneName, const FVector& AxisComponent, float Angle, float Velocity, const FVector& ImpactDirection);
    float ScaleForBone(FName BoneName) const;
    // 骨骼指向子骨骼的方向（组件空间）：左右肢体用同一套解剖方向，避免镜像骨骼的轴标签反向。
    FVector BoneDirection(const class USkeletalMeshComponent& Mesh, FName BoneName);
    FName FirstChildOf(const class USkeletalMeshComponent& Mesh, FName BoneName);
    UPROPERTY() TMap<FName, FName> FirstChildCache;
};
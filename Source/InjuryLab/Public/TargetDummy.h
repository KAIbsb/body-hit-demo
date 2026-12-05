#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TargetDummy.generated.h"

class UHitReactionComponent;
class USkeletalMeshComponent;

/**
 * 站桩靶人：骨骼网格 + 局部受击反馈，不作移动、不接伤害结算。
 * 碰撞只对 Visibility 通道生效，配合玩家的射击射线（LineTraceByChannel / Visibility）。
 */
UCLASS()
class INJURYLAB_API ATargetDummy : public AActor
{
    GENERATED_BODY()
public:
    ATargetDummy();
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Target") TObjectPtr<USkeletalMeshComponent> Mesh;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Target") TObjectPtr<UHitReactionComponent> HitReaction;
    // 玩家射线命中靶人时调用；Strength 可用来区分武器或部位。
    UFUNCTION(BlueprintCallable, Category="Target") void HandleHit(const FHitResult& Hit, float Strength = 1.f);
    UFUNCTION(BlueprintCallable, Category="Target") void ResetReaction();
};
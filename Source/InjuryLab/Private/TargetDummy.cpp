#include "TargetDummy.h"
#include "HitReactionComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

ATargetDummy::ATargetDummy()
{
    PrimaryActorTick.bCanEverTick = false;
    Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
    SetRootComponent(Mesh);
    Mesh->SetRelativeLocation(FVector(0.f, 0.f, -96.f));
    Mesh->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
    // 只让射击射线（Visibility）打得到，不参与其他碰撞查询。
    Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
    Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Mesh->SetGenerateOverlapEvents(false);
    static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshAsset(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
    if (MeshAsset.Succeeded()) Mesh->SetSkeletalMeshAsset(MeshAsset.Object);
    static ConstructorHelpers::FClassFinder<UAnimInstance> AnimClass(TEXT("/Game/InjuryLab/Anim/ABP_TargetDummy"));
    if (AnimClass.Succeeded()) Mesh->SetAnimInstanceClass(AnimClass.Class);

    HitReaction = CreateDefaultSubobject<UHitReactionComponent>(TEXT("HitReaction"));
}

void ATargetDummy::HandleHit(const FHitResult& Hit, float Strength)
{
    UE_LOG(LogTemp, Warning, TEXT("TargetDummy: HandleHit bone=%s actor=%s hasComp=%d"),
        *Hit.BoneName.ToString(), *GetName(), HitReaction?1:0);
    if (HitReaction) HitReaction->ApplyHitFromTrace(Hit, Strength);
}

void ATargetDummy::ResetReaction()
{
    if (HitReaction) HitReaction->ResetReactions();
}
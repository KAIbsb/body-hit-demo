#include "InjuryComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "TimerManager.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "SceneView.h"
#include "Curves/CurveFloat.h"
static_assert(static_cast<int>(EInjuryBodyPart::RightFoot)+1==static_cast<int>(InjuryRules::Part::Count));

UInjuryComponent::UInjuryComponent()
{
    // 每帧只推进血雾透明度插值，成本很低。
    PrimaryComponentTick.bCanEverTick = true;
}
void UInjuryComponent::BeginPlay()
{
    Super::BeginPlay(); SyncTuning(); State.Reset(); ResetPartHealth();
    BloodVisionLevel=0.f; BloodVisionBlendStart=0.f; BloodVisionBlendTarget=BloodVisionTargetLevel(); BloodVisionBlendElapsed=BloodVisionFadeSeconds;
    GetOwner()->OnTakePointDamage.AddDynamic(this, &UInjuryComponent::HandlePointDamage);
}
void UInjuryComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    if (DeltaTime <= 0.f) return;
    const float Target=BloodVisionTargetLevel();
    if (!FMath::IsNearlyEqual(Target,BloodVisionBlendTarget,KINDA_SMALL_NUMBER))
    {
        // 中途换档时从当前值继续过渡，避免跳变。
        BloodVisionBlendStart=BloodVisionLevel;
        BloodVisionBlendTarget=Target;
        BloodVisionBlendElapsed=0.f;
    }
    if (BloodVisionFadeSeconds<=KINDA_SMALL_NUMBER)
    {
        BloodVisionLevel=BloodVisionBlendTarget;
        return;
    }
    if (BloodVisionBlendElapsed<BloodVisionFadeSeconds)
    {
        BloodVisionBlendElapsed=FMath::Min(BloodVisionBlendElapsed+DeltaTime,BloodVisionFadeSeconds);
        const float Alpha=BloodVisionBlendElapsed/BloodVisionFadeSeconds;
        BloodVisionLevel=FMath::Lerp(BloodVisionBlendStart,BloodVisionBlendTarget,FMath::InterpEaseInOut(0.f,1.f,Alpha,2.f));
    }
    else
    {
        BloodVisionLevel=BloodVisionBlendTarget;
    }
}
float UInjuryComponent::BloodVisionTargetLevel() const
{
    // Tier 0–4 -> 0, 0.25, 0.5, 0.75, 1；最终透明度再乘 MaxOpacity。
    return FMath::Clamp(static_cast<float>(State.Tier())/4.f,0.f,1.f);
}
float UInjuryComponent::GetBloodVisionOpacity(float MaxOpacity) const
{
    const float EffectiveMax=FMath::IsFinite(MaxOpacity) && MaxOpacity>=0.f ? MaxOpacity : BloodVisionMaxOpacity;
    return FMath::Clamp(BloodVisionLevel,0.f,1.f)*FMath::Clamp(EffectiveMax,0.f,1.f);
}
void UInjuryComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    EndFlash();
    if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(BleedTimer);
    if (GetOwner()) GetOwner()->OnTakePointDamage.RemoveDynamic(this, &UInjuryComponent::HandlePointDamage);
    Super::EndPlay(Reason);
}
void UInjuryComponent::SyncTuning()
{
    auto Safe = [](float Value, float Fallback) { return FMath::IsFinite(Value) ? FMath::Max(0.f, Value) : Fallback; };
    State.MaxHealth=FMath::Max(1.f,Safe(MaximumHealth,100)); State.Health=FMath::Min(State.Health,State.MaxHealth);
    State.BleedPerTick=Safe(BleedDamagePerTick,1);
    State.BleedMinimumHealth=FMath::Clamp(Safe(BleedMinimumHealth,1),1.f,State.MaxHealth);
    State.ArmReloadDuration=FMath::Max(1.f,Safe(InjuredReloadDurationMultiplier,1.5f));
    State.LegMoveSpeed=FMath::Clamp(Safe(InjuredMoveSpeedMultiplier,0.6f),0.f,1.f);
    InjuredRecoilMultiplier=FMath::Max(1.f,Safe(InjuredRecoilMultiplier,5.f));
    InjuredSensitivityMultiplier=FMath::Clamp(Safe(InjuredSensitivityMultiplier,0.3f),0.f,1.f);
    State.StackArmSides=ArmStackingPolicy==EInjuryStackingPolicy::StackBothSides;
    State.StackLegSides=LegStackingPolicy==EInjuryStackingPolicy::StackBothSides;
    PartMaxHealth=FMath::Max(1.f,Safe(PartMaxHealth,30));
    InjuredThreshold=FMath::Clamp(Safe(InjuredThreshold,0.3f),0.f,1.f);
    for (int I=1;I<=6;++I) PartHealth[I]=FMath::Clamp(PartHealth[I],0.f,PartMaxHealth);
    BloodVisionMaxOpacity=FMath::Clamp(Safe(BloodVisionMaxOpacity,0.1f),0.f,1.f);
    BloodVisionFadeSeconds=FMath::Max(0.f,Safe(BloodVisionFadeSeconds,0.5f));
}
bool UInjuryComponent::IsBodyPartInjured(EInjuryBodyPart Part) const { return State.IsInjured(static_cast<InjuryRules::Part>(Part)); }
EInjuryRegion UInjuryComponent::ToRegion(EInjuryBodyPart Part)
{
    switch (Part)
    {
        case EInjuryBodyPart::Head: return EInjuryRegion::Head;
        case EInjuryBodyPart::Torso: return EInjuryRegion::Torso;
        case EInjuryBodyPart::LeftUpperArm: case EInjuryBodyPart::LeftForearm: case EInjuryBodyPart::LeftHand: return EInjuryRegion::LeftArm;
        case EInjuryBodyPart::RightUpperArm: case EInjuryBodyPart::RightForearm: case EInjuryBodyPart::RightHand: return EInjuryRegion::RightArm;
        case EInjuryBodyPart::LeftThigh: case EInjuryBodyPart::LeftCalf: case EInjuryBodyPart::LeftFoot: return EInjuryRegion::LeftLeg;
        case EInjuryBodyPart::RightThigh: case EInjuryBodyPart::RightCalf: case EInjuryBodyPart::RightFoot: return EInjuryRegion::RightLeg;
        default: return EInjuryRegion::Unknown;
    }
}
bool UInjuryComponent::HasPartHealth(EInjuryRegion Region)
{
    const int32 I=static_cast<int32>(Region);
    return I>=static_cast<int32>(EInjuryRegion::Torso) && I<=static_cast<int32>(EInjuryRegion::RightLeg);
}
int32 UInjuryComponent::PartIndex(EInjuryRegion Region) { return static_cast<int32>(Region); }
bool UInjuryComponent::IsPartInjured(EInjuryRegion Region) const
{
    // 加一个小容差，避免 9/30 这类浮点边界判不进去。
    return HasPartHealth(Region) && GetPartHealth(Region)<=PartMaxHealth*InjuredThreshold+KINDA_SMALL_NUMBER;
}
void UInjuryComponent::DamagePart(EInjuryRegion Region, float Amount)
{
    if (!HasPartHealth(Region)) return;
    const int32 I=PartIndex(Region);
    PartHealth[I]=FMath::Clamp(PartHealth[I]-Amount,0.f,PartMaxHealth);
}
void UInjuryComponent::ResetPartHealth()
{
    for (int I=1;I<=6;++I) PartHealth[I]=PartMaxHealth;
}
float UInjuryComponent::GetPartHealth(EInjuryRegion Region) const
{
    return HasPartHealth(Region) ? PartHealth[PartIndex(Region)] : 0.f;
}
float UInjuryComponent::GetPartHealthPercent(EInjuryRegion Region) const
{
    return HasPartHealth(Region) && PartMaxHealth>0 ? FMath::Clamp(GetPartHealth(Region)/PartMaxHealth,0.f,1.f) : 0.f;
}
float UInjuryComponent::GetPartMaxHealth(EInjuryRegion Region) const { return HasPartHealth(Region) ? PartMaxHealth : 0.f; }
EInjuryRegion UInjuryComponent::ResolveRegion(FName BoneName) const { return ToRegion(ResolveBodyPart(BoneName)); }
bool UInjuryComponent::IsRegionBroken(EInjuryRegion Region) const
{
    return HasPartHealth(Region) && PartHealth[PartIndex(Region)]<=0.f;
}
bool UInjuryComponent::IsRegionInjured(EInjuryRegion Region) const
{
    switch (Region)
    {
        case EInjuryRegion::Torso: return State.IsInjured(InjuryRules::Part::Torso);
        case EInjuryRegion::LeftArm: return State.LeftArm();
        case EInjuryRegion::RightArm: return State.RightArm();
        case EInjuryRegion::LeftLeg: return State.LeftLeg();
        case EInjuryRegion::RightLeg: return State.RightLeg();
        default: return false;
    }
}
FInjuryRegionStates UInjuryComponent::GetRegionStates() const
{
    FInjuryRegionStates Result; Result.Head=GetHeadState();
    Result.bTorsoInjured=IsRegionInjured(EInjuryRegion::Torso); Result.bLeftArmInjured=State.LeftArm(); Result.bRightArmInjured=State.RightArm();
    Result.bLeftLegInjured=State.LeftLeg(); Result.bRightLegInjured=State.RightLeg(); return Result;
}
bool UInjuryComponent::ApplyDamageToPart(EInjuryRegion Part, float DamageAmount)
{
    if (Part==EInjuryRegion::Head)
    {
        if (IsDead() || !FMath::IsFinite(DamageAmount) || DamageAmount<0) return false;
        const auto Old=State; SyncTuning(); State.Damage(DamageAmount); PublishChanges(Old); return true;
    }
    EInjuryBodyPart Detail=EInjuryBodyPart::Unknown;
    switch (Part)
    {
        case EInjuryRegion::Torso: Detail=EInjuryBodyPart::Torso; break;
        case EInjuryRegion::LeftArm: Detail=EInjuryBodyPart::LeftUpperArm; break;
        case EInjuryRegion::RightArm: Detail=EInjuryBodyPart::RightUpperArm; break;
        case EInjuryRegion::LeftLeg: Detail=EInjuryBodyPart::LeftThigh; break;
        case EInjuryRegion::RightLeg: Detail=EInjuryBodyPart::RightThigh; break;
        default: return false; // 未知部位不接受伤害。
    }
    return ApplyPartDamage(Detail,DamageAmount);
}
EInjuryRegion UInjuryComponent::ApplyExternalHit(const FHitResult& Hit)
{
    return ResolveRegion(Hit.BoneName);
}

bool UInjuryComponent::ApplyPartDamage(EInjuryBodyPart Part, float Amount)
{
    const auto P=static_cast<InjuryRules::Part>(Part);
    // 死亡后仍允许扣部位耐久，方便测试部位破坏；总血已为 0 时不再变化。
    if (!InjuryRules::State::Valid(P) || P==InjuryRules::Part::Head || !FMath::IsFinite(Amount) || Amount<0) return false;
    const EInjuryRegion Region=ToRegion(Part);
    if (!HasPartHealth(Region)) return false;
    const auto Old=State; SyncTuning();
    const bool bWasBroken=IsRegionBroken(Region);
    // 先扣部位耐久；只有跌破阈值才建立伤口并触发流血/倍率。
    DamagePart(Region,Amount);
    if (IsPartInjured(Region))
    {
        State.Wounds[static_cast<int>(P)]=true;
        // 已死亡时不重新开启流血，避免死亡后继续跑流血计时器。
        if (P==InjuryRules::Part::Torso && State.Health>0) State.Bleeding=true;
    }
    State.Damage(Amount);
    if (State.Bleeding && !Old.Bleeding && GetWorld())
    {
        ActiveBleedInterval=FMath::IsFinite(BleedIntervalSeconds) ? FMath::Max(0.01f,BleedIntervalSeconds) : 0.5f;
        GetWorld()->GetTimerManager().SetTimer(BleedTimer,this,&UInjuryComponent::HandleBleedTick,ActiveBleedInterval,true);
    }
    PublishChanges(Old);
    // 耐久归零瞬间广播部位破坏；只在跨过 0 时触发一次。
    if (bWasBroken!=IsRegionBroken(Region)) OnRegionBrokenChanged.Broadcast(Region,IsRegionBroken(Region));
    return true;
}
void UInjuryComponent::HandlePointDamage(AActor*, float Damage, AController*, FVector, UPrimitiveComponent*, FName BoneName, FVector, const UDamageType*, AActor*)
{
    if (FMath::IsFinite(Damage) && Damage>0) ApplyPartDamage(ResolveBodyPart(BoneName),Damage);
}
EInjuryBodyPart UInjuryComponent::ResolveBodyPart(FName BoneName) const
{
    if (const auto* Override=BoneOverrides.Find(BoneName)) return *Override;
    return ResolveBodyPartByBoneName(BoneName);
}
EInjuryRegion UInjuryComponent::ResolveRegionByBoneName(FName BoneName) { return ToRegion(ResolveBodyPartByBoneName(BoneName)); }
EInjuryBodyPart UInjuryComponent::ResolveBodyPartByBoneName(FName BoneName)
{
    const FString N=BoneName.ToString().ToLower();
    const bool L=N.EndsWith(TEXT("_l")), R=N.EndsWith(TEXT("_r"));
    if (N==TEXT("head") || N.StartsWith(TEXT("neck"))) return EInjuryBodyPart::Head;
    if (N.StartsWith(TEXT("spine")) || N==TEXT("pelvis")) return EInjuryBodyPart::Torso;
    if (!L && !R) return EInjuryBodyPart::Unknown;
    if (N.StartsWith(TEXT("upperarm")) || N.StartsWith(TEXT("clavicle"))) return L ? EInjuryBodyPart::LeftUpperArm : EInjuryBodyPart::RightUpperArm;
    if (N.StartsWith(TEXT("lowerarm"))) return L ? EInjuryBodyPart::LeftForearm : EInjuryBodyPart::RightForearm;
    if (N.StartsWith(TEXT("hand")) || N.StartsWith(TEXT("thumb")) || N.StartsWith(TEXT("index")) || N.StartsWith(TEXT("middle")) || N.StartsWith(TEXT("ring")) || N.StartsWith(TEXT("pinky"))) return L ? EInjuryBodyPart::LeftHand : EInjuryBodyPart::RightHand;
    if (N.StartsWith(TEXT("thigh"))) return L ? EInjuryBodyPart::LeftThigh : EInjuryBodyPart::RightThigh;
    if (N.StartsWith(TEXT("calf"))) return L ? EInjuryBodyPart::LeftCalf : EInjuryBodyPart::RightCalf;
    if (N.StartsWith(TEXT("foot")) || N.StartsWith(TEXT("ball"))) return L ? EInjuryBodyPart::LeftFoot : EInjuryBodyPart::RightFoot;
    return EInjuryBodyPart::Unknown;
}
void UInjuryComponent::ApplyHealthDamage(float Amount) { const auto Old=State; SyncTuning(); State.Damage(Amount); PublishChanges(Old); }
void UInjuryComponent::HandleBleedTick()
{
    const auto Old=State; SyncTuning(); State.BleedTick(); PublishChanges(Old);
    const float Interval=FMath::IsFinite(BleedIntervalSeconds) ? FMath::Max(0.01f,BleedIntervalSeconds) : 0.5f;
    if (State.Bleeding && GetWorld() && !FMath::IsNearlyEqual(ActiveBleedInterval,Interval))
    {
        ActiveBleedInterval=Interval;
        GetWorld()->GetTimerManager().SetTimer(BleedTimer,this,&UInjuryComponent::HandleBleedTick,Interval,true);
    }
}
void UInjuryComponent::StopBleeding() { const auto Old=State; State.Bleeding=false; PublishChanges(Old); }
void UInjuryComponent::ConfigureBleeding(float IntervalSeconds, float DamagePerTick, float MinimumHealth)
{
    if (!FMath::IsFinite(IntervalSeconds) || !FMath::IsFinite(DamagePerTick) || !FMath::IsFinite(MinimumHealth)) return;
    BleedIntervalSeconds=FMath::Max(0.01f,IntervalSeconds); BleedDamagePerTick=FMath::Max(0.f,DamagePerTick); BleedMinimumHealth=FMath::Max(1.f,MinimumHealth);
    const auto Old=State; SyncTuning(); PublishChanges(Old);
    if (State.Bleeding && GetWorld() && !FMath::IsNearlyEqual(ActiveBleedInterval,BleedIntervalSeconds))
    {
        ActiveBleedInterval=BleedIntervalSeconds;
        GetWorld()->GetTimerManager().SetTimer(BleedTimer,this,&UInjuryComponent::HandleBleedTick,ActiveBleedInterval,true);
    }
}
void UInjuryComponent::TreatTorso(float HealAmount)
{
    if (IsDead() || !FMath::IsFinite(HealAmount) || HealAmount<0) return;
    const auto Old=State; SyncTuning(); const bool bWasBroken=IsRegionBroken(EInjuryRegion::Torso); State.Bleeding=false; State.Wounds[static_cast<int>(InjuryRules::Part::Torso)]=false;
    PartHealth[PartIndex(EInjuryRegion::Torso)]=PartMaxHealth;
    State.Health=FMath::Min(State.MaxHealth,State.Health+HealAmount); PublishChanges(Old);
    if (bWasBroken) OnRegionBrokenChanged.Broadcast(EInjuryRegion::Torso,false);
}
void UInjuryComponent::PublishChanges(const InjuryRules::State& Old)
{
    if (!State.Bleeding && GetWorld()) GetWorld()->GetTimerManager().ClearTimer(BleedTimer);
    if (Old.Health!=State.Health || Old.MaxHealth!=State.MaxHealth) OnHealthChanged.Broadcast(State.Health,State.MaxHealth);
    if (Old.Tier()!=State.Tier()) OnBloodVisionTierChanged.Broadcast(State.Tier(),State.Tier()/4.f);
    for (int I=2; I<static_cast<int>(InjuryRules::Part::Count); ++I)
        if (Old.Wounds[I]!=State.Wounds[I]) OnBodyPartInjuryChanged.Broadcast(static_cast<EInjuryBodyPart>(I),State.Wounds[I]);
    const bool Before[]={Old.IsInjured(InjuryRules::Part::Torso),Old.LeftArm(),Old.RightArm(),Old.LeftLeg(),Old.RightLeg()};
    const bool After[]={State.IsInjured(InjuryRules::Part::Torso),State.LeftArm(),State.RightArm(),State.LeftLeg(),State.RightLeg()};
    for (int I=0;I<5;++I) if (Before[I]!=After[I]) OnRegionInjuryChanged.Broadcast(static_cast<EInjuryRegion>(I+2),After[I]);
    if (Old.Recoil()!=State.Recoil() || Old.ReloadDuration()!=State.ReloadDuration() || Old.MoveSpeed()!=State.MoveSpeed())
    {
        OnInjuryModifiersChanged.Broadcast(State.Recoil(),State.ReloadDuration(),State.MoveSpeed());
        OnGameplayModifiersChanged.Broadcast(State.ReloadDuration(),State.ReloadSpeed(),State.MoveSpeed());
    }
    if (Old.Bleeding!=State.Bleeding) OnBleedingChanged.Broadcast(State.Bleeding);
    if (Old.Health>0 && State.Health<=0) { EndFlash(); OnDeath.Broadcast(); }
}
void UInjuryComponent::ResetInjuries()
{
    if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(BleedTimer);
    EndFlash(); SyncTuning(); State.Reset(); ResetPartHealth(); BroadcastCurrentState(); OnReset.Broadcast();
}
void UInjuryComponent::BroadcastCurrentState()
{
    OnHealthChanged.Broadcast(State.Health,State.MaxHealth);
    OnBloodVisionTierChanged.Broadcast(State.Tier(),State.Tier()/4.f);
    for (int I=2; I<static_cast<int>(InjuryRules::Part::Count); ++I) OnBodyPartInjuryChanged.Broadcast(static_cast<EInjuryBodyPart>(I),State.Wounds[I]);
    for (int I=2;I<=6;++I) OnRegionInjuryChanged.Broadcast(static_cast<EInjuryRegion>(I),IsRegionInjured(static_cast<EInjuryRegion>(I)));
    // 同步当前破坏状态，供刚绑定事件或刚创建的 UI 初始化。
    for (int I=2;I<=6;++I) OnRegionBrokenChanged.Broadcast(static_cast<EInjuryRegion>(I),IsRegionBroken(static_cast<EInjuryRegion>(I)));
    OnInjuryModifiersChanged.Broadcast(State.Recoil(),State.ReloadDuration(),State.MoveSpeed());
    OnGameplayModifiersChanged.Broadcast(State.ReloadDuration(),State.ReloadSpeed(),State.MoveSpeed());
    OnBleedingChanged.Broadcast(State.Bleeding);
    OnHeadConditionChanged.Broadcast(GetHeadState());
    // 逐条通道同步：进行中的补发请求，未进行中的补发结束，供刚绑定事件或刚创建的 UI 初始化。
    const EInjuryHeadState Heads[2]={EInjuryHeadState::Flashbang,EInjuryHeadState::StunGrenade};
    for (int I=0;I<2;++I)
        if (BlindChannels[I].bActive) OnBlindRequested.Broadcast(Heads[I],BlindChannelOpacity(BlindChannels[I]),BlindChannelRemaining(BlindChannels[I]),BlindChannels[I].Curve);
    if (IsFlashed()) OnFlashRequested.Broadcast(GetFlashOpacity(),GetFlashRemainingSeconds()); else OnFlashEnded.Broadcast();
    if (IsStunned()) OnStunRequested.Broadcast(GetStunOpacity(),GetStunRemainingSeconds()); else OnStunEnded.Broadcast();
}
bool UInjuryComponent::EvaluateFlashExplosion(FVector ExplosionLocation, AActor* FlashActor)
{
    return EvaluateBlindExplosion(ExplosionLocation,FlashActor,EInjuryHeadState::Flashbang);
}
bool UInjuryComponent::EvaluateBlindExplosion(FVector ExplosionLocation, AActor* FlashActor, EInjuryHeadState Type)
{
    const APawn* Pawn=Cast<APawn>(GetOwner());
    APlayerController* PC=Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
    if ((Type!=EInjuryHeadState::Flashbang && Type!=EInjuryHeadState::StunGrenade) || !PC || !PC->PlayerCameraManager || !GetWorld() || IsDead() || ExplosionLocation.ContainsNaN()) return false;
    FVector Eye; FRotator Rotation; PC->GetPlayerViewPoint(Eye,Rotation);
    const FVector Delta=ExplosionLocation-Eye;
    if (Delta.Size()>FlashMaxDistance || !FMath::IsFinite(FlashMaxDistance) || FlashMaxDistance<=0) return false;
    // 使用玩家的真实投影，适配摄像机 FOV 轴约束、窗口比例和分屏矩形。
    const ULocalPlayer* LocalPlayer=PC->GetLocalPlayer();
    if (!LocalPlayer || !LocalPlayer->ViewportClient || !LocalPlayer->ViewportClient->Viewport) return false;
    FSceneViewProjectionData Projection;
    if (!LocalPlayer->GetProjectionData(LocalPlayer->ViewportClient->Viewport,Projection)) return false;
    const FIntRect Rect=Projection.GetConstrainedViewRect();
    FVector2D Pixel;
    if (!FSceneView::ProjectWorldToScreen(ExplosionLocation,Rect,Projection.ComputeViewProjectionMatrix(),Pixel)) return false;
    if (Pixel.X<Rect.Min.X || Pixel.X>Rect.Max.X || Pixel.Y<Rect.Min.Y || Pixel.Y>Rect.Max.Y) return false;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(InjuryFlashLOS),true,GetOwner());
    if (FlashActor) Params.AddIgnoredActor(FlashActor);
    FHitResult Obstacle;
    if (GetWorld()->LineTraceSingleByChannel(Obstacle,Eye,ExplosionLocation,ECC_Visibility,Params)) return false;
    TriggerBlindness(Type); return BlindChannels[BlindIndex(Type)].bActive;
}
void UInjuryComponent::TriggerFlashForTest() { TriggerBlindness(EInjuryHeadState::Flashbang); }
void UInjuryComponent::TriggerStunForTest() { TriggerBlindness(EInjuryHeadState::StunGrenade); }
void UInjuryComponent::TriggerBlindness(EInjuryHeadState Type)
{
    const int32 Index=BlindIndex(Type);
    if (Index==INDEX_NONE || IsDead() || !GetWorld()) return;
    const float ConfigDuration=Index==0 ? FlashDurationSeconds : StunDurationSeconds;
    if (!FMath::IsFinite(ConfigDuration) || ConfigDuration<=0 || !FMath::IsFinite(BlindInitialOpacity)) return;
    // 同类型再次触发：重开这条通道的计时并重新广播，视觉上覆盖前一次（另一条通道独立衰减）。
    FInjuryBlindChannel& Channel=BlindChannels[Index];
    Channel.Duration=ConfigDuration; Channel.InitialOpacity=FMath::Clamp(BlindInitialOpacity,0.f,1.f);
    Channel.EaseExponent=FMath::IsFinite(BlindEaseOutExponent) ? FMath::Max(1.f,BlindEaseOutExponent) : 2.f;
    Channel.Curve=BlindFadeCurve; Channel.bActive=true;
    GetWorld()->GetTimerManager().SetTimer(Channel.Timer,FTimerDelegate::CreateUObject(this,&UInjuryComponent::EndBlindChannel,Type),ConfigDuration,false);
    OnHeadConditionChanged.Broadcast(GetHeadState());
    OnBlindRequested.Broadcast(Type,Channel.InitialOpacity,Channel.Duration,Channel.Curve);
    if (Index==0) OnFlashRequested.Broadcast(Channel.InitialOpacity,Channel.Duration);
    else OnStunRequested.Broadcast(Channel.InitialOpacity,Channel.Duration);
}
int32 UInjuryComponent::BlindIndex(EInjuryHeadState Type)
{
    return Type==EInjuryHeadState::Flashbang ? 0 : Type==EInjuryHeadState::StunGrenade ? 1 : INDEX_NONE;
}
float UInjuryComponent::BlindChannelRemaining(const FInjuryBlindChannel& Channel) const
{
    if (!Channel.bActive || !GetWorld()) return 0.f;
    return FMath::Max(0.f,GetWorld()->GetTimerManager().GetTimerRemaining(Channel.Timer));
}
float UInjuryComponent::BlindChannelOpacity(const FInjuryBlindChannel& Channel) const
{
    if (!Channel.bActive || Channel.Duration<=0) return 0.f;
    const float Progress=FMath::Clamp(1.f-BlindChannelRemaining(Channel)/Channel.Duration,0.f,1.f);
    if (Progress>=1) return 0.f;
    // 前 BlindHoldFraction 的时间保持满强度，之后才按曲线衰减，避免一触发就开始变淡。
    const float Hold=FMath::Clamp(BlindHoldFraction,0.f,0.95f);
    if (Progress<=Hold) return Channel.InitialOpacity;
    const float FadeProgress=(Progress-Hold)/(1.f-Hold);
    const float Weight=Channel.Curve ? Channel.Curve->GetFloatValue(FadeProgress) : FMath::Pow(1.f-FadeProgress,Channel.EaseExponent);
    return Channel.InitialOpacity*(FMath::IsFinite(Weight) ? FMath::Clamp(Weight,0.f,1.f) : 0.f);
}
float UInjuryComponent::GetBlindRemainingSeconds() const
{
    return FMath::Max(BlindChannelRemaining(BlindChannels[0]),BlindChannelRemaining(BlindChannels[1]));
}
float UInjuryComponent::GetBlindOpacity() const
{
    return FMath::Max(BlindChannelOpacity(BlindChannels[0]),BlindChannelOpacity(BlindChannels[1]));
}
void UInjuryComponent::EndBlindChannel(EInjuryHeadState Type)
{
    const int32 Index=BlindIndex(Type);
    if (Index==INDEX_NONE || !BlindChannels[Index].bActive) return;
    FInjuryBlindChannel& Channel=BlindChannels[Index];
    if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(Channel.Timer);
    Channel.bActive=false; Channel.Duration=0.f; Channel.Curve=nullptr;
    OnHeadConditionChanged.Broadcast(GetHeadState());
    OnBlindEnded.Broadcast(Type);
    if (Index==0) OnFlashEnded.Broadcast(); else OnStunEnded.Broadcast();
}
void UInjuryComponent::EndFlash()
{
    // 死亡、重置和组件销毁时两条通道一起结束。
    EndBlindChannel(EInjuryHeadState::Flashbang);
    EndBlindChannel(EInjuryHeadState::StunGrenade);
}

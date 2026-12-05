#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "InjuryRules.h"
#include "InjuryComponent.generated.h"
class UCurveFloat;

// 枚举顺序与纯规则保持一致；Unknown 不会误当躯干。
UENUM(BlueprintType)
enum class EInjuryBodyPart : uint8
{
    Unknown, Head, Torso, LeftUpperArm, RightUpperArm, LeftForearm, RightForearm,
    LeftHand, RightHand, LeftThigh, RightThigh, LeftCalf, RightCalf, LeftFoot, RightFoot
};

UENUM(BlueprintType)
enum class EInjuryRegion : uint8 { Unknown, Head, Torso, LeftArm, RightArm, LeftLeg, RightLeg };
UENUM(BlueprintType)
enum class EInjuryHeadState : uint8 { Normal, Flashbang, StunGrenade };
UENUM(BlueprintType)
enum class EInjuryStackingPolicy : uint8 { Unified, StackBothSides };

// 对外使用的六区状态：头部是道具状态，其他五区是受损布尔值。
USTRUCT(BlueprintType)
struct FInjuryRegionStates
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="Injury") EInjuryHeadState Head = EInjuryHeadState::Normal;
    UPROPERTY(BlueprintReadOnly, Category="Injury") bool bTorsoInjured = false;
    UPROPERTY(BlueprintReadOnly, Category="Injury") bool bLeftArmInjured = false;
    UPROPERTY(BlueprintReadOnly, Category="Injury") bool bRightArmInjured = false;
    UPROPERTY(BlueprintReadOnly, Category="Injury") bool bLeftLegInjured = false;
    UPROPERTY(BlueprintReadOnly, Category="Injury") bool bRightLegInjured = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FInjuryHealthEvent, float, Health, float, MaxHealth);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FInjuryTierEvent, int32, Tier, float, Strength);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FInjuryPartEvent, EInjuryBodyPart, Part, bool, bInjured);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FInjuryModifierEvent, float, RecoilMultiplier, float, ReloadDurationMultiplier, float, MoveSpeedMultiplier);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FInjuryFlashEvent, float, WhiteStrength, float, DurationSeconds);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FInjuryBleedEvent, bool, bBleeding);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FInjurySimpleEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FInjuryRegionEvent, EInjuryRegion, Region, bool, bInjured);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FInjuryRegionBrokenEvent, EInjuryRegion, Region, bool, bBroken);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FInjuryHeadEvent, EInjuryHeadState, HeadState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FInjuryBlindEvent, EInjuryHeadState, Type, float, InitialOpacity, float, DurationSeconds, UCurveFloat*, FadeCurve);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FInjuryGameplayModifierEvent, float, ReloadDurationMultiplier, float, ReloadSpeedMultiplier, float, MoveSpeedMultiplier);

// 头部致盲按类型分两条独立通道：各自计时、曲线和透明度，可以同时生效，互不覆盖。
USTRUCT()
struct FInjuryBlindChannel
{
    GENERATED_BODY()
    UPROPERTY() TObjectPtr<UCurveFloat> Curve = nullptr;
    bool bActive = false;
    float Duration = 0.f;
    float InitialOpacity = 0.f;
    float EaseExponent = 2.f;
    FTimerHandle Timer;
};

UCLASS(ClassGroup=(Injury), BlueprintType, Blueprintable, meta=(BlueprintSpawnableComponent))
class INJURYLAB_API UInjuryComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UInjuryComponent();
    // 所有可调数值均可由蓝图/组件详情编辑。头部外部命中可扣血，但不建立普通伤口。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Tuning", meta=(ClampMin="1")) float MaximumHealth = 100;
    // 每个部位独立的耐久上限；躯干和四肢使用，头部没有部位耐久。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Parts", meta=(ClampMin="1")) float PartMaxHealth = 30;
    // 部位耐久降到该比例时进入受伤状态；0.3 表示 30%。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Parts", meta=(ClampMin="0", ClampMax="1")) float InjuredThreshold = 0.3f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Bleeding", meta=(ClampMin="0.01")) float BleedIntervalSeconds = 0.5f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Bleeding", meta=(ClampMin="0")) float BleedDamagePerTick = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Bleeding", meta=(ClampMin="1")) float BleedMinimumHealth = 1;
    // 血雾/血丝透明度：Tier 0–4 映射到 0..MaxOpacity，档位切换时按 FadeSeconds 插值。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|BloodVision", meta=(ClampMin="0", ClampMax="1")) float BloodVisionMaxOpacity = 0.1f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|BloodVision", meta=(ClampMin="0")) float BloodVisionFadeSeconds = 0.5f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Tuning", meta=(ClampMin="1")) float InjuredReloadDurationMultiplier = 1.5f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Tuning", meta=(ClampMin="0", ClampMax="1")) float InjuredMoveSpeedMultiplier = 0.6f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Tuning", meta=(ClampMin="1")) float InjuredRecoilMultiplier = 5.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Tuning", meta=(ClampMin="0", ClampMax="1")) float InjuredSensitivityMultiplier = 0.3f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Tuning") EInjuryStackingPolicy ArmStackingPolicy = EInjuryStackingPolicy::Unified;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Tuning") EInjuryStackingPolicy LegStackingPolicy = EInjuryStackingPolicy::Unified;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Flash", meta=(ClampMin="0.01")) float FlashDurationSeconds = 3.6f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Flash", meta=(ClampMin="0.01")) float StunDurationSeconds = 2.2f;
    // 满强度保持段占总时长的比例：0.4 表示前 40% 时间白屏全白，之后才开始 Ease Out 衰减。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Flash", meta=(ClampMin="0", ClampMax="0.95")) float BlindHoldFraction = 0.4f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Flash", meta=(ClampMin="0", ClampMax="1")) float BlindInitialOpacity = 1;
    // 归一化曲线：横轴 0–1 为时间进度，纵轴 1–0 为剩余透明度；空值使用 Ease Out。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Flash") TObjectPtr<UCurveFloat> BlindFadeCurve;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Flash", meta=(ClampMin="1")) float BlindEaseOutExponent = 2;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Flash", meta=(ClampMin="1")) float FlashMaxDistance = 2000;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Hit") TMap<FName, EInjuryBodyPart> BoneOverrides;

    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjuryHealthEvent OnHealthChanged;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjuryTierEvent OnBloodVisionTierChanged;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjuryPartEvent OnBodyPartInjuryChanged;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjuryModifierEvent OnInjuryModifiersChanged;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjuryFlashEvent OnFlashRequested;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjurySimpleEvent OnFlashEnded;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjuryBleedEvent OnBleedingChanged;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjurySimpleEvent OnDeath;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjurySimpleEvent OnReset;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjuryRegionEvent OnRegionInjuryChanged;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjuryRegionBrokenEvent OnRegionBrokenChanged;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjuryHeadEvent OnHeadConditionChanged;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjuryBlindEvent OnBlindRequested;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjuryHeadEvent OnBlindEnded;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjuryFlashEvent OnStunRequested;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjurySimpleEvent OnStunEnded;
    UPROPERTY(BlueprintAssignable, Category="Injury|Events") FInjuryGameplayModifierEvent OnGameplayModifiersChanged;

    UFUNCTION(BlueprintCallable, Category="Injury|Hit") bool ApplyDamageToPart(EInjuryRegion Part, float DamageAmount = 0);
    UFUNCTION(BlueprintCallable, Category="Injury|Hit") EInjuryRegion ApplyExternalHit(const FHitResult& Hit);
    UFUNCTION(BlueprintPure, Category="Injury|State") FInjuryRegionStates GetRegionStates() const;
    UFUNCTION(BlueprintPure, Category="Injury|State") bool IsRegionInjured(EInjuryRegion Region) const;
    // 部位耐久归零（破坏）查询；头部没有部位耐久，恒为 false。
    UFUNCTION(BlueprintPure, Category="Injury|State") bool IsRegionBroken(EInjuryRegion Region) const;
    // 头部没有部位耐久；其他区域返回 0..PartMaxHealth。
    UFUNCTION(BlueprintPure, Category="Injury|Parts") float GetPartHealth(EInjuryRegion Region) const;
    UFUNCTION(BlueprintPure, Category="Injury|Parts") float GetPartHealthPercent(EInjuryRegion Region) const;
    UFUNCTION(BlueprintPure, Category="Injury|Parts") float GetPartMaxHealth(EInjuryRegion Region) const;
    UFUNCTION(BlueprintPure, Category="Injury|Hit") EInjuryRegion ResolveRegion(FName BoneName) const;
    // 不依赖组件实例的骨骼名解析，供靶人这类没有 InjuryComponent 的对象复用。
    UFUNCTION(BlueprintPure, Category="Injury|Hit") static EInjuryBodyPart ResolveBodyPartByBoneName(FName BoneName);
    UFUNCTION(BlueprintPure, Category="Injury|Hit") static EInjuryRegion ResolveRegionByBoneName(FName BoneName);

    UFUNCTION(BlueprintPure, Category="Injury|Hit") EInjuryBodyPart ResolveBodyPart(FName BoneName) const;
    UFUNCTION(BlueprintCallable, Category="Injury|Health") void ApplyHealthDamage(float Amount);
    UFUNCTION(BlueprintCallable, Category="Injury|Recovery") void ResetInjuries();
    UFUNCTION(BlueprintCallable, Category="Injury|Recovery") void StopBleeding();
    UFUNCTION(BlueprintCallable, Category="Injury|Recovery") void TreatTorso(float HealAmount = 0);
    UFUNCTION(BlueprintCallable, Category="Injury|Bleeding") void ConfigureBleeding(float IntervalSeconds, float DamagePerTick, float MinimumHealth);
    // 正式闪光入口：以玩家摄像机为准，检查屏幕范围、距离和遮挡。
    UFUNCTION(BlueprintCallable, Category="Injury|Flash") bool EvaluateFlashExplosion(FVector ExplosionLocation, AActor* FlashActor);
    // 实验/已经完成可见性判定的调用者使用此入口；不产生头部伤口。
    UFUNCTION(BlueprintCallable, Category="Injury|Flash") void TriggerFlashForTest();
    UFUNCTION(BlueprintCallable, Category="Injury|Flash") void TriggerStunForTest();
    UFUNCTION(BlueprintCallable, Category="Injury|Flash") void TriggerBlindness(EInjuryHeadState Type);
    UFUNCTION(BlueprintCallable, Category="Injury|Flash") bool EvaluateBlindExplosion(FVector ExplosionLocation, AActor* SourceActor, EInjuryHeadState Type);
    UFUNCTION(BlueprintCallable, Category="Injury|Events") void BroadcastCurrentState();
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetHealth() const { return State.Health; }
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetMaxHealth() const { return State.MaxHealth; }
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetHealthPercent() const { return State.MaxHealth>0 ? FMath::Clamp(State.Health/State.MaxHealth,0.f,1.f) : 0; }
    UFUNCTION(BlueprintPure, Category="Injury|State") int32 GetBloodVisionTier() const { return State.Tier(); }
    // 当前血雾透明度；MaxOpacity < 0 时使用组件 Details 的 Blood Vision Max Opacity。
    // 每档透明度 = 档位比例（0/0.25/0.5/0.75/1）× MaxOpacity，切换档位时插值。
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetBloodVisionOpacity(float MaxOpacity = -1.f) const;
    UFUNCTION(BlueprintPure, Category="Injury|State") bool IsBodyPartInjured(EInjuryBodyPart Part) const;
    UFUNCTION(BlueprintPure, Category="Injury|State") bool IsBleeding() const { return State.Bleeding; }
    UFUNCTION(BlueprintPure, Category="Injury|State") bool IsDead() const { return State.Health <= 0; }
    // 闪光与震撼各占一条通道，可以同时存在；同类型再次触发只覆盖自己那条。
    UFUNCTION(BlueprintPure, Category="Injury|State") bool IsFlashed() const { return BlindChannels[0].bActive; }
    UFUNCTION(BlueprintPure, Category="Injury|State") bool IsStunned() const { return BlindChannels[1].bActive; }
    UFUNCTION(BlueprintPure, Category="Injury|State") bool IsBlinded() const { return IsFlashed() || IsStunned(); }
    // 两条通道同时生效时优先报闪光；分层表现请改用 IsFlashed / IsStunned。
    UFUNCTION(BlueprintPure, Category="Injury|State") EInjuryHeadState GetHeadState() const { return IsFlashed() ? EInjuryHeadState::Flashbang : IsStunned() ? EInjuryHeadState::StunGrenade : EInjuryHeadState::Normal; }
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetBlindRemainingSeconds() const;
    // 两条通道里较强的一条，供只需要一个总强度的调用方使用。
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetBlindOpacity() const;
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetFlashOpacity() const { return BlindChannelOpacity(BlindChannels[0]); }
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetStunOpacity() const { return BlindChannelOpacity(BlindChannels[1]); }
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetFlashRemainingSeconds() const { return BlindChannelRemaining(BlindChannels[0]); }
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetStunRemainingSeconds() const { return BlindChannelRemaining(BlindChannels[1]); }
    // 右手破坏后后坐力提高；腹部（Torso）破坏后灵敏度降低。
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetRecoilMultiplier() const { return IsRegionBroken(EInjuryRegion::RightArm) ? InjuredRecoilMultiplier : 1.f; }
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetSensitivityMultiplier() const { return IsRegionBroken(EInjuryRegion::Torso) ? InjuredSensitivityMultiplier : 1.f; }
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetReloadDurationMultiplier() const { return State.ReloadDuration(); }
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetReloadSpeedMultiplier() const { return State.ReloadSpeed(); }
    // 致盲（震撼弹）期间由表现层写入的额外移速系数，1 表示无影响；不影响换弹与武器动画
    UPROPERTY(BlueprintReadWrite, Category="Injury|Flash") float BlindMoveScale = 1.f;
    UFUNCTION(BlueprintPure, Category="Injury|State") float GetMoveSpeedMultiplier() const { return State.MoveSpeed() * FMath::Clamp(BlindMoveScale, 0.05f, 1.f); }

protected:
    virtual void BeginPlay() override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    InjuryRules::State State;
    FTimerHandle BleedTimer;
    // 下标 0 = 闪光，1 = 震撼。
    UPROPERTY() FInjuryBlindChannel BlindChannels[2];
    float ActiveBleedInterval = 0.5f;
    // 下标 1–6 对应 EInjuryRegion；下标 0 不使用。头部没有部位耐久。
    float PartHealth[7] = {};
    // BloodVisionLevel 是 0..1 的档位比例，乘以调用方传入的最大透明度得到最终值。
    float BloodVisionLevel = 0.f, BloodVisionBlendStart = 0.f, BloodVisionBlendTarget = 0.f, BloodVisionBlendElapsed = 0.f;
    float BloodVisionTargetLevel() const;
    static bool HasPartHealth(EInjuryRegion Region);
    static int32 PartIndex(EInjuryRegion Region);
    static EInjuryRegion ToRegion(EInjuryBodyPart Part);
    bool ApplyPartDamage(EInjuryBodyPart Part, float Amount);
    bool IsPartInjured(EInjuryRegion Region) const;
    void DamagePart(EInjuryRegion Region, float Amount);
    void ResetPartHealth();
    void SyncTuning();
    void PublishChanges(const InjuryRules::State& Old);
    void HandleBleedTick();
    void EndFlash();
    void EndBlindChannel(EInjuryHeadState Type);
    float BlindChannelRemaining(const FInjuryBlindChannel& Channel) const;
    float BlindChannelOpacity(const FInjuryBlindChannel& Channel) const;
    static int32 BlindIndex(EInjuryHeadState Type);
    UFUNCTION() void HandlePointDamage(AActor* DamagedActor, float Damage, AController* Instigator, FVector HitLocation, UPrimitiveComponent* HitComponent, FName BoneName, FVector ShotDirection, const UDamageType* DamageType, AActor* DamageCauser);
};

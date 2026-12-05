#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "BlindEffectsSubsystem.generated.h"

class UInjuryComponent;
class UAudioComponent;
class USoundBase;
class USoundMix;
class USoundClass;
class APostProcessVolume;

/** 一次耳鸣触发对应一层声音：多次触发各自独立衰减，听感上是叠加（更响、更持久）。 */
USTRUCT()
struct FTinnitusLayer
{
    GENERATED_BODY()
    UPROPERTY() TObjectPtr<class UAudioComponent> Audio = nullptr;
    float PlayAt = 0.f;
    float EndAt = 0.f;
    float PeakVolume = 0.f;
};

/**
 * 头部致盲的非画面部分：耳鸣、耳鸣期间的外部声音压制、以及冲击后的后处理。
 * 画面（白屏、定格帧）由 WBP_InjuryHUD 负责，这里不再挂任何 Slate 覆盖层。
 * 游戏实例创建后自动挂载；控制台命令 InjuryLab.BlindFlash / InjuryLab.BlindStun 可在非 Shipping 包中演示。
 */
UCLASS()
class INJURYLAB_API UBlindEffectsSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void DemoTrigger(bool bFlashbang);
private:
    bool Tick(float DeltaSeconds);
    bool AcquireInjury(UInjuryComponent*& OutInjury);

    // DurationSeconds <= 0 时用设置里的兜底时长；音量按剩余比例线性降到 0。
    void PlayTinnitus(float DurationSeconds, float Volume);
    class USoundBase* ResolveTinnitusSound();
    void UpdateTinnitus();
    void StopTinnitus();

    // 用运行时生成的无边界后处理体积做降饱和 / 压暗 / 边缘收窄 / 色散。
    void EnsurePostProcess();
    void UpdatePostProcess(float FlashOpacity, float StunOpacity, float Now);

    // 耳鸣期间压低外部声音（音量 + 低通），随耳鸣一起恢复。
    void EnsureMuffleMix();
    void UpdateMuffle(float Now, float Strength);
    void StopMuffle();

    UPROPERTY() TObjectPtr<USoundBase> TinnitusAsset;
    // 兜底合成音需要被引用住，否则播放中途会被 GC。
    UPROPERTY() TObjectPtr<USoundBase> TinnitusFallback;
    // 每次触发一层；最多 4 层，超出丢掉最早的一层。
    UPROPERTY() TArray<FTinnitusLayer> TinnitusLayers;
    UPROPERTY() TObjectPtr<APostProcessVolume> PostVolume;
    UPROPERTY() TObjectPtr<USoundMix> MuffleMix;
    UPROPERTY() TObjectPtr<USoundClass> MuffleTargetClass;

    float NextMuffleUpdateAt = -1.f;
    bool bMuffleActive = false;
    bool bFlashActive = false;
    bool bStunActive = false;
    float LastFlashRemaining = 0.f;
    float LastStunRemaining = 0.f;

    FTSTicker::FDelegateHandle TickerHandle;
};
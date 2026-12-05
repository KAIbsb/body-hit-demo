#pragma once
#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "BlindEffectsSettings.generated.h"

/**
 * 致盲表现的可调参数（项目设置 → 游戏 → 部位受击·致盲表现）。
 * 运行中改也会立即生效，因为表现层每帧读这里的值。
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "部位受击 · 致盲表现"))
class INJURYLAB_API UBlindEffectsSettings : public UDeveloperSettings
{
    GENERATED_BODY()
public:
    UBlindEffectsSettings();

    // 闪光弹

    // 白屏改由 HUD 的 VisualEffectsLayer_0 表现后，子系统不再画自己的全屏白；勾上可回看旧效果。
    UPROPERTY(config, EditAnywhere, Category = "闪光弹")
    bool bEnableFlashVisual = false;

    // 震撼弹

    UPROPERTY(config, EditAnywhere, Category = "震撼弹", meta = (ClampMin = "0.5", ClampMax = "15.0"))
    float StunRecoverSeconds = 3.2f;

    UPROPERTY(config, EditAnywhere, Category = "震撼弹", meta = (ClampMin = "0.05", ClampMax = "1.0"))
    float StunMoveScale = 0.35f;

    // 震撼画面改由 HUD 图层表现后，子系统不再画自己的模糊/暗角/抖动与减速；勾上可回看旧效果。
    UPROPERTY(config, EditAnywhere, Category = "震撼弹")
    bool bEnableStunVisual = false;

    UPROPERTY(config, EditAnywhere, Category = "震撼弹", meta = (ClampMin = "0.2", ClampMax = "30.0"))
    float StunLookSpeed = 2.5f;

    UPROPERTY(config, EditAnywhere, Category = "震撼弹", meta = (ClampMin = "0.0", ClampMax = "60.0"))
    float StunShakeAmplitude = 12.f;

    UPROPERTY(config, EditAnywhere, Category = "震撼弹", meta = (ClampMin = "1", ClampMax = "20"))
    int32 StunBlurRadius = 5;

    UPROPERTY(config, EditAnywhere, Category = "震撼弹", meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float StunVignetteStrength = 0.9f;

    // 震撼弹的耳鸣音量。
    UPROPERTY(config, EditAnywhere, Category = "耳鸣", meta = (ClampMin = "0.0", ClampMax = "1.0", DisplayName = "震撼弹耳鸣音量"))
    float TinnitusVolume = 0.4f;

    // 闪光弹的声学效应现实中同样存在，但明显弱于震撼弹：更轻、更闷、音调更低。
    UPROPERTY(config, EditAnywhere, Category = "耳鸣", meta = (ClampMin = "0.0", ClampMax = "1.0", DisplayName = "闪光弹耳鸣音量"))
    float FlashTinnitusVolume = 0.15f;

    // 耳鸣期间压低外部声音（枪声、脚步）：音高降低会带来"闷在水里"的听感。
    UPROPERTY(config, EditAnywhere, Category = "耳鸣", meta = (ClampMin = "0.0", ClampMax = "1.0", DisplayName = "耳鸣期间外部音量"))
    float MuffleVolume = 0.3f;

    // 外部声音的音高：1 = 不改音高（默认），改小会带"变调"的失真感，优先用低通来表现闷。
    UPROPERTY(config, EditAnywhere, Category = "耳鸣", meta = (ClampMin = "0.3", ClampMax = "1.2", DisplayName = "耳鸣期间外部音高"))
    float MufflePitch = 1.f;

    // 低通截止频率：越低越"闷"，0 = 不做低通。真实的脉冲噪声后听觉会明显变得发闷。
    UPROPERTY(config, EditAnywhere, Category = "耳鸣", meta = (ClampMin = "0.0", ClampMax = "20000.0", DisplayName = "耳鸣期间低通(Hz)"))
    float MuffleLowPassHz = 1200.f;

    // 从素材的第几秒开始播；素材开头是很响的爆音段，跳过它直接进入"嗡嗡"的尾音。
    UPROPERTY(config, EditAnywhere, Category = "耳鸣", meta = (ClampMin = "0.0", ClampMax = "5.0", DisplayName = "素材起始偏移(秒)"))
    float TinnitusClipOffsetSeconds = 0.5f;

    // 效果出现后隔多久才出声，0 = 立刻响。
    UPROPERTY(config, EditAnywhere, Category = "耳鸣", meta = (ClampMin = "0.0", ClampMax = "3.0", DisplayName = "出声延迟(秒)"))
    float TinnitusDelaySeconds = 0.f;

    // 拿不到效果时长时的兜底时长；正常会用震撼/闪光的实际持续时间。
    UPROPERTY(config, EditAnywhere, Category = "耳鸣", meta = (ClampMin = "0.2", ClampMax = "10.0", DisplayName = "兜底时长(秒)"))
    float TinnitusSeconds = 1.8f;

    // ---- 后处理（运行时创建的无边界后处理体积，不需要任何资产） ----
    // 视觉系统被强光/巨响冲击后的典型表现：饱和度下降、边缘收窄发暗、轻微色散。
    UPROPERTY(config, EditAnywhere, Category = "后处理", meta = (DisplayName = "启用后处理"))
    bool bEnablePostProcess = true;

    UPROPERTY(config, EditAnywhere, Category = "后处理|闪光弹", meta = (ClampMin = "0.0", ClampMax = "1.0", DisplayName = "剩余饱和度"))
    float FlashSaturation = 0.55f;

    UPROPERTY(config, EditAnywhere, Category = "后处理|闪光弹", meta = (ClampMin = "0.0", ClampMax = "1.0", DisplayName = "边缘变暗"))
    float FlashVignette = 0.35f;

    UPROPERTY(config, EditAnywhere, Category = "后处理|闪光弹", meta = (ClampMin = "0.0", ClampMax = "5.0", DisplayName = "色散强度"))
    float FlashFringe = 1.2f;

    UPROPERTY(config, EditAnywhere, Category = "后处理|震撼弹", meta = (ClampMin = "0.0", ClampMax = "1.0", DisplayName = "剩余饱和度"))
    float StunSaturation = 0.2f;

    UPROPERTY(config, EditAnywhere, Category = "后处理|震撼弹", meta = (ClampMin = "0.0", ClampMax = "1.0", DisplayName = "边缘变暗"))
    float StunVignette = 0.85f;

    UPROPERTY(config, EditAnywhere, Category = "后处理|震撼弹", meta = (ClampMin = "0.0", ClampMax = "5.0", DisplayName = "色散强度"))
    float StunFringe = 4.f;

    UPROPERTY(config, EditAnywhere, Category = "后处理|震撼弹", meta = (ClampMin = "0.0", ClampMax = "1.0", DisplayName = "整体压暗"))
    float StunDarkness = 0.25f;

    static const UBlindEffectsSettings* Get() { return GetDefault<UBlindEffectsSettings>(); }
};

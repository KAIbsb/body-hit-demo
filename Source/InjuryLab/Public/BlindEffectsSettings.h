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

    UPROPERTY(config, EditAnywhere, Category = "震撼弹", meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float TinnitusVolume = 0.4f;

    // 耳鸣持续时间与衰减：音量按 (剩余比例)^2 递减，到点直接停。
    UPROPERTY(config, EditAnywhere, Category = "震撼弹", meta = (ClampMin = "0.2", ClampMax = "10.0"))
    float TinnitusSeconds = 1.8f;

    static const UBlindEffectsSettings* Get() { return GetDefault<UBlindEffectsSettings>(); }
};

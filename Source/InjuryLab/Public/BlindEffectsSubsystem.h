#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Styling/SlateBrush.h"
#include "BlindEffectsSubsystem.generated.h"

class SOverlay;
class SImage;
class SWidget;
class UInjuryComponent;
class UTexture2D;
class UAudioComponent;
class UCharacterMovementComponent;
class USoundBase;

/**
 * 头部致盲的表现层：读 InjuryComponent 的闪光/震撼两条通道强度，驱动全屏视觉与音效。
 * 不依赖蓝图或玩家控制器，游戏实例创建后自动挂载；控制台命令 InjuryLab.BlindFlash / InjuryLab.BlindStun 可演示。
 */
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

UCLASS()
class INJURYLAB_API UBlindEffectsSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void DemoTrigger(bool bFlashbang);
    void StartMoveTest();
private:
    bool Tick(float DeltaSeconds);
    bool AcquireInjury(UInjuryComponent*& OutInjury);
    void EnsureOverlay();
    void DestroyOverlay();
    void RefreshViewportSize();
    void UpdateFlash(float FlashOpacity);
    void UpdateStun(float StunOpacity, double Now, float DeltaSeconds);
    void CaptureStunView();
    void ApplyBlurredTexture(const FString& Path, TSharedPtr<SImage>& Target, FSlateBrush& Brush, float& OutAlphaStart);
    // DurationSeconds <= 0 时用设置里的兜底时长；音量按剩余比例线性降到 0。
    void PlayTinnitus(float DurationSeconds, float Volume);
    class USoundBase* ResolveTinnitusSound();
    // 耳鸣期间压低外部声音，随耳鸣一起恢复。
    void EnsurePostProcess();
    // 用运行时后处理体积做降饱和 / 边缘变暗 / 色散，震撼期间叠加脉动。
    void UpdatePostProcess(float FlashOpacity, float StunOpacity, float Now);
    void EnsureMuffleMix();
    void UpdateMuffle(float Now, float Strength);
    void StopMuffle();
    void StopTinnitus();
    void ClearStunVisual();
    void ClearFlashVisual();
    void UpdateTinnitus();

    TSharedPtr<SOverlay> Root;
    TSharedPtr<SImage> FlashImage;
    TSharedPtr<SImage> FlashCore;
    TSharedPtr<SImage> StunViewImage;
    TSharedPtr<SImage> Vignette;
    TSharedPtr<SImage> StunTint;
    TSharedPtr<SImage> StunWhite;

    FSlateBrush FlashBrush;
    FSlateBrush CoreBrush;
    FSlateBrush StunViewBrush;
    FSlateBrush VignetteBrush;
    FSlateBrush StunBrush;
    FSlateBrush StunWhiteBrush;

    UPROPERTY() TObjectPtr<UTexture2D> CoreTexture;
    UPROPERTY() TObjectPtr<UTexture2D> VignetteTexture;
    UPROPERTY() TObjectPtr<UTexture2D> StunViewTexture;
    UPROPERTY() TObjectPtr<USoundBase> TinnitusAsset;
    // 兜底合成音需要被引用住，否则播放中途会被 GC。
    UPROPERTY() TObjectPtr<USoundBase> TinnitusFallback;
    // 每次触发一层；最多 4 层，超出丢掉最早的一层。
    UPROPERTY() TArray<FTinnitusLayer> TinnitusLayers;
    UPROPERTY() TObjectPtr<class APostProcessVolume> PostVolume;
    UPROPERTY() TObjectPtr<class USoundMix> MuffleMix;
    UPROPERTY() TObjectPtr<class USoundClass> MuffleTargetClass;
    float NextMuffleUpdateAt = -1.f;
    bool bMuffleActive = false;

    FString StunViewPath;
    FVector2D ViewportSize = FVector2D(1280.f, 720.f);

    bool bFlashActive = false;
    bool bStunActive = false;
    double FlashStart = 0.0;
    double StunStart = 0.0;
    float LastFlashRemaining = 0.f;
    float LastStunRemaining = 0.f;
    double FreezeStart = -1.0;
    double StunViewStart = -1.0;
    float StunViewAlpha = 0.f;

    FVector2D ShakeOffset = FVector2D::ZeroVector;
    float CachedMoveSpeed = 600.f;
    FRotator SmoothedRotation = FRotator::ZeroRotator;
    bool bRotationInit = false;
    bool bStunSlowApplied = false;
    bool bStunVisualOff = false;
    bool bFlashVisualOff = false;
    float SavedMoveMultiplier = 1.f;
    float SavedMaxAcceleration = 2048.f;
    bool bMoveTest = false;
    bool bMoveTestStunned = false;
    double MoveTestStunAt = 0.0;
    double MoveTestEnd = 0.0;
    double NextMoveLogAt = 0.0;

    FTSTicker::FDelegateHandle TickerHandle;
};

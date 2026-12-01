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
    void UpdateFlash(float FlashOpacity, double Now);
    void UpdateStun(float StunOpacity, double Now, float DeltaSeconds);
    void CaptureFreezeFrame();
    void CaptureStunView();
    void ApplyBlurredTexture(const FString& Path, TSharedPtr<SImage>& Target, FSlateBrush& Brush, float& OutAlphaStart);
    void PlayTinnitus();
    void StopTinnitus();

    TSharedPtr<SOverlay> Root;
    TSharedPtr<SImage> FlashImage;
    TSharedPtr<SImage> FlashCore;
    TSharedPtr<SImage> FreezeImage;
    TSharedPtr<SImage> StunViewImage;
    TSharedPtr<SImage> Vignette;
    TSharedPtr<SImage> StunTint;
    TSharedPtr<SImage> StunWhite;

    FSlateBrush FlashBrush;
    FSlateBrush CoreBrush;
    FSlateBrush FreezeBrush;
    FSlateBrush StunViewBrush;
    FSlateBrush VignetteBrush;
    FSlateBrush StunBrush;
    FSlateBrush StunWhiteBrush;

    UPROPERTY() TObjectPtr<UTexture2D> CoreTexture;
    UPROPERTY() TObjectPtr<UTexture2D> VignetteTexture;
    UPROPERTY() TObjectPtr<UTexture2D> FreezeTexture;
    UPROPERTY() TObjectPtr<UTexture2D> StunViewTexture;
    UPROPERTY() TObjectPtr<USoundBase> TinnitusAsset;
    UPROPERTY() TObjectPtr<UAudioComponent> TinnitusAudio;

    FString FreezePath;
    FString StunViewPath;
    FVector2D ViewportSize = FVector2D(1280.f, 720.f);

    bool bFlashActive = false;
    bool bStunActive = false;
    double FlashStart = 0.0;
    double StunStart = 0.0;
    double FreezeStart = -1.0;
    double StunViewStart = -1.0;
    float FreezeAlpha = 0.f;
    float StunViewAlpha = 0.f;

    FVector2D ShakeOffset = FVector2D::ZeroVector;
    float CachedMoveSpeed = 600.f;
    FRotator SmoothedRotation = FRotator::ZeroRotator;
    bool bRotationInit = false;
    bool bStunSlowApplied = false;
    bool bDurationsApplied = false;
    float SavedMoveMultiplier = 1.f;
    float SavedMaxAcceleration = 2048.f;
    bool bMoveTest = false;
    bool bMoveTestStunned = false;
    double MoveTestStunAt = 0.0;
    double MoveTestEnd = 0.0;
    double NextMoveLogAt = 0.0;

    FTSTicker::FDelegateHandle TickerHandle;
};

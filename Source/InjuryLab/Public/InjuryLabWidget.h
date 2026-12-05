#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Styling/SlateBrush.h"
#include "InjuryComponent.h"
#include "InjuryLabWidget.generated.h"
class UImage;
class USceneCaptureComponent2D;
class UTexture;
class UTextureRenderTarget2D;
UCLASS(Blueprintable)
class INJURYLAB_API UInjuryLabWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    UPROPERTY(BlueprintReadOnly, Category="Injury") TObjectPtr<UInjuryComponent> InjuryComponent;
    UFUNCTION(BlueprintCallable, Category="Injury") void SetInjuryComponent(UInjuryComponent* Component);
    UFUNCTION(BlueprintCallable, Category="Injury") void RefreshDisplay();
    // 震撼弹临时画面：先抓一帧玩家视野（不含 UI），铺到目标图层上按曲线渐出。
    // Target 为空时用 VisualEffectsLayer_1；InitialOpacity < 0 用组件上的默认值；FadeSeconds <= 0 用默认值。
    UFUNCTION(BlueprintCallable, Category="Injury|StunFrame") void PlayStunFrame(UImage* Target = nullptr, float InitialOpacity = -1.f, float FadeSeconds = -1.f);
    UFUNCTION(BlueprintCallable, Category="Injury|StunFrame") void StopStunFrame();
    UFUNCTION(BlueprintPure, Category="Injury|StunFrame") float GetStunFrameOpacity() const { return StunFrameOpacity; }
    // 起始透明度：留 1.0 以下，让画面一上来就能透过一点；渐出时长按秒。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|StunFrame", meta=(ClampMin="0", ClampMax="1")) float StunFrameInitialOpacity = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|StunFrame", meta=(ClampMin="0.01")) float StunFrameFadeSeconds = 1.5f;
    // 勾上后由 HUD 在震撼通道起始时自己抓帧，蓝图不用连线；关掉则只认手动调用 PlayStunFrame。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|StunFrame") bool bAutoPlayStunFrame = true;
    // 闪光层用纯白填充（不依赖蓝图里已有的图）；关掉则沿用蓝图指定的画刷。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Injury|Layers") bool bFlashLayerWhiteBrush = true;
protected:
    virtual void NativeConstruct() override;
    virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override;
private:
    float RefreshClock=0;
    void AdvanceStunFrame(float DeltaTime);
    void EnsureFlashLayer();
    UTextureRenderTarget2D* CaptureViewFrame();
    UPROPERTY() TObjectPtr<USceneCaptureComponent2D> ViewCapture;
    UPROPERTY() TObjectPtr<UTextureRenderTarget2D> StunFrameTarget;
    UPROPERTY() TObjectPtr<UImage> StunFrameImage;
    UPROPERTY() TObjectPtr<UImage> FlashLayer;
    UPROPERTY() TObjectPtr<UTexture> WhiteTexture;
    FSlateBrush StunFrameBrush;
    float StunFrameOpacity=0, StunFrameElapsed=0, ActiveInitialOpacity=1.f, ActiveFadeSeconds=1.5f;
    // 抓帧时的震撼剩余时间，用来把透明度归一化成 1 → 0 的比例。
    float ActiveFadeRemaining=1.f;
    float LastStunRemaining=0;
    // 上一次抓定格帧时的震撼剩余时间，用来区分同一次震撼和重新触发。
    bool bStunFrameActive=false, bStunFramePending=false, bStunWasStunned=false;
};

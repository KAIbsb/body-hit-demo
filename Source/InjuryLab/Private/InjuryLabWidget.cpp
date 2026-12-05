#include "InjuryLabWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/ProgressBar.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetRenderingLibrary.h"
void UInjuryLabWidget::NativeConstruct()
{
    Super::NativeConstruct();
    RefreshDisplay();
}
void UInjuryLabWidget::SetInjuryComponent(UInjuryComponent* C) { InjuryComponent=C; RefreshDisplay(); }
void UInjuryLabWidget::NativeTick(const FGeometry& G, float DT)
{
    Super::NativeTick(G,DT);
    EnsureFlashLayer();
    AdvanceStunFrame(DT);
    RefreshClock+=DT;
    if (RefreshClock>=0.1f) { RefreshClock=0; RefreshDisplay(); }
}
void UInjuryLabWidget::RefreshDisplay()
{
    if (!WidgetTree || !InjuryComponent) return;
    auto Text=[this](FName Name,const FString& Value) { if (auto* T=WidgetTree->FindWidget<UTextBlock>(Name)) T->SetText(FText::FromString(Value)); };
    Text(TEXT("HealthText"),FString::Printf(TEXT("HP  %.0f / %.0f"),InjuryComponent->GetHealth(),InjuryComponent->GetMaxHealth()));
    Text(TEXT("TierText"),FString::Printf(TEXT("血丝接口档位：%d / 4"),InjuryComponent->GetBloodVisionTier()));
    Text(TEXT("ModifierText"),FString::Printf(TEXT("后坐力 ×%.2f\n灵敏度 ×%.2f\n换弹速度 ×%.2f\n移速 ×%.2f"),InjuryComponent->GetRecoilMultiplier(),InjuryComponent->GetSensitivityMultiplier(),InjuryComponent->GetReloadSpeedMultiplier(),InjuryComponent->GetMoveSpeedMultiplier()));
    Text(TEXT("StatusText"),InjuryComponent->IsDead() ? TEXT("血量已归零") : InjuryComponent->IsBleeding() ? TEXT("躯干流血中") : TEXT("等待受击"));
    Text(TEXT("FlashText"),InjuryComponent->IsFlashed() ? FString::Printf(TEXT("白屏接口：强度 1，剩余 %.1f 秒"),InjuryComponent->GetFlashRemainingSeconds()) : TEXT("白屏接口：待触发"));
    // 闪光和震撼可以同时存在，两条通道各自衰减。
    const bool bFlash=InjuryComponent->IsFlashed(), bStun=InjuryComponent->IsStunned();
    Text(TEXT("HeadStateText"),bFlash&&bStun ? TEXT("头部：闪光+震撼") : bFlash ? TEXT("头部：遭受闪光弹") : bStun ? TEXT("头部：遭受震撼弹") : TEXT("头部：正常"));
    if (auto* P=WidgetTree->FindWidget<UProgressBar>(TEXT("HealthBar"))) P->SetPercent(InjuryComponent->GetHealthPercent());
    const FLinearColor BarNormal=FLinearColor::FromSRGBColor(FColor(0x90,0xED,0xCD,0xFF));
    const FLinearColor BorderNormal(0.38f,0.40f,0.44f,1), Injured(0.88f,0.07f,0.07f,1);
    // 边框只在部位耐久耗尽时变红，表示该部位已损坏。
    auto Border=[this,BorderNormal,Injured](FName Name,EInjuryRegion Region)
    {
        if (auto* B=WidgetTree->FindWidget<UBorder>(Name))
            B->SetBrushColor(InjuryComponent->GetPartHealth(Region)<=0.f ? Injured : BorderNormal);
    };
    if (auto* B=WidgetTree->FindWidget<UBorder>(TEXT("Part_Head"))) B->SetBrushColor(BorderNormal);
    Border(TEXT("Part_Torso"),EInjuryRegion::Torso);
    Border(TEXT("Part_LeftArm"),EInjuryRegion::LeftArm);
    Border(TEXT("Part_RightArm"),EInjuryRegion::RightArm);
    Border(TEXT("Part_LeftLeg"),EInjuryRegion::LeftLeg);
    Border(TEXT("Part_RightLeg"),EInjuryRegion::RightLeg);
    auto Bar=[this,BarNormal,Injured](FName Name,EInjuryRegion Region)
    {
        if (auto* P=WidgetTree->FindWidget<UProgressBar>(Name))
        {
            const bool bBroken=InjuryComponent->GetPartHealth(Region)<=0.f;
            // 耐久耗尽时隐藏进度条，让下面的 Border 背景整块变红；Hidden 保留布局尺寸。
            P->SetVisibility(bBroken ? ESlateVisibility::Hidden : ESlateVisibility::Visible);
            P->SetPercent(bBroken ? 0.f : InjuryComponent->GetPartHealthPercent(Region));
            P->SetFillColorAndOpacity(InjuryComponent->IsRegionInjured(Region) ? Injured : BarNormal);
        }
    };
    // 头部没有部位耐久，状态由 HeadStateText 表达。
    Bar(TEXT("ProgressBar_Part_Torso"),EInjuryRegion::Torso);
    Bar(TEXT("ProgressBar_Part_LeftArm"),EInjuryRegion::LeftArm);
    Bar(TEXT("ProgressBar_Part_RightArm"),EInjuryRegion::RightArm);
    Bar(TEXT("ProgressBar_Part_LeftLeg"),EInjuryRegion::LeftLeg);
    Bar(TEXT("ProgressBar_Part_RightLeg"),EInjuryRegion::RightLeg);
}

void UInjuryLabWidget::PlayStunFrame(UImage* Target, float InitialOpacity, float FadeSeconds)
{
    if (!WidgetTree) return;
    if (bStunFramePending) return;
    UImage* Image = Target ? Target : Cast<UImage>(WidgetTree->FindWidget(FName(TEXT("VisualEffectsLayer_1"))));
    if (!Image) return;
    ActiveFadeSeconds = FadeSeconds > 0.f ? FadeSeconds : StunFrameFadeSeconds;
    // 每次都从头开始：重新抓一张当前画面、不透明度回到满强度、按本次剩余时间重新衰减。
    ActiveInitialOpacity = FMath::Clamp(InitialOpacity >= 0.f ? InitialOpacity : StunFrameInitialOpacity, 0.f, 1.f);
    // 夹帧在当帧渲染时完成，下一帧再贴上去，避免拿到未渲染完的目标。
    if (!CaptureViewFrame()) return;
    StunFrameImage = Image;
    // 记下抓帧时的剩余时间：透明度按"剩余比例"走，正好在震撼结束时降到 0，中间没有恒定不透明段。
    ActiveFadeRemaining = InjuryComponent ? FMath::Max(0.1f, InjuryComponent->GetStunRemainingSeconds()) : FMath::Max(0.1f, ActiveFadeSeconds);
    bStunFramePending = true;
}

void UInjuryLabWidget::StopStunFrame()
{
    bStunFrameActive = false;
    bStunFramePending = false;
    StunFrameElapsed = 0.f;
    StunFrameOpacity = 0.f;
    if (StunFrameImage) StunFrameImage->SetColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, 0.f));
}

// 用场景捕获组件抓一帧玩家视野：不落盘、不含 UI，颜色按显示用 sRGB 输出。
UTextureRenderTarget2D* UInjuryLabWidget::CaptureViewFrame()
{
    UWorld* World = GetWorld();
    APlayerController* PC = GetOwningPlayer();
    if (!World || !PC || !PC->PlayerCameraManager) return nullptr;
    const FVector2D ViewSize = UWidgetLayoutLibrary::GetViewportSize(this);
    const int32 W = FMath::Clamp(FMath::RoundToInt(ViewSize.X), 2, 8192);
    const int32 H = FMath::Clamp(FMath::RoundToInt(ViewSize.Y), 2, 8192);
    if (!StunFrameTarget || StunFrameTarget->SizeX != W || StunFrameTarget->SizeY != H)
        StunFrameTarget = UKismetRenderingLibrary::CreateRenderTarget2D(this, W, H, RTF_RGBA8_SRGB);
    if (!StunFrameTarget) return nullptr;
    if (!ViewCapture)
    {
        ViewCapture = NewObject<USceneCaptureComponent2D>(PC, TEXT("InjuryStunFrameCapture"));
        ViewCapture->bCaptureEveryFrame = false;
        ViewCapture->bCaptureOnMovement = false;
        ViewCapture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
        // 不能保留渲染状态：时域抗锯齿的历史会跨帧累积，导致后面每一张截图都带着上一张的残影
        // （连续触发时表现为"截图一直保留着第一次不透明的画面"）。每次抓帧都从头渲染。
        ViewCapture->bAlwaysPersistRenderingState = false;
        ViewCapture->RegisterComponent();
    }
    APlayerCameraManager* Cam = PC->PlayerCameraManager;
    ViewCapture->TextureTarget = StunFrameTarget;
    ViewCapture->SetWorldLocationAndRotation(Cam->GetCameraLocation(), Cam->GetCameraRotation());
    ViewCapture->FOVAngle = Cam->GetFOVAngle();
    // 抓帧前清空目标，确保新图不与上一张混合。
    UKismetRenderingLibrary::ClearRenderTarget2D(this, StunFrameTarget, FLinearColor(0.f, 0.f, 0.f, 1.f));
    ViewCapture->CaptureScene();
    UE_LOG(LogTemp, Log, TEXT("StunFrame: captured %.2f"), World->GetTimeSeconds());
    return StunFrameTarget;
}

void UInjuryLabWidget::AdvanceStunFrame(float DeltaTime)
{
    if (bAutoPlayStunFrame && InjuryComponent)
    {
        // 只要当前没有可显示的定格帧就抓一张：刚被震撼、或者同一轮震撼被重新触发。
        // 已经有帧在显示时不换图，避免"换图 + 透明度重置"叠在一起造成的突变。
        const bool bStunned = InjuryComponent->IsStunned();
        const float Remaining = InjuryComponent->GetStunRemainingSeconds();
        const bool bRetriggered = Remaining > LastStunRemaining + 0.3f;
        if (bStunned && !bStunFrameActive && (!bStunWasStunned || bRetriggered)) PlayStunFrame();
        bStunWasStunned = bStunned;
        LastStunRemaining = Remaining;
    }
    if (!StunFrameImage) return;
    if (bStunFramePending && StunFrameTarget)
    {
        StunFrameBrush.SetResourceObject(StunFrameTarget);
        StunFrameBrush.DrawAs = ESlateBrushDrawType::Image;
        StunFrameBrush.Tiling = ESlateBrushTileType::NoTile;
        StunFrameBrush.ImageSize = FVector2D(StunFrameTarget->SizeX, StunFrameTarget->SizeY);
        StunFrameImage->SetBrush(StunFrameBrush);
        StunFrameOpacity = 0.f;
        bStunFramePending = false;
        bStunFrameActive = true;
    }
    if (!bStunFrameActive) return;
    // 透明度按"震撼剩余时间比例"单调衰减：抓帧瞬间接近不透明，之后一路缓慢转向透明，
    // 与震撼同时结束。（不能用通道透明度：它带保持段，会多出一段恒定不透明。）
    const float RemainingRatio = InjuryComponent
        ? FMath::Clamp(InjuryComponent->GetStunRemainingSeconds() / FMath::Max(0.1f, ActiveFadeRemaining), 0.f, 1.f)
        : 0.f;
    const float Target = ActiveInitialOpacity * RemainingRatio;
    StunFrameOpacity = Target > StunFrameOpacity
        ? FMath::FInterpConstantTo(StunFrameOpacity, Target, DeltaTime, 5.f)
        : Target;
    if (StunFrameOpacity <= 0.002f && Target <= 0.002f)
    {
        bStunFrameActive = false;
        StunFrameOpacity = 0.f;
    }
    StunFrameImage->SetColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, StunFrameOpacity));
}

// 给闪光层兜一张纯白图：蓝图里已指定图片就尊重蓝图，不覆盖。
void UInjuryLabWidget::EnsureFlashLayer()
{
    if (FlashLayer || !WidgetTree) return;
    UImage* Layer = Cast<UImage>(WidgetTree->FindWidget(FName(TEXT("VisualEffectsLayer_0"))));
    if (!Layer) return;
    FlashLayer = Layer;
    // 默认强制纯白：蓝图里那张 T_VFX_Flash 是带底色的贴图，铺上去不像白屏。
    if (!bFlashLayerWhiteBrush && Layer->GetBrush().GetResourceObject()) return;
    UTexture2D* White = UTexture2D::CreateTransient(4, 4, PF_B8G8R8A8);
    if (!White) return;
    White->SRGB = true;
    FTexture2DMipMap& Mip = White->GetPlatformData()->Mips[0];
    if (uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE)))
    {
        FMemory::Memset(Data, 255, 4 * 4 * 4);
        Mip.BulkData.Unlock();
    }
    White->UpdateResource();
    WhiteTexture = White;
    FSlateBrush Brush;
    Brush.SetResourceObject(White);
    Brush.DrawAs = ESlateBrushDrawType::Image;
    Brush.Tiling = ESlateBrushTileType::NoTile;
    const FVector2D Size = UWidgetLayoutLibrary::GetViewportSize(this);
    Brush.ImageSize = (Size.X > 1.f && Size.Y > 1.f) ? Size : FVector2D(1920.f, 1080.f);
    Layer->SetBrush(Brush);
}

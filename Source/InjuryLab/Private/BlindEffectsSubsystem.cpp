#include "BlindEffectsSubsystem.h"
#include "BlindEffectsSettings.h"
#include "InjuryComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Styling/CoreStyle.h"
#include "Fonts/FontMeasure.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Sound/SoundWaveProcedural.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundClass.h"
#include "Sound/AudioSettings.h"
#include "Engine/PostProcessVolume.h"
#include "Components/AudioComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "TimerManager.h"
#include "Containers/Ticker.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "UnrealClient.h"
#include "Modules/ModuleManager.h"
#include "IImageWrapperModule.h"
#include "IImageWrapper.h"

namespace
{
    const TCHAR* TinnitusAssetPath = TEXT("/Game/InjuryLab/Audio/S_Tinnitus.S_Tinnitus");

    void StaticExecFlash(const TArray<FString>&, UWorld* World)
    {
        if (World && World->GetGameInstance())
            if (auto* S = World->GetGameInstance()->GetSubsystem<UBlindEffectsSubsystem>()) S->DemoTrigger(true);
    }
    void StaticExecStun(const TArray<FString>&, UWorld* World)
    {
        if (World && World->GetGameInstance())
            if (auto* S = World->GetGameInstance()->GetSubsystem<UBlindEffectsSubsystem>()) S->DemoTrigger(false);
    }
    FAutoConsoleCommandWithWorldAndArgs BlindFlashCmd(TEXT("InjuryLab.BlindFlash"), TEXT("trigger flashbang blindness + screenshots"),
        FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StaticExecFlash));
    void StaticExecMoveTest(const TArray<FString>&, UWorld* World)
    {
        if (World && World->GetGameInstance())
            if (auto* S = World->GetGameInstance()->GetSubsystem<UBlindEffectsSubsystem>()) S->StartMoveTest();
    }
    FAutoConsoleCommandWithWorldAndArgs MoveTestCmd(TEXT("InjuryLab.MoveTest"), TEXT("forward move test: 1.5s normal, then stun"),
        FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StaticExecMoveTest));
    FAutoConsoleCommandWithWorldAndArgs BlindStunCmd(TEXT("InjuryLab.BlindStun"), TEXT("trigger stun blindness + screenshots"),
        FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StaticExecStun));

    // 分离式盒式模糊：先横后竖，边缘 clamp，够快也够糊
    void BoxBlurPass(const TArray<FColor>& Src, TArray<FColor>& Dst, int32 W, int32 H, int32 Radius, bool bHorizontal)
    {
        const int32 R = FMath::Max(1, Radius);
        const float Inv = 1.f / (R * 2 + 1);
        for (int32 Y = 0; Y < H; ++Y)
        {
            for (int32 X = 0; X < W; ++X)
            {
                int32 AccB = 0, AccG = 0, AccR = 0;
                for (int32 K = -R; K <= R; ++K)
                {
                    const int32 SX = bHorizontal ? FMath::Clamp(X + K, 0, W - 1) : X;
                    const int32 SY = bHorizontal ? Y : FMath::Clamp(Y + K, 0, H - 1);
                    const FColor& C = Src[SY * W + SX];
                    AccB += C.B; AccG += C.G; AccR += C.R;
                }
                Dst[Y * W + X] = FColor(AccR * Inv, AccG * Inv, AccB * Inv, 255);
            }
        }
    }
}

void UBlindEffectsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UBlindEffectsSubsystem::Tick));
}

void UBlindEffectsSubsystem::Deinitialize()
{
    if (TickerHandle.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
    StopTinnitus();
    DestroyOverlay();
    Super::Deinitialize();
}

bool UBlindEffectsSubsystem::AcquireInjury(UInjuryComponent*& OutInjury)
{
    OutInjury = nullptr;
    UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
    if (!World || !World->IsGameWorld()) return false;
    APlayerController* PC = World->GetFirstPlayerController();
    if (!PC || !PC->IsLocalController()) return false;
    APawn* Pawn = PC->GetPawn();
    if (!Pawn) return false;
    OutInjury = Pawn->FindComponentByClass<UInjuryComponent>();
    return OutInjury != nullptr;
}

void UBlindEffectsSubsystem::RefreshViewportSize()
{
    if (!GEngine || !GEngine->GameViewport) return;
    FVector2D Size(1280.f, 720.f);
    GEngine->GameViewport->GetViewportSize(Size);
    if (Size.X < 2.f || Size.Y < 2.f) return;
    if (!FMath::IsNearlyEqual(Size.X, ViewportSize.X) || !FMath::IsNearlyEqual(Size.Y, ViewportSize.Y))
    {
        ViewportSize = Size;
        FlashBrush.ImageSize = Size; CoreBrush.ImageSize = Size;
        StunViewBrush.ImageSize = Size; VignetteBrush.ImageSize = Size; StunBrush.ImageSize = Size; StunWhiteBrush.ImageSize = Size;
    }
}

static UTexture2D* MakeRadialTexture(int32 Size, float Inner, float Outer, bool bInvert, FLinearColor Tint)
{
    UTexture2D* Tex = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
    if (!Tex) return nullptr;
    Tex->SRGB = true; Tex->Filter = TF_Bilinear; Tex->AddressX = TA_Clamp; Tex->AddressY = TA_Clamp;
    FTexture2DMipMap& Mip = Tex->GetPlatformData()->Mips[0];
    uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
    const float Inv = 1.f / (Size - 1);
    for (int32 Y = 0; Y < Size; ++Y)
        for (int32 X = 0; X < Size; ++X)
        {
            const float DX = X * Inv * 2.f - 1.f, DY = Y * Inv * 2.f - 1.f;
            const float R = FMath::Sqrt(DX * DX + DY * DY) / 1.41421356f;
            float A = FMath::Clamp((R - Inner) / FMath::Max(0.001f, Outer - Inner), 0.f, 1.f);
            A = A * A * (3.f - 2.f * A);
            if (bInvert) A = 1.f - A;
            uint8* P = Data + (Y * Size + X) * 4;
            P[0] = static_cast<uint8>(FMath::Clamp(Tint.B, 0.f, 1.f) * 255);
            P[1] = static_cast<uint8>(FMath::Clamp(Tint.G, 0.f, 1.f) * 255);
            P[2] = static_cast<uint8>(FMath::Clamp(Tint.R, 0.f, 1.f) * 255);
            P[3] = static_cast<uint8>(A * 255.f);
        }
    Mip.BulkData.Unlock();
    Tex->UpdateResource();
    return Tex;
}

void UBlindEffectsSubsystem::EnsureOverlay()
{
    if (Root.IsValid() || !GEngine || !GEngine->GameViewport) return;
    RefreshViewportSize();

    VignetteTexture = MakeRadialTexture(256, 0.28f, 1.0f, false, FLinearColor(0.01f, 0.012f, 0.02f, 1.f));
    CoreTexture = MakeRadialTexture(256, 0.02f, 0.70f, true, FLinearColor(1.f, 0.98f, 0.94f, 1.f));

    auto SetupBrush = [](FSlateBrush& Brush, UTexture2D* Tex, const FVector2D& Size)
    {
        Brush.SetResourceObject(Tex);
        Brush.DrawAs = ESlateBrushDrawType::Image;
        Brush.Tiling = ESlateBrushTileType::NoTile;
        Brush.ImageSize = Size;
    };
    SetupBrush(VignetteBrush, VignetteTexture, ViewportSize);
    SetupBrush(CoreBrush, CoreTexture, ViewportSize);
    FlashBrush = *FCoreStyle::Get().GetBrush("WhiteBrush"); FlashBrush.ImageSize = ViewportSize;
    StunBrush = *FCoreStyle::Get().GetBrush("WhiteBrush"); StunBrush.ImageSize = ViewportSize;
    StunWhiteBrush = *FCoreStyle::Get().GetBrush("WhiteBrush"); StunWhiteBrush.ImageSize = ViewportSize;

    Vignette = SNew(SImage).Image(&VignetteBrush).ColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.f)));
    StunViewImage = SNew(SImage).Image(&StunViewBrush).ColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.f)));
    StunTint = SNew(SImage).Image(&StunBrush).ColorAndOpacity(FSlateColor(FLinearColor(0.72f, 0.82f, 1.f, 0.f)));
    StunWhite = SNew(SImage).Image(&StunWhiteBrush).ColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.f)));
    FlashCore = SNew(SImage).Image(&CoreBrush).ColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.f)));
    FlashImage = SNew(SImage).Image(&FlashBrush).ColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.f)));

    Root = SNew(SOverlay)
        + SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)[StunViewImage.ToSharedRef()]
        + SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)[Vignette.ToSharedRef()]
        + SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)[StunTint.ToSharedRef()]
        + SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)[StunWhite.ToSharedRef()]
        + SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)[FlashCore.ToSharedRef()]
        + SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)[FlashImage.ToSharedRef()];
    Root->SetVisibility(EVisibility::HitTestInvisible);
    GEngine->GameViewport->AddViewportWidgetContent(Root.ToSharedRef(), 200);
}

void UBlindEffectsSubsystem::DestroyOverlay()
{
    if (Root.IsValid() && GEngine && GEngine->GameViewport)
        GEngine->GameViewport->RemoveViewportWidgetContent(Root.ToSharedRef());
    Root.Reset();
    FlashImage.Reset(); FlashCore.Reset(); StunViewImage.Reset(); Vignette.Reset(); StunTint.Reset(); StunWhite.Reset();
}

void UBlindEffectsSubsystem::StartMoveTest()
{
    bMoveTest = true;
    UWorld* World = GetGameInstance()->GetWorld();
    MoveTestStunAt = World ? World->GetTimeSeconds() + 1.5 : 0.0;
    MoveTestEnd = World ? World->GetTimeSeconds() + 3.5 : 0.0;
    NextMoveLogAt = 0.0;
}

bool UBlindEffectsSubsystem::Tick(float DeltaSeconds)
{
    UInjuryComponent* Injury = nullptr;
    if (!AcquireInjury(Injury)) return true;
    if (!GEngine || !GEngine->GameViewport) return true;

    EnsureOverlay();
    RefreshViewportSize();

    const UBlindEffectsSettings* S = UBlindEffectsSettings::Get();
    UWorld* World = GetGameInstance()->GetWorld();
    const double Now = World->GetTimeSeconds();
    const float Flash = Injury->GetFlashOpacity();
    const float Stun = Injury->GetStunOpacity();

    // 闪光弹与震撼弹都会耳鸣（现实里两者是同一类器材，声学效应是主要失能手段之一），
    // 只是闪光弹更弱。时长直接对齐各自效果的持续时间，音量在这段时间内线性降到 0。
    // 注意判定用"剩余时间跳增"而不是"透明度从 0 变正"：重复触发时透明度本来就没归零，
    // 用后者会导致下一次触发完全不出声（之前就是这个问题）。
    const float FlashRemaining = Injury->GetFlashRemainingSeconds();
    const float StunRemaining = Injury->GetStunRemainingSeconds();
    if (Flash > 0.02f && (!bFlashActive || FlashRemaining > LastFlashRemaining + 0.3f))
    {
        FlashStart = Now;
        PlayTinnitus(Injury->FlashDurationSeconds, S->FlashTinnitusVolume);
    }
    if (Stun > 0.02f && (!bStunActive || StunRemaining > LastStunRemaining + 0.3f))
    {
        StunStart = Now;
        if (S->bEnableStunVisual) CaptureStunView();
        PlayTinnitus(Injury->StunDurationSeconds, S->TinnitusVolume);
    }
    bFlashActive = Flash > 0.02f;
    bStunActive = Stun > 0.02f;
    LastFlashRemaining = FlashRemaining;
    LastStunRemaining = StunRemaining;

    // 移动测试：持续给前进输入，对比受震撼前后的实际速度
    if (bMoveTest && Now < MoveTestEnd)
    {
        APawn* TestPawn = GetGameInstance()->GetWorld()->GetFirstPlayerController()->GetPawn();
        if (TestPawn) TestPawn->AddMovementInput(TestPawn->GetActorForwardVector(), 1.f);
        if (Now >= NextMoveLogAt)
        {
            NextMoveLogAt = Now + 0.25;
            if (TestPawn)
            {
                const float Speed = TestPawn->GetVelocity().Size2D();
                UE_LOG(LogTemp, Warning, TEXT("BLINDEFFECTS: movetest t=%.2f speed=%.0f"), Now - (MoveTestEnd - 3.5), Speed);
            }
        }
        if (Now >= MoveTestStunAt && Stun < 0.02f && !bMoveTestStunned)
        {
            bMoveTestStunned = true;
            Injury->TriggerStunForTest();
        }
    }

    UpdatePostProcess(Flash, Stun, static_cast<float>(Now));
    UpdateTinnitus();
    if (S->bEnableFlashVisual)
    {
        UpdateFlash(Flash);
        bFlashVisualOff = false;
    }
    else if (!bFlashVisualOff)
    {
        bFlashVisualOff = true;
        ClearFlashVisual();
    }
    if (S->bEnableStunVisual)
    {
        UpdateStun(Stun, Now, DeltaSeconds);
        bStunVisualOff = false;
    }
    else if (!bStunVisualOff)
    {
        bStunVisualOff = true;
        ClearStunVisual();
    }
    return true;
}

void UBlindEffectsSubsystem::UpdateFlash(float FlashOpacity)
{
    if (!FlashImage.IsValid()) return;
    // 只做纯白渐隐：起手脉冲和截图定格会被看成第二次闪烁和一张静止占位图。
    FlashImage->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, FMath::Clamp(FlashOpacity, 0.f, 1.f))));
    if (FlashCore.IsValid())
        FlashCore->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 0.97f, 0.92f, FMath::Clamp(FlashOpacity * 0.55f, 0.f, 1.f))));
}

void UBlindEffectsSubsystem::UpdateStun(float StunOpacity, double Now, float DeltaSeconds)
{
    if (!StunViewImage.IsValid()) return;

    const float Age = static_cast<float>(Now - StunStart);
    const UBlindEffectsSettings* S = UBlindEffectsSettings::Get();
    const float Span = FMath::Max(0.1f, S->StunRecoverSeconds);
    float Env = FMath::Clamp(1.f - Age / Span, 0.f, 1.f);
    Env = Env * Env * (3.f - 2.f * Env);
    if (StunOpacity > 0.02f) Env = FMath::Max(Env, StunOpacity);

    // 短促白屏：由震撼通道强度驱动（通道本身 1 秒）
    StunWhite->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, FMath::Clamp(StunOpacity, 0.f, 1.f))));

    // 模糊定格画面
    StunViewAlpha = (StunViewStart >= 0.0) ? Env : 0.f;
    StunViewImage->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, StunViewAlpha)));

    // 暗角 + 冷色薄雾
    Vignette->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, FMath::Clamp(Env * S->StunVignetteStrength, 0.f, 1.f))));
    StunTint->SetColorAndOpacity(FSlateColor(FLinearColor(0.72f, 0.82f, 1.f, FMath::Clamp(Env * 0.16f, 0.f, 1.f))));

    // 人物移动减速：走 InjuryComponent 的移速倍率（蓝图每帧按倍率写 MaxWalkSpeed），
    // 不用 Pawn 时间膨胀，所以武器动画和换弹速度不受影响
    UWorld* W = GetGameInstance()->GetWorld();
    APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
    // 移动减速：蓝图每帧把 MaxWalkSpeed 写回固定值，改它没用；
    // 这里在每帧开头压低水平速度和加速度（下一帧真正做位移的是角色移动组件）
    APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    UCharacterMovementComponent* CMC = Pawn ? Pawn->FindComponentByClass<UCharacterMovementComponent>() : nullptr;
    if (CMC)
    {
        // 同步写一份 BlindMoveScale，让 HUD 的"移速 ×"读数与实际一致
        UInjuryComponent* Inj = nullptr;
        if (AcquireInjury(Inj))
        {
            const float Scale = FMath::Lerp(1.f, S->StunMoveScale, Env);
            if (!FMath::IsNearlyEqual(Inj->BlindMoveScale, Scale, 0.03f))
            {
                Inj->BlindMoveScale = Scale;
                Inj->BroadcastCurrentState();
            }
        }
        if (Env > 0.01f)
        {
            if (!bStunSlowApplied) { SavedMaxAcceleration = CMC->MaxAcceleration; bStunSlowApplied = true; }
            CMC->MaxAcceleration = SavedMaxAcceleration * 0.25f;
            FVector V = CMC->Velocity;
            const FVector Horizontal(V.X, V.Y, 0.f);
            const float MaxSpeed = CMC->MaxWalkSpeed * FMath::Lerp(1.f, S->StunMoveScale, Env);
            if (Horizontal.Size() > MaxSpeed && Horizontal.Size() > KINDA_SMALL_NUMBER)
            {
                const FVector Clamped = Horizontal.GetSafeNormal() * MaxSpeed;
                CMC->Velocity = FVector(Clamped.X, Clamped.Y, V.Z);
            }
        }
        else if (bStunSlowApplied)
        {
            CMC->MaxAcceleration = SavedMaxAcceleration;
            bStunSlowApplied = false;
        }
    }

    // 视角转动变慢：把控制器朝向做一次"追不上"的平滑，玩家转得越快、被拖得越明显
    if (PC)
    {
        const FRotator Current = PC->GetControlRotation();
        if (!bRotationInit) { SmoothedRotation = Current; bRotationInit = true; }
        if (Env > 0.01f)
        {
            const float RotSpeed = FMath::Lerp(16.f, S->StunLookSpeed, Env);
            SmoothedRotation = FMath::RInterpTo(SmoothedRotation, Current, DeltaSeconds, RotSpeed);
            PC->SetControlRotation(SmoothedRotation);
        }
        else
        {
            SmoothedRotation = Current;
        }
    }

    // 边框抖动：暗角与冷雾整体按高频小幅抖动，像是画面边缘在震
    const float Amp = S->StunShakeAmplitude * Env;
    const float T = static_cast<float>(Now) * 42.f;
    ShakeOffset = FVector2D(FMath::Sin(T * 1.7f) * Amp, FMath::Cos(T * 2.3f) * Amp);
    Vignette->SetRenderTransform(FSlateRenderTransform(ShakeOffset));
    StunTint->SetRenderTransform(FSlateRenderTransform(ShakeOffset));
}



void UBlindEffectsSubsystem::CaptureStunView()
{
    UWorld* World = GetGameInstance()->GetWorld();
    if (!World || !StunViewImage.IsValid()) return;
    const FString Dir = FPaths::ProjectSavedDir() / TEXT("FreezeFrame");
    IFileManager::Get().MakeDirectory(*Dir, true);
    StunViewPath = Dir / TEXT("stun_view.png");
    IFileManager::Get().Delete(*StunViewPath, false, true, true);

    TWeakObjectPtr<UBlindEffectsSubsystem> WeakThis(this);
    FTimerHandle ShotHandle;
    World->GetTimerManager().SetTimer(ShotHandle, FTimerDelegate::CreateWeakLambda(this, [WeakThis]()
    {
        if (UBlindEffectsSubsystem* Self = WeakThis.Get())
            FScreenshotRequest::RequestScreenshot(Self->StunViewPath, false, false);
    }), 0.02f, false);

    FTimerHandle BlurHandle;
    World->GetTimerManager().SetTimer(BlurHandle, FTimerDelegate::CreateWeakLambda(this, [WeakThis]()
    {
        UBlindEffectsSubsystem* Self = WeakThis.Get();
        if (!Self || !Self->StunViewImage.IsValid()) return;

        TArray<uint8> File;
        if (!FFileHelper::LoadFileToArray(File, *Self->StunViewPath)) return;
        IImageWrapperModule& Mod = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
        TSharedPtr<IImageWrapper> Wrapper = Mod.CreateImageWrapper(EImageFormat::PNG);
        if (!Wrapper.IsValid() || !Wrapper->SetCompressed(File.GetData(), File.Num())) return;
        TArray64<uint8> Raw;
        if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, Raw)) return;

        const int32 W = Wrapper->GetWidth(), H = Wrapper->GetHeight();
        if (W < 8 || H < 8) return;
        TArray<FColor> Image;
        Image.SetNumUninitialized(W * H);
        FMemory::Memcpy(Image.GetData(), Raw.GetData(), (SIZE_T)W * H * 4);

        const int32 DW = FMath::Max(4, W / 3), DH = FMath::Max(4, H / 3);
        TArray<FColor> Small, Temp;
        Small.SetNumUninitialized(DW * DH);
        Temp.SetNumUninitialized(DW * DH);
        for (int32 Y = 0; Y < DH; ++Y)
            for (int32 X = 0; X < DW; ++X)
            {
                int32 AccB = 0, AccG = 0, AccR = 0, Count = 0;
                for (int32 OY = 0; OY < 3; ++OY)
                    for (int32 OX = 0; OX < 3; ++OX)
                    {
                        const int32 SX = X * 3 + OX, SY = Y * 3 + OY;
                        if (SX < W && SY < H) { const FColor& C = Image[SY * W + SX]; AccB += C.B; AccG += C.G; AccR += C.R; ++Count; }
                    }
                Small[Y * DW + X] = FColor(AccR / Count, AccG / Count, AccB / Count, 255);
            }
        const int32 BlurR = FMath::Clamp(UBlindEffectsSettings::Get()->StunBlurRadius, 1, 20);
        BoxBlurPass(Small, Temp, DW, DH, BlurR, true);
        BoxBlurPass(Temp, Small, DW, DH, BlurR, false);
        BoxBlurPass(Small, Temp, DW, DH, BlurR, true);
        BoxBlurPass(Temp, Small, DW, DH, BlurR, false);

        UTexture2D* Tex = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
        if (!Tex) return;
        Tex->SRGB = true; Tex->Filter = TF_Bilinear; Tex->AddressX = TA_Clamp; Tex->AddressY = TA_Clamp;
        FTexture2DMipMap& Mip = Tex->GetPlatformData()->Mips[0];
        uint8* Dst = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
        for (int32 Y = 0; Y < H; ++Y)
            for (int32 X = 0; X < W; ++X)
            {
                const float FX = (X + 0.5f) / 3.f - 0.5f, FY = (Y + 0.5f) / 3.f - 0.5f;
                const int32 X0 = FMath::Clamp(FMath::FloorToInt(FX), 0, DW - 1), Y0 = FMath::Clamp(FMath::FloorToInt(FY), 0, DH - 1);
                const int32 X1 = FMath::Clamp(X0 + 1, 0, DW - 1), Y1 = FMath::Clamp(Y0 + 1, 0, DH - 1);
                const float TX = FMath::Clamp(FX - X0, 0.f, 1.f), TY = FMath::Clamp(FY - Y0, 0.f, 1.f);
                const FColor& C00 = Small[Y0 * DW + X0]; const FColor& C10 = Small[Y0 * DW + X1];
                const FColor& C01 = Small[Y1 * DW + X0]; const FColor& C11 = Small[Y1 * DW + X1];
                auto Mix = [TX, TY](int32 A, int32 B, int32 C, int32 D) { return FMath::Lerp(FMath::Lerp((float)A, (float)B, TX), FMath::Lerp((float)C, (float)D, TX), TY); };
                uint8* P = Dst + (Y * W + X) * 4;
                P[0] = (uint8)Mix(C00.B, C10.B, C01.B, C11.B);
                P[1] = (uint8)Mix(C00.G, C10.G, C01.G, C11.G);
                P[2] = (uint8)Mix(C00.R, C10.R, C01.R, C11.R);
                P[3] = 255;
            }
        Mip.BulkData.Unlock();
        Tex->UpdateResource();

        Self->StunViewTexture = Tex;
        Self->StunViewBrush.SetResourceObject(Tex);
        Self->StunViewBrush.DrawAs = ESlateBrushDrawType::Image;
        Self->StunViewBrush.Tiling = ESlateBrushTileType::NoTile;
        Self->StunViewBrush.ImageSize = Self->ViewportSize;
        Self->StunViewImage->SetImage(&Self->StunViewBrush);
        Self->StunViewStart = Self->GetGameInstance()->GetWorld()->GetTimeSeconds();
    }), 0.3f, false);
}

// 取耳鸣音源：优先用导入的资产；没有就现场解析 wav；再没有就合成一段蜂鸣。
void UBlindEffectsSubsystem::PlayTinnitus(float DurationSeconds, float Volume)
{
    UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
    if (!World) return;
    const UBlindEffectsSettings* S = UBlindEffectsSettings::Get();
    const float Duration = DurationSeconds > 0.05f ? DurationSeconds : S->TinnitusSeconds;
    const float Now = World->GetTimeSeconds();
    // 每次触发新增一层：前一层的衰减不受影响，两层叠在一起听感更响、持续更久。
    while (TinnitusLayers.Num() >= 4) TinnitusLayers.RemoveAt(0);
    FTinnitusLayer& Layer = TinnitusLayers.AddDefaulted_GetRef();
    Layer.PlayAt = Now + FMath::Max(0.f, S->TinnitusDelaySeconds);
    Layer.EndAt = Layer.PlayAt + Duration;
    Layer.PeakVolume = FMath::Clamp(Volume, 0.f, 1.f);
    UpdateTinnitus();
}

// 取耳鸣音源：优先用导入的资产；没有就现场解析 wav；再没有就合成一段蜂鸣。
USoundBase* UBlindEffectsSubsystem::ResolveTinnitusSound()
{
    if (!TinnitusAsset) TinnitusAsset = LoadObject<USoundBase>(nullptr, TinnitusAssetPath);
    if (TinnitusAsset) return TinnitusAsset;

    TArray<int16> Pcm; int32 Rate = 44100;
    const FString WavPath = FPaths::ProjectContentDir() / TEXT("InjuryLab/Audio/S_Tinnitus.wav");
    TArray<uint8> Raw;
    if (FFileHelper::LoadFileToArray(Raw, *WavPath) && Raw.Num() > 44)
    {
        const uint8* D = Raw.GetData();
        int32 Offset = 12, Channels = 1, Bits = 16, DataOffset = -1, DataSize = 0;
        while (Offset + 8 <= Raw.Num())
        {
            const uint32 Id = *reinterpret_cast<const uint32*>(D + Offset);
            const uint32 Sz = *reinterpret_cast<const uint32*>(D + Offset + 4);
            if (Id == 0x20746d66u) { Channels = *reinterpret_cast<const uint16*>(D + Offset + 10); Rate = *reinterpret_cast<const int32*>(D + Offset + 12); Bits = *reinterpret_cast<const uint16*>(D + Offset + 22); }
            else if (Id == 0x61746164u) { DataOffset = Offset + 8; DataSize = FMath::Min<int32>(Sz, Raw.Num() - DataOffset); break; }
            Offset += 8 + static_cast<int32>(Sz) + (static_cast<int32>(Sz) & 1);
        }
        if (DataOffset > 0 && Bits == 16)
        {
            const int32 Frames = DataSize / (2 * Channels);
            const int16* Src = reinterpret_cast<const int16*>(D + DataOffset);
            Pcm.SetNumUninitialized(Frames);
            for (int32 i = 0; i < Frames; ++i)
            {
                if (Channels == 1) Pcm[i] = Src[i];
                else { int32 Acc = 0; for (int32 c = 0; c < Channels; ++c) Acc += Src[i * Channels + c]; Pcm[i] = static_cast<int16>(Acc / Channels); }
            }
        }
    }
    if (Pcm.Num() == 0)
    {
        const int32 R2 = 44100; const float Dur = 4.f; const int32 N = FMath::RoundToInt(R2 * Dur);
        Pcm.SetNumUninitialized(N);
        for (int32 i = 0; i < N; ++i)
        {
            const float T = static_cast<float>(i) / R2;
            const float Env = FMath::Clamp(T / 0.02f, 0.f, 1.f) * FMath::Exp(-T * 0.9f) * FMath::Clamp(1.f - T / Dur, 0.f, 1.f);
            const float Tone = FMath::Sin(2.f * PI * 4100.f * T) * 0.55f + FMath::Sin(2.f * PI * 4870.f * T) * 0.28f;
            Pcm[i] = static_cast<int16>(FMath::Clamp((Tone + FMath::FRandRange(-1.f, 1.f) * 0.05f) * Env * 0.9f, -1.f, 1.f) * 32767.f);
        }
        Rate = R2;
    }
    USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(this);
    Wave->SetSampleRate(Rate);
    Wave->NumChannels = 1;
    Wave->Duration = static_cast<float>(Pcm.Num()) / Rate;
    Wave->SoundGroup = SOUNDGROUP_Default;
    Wave->QueueAudio(reinterpret_cast<const uint8*>(Pcm.GetData()), Pcm.Num() * sizeof(int16));
    TinnitusFallback = Wave;
    return TinnitusFallback;
}

void UBlindEffectsSubsystem::StopTinnitus()
{
    for (FTinnitusLayer& Layer : TinnitusLayers)
        if (Layer.Audio) Layer.Audio->Stop();
    TinnitusLayers.Reset();
    StopMuffle();
}

// 每层独立衰减，音量叠加；闷音取所有层里最强的那个，随最后一层一起恢复。
void UBlindEffectsSubsystem::UpdateTinnitus()
{
    UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
    if (!World) return;
    const UBlindEffectsSettings* S = UBlindEffectsSettings::Get();
    const float Now = World->GetTimeSeconds();

    TinnitusLayers.RemoveAll([Now](const FTinnitusLayer& Layer) { return Now >= Layer.EndAt; });
    if (TinnitusLayers.Num() == 0) { StopMuffle(); return; }

    float StrongestRemaining = 0.f;
    for (const FTinnitusLayer& Layer : TinnitusLayers)
    {
        const float Span = FMath::Max(0.1f, Layer.EndAt - Layer.PlayAt);
        StrongestRemaining = FMath::Max(StrongestRemaining, FMath::Clamp(1.f - (Now - Layer.PlayAt) / Span, 0.f, 1.f));
    }
    // 闷音作用在整条总线（连耳鸣自己也会被压），所以耳鸣音量要按同样比例反向补偿。
    const float MasterVolume = FMath::Lerp(1.f, FMath::Clamp(S->MuffleVolume, 0.02f, 1.f), StrongestRemaining);

    for (FTinnitusLayer& Layer : TinnitusLayers)
    {
        if (Now + KINDA_SMALL_NUMBER < Layer.PlayAt) continue; // 还在延迟期
        if (!Layer.Audio)
        {
            USoundBase* Sound = ResolveTinnitusSound();
            if (!Sound) continue;
            // 音高保持原样：素材的音调是调好的，改音高会让听感和画面表现对不上。
            Layer.Audio = UGameplayStatics::SpawnSound2D(this, Sound, 1.f, 1.f, FMath::Max(0.f, S->TinnitusClipOffsetSeconds));
            EnsureMuffleMix();
        }
        if (!Layer.Audio) continue;
        const float Span = FMath::Max(0.1f, Layer.EndAt - Layer.PlayAt);
        const float Remaining = FMath::Clamp(1.f - (Now - Layer.PlayAt) / Span, 0.f, 1.f);
        Layer.Audio->SetVolumeMultiplier(FMath::Min(4.f, Layer.PeakVolume * Remaining / FMath::Max(0.02f, MasterVolume)));
    }

    UpdateMuffle(Now, StrongestRemaining);
}

void UBlindEffectsSubsystem::EnsurePostProcess()
{
    if (PostVolume) return;
    UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
    if (!World) return;
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    PostVolume = World->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, Params);
    if (!PostVolume) return;
    PostVolume->bUnbound = true;
    PostVolume->BlendWeight = 0.f;
    FPostProcessSettings& PP = PostVolume->Settings;
    PP.bOverride_ColorSaturation = true;
    PP.bOverride_ColorGain = true;
    PP.bOverride_VignetteIntensity = true;
    PP.bOverride_SceneFringeIntensity = true;
    PP.ColorSaturation = FVector4(1.f, 1.f, 1.f, 1.f);
    PP.ColorGain = FVector4(1.f, 1.f, 1.f, 1.f);
    PP.VignetteIntensity = 0.f;
    PP.SceneFringeIntensity = 0.f;
}

// 强光/巨响冲击后的视觉表现：降饱和、压暗、边缘收窄、色散；随时间单调减弱，不做往复脉动。
void UBlindEffectsSubsystem::UpdatePostProcess(float FlashOpacity, float StunOpacity, float Now)
{
    const UBlindEffectsSettings* S = UBlindEffectsSettings::Get();
    if (!S->bEnablePostProcess) return;
    EnsurePostProcess();
    if (!PostVolume) return;

    const float Flash = FMath::Clamp(FlashOpacity, 0.f, 1.f);
    const float Stun = FMath::Clamp(StunOpacity, 0.f, 1.f);
    if (Flash < 0.01f && Stun < 0.01f)
    {
        PostVolume->BlendWeight = 0.f;
        return;
    }

    const float SaturationAmount = FMath::Clamp(
        1.f - (1.f - FMath::Clamp(S->FlashSaturation, 0.f, 1.f)) * Flash
            - (1.f - FMath::Clamp(S->StunSaturation, 0.f, 1.f)) * Stun, 0.05f, 1.f);
    const float VignetteAmount = FMath::Clamp(S->FlashVignette * Flash + S->StunVignette * Stun, 0.f, 1.f);
    const float Fringe = FMath::Clamp(S->FlashFringe * Flash + S->StunFringe * Stun, 0.f, 5.f);
    const float Gain = FMath::Clamp(1.f - S->StunDarkness * Stun, 0.3f, 1.f);

    FPostProcessSettings& PP = PostVolume->Settings;
    PP.ColorSaturation = FVector4(SaturationAmount, SaturationAmount, SaturationAmount, 1.f);
    PP.ColorGain = FVector4(Gain, Gain, Gain, 1.f);
    PP.VignetteIntensity = VignetteAmount;
    PP.SceneFringeIntensity = Fringe;
    PostVolume->BlendWeight = FMath::Clamp(FMath::Max(Flash, Stun), 0.f, 1.f);
}

// 耳鸣期间把主音量/主音高一起压下去：外部枪声、脚步会明显变闷变小，随耳鸣一起恢复。
void UBlindEffectsSubsystem::EnsureMuffleMix()
{
    if (MuffleMix && MuffleTargetClass) return;
    if (!MuffleTargetClass)
    {
        if (const UAudioSettings* AudioSettings = GetDefault<UAudioSettings>())
            MuffleTargetClass = Cast<USoundClass>(AudioSettings->DefaultSoundClassName.TryLoad());
        if (!MuffleTargetClass) MuffleTargetClass = LoadObject<USoundClass>(nullptr, TEXT("/Engine/EngineSounds/Master.Master"));
    }
    if (!MuffleTargetClass) return;
    if (!MuffleMix)
    {
        MuffleMix = NewObject<USoundMix>(this);
        FSoundClassAdjuster& Adjuster = MuffleMix->SoundClassEffects.AddDefaulted_GetRef();
        Adjuster.SoundClassObject = MuffleTargetClass;
        Adjuster.VolumeAdjuster = 1.f;
        Adjuster.PitchAdjuster = 1.f;
        Adjuster.bApplyToChildren = true;
        Adjuster.LowPassFilterFrequency = FMath::Clamp(GetDefault<UBlindEffectsSettings>()->MuffleLowPassHz, 0.f, 20000.f);
        UGameplayStatics::PushSoundMixModifier(this, MuffleMix);
        bMuffleActive = true;
    }
}

void UBlindEffectsSubsystem::UpdateMuffle(float Now, float Strength)
{
    if (!bMuffleActive || !MuffleMix || !MuffleTargetClass) return;
    // 15Hz 更新足够，不必每帧重设混音参数。
    if (NextMuffleUpdateAt >= 0.f && Now < NextMuffleUpdateAt) return;
    NextMuffleUpdateAt = Now + 0.066f;
    const UBlindEffectsSettings* S = UBlindEffectsSettings::Get();
    const float Clamped = FMath::Clamp(Strength, 0.f, 1.f);
    const float Volume = FMath::Lerp(1.f, FMath::Clamp(S->MuffleVolume, 0.f, 1.f), Clamped);
    const float Pitch = FMath::Lerp(1.f, FMath::Clamp(S->MufflePitch, 0.3f, 1.2f), Clamped);
    UGameplayStatics::SetSoundMixClassOverride(this, MuffleMix, MuffleTargetClass, Volume, Pitch, 0.06f, true);
}

void UBlindEffectsSubsystem::StopMuffle()
{
    NextMuffleUpdateAt = -1.f;
    if (!bMuffleActive || !MuffleMix) return;
    bMuffleActive = false;
    if (MuffleTargetClass) UGameplayStatics::ClearSoundMixClassOverride(this, MuffleMix, MuffleTargetClass, 0.6f);
    UGameplayStatics::PopSoundMixModifier(this, MuffleMix);
    MuffleMix = nullptr;
}

void UBlindEffectsSubsystem::ClearFlashVisual()
{
    if (FlashImage.IsValid()) FlashImage->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.f)));
    if (FlashCore.IsValid()) FlashCore->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 0.97f, 0.92f, 0.f)));
}

// 关闭震撼画面时把旧覆盖层和已施加的减速/视角平滑一次性收干净。
void UBlindEffectsSubsystem::ClearStunVisual()
{
    if (StunViewImage.IsValid()) StunViewImage->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.f)));
    if (StunWhite.IsValid()) StunWhite->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.f)));
    if (Vignette.IsValid()) Vignette->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.f)));
    if (StunTint.IsValid()) StunTint->SetColorAndOpacity(FSlateColor(FLinearColor(0.72f, 0.82f, 1.f, 0.f)));
    UInjuryComponent* Inj = nullptr;
    if (AcquireInjury(Inj)) Inj->BlindMoveScale = 1.f;
    UWorld* W = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
    APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
    APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    UCharacterMovementComponent* CMC = Pawn ? Pawn->FindComponentByClass<UCharacterMovementComponent>() : nullptr;
    if (CMC && bStunSlowApplied) { CMC->MaxAcceleration = SavedMaxAcceleration; bStunSlowApplied = false; }
    bRotationInit = false;
}

void UBlindEffectsSubsystem::DemoTrigger(bool bFlashbang)
{
    UInjuryComponent* Injury = nullptr;
    UWorld* World = GetGameInstance()->GetWorld();
    if (World)
    {
        APlayerController* PC = World->GetFirstPlayerController();
        APawn* Pawn = PC ? PC->GetPawn() : nullptr;
        if (Pawn) Injury = Pawn->FindComponentByClass<UInjuryComponent>();
    }
    if (!Injury || !World || World->GetTimeSeconds() < 20.0)
    {
        if (World)
        {
            FTimerHandle Retry;
            TWeakObjectPtr<UBlindEffectsSubsystem> WeakRetry(this);
            World->GetTimerManager().SetTimer(Retry, FTimerDelegate::CreateWeakLambda(this, [WeakRetry, bFlashbang]()
            {
                if (UBlindEffectsSubsystem* Self = WeakRetry.Get()) Self->DemoTrigger(bFlashbang);
            }), 0.5f, false);
        }
        return;
    }

    if (bFlashbang) Injury->TriggerFlashForTest(); else Injury->TriggerStunForTest();

    const FString Tag = bFlashbang ? TEXT("flash") : TEXT("stun");
    const FString Dir = FPaths::ProjectSavedDir() / TEXT("Verification");
    IFileManager::Get().MakeDirectory(*Dir, true);
    const float Times[] = { 0.15f, 1.2f, 2.6f, 4.2f };
    for (float T : Times)
    {
        FTimerHandle H;
        TSharedPtr<FString> Path = MakeShared<FString>(Dir / FString::Printf(TEXT("%s_%0.2fs.png"), *Tag, T));
        TWeakObjectPtr<UBlindEffectsSubsystem> WeakThis(this);
        World->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [Path]()
        {
            FScreenshotRequest::RequestScreenshot(*Path, true, false);
        }), T, false);
    }
}

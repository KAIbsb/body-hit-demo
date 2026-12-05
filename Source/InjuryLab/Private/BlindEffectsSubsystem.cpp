#include "BlindEffectsSubsystem.h"
#include "BlindEffectsSettings.h"
#include "InjuryComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/PostProcessVolume.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWaveProcedural.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundClass.h"
#include "Sound/AudioSettings.h"
#include "Components/AudioComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"

namespace
{
    const TCHAR* TinnitusAssetPath = TEXT("/Game/InjuryLab/Audio/S_Tinnitus.S_Tinnitus");

#if !UE_BUILD_SHIPPING
    // 演示/调试用：没有手雷时直接触发一次闪光或震撼。
    void StaticExecBlind(const TArray<FString>&, UWorld* World, bool bFlashbang)
    {
        if (World && World->GetGameInstance())
            if (UBlindEffectsSubsystem* Subsystem = World->GetGameInstance()->GetSubsystem<UBlindEffectsSubsystem>())
                Subsystem->DemoTrigger(bFlashbang);
    }
    FAutoConsoleCommandWithWorldAndArgs BlindFlashCmd(TEXT("InjuryLab.BlindFlash"), TEXT("触发一次闪光弹效果"),
        FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StaticExecBlind, true));
    FAutoConsoleCommandWithWorldAndArgs BlindStunCmd(TEXT("InjuryLab.BlindStun"), TEXT("触发一次震撼弹效果"),
        FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StaticExecBlind, false));
#endif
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

// 每帧：读两条致盲通道的强度，驱动耳鸣、闷音与后处理。画面（白屏 / 定格帧）由 WBP_InjuryHUD 负责。
bool UBlindEffectsSubsystem::Tick(float DeltaSeconds)
{
    UInjuryComponent* Injury = nullptr;
    if (!AcquireInjury(Injury)) return true;

    const UBlindEffectsSettings* S = UBlindEffectsSettings::Get();
    UWorld* World = GetGameInstance()->GetWorld();
    if (!World) return true;
    const double Now = World->GetTimeSeconds();
    const float Flash = Injury->GetFlashOpacity();
    const float Stun = Injury->GetStunOpacity();

    // 闪光弹与震撼弹都会耳鸣（现实里两者是同一类器材，声学效应是主要失能手段之一），
    // 只是闪光弹更弱。判定用"剩余时间跳增"而不是"透明度从 0 变正"：
    // 重复触发时透明度本来就没归零，用后者会导致下一次触发完全不出声。
    const float FlashRemaining = Injury->GetFlashRemainingSeconds();
    const float StunRemaining = Injury->GetStunRemainingSeconds();
    if (Flash > 0.02f && (!bFlashActive || FlashRemaining > LastFlashRemaining + 0.3f))
        PlayTinnitus(Injury->FlashDurationSeconds, S->FlashTinnitusVolume);
    if (Stun > 0.02f && (!bStunActive || StunRemaining > LastStunRemaining + 0.3f))
        PlayTinnitus(Injury->StunDurationSeconds, S->TinnitusVolume);
    bFlashActive = Flash > 0.02f;
    bStunActive = Stun > 0.02f;
    LastFlashRemaining = FlashRemaining;
    LastStunRemaining = StunRemaining;

    UpdatePostProcess(Flash, Stun, static_cast<float>(Now));
    UpdateTinnitus();
    return true;
}

// 演示用：直接触发玩家身上的一次闪光/震撼，没有手雷时也能看效果。
void UBlindEffectsSubsystem::DemoTrigger(bool bFlashbang)
{
    UInjuryComponent* Injury = nullptr;
    UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
    if (World)
    {
        APlayerController* PC = World->GetFirstPlayerController();
        APawn* Pawn = PC ? PC->GetPawn() : nullptr;
        if (Pawn) Injury = Pawn->FindComponentByClass<UInjuryComponent>();
    }
    if (!Injury || !World)
    {
        // 玩家还没就绪时稍后重试一次。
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
}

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

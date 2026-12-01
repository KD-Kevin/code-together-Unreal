#include "CodeTogetherAudio.h"

#include "CodeTogetherPreferences.h"
#include "CodeTogetherSession.h"
#include "Decoders/VorbisAudioInfo.h"
#include "Audio.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Interfaces/IAudioFormat.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryWriter.h"
#include "Sound/SoundWave.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <mmsystem.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace CodeTogether
{
    namespace
    {
        TArray<uint8> PlayingWave;
        FString NotifiedSession;
        TArray<TSharedPtr<FJsonValue>> LastRoster;
        TSet<int32> PreviousUsers;
        double NextCheck = 0;
        double Volumes[] = { 0.7, 0.7, 0.7 };

        FString Key(ENotificationSound Sound, const TCHAR* Field)
        {
            return FString(TEXT("code-together.audio.")) + FString(NotificationSoundName(Sound)).ToLower() + TEXT(".") + Field;
        }

        FString SoundPath(ENotificationSound Sound)
        {
            const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("CodeTogether"));
            return Plugin ? FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources/Sounds"), NotificationSoundName(Sound)) : FString();
        }

#if WITH_OGGVORBIS
        FORCENOINLINE bool HasDecodeError(const ICompressedAudioInfo& Decoder)
        {
            return Decoder.HasError();
        }
#endif
    }

    const TCHAR* NotificationSoundName(ENotificationSound Sound)
    {
        static constexpr const TCHAR* Names[] = { TEXT("Join"), TEXT("Disconnect"), TEXT("Ping") };
        return Names[static_cast<int32>(Sound)];
    }

    TArray<FString> NotificationClips(ENotificationSound Sound)
    {
        TArray<FString> Clips;
        IFileManager::Get().FindFiles(Clips, *FPaths::Combine(SoundPath(Sound), TEXT("*.ogg")), true, false);
        Clips.Sort();
        return Clips;
    }

    FString NotificationClip(ENotificationSound Sound)
    {
        const auto Choices = NotificationClips(Sound);
        const FString Saved = FSharedPreferences::Local().ReadString(*Key(Sound, TEXT("clip")));
        const int32 Index = Choices.IndexOfByKey(FPaths::ChangeExtension(Saved, TEXT("ogg")));
        return Choices.IsEmpty() ? FString() : Choices[FMath::Max(0, Index)];
    }

    double NotificationVolume(ENotificationSound Sound) { return Volumes[static_cast<int32>(Sound)]; }

    void SaveNotificationClip(ENotificationSound Sound, const FString& Clip)
    {
        if (NotificationClips(Sound).Contains(Clip))
            FSharedPreferences::Local().WriteString(*Key(Sound, TEXT("clip")), Clip);
    }

    void SaveNotificationVolume(ENotificationSound Sound, double Volume)
    {
        if (FSharedPreferences::Local().WriteNumber(*Key(Sound, TEXT("volume")), FMath::Clamp(Volume, 0.0, 1.0)))
            Volumes[static_cast<int32>(Sound)] = FMath::Clamp(Volume, 0.0, 1.0);
    }

    void StopNotificationAudio()
    {
#if PLATFORM_WINDOWS
        ::PlaySoundW(nullptr, nullptr, 0);
#endif
        PlayingWave.Reset();
    }

    FString DecodeNotificationWave(ENotificationSound Sound, double Volume, TArray<uint8>& Wave)
    {
#if WITH_OGGVORBIS
        Wave.Reset();
        Volume = FMath::Clamp(Volume, 0.0, 1.0);
        TArray<uint8> Source;
        const FString Clip = NotificationClip(Sound);
        if (Clip.IsEmpty() || !FFileHelper::LoadFileToArray(Source, *FPaths::Combine(SoundPath(Sound), Clip)))
            return TEXT("Could not load this sound.");
        FVorbisAudioInfo Decoder;
        FSoundQualityInfo Info {};
        if (!Decoder.ReadCompressedInfo(Source.GetData(), Source.Num(), &Info) || Info.SampleDataSize <= 0 || Info.SampleDataSize > 4 * 1024 * 1024 ||
            Info.SampleDataSize % 2 || Info.NumChannels < 1 || Info.NumChannels > 2 || Info.SampleRate < 8000 || Info.SampleRate > 96000)
            return TEXT("Could not decode this sound.");
        Wave.Reserve(44 + Info.SampleDataSize);
        {
            FMemoryWriter Writer(Wave);
            uint32 Riff = 0x46464952, WaveSize = 36 + Info.SampleDataSize, WaveId = 0x45564157, FormatId = 0x20746D66, FormatSize = 16;
            uint16 Pcm = 1, Channels = Info.NumChannels, Align = Channels * 2, Bits = 16;
            uint32 Rate = Info.SampleRate, BytesPerSecond = Rate * Align, DataId = 0x61746164, DataSize = Info.SampleDataSize;
            Writer << Riff << WaveSize << WaveId << FormatId << FormatSize << Pcm << Channels << Rate << BytesPerSecond << Align << Bits << DataId << DataSize;
        }
        Wave.AddZeroed(Info.SampleDataSize);
        uint8* Data = Wave.GetData() + 44;
        Decoder.ExpandFile(Data, &Info);
        if (HasDecodeError(Decoder))
            return TEXT("Could not decode this sound.");
        for (uint32 Offset = 0; Volume < 1 && Offset < Info.SampleDataSize; Offset += sizeof(int16))
        {
            int16 Sample;
            FMemory::Memcpy(&Sample, Data + Offset, sizeof(Sample));
            Sample = static_cast<int16>(FMath::RoundToInt(Sample * Volume));
            FMemory::Memcpy(Data + Offset, &Sample, sizeof(Sample));
        }
        return {};
#else
        return TEXT("Ogg decoding is unavailable on this platform.");
#endif
    }

    FString PlayNotification(ENotificationSound Sound)
    {
#if PLATFORM_WINDOWS
        const double Volume = NotificationVolume(Sound);
        if (Volume <= 0)
            return FString(NotificationSoundName(Sound)) + TEXT(" volume is muted.");
        TArray<uint8> Wave;
        const FString Error = DecodeNotificationWave(Sound, Volume, Wave);
        if (!Error.IsEmpty())
            return Error;
        StopNotificationAudio();
        PlayingWave = MoveTemp(Wave);
        if (::PlaySoundW(reinterpret_cast<const wchar_t*>(PlayingWave.GetData()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT))
            return {};
        PlayingWave.Reset();
        return TEXT("Could not play this sound on the current audio output.");
#else
        return TEXT("Editor sound playback is unavailable on this platform.");
#endif
    }

    void TickNotificationAudio()
    {
        const double Now = FPlatformTime::Seconds();
        if (Now < NextCheck)
            return;
        NextCheck = Now + 0.5;
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Volumes); ++Index)
            Volumes[Index] = FMath::Clamp(FSharedPreferences::Local().ReadNumber(*Key(static_cast<ENotificationSound>(Index), TEXT("volume")), 0.7), 0.0, 1.0);
        const auto& Session = FSession::Get();
        if (Session.Phase() == TEXT("active") && !Session.IsJoined())
            return;
        const FString NextSession = Session.IsJoined() ? Session.SessionId() : FString();
        if (NextSession != NotifiedSession)
        {
            PlayNotification(NextSession.IsEmpty() ? ENotificationSound::Disconnect : ENotificationSound::Join);
            NotifiedSession = NextSession;
            LastRoster.Reset();
            PreviousUsers.Reset();
        }
        const auto& Users = Session.Participants();
        if (NextSession.IsEmpty() || Users.IsEmpty() || Users == LastRoster)
            return;
        TSet<int32> Current;
        for (int32 Index = 0; Index < Users.Num(); ++Index)
            if (const auto User = Users[Index]->AsObject())
                Current.Add(User->GetIntegerField(TEXT("userId")));
        if (!LastRoster.IsEmpty())
        {
            if (Current.Difference(PreviousUsers).Num())
                PlayNotification(ENotificationSound::Join);
            else if (PreviousUsers.Difference(Current).Num())
                PlayNotification(ENotificationSound::Disconnect);
        }
        LastRoster = Users;
        PreviousUsers = MoveTemp(Current);
    }
}

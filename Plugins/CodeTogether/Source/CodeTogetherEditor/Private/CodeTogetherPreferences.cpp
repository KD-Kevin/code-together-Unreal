#include "CodeTogetherPreferences.h"

#include "Containers/StringConv.h"
#include "Dom/JsonValue.h"
#include "HAL/PlatformProcess.h"
#include "Misc/DefaultValueHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

namespace CodeTogether
{
    FSharedPreferences::FSharedPreferences(const FString& ProfileDirectory)
        : Files(FPaths::Combine(ProfileDirectory, TEXT("preferences")))
    {
    }

    const FSharedPreferences& FSharedPreferences::Local()
    {
        static const FSharedPreferences Preferences = []
        {
            FString LocalData = FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
            if (LocalData.IsEmpty())
                LocalData = FPlatformProcess::UserSettingsDir();
            return FSharedPreferences(ResolveProfileDirectory(FPlatformMisc::GetEnvironmentVariable(TEXT("SHARED_PERSPECTIVE_PROFILE_DIR")),
                FPlatformMisc::GetEnvironmentVariable(TEXT("SHARED_PERSPECTIVE_DISCOVERY_DIR")), LocalData));
        }();
        return Preferences;
    }

    FString FSharedPreferences::ResolveProfileDirectory(const FString& Profile, const FString& Discovery, const FString& LocalData)
    {
        if (!Profile.IsEmpty())
            return Profile;
        if (!Discovery.IsEmpty())
        {
            FString Directory = FPaths::ConvertRelativePathToFull(Discovery);
            FPaths::NormalizeDirectoryName(Directory);
            return FPaths::Combine(FPaths::GetPath(Directory), TEXT("profile"));
        }
        return FPaths::Combine(LocalData, TEXT("Shared Perspective"), TEXT("profile"));
    }

    FString FSharedPreferences::Filename(const TCHAR* Key)
    {
        const FTCHARToUTF8 Bytes(Key);
        return BytesToHex(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length()).ToLower() + TEXT(".json");
    }

    double FSharedPreferences::ReadNumber(const TCHAR* Key, double Fallback) const
    {
        FString Json;
        if (!Files.Read(*Filename(Key), Json))
            return Fallback;
        double Value;
        return FDefaultValueHelper::ParseDouble(Json, Value) && FMath::IsFinite(Value) ? Value : Fallback;
    }

    bool FSharedPreferences::ReadBool(const TCHAR* Key, bool bFallback) const
    {
        FString Json;
        if (!Files.Read(*Filename(Key), Json))
            return bFallback;
        Json.TrimStartAndEndInline();
        if (Json.Equals(TEXT("true"), ESearchCase::CaseSensitive))
            return true;
        if (Json.Equals(TEXT("false"), ESearchCase::CaseSensitive))
            return false;
        return bFallback;
    }

    bool FSharedPreferences::WriteNumber(const TCHAR* Key, double Value, bool bReplace) const
    {
        return FMath::IsFinite(Value) && Files.Write(*Filename(Key), FString::Printf(TEXT("%.17g"), Value), bReplace);
    }

    bool FSharedPreferences::WriteBool(const TCHAR* Key, bool bValue, bool bReplace) const
    {
        return Files.Write(*Filename(Key), bValue ? TEXT("true") : TEXT("false"), bReplace);
    }

    FString FSharedPreferences::ReadString(const TCHAR* Key) const
    {
        FString Json;
        TSharedPtr<FJsonValue> Value;
        FString Result;
        if (Files.Read(*Filename(Key), Json) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Value))
            Value->TryGetString(Result);
        return Result;
    }

    bool FSharedPreferences::WriteString(const TCHAR* Key, const FString& Value) const
    {
        FString Json;
        TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
        Writer->WriteValue(Value);
        return Writer->Close() && Files.Write(*Filename(Key), Json);
    }
}

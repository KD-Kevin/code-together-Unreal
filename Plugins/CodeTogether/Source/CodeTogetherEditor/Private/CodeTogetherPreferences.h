#pragma once

#include "CodeTogetherProfile.h"

namespace CodeTogether
{
    class FSharedPreferences
    {
    public:
        explicit FSharedPreferences(const FString& ProfileDirectory);
        static const FSharedPreferences& Local();
        static FString ResolveProfileDirectory(const FString& Profile, const FString& Discovery, const FString& LocalData);

        double ReadNumber(const TCHAR* Key, double Fallback) const;
        bool ReadBool(const TCHAR* Key, bool bFallback) const;
        bool WriteNumber(const TCHAR* Key, double Value, bool bReplace = true) const;
        bool WriteBool(const TCHAR* Key, bool bValue, bool bReplace = true) const;
        FString ReadString(const TCHAR* Key) const;
        bool WriteString(const TCHAR* Key, const FString& Value) const;
        bool ReadJson(const TCHAR* Key, FString& Value) const { return Files.Read(*Filename(Key), Value); }
        bool WriteJson(const TCHAR* Key, const FString& Value) const { return Files.Write(*Filename(Key), Value); }

    private:
        FSharedProfileStore Files;
        static FString Filename(const TCHAR* Key);
    };
}

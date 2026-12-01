#pragma once

#include "CoreMinimal.h"

namespace CodeTogether
{
    struct FColorPreset
    {
        const TCHAR* Name;
        FColor Color;
    };

    TConstArrayView<FColorPreset> GetPalette();
    bool NormalizeDisplayName(FString& Name);

    class FSharedProfileStore
    {
    public:
        explicit FSharedProfileStore(FString Directory);
        static FSharedProfileStore Local();

        bool ReadDisplayName(FString& Name) const;
        bool ReadFavoriteColor(FString& Color) const;
        bool SaveDisplayName(FString Name) const;
        bool SaveFavoriteColor(int32 Index) const;
        bool Read(const TCHAR* FileName, FString& Value) const;
        bool Write(const TCHAR* FileName, const FString& Value, bool bReplace = true) const;

    private:
        FString Directory;
    };

    struct FProfile
    {
        FString DisplayName;
        int32 FavoriteColor = INDEX_NONE;

        void Load();
    };
}

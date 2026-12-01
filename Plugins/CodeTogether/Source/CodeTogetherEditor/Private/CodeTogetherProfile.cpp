#include "CodeTogetherProfile.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace CodeTogether
{
    static constexpr TCHAR LegacyProfileSection[] = TEXT("BlueTeamGames.CodeTogether.Profile");
    static constexpr TCHAR DisplayNameFile[] = TEXT("DisplayName.txt");
    static constexpr TCHAR FavoriteColorFile[] = TEXT("FavoriteColor.txt");

    TConstArrayView<FColorPreset> GetPalette()
    {
        static const FColorPreset Presets[] = {
            { TEXT("Navy"), FColor(31, 51, 105) }, { TEXT("Royal Blue"), FColor(65, 105, 225) }, { TEXT("Teal"), FColor(0, 128, 128) }, { TEXT("Sky Blue"), FColor(106, 180, 255) }, { TEXT("Cyan"), FColor(0, 220, 244) },
            { TEXT("Maroon"), FColor(105, 24, 49) }, { TEXT("Crimson Red"), FColor(170, 24, 64) }, { TEXT("Red"), FColor(238, 49, 52) }, { TEXT("Pink"), FColor(255, 107, 180) }, { TEXT("Rose"), FColor(239, 127, 151) },
            { TEXT("Forest Green"), FColor(34, 139, 34) }, { TEXT("Emerald"), FColor(25, 177, 108) }, { TEXT("Turquoise"), FColor(48, 201, 177) }, { TEXT("Mint"), FColor(143, 240, 192) }, { TEXT("Neon Green"), FColor(57, 255, 20) },
            { TEXT("Gold"), FColor(197, 150, 16) }, { TEXT("Amber"), FColor(238, 163, 35) }, { TEXT("Lime"), FColor(177, 217, 43) }, { TEXT("Yellow"), FColor(255, 230, 53) }, { TEXT("Lemon"), FColor(255, 252, 157) },
            { TEXT("Royal Purple"), FColor(120, 81, 169) }, { TEXT("Violet"), FColor(133, 72, 239) }, { TEXT("Magenta"), FColor(218, 48, 177) }, { TEXT("Light Purple"), FColor(173, 128, 245) }, { TEXT("Lavender"), FColor(216, 189, 252) },
            { TEXT("Brown"), FColor(115, 65, 41) }, { TEXT("Tan"), FColor(196, 144, 99) }, { TEXT("Coral"), FColor(255, 126, 108) }, { TEXT("Orange"), FColor(255, 132, 26) }, { TEXT("Peach"), FColor(255, 179, 131) },
            { TEXT("Black"), FColor(0, 0, 0) }, { TEXT("Dark Gray"), FColor(64, 64, 64) }, { TEXT("Gray"), FColor(128, 128, 128) }, { TEXT("Light Gray"), FColor(192, 192, 192) }, { TEXT("White"), FColor(255, 255, 255) }
        };
        return Presets;
    }

    bool NormalizeDisplayName(FString& Name)
    {
        Name.TrimStartAndEndInline();
        return Name.Len() > 0 && Name.Len() <= 64;
    }

    FSharedProfileStore::FSharedProfileStore(FString InDirectory) : Directory(MoveTemp(InDirectory))
    {
    }

    FSharedProfileStore FSharedProfileStore::Local()
    {
#if PLATFORM_WINDOWS
        FString Base = FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
        if (Base.IsEmpty())
            Base = FPlatformProcess::UserSettingsDir();
#else
        const FString Base = FPlatformProcess::UserSettingsDir();
#endif
        return FSharedProfileStore(FPaths::Combine(Base, TEXT("BlueTeamGames"), TEXT("CodeTogether"), TEXT("Profile")));
    }

    bool FSharedProfileStore::ReadDisplayName(FString& Name) const
    {
        return Read(DisplayNameFile, Name);
    }

    bool FSharedProfileStore::ReadFavoriteColor(FString& Color) const
    {
        return Read(FavoriteColorFile, Color);
    }

    bool FSharedProfileStore::SaveDisplayName(FString Name) const
    {
        return NormalizeDisplayName(Name) && Write(DisplayNameFile, Name);
    }

    bool FSharedProfileStore::SaveFavoriteColor(int32 Index) const
    {
        const TConstArrayView<FColorPreset> Palette = GetPalette();
        return Palette.IsValidIndex(Index) && Write(FavoriteColorFile, Palette[Index].Name);
    }

    bool FSharedProfileStore::Read(const TCHAR* FileName, FString& Value) const
    {
        return FFileHelper::LoadFileToString(Value, *FPaths::Combine(Directory, FileName), FFileHelper::EHashOptions::None, FILEREAD_Silent);
    }

    bool FSharedProfileStore::Write(const TCHAR* FileName, const FString& Value, bool bReplace) const
    {
        IFileManager& Files = IFileManager::Get();
        Files.MakeDirectory(*Directory, true);
        const FString Destination = FPaths::ConvertRelativePathToFull(FPaths::Combine(Directory, FileName));
        const FString Temporary = Destination + TEXT(".") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".tmp");
        bool bSaved = FFileHelper::SaveStringToFile(Value, *Temporary, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        if (bSaved)
        {
            // Keep the previous value readable until the replacement is ready.
#if PLATFORM_WINDOWS
            bSaved = ::MoveFileExW(*Temporary, *Destination, bReplace ? MOVEFILE_REPLACE_EXISTING : 0) != 0;
#else
            bSaved = Files.Move(*Destination, *Temporary, bReplace, false, false, true);
#endif
        }
        if (!bSaved)
            Files.Delete(*Temporary, false, false, true);
        return bSaved;
    }

    void FProfile::Load()
    {
        const FSharedProfileStore Store = FSharedProfileStore::Local();
        DisplayName.Reset();
        if (!Store.ReadDisplayName(DisplayName))
            GConfig->GetString(LegacyProfileSection, TEXT("DisplayName"), DisplayName, GEditorSettingsIni);
        if (!NormalizeDisplayName(DisplayName))
            DisplayName.Reset();

        FString SavedColor;
        if (!Store.ReadFavoriteColor(SavedColor))
            GConfig->GetString(LegacyProfileSection, TEXT("FavoriteColor"), SavedColor, GEditorSettingsIni);
        const TConstArrayView<FColorPreset> Palette = GetPalette();
        for (int32 Index = 0; Index < Palette.Num(); ++Index)
        {
            if (SavedColor.Equals(Palette[Index].Name, ESearchCase::CaseSensitive))
            {
                FavoriteColor = Index;
                return;
            }
            if (FCString::Strcmp(Palette[Index].Name, TEXT("Light Purple")) == 0)
                FavoriteColor = Index;
        }
    }

}

#include "CodeTogetherProfile.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCodeTogetherSharedProfileTest, "CodeTogether.Profile.SharedPersistence", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCodeTogetherSharedProfileTest::RunTest(const FString&)
{
    using namespace CodeTogether;
    const FString Directory = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("CodeTogetherProfile-") + FGuid::NewGuid().ToString());
    IFileManager::Get().MakeDirectory(*Directory, true);
    ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Directory, false, true); };
    const FSharedProfileStore Store(Directory);
    const FString NamePath = FPaths::Combine(Directory, TEXT("DisplayName.txt"));
    const FString ColorPath = FPaths::Combine(Directory, TEXT("FavoriteColor.txt"));
    const FString UnityName = TEXT("\u00C9lodie \U0001F680");
    TestTrue(TEXT("Write Unity-format name"), FFileHelper::SaveStringToFile(UnityName, *NamePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
    TestTrue(TEXT("Write Unity-format color"), FFileHelper::SaveStringToFile(TEXT("Light Purple"), *ColorPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));

    FString Name;
    FString Color;
    TestTrue(TEXT("Read Unity name"), Store.ReadDisplayName(Name));
    TestEqual(TEXT("Unicode name"), Name, UnityName);
    TestTrue(TEXT("Read Unity color"), Store.ReadFavoriteColor(Color));
    TestEqual(TEXT("Saved color"), Color, FString(TEXT("Light Purple")));

    TestTrue(TEXT("Replace color"), Store.SaveFavoriteColor(0));
    TestTrue(TEXT("Read name after replacing color"), Store.ReadDisplayName(Name));
    TestEqual(TEXT("Color edits preserve the name"), Name, UnityName);
    TestTrue(TEXT("Replace name"), Store.SaveDisplayName(TEXT("  Kevin  ")));
    TestFalse(TEXT("Reject blank name"), Store.SaveDisplayName(TEXT("   ")));
    TestFalse(TEXT("Reject invalid color"), Store.SaveFavoriteColor(INDEX_NONE));
    TestTrue(TEXT("Read updated name"), Store.ReadDisplayName(Name));
    TestEqual(TEXT("Updated name is trimmed"), Name, FString(TEXT("Kevin")));
    TestTrue(TEXT("Read color after replacing name"), Store.ReadFavoriteColor(Color));
    TestEqual(TEXT("Name edits preserve the color"), Color, FString(TEXT("Navy")));

    TArray<uint8> ColorBytes;
    TestTrue(TEXT("Read raw color bytes"), FFileHelper::LoadFileToArray(ColorBytes, *ColorPath));
    const TArray<uint8> Expected = { 'N', 'a', 'v', 'y' };
    TestTrue(TEXT("Write plain UTF-8 without BOM or newline"), ColorBytes == Expected);
    const FSharedProfileStore OtherWindow(Directory);
    TestTrue(TEXT("Another window updates the favorite color"), OtherWindow.SaveFavoriteColor(1));
    TestTrue(TEXT("Refresh reads the updated color"), Store.ReadFavoriteColor(Color));
    TestEqual(TEXT("Open readers see the new favorite color"), Color, FString(TEXT("Royal Blue")));
    TestTrue(TEXT("Refresh reads the unchanged name"), Store.ReadDisplayName(Name));
    TestEqual(TEXT("Color refresh leaves the name intact"), Name, FString(TEXT("Kevin")));
    return true;
}
#endif

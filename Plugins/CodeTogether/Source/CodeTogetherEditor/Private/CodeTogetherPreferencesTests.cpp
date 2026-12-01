#include "CodeTogetherPreferences.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCodeTogetherSharedPreferencesTest, "CodeTogether.Settings.UnityCompatibility", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCodeTogetherSharedPreferencesTest::RunTest(const FString&)
{
    using namespace CodeTogether;
    const FString Directory = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("CodeTogetherSettings-") + FGuid::NewGuid().ToString());
    ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Directory, false, true); };
    const FSharedPreferences First(Directory);
    const FSharedPreferences Second(Directory);
    const FSharedProfileStore Files(FPaths::Combine(Directory, TEXT("preferences")));
    constexpr TCHAR Snap[] = TEXT("code-together.drawing.snap-meters");
    constexpr TCHAR SnapFile[] = TEXT("636f64652d746f6765746865722e64726177696e672e736e61702d6d6574657273.json");
    constexpr TCHAR Follow[] = TEXT("code-together.drawing.follow-surfaces");
    constexpr TCHAR FollowFile[] = TEXT("636f64652d746f6765746865722e64726177696e672e666f6c6c6f772d7375726661636573.json");

    TestTrue(TEXT("Write Unity's numeric preference file"), Files.Write(SnapFile, TEXT("1.25E+0")));
    TestEqual(TEXT("Read Unity's decimal"), First.ReadNumber(Snap, 0.5), 1.25);
    TestFalse(TEXT("Legacy migration preserves the shared value"), First.WriteNumber(Snap, 0.5, false));
    TestTrue(TEXT("Write independently through a second editor"), Second.WriteBool(Follow, false));
    TestFalse(TEXT("Read external boolean update"), First.ReadBool(Follow, true));
    TestEqual(TEXT("The other field remains intact"), Second.ReadNumber(Snap, 0.5), 1.25);
    FString Json;
    TestTrue(TEXT("Boolean uses the same filename as Unity"), Files.Read(FollowFile, Json));
    TestEqual(TEXT("Boolean is stored as a JSON scalar"), Json, FString(TEXT("false")));
    TestTrue(TEXT("Replace Unity's value"), Second.WriteNumber(Snap, 0.125));
    TestTrue(TEXT("Write back to Unity's filename"), Files.Read(SnapFile, Json));
    TestEqual(TEXT("Write a JSON number with no quoting"), Json, FString(TEXT("0.125")));
    TestEqual(TEXT("The first editor sees the new value"), First.ReadNumber(Snap, 0.5), 0.125);
    TestTrue(TEXT("Write malformed fixture"), Files.Write(SnapFile, TEXT("null")));
    TestEqual(TEXT("Reject a non-number"), First.ReadNumber(Snap, 0.5), 0.5);
    TestEqual(TEXT("Profile override takes precedence"), FSharedPreferences::ResolveProfileDirectory(Directory, TEXT("ignored"), TEXT("ignored")), Directory);
    TestEqual(TEXT("Discovery override supplies sibling profile"), FSharedPreferences::ResolveProfileDirectory(TEXT(""), FPaths::Combine(Directory, TEXT("sessions")), TEXT("ignored")),
        FPaths::Combine(FPaths::GetPath(FPaths::ConvertRelativePathToFull(FPaths::Combine(Directory, TEXT("sessions")))), TEXT("profile")));
    return true;
}
#endif

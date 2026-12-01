#include "CodeTogetherDrawing.h"
#include "CodeTogetherAudio.h"
#include "CodeTogetherSession.h"
#include "CodeTogetherSceneSync.h"
#include "CodeTogetherScenePresence.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if PLATFORM_WINDOWS && WITH_OGGVORBIS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCodeTogetherSoundTest, "CodeTogether.Audio.BundledSounds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCodeTogetherSoundTest::RunTest(const FString&)
{
    using namespace CodeTogether;
    for (int32 Index = 0; Index < 3; ++Index)
    {
        const auto Sound = static_cast<ENotificationSound>(Index);
        TArray<uint8> Full, Muted;
        const FString Name = NotificationSoundName(Sound);
        if (!TestTrue(*(Name + TEXT(" decodes")), DecodeNotificationWave(Sound, 1, Full).IsEmpty()) ||
            !TestTrue(*(Name + TEXT(" has PCM samples")), Full.Num() > 44))
            continue;
        TestTrue(*(Name + TEXT(" muted wave still decodes")), DecodeNotificationWave(Sound, 0, Muted).IsEmpty());
        if (TestEqual(*(Name + TEXT(" retains its duration")), Muted.Num(), Full.Num()))
        {
            TestTrue(*(Name + TEXT(" has a RIFF header")), FMemory::Memcmp(Full.GetData(), "RIFF", 4) == 0);
            bool bHasSignal = false, bMutedIsSilent = true;
            for (int32 Offset = 44; Offset < Full.Num(); ++Offset)
            {
                bHasSignal |= Full[Offset] != 0;
                bMutedIsSilent &= Muted[Offset] == 0;
            }
            TestTrue(*(Name + TEXT(" contains an audible signal")), bHasSignal);
            TestTrue(*(Name + TEXT(" volume zero silences PCM")), bMutedIsSilent);
        }
    }
    return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCodeTogetherPresenceLerpTest, "CodeTogether.ScenePresence.Lerp", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCodeTogetherPresenceLerpTest::RunTest(const FString&)
{
    using CodeTogether::PresenceLerpWeight;
    TestEqual(TEXT("Zero rate snaps"), PresenceLerpWeight(0, 0.05), 1.0);
    TestEqual(TEXT("Zero elapsed time preserves the previous pose"), PresenceLerpWeight(14, 0), 0.0);
    TestTrue(TEXT("A higher rate tracks faster"), PresenceLerpWeight(18, 0.05) > PresenceLerpWeight(14, 0.05));
    const double Half = PresenceLerpWeight(14, 0.05);
    TestTrue(TEXT("Weight is independent of frame subdivision"), FMath::IsNearlyEqual(1 - (1 - Half) * (1 - Half), PresenceLerpWeight(14, 0.1)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCodeTogetherSceneTransformTest, "CodeTogether.SceneSync.TransformPayload", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCodeTogetherSceneTransformTest::RunTest(const FString&)
{
    const double Components[] = { 100, -250, 450, 5, 45, 0, 1, -2, 3 };
    TArray<TSharedPtr<FJsonValue>> Values;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Components); ++Index)
        Values.Add(MakeShared<FJsonValueNumber>(Components[Index]));
    FTransform Transform;
    TestTrue(TEXT("Reads a complete transform"), CodeTogether::DecodeSceneTransform(Values, Transform));
    TestTrue(TEXT("Preserves translation, rotation, and signed scale"), Transform.Equals(
        FTransform(FRotator(5, 45, 0), FVector(100, -250, 450), FVector(1, -2, 3))));
    Values[0] = MakeShared<FJsonValueNumber>(1.e12);
    TestFalse(TEXT("Rejects out-of-range translation"), CodeTogether::DecodeSceneTransform(Values, Transform));
    Values[0] = MakeShared<FJsonValueString>(TEXT("100"));
    TestFalse(TEXT("Rejects string fields"), CodeTogether::DecodeSceneTransform(Values, Transform));
    Values.RemoveAt(0);
    TestFalse(TEXT("Rejects incomplete transforms"), CodeTogether::DecodeSceneTransform(Values, Transform));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCodeTogetherGuideUndoTest, "CodeTogether.Drawing.UndoRedo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCodeTogetherGuideUndoTest::RunTest(const FString&)
{
    using namespace CodeTogether;
    UWorld* World = NewObject<UWorld>();
    const FGuide Original{ World, { FVector::ZeroVector, FVector(100, 0, 0) }, TEXT("local") };
    const FGuide FirstCut{ World, { FVector::ZeroVector, FVector(50, 0, 0) }, TEXT("local") };
    const FGuide FinalCut{ World, { FVector::ZeroVector, FVector(20, 0, 0) }, TEXT("local") };
    const FGuide Other{ World, { FVector::ZeroVector, FVector(100, 0, 0) }, TEXT("another user") };
    FGuideDelta Draw;
    Draw.Added.Add(Original);
    TArray<FGuide> Guides{ Other, Original };
    Draw.Replay(Guides, false);
    TestEqual(TEXT("Undo placement preserves the other user's guide"), Guides.Num(), 1);
    Draw.Replay(Guides, true);
    TestEqual(TEXT("Redo placement restores the same guide ID"), Guides.Last().Id, Original.Id);

    FGuideDelta Erase;
    Erase.TrackRemoval(FGuide(Original));
    Erase.Added.Add(FirstCut);
    Erase.TrackRemoval(FGuide(FirstCut));
    Erase.Added.Add(FinalCut);
    Guides.Last() = FinalCut;
    Erase.Replay(Guides, false);
    TestEqual(TEXT("Undo a drag restores the pre-gesture guide"), Guides.Last().Id, Original.Id);
    Erase.Replay(Guides, true);
    Erase.Replay(Guides, true);
    TestEqual(TEXT("Redo leaves only the final cut and unrelated guide"), Guides.Num(), 2);
    TestEqual(TEXT("Redo keeps the final cut ID"), Guides.Last().Id, FinalCut.Id);
    TestEqual(TEXT("Erase undo and redo preserve the unrelated guide"), Guides[0].Id, Other.Id);

    FGuide Shared = Original;
    Shared.Session = TEXT("session");
    FGuideDelta SharedDraw;
    SharedDraw.Added.Add(Shared);
    Guides = { Original, Shared };
    SharedDraw.Replay(Guides, false);
    TestEqual(TEXT("Undo removes only the guide from its original session"), Guides.Num(), 1);
    SharedDraw.Replay(Guides, true);
    TestEqual(TEXT("Redo can restore a guide ID used outside its session"), Guides.Num(), 2);
    TestEqual(TEXT("The restored guide keeps its session"), Guides.Last().Session, Shared.Session);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCodeTogetherEndpointTest, "CodeTogether.Connection.Endpoint", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCodeTogetherRuntimeTest, "CodeTogether.Connection.RuntimeLayout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCodeTogetherRuntimeTest::RunTest(const FString&)
{
    using CodeTogether::FSession;
    const FString Fixture = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    const FString Checkout = FPaths::Combine(Fixture, TEXT("Shared Perspective"));
    const FString Server = FPaths::Combine(Checkout, TEXT("server"));
    const FString Source = FPaths::Combine(Server, TEXT("src"));
    const FString Loader = FPaths::Combine(Server, TEXT("node_modules/tsx/dist"));
    IFileManager& Files = IFileManager::Get();
    Files.MakeDirectory(*Source, true);
    Files.MakeDirectory(*Loader, true);
    FFileHelper::SaveStringToFile(TEXT("// fixture"), *FPaths::Combine(Source, TEXT("SharedServer.ts")));
    FFileHelper::SaveStringToFile(TEXT("// fixture"), *FPaths::Combine(Source, TEXT("local-session.ts")));
    TestTrue(TEXT("A checkout without dependencies is unavailable"), FSession::LocateRuntime(Fixture).IsEmpty());
    FFileHelper::SaveStringToFile(TEXT("// fixture"), *FPaths::Combine(Loader, TEXT("loader.mjs")));
    TestEqual(TEXT("Finds a nested Shared Perspective checkout"), FSession::LocateRuntime(Fixture), Server);
    TestEqual(TEXT("Finds the repository root"), FSession::LocateRuntime(Checkout), Server);
    TestEqual(TEXT("Accepts the server directory"), FSession::LocateRuntime(Server), Server);
    Files.DeleteDirectory(*Fixture, false, true);
    return true;
}

bool FCodeTogetherEndpointTest::RunTest(const FString&)
{
    FString Endpoint;
    TestTrue(TEXT("Hostnames are accepted"), CodeTogether::FSession::TryMakeEndpoint(TEXT(" localhost "), 3210, Endpoint));
    TestEqual(TEXT("Whitespace is trimmed"), Endpoint, FString(TEXT("ws://localhost:3210")));
    TestTrue(TEXT("IPv6 is accepted"), CodeTogether::FSession::TryMakeEndpoint(TEXT("::1"), 3210, Endpoint));
    TestEqual(TEXT("IPv6 is bracketed"), Endpoint, FString(TEXT("ws://[::1]:3210")));
    TestFalse(TEXT("Missing port is rejected"), CodeTogether::FSession::TryMakeEndpoint(TEXT("localhost"), 0, Endpoint));
    TestFalse(TEXT("Path injection is rejected"), CodeTogether::FSession::TryMakeEndpoint(TEXT("localhost/path"), 3210, Endpoint));
    return true;
}
#endif

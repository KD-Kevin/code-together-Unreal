#include "CodeTogetherDrawing.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCodeTogetherClosedShapeTest, "CodeTogether.Drawing.ClosedShapes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCodeTogetherClosedShapeTest::RunTest(const FString&)
{
    using namespace CodeTogether;
    const FVector2D Points[] = { FVector2D(20, 30), FVector2D(-60, -10) };
    TArray<FVector2D> Path;

    BuildGuidePath(EGuideTool::Oval, Points, false, 0, Path);
    if (TestEqual(TEXT("Oval contains 48 segments"), Path.Num(), 49))
        TestEqual(TEXT("Oval ends at its first point"), Path.Last(), Path[0]);

    BuildGuidePath(EGuideTool::Rectangle, Points, false, 0, Path);
    if (TestEqual(TEXT("Rectangle contains four segments"), Path.Num(), 5))
    {
        TestEqual(TEXT("Rectangle starts at the drag origin"), Path[0], Points[0]);
        TestEqual(TEXT("Rectangle ends at its first point"), Path.Last(), Path[0]);
    }

    BuildGuidePath(EGuideTool::Oval, Points, true, 0, Path);
    if (TestEqual(TEXT("Shift-drag circle contains 48 segments"), Path.Num(), 49))
    {
        TestEqual(TEXT("Circle ends at its first point"), Path.Last(), Path[0]);
        TestTrue(TEXT("Circle has equal radii"), FMath::IsNearlyEqual(FMath::Abs(Path[0].X - Path[24].X), FMath::Abs(Path[12].Y - Path[36].Y)));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCodeTogetherCameraPlaneTest, "CodeTogether.Drawing.CameraPlane", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCodeTogetherCameraPlaneTest::RunTest(const FString&)
{
    using namespace CodeTogether;
    FVector2D Point;
    TestTrue(TEXT("Cursor intersects camera plane"), ProjectOnGuidePlane(FVector(0, 3, 2), FVector::ForwardVector, FVector(4, 0, 0),
        FVector::RightVector, FVector::UpVector, 0, Point));
    TestEqual(TEXT("Shape coordinates follow camera axes"), Point, FVector2D(3, 2));
    TestFalse(TEXT("Parallel cursor misses camera plane"), ProjectOnGuidePlane(FVector::ZeroVector, FVector::UpVector, FVector(4, 0, 0),
        FVector::RightVector, FVector::UpVector, 0, Point));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCodeTogetherEraseBrushTest, "CodeTogether.Drawing.EraseBrush", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCodeTogetherEraseBrushTest::RunTest(const FString&)
{
    using namespace CodeTogether;
    const FVector Path[] = { FVector(-5, 0, 1), FVector(5, 0, 1) };
    TArray<TArray<FVector>> Remaining;
    const auto Project = [](const FVector& Point) { return Point; };
    TestFalse(TEXT("Brush misses a line outside its radius"), ClipGuideWithBrush(Path, FVector2D(0, 3), 2, Project, Remaining));
    TestTrue(TEXT("Center brush clips the line"), ClipGuideWithBrush(Path, FVector2D::ZeroVector, 2, Project, Remaining));
    if (TestEqual(TEXT("Two pieces remain"), Remaining.Num(), 2))
    {
        TestTrue(TEXT("Left cut ends on the brush edge"), FMath::IsNearlyEqual(Remaining[0].Last().X, -2.0));
        TestTrue(TEXT("Right cut starts on the brush edge"), FMath::IsNearlyEqual(Remaining[1][0].X, 2.0));
    }
    TestTrue(TEXT("Large brush removes the entire line"), ClipGuideWithBrush(Path, FVector2D::ZeroVector, 6, Project, Remaining));
    TestEqual(TEXT("Nothing remains"), Remaining.Num(), 0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCodeTogetherGuideOwnershipTest, "CodeTogether.Drawing.GuideOwnership", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCodeTogetherGuideOwnershipTest::RunTest(const FString&)
{
    CodeTogether::FGuide Local;
    Local.OwnerId = TEXT("local");
    CodeTogether::FGuide Teammate;
    Teammate.OwnerId = TEXT("teammate");
    const CodeTogether::FGuide Unowned;

    TestTrue(TEXT("The local author can edit their own guide"), Local.CanEditBy(TEXT("local")));
    TestFalse(TEXT("The local author cannot edit a teammate's guide"), Teammate.CanEditBy(TEXT("local")));
    TestFalse(TEXT("A guide without an owner cannot be edited"), Unowned.CanEditBy(TEXT("local")));
    return true;
}
#endif

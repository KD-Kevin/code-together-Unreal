#include "CodeTogetherDrawing.h"
#include "CodeTogetherProfile.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "EditorViewportClient.h"
#include "Engine/CollisionProfile.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/MessageDialog.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace CodeTogether
{
    const FEditorModeID FDrawingMode::Id(TEXT("EM_CodeTogetherDrawing"));

    namespace
    {
        constexpr TCHAR Section[] = TEXT("BlueTeamGames.CodeTogether.Drawing");
        constexpr TCHAR LocalGuideOwner[] = TEXT("local");
        constexpr double CmPerMeter = 100;
        const TCHAR* ToolNames[] = { TEXT("Select"), TEXT("Line"), TEXT("Pencil"), TEXT("Spline"), TEXT("Oval"), TEXT("Rectangle"), TEXT("Erase Brush") };
        TArray<FGuide> Guides;

        struct FSettings
        {
            EGuidePlane Plane = EGuidePlane::Camera;
            double Height = 0;
            double Snap = 0.5;
            double Width = 2;
            double MinSegment = 0.05;
            double Smoothing = 0.2;
            int32 HeightMask = -1;
            bool bPencilSnap = false;
            bool bFollowSurfaces = true;

            void Load()
            {
                int32 SavedPlane = static_cast<int32>(EGuidePlane::Camera);
                GConfig->GetInt(Section, TEXT("Plane"), SavedPlane, GEditorSettingsIni);
                if (SavedPlane >= 0 && SavedPlane <= static_cast<int32>(EGuidePlane::Camera))
                    Plane = static_cast<EGuidePlane>(SavedPlane);
                GConfig->GetDouble(Section, TEXT("Height"), Height, GEditorSettingsIni);
                GConfig->GetDouble(Section, TEXT("Snap"), Snap, GEditorSettingsIni);
                GConfig->GetDouble(Section, TEXT("Width"), Width, GEditorSettingsIni);
                GConfig->GetDouble(Section, TEXT("MinSegment"), MinSegment, GEditorSettingsIni);
                GConfig->GetDouble(Section, TEXT("Smoothing"), Smoothing, GEditorSettingsIni);
                GConfig->GetInt(Section, TEXT("HeightMask"), HeightMask, GEditorSettingsIni);
                GConfig->GetBool(Section, TEXT("PencilSnap"), bPencilSnap, GEditorSettingsIni);
                GConfig->GetBool(Section, TEXT("FollowSurfaces"), bFollowSurfaces, GEditorSettingsIni);
            }

            void Save() const
            {
                GConfig->SetInt(Section, TEXT("Plane"), static_cast<int32>(Plane), GEditorSettingsIni);
                GConfig->SetDouble(Section, TEXT("Height"), Height, GEditorSettingsIni);
                GConfig->SetDouble(Section, TEXT("Snap"), Snap, GEditorSettingsIni);
                GConfig->SetDouble(Section, TEXT("Width"), Width, GEditorSettingsIni);
                GConfig->SetDouble(Section, TEXT("MinSegment"), MinSegment, GEditorSettingsIni);
                GConfig->SetDouble(Section, TEXT("Smoothing"), Smoothing, GEditorSettingsIni);
                GConfig->SetInt(Section, TEXT("HeightMask"), HeightMask, GEditorSettingsIni);
                GConfig->SetBool(Section, TEXT("PencilSnap"), bPencilSnap, GEditorSettingsIni);
                GConfig->SetBool(Section, TEXT("FollowSurfaces"), bFollowSurfaces, GEditorSettingsIni);
                GConfig->Flush(false, GEditorSettingsIni);
                GEditor->RedrawLevelEditingViewports();
            }
        };

        FSettings& Settings()
        {
            static FSettings State = [] { FSettings Loaded; Loaded.Load(); return Loaded; }();
            return State;
        }

        UWorld* EditorWorld()
        {
            return GEditor && !GEditor->PlayWorld ? GEditor->GetEditorWorldContext().World() : nullptr;
        }

        bool AddPoint(TArray<FVector2D>& Points, const FVector2D& Point, double MinLength)
        {
            if (!Points.IsEmpty() && FVector2D::DistSquared(Points.Last(), Point) <= FMath::Square(MinLength))
                return false;
            Points.Add(Point);
            return true;
        }
    }

    FDrawingMode* FDrawingMode::Get(bool bActivate)
    {
        FEditorModeTools& Modes = GLevelEditorModeTools();
        if (bActivate && !Modes.IsModeActive(Id))
            Modes.ActivateMode(Id);
        return Modes.GetActiveModeTyped<FDrawingMode>(Id);
    }

    void FDrawingMode::SetToolsOpen(bool bOpen)
    {
        SetTool(EGuideTool::Select);
        bToolsOpen = bOpen;
    }

    void FDrawingMode::SetTool(EGuideTool Next)
    {
        bSampling = false;
        Cancel();
        Tool = Next;
        GEditor->RedrawLevelEditingViewports();
    }

    void FDrawingMode::BeginSampling()
    {
        Cancel();
        bSampling = true;
    }

    void FDrawingMode::Cancel()
    {
        InputWorld.Reset();
        InputViewport = nullptr;
        Points.Reset();
        Path.Reset();
        Preview.Reset();
    }

    void FDrawingMode::Exit()
    {
        bSampling = false;
        RightClickCancelViewport = nullptr;
        Cancel();
        FEdMode::Exit();
    }

    bool FDrawingMode::CanDraw(const FEditorViewportClient& Client) const
    {
        const UWorld* World = EditorWorld();
        return World && Client.IsLevelEditorClient() && Client.GetWorld() == World;
    }

    void FDrawingMode::EraseAll()
    {
        if (const UWorld* World = EditorWorld())
        {
            Guides.RemoveAll([World](const FGuide& Guide)
            {
                return !Guide.World.IsValid() || (Guide.World.Get() == World && Guide.CanEditBy(LocalGuideOwner));
            });
            Selected = INDEX_NONE;
            GEditor->RedrawLevelEditingViewports();
        }
    }

    bool FDrawingMode::HasSelection() const
    {
        const UWorld* World = EditorWorld();
        return World && Guides.IsValidIndex(Selected) && Guides[Selected].World.Get() == World && Guides[Selected].CanEditBy(LocalGuideOwner);
    }

    void FDrawingMode::DeleteSelected()
    {
        if (!HasSelection())
            return;
        Guides.RemoveAt(Selected);
        Selected = INDEX_NONE;
        GEditor->RedrawLevelEditingViewports();
    }

    bool FDrawingMode::InputKey(FEditorViewportClient* Client, FViewport* Viewport, FKey Key, EInputEvent Event)
    {
        const bool bPressed = Event == IE_Pressed || Event == IE_DoubleClick;
        if (Key == EKeys::RightMouseButton)
        {
            if (Event == IE_Released && RightClickCancelViewport && RightClickCancelViewport == Viewport)
            {
                // A cancelled placement should not open the viewport context menu on release.
                RightClickCancelViewport = nullptr;
                return true;
            }
            if (bPressed)
                RightClickCancelViewport = nullptr;
        }
        if (!CanDraw(*Client) || (!bToolsOpen && !bSampling))
            return false;
        if (InputViewport && InputWorld.Get() != Client->GetWorld())
            Cancel();
        const bool bRightClickCancel = bPressed && Key == EKeys::RightMouseButton && InputViewport && InputViewport == Viewport;
        const bool bEscapeCancel = Event == IE_Pressed && Key == EKeys::Escape && (InputViewport || bSampling);
        if (bRightClickCancel || bEscapeCancel)
        {
            if (bRightClickCancel)
                RightClickCancelViewport = Viewport;
            bSampling = false;
            Cancel();
            Viewport->Invalidate();
            return true;
        }
        if (Event == IE_Pressed && Key == EKeys::Enter && Tool == EGuideTool::Spline && InputViewport == Viewport)
        {
            Finish(false);
            Viewport->Invalidate();
            return true;
        }
        if (Tool == EGuideTool::EraseBrush && !bSampling && !Client->IsAltPressed() &&
            !Viewport->KeyState(EKeys::RightMouseButton) && !Viewport->KeyState(EKeys::MiddleMouseButton) &&
            (Key == EKeys::MouseScrollUp || Key == EKeys::MouseScrollDown))
        {
            if (bPressed)
            {
                BrushRadius = FMath::Clamp(BrushRadius + (Key == EKeys::MouseScrollUp ? 4 : -4), 5.0, 160.0);
                Viewport->Invalidate();
            }
            return true;
        }
        if (Key != EKeys::LeftMouseButton || (InputViewport && InputViewport != Viewport))
            return false;
        if (Client->IsAltPressed() || Viewport->KeyState(EKeys::RightMouseButton) || Viewport->KeyState(EKeys::MiddleMouseButton))
        {
            if (Event == IE_Released && InputViewport == Viewport && Tool != EGuideTool::Spline)
                Cancel();
            return false;
        }
        if (bSampling && bPressed)
        {
            const FViewportCursorLocation Cursor = Client->GetCursorWorldLocationFromMousePos();
            FHitResult Hit;
            const int32 ObjectTypes = Settings().HeightMask & FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects).GetQueryBitfield();
            const FCollisionObjectQueryParams Query(ObjectTypes);
            FText Result = NSLOCTEXT("CodeTogether", "HeightMiss", "No matching surface on the selected object channels.");
            if (Query.IsValid() && Client->GetWorld()->LineTraceSingleByObjectType(Hit, Cursor.GetOrigin(), Cursor.GetOrigin() + Cursor.GetDirection() * HALF_WORLD_MAX, Query))
            {
                Settings().Height = Hit.ImpactPoint.Z / CmPerMeter;
                Settings().Save();
                bSampling = false;
                Result = FText::Format(NSLOCTEXT("CodeTogether", "HeightHit", "Drawing height: {0} m"), FText::AsNumber(Settings().Height));
            }
            FNotificationInfo Notification(Result);
            Notification.ExpireDuration = 2.f;
            FSlateNotificationManager::Get().AddNotification(Notification);
            return true;
        }
        if (Tool == EGuideTool::EraseBrush && (bPressed || (Event == IE_Released && InputViewport == Viewport)))
        {
            const FVector2D Position(Viewport->GetMouseX(), Viewport->GetMouseY());
            if (bPressed)
            {
                InputWorld = Client->GetWorld();
                InputViewport = Viewport;
                PreviousErasePosition = Position;
            }
            EraseTo(*Client, *Viewport, Position);
            if (Event == IE_Released)
                Cancel();
            Viewport->Invalidate();
            return true;
        }
        if (Tool == EGuideTool::Select && bPressed)
        {
            Selected = FindGuide(*Client, *Viewport);
            Viewport->Invalidate();
            return Selected != INDEX_NONE;
        }
        if (Tool == EGuideTool::Select || bSampling)
            return false;
        if (Tool == EGuideTool::Spline && bPressed && Event == IE_DoubleClick && Points.Num() >= 2)
        {
            Finish(false);
            Viewport->Invalidate();
            return true;
        }
        if (bPressed)
        {
            if (Points.IsEmpty())
            {
                const FSettings& State = Settings();
                StrokePlane = State.Plane;
                bFollowSurfaces = State.bFollowSurfaces;
                SurfaceMask = State.HeightMask;
                if (!CaptureView(*Client, *Viewport))
                    return false;
                StrokeHeight = State.Height * CmPerMeter;
                StrokeSnap = Tool == EGuideTool::Pencil && !State.bPencilSnap ? 0 : State.Snap * CmPerMeter;
            }
            const FViewportCursorLocation Cursor = Client->GetCursorWorldLocationFromMousePos();
            FVector2D Point;
            if (ProjectCursor(Cursor.GetOrigin(), Cursor.GetDirection(), Point))
            {
                InputWorld = Client->GetWorld();
                InputViewport = Viewport;
                AddPoint(Points, Point, 0);
                RefreshPreview(false);
                Viewport->Invalidate();
            }
            return true;
        }
        if (Event == IE_Released && InputViewport == Viewport && Tool != EGuideTool::Spline)
        {
            UpdatePoint(*Client, *Viewport, true);
            return true;
        }
        return false;
    }

    bool FDrawingMode::MouseMove(FEditorViewportClient* Client, FViewport* Viewport, int32 X, int32 Y)
    {
        if (bToolsOpen && Tool == EGuideTool::EraseBrush && !bSampling && CanDraw(*Client))
        {
            if (InputViewport == Viewport && InputWorld.Get() == Client->GetWorld() && Viewport->KeyState(EKeys::LeftMouseButton) &&
                !Client->IsAltPressed() && !Viewport->KeyState(EKeys::RightMouseButton) && !Viewport->KeyState(EKeys::MiddleMouseButton))
                EraseTo(*Client, *Viewport, FVector2D(X, Y));
            Viewport->Invalidate();
            return InputViewport == Viewport;
        }
        if (InputViewport != Viewport || !CanDraw(*Client))
            return false;
        if (InputWorld.Get() != Client->GetWorld())
        {
            Cancel();
            return false;
        }
        if (Client->IsAltPressed() || (Tool != EGuideTool::Spline && !Viewport->KeyState(EKeys::LeftMouseButton)))
            return false;
        return UpdatePoint(*Client, *Viewport, false);
    }

    bool FDrawingMode::CapturedMouseMove(FEditorViewportClient* Client, FViewport* Viewport, int32 X, int32 Y)
    {
        return MouseMove(Client, Viewport, X, Y);
    }

    void FDrawingMode::EraseTo(FEditorViewportClient& Client, FViewport& Viewport, const FVector2D& Position)
    {
        FSceneViewFamilyContext Family(FSceneViewFamily::ConstructionValues(&Viewport, Client.GetScene(), Client.EngineShowFlags));
        const FSceneView* View = Client.CalcSceneView(&Family);
        if (!View)
            return;

        const auto Project = [View](const FVector& Point)
        {
            const FVector4 Clip = View->WorldToScreen(Point);
            FVector2D Pixel;
            if (Clip.W <= 0 || !View->ScreenToPixel(Clip, Pixel))
                return FVector::ZeroVector;
            return FVector(Pixel.X, Pixel.Y, Clip.W);
        };

        const int32 Steps = FMath::Max(1, FMath::CeilToInt(FVector2D::Distance(PreviousErasePosition, Position) / (BrushRadius * 0.5)));
        bool bChanged = false;
        for (int32 Step = 1; Step <= Steps; ++Step)
        {
            const FVector2D Center = FMath::Lerp(PreviousErasePosition, Position, double(Step) / Steps);
            for (int32 Index = Guides.Num() - 1; Index >= 0; --Index)
            {
                const FGuide& Guide = Guides[Index];
                if (Guide.World.Get() != Client.GetWorld() || !Guide.CanEditBy(LocalGuideOwner) ||
                    !ClipGuideWithBrush(Guide.Path, Center, BrushRadius, Project, ErasePieces))
                    continue;

                const FString OwnerId = Guide.OwnerId;
                Guides.RemoveAt(Index);
                for (int32 Piece = 0; Piece < ErasePieces.Num(); ++Piece)
                    Guides.Insert(FGuide{ Client.GetWorld(), MoveTemp(ErasePieces[Piece]), OwnerId }, Index + Piece);
                bChanged = true;
            }
        }
        PreviousErasePosition = Position;
        if (bChanged)
        {
            Selected = INDEX_NONE;
            GEditor->RedrawLevelEditingViewports();
        }
    }

    void FDrawingMode::DrawHUD(FEditorViewportClient* Client, FViewport* Viewport, const FSceneView* View, FCanvas* Canvas)
    {
        FEdMode::DrawHUD(Client, Viewport, View, Canvas);
        if (!bToolsOpen || bSampling || Tool != EGuideTool::EraseBrush || !CanDraw(*Client) || Client->IsAltPressed() ||
            Viewport->KeyState(EKeys::RightMouseButton) || Viewport->KeyState(EKeys::MiddleMouseButton))
            return;

        const FVector2D Center(Viewport->GetMouseX(), Viewport->GetMouseY());
        if (Center.X < 0 || Center.Y < 0 || Center.X >= Viewport->GetSizeXY().X || Center.Y >= Viewport->GetSizeXY().Y)
            return;

        constexpr int32 Segments = 48;
        FVector2D Previous = Center + FVector2D(BrushRadius, 0);
        for (int32 Index = 1; Index <= Segments; ++Index)
        {
            const double Angle = Index * (2 * UE_DOUBLE_PI / Segments);
            const FVector2D Next = Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * BrushRadius;
            FCanvasLineItem Line(Previous, Next);
            Line.LineThickness = 3;
            Line.SetColor(FLinearColor::Black);
            Canvas->DrawItem(Line);
            Line.LineThickness = 1.25f;
            Line.SetColor(FLinearColor::White);
            Canvas->DrawItem(Line);
            Previous = Next;
        }
    }

    bool FDrawingMode::UpdatePoint(FEditorViewportClient& Client, FViewport& Viewport, bool bFinish)
    {
        const FViewportCursorLocation Cursor = Client.GetCursorWorldLocationFromMousePos();
        FVector2D Point;
        if (!ProjectCursor(Cursor.GetOrigin(), Cursor.GetDirection(), Point))
        {
            if (bFinish)
                Cancel();
            Viewport.Invalidate();
            return true;
        }
        const bool bConstrain = Client.IsShiftPressed();
        if (Tool == EGuideTool::Spline)
        {
            const bool bAdded = AddPoint(Points, Point, 0);
            RefreshPreview(false);
            if (bAdded)
                Points.Pop(EAllowShrinking::No);
        }
        else
        {
            if (Tool == EGuideTool::Pencil || Points.Num() == 1)
                AddPoint(Points, Point, Tool == EGuideTool::Pencil ? Settings().MinSegment * CmPerMeter : 0);
            else
                Points.Last() = Point;
            if (bFinish)
                Finish(bConstrain);
            else
                RefreshPreview(bConstrain);
        }
        Viewport.Invalidate();
        return true;
    }

    bool FDrawingMode::CaptureView(FEditorViewportClient& Client, FViewport& Viewport)
    {
        FSceneViewFamilyContext Family(FSceneViewFamily::ConstructionValues(&Viewport, Client.GetScene(), Client.EngineShowFlags));
        const FSceneView* View = Client.CalcSceneView(&Family);
        if (!View)
            return false;

        const FMatrix& CameraToWorld = View->ViewMatrices.GetInvViewMatrix();
        CameraRight = CameraToWorld.GetUnitAxis(EAxis::X);
        CameraUp = CameraToWorld.GetUnitAxis(EAxis::Y);
        CameraForward = CameraToWorld.GetUnitAxis(EAxis::Z);
        bOrthographic = !View->IsPerspectiveProjection();
        const FViewportCursorLocation Cursor = Client.GetCursorWorldLocationFromMousePos();
        CameraPosition = bOrthographic ? Cursor.GetOrigin() : View->ViewMatrices.GetViewOrigin();
        const double Depth = FVector::DotProduct(Client.GetLookAtLocation() - CameraPosition, CameraForward);
        CameraOrigin = CameraPosition + CameraForward * (Depth > 1 ? Depth : 1000);
        return true;
    }

    bool FDrawingMode::ProjectCursor(const FVector& Origin, const FVector& Direction, FVector2D& Point) const
    {
        return StrokePlane == EGuidePlane::Camera
            ? ProjectOnGuidePlane(Origin, Direction, CameraOrigin, CameraRight, CameraUp, StrokeSnap, Point)
            : ProjectGuidePoint(Origin, Direction, StrokePlane, StrokeHeight, StrokeSnap, Point);
    }

    FVector FDrawingMode::ProjectSurface(const FVector2D& Point, UWorld* World) const
    {
        const FVector Fallback = StrokePlane == EGuidePlane::Camera
            ? CameraOrigin + CameraRight * Point.X + CameraUp * Point.Y
            : GuideWorldPoint(Point, StrokePlane, StrokeHeight);
        if (!bFollowSurfaces || !World)
            return Fallback;

        const FVector FromCamera = Fallback - CameraPosition;
        const double Depth = FVector::DotProduct(FromCamera, CameraForward);
        if (Depth <= 0)
            return Fallback;

        const FVector Origin = bOrthographic ? Fallback - CameraForward * Depth : CameraPosition;
        const FVector Direction = bOrthographic ? CameraForward : FromCamera.GetSafeNormal();
        const int32 ObjectTypes = SurfaceMask & FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects).GetQueryBitfield();
        const FCollisionObjectQueryParams Query(ObjectTypes);
        FHitResult Hit;
        return Query.IsValid() && World->LineTraceSingleByObjectType(Hit, Origin, Origin + Direction * HALF_WORLD_MAX, Query) ? Hit.ImpactPoint : Fallback;
    }

    void FDrawingMode::RefreshPreview(bool bConstrain)
    {
        BuildGuidePath(Tool, Points, bConstrain, Settings().Smoothing, Path);
        Preview.Reset();
        if (Path.IsEmpty())
            return;

        UWorld* World = InputWorld.Get();
        Preview.Add(ProjectSurface(Path[0], World));
        for (int32 Index = 1; Index < Path.Num(); ++Index)
        {
            const FVector2D Start = Path[Index - 1];
            const FVector2D End = Path[Index];
            const int32 Steps = bFollowSurfaces ? FMath::Clamp(FMath::CeilToInt(FVector2D::Distance(Start, End) / 25.0), 1, 128) : 1;
            for (int32 Step = 1; Step <= Steps; ++Step)
                Preview.Add(ProjectSurface(FMath::Lerp(Start, End, double(Step) / Steps), World));
        }
    }

    void FDrawingMode::Finish(bool bConstrain)
    {
        RefreshPreview(bConstrain);
        if (Preview.Num() >= 2 && (Preview.Num() > 2 || !Preview[0].Equals(Preview[1], 0.1)))
        {
            Guides.RemoveAll([](const FGuide& Guide) { return !Guide.World.IsValid(); });
            Selected = Guides.Add({ InputWorld, Preview, LocalGuideOwner });
        }
        Cancel();
        GEditor->RedrawLevelEditingViewports();
    }

    int32 FDrawingMode::FindGuide(FEditorViewportClient& Client, FViewport& Viewport) const
    {
        FSceneViewFamilyContext Family(FSceneViewFamily::ConstructionValues(&Viewport, Client.GetScene(), Client.EngineShowFlags));
        const FSceneView* View = Client.CalcSceneView(&Family);
        if (!View)
            return INDEX_NONE;
        const FVector2D Cursor(Viewport.GetMouseX(), Viewport.GetMouseY());
        double Nearest = FMath::Square(9.0);
        int32 Found = INDEX_NONE;
        for (int32 Index = 0; Index < Guides.Num(); ++Index)
        {
            const FGuide& Guide = Guides[Index];
            if (Guide.World.Get() != Client.GetWorld())
                continue;
            for (int32 Point = 1; Point < Guide.Path.Num(); ++Point)
            {
                FVector2D A, B;
                if (!View->WorldToPixel(Guide.Path[Point - 1], A) || !View->WorldToPixel(Guide.Path[Point], B))
                    continue;
                const FVector2D Delta = B - A;
                const double Length = Delta.SizeSquared();
                const double Alpha = Length > UE_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(Cursor - A, Delta) / Length, 0.0, 1.0) : 0;
                const double Distance = FVector2D::DistSquared(Cursor, A + Delta * Alpha);
                if (Distance < Nearest)
                {
                    Nearest = Distance;
                    Found = Index;
                }
            }
        }
        return Found;
    }

    void FDrawingMode::Tick(FEditorViewportClient* Client, float DeltaTime)
    {
        FEdMode::Tick(Client, DeltaTime);
        const double Now = FPlatformTime::Seconds();
        if (Now < NextColorRefresh)
            return;

        NextColorRefresh = Now + 1;
        FProfile Profile;
        Profile.Load();
        const FLinearColor Latest = FLinearColor::FromSRGBColor(GetPalette()[Profile.FavoriteColor].Color);
        if (GuideColor != Latest)
        {
            GuideColor = Latest;
            GEditor->RedrawLevelEditingViewports();
        }
    }

    void FDrawingMode::Render(const FSceneView*, FViewport* Viewport, FPrimitiveDrawInterface* PDI)
    {
        UWorld* World = EditorWorld();
        if (!World)
            return;
        const float Width = Settings().Width;
        const auto DrawPath = [PDI, this](const TArray<FVector>& PointsToDraw, float Thickness)
        {
            for (int32 Index = 1; Index < PointsToDraw.Num(); ++Index)
                PDI->DrawLine(PointsToDraw[Index - 1], PointsToDraw[Index], GuideColor, SDPG_Foreground, Thickness, 0, true);
        };
        for (int32 Index = 0; Index < Guides.Num(); ++Index)
        {
            if (Guides[Index].World.Get() == World)
                DrawPath(Guides[Index].Path, Index == Selected ? Width + 1 : Width);
        }
        if (InputViewport == Viewport && InputWorld.Get() == World)
            DrawPath(Preview, Width);
    }

    TSharedRef<SWidget> MakeDrawingToolbar()
    {
        const auto IsOpen = [] { const FDrawingMode* Mode = FDrawingMode::Get(); return Mode && Mode->AreToolsOpen(); };
        TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox);
        Buttons->AddSlot().AutoWidth()
        [
            SNew(SButton).Text_Lambda([IsOpen] { return FText::FromString(IsOpen() ? TEXT("Close") : TEXT("Drawing Tools")); })
            .OnClicked_Lambda([IsOpen]
            {
                const bool bOpen = IsOpen();
                if (FDrawingMode* Mode = FDrawingMode::Get(true))
                    Mode->SetToolsOpen(!bOpen);
                return FReply::Handled();
            })
        ];
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(ToolNames); ++Index)
        {
            const EGuideTool Tool = static_cast<EGuideTool>(Index);
            Buttons->AddSlot().AutoWidth()
            [
                SNew(SButton).Text(FText::FromString(ToolNames[Index]))
                .Visibility_Lambda([IsOpen] { return IsOpen() ? EVisibility::Visible : EVisibility::Collapsed; })
                .IsEnabled_Lambda([Tool] { const FDrawingMode* Mode = FDrawingMode::Get(); return Mode && Mode->GetTool() != Tool; })
                .OnClicked_Lambda([Tool]
                {
                    if (FDrawingMode* Mode = FDrawingMode::Get())
                        Mode->SetTool(Tool);
                    return FReply::Handled();
                })
            ];
        }
        Buttons->AddSlot().AutoWidth()
        [
            SNew(SButton).Text(NSLOCTEXT("CodeTogether", "DeleteSelected", "Delete Selected"))
            .Visibility_Lambda([IsOpen] { return IsOpen() ? EVisibility::Visible : EVisibility::Collapsed; })
            .IsEnabled_Lambda([] { const FDrawingMode* Mode = FDrawingMode::Get(); return Mode && Mode->HasSelection(); })
            .OnClicked_Lambda([]
            {
                if (FDrawingMode* Mode = FDrawingMode::Get())
                    Mode->DeleteSelected();
                return FReply::Handled();
            })
        ];
        return SNew(SBorder).Padding(2).Visibility_Lambda([] { return EditorWorld() ? EVisibility::Visible : EVisibility::Collapsed; })[Buttons];
    }
}

void BuildCodeTogetherDrawingSettings(SVerticalBox& Panel)
{
    using namespace CodeTogether;
    const auto AddNumber = [&Panel](const TCHAR* Label, double FSettings::*Member, double Min, double Max)
    {
        Panel.AddSlot().AutoHeight().Padding(0, 2)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(Label))]
            + SHorizontalBox::Slot().FillWidth(1)
            [
                SNew(SNumericEntryBox<double>).AllowSpin(false).MinValue(Min).MaxValue(Max)
                .Value_Lambda([Member] { return TOptional<double>(Settings().*Member); })
                .OnValueCommitted_Lambda([Member](double Value, ETextCommit::Type) { Settings().*Member = Value; Settings().Save(); })
            ]
        ];
    };
    Panel.AddSlot().AutoHeight().Padding(0, 2)
    [
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Text(NSLOCTEXT("CodeTogether", "PlaneLabel", "Plane"))]
        + SHorizontalBox::Slot().FillWidth(1)
        [
            SNew(SButton)
            .Text_Lambda([] { return FText::FromString(Settings().Plane == EGuidePlane::Camera ? TEXT("Camera") : (Settings().Plane == EGuidePlane::Ground ? TEXT("Ground (XY)") : TEXT("Level (XZ)"))); })
            .OnClicked_Lambda([]
            {
                Settings().Plane = static_cast<EGuidePlane>((static_cast<int32>(Settings().Plane) + 1) % 3);
                Settings().Save();
                return FReply::Handled();
            })
        ]
    ];
    AddNumber(TEXT("Fixed Height (m)"), &FSettings::Height, -HALF_WORLD_MAX / CmPerMeter, HALF_WORLD_MAX / CmPerMeter);
    Panel.AddSlot().AutoHeight().Padding(0, 4)
    [
        SNew(SCheckBox).IsChecked_Lambda([] { return Settings().bFollowSurfaces ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
        .OnCheckStateChanged_Lambda([](ECheckBoxState State) { Settings().bFollowSurfaces = State == ECheckBoxState::Checked; Settings().Save(); })
        [SNew(STextBlock).Text(NSLOCTEXT("CodeTogether", "FollowSurfaces", "Follow Surfaces"))]
    ];
    Panel.AddSlot().AutoHeight().Padding(0, 2)
    [
        SNew(SComboButton).ButtonContent()
        [
            SNew(STextBlock).Text(NSLOCTEXT("CodeTogether", "HeightMask", "Height Object Channels"))
        ]
        .OnGetMenuContent_Lambda([]
        {
            TSharedRef<SScrollBox> Channels = SNew(SScrollBox);
            for (int32 Index = 0; Index < ECC_MAX; ++Index)
            {
                const ECollisionChannel Channel = static_cast<ECollisionChannel>(Index);
                if (!FCollisionObjectQueryParams::IsValidObjectQuery(Channel))
                    continue;
                const int32 Bit = ECC_TO_BITFIELD(Channel);
                Channels->AddSlot().Padding(4, 2)
                [
                    SNew(SCheckBox).IsChecked_Lambda([Bit] { return (Settings().HeightMask & Bit) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                    .OnCheckStateChanged_Lambda([Bit](ECheckBoxState State)
                    {
                        if (State == ECheckBoxState::Checked)
                            Settings().HeightMask |= Bit;
                        else
                            Settings().HeightMask &= ~Bit;
                        Settings().Save();
                    })
                    [SNew(STextBlock).Text(FText::FromName(UCollisionProfile::Get()->ReturnChannelNameFromContainerIndex(Index)))]
                ];
            }
            return SNew(SBox).MaxDesiredHeight(260)[Channels];
        })
    ];
    AddNumber(TEXT("Snap (m)"), &FSettings::Snap, 0, HALF_WORLD_MAX / CmPerMeter);
    AddNumber(TEXT("Line Width"), &FSettings::Width, 1, 8);
    Panel.AddSlot().AutoHeight().Padding(0, 4)
    [
        SNew(SButton).Text(NSLOCTEXT("CodeTogether", "SampleHeight", "Sample Height"))
        .IsEnabled_Lambda([] { return EditorWorld() && Settings().Plane == EGuidePlane::Ground; })
        .OnClicked_Lambda([]
        {
            if (FDrawingMode* Mode = FDrawingMode::Get(true))
                Mode->BeginSampling();
            FNotificationInfo Notification(NSLOCTEXT("CodeTogether", "SampleHeightPrompt", "Click a surface in the Level Viewport. Press Escape to cancel."));
            Notification.ExpireDuration = 3.f;
            FSlateNotificationManager::Get().AddNotification(Notification);
            return FReply::Handled();
        })
    ];
    Panel.AddSlot().AutoHeight().Padding(0, 6, 0, 2)[SNew(STextBlock).Text(NSLOCTEXT("CodeTogether", "Pencil", "Pencil"))];
    AddNumber(TEXT("Minimum Segment Length (m)"), &FSettings::MinSegment, 0.001, HALF_WORLD_MAX / CmPerMeter);
    AddNumber(TEXT("Smoothing"), &FSettings::Smoothing, 0, 1);
    Panel.AddSlot().AutoHeight().Padding(0, 4)
    [
        SNew(SCheckBox).IsChecked_Lambda([] { return Settings().bPencilSnap ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
        .OnCheckStateChanged_Lambda([](ECheckBoxState State) { Settings().bPencilSnap = State == ECheckBoxState::Checked; Settings().Save(); })
        [SNew(STextBlock).Text(NSLOCTEXT("CodeTogether", "SnapToGrid", "Snap to Grid"))]
    ];
    Panel.AddSlot().AutoHeight().Padding(0, 6, 0, 0)
    [
        SNew(SButton).Text(NSLOCTEXT("CodeTogether", "EraseAll", "Erase All My Guides"))
        .IsEnabled_Lambda([] { return EditorWorld() != nullptr; })
        .OnClicked_Lambda([]
        {
            if (FMessageDialog::Open(EAppMsgType::YesNo, NSLOCTEXT("CodeTogether", "ConfirmErase", "Erase your guides in the active level?")) == EAppReturnType::Yes)
            {
                if (FDrawingMode* Mode = FDrawingMode::Get(true))
                    Mode->EraseAll();
            }
            return FReply::Handled();
        })
    ];
}

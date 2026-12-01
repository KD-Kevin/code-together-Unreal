#pragma once

#include "CoreMinimal.h"
#include "EdMode.h"

class SVerticalBox;
class FJsonObject;

namespace CodeTogether
{
    enum class EGuideTool : uint8 { Select, Line, Pencil, Spline, Oval, Rectangle, EraseBrush };
    enum class EGuidePlane : uint8 { Ground, Vertical, Camera };

    bool ProjectGuidePoint(const FVector& Origin, const FVector& Direction, EGuidePlane Plane, double Height, double Snap, FVector2D& Point);
    bool ProjectOnGuidePlane(const FVector& RayOrigin, const FVector& Direction, const FVector& PlaneOrigin, const FVector& Right, const FVector& Up, double Snap, FVector2D& Point);
    FVector GuideWorldPoint(const FVector2D& Point, EGuidePlane Plane, double Height);
    bool ClipGuideWithBrush(TConstArrayView<FVector> Path, const FVector2D& Center, double Radius,
        TFunctionRef<FVector(const FVector&)> Project, TArray<TArray<FVector>>& Remaining);
    void BuildGuidePath(EGuideTool Tool, TConstArrayView<FVector2D> Points, bool bConstrain, double Smoothing, TArray<FVector2D>& Path);

    struct FGuide
    {
        TWeakObjectPtr<UWorld> World;
        TArray<FVector> Path;
        FString OwnerId;
        FGuid Id = FGuid::NewGuid();
        FString Scene;
        FString Session;
        int32 Author = 0;
        FLinearColor Color = FLinearColor::White;

        bool CanEditBy(const TCHAR* Owner) const { return !OwnerId.IsEmpty() && OwnerId.Equals(Owner, ESearchCase::CaseSensitive); }
    };

    extern const TCHAR SceneGuideType[];
    void UpdateSceneGuideSubscription();
    void ReceiveSceneGuide(const FJsonObject& Data);
    void TickContextPings();
    void ShowIncomingContextPing(const FVector& Position, const FString& Color);

    struct FGuideDelta
    {
        TArray<FGuide> Added;
        TArray<FGuide> Removed;

        void TrackRemoval(FGuide&& Guide);
        void Replay(TArray<FGuide>& Guides, bool bRedo) const;
    };

    class FDrawingMode : public FEdMode
    {
    public:
        static const FEditorModeID Id;
        static FDrawingMode* Get(bool bActivate = false);

        bool InputKey(FEditorViewportClient* Client, FViewport* Viewport, FKey Key, EInputEvent Event) override;
        bool MouseMove(FEditorViewportClient* Client, FViewport* Viewport, int32 X, int32 Y) override;
        bool CapturedMouseMove(FEditorViewportClient* Client, FViewport* Viewport, int32 X, int32 Y) override;
        bool IsCompatibleWith(FEditorModeID Other) const override { return true; }
        void Tick(FEditorViewportClient* Client, float DeltaTime) override;
        void Render(const FSceneView* View, FViewport* Viewport, FPrimitiveDrawInterface* PDI) override;
        void DrawHUD(FEditorViewportClient* Client, FViewport* Viewport, const FSceneView* View, FCanvas* Canvas) override;
        void Exit() override;

        void SetTool(EGuideTool Next);
        void Cancel();
        void EraseAll();
        void DeleteSelected();
        bool HasSelection() const;
        void ClearSelection() { Selected = INDEX_NONE; }
        void BeginSampling();
        EGuideTool GetTool() const { return Tool; }
        bool AreToolsOpen() const { return bToolsOpen; }
        void SetToolsOpen(bool bOpen);

    private:
        void EraseTo(FEditorViewportClient& Client, FViewport& Viewport, const FVector2D& Position);
        void RefreshPreview(bool bConstrain);
        bool CaptureView(FEditorViewportClient& Client, FViewport& Viewport);
        bool ProjectCursor(const FVector& Origin, const FVector& Direction, FVector2D& Point) const;
        FVector ProjectSurface(const FVector2D& Point, UWorld* World) const;
        void Finish(bool bConstrain);
        int32 FindGuide(FEditorViewportClient& Client, FViewport& Viewport) const;
        bool UpdatePoint(FEditorViewportClient& Client, FViewport& Viewport, bool bFinish);
        bool CanDraw(const FEditorViewportClient& Client) const;

        EGuideTool Tool = EGuideTool::Select;
        TWeakObjectPtr<UWorld> InputWorld;
        FViewport* InputViewport = nullptr;
        FViewport* RightClickCancelViewport = nullptr;
        FViewport* PingViewport = nullptr;
        FVector2D PingPressPosition = FVector2D::ZeroVector;
        FVector PingPressViewLocation = FVector::ZeroVector;
        FRotator PingPressViewRotation = FRotator::ZeroRotator;
        TArray<FVector2D> Points;
        TArray<FVector2D> Path;
        TArray<FVector> Preview;
        EGuidePlane StrokePlane = EGuidePlane::Camera;
        FVector CameraOrigin = FVector::ZeroVector;
        FVector CameraPosition = FVector::ZeroVector;
        FVector CameraRight = FVector::ZeroVector;
        FVector CameraUp = FVector::ZeroVector;
        FVector CameraForward = FVector::ZeroVector;
        bool bOrthographic = false;
        bool bFollowSurfaces = true;
        int32 SurfaceMask = -1;
        double NextPresentationRefresh = 0;
        double CachedGuideWidth = 2;
        FLinearColor GuideColor = FLinearColor::White;
        double StrokeHeight = 0;
        double StrokeSnap = 0;
        double BrushRadius = 20;
        FVector2D PreviousErasePosition = FVector2D::ZeroVector;
        TArray<TArray<FVector>> ErasePieces;
        FGuideDelta EraseDelta;
        int32 Selected = INDEX_NONE;
        bool bSampling = false;
        bool bToolsOpen = false;
        bool HandleContextPing(FEditorViewportClient& Client, FViewport& Viewport, FKey Key, EInputEvent Event);
    };

    TSharedRef<SWidget> MakeDrawingToolbar(TAttribute<float> AvailableWidth);
}

void BuildCodeTogetherDrawingSettings(SVerticalBox& Panel);

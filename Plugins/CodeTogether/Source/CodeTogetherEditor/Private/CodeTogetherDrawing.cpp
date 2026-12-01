#include "CodeTogetherDrawing.h"
#include "CodeTogetherPingNotices.h"
#include "CodeTogetherAudio.h"
#include "CodeTogetherPreferences.h"
#include "CodeTogetherProfile.h"
#include "CodeTogetherSession.h"
#include "CodeTogetherSceneSync.h"
#include "CodeTogetherScenePresence.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "EditorModeManager.h"
#include "EditorViewportClient.h"
#include "Engine/CollisionProfile.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Base64.h"
#include "Misc/Change.h"
#include "Misc/MessageDialog.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "ScopedTransaction.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace CodeTogether
{
    const TCHAR SceneGuideType[] = TEXT("code-together.unreal.scene-guide");
    void FGuideDelta::TrackRemoval(FGuide&& Guide)
    {
        const int32 Index = Added.IndexOfByPredicate([&Guide](const FGuide& Entry) { return Entry.Id == Guide.Id; });
        if (Index == INDEX_NONE)
            Removed.Add(MoveTemp(Guide));
        else
            Added.RemoveAtSwap(Index, EAllowShrinking::No);
    }

    void FGuideDelta::Replay(TArray<FGuide>& Guides, bool bRedo) const
    {
        const TArray<FGuide>& Remove = bRedo ? Removed : Added;
        const TArray<FGuide>& Restore = bRedo ? Added : Removed;
        for (int32 Index = 0; Index < Remove.Num(); ++Index)
            Guides.RemoveAll([&Remove, Index](const FGuide& Guide) { return Guide.Id == Remove[Index].Id && Guide.Session == Remove[Index].Session; });
        for (int32 Index = 0; Index < Restore.Num(); ++Index)
        {
            const FGuide& Candidate = Restore[Index];
            if (Candidate.World.IsValid() && !Guides.ContainsByPredicate([&Candidate](const FGuide& Guide)
                { return Guide.Id == Candidate.Id && Guide.Session == Candidate.Session; }))
                Guides.Add(Candidate);
        }
    }

    const FEditorModeID FDrawingMode::Id(TEXT("EM_CodeTogetherDrawing"));

    namespace
    {
        constexpr TCHAR Section[] = TEXT("BlueTeamGames.CodeTogether.Drawing");
        constexpr TCHAR LocalGuideOwner[] = TEXT("local");
        constexpr TCHAR PlaneKey[] = TEXT("code-together.drawing.placement-plane");
        constexpr TCHAR FollowKey[] = TEXT("code-together.drawing.follow-surfaces");
        constexpr TCHAR PencilSnapKey[] = TEXT("code-together.drawing.pencil-snap");
        constexpr double CmPerMeter = 100;
        const TCHAR* ToolNames[] = { TEXT("Select"), TEXT("Line"), TEXT("Pencil"), TEXT("Spline"), TEXT("Oval"), TEXT("Rectangle"), TEXT("Erase Brush") };
        TArray<FGuide> Guides;
        FString SubscribedScene;
        FString SubscribedSession;
        int32 SubscriptionGeneration = INDEX_NONE;
        TWeakObjectPtr<UWorld> SubscribedWorld;
        struct FContextPing
        {
            TWeakObjectPtr<UWorld> World;
            FVector Position;
            FLinearColor Color;
            double Expiration, Started;
            bool bShared;
        };
        TArray<FContextPing> ContextPings;
        FKey PingKey = EKeys::MiddleMouseButton;
        int32 PingModifier = 0;
        double PingDuration = 5.0;
        double PingSize = 1.0;
        bool bPingReducedMotion = false;

        bool ValidPingPosition(const FVector& Position)
        {
            return !Position.ContainsNaN() && Position.GetAbsMax() <= 1.e9;
        }

        void AddContextPing(UWorld* World, const FVector& Position, const FLinearColor& Color, bool bShared)
        {
            if (ContextPings.Num() == 32)
                ContextPings.RemoveAt(0, EAllowShrinking::No);
            const double Now = FPlatformTime::Seconds();
            ContextPings.Add({ World, Position, Color, Now + PingDuration, Now, bShared });
        PlayNotification(ENotificationSound::Ping);
            GEditor->RedrawLevelEditingViewports();
        }

        TSharedRef<FJsonObject> GuideMessage(const FString& Scene, const TCHAR* State)
        {
            auto Data = MakeShared<FJsonObject>();
            Data->SetStringField(TEXT("scene"), Scene);
            Data->SetStringField(TEXT("state"), State);
            return Data;
        }

        void PublishGuideDelta(const FGuideDelta& Delta, bool bRedo)
        {
            FSession& Session = FSession::Get();
            if (!Session.SupportsSceneGuides() || SubscribedScene.IsEmpty())
                return;
            const FString CurrentSession = Session.SessionId();
            const auto& Restore = bRedo ? Delta.Added : Delta.Removed;
            const auto& Remove = bRedo ? Delta.Removed : Delta.Added;
            FString Scene;
            TArray<TSharedPtr<FJsonValue>> Added, Removed;
            for (int32 Index = 0; Index < Restore.Num(); ++Index)
            {
                const FGuide& Guide = Restore[Index];
                if (Guide.Session != CurrentSession || Guide.Author != Session.UserId)
                    continue;
                Scene = Guide.Scene;
                auto Entry = MakeShared<FJsonObject>();
                Entry->SetStringField(TEXT("id"), Guide.Id.ToString(EGuidFormats::Digits).ToLower());
                TArray<float> Points;
                const int32 Count = FMath::Min(Guide.Path.Num(), 2048);
                Points.Reserve(Count * 3);
                for (int32 Point = 0; Point < Count; ++Point)
                {
                    const FVector& Position = Guide.Path[int32(int64(Point) * (Guide.Path.Num() - 1) / (Count - 1))];
                    Points.Add(static_cast<float>(Position.X));
                    Points.Add(static_cast<float>(Position.Y));
                    Points.Add(static_cast<float>(Position.Z));
                }
                Entry->SetStringField(TEXT("points"), FBase64::Encode(reinterpret_cast<const uint8*>(Points.GetData()), Points.Num() * sizeof(float)));
                Added.Add(MakeShared<FJsonValueObject>(Entry));
            }
            for (int32 Index = 0; Index < Remove.Num(); ++Index)
            {
                const FGuide& Guide = Remove[Index];
                if (Guide.Session != CurrentSession || Guide.Author != Session.UserId)
                    continue;
                Scene = Guide.Scene;
                Removed.Add(MakeShared<FJsonValueString>(Guide.Id.ToString(EGuidFormats::Digits).ToLower()));
            }
            if (Added.IsEmpty() && Removed.IsEmpty())
                return;
            auto Data = GuideMessage(Scene, TEXT("edit"));
            Data->SetArrayField(TEXT("added"), MoveTemp(Added));
            Data->SetArrayField(TEXT("removed"), MoveTemp(Removed));
            Session.Send(SceneGuideType, TEXT("server"), Data);
        }

        class FGuideChange : public FCommandChange
        {
        public:
            explicit FGuideChange(FGuideDelta&& InDelta) : Delta(MoveTemp(InDelta)) {}
            void Apply(UObject*) override { Replay(true); }
            void Revert(UObject*) override { Replay(false); }
            FString ToString() const override { return TEXT("Code Together scene guide change"); }

            SIZE_T GetSize() const override
            {
                SIZE_T Bytes = sizeof(*this) + Delta.Added.GetAllocatedSize() + Delta.Removed.GetAllocatedSize();
                for (int32 Index = 0; Index < Delta.Added.Num(); ++Index)
                    Bytes += Delta.Added[Index].Path.GetAllocatedSize() + Delta.Added[Index].OwnerId.GetAllocatedSize();
                for (int32 Index = 0; Index < Delta.Removed.Num(); ++Index)
                    Bytes += Delta.Removed[Index].Path.GetAllocatedSize() + Delta.Removed[Index].OwnerId.GetAllocatedSize();
                return Bytes;
            }

        private:
            void Replay(bool bRedo)
            {
                TArray<FGuide>& Restored = bRedo ? Delta.Added : Delta.Removed;
                for (int32 Index = 0; Index < Restored.Num(); ++Index)
                {
                    FGuide& Guide = Restored[Index];
                    if (!Guide.Session.IsEmpty() && Guide.Session == SubscribedSession && Guide.Scene == SubscribedScene)
                        Guide.World = SubscribedWorld;
                }
                Delta.Replay(Guides, bRedo);
                Guides.RemoveAll([](const FGuide& Guide)
                {
                    return !Guide.Session.IsEmpty() && (Guide.Session != SubscribedSession || Guide.Scene != SubscribedScene);
                });
                PublishGuideDelta(Delta, bRedo);
                if (FDrawingMode* Mode = FDrawingMode::Get())
                    Mode->ClearSelection();
                if (GEditor)
                    GEditor->RedrawLevelEditingViewports();
            }

            FGuideDelta Delta;
        };

        void RecordGuideChange(FGuideDelta&& Delta, const FText& Title)
        {
            if ((Delta.Added.IsEmpty() && Delta.Removed.IsEmpty()) || !GEditor || !GEditor->Trans)
                return;
            PublishGuideDelta(Delta, true);
            const FScopedTransaction Transaction(Title);
            if (GUndo)
                GUndo->StoreUndo(GetTransientPackage(), MakeUnique<FGuideChange>(MoveTemp(Delta)));
        }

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

            struct FNumber
            {
                const TCHAR* Key;
                const TCHAR* LegacyKey;
                double FSettings::*Member;
                double Min;
                double Max;
            };

            static TConstArrayView<FNumber> SharedNumbers()
            {
                static constexpr FNumber Numbers[] = {
                    { TEXT("code-together.drawing.snap-meters"), TEXT("Snap"), &FSettings::Snap, 0, HALF_WORLD_MAX / CmPerMeter },
                    { TEXT("code-together.drawing.line-width"), TEXT("Width"), &FSettings::Width, 1, 8 },
                    { TEXT("code-together.drawing.pencil-min-segment-meters"), TEXT("MinSegment"), &FSettings::MinSegment, 0.001, HALF_WORLD_MAX / CmPerMeter },
                    { TEXT("code-together.drawing.pencil-smoothing"), TEXT("Smoothing"), &FSettings::Smoothing, 0, 1 }
                };
                return Numbers;
            }

            void Load()
            {
                int32 SavedPlane = static_cast<int32>(EGuidePlane::Camera);
                const FSharedPreferences& Preferences = FSharedPreferences::Local();
                if (GConfig->GetInt(Section, TEXT("Plane"), SavedPlane, GEditorSettingsIni) && SavedPlane >= 0 && SavedPlane <= 2)
                    Preferences.WriteNumber(PlaneKey, SavedPlane, false);
                GConfig->GetDouble(Section, TEXT("Height"), Height, GEditorSettingsIni);
                GConfig->GetInt(Section, TEXT("HeightMask"), HeightMask, GEditorSettingsIni);
                if (GConfig->GetBool(Section, TEXT("PencilSnap"), bPencilSnap, GEditorSettingsIni))
                    Preferences.WriteBool(PencilSnapKey, bPencilSnap, false);
                if (GConfig->GetBool(Section, TEXT("FollowSurfaces"), bFollowSurfaces, GEditorSettingsIni))
                    Preferences.WriteBool(FollowKey, bFollowSurfaces, false);
                const TConstArrayView<FNumber> Numbers = SharedNumbers();
                for (int32 Index = 0; Index < Numbers.Num(); ++Index)
                {
                    const FNumber& Setting = Numbers[Index];
                    if (GConfig->GetDouble(Section, Setting.LegacyKey, this->*Setting.Member, GEditorSettingsIni))
                        Preferences.WriteNumber(Setting.Key, this->*Setting.Member, false);
                }
            }

            void Refresh()
            {
                const FSharedPreferences& Preferences = FSharedPreferences::Local();
                // Unreal's horizontal and vertical planes use its Z-up coordinates.
                const double SavedPlane = Preferences.ReadNumber(PlaneKey, static_cast<int32>(Plane));
                if (SavedPlane >= 0 && SavedPlane <= 2 && SavedPlane == FMath::FloorToDouble(SavedPlane))
                    Plane = static_cast<EGuidePlane>(static_cast<int32>(SavedPlane));
                bPencilSnap = Preferences.ReadBool(PencilSnapKey, bPencilSnap);
                bFollowSurfaces = Preferences.ReadBool(FollowKey, bFollowSurfaces);
                const TConstArrayView<FNumber> Numbers = SharedNumbers();
                for (int32 Index = 0; Index < Numbers.Num(); ++Index)
                {
                    const FNumber& Setting = Numbers[Index];
                    double& Current = this->*Setting.Member;
                    Current = FMath::Clamp(Preferences.ReadNumber(Setting.Key, Current), Setting.Min, Setting.Max);
                }
            }

            void SaveLocal() const
            {
                GConfig->SetDouble(Section, TEXT("Height"), Height, GEditorSettingsIni);
                GConfig->SetInt(Section, TEXT("HeightMask"), HeightMask, GEditorSettingsIni);
                GConfig->Flush(false, GEditorSettingsIni);
                GEditor->RedrawLevelEditingViewports();
            }

            void SaveNumber(double FSettings::*Member, double Value)
            {
                const TConstArrayView<FNumber> Numbers = SharedNumbers();
                for (int32 Index = 0; Index < Numbers.Num(); ++Index)
                {
                    const FNumber& Setting = Numbers[Index];
                    if (Setting.Member != Member)
                        continue;
                    if (FSharedPreferences::Local().WriteNumber(Setting.Key, Value))
                    {
                        this->*Member = Value;
                        GEditor->RedrawLevelEditingViewports();
                    }
                    return;
                }
                this->*Member = Value;
                SaveLocal();
            }
        };

        FSettings& Settings()
        {
            static FSettings State = [] { FSettings Loaded; Loaded.Load(); return Loaded; }();
            static double NextRefresh = 0;
            const double Now = FPlatformTime::Seconds();
            if (Now >= NextRefresh)
            {
                NextRefresh = Now + 1;
                State.Refresh();
            }
            return State;
        }

        UWorld* EditorWorld()
        {
            return GEditor && !GEditor->PlayWorld ? GEditor->GetEditorWorldContext().World() : nullptr;
        }

        FReply ConfirmEraseGuides()
        {
            if (FMessageDialog::Open(EAppMsgType::YesNo, NSLOCTEXT("CodeTogether", "ConfirmErase", "Erase your guides in the active level?")) == EAppReturnType::Yes)
            {
                if (FDrawingMode* Mode = FDrawingMode::Get(true))
                    Mode->EraseAll();
            }
            return FReply::Handled();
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

    void UpdateSceneGuideSubscription()
    {
        FSession& Session = FSession::Get();
        UWorld* World = EditorWorld();
        const UPackage* Package = World ? World->GetOutermost() : nullptr;
        const bool bSupported = Session.SupportsSceneGuides();
        const FGuid MapId = bSupported && Package && !Package->HasAnyPackageFlags(PKG_NewlyCreated) &&
            !Package->GetName().StartsWith(TEXT("/Temp/")) ? Package->GetPersistentGuid() : FGuid();
        const FString Scene = MapId.IsValid() ? TEXT("/Unreal/") + MapId.ToString(EGuidFormats::Digits).ToLower() : FString();
        const FString SessionId = Scene.IsEmpty() ? FString() : Session.SessionId();
        if (SubscribedScene == Scene && SubscribedSession == SessionId && SubscribedWorld.Get() == World &&
            SubscriptionGeneration == Session.JoinGeneration)
            return;
        if (FDrawingMode* Mode = FDrawingMode::Get())
        {
            Mode->Cancel();
            Mode->ClearSelection();
        }
        const int32 Cleared = Guides.RemoveAll([](const FGuide& Guide) { return !Guide.Session.IsEmpty(); });
        const int32 ClearedPings = ContextPings.RemoveAll([](const FContextPing& Ping) { return Ping.bShared; });
        const bool bNotify = bSupported && (!Scene.IsEmpty() || !SubscribedScene.IsEmpty());
        SubscribedScene = Scene;
        SubscribedSession = SessionId;
        SubscribedWorld = World;
        ResetSceneSync(Scene, World);
        SetPresenceMap(Scene, World);
        SubscriptionGeneration = Session.JoinGeneration;
        if (bNotify)
        {
            Session.SceneActivity.Reset();
            ++Session.Revision;
            const auto Location = GuideMessage(Scene, TEXT("location"));
            if (!Scene.IsEmpty() && World)
                Location->SetStringField(TEXT("map"), World->GetName());
            Session.Send(SceneGuideType, TEXT("server"), Location);
        }
        if (!Scene.IsEmpty() && !FDrawingMode::Get())
            FDrawingMode::Get(true);
        if ((Cleared || ClearedPings) && GEditor)
            GEditor->RedrawLevelEditingViewports();
    }

    void ReceiveSceneGuide(const FJsonObject& Data)
    {
        FSession& Session = FSession::Get();
        FString Scene, State;
        if (!Session.SupportsSceneGuides() || !Data.TryGetStringField(TEXT("scene"), Scene) || Scene.IsEmpty() ||
            !Data.TryGetStringField(TEXT("state"), State))
            return;
        if (State == TEXT("rejected"))
        {
            Data.TryGetStringField(TEXT("reason"), Session.Error);
            if (Scene == SubscribedScene)
                SubscriptionGeneration = INDEX_NONE;
            return;
        }
        if (Scene != SubscribedScene || !SubscribedWorld.IsValid())
            return;
        if (State == TEXT("ping"))
        {
            FVector Position;
            FString Color;
            if (Data.TryGetNumberField(TEXT("x"), Position.X) && Data.TryGetNumberField(TEXT("y"), Position.Y) &&
                Data.TryGetNumberField(TEXT("z"), Position.Z) && ValidPingPosition(Position))
            {
                const bool bColor = Data.TryGetStringField(TEXT("color"), Color);
                AddContextPing(SubscribedWorld.Get(), Position, bColor ? FLinearColor::FromSRGBColor(FColor::FromHex(Color)) : FLinearColor::White, true);
                NoteIncomingPing(Data.GetIntegerField(TEXT("userId")), Position);
            }
            return;
        }
        if (State == TEXT("replay") || State == TEXT("more"))
        {
            Session.Send(SceneGuideType, TEXT("server"), GuideMessage(Scene, TEXT("next")));
            return;
        }
        const TArray<TSharedPtr<FJsonValue>>* Removed = nullptr;
        const TArray<TSharedPtr<FJsonValue>>* Added = nullptr;
        if (State != TEXT("edit") || !Data.TryGetArrayField(TEXT("removed"), Removed) || !Data.TryGetArrayField(TEXT("added"), Added))
            return;
        for (int32 Index = 0; Index < Removed->Num(); ++Index)
        {
            FGuid Id;
            if (FGuid::ParseExact((*Removed)[Index]->AsString(), EGuidFormats::Digits, Id))
                Guides.RemoveAll([&Id](const FGuide& Guide) { return Guide.Id == Id && Guide.Session == SubscribedSession; });
        }
        for (int32 Index = 0; Index < Added->Num(); ++Index)
        {
            const auto Entry = (*Added)[Index]->AsObject();
            FString Id, Encoded, Color;
            int32 User = 0;
            FGuide Guide;
            TArray<uint8> Bytes;
            if (!Entry || !Entry->TryGetStringField(TEXT("id"), Id) || !FGuid::ParseExact(Id, EGuidFormats::Digits, Guide.Id) ||
                !Entry->TryGetNumberField(TEXT("userId"), User) || !Entry->TryGetStringField(TEXT("points"), Encoded) ||
                Encoded.Len() > 32768 || !FBase64::Decode(Encoded, Bytes) || Bytes.Num() < 24 || Bytes.Num() % 12)
                continue;
            Guide.World = SubscribedWorld;
            Guide.Scene = Scene;
            Guide.Session = SubscribedSession;
            Guide.Author = User;
            if (User == Session.UserId)
                Guide.OwnerId = LocalGuideOwner;
            if (Entry->TryGetStringField(TEXT("color"), Color))
                Guide.Color = FLinearColor::FromSRGBColor(FColor::FromHex(Color));
            Guide.Path.Reserve(Bytes.Num() / 12);
            for (int32 Offset = 0; Offset < Bytes.Num(); Offset += 12)
            {
                float Point[3];
                FMemory::Memcpy(Point, Bytes.GetData() + Offset, sizeof(Point));
                if (!FMath::IsFinite(Point[0]) || !FMath::IsFinite(Point[1]) || !FMath::IsFinite(Point[2]) ||
                    FMath::Abs(Point[0]) > 1.e9f || FMath::Abs(Point[1]) > 1.e9f || FMath::Abs(Point[2]) > 1.e9f)
                    break;
                Guide.Path.Emplace(Point[0], Point[1], Point[2]);
            }
            if (Guide.Path.Num() != Bytes.Num() / 12)
                continue;
            Guides.RemoveAll([&Guide](const FGuide& Existing) { return Existing.Id == Guide.Id && Existing.Session == Guide.Session; });
            Guides.Add(MoveTemp(Guide));
        }
        if (FDrawingMode* Mode = FDrawingMode::Get())
            Mode->ClearSelection();
        if (GEditor)
            GEditor->RedrawLevelEditingViewports();
    }

    void FDrawingMode::Cancel()
    {
        FGuideDelta Completed = MoveTemp(EraseDelta);
        RecordGuideChange(MoveTemp(Completed), NSLOCTEXT("CodeTogether", "EraseGuides", "Erase Scene Guides"));
        InputWorld.Reset();
        InputViewport = nullptr;
        Points.Reset();
        Path.Reset();
        Preview.Reset();
    }

    void FDrawingMode::Exit()
    {
        PingViewport = nullptr;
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
            Cancel();
            FGuideDelta Delta;
            for (int32 Index = Guides.Num() - 1; Index >= 0; --Index)
            {
                if (Guides[Index].World.Get() == World && Guides[Index].CanEditBy(LocalGuideOwner))
                {
                    Delta.Removed.Add(MoveTemp(Guides[Index]));
                    Guides.RemoveAt(Index);
                }
                else if (!Guides[Index].World.IsValid())
                    Guides.RemoveAt(Index);
            }
            RecordGuideChange(MoveTemp(Delta), NSLOCTEXT("CodeTogether", "DeleteAllGuides", "Delete My Scene Guides"));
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
        FGuideDelta Delta;
        Delta.Removed.Add(MoveTemp(Guides[Selected]));
        Guides.RemoveAt(Selected);
        RecordGuideChange(MoveTemp(Delta), NSLOCTEXT("CodeTogether", "DeleteGuide", "Delete Scene Guide"));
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
        if (!CanDraw(*Client))
            return false;
        if (!InputViewport && !bSampling && HandleContextPing(*Client, *Viewport, Key, Event))
            return true;
        if (!bToolsOpen && !bSampling)
            return false;
        if (Event == IE_Pressed && Client->IsCtrlPressed() && !Client->IsAltPressed() && !Client->IsShiftPressed() &&
            (Key == EKeys::Z || Key == EKeys::Y))
        {
            Cancel();
            if (Key == EKeys::Z)
                GEditor->UndoTransaction();
            else
                GEditor->RedoTransaction();
            return true;
        }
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
                Settings().SaveLocal();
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

    void ShowIncomingContextPing(const FVector& Position, const FString& Color)
    {
        if (UWorld* World = EditorWorld())
            AddContextPing(World, Position, Color.IsEmpty() ? FLinearColor::White : FLinearColor::FromSRGBColor(FColor::FromHex(Color)), true);
    }

    void TickContextPings()
    {
        TickPingNotices();
        if (!GEditor)
            return;
        const double Now = FPlatformTime::Seconds();
        static double NextSettings = 0;
        if (Now >= NextSettings)
        {
            NextSettings = Now + 0.5;
            const auto& Preferences = FSharedPreferences::Local();
            const FString Binding = Preferences.ReadString(TEXT("code-together.ping.binding"));
            PingKey = Binding.IsEmpty() || Binding == TEXT("Middle Click") ? EKeys::MiddleMouseButton :
                Binding == TEXT("Left Click") ? EKeys::LeftMouseButton :
                Binding == TEXT("Right Click") ? EKeys::RightMouseButton :
                Binding == TEXT("Mouse Back") ? EKeys::ThumbMouseButton :
                Binding == TEXT("Mouse Forward") ? EKeys::ThumbMouseButton2 :
                Binding == TEXT("Space") ? EKeys::SpaceBar : FKey(FName(*Binding));
            if (!PingKey.IsValid())
                PingKey = EKeys::MiddleMouseButton;
            PingModifier = static_cast<int32>(FMath::Clamp(Preferences.ReadNumber(TEXT("code-together.ping.modifier-index"), 0), 0.0, 3.0));
            PingDuration = FMath::Clamp(Preferences.ReadNumber(TEXT("code-together.ping.duration-seconds"), 5), 0.5, 30.0);
            PingSize = FMath::Clamp(Preferences.ReadNumber(TEXT("code-together.ping.size"), 1), 0.25, 3.0);
            bPingReducedMotion = Preferences.ReadBool(TEXT("code-together.ping.reduced-motion"), false);
        }
        const UWorld* World = EditorWorld();
        if (ContextPings.RemoveAll([Now, World](const FContextPing& Ping) { return !World || Ping.World.Get() != World || Now >= Ping.Expiration; }) ||
            !ContextPings.IsEmpty())
            GEditor->RedrawLevelEditingViewports();
    }

    bool FDrawingMode::HandleContextPing(FEditorViewportClient& Client, FViewport& Viewport, FKey Key, EInputEvent Event)
    {
        if (Key != PingKey)
            return false;
        const bool bModifierMatches = Client.IsShiftPressed() == (PingModifier == 1) &&
            Client.IsCtrlPressed() == (PingModifier == 2) && Client.IsAltPressed() == (PingModifier == 3);
        if (Key.IsMouseButton())
        {
            const FVector2D Mouse(Viewport.GetMouseX(), Viewport.GetMouseY());
            if (Event == IE_Pressed)
            {
                PingViewport = bModifierMatches ? &Viewport : nullptr;
                PingPressPosition = Mouse;
                PingPressViewLocation = Client.GetViewLocation();
                PingPressViewRotation = Client.GetViewRotation();
            }
            if (Event != IE_Released)
                return false;
            const bool bClick = PingViewport == &Viewport && FVector2D::DistSquared(Mouse, PingPressPosition) <= 16.0 &&
                PingPressViewLocation.Equals(Client.GetViewLocation()) && PingPressViewRotation.Equals(Client.GetViewRotation());
            PingViewport = nullptr;
            if (!bClick || !bModifierMatches)
                return false;
        }
        else if (Event != IE_Pressed || !bModifierMatches)
            return false;

        const FViewportCursorLocation Cursor = Client.GetCursorWorldLocationFromMousePos();
        const FVector Origin = Cursor.GetOrigin();
        const FVector Direction = Cursor.GetDirection();
        FHitResult Hit;
        UWorld* World = Client.GetWorld();
        const bool bHit = World->LineTraceSingleByObjectType(Hit, Origin, Origin + Direction * HALF_WORLD_MAX,
            FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects));
        const FVector Position = bHit ? Hit.ImpactPoint : Origin + Direction * 1000.0;
        if (!ValidPingPosition(Position))
            return false;
        FSession& Session = FSession::Get();
        const bool bShared = World == SubscribedWorld.Get() && !SubscribedScene.IsEmpty() && Session.SupportsSceneGuides();
        FProfile Profile;
        Profile.Load();
        const FString& Color = Session.SessionColor();
        AddContextPing(World, Position, FLinearColor::FromSRGBColor(Color.IsEmpty() ? GetPalette()[Profile.FavoriteColor].Color : FColor::FromHex(Color)), bShared);
        if (!SendSharedContextPing(Position) && bShared && !Session.SupportsContextPings())
        {
            auto Data = GuideMessage(SubscribedScene, TEXT("ping"));
            Data->SetNumberField(TEXT("x"), Position.X);
            Data->SetNumberField(TEXT("y"), Position.Y);
            Data->SetNumberField(TEXT("z"), Position.Z);
            Session.Send(SceneGuideType, TEXT("server"), Data);
        }
        return !Key.IsMouseButton();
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

                FGuide PieceTemplate{ Guide.World, {}, Guide.OwnerId };
                PieceTemplate.Scene = Guide.Scene;
                PieceTemplate.Session = Guide.Session;
                PieceTemplate.Author = Guide.Author;
                PieceTemplate.Color = Guide.Color;
                EraseDelta.TrackRemoval(MoveTemp(Guides[Index]));
                Guides.RemoveAt(Index);
                for (int32 Piece = 0; Piece < ErasePieces.Num(); ++Piece)
                {
                    const int32 Inserted = Index + Piece;
                    FGuide Replacement = PieceTemplate;
                    Replacement.Id = FGuid::NewGuid();
                    Replacement.Path = MoveTemp(ErasePieces[Piece]);
                    Guides.Insert(MoveTemp(Replacement), Inserted);
                    EraseDelta.Added.Add(Guides[Inserted]);
                }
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
            if (InputWorld == SubscribedWorld && !SubscribedScene.IsEmpty() && FSession::Get().SupportsSceneGuides())
            {
                FGuide& Guide = Guides[Selected];
                Guide.Scene = SubscribedScene;
                Guide.Session = SubscribedSession;
                Guide.Author = FSession::Get().UserId;
            }
            FGuideDelta Delta;
            Delta.Added.Add(Guides[Selected]);
            RecordGuideChange(MoveTemp(Delta), NSLOCTEXT("CodeTogether", "PlaceGuide", "Place Scene Guide"));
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
        if (Now < NextPresentationRefresh)
            return;

        NextPresentationRefresh = Now + 1;
        FProfile Profile;
        Profile.Load();
        const FString& SessionColor = FSession::Get().SessionColor();
        const FLinearColor Latest = FLinearColor::FromSRGBColor(SessionColor.IsEmpty() ? GetPalette()[Profile.FavoriteColor].Color : FColor::FromHex(SessionColor));
        const double Width = Settings().Width;
        if (GuideColor != Latest || CachedGuideWidth != Width)
        {
            GuideColor = Latest;
            CachedGuideWidth = Width;
            GEditor->RedrawLevelEditingViewports();
        }
    }

    void FDrawingMode::Render(const FSceneView*, FViewport* Viewport, FPrimitiveDrawInterface* PDI)
    {
        UWorld* World = EditorWorld();
        if (!World)
            return;
        const float Width = Settings().Width;
        DrawScenePresence(World, PDI);
        const auto DrawPath = [PDI](const TArray<FVector>& PointsToDraw, float Thickness, const FLinearColor& Color)
        {
            for (int32 Index = 1; Index < PointsToDraw.Num(); ++Index)
                PDI->DrawLine(PointsToDraw[Index - 1], PointsToDraw[Index], Color, SDPG_Foreground, Thickness, 0, true);
        };
        for (int32 Index = 0; Index < Guides.Num(); ++Index)
        {
            if (Guides[Index].World.Get() == World)
                DrawPath(Guides[Index].Path, Index == Selected ? Width + 1 : Width,
                    Guides[Index].CanEditBy(LocalGuideOwner) ? GuideColor : Guides[Index].Color);
        }
        if (InputViewport == Viewport && InputWorld.Get() == World)
            DrawPath(Preview, Width, GuideColor);
        const double Now = FPlatformTime::Seconds();
        for (int32 Index = 0; Index < ContextPings.Num(); ++Index)
        {
            const FContextPing& Ping = ContextPings[Index];
            if (Ping.World.Get() != World || Ping.Expiration <= Now)
                continue;
            const double Age = Now - Ping.Started;
            if (!bPingReducedMotion && Age < 1.2 && static_cast<int32>(Age / 0.15) % 2 != 0)
                continue;
            const double Pulse = bPingReducedMotion || Age >= 1.2 ? 1.0 : 1.12;
            const FVector Extent(20.0 * PingSize * Pulse);
            DrawWireBox(PDI, FBox(Ping.Position - Extent, Ping.Position + Extent), Ping.Color, SDPG_Foreground, 2.0f);
        }
    }

    TSharedRef<SWidget> MakeDrawingToolbar(TAttribute<float> AvailableWidth)
    {
        const auto IsOpen = [] { const FDrawingMode* Mode = FDrawingMode::Get(); return Mode && Mode->AreToolsOpen(); };
        TSharedRef<SWrapBox> Buttons = SNew(SWrapBox).PreferredSize(MoveTemp(AvailableWidth)).HAlign(HAlign_Right);
        Buttons->AddSlot()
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
            Buttons->AddSlot()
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
        Buttons->AddSlot()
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
        Buttons->AddSlot()
        [
            SNew(SButton).Text(NSLOCTEXT("CodeTogether", "DeleteAllMine", "Delete All Mine"))
            .Visibility_Lambda([IsOpen] { return IsOpen() ? EVisibility::Visible : EVisibility::Collapsed; })
            .OnClicked_Static(&ConfirmEraseGuides)
        ];
        return SNew(SBorder).Padding(2).Visibility_Lambda([] { return EditorWorld() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })[Buttons];
    }
}

void BuildCodeTogetherDrawingSettings(SVerticalBox& Panel)
{
    using namespace CodeTogether;
    const auto AddNumber = [&Panel](const TCHAR* Label, double FSettings::*Member, double Min, double Max)
    {
        struct FNumberEdit
        {
            TWeakPtr<SNumericEntryBox<double>> Field;
            double Shown = 0;
        };
        const TSharedRef<FNumberEdit> Edit = MakeShared<FNumberEdit>();
        Edit->Shown = Settings().*Member;
        const TSharedRef<SNumericEntryBox<double>> Number = SNew(SNumericEntryBox<double>).AllowSpin(false).MinValue(Min).MaxValue(Max)
            .Value_Lambda([Member, Edit]
            {
                const TSharedPtr<SNumericEntryBox<double>> Field = Edit->Field.Pin();
                if (!Field || (!Field->HasKeyboardFocus() && !Field->HasFocusedDescendants()))
                    Edit->Shown = Settings().*Member;
                return TOptional<double>(Edit->Shown);
            })
            .OnValueCommitted_Lambda([Member, Edit](double Value, ETextCommit::Type Commit)
            {
                if (Commit != ETextCommit::OnCleared && !FMath::IsNearlyEqual(Value, Edit->Shown, 0.000001))
                {
                    Settings().SaveNumber(Member, Value);
                    Edit->Shown = Settings().*Member;
                }
            });
        Edit->Field = Number;
        Panel.AddSlot().AutoHeight().Padding(0, 2)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(Label))]
            + SHorizontalBox::Slot().FillWidth(1)[Number]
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
                const int32 Next = (static_cast<int32>(Settings().Plane) + 1) % 3;
                if (FSharedPreferences::Local().WriteNumber(PlaneKey, Next))
                    Settings().Plane = static_cast<EGuidePlane>(Next);
                return FReply::Handled();
            })
        ]
    ];
    AddNumber(TEXT("Fixed Height (m)"), &FSettings::Height, -HALF_WORLD_MAX / CmPerMeter, HALF_WORLD_MAX / CmPerMeter);
    Panel.AddSlot().AutoHeight().Padding(0, 4)
    [
        SNew(SCheckBox).IsChecked_Lambda([] { return Settings().bFollowSurfaces ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
        .OnCheckStateChanged_Lambda([](ECheckBoxState State)
        {
            const bool bEnabled = State == ECheckBoxState::Checked;
            if (FSharedPreferences::Local().WriteBool(FollowKey, bEnabled))
                Settings().bFollowSurfaces = bEnabled;
        })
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
                        Settings().SaveLocal();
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
        .OnCheckStateChanged_Lambda([](ECheckBoxState State)
        {
            const bool bEnabled = State == ECheckBoxState::Checked;
            if (FSharedPreferences::Local().WriteBool(PencilSnapKey, bEnabled))
                Settings().bPencilSnap = bEnabled;
        })
        [SNew(STextBlock).Text(NSLOCTEXT("CodeTogether", "SnapToGrid", "Snap to Grid"))]
    ];
    Panel.AddSlot().AutoHeight().Padding(0, 6, 0, 0)
    [
        SNew(SButton).Text(NSLOCTEXT("CodeTogether", "EraseAll", "Erase All My Guides"))
        .IsEnabled_Lambda([] { return EditorWorld() != nullptr; })
        .OnClicked_Static(&ConfirmEraseGuides)
    ];
}

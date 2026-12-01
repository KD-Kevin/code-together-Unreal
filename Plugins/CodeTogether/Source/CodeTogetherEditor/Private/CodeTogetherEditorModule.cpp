#include "CodeTogetherDrawing.h"
#include "CodeTogetherDeveloperFollow.h"
#include "CodeTogetherPingNotices.h"
#include "Widgets/SOverlay.h"
#include "CodeTogetherAudio.h"
#include "CodeTogetherScenePresence.h"
#include "CodeTogetherSceneSync.h"
#include "CodeTogetherSession.h"
#include "SCodeTogetherPanel.h"

#include "Containers/Ticker.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "EditorModeRegistry.h"
#include "Framework/Docking/TabManager.h"
#include "ILevelEditor.h"
#include "LevelEditor.h"
#include "Modules/ModuleManager.h"
#include "SLevelViewport.h"
#include "UObject/ObjectSaveContext.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

class FCodeTogetherEditorModule : public IModuleInterface
{
    static const FName TabId;
    FTSTicker::FDelegateHandle ViewportTicker;
    FTSTicker::FDelegateHandle SessionTicker;
    FTSTicker::FDelegateHandle PresenceTicker;
    FDelegateHandle PackageSaved;
    TMap<TWeakPtr<SLevelViewport>, TSharedRef<SWidget>> Overlays;

    static TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs&)
    {
        return SNew(SDockTab).TabRole(ETabRole::NomadTab)[SNew(SCodeTogetherPanel)];
    }

    bool UpdateViewports(float)
    {
        FLevelEditorModule* LevelEditor = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
        const TSharedPtr<ILevelEditor> Editor = LevelEditor ? LevelEditor->GetFirstLevelEditor() : nullptr;
        if (!Editor)
            return true;

        // Viewport layouts replace their widgets when the number of panes changes.
        for (auto It = Overlays.CreateIterator(); It; ++It)
        {
            if (!It.Key().IsValid())
                It.RemoveCurrent();
        }
        const TArray<TSharedPtr<SLevelViewport>> Viewports = Editor->GetViewports();
        if (Overlays.IsEmpty() && !Viewports.IsEmpty() && GEditor && !GEditor->PlayWorld)
            CodeTogether::FDrawingMode::Get(true);
        for (int32 Index = 0; Index < Viewports.Num(); ++Index)
        {
            const TSharedPtr<SLevelViewport>& Viewport = Viewports[Index];
            const TWeakPtr<SLevelViewport> Key(Viewport);
            if (!Viewport || Overlays.Contains(Key))
                continue;
            TAttribute<float> Width = TAttribute<float>::CreateLambda([Key]
            {
                const TSharedPtr<SLevelViewport> Pinned = Key.Pin();
                return Pinned ? FMath::Max(1.f, static_cast<float>(Pinned->GetCachedGeometry().GetLocalSize().X) - 20.f) : 1.f;
            });
            TSharedRef<SWidget> Toolbar =
                SNew(SBox).HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(FMargin(8, 40, 8, 0))
                .Visibility(EVisibility::SelfHitTestInvisible)
                [
                    SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
                    + SVerticalBox::Slot().AutoHeight()[CodeTogether::MakeDrawingToolbar(Width)]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
                    [
                        SNew(SBox).MaxDesiredWidth_Lambda([Width] { return FMath::Min(Width.Get(), 360.0f); })
                        [
                            MakeCodeTogetherAiRequest(TAttribute<EVisibility>::CreateLambda([Key]
                            {
                                const auto View = Key.Pin();
                                return View && View->GetLevelViewportClient().IsPerspective() && CodeTogetherSceneAiEnabled() &&
                                    (!GEditor || !GEditor->PlayWorld) ? EVisibility::Visible : EVisibility::Collapsed;
                            }))
                        ]
                    ]
                ];
            TSharedRef<SWidget> Overlay = SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
                + SOverlay::Slot()[Toolbar]
                + SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(8, 0, 8, 24)
                [CodeTogether::MakePingHistory(false)];
            Viewport->AddOverlayWidget(Overlay);
            Overlays.Add(Key, Overlay);
        }
        return true;
    }

public:
    void StartupModule() override
    {
        if (IsRunningCommandlet())
            return;

        FEditorModeRegistry::Get().RegisterMode<CodeTogether::FDrawingMode>(CodeTogether::FDrawingMode::Id);
        FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabId, FOnSpawnTab::CreateStatic(&SpawnTab))
            .SetDisplayName(NSLOCTEXT("CodeTogether", "Tab", "Code Together"))
            .SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory());
        ViewportTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FCodeTogetherEditorModule::UpdateViewports), 1.f);
        SessionTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
        {
            CodeTogether::FSession::Get().Tick();
            CodeTogether::TickContextPings();
            CodeTogether::TickDeveloperFollow();
            CodeTogether::TickNotificationAudio();
            return true;
        }), 0.1f);
        PresenceTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
        {
            CodeTogether::TickScenePresence();
            return true;
        }), 1.f / 30.f);
        PackageSaved = UPackage::PackageSavedWithContextEvent.AddLambda([](const FString&, UPackage* Package, FObjectPostSaveContext Context)
        {
            if (!Context.IsCooking())
                CodeTogether::ScenePackageSaved(Package);
        });
        const FString Runtime = CodeTogether::FSession::RuntimeFolder();
        if (!Runtime.IsEmpty())
            CodeTogether::FSession::Get().Start(Runtime, false);
    }

    void ShutdownModule() override
    {
        if (!ViewportTicker.IsValid())
            return;

        FTSTicker::GetCoreTicker().RemoveTicker(ViewportTicker);
        FTSTicker::GetCoreTicker().RemoveTicker(SessionTicker);
        FTSTicker::GetCoreTicker().RemoveTicker(PresenceTicker);
        UPackage::PackageSavedWithContextEvent.Remove(PackageSaved);
        CodeTogether::FSession::Get().Stop();
        CodeTogether::StopNotificationAudio();
        for (auto It = Overlays.CreateConstIterator(); It; ++It)
        {
            if (const TSharedPtr<SLevelViewport> Viewport = It.Key().Pin())
                Viewport->RemoveOverlayWidget(It.Value());
        }
        Overlays.Reset();
        if (const TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(TabId)))
            Tab->RequestCloseTab();
        FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabId);
        if (GEditor)
            GLevelEditorModeTools().DeactivateMode(CodeTogether::FDrawingMode::Id);
        FEditorModeRegistry::Get().UnregisterMode(CodeTogether::FDrawingMode::Id);
    }
};

const FName FCodeTogetherEditorModule::TabId(TEXT("CodeTogether"));
IMPLEMENT_MODULE(FCodeTogetherEditorModule, CodeTogetherEditor)

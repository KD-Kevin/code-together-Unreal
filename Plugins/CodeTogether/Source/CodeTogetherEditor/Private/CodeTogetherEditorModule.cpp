#include "CodeTogetherDrawing.h"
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
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Layout/SBox.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

class FCodeTogetherEditorModule : public IModuleInterface
{
    static const FName TabId;
    FTSTicker::FDelegateHandle ViewportTicker;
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
        for (int32 Index = 0; Index < Viewports.Num(); ++Index)
        {
            const TSharedPtr<SLevelViewport>& Viewport = Viewports[Index];
            const TWeakPtr<SLevelViewport> Key(Viewport);
            if (!Viewport || Overlays.Contains(Key))
                continue;
            TSharedRef<SWidget> Overlay =
                SNew(SBox).HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(FMargin(8, 40, 8, 0))
                .Visibility(EVisibility::SelfHitTestInvisible)[CodeTogether::MakeDrawingToolbar()];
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
    }

    void ShutdownModule() override
    {
        if (!ViewportTicker.IsValid())
            return;

        FTSTicker::GetCoreTicker().RemoveTicker(ViewportTicker);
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

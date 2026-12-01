#include "SCodeTogetherPanel.h"
#include "CodeTogetherDeveloperFollow.h"
#include "CodeTogetherPingNotices.h"

#include "CodeTogetherDrawing.h"
#include "CodeTogetherAudio.h"
#include "CodeTogetherPreferences.h"
#include "CodeTogetherSceneSync.h"
#include "CodeTogetherScenePresence.h"
#include "DesktopPlatformModule.h"
#include "Editor.h"
#include "GameFramework/Actor.h"
#include "Selection.h"
#include "HAL/FileManager.h"
#include "IDesktopPlatform.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformApplicationMisc.h"
#include "CodeTogetherSession.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Images/SImage.h"

namespace
{
    using CodeTogether::FSession;
    FLinearColor Hex(const TCHAR* Value) { return FLinearColor::FromSRGBColor(FColor::FromHex(Value)); }
    FText Label(const TCHAR* Value) { return FText::FromString(Value); }

    const FSlateRoundedBoxBrush Background(Hex(TEXT("171B25")), 0.f);
    const FSlateRoundedBoxBrush Presence(Hex(TEXT("202936")), 5.f, Hex(TEXT("3C5374")), 1.f);
    const FSlateRoundedBoxBrush Card(Hex(TEXT("212937")), 5.f, Hex(TEXT("3D4F66")), 1.f);
    const FSlateRoundedBoxBrush Tab(Hex(TEXT("252E3D")), 4.f, Hex(TEXT("394960")), 1.f);
    const FSlateRoundedBoxBrush ActiveTab(Hex(TEXT("294F83")), 4.f, Hex(TEXT("79AFFB")), 1.f);
    const FSlateRoundedBoxBrush Swatch(Hex(TEXT("171B25")), 4.f, Hex(TEXT("5A6D88")), 1.f);
    const FSlateRoundedBoxBrush ActiveSwatch(Hex(TEXT("171B25")), 4.f, Hex(TEXT("D7E8FF")), 2.f);
    const FSlateRoundedBoxBrush Fill(FLinearColor::White, 2.f);
    const FSlateRoundedBoxBrush ToggleOff(Hex(TEXT("46546A")), 10.f, Hex(TEXT("7286A1")), 1.f);
    const FSlateRoundedBoxBrush ToggleOn(Hex(TEXT("3878CB")), 10.f, Hex(TEXT("8FBAFF")), 1.f);
    const FSlateRoundedBoxBrush Knob(Hex(TEXT("E1EAF6")), 6.f);
    const FSlateColor Foreground(Hex(TEXT("EDF2FB")));
    constexpr TCHAR PingDurationKey[] = TEXT("code-together.ping.duration-seconds");
    constexpr TCHAR PingSizeKey[] = TEXT("code-together.ping.size");
    constexpr TCHAR PingMotionKey[] = TEXT("code-together.ping.reduced-motion");
    constexpr TCHAR PresenceKey[] = TEXT("code-together.presence.minimized");

    FString ActivityLabel(const FString& Activity)
    {
        if (Activity == TEXT("engine")) return TEXT("In Engine");
        if (Activity == TEXT("ide")) return TEXT("In IDE");
        if (Activity == TEXT("chat") || Activity == TEXT("chatting")) return TEXT("Chatting");
        if (Activity == TEXT("away")) return TEXT("Away");
        if (Activity == TEXT("gamestyle")) return TEXT("Game-Style");
        return TEXT("Idle");
    }

    bool CanEditSession()
    {
        const auto& Session = FSession::Get();
        const auto Local = Session.LocalHostRecord();
        bool bCanEdit = false;
        return Session.IsLocalHost() || (Local && Local->TryGetBoolField(TEXT("canEdit"), bCanEdit) && bCanEdit);
    }

    class SPresenceSprite : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SPresenceSprite) {}
        SLATE_END_ARGS()

        void Construct(const FArguments&, const FString& Activity, const FLinearColor& Color)
        {
            const FString Pose = Activity == TEXT("chat") ? TEXT("CHATTING") : Activity == TEXT("engine") || Activity == TEXT("ide") ||
                Activity == TEXT("away") || Activity == TEXT("gamestyle") || Activity == TEXT("chatting") ? Activity.ToUpper() : TEXT("IDLE");
            const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("CodeTogether"));
            FString Json;
            TSharedPtr<FJsonObject> Atlas;
            const FString Base = Plugin ? FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources/Presence"), Pose) : FString();
            const TArray<TSharedPtr<FJsonValue>>* Durations = nullptr;
            if (Plugin && FFileHelper::LoadFileToString(Json, *(Base + TEXT(".json"))) &&
                FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Atlas) && Atlas &&
                Atlas->TryGetNumberField(TEXT("columns"), Columns) && Atlas->TryGetNumberField(TEXT("rows"), Rows) &&
                Columns > 0 && Rows > 0 && Atlas->TryGetArrayField(TEXT("frameDurationsMs"), Durations))
            {
                for (int32 Index = 0; Index < FMath::Min(Durations->Num(), Columns * Rows); ++Index)
                {
                    Cycle += FMath::Max(10.0, (*Durations)[Index]->AsNumber()) * 0.001;
                    FrameEnds.Add(Cycle);
                }
                if (!FrameEnds.IsEmpty())
                {
                    Brush = MakeShared<FSlateDynamicImageBrush>(FName(*FPaths::ConvertRelativePathToFull(Base + TEXT(".png"))), FVector2D(80, 80));
                    UpdateImage();
                    RegisterActiveTimer(1.f / 30.f, FWidgetActiveTimerDelegate::CreateSP(this, &SPresenceSprite::Animate));
                }
            }
            ChildSlot[SAssignNew(Image, SImage).Image(Brush ? static_cast<const FSlateBrush*>(Brush.Get()) : &Fill).ColorAndOpacity(Color)];
        }

    private:
        void UpdateImage()
        {
            const double Time = FMath::Fmod(FPlatformTime::Seconds(), Cycle);
            int32 Frame = 0;
            while (Frame + 1 < FrameEnds.Num() && Time >= FrameEnds[Frame])
                ++Frame;
            if (Frame == LastFrame)
                return;
            LastFrame = Frame;
            const FVector2f Cell(1.f / Columns, 1.f / Rows);
            const FVector2f Start((Frame % Columns) * Cell.X, (Frame / Columns) * Cell.Y);
            Brush->SetUVRegion(FBox2f(Start, Start + Cell));
            if (Image)
                Image->Invalidate(EInvalidateWidgetReason::Paint);
        }
        EActiveTimerReturnType Animate(double, float)
        {
            if (GetVisibility().IsVisible())
                UpdateImage();
            return EActiveTimerReturnType::Continue;
        }

        TSharedPtr<FSlateDynamicImageBrush> Brush;
        TSharedPtr<SImage> Image;
        TArray<double> FrameEnds;
        double Cycle = 0;
        int32 Columns = 0;
        int32 Rows = 0;
        int32 LastFrame = INDEX_NONE;
    };

    const FEditableTextBoxStyle& InputStyle()
    {
        static const FEditableTextBoxStyle Style = FEditableTextBoxStyle(FAppStyle::GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox"))
            .SetBackgroundImageNormal(FSlateRoundedBoxBrush(Hex(TEXT("343F51")), 4.f, Hex(TEXT("536882")), 1.f))
            .SetBackgroundImageHovered(FSlateRoundedBoxBrush(Hex(TEXT("343F51")), 4.f, Hex(TEXT("6F92BC")), 1.f))
            .SetBackgroundImageFocused(FSlateRoundedBoxBrush(Hex(TEXT("343F51")), 4.f, Hex(TEXT("86B4F4")), 1.f))
            .SetForegroundColor(Foreground);
        return Style;
    }

    const FButtonStyle& ActionStyle(bool bPrimary)
    {
        static const FButtonStyle Primary = FButtonStyle()
            .SetNormal(FSlateRoundedBoxBrush(Hex(TEXT("2B548A")), 4.f, Hex(TEXT("71A1E1")), 1.f));
        static const FButtonStyle Secondary = FButtonStyle()
            .SetNormal(FSlateRoundedBoxBrush(Hex(TEXT("27354B")), 4.f, Hex(TEXT("4B678C")), 1.f));
        return bPrimary ? Primary : Secondary;
    }

    TSharedRef<SVerticalBox> AddCard(SVerticalBox& Page, const TCHAR* Title, TAttribute<EVisibility> Visibility = EVisibility::Visible, bool bCollapsed = false)
    {
        TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
        Page.AddSlot().AutoHeight().Padding(0, 0, 0, 8)
        [
            SNew(SBorder).BorderImage(&Card).Padding(FMargin(8)).Visibility(Visibility)
            [
                SNew(SExpandableArea).AreaTitle(Label(Title)).AreaTitleFont(FAppStyle::GetFontStyle("BoldFont"))
                .InitiallyCollapsed(bCollapsed).BorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
                .BodyBorderImage(FCoreStyle::Get().GetBrush("NoBrush")).Padding(FMargin(4, 7, 4, 2)).BodyContent()[Content]
            ]
        ];
        return Content;
    }

    void AddNote(SVerticalBox& Content, const TCHAR* Value)
    {
        Content.AddSlot().AutoHeight().Padding(0, 3, 0, 5)
        [
            SNew(STextBlock).Text(Label(Value)).ColorAndOpacity(Hex(TEXT("ADBED5"))).AutoWrapText(true)
        ];
    }

    void AddField(SVerticalBox& Content, const TCHAR* Name, TSharedRef<SWidget> Field)
    {
        Content.AddSlot().AutoHeight().Padding(0, 0, 0, 5)
        [
            SNew(SBox).MinDesiredHeight(26)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
                [
                    SNew(SBox).MinDesiredWidth(105)[SNew(STextBlock).Text(Label(Name)).ColorAndOpacity(Foreground)]
                ]
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Field]
            ]
        ];
    }

    TSharedRef<SEditableTextBox> TextField(bool bPassword = false, const TCHAR* Tooltip = TEXT(""))
    {
        return SNew(SEditableTextBox).Style(&InputStyle()).IsPassword(bPassword).ToolTipText(Label(Tooltip));
    }

    void AddAction(SVerticalBox& Content, const TCHAR* Name, TFunction<void()> Click, TAttribute<bool> Enabled = true)
    {
        Content.AddSlot().AutoHeight().HAlign(HAlign_Right).Padding(0, 3)
        [
            SNew(SButton).Text(Label(Name)).ContentPadding(FMargin(12, 3)).ButtonStyle(&ActionStyle(true))
            .IsEnabled(Enabled).ForegroundColor(Foreground)
            .OnClicked_Lambda([Click = MoveTemp(Click)] { Click(); return FReply::Handled(); })
        ];
    }

    TSharedRef<SWidget> UserLimit(const TSharedRef<SEditableTextBox>& Input, TAttribute<int32> Default = 16)
    {
        return SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(3, 0, 8, 0)
            [
                SNew(SSlider).StepSize(1.f / 30.f).MouseUsesStep(true)
                .Value_Lambda([Input, Default]
                {
                    const FString Text = Input->GetText().ToString();
                    return float(FMath::Clamp(Text.IsEmpty() ? Default.Get() : FCString::Atoi(*Text), 2, 32) - 2) / 30.f;
                })
                .OnValueChanged_Lambda([Input](float Value) { Input->SetText(FText::AsNumber(2 + FMath::RoundToInt(Value * 30.f))); })
            ]
            + SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(58)[Input]];
    }

    FString ColorId(int32 Index)
    {
        return TEXT("#") + CodeTogether::GetPalette()[Index].Color.ToHex().Left(6);
    }

    TSharedRef<FJsonObject> JoinOptions(const CodeTogether::FProfile& Profile)
    {
        TSharedRef<FJsonObject> Options = MakeShared<FJsonObject>();
        if (!Profile.DisplayName.IsEmpty())
            Options->SetStringField(TEXT("username"), Profile.DisplayName);
        Options->SetStringField(TEXT("color"), ColorId(Profile.FavoriteColor));
        return Options;
    }

    void PublishName(const FString& Name)
    {
        if (!FSession::Get().IsJoined() || Name.IsEmpty())
            return;
        TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("username"), Name);
        FSession::Get().Send(TEXT("user.profile.update"), TEXT("server"), Data);
    }

    TSharedRef<SVerticalBox> AddRows(SVerticalBox& Content)
    {
        TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
        Content.AddSlot().AutoHeight()[Rows];
        return Rows;
    }

    void Moderate(const TCHAR* Operation, const FString& Id, const TCHAR* List = nullptr, const TCHAR* Duration = nullptr)
    {
        auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("operation"), Operation);
        Data->SetStringField(TEXT("memberId"), Id);
        if (List)
            Data->SetStringField(TEXT("list"), List);
        if (Duration)
            Data->SetStringField(TEXT("duration"), Duration);
        FSession::Get().Send(TEXT("session.moderation"), TEXT("server"), Data);
    }

    FString FindAgentConnector()
    {
        const FString Configured = FPlatformMisc::GetEnvironmentVariable(TEXT("CODE_TOGETHER_CLI"));
        if (!Configured.IsEmpty())
        {
            const FString Candidate = FPaths::Combine(FPaths::GetPath(Configured), TEXT("agent-connector.mjs"));
            if (FPaths::FileExists(Candidate))
                return Candidate;
        }
        for (FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()); !Folder.IsEmpty();)
        {
            FPaths::NormalizeDirectoryName(Folder);
            const FString Candidate = FPaths::Combine(Folder, TEXT("code-together/cli/agent-connector.mjs"));
            if (FPaths::FileExists(Candidate))
                return Candidate;
            const FString Parent = FPaths::GetPath(Folder);
            if (Parent == Folder)
                break;
            Folder = Parent;
        }
        return {};
    }

    bool AiEditable()
    {
        const auto& Workspace = FSession::Get().AiWorkspace();
        return Workspace && Workspace->GetBoolField(TEXT("editable"));
    }

    constexpr TCHAR AiModelsKey[] = TEXT("code-together.ai.models");
    constexpr TCHAR AiBottomKey[] = TEXT("code-together.ai.at-bottom");
    constexpr TCHAR AiSceneKey[] = TEXT("code-together.ai.scene-view");

    struct FAiDisplayOptions
    {
        bool bScene = false;
        bool bBottom = false;
        double NextRead = 0;

        void Refresh()
        {
            const double Now = FPlatformTime::Seconds();
            if (Now < NextRead) return;
            NextRead = Now + 1.0;
            const auto& Preferences = CodeTogether::FSharedPreferences::Local();
            bScene = Preferences.ReadString(AiSceneKey) == TEXT("true");
            bBottom = Preferences.ReadString(AiBottomKey) == TEXT("true");
        }
    };
    FAiDisplayOptions AiDisplay;

    TArray<TSharedPtr<FJsonValue>> ReadAiModels()
    {
        FString Json;
        TArray<TSharedPtr<FJsonValue>> Models;
        if (CodeTogether::FSharedPreferences::Local().ReadJson(AiModelsKey, Json))
            FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Models);
        return Models;
    }

    TSharedRef<SWidget> AiModelPicker(TSharedRef<SEditableTextBox> Field, TSharedRef<FString> Provider)
    {
        return SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1)[Field]
            + SHorizontalBox::Slot().AutoWidth().Padding(3, 0, 0, 0)
            [
                SNew(SComboButton).ButtonContent()[SNew(STextBlock).Text(Label(TEXT("Models")))]
                .OnGetMenuContent_Lambda([Field, Provider]
                {
                    const auto Menu = SNew(SVerticalBox);
                    TSet<FString> Added;
                    const auto Add = [&](const FString& Id, const FString& Name)
                    {
                        if (Id.IsEmpty() || Added.Contains(Id)) return;
                        Added.Add(Id);
                        AddAction(*Menu, Name.IsEmpty() ? *Id : *Name, [Field, Id]
                        {
                            Field->SetText(FText::FromString(Id));
                            FSlateApplication::Get().DismissAllMenus();
                        });
                    };
                    if (*Provider == TEXT("Codex") || *Provider == TEXT("Claude Code")) Add(TEXT("Default"), TEXT("Provider Default"));
                    if (*Provider == TEXT("ChatGPT")) Add(TEXT("gpt-4.1-mini"), TEXT("gpt-4.1-mini"));
                    const auto Entries = ReadAiModels();
                    for (int32 Index = 0; Index < Entries.Num(); ++Index)
                    {
                        const auto Entry = Entries[Index]->AsObject();
                        if (Entry && Entry->GetStringField(TEXT("provider")) == *Provider)
                            Add(Entry->GetStringField(TEXT("id")), Entry->GetStringField(TEXT("label")));
                    }
                    if (Added.IsEmpty()) AddNote(*Menu, TEXT("Enter a model ID or add one to the Model Library."));
                    return Menu;
                })
            ];
    }

    bool ReadAiBudget(const TSharedRef<SEditableTextBox>& Input, int32& Value)
    {
        if (LexTryParseString(Value, *Input->GetText().ToString()) && Value >= 0 && Value <= 100000000) return true;
        FSession::Get().AiFeedback = TEXT("Enter a whole-number budget from 0 to 100,000,000. Zero means unlimited.");
        return false;
    }

    // Keep the hit target and focus handling native while matching the switch artwork in Unity.
    class SCodeTogetherSwitch : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SCodeTogetherSwitch) {}
            SLATE_ATTRIBUTE(bool, Checked)
            SLATE_EVENT(FOnCheckStateChanged, OnChange)
        SLATE_END_ARGS()

        void Construct(const FArguments& Args)
        {
            Checked = Args._Checked;
            OnChange = Args._OnChange;
            ChildSlot
            [
                SNew(SBox).WidthOverride(38).HeightOverride(20)
                [
                    SNew(SButton).ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder")).ContentPadding(0)
                    .OnClicked_Lambda([this]
                    {
                        bValue = !IsChecked();
                        OnChange.ExecuteIfBound(bValue ? ECheckBoxState::Checked : ECheckBoxState::Unchecked);
                        return FReply::Handled();
                    })
                    [
                        SNew(SBorder).Padding(FMargin(3, 0)).BorderImage_Lambda([this] { return IsChecked() ? &ToggleOn : &ToggleOff; })
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().FillWidth(1)[SNew(SBox).Visibility_Lambda([this] { return IsChecked() ? EVisibility::Visible : EVisibility::Collapsed; })]
                            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                            [
                                SNew(SBox).WidthOverride(12).HeightOverride(12)[SNew(SBorder).BorderImage(&Knob)]
                            ]
                        ]
                    ]
                ]
            ];
        }

    private:
        bool IsChecked() const { return Checked.Get(bValue); }
        bool bValue = false;
        TAttribute<bool> Checked;
        FOnCheckStateChanged OnChange;
    };

    void AddSwitch(SVerticalBox& Content, const TCHAR* Name, TAttribute<bool> Checked = {}, FOnCheckStateChanged OnChange = {})
    {
        Content.AddSlot().AutoHeight().Padding(0, 3)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0, 0, 10, 0)
            [
                SNew(STextBlock).Text(Label(Name)).ColorAndOpacity(Foreground).AutoWrapText(true)
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [
                SNew(SCodeTogetherSwitch).Checked(Checked).OnChange(OnChange).ToolTipText(Label(Name))
            ]
        ];
    }

    class SCodeTogetherChoice : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SCodeTogetherChoice) {}
        SLATE_END_ARGS()

        void Construct(const FArguments&, const TArray<FString>& Values, int32 Index, TFunction<void(int32)> OnChange)
        {
            for (int32 I = 0; I < Values.Num(); ++I)
                Options.Add(MakeShared<FString>(Values[I]));
            Selected = Options[Index];
            ChildSlot
            [
                SNew(SComboBox<TSharedPtr<FString>>).OptionsSource(&Options).InitiallySelectedItem(Selected)
                .OnGenerateWidget_Lambda([](TSharedPtr<FString> Item) { return SNew(STextBlock).Text(FText::FromString(*Item)); })
                .OnSelectionChanged_Lambda([this, OnChange = MoveTemp(OnChange)](TSharedPtr<FString> Item, ESelectInfo::Type)
                {
                    if (!Item.IsValid())
                        return;
                    Selected = Item;
                    if (OnChange)
                        OnChange(Options.IndexOfByKey(Item));
                })
                [
                    SNew(STextBlock).Text_Lambda([this] { return FText::FromString(*Selected); })
                ]
            ];
        }

    private:
        TArray<TSharedPtr<FString>> Options;
        TSharedPtr<FString> Selected;
    };

    TSharedRef<SWidget> Choice(TArray<FString> Options, int32 Index = 0, TFunction<void(int32)> OnChange = {})
    {
        return SNew(SCodeTogetherChoice, Options, Index, MoveTemp(OnChange));
    }

    TSharedRef<SWidget> Page(TSharedRef<SVerticalBox> Content)
    {
        return SNew(SScrollBox) + SScrollBox::Slot().Padding(12, 4, 12, 12)[Content];
    }
}

void SCodeTogetherPanel::Construct(const FArguments&)
{
    Profile.Load();
    RefreshPingSettings();
    bPresenceDots = CodeTogether::FSharedPreferences::Local().ReadString(PresenceKey) == TEXT("true");
    TSharedRef<SHorizontalBox> Tabs = SNew(SHorizontalBox);
    SAssignNew(Pages, SWidgetSwitcher)
        + SWidgetSwitcher::Slot()[BuildUser()]
        + SWidgetSwitcher::Slot()[BuildConnection()]
        + SWidgetSwitcher::Slot()[BuildSession()]
        + SWidgetSwitcher::Slot()[BuildChat()]
        + SWidgetSwitcher::Slot()[BuildAI()]
        + SWidgetSwitcher::Slot()[BuildMisc()];
    static const TCHAR* Names[] = { TEXT("User"), TEXT("Connection"), TEXT("Session"), TEXT("Chat"), TEXT("AI"), TEXT("Misc") };
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names); ++Index)
    {
        Tabs->AddSlot().FillWidth(1).Padding(2)
        [
            SNew(SButton).ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder")).ContentPadding(0)
            .Visibility_Lambda([Index] { return Index != 2 || FSession::Get().Phase() == TEXT("active") ? EVisibility::Visible : EVisibility::Collapsed; })
            .HAlign(HAlign_Fill).VAlign(VAlign_Fill).ToolTipText(Label(Names[Index]))
            .OnClicked_Lambda([this, Index]
            {
                if (Index == 0)
                    RefreshProfile();
                if (Index == 1 && FSession::Get().IsRunning())
                    FSession::Get().Request(TEXT("saved"));
                Pages->SetActiveWidgetIndex(Index);
                return FReply::Handled();
            })
            [
                SNew(SBorder).BorderImage_Lambda([this, Index] { return Pages->GetActiveWidgetIndex() == Index ? &ActiveTab : &Tab; })
                .HAlign(HAlign_Center).VAlign(VAlign_Center)
                [
                    SNew(SBox).MinDesiredHeight(23).VAlign(VAlign_Center)[SNew(STextBlock).Text(Label(Names[Index])).ColorAndOpacity(Foreground)]
                ]
            ]
        ];
    }
    Pages->SetActiveWidgetIndex(5);
    ChildSlot
    [
        SNew(SBorder).BorderImage(&Background).Padding(0)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(12, 12, 12, 9)
            [
                SNew(STextBlock).Text(Label(TEXT("Code Together"))).Font(FCoreStyle::GetDefaultFontStyle("Bold", 20)).ColorAndOpacity(Hex(TEXT("B9D6FF")))
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(12, 0, 12, 8)
            [
                SNew(SBox).MinDesiredHeight(42)
                [
                    SNew(SBorder).BorderImage(&Presence).Padding(FMargin(10, 8))
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                            [SNew(STextBlock).Text_Lambda([] { return FSession::Get().Status(); }).ColorAndOpacity(Hex(TEXT("AABBD5")))]
                            + SHorizontalBox::Slot().AutoWidth()
                            [
                                SNew(SButton).Text_Lambda([this] { return Label(bPresenceDots ? TEXT("Expand") : TEXT("Minimize")); })
                                .ButtonStyle(&ActionStyle(false)).ContentPadding(FMargin(7, 1))
                                .Visibility_Lambda([] { return FSession::Get().IsJoined() ? EVisibility::Visible : EVisibility::Collapsed; })
                                .OnClicked_Lambda([this]
                                {
                                    const bool bNext = !bPresenceDots;
                                    if (CodeTogether::FSharedPreferences::Local().WriteString(PresenceKey, bNext ? TEXT("true") : TEXT("false")))
                                    {
                                        bPresenceDots = bNext;
                                        RefreshSession();
                                    }
                                    return FReply::Handled();
                                })
                            ]
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)
                        [
                            SNew(SScrollBox).Orientation(Orient_Horizontal)
                            .Visibility_Lambda([] { return FSession::Get().IsJoined() && !FSession::Get().Participants().IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed; })
                            + SScrollBox::Slot()[SAssignNew(PresenceUsers, SHorizontalBox)]
                        ]
                    ]
                ]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(9, 0, 9, 6)[Tabs]
            + SVerticalBox::Slot().FillHeight(1)[Pages.ToSharedRef()]
            + SVerticalBox::Slot().AutoHeight().Padding(9, 0, 9, 4)
            [
                MakeCodeTogetherAiRequest(TAttribute<EVisibility>::CreateLambda([this]
                {
                    AiDisplay.Refresh();
                    return AiDisplay.bBottom && Pages->GetActiveWidgetIndex() != 4 ? EVisibility::Visible : EVisibility::Collapsed;
                }))
            ]
        ]
    ];
    RegisterActiveTimer(0.25f, FWidgetActiveTimerDelegate::CreateSP(this, &SCodeTogetherPanel::PollProfile));
}

EActiveTimerReturnType SCodeTogetherPanel::PollProfile(double Now, float)
{
    if (Now >= NextProfileRefresh)
    {
        RefreshProfile();
        RefreshPingSettings();
        bPresenceDots = CodeTogether::FSharedPreferences::Local().ReadString(PresenceKey) == TEXT("true");
        NextProfileRefresh = Now + 1.0;
    }
    RefreshSession();
    RefreshAiAgents();

    return EActiveTimerReturnType::Continue;
}

void SCodeTogetherPanel::RefreshPingSettings()
{
    const auto& Preferences = CodeTogether::FSharedPreferences::Local();
    PingDuration = FMath::Clamp(Preferences.ReadNumber(PingDurationKey, 5), 0.5, 30.0);
    PingSize = FMath::Clamp(Preferences.ReadNumber(PingSizeKey, 1), 0.25, 3.0);
    bPingReducedMotion = Preferences.ReadBool(PingMotionKey, false);
}

void SCodeTogetherPanel::RefreshProfile()
{
    CodeTogether::FProfile Latest;
    Latest.Load();
    Profile.FavoriteColor = Latest.FavoriteColor;

    const TSharedPtr<SEditableTextBox> Field = ProfileName.Pin();
    if (!Field || Field->HasKeyboardFocus() || Field->HasFocusedDescendants() || Profile.DisplayName == Latest.DisplayName)
        return;

    Profile.DisplayName = MoveTemp(Latest.DisplayName);
    PublishName(Profile.DisplayName);
    Field->SetText(FText::FromString(Profile.DisplayName));
    Field->SetError(FText::GetEmpty());
}

TSharedRef<SWidget> SCodeTogetherPanel::BuildUser()
{
    TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
    TSharedRef<SVerticalBox> CardContent = AddCard(*Content, TEXT("Profile"));
    TSharedRef<SEditableTextBox> Name = SNew(SEditableTextBox).Style(&InputStyle()).Text(FText::FromString(Profile.DisplayName))
    .ToolTipText(Label(TEXT("Press Enter or leave the field to save locally.")))
    .OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type Commit)
    {
        const TSharedPtr<SEditableTextBox> Field = ProfileName.Pin();
        if (!Field || Commit == ETextCommit::OnCleared)
            return;
        FString Value = Text.ToString();
        if (!CodeTogether::NormalizeDisplayName(Value))
        {
            Field->SetError(Label(TEXT("Enter a display name between 1 and 64 characters.")));
            return;
        }
        if (Value != Profile.DisplayName && !CodeTogether::FSharedProfileStore::Local().SaveDisplayName(Value))
        {
            Field->SetError(Label(TEXT("Could not save the shared display name.")));
            return;
        }
        Profile.DisplayName = MoveTemp(Value);
        PublishName(Profile.DisplayName);
        Field->SetError(FText::GetEmpty());
        Field->SetText(FText::FromString(Profile.DisplayName));
    });
    ProfileName = Name;
    AddField(*CardContent, TEXT("Display Name"), Name);
    TSharedRef<STextBlock> ColorError = SNew(STextBlock)
        .Text(Label(TEXT("Could not save the shared favorite color."))).Visibility(EVisibility::Collapsed);
    const TConstArrayView<CodeTogether::FColorPreset> Palette = CodeTogether::GetPalette();
    CardContent->AddSlot().AutoHeight().Padding(0, 6, 0, 5)
    [
        SNew(STextBlock).Font(FAppStyle::GetFontStyle("BoldFont")).ColorAndOpacity(Foreground)
        .Text_Lambda([this] { return FText::Format(NSLOCTEXT("CodeTogether", "FavoriteColor", "Favorite Color: {0}"), Label(CodeTogether::GetPalette()[Profile.FavoriteColor].Name)); })
    ];
    constexpr int32 Columns = 5;
    for (int32 Start = 0; Start < Palette.Num(); Start += Columns)
    {
        TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
        CardContent->AddSlot().AutoHeight().HAlign(HAlign_Left)[Row];
        for (int32 Index = Start; Index < FMath::Min(Start + Columns, Palette.Num()); ++Index)
        {
            Row->AddSlot().AutoWidth().Padding(2)
            [
                SNew(SBox).WidthOverride(29).HeightOverride(29)
                [
                    SNew(SButton).ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder")).ContentPadding(0)
                    .HAlign(HAlign_Fill).VAlign(VAlign_Fill).ToolTipText(Label(Palette[Index].Name))
                .OnClicked_Lambda([this, Index, ColorError]
                {
                    const bool bSaved = CodeTogether::FSharedProfileStore::Local().SaveFavoriteColor(Index);
                    ColorError->SetVisibility(bSaved ? EVisibility::Collapsed : EVisibility::Visible);
                    if (bSaved)
                        Profile.FavoriteColor = Index;
                    return FReply::Handled();
                })
                    [
                        SNew(SBorder).Padding(3).BorderImage_Lambda([this, Index] { return Profile.FavoriteColor == Index ? &ActiveSwatch : &Swatch; })
                        [
                            SNew(SBorder).Padding(0).BorderImage(&Fill).BorderBackgroundColor(FLinearColor::FromSRGBColor(Palette[Index].Color))
                        ]
                    ]
                ]
            ];
        }
    }
    CardContent->AddSlot().AutoHeight()[ColorError];
    CardContent->AddSlot().AutoHeight().Padding(0, 8, 0, 0)
    [
        SNew(SBox).Visibility_Lambda([] { return FSession::Get().IsJoined() ? EVisibility::Visible : EVisibility::Collapsed; })
        [BuildSessionColors()]
    ];
    AddNote(*CardContent, TEXT("Your favorite color is used in the session when it’s available."));
    return Page(Content);
}

TSharedRef<SWidget> SCodeTogetherPanel::BuildConnection()
{
    TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
    const auto IdleCard = TAttribute<EVisibility>::CreateLambda([] { return FSession::Get().Phase() == TEXT("idle") ? EVisibility::Visible : EVisibility::Collapsed; });
    const auto Setup = AddCard(*Content, TEXT("Shared Perspective"), EVisibility::Visible, FSession::Get().HasRuntime());
    Setup->AddSlot().AutoHeight()
    [
        SNew(STextBlock).AutoWrapText(true).Text_Lambda([]
        {
            const FString& Folder = FSession::Get().SelectedRuntime();
            return Folder.IsEmpty() ? Label(TEXT("Locate Shared Perspective to host and join sessions.")) : FText::FromString(Folder);
        })
    ];
    AddAction(*Setup, TEXT("Locate Shared Perspective"), []
    {
        IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
        FString Folder;
        if (Desktop && Desktop->OpenDirectoryDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
            TEXT("Locate Shared Perspective"), FSession::Get().SelectedRuntime(), Folder))
            FSession::Get().SelectRuntime(Folder);
    });
    TSharedRef<SVerticalBox> Connection = AddCard(*Content, TEXT("Local Session"));
    Connection->AddSlot().AutoHeight()
    [
        SNew(STextBlock).Text_Lambda([]
        {
            const FSession& Session = FSession::Get();
            if (Session.IsJoined() || Session.IsAvailable())
                return FText::FromString(Session.ServerName() + (Session.IsJoined() ? TEXT(" · Connected in Unreal") : TEXT(" · Unreal has not joined")));
            return Session.Status();
        }).AutoWrapText(true)
    ];
    Connection->AddSlot().AutoHeight().HAlign(HAlign_Right).Padding(0, 4)
    [
        SNew(SButton).Text(Label(TEXT("Join Current Session"))).ButtonStyle(&ActionStyle(true)).ContentPadding(FMargin(10, 3))
        .Visibility_Lambda([] { return FSession::Get().IsAvailable() ? EVisibility::Visible : EVisibility::Collapsed; })
        .OnClicked_Lambda([this] { FSession::Get().Request(TEXT("join"), JoinOptions(Profile)); return FReply::Handled(); })
    ];
    Connection->AddSlot().AutoHeight().HAlign(HAlign_Right)
    [
        SNew(SButton).Text(Label(TEXT("Leave Session"))).ButtonStyle(&ActionStyle(false)).ContentPadding(FMargin(10, 3))
        .Visibility_Lambda([] { const FString Phase = FSession::Get().Phase(); return Phase == TEXT("active") || Phase == TEXT("joining") ? EVisibility::Visible : EVisibility::Collapsed; })
        .OnClicked_Lambda([] { auto& Session = FSession::Get(); Session.Request(Session.IsLocalHost() ? TEXT("stopHost") : TEXT("leave")); return FReply::Handled(); })
    ];
    Connection->AddSlot().AutoHeight()
    [
        SNew(STextBlock).Text_Lambda([] { return FText::FromString(FSession::Get().Error); }).AutoWrapText(true).ColorAndOpacity(Hex(TEXT("F7A99E")))
    ];

    TSharedRef<SVerticalBox> Join = AddCard(*Content, TEXT("Join by Address"), IdleCard);
    JoinAddressCard = Join;
    const auto Address = TextField(false, TEXT("Server hostname or IP address"));
    const auto Port = TextField();
    const auto Password = TextField(true);
    Port->SetText(Label(TEXT("8080")));
    const auto ChosenEndpoint = MakeShared<FString>();
    const auto ChosenAddress = MakeShared<FString>();
    SelectEndpoint = [this, Address, Port, Password, ChosenEndpoint, ChosenAddress](const FString& Url)
    {
        FString Scheme, Authority;
        if (!Url.Split(TEXT("://"), &Scheme, &Authority))
            return;
        int32 Path = INDEX_NONE;
        if (Authority.FindChar(TEXT('/'), Path))
            Authority.LeftInline(Path);
        FString Host, PortNumber;
        if (!Authority.Split(TEXT(":"), &Host, &PortNumber, ESearchCase::CaseSensitive, ESearchDir::FromEnd) || Host.EndsWith(TEXT("[")) || PortNumber.EndsWith(TEXT("]")))
        {
            Host = Authority;
            PortNumber = Scheme == TEXT("wss") ? TEXT("443") : TEXT("80");
        }
        Address->SetText(FText::FromString(Host));
        Port->SetText(FText::FromString(PortNumber));
        Password->SetText(FText::GetEmpty());
        *ChosenEndpoint = Url;
        FSession::TryMakeEndpoint(Host, FCString::Atoi(*PortNumber), *ChosenAddress);
        if (const auto Scroll = ConnectionScroll.Pin())
        {
            Scroll->ScrollDescendantIntoView(JoinAddressCard.Pin());
            FSlateApplication::Get().SetKeyboardFocus(Password);
        }
    };
    const FString LastEndpoint = CodeTogether::FSharedPreferences::Local().ReadString(TEXT("code-together.connection.last-endpoint"));
    if (!LastEndpoint.IsEmpty())
        SelectEndpoint(LastEndpoint);
    AddField(*Join, TEXT("Address"), Address);
    AddField(*Join, TEXT("Port"), Port);
    AddField(*Join, TEXT("Password"), Password);
    const auto Idle = TAttribute<bool>::CreateLambda([] { return FSession::Get().Phase() == TEXT("idle"); });
    AddAction(*Join, TEXT("Join Session"), [this, Address, Port, Password, ChosenEndpoint, ChosenAddress]
    {
        int32 Number = 0;
        FString Endpoint;
        FSession& Session = FSession::Get();
        if (!LexTryParseString(Number, *Port->GetText().ToString()) || !FSession::TryMakeEndpoint(Address->GetText().ToString(), Number, Endpoint))
        {
            Session.Error = TEXT("Enter a server address and a port between 1 and 65535.");
            return;
        }
        if (!Session.IsRunning())
        {
            Session.Error = TEXT("Locate Shared Perspective before joining.");
            return;
        }
        if (!ChosenEndpoint->IsEmpty() && Endpoint == *ChosenAddress)
            Endpoint = *ChosenEndpoint;
        CodeTogether::FSharedPreferences::Local().WriteString(TEXT("code-together.connection.last-endpoint"), Endpoint);
        TSharedRef<FJsonObject> Options = JoinOptions(Profile);
        Options->SetStringField(TEXT("url"), Endpoint);
        Options->SetStringField(TEXT("password"), Password->GetText().ToString());
        if (Session.Request(TEXT("join"), Options))
            Password->SetText(FText::GetEmpty());
    }, Idle);

    TSharedRef<SVerticalBox> Host = AddCard(*Content, TEXT("Host a Session"), IdleCard);
    const auto HostName = TextField();
    const auto HostPort = TextField();
    const auto HostPassword = TextField(true, TEXT("Optional. Leave blank to host without a password."));
    const auto HostLimit = TextField();
    HostName->SetText(Label(TEXT("Code Together Session")));
    HostPort->SetText(Label(TEXT("8080")));
    HostLimit->SetText(Label(TEXT("16")));
    AddField(*Host, TEXT("Session Name"), HostName);
    const auto HostSettings = AddCard(*Host, TEXT("Settings"));
    AddField(*HostSettings, TEXT("Port"), HostPort);
    AddField(*HostSettings, TEXT("Max Users"), UserLimit(HostLimit));
    AddField(*HostSettings, TEXT("Password"), HostPassword);
    const auto ScriptGrant = TextField(true, TEXT("Optional. IDE teammates use this token with Project Scope ID 1."));
    AddField(*HostSettings, TEXT("Script Grant Token"), ScriptGrant);
    const auto NeedsPassword = MakeShared<bool>(false);
    const auto StartHost = [this, HostName, HostPort, HostPassword, HostLimit, NeedsPassword, ScriptGrant]
    {
        int32 Number = 0;
        int32 MaxUsers = 0;
        FSession& Session = FSession::Get();
        const FString Name = HostName->GetText().ToString().TrimStartAndEnd();
        if (!LexTryParseString(Number, *HostPort->GetText().ToString()) || Number < 1 || Number > 65535 || Name.IsEmpty() || Name.Len() > 80 ||
            !LexTryParseString(MaxUsers, *HostLimit->GetText().ToString()) || MaxUsers < 2)
        {
            Session.Error = TEXT("Enter a session name, a valid port, and a maximum of at least two users.");
            return;
        }
        if (!Session.IsRunning())
        {
            Session.Error = TEXT("Locate Shared Perspective before hosting.");
            return;
        }
        const FString Password = HostPassword->GetText().ToString();
        if (*NeedsPassword && Password.IsEmpty())
        {
            Session.Error = TEXT("This session previously required a password. Enter one to rehost.");
            return;
        }
        TSharedRef<FJsonObject> Options = JoinOptions(Profile);
        Options->SetStringField(TEXT("name"), Name);
        Options->SetStringField(TEXT("password"), Password);
        Options->SetNumberField(TEXT("port"), Number);
        Options->SetNumberField(TEXT("maxUsers"), MaxUsers);
        Options->SetStringField(TEXT("scriptGrant"), ScriptGrant->GetText().ToString().TrimStartAndEnd());
        if (Session.Request(TEXT("host"), Options))
            HostPassword->SetText(FText::GetEmpty());
    };
    const auto CanHost = TAttribute<bool>::CreateLambda([]
    {
        const auto& Session = FSession::Get();
        const auto& Local = Session.List(TEXT("local"));
        return Session.IsRunning() && Session.Phase() == TEXT("idle") && !Session.HostedPort &&
            !Local.ContainsByPredicate([](const auto& Entry) { const auto Server = Entry->AsObject(); return Server && !Server->GetBoolField(TEXT("standalone")); });
    });
    Host->AddSlot().AutoHeight().HAlign(HAlign_Right).Padding(0, 3)
    [
        SNew(SButton).Text_Lambda([NeedsPassword] { return Label(*NeedsPassword ? TEXT("Rehost Session") : TEXT("Host Session")); })
        .IsEnabled(CanHost).ButtonStyle(&ActionStyle(true)).ContentPadding(FMargin(12, 3))
        .OnClicked_Lambda([StartHost] { StartHost(); return FReply::Handled(); })
    ];
    Host->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0, 3)
    [
        SNew(SButton).Text(Label(TEXT("Cancel Rehost"))).ButtonStyle(&ActionStyle(false)).ContentPadding(FMargin(12, 3))
        .Visibility_Lambda([NeedsPassword] { return *NeedsPassword ? EVisibility::Visible : EVisibility::Collapsed; })
        .OnClicked_Lambda([NeedsPassword, HostPassword]
        {
            *NeedsPassword = false;
            HostPassword->SetText(FText::GetEmpty());
            FSession::Get().Error.Reset();
            return FReply::Handled();
        })
    ];
    Rehost = [HostName, HostPort, HostLimit, HostPassword, NeedsPassword, StartHost, CanHost](const FJsonObject& Last)
    {
        auto& Session = FSession::Get();
        if (!CanHost.Get())
        {
            Session.Error = TEXT("Leave the current session and stop the local host before rehosting.");
            return;
        }
        HostName->SetText(FText::FromString(Last.GetStringField(TEXT("name"))));
        HostPort->SetText(FText::AsNumber(Last.GetIntegerField(TEXT("port")), &FNumberFormattingOptions::DefaultNoGrouping()));
        HostLimit->SetText(FText::AsNumber(Last.GetIntegerField(TEXT("maxUsers")), &FNumberFormattingOptions::DefaultNoGrouping()));
        HostPassword->SetText(FText::GetEmpty());
        *NeedsPassword = Last.GetBoolField(TEXT("passwordRequired"));
        if (*NeedsPassword)
            FSession::Get().Error = TEXT("This session previously required a password. Enter one to rehost.");
        else
            StartHost();
    };
    LocalServers = AddRows(*AddCard(*Content, TEXT("Local Servers")));
    Favorites = AddRows(*AddCard(*Content, TEXT("Favorites")));
    Recent = AddRows(*AddCard(*Content, TEXT("Recent Connections")));
    const auto Found = AddCard(*Content, TEXT("Shared Perspective"),
        TAttribute<EVisibility>::CreateLambda([] { return FSession::Get().HasRuntime() ? EVisibility::Visible : EVisibility::Collapsed; }));
    AddNote(*Found, TEXT("Runtime found. Used to host and join multiplayer sessions."));
    TSharedRef<SScrollBox> Scroll = SNew(SScrollBox) + SScrollBox::Slot().Padding(12, 4, 12, 12)[Content];
    ConnectionScroll = Scroll;
    return Scroll;
}

TSharedRef<SWidget> SCodeTogetherPanel::BuildSession()
{
    TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
    Roster = AddRows(*AddCard(*Content, TEXT("Participants")));
    TSharedRef<SVerticalBox> Settings = AddCard(*Content, TEXT("Session Settings"));
    const auto ReadOnly = AddRows(*Settings);
    ReadOnly->SetVisibility(TAttribute<EVisibility>::CreateLambda([] { return CanEditSession() ? EVisibility::Collapsed : EVisibility::Visible; }));
    AddField(*ReadOnly, TEXT("Session Name"), SNew(STextBlock).Text_Lambda([] { return FText::FromString(FSession::Get().ServerName()); }));
    AddField(*ReadOnly, TEXT("Max Users"), SNew(STextBlock).Text_Lambda([]
    {
        const FString& MaxUsers = FSession::Get().MaxUsers;
        return MaxUsers.IsEmpty() ? Label(TEXT("Unavailable")) : FText::FromString(MaxUsers);
    }));
    auto HostSettings = AddRows(*Settings);
    HostSettings->SetVisibility(TAttribute<EVisibility>::CreateLambda([] { return CanEditSession() ? EVisibility::Visible : EVisibility::Collapsed; }));
    const auto HostName = TextField();
    const auto HostLimit = TextField();
    const auto HostPassword = TextField(true);
    HostName->SetHintText(TAttribute<FText>::CreateLambda([] { return FText::FromString(FSession::Get().ServerName()); }));
    HostLimit->SetHintText(TAttribute<FText>::CreateLambda([] { return FText::FromString(FSession::Get().MaxUsers); }));
    const auto RemovePassword = MakeShared<bool>(false);
    AddField(*HostSettings, TEXT("Session Name"), HostName);
    AddField(*HostSettings, TEXT("Max Users"), UserLimit(HostLimit,
        TAttribute<int32>::CreateLambda([] { return FCString::Atoi(*FSession::Get().MaxUsers); })));
    HostSettings->AddSlot().AutoHeight().Padding(0, 2, 0, 4)
    [
        SNew(STextBlock).Text_Lambda([]
        {
            bool bProtected = false;
            const auto Record = FSession::Get().LocalHostRecord();
            if (!Record || !Record->TryGetBoolField(TEXT("passwordRequired"), bProtected))
                return FText::GetEmpty();
            return Label(bProtected ? TEXT("Password required") : TEXT("Open to join"));
        }).ColorAndOpacity(Hex(TEXT("AABBD5")))
    ];
    AddField(*HostSettings, TEXT("New Password"), HostPassword);
    AddSwitch(*HostSettings, TEXT("Remove Password"), TAttribute<bool>::CreateLambda([RemovePassword] { return *RemovePassword; }),
        FOnCheckStateChanged::CreateLambda([RemovePassword](ECheckBoxState State) { *RemovePassword = State == ECheckBoxState::Checked; }));
    AddAction(*HostSettings, TEXT("Save Session Settings"), [HostName, HostLimit, HostPassword, RemovePassword]
    {
        FSession& Session = FSession::Get();
        const FString Name = HostName->GetText().ToString().TrimStartAndEnd();
        const FString Limit = HostLimit->GetText().ToString().TrimStartAndEnd();
        const FString Password = HostPassword->GetText().ToString();
        int32 MaxUsers = 0;
        if (!LexTryParseString(MaxUsers, *(Limit.IsEmpty() ? Session.MaxUsers : Limit)) || MaxUsers < 2)
        {
            Session.Error = TEXT("Enter a maximum of at least two users.");
            return;
        }
        const auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("name"), Name.IsEmpty() ? Session.ServerName() : Name);
        Data->SetNumberField(TEXT("maxUsers"), MaxUsers);
        if (*RemovePassword || !Password.IsEmpty())
            Data->SetStringField(TEXT("password"), *RemovePassword ? FString() : Password);
        if (Session.Request(TEXT("hostSettings"), Data))
        {
            HostName->SetText(FText::GetEmpty());
            HostLimit->SetText(FText::GetEmpty());
            HostPassword->SetText(FText::GetEmpty());
            *RemovePassword = false;
        }
    });
    Settings->AddSlot().AutoHeight()[SNew(STextBlock).Text_Lambda([] { return FText::FromString(FSession::Get().Error); }).AutoWrapText(true)];
    const auto SceneCard = AddCard(*Content, TEXT("Scene"), TAttribute<EVisibility>::CreateLambda([]
    {
        return FSession::Get().SupportsSceneGuides() ? EVisibility::Visible : EVisibility::Collapsed;
    }));
    const auto Sync = AddCard(*SceneCard, TEXT("Sync Settings"));
    AddField(*Sync, TEXT("Sync Mode"), Choice({ TEXT("Active"), TEXT("Discrete"), TEXT("On Join"), TEXT("Off") },
        CodeTogether::SceneSyncMode(), [](int32 Mode) { CodeTogether::SetSceneSyncMode(Mode); }));
    AddSwitch(*Sync, TEXT("Review Scene Overrides"), TAttribute<bool>::CreateLambda([] { return CodeTogether::ReviewSceneOverrides(); }),
        FOnCheckStateChanged::CreateLambda([](ECheckBoxState State) { CodeTogether::SetReviewSceneOverrides(State == ECheckBoxState::Checked); }));
    Sync->AddSlot().AutoHeight().Padding(0, 4)
    [
        SNew(SButton).Text_Lambda([] { return Label(CodeTogether::IsSceneAuthority() ? TEXT("Sync Scene") : TEXT("Review Scene Update")); })
        .ButtonStyle(&ActionStyle(true)).HAlign(HAlign_Center)
        .IsEnabled_Lambda([] { return CodeTogether::CanRequestSceneSync(); })
        .OnClicked_Lambda([] { CodeTogether::RequestSceneSync(); return FReply::Handled(); })
    ];
    Sync->AddSlot().AutoHeight()[SNew(STextBlock).Text_Lambda([] { return CodeTogether::SceneSyncStatus(); }).AutoWrapText(true)];
    const auto Review = AddRows(*Sync);
    Review->SetVisibility(TAttribute<EVisibility>::CreateLambda([] { return CodeTogether::HasSceneReview() ? EVisibility::Visible : EVisibility::Collapsed; }));
    Review->AddSlot().AutoHeight().Padding(0, 4)
    [
        SNew(SBox).MaxDesiredHeight(160)
        [
            SNew(SScrollBox)
            + SScrollBox::Slot()[SNew(STextBlock).Text_Lambda([] { return CodeTogether::SceneSyncReviewDetails(); }).AutoWrapText(true)]
        ]
    ];
    AddAction(*Review, TEXT("Apply Scene Update"), [] { CodeTogether::ApplySceneSync(); });
    AddAction(*Review, TEXT("Dismiss"), [] { CodeTogether::DismissSceneSync(); });
    SceneActivity = AddRows(*AddCard(*SceneCard, TEXT("Scene Activity")));
    Permissions = AddRows(*AddCard(*Content, TEXT("Permissions")));
    const auto ShowAccess = TAttribute<EVisibility>::CreateLambda([]
    {
        const auto& Moderation = FSession::Get().Moderation;
        if (Moderation)
        {
            const FString Role = Moderation->GetStringField(TEXT("role"));
            if (Role == TEXT("owner") || Role == TEXT("admin"))
                return EVisibility::Visible;
        }
        return EVisibility::Collapsed;
    });
    AccessLists[0] = AddRows(*AddCard(*Content, TEXT("Allow List"), ShowAccess, true));
    AccessLists[1] = AddRows(*AddCard(*Content, TEXT("Deny List"), ShowAccess, true));
    AccessLists[2] = AddRows(*AddCard(*Content, TEXT("Active Bans"), ShowAccess, true));
    return Page(Content);
}

TSharedRef<SWidget> SCodeTogetherPanel::BuildSessionColors()
{
    TSharedRef<SVerticalBox> Colors = SNew(SVerticalBox);
    Colors->SetEnabled(TAttribute<bool>::CreateLambda([] { return FSession::Get().IsJoined(); }));
    Colors->AddSlot().AutoHeight()
    [
        SNew(STextBlock).ColorAndOpacity(Foreground).Text_Lambda([]
        {
            const FSession& Session = FSession::Get();
            const FString& Current = Session.SessionColor();
            const auto Palette = CodeTogether::GetPalette();
            for (int32 I = 0; I < Palette.Num(); ++I)
            {
                if (Current.Equals(ColorId(I), ESearchCase::IgnoreCase))
                    return FText::FromString(FString(TEXT("Session Color: ")) + Palette[I].Name);
            }
            return Current.IsEmpty() ? Label(TEXT("Session Color")) : FText::FromString(Current);
        })
    ];
    const auto Palette = CodeTogether::GetPalette();
    for (int32 Start = 0; Start < Palette.Num(); Start += 5)
    {
        TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
        Colors->AddSlot().AutoHeight()[Row];
        for (int32 Index = Start; Index < FMath::Min(Start + 5, Palette.Num()); ++Index)
        {
            const FString Color = ColorId(Index);
            Row->AddSlot().AutoWidth().Padding(2)
            [
                SNew(SBox).WidthOverride(29).HeightOverride(29)
                [
                    SNew(SButton).ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder")).ContentPadding(0)
                    .HAlign(HAlign_Fill).VAlign(VAlign_Fill).ToolTipText(Label(Palette[Index].Name))
                    .IsEnabled_Lambda([Color] { return FSession::Get().IsColorAvailable(Color); })
                    .OnClicked_Lambda([Color]
                    {
                        TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
                        Data->SetStringField(TEXT("color"), Color);
                        FSession::Get().Send(TEXT("user.profile.update"), TEXT("server"), Data);
                        return FReply::Handled();
                    })
                    [
                        SNew(SBorder).Padding(3).BorderImage_Lambda([Color]
                        {
                            const FSession& Session = FSession::Get();
                            return Session.SessionColor().Equals(Color, ESearchCase::IgnoreCase) ? &ActiveSwatch : &Swatch;
                        })
                        [
                            SNew(SBorder).Padding(0).BorderImage(&Fill).BorderBackgroundColor_Lambda([Color, Preset = Palette[Index].Color]
                            {
                                return FSession::Get().IsColorAvailable(Color) ? FLinearColor::FromSRGBColor(Preset) : Hex(TEXT("5C626C"));
                            })
                        ]
                    ]
                ]
            ];
        }
    }
    return Colors;
}

TSharedRef<SWidget> SCodeTogetherPanel::BuildChat()
{
    TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
    TSharedRef<SVerticalBox> Chat = AddCard(*Content, TEXT("Chat"));
    ChatHistory = AddRows(*Chat);
    Chat->AddSlot().AutoHeight()[CodeTogether::MakePingHistory(true)];
    Chat->AddSlot().AutoHeight()
    [
        SAssignNew(ChatComposer, SEditableTextBox).Style(&InputStyle()).HintText(Label(TEXT("Message")))
        .IsEnabled_Lambda([] { return FSession::Get().IsJoined(); })
        .OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type Commit) { if (Commit == ETextCommit::OnEnter) SendChat(); })
    ];
    AddAction(*Chat, TEXT("Send"), [this] { SendChat(); },
        TAttribute<bool>::CreateLambda([] { return FSession::Get().IsJoined(); }));
    return Page(Content);
}

void SCodeTogetherPanel::SendChat()
{
    FSession& Session = FSession::Get();
    const FString Message = ChatComposer->GetText().ToString().TrimStartAndEnd();
    if (Message.IsEmpty() || Message.Len() > 4000 || !Session.IsJoined())
        return;
    const auto Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("text"), Message);
    if (Session.Send(TEXT("chat.message"), TEXT("all"), Data))
        ChatComposer->SetText(FText::GetEmpty());
}

void SCodeTogetherPanel::RefreshSession()
{
    FSession& Session = FSession::Get();
    if (Pages->GetActiveWidgetIndex() == 2 && Session.Phase() != TEXT("active"))
        Pages->SetActiveWidgetIndex(1);
    const bool bJoined = Session.IsJoined();
    if (LastPresenceUsers != Session.Participants() || PresenceLocalUser != Session.UserId || bLastPresenceDots != bPresenceDots || bLastPresenceJoined != bJoined)
    {
        LastPresenceUsers = Session.Participants();
        PresenceLocalUser = Session.UserId;
        bLastPresenceDots = bPresenceDots;
        bLastPresenceJoined = bJoined;
        PresenceUsers->ClearChildren();
        for (int32 Index = 0; bJoined && Index < LastPresenceUsers.Num(); ++Index)
        {
            const auto User = LastPresenceUsers[Index]->AsObject();
            if (!User)
                continue;
            FString HexColor;
            User->TryGetStringField(TEXT("color"), HexColor);
            const FLinearColor Color = HexColor.IsEmpty() ? FLinearColor::White : Hex(*HexColor);
            const FString Activity = User->GetStringField(TEXT("activity"));
            FString Name = User->GetStringField(TEXT("username"));
            if (User->GetIntegerField(TEXT("userId")) == Session.UserId)
                Name += TEXT(" (You)");
            if (bPresenceDots)
            {
                PresenceUsers->AddSlot().AutoWidth().Padding(0, 0, 7, 0)
                [
                    SNew(STextBlock).Text(FText::FromString(TEXT("● ") + Name)).ColorAndOpacity(Color)
                    .ToolTipText(FText::FromString(ActivityLabel(Activity)))
                ];
                continue;
            }
            PresenceUsers->AddSlot().AutoWidth().Padding(0, 0, 5, 0)
            [
                SNew(SBox).WidthOverride(112)
                [
                    SNew(SBorder).BorderImage(&Tab).Padding(FMargin(4, 2))
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[SNew(SPresenceSprite, Activity, Color)]
                        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[SNew(STextBlock).Text(FText::FromString(Name)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
                        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[SNew(STextBlock).Text(FText::FromString(ActivityLabel(Activity))).ColorAndOpacity(Hex(TEXT("AABBD5")))]
                    ]
                ]
            ];
        }
    }
    if (SessionRevision == Session.Revision)
        return;
    SessionRevision = Session.Revision;
    const auto FillSaved = [this, &Session](SVerticalBox& Rows, const TCHAR* Key, bool bFavorited)
    {
        Rows.ClearChildren();
        const auto& Entries = Session.List(Key);
        if (Entries.IsEmpty())
            AddNote(Rows, bFavorited ? TEXT("No favorites saved.") : TEXT("No recent connections."));
        for (int32 I = 0; I < Entries.Num(); ++I)
        {
            const auto Entry = Entries[I]->AsObject();
            if (!Entry)
                continue;
            const FString Url = Entry->GetStringField(TEXT("url"));
            const FString Name = Entry->GetStringField(TEXT("name"));
            const auto Online = Session.OnlineServer(Url);
            const auto History = Session.HostedHistory(Entry->GetStringField(TEXT("sessionId")));
            int32 UserCount = 0;
            FString Status = Online ? TEXT("Online") : TEXT("Offline");
            if (Online && Online->TryGetNumberField(TEXT("userCount"), UserCount))
                Status += FString::Printf(TEXT(" · %d connected"), UserCount);
            const auto Actions = SNew(SHorizontalBox);
            Rows.AddSlot().AutoHeight().Padding(0, 2)
            [
                SNew(SBorder).BorderImage(&Tab).Padding(FMargin(6, 3))
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                    [
                        SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(8, 2))
                        + SWrapBox::Slot()[SNew(STextBlock).Text(FText::FromString(Name)).ToolTipText(FText::FromString(Url))]
                        + SWrapBox::Slot()
                        [
                            SNew(STextBlock).Text(FText::FromString(TEXT("● ") + Status)).ColorAndOpacity(Online ? Hex(TEXT("92D9A0")) : Hex(TEXT("F5A09B")))
                        ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Actions]
                ]
            ];
            const auto AddRowButton = [Actions](const TCHAR* Text, TFunction<void()> Action, bool bRequiresIdle)
            {
                Actions->AddSlot().AutoWidth().Padding(2, 0)
                [
                    SNew(SButton).Text(Label(Text)).ButtonStyle(&ActionStyle(false)).ContentPadding(FMargin(5, 2))
                    .IsEnabled_Lambda([bRequiresIdle] { return !bRequiresIdle || FSession::Get().Phase() == TEXT("idle"); })
                    .OnClicked_Lambda([Action = MoveTemp(Action)] { Action(); return FReply::Handled(); })
                ];
            };
            if (History)
                AddRowButton(TEXT("Rehost"), [this, History] { Rehost(*History); }, false);
            else
                AddRowButton(TEXT("Select"), [this, Url] { SelectEndpoint(Url); }, true);
            const bool bAlreadyFavorite = Session.List(TEXT("favorites")).ContainsByPredicate([&Url](const auto& Value)
            {
                const auto Saved = Value->AsObject();
                return Saved && Saved->GetStringField(TEXT("url")) == Url;
            });
            if (bFavorited || !bAlreadyFavorite)
                AddRowButton(bFavorited ? TEXT("Unfavorite") : TEXT("Favorite"), [Entry, bFavorited] { FSession::Get().Favorite(Entry, !bFavorited); }, false);
            if (!bFavorited)
                AddRowButton(TEXT("Forget"), [Url]
                {
                    auto Data = MakeShared<FJsonObject>();
                    Data->SetStringField(TEXT("url"), Url);
                    FSession::Get().Request(TEXT("forget"), Data);
                }, false);
        }
    };
    if (SavedRevision != Session.SavedRevision)
    {
        SavedRevision = Session.SavedRevision;
        FillSaved(*Favorites, TEXT("favorites"), true);
        FillSaved(*Recent, TEXT("visited"), false);
        LocalServers->ClearChildren();
        const auto& Servers = Session.List(TEXT("local"));
        if (Servers.IsEmpty())
            AddNote(*LocalServers, TEXT("No local servers running."));
        for (int32 Index = 0; Index < Servers.Num(); ++Index)
        {
            const auto Server = Servers[Index]->AsObject();
            if (!Server)
                continue;
            const FString Url = Server->GetStringField(TEXT("url"));
            const bool bStandalone = Server->GetBoolField(TEXT("standalone"));
            const FString Description = FString::Printf(TEXT("%s / %s / Running on port %d"), *Server->GetStringField(TEXT("name")),
                bStandalone ? TEXT("Standalone") : TEXT("Hosted"), Server->GetIntegerField(TEXT("port")));
            AddNote(*LocalServers, *Description);
            const auto Password = TextField(true);
            AddField(*LocalServers, TEXT("Password"), Password);
            AddAction(*LocalServers, TEXT("Join Local Server"), [this, Url, Password]
            {
                auto Data = JoinOptions(Profile);
                Data->SetStringField(TEXT("url"), Url);
                Data->SetStringField(TEXT("password"), Password->GetText().ToString());
                if (FSession::Get().Request(TEXT("join"), Data))
                    Password->SetText(FText::GetEmpty());
            }, TAttribute<bool>::CreateLambda([] { return FSession::Get().Phase() == TEXT("idle"); }));
            bool bOwn = false;
            FString Managed;
            Server->TryGetBoolField(TEXT("own"), bOwn);
            if (bOwn || Server->TryGetStringField(TEXT("managedId"), Managed))
                AddAction(*LocalServers, TEXT("Stop Server"), [bOwn, Managed]
                {
                    auto Data = MakeShared<FJsonObject>();
                    Data->SetStringField(TEXT("id"), Managed);
                    FSession::Get().Request(bOwn ? TEXT("stopHost") : TEXT("stopManaged"), Data);
                });
        }
    }
    Roster->ClearChildren();
    if (!Session.IsJoined())
        AddNote(*Roster, TEXT("Join a session to see participants and their current apps."));
    const auto& Users = Session.Participants();
    for (int32 I = 0; Session.IsJoined() && I < Users.Num(); ++I)
    {
        const auto User = Users[I]->AsObject();
        if (!User)
            continue;
        FString Color;
        User->TryGetStringField(TEXT("color"), Color);
        FString Name = User->GetStringField(TEXT("username"));
        const bool bLocal = User->GetIntegerField(TEXT("userId")) == Session.UserId;
        if (bLocal)
            Name += TEXT(" (You)");
        TArray<FString> Apps;
        const TArray<TSharedPtr<FJsonValue>>* Clients = nullptr;
        if (User->TryGetArrayField(TEXT("clients"), Clients))
        {
            for (int32 J = 0; J < Clients->Num(); ++J)
            {
                if (const auto Client = (*Clients)[J]->AsObject())
                    Apps.AddUnique(Client->GetStringField(TEXT("ownerApp")));
            }
        }
        auto Row = SNew(SBorder).BorderImage(&Tab).Padding(FMargin(7, 4))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 7, 0)
            [SNew(STextBlock).Text(Label(TEXT("●"))).ColorAndOpacity(Color.IsEmpty() ? Foreground : FSlateColor(Hex(*Color)))]
            + SHorizontalBox::Slot().FillWidth(1)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Name))]
                + SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(FString::Join(Apps, TEXT(", "))))]
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [SNew(STextBlock).Text(FText::FromString(ActivityLabel(User->GetStringField(TEXT("activity")))))]
        ];
        if (bLocal)
            Roster->AddSlot().AutoHeight().Padding(0, 3)
            [
                SNew(SComboButton).ToolTipText(Label(TEXT("Change your session color"))).HasDownArrow(false).ContentPadding(0).ButtonContent()[Row]
                .OnGetMenuContent_Lambda([this] { return SNew(SBorder).Padding(8)[BuildSessionColors()]; })
            ];
        else
        {
            Roster->AddSlot().AutoHeight().Padding(0, 3)[Row];
            if (User->GetStringField(TEXT("participantKind")) != TEXT("agent"))
            {
                const int32 UserId = User->GetIntegerField(TEXT("userId"));
                AddAction(*Roster, CodeTogether::FollowedDeveloper() == UserId ? TEXT("Stop Following") : TEXT("Follow Developer"),
                    [UserId] { CodeTogether::ToggleDeveloperFollow(UserId); });
                Roster->AddSlot().AutoHeight()
                [
                    SNew(STextBlock).Text_Lambda([UserId]
                    {
                        return CodeTogether::FollowedDeveloper() == UserId ? FText::FromString(CodeTogether::DeveloperFollowStatus()) : FText::GetEmpty();
                    }).Visibility_Lambda([UserId] { return CodeTogether::FollowedDeveloper() == UserId ? EVisibility::Visible : EVisibility::Collapsed; })
                ];
            }
        }
    }
    if (Session.Phase() == TEXT("active"))
    {
        const bool bLocalHost = Session.IsLocalHost() || Session.LocalHostRecord().IsValid();
        AddNote(*Roster, *(Session.ServerName() + (bLocalHost ? TEXT(" · Hosting on this computer") : FString())));
        if (Session.IsAvailable())
            AddAction(*Roster, TEXT("Join Current Session"), [this] { FSession::Get().Request(TEXT("join"), JoinOptions(Profile)); });
        AddAction(*Roster, bLocalHost ? TEXT("End Hosted Session") : TEXT("Leave Session"),
            [] { auto& Current = FSession::Get(); Current.Request(Current.IsLocalHost() ? TEXT("stopHost") : TEXT("leave")); });
    }
    SceneActivity->ClearChildren();
    if (Session.SceneActivity.IsEmpty())
        AddNote(*SceneActivity, TEXT("Open a saved map to share scene activity."));
    for (int32 Index = 0; Index < Session.SceneActivity.Num(); ++Index)
    {
        const auto Item = Session.SceneActivity[Index]->AsObject();
        if (!Item)
            continue;
        const int32 Id = Item->GetIntegerField(TEXT("userId"));
        const FString Map = Item->GetStringField(TEXT("map"));
        if (Map.IsEmpty())
            continue;
        const auto* Match = Users.FindByPredicate([Id](const auto& Value)
        { const auto User = Value->AsObject(); return User && User->GetIntegerField(TEXT("userId")) == Id; });
        if (Match)
            AddNote(*SceneActivity, *((*Match)->AsObject()->GetStringField(TEXT("username")) + TEXT(" · ") + Map));
    }
    Permissions->ClearChildren();
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(AccessLists); ++Index)
        AccessLists[Index]->ClearChildren();
    if (Session.IsJoined() && Session.Moderation)
    {
        const FString Role = Session.Moderation->GetStringField(TEXT("role"));
        AddNote(*Permissions, *(TEXT("Your role: ") + Role));
        const TArray<TSharedPtr<FJsonValue>>* Members = nullptr;
        if ((Role == TEXT("owner") || Role == TEXT("admin")) && Session.Moderation->TryGetArrayField(TEXT("members"), Members))
        {
            for (int32 I = 0; I < Members->Num(); ++I)
            {
                const auto Member = (*Members)[I]->AsObject();
                if (!Member || Member->GetBoolField(TEXT("isLocal")))
                    continue;
                const FString MemberRole = Member->GetStringField(TEXT("role"));
                if (MemberRole == TEXT("owner") || (Role == TEXT("admin") && MemberRole == TEXT("admin")))
                    continue;
                const FString Id = Member->GetStringField(TEXT("memberId"));
                AddNote(*Permissions, *Member->GetStringField(TEXT("name")));
                AddAction(*Permissions, TEXT("Allow"), [Id] { Moderate(TEXT("allow"), Id); });
                Permissions->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0, 3)
                [
                    SNew(SComboButton).ButtonContent()[SNew(STextBlock).Text(Label(TEXT("Ban")))]
                    .OnGetMenuContent_Lambda([Id]
                    {
                        auto Options = SNew(SVerticalBox);
                        AddAction(*Options, TEXT("1 Hour"), [Id] { Moderate(TEXT("ban"), Id, nullptr, TEXT("hour")); });
                        AddAction(*Options, TEXT("1 Day"), [Id] { Moderate(TEXT("ban"), Id, nullptr, TEXT("day")); });
                        AddAction(*Options, TEXT("1 Week"), [Id] { Moderate(TEXT("ban"), Id, nullptr, TEXT("week")); });
                        AddAction(*Options, TEXT("30 Days"), [Id] { Moderate(TEXT("ban"), Id, nullptr, TEXT("month")); });
                        AddAction(*Options, TEXT("Permanent"), [Id] { Moderate(TEXT("ban"), Id, nullptr, TEXT("permanent")); });
                        return Options;
                    })
                ];
                if (Role == TEXT("owner"))
                    AddAction(*Permissions, MemberRole == TEXT("admin") ? TEXT("Remove Admin") : TEXT("Make Admin"),
                        [Id, MemberRole] { Moderate(MemberRole == TEXT("admin") ? TEXT("demote") : TEXT("promote"), Id); });
            }
        }
        if (Role == TEXT("owner") || Role == TEXT("admin"))
        {
            static constexpr const TCHAR* Lists[] = { TEXT("allowList"), TEXT("denyList"), TEXT("bans") };
            for (int32 List = 0; List < UE_ARRAY_COUNT(Lists); ++List)
            {
                const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
                if (!Session.Moderation->TryGetArrayField(Lists[List], Entries) || Entries->IsEmpty())
                {
                    AddNote(*AccessLists[List], TEXT("No entries."));
                    continue;
                }
                for (int32 I = 0; I < Entries->Num(); ++I)
                {
                    const auto Entry = (*Entries)[I]->AsObject();
                    if (!Entry)
                        continue;
                    const FString Id = Entry->GetStringField(TEXT("memberId"));
                    AddNote(*AccessLists[List], *Entry->GetStringField(TEXT("name")));
                    const bool bLocal = Members && Members->ContainsByPredicate([&Id](const auto& Value)
                    {
                        const auto Member = Value->AsObject();
                        return Member && Member->GetBoolField(TEXT("isLocal")) && Member->GetStringField(TEXT("memberId")) == Id;
                    });
                    if (!bLocal)
                        AddAction(*AccessLists[List], TEXT("Remove"), [Id, Key = Lists[List]] { Moderate(TEXT("remove"), Id, Key); });
                }
            }
        }
    }
    else
        AddNote(*Permissions, TEXT("Session roles will appear here when the server publishes them."));
    ChatHistory->ClearChildren();
    if (!Session.IsJoined())
        AddNote(*ChatHistory, TEXT("Join a session to chat across connected IDEs and engines."));
    const auto& Transcript = Session.Transcript();
    for (int32 I = 0; I < Transcript.Num(); ++I)
        AddNote(*ChatHistory, *Transcript[I]);
}

bool CodeTogetherSceneAiEnabled()
{
    AiDisplay.Refresh();
    return AiDisplay.bScene;
}

TSharedRef<SWidget> MakeCodeTogetherAiRequest(TAttribute<EVisibility> Visibility)
{
    const auto Root = SNew(SVerticalBox).Visibility_Lambda([Visibility]
    {
        return Visibility.Get(EVisibility::Visible) == EVisibility::Visible && !FSession::Get().PrimaryAiAgent().IsEmpty()
            ? EVisibility::Visible : EVisibility::Collapsed;
    });
    const auto Request = AddCard(*Root, TEXT("AI Request"));
    const auto Prompt = SNew(SMultiLineEditableTextBox).Style(&InputStyle()).HintText(Label(TEXT("Message the primary agent")));
    Request->AddSlot().AutoHeight()[SNew(SBox).MinDesiredHeight(42)[Prompt]];
    AddAction(*Request, TEXT("Send"), [Prompt]
    {
        const FString Message = Prompt->GetText().ToString().TrimStartAndEnd();
        const FString Agent = FSession::Get().PrimaryAiAgent();
        if (!Agent.IsEmpty() && !Message.IsEmpty() && FSession::Get().AskAgent(Agent, Message)) Prompt->SetText(FText::GetEmpty());
    });
    Request->AddSlot().AutoHeight()
    [
        SNew(SBox).MaxDesiredHeight(100)
        [
            SNew(SScrollBox) + SScrollBox::Slot()
            [
                SNew(STextBlock).AutoWrapText(true).Text_Lambda([]
                {
                    const auto& Session = FSession::Get();
                    return FText::FromString(Session.AiReply.IsEmpty() ? Session.AiFeedback : Session.AiReply);
                })
            ]
        ]
    ];
    return Root;
}

TSharedRef<SWidget> SCodeTogetherPanel::BuildAI()
{
    auto Content = SNew(SVerticalBox);
    Content->AddSlot().AutoHeight()[MakeCodeTogetherAiRequest(EVisibility::Visible)];
    const auto Workspace = AddCard(*Content, TEXT("AI Workspace"));
    const auto WorkspaceDetail = []
    {
        const auto& Session = FSession::Get();
        const auto& Current = Session.AiWorkspace();
        if (!Current || !Current->GetBoolField(TEXT("connected")))
            return Session.IsJoined() ? Label(TEXT("The session host can share its agents.")) : FText::GetEmpty();
        return FText::FromString(Current->GetStringField(TEXT("name")) +
            (Session.UsesSharedAiWorkspace() ? TEXT(" · Shared by the session host") : TEXT("")));
    };
    Workspace->AddSlot().AutoHeight()
    [
        SNew(STextBlock).AutoWrapText(true).Text_Lambda(WorkspaceDetail)
        .Visibility_Lambda([WorkspaceDetail] { return WorkspaceDetail().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
    ];
    Workspace->AddSlot().AutoHeight().Padding(0, 4)
    [
        SNew(STextBlock).AutoWrapText(true).Text_Lambda([]
        {
            return FText::FromString(FString(TEXT("Connector: ")) + FSession::Get().AiConnectorState());
        })
    ];
    const auto ConnectorActions = AddRows(*Workspace);
    AddAction(*ConnectorActions, TEXT("Resync Workspace"), [] { FSession::Get().AiRequest(TEXT("aiResync")); },
        TAttribute<bool>::CreateLambda([] { return FSession::Get().HasLocalAiWorkspace() || FSession::Get().IsJoined() ||
            FSession::Get().AiConnectorState() == TEXT("Offline"); }));
    const auto SetupActions = AddRows(*Workspace);
    const auto CopySetupRequest = []
    {
        const FString Prompt = TEXT("Set up Code Together AI for my Unreal project at ") + FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()) +
            TEXT(". Ask which editor or IDE adapters I want to connect, and whether I want API chat, local chat, or a coding agent. ") +
            TEXT("Ask which providers and model IDs to use, nicknames, Off or On Request mode, and whether Codex may edit project files. ") +
            TEXT("Use the Code Together connector in cli/agent-connector.mjs. Help me start or attach the Unreal workspace and configure the agents. ") +
            TEXT("Keep credentials out of chat and source control. Verify the workspace and agent readiness without sending a model request. ") +
            TEXT("Tell me which provider sign-in or editor action still needs me. Ask before sharing the workspace with a session.");
        FPlatformApplicationMisc::ClipboardCopy(*Prompt);
        FSession::Get().AiFeedback = TEXT("Setup request copied. Paste it into ChatGPT Work with this project open.");
    };
    const auto StartLocal = []
    {
        FString Script = FindAgentConnector();
        if (Script.IsEmpty())
        {
            IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
            TArray<FString> Files;
            if (!Desktop || !Desktop->OpenFileDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
                TEXT("Locate agent-connector.mjs"), FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), TEXT(""),
                TEXT("Code Together connector (*.mjs)|*.mjs"), 0, Files) || Files.IsEmpty())
                return false;
            Script = Files[0];
        }
        const auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("script"), Script);
        return FSession::Get().AiRequest(TEXT("aiStart"), Data);
    };
    const auto CanAttach = []
    {
        const auto& Session = FSession::Get();
        return !Session.HasLocalAiWorkspace() && Session.AiConnectorState() != TEXT("Offline");
    };
    const auto CanStop = [] { return FSession::Get().CanStopAiConnector(); };
    ConnectorActions->AddSlot().AutoHeight().HAlign(HAlign_Right).Padding(0, 3)
    [
        SNew(SButton).ContentPadding(FMargin(12, 3)).ButtonStyle(&ActionStyle(true)).ForegroundColor(Foreground)
        .Text_Lambda([CanStop] { return Label(CanStop() ? TEXT("Stop Connector") : TEXT("Start Local Workspace")); })
        .Visibility_Lambda([CanStop, CanAttach]
        {
            return CanStop() || CanAttach() ? EVisibility::Visible : EVisibility::Collapsed;
        })
        .OnClicked_Lambda([CanStop, StartLocal]
        {
            if (CanStop())
            {
                auto Data = MakeShared<FJsonObject>();
                Data->SetStringField(TEXT("script"), FindAgentConnector());
                FSession::Get().AiRequest(TEXT("aiStopConnector"), Data);
            }
            else StartLocal();
            return FReply::Handled();
        })
    ];
    const auto JoinActions = AddRows(*ConnectorActions);
    JoinActions->SetVisibility(TAttribute<EVisibility>::CreateLambda([CanAttach]
    {
        return CanAttach() ? EVisibility::Visible : EVisibility::Collapsed;
    }));
    AddAction(*JoinActions, TEXT("Join Existing Workspace"), []
    {
        auto& Session = FSession::Get();
        Session.bShowManualAiAttachment = false;
        auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("script"), FindAgentConnector());
        if (!Session.AiRequest(TEXT("aiAutoAttach"), Data)) Session.bShowManualAiAttachment = true;
    });
    const auto Attach = AddRows(*JoinActions);
    Attach->SetVisibility(TAttribute<EVisibility>::CreateLambda([]
    {
        return FSession::Get().bShowManualAiAttachment ? EVisibility::Visible : EVisibility::Collapsed;
    }));
    const auto Url = TextField();
    const auto Token = TextField(true);
    AddField(*Attach, TEXT("Workspace URL"), Url);
    AddField(*Attach, TEXT("Attachment Token"), Token);
    AddAction(*Attach, TEXT("Connect"), [Url, Token]
    {
        auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("url"), Url->GetText().ToString().TrimStartAndEnd());
        Data->SetStringField(TEXT("token"), Token->GetText().ToString().TrimStartAndEnd());
        if (FSession::Get().AiRequest(TEXT("aiAttach"), Data))
            Token->SetText(FText::GetEmpty());
    }, TAttribute<bool>::CreateLambda(CanAttach));
    AddAction(*SetupActions, TEXT("Copy Setup Request for Work"), CopySetupRequest);
    const auto Manual = AddCard(*Workspace, TEXT("Manual Setup"), EVisibility::Visible, true);
    AddAction(*Manual, TEXT("Check Codex Sign-in"), []
    {
        auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("script"), FindAgentConnector());
        FSession::Get().AiRequest(TEXT("aiVerifyCodex"), Data);
    });
    AddAction(*Manual, TEXT("Import Saved Unity Agents"), []
    {
        FString Json;
        TArray<TSharedPtr<FJsonValue>> Profiles;
        if (!CodeTogether::FSharedPreferences::Local().ReadJson(TEXT("code-together.ai.agents"), Json) ||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Profiles) || Profiles.IsEmpty())
        {
            FSession::Get().AiFeedback = TEXT("No saved Unity agent profiles were found on this computer.");
            return;
        }
        auto Data = MakeShared<FJsonObject>();
        Data->SetArrayField(TEXT("profiles"), Profiles);
        FSession::Get().AiRequest(TEXT("aiImportUnity"), Data);
    }, TAttribute<bool>::CreateLambda([] { return AiEditable(); }));
    AddAction(*Manual, TEXT("Disconnect Workspace"), [] { FSession::Get().AiRequest(TEXT("aiStop")); },
        TAttribute<bool>::CreateLambda([] { return FSession::Get().HasLocalAiWorkspace(); }));
    const auto Keys = AddCard(*Manual, TEXT("Provider API Keys"), TAttribute<EVisibility>::CreateLambda([]
    {
        const auto& Current = FSession::Get().AiWorkspace();
        return Current && Current->GetBoolField(TEXT("canConfigureProviders")) ? EVisibility::Visible : EVisibility::Collapsed;
    }), true);
    const TArray<FString> ApiProviders{ TEXT("ChatGPT"), TEXT("Claude"), TEXT("Gemini"), TEXT("Grok") };
    const auto KeyProvider = MakeShared<FString>(ApiProviders[0]);
    const auto Key = TextField(true);
    AddField(*Keys, TEXT("Provider"), Choice(ApiProviders, 0, [ApiProviders, KeyProvider](int32 Index) { *KeyProvider = ApiProviders[Index]; }));
    AddField(*Keys, TEXT("API Key"), Key);
    AddAction(*Keys, TEXT("Apply Key for This Workspace"), [KeyProvider, Key]
    {
        if (Key->GetText().IsEmpty())
            return;
        const auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("provider"), *KeyProvider);
        Data->SetStringField(TEXT("key"), Key->GetText().ToString().TrimStartAndEnd());
        if (FSession::Get().AiRequest(TEXT("aiKey"), Data))
            Key->SetText(FText::GetEmpty());
    });
    AddNote(*Keys, TEXT("Keys entered here are kept in the running workspace. Use provider environment variables for future launches."));
    const auto Sharing = AddRows(*Workspace);
    const auto WorkspaceChoice = AddRows(*Workspace);
    WorkspaceChoice->SetVisibility(TAttribute<EVisibility>::CreateLambda([]
    {
        const auto& Session = FSession::Get();
        return Session.HasSharedAiWorkspace() && Session.HasLocalAiWorkspace() && !Session.bShareAi ? EVisibility::Visible : EVisibility::Collapsed;
    }));
    AddSwitch(*WorkspaceChoice, TEXT("Use Local Workspace"), TAttribute<bool>::CreateLambda([] { return !FSession::Get().UsesSharedAiWorkspace(); }),
        FOnCheckStateChanged::CreateLambda([](ECheckBoxState State)
        {
            FSession::Get().UseLocalAiWorkspace(State == ECheckBoxState::Checked);
        }));
    Sharing->SetVisibility(TAttribute<EVisibility>::CreateLambda([]
    {
        const auto& Session = FSession::Get();
        return Session.IsLocalHost() && Session.HasLocalAiWorkspace() ? EVisibility::Visible : EVisibility::Collapsed;
    }));
    AddSwitch(*Sharing, TEXT("Share Workspace with Session"), TAttribute<bool>::CreateLambda([] { return FSession::Get().bShareAi; }),
        FOnCheckStateChanged::CreateLambda([](ECheckBoxState State)
        {
            auto Data = MakeShared<FJsonObject>();
            Data->SetBoolField(TEXT("enabled"), State == ECheckBoxState::Checked);
            FSession::Get().AiRequest(TEXT("aiShare"), Data);
        }));
    Workspace->AddSlot().AutoHeight()
    [SNew(STextBlock).AutoWrapText(true).Text_Lambda([] { return FText::FromString(FSession::Get().AiFeedback); })];
    const auto AddDisplaySetting = [&](const TCHAR* LabelText, const TCHAR* Key, bool FAiDisplayOptions::*Setting)
    {
        AddSwitch(*Workspace, LabelText, TAttribute<bool>::CreateLambda([Setting]
        {
            AiDisplay.Refresh();
            return AiDisplay.*Setting;
        }), FOnCheckStateChanged::CreateLambda([Key, Setting](ECheckBoxState State)
        {
            const bool bEnabled = State == ECheckBoxState::Checked;
            if (CodeTogether::FSharedPreferences::Local().WriteString(Key, bEnabled ? TEXT("true") : TEXT("false")))
                AiDisplay.*Setting = bEnabled;
        }));
    };
    AddDisplaySetting(TEXT("Show AI Request in Scene View"), AiSceneKey, &FAiDisplayOptions::bScene);
    AddDisplaySetting(TEXT("Show AI Request at Bottom of Tabs"), AiBottomKey, &FAiDisplayOptions::bBottom);

    const auto Agents = AddCard(*Content, TEXT("AI Agents"));
    AiAgentRows = AddRows(*Agents);
    const auto AddAgent = AddCard(*Agents, TEXT("Add Agent"), TAttribute<EVisibility>::CreateLambda([]
    {
        return FSession::Get().UsesSharedAiWorkspace() ? EVisibility::Collapsed : EVisibility::Visible;
    }), true);
    const TArray<FString> Providers{ TEXT("ChatGPT"), TEXT("Codex"), TEXT("Claude"), TEXT("Claude Code"), TEXT("Gemini"), TEXT("Grok"), TEXT("Ollama"), TEXT("Compatible API") };
    const auto Provider = MakeShared<FString>(Providers[0]);
    const auto Nickname = TextField();
    const auto Model = TextField();
    Model->SetText(Label(TEXT("gpt-4.1-mini")));
    const auto Mode = MakeShared<FString>(TEXT("on-request"));
    const auto AllowEdits = MakeShared<bool>(false);
    AddField(*AddAgent, TEXT("Provider"), Choice(Providers, 0, [Providers, Provider, Model, AllowEdits](int32 Index)
    {
        *Provider = Providers[Index];
        *AllowEdits = false;
        Model->SetText(Index == 0 ? Label(TEXT("gpt-4.1-mini")) : Index == 1 || Index == 3 ? Label(TEXT("Default")) : FText::GetEmpty());
    }));
    AddField(*AddAgent, TEXT("Nickname"), Nickname);
    AddField(*AddAgent, TEXT("Model"), AiModelPicker(Model, Provider));
    AddField(*AddAgent, TEXT("Mode"), Choice({ TEXT("Off"), TEXT("On Request") }, 1,
        [Mode](int32 Index) { *Mode = Index == 0 ? TEXT("off") : TEXT("on-request"); }));
    const auto Requests = TextField();
    const auto Tokens = TextField();
    Requests->SetText(Label(TEXT("0")));
    Tokens->SetText(Label(TEXT("0")));
    AddField(*AddAgent, TEXT("Requests per Day"), Requests);
    const auto TokenSettings = AddRows(*AddAgent);
    TokenSettings->SetVisibility(TAttribute<EVisibility>::CreateLambda([Provider]
        { return *Provider == TEXT("ChatGPT") || *Provider == TEXT("Claude") ? EVisibility::Visible : EVisibility::Collapsed; }));
    AddField(*TokenSettings, TEXT("Output Tokens per Day"), Tokens);
    const auto WorkSettings = AddRows(*AddAgent);
    WorkSettings->SetVisibility(TAttribute<EVisibility>::CreateLambda([Provider] { return *Provider == TEXT("Codex") ? EVisibility::Visible : EVisibility::Collapsed; }));
    AddSwitch(*WorkSettings, TEXT("Allow Codex to edit this project"), TAttribute<bool>::CreateLambda([AllowEdits] { return *AllowEdits; }),
        FOnCheckStateChanged::CreateLambda([AllowEdits](ECheckBoxState State) { *AllowEdits = State == ECheckBoxState::Checked; }));
    const auto Compatible = AddRows(*AddAgent);
    Compatible->SetVisibility(TAttribute<EVisibility>::CreateLambda([Provider]
    {
        return *Provider == TEXT("Compatible API") ? EVisibility::Visible : EVisibility::Collapsed;
    }));
    const auto Endpoint = TextField();
    const auto KeyVariable = TextField();
    AddField(*Compatible, TEXT("Endpoint"), Endpoint);
    AddField(*Compatible, TEXT("Key Variable"), KeyVariable);
    AddAction(*AddAgent, TEXT("Save Agent"), [Provider, Nickname, Model, Mode, AllowEdits, Endpoint, KeyVariable, Requests, Tokens, StartLocal]
    {
        int32 DailyRequests = 0, DailyTokens = 0;
        if (!ReadAiBudget(Requests, DailyRequests) ||
            ((*Provider == TEXT("ChatGPT") || *Provider == TEXT("Claude")) && !ReadAiBudget(Tokens, DailyTokens))) return;
        if (!FSession::Get().HasLocalAiWorkspace() && !StartLocal()) return;
        auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("provider"), *Provider);
        const FString Name = Nickname->GetText().ToString().TrimStartAndEnd();
        Data->SetStringField(TEXT("nickname"), Name.IsEmpty() ? *Provider : Name);
        Data->SetStringField(TEXT("model"), Model->GetText().ToString().TrimStartAndEnd());
        Data->SetStringField(TEXT("mode"), *Mode);
        Data->SetBoolField(TEXT("allowEdits"), *AllowEdits);
        Data->SetNumberField(TEXT("dailyRequests"), DailyRequests);
        Data->SetNumberField(TEXT("dailyOutputTokens"), DailyTokens);
        if (*Provider == TEXT("Compatible API"))
        {
            Data->SetStringField(TEXT("endpoint"), Endpoint->GetText().ToString().TrimStartAndEnd());
            Data->SetStringField(TEXT("keyEnvironment"), KeyVariable->GetText().ToString().TrimStartAndEnd());
        }
        FSession::Get().AiRequest(TEXT("aiSave"), Data);
    });
    const auto Library = AddCard(*Agents, TEXT("Model Library"), EVisibility::Visible, true);
    const auto LibraryProvider = MakeShared<FString>(Providers[0]);
    const auto ModelId = TextField();
    const auto ModelLabel = TextField();
    AddField(*Library, TEXT("Provider"), Choice(Providers, 0, [Providers, LibraryProvider](int32 Index) { *LibraryProvider = Providers[Index]; }));
    AddField(*Library, TEXT("Model ID"), ModelId);
    AddField(*Library, TEXT("Display Name"), ModelLabel);
    AddAction(*Library, TEXT("Add Model"), [LibraryProvider, ModelId, ModelLabel]
    {
        const FString Id = ModelId->GetText().ToString().TrimStartAndEnd();
        const FString Name = ModelLabel->GetText().ToString().TrimStartAndEnd();
        if (Id.IsEmpty() || Id.Len() > 64 || Name.Len() > 64)
        {
            FSession::Get().AiFeedback = TEXT("Enter a model ID and optional display name of up to 64 characters.");
            return;
        }
        auto Entries = ReadAiModels();
        Entries.RemoveAll([&Id, LibraryProvider](const auto& Value)
        {
            const auto Entry = Value->AsObject();
            return Entry && Entry->GetStringField(TEXT("provider")) == *LibraryProvider && Entry->GetStringField(TEXT("id")) == Id;
        });
        const auto Entry = MakeShared<FJsonObject>();
        Entry->SetStringField(TEXT("provider"), *LibraryProvider);
        Entry->SetStringField(TEXT("id"), Id);
        Entry->SetStringField(TEXT("label"), Name);
        Entries.Add(MakeShared<FJsonValueObject>(Entry));
        FString Json;
        if (FJsonSerializer::Serialize(Entries, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json)) &&
            CodeTogether::FSharedPreferences::Local().WriteJson(AiModelsKey, Json))
            FSession::Get().AiFeedback = Id + TEXT(" is available in the model picker.");
        else
            FSession::Get().AiFeedback = TEXT("Could not save the model library.");
    });
    AddAction(*Library, TEXT("Load OpenAI Models"), [] { FSession::Get().AiRequest(TEXT("aiLoadOpenAi")); },
        TAttribute<bool>::CreateLambda([] { return FSession::Get().HasLocalAiWorkspace(); }));

    const auto Objects = AddCard(*Content, TEXT("Preferred Objects"));
    const FString ContextFile = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("CodeTogether/AI/scene-context.json"));
    const auto Entries = MakeShared<TArray<TSharedPtr<FJsonValue>>>();
    FString SavedContext;
    TSharedPtr<FJsonObject> Context;
    if (FFileHelper::LoadFileToString(SavedContext, *ContextFile) &&
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(SavedContext), Context))
    {
        const TArray<TSharedPtr<FJsonValue>>* Saved = nullptr;
        if (Context && Context->TryGetArrayField(TEXT("preferredObjects"), Saved)) *Entries = *Saved;
    }
    const auto SaveObjects = [ContextFile](const TArray<TSharedPtr<FJsonValue>>& Values)
    {
        auto Snapshot = MakeShared<FJsonObject>();
        Snapshot->SetNumberField(TEXT("version"), 1);
        Snapshot->SetStringField(TEXT("adapter"), TEXT("unreal"));
        Snapshot->SetStringField(TEXT("sceneId"), TEXT("unreal-preferred-objects"));
        Snapshot->SetArrayField(TEXT("guides"), {});
        Snapshot->SetArrayField(TEXT("preferredObjects"), Values);
        FString Json;
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(ContextFile), true);
        const FString Temp = ContextFile + TEXT(".tmp");
        if (FJsonSerializer::Serialize(Snapshot, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json)) &&
            FFileHelper::SaveStringToFile(Json, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) &&
            IFileManager::Get().Move(*ContextFile, *Temp, true, true)) return true;
        FSession::Get().AiFeedback = TEXT("Could not save preferred objects.");
        return false;
    };
    const auto Path = TextField();
    AddField(*Objects, TEXT("Object or Folder"), Path);
    const auto ObjectRows = SNew(SVerticalBox);
    const auto RefreshObjects = [Entries, SaveObjects, WeakRows = TWeakPtr<SVerticalBox>(ObjectRows)]()
    {
        const auto Rows = WeakRows.Pin();
        if (!Rows) return;
        Rows->ClearChildren();
        if (Entries->IsEmpty()) AddNote(*Rows, TEXT("No preferred objects added."));
        for (int32 Index = 0; Index < Entries->Num(); ++Index)
        {
            const auto Entry = (*Entries)[Index]->AsObject();
            if (!Entry) continue;
            const FString EntryPath = Entry->GetStringField(TEXT("path"));
            AddNote(*Rows, *EntryPath);
            AddAction(*Rows, TEXT("Remove"), [Entries, SaveObjects, EntryPath]
            {
                auto Updated = *Entries;
                if (Updated.RemoveAll([&EntryPath](const auto& Value)
                    { return Value->AsObject() && Value->AsObject()->GetStringField(TEXT("path")) == EntryPath; }) && SaveObjects(Updated))
                    *Entries = MoveTemp(Updated);
            });
        }
    };
    AddAction(*Objects, TEXT("Use Selected Actor"), [Path]
    {
        auto* Selection = GEditor ? GEditor->GetSelectedActors() : nullptr;
        if (const auto* Actor = Selection ? Selection->GetTop<AActor>() : nullptr)
            Path->SetText(FText::FromString(Actor->GetPathName()));
    });
    AddAction(*Objects, TEXT("Add"), [Entries, SaveObjects, Path]
    {
        const FString Value = Path->GetText().ToString().TrimStartAndEnd();
        if (!Value.StartsWith(TEXT("/")) || Value.Len() > 512 || Entries->Num() >= 64)
        {
            FSession::Get().AiFeedback = TEXT("Select an actor or enter an Unreal object or content folder path. The list holds up to 64 entries.");
            return;
        }
        for (const auto& Existing : *Entries)
            if (Existing->AsObject() && Existing->AsObject()->GetStringField(TEXT("path")) == Value) return;
        const auto Entry = MakeShared<FJsonObject>();
        Entry->SetStringField(TEXT("path"), Value);
        Entry->SetStringField(TEXT("kind"), Value.Contains(TEXT(":")) ? TEXT("sceneObject") : Value.Contains(TEXT(".")) ? TEXT("asset") : TEXT("folder"));
        auto Updated = *Entries;
        Updated.Add(MakeShared<FJsonValueObject>(Entry));
        if (SaveObjects(Updated))
        {
            *Entries = MoveTemp(Updated);
            Path->SetText(FText::GetEmpty());
        }
    });
    Objects->AddSlot().AutoHeight()[ObjectRows];
    RefreshObjects();
    ObjectRows->RegisterActiveTimer(0.25f, FWidgetActiveTimerDelegate::CreateLambda([Entries, RefreshObjects, Count = Entries->Num()](double, float) mutable
    {
        if (Count != Entries->Num())
        {
            Count = Entries->Num();
            RefreshObjects();
        }
        return EActiveTimerReturnType::Continue;
    }));

    const auto Guide = AddCard(*Content, TEXT("Manual Setup Guide"), EVisibility::Visible, true);
    const auto PageIndex = MakeShared<int32>(0);
    const auto GuideTabs = SNew(SHorizontalBox);
    Guide->AddSlot().AutoHeight().Padding(0, 0, 0, 6)[GuideTabs];
    for (int32 Index = 0; Index < 2; ++Index)
    {
        GuideTabs->AddSlot().FillWidth(1).Padding(2, 0)
        [
            SNew(SButton).HAlign(HAlign_Center).Text(Label(Index == 0 ? TEXT("Coding Agent") : TEXT("Chat Provider")))
            .ButtonColorAndOpacity_Lambda([PageIndex, Index] { return *PageIndex == Index ? Hex(TEXT("467BAE")) : Hex(TEXT("334154")); })
            .OnClicked_Lambda([PageIndex, Index] { *PageIndex = Index; return FReply::Handled(); })
        ];
    }
    const auto CodingPage = AddRows(*Guide);
    const auto ChatPage = AddRows(*Guide);
    CodingPage->SetVisibility(TAttribute<EVisibility>::CreateLambda([PageIndex] { return *PageIndex == 0 ? EVisibility::Visible : EVisibility::Collapsed; }));
    ChatPage->SetVisibility(TAttribute<EVisibility>::CreateLambda([PageIndex] { return *PageIndex == 1 ? EVisibility::Visible : EVisibility::Collapsed; }));
    const auto Coding = MakeShared<int32>(0);
    AddField(*CodingPage, TEXT("Provider"), Choice({ TEXT("Codex"), TEXT("Claude Code") }, 0, [Coding](int32 Index) { *Coding = Index; }));
    CodingPage->AddSlot().AutoHeight()
    [
        SNew(STextBlock).AutoWrapText(true).Text_Lambda([Coding]
        {
            return Label(*Coding == 0
                ? TEXT("1. Install Codex CLI and sign in with your ChatGPT account.\n2. Add Codex and choose Provider Default or a model ID.\n3. Enable project edits only if you want Codex to change files.\n4. Save the agent and select Start.")
                : TEXT("1. Install the native Claude Code CLI.\n2. Add a Claude API key under Manual Setup > Provider API Keys.\n3. Add Claude Code and choose Provider Default or a model ID.\n4. Save the agent and select Start."));
        })
    ];
    const auto ChatProvider = MakeShared<int32>(0);
    AddField(*ChatPage, TEXT("Provider"), Choice({ TEXT("ChatGPT"), TEXT("Claude"), TEXT("Gemini"), TEXT("Grok"), TEXT("Ollama"), TEXT("Compatible API") },
        0, [ChatProvider](int32 Index) { *ChatProvider = Index; }));
    ChatPage->AddSlot().AutoHeight()
    [
        SNew(STextBlock).AutoWrapText(true).Text_Lambda([ChatProvider]
        {
            if (*ChatProvider == 4) return Label(TEXT("1. Install and start Ollama.\n2. Download a model and copy its installed name.\n3. Add an Ollama agent with that model name and select Start."));
            if (*ChatProvider == 5) return Label(TEXT("1. Copy the full chat completions endpoint and model ID.\n2. Set a dedicated CODE_TOGETHER_AGENT_KEY_ variable if needed.\n3. Add a Compatible API agent with those settings and select Start."));
            static const TCHAR* Consoles[] = { TEXT("the OpenAI Platform"), TEXT("Claude Console"), TEXT("Google AI Studio"), TEXT("xAI Console") };
            return FText::FromString(FString::Printf(TEXT("1. Create an API key in %s.\n2. Start the workspace and add the key under Manual Setup > Provider API Keys.\n3. Add an agent with an available model ID and select Start."), Consoles[*ChatProvider]));
        })
    ];
    return Page(Content);
}

void SCodeTogetherPanel::RefreshAiAgents()
{
    auto& Session = FSession::Get();
    if (!AiAgentRows || AiRevision == Session.AiRevision)
        return;
    AiRevision = Session.AiRevision;
    AiAgentRows->ClearChildren();
    const auto& Workspace = Session.AiWorkspace();
    const TArray<TSharedPtr<FJsonValue>>* Agents = nullptr;
    if (!Workspace || !Workspace->TryGetArrayField(TEXT("agents"), Agents) || Agents->IsEmpty())
    {
        AddNote(*AiAgentRows, TEXT("No agents added."));
        Session.SelectedAgent.Reset();
        return;
    }
    bool bSelectionReady = false;
    for (int32 Index = 0; Index < Agents->Num(); ++Index)
    {
        const auto Agent = (*Agents)[Index]->AsObject();
        if (!Agent)
            continue;
        const FString Id = Agent->GetStringField(TEXT("id"));
        const FString Nickname = Agent->GetStringField(TEXT("nickname"));
        const FString Provider = Agent->GetStringField(TEXT("provider"));
        const FString Model = Agent->GetStringField(TEXT("model"));
        const bool bOff = Agent->GetStringField(TEXT("mode")) == TEXT("off");
        const bool bReady = !bOff && Agent->GetBoolField(TEXT("ready"));
        bSelectionReady |= Session.SelectedAgent == Id;
        const FString Summary = Nickname + TEXT(" / ") + Provider + (bOff ? TEXT(" / Off") : bReady ? TEXT(" / Ready") : TEXT(" / Setup required"));
        const auto SummaryRow = AddRows(*AiAgentRows);
        SummaryRow->AddSlot().AutoHeight()
        [
            SNew(SButton).HAlign(HAlign_Left).ButtonStyle(&ActionStyle(true)).Text_Lambda([Id, Summary]
            {
                return FText::FromString(FSession::Get().SelectedAgent == Id || FSession::Get().PrimaryAiAgent() == Id ? Summary + TEXT(" / Primary") : Summary);
            })
            .OnClicked_Lambda([Id] { FSession::Get().SelectedAgent = Id; return FReply::Handled(); })
        ];
        if (!AiEditable())
            continue;
        const auto AgentCard = AddCard(*SummaryRow, TEXT("Settings"), EVisibility::Visible, true);
        auto NameField = TextField();
        auto ModelField = TextField();
        auto Requests = TextField();
        auto Tokens = TextField();
        int32 RequestLimit = 0, TokenLimit = 0;
        Agent->TryGetNumberField(TEXT("dailyRequests"), RequestLimit);
        Agent->TryGetNumberField(TEXT("dailyOutputTokens"), TokenLimit);
        Requests->SetText(FText::FromString(FString::FromInt(RequestLimit)));
        Tokens->SetText(FText::FromString(FString::FromInt(TokenLimit)));
        const bool bTokenBudget = Provider == TEXT("ChatGPT") || Provider == TEXT("Claude");
        const auto AllowEdits = MakeShared<bool>(false);
        const auto Mode = MakeShared<bool>(bOff);
        Agent->TryGetBoolField(TEXT("allowEdits"), *AllowEdits);
        NameField->SetText(FText::FromString(Nickname));
        ModelField->SetText(FText::FromString(Model));
        AddField(*AgentCard, TEXT("Nickname"), NameField);
        AddField(*AgentCard, TEXT("Model"), AiModelPicker(ModelField, MakeShared<FString>(Provider)));
        AddField(*AgentCard, TEXT("Mode"), Choice({ TEXT("Off"), TEXT("On Request") }, bOff ? 0 : 1,
            [Mode](int32 Index) { *Mode = Index == 0; }));
        AddField(*AgentCard, TEXT("Requests per Day"), Requests);
        if (bTokenBudget)
            AddField(*AgentCard, TEXT("Output Tokens per Day"), Tokens);
        if (Provider == TEXT("Codex"))
            AddSwitch(*AgentCard, TEXT("Allow Codex to edit this project"), TAttribute<bool>::CreateLambda([AllowEdits] { return *AllowEdits; }),
                FOnCheckStateChanged::CreateLambda([AllowEdits](ECheckBoxState State) { *AllowEdits = State == ECheckBoxState::Checked; }));
        const auto Save = [Agent, NameField, ModelField, Requests, Tokens, bTokenBudget, AllowEdits](bool bDisable)
        {
            int32 DailyRequests = 0, DailyTokens = 0;
            if (!ReadAiBudget(Requests, DailyRequests) || (bTokenBudget && !ReadAiBudget(Tokens, DailyTokens))) return;
            auto Settings = MakeShared<FJsonObject>();
            Settings->Values = Agent->Values;
            Settings->SetStringField(TEXT("nickname"), NameField->GetText().ToString().TrimStartAndEnd());
            Settings->SetStringField(TEXT("model"), ModelField->GetText().ToString().TrimStartAndEnd());
            Settings->SetStringField(TEXT("mode"), bDisable ? TEXT("off") : TEXT("on-request"));
            Settings->SetNumberField(TEXT("dailyRequests"), DailyRequests);
            Settings->SetNumberField(TEXT("dailyOutputTokens"), DailyTokens);
            Settings->SetBoolField(TEXT("allowEdits"), *AllowEdits);
            FSession::Get().AiRequest(TEXT("aiSave"), Settings);
        };
        AddAction(*AgentCard, TEXT("Save Settings"), [Save, Mode] { Save(*Mode); });
        AddAction(*AgentCard, TEXT("Copy Model Change Request"), [Nickname, Provider, ModelField]
        {
            const FString Prompt = FString::Printf(TEXT("Help me choose a %s model for the Code Together agent %s in Unreal. Current model ID: %s. Give me the exact model ID to enter in AI > Agents > Settings."),
                *Provider, *Nickname, *ModelField->GetText().ToString());
            FPlatformApplicationMisc::ClipboardCopy(*Prompt);
            FSession::Get().AiFeedback = TEXT("Model change request copied.");
        });
        AddAction(*SummaryRow, bOff ? TEXT("Start") : TEXT("Turn Off"), [Agent, bOff]
        {
            auto Updated = MakeShared<FJsonObject>();
            Updated->Values = Agent->Values;
            Updated->SetStringField(TEXT("mode"), bOff ? TEXT("on-request") : TEXT("off"));
            FSession::Get().AiRequest(TEXT("aiSave"), Updated);
        });
        AddAction(*AgentCard, TEXT("Remove Agent"), [Id]
        {
            auto Data = MakeShared<FJsonObject>();
            Data->SetStringField(TEXT("id"), Id);
            FSession::Get().AiRequest(TEXT("aiRemove"), Data);
        });
    }
    if (!bSelectionReady)
        Session.SelectedAgent.Reset();
}
TSharedRef<SWidget> SCodeTogetherPanel::BuildMisc()
{
    TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
    TSharedRef<SVerticalBox> Drawing = AddCard(*Content, TEXT("Drawing"));
    BuildCodeTogetherDrawingSettings(*Drawing);
    TSharedRef<SVerticalBox> Ping = AddCard(*Content, TEXT("Context Ping"));
    using CodeTogether::FSharedPreferences;
    static constexpr TCHAR BindingKey[] = TEXT("code-together.ping.binding");
    static constexpr TCHAR ModifierKey[] = TEXT("code-together.ping.modifier-index");
    TArray<FString> Bindings{ TEXT("Middle Click"), TEXT("Left Click"), TEXT("Right Click"), TEXT("Mouse Back"), TEXT("Mouse Forward"), TEXT("Space") };
    for (TCHAR Letter = TEXT('A'); Letter <= TEXT('Z'); ++Letter)
        Bindings.Add(FString::Chr(Letter));
    for (int32 Index = 1; Index <= 12; ++Index)
        Bindings.Add(FString::Printf(TEXT("F%d"), Index));
    const int32 SelectedBinding = FMath::Max(0, Bindings.IndexOfByKey(FSharedPreferences::Local().ReadString(BindingKey)));
    AddField(*Ping, TEXT("Notification Mode"), Choice({ TEXT("Default"), TEXT("Simple") },
        CodeTogether::IsSimplePingMode() ? 1 : 0, [](int32 Index) { FSharedPreferences::Local().WriteString(CodeTogether::PingModeKey, Index ? TEXT("Simple") : TEXT("Default")); }));
    AddSwitch(*Ping, TEXT("Show Ping Popup"), TAttribute<bool>::CreateLambda([] { return CodeTogether::ShowPingPopup(); }),
        FOnCheckStateChanged::CreateLambda([](ECheckBoxState State) { FSharedPreferences::Local().WriteBool(CodeTogether::PingPopupKey, State == ECheckBoxState::Checked); }));
    AddSwitch(*Ping, TEXT("Show Ping History in Chat"), TAttribute<bool>::CreateLambda([] { return CodeTogether::ShowPingChatHistory(); }),
        FOnCheckStateChanged::CreateLambda([](ECheckBoxState State) { FSharedPreferences::Local().WriteBool(CodeTogether::PingChatKey, State == ECheckBoxState::Checked); }));
    AddField(*Ping, TEXT("Binding"), Choice(Bindings, SelectedBinding,
        [Bindings](int32 Index) { FSharedPreferences::Local().WriteString(BindingKey, Bindings[Index]); }));
    const int32 Modifier = static_cast<int32>(FMath::Clamp(FSharedPreferences::Local().ReadNumber(ModifierKey, 0), 0.0, 3.0));
    AddField(*Ping, TEXT("Modifier"), Choice({ TEXT("None"), TEXT("Shift"), TEXT("Control"), TEXT("Alt") }, Modifier,
        [](int32 Index) { FSharedPreferences::Local().WriteNumber(ModifierKey, Index); }));
    const auto PingNumber = [this](const TCHAR* Key, double SCodeTogetherPanel::*Setting, double Min, double Max)
    {
        return SNew(SNumericEntryBox<double>).EditableTextBoxStyle(&InputStyle()).AllowSpin(false).MinValue(Min).MaxValue(Max)
            .Value_Lambda([this, Setting] { return TOptional<double>(this->*Setting); })
            .OnValueCommitted_Lambda([this, Key, Setting, Min, Max](double Value, ETextCommit::Type)
            {
                const double Clamped = FMath::Clamp(Value, Min, Max);
                if (FSharedPreferences::Local().WriteNumber(Key, Clamped))
                    this->*Setting = Clamped;
            });
    };
    AddField(*Ping, TEXT("Duration (s)"), PingNumber(PingDurationKey, &SCodeTogetherPanel::PingDuration, 0.5, 30.0));
    AddField(*Ping, TEXT("Size"), PingNumber(PingSizeKey, &SCodeTogetherPanel::PingSize, 0.25, 3.0));
    AddSwitch(*Ping, TEXT("Reduced Motion"), TAttribute<bool>::CreateLambda([this] { return bPingReducedMotion; }),
        FOnCheckStateChanged::CreateLambda([this](ECheckBoxState State)
        {
            const bool bReduced = State == ECheckBoxState::Checked;
            if (FSharedPreferences::Local().WriteBool(PingMotionKey, bReduced))
                bPingReducedMotion = bReduced;
        }));
    auto PresenceSettings = AddCard(*Content, TEXT("Scene Presence"));
    AddSwitch(*PresenceSettings, TEXT("Use Live Scene Presence"), TAttribute<bool>::CreateLambda([] { return CodeTogether::IsScenePresenceEnabled(); }),
        FOnCheckStateChanged::CreateLambda([](ECheckBoxState State) { FSharedPreferences::Local().WriteBool(CodeTogether::PresenceEnabledKey, State == ECheckBoxState::Checked); }));
    const auto PresenceNumber = [](const TCHAR* Key, double (*Read)(), double Max)
    {
        return SNew(SNumericEntryBox<double>).EditableTextBoxStyle(&InputStyle()).AllowSpin(false).MinValue(0).MaxValue(Max)
            .Value_Lambda([Read] { return TOptional<double>(Read()); })
            .OnValueCommitted_Lambda([Key, Max](double Value, ETextCommit::Type)
            { FSharedPreferences::Local().WriteNumber(Key, FMath::Clamp(Value, 0.0, Max)); });
    };
    AddField(*PresenceSettings, TEXT("Position Lerp"), PresenceNumber(CodeTogether::PresencePositionKey, CodeTogether::ScenePresencePositionRate, 100));
    AddField(*PresenceSettings, TEXT("Rotation Lerp"), PresenceNumber(CodeTogether::PresenceRotationKey, CodeTogether::ScenePresenceRotationRate, 100));
    AddField(*PresenceSettings, TEXT("Sleep After (s)"), PresenceNumber(CodeTogether::PresenceSleepKey, CodeTogether::ScenePresenceSleepSeconds, 120));
    TSharedRef<SVerticalBox> Audio = AddCard(*Content, TEXT("Audio"));
    for (int32 Index = 0; Index < 3; ++Index)
    {
        const auto Sound = static_cast<CodeTogether::ENotificationSound>(Index);
        const FString Name = CodeTogether::NotificationSoundName(Sound);
        const TArray<FString> Clips = CodeTogether::NotificationClips(Sound);
        if (!Clips.IsEmpty())
            AddField(*Audio, *(Name + TEXT(" Sound")), Choice(Clips, FMath::Max(0, Clips.IndexOfByKey(CodeTogether::NotificationClip(Sound))),
                [Sound, Clips](int32 Selection) { CodeTogether::SaveNotificationClip(Sound, Clips[Selection]); }));
        AddField(*Audio, *(Name + TEXT(" Volume")),
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0, 0, 8, 0)
            [
                SNew(SSlider).Value_Lambda([Sound] { return static_cast<float>(CodeTogether::NotificationVolume(Sound)); })
                .OnValueChanged_Lambda([Sound](float Volume) { CodeTogether::SaveNotificationVolume(Sound, Volume); })
            ]
            + SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(58)
            [
                SNew(SNumericEntryBox<double>).EditableTextBoxStyle(&InputStyle()).MinValue(0.0).MaxValue(1.0)
                .Value_Lambda([Sound] { return TOptional<double>(CodeTogether::NotificationVolume(Sound)); })
                .OnValueCommitted_Lambda([Sound](double Volume, ETextCommit::Type) { CodeTogether::SaveNotificationVolume(Sound, Volume); })
            ]]);
        const auto Feedback = SNew(STextBlock).AutoWrapText(true);
        AddAction(*Audio, *(TEXT("Preview ") + Name), [Sound, Feedback] { Feedback->SetText(FText::FromString(CodeTogether::PlayNotification(Sound))); }, !Clips.IsEmpty());
        Audio->AddSlot().AutoHeight()[Feedback];
    }
    return Page(Content);
}

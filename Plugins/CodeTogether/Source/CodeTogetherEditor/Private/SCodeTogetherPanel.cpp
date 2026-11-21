#include "SCodeTogetherPanel.h"

#include "CodeTogetherDrawing.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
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

    TSharedRef<SVerticalBox> AddCard(SVerticalBox& Page, const TCHAR* Title)
    {
        TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
        Page.AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0, 0, 0, 8)
        [
            SNew(SBox).WidthOverride(620).MaxDesiredWidth(620)
            [
                SNew(SBorder).BorderImage(&Card).Padding(12)[Content]
            ]
        ];
        Content->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
        [
            SNew(STextBlock).Text(Label(Title)).Font(FAppStyle::GetFontStyle("BoldFont")).ColorAndOpacity(Foreground)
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

    TSharedRef<SWidget> Compose(const TCHAR* Tooltip, bool bEnabled)
    {
        return SNew(SBox).MinDesiredHeight(56)
        [
            SNew(SMultiLineEditableTextBox).Style(&InputStyle()).ToolTipText(Label(Tooltip)).IsEnabled(bEnabled)
        ];
    }

    void AddUnavailableAction(SVerticalBox& Content, const TCHAR* Name, bool bPrimary = false)
    {
        Content.AddSlot().AutoHeight().HAlign(HAlign_Right).Padding(0, 5, 0, 0)
        [
            SNew(SButton).Text(Label(Name)).ContentPadding(FMargin(12, 3)).IsEnabled(false).ButtonStyle(&ActionStyle(bPrimary)).ForegroundColor(Foreground)
        ];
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

    template <typename TValue>
    TSharedRef<SWidget> Number(TValue Default, TValue Min, TValue Max)
    {
        TSharedRef<TOptional<TValue>> Value = MakeShared<TOptional<TValue>>(Default);
        return SNew(SNumericEntryBox<TValue>).EditableTextBoxStyle(&InputStyle()).AllowSpin(false).MinValue(Min).MaxValue(Max)
            .Value_Lambda([Value] { return *Value; })
            .OnValueCommitted_Lambda([Value](TValue Next, ETextCommit::Type) { *Value = Next; });
    }

    TSharedRef<SWidget> Page(TSharedRef<SVerticalBox> Content)
    {
        return SNew(SScrollBox) + SScrollBox::Slot().Padding(12, 4, 12, 12)[Content];
    }
}

void SCodeTogetherPanel::Construct(const FArguments&)
{
    Profile.Load();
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
            .HAlign(HAlign_Fill).VAlign(VAlign_Fill).ToolTipText(Label(Names[Index]))
            .OnClicked_Lambda([this, Index]
            {
                if (Index == 0)
                    RefreshProfile();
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
                    SNew(SBorder).BorderImage(&Presence).Padding(FMargin(10, 8)).VAlign(VAlign_Center)
                    [
                        SNew(STextBlock).Text(Label(TEXT("No session connected"))).ColorAndOpacity(Hex(TEXT("AABBD5")))
                    ]
                ]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(9, 0, 9, 6)[Tabs]
            + SVerticalBox::Slot().FillHeight(1)[Pages.ToSharedRef()]
        ]
    ];
    RegisterActiveTimer(1.0f, FWidgetActiveTimerDelegate::CreateSP(this, &SCodeTogetherPanel::PollProfile));
}

EActiveTimerReturnType SCodeTogetherPanel::PollProfile(double, float)
{
    if (Pages->GetActiveWidgetIndex() == 0)
        RefreshProfile();

    return EActiveTimerReturnType::Continue;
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
    AddNote(*CardContent, TEXT("Your favorite color is requested when you join."));
    AddUnavailableAction(*CardContent, TEXT("Choose Session Color"));
    return Page(Content);
}

TSharedRef<SWidget> SCodeTogetherPanel::BuildConnection()
{
    TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
    TSharedRef<SVerticalBox> Join = AddCard(*Content, TEXT("Join by Address"));
    AddField(*Join, TEXT("Address"), TextField(false, TEXT("Server hostname or IP address")));
    AddField(*Join, TEXT("Port"), Number(0, 0, 65535));
    AddField(*Join, TEXT("Password"), TextField(true));
    AddUnavailableAction(*Join, TEXT("Join Session"), true);

    TSharedRef<SVerticalBox> Host = AddCard(*Content, TEXT("Host a Session"));
    AddField(*Host, TEXT("Session Name"), TextField());
    AddField(*Host, TEXT("Port"), Number(0, 0, 65535));
    AddField(*Host, TEXT("Password"), TextField(true, TEXT("Optional. Leave blank to host without a password.")));
    AddUnavailableAction(*Host, TEXT("Host Session"));
    AddNote(*AddCard(*Content, TEXT("Favorites")), TEXT("No favorites saved."));
    AddNote(*AddCard(*Content, TEXT("Recent Connections")), TEXT("No recent connections."));
    return Page(Content);
}

TSharedRef<SWidget> SCodeTogetherPanel::BuildSession()
{
    TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
    AddNote(*AddCard(*Content, TEXT("Session")), TEXT("Join a session to see participants and their current apps."));
    return Page(Content);
}

TSharedRef<SWidget> SCodeTogetherPanel::BuildChat()
{
    TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
    TSharedRef<SVerticalBox> Chat = AddCard(*Content, TEXT("Chat"));
    AddNote(*Chat, TEXT("Join a session to chat across connected IDEs and engines."));
    Chat->AddSlot().AutoHeight()[Compose(TEXT("Message"), false)];
    AddUnavailableAction(*Chat, TEXT("Send"), true);
    AddSwitch(*Chat, TEXT("Show Chat in Level Viewport"));
    AddSwitch(*Chat, TEXT("Show Chat at Bottom of Tabs"));
    return Page(Content);
}

TSharedRef<SWidget> SCodeTogetherPanel::BuildAI()
{
    TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
    TSharedRef<SVerticalBox> Agent = AddCard(*Content, TEXT("AI Agent"));
    AddNote(*Agent, TEXT("No AI agent connected."));
    AddField(*Agent, TEXT("Provider"), Choice({ TEXT("ChatGPT"), TEXT("Claude"), TEXT("Gemini"), TEXT("Grok") }));
    AddUnavailableAction(*Agent, TEXT("Connect AI"), true);
    AddField(*Agent, TEXT("Nickname"), TextField());
    AddField(*Agent, TEXT("Mode"), Choice({ TEXT("Off"), TEXT("On Request"), TEXT("Selective"), TEXT("Active") }));
    TSharedRef<SVerticalBox> Context = AddCard(*Content, TEXT("Level Context"));
    AddNote(*Context, TEXT("No guide attached."));
    Context->AddSlot().AutoHeight()[Compose(TEXT("AI request"), true)];
    AddUnavailableAction(*Context, TEXT("Send"), true);
    TSharedRef<SVerticalBox> Objects = AddCard(*Content, TEXT("Preferred Objects"));
    AddNote(*Objects, TEXT("No preferred objects added."));
    AddUnavailableAction(*Objects, TEXT("Add Objects"));
    return Page(Content);
}

TSharedRef<SWidget> SCodeTogetherPanel::BuildMisc()
{
    TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
    TSharedRef<SVerticalBox> Drawing = AddCard(*Content, TEXT("Drawing"));
    BuildCodeTogetherDrawingSettings(*Drawing);
    TSharedRef<SVerticalBox> Ping = AddCard(*Content, TEXT("Context Ping"));
    AddField(*Ping, TEXT("Duration (s)"), Number(5.0, 0.0, 60.0));
    AddField(*Ping, TEXT("Size"), Number(1.0, 0.0, 100.0));
    AddSwitch(*Ping, TEXT("Reduced Motion"));
    Ping->SetEnabled(false);
    TSharedRef<SVerticalBox> Audio = AddCard(*Content, TEXT("Audio"));
    AddField(*Audio, TEXT("Ping Sound"), SNew(SSlider).Value(0.7f));
    AddField(*Audio, TEXT("Presence Sound"), SNew(SSlider).Value(0.7f));
    Audio->SetEnabled(false);
    return Page(Content);
}

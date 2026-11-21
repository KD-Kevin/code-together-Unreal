#pragma once

#include "CodeTogetherProfile.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;
class SWidgetSwitcher;
class SEditableTextBox;

class SCodeTogetherPanel : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SCodeTogetherPanel) {}
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);

private:
    void RefreshProfile();
    EActiveTimerReturnType PollProfile(double, float);
    TSharedRef<SWidget> BuildUser();
    TSharedRef<SWidget> BuildConnection();
    TSharedRef<SWidget> BuildSession();
    TSharedRef<SWidget> BuildChat();
    TSharedRef<SWidget> BuildAI();
    TSharedRef<SWidget> BuildMisc();

    CodeTogether::FProfile Profile;
    TSharedPtr<SWidgetSwitcher> Pages;
    TWeakPtr<SEditableTextBox> ProfileName;
};

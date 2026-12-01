#pragma once

#include "CodeTogetherProfile.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;
class SHorizontalBox;
class SScrollBox;
class SWidgetSwitcher;
class SEditableTextBox;
class FJsonObject;
class FJsonValue;

TSharedRef<SWidget> MakeCodeTogetherAiRequest(TAttribute<EVisibility> Visibility);
bool CodeTogetherSceneAiEnabled();

class SCodeTogetherPanel : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SCodeTogetherPanel) {}
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);

private:
    void RefreshProfile();
    void RefreshPingSettings();
    void RefreshSession();
    void SendChat();
    EActiveTimerReturnType PollProfile(double, float);
    TSharedRef<SWidget> BuildUser();
    TSharedRef<SWidget> BuildConnection();
    TSharedRef<SWidget> BuildSession();
    TSharedRef<SWidget> BuildSessionColors();
    TSharedRef<SWidget> BuildChat();
    TSharedRef<SWidget> BuildAI();
    void RefreshAiAgents();
    TSharedRef<SWidget> BuildMisc();

    CodeTogether::FProfile Profile;
    TSharedPtr<SWidgetSwitcher> Pages;
    TWeakPtr<SEditableTextBox> ProfileName;
    TSharedPtr<SEditableTextBox> ChatComposer;
    TSharedPtr<SVerticalBox> Favorites, Recent, Roster, Permissions, ChatHistory;
    TFunction<void(const FJsonObject&)> Rehost;
    TFunction<void(const FString&)> SelectEndpoint;
    TWeakPtr<SWidget> JoinAddressCard;
    TWeakPtr<SScrollBox> ConnectionScroll;
    TSharedPtr<SVerticalBox> LocalServers, SceneActivity, AccessLists[3];
    TSharedPtr<SHorizontalBox> PresenceUsers;
    TArray<TSharedPtr<FJsonValue>> LastPresenceUsers;
    int32 PresenceLocalUser = INDEX_NONE;
    bool bLastPresenceDots = false;
    bool bLastPresenceJoined = false;
    bool bPresenceDots = false;
    int32 SessionRevision = INDEX_NONE;
    int32 SavedRevision = INDEX_NONE;
    double NextProfileRefresh = 0;
    int32 AiRevision = INDEX_NONE;
    TSharedPtr<SVerticalBox> AiAgentRows;
    double PingDuration = 5;
    double PingSize = 1;
    bool bPingReducedMotion = false;
};

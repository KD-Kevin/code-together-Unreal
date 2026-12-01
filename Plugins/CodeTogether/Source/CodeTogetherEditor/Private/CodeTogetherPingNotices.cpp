#include "CodeTogetherPingNotices.h"
#include "CodeTogetherDeveloperFollow.h"
#include "CodeTogetherDrawing.h"
#include "CodeTogetherPreferences.h"
#include "CodeTogetherSession.h"
#include "Framework/Notifications/NotificationManager.h"
#include "LevelEditorViewport.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace CodeTogether
{
    namespace
    {
        struct FPingNotice { int32 Id; FString Map, Name; FVector Position; };
        TArray<FPingNotice> Recent, History;
        FString SubscribedMap, SessionId;
        int32 Sequence = 0, Generation = INDEX_NONE;
        double NextSettings = 0;
        bool bSimple = false, bPopup = true, bHistory = false;
        TWeakPtr<SNotificationItem> Popup;

        void RefreshPingSettings()
        {
            const double Now = FPlatformTime::Seconds();
            if (Now < NextSettings) return;
            NextSettings = Now + 0.25;
            const auto& Prefs = FSharedPreferences::Local();
            bSimple = Prefs.ReadString(PingModeKey) == TEXT("Simple");
            bPopup = Prefs.ReadBool(PingPopupKey, true);
            bHistory = Prefs.ReadBool(PingChatKey, false);
        }

        void ClosePopup()
        {
            if (const auto Item = Popup.Pin()) Item->ExpireAndFadeout();
            Popup.Reset();
        }

        bool GoTo(const FPingNotice& Ping)
        {
            auto& Session = FSession::Get();
            if (!Session.IsJoined() || Ping.Map.IsEmpty() || !DeveloperViewport()) return false;
            if (Ping.Map != DeveloperMap() && !OpenDeveloperMap(Ping.Map, Session.Error))
            {
                FNotificationInfo Feedback(FText::FromString(Session.Error));
                FSlateNotificationManager::Get().AddNotification(Feedback);
                return false;
            }
            auto* View = DeveloperViewport();
            if (!View) return false;
            if (const int32 Target = FollowedDeveloper()) ToggleDeveloperFollow(Target);
            View->SetViewLocation(Ping.Position - View->GetViewRotation().Vector() * 350.0);
            View->Invalidate();
            return true;
        }

        void Dismiss(int32 Id)
        {
            Recent.RemoveAll([Id](const FPingNotice& Ping) { return Ping.Id == Id; });
        }

        FString CurrentPingMap()
        {
            const FString Map = DeveloperMap();
            return Map.IsEmpty() ? FString() : DeveloperProjectId() + TEXT(":") + Map;
        }
    }

    bool IsSimplePingMode() { RefreshPingSettings(); return bSimple; }
    bool ShowPingPopup() { RefreshPingSettings(); return bPopup; }
    bool ShowPingChatHistory() { RefreshPingSettings(); return bHistory; }

    void TickPingNotices()
    {
        RefreshPingSettings();
        auto& Session = FSession::Get();
        const FString CurrentSession = Session.IsJoined() ? Session.SessionId() : FString();
        if (SessionId != CurrentSession || Generation != Session.JoinGeneration)
        {
            SessionId = CurrentSession;
            Generation = Session.JoinGeneration;
            SubscribedMap.Reset();
            Recent.Reset();
            History.Reset();
            ClosePopup();
        }
        if (bSimple || !bPopup) ClosePopup();
        if (!Session.SupportsContextPings()) return;
        const FString Key = CurrentPingMap();
        if (SubscribedMap == Key) return;
        auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("scene"), Key);
        if (Session.Send(TEXT("code-together.context-scene"), TEXT("server"), Data)) SubscribedMap = Key;
    }

    bool SendSharedContextPing(const FVector& Position)
    {
        auto& Session = FSession::Get();
        if (!Session.SupportsContextPings() || SubscribedMap.IsEmpty() || SubscribedMap != CurrentPingMap()) return false;
        auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("scene"), SubscribedMap);
        Data->SetNumberField(TEXT("x"), Position.X);
        Data->SetNumberField(TEXT("y"), Position.Y);
        Data->SetNumberField(TEXT("z"), Position.Z);
        return Session.Send(ScenePingEvent, TEXT("others"), Data);
    }

    void ReceiveSharedContextPing(int32 User, const FJsonObject& Data)
    {
        FString Scene, Color;
        FVector Point;
        if (User <= 0 || User == FSession::Get().UserId || !Data.TryGetStringField(TEXT("scene"), Scene) ||
            Scene.IsEmpty() || Scene != SubscribedMap || Scene != CurrentPingMap() ||
            !Data.TryGetNumberField(TEXT("x"), Point.X) || !Data.TryGetNumberField(TEXT("y"), Point.Y) ||
            !Data.TryGetNumberField(TEXT("z"), Point.Z) || Point.ContainsNaN() || Point.GetAbsMax() > 1e9) return;
        Data.TryGetStringField(TEXT("color"), Color);
        ShowIncomingContextPing(Point, Color);
        NoteIncomingPing(User, Point);
    }

    void NoteIncomingPing(int32 User, const FVector& Position)
    {
        if (IsSimplePingMode() || User <= 0 || User == FSession::Get().UserId) return;
        FString Name = TEXT("Teammate");
        const auto& People = FSession::Get().Participants();
        for (int32 Index = 0; Index < People.Num(); ++Index)
        {
            const auto Person = People[Index]->AsObject();
            if (!Person || Person->GetIntegerField(TEXT("userId")) != User) continue;
            Person->TryGetStringField(TEXT("username"), Name);
            break;
        }
        const FPingNotice Entry{ ++Sequence, DeveloperMap(), Name, Position };
        if (Recent.Num() == 8) Recent.RemoveAt(0, EAllowShrinking::No);
        Recent.Add(Entry);
        if (bHistory)
        {
            if (History.Num() == 16) History.RemoveAt(0, EAllowShrinking::No);
            History.Add(Entry);
        }
        if (!bPopup) return;
        ClosePopup();
        FNotificationInfo Notice(FText::FromString(Name + TEXT(" pinged ") + FPaths::GetBaseFilename(Entry.Map)));
        Notice.ExpireDuration = 8.0f;
        Notice.ButtonDetails.Emplace(FText::FromString(TEXT("Go to Ping")), FText::GetEmpty(), FSimpleDelegate::CreateLambda([Entry]
        {
            if (GoTo(Entry)) { Dismiss(Entry.Id); ClosePopup(); }
        }));
        Notice.ButtonDetails.Emplace(FText::FromString(TEXT("Dismiss")), FText::GetEmpty(), FSimpleDelegate::CreateLambda([Entry]
        { Dismiss(Entry.Id); ClosePopup(); }));
        if (const auto Item = FSlateNotificationManager::Get().AddNotification(Notice))
        {
            Item->SetCompletionState(SNotificationItem::CS_Pending);
            Popup = Item;
        }
    }

    TSharedRef<SWidget> MakePingHistory(bool bChat)
    {
        return SNew(SComboButton)
            .Visibility_Lambda([bChat]
            {
                return !IsSimplePingMode() && (bChat ? ShowPingChatHistory() && !History.IsEmpty() : !Recent.IsEmpty())
                    ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .ButtonContent()[SNew(STextBlock).Text_Lambda([bChat]
            {
                return FText::FromString(FString::Printf(TEXT("Recent Pings (%d)"), bChat ? History.Num() : Recent.Num()));
            })]
            .OnGetMenuContent_Lambda([bChat]() -> TSharedRef<SWidget>
            {
                auto Menu = SNew(SVerticalBox);
                const auto& Items = bChat ? History : Recent;
                for (int32 Index = Items.Num() - 1; Index >= 0; --Index)
                {
                    const auto Entry = Items[Index];
                    Menu->AddSlot().AutoHeight()
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth()
                        [
                            SNew(SButton).Text(FText::FromString(TEXT("Go to Ping · ") + Entry.Name))
                            .IsEnabled(!Entry.Map.IsEmpty())
                            .OnClicked_Lambda([Entry] { if (GoTo(Entry)) Dismiss(Entry.Id); return FReply::Handled(); })
                        ]
                        + SHorizontalBox::Slot().AutoWidth()
                        [
                            SNew(SButton).Text(FText::FromString(TEXT("Dismiss")))
                            .OnClicked_Lambda([Entry, bChat]
                            {
                                Dismiss(Entry.Id);
                                if (bChat) History.RemoveAll([Entry](const FPingNotice& Ping) { return Ping.Id == Entry.Id; });
                                return FReply::Handled();
                            })
                        ]
                    ];
                }
                return SNew(SBorder)[Menu];
            });
    }
}

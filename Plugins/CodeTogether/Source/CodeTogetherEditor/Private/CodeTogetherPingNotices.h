#pragma once
#include "CoreMinimal.h"
class FJsonObject;
class SWidget;
namespace CodeTogether
{
    inline constexpr TCHAR ScenePingEvent[] = TEXT("code-together.context-ping");
    inline constexpr TCHAR PingModeKey[] = TEXT("code-together.ping.unreal.mode");
    inline constexpr TCHAR PingPopupKey[] = TEXT("code-together.ping.unreal.popup");
    inline constexpr TCHAR PingChatKey[] = TEXT("code-together.ping.unreal.chat-history");
    bool IsSimplePingMode();
    bool ShowPingPopup();
    bool ShowPingChatHistory();
    void TickPingNotices();
    bool SendSharedContextPing(const FVector& Position);
    void ReceiveSharedContextPing(int32 User, const FJsonObject& Data);
    void NoteIncomingPing(int32 User, const FVector& Position);
    TSharedRef<SWidget> MakePingHistory(bool bChat);
}

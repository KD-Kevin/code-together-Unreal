#pragma once

#include "CoreMinimal.h"

namespace CodeTogether
{
    enum class ENotificationSound : uint8 { Join, Disconnect, Ping };
    const TCHAR* NotificationSoundName(ENotificationSound Sound);
    TArray<FString> NotificationClips(ENotificationSound Sound);
    FString NotificationClip(ENotificationSound Sound);
    double NotificationVolume(ENotificationSound Sound);
    void SaveNotificationClip(ENotificationSound Sound, const FString& Clip);
    void SaveNotificationVolume(ENotificationSound Sound, double Volume);
    void TickNotificationAudio();
    void StopNotificationAudio();
    FString DecodeNotificationWave(ENotificationSound Sound, double Volume, TArray<uint8>& Wave);
    FString PlayNotification(ENotificationSound Sound);
}

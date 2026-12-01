#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FPrimitiveDrawInterface;
class UWorld;

namespace CodeTogether
{
    inline constexpr TCHAR PresenceEnabledKey[] = TEXT("code-together.scene-presence.enabled");
    inline constexpr TCHAR PresencePositionKey[] = TEXT("code-together.scene-presence.position-lerp");
    inline constexpr TCHAR PresenceRotationKey[] = TEXT("code-together.scene-presence.rotation-lerp");
    inline constexpr TCHAR PresenceSleepKey[] = TEXT("code-together.scene-presence.sleep-seconds");

    double PresenceLerpWeight(double Rate, double Seconds);
    bool IsScenePresenceEnabled();
    double ScenePresencePositionRate();
    double ScenePresenceRotationRate();
    double ScenePresenceSleepSeconds();
    void SetPresenceMap(const FString& Scene, UWorld* World);
    bool ReceiveScenePresence(const FJsonObject& Data);
    void TickScenePresence();
    void DrawScenePresence(UWorld* World, FPrimitiveDrawInterface* PDI);
}

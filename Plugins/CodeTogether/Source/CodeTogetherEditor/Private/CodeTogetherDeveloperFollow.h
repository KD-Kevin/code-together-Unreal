#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FLevelEditorViewportClient;

namespace CodeTogether
{
    inline constexpr TCHAR DeveloperSceneEvent[] = TEXT("code-together.developer-scene");
    void TickDeveloperFollow();
    void ReceiveDeveloperScene(int32 User, const TSharedPtr<FJsonObject>& Data);
    void ToggleDeveloperFollow(int32 User);
    int32 FollowedDeveloper();
    const FString& DeveloperFollowStatus();
    FLevelEditorViewportClient* DeveloperViewport();
    FString DeveloperProjectId();
    FString DeveloperMap();
    bool OpenDeveloperMap(const FString& Package, FString& Error);
}

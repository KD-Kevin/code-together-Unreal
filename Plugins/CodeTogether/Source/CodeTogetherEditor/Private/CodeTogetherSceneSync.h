#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FJsonValue;
class UWorld;

namespace CodeTogether
{
    bool DecodeSceneTransform(const TArray<TSharedPtr<FJsonValue>>& Values, FTransform& Result);
    void ResetSceneSync(const FString& Scene, UWorld* World);
    bool ReceiveSceneSync(const FJsonObject& Data);
    bool CanRequestSceneSync();
    bool IsSceneAuthority();
    bool HasSceneReview();
    FText SceneSyncStatus();
    FText SceneSyncReviewDetails();
    void RequestSceneSync();
    void ApplySceneSync();
    void DismissSceneSync();
    void TickSceneSync();
    void ScenePackageSaved(const UPackage* Package);
    int32 SceneSyncMode();
    void SetSceneSyncMode(int32 Mode);
    bool ReviewSceneOverrides();
    void SetReviewSceneOverrides(bool bReview);
}

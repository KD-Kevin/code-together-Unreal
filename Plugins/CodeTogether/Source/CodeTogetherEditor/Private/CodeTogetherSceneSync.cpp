#include "CodeTogetherSceneSync.h"

#include "CodeTogetherDrawing.h"
#include "CodeTogetherSession.h"
#include "CodeTogetherPreferences.h"
#include "Misc/Crc.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"

namespace CodeTogether
{
    bool DecodeSceneTransform(const TArray<TSharedPtr<FJsonValue>>& Values, FTransform& Result)
    {
        if (Values.Num() != 9)
            return false;
        double Parts[9];
        for (int32 Index = 0; Index < 9; ++Index)
        {
            if (!Values[Index] || Values[Index]->Type != EJson::Number || !Values[Index]->TryGetNumber(Parts[Index]) || !FMath::IsFinite(Parts[Index]) ||
                FMath::Abs(Parts[Index]) > (Index < 3 ? 1.e9 : Index < 6 ? 360.0 : 10000.0))
                return false;
        }
        Result = FTransform(FRotator(Parts[3], Parts[4], Parts[5]), FVector(Parts[0], Parts[1], Parts[2]), FVector(Parts[6], Parts[7], Parts[8]));
        return true;
    }

    namespace
    {
        struct FTransformOverride
        {
            TWeakObjectPtr<AActor> Actor;
            FTransform Before;
            FTransform After;
            FGuid Id;
            FString LabelBefore, LabelAfter, MeshBefore, MeshPath;
            bool bHiddenBefore = false, bHiddenAfter = false;
            bool bCreate = false, bDelete = false;
        };

        FString MapId;
        TWeakObjectPtr<UWorld> SyncWorld;
        TArray<FTransformOverride> Review;
        int32 LatestRevision = 0;
        int32 ReviewRevision = 0;
        bool bAuthority = false;
        FString Feedback;
        FText ReviewDetails;
        constexpr TCHAR ModeKey[] = TEXT("code-together.scene-sync.mode");
        constexpr TCHAR ReviewKey[] = TEXT("code-together.scene-sync.review-overrides");
        enum class ESyncMode : uint8 { Active, Discrete, Join, Off };
        ESyncMode Mode = ESyncMode::Discrete;
        bool bReviewOverrides = false;
        bool bInitialPull = true;
        bool bManualPull = false;
        bool bPublishing = false;
        bool bSaved = false;
        bool bAnnounceMode = true;
        int32 RequestedRevision = 0;
        double NextPoll = 0;
        double NextPublish = 0;
        double RequestDeadline = 0;
        TOptional<uint32> PublishedHash;
        TOptional<uint32> AppliedSceneHash;

        bool CanSyncActor(const AActor* Actor)
        {
            return IsValid(Actor) && Actor->GetRootComponent() && Actor->GetActorGuid().IsValid() && !Actor->GetAttachParentActor() &&
                !Actor->HasAnyFlags(RF_Transient) && Actor->IsEditable() && !Actor->IsTemplate();
        }

        bool CanSyncLifecycle(const AActor* Actor)
        {
            if (!CanSyncActor(Actor) || Actor->GetClass() != AStaticMeshActor::StaticClass())
                return false;
            TArray<AActor*> Children;
            Actor->GetAttachedActors(Children);
            return Children.IsEmpty();
        }

        FString StaticMeshPath(const AActor* Actor)
        {
            if (const auto* MeshActor = Cast<AStaticMeshActor>(Actor))
                if (const UStaticMesh* Mesh = MeshActor->GetStaticMeshComponent()->GetStaticMesh())
                    return Mesh->GetPathName();
            return {};
        }

        bool IsCurrentMap()
        {
            return !MapId.IsEmpty() && SyncWorld.IsValid() && GEditor && !GEditor->PlayWorld &&
                GEditor->GetEditorWorldContext().World() == SyncWorld.Get() && FSession::Get().SupportsSceneGuides();
        }

        uint32 LocalSceneHash()
        {
            uint32 Hash = 0;
            const auto& Actors = SyncWorld->PersistentLevel->Actors;
            for (int32 Index = 0; Index < Actors.Num(); ++Index)
            {
                const AActor* Actor = Actors[Index];
                if (!CanSyncActor(Actor))
                    continue;
                const FGuid Id = Actor->GetActorGuid();
                const FVector Position = Actor->GetActorLocation(), Scale = Actor->GetActorScale3D();
                const FQuat Rotation = Actor->GetActorQuat();
                const bool bHidden = Actor->IsHidden();
                Hash = FCrc::MemCrc32(&Id, sizeof(Id), Hash);
                Hash = FCrc::MemCrc32(&Position, sizeof(Position), Hash);
                Hash = FCrc::MemCrc32(&Scale, sizeof(Scale), Hash);
                Hash = FCrc::MemCrc32(&Rotation, sizeof(Rotation), Hash);
                Hash = FCrc::MemCrc32(&bHidden, sizeof(bHidden), Hash);
                Hash = FCrc::StrCrc32(*Actor->GetActorLabel(), Hash);
                Hash = FCrc::StrCrc32(*StaticMeshPath(Actor), Hash);
            }
            return Hash;
        }

        TSharedRef<FJsonObject> SyncMessage(const TCHAR* State)
        {
            auto Message = MakeShared<FJsonObject>();
            Message->SetStringField(TEXT("state"), State);
            Message->SetStringField(TEXT("scene"), MapId);
            Message->SetNumberField(TEXT("revision"), LatestRevision);
            return Message;
        }
    }

    void ResetSceneSync(const FString& Scene, UWorld* World)
    {
        MapId = Scene;
        SyncWorld = World;
        Review.Reset();
        LatestRevision = ReviewRevision = 0;
        bAuthority = false;
        bInitialPull = true;
        bManualPull = bPublishing = false;
        bSaved = false;
        bAnnounceMode = true;
        RequestedRevision = 0;
        PublishedHash.Reset();
        AppliedSceneHash.Reset();
        Feedback.Reset();
    }

    int32 SceneSyncMode() { return static_cast<int32>(Mode); }
    bool ReviewSceneOverrides() { return bReviewOverrides; }

    void SetSceneSyncMode(int32 Value)
    {
        if (Value >= 0 && Value <= 3 && FSharedPreferences::Local().WriteNumber(ModeKey, Value))
            NextPoll = 0;
    }

    void SetReviewSceneOverrides(bool bReview)
    {
        if (FSharedPreferences::Local().WriteBool(ReviewKey, bReview))
            bReviewOverrides = bReview;
    }

    bool CanRequestSceneSync()
    {
        return IsCurrentMap() && Mode != ESyncMode::Off && (bAuthority || LatestRevision > 0);
    }

    bool IsSceneAuthority() { return bAuthority; }
    bool HasSceneReview() { return !Review.IsEmpty() && IsCurrentMap() && ReviewRevision == LatestRevision; }
    FText SceneSyncReviewDetails() { return ReviewDetails; }

    FText SceneSyncStatus()
    {
        if (Mode == ESyncMode::Off)
            return NSLOCTEXT("CodeTogether", "SyncOff", "Scene sync is off.");
        if (!Feedback.IsEmpty())
            return FText::FromString(Feedback);
        if (MapId.IsEmpty())
            return NSLOCTEXT("CodeTogether", "SyncSaveMap", "Open a saved map to sync actors.");
        if (LatestRevision == 0)
            return bAuthority ? NSLOCTEXT("CodeTogether", "SyncReady", "Ready to publish the scene.") :
                NSLOCTEXT("CodeTogether", "SyncNoUpdate", "No scene update available.");
        return FText::Format(NSLOCTEXT("CodeTogether", "SyncRevision", "Scene revision {0}"), FText::AsNumber(LatestRevision));
    }

    void PublishScene(bool bManual)
    {
        FSession& Session = FSession::Get();
        uint32 Hash = 0;
        TArray<TSharedPtr<FJsonValue>> Actors;
        TArray<TSharedPtr<FJsonValue>> Present;
        const ULevel* Level = SyncWorld->PersistentLevel;
        if (!Level)
            return;
        for (int32 Index = 0; Index < Level->Actors.Num(); ++Index)
        {
            const AActor* Actor = Level->Actors[Index];
            if (IsValid(Actor) && Actor->GetActorGuid().IsValid())
            {
                if (Present.Num() >= 4096)
                {
                    Feedback = TEXT("Scene sync supports up to 4,096 actor IDs per map.");
                    return;
                }
                const FGuid Id = Actor->GetActorGuid();
                Hash = FCrc::MemCrc32(&Id, sizeof(Id), Hash);
                Present.Add(MakeShared<FJsonValueString>(Id.ToString(EGuidFormats::Digits).ToLower()));
            }
            if (!CanSyncActor(Actor))
                continue;
            if (Actors.Num() >= 1024)
            {
                Feedback = TEXT("Scene sync supports up to 1,024 eligible actors per map.");
                return;
            }
            const FVector Position = Actor->GetActorLocation();
            const FRotator Rotation = Actor->GetActorRotation().GetNormalized();
            const FVector Scale = Actor->GetActorScale3D();
            const double Parts[] = { Position.X, Position.Y, Position.Z, Rotation.Pitch, Rotation.Yaw, Rotation.Roll, Scale.X, Scale.Y, Scale.Z };
            const FGuid Id = Actor->GetActorGuid();
            Hash = FCrc::MemCrc32(&Id, sizeof(Id), Hash);
            Hash = FCrc::MemCrc32(Parts, sizeof(Parts), Hash);
            TArray<TSharedPtr<FJsonValue>> Values;
            Values.Reserve(UE_ARRAY_COUNT(Parts));
            for (int32 Component = 0; Component < UE_ARRAY_COUNT(Parts); ++Component)
                Values.Add(MakeShared<FJsonValueNumber>(Parts[Component]));
            auto Record = MakeShared<FJsonObject>();
            Record->SetStringField(TEXT("id"), Id.ToString(EGuidFormats::Digits).ToLower());
            Record->SetArrayField(TEXT("transform"), MoveTemp(Values));
            const FString Label = Actor->GetActorLabel().Left(240);
            const bool bHidden = Actor->IsHidden();
            Hash = FCrc::StrCrc32(*Label, Hash);
            Hash = FCrc::MemCrc32(&bHidden, sizeof(bHidden), Hash);
            Record->SetStringField(TEXT("label"), Label);
            Record->SetBoolField(TEXT("hidden"), bHidden);
            if (CanSyncLifecycle(Actor))
            {
                const FString Path = StaticMeshPath(Actor);
                if (!Path.IsEmpty() && Path.Len() <= 300 && FPackageName::IsValidObjectPath(Path))
                {
                    Hash = FCrc::StrCrc32(*Path, Hash);
                    Record->SetStringField(TEXT("mesh"), Path);
                }
            }
            Actors.Add(MakeShared<FJsonValueObject>(Record));
        }
        if (!bManual && PublishedHash.IsSet() && PublishedHash.GetValue() == Hash)
            return;
        const auto Message = SyncMessage(TEXT("sync.publish"));
        Message->SetArrayField(TEXT("actors"), MoveTemp(Actors));
        Message->SetArrayField(TEXT("present"), MoveTemp(Present));
        if (Session.Send(SceneGuideType, TEXT("server"), Message))
        {
            PublishedHash = Hash;
            bPublishing = true;
            RequestDeadline = FPlatformTime::Seconds() + 4;
        }
    }

    void RequestSceneSync()
    {
        if (!CanRequestSceneSync() || bPublishing)
            return;
        Review.Reset();
        Feedback.Reset();
        if (bAuthority)
            PublishScene(true);
        else
        {
            bManualPull = FSession::Get().Send(SceneGuideType, TEXT("server"), SyncMessage(TEXT("sync.pull")));
            if (bManualPull)
                RequestDeadline = FPlatformTime::Seconds() + 4;
        }
    }

    void TickSceneSync()
    {
        const double Now = FPlatformTime::Seconds();
        if (Now >= NextPoll)
        {
            const auto& Preferences = FSharedPreferences::Local();
            const auto LatestMode = static_cast<ESyncMode>(static_cast<int32>(FMath::Clamp(Preferences.ReadNumber(ModeKey, 1), 0.0, 3.0)));
            if (Mode != LatestMode)
            {
                Mode = LatestMode;
                bManualPull = false;
                bInitialPull = true;
                bSaved = false;
                bAnnounceMode = true;
                RequestedRevision = 0;
                if (Mode == ESyncMode::Off)
                    Review.Reset();
            }
            bReviewOverrides = Preferences.ReadBool(ReviewKey, false);
            NextPoll = Now + 0.5;
        }
        if (!IsCurrentMap())
            return;
        if (bAnnounceMode)
        {
            static constexpr const TCHAR* Modes[] = { TEXT("active"), TEXT("discrete"), TEXT("join"), TEXT("off") };
            const auto Message = SyncMessage(TEXT("sync.mode"));
            Message->SetStringField(TEXT("mode"), Modes[static_cast<int32>(Mode)]);
            bAnnounceMode = !FSession::Get().Send(SceneGuideType, TEXT("server"), Message);
        }
        if (Mode == ESyncMode::Off)
            return;
        if (bPublishing && Now >= RequestDeadline)
        {
            bPublishing = false;
            PublishedHash.Reset();
        }
        if (bManualPull && Now >= RequestDeadline)
        {
            bManualPull = false;
            Feedback = TEXT("The scene update did not arrive. Try reviewing it again.");
        }
        if (bAuthority)
        {
            if ((Mode == ESyncMode::Active || (Mode == ESyncMode::Discrete && bSaved)) && !bPublishing && Now >= NextPublish)
            {
                bSaved = false;
                NextPublish = Now + 1;
                PublishScene(false);
            }
            return;
        }
        if (!bManualPull && LatestRevision > RequestedRevision && (Mode != ESyncMode::Join || bInitialPull))
        {
            if (FSession::Get().Send(SceneGuideType, TEXT("server"), SyncMessage(TEXT("sync.pull"))))
            {
                RequestedRevision = LatestRevision;
                bInitialPull = false;
            }
        }
    }

    void ScenePackageSaved(const UPackage* Package)
    {
        if (IsCurrentMap() && bAuthority && Mode == ESyncMode::Discrete && SyncWorld->GetOutermost() == Package)
            bSaved = true;
    }

    bool ReceiveSceneSync(const FJsonObject& Data)
    {
        FString State;
        if (!Data.TryGetStringField(TEXT("state"), State) || !State.StartsWith(TEXT("sync.")))
            return false;
        FString Scene;
        if (!IsCurrentMap() || !Data.TryGetStringField(TEXT("scene"), Scene) || Scene != MapId)
            return true;
        if (State == TEXT("sync.seed"))
        {
            if (bAuthority && LatestRevision == 0 && Mode == ESyncMode::Discrete)
                bSaved = true;
            return true;
        }
        if (State == TEXT("sync.rejected"))
        {
            bPublishing = false;
            PublishedHash.Reset();
            Data.TryGetStringField(TEXT("reason"), Feedback);
            return true;
        }
        int32 Revision = 0;
        if (!Data.TryGetNumberField(TEXT("revision"), Revision) || Revision < LatestRevision)
            return true;
        if (State == TEXT("sync.status"))
        {
            Data.TryGetBoolField(TEXT("authority"), bAuthority);
            if (Revision > LatestRevision)
            {
                bPublishing = false;
                LatestRevision = Revision;
                Review.Reset();
                Feedback.Reset();
            }
            return true;
        }
        const TArray<TSharedPtr<FJsonValue>>* Actors = nullptr;
        if (Mode == ESyncMode::Off || State != TEXT("sync.snapshot") || !Data.TryGetArrayField(TEXT("actors"), Actors) || Actors->Num() > 1024 ||
            Revision != LatestRevision || !SyncWorld->PersistentLevel)
            return true;
        Review.Reset();
        ReviewRevision = Revision;
        TMap<FGuid, AActor*> ById;
        const auto& Current = SyncWorld->PersistentLevel->Actors;
        for (int32 Index = 0; Index < Current.Num(); ++Index)
        {
            AActor* Actor = Current[Index];
            if (IsValid(Actor) && Actor->GetActorGuid().IsValid())
                ById.Add(Actor->GetActorGuid(), Actor);
        }
        int32 Missing = 0;
        FString Changes;
        for (int32 Index = 0; Index < Actors->Num(); ++Index)
        {
            const auto Actor = (*Actors)[Index]->AsObject();
            FString Id;
            FGuid Guid;
            const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
            FTransform After;
            if (!Actor || !Actor->TryGetStringField(TEXT("id"), Id) || !FGuid::ParseExact(Id, EGuidFormats::Digits, Guid) ||
                !Actor->TryGetArrayField(TEXT("transform"), Values) || !DecodeSceneTransform(*Values, After))
                continue;
            AActor* Target = ById.FindRef(Guid);
            FString Mesh;
            Actor->TryGetStringField(TEXT("mesh"), Mesh);
            if (!FPackageName::IsValidObjectPath(Mesh))
                Mesh.Reset();
            if (!Target && Mesh.IsEmpty())
            {
                ++Missing;
                continue;
            }
            if (Target && !CanSyncActor(Target))
                continue;
            FTransformOverride Entry;
            Entry.Actor = Target;
            Entry.Id = Guid;
            Entry.After = After;
            Entry.Before = Target ? Target->GetActorTransform() : FTransform::Identity;
            Entry.LabelBefore = Target ? Target->GetActorLabel() : FString();
            Entry.LabelAfter = Entry.LabelBefore;
            Actor->TryGetStringField(TEXT("label"), Entry.LabelAfter);
            Entry.bHiddenBefore = Target && Target->IsHidden();
            Entry.bHiddenAfter = Entry.bHiddenBefore;
            Actor->TryGetBoolField(TEXT("hidden"), Entry.bHiddenAfter);
            Entry.bCreate = !Target;
            Entry.MeshBefore = StaticMeshPath(Target);
            if (Entry.bCreate || (!Mesh.IsEmpty() && CanSyncLifecycle(Target) && Mesh != Entry.MeshBefore))
                Entry.MeshPath = MoveTemp(Mesh);
            const FTransform& Before = Entry.Before;
            if (Entry.bCreate || !Entry.MeshPath.IsEmpty() || !Before.Equals(After, 0.0001) || Entry.LabelBefore != Entry.LabelAfter || Entry.bHiddenBefore != Entry.bHiddenAfter)
            {
                if (Review.Num() < 20)
                {
                    TArray<FString, TInlineAllocator<5>> Fields;
                    if (Entry.bCreate)
                        Fields.Add(TEXT("add static mesh actor"));
                    else
                    {
                        if (!Before.GetLocation().Equals(After.GetLocation(), 0.0001)) Fields.Add(TEXT("position"));
                        if (!Before.GetRotation().Equals(After.GetRotation(), 0.0001)) Fields.Add(TEXT("rotation"));
                        if (!Before.GetScale3D().Equals(After.GetScale3D(), 0.0001)) Fields.Add(TEXT("scale"));
                        if (Entry.LabelBefore != Entry.LabelAfter) Fields.Add(TEXT("label"));
                        if (Entry.bHiddenBefore != Entry.bHiddenAfter) Fields.Add(TEXT("hidden in game"));
                        if (!Entry.MeshPath.IsEmpty()) Fields.Add(TEXT("static mesh"));
                    }
                    if (!Changes.IsEmpty())
                        Changes += TEXT("\n");
                    Changes += (Target ? Entry.LabelBefore : Entry.LabelAfter) + TEXT(" · ") + FString::Join(Fields, TEXT(", "));
                }
                Review.Add(MoveTemp(Entry));
            }
        }
        const TArray<TSharedPtr<FJsonValue>>* Removed = nullptr;
        if (Data.TryGetArrayField(TEXT("removed"), Removed) && Removed->Num() <= 4096)
        {
            for (int32 Index = 0; Index < Removed->Num(); ++Index)
            {
                FGuid Id;
                if (!FGuid::ParseExact((*Removed)[Index]->AsString(), EGuidFormats::Digits, Id))
                    continue;
                AActor* Target = ById.FindRef(Id);
                if (!CanSyncLifecycle(Target))
                    continue;
                FTransformOverride Entry;
                Entry.Actor = Target;
                Entry.Id = Id;
                Entry.Before = Target->GetActorTransform();
                Entry.LabelBefore = Target->GetActorLabel();
                Entry.bHiddenBefore = Target->IsHidden();
                Entry.MeshBefore = StaticMeshPath(Target);
                Entry.bDelete = true;
                if (Review.Num() < 20)
                {
                    if (!Changes.IsEmpty())
                        Changes += TEXT("\n");
                    Changes += Entry.LabelBefore + TEXT(" · remove static mesh actor");
                }
                Review.Add(MoveTemp(Entry));
            }
        }
        if (Review.Num() > 20)
            Changes += FString::Printf(TEXT("\nAnd %d more"), Review.Num() - 20);
        ReviewDetails = FText::FromString(MoveTemp(Changes));
        Feedback = FString::Printf(TEXT("Revision %d: %d actor changes to review, %d unsupported actors missing locally."), Revision, Review.Num(), Missing);
        const bool bLocalOverrides = SyncWorld->GetOutermost()->IsDirty() && (!AppliedSceneHash.IsSet() || AppliedSceneHash.GetValue() != LocalSceneHash());
        const bool bNeedsReview = bManualPull || bReviewOverrides || bLocalOverrides ||
            Review.ContainsByPredicate([](const FTransformOverride& Entry) { return Entry.bDelete; });
        bManualPull = false;
        if (!bNeedsReview)
            ApplySceneSync();
        return true;
    }

    void ApplySceneSync()
    {
        if (!HasSceneReview())
            return;
        TMap<FString, UStaticMesh*> Meshes;
        for (int32 Index = 0; Index < Review.Num(); ++Index)
        {
            const FTransformOverride& Entry = Review[Index];
            const AActor* Actor = Entry.Actor.Get();
            if (Entry.bCreate)
            {
                if (SyncWorld->PersistentLevel->Actors.ContainsByPredicate([&Entry](const AActor* Item)
                    { return IsValid(Item) && Item->GetActorGuid() == Entry.Id; }))
                {
                    Feedback = TEXT("An actor appeared during review. Review the revision again.");
                    Review.Reset();
                    return;
                }
            }
            else if (!CanSyncActor(Actor) || ((Entry.bDelete || !Entry.MeshPath.IsEmpty()) && !CanSyncLifecycle(Actor)) ||
                Actor->GetLevel() != SyncWorld->PersistentLevel || !Actor->GetActorTransform().Equals(Entry.Before, 0.0001) ||
                Actor->GetActorLabel() != Entry.LabelBefore || Actor->IsHidden() != Entry.bHiddenBefore || StaticMeshPath(Actor) != Entry.MeshBefore)
            {
                Feedback = TEXT("The map changed during review. Review the revision again before applying it.");
                Review.Reset();
                return;
            }
            if (!Entry.MeshPath.IsEmpty() && !Meshes.Contains(Entry.MeshPath))
            {
                UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Entry.MeshPath, nullptr, LOAD_NoWarn);
                if (!Mesh)
                {
                    Feedback = TEXT("A required static mesh asset is missing locally: ") + Entry.MeshPath;
                    return;
                }
                Meshes.Add(Entry.MeshPath, Mesh);
            }
        }
        const FScopedTransaction Transaction(NSLOCTEXT("CodeTogether", "ApplySceneRevision", "Apply Code Together Scene Revision"));
        int32 Applied = 0;
        for (int32 Index = 0; Index < Review.Num(); ++Index)
        {
            const FTransformOverride& Entry = Review[Index];
            AActor* Actor = Entry.Actor.Get();
            if (Entry.bCreate)
            {
                FActorSpawnParameters Parameters;
                Parameters.OverrideLevel = SyncWorld->PersistentLevel;
                Parameters.OverrideActorGuid = Entry.Id;
                Parameters.ObjectFlags = RF_Transactional;
                Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
                SyncWorld->PersistentLevel->Modify();
                auto* MeshActor = SyncWorld->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Entry.After, Parameters);
                if (!MeshActor)
                    continue;
                Actor = MeshActor;
            }
            if (!Actor)
                continue;
            Actor->Modify();
            if (Entry.bDelete)
            {
                if (SyncWorld->EditorDestroyActor(Actor, true))
                    ++Applied;
                continue;
            }
            Actor->GetRootComponent()->Modify();
            if (!Entry.MeshPath.IsEmpty())
                CastChecked<AStaticMeshActor>(Actor)->GetStaticMeshComponent()->SetStaticMesh(Meshes.FindRef(Entry.MeshPath));
            const bool bTransform = Actor->GetActorTransform().Equals(Entry.After, 0.0001) ||
                Actor->SetActorTransform(Entry.After, false, nullptr, ETeleportType::TeleportPhysics);
            if (bTransform)
            {
                if (!Entry.LabelAfter.IsEmpty())
                    Actor->SetActorLabel(Entry.LabelAfter);
                Actor->SetActorHiddenInGame(Entry.bHiddenAfter);
                Actor->PostEditMove(true);
                ++Applied;
            }
        }
        Feedback = FString::Printf(TEXT("Applied %d of %d actor changes from revision %d."), Applied, Review.Num(), ReviewRevision);
        if (Applied == Review.Num())
            AppliedSceneHash = LocalSceneHash();
        Review.Reset();
        GEditor->RedrawLevelEditingViewports();
    }

    void DismissSceneSync()
    {
        Review.Reset();
        Feedback.Reset();
    }
}

#include "CodeTogetherDeveloperFollow.h"
#include "CodeTogetherPreferences.h"
#include "CodeTogetherSession.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "GeneralProjectSettings.h"
#include "LevelEditorViewport.h"
#include "Misc/PackageName.h"
#include "Serialization/JsonSerializer.h"
#include "Widgets/SWindow.h"

namespace CodeTogether
{
    namespace
    {
        constexpr TCHAR FollowKey[] = TEXT("code-together.follow-developer");
        int32 Target = 0;
        FString Status;
        FString SessionId;
        double NextTick = 0, PoseAt = 0;
        bool bPublishing = false, bFollowing = false;
        TSharedPtr<FJsonObject> Pose;

        void SetTarget(int32 User)
        {
            if (Target == User)
                return;
            Target = User;
            Pose.Reset();
            bFollowing = false;
            Status = Target ? TEXT("Waiting for the developer’s Unreal viewport.") : TEXT("");
            ++FSession::Get().Revision;
        }

        void SendScene(const TSharedRef<FJsonObject>& Data)
        {
            Data->SetStringField(TEXT("project"), DeveloperProjectId());
            FSession::Get().Send(DeveloperSceneEvent, TEXT("server"), Data);
        }

        void ClearPose()
        {
            if (!bPublishing)
                return;
            auto Data = MakeShared<FJsonObject>();
            Data->SetStringField(TEXT("scene"), TEXT(""));
            SendScene(Data);
            bPublishing = false;
        }
    }

    FString DeveloperProjectId()
    {
        return GetDefault<UGeneralProjectSettings>()->ProjectID.ToString(EGuidFormats::Digits).ToLower();
    }

    FString DeveloperMap()
    {
        if (!GEditor || GEditor->PlayWorld)
            return {};
        const UWorld* World = GEditor->GetEditorWorldContext().World();
        if (!World)
            return {};
        FString Name = World->GetOutermost()->GetName();
        return Name.StartsWith(TEXT("/Game/")) && FPackageName::IsValidLongPackageName(Name) ? Name : FString();
    }

    FLevelEditorViewportClient* DeveloperViewport()
    {
        if (!GEditor || GEditor->PlayWorld)
            return nullptr;
        const UWorld* World = GEditor->GetEditorWorldContext().World();
        FLevelEditorViewportClient* View = nullptr;
        const auto& Clients = GEditor->GetLevelViewportClients();
        for (int32 Index = 0; Index < Clients.Num(); ++Index)
        {
            auto* Candidate = Clients[Index];
            if (Candidate && Candidate->GetWorld() == World && Candidate->IsPerspective() &&
                (!View || Candidate->Viewport == GEditor->GetActiveViewport()))
                View = Candidate;
        }
        return View;
    }

    bool OpenDeveloperMap(const FString& Package, FString& Error)
    {
        FString Filename;
        if (!GEditor || GEditor->PlayWorld || !Package.StartsWith(TEXT("/Game/")) || !FPackageName::IsValidLongPackageName(Package) ||
            !FPackageName::DoesPackageExist(Package, &Filename) || !FPaths::GetExtension(Filename, true).Equals(FPackageName::GetMapPackageExtension(), ESearchCase::IgnoreCase))
        {
            Error = TEXT("The map is unavailable in this project.");
            return false;
        }

        TArray<UPackage*> DirtyWorld, DirtyContent;
        FEditorFileUtils::GetDirtyWorldPackages(DirtyWorld);
        FEditorFileUtils::GetDirtyContentPackages(DirtyContent);
        const UWorld* World = GEditor->GetEditorWorldContext().World();
        if (!DirtyWorld.IsEmpty() || !DirtyContent.IsEmpty() || (World && World->GetOutermost()->IsDirty()))
        {
            Error = TEXT("Save or discard pending changes before switching maps.");
            return false;
        }
        if (!FEditorFileUtils::LoadMap(Filename, false, false))
        {
            Error = TEXT("Unreal could not open the map.");
            return false;
        }
        return true;
    }

    int32 FollowedDeveloper() { return Target; }
    const FString& DeveloperFollowStatus() { return Status; }

    void ToggleDeveloperFollow(int32 User)
    {
        auto& Session = FSession::Get();
        if (!Session.IsJoined() || User == Session.UserId)
            return;
        const int32 Next = User == Target ? 0 : User;
        auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("session"), Session.SessionId());
        Data->SetNumberField(TEXT("localUser"), Session.UserId);
        Data->SetNumberField(TEXT("user"), Next);
        FString Json;
        if (FJsonSerializer::Serialize(Data, TJsonWriterFactory<>::Create(&Json)) && FSharedPreferences::Local().WriteJson(FollowKey, Json))
            SetTarget(Next);
    }

    void ReceiveDeveloperScene(int32 User, const TSharedPtr<FJsonObject>& Data)
    {
        if (Target == 0 || User != Target || !Data || Data->GetStringField(TEXT("project")) != DeveloperProjectId())
            return;
        Pose = Data;
        PoseAt = FPlatformTime::Seconds();
    }

    void TickDeveloperFollow()
    {
        const double Now = FPlatformTime::Seconds();
        if (Now < NextTick)
            return;
        NextTick = Now + 0.25;
        auto& Session = FSession::Get();
        const FString CurrentSession = Session.IsJoined() ? Session.SessionId() : FString();
        if (SessionId != CurrentSession)
        {
            SessionId = CurrentSession;
            SetTarget(0);
            bPublishing = false;
        }
        if (SessionId.IsEmpty())
            return;

        FString Json;
        TSharedPtr<FJsonObject> Selection;
        int32 User = 0;
        if (FSharedPreferences::Local().ReadJson(FollowKey, Json) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Selection) &&
            Selection && Selection->GetStringField(TEXT("session")) == SessionId && Selection->GetIntegerField(TEXT("localUser")) == Session.UserId)
            Selection->TryGetNumberField(TEXT("user"), User);
        SetTarget(User > 0 && User != Session.UserId ? User : 0);
        if (!Session.SupportsDeveloperScene())
        {
            if (Target) Status = TEXT("This host does not support engine following.");
            return;
        }

        auto* View = DeveloperViewport();
        const FString Map = DeveloperMap();
        if (Target == 0)
        {
            if (!View || Map.IsEmpty() || !FSlateApplication::IsInitialized() || !FSlateApplication::Get().IsActive())
            {
                ClearPose();
                return;
            }
            auto Data = MakeShared<FJsonObject>();
            const FVector Position = View->GetViewLocation();
            const FQuat Rotation = View->GetViewRotation().Quaternion();
            Data->SetStringField(TEXT("scene"), Map);
            Data->SetNumberField(TEXT("x"), Position.X);
            Data->SetNumberField(TEXT("y"), Position.Y);
            Data->SetNumberField(TEXT("z"), Position.Z);
            Data->SetNumberField(TEXT("qx"), Rotation.X);
            Data->SetNumberField(TEXT("qy"), Rotation.Y);
            Data->SetNumberField(TEXT("qz"), Rotation.Z);
            Data->SetNumberField(TEXT("qw"), Rotation.W);
            Data->SetNumberField(TEXT("viewSize"), View->ViewFOV);
            Data->SetBoolField(TEXT("orthographic"), false);
            SendScene(Data);
            bPublishing = true;
            return;
        }
        ClearPose();
        if (!View)
        {
            bFollowing = false;
            Status = TEXT("Waiting for an Unreal level viewport outside Play mode.");
            return;
        }

        FString Activity, Name;
        const auto& People = Session.Participants();
        for (int32 Index = 0; Index < People.Num(); ++Index)
        {
            const auto Person = People[Index]->AsObject();
            if (Person && Person->GetIntegerField(TEXT("userId")) == Target)
            {
                Person->TryGetStringField(TEXT("activity"), Activity);
                Person->TryGetStringField(TEXT("username"), Name);
                break;
            }
        }
        if (Activity != TEXT("engine") && Activity != TEXT("idle"))
        {
            Pose.Reset();
            bFollowing = false;
            Status = TEXT("Waiting for the developer to return to Unreal.");
            return;
        }

        auto Request = MakeShared<FJsonObject>();
        Request->SetNumberField(TEXT("followUser"), Target);
        SendScene(Request);
        if (!Pose || Now - PoseAt > 1.5)
        {
            bFollowing = false;
            Status = TEXT("Waiting for their viewport in this Unreal project.");
            return;
        }

        const FString Destination = Pose->GetStringField(TEXT("scene"));
        if (Destination != Map)
        {
            static double NextMapOpen = 0;
            if (Now < NextMapOpen) return;
            NextMapOpen = Now + 2;
            OpenDeveloperMap(Destination, Status);
            return;
        }

        FVector Position;
        FQuat Rotation;
        double Fov = 0;
        if (!Pose->TryGetNumberField(TEXT("x"), Position.X) || !Pose->TryGetNumberField(TEXT("y"), Position.Y) ||
            !Pose->TryGetNumberField(TEXT("z"), Position.Z) || !Pose->TryGetNumberField(TEXT("qx"), Rotation.X) ||
            !Pose->TryGetNumberField(TEXT("qy"), Rotation.Y) || !Pose->TryGetNumberField(TEXT("qz"), Rotation.Z) ||
            !Pose->TryGetNumberField(TEXT("qw"), Rotation.W) || !Pose->TryGetNumberField(TEXT("viewSize"), Fov) ||
            Position.ContainsNaN() || Rotation.ContainsNaN() || !FMath::IsNearlyEqual(Rotation.SizeSquared(), 1.0, 0.03) || !FMath::IsFinite(Fov))
            return;

        if (!bFollowing && FSlateApplication::IsInitialized())
        {
            auto& Slate = FSlateApplication::Get();
            const auto Windows = Slate.GetInteractiveTopLevelWindows();
            if (!Windows.IsEmpty())
                Windows[0]->BringToFront(true);
        }
        bFollowing = true;
        View->SetViewLocation(Position);
        View->SetViewRotation(Rotation.GetNormalized().Rotator());
        View->ViewFOV = static_cast<float>(FMath::Clamp(Fov, 5.0, 170.0));
        View->Invalidate();
        Status = TEXT("Following ") + Name + TEXT(" · ") + FPackageName::GetShortName(Destination);
    }
}

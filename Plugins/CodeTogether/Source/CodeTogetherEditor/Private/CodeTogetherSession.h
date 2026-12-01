#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformProcess.h"

namespace CodeTogether
{
    class FSession
    {
    public:
        static FSession& Get();
        static FString RuntimeFolder();
        static FString LocateRuntime(const FString& Folder);
        bool SelectRuntime(const FString& Folder);
        const FString& SelectedRuntime() const { return RuntimeDirectory; }
        bool HasRuntime() const { return !RuntimeDirectory.IsEmpty(); }
        static bool TryMakeEndpoint(FString Address, int32 Port, FString& Endpoint);
        void Tick();
        void Stop();
        bool Start(const FString& Runtime, bool bStartCoordinator = false);
        bool Request(const TCHAR* Operation, TSharedPtr<FJsonObject> Options = nullptr);
        bool Send(const TCHAR* Type, const TCHAR* Route, const TSharedRef<FJsonObject>& Data);
        bool Favorite(const TSharedPtr<FJsonObject>& Entry, bool bEnabled);
        bool IsRunning() const { return Process.IsValid(); }
        bool IsJoined() const;
        bool IsAvailable() const;
        bool IsLocalHost() const;
        TSharedPtr<FJsonObject> LocalHostRecord() const;
        FString Phase() const;
        FString ServerName() const;
        FString SessionId() const;
        bool SupportsDeveloperScene() const { return bDeveloperScene && IsJoined(); }
        bool SupportsContextPings() const { return bContextPings && IsJoined(); }
        bool SupportsSceneGuides() const { return bSceneGuides && IsJoined(); }
        const TSharedPtr<FJsonObject>& AiWorkspace() const;
        bool HasLocalAiWorkspace() const;
        FString AiConnectorState() const;
        bool CanStopAiConnector() const;
        bool UsesSharedAiWorkspace() const;
        bool HasSharedAiWorkspace() const;
        void UseLocalAiWorkspace(bool bLocal);
        bool AiRequest(const TCHAR* Operation, TSharedPtr<FJsonObject> Options = nullptr);
        bool AskAgent(const FString& Id, const FString& Prompt);
        int32 AiRevision = 0;
        bool bShareAi = false;
        FString AiFeedback, AiReply, SelectedAgent;
        bool bShowManualAiAttachment = false;
        FString PrimaryAiAgent() const;
        FText Status() const;
        const FString& SessionColor() const { return LocalColor; }
        bool IsColorAvailable(const FString& Color) const;
        const TArray<TSharedPtr<FJsonValue>>& List(const TCHAR* Key) const;
        TSharedPtr<FJsonObject> LastHost() const;
        TSharedPtr<FJsonObject> HostedHistory(const FString& Id) const;
        TSharedPtr<FJsonObject> OnlineServer(const FString& Url) const;
        const TArray<TSharedPtr<FJsonValue>>& Participants() const { return Users; }
        const TArray<FString>& Transcript() const { return Chat; }
        int32 Revision = 0;
        int32 SavedRevision = 0;
        int32 HostedPort = 0;
        int32 UserId = 0;
        int32 JoinGeneration = 0;
        FString MaxUsers;
        FString Error;
        FString RuntimeDirectory;
        TSharedPtr<FJsonObject> Moderation;
        TArray<TSharedPtr<FJsonValue>> SceneActivity;

    private:
        bool Write(const TSharedRef<FJsonObject>& Frame);
        void Receive(const FString& Line);
        void RefreshColors();
        FProcHandle Process;
        void* Input = nullptr;
        void* Output = nullptr;
        TArray<uint8> Pending;
        TSharedPtr<FJsonObject> State;
        TSharedPtr<FJsonObject> Saved;
        TArray<TSharedPtr<FJsonValue>> Users;
        FString LocalColor;
        TArray<FString> OtherColors;
        TArray<FString> Chat;
        FString HostedName;
        FString HostedSessionId;
        int32 NextId = 0;
        double NextRuntimeRead = 0;
        bool bLastEngineActivity = false;
        double NextActivityUpdate = 0;
        bool bSceneGuides = false, bDeveloperScene = false, bContextPings = false;
        bool bSharedAi = false;
        bool bPreferLocalAi = false;
        double NextAiRefresh = 0;
        double SharedAiDeadline = 0;
        FString SharedAiRequest;
        TSharedPtr<FJsonObject> LocalAi, SharedAi;
    };
}

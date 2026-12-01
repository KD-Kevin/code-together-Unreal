#include "CodeTogetherSession.h"
#include "CodeTogetherDeveloperFollow.h"
#include "CodeTogetherPingNotices.h"
#include "CodeTogetherDrawing.h"
#include "CodeTogetherSceneSync.h"
#include "CodeTogetherScenePresence.h"

#include "CodeTogetherPreferences.h"
#include "Containers/StringConv.h"
#include "HAL/FileManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"

namespace CodeTogether
{
    static constexpr TCHAR SharedAiType[] = TEXT("code-together.ai");
    static constexpr TCHAR RuntimeKey[] = TEXT("code-together.connection.runtime-folder");

    FSession& FSession::Get()
    {
        static FSession Session;
        return Session;
    }

    bool FSession::TryMakeEndpoint(FString Address, int32 Port, FString& Endpoint)
    {
        Endpoint.Reset();
        Address.TrimStartAndEndInline();
        if (Port < 1 || Port > 65535 || Address.IsEmpty() || Address.Len() > 253)
            return false;
        for (int32 Index = 0; Index < Address.Len(); ++Index)
        {
            const TCHAR Char = Address[Index];
            if (!FChar::IsAlnum(Char) && Char != TEXT('.') && Char != TEXT('-') && Char != TEXT(':') && Char != TEXT('[') && Char != TEXT(']'))
                return false;
        }
        if (Address.Contains(TEXT(":")) && !Address.StartsWith(TEXT("[")))
            Address = TEXT("[") + Address + TEXT("]");
        Endpoint = FString::Printf(TEXT("ws://%s:%d"), *Address, Port);
        return true;
    }

    FString FSession::RuntimeFolder()
    {
        FString Runtime = LocateRuntime(FSharedPreferences::Local().ReadString(RuntimeKey));
        if (Runtime.IsEmpty())
            Runtime = LocateRuntime(FPlatformMisc::GetEnvironmentVariable(TEXT("SHARED_PERSPECTIVE_HOME")));
        for (FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()); Runtime.IsEmpty();)
        {
            FPaths::NormalizeDirectoryName(Folder);
            Runtime = LocateRuntime(FPaths::Combine(Folder, TEXT("Shared Perspective")));
            const FString Parent = FPaths::GetPath(Folder);
            if (Parent.IsEmpty() || Parent == Folder)
                break;
            Folder = Parent;
        }
        return Runtime;
    }

    FString FSession::LocateRuntime(const FString& Folder)
    {
        if (Folder.TrimStartAndEnd().IsEmpty())
            return {};
        const FString Base = FPaths::ConvertRelativePathToFull(Folder);
        const FString Candidates[] = { Base, FPaths::Combine(Base, TEXT("server")), FPaths::Combine(Base, TEXT("Shared Perspective/server")) };
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Candidates); ++Index)
        {
            const FString& Directory = Candidates[Index];
            if (FPaths::FileExists(FPaths::Combine(Directory, TEXT("src/SharedServer.ts"))) &&
                FPaths::FileExists(FPaths::Combine(Directory, TEXT("src/local-session.ts"))) &&
                FPaths::FileExists(FPaths::Combine(Directory, TEXT("node_modules/tsx/dist/loader.mjs"))))
                return Directory;
        }
        return {};
    }

    bool FSession::SelectRuntime(const FString& Folder)
    {
        const FString Directory = LocateRuntime(Folder);
        if (Directory.IsEmpty())
        {
            Error = TEXT("Select the Shared Perspective project with its server dependencies installed.");
            return false;
        }
        if (!FSharedPreferences::Local().WriteString(RuntimeKey, Directory))
        {
            Error = TEXT("Could not save the Shared Perspective folder.");
            return false;
        }
        RuntimeDirectory = Directory;
        Error.Reset();
        return Start(Directory);
    }

    bool FSession::Start(const FString& Runtime, bool bStartCoordinator)
    {
        if (IsRunning())
            return !bStartCoordinator || Request(TEXT("start"));
        const FString Directory = LocateRuntime(Runtime);
        if (Directory.IsEmpty())
        {
            Error = TEXT("Select the Shared Perspective project with its server dependencies installed.");
            return false;
        }
        RuntimeDirectory = Directory;
        FString Loader = FPaths::Combine(Directory, TEXT("node_modules/tsx/dist/loader.mjs"));
        FPaths::NormalizeFilename(Loader);
        Loader.ReplaceInline(TEXT("%"), TEXT("%25"));
        Loader.ReplaceInline(TEXT("#"), TEXT("%23"));
        Loader.ReplaceInline(TEXT("?"), TEXT("%3F"));
        Loader = Loader.StartsWith(TEXT("//")) ? TEXT("file:") + Loader : TEXT("file:///") + Loader;
        FString Node = FPlatformMisc::GetEnvironmentVariable(TEXT("SHARED_PERSPECTIVE_NODE"));
        if (Node.IsEmpty() || Node.Equals(TEXT("node.exe"), ESearchCase::IgnoreCase))
            Node = FPaths::Combine(FPlatformMisc::GetEnvironmentVariable(TEXT("ProgramFiles")), TEXT("nodejs/node.exe"));
        if (!FPaths::FileExists(Node))
        {
            TArray<FString> Paths;
            FPlatformMisc::GetEnvironmentVariable(TEXT("PATH")).ParseIntoArray(Paths, TEXT(";"));
            for (int32 Index = 0; Index < Paths.Num(); ++Index)
            {
                const FString Candidate = FPaths::Combine(Paths[Index], TEXT("node.exe"));
                if (FPaths::FileExists(Candidate))
                {
                    Node = Candidate;
                    break;
                }
            }
        }
        if (!FPaths::FileExists(Node))
        {
            Error = TEXT("Could not find Node.js. Check the installation or SHARED_PERSPECTIVE_NODE.");
            return false;
        }
        const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("CodeTogether"));
        if (!Plugin)
            return false;
        const FString Script = FPaths::ConvertRelativePathToFull(FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources/SharedPerspective.cjs")));
        const FString Storage = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("CodeTogether")));
        IFileManager::Get().MakeDirectory(*Storage, true);
        void* ChildInput = nullptr;
        void* ChildOutput = nullptr;
        if (FPlatformProcess::CreatePipe(ChildInput, Input, true) && FPlatformProcess::CreatePipe(Output, ChildOutput))
        {
            const FString Args = FString::Printf(TEXT("--import \"%s\" \"%s\" \"%s\" \"%s\""), *Loader, *Script, *Directory, *Storage);
            Process = FPlatformProcess::CreateProc(*Node, *Args, false, true, true, nullptr, 0, *Directory, ChildOutput, ChildInput, nullptr);
        }
        FPlatformProcess::ClosePipe(ChildInput, ChildOutput);
        if (!Process.IsValid())
        {
            Stop();
            Error = TEXT("Could not launch the Shared Perspective adapter.");
            return false;
        }
        Error.Reset();
        return !bStartCoordinator || Request(TEXT("start"));
    }

    void FSession::Stop()
    {
        LocalAi.Reset();
        SharedAi.Reset();
        SharedAiRequest.Reset();
        bSharedAi = bShareAi = false;
        ++AiRevision;
        FPlatformProcess::ClosePipe(Output, Input);
        Output = Input = nullptr;
        if (Process.IsValid())
        {
            FPlatformProcess::CloseProc(Process);
            Process.Reset();
        }
        State.Reset();
        Moderation.Reset();
        SceneActivity.Reset();
        Users.Reset();
        RefreshColors();
        Chat.Reset();
        Pending.Reset();
        HostedPort = UserId = 0;
        HostedName.Reset();
        HostedSessionId.Reset();
        MaxUsers.Reset();
        bSceneGuides = false;
        ++Revision;
    }

    void FSession::Tick()
    {
        const double Now = FPlatformTime::Seconds();
        if (Now >= NextRuntimeRead)
        {
            NextRuntimeRead = Now + 2.0;
            FString SharedFolder = LocateRuntime(FSharedPreferences::Local().ReadString(RuntimeKey));
            if (!SharedFolder.IsEmpty() && SharedFolder != RuntimeDirectory)
            {
                RuntimeDirectory = MoveTemp(SharedFolder);
                if (!IsRunning()) Start(RuntimeDirectory);
            }
        }
        if (!Process.IsValid())
            return;
        TArray<uint8> Bytes;
        if (FPlatformProcess::ReadPipeToArray(Output, Bytes))
        {
            Pending.Append(Bytes);
            int32 Start = 0;
            for (int32 Index = 0; Index < Pending.Num(); ++Index)
            {
                if (Pending[Index] != '\n')
                    continue;
                const FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(Pending.GetData() + Start), Index - Start);
                Receive(FString(Text.Length(), Text.Get()));
                Start = Index + 1;
            }
            Pending.RemoveAt(0, Start, EAllowShrinking::No);
            if (Pending.Num() > 2 * 1024 * 1024)
                Pending.Reset();
        }
        if (!FPlatformProcess::IsProcRunning(Process))
        {
            Stop();
            Error = TEXT("Shared Perspective adapter stopped. Start it again from Connection.");
        }
        UpdateSceneGuideSubscription();
        TickSceneSync();
        if (!SharedAiRequest.IsEmpty() && Now >= SharedAiDeadline)
        {
            SharedAiRequest.Reset();
            AiFeedback = TEXT("The shared agent request timed out.");
        }
        if (IsJoined() && bSharedAi && Now >= NextAiRefresh)
        {
            auto List = MakeShared<FJsonObject>();
            List->SetStringField(TEXT("state"), TEXT("list"));
            List->SetBoolField(TEXT("refresh"), true);
            Send(SharedAiType, TEXT("server"), List);
            NextAiRefresh = Now + 5.0;
        }
        if (IsJoined() && FSlateApplication::IsInitialized())
        {
            const FSlateApplication& Slate = FSlateApplication::Get();
            const bool bActive = Slate.IsActive() && Now - Slate.GetLastUserInteractionTime() < 15.0;
            if (Now >= NextActivityUpdate || bActive != bLastEngineActivity)
            {
                const auto Activity = MakeShared<FJsonObject>();
                Activity->SetStringField(TEXT("state"), bActive ? TEXT("engine") : TEXT("idle"));
                if (Send(TEXT("activity.update"), TEXT("server"), Activity))
                {
                    bLastEngineActivity = bActive;
                    NextActivityUpdate = Now + 3.0;
                }
            }
        }
    }

    FString FSession::Phase() const { return State ? State->GetStringField(TEXT("phase")) : TEXT("idle"); }
    bool FSession::IsJoined() const { return State && State->GetStringField(TEXT("app")) == TEXT("joined"); }
    bool FSession::IsAvailable() const { return Phase() == TEXT("active") && State->GetStringField(TEXT("app")) == TEXT("idle"); }

    bool FSession::IsLocalHost() const
    {
        const TSharedPtr<FJsonObject>* Server = nullptr;
        return HostedPort && IsJoined() && State->TryGetObjectField(TEXT("server"), Server) &&
            (*Server)->GetStringField(TEXT("sessionId")) == HostedSessionId;
    }

    TSharedPtr<FJsonObject> FSession::LocalHostRecord() const
    {
        if (!IsJoined())
            return nullptr;
        const FString Id = SessionId();
        const auto& Servers = List(TEXT("local"));
        for (int32 Index = 0; Index < Servers.Num(); ++Index)
        {
            const auto Server = Servers[Index]->AsObject();
            if (Server && !Server->GetBoolField(TEXT("standalone")) && Server->GetStringField(TEXT("sessionId")) == Id)
                return Server;
        }
        return nullptr;
    }

    FString FSession::ServerName() const
    {
        if (IsLocalHost())
            return HostedName;
        if (const auto Local = LocalHostRecord())
            return Local->GetStringField(TEXT("name"));
        const TSharedPtr<FJsonObject>* Server = nullptr;
        return State && State->TryGetObjectField(TEXT("server"), Server) ? (*Server)->GetStringField(TEXT("name")) : FString();
    }

    FString FSession::SessionId() const
    {
        const TSharedPtr<FJsonObject>* Server = nullptr;
        return State && State->TryGetObjectField(TEXT("server"), Server) ? (*Server)->GetStringField(TEXT("sessionId")) : FString();
    }

    FString FSession::AiConnectorState() const
    {
        FString ConnectorState;
        return LocalAi && LocalAi->TryGetStringField(TEXT("connectorState"), ConnectorState) ? ConnectorState : TEXT("Disconnected");
    }

    bool FSession::CanStopAiConnector() const
    {
        return LocalAi && LocalAi->GetBoolField(TEXT("canStop"));
    }

    bool FSession::HasLocalAiWorkspace() const
    {
        return LocalAi && LocalAi->GetBoolField(TEXT("connected"));
    }

    bool FSession::HasSharedAiWorkspace() const { return IsJoined() && SharedAi && SharedAi->GetBoolField(TEXT("connected")); }
    bool FSession::UsesSharedAiWorkspace() const { return HasSharedAiWorkspace() && (!HasLocalAiWorkspace() || (!bShareAi && !bPreferLocalAi)); }
    const TSharedPtr<FJsonObject>& FSession::AiWorkspace() const { return UsesSharedAiWorkspace() ? SharedAi : LocalAi; }

    FString FSession::PrimaryAiAgent() const
    {
        const auto& Workspace = AiWorkspace();
        const TArray<TSharedPtr<FJsonValue>>* Agents = nullptr;
        if (!Workspace || !Workspace->TryGetArrayField(TEXT("agents"), Agents)) return {};
        FString DefaultAgent;
        for (int32 Index = 0; Index < Agents->Num(); ++Index)
        {
            const auto Agent = (*Agents)[Index]->AsObject();
            if (!Agent || !Agent->GetBoolField(TEXT("ready")) || Agent->GetStringField(TEXT("mode")) == TEXT("off")) continue;
            const FString Id = Agent->GetStringField(TEXT("id"));
            if (Id == SelectedAgent) return Id;
            if (DefaultAgent.IsEmpty() && SelectedAgent.IsEmpty()) DefaultAgent = Id;
        }
        return DefaultAgent;
    }

    void FSession::UseLocalAiWorkspace(bool bLocal)
    {
        bPreferLocalAi = bLocal;
        SelectedAgent.Reset();
        AiReply.Reset();
        AiFeedback.Reset();
        ++AiRevision;
    }

    bool FSession::AiRequest(const TCHAR* Operation, TSharedPtr<FJsonObject> Options)
    {
        if (!IsRunning() && !Start(RuntimeFolder(), false))
        {
            AiFeedback = Error;
            return false;
        }
        AiFeedback.Reset();
        return Request(Operation, MoveTemp(Options));
    }

    bool FSession::AskAgent(const FString& Id, const FString& Prompt)
    {
        auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("state"), TEXT("ask"));
        Data->SetStringField(TEXT("agent"), Id);
        Data->SetStringField(TEXT("prompt"), Prompt);
        const bool bSessionRequest = UsesSharedAiWorkspace() || (IsJoined() && bShareAi);
        if (bSessionRequest && !SharedAiRequest.IsEmpty())
            return false;
        FString RequestId;
        if (bSessionRequest)
        {
            RequestId = FGuid::NewGuid().ToString(EGuidFormats::DigitsLower);
            Data->SetStringField(TEXT("request"), RequestId);
        }
        const bool Sent = bSessionRequest ? Send(SharedAiType, TEXT("server"), Data) : HasLocalAiWorkspace() && AiRequest(TEXT("aiAsk"), Data);
        if (Sent)
        {
            if (bSessionRequest)
            {
                SharedAiRequest = MoveTemp(RequestId);
                SharedAiDeadline = FPlatformTime::Seconds() + 255.0;
            }
            AiReply.Reset();
            AiFeedback = TEXT("Waiting for the agent.");
        }
        return Sent;
    }

    FText FSession::Status() const
    {
        if (IsJoined())
            return FText::FromString(ServerName());
        if (IsAvailable())
            return FText::FromString(TEXT("Session available · Join in Unreal"));
        if (State && State->GetStringField(TEXT("app")) == TEXT("reconnecting"))
            return FText::FromString(TEXT("Reconnecting to session…"));
        if (Phase() == TEXT("joining") || (State && State->GetStringField(TEXT("app")) == TEXT("joining")))
            return FText::FromString(TEXT("Joining session…"));
        if (Phase() == TEXT("leaving"))
            return FText::FromString(TEXT("Leaving session…"));
        return FText::FromString(TEXT("No session connected"));
    }

    const TArray<TSharedPtr<FJsonValue>>& FSession::List(const TCHAR* Key) const
    {
        static const TArray<TSharedPtr<FJsonValue>> Empty;
        const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
        return Saved && Saved->TryGetArrayField(Key, Values) ? *Values : Empty;
    }

    void FSession::RefreshColors()
    {
        LocalColor.Reset();
        OtherColors.Reset();
        for (int32 Index = 0; Index < Users.Num(); ++Index)
        {
            const auto User = Users[Index]->AsObject();
            FString Color;
            if (!User || !User->TryGetStringField(TEXT("color"), Color))
                continue;
            if (User->GetIntegerField(TEXT("userId")) == UserId)
                LocalColor = MoveTemp(Color);
            else
                OtherColors.Add(MoveTemp(Color));
        }
    }

    bool FSession::IsColorAvailable(const FString& Color) const
    {
        return !OtherColors.ContainsByPredicate([&Color](const FString& Taken) { return Taken.Equals(Color, ESearchCase::IgnoreCase); });
    }

    TSharedPtr<FJsonObject> FSession::LastHost() const
    {
        const TSharedPtr<FJsonObject>* Host = nullptr;
        return Saved && Saved->TryGetObjectField(TEXT("lastHost"), Host) ? *Host : nullptr;
    }

    TSharedPtr<FJsonObject> FSession::HostedHistory(const FString& Id) const
    {
        const TSharedPtr<FJsonObject>* History = nullptr;
        const TSharedPtr<FJsonObject>* Host = nullptr;
        return Saved && Saved->TryGetObjectField(TEXT("hosted"), History) &&
            (*History)->TryGetObjectField(Id, Host) ? *Host : nullptr;
    }

    TSharedPtr<FJsonObject> FSession::OnlineServer(const FString& Url) const
    {
        const TSharedPtr<FJsonObject>* Online = nullptr;
        const TSharedPtr<FJsonObject>* Server = nullptr;
        return Saved && Saved->TryGetObjectField(TEXT("online"), Online) &&
            (*Online)->TryGetObjectField(Url, Server) ? *Server : nullptr;
    }

    bool FSession::Request(const TCHAR* Operation, TSharedPtr<FJsonObject> Options)
    {
        Error.Reset();
        const TSharedRef<FJsonObject> Frame = MakeShared<FJsonObject>();
        Frame->SetStringField(TEXT("op"), Operation);
        if (Options)
            Frame->SetObjectField(TEXT("options"), MoveTemp(Options));
        return Write(Frame);
    }

    bool FSession::Send(const TCHAR* Type, const TCHAR* Route, const TSharedRef<FJsonObject>& Data)
    {
        const TSharedRef<FJsonObject> Message = MakeShared<FJsonObject>();
        Message->SetStringField(TEXT("type"), Type);
        Message->SetStringField(TEXT("route"), Route);
        Message->SetObjectField(TEXT("data"), Data);
        const TSharedRef<FJsonObject> Frame = MakeShared<FJsonObject>();
        Frame->SetStringField(TEXT("op"), TEXT("send"));
        Frame->SetObjectField(TEXT("message"), Message);
        return Write(Frame);
    }

    bool FSession::Favorite(const TSharedPtr<FJsonObject>& Entry, bool bEnabled)
    {
        Error.Reset();
        const TSharedRef<FJsonObject> Frame = MakeShared<FJsonObject>();
        Frame->SetStringField(TEXT("op"), TEXT("favorite"));
        Frame->SetObjectField(TEXT("server"), Entry);
        Frame->SetBoolField(TEXT("enabled"), bEnabled);
        return Write(Frame);
    }

    bool FSession::Write(const TSharedRef<FJsonObject>& Frame)
    {
        if (!Input)
            return false;
        Frame->SetNumberField(TEXT("id"), ++NextId);
        FString Json;
        if (!FJsonSerializer::Serialize(Frame, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json)))
            return false;
        const FTCHARToUTF8 Text(*(Json + TEXT("\n")));
        int32 Sent = 0;
        if (!FPlatformProcess::WritePipe(Input, reinterpret_cast<const uint8*>(Text.Get()), Text.Length(), &Sent) || Sent != Text.Length())
        {
            Error = TEXT("Could not send to Shared Perspective.");
            return false;
        }
        return true;
    }

    void FSession::Receive(const FString& Line)
    {
        TSharedPtr<FJsonObject> Frame;
        if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Line), Frame) || !Frame)
            return;
        const FString Type = Frame->GetStringField(TEXT("type"));
        const TSharedPtr<FJsonObject>* Object = nullptr;
        const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
        if (Type == TEXT("state") && Frame->TryGetObjectField(TEXT("state"), Object))
        {
            State = *Object;
            if (!IsJoined() && SharedAi)
            {
                SharedAi.Reset();
                ++AiRevision;
            }
            if (Phase() == TEXT("idle") || State->GetStringField(TEXT("app")) == TEXT("idle"))
            {
                Users.Reset();
                RefreshColors();
                Chat.Reset();
                Moderation.Reset();
                SceneActivity.Reset();
                UserId = 0;
                MaxUsers.Reset();
                bSceneGuides = false;
            }
        }
        else if (Type == TEXT("joined") && Frame->TryGetObjectField(TEXT("result"), Object))
        {
            ++JoinGeneration;
            bSharedAi = false;
            bPreferLocalAi = false;
            SharedAi.Reset();
            SharedAiRequest.Reset();
            ++AiRevision;
            NextActivityUpdate = 0;
            UserId = (*Object)->GetIntegerField(TEXT("userId"));
            RefreshColors();
            MaxUsers.Reset();
            bSceneGuides = bDeveloperScene = bContextPings = false;
            const TArray<TSharedPtr<FJsonValue>>* Data = nullptr;
            if ((*Object)->TryGetArrayField(TEXT("sessionData"), Data))
            {
                for (int32 Index = 0; Index < Data->Num(); ++Index)
                {
                    const auto& Entry = (*Data)[Index]->AsArray();
                    if (Entry.Num() == 2 && Entry[0]->AsString() == TEXT("code-together.session.max-users"))
                        MaxUsers = Entry[1]->AsString();
                    else if (Entry.Num() == 2 && Entry[0]->AsString() == DeveloperSceneEvent)
                        bDeveloperScene = Entry[1]->AsString() == TEXT("1");
                    else if (Entry.Num() == 2 && Entry[0]->AsString() == ScenePingEvent)
                        bContextPings = Entry[1]->AsString() == TEXT("1");
                    else if (Entry.Num() == 2 && Entry[0]->AsString() == SceneGuideType)
                        bSceneGuides = Entry[1]->AsString() == TEXT("1");
                    else if (Entry.Num() == 2 && Entry[0]->AsString() == SharedAiType)
                        bSharedAi = Entry[1]->AsString() == TEXT("1");
                }
            }
            const TSharedRef<FJsonObject> Refresh = MakeShared<FJsonObject>();
            Refresh->SetStringField(TEXT("operation"), TEXT("refresh"));
            Send(TEXT("session.moderation"), TEXT("server"), Refresh);
            if (bSharedAi)
            {
                auto List = MakeShared<FJsonObject>();
                List->SetStringField(TEXT("state"), TEXT("list"));
                Send(SharedAiType, TEXT("server"), List);
            }
        }
        else if (Type == TEXT("roster") && Frame->TryGetArrayField(TEXT("users"), Array))
        {
            Users = *Array;
            RefreshColors();
        }
        else if (Type == TEXT("saved"))
        {
            Saved = Frame;
            ++SavedRevision;
        }
        else if (Type == TEXT("host"))
        {
            HostedPort = Frame->GetIntegerField(TEXT("port"));
            HostedName.Reset();
            HostedSessionId.Reset();
            Frame->TryGetStringField(TEXT("name"), HostedName);
            Frame->TryGetStringField(TEXT("sessionId"), HostedSessionId);
        }
        else if (Type == TEXT("problem"))
            Error = Frame->GetStringField(TEXT("reason"));
        else if (Type == TEXT("aiManualAttach"))
            bShowManualAiAttachment = true;
        else if (Type == TEXT("aiError") || Type == TEXT("aiFeedback"))
            AiFeedback = Frame->GetStringField(TEXT("reason"));
        else if (Type == TEXT("aiOpenAiModels") && Frame->TryGetArrayField(TEXT("models"), Array))
        {
            const TCHAR* Key = TEXT("code-together.ai.models");
            FString Json;
            TArray<TSharedPtr<FJsonValue>> Models;
            auto& Preferences = FSharedPreferences::Local();
            if (Preferences.ReadJson(Key, Json))
                FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Models);
            TSet<FString> Known;
            for (const auto& Value : Models)
            {
                const TSharedPtr<FJsonObject>* Entry = nullptr;
                if (Value->TryGetObject(Entry) && (*Entry)->GetStringField(TEXT("provider")) == TEXT("ChatGPT"))
                    Known.Add((*Entry)->GetStringField(TEXT("id")));
            }
            for (const auto& Value : *Array)
            {
                FString Id;
                if (!Value->TryGetString(Id) || Id.IsEmpty() || Id.Len() > 64 || Known.Contains(Id)) continue;
                Known.Add(Id);
                auto Entry = MakeShared<FJsonObject>();
                Entry->SetStringField(TEXT("provider"), TEXT("ChatGPT"));
                Entry->SetStringField(TEXT("id"), Id);
                Entry->SetStringField(TEXT("label"), Id);
                Models.Add(MakeShared<FJsonValueObject>(Entry));
            }
            Json.Reset();
            const bool bSaved = FJsonSerializer::Serialize(Models, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json)) &&
                Preferences.WriteJson(Key, Json);
            AiFeedback = bSaved ? TEXT("OpenAI models added to the Model Library.") : TEXT("Could not save the model library.");
        }
        else if (Type == TEXT("aiReply"))
        {
            AiFeedback.Reset();
            AiReply = Frame->GetStringField(TEXT("nickname")) + TEXT("\n") + Frame->GetStringField(TEXT("reply"));
        }
        else if (Type == TEXT("aiWorkspace") && Frame->TryGetObjectField(TEXT("workspace"), Object))
        {
            LocalAi = *Object;
            if (HasLocalAiWorkspace()) bShowManualAiAttachment = false;
            AiFeedback.Reset();
            ++AiRevision;
        }
        else if (Type == TEXT("aiSharing"))
            bShareAi = Frame->GetBoolField(TEXT("value"));
        else if (Type == TEXT("disconnected"))
        {
            SharedAi.Reset();
            SharedAiRequest.Reset();
            bSharedAi = false;
            ++AiRevision;
            State.Reset();
            Moderation.Reset();
            SceneActivity.Reset();
            Users.Reset();
            RefreshColors();
            Chat.Reset();
            UserId = 0;
            MaxUsers.Reset();
            bSceneGuides = false;
        }
        else if (Type == TEXT("message") && Frame->TryGetObjectField(TEXT("message"), Object))
        {
            const TSharedPtr<FJsonObject> Message = *Object;
            const FString MessageType = Message->GetStringField(TEXT("type"));
            if (Message->TryGetObjectField(TEXT("data"), Object))
            {
                if (MessageType == TEXT("session.moderation.state"))
                    Moderation = *Object;
                else if (MessageType == SharedAiType)
                {
                    const FString StateName = (*Object)->GetStringField(TEXT("state"));
                    const TSharedPtr<FJsonObject>* Workspace = nullptr;
                    if (StateName == TEXT("workspace") && (*Object)->TryGetObjectField(TEXT("workspace"), Workspace))
                    {
                        SharedAi = *Workspace;
                        ++AiRevision;
                        if (!HasSharedAiWorkspace() && !SharedAiRequest.IsEmpty())
                        {
                            SharedAiRequest.Reset();
                            AiFeedback = TEXT("The shared workspace is unavailable.");
                        }
                    }
                    else if (!SharedAiRequest.IsEmpty() && (*Object)->GetStringField(TEXT("request")) == SharedAiRequest)
                    {
                        SharedAiRequest.Reset();
                        if (StateName == TEXT("error"))
                            AiFeedback = (*Object)->GetStringField(TEXT("reason"));
                        else if (StateName == TEXT("reply"))
                        {
                            AiFeedback.Reset();
                            AiReply = (*Object)->GetStringField(TEXT("nickname")) + TEXT("\n") + (*Object)->GetStringField(TEXT("reply"));
                        }
                    }
                }
                else if (MessageType == DeveloperSceneEvent && Message->GetStringField(TEXT("route")) == TEXT("target"))
                    ReceiveDeveloperScene(Message->GetIntegerField(TEXT("sourceUserId")), *Object);
                else if (MessageType == ScenePingEvent && Message->GetStringField(TEXT("route")) == TEXT("target"))
                    ReceiveSharedContextPing(Message->GetIntegerField(TEXT("sourceUserId")), **Object);
                else if (MessageType == SceneGuideType)
                {
                    FString GuideState;
                    if ((*Object)->TryGetStringField(TEXT("state"), GuideState) && GuideState == TEXT("activity") &&
                        (*Object)->TryGetArrayField(TEXT("activity"), Array))
                        SceneActivity = *Array;
                    else if (!ReceiveSceneSync(**Object) && !ReceiveScenePresence(**Object))
                        ReceiveSceneGuide(**Object);
                }
                else if (MessageType == TEXT("session.data.changed") && (*Object)->GetStringField(TEXT("key")) == TEXT("code-together.session.max-users"))
                    (*Object)->TryGetStringField(TEXT("value"), MaxUsers);
                else if (MessageType == TEXT("chat.message"))
                {
                    FString Author = TEXT("Participant");
                    const int32 Source = Message->GetIntegerField(TEXT("sourceUserId"));
                    for (int32 Index = 0; Index < Users.Num(); ++Index)
                    {
                        const TSharedPtr<FJsonObject> User = Users[Index]->AsObject();
                        if (User && User->GetIntegerField(TEXT("userId")) == Source)
                        {
                            Author = User->GetStringField(TEXT("username"));
                            break;
                        }
                    }
                    if (Chat.Num() >= 200)
                        Chat.RemoveAt(0);
                    Chat.Add(Author + TEXT(": ") + (*Object)->GetStringField(TEXT("text")));
                }
                else if (MessageType == TEXT("session.error") || MessageType == TEXT("session.moderation.result"))
                {
                    FString Reason;
                    if ((*Object)->TryGetStringField(TEXT("reason"), Reason))
                        Error = MoveTemp(Reason);
                }
            }
        }
        ++Revision;
    }
}

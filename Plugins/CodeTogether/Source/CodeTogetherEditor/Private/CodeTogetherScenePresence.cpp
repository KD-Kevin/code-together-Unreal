#include "CodeTogetherScenePresence.h"

#include "CodeTogetherDrawing.h"
#include "CodeTogetherPreferences.h"
#include "CodeTogetherSession.h"
#include "DynamicMeshBuilder.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Interfaces/IPluginManager.h"
#include "LevelEditorViewport.h"
#include "Materials/Material.h"
#include "Misc/FileHelper.h"
#include "Serialization/MemoryReader.h"

namespace CodeTogether
{
    double PresenceLerpWeight(double Rate, double Seconds)
    {
        return Rate <= 0 ? 1 : 1 - FMath::Exp(-Rate * FMath::Max(0.0, Seconds));
    }

    namespace
    {
        struct FRobotVertex
        {
            FVector3f Position, Normal;
            uint8 Red, Green, Blue, Tint;
        };
        struct FPeer
        {
            FVector Start = FVector::ZeroVector, Position = FVector::ZeroVector;
            FQuat StartRotation = FQuat::Identity, Rotation = FQuat::Identity;
            FLinearColor Color = FLinearColor::White;
            int32 UserId = 0;
            double Updated = 0;
            double Moving = 0;
            bool bSleeping = false;
        };

        FString Map;
        TWeakObjectPtr<UWorld> PresenceWorld;
        TMap<int32, FPeer> Peers;
        TArray<FRobotVertex> Vertices;
        TArray<int32> Triangles;
        FVector LastPosition = FVector::ZeroVector;
        FRotator LastRotation = FRotator::ZeroRotator;
        FString LastColor;
        bool bPublished = false;
        bool bEnabled = true;
        bool bLoaded = false;
        double NextSend = 0, NextPreferences = 0, LastSend = 0;
        double PositionRate = 14, RotationRate = 18, SleepSeconds = 5;

        bool LoadRobot()
        {
            if (bLoaded)
                return !Triangles.IsEmpty();
            bLoaded = true;
            const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("CodeTogether"));
            TArray<uint8> Bytes;
            if (!Plugin || !FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources/UserRobot.mesh"))))
                return false;
            FMemoryReader File(Bytes);
            int32 Magic = 0, VertexCount = 0, IndexCount = 0;
            File << Magic << VertexCount << IndexCount;
            if (Magic != 0x31425443 || VertexCount <= 0 || VertexCount > 100000 || IndexCount <= 0 || IndexCount > 300000 ||
                IndexCount % 3 || Bytes.Num() != 12 + VertexCount * 28 + IndexCount * 4)
                return false;
            Vertices.SetNumUninitialized(VertexCount);
            for (int32 Index = 0; Index < VertexCount; ++Index)
            {
                auto& Vertex = Vertices[Index];
                File << Vertex.Position << Vertex.Normal << Vertex.Red << Vertex.Green << Vertex.Blue << Vertex.Tint;
            }
            Triangles.SetNumUninitialized(IndexCount);
            for (int32 Index = 0; Index < IndexCount; ++Index)
            {
                File << Triangles[Index];
                if (!Vertices.IsValidIndex(Triangles[Index]))
                {
                    Triangles.Reset();
                    return false;
                }
            }
            return !File.IsError();
        }

        FTransform Interpolated(const FPeer& Peer, double Now)
        {
            const double Delta = Now - Peer.Updated;
            return FTransform(FQuat::Slerp(Peer.StartRotation, Peer.Rotation, PresenceLerpWeight(RotationRate, Delta)),
                FMath::Lerp(Peer.Start, Peer.Position, PresenceLerpWeight(PositionRate, Delta)));
        }

        void SendPose(const TCHAR* State, const FVector* Position = nullptr, const FRotator* Rotation = nullptr)
        {
            auto Data = MakeShared<FJsonObject>();
            Data->SetStringField(TEXT("state"), State);
            Data->SetStringField(TEXT("scene"), Map);
            if (Position && Rotation)
            {
                const double Values[] = { Position->X, Position->Y, Position->Z, Rotation->Pitch, Rotation->Yaw, Rotation->Roll };
                TArray<TSharedPtr<FJsonValue>> Fields;
                for (int32 Index = 0; Index < UE_ARRAY_COUNT(Values); ++Index)
                    Fields.Add(MakeShared<FJsonValueNumber>(Values[Index]));
                Data->SetArrayField(TEXT("transform"), MoveTemp(Fields));
            }
            FSession::Get().Send(SceneGuideType, TEXT("server"), Data);
        }
    }

    bool IsScenePresenceEnabled() { return bEnabled; }
    double ScenePresencePositionRate() { return PositionRate; }
    double ScenePresenceRotationRate() { return RotationRate; }
    double ScenePresenceSleepSeconds() { return SleepSeconds; }

    void SetPresenceMap(const FString& Scene, UWorld* World)
    {
        Peers.Reset();
        Map = Scene;
        PresenceWorld = World;
        bPublished = false;
        NextSend = LastSend = 0;
    }

    bool ReceiveScenePresence(const FJsonObject& Data)
    {
        FString State, Scene;
        if (!Data.TryGetStringField(TEXT("state"), State) || !State.StartsWith(TEXT("pose")))
            return false;
        int32 Client = 0, User = 0;
        if (Map.IsEmpty() || !Data.TryGetStringField(TEXT("scene"), Scene) || Scene != Map ||
            !Data.TryGetNumberField(TEXT("clientId"), Client) || !Data.TryGetNumberField(TEXT("userId"), User) || User == FSession::Get().UserId)
            return true;
        if (State == TEXT("pose.clear"))
        {
            if (Peers.Remove(Client) && GEditor)
                GEditor->RedrawLevelEditingViewports();
            return true;
        }
        const TArray<TSharedPtr<FJsonValue>>* Parts = nullptr;
        if (State != TEXT("pose") || !Data.TryGetArrayField(TEXT("transform"), Parts) || Parts->Num() != 6 ||
            (!Peers.Contains(Client) && Peers.Num() >= 32))
            return true;
        double Values[6];
        for (int32 Index = 0; Index < 6; ++Index)
            if ((*Parts)[Index]->Type != EJson::Number || !(*Parts)[Index]->TryGetNumber(Values[Index]) || !FMath::IsFinite(Values[Index]) ||
                FMath::Abs(Values[Index]) > (Index < 3 ? 1.e9 : 360.0))
                return true;
        const FVector Position(Values[0], Values[1], Values[2]);
        const FQuat Rotation = FRotator(Values[3], Values[4], Values[5]).Quaternion();
        const double Now = FPlatformTime::Seconds();
        FPeer& Peer = Peers.FindOrAdd(Client);
        const bool bNew = Peer.Updated == 0;
        if (!bNew && Position.Equals(Peer.Position, 0.1) && Rotation.Equals(Peer.Rotation, 0.001))
        {
            FString Color;
            if (Data.TryGetStringField(TEXT("color"), Color))
                Peer.Color = FLinearColor::FromSRGBColor(FColor::FromHex(Color));
        }
        else
        {
            const FTransform Previous = bNew ? FTransform(Rotation, Position) : Interpolated(Peer, Now);
            Peer.Start = Previous.GetLocation();
            Peer.StartRotation = Previous.GetRotation();
            Peer.Position = Position;
            Peer.Rotation = Rotation;
            Peer.Updated = Peer.Moving = Now;
            Peer.UserId = User;
            FString Color;
            if (Data.TryGetStringField(TEXT("color"), Color))
                Peer.Color = FLinearColor::FromSRGBColor(FColor::FromHex(Color));
        }
        if (GEditor && bEnabled)
            GEditor->RedrawLevelEditingViewports();
        return true;
    }

    void TickScenePresence()
    {
        const double Now = FPlatformTime::Seconds();
        if (Now >= NextPreferences)
        {
            const auto& Preferences = FSharedPreferences::Local();
            const bool bPrevious = bEnabled;
            bEnabled = Preferences.ReadBool(PresenceEnabledKey, true);
            PositionRate = FMath::Clamp(Preferences.ReadNumber(PresencePositionKey, 14), 0.0, 100.0);
            RotationRate = FMath::Clamp(Preferences.ReadNumber(PresenceRotationKey, 18), 0.0, 100.0);
            SleepSeconds = FMath::Clamp(Preferences.ReadNumber(PresenceSleepKey, 5), 0.0, 120.0);
            NextPreferences = Now + 0.5;
            if (bEnabled != bPrevious && GEditor)
                GEditor->RedrawLevelEditingViewports();
        }
        if (Map.IsEmpty() || !PresenceWorld.IsValid() || !GEditor || GEditor->PlayWorld || !FSession::Get().SupportsSceneGuides())
            return;
        if (!bEnabled)
        {
            if (bPublished)
                SendPose(TEXT("pose.clear"));
            bPublished = false;
            return;
        }
        bool bRedraw = false;
        for (auto It = Peers.CreateIterator(); It; ++It)
        {
            auto& Peer = It.Value();
            const bool bSleeping = SleepSeconds > 0 && Now - Peer.Moving > SleepSeconds;
            const FTransform Pose = Interpolated(Peer, Now);
            bRedraw |= bSleeping != Peer.bSleeping || !Pose.GetLocation().Equals(Peer.Position, 0.05) || !Pose.GetRotation().Equals(Peer.Rotation, 0.0005);
            Peer.bSleeping = bSleeping;
        }
        if (bRedraw)
            GEditor->RedrawLevelEditingViewports();
        if (Now < NextSend)
            return;
        NextSend = Now + 0.05;
        FLevelEditorViewportClient* View = nullptr;
        const auto& Views = GEditor->GetLevelViewportClients();
        for (int32 Index = 0; Index < Views.Num(); ++Index)
        {
            auto* Candidate = Views[Index];
            if (!Candidate || Candidate->GetWorld() != PresenceWorld.Get() || !Candidate->IsPerspective())
                continue;
            if (!View || Candidate->Viewport == GEditor->GetActiveViewport())
                View = Candidate;
        }
        if (!View)
        {
            if (bPublished)
                SendPose(TEXT("pose.clear"));
            bPublished = false;
            return;
        }
        const FVector& Position = View->GetViewLocation();
        const FRotator Rotation = View->GetViewRotation().GetNormalized();
        const FString& Color = FSession::Get().SessionColor();
        if (bPublished && Position.Equals(LastPosition, 0.1) && Rotation.Equals(LastRotation, 0.05) && Color == LastColor && Now - LastSend < 5)
            return;
        SendPose(TEXT("pose"), &Position, &Rotation);
        LastPosition = Position;
        LastRotation = Rotation;
        LastColor = Color;
        LastSend = Now;
        bPublished = true;
    }

    void DrawScenePresence(UWorld* World, FPrimitiveDrawInterface* PDI)
    {
        if (!bEnabled || World != PresenceWorld.Get() || Peers.IsEmpty() || !GEngine || !GEngine->VertexColorMaterial || !LoadRobot())
            return;
        const double Now = FPlatformTime::Seconds();
        TMap<int32, int32, TInlineSetAllocator<16>> Users;
        for (auto It = Peers.CreateConstIterator(); It; ++It)
        {
            const auto* Existing = Users.Find(It.Value().UserId);
            if (!Existing || Peers.FindChecked(*Existing).Updated < It.Value().Updated)
                Users.Add(It.Value().UserId, It.Key());
        }
        const auto* Material = GEngine->VertexColorMaterial->GetRenderProxy();
        for (auto It = Users.CreateConstIterator(); It; ++It)
        {
            const FPeer& Peer = Peers.FindChecked(It.Value());
            const bool bSleeping = Peer.bSleeping;
            const FMatrix Matrix = Interpolated(Peer, Now).ToMatrixWithScale();
            FDynamicMeshBuilder Outline(World->GetFeatureLevel());
            FDynamicMeshBuilder Body(World->GetFeatureLevel());
            Outline.ReserveVertices(Vertices.Num());
            Outline.ReserveTriangles(Triangles.Num() / 3);
            Body.ReserveVertices(Vertices.Num());
            Body.ReserveTriangles(Triangles.Num() / 3);
            const FColor Edge = (Peer.Color * (bSleeping ? 0.45f : 1.0f)).ToFColor(true);
            for (int32 Index = 0; Index < Vertices.Num(); ++Index)
            {
                const auto& Vertex = Vertices[Index];
                const FLinearColor Base = FLinearColor::FromSRGBColor(FColor(Vertex.Red, Vertex.Green, Vertex.Blue));
                const FLinearColor Tinted = Vertex.Tint ? Base * Peer.Color : Base;
                Body.AddVertex(FDynamicMeshVertex(Vertex.Position, FVector2f::ZeroVector, (Tinted * (bSleeping ? 0.6f : 1.0f)).ToFColor(true)));
                Outline.AddVertex(FDynamicMeshVertex(Vertex.Position + Vertex.Normal * 0.81f, FVector2f::ZeroVector, Edge));
            }
            for (int32 Index = 0; Index < Triangles.Num(); Index += 3)
            {
                Body.AddTriangle(Triangles[Index], Triangles[Index + 1], Triangles[Index + 2]);
                Outline.AddTriangle(Triangles[Index], Triangles[Index + 2], Triangles[Index + 1]);
            }
            Outline.Draw(PDI, Matrix, Material, SDPG_World, false, false);
            Body.Draw(PDI, Matrix, Material, SDPG_World, true, false);
        }
    }
}

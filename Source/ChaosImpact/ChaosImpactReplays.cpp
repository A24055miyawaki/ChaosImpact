#include "ChaosImpactReplays.h"

#include "ChaosImpact.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactMatchTypes.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "JsonObjectConverter.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"

const TCHAR* UChaosImpactReplaySubsystem::LastId = TEXT("CILast");

namespace
{
	/** How long after the results come up the recording runs on (the finish and its words stay in). */
	constexpr float StopAfterResults = 3.0f;

	void SetConsole(const TCHAR* Name, const TCHAR* Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Var->Set(Value, ECVF_SetByCode);
		}
	}
}

UChaosImpactReplaySubsystem* UChaosImpactReplaySubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UChaosImpactReplaySubsystem>() : nullptr;
}

FString UChaosImpactReplaySubsystem::DemoDir()
{
	return FPaths::ProjectSavedDir() / TEXT("Demos");
}

void UChaosImpactReplaySubsystem::BeginBattle(UWorld* World)
{
	if (!World || World->IsPlayingReplay() || World->GetNetMode() == NM_Client)
	{
		return;
	}
	// (The title's demo play is a CPU match too: not a battle anyone played.)
	if (World->URL.HasOption(TEXT("CIDemo=1")))
	{
		return;
	}
	UGameInstance* GI = World->GetGameInstance();
	const AChaosImpactGameState* Match = World->GetGameState<AChaosImpactGameState>();
	if (!GI || !Match)
	{
		return;
	}
	if (bRecording)
	{
		GI->StopRecordingReplay();
		bRecording = false;
	}
	World->GetTimerManager().ClearTimer(StopTimer);
	// 30 a second (the default is 8; every frame cost the battle too much): playback smooths the characters between
	// them. A checkpoint every few seconds so seeking back is quick, its writing spread over frames so it never stalls.
	SetConsole(TEXT("demo.RecordHz"), TEXT("30"));
	SetConsole(TEXT("demo.MinRecordHz"), TEXT("30"));
	SetConsole(TEXT("demo.CheckpointUploadDelayInSeconds"), TEXT("5"));
	SetConsole(TEXT("demo.CheckpointSaveMaxMSPerFrame"), TEXT("1"));

	Pending = FChaosImpactReplayInfo();
	Pending.Id = LastId;
	Pending.Rule = ChaosImpactMatch::DescribeRule(Match->Rules);
	Pending.Stage = ChaosImpactMatch::DescribeStage(Match->Rules);
	Pending.StageIndex = Match->Rules.StageIndex;
	Pending.bDuel = Match->Rules.bDuel;
	Pending.bOnline = World->GetNetMode() == NM_ListenServer;
	Pending.When = FDateTime::Now();
	for (const AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
	{
		Pending.Players.Add(Member->GetPlayerName());
	}
	GI->StartRecordingReplay(LastId, Pending.Rule);
	bRecording = true;
	RecordingWorld = World;
	RecordStarted = World->GetTimeSeconds();
	UE_LOG(LogChaosImpact, Log, TEXT("Replay: recording the battle (%s, %s)"), *Pending.Rule, *Pending.Stage);
}

void UChaosImpactReplaySubsystem::EndBattle(UWorld* World)
{
	if (!bRecording || !World || RecordingWorld.Get() != World)
	{
		return;
	}
	if (const AChaosImpactGameState* Match = World->GetGameState<AChaosImpactGameState>())
	{
		const TArray<AChaosImpactPlayerState*> Ranking = Match->GetRanking();
		Pending.Winner = Ranking.IsEmpty() ? FString() : Ranking[0]->GetPlayerName();
	}
	World->GetTimerManager().SetTimer(StopTimer, FTimerDelegate::CreateUObject(this, &UChaosImpactReplaySubsystem::FinishRecording), StopAfterResults, false);
}

void UChaosImpactReplaySubsystem::FinishRecording()
{
	UWorld* World = RecordingWorld.Get();
	if (!bRecording)
	{
		return;
	}
	bRecording = false;
	if (UGameInstance* GI = World ? World->GetGameInstance() : GetGameInstance())
	{
		GI->StopRecordingReplay();
	}
	Pending.Seconds = World ? World->GetTimeSeconds() - RecordStarted : 0.0f;
	WriteInfo(Pending);
	UE_LOG(LogChaosImpact, Log, TEXT("Replay: the battle kept as the last one (%.0f s)"), Pending.Seconds);
}

bool UChaosImpactReplaySubsystem::ReadInfo(const FString& Id, FChaosImpactReplayInfo& Out)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *(DemoDir() / Id + TEXT(".json"))))
	{
		return false;
	}
	if (!FJsonObjectConverter::JsonObjectStringToUStruct(Text, &Out, 0, 0))
	{
		return false;
	}
	Out.Id = Id;
	return IFileManager::Get().FileExists(*(DemoDir() / Id + TEXT(".replay")));
}

bool UChaosImpactReplaySubsystem::WriteInfo(const FChaosImpactReplayInfo& Info)
{
	FString Text;
	return FJsonObjectConverter::UStructToJsonObjectString(Info, Text) && FFileHelper::SaveStringToFile(Text, *(DemoDir() / Info.Id + TEXT(".json")),
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

bool UChaosImpactReplaySubsystem::GetLast(FChaosImpactReplayInfo& Out) const
{
	return !bRecording && ReadInfo(LastId, Out);
}

bool UChaosImpactReplaySubsystem::IsLastSaved() const
{
	FChaosImpactReplayInfo Last;
	if (!GetLast(Last))
	{
		return false;
	}
	for (const FChaosImpactReplayInfo& Saved : ListSaved())
	{
		if (Saved.When == Last.When)
		{
			return true;
		}
	}
	return false;
}

UChaosImpactReplaySubsystem::ESaveResult UChaosImpactReplaySubsystem::SaveLast()
{
	FChaosImpactReplayInfo Last;
	if (!GetLast(Last))
	{
		return ESaveResult::NoLast;
	}
	if (IsLastSaved())
	{
		return ESaveResult::AlreadySaved;
	}
	if (ListSaved().Num() >= MaxSaved)
	{
		return ESaveResult::Full;
	}
	FChaosImpactReplayInfo Saved = Last;
	Saved.Id = Last.When.ToString(TEXT("CIR_%Y%m%d_%H%M%S"));
	if (IFileManager::Get().Copy(*(DemoDir() / Saved.Id + TEXT(".replay")), *(DemoDir() / FString(LastId) + TEXT(".replay"))) != COPY_OK
		|| !WriteInfo(Saved))
	{
		return ESaveResult::Failed;
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Replay: saved as %s"), *Saved.Id);
	return ESaveResult::Saved;
}

TArray<FChaosImpactReplayInfo> UChaosImpactReplaySubsystem::ListSaved() const
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(DemoDir() / TEXT("CIR_*.json")), true, false);
	TArray<FChaosImpactReplayInfo> Out;
	for (const FString& File : Files)
	{
		FChaosImpactReplayInfo Info;
		if (ReadInfo(FPaths::GetBaseFilename(File), Info))
		{
			Out.Add(Info);
		}
	}
	Out.Sort([](const FChaosImpactReplayInfo& A, const FChaosImpactReplayInfo& B) { return A.When > B.When; });
	return Out;
}

bool UChaosImpactReplaySubsystem::Delete(const FString& Id)
{
	if (!Id.StartsWith(TEXT("CIR_")))
	{
		return false;
	}
	const bool bReplay = IFileManager::Get().Delete(*(DemoDir() / Id + TEXT(".replay")));
	IFileManager::Get().Delete(*(DemoDir() / Id + TEXT(".json")));
	return bReplay;
}

bool UChaosImpactReplaySubsystem::Play(const UObject* WorldContext, const FString& Id)
{
	FChaosImpactReplayInfo Info;
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	if (!GI || !ReadInfo(Id, Info))
	{
		return false;
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Replay: playing %s (%s)"), *Id, *Info.Rule);
	// (The characters' movement smoothed between the recorded frames.)
	SetConsole(TEXT("p.ReplayUseInterpolation"), TEXT("1"));
	return GI->PlayReplay(Id);
}

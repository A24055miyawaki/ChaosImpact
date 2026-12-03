#include "ChaosImpactReplays.h"

#include "ChaosImpact.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactMatchTypes.h"
#include "Dom/JsonObject.h"
#include "Engine/DemoNetDriver.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "JsonObjectConverter.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"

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

FString UChaosImpactReplaySubsystem::LastIdFile()
{
	return DemoDir() / TEXT("last.txt");
}

void UChaosImpactReplaySubsystem::DropUnsavedLast()
{
	FChaosImpactReplayInfo Last;
	if (GetLast(Last) && !Last.bSaved)
	{
		IFileManager::Get().Delete(*(DemoDir() / Last.Id + TEXT(".replay")));
		IFileManager::Get().Delete(*(DemoDir() / Last.Id + TEXT(".json")));
	}
	IFileManager::Get().Delete(*LastIdFile());
}

void UChaosImpactReplaySubsystem::TakePlayers(const AChaosImpactGameState& Match, FChaosImpactReplayInfo& Info)
{
	// (Each by the name shown over them in the battle: a player's own name, CPU1, CPU2...)
	Info.Players.Reset();
	Info.Characters.Reset();
	Info.Teams.Reset();
	Info.Humans.Reset();
	for (const AChaosImpactPlayerState* Member : Match.GetCompetitors(true))
	{
		const AChaosImpactCharacter* Character = Cast<AChaosImpactCharacter>(Member->GetPawn());
		Info.Players.Add(Character ? Character->GetOverheadDisplayName() : Member->GetPlayerName());
		Info.Characters.Add(Member->CharacterIndex);
		Info.Teams.Add(Member->TeamIndex);
		Info.Humans.Add(!Member->IsABot());
	}
}

void UChaosImpactReplaySubsystem::DropOrphans()
{
	// (A battle left before its end (the game closed, the room left) has its recording and no card: nobody can see it in
	// the list, and it would only take room. Gone as the next battle starts.)
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(DemoDir() / TEXT("CIR_*.replay")), true, false);
	for (const FString& File : Files)
	{
		const FString Id = FPaths::GetBaseFilename(File);
		if (!IFileManager::Get().FileExists(*(DemoDir() / Id + TEXT(".json"))))
		{
			IFileManager::Get().Delete(*(DemoDir() / File));
		}
	}
}

void UChaosImpactReplaySubsystem::BeginBattle(UWorld* World)
{
	if (!World || World->IsPlayingReplay())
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

	DropUnsavedLast();
	DropOrphans();
	Pending = FChaosImpactReplayInfo();
	Pending.When = FDateTime::Now();
	Pending.Id = Pending.When.ToString(TEXT("CIR_%Y%m%d_%H%M%S"));
	Pending.Rule = ChaosImpactMatch::DescribeRule(Match->Rules);
	Pending.Stage = ChaosImpactMatch::DescribeStage(Match->Rules);
	Pending.StageIndex = Match->Rules.StageIndex;
	Pending.bDuel = Match->Rules.bDuel;
	Pending.bOnline = World->GetNetMode() == NM_ListenServer || World->GetNetMode() == NM_Client;
	TakePlayers(*Match, Pending);
	GI->StartRecordingReplay(Pending.Id, Pending.Rule);
	// (Never more than this of a frame: what does not fit goes on the next frames, most important first.)
	if (UDemoNetDriver* Demo = World->GetDemoNetDriver())
	{
		float BudgetMs = RecordBudgetMs;
#if !UE_BUILD_SHIPPING
		// (Development: -CIReplayBudgetMs=<ms>, 0 for no limit, to measure what the limit costs the recording.)
		FParse::Value(FCommandLine::Get(), TEXT("CIReplayBudgetMs="), BudgetMs);
#endif
		Demo->SetMaxDesiredRecordTimeMS(BudgetMs > 0.0f ? BudgetMs : -1.0f);
		// (Its plain order: with no limit everything is recorded every time; ordering would only cost time. -CIReplayPrioritize=1
		// with a limit, to measure.)
		int32 Prioritize = 0;
#if !UE_BUILD_SHIPPING
		FParse::Value(FCommandLine::Get(), TEXT("CIReplayPrioritize="), Prioritize);
#endif
		Demo->SetActorPrioritizationEnabled(Prioritize != 0);
	}
	bRecording = true;
#if !UE_BUILD_SHIPPING
	// (Development: what the recording itself takes of each frame, the net flush being only the replay's in a local
	// battle; logged every 5 s as REPLAYCOST.)
	World->OnPreTickFlush().AddWeakLambda(this, [this](float) { FlushStarted = FPlatformTime::Seconds(); });
	World->OnPostTickFlush().AddWeakLambda(this, [this, World]()
	{
		if (!bRecording || RecordingWorld.Get() != World || FlushStarted <= 0.0)
		{
			return;
		}
		const double Spent = FPlatformTime::Seconds() - FlushStarted;
		FlushSum += Spent;
		CostSum += Spent;
		++CostFrames;
		FlushMax = FMath::Max(FlushMax, Spent);
		++FlushFrames;
		if (FPlatformTime::Seconds() - FlushLoggedAt > 5.0 && FlushFrames > 0)
		{
			UE_LOG(LogChaosImpact, Log, TEXT("REPLAYCOST %.3f ms a frame on average, %.3f ms at most (%d frames)"), FlushSum * 1000.0 / FlushFrames,
				FlushMax * 1000.0, FlushFrames);
			FlushLoggedAt = FPlatformTime::Seconds();
			FlushSum = 0.0;
			FlushMax = 0.0;
			FlushFrames = 0;
		}
	});
#endif
	RecordingWorld = World;
	RecordStarted = World->GetTimeSeconds();
	CostSum = 0.0;
	CostFrames = 0;
	UE_LOG(LogChaosImpact, Log, TEXT("Replay: recording the battle (%s, %s)"), *Pending.Rule, *Pending.Stage);
}

void UChaosImpactReplaySubsystem::TickGuest(UWorld* World)
{
	if (!World || World->GetNetMode() != NM_Client || World->IsPlayingReplay())
	{
		return;
	}
	// (A recording whose world has gone, left mid-battle: nothing to keep.)
	if (bRecording && !RecordingWorld.IsValid())
	{
		bRecording = false;
	}
	const AChaosImpactGameState* Match = World->GetGameState<AChaosImpactGameState>();
	if (!Match)
	{
		return;
	}
	const uint8 Phase = static_cast<uint8>(Match->Phase);
	const uint8 Was = GuestWorld.Get() == World ? GuestPhase : 0xFF;
	GuestWorld = World;
	GuestPhase = Phase;
	if (Phase == Was || !Match->bVersusMatch)
	{
		return;
	}
	if (Match->Phase == EChaosImpactOnlinePhase::Intro)
	{
		// The VS battle's intro, as on the host (StartMatchIntro).
		BeginBattle(World);
	}
	else if (Match->Phase == EChaosImpactOnlinePhase::Results && Was == static_cast<uint8>(EChaosImpactOnlinePhase::Match))
	{
		EndBattle(World);
	}
}

void UChaosImpactReplaySubsystem::EndBattle(UWorld* World)
{
	if (!bRecording || !World || RecordingWorld.Get() != World)
	{
		return;
	}
	if (const AChaosImpactGameState* Match = World->GetGameState<AChaosImpactGameState>())
	{
		// (Again at the end: on a guest, the names were not all there yet as the intro began.)
		TakePlayers(*Match, Pending);
		const TArray<AChaosImpactPlayerState*> Ranking = Match->GetRanking();
		const AChaosImpactCharacter* Top = Ranking.IsEmpty() ? nullptr : Cast<AChaosImpactCharacter>(Ranking[0]->GetPawn());
		Pending.Winner = Ranking.IsEmpty() ? FString() : (Top ? Top->GetOverheadDisplayName() : Ranking[0]->GetPlayerName());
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
	FFileHelper::SaveStringToFile(Pending.Id, *LastIdFile());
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
	FString Id;
	return !bRecording && FFileHelper::LoadFileToString(Id, *LastIdFile()) && ReadInfo(Id.TrimStartAndEnd(), Out);
}

bool UChaosImpactReplaySubsystem::IsLastSaved() const
{
	FChaosImpactReplayInfo Last;
	return GetLast(Last) && Last.bSaved;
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
	Saved.bSaved = true;
	if (!WriteInfo(Saved))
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
		if (ReadInfo(FPaths::GetBaseFilename(File), Info) && Info.bSaved)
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
	// (2026-12-01, the user: sped up, the characters stopped now and then. The replay file is read a piece at a time, at
	// most one piece every 3 s; played ×2 or ×4 it ran out of what was read, and while it waited only the clock went on
	// and everything stood, then jumped. Each piece now as soon as it is wanted.)
	SetConsole(TEXT("localReplay.MinLoadNextChunkDelaySeconds"), TEXT("0"));
	LastWatched = Id;
	return GI->PlayReplay(Id);
}

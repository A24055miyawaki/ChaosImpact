#pragma once

// リプレイ (2026-11-30): every VS battle is recorded with the engine's replay recording (the demo net driver: the same
// replicated state an online guest's screen is drawn from, so playback redraws everything, effects and sounds included).
// Each battle is recorded under its own name (CIR_<date and time>) with its card (rule, stage, players, winner, length);
// the last battle stays until the next one starts, unless 保存 marks it saved (no copying: a file just written may not be
// finished yet). Up to MaxSaved are kept. Files: Saved/Demos/<Id>.replay, <Id>.json, and last.txt (the last battle's Id).
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ChaosImpactReplays.generated.h"

/** One replay's card (what the list shows). */
USTRUCT()
struct FChaosImpactReplayInfo
{
	GENERATED_BODY()

	UPROPERTY()
	FString Id;
	UPROPERTY()
	FString Rule;
	UPROPERTY()
	FString Stage;
	UPROPERTY()
	int32 StageIndex = 0;
	UPROPERTY()
	bool bDuel = false;
	UPROPERTY()
	bool bOnline = false;
	UPROPERTY()
	FDateTime When;
	UPROPERTY()
	float Seconds = 0.0f;
	UPROPERTY()
	TArray<FString> Players;
	/** Each player's character (roster index), team (INDEX_NONE: none) and whether a person played them (not a CPU). */
	UPROPERTY()
	TArray<int32> Characters;
	UPROPERTY()
	TArray<int32> Teams;
	UPROPERTY()
	TArray<bool> Humans;
	UPROPERTY()
	FString Winner;
	UPROPERTY()
	bool bSaved = false;
};

UCLASS()
class UChaosImpactReplaySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxSaved = 30;
	/**
	 * The most the recording may take of a frame (ms; 0: no limit). (2026-12-01: a limit, even 0.4 ms, left things out of
	 * the recording when a lot happened at once, the players' moves at the start included; the whole battle's state costs
	 * about 0.4 ms a frame here, which the user's "no bugs at all" is worth.)
	 */
	static constexpr float RecordBudgetMs = 0.0f;
	/** Development: the recording's own time a frame, on average over this battle (ms; REPLAYCOST). */
	float GetRecordCostMs() const { return CostFrames > 0 ? static_cast<float>(CostSum * 1000.0 / CostFrames) : 0.0f; }

	static UChaosImpactReplaySubsystem* Get(const UObject* WorldContext);

	/** A VS battle's intro has begun in this world (the host, or a local match): start recording it. */
	void BeginBattle(UWorld* World);
	/** Its results are up: stop a moment later (the finish stays in), and keep it as the last battle. */
	void EndBattle(UWorld* World);
	bool IsRecording() const { return bRecording; }
	/**
	 * An online guest's machine, every frame: there is no game mode here, so the battle's start (its intro) and its results
	 * are seen in the room's phase, and the guest records what its own screen showed.
	 */
	void TickGuest(UWorld* World);

	/** The last battle's card, if there is one. */
	bool GetLast(FChaosImpactReplayInfo& Out) const;
	/** Whether the last battle is already among the saved ones. */
	bool IsLastSaved() const;
	enum class ESaveResult : uint8 { Saved, AlreadySaved, Full, NoLast, Failed };
	/** 保存: the last battle into the saved list. */
	ESaveResult SaveLast();
	/** The saved replays, newest first. */
	TArray<FChaosImpactReplayInfo> ListSaved() const;
	bool Delete(const FString& Id);
	/** Plays a replay (the last battle's or a saved one): its stage opens and plays it back. */
	bool Play(const UObject* WorldContext, const FString& Id);
	/** The replay played last (the list opens on it again, back from watching it). */
	const FString& GetLastWatched() const { return LastWatched; }

	static FString DemoDir();

private:
	void FinishRecording();
	/** Who plays (their shown names, characters, teams, people or CPUs) into Info. */
	static void TakePlayers(const class AChaosImpactGameState& Match, FChaosImpactReplayInfo& Info);
	static bool ReadInfo(const FString& Id, FChaosImpactReplayInfo& Out);
	static bool WriteInfo(const FChaosImpactReplayInfo& Info);
	static FString LastIdFile();
	/** The last battle, unless it was saved, goes (a new battle is starting). */
	void DropUnsavedLast();
	/** Recordings without their card (a battle left before its end). */
	void DropOrphans();

	bool bRecording = false;
	TWeakObjectPtr<UWorld> RecordingWorld;
	double RecordStarted = 0.0;
	FChaosImpactReplayInfo Pending;
	FTimerHandle StopTimer;
	FString LastWatched;
	/** Development: the recording's own time each frame (REPLAYCOST). */
	double FlushStarted = 0.0;
	double FlushSum = 0.0;
	double FlushMax = 0.0;
	int32 FlushFrames = 0;
	double CostSum = 0.0;
	int32 CostFrames = 0;
	double FlushLoggedAt = 0.0;
	/** The room's phase as a guest last saw it (and in which world). */
	uint8 GuestPhase = 0xFF;
	TWeakObjectPtr<UWorld> GuestWorld;
};

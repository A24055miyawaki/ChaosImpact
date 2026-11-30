#pragma once

// リプレイ (2026-11-30): every VS battle is recorded with the engine's replay recording (the demo net driver: the same
// replicated state an online guest's screen is drawn from, so playback redraws everything, effects and sounds included).
// The last battle is kept as "CILast" (overwritten by the next); 保存 copies it to a numbered replay with its card (rule,
// stage, players, winner, length). Up to MaxSaved are kept. Files: Saved/Demos/<Id>.replay and <Id>.json.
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
	UPROPERTY()
	FString Winner;
};

UCLASS()
class UChaosImpactReplaySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxSaved = 30;
	static const TCHAR* LastId;

	static UChaosImpactReplaySubsystem* Get(const UObject* WorldContext);

	/** A VS battle's intro has begun in this world (the host, or a local match): start recording it. */
	void BeginBattle(UWorld* World);
	/** Its results are up: stop a moment later (the finish stays in), and keep it as the last battle. */
	void EndBattle(UWorld* World);
	bool IsRecording() const { return bRecording; }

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

	static FString DemoDir();

private:
	void FinishRecording();
	static bool ReadInfo(const FString& Id, FChaosImpactReplayInfo& Out);
	static bool WriteInfo(const FChaosImpactReplayInfo& Info);

	bool bRecording = false;
	TWeakObjectPtr<UWorld> RecordingWorld;
	double RecordStarted = 0.0;
	FChaosImpactReplayInfo Pending;
	FTimerHandle StopTimer;
};

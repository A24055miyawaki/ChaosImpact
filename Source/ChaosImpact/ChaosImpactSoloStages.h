#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactMatchTypes.h"
#include "GameFramework/SaveGame.h"
#include "ChaosImpactSoloStages.generated.h"

/** What kind of stage a world map node is (its look on the map). */
enum class EChaosImpactSoloStageKind : uint8
{
	Normal,
	/** A world's 4th stage: a minigame built round one special ball (the crane yard's anchor ...). */
	MiniGame,
	/** One of the 四天王 (worlds 1, 4, 5's last stages: Nicola, Robo, Cell; 2026-11-24 the user: 2-5's Simae is not one). */
	Boss,
	/** Simae (2-5), the temple's gatekeeper, the factory, the president: the story's other big fights ("BOSS"). */
	Story,
	/** Not a stage: a gate between the two maps. */
	Gate
};

/**
 * One of solo mode's 30 stages (or a gate on the world map). Since 2026-11-22 they run one after another through six
 * worlds of five (Mario-style): three stages, a minigame with a special ball, a boss. Worlds 1-3 are on map 1, 4-6 on
 * map 2.
 */
struct FChaosImpactSoloStageInfo
{
	/** 1-30; the gates are GateToMap2 and GateToMap1. */
	int32 Number = 0;
	/** Its world map (2026-11-22: one per world, 1-6; worlds 1-3 are 占領された世界, 4-6 デットボール合衆国). */
	int32 Map = 1;
	const TCHAR* Name = TEXT("");
	/** Its world's name (占領された港町 ...). */
	const TCHAR* Area = TEXT("");
	/** One line about it. */
	const TCHAR* Blurb = TEXT("");
	/** The level that plays it; empty until it is made (準備中). */
	const TCHAR* Level = TEXT("");
	EChaosImpactSoloStageKind Kind = EChaosImpactSoloStageKind::Normal;
	/** The stages that must be cleared first (all of them). */
	TArray<int32> Requires;
};

namespace ChaosImpactSolo
{
	/** The temple's gate on map 1 (open once the temple is cleared): over to map 2. */
	constexpr int32 GateToMap2 = 100;
	/** Where map 2 starts: back over to map 1. */
	constexpr int32 GateToMap1 = 200;
	constexpr int32 StageCount = 30;

	constexpr int32 StagesPerWorld = 5;
	constexpr int32 WorldCount = StageCount / StagesPerWorld;
	/** The world a stage is in (1-6) and its place in it (1-5); 0 for the gates. */
	CHAOSIMPACT_API int32 GetWorld(int32 Number);
	CHAOSIMPACT_API int32 GetPlaceInWorld(int32 Number);
	/** How a stage is called on the map: "1-3" (world - place); the gates "門". */
	CHAOSIMPACT_API FString GetLabel(int32 Number);
	CHAOSIMPACT_API const TArray<FChaosImpactSoloStageInfo>& GetStages();
	/** (2026-11-24) Erases every solo file saved before the current progress generation, once per machine (called by
	 *  whatever reads the files first). */
	CHAOSIMPACT_API void EnsureProgressGeneration();
	CHAOSIMPACT_API const FChaosImpactSoloStageInfo* FindStage(int32 Number);
	/** The stage's level package (/Game/...), empty while it is not made yet. */
	CHAOSIMPACT_API FString GetLevelPackage(int32 Number);
	/** The world map level for a map (2026-11-22: a map per world, 1-6). */
	CHAOSIMPACT_API FString GetMapPackage(int32 Map);

	/**
	 * (2026-11-22) The road's ends: each world has a map of its own, the road running off one map and onto the next (the sky
	 * gate between worlds 3 and 4 is still a gate). A world's way out (behind its boss) and the next world's way in.
	 */
	constexpr int32 RoadOutBase = 110;
	constexpr int32 RoadInBase = 210;
	constexpr int32 GetRoadOut(const int32 World) { return RoadOutBase + World; }
	constexpr int32 GetRoadIn(const int32 World) { return RoadInBase + World; }
	CHAOSIMPACT_API bool IsRoadEnd(int32 Number);
	/** Where a map is come onto (a world's way in, the sky gate on the far side): always open there. */
	CHAOSIMPACT_API bool IsEntrance(int32 Number);
	/** A road's end or a gate: the node it comes out at on the other map (and that map), 0 if it is neither. */
	CHAOSIMPACT_API int32 GetPortalDestination(int32 Number, int32& OutMap);
	/** A road's end: the stage it runs on to (a world's first or last). */
	CHAOSIMPACT_API int32 GetRoadNeighbour(int32 Number);

	/**
	 * How hard a stage's room is (its minions and the room's boss; a stage's own boss, like the shima-enaga, keeps
	 * its level's settings). It rises along each road on the map: the first stage is a gentle start, the far end of
	 * map 2 the hardest. Minions come in waves: at most MaxAlive at once, the next stepping in as one goes down.
	 */
	struct FDifficulty
	{
		int32 Minions = 5;
		int32 MaxAlive = 3;
		/** Of the minions, how many are weak and how many strong (the rest normal). */
		int32 Weak = 0;
		int32 Strong = 0;
		EChaosImpactCPULevel BossLevel = EChaosImpactCPULevel::Strong;
		/** A room's own boss after its minions (2026-11-22: none in the very first stage, to learn in). */
		bool bRoomBoss = true;
	};
	/** How far along its road a stage is (0 for stage 1). */
	CHAOSIMPACT_API int32 GetTier(int32 Number);
	/** A stage's room at a difficulty (0 簡単, 1 普通, 2 難しい, 3 カオス; -1: that of the file being played). */
	CHAOSIMPACT_API FDifficulty GetDifficulty(int32 Number, int32 Mode = -1);

	/** (2026-11-22) Solo mode's difficulty, chosen when a file is made (and changed from the map's menu). */
	constexpr int32 DifficultyEasy = 0;
	constexpr int32 DifficultyNormal = 1;
	constexpr int32 DifficultyHard = 2;
	constexpr int32 DifficultyExtreme = 3;
	/** 残機 (2026-11-24): a file starts with this many (and gets them back after a GAME OVER); never more than MaxLives. */
	constexpr int32 StartLives = 5;
	constexpr int32 MaxLives = 99;
	CHAOSIMPACT_API const TCHAR* GetDifficultyName(int32 Mode);
	CHAOSIMPACT_API const TCHAR* GetDifficultyBlurb(int32 Mode);
	/** The difficulty of the file being played (普通 if none is chosen). */
	CHAOSIMPACT_API int32 GetActiveDifficulty();
	/** A minigame's number at the difficulty played: 簡単, 普通, 難しい, カオス in turn. */
	CHAOSIMPACT_API float ByDifficulty(float Easy, float Normal, float Hard, float Extreme);
	/** (2026-11-22) A boss's health at the difficulty played (from its health at 普通), in solo mode only (else as it is). */
	CHAOSIMPACT_API float GetBossHealth(const UObject* WorldContext, float Normal);

	/**
	 * (2026-11-22) Solo mode cleared (the President beaten, the ending seen) on any file, ever: 元ドッチ・ボール大統領 can
	 * be played and カオス picked. Kept apart from the files (erasing one does not lock them again).
	 */
	CHAOSIMPACT_API bool IsGameCleared();
	/** The game cleared now: true the first time (what it opens is announced then). */
	CHAOSIMPACT_API bool MarkGameCleared();
	/** The announcements still to show on solo mode's title (after the first clear). */
	CHAOSIMPACT_API bool TakeUnlockNotice();
	CHAOSIMPACT_API void SetUnlockNotice(bool bShow);
}

/** What has been unlocked for good (a save of its own). */
UCLASS()
class CHAOSIMPACT_API UChaosImpactUnlocks : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY()
	bool bSoloCleared = false;
};

/**
 * Solo mode's progress on this machine: the stages cleared, which reveals on the world map have been shown, and where
 * the player last stood. There are three files (save slots, chosen on solo mode's title); Load and Save use the one
 * chosen (the active slot). Automation tests use slots of their own, so they never touch a player's progress.
 */
UCLASS()
class CHAOSIMPACT_API UChaosImpactSoloProgress : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TArray<int32> Cleared;

	/** Nodes whose reveal (the fog clearing off them) has already been played on the map. */
	UPROPERTY()
	TArray<int32> Shown;

	/** The node the player last went from (they come back to the map standing on it). */
	UPROPERTY()
	int32 LastNode = 1;

	/** Development: every stage open (the fog gone), whatever is cleared. */
	UPROPERTY()
	bool bUnlockAll = false;

	/** (2026-11-22) The file's difficulty: 0 簡単, 1 普通, 2 難しい, 3 カオス (ChaosImpactSolo::Difficulty*). */
	UPROPERTY()
	int32 Difficulty = 1;
	/** The difficulty picked for the file about to be made (the title sets it, the new file takes it). */
	static int32 PendingNewDifficulty;
	/** カオス is open once any file has cleared the game (the President beaten). */
	static bool IsExtremeUnlocked();

	/** (2026-11-24) 残機: ChaosImpactSolo::StartLives to begin with (and again after a GAME OVER), at most MaxLives. */
	UPROPERTY()
	int32 Lives = 5;

	/** When this file was last saved (shown on its card). */
	UPROPERTY()
	FDateTime LastPlayed;

	static constexpr int32 SlotCount = 3;
	/** The file being played (1-3). */
	static int32 GetActiveSlot();
	static void SetActiveSlot(int32 Slot);
	/** A file has been started in this slot (1-3). */
	static bool DoesSlotExist(int32 Slot);
	/** That slot's progress (a new one when it is empty). */
	static UChaosImpactSoloProgress* LoadSlot(int32 Slot);
	/** Erases that slot's file. */
	static void DeleteSlot(int32 Slot);

	/** The active slot's progress (a new one when there is none). */
	static UChaosImpactSoloProgress* Load();
	/** Into the active slot. */
	void Save();
	/** Forgets everything (and saves that). */
	void ResetAll();

	bool IsCleared(int32 Number) const { return Cleared.Contains(Number); }
	/** Can be played: everything it needs is cleared. */
	bool IsAvailable(int32 Number) const;
	/** Out of the fog on the map: playable, cleared, or one of the stages it needs is cleared (it shows, locked). */
	bool IsRevealed(int32 Number) const;
	void MarkCleared(int32 Number);
	int32 CountCleared(int32 Map) const;

	/** The active slot's save name. */
	static FString GetSlotName();
	static FString GetSlotName(int32 Slot);
};

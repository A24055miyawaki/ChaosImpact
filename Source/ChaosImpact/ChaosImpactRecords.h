// コレクション (2026-11-25, Docs/コレクション企画.md): this PC's records (what its players did with each character and ball,
// in everything but the training and the dojo), the 実績 earned from them, and each character's 熟練度.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactRecords.generated.h"

class APlayerController;
class AChaosImpactCharacter;
struct FChaosImpactResultsData;

USTRUCT()
struct FChaosImpactCharacterRecord
{
	GENERATED_BODY()
	/** VS matches played with it (アドベンチャー: stages cleared with it). */
	UPROPERTY() int32 Matches = 0;
	UPROPERTY() int32 Wins = 0;
	UPROPERTY() int32 Knockouts = 0;
	/** 熟練度's experience. */
	UPROPERTY() int32 Xp = 0;
	/** 図鑑: met (played with or against). */
	UPROPERTY() bool bMet = false;
};

USTRUCT()
struct FChaosImpactBallRecord
{
	GENERATED_BODY()
	UPROPERTY() int32 Thrown = 0;
	/** ボールヒストリー (2026-11-26): picked up, landed on someone, and knocked someone out with. */
	UPROPERTY() int32 Picked = 0;
	UPROPERTY() int32 Hits = 0;
	UPROPERTY() int32 Knockouts = 0;
	/** 図鑑: used (thrown) at least once. */
	UPROPERTY() bool bUsed = false;
};

/** (2026-11-25) A 合体ボール thrown: its number (ChaosImpactFusion::GetFusionIndex) and how often. */
USTRUCT()
struct FChaosImpactFusionRecord
{
	GENERATED_BODY()
	UPROPERTY() int32 Id = 0;
	UPROPERTY() int32 Thrown = 0;
};

USTRUCT()
struct FChaosImpactAchievementRecord
{
	GENERATED_BODY()
	UPROPERTY() FName Id;
	UPROPERTY() FDateTime At;
	/** Looked at in マイルーム (until then: NEW). */
	UPROPERTY() bool bSeen = false;
};

UCLASS()
class CHAOSIMPACT_API UChaosImpactRecordSave : public USaveGame
{
	GENERATED_BODY()
public:
	UPROPERTY() TArray<FChaosImpactCharacterRecord> Characters;
	/** (2026-12-01) 2: マイキャラ's record moved on from 15 to 16 for どんぐりす (RisuIndex). */
	UPROPERTY() int32 RosterVersion = 0;
	UPROPERTY() TArray<FChaosImpactBallRecord> Balls;
	UPROPERTY() TArray<FChaosImpactFusionRecord> Fusions;
	UPROPERTY() int64 Throws = 0;
	UPROPERTY() int64 Hits = 0;
	UPROPERTY() int64 Knockouts = 0;
	UPROPERTY() int64 Matches = 0;
	UPROPERTY() int64 Wins = 0;
	UPROPERTY() int64 AdventureClears = 0;
	UPROPERTY() int64 AdventureKnockouts = 0;
	/** アドベンチャー: worlds whose last stage was cleared (bit W-1), cleared on カオス, the most lives ever held. */
	UPROPERTY() int32 WorldsCleared = 0;
	UPROPERTY() bool bClearedOnChaos = false;
	UPROPERTY() int32 MostLives = 0;
	// (2026-11-25) More for the 実績: dashes through balls, drive hits, a match's best, streaks, online, the modes, days.
	UPROPERTY() int64 Dodges = 0;
	UPROPERTY() int64 DriveHits = 0;
	UPROPERTY() int32 BestKnockoutsInMatch = 0;
	/** Centimetres. */
	UPROPERTY() int32 LongestHit = 0;
	UPROPERTY() int32 WinStreak = 0;
	UPROPERTY() int32 BestWinStreak = 0;
	/** Won without being hit once. */
	UPROPERTY() int32 FlawlessWins = 0;
	UPROPERTY() int64 OnlineMatches = 0;
	UPROPERTY() int64 OnlineWins = 0;
	UPROPERTY() int64 MatchmadeMatches = 0;
	/** 下剋上 (2026-11-26): ランダムマッチ 1v1s won against someone rated above this player. */
	UPROPERTY() int32 GiantKills = 0;
	/** Per ChaosImpactRecords::EMode. */
	UPROPERTY() TArray<int32> ModeMatches;
	UPROPERTY() TArray<int32> ModeWins;
	/** Days a match (or a stage) was played on, and the last one (yyyymmdd). */
	UPROPERTY() int32 DaysPlayed = 0;
	/** プロフィール背景: matches on each VS / 1v1 stage (FChaosImpactResultsData::StageId), アドベンチャー stages cleared (bit n-1). */
	UPROPERTY() TArray<int32> StagePlays;
	/** ショップ (2026-11-25): coins now, all ever earned, and what was bought (ChaosImpactShop ids). */
	UPROPERTY() int64 Coins = 0;
	UPROPERTY() int64 CoinsEarned = 0;
	UPROPERTY() TArray<FName> Bought;
	/** ムービーモード: the アドベンチャー's scenes seen (bit per ChaosImpactMovies::EMovie). */
	UPROPERTY() int32 MoviesSeen = 0;
	/** アドベンチャー: the scenes skipped (the hidden 実績 ドパガキ). */
	UPROPERTY() int32 MoviesSkipped = 0;
	UPROPERTY() int64 StagesCleared = 0;
	UPROPERTY() int32 LastDayPlayed = 0;
	UPROPERTY() TArray<FChaosImpactAchievementRecord> Achievements;
	/** The last VS match counted (its results' start), so one match is counted once however many views show it. */
	UPROPERTY() double LastMatchKey = -1.0;

	/** プロフィールカード as set in マイルーム (ChaosImpactProfileCard). Icon 0xFFFF / Favorite -1: chosen for the player. */
	UPROPERTY() int32 CardIcon = 0xFFFF;
	UPROPERTY() FName CardTitle;
	UPROPERTY() TArray<FName> CardShowcase;
	UPROPERTY() int32 CardFavorite = -1;
	UPROPERTY() int32 CardBackground = 0;
	/** The most played character (the card's favourite when none was chosen). */
	int32 GetMostPlayed() const;

	FChaosImpactCharacterRecord& Character(int32 Index);
	FChaosImpactBallRecord& Ball(EChaosImpactBallType Type);
	const FChaosImpactCharacterRecord* FindCharacter(int32 Index) const { return Characters.IsValidIndex(Index) ? &Characters[Index] : nullptr; }
	const FChaosImpactBallRecord* FindBall(EChaosImpactBallType Type) const;
	const FChaosImpactFusionRecord* FindFusion(const int32 Id) const { return Fusions.FindByPredicate([Id](const FChaosImpactFusionRecord& F) { return F.Id == Id; }); }
	/** 合体ボール throws in all. */
	int64 CountFusionThrows() const;
	bool HasAchievement(FName Id) const;
};

/** One 実績: what it says, and what in the records counts toward it. */
struct FChaosImpactAchievement
{
	FName Id;
	FString Title;
	FString Description;
	/** 0 銅, 1 銀, 2 金 (single ones: 2). */
	int32 Tier = 0;
	/** Shown under this heading in マイルーム (キャラ / ボール / 対戦 / アドベンチャー / 図鑑 / 熟練度). */
	FString Group;
	int64 Goal = 1;
	TFunction<int64(const UChaosImpactRecordSave&)> Progress;
	/** A hidden one: ？？？ in マイルーム until it is earned. */
	bool bHidden = false;
};

namespace ChaosImpactRecords
{
	/** The records (loaded once, kept). */
	CHAOSIMPACT_API UChaosImpactRecordSave& Get();
	CHAOSIMPACT_API void Save();
	/** Counted here: a local person in アドベンチャー or a VS match (local, online, tournament); not the training or the dojo. */
	CHAOSIMPACT_API bool IsCounting(const APlayerController* Player);

	/** A throw by a local person (each kind counted; 合体: both). */
	CHAOSIMPACT_API void NoteThrow(const AChaosImpactCharacter* Thrower, EChaosImpactBallType Type);
	/** ボールヒストリー: a ball picked up, and one that landed (a knockout too) by a local person. */
	CHAOSIMPACT_API void NotePickup(const AChaosImpactCharacter* Who, EChaosImpactBallType Type);
	CHAOSIMPACT_API void NoteBallHit(const AChaosImpactCharacter* Thrower, EChaosImpactBallType Type, bool bKnockout);
	/** A 合体ボール thrown (its two kinds; each kind is counted by NoteThrow too). */
	CHAOSIMPACT_API void NoteFusionThrow(const AChaosImpactCharacter* Thrower, EChaosImpactBallType A, EChaosImpactBallType B);
	/** The kinds of match the 実績 count (from the results). */
	enum class EMode : uint8 { Battle, Team, Duel, Crash, Royale, Ruby, Crown, Zombie, Bomb, Count };
	CHAOSIMPACT_API const TCHAR* GetModeName(EMode Mode);
	/** Icons collected (every frame of every character, ball and 合体ボール reached). */
	CHAOSIMPACT_API int32 CountCollectedIcons();
	/** 合体図鑑: how many of the pairs have been thrown. */
	CHAOSIMPACT_API int32 CountFoundFusions();
	/** アドベンチャー: a hit and a knockout of an enemy by the player, and a stage cleared. */
	CHAOSIMPACT_API void NoteAdventureHit(const APlayerController* Player);
	CHAOSIMPACT_API void NoteAdventureKnockout(const APlayerController* Player, int32 Character);
	CHAOSIMPACT_API void NoteAdventureClear(const APlayerController* Player, int32 Stage, int32 Difficulty, int32 Character);
	CHAOSIMPACT_API void NoteAdventureLives(int32 Lives);
	/** A scene of the アドベンチャー skipped (not in ムービーモード): the hidden 実績 ドパガキ, its notice shown at once. */
	CHAOSIMPACT_API void NoteMovieSkipped(const UObject* WorldContext);
	/** A VS match's results (this machine's people in it); Key: the results' start, so it is counted once. */
	CHAOSIMPACT_API void NoteMatch(const FChaosImpactResultsData& Results, double Key);
	/** A ランダムマッチ 1v1 found: both ratings as they stood before it (0: still 計測中), for 下剋上 when it is won. */
	CHAOSIMPACT_API void NoteRatedDuel(int32 OwnRate, int32 OpponentRate);

	/** Every 実績, in the order マイルーム lists them. */
	CHAOSIMPACT_API const TArray<FChaosImpactAchievement>& GetAchievements();
	CHAOSIMPACT_API const FChaosImpactAchievement* FindAchievement(FName Id);
	/** 実績 earned since the last call (the results screen shows them). */
	CHAOSIMPACT_API TArray<FName> TakeNewlyEarned();
	/** Coins earned by the match just counted (its 実績 too), taken once (the results show them). */
	CHAOSIMPACT_API int32 TakeCoinsGained();
	/** A 称号's words: a 実績's title, or one bought in the shop (empty: none / unknown). */
	CHAOSIMPACT_API FString GetTitleText(FName Id);
	/** 熟練度 gone up in the match just counted: (character, its new level), taken once (the results show them). */
	CHAOSIMPACT_API TArray<FIntPoint> TakeLevelUps();
	/** Earned but not yet looked at in マイルーム. */
	CHAOSIMPACT_API int32 CountUnseen();
	CHAOSIMPACT_API void MarkAllSeen();

	/** 熟練度: Lv 1..10 from experience; how far into the level (0..1); the badge (0 none, 1 銅, 2 銀, 3 金, 4 カオス). */
	CHAOSIMPACT_API int32 GetLevel(int32 Xp);
	CHAOSIMPACT_API float GetLevelProgress(int32 Xp);
	CHAOSIMPACT_API int32 GetBadge(int32 Level);
	CHAOSIMPACT_API int32 GetCharacterLevel(int32 Character);
	CHAOSIMPACT_API const TCHAR* GetBadgeName(int32 Badge);
	CHAOSIMPACT_API FLinearColor GetBadgeColor(int32 Badge);
	inline constexpr int32 MaxLevel = 10;
	/**
	 * (2026-11-25, the user: 「マイキャラのアイコンはいらない」) The characters the collection covers: the roster without the
	 * player's own マイキャラ (the last one) — no icon, dex page, mastery or お気に入り for it.
	 */
	inline int32 CharacterCount() { return ChaosImpactRoster::IsMyChara(ChaosImpactRoster::Num() - 1) ? ChaosImpactRoster::Num() - 1 : ChaosImpactRoster::Num(); }
	/** Experience: a match played, a knockout, a win; アドベンチャー: a stage cleared, an enemy knocked out. */
	inline constexpr int32 XpMatch = 10;
	inline constexpr int32 XpKnockout = 5;
	inline constexpr int32 XpWin = 20;
	inline constexpr int32 XpClear = 10;
	inline constexpr int32 XpAdventureKnockout = 2;

	/** 図鑑: how many characters met / balls used, of all. */
	CHAOSIMPACT_API int32 CountMetCharacters();
	CHAOSIMPACT_API int32 CountUsedBalls();
	/** The balls the 図鑑 lists (every kind but the normal one). */
	CHAOSIMPACT_API TArray<EChaosImpactBallType> GetDexBalls();

	/** Tests: forget everything (not saved unless Save is called). */
	CHAOSIMPACT_API void ResetForTests();
}

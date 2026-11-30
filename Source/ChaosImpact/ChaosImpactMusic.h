#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ChaosImpactMusic.generated.h"

class UAudioComponent;
class USoundBase;

/** Which music is playing. */
enum class EChaosImpactBgm : uint8
{
	/** Nothing (the title, the RPG, a dedicated server). */
	None,
	/** Every menu, character select included: Funky Magic. */
	Menu,
	/** カラーエディット (and the gallery of posted colours): Pappa Parappa. */
	ColourEdit,
	/** Every battle (VS, duel, tournament, party rules, crash ball, battle royale, solo): Trick style or 戦いの旅路を征く, in turn. */
	Battle,
	/** The results: the Fireworks jingle, then CLAP!. */
	Results,
	/** 訓練場, トレーニング, the online lobbies (合言葉 rooms, the ランダムマッチ wait in this machine's training, a tournament's
	 *  lobby): Tanukichi Adventure. */
	Dojo,
	/** The solo mode's title screen (2026-11-19): 秋声に消ゆ. */
	SoloTitle,
	/** The final boss (ドッチ・ボール大統領), from the fight's start after the talk up to the ending: タクティカルエンカウンター. */
	FinalBoss,
	/** (2026-11-22) Solo mode's world map: worlds 1-3 ころころワールド, worlds 4-6 小さな作戦. */
	SoloMap,
	/** A solo stage: its world's own song (Good Jobs, White ice snowing, 雲海, Comet Highway, 絶祭活祭, 決戦＠都市). */
	SoloStage,
	/** A world's minigame (its 4th stage): ターイムアタッーク！. */
	SoloMiniGame,
	/** A 四天王's arrival (its film): ゴリラ登場, once. */
	BossEntrance,
	/** A 四天王's talk, before and after the fight: each its own (Nicola キャンサー, Simae うさぎのひみつ, Robo イレギュリズム,
	 *  Cell Malice in Wonderland). */
	BossTalk,
	/** A 四天王's fight: each its own (フダツキ・ゴロツキ, Crystal Battle, タンク・ファイア, VSサイバーエネミー). */
	BossFight,
	/** The President's arrival and the words before the fight: 嵐の王のテーマ. */
	PresidentTalk,
	/** The ending (its end roll and last scene): 暁. */
	Ending,
	/** STAGE CLEAR!: its jingle, then quiet (back to the map). */
	SoloClear,
	/** (2026-11-26) The rules' 試聴: the battle song chosen there, while the rules are open. */
	BattlePreview
};

/** Solo mode's jingles over the world map's music (it stops for them and comes back after). */
enum class EChaosImpactJingle : uint8
{
	/** WORLD CLEAR (back on the map after a world's boss): 少し長めのファンファーレ. */
	WorldClear,
	/** Into the next world (its banner): 明日へのファンファーレ. */
	NextWorld
};

/**
 * The game's BGM (/Game/ChaosImpact/Audio/BGM, from OpenTracks: see Docs/BGM.md). It looks at where the first local player is
 * a few times a second and plays that place's music. A change of music is clean: the old one fades right out first, then the
 * new one fades in (never two songs over each other). The loading screen is quiet: the music stops as it comes up (and as a
 * level starts loading), and the next place's music starts once it has gone. Its level is the settings' BGMの音量.
 */
UCLASS()
class CHAOSIMPACT_API UChaosImpactMusic : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** The settings' BGMの音量 changed: every music playing follows at once. */
	static void RefreshVolume();
	/** The results' podium has come up (after FINISH, which is quiet): the results' music starts. */
	static void NotifyResultsShown(const UObject* WorldContext);
	/** Solo mode's world map: a jingle (the map's music out, the jingle, the map's music again). Called before the music has
	 *  started (the loading screen still up), the jingle comes first. */
	static void PlayJingle(const UObject* WorldContext, EChaosImpactJingle Which);
	/** What is playing now (tests). */
	EChaosImpactBgm GetCurrent() const { return Current; }
	/** The music asset playing now, if any (tests). */
	FString GetCurrentTrackName() const;
	/** Tests: as if the battle music had just begun here (a late pick from the host still changes it). */
	void RestartBattleWindowForTests() { BattleStartedAt = FPlatformTime::Seconds(); }

private:
	bool Tick(float DeltaSeconds);
	EChaosImpactBgm Decide(UWorld* World, bool& bOutPaused) const;
	void Switch(UWorld* World, EChaosImpactBgm Next);
	UAudioComponent* Start(UWorld* World, const TCHAR* Asset, float FadeSeconds);
	/** The song's loop itself (Start plays its intro first, when it has one). */
	UAudioComponent* StartLoop(UWorld* World, const FString& Name, float FadeSeconds);
	USoundBase* LoadSong(const FString& Name);
	/** A song with an intro (BGM_<name>_Intro, 2026-11-22: played from its very start): near the intro's end, its loop
	 *  comes in under a short crossfade (from the very point the intro reaches). */
	UFUNCTION()
	void HandleIntroPercent(const USoundWave* PlayingSoundWave, const float PlaybackPercent);
	float GetLevel(const UAudioComponent* Component) const;
	void ApplyVolume(float Seconds);
	void StartScene(UWorld* World);
public:
	/** How many battle songs take turns. */
	static int32 GetBattleSongCount();
	/** The host: the next battle's song (at random, never the last one again), for every machine (AChaosImpactGameState::BattleSong). */
	static int32 PickNextBattleSong();
	/** A battle song's name as the rules show it. */
	static FString GetBattleSongName(int32 Song);
	/** The rules' 試聴: plays this battle song while the rules are open (INDEX_NONE: stops); the one playing (or INDEX_NONE). */
	static void SetBattlePreview(const UObject* WorldContext, int32 Song);
	static int32 GetBattlePreview(const UObject* WorldContext);
private:
	void HandlePreLoadMap(const FString& MapName);
	bool IsLoadingShown() const;

	FTSTicker::FDelegateHandle Ticker;
	FDelegateHandle PreLoadHandle;
	/** The scene's music starts at this time (once the old music has faded out); 0: started. */
	double StartAt = 0.0;
	EChaosImpactBgm Current = EChaosImpactBgm::None;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Playing;
	/** A song's intro playing (its loop to follow: IntroSong), and the world it plays in. */
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Intro;
	FString IntroSong;
	TWeakObjectPtr<UWorld> IntroWorld;
	/** Solo mode's song for its scene now (the world's, the boss's...). */
	const TCHAR* GetSoloSong(UWorld* World) const;
	/** A jingle asked for (PlayJingle), to start once the old music is out; and after a jingle, the scene's song again. */
	const TCHAR* PendingJingle = nullptr;
	bool bResumeAfterJingle = false;
	/** The results' jingle, before CLAP!. */
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Jingle;
	/** Music fading out, let go of once it has. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> Fading;
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<USoundBase>> Loaded;
	/** Which battle song played last (the next battle has the next one). */
	int32 LastBattleSong = INDEX_NONE;
	/** The rules' 試聴: the song asked for, and the one playing. */
	int32 PreviewSong = INDEX_NONE;
	int32 PreviewPlaying = INDEX_NONE;
	/** When the battle music began here (a host's pick arriving a moment late still changes it). */
	double BattleStartedAt = 0.0;
	bool bPaused = false;
	/** The results phase: when it began here, and whether its podium is up yet. */
	double ResultsPhaseAt = 0.0;
	bool bResultsShown = false;
	float AppliedVolume = -1.0f;
	double SinceCheck = 0.0;
};

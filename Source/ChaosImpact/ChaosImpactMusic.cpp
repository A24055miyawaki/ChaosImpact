#include "ChaosImpactMusic.h"
#include "ChaosImpactBossScene.h"

#include "ChaosImpact.h"
#include "ChaosImpactDojo.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactLoadingScreen.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactPresidentBoss.h"
#include "ChaosImpactScreen.h"
#include "ChaosImpactSettings.h"
#include "ChaosImpactSoloStages.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWave.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	const TCHAR* const MusicFolder = TEXT("/Game/ChaosImpact/Audio/BGM/");
	const TCHAR* const MenuSong = TEXT("BGM_FunkyMagic");
	const TCHAR* const ColourSong = TEXT("BGM_PappaParappa");
	// (2026-11-26: Break the Shell and しねしねこうせん (オオヒラセイジ) join the battles.)
	const TCHAR* const BattleSongs[] = {TEXT("BGM_TrickStyle"), TEXT("BGM_BattleJourney"), TEXT("BGM_BreakTheShell"), TEXT("BGM_ShineShineKousen")};
	const TCHAR* const BattleSongNames[] = {TEXT("Trick style"), TEXT("戦いの旅路を征く"), TEXT("Break the Shell"), TEXT("しねしねこうせん")};
	static_assert(UE_ARRAY_COUNT(BattleSongs) == UE_ARRAY_COUNT(BattleSongNames), "a name for every battle song");
	const TCHAR* const ResultsJingle = TEXT("BGM_Fireworks");
	const TCHAR* const ResultsSong = TEXT("BGM_Clap");
	const TCHAR* const DojoSong = TEXT("BGM_TanukichiAdventure");
	const TCHAR* const SoloTitleSong = TEXT("BGM_ShuseiNiKiyu");
	const TCHAR* const FinalBossSong = TEXT("BGM_TacticalEncounter");
	// ---- Solo mode (2026-11-22; Docs/BGM.md).
	const TCHAR* const MapSongs[] = {TEXT("BGM_KorokoroWorld"), TEXT("BGM_ChiisanaSakusen")};
	/** Each world's stages (1-6). */
	const TCHAR* const WorldSongs[] = {TEXT("BGM_GoodJobs"), TEXT("BGM_WhiteIceSnowing"), TEXT("BGM_Unkai"), TEXT("BGM_CometHighway"),
		TEXT("BGM_ZessaiKassai"), TEXT("BGM_KessenToshi")};
	const TCHAR* const MiniGameSong = TEXT("BGM_TimeAttack");
	const TCHAR* const BossEntranceSong = TEXT("BGM_GorillaToujou");
	/** The bosses of worlds 1, 2, 4, 5 (Nicola, Simae, Robo, Cell; Simae is not a 四天王): their talks and their fights. */
	const TCHAR* const BossTalkSongs[] = {TEXT("BGM_Cancer"), TEXT("BGM_UsagiNoHimitsu"), TEXT("BGM_Irregularism"), TEXT("BGM_MaliceInWonderland")};
	const TCHAR* const BossFightSongs[] = {TEXT("BGM_Fudatsuki"), TEXT("BGM_CrystalBattle"), TEXT("BGM_TankFire"), TEXT("BGM_VsCyberEnemy")};
	const TCHAR* const PresidentTalkSong = TEXT("BGM_ArashiNoOu");
	const TCHAR* const EndingSong = TEXT("BGM_Akatsuki");
	const TCHAR* const StageClearJingle = TEXT("BGM_StageClear");
	const TCHAR* const WorldClearJingle = TEXT("BGM_WorldClearFanfare");
	const TCHAR* const NextWorldJingle = TEXT("BGM_AshitaFanfare");

	/** Which 四天王 a stage is (0-3), or -1. */
	int32 GetBossIndex(const int32 Stage)
	{
		switch (Stage)
		{
		case 5: return 0;
		case 10: return 1;
		case 20: return 2;
		case 25: return 3;
		default: return INDEX_NONE;
		}
	}

	/** A song played as loud as the battles' (under the fight's sounds): a solo stage's, a minigame's, a boss's fight. */
	bool IsFightSong(const FString& Name)
	{
		for (const TCHAR* const Song : WorldSongs)
		{
			if (Name.Contains(Song))
			{
				return true;
			}
		}
		for (const TCHAR* const Song : BossFightSongs)
		{
			if (Name.Contains(Song))
			{
				return true;
			}
		}
		return Name.Contains(MiniGameSong);
	}

	/** Each song's own level under the sound effects (the files are levelled alike; a battle's music sits lowest). */
	float SongLevel(const FString& Name)
	{
		// (A song's intro plays as loud as the song: its name contains the song's.)
		if (Name.Contains(TEXT("TrickStyle")) || Name.Contains(TEXT("BattleJourney")) || Name.Contains(TEXT("TacticalEncounter"))
			|| Name.Contains(TEXT("BreakTheShell")) || Name.Contains(TEXT("ShineShineKousen"))
			|| IsFightSong(Name))
		{
			return 0.42f;
		}
		if (Name.Contains(TEXT("Fireworks")) || Name.Contains(TEXT("StageClear")) || Name.Contains(TEXT("Fanfare")))
		{
			return 0.55f;
		}
		return 0.5f;
	}

	/** The pause screen: the music carries on, quieter. */
	constexpr float PausedLevel = 0.45f;
	/** A change of music: the old one out over this, a short breath, then the new one in over this. */
	constexpr float ChangeOut = 0.6f;
	constexpr float ChangeGap = 0.15f;
	constexpr float ChangeIn = 0.5f;
	/** The loading screen coming up: out quickly. */
	constexpr float LoadingOut = 0.35f;

	/**
	 * The menus: the menu's music whatever world they are opened over (the mode select from the 訓練場's lesson list, the
	 * results' メニューへ and ルールを変える, a stopped search's online menu, a solo stage's pause to the mode select...).
	 */
	bool IsMenuScreen(const EChaosImpactScreen Screen)
	{
		switch (Screen)
		{
		case EChaosImpactScreen::ModeSelect:
		case EChaosImpactScreen::PracticeSelect:
		case EChaosImpactScreen::MyRoom:
		case EChaosImpactScreen::Collection:
		case EChaosImpactScreen::MovieRoom:
		case EChaosImpactScreen::ReplayList:
		case EChaosImpactScreen::TrainingSetup:
		case EChaosImpactScreen::SoloReady:
		case EChaosImpactScreen::MultiReady:
		case EChaosImpactScreen::OnlineName:
		case EChaosImpactScreen::OnlinePassword:
		case EChaosImpactScreen::OnlineStatus:
		case EChaosImpactScreen::VSSelect:
		case EChaosImpactScreen::OnlinePlayers:
		case EChaosImpactScreen::MatchRules:
		case EChaosImpactScreen::TeamSelect:
		case EChaosImpactScreen::OnlineRoomName:
		case EChaosImpactScreen::RoomList:
		case EChaosImpactScreen::StageSelect:
		case EChaosImpactScreen::SoloStageSelect:
		case EChaosImpactScreen::RankTop:
		case EChaosImpactScreen::OnlineConnecting:
		case EChaosImpactScreen::OnlinePrivate:
		case EChaosImpactScreen::OnlineRecord:
		case EChaosImpactScreen::TourneyList:
		case EChaosImpactScreen::TourneyCreate:
		case EChaosImpactScreen::LineCheck:
		case EChaosImpactScreen::TourneyEntry:
		case EChaosImpactScreen::OnlineHistory:
		case EChaosImpactScreen::OnlineRanking:
			return true;
		default:
			return false;
		}
	}
}

void UChaosImpactMusic::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (IsRunningDedicatedServer() || IsRunningCommandlet())
	{
		return;
	}
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UChaosImpactMusic::Tick));
	PreLoadHandle = FCoreUObjectDelegates::PreLoadMap.AddUObject(this, &UChaosImpactMusic::HandlePreLoadMap);
}

void UChaosImpactMusic::HandlePreLoadMap(const FString& MapName)
{
	// A level is about to load (the loading screen is up, or will be): quiet now.
	if (Current != EChaosImpactBgm::None || IsValid(Playing) || IsValid(Jingle))
	{
		UE_LOG(LogChaosImpact, Log, TEXT("Music: stopped for loading %s"), *MapName);
	}
	for (UAudioComponent* Component : {Playing.Get(), Jingle.Get()})
	{
		if (IsValid(Component))
		{
			Component->FadeOut(LoadingOut, 0.0f);
			Fading.Add(Component);
		}
	}
	Playing = nullptr;
	Jingle = nullptr;
	Current = EChaosImpactBgm::None;
	StartAt = 0.0;
	PendingJingle = nullptr;
	bResumeAfterJingle = false;
}

bool UChaosImpactMusic::IsLoadingShown() const
{
	const UChaosImpactLoadingSubsystem* Loading = GetGameInstance() ? GetGameInstance()->GetSubsystem<UChaosImpactLoadingSubsystem>() : nullptr;
	// (The little games played for their own sake from the settings are not a loading screen.)
	return Loading && Loading->IsShowing() && !Loading->IsArcade();
}

void UChaosImpactMusic::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
	FCoreUObjectDelegates::PreLoadMap.Remove(PreLoadHandle);
	for (UAudioComponent* Component : {Playing.Get(), Jingle.Get()})
	{
		if (IsValid(Component))
		{
			Component->Stop();
			Component->DestroyComponent();
		}
	}
	for (UAudioComponent* Component : Fading)
	{
		if (IsValid(Component))
		{
			Component->Stop();
			Component->DestroyComponent();
		}
	}
	Fading.Reset();
	Super::Deinitialize();
}

void UChaosImpactMusic::RefreshVolume()
{
	if (!GEngine)
	{
		return;
	}
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (UGameInstance* Instance = Context.OwningGameInstance)
		{
			if (UChaosImpactMusic* Music = Instance->GetSubsystem<UChaosImpactMusic>())
			{
				Music->ApplyVolume(0.15f);
			}
		}
	}
}

void UChaosImpactMusic::NotifyResultsShown(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (UChaosImpactMusic* Music = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UChaosImpactMusic>() : nullptr)
	{
		Music->bResultsShown = true;
	}
}

void UChaosImpactMusic::PlayJingle(const UObject* WorldContext, const EChaosImpactJingle Which)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UChaosImpactMusic* Music = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UChaosImpactMusic>() : nullptr;
	if (!Music)
	{
		return;
	}
	Music->PendingJingle = Which == EChaosImpactJingle::WorldClear ? WorldClearJingle : NextWorldJingle;
	UE_LOG(LogChaosImpact, Log, TEXT("Music: jingle %s asked for"), Music->PendingJingle);
	if (Music->Current != EChaosImpactBgm::SoloMap)
	{
		// (The map's music has not started yet (its loading screen): the jingle comes first when it does.)
		return;
	}
	// The map's music (or a jingle) out quickly, then the jingle (StartScene), then the map's music again.
	bool bWasPlaying = false;
	for (UAudioComponent* Component : {Music->Playing.Get(), Music->Jingle.Get()})
	{
		if (IsValid(Component))
		{
			bWasPlaying |= Component->IsPlaying();
			Component->FadeOut(0.35f, 0.0f);
			Music->Fading.Add(Component);
		}
	}
	Music->Playing = nullptr;
	Music->Jingle = nullptr;
	Music->bResumeAfterJingle = false;
	Music->StartAt = FPlatformTime::Seconds() + (bWasPlaying ? 0.4 : 0.0001);
}

const TCHAR* UChaosImpactMusic::GetSoloSong(UWorld* World) const
{
	const UGameInstance* Instance = GetGameInstance();
	const AChaosImpactPlayerController* Player = Instance ? Cast<AChaosImpactPlayerController>(Instance->GetFirstLocalPlayerController(World)) : nullptr;
	if (Current == EChaosImpactBgm::SoloMap)
	{
		// The world the map is of: worlds 1-3, 4-6. (2026-11-24: read from the map's own level, Lvl_SoloWorldMap<N>. It
		// went by the node the player came onto it at, and a road's end or a gate is in no world, so every map reached
		// by road played world 1's song.)
		int32 WorldNumber = 0;
		if (World)
		{
			const FString MapName = World->GetMapName();
			const int32 Found = MapName.Find(TEXT("SoloWorldMap"));
			WorldNumber = Found != INDEX_NONE ? FCString::Atoi(*MapName.Mid(Found + 12)) : 0;
		}
		if (WorldNumber <= 0)
		{
			const int32 At = World ? FCString::Atoi(World->URL.GetOption(TEXT("CIMapAt="), TEXT("1"))) : 1;
			const FChaosImpactSoloStageInfo* Info = ChaosImpactSolo::FindStage(At);
			WorldNumber = ChaosImpactSolo::GetWorld(At) > 0 ? ChaosImpactSolo::GetWorld(At) : Info ? Info->Map : 1;
		}
		return MapSongs[WorldNumber >= 4 ? 1 : 0];
	}
	const int32 Stage = Player ? Player->GetCurrentSoloStage() : 1;
	const int32 Boss = GetBossIndex(Stage);
	switch (Current)
	{
	case EChaosImpactBgm::SoloMiniGame:
		return MiniGameSong;
	case EChaosImpactBgm::BossEntrance:
		return BossEntranceSong;
	case EChaosImpactBgm::BossTalk:
		return BossTalkSongs[Boss == INDEX_NONE ? 1 : Boss];
	case EChaosImpactBgm::BossFight:
		return BossFightSongs[Boss == INDEX_NONE ? 1 : Boss];
	default:
		return WorldSongs[FMath::Clamp(ChaosImpactSolo::GetWorld(Stage), 1, 6) - 1];
	}
}

FString UChaosImpactMusic::GetCurrentTrackName() const
{
	const UAudioComponent* Component = IsValid(Jingle) && Jingle->IsPlaying() ? Jingle.Get() : Playing.Get();
	// (Its intro counts as the song.)
	return IsValid(Component) && Component->Sound ? Component->Sound->GetName().Replace(TEXT("_Intro"), TEXT("")) : FString();
}

EChaosImpactBgm UChaosImpactMusic::Decide(UWorld* World, bool& bOutPaused) const
{
	bOutPaused = false;
	if (IsLoadingShown())
	{
		return EChaosImpactBgm::None;
	}
	UGameInstance* Instance = GetGameInstance();
	APlayerController* PC = Instance ? Instance->GetFirstLocalPlayerController(World) : nullptr;
	if (!PC)
	{
		// (Between levels: what was playing carries on.)
		return Current;
	}
	// バトルロイヤル (its own game state, a module that can be taken out): read its phase by name.
	if (const AGameStateBase* State = World->GetGameState(); State && State->GetClass()->GetName().Contains(TEXT("BRGameState")))
	{
		if (const FEnumProperty* Phase = FindFProperty<FEnumProperty>(State->GetClass(), TEXT("Phase")))
		{
			const int64 Value = Phase->GetUnderlyingProperty()->GetSignedIntPropertyValue(Phase->ContainerPtrToValuePtr<void>(State));
			// Title, Ship, Play, Over.
			return Value == 0 ? EChaosImpactBgm::Menu : Value == 3 ? EChaosImpactBgm::Results : EChaosImpactBgm::Battle;
		}
	}
	const AChaosImpactPlayerController* Player = Cast<AChaosImpactPlayerController>(PC);
	// (The RPG, whose controller is one of ours underneath (a module that can be taken out: read by name), and anything else
	// with a controller of its own: no music of ours.)
	if (!Player || Player->GetClass()->GetName().StartsWith(TEXT("RPG")))
	{
		return EChaosImpactBgm::None;
	}
	// ソロの残機: GAME OVER is quiet but for its own sound.
	if (Player->IsSoloGameOver())
	{
		return EChaosImpactBgm::None;
	}
	const EChaosImpactScreen Screen = Player->GetCurrentScreen();
	bOutPaused = Screen == EChaosImpactScreen::Pause;
	// The rules' 試聴 (only while they are open).
	if (PreviewSong >= 0 && Screen == EChaosImpactScreen::MatchRules)
	{
		return EChaosImpactBgm::BattlePreview;
	}
	// The title, and the CPUs' match it plays when left alone: quiet.
	if (Screen == EChaosImpactScreen::Title || Player->IsDemoPlay())
	{
		return EChaosImpactBgm::None;
	}
	if (AChaosImpactBossScene::IsEnding(World))
	{
		// The final boss's ending (its end roll and last scene): 暁.
		return EChaosImpactBgm::Ending;
	}
	if (Screen == EChaosImpactScreen::ColourEdit || Screen == EChaosImpactScreen::Gallery || Screen == EChaosImpactScreen::MyCharaMaker)
	{
		return EChaosImpactBgm::ColourEdit;
	}
	const AChaosImpactGameState* Match = World->GetGameState<AChaosImpactGameState>();
	if (Screen == EChaosImpactScreen::MatchEnd)
	{
		return EChaosImpactBgm::Results;
	}
	// Over whatever is on, the music that was on carries on: the settings, a found 1v1's card (in the search's waiting).
	if (Screen == EChaosImpactScreen::Settings || Screen == EChaosImpactScreen::DuelFound)
	{
		return Current;
	}
	const bool bRoom = Player->IsOnlineRoom();
	// Who plays with which controller, and the characters: the menu's music on the way in from the menus (or from the title
	// or a results screen), and whatever is on when opened over training (its player count changed) and the like.
	if (!bRoom && (Screen == EChaosImpactScreen::ControllerAssignment || Screen == EChaosImpactScreen::CharacterSelect))
	{
		return Current == EChaosImpactBgm::None || Current == EChaosImpactBgm::Results ? EChaosImpactBgm::Menu : Current;
	}
	// The menus over any world but an online room's (whose own screens, its lobby's renaming and character change, are the
	// lobby's), and a local tournament's seats when called from the menus (in its own level, the tournament's below).
	if (!bRoom && (IsMenuScreen(Screen) || (Screen == EChaosImpactScreen::TourneySeat
		&& !(Match && Match->Phase == EChaosImpactOnlinePhase::Tournament))))
	{
		return EChaosImpactBgm::Menu;
	}
	if (Match && Match->bVersusMatch && Match->Phase == EChaosImpactOnlinePhase::Results)
	{
		// FINISH: quiet. The results' music once their podium is up (or a while after, should it never say so).
		const double Now = FPlatformTime::Seconds();
		UChaosImpactMusic* Self = const_cast<UChaosImpactMusic*>(this);
		if (Self->ResultsPhaseAt <= 0.0)
		{
			Self->ResultsPhaseAt = Now;
		}
		return bResultsShown || Now - ResultsPhaseAt > 8.0 ? EChaosImpactBgm::Results : EChaosImpactBgm::None;
	}
	const_cast<UChaosImpactMusic*>(this)->ResultsPhaseAt = 0.0;
	const_cast<UChaosImpactMusic*>(this)->bResultsShown = false;
	// A tournament (its phase, whatever else is set): by where this player is. In an arena, playing or watching: that match's
	// battle music (its opening to its last round), quiet from its WIN; an arena with no match on (a local tournament's
	// watcher between matches): the lobby's. In the waiting area (the practice room): the lobby's. The tournament's own menu
	// (the bracket, opened anywhere) changes nothing.
	if (Match && Match->Phase == EChaosImpactOnlinePhase::Tournament)
	{
		const AChaosImpactPlayerState* Me = PC->GetPlayerState<AChaosImpactPlayerState>();
		const bool bInArena = Me && (Me->TournamentRole == EChaosImpactTournamentRole::Competitor
			|| Me->TournamentRole == EChaosImpactTournamentRole::Spectator) && Match->TournamentArenas.IsValidIndex(Me->TournamentArena);
		if (!bInArena)
		{
			return EChaosImpactBgm::Dojo;
		}
		const EChaosImpactDuelStep Step = Match->TournamentArenas[Me->TournamentArena].Duel.Step;
		return Step == EChaosImpactDuelStep::Finished ? EChaosImpactBgm::None
			: Step == EChaosImpactDuelStep::None ? EChaosImpactBgm::Dojo : EChaosImpactBgm::Battle;
	}
	if (Match && Match->bVersusMatch)
	{
		switch (Match->Phase)
		{
		case EChaosImpactOnlinePhase::Intro:
		case EChaosImpactOnlinePhase::Countdown:
			return EChaosImpactBgm::Battle;
		case EChaosImpactOnlinePhase::Match:
			// A duel: on through its rounds; quiet from the final WIN.
			return Match->Rules.bDuel && Match->Duel.Step == EChaosImpactDuelStep::Finished ? EChaosImpactBgm::None : EChaosImpactBgm::Battle;
		case EChaosImpactOnlinePhase::TeamSelect:
			// (Picking teams: as the character select.)
			return EChaosImpactBgm::Menu;
		default:
			// An online room's lobby and its "starting" count: the lobby's music (the training arena's).
			return EChaosImpactBgm::Dojo;
		}
	}
	if (Player->IsOnlineRoom())
	{
		// An online room's lobby (合言葉 rooms, a ランダムマッチ room before its match): the lobby's music.
		return Match && Match->Phase == EChaosImpactOnlinePhase::TeamSelect ? EChaosImpactBgm::Menu : EChaosImpactBgm::Dojo;
	}
	if (Player->IsDojo())
	{
		return EChaosImpactBgm::Dojo;
	}
	if (World->URL.HasOption(TEXT("CIVersus=1")))
	{
		// A local VS stage while its match is being set up (a moment, before the game state says it is on): quiet, never a
		// moment of the menus' music before the battle's (its team and character picks are menus, above).
		return EChaosImpactBgm::None;
	}
	if (Player->IsSoloTitle())
	{
		// The solo mode's title screen: its own song.
		return EChaosImpactBgm::SoloTitle;
	}
	if (Player->IsSoloWorldMap())
	{
		// (2026-11-22) The world map: its own song (and its jingles, PlayJingle).
		return EChaosImpactBgm::SoloMap;
	}
	if (Player->IsSoloMode())
	{
		const AChaosImpactBossScene* Scene = AChaosImpactBossScene::GetActive(World);
		// The final boss's stage: quiet in its corridor; from the arrival through the words before the fight 嵐の王のテーマ;
		// then the fight's own song, kept on to the ending (its after-talk, and a fall that puts the room back, change nothing).
		for (TActorIterator<AChaosImpactPresidentBoss> It(World); It; ++It)
		{
			if (Current == EChaosImpactBgm::FinalBoss || (!It->IsDormant() && !It->IsSceneHeld() && !It->IsBeaten()))
			{
				return EChaosImpactBgm::FinalBoss;
			}
			if (Scene && Scene->IsPresident() && !It->IsBeaten())
			{
				return EChaosImpactBgm::PresidentTalk;
			}
			// Its corridor: quiet.
			return EChaosImpactBgm::None;
		}
		// STAGE CLEAR!: its jingle, then quiet.
		if (Player->GetSoloClearedAt() >= 0.0)
		{
			return EChaosImpactBgm::SoloClear;
		}
		// A 四天王's scenes: its arrival, its talk (before and after), its fight; the moment it is beaten quiet.
		if (Scene && !Scene->IsPresident())
		{
			switch (Scene->GetPart())
			{
			case AChaosImpactBossScene::EPart::Arrival:
				return EChaosImpactBgm::BossEntrance;
			case AChaosImpactBossScene::EPart::Fight:
				return EChaosImpactBgm::BossFight;
			case AChaosImpactBossScene::EPart::Beaten:
				return EChaosImpactBgm::None;
			default:
				return EChaosImpactBgm::BossTalk;
			}
		}
		const FChaosImpactSoloStageInfo* Info = ChaosImpactSolo::FindStage(Player->GetCurrentSoloStage());
		// A world's minigame; else its world's stage song.
		return Info && Info->Kind == EChaosImpactSoloStageKind::MiniGame ? EChaosImpactBgm::SoloMiniGame : EChaosImpactBgm::SoloStage;
	}
	if (Player->IsTrainingMode() && !Player->IsVersusMatchWorld())
	{
		return EChaosImpactBgm::Dojo;
	}
	return EChaosImpactBgm::Menu;
}

bool UChaosImpactMusic::Tick(const float DeltaSeconds)
{
	// The fades let go of once they are done.
	for (int32 Index = Fading.Num() - 1; Index >= 0; --Index)
	{
		UAudioComponent* Component = Fading[Index];
		if (!IsValid(Component) || !Component->IsPlaying())
		{
			if (IsValid(Component))
			{
				Component->DestroyComponent();
			}
			Fading.RemoveAt(Index);
		}
	}
	UGameInstance* Instance = GetGameInstance();
	UWorld* World = Instance ? Instance->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld())
	{
		return true;
	}
	// The scene's music, once the old music has faded out.
	if (StartAt > 0.0 && FPlatformTime::Seconds() >= StartAt)
	{
		StartAt = 0.0;
		StartScene(World);
	}
	// Solo mode's map: its song again once its jingle is over.
	if (bResumeAfterJingle && IsValid(Jingle) && !Jingle->IsPlaying() && !IsValid(Playing))
	{
		bResumeAfterJingle = false;
		Jingle->DestroyComponent();
		Jingle = nullptr;
		Playing = Start(World, GetSoloSong(World), 1.0f);
	}
	// The results: CLAP! once the jingle is over.
	if (Current == EChaosImpactBgm::Results && IsValid(Jingle) && !Jingle->IsPlaying() && !IsValid(Playing))
	{
		Jingle->DestroyComponent();
		Jingle = nullptr;
		Playing = Start(World, ResultsSong, 0.25f);
	}
	SinceCheck += DeltaSeconds;
	if (SinceCheck < 0.2)
	{
		return true;
	}
	SinceCheck = 0.0;
	bool bNowPaused = false;
	const EChaosImpactBgm Want = Decide(World, bNowPaused);
	if (Want != EChaosImpactBgm::BattlePreview)
	{
		// (Left the rules: the 試聴 is over.)
		PreviewSong = INDEX_NONE;
	}
	if (Want != Current)
	{
		Switch(World, Want);
	}
	else if (Current == EChaosImpactBgm::BattlePreview && PreviewSong != PreviewPlaying)
	{
		// Another song chosen while listening: over to it.
		Switch(World, EChaosImpactBgm::BattlePreview);
	}
	else if (Current == EChaosImpactBgm::Battle && IsValid(Playing) && FPlatformTime::Seconds() - BattleStartedAt < 6.0)
	{
		// The host's pick came in after the battle music had begun here: over to the same song as everyone else.
		const AChaosImpactGameState* Match = World->GetGameState<AChaosImpactGameState>();
		if (Match && Match->BattleSong >= 0 && Match->BattleSong % GetBattleSongCount() != LastBattleSong)
		{
			Switch(World, EChaosImpactBgm::Battle);
		}
	}
	if (bNowPaused != bPaused)
	{
		bPaused = bNowPaused;
		ApplyVolume(0.3f);
	}
	return true;
}

int32 UChaosImpactMusic::GetBattleSongCount()
{
	return UE_ARRAY_COUNT(BattleSongs);
}

int32 UChaosImpactMusic::PickNextBattleSong()
{
	// (ランダム, 2026-11-26: any of them, but not the one just played.)
	static int32 Turn = INDEX_NONE;
	const int32 Count = GetBattleSongCount();
	int32 Next = FMath::RandRange(0, Count - 1);
	if (Count > 1 && Next == Turn)
	{
		Next = (Next + FMath::RandRange(1, Count - 1)) % Count;
	}
	Turn = Next;
	return Turn;
}

FString UChaosImpactMusic::GetBattleSongName(const int32 Song)
{
	return Song < 0 ? FString(TEXT("ランダム")) : FString(BattleSongNames[Song % GetBattleSongCount()]);
}

void UChaosImpactMusic::SetBattlePreview(const UObject* WorldContext, const int32 Song)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (UChaosImpactMusic* Music = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UChaosImpactMusic>() : nullptr)
	{
		Music->PreviewSong = Song < 0 ? INDEX_NONE : Song % GetBattleSongCount();
		// (At once, not at the next look round.)
		Music->SinceCheck = 1.0;
	}
}

int32 UChaosImpactMusic::GetBattlePreview(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UChaosImpactMusic* Music = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UChaosImpactMusic>() : nullptr;
	return Music ? Music->PreviewSong : INDEX_NONE;
}

USoundBase* UChaosImpactMusic::LoadSong(const FString& Name)
{
	if (TObjectPtr<USoundBase>* Known = Loaded.Find(Name))
	{
		return *Known;
	}
	// (Remembered missing too: an intro most songs do not have is looked for once.)
	USoundBase* Sound = LoadObject<USoundBase>(nullptr, *(FString(MusicFolder) + Name + TEXT(".") + Name), nullptr, LOAD_Quiet | LOAD_NoWarn);
	Loaded.Add(Name, Sound);
	return Sound;
}

UAudioComponent* UChaosImpactMusic::Start(UWorld* World, const TCHAR* Asset, const float FadeSeconds)
{
	const FString Name(Asset);
	// A song made to loop from a point after its start: its beginning first (the intro), then the loop (HandleIntroPercent).
	if (USoundBase* IntroSound = LoadSong(Name + TEXT("_Intro")))
	{
		UAudioComponent* Component = UGameplayStatics::CreateSound2D(World, IntroSound, 1.0f, 1.0f, 0.0f, nullptr, true, false);
		if (Component)
		{
			Component->bIsUISound = true;
			Component->SetVolumeMultiplier(1.0f);
			Component->OnAudioPlaybackPercent.AddDynamic(this, &UChaosImpactMusic::HandleIntroPercent);
			Component->FadeIn(FMath::Min(FadeSeconds, 0.05f), GetLevel(Component));
			Intro = Component;
			IntroSong = Name;
			IntroWorld = World;
			UE_LOG(LogChaosImpact, Log, TEXT("Music: %s (from its intro)"), *Name);
			return Component;
		}
	}
	return StartLoop(World, Name, FadeSeconds);
}

void UChaosImpactMusic::HandleIntroPercent(const USoundWave* PlayingSoundWave, const float PlaybackPercent)
{
	// The intro wave runs a little past where the loop starts: the loop comes in over that last moment.
	constexpr float Overlap = 0.08f;
	constexpr float Crossfade = 0.06f;
	UAudioComponent* Ending = Intro.Get();
	if (!Ending || !PlayingSoundWave || IntroSong.IsEmpty() || PlayingSoundWave->Duration <= Overlap
		|| PlaybackPercent * PlayingSoundWave->Duration < PlayingSoundWave->Duration - Overlap)
	{
		return;
	}
	const FString Name = IntroSong;
	IntroSong.Reset();
	Intro = nullptr;
	Ending->OnAudioPlaybackPercent.RemoveAll(this);
	UWorld* World = IntroWorld.Get();
	if (Playing != Ending || !World)
	{
		// (The music changed while it played: no loop to follow.)
		return;
	}
	Playing = StartLoop(World, Name, Crossfade);
	Ending->FadeOut(Crossfade, 0.0f);
	Fading.Add(Ending);
}

UAudioComponent* UChaosImpactMusic::StartLoop(UWorld* World, const FString& Name, const float FadeSeconds)
{
	USoundBase* Sound = LoadSong(Name);
	if (!Sound)
	{
		UE_LOG(LogChaosImpact, Warning, TEXT("Music %s is missing"), *Name);
		return nullptr;
	}
	// (Kept across level loads; freed by this subsystem.)
	UAudioComponent* Component = UGameplayStatics::CreateSound2D(World, Sound, 1.0f, 1.0f, 0.0f, nullptr, true, false);
	if (!Component)
	{
		return nullptr;
	}
	Component->bIsUISound = true;
	Component->SetVolumeMultiplier(1.0f);
	Component->FadeIn(FadeSeconds, GetLevel(Component));
	UE_LOG(LogChaosImpact, Log, TEXT("Music: %s"), *Name);
	return Component;
}

float UChaosImpactMusic::GetLevel(const UAudioComponent* Component) const
{
	const float Setting = FMath::Clamp(ChaosImpactSettings::GetMusicVolume() / 100.0f, 0.0f, 1.0f);
	const float Song = Component && Component->Sound ? SongLevel(Component->Sound->GetName()) : 0.5f;
	return Song * Setting * (bPaused ? PausedLevel : 1.0f);
}

void UChaosImpactMusic::ApplyVolume(const float Seconds)
{
	for (UAudioComponent* Component : {Playing.Get(), Jingle.Get()})
	{
		if (IsValid(Component) && Component->IsPlaying())
		{
			Component->AdjustVolume(Seconds, GetLevel(Component));
		}
	}
}

void UChaosImpactMusic::Switch(UWorld* World, const EChaosImpactBgm Next)
{
	UE_LOG(LogChaosImpact, Log, TEXT("Music: scene %d -> %d"), static_cast<int32>(Current), static_cast<int32>(Next));
	// The old music right out first (quicker into the results' jingle and the loading screen's quiet).
	// (Out of the ending slowly: its song does not stop dead with the last scene.)
	const bool bQuick = Next == EChaosImpactBgm::Results || Next == EChaosImpactBgm::SoloClear;
	const float Out = Next == EChaosImpactBgm::None && IsLoadingShown() ? LoadingOut : bQuick ? 0.3f
		: Current == EChaosImpactBgm::Ending ? 2.5f : ChangeOut;
	bool bWasPlaying = false;
	for (UAudioComponent* Component : {Playing.Get(), Jingle.Get()})
	{
		if (IsValid(Component))
		{
			bWasPlaying |= Component->IsPlaying();
			Component->FadeOut(Out, 0.0f);
			Fading.Add(Component);
		}
	}
	Playing = nullptr;
	Jingle = nullptr;
	Current = Next;
	StartAt = 0.0;
	bResumeAfterJingle = false;
	if (Next != EChaosImpactBgm::SoloMap)
	{
		PendingJingle = nullptr;
	}
	if (Next == EChaosImpactBgm::None)
	{
		return;
	}
	if (bWasPlaying)
	{
		// (The new one only once the old one has gone: never two songs over each other.)
		StartAt = FPlatformTime::Seconds() + Out + (bQuick ? 0.0f : ChangeGap);
		return;
	}
	StartScene(World);
}

void UChaosImpactMusic::StartScene(UWorld* World)
{
	switch (Current)
	{
	case EChaosImpactBgm::Menu:
		Playing = Start(World, MenuSong, ChangeIn);
		break;
	case EChaosImpactBgm::BattlePreview:
		PreviewPlaying = PreviewSong;
		if (PreviewSong >= 0)
		{
			Playing = Start(World, BattleSongs[PreviewSong % UE_ARRAY_COUNT(BattleSongs)], 0.2f);
		}
		break;
	case EChaosImpactBgm::ColourEdit:
		Playing = Start(World, ColourSong, ChangeIn);
		break;
	case EChaosImpactBgm::Dojo:
		Playing = Start(World, DojoSong, ChangeIn);
		break;
	case EChaosImpactBgm::SoloTitle:
		Playing = Start(World, SoloTitleSong, 1.2f);
		break;
	case EChaosImpactBgm::FinalBoss:
		Playing = Start(World, FinalBossSong, 0.3f);
		break;
	case EChaosImpactBgm::SoloMap:
		// A jingle asked for first (WORLD CLEAR, the next world), the map's song after it.
		if (PendingJingle)
		{
			Jingle = Start(World, PendingJingle, 0.02f);
			PendingJingle = nullptr;
			bResumeAfterJingle = IsValid(Jingle);
			if (bResumeAfterJingle)
			{
				break;
			}
		}
		Playing = Start(World, GetSoloSong(World), ChangeIn);
		break;
	case EChaosImpactBgm::SoloStage:
	case EChaosImpactBgm::SoloMiniGame:
	case EChaosImpactBgm::BossTalk:
		Playing = Start(World, GetSoloSong(World), ChangeIn);
		break;
	case EChaosImpactBgm::BossEntrance:
	case EChaosImpactBgm::BossFight:
		Playing = Start(World, GetSoloSong(World), 0.2f);
		break;
	case EChaosImpactBgm::PresidentTalk:
		Playing = Start(World, PresidentTalkSong, 0.8f);
		break;
	case EChaosImpactBgm::Ending:
		Playing = Start(World, EndingSong, 1.5f);
		break;
	case EChaosImpactBgm::SoloClear:
		Jingle = Start(World, StageClearJingle, 0.02f);
		break;
	case EChaosImpactBgm::Battle:
	{
		// The one the host picked (every machine of an online room the same); else this machine's own turn.
		const AChaosImpactGameState* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
		const int32 Count = UE_ARRAY_COUNT(BattleSongs);
		LastBattleSong = Match && Match->BattleSong >= 0 ? Match->BattleSong % Count
			: LastBattleSong == INDEX_NONE ? FMath::RandRange(0, Count - 1) : (LastBattleSong + 1) % Count;
		Playing = Start(World, BattleSongs[LastBattleSong], 0.4f);
		BattleStartedAt = FPlatformTime::Seconds();
		break;
	}
	case EChaosImpactBgm::Results:
		Jingle = Start(World, ResultsJingle, 0.02f);
		if (!Jingle)
		{
			Playing = Start(World, ResultsSong, 0.3f);
		}
		break;
	default:
		break;
	}
}

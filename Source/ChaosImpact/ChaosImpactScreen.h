#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactScreen.generated.h"

UENUM(BlueprintType)
enum class EChaosImpactScreen : uint8
{
	Title,
	ModeSelect,
	TrainingSetup,
	ControllerAssignment,
	SoloReady,
	MultiReady,
	Playing,
	Pause,
	TrainingSettings,
	/** Live training overlay: the world keeps ticking while characters are frozen. */
	TrainingOverlay,
	/** LAN multiplayer: user name entry before creating or searching for a room. */
	OnlineName,
	/** LAN multiplayer: four-digit room password. */
	OnlinePassword,
	/** LAN multiplayer: room creation progress or error. */
	OnlineStatus,
	/** VS mode: local split screen or online. */
	VSSelect,
	/** VS online: one or two players on this machine. */
	OnlinePlayers,
	/** VS match rules: time, free-for-all or teams, CPUs. */
	MatchRules,
	/** VS team battle: every player picks a team. */
	TeamSelect,
	/** Local VS results: rematch, change rules or leave. */
	MatchEnd,
	/** LAN multiplayer: the room's name, when creating a room or renaming it from the lobby. */
	OnlineRoomName,
	/** LAN multiplayer: the rooms found for the password; pick one to join. */
	RoomList,
	/** Every local player picks a character and colour, after controller assignment. */
	CharacterSelect,
	/** VS: the stage, picked after the rules; picking one starts the match with those rules. */
	StageSelect,
	// --- �\�����[�h�p�i�����ɒǉ��j ---
	SoloStageSelect,
	/** Settings: screen, picture, controls (per nickname and device) and the rest. */
	Settings,
	/** Rank match (online, 1 v 1): the rank, the record and the search button. */
	RankTop,
	/** Online entry gate: verify relay connectivity before showing online setup. */
	OnlineConnecting,
	/** 合言葉マッチ: make a room or find one with the password. */
	OnlinePrivate,
	/** 戦績: this player's 1v1 and 8-player records (kept by the relay). */
	OnlineRecord,
	/** ランダムマッチ 1v1: the opponent found, their connection, and both players' answers. */
	DuelFound,
	/** ColourEdit: each character's custom colour presets (UChaosImpactColourEdit). */
	ColourEdit,
	/** Online: the public tournaments being recruited (pick one to enter; make one from the corner). */
	TourneyList,
	/** Online: a public tournament's set-up (its name, when it starts, how it runs). */
	TourneyCreate,
	/** Online: the line to the relay measured (round trips, how steady, how many lost). */
	LineCheck,
	/** VS: the local tournament's registration (people, their characters, how it runs). */
	TourneyEntry,
	/** Local tournament: the players of a match (or of the whole tournament) take a controller each. */
	TourneySeat,
	/** The dojo's lesson list (UChaosImpactDojoMenu). */
	DojoSelect,
	/** Online: the gallery of custom colours players post (UChaosImpactGallery). */
	Gallery,
	/** Online: the last 50 ランダムマッチ games of 1v1 or 8人, in detail (UChaosImpactRecordBoards). */
	OnlineHistory,
	/** Online: the ランキング of 1v1 or 8人 (UChaosImpactRecordBoards). */
	OnlineRanking,
	/** MyChara maker: making the ten MyChara (UChaosImpactMyCharaMaker). */
	MyCharaMaker,
	/** (2026-11-25) Mode select practice tile: Training or Dojo. */
	PracticeSelect,
	/** (2026-11-25) Mode select my-room tile: profile card, achievements, dex, mastery, colour edit, MyChara. */
	MyRoom,
	/** (2026-11-25) The collection board: achievements / dex / mastery / profile card tabs (UChaosImpactCollectionBoard). */
	Collection,
	/** (2026-11-26) An online room: the members' profile cards, one at a time (the pause menu, or P in the lobby). */
	MemberCards,
	/** (2026-11-26) マイルーム: the アドベンチャー's scenes to watch again (ChaosImpactMovies). */
	MovieRoom,
	/** (2026-12-01) VS: the saved replays and the last battle (play, save, delete). */
	ReplayList,
};

/** Which mode the player-count and controller-assignment screens are setting up. */
UENUM(BlueprintType)
enum class EChaosImpactPlayFlow : uint8
{
	Training,
	VersusLocal,
	VersusOnline,
	/** The removable RPG prototype's own title (RPGPrototype/RPGTitle): assignment leads back to it. */
	RPGAdventure
};

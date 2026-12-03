#include "ChaosImpactRecords.h"
#include "ChaosImpactMovies.h"
#include "ChaosImpactShop.h"
#include "ChaosImpactAchievementToast.h"

#include "ChaosImpact.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactDojo.h"
#include "ChaosImpactFusion.h"
#include "ChaosImpactMatchTypes.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactResults.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	const TCHAR* const RecordSlot = TEXT("CIRecords");
	TStrongObjectPtr<UChaosImpactRecordSave> GRecords;
	TArray<FName> GNewlyEarned;
	/** The ランダムマッチ 1v1 being played: both ratings before it (下剋上). */
	int32 GDuelOwnRate = 0;
	int32 GDuelOpponentRate = 0;
	/** 熟練度 levels gone up in the last match counted: (character, new level). */
	TArray<FIntPoint> GLevelUps;
	/** Coins earned since the last match was counted (the results show them). */
	int32 GCoinsGained = 0;
	void AddCoins(UChaosImpactRecordSave& R, const int32 Coins)
	{
		R.Coins += Coins;
		R.CoinsEarned += Coins;
		GCoinsGained += Coins;
	}
	bool GTestMode = false;

	/** Experience at which each level begins (Lv1 at 0). */
	constexpr int32 LevelXp[ChaosImpactRecords::MaxLevel] = {0, 50, 150, 300, 500, 800, 1200, 1700, 2400, 3300};

	/** 熟練度 counts: the 実績 written as "〇〇 Lv N". */
	int64 BestLevel(const UChaosImpactRecordSave& R)
	{
		int32 Best = 0;
		for (const FChaosImpactCharacterRecord& C : R.Characters)
		{
			Best = FMath::Max(Best, ChaosImpactRecords::GetLevel(C.Xp));
		}
		return Best;
	}

	int64 CharactersAtLevel(const UChaosImpactRecordSave& R, const int32 Level)
	{
		int64 Count = 0;
		for (int32 Index = 0; Index < ChaosImpactRecords::CharacterCount(); ++Index)
		{
			const FChaosImpactCharacterRecord* C = R.FindCharacter(Index);
			Count += C && ChaosImpactRecords::GetLevel(C->Xp) >= Level ? 1 : 0;
		}
		return Count;
	}

	/** Checks every 実績 and records the ones newly reached. */
	void Evaluate(UChaosImpactRecordSave& R)
	{
		for (const FChaosImpactAchievement& A : ChaosImpactRecords::GetAchievements())
		{
			if (R.HasAchievement(A.Id) || !A.Progress || A.Progress(R) < A.Goal)
			{
				continue;
			}
			FChaosImpactAchievementRecord Earned;
			Earned.Id = A.Id;
			Earned.At = FDateTime::Now();
			R.Achievements.Add(Earned);
			GNewlyEarned.AddUnique(A.Id);
			AddCoins(R, ChaosImpactShop::CoinsPerAchievement[FMath::Clamp(A.Tier, 0, 2)]);
			UE_LOG(LogChaosImpact, Log, TEXT("実績: %s (%s)"), *A.Title, *A.Id.ToString());
		}
	}

	FString Comma(const int64 Value)
	{
		return FText::AsNumber(Value).ToString();
	}
}

FChaosImpactCharacterRecord& UChaosImpactRecordSave::Character(const int32 Index)
{
	const int32 Safe = ChaosImpactRoster::ClampIndex(Index);
	if (Characters.Num() <= Safe)
	{
		Characters.SetNum(ChaosImpactRoster::Num());
	}
	return Characters[Safe];
}

FChaosImpactBallRecord& UChaosImpactRecordSave::Ball(const EChaosImpactBallType Type)
{
	const int32 Index = FMath::Clamp(static_cast<int32>(Type), 0, ChaosImpactBallTypes::Count - 1);
	if (Balls.Num() <= Index)
	{
		Balls.SetNum(ChaosImpactBallTypes::Count);
	}
	return Balls[Index];
}

int64 UChaosImpactRecordSave::CountFusionThrows() const
{
	int64 Count = 0;
	for (const FChaosImpactFusionRecord& F : Fusions)
	{
		Count += F.Thrown;
	}
	return Count;
}

const FChaosImpactBallRecord* UChaosImpactRecordSave::FindBall(const EChaosImpactBallType Type) const
{
	const int32 Index = static_cast<int32>(Type);
	return Balls.IsValidIndex(Index) ? &Balls[Index] : nullptr;
}

int32 UChaosImpactRecordSave::GetMostPlayed() const
{
	int32 Best = ChaosImpactRoster::SmileyIndex;
	int32 BestXp = -1;
	for (int32 Index = 0; Index < Characters.Num() && Index < ChaosImpactRecords::CharacterCount(); ++Index)
	{
		if (Characters[Index].Xp > BestXp)
		{
			BestXp = Characters[Index].Xp;
			Best = Index;
		}
	}
	return Best;
}

bool UChaosImpactRecordSave::HasAchievement(const FName Id) const
{
	return Achievements.ContainsByPredicate([Id](const FChaosImpactAchievementRecord& A) { return A.Id == Id; });
}

namespace ChaosImpactRecords
{
	UChaosImpactRecordSave& Get()
	{
		if (!GRecords.IsValid())
		{
			UChaosImpactRecordSave* Loaded = nullptr;
			if (!GTestMode && UGameplayStatics::DoesSaveGameExist(RecordSlot, 0))
			{
				Loaded = Cast<UChaosImpactRecordSave>(UGameplayStatics::LoadGameFromSlot(RecordSlot, 0));
			}
			if (!Loaded)
			{
				Loaded = Cast<UChaosImpactRecordSave>(UGameplayStatics::CreateSaveGameObject(UChaosImpactRecordSave::StaticClass()));
			}
			GRecords.Reset(Loaded);
			// (2026-12-01) どんぐりす came in at マイキャラ's place: a record kept before (as many as the roster then, 16) has
			// マイキャラ's at 15; it moves on to 16, and どんぐりす starts fresh.
			if (GRecords->RosterVersion < 2)
			{
				if (GRecords->Characters.Num() > ChaosImpactRoster::OldMyCharaIndex)
				{
					GRecords->Characters.Insert(FChaosImpactCharacterRecord(), ChaosImpactRoster::RisuIndex);
				}
				GRecords->RosterVersion = 2;
			}
			GRecords->Characters.SetNum(FMath::Max(GRecords->Characters.Num(), ChaosImpactRoster::Num()));
			GRecords->Balls.SetNum(FMath::Max(GRecords->Balls.Num(), ChaosImpactBallTypes::Count));
		}
		return *GRecords;
	}

	void Save()
	{
		// (Never from an automated test: a player's own records are theirs.)
		if (GRecords.IsValid() && !GTestMode && !GIsAutomationTesting)
		{
			UGameplayStatics::SaveGameToSlot(GRecords.Get(), RecordSlot, 0);
		}
	}

	bool IsCounting(const APlayerController* Player)
	{
		const UWorld* World = Player ? Player->GetWorld() : nullptr;
		if (ChaosImpactMovies::IsMovieWorld(World))
		{
			return false;
		}
		if (!World || !Player->IsLocalController() || AChaosImpactDojo::Find(World))
		{
			return false;
		}
		if (const AChaosImpactPlayerController* Own = Cast<AChaosImpactPlayerController>(Player); Own && Own->IsSoloMode())
		{
			return true;
		}
		const AChaosImpactGameState* Match = World->GetGameState<AChaosImpactGameState>();
		return Match && Match->bVersusMatch;
	}

	void NoteDay(UChaosImpactRecordSave& R);

	void NoteThrow(const AChaosImpactCharacter* Thrower, const EChaosImpactBallType Type)
	{
		const APlayerController* Player = Thrower ? Cast<APlayerController>(Thrower->GetController()) : nullptr;
		if (!Thrower || !Thrower->IsLocallyControlled() || !IsCounting(Player))
		{
			return;
		}
		UChaosImpactRecordSave& R = Get();
		++R.Throws;
		FChaosImpactBallRecord& Ball = R.Ball(Type);
		++Ball.Thrown;
		Ball.bUsed = true;
	}

	void NotePickup(const AChaosImpactCharacter* Who, const EChaosImpactBallType Type)
	{
		const APlayerController* Player = Who ? Cast<APlayerController>(Who->GetController()) : nullptr;
		if (!Who || !Who->IsLocallyControlled() || !IsCounting(Player))
		{
			return;
		}
		++Get().Ball(Type).Picked;
	}

	void NoteBallHit(const AChaosImpactCharacter* Thrower, const EChaosImpactBallType Type, const bool bKnockout)
	{
		const APlayerController* Player = Thrower ? Cast<APlayerController>(Thrower->GetController()) : nullptr;
		if (!Thrower || !Thrower->IsLocallyControlled() || !IsCounting(Player))
		{
			return;
		}
		FChaosImpactBallRecord& Ball = Get().Ball(Type);
		++Ball.Hits;
		Ball.Knockouts += bKnockout ? 1 : 0;
	}

	void NoteFusionThrow(const AChaosImpactCharacter* Thrower, const EChaosImpactBallType A, const EChaosImpactBallType B)
	{
		const APlayerController* Player = Thrower ? Cast<APlayerController>(Thrower->GetController()) : nullptr;
		const int32 Id = ChaosImpactFusion::GetFusionIndex(A, B);
		if (!Thrower || !Thrower->IsLocallyControlled() || !IsCounting(Player) || Id == INDEX_NONE)
		{
			return;
		}
		UChaosImpactRecordSave& R = Get();
		FChaosImpactFusionRecord* Found = R.Fusions.FindByPredicate([Id](const FChaosImpactFusionRecord& F) { return F.Id == Id; });
		if (!Found)
		{
			Found = &R.Fusions.AddDefaulted_GetRef();
			Found->Id = Id;
		}
		++Found->Thrown;
	}

	int32 CountFoundFusions()
	{
		int32 Count = 0;
		for (const FChaosImpactFusionRecord& F : Get().Fusions)
		{
			Count += F.Thrown > 0 ? 1 : 0;
		}
		return Count;
	}

	void NoteAdventureHit(const APlayerController* Player)
	{
		if (IsCounting(Player))
		{
			++Get().Hits;
		}
	}

	void NoteAdventureKnockout(const APlayerController* Player, const int32 Character)
	{
		if (!IsCounting(Player))
		{
			return;
		}
		UChaosImpactRecordSave& R = Get();
		++R.Hits;
		++R.Knockouts;
		++R.AdventureKnockouts;
		FChaosImpactCharacterRecord& C = R.Character(Character);
		++C.Knockouts;
		C.Xp += XpAdventureKnockout;
	}

	void NoteAdventureClear(const APlayerController* Player, const int32 Stage, const int32 Difficulty, const int32 Character)
	{
		if (!IsCounting(Player))
		{
			return;
		}
		UChaosImpactRecordSave& R = Get();
		++R.AdventureClears;
		FChaosImpactCharacterRecord& C = R.Character(Character);
		++C.Matches;
		const int32 LevelBefore = GetLevel(C.Xp);
		C.Xp += XpClear;
		if (GetLevel(C.Xp) > LevelBefore && !ChaosImpactRoster::IsMyChara(Character))
		{
			// (2026-11-26) Shown by STAGE CLEAR! too.
			GLevelUps.Add(FIntPoint(Character, GetLevel(C.Xp)));
		}
		C.bMet = true;
		if (Stage >= 1 && Stage <= 60)
		{
			const int64 Bit = static_cast<int64>(1) << (Stage - 1);
			AddCoins(R, ChaosImpactShop::CoinsPerStage + ((R.StagesCleared & Bit) == 0 ? ChaosImpactShop::CoinsFirstStage : 0));
			R.StagesCleared |= Bit;
		}
		if (Stage > 0 && Stage % 5 == 0)
		{
			R.WorldsCleared |= 1 << FMath::Clamp(Stage / 5 - 1, 0, 30);
		}
		if (Stage == 30 && Difficulty >= 3)
		{
			R.bClearedOnChaos = true;
		}
		NoteDay(R);
		Evaluate(R);
		Save();
	}

	void NoteRatedDuel(const int32 OwnRate, const int32 OpponentRate)
	{
		GDuelOwnRate = FMath::Max(0, OwnRate);
		GDuelOpponentRate = FMath::Max(0, OpponentRate);
	}

	void NoteAdventureLives(const int32 Lives)
	{
		UChaosImpactRecordSave& R = Get();
		if (Lives > R.MostLives)
		{
			R.MostLives = Lives;
			Evaluate(R);
		}
	}

	void NoteMovieSkipped(const UObject* WorldContext)
	{
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		if (!World || ChaosImpactMovies::IsMovieWorld(World))
		{
			return;
		}
		UChaosImpactRecordSave& R = Get();
		static const FName Dopagaki(TEXT("adv_skip"));
		const bool bHad = R.HasAchievement(Dopagaki);
		++R.MoviesSkipped;
		Evaluate(R);
		if (!bHad && R.HasAchievement(Dopagaki))
		{
			// (2026-11-26, the user: the moment it is skipped, top right.) Shown now, so not again at the stage's clear.
			GNewlyEarned.Remove(Dopagaki);
			ChaosImpactAchievementToast::Show(World, Dopagaki);
		}
		Save();
	}

	/** A day played on (counted once a day). */
	void NoteDay(UChaosImpactRecordSave& R)
	{
		const FDateTime Today = FDateTime::Now();
		const int32 Day = Today.GetYear() * 10000 + Today.GetMonth() * 100 + Today.GetDay();
		if (R.LastDayPlayed != Day)
		{
			R.LastDayPlayed = Day;
			++R.DaysPlayed;
		}
	}

	const TCHAR* GetModeName(const EMode Mode)
	{
		switch (Mode)
		{
		case EMode::Team: return TEXT("チーム戦");
		case EMode::Duel: return TEXT("1v1");
		case EMode::Crash: return TEXT("クラッシュボール");
		case EMode::Royale: return TEXT("バトルロイヤル");
		case EMode::Ruby: return TEXT("ルビーラッシュ");
		case EMode::Crown: return TEXT("クラウンキープ");
		case EMode::Zombie: return TEXT("ゾンビドッジ");
		case EMode::Bomb: return TEXT("爆弾ドッジ");
		default: return TEXT("個人戦");
		}
	}

	int32 CountCollectedIcons()
	{
		const UChaosImpactRecordSave& R = Get();
		int32 Count = 0;
		for (int32 Index = 0; Index < CharacterCount(); ++Index)
		{
			const FChaosImpactCharacterRecord* C = R.FindCharacter(Index);
			Count += C && (C->bMet || C->Matches > 0) ? 1 + GetBadge(GetLevel(C->Xp)) : 0;
		}
		for (const FChaosImpactBallRecord& B : R.Balls)
		{
			Count += B.bUsed ? 1 + (B.Thrown >= 500 ? 3 : B.Thrown >= 100 ? 2 : B.Thrown >= 10 ? 1 : 0) : 0;
		}
		for (const FChaosImpactFusionRecord& F : R.Fusions)
		{
			Count += F.Thrown > 0 ? 1 + (F.Thrown >= 100 ? 3 : F.Thrown >= 30 ? 2 : F.Thrown >= 10 ? 1 : 0) : 0;
		}
		return Count;
	}

	void NoteMatch(const FChaosImpactResultsData& Results, const double Key)
	{
		UChaosImpactRecordSave& R = Get();
		if (FMath::IsNearlyEqual(R.LastMatchKey, Key))
		{
			return;
		}
		bool bAnyone = false;
		const EMode Mode = Results.bBattleRoyale ? EMode::Royale : Results.bCrashBall ? EMode::Crash
			: Results.PartyRule == ChaosImpactMatch::PartyRuby ? EMode::Ruby : Results.PartyRule == ChaosImpactMatch::PartyCrown ? EMode::Crown
			: Results.PartyRule == ChaosImpactMatch::PartyZombie ? EMode::Zombie : Results.PartyRule == ChaosImpactMatch::PartyBomb ? EMode::Bomb
			: Results.bDuel ? EMode::Duel : Results.bTeams ? EMode::Team : EMode::Battle;
		// (The results show only this match's: anything earned before it, in アドベンチャー say, waits in マイルーム.)
		GNewlyEarned.Reset();
		GLevelUps.Reset();
		GCoinsGained = 0;
		for (const FChaosImpactResultEntry& Entry : Results.Entries)
		{
			if (Entry.LocalIndex == INDEX_NONE || Entry.bBot)
			{
				continue;
			}
			// 図鑑 (2026-11-25, the user: registered when this player uses it, not when it is met).
			R.Character(Entry.Character).bMet = true;
			bAnyone = true;
			const bool bWon = Entry.Rank == 1;
			++R.Matches;
			R.Wins += bWon ? 1 : 0;
			R.Hits += FMath::Max(0, Entry.Hits);
			R.Knockouts += FMath::Max(0, Entry.Knockouts);
			FChaosImpactCharacterRecord& C = R.Character(Entry.Character);
			++C.Matches;
			C.Wins += bWon ? 1 : 0;
			C.Knockouts += FMath::Max(0, Entry.Knockouts);
			AddCoins(R, ChaosImpactShop::CoinsPerMatch + (bWon ? ChaosImpactShop::CoinsPerWin : 0)
				+ ChaosImpactShop::CoinsPerKnockout * FMath::Clamp(Entry.Knockouts, 0, 10));
			R.Dodges += FMath::Max(0, Entry.Dodges);
			R.DriveHits += FMath::Max(0, Entry.DriveHits);
			R.BestKnockoutsInMatch = FMath::Max(R.BestKnockoutsInMatch, Entry.Knockouts);
			R.LongestHit = FMath::Max(R.LongestHit, Entry.LongestHit);
			R.WinStreak = bWon ? R.WinStreak + 1 : 0;
			R.BestWinStreak = FMath::Max(R.BestWinStreak, R.WinStreak);
			R.FlawlessWins += bWon && Entry.TimesHit == 0 ? 1 : 0;
			R.OnlineMatches += Results.bOnline ? 1 : 0;
			R.OnlineWins += Results.bOnline && bWon ? 1 : 0;
			R.MatchmadeMatches += Results.bMatchmade ? 1 : 0;
			// 下剋上: a rated 1v1 won against someone rated higher (both measured).
			R.GiantKills += bWon && Results.bMatchmade && Results.bDuel && GDuelOwnRate > 0 && GDuelOpponentRate > GDuelOwnRate ? 1 : 0;
			R.ModeMatches.SetNum(static_cast<int32>(EMode::Count));
			R.ModeWins.SetNum(static_cast<int32>(EMode::Count));
			++R.ModeMatches[static_cast<int32>(Mode)];
			R.ModeWins[static_cast<int32>(Mode)] += bWon ? 1 : 0;
			const int32 LevelBefore = GetLevel(C.Xp);
			C.Xp += XpMatch + XpKnockout * FMath::Max(0, Entry.Knockouts) + (bWon ? XpWin : 0);
			if (GetLevel(C.Xp) > LevelBefore && !ChaosImpactRoster::IsMyChara(Entry.Character))
			{
				GLevelUps.Add(FIntPoint(Entry.Character, GetLevel(C.Xp)));
			}
			UE_LOG(LogChaosImpact, Log, TEXT("Records: match with %s: rank %d, %d KO (Lv %d, %d xp)"),
				ChaosImpactRoster::Get(Entry.Character).Name, Entry.Rank, Entry.Knockouts, GetLevel(C.Xp), C.Xp);
		}
		if (!bAnyone)
		{
			return;
		}
		R.LastMatchKey = Key;
		if (Results.StageId >= 0 && Results.StageId < 32)
		{
			R.StagePlays.SetNum(FMath::Max(R.StagePlays.Num(), Results.StageId + 1));
			++R.StagePlays[Results.StageId];
		}
		NoteDay(R);
		Evaluate(R);
		Save();
	}

	int32 TakeCoinsGained()
	{
		const int32 Out = GCoinsGained;
		GCoinsGained = 0;
		return Out;
	}

	FString GetTitleText(const FName Id)
	{
		if (Id.IsNone())
		{
			return FString();
		}
		if (const FChaosImpactAchievement* A = FindAchievement(Id))
		{
			return A->Title;
		}
		const ChaosImpactShop::FItem* Item = ChaosImpactShop::FindItem(Id);
		return Item && Item->Kind == ChaosImpactShop::EKind::Title ? FString(Item->Title) : FString();
	}

	TArray<FIntPoint> TakeLevelUps()
	{
		TArray<FIntPoint> Out = MoveTemp(GLevelUps);
		GLevelUps.Reset();
		return Out;
	}

	const TArray<FChaosImpactAchievement>& GetAchievements()
	{
		static TArray<FChaosImpactAchievement> List;
		if (!List.IsEmpty())
		{
			return List;
		}
		const auto Add = [](const FString& Id, const FString& Title, const FString& Description, const int32 Tier, const FString& Group,
			const int64 Goal, TFunction<int64(const UChaosImpactRecordSave&)> Progress)
		{
			FChaosImpactAchievement A;
			A.Id = FName(*Id);
			A.Title = Title;
			A.Description = Description;
			A.Tier = Tier;
			A.Group = Group;
			A.Goal = Goal;
			A.Progress = MoveTemp(Progress);
			List.Add(MoveTemp(A));
		};
		// (2026-11-25, the user: more kinds, and names with more flair — 「○○なシマエナガ使い」, the top one カオスな.)
		// A tiered set: an id stem, a title per tier, a description pattern (%s: the goal), the goals, the group, the count.
		const auto Tiers = [&Add](const TCHAR* Stem, const TArray<FString>& Titles, const TCHAR* Pattern, const TArray<int64>& Goals,
			const TCHAR* Group, const TFunction<int64(const UChaosImpactRecordSave&)>& Progress)
		{
			for (int32 T = 0; T < Goals.Num(); ++T)
			{
				Add(FString::Printf(TEXT("%s_%d"), Stem, T), Titles[T], FString(Pattern).Replace(TEXT("%s"), *Comma(Goals[T])),
					Goals.Num() == 1 ? 1 : FMath::Clamp(T * 2 / FMath::Max(1, Goals.Num() - 1), 0, 2), Group, Goals[T], Progress);
			}
		};
		// 対戦
		Tiers(TEXT("match"), {TEXT("ドッジデビュー"), TEXT("コートの常連"), TEXT("避球に生きる者")}, TEXT("対戦で%s試合あそぶ"), {10, 100, 500},
			TEXT("対戦"), [](const UChaosImpactRecordSave& R) { return R.Matches; });
		Tiers(TEXT("win"), {TEXT("はじめての1位"), TEXT("勝ち癖"), TEXT("百戦錬磨")}, TEXT("対戦で%s回 1位になる"), {1, 10, 100},
			TEXT("対戦"), [](const UChaosImpactRecordSave& R) { return R.Wins; });
		Tiers(TEXT("ko"), {TEXT("ぶっとばし屋"), TEXT("ノックアウト職人"), TEXT("破壊神")}, TEXT("%s回 KOする"), {10, 100, 1000},
			TEXT("対戦"), [](const UChaosImpactRecordSave& R) { return R.Knockouts; });
		Tiers(TEXT("streak"), {TEXT("連勝街道"), TEXT("止まらない"), TEXT("伝説の連勝")}, TEXT("対戦で%s連勝する"), {3, 5, 10},
			TEXT("対戦"), [](const UChaosImpactRecordSave& R) { return static_cast<int64>(R.BestWinStreak); });
		Tiers(TEXT("online"), {TEXT("ネットの向こうへ"), TEXT("オンラインの住人"), TEXT("電脳の避球士")}, TEXT("オンラインで%s試合あそぶ"), {10, 100, 500},
			TEXT("対戦"), [](const UChaosImpactRecordSave& R) { return R.OnlineMatches; });
		Tiers(TEXT("online_win"), {TEXT("見知らぬ誰かに勝つ"), TEXT("ネットの強者"), TEXT("ネットの覇者")}, TEXT("オンラインで%s回 1位になる"), {1, 25, 100},
			TEXT("対戦"), [](const UChaosImpactRecordSave& R) { return R.OnlineWins; });
		Tiers(TEXT("matchmade"), {TEXT("運命のマッチング")}, TEXT("ランダムマッチ・ランクマッチで%s試合あそぶ"), {10},
			TEXT("対戦"), [](const UChaosImpactRecordSave& R) { return R.MatchmadeMatches; });
		// (2026-11-26, the user's.)
		Add(TEXT("giant_kill"), TEXT("下剋上"), TEXT("ランクマッチの1対1で、レートが上の相手に勝つ"), 1, TEXT("対戦"), 1,
			[](const UChaosImpactRecordSave& R) { return static_cast<int64>(R.GiantKills); });
		// ボール
		Tiers(TEXT("throw"), {TEXT("肩ならし"), TEXT("剛腕"), TEXT("豪速球マシーン")}, TEXT("ボールを%s回 投げる"), {100, 1000, 10000},
			TEXT("ボール"), [](const UChaosImpactRecordSave& R) { return R.Throws; });
		Tiers(TEXT("hit"), {TEXT("狙い撃ち"), TEXT("スナイパー"), TEXT("百発百中")}, TEXT("ボールを%s回 当てる"), {50, 500, 5000},
			TEXT("ボール"), [](const UChaosImpactRecordSave& R) { return R.Hits; });
		Tiers(TEXT("dodge"), {TEXT("ひらり"), TEXT("すり抜け名人"), TEXT("残像")}, TEXT("ダッシュでボールを%s回 すり抜ける"), {50, 500, 2000},
			TEXT("ボール"), [](const UChaosImpactRecordSave& R) { return R.Dodges; });
		Tiers(TEXT("drivehit"), {TEXT("ハンドルさばき"), TEXT("ドライブの魔術師")}, TEXT("ドライブボールを%s回 当てる"), {10, 100},
			TEXT("ボール"), [](const UChaosImpactRecordSave& R) { return R.DriveHits; });
		// ボール: each kind thrown 10 / 100 / 500 times — 「アツアツなファイア投げ」, the top one カオスな.
		const auto BallWords = [](const EChaosImpactBallType Type, const int32 Tier) -> const TCHAR*
		{
			if (Tier >= 2)
			{
				return TEXT("カオスな");
			}
			const bool bFirst = Tier == 0;
			switch (Type)
			{
			case EChaosImpactBallType::Fire: return bFirst ? TEXT("ぽかぽかな") : TEXT("アツアツな");
			case EChaosImpactBallType::Ice: return bFirst ? TEXT("ひんやりな") : TEXT("キンキンな");
			case EChaosImpactBallType::Thunder: return bFirst ? TEXT("ピリピリな") : TEXT("ビリビリな");
			case EChaosImpactBallType::Black: return bFirst ? TEXT("ふしぎな") : TEXT("底なしな");
			case EChaosImpactBallType::Wind: return bFirst ? TEXT("そよ風な") : TEXT("嵐のような");
			case EChaosImpactBallType::Smoke: return bFirst ? TEXT("もくもくな") : TEXT("神出鬼没な");
			case EChaosImpactBallType::Beam: return bFirst ? TEXT("まっすぐな") : TEXT("ギラギラな");
			case EChaosImpactBallType::Snow: return bFirst ? TEXT("ころころな") : TEXT("ゴロゴロな");
			case EChaosImpactBallType::Nova: return bFirst ? TEXT("キラキラな") : TEXT("超新星な");
			case EChaosImpactBallType::Simae: return bFirst ? TEXT("もふもふな") : TEXT("大群な");
			case EChaosImpactBallType::Drive: return bFirst ? TEXT("器用な") : TEXT("自由自在な");
			case EChaosImpactBallType::Prison: return bFirst ? TEXT("きっちりな") : TEXT("厳重な");
			case EChaosImpactBallType::Hook: return bFirst ? TEXT("ちゃっかりな") : TEXT("一本釣りな");
			case EChaosImpactBallType::Anchor: return bFirst ? TEXT("身軽な") : TEXT("神速な");
			case EChaosImpactBallType::Swap: return bFirst ? TEXT("気まぐれな") : TEXT("トリッキーな");
			case EChaosImpactBallType::Barrier: return bFirst ? TEXT("しっかりな") : TEXT("鉄壁な");
			case EChaosImpactBallType::Mine: return bFirst ? TEXT("いじわるな") : TEXT("策士な");
			case EChaosImpactBallType::Heal: return bFirst ? TEXT("ほっこりな") : TEXT("天使な");
			default: return bFirst ? TEXT("素朴な") : TEXT("王道な");
			}
		};
		const int64 BallGoals[3] = {10, 100, 500};
		for (const EChaosImpactBallType Type : GetDexBalls())
		{
			const FString Name = ChaosImpactBallTypes::GetDisplayName(Type);
			// (2026-11-26, the user: 〇〇使い, not 投げ. The シマエナガ ball goes by シマエナガボール, apart from the character's.)
			const FString User = Type == EChaosImpactBallType::Simae ? FString(TEXT("シマエナガボール")) : Name;
			for (int32 T = 0; T < 3; ++T)
			{
				Add(FString::Printf(TEXT("ball_%s_%d"), ChaosImpactBallTypes::GetInternalName(Type), T),
					FString::Printf(TEXT("%s%s使い"), BallWords(Type, T), *User),
					FString::Printf(TEXT("%sボールを%s回 投げる"), *Name, *Comma(BallGoals[T])), T, TEXT("ボール"), BallGoals[T],
					[Type](const UChaosImpactRecordSave& R) { const FChaosImpactBallRecord* B = R.FindBall(Type); return B ? static_cast<int64>(B->Thrown) : 0; });
			}
		}
		Tiers(TEXT("fusion_throw"), {TEXT("くっつけたがり"), TEXT("合体職人"), TEXT("フュージョンの申し子")}, TEXT("合体ボールを%s回 投げる"), {10, 100, 1000},
			TEXT("ボール"), [](const UChaosImpactRecordSave& R) { return R.CountFusionThrows(); });
		// キャラ: each one used 5 / 50 / 100 times (the user's numbers) — 「もふもふなシマエナガ使い」, 100 times カオスな.
		static const TCHAR* const CharacterWords[][2] = {
			{TEXT("にこにこな"), TEXT("満面の笑みな")},        // スマイリー
			{TEXT("もふもふな"), TEXT("まんまるな")},          // シマエナガ
			{TEXT("いたずらな"), TEXT("幻想的な")},            // ドッジ妖精
			{TEXT("のびのびな"), TEXT("大樹のような")},        // ウッドウーマン
			{TEXT("コツコツな"), TEXT("働き者な")},            // アントキッズ
			{TEXT("とれたてな"), TEXT("大トロな")},            // マグロ
			{TEXT("勇敢な"), TEXT("伝説の")},                  // ヒーロー
			{TEXT("ポンコツな"), TEXT("最新鋭な")},            // Robo
			{TEXT("なぜなぜな"), TEXT("哲学的な")},            // しんきんぐ
			{TEXT("さかさまな"), TEXT("激情な")},              // サカサ・ニコラ
			{TEXT("あったかな"), TEXT("ヴィンテージな")},      // マグ・カープ
			{TEXT("未完成な"), TEXT("完全体な")},              // セル
			{TEXT("敬虔な"), TEXT("神秘的な")},                // 虚瞳救世衆
			{TEXT("こんがりな"), TEXT("ゴールデンな")},        // バードストライカー
			{TEXT("清らかな"), TEXT("元首級な")},              // 元ドッチ・ボール大統領
		};
		const int64 UseGoals[3] = {5, 50, 100};
		for (int32 Index = 0; Index < ChaosImpactRecords::CharacterCount(); ++Index)
		{
			const FString Name = ChaosImpactRoster::Get(Index).Name;
			for (int32 T = 0; T < 3; ++T)
			{
				const TCHAR* Word = T >= 2 ? TEXT("カオスな") : Index < UE_ARRAY_COUNT(CharacterWords) ? CharacterWords[Index][T] : T == 0 ? TEXT("見習いな") : TEXT("熟練の");
				Add(FString::Printf(TEXT("char_%d_%d"), Index, T), FString::Printf(TEXT("%s%s使い"), Word, *Name),
					FString::Printf(TEXT("%sを%s回 使う"), *Name, *Comma(UseGoals[T])), T, TEXT("キャラ"), UseGoals[T],
					[Index](const UChaosImpactRecordSave& R) { const FChaosImpactCharacterRecord* C = R.FindCharacter(Index); return C ? static_cast<int64>(C->Matches) : 0; });
			}
			// And won with: 10 times.
			Add(FString::Printf(TEXT("charwin_%d"), Index), FString::Printf(TEXT("%sと勝利の舞"), *Name),
				FString::Printf(TEXT("%sで10回 1位になる"), *Name), 1, TEXT("キャラ"), 10,
				[Index](const UChaosImpactRecordSave& R) { const FChaosImpactCharacterRecord* C = R.FindCharacter(Index); return C ? static_cast<int64>(C->Wins) : 0; });
		}
		Add(TEXT("char_all"), TEXT("みんな友達"), TEXT("すべてのキャラで対戦する"), 1, TEXT("キャラ"), ChaosImpactRecords::CharacterCount(),
			[](const UChaosImpactRecordSave& R)
			{
				int64 Count = 0;
				for (int32 Index = 0; Index < ChaosImpactRecords::CharacterCount(); ++Index)
				{
					const FChaosImpactCharacterRecord* C = R.FindCharacter(Index);
					Count += C && C->Matches > 0 ? 1 : 0;
				}
				return Count;
			});
		// モード: each kind of match played once, won once, won ten times.
		static const TCHAR* const ModeTitles[][3] = {
			{TEXT("乱戦デビュー"), TEXT("乱戦を制す"), TEXT("乱戦の王")},
			{TEXT("チームの一員"), TEXT("チームの勝利"), TEXT("最強チームの柱")},
			{TEXT("タイマン上等"), TEXT("タイマン勝利"), TEXT("タイマン番長")},
			{TEXT("巨大ボールに挑む者"), TEXT("ゴールを決めろ"), TEXT("クラッシュキング")},
			{TEXT("戦場に降り立つ"), TEXT("最後の1人"), TEXT("ロイヤルチャンピオン")},
			{TEXT("ルビーハンター"), TEXT("ルビー長者"), TEXT("ルビーの大富豪")},
			{TEXT("王冠を追う者"), TEXT("戴冠"), TEXT("永遠の王")},
			{TEXT("ゾンビの夜"), TEXT("生き延びた者"), TEXT("ゾンビハンター")},
			{TEXT("導火線に火"), TEXT("爆心地の生還者"), TEXT("ボマーマスター")},
		};
		for (int32 ModeIndex = 0; ModeIndex < static_cast<int32>(EMode::Count); ++ModeIndex)
		{
			const FString ModeName = GetModeName(static_cast<EMode>(ModeIndex));
			const auto Matches = [ModeIndex](const UChaosImpactRecordSave& R) { return R.ModeMatches.IsValidIndex(ModeIndex) ? static_cast<int64>(R.ModeMatches[ModeIndex]) : 0; };
			const auto Wins = [ModeIndex](const UChaosImpactRecordSave& R) { return R.ModeWins.IsValidIndex(ModeIndex) ? static_cast<int64>(R.ModeWins[ModeIndex]) : 0; };
			Add(FString::Printf(TEXT("mode_%d_play"), ModeIndex), ModeTitles[ModeIndex][0], FString::Printf(TEXT("%sを1回あそぶ"), *ModeName), 0, TEXT("モード"), 1, Matches);
			Add(FString::Printf(TEXT("mode_%d_win"), ModeIndex), ModeTitles[ModeIndex][1], FString::Printf(TEXT("%sで1位になる"), *ModeName), 1, TEXT("モード"), 1, Wins);
			Add(FString::Printf(TEXT("mode_%d_win10"), ModeIndex), ModeTitles[ModeIndex][2], FString::Printf(TEXT("%sで10回 1位になる"), *ModeName), 2, TEXT("モード"), 10, Wins);
		}
		Add(TEXT("mode_all"), TEXT("なんでも屋"), TEXT("すべてのモードであそぶ"), 2, TEXT("モード"), static_cast<int64>(EMode::Count),
			[](const UChaosImpactRecordSave& R)
			{
				int64 Count = 0;
				for (const int32 Played : R.ModeMatches)
				{
					Count += Played > 0 ? 1 : 0;
				}
				return Count;
			});
		// チャレンジ: one match's best. (2026-11-26, the user: no distance — a player cannot tell it — and no days played.)
		Tiers(TEXT("flawless"), {TEXT("無傷の勝利"), TEXT("アンタッチャブル")}, TEXT("1回も当たらずに%s回 1位になる"), {1, 10},
			TEXT("チャレンジ"), [](const UChaosImpactRecordSave& R) { return static_cast<int64>(R.FlawlessWins); });
		Tiers(TEXT("bigko"), {TEXT("大暴れ"), TEXT("一人無双")}, TEXT("1試合で%s回 KOする"), {5, 10},
			TEXT("チャレンジ"), [](const UChaosImpactRecordSave& R) { return static_cast<int64>(R.BestKnockoutsInMatch); });
		// アドベンチャー: each world by its own name; its last, the clear: カオススマッチャー (the user's).
		static const TCHAR* const WorldTitles[6] = {TEXT("ネオン街の反逆者"), TEXT("星降る夜の踊り子"), TEXT("雲海を越えし者"), TEXT("雪原の旅人"),
			TEXT("湯けむりの勇者"), TEXT("カオススマッチャー")};
		for (int32 World = 1; World <= 6; ++World)
		{
			Add(FString::Printf(TEXT("adv_world%d"), World), WorldTitles[World - 1],
				World == 6 ? FString(TEXT("アドベンチャーをクリアする")) : FString::Printf(TEXT("アドベンチャーのワールド%dをクリアする"), World),
				World >= 6 ? 2 : World >= 3 ? 1 : 0, TEXT("アドベンチャー"), 1,
				[World](const UChaosImpactRecordSave& R) { return static_cast<int64>((R.WorldsCleared >> (World - 1)) & 1); });
		}
		Add(TEXT("adv_chaos"), TEXT("真・カオススマッチャー"), TEXT("難易度カオスでアドベンチャーをクリアする"), 2, TEXT("アドベンチャー"), 1,
			[](const UChaosImpactRecordSave& R) { return static_cast<int64>(R.bClearedOnChaos ? 1 : 0); });
		Add(TEXT("adv_lives99"), TEXT("不死身の99"), TEXT("アドベンチャーで残機を99にする"), 2, TEXT("アドベンチャー"), 99,
			[](const UChaosImpactRecordSave& R) { return static_cast<int64>(R.MostLives); });
		// (2026-11-26, the user's hidden one.)
		Add(TEXT("adv_skip"), TEXT("ドパガキ"), TEXT("アドベンチャーのムービーをスキップする"), 0, TEXT("アドベンチャー"), 1,
			[](const UChaosImpactRecordSave& R) { return static_cast<int64>(R.MoviesSkipped > 0 ? 1 : 0); });
		List.Last().bHidden = true;
		Tiers(TEXT("adv_ko"), {TEXT("雑魚散らし"), TEXT("合衆国の掃除屋"), TEXT("一騎当千")}, TEXT("アドベンチャーで敵を%s体 倒す"), {50, 500, 2000},
			TEXT("アドベンチャー"), [](const UChaosImpactRecordSave& R) { return R.AdventureKnockouts; });
		Tiers(TEXT("adv_clear"), {TEXT("ステージ荒らし"), TEXT("冒険の常連")}, TEXT("アドベンチャーのステージを%s回 クリアする"), {30, 100},
			TEXT("アドベンチャー"), [](const UChaosImpactRecordSave& R) { return R.AdventureClears; });
		// 図鑑
		Add(TEXT("dex_chars"), TEXT("顔が広い"), TEXT("キャラ図鑑をすべて埋める"), 2, TEXT("図鑑"), ChaosImpactRecords::CharacterCount(),
			[](const UChaosImpactRecordSave&) { return static_cast<int64>(CountMetCharacters()); });
		Add(TEXT("dex_balls"), TEXT("ボールソムリエ"), TEXT("ボール図鑑をすべて埋める"), 2, TEXT("図鑑"), GetDexBalls().Num(),
			[](const UChaosImpactRecordSave&) { return static_cast<int64>(CountUsedBalls()); });
		Tiers(TEXT("dex_fusion"), {TEXT("合体ビギナー"), TEXT("合体マニア"), TEXT("合体博士")}, TEXT("合体ボールを%s種類 投げる"),
			{10, 50, static_cast<int64>(ChaosImpactFusion::GetFusionCount())}, TEXT("図鑑"), [](const UChaosImpactRecordSave&) { return static_cast<int64>(CountFoundFusions()); });
		Tiers(TEXT("icons"), {TEXT("アイコン好き"), TEXT("アイコンコレクター"), TEXT("アイコン博物館")}, TEXT("アイコンを%s個 集める"), {20, 100, 300},
			TEXT("図鑑"), [](const UChaosImpactRecordSave&) { return static_cast<int64>(CountCollectedIcons()); });
		// 熟練度
		Add(TEXT("mastery_5"), TEXT("相棒"), TEXT("どれかのキャラの熟練度をLv5にする"), 0, TEXT("熟練度"), 5, &BestLevel);
		Add(TEXT("mastery_10"), TEXT("極めし者"), TEXT("どれかのキャラの熟練度をLv10にする"), 2, TEXT("熟練度"), 10, &BestLevel);
		Add(TEXT("mastery_all3"), TEXT("オールラウンダー"), TEXT("すべてのキャラの熟練度をLv3にする"), 1, TEXT("熟練度"), ChaosImpactRecords::CharacterCount(),
			[](const UChaosImpactRecordSave& R) { return CharactersAtLevel(R, 3); });
		Add(TEXT("mastery_all5"), TEXT("みんなの師匠"), TEXT("すべてのキャラの熟練度をLv5にする"), 2, TEXT("熟練度"), ChaosImpactRecords::CharacterCount(),
			[](const UChaosImpactRecordSave& R) { return CharactersAtLevel(R, 5); });
		Add(TEXT("mastery_10x3"), TEXT("三刀流"), TEXT("3人のキャラの熟練度をLv10にする"), 2, TEXT("熟練度"), 3,
			[](const UChaosImpactRecordSave& R) { return CharactersAtLevel(R, 10); });
		// (2026-11-26, the user) Every character at Lv10.
		Add(TEXT("mastery_all10"), TEXT("全てを極めし者"), TEXT("すべてのキャラの熟練度をLv10にする"), 2, TEXT("熟練度"), ChaosImpactRecords::CharacterCount(),
			[](const UChaosImpactRecordSave& R) { return CharactersAtLevel(R, 10); });
		// 実績そのもの (counted without themselves).
		Tiers(TEXT("ach"), {TEXT("実績あつめ"), TEXT("実績ハンター"), TEXT("実績の鬼")}, TEXT("実績を%s個 達成する"), {10, 50, 150},
			TEXT("チャレンジ"), [](const UChaosImpactRecordSave& R) { return static_cast<int64>(R.Achievements.Num()); });
		return List;
	}

	const FChaosImpactAchievement* FindAchievement(const FName Id)
	{
		return GetAchievements().FindByPredicate([Id](const FChaosImpactAchievement& A) { return A.Id == Id; });
	}

	TArray<FName> TakeNewlyEarned()
	{
		TArray<FName> Out = MoveTemp(GNewlyEarned);
		GNewlyEarned.Reset();
		return Out;
	}

	int32 CountUnseen()
	{
		int32 Count = 0;
		for (const FChaosImpactAchievementRecord& A : Get().Achievements)
		{
			Count += A.bSeen ? 0 : 1;
		}
		return Count;
	}

	void MarkAllSeen()
	{
		bool bChanged = false;
		for (FChaosImpactAchievementRecord& A : Get().Achievements)
		{
			bChanged |= !A.bSeen;
			A.bSeen = true;
		}
		if (bChanged)
		{
			Save();
		}
	}

	int32 GetLevel(const int32 Xp)
	{
		int32 Level = 1;
		for (int32 Index = 1; Index < MaxLevel; ++Index)
		{
			Level = Xp >= LevelXp[Index] ? Index + 1 : Level;
		}
		return Level;
	}

	float GetLevelProgress(const int32 Xp)
	{
		const int32 Level = GetLevel(Xp);
		if (Level >= MaxLevel)
		{
			return 1.0f;
		}
		const int32 From = LevelXp[Level - 1];
		const int32 To = LevelXp[Level];
		return FMath::Clamp(static_cast<float>(Xp - From) / FMath::Max(1, To - From), 0.0f, 1.0f);
	}

	int32 GetBadge(const int32 Level)
	{
		return Level >= 10 ? 4 : Level >= 7 ? 3 : Level >= 5 ? 2 : Level >= 3 ? 1 : 0;
	}

	int32 GetCharacterLevel(const int32 Character)
	{
		const FChaosImpactCharacterRecord* C = Get().FindCharacter(Character);
		return C ? GetLevel(C->Xp) : 1;
	}

	const TCHAR* GetBadgeName(const int32 Badge)
	{
		switch (Badge)
		{
		case 1: return TEXT("ブロンズ");
		case 2: return TEXT("シルバー");
		case 3: return TEXT("ゴールド");
		case 4: return TEXT("カオス");
		default: return TEXT("");
		}
	}

	FLinearColor GetBadgeColor(const int32 Badge)
	{
		switch (Badge)
		{
		case 1: return FLinearColor(0.85f, 0.5f, 0.28f, 1.0f);
		case 2: return FLinearColor(0.78f, 0.84f, 0.92f, 1.0f);
		case 3: return FLinearColor(1.0f, 0.78f, 0.2f, 1.0f);
		case 4: return FLinearColor(0.95f, 0.3f, 0.9f, 1.0f);
		default: return FLinearColor(0.4f, 0.45f, 0.55f, 1.0f);
		}
	}

	int32 CountMetCharacters()
	{
		int32 Count = 0;
		for (int32 Index = 0; Index < ChaosImpactRecords::CharacterCount(); ++Index)
		{
			const FChaosImpactCharacterRecord* C = Get().FindCharacter(Index);
			Count += C && C->bMet ? 1 : 0;
		}
		return Count;
	}

	int32 CountUsedBalls()
	{
		int32 Count = 0;
		for (const EChaosImpactBallType Type : GetDexBalls())
		{
			const FChaosImpactBallRecord* B = Get().FindBall(Type);
			Count += B && B->bUsed ? 1 : 0;
		}
		return Count;
	}

	TArray<EChaosImpactBallType> GetDexBalls()
	{
		TArray<EChaosImpactBallType> Out;
		for (int32 Kind = 0; Kind < ChaosImpactBallTypes::Count; ++Kind)
		{
			Out.Add(static_cast<EChaosImpactBallType>(Kind));
		}
		return Out;
	}

	void ResetForTests()
	{
		GTestMode = true;
		GRecords.Reset();
		GNewlyEarned.Reset();
		Get();
	}
}

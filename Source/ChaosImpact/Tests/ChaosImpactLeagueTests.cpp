#include "ChaosImpact.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactTournament.h"
#include "ChaosImpactTournamentWidget.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "UObject/UObjectIterator.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	TArray<FChaosImpactTournamentEntrant> LgEntrants(const int32 Count)
	{
		TArray<FChaosImpactTournamentEntrant> Entrants;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FChaosImpactTournamentEntrant Entrant;
			Entrant.Name = FString::Printf(TEXT("E%d"), Index + 1);
			Entrant.bCPU = true;
			Entrants.Add(Entrant);
		}
		return Entrants;
	}

	FChaosImpactTournamentSettings LgSettings()
	{
		FChaosImpactTournamentSettings Settings;
		Settings.bLeague = true;
		return Settings;
	}

	/** A match decided as the game mode would (rounds won A-B). */
	void LgDecide(FChaosImpactTournamentState& State, const int32 Index, const int32 WinsA, const int32 WinsB, double& Now)
	{
		FChaosImpactTournamentMatch& Match = State.Matches[Index];
		Match.Wins[0] = WinsA;
		Match.Wins[1] = WinsB;
		Match.Winner = WinsA > WinsB ? 0 : 1;
		ChaosImpactTournament::Advance(State, Index, Now += 1.0);
	}

	UWorld* LgWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if ((Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE) && Context.World())
			{
				return Context.World();
			}
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactLeagueScheduleTest, "ChaosImpact.Tournament.League",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactLeagueScheduleTest::RunTest(const FString&)
{
	// Every number from 2 to 8: everyone meets everyone exactly once, nobody twice in a 節, 節 = N-1 (N even) or N (odd).
	for (int32 Count = 2; Count <= ChaosImpactTournament::LeagueMaxEntrants; ++Count)
	{
		FChaosImpactTournamentState State = ChaosImpactTournament::Build(LgEntrants(Count), LgSettings(), TEXT("League"));
		TestEqual(FString::Printf(TEXT("%d: matches"), Count), State.Matches.Num(), Count * (Count - 1) / 2);
		TestEqual(FString::Printf(TEXT("%d: 節"), Count), State.Rounds, Count % 2 == 0 ? Count - 1 : Count);
		TSet<int32> Pairs;
		bool bOnceEach = true;
		bool bOncePerRound = true;
		bool bIndexes = true;
		for (int32 Round = 1; Round <= State.Rounds; ++Round)
		{
			TSet<int32> Busy;
			int32 InRound = 0;
			for (int32 Index = 0; Index < State.Matches.Num(); ++Index)
			{
				const FChaosImpactTournamentMatch& Match = State.Matches[Index];
				if (Match.Round != Round)
				{
					continue;
				}
				bIndexes &= State.MatchIndex(Round, Match.Slot) == Index;
				++InRound;
				const int32 A = FMath::Min(Match.Entrants[0], Match.Entrants[1]);
				const int32 B = FMath::Max(Match.Entrants[0], Match.Entrants[1]);
				bOnceEach &= A >= 0 && A != B && !Pairs.Contains(A * 100 + B);
				Pairs.Add(A * 100 + B);
				bOncePerRound &= !Busy.Contains(A) && !Busy.Contains(B);
				Busy.Add(A);
				Busy.Add(B);
			}
			TestEqual(FString::Printf(TEXT("%d: matches in 節 %d"), Count, Round), InRound, State.MatchesInRound(Round));
		}
		TestTrue(FString::Printf(TEXT("%d: every pair once"), Count), bOnceEach && Pairs.Num() == Count * (Count - 1) / 2);
		TestTrue(FString::Printf(TEXT("%d: nobody twice in a 節"), Count), bOncePerRound);
		TestTrue(FString::Printf(TEXT("%d: match indexes by 節 and slot"), Count), bIndexes);
		// Played through at random: finished, everyone placed, the champion first.
		FRandomStream Random(Count * 7);
		double Now = 0.0;
		for (int32 Index = 0; Index < State.Matches.Num(); ++Index)
		{
			const bool bA = Random.FRand() < 0.5f;
			LgDecide(State, Index, bA ? 2 : Random.RandRange(0, 1), bA ? Random.RandRange(0, 1) : 2, Now);
		}
		TestTrue(FString::Printf(TEXT("%d: finished"), Count), State.bFinished);
		bool bPlaced = true;
		for (const FChaosImpactTournamentEntrant& Entrant : State.Entrants) { bPlaced &= Entrant.Place >= 1 && Entrant.Place <= Count; }
		TestTrue(FString::Printf(TEXT("%d: everyone placed"), Count), bPlaced);
		TestTrue(FString::Printf(TEXT("%d: champion first"), Count), State.Entrants.IsValidIndex(State.Champion) && State.Entrants[State.Champion].Place == 1);
	}
	// The order: wins, then rounds won minus lost, then the match between two.
	{
		FChaosImpactTournamentState State = ChaosImpactTournament::Build(LgEntrants(4), LgSettings(), TEXT("Order"));
		double Now = 0.0;
		const auto Play = [&](const int32 A, const int32 B, const int32 WinsA, const int32 WinsB)
		{
			const int32 Index = State.FindLeagueMatch(A, B);
			const bool bAFirst = State.Matches[Index].Entrants[0] == A;
			LgDecide(State, Index, bAFirst ? WinsA : WinsB, bAFirst ? WinsB : WinsA, Now);
		};
		// E1 beats everyone 2-0. E2, E3 and E4 one win each against each other: E2 beat E3 2-1, E3 beat E4 2-0, E4 beat E2 2-1.
		Play(0, 1, 2, 0); Play(0, 2, 2, 0); Play(0, 3, 2, 0);
		Play(1, 2, 2, 1); Play(2, 3, 2, 0); Play(3, 1, 2, 1);
		const TArray<FChaosImpactLeagueRow> Table = ChaosImpactTournament::GetLeagueStandings(State);
		TestEqual(TEXT("E1 top on wins"), Table[0].Entrant, 0);
		// Rounds: E2 +2-? E2: vs E1 0-2, vs E3 2-1, vs E4 1-2 = 3-5 (-2). E3: 0-2, 1-2, 2-0 = 3-4 (-1). E4: 0-2, 0-2, 2-1 = 2-5 (-3).
		TestEqual(TEXT("then on the rounds: E3 2nd"), Table[1].Entrant, 2);
		TestEqual(TEXT("E2 3rd"), Table[2].Entrant, 1);
		TestEqual(TEXT("E4 4th"), Table[3].Entrant, 3);
		TestEqual(TEXT("places 1 to 4"), Table[3].Place, 4);
		TestTrue(TEXT("finished"), State.bFinished);
	}
	// Two level on everything: the match between them.
	{
		FChaosImpactTournamentState State = ChaosImpactTournament::Build(LgEntrants(3), LgSettings(), TEXT("Head to head"));
		double Now = 0.0;
		const auto Play = [&](const int32 A, const int32 B, const int32 WinsA, const int32 WinsB)
		{
			const int32 Index = State.FindLeagueMatch(A, B);
			const bool bAFirst = State.Matches[Index].Entrants[0] == A;
			LgDecide(State, Index, bAFirst ? WinsA : WinsB, bAFirst ? WinsB : WinsA, Now);
		};
		// Each wins once 2-1: all level (three-way): one place shared.
		Play(0, 1, 2, 1); Play(1, 2, 2, 1); Play(2, 0, 2, 1);
		const TArray<FChaosImpactLeagueRow> Table = ChaosImpactTournament::GetLeagueStandings(State);
		TestTrue(TEXT("three level: all first"), Table[0].Place == 1 && Table[1].Place == 1 && Table[2].Place == 1);
	}
	{
		FChaosImpactTournamentState State = ChaosImpactTournament::Build(LgEntrants(4), LgSettings(), TEXT("Two level"));
		double Now = 0.0;
		const auto Play = [&](const int32 A, const int32 B, const int32 WinsA, const int32 WinsB)
		{
			const int32 Index = State.FindLeagueMatch(A, B);
			const bool bAFirst = State.Matches[Index].Entrants[0] == A;
			LgDecide(State, Index, bAFirst ? WinsA : WinsB, bAFirst ? WinsB : WinsA, Now);
		};
		// E1 and E2 both 2 wins with the same rounds (5-2); E2 beat E1: E2 above.
		Play(1, 0, 2, 1); Play(0, 2, 2, 0); Play(0, 3, 2, 1); Play(1, 2, 2, 0); Play(3, 1, 2, 1); Play(2, 3, 2, 0);
		const TArray<FChaosImpactLeagueRow> Table = ChaosImpactTournament::GetLeagueStandings(State);
		AddInfo(FString::Printf(TEXT("Two level: %d(%d %d-%d) %d(%d %d-%d)"), Table[0].Entrant, Table[0].Wins, Table[0].RoundsFor, Table[0].RoundsAgainst,
			Table[1].Entrant, Table[1].Wins, Table[1].RoundsFor, Table[1].RoundsAgainst));
		TestEqual(TEXT("two level: the one who won between them first"), Table[0].Entrant, 1);
		TestEqual(TEXT("...the other second"), Table[1].Place, 2);
	}
	// The names.
	{
		const FChaosImpactTournamentState State = ChaosImpactTournament::Build(LgEntrants(6), LgSettings(), TEXT("Names"));
		TestEqual(TEXT("第1節"), State.GetRoundName(1), FString(TEXT("第1節")));
		TestEqual(TEXT("最終節"), State.GetRoundName(State.Rounds), FString(TEXT("最終節")));
	}
	return true;
}

/**
 * A whole リーグ戦 in a room (the host with -CIAutoVersus=0:<cpus>:<delay>:leagueall): it starts, the table is shown,
 * the 節 go by, it ends with everyone placed and every pair met once. Pictures on the way (Saved/LeagueQA).
 */
class FLeagueRunCommand : public IAutomationLatentCommand
{
public:
	explicit FLeagueRunCommand(FAutomationTestBase* InTest) : Test(InTest) {}

	virtual bool Update() override
	{
		UWorld* World = LgWorld();
		const AChaosImpactGameState* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
		const double Now = FPlatformTime::Seconds();
		if (Now - StartedAt > 900.0)
		{
			Test->AddError(FString::Printf(TEXT("Stuck at step %d"), Step));
			return true;
		}
		if (!Match || Now < WaitUntil)
		{
			return false;
		}
		const FChaosImpactTournamentState& League = Match->Tournament;
		const auto Shot = [](const TCHAR* Name)
		{
			FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("LeagueQA"), Name), true, false);
		};
		const auto OpenTable = []()
		{
			for (TObjectIterator<UChaosImpactTournamentWidget> It; It; ++It)
			{
				if (It->GetWorld() && !It->HasAnyFlags(RF_ClassDefaultObject))
				{
					It->OpenPanel(UChaosImpactTournamentWidget::EPanel::Bracket);
				}
			}
		};
		switch (Step)
		{
		case 0:
			if (!Match->IsTournament())
			{
				return false;
			}
			Test->TestTrue(TEXT("It is a league"), League.IsLeague());
			UE_LOG(LogChaosImpact, Log, TEXT("League run: %d entrants, %d 節, %d matches"), League.Entrants.Num(), League.Rounds, League.Matches.Num());
			WaitUntil = Now + 2.5;
			Step = 1;
			return false;
		case 1:
			Shot(TEXT("League_Start.png"));
			Step = 2;
			return false;
		case 2:
			// Into the 2nd 節: the table with results.
			if (League.Round < 2 && !League.bFinished)
			{
				return false;
			}
			OpenTable();
			WaitUntil = Now + 1.5;
			Step = 3;
			return false;
		case 3:
			Shot(TEXT("League_Round2.png"));
			Step = 4;
			return false;
		case 4:
			if (League.Round < League.Rounds && !League.bFinished)
			{
				return false;
			}
			OpenTable();
			WaitUntil = Now + 1.5;
			Step = 5;
			return false;
		case 5:
			Shot(TEXT("League_LastRound.png"));
			Step = 6;
			return false;
		case 6:
			if (!League.bFinished)
			{
				return false;
			}
			WaitUntil = Now + 3.0;
			Step = 7;
			return false;
		case 7:
		{
			Shot(TEXT("League_Champion.png"));
			bool bAllPlayed = true;
			for (const FChaosImpactTournamentMatch& Each : League.Matches) { bAllPlayed &= Each.IsOver(); }
			Test->TestTrue(TEXT("Every match played"), bAllPlayed);
			bool bPlaced = true;
			for (const FChaosImpactTournamentEntrant& Entrant : League.Entrants) { bPlaced &= Entrant.Place >= 1; }
			Test->TestTrue(TEXT("Everyone placed"), bPlaced);
			Test->TestTrue(TEXT("The champion is first"), League.Entrants.IsValidIndex(League.Champion) && League.Entrants[League.Champion].Place == 1);
			for (const FChaosImpactLeagueRow& Row : ChaosImpactTournament::GetLeagueStandings(League))
			{
				UE_LOG(LogChaosImpact, Log, TEXT("League run: %d位 %s %d勝%d敗 (%d-%d)"), Row.Place, *League.Entrants[Row.Entrant].Name, Row.Wins, Row.Losses,
					Row.RoundsFor, Row.RoundsAgainst);
			}
			return true;
		}
		default:
			return true;
		}
	}

private:
	FAutomationTestBase* Test;
	double StartedAt = FPlatformTime::Seconds();
	double WaitUntil = 0.0;
	int32 Step = 0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactLeagueRunTest, "ChaosImpact.Tournament.LeagueRun",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactLeagueRunTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FLeagueRunCommand(this));
	return true;
}

#endif

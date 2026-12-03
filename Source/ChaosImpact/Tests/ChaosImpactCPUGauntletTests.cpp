#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactBall.h"
#include "ChaosImpactCPUController.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameMode.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactPlayerController.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"

namespace
{
	/**
	 * One さいきょう CPU against seven つよい CPUs on one team, on a VS level the player only watches:
	 * ?CITraining=1?CIVersus=1?CIMatch=1?CIMinutes=5?CITeams=0?CIMatchCPU=8?CISpectate=1?CILocalPlayers=1?CIKeyboardPlayer=0
	 * (a free-for-all, turned into two teams here once it runs: a team battle would stop at team select first).
	 * For 150 seconds its knockouts and its own are counted, with every throw and hit either way.
	 */
	class FCPUGauntletCommand : public IAutomationLatentCommand
	{
	public:
		explicit FCPUGauntletCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				World = Context.World() && Context.World()->IsGameWorld() ? Context.World() : World;
			}
			const AChaosImpactGameState* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
			if (!Match || !Match->bVersusMatch || Match->Phase != EChaosImpactOnlinePhase::Match || Match->IsMatchInputLocked())
			{
				if (StartedAt > 0.0 || Now - CreatedAt > 150.0)
				{
					Test->AddError(TEXT("The match was not running."));
					return true;
				}
				return false;
			}
			if (StartedAt <= 0.0)
			{
				TArray<AChaosImpactCPUController*> CPUs;
				for (TActorIterator<AChaosImpactCPUController> It(World); It; ++It)
				{
					CPUs.Add(*It);
				}
				if (CPUs.Num() < 4)
				{
					Test->AddError(FString::Printf(TEXT("Expected 8 CPUs, found %d."), CPUs.Num()));
					return true;
				}
				// Two teams: the first alone at さいきょう, the rest together at つよい.
				const_cast<AChaosImpactGameState*>(Match)->Rules.TeamCount = 2;
				for (int32 Index = 0; Index < CPUs.Num(); ++Index)
				{
					CPUs[Index]->SetDifficulty(Index == 0 ? ChaosImpactMatch::CPULevelStrongest : ChaosImpactMatch::CPULevelStrong);
					if (AChaosImpactPlayerState* State = CPUs[Index]->GetPlayerState<AChaosImpactPlayerState>())
					{
						State->TeamIndex = Index == 0 ? 0 : 1;
					}
					if (Index > 0)
					{
						Others.Add(Cast<AChaosImpactCharacter>(CPUs[Index]->GetPawn()));
					}
				}
				Lone = Cast<AChaosImpactCharacter>(CPUs[0]->GetPawn());
				OthersCount = CPUs.Num() - 1;
				StartedAt = Now;
			}
			if (!Lone.IsValid())
			{
				Test->AddError(TEXT("The さいきょう CPU went missing."));
				return true;
			}
			// Knockouts: the lone one going down, and any of the others going down (only it can hurt them).
			const bool bLoneDown = Lone->IsEliminated();
			if (bLoneDown && !bLoneWasDown)
			{
				++LoneDowns;
			}
			bLoneWasDown = bLoneDown;
			CountHealth(Lone.Get(), LoneHealth, LoneTaken);
			for (int32 Index = 0; Index < Others.Num(); ++Index)
			{
				if (!Others[Index].IsValid())
				{
					continue;
				}
				const bool bDown = Others[Index]->IsEliminated();
				if (OthersWasDown.Num() <= Index)
				{
					OthersWasDown.Add(false);
					OthersHealth.Add(-1.0f);
				}
				if (bDown && !OthersWasDown[Index])
				{
					++Knockouts;
				}
				OthersWasDown[Index] = bDown;
				CountHealth(Others[Index].Get(), OthersHealth[Index], Dealt);
			}
			for (TActorIterator<AChaosImpactBall> It(World); It; ++It)
			{
				if (It->IsPickup())
				{
					Seen.Remove(*It);
				}
				else if (!Seen.Contains(*It))
				{
					Seen.Add(*It);
					if (It->WasThrownBy(Lone.Get()))
					{
						++LoneThrows;
					}
					else if (It->GetThrowingPawn())
					{
						++OthersThrows;
					}
				}
			}
			if (Now - StartedAt < 150.0)
			{
				return false;
			}
			UE_LOG(LogTemp, Display, TEXT("CPUGAUNTLET 1 さいきょう vs %d つよい: knockouts %d, went down %d | throws %d hits %d (%.0f%%) | took %d of %d throws (dodged %.0f%%)"),
				OthersCount, Knockouts, LoneDowns, LoneThrows, Dealt, LoneThrows > 0 ? 100.0f * Dealt / LoneThrows : 0.0f,
				LoneTaken, OthersThrows, OthersThrows > 0 ? 100.0f * (1.0f - static_cast<float>(LoneTaken) / OthersThrows) : 100.0f);
			Test->TestTrue(TEXT("さいきょう knocks out more than it goes down, alone against seven"), Knockouts > LoneDowns);
			return true;
		}

	private:
		static void CountHealth(const AChaosImpactCharacter* Character, float& LastHealth, int32& Taken)
		{
			if (!Character || Character->IsEliminated())
			{
				LastHealth = -1.0f;
				return;
			}
			if (LastHealth >= 0.0f && Character->GetHealth() < LastHealth)
			{
				Taken += FMath::RoundToInt(LastHealth - Character->GetHealth());
			}
			LastHealth = Character->GetHealth();
		}

		FAutomationTestBase* Test;
		double CreatedAt = FPlatformTime::Seconds();
		double StartedAt = 0.0;
		TWeakObjectPtr<AChaosImpactCharacter> Lone;
		TArray<TWeakObjectPtr<AChaosImpactCharacter>> Others;
		TArray<bool> OthersWasDown;
		TArray<float> OthersHealth;
		int32 OthersCount = 0;
		bool bLoneWasDown = false;
		int32 LoneDowns = 0;
		int32 Knockouts = 0;
		float LoneHealth = -1.0f;
		int32 LoneTaken = 0;
		int32 Dealt = 0;
		int32 LoneThrows = 0;
		int32 OthersThrows = 0;
		TSet<TWeakObjectPtr<AChaosImpactBall>> Seen;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactCPUGauntletTest, "ChaosImpact.Versus.CPUGauntlet",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactCPUGauntletTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FCPUGauntletCommand(this));
	return true;
}

namespace
{
	/**
	 * A free-for-all of さいきょう CPUs, half playing the new way and half as さいきょう played before 2026-12-02
	 * (?CITraining=1?CIVersus=1?CIMatch=1?CIMinutes=5?CITeams=0?CIMatchCPU=4?CISpectate=1?CILocalPlayers=1?CIKeyboardPlayer=0 on a
	 * VS stage's own level). For 150 seconds each side's points, hits taken and knockouts are counted. (A brawl, not a
	 * duel: whoever is hit is not always whom a throw was meant for. The duel test is the measure; this shows the new
	 * play holds up with several about.)
	 */
	class FCPUNewOldBrawlCommand : public IAutomationLatentCommand
	{
	public:
		explicit FCPUNewOldBrawlCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				World = Context.World() && Context.World()->IsGameWorld() ? Context.World() : World;
			}
			const AChaosImpactGameState* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
			// -CIBrawlRoyale=N: a バトルロイヤル of N CPUs started here (launch on the training level, where the stage is
			// spawned apart: /Game/ThirdPerson/Lvl_ThirdPerson?CITraining=1?CITargets=0?CICPUCount=0). The player's own
			// character stands by, frozen.
			int32 RoyaleCPUs = 0;
			FParse::Value(FCommandLine::Get(), TEXT("CIBrawlRoyale="), RoyaleCPUs);
			if (RoyaleCPUs > 0 && !bRoyaleAsked)
			{
				AChaosImpactGameMode* Mode = World ? World->GetAuthGameMode<AChaosImpactGameMode>() : nullptr;
				AChaosImpactPlayerController* Player = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
				if (!Mode || !Match || !Player || Now - CreatedAt < 3.0)
				{
					return false;
				}
				Player->ResumeGameplay();
				FChaosImpactMatchRules Rules;
				Rules.bBattleRoyale = true;
				// (-CIBrawlTeams: a royale of two teams, the player's own frozen character in one of them.)
				Rules.TeamCount = FParse::Param(FCommandLine::Get(), TEXT("CIBrawlTeams")) ? 2 : 0;
				Rules.CPUCount = RoyaleCPUs;
				Rules.StageIndex = 2;
				Mode->ConfigureVersusMatch(Rules);
				bRoyaleAsked = true;
				return false;
			}
			// (A バトルロイヤル started by the URL counts as one too: ?CIBattleRoyale=1, watched only, so the teams are even.)
			const bool bRoyale = RoyaleCPUs > 0 || (Match && Match->IsBattleRoyale());
			if (!Match || !Match->bVersusMatch || Match->Phase != EChaosImpactOnlinePhase::Match || Match->IsMatchInputLocked())
			{
				if (StartedAt > 0.0 && bRoyale)
				{
					// (The royale is over: what was counted stands.)
					bOver = true;
				}
				else if (StartedAt > 0.0 || Now - CreatedAt > 150.0)
				{
					Test->AddError(TEXT("The match was not running."));
					return true;
				}
				else
				{
					// (チーム戦 waits on its team screen: the teams as drawn are confirmed once, as that screen would.)
					if (Match && Match->bVersusMatch && !bTeamsConfirmed && Now - CreatedAt > 25.0 && FParse::Param(FCommandLine::Get(), TEXT("CIBrawlTeams")))
					{
						if (AChaosImpactGameMode* Mode = World->GetAuthGameMode<AChaosImpactGameMode>())
						{
							bTeamsConfirmed = true;
							Mode->ConfirmTeamsAndStart();
						}
					}
					return false;
				}
			}
			if (StartedAt <= 0.0)
			{
				if (RoyaleCPUs > 0)
				{
					if (AChaosImpactCharacter* Own = World->GetFirstPlayerController() ? Cast<AChaosImpactCharacter>(World->GetFirstPlayerController()->GetPawn()) : nullptr)
					{
						Own->SetTrainingMenuFrozen(true);
					}
				}
				int32 Index = 0;
				for (TActorIterator<AChaosImpactCPUController> It(World); It; ++It, ++Index)
				{
					// (-CIBrawlTeams, on a チーム戦 of two teams: team 0 plays the new way, team 1 the old.)
					const AChaosImpactPlayerState* Member = It->GetPlayerState<AChaosImpactPlayerState>();
					const int32 Side = FParse::Param(FCommandLine::Get(), TEXT("CIBrawlTeams")) && Member ? (Member->TeamIndex % 2 == 1 ? 1 : 0) : Index % 2;
					It->SetDifficulty(ChaosImpactMatch::CPULevelStrongest);
					It->SetLegacyTacticsForTests(Side == 1);
					Bodies[Side].Add(Cast<AChaosImpactCharacter>(It->GetPawn()));
					Health[Side].Add(-1.0f);
					WasDown[Side].Add(false);
				}
				if (Index < 4)
				{
					Test->AddError(FString::Printf(TEXT("Expected 4 CPUs or more, found %d."), Index));
					return true;
				}
				StartedAt = Now;
			}
			for (int32 Side = 0; Side < 2; ++Side)
			{
				for (int32 Index = 0; Index < Bodies[Side].Num(); ++Index)
				{
					const AChaosImpactCharacter* Body = Bodies[Side][Index].Get();
					if (!Body)
					{
						continue;
					}
					const bool bDown = Body->IsEliminated();
					Downs[Side] += bDown && !WasDown[Side][Index] ? 1 : 0;
					WasDown[Side][Index] = bDown;
					if (bDown)
					{
						Health[Side][Index] = -1.0f;
						continue;
					}
					if (Health[Side][Index] >= 0.0f && Body->GetHealth() < Health[Side][Index])
					{
						Taken[Side] += FMath::RoundToInt(Health[Side][Index] - Body->GetHealth());
					}
					else if (Health[Side][Index] >= 0.0f && Body->GetHealth() > Health[Side][Index])
					{
						Healed[Side] += FMath::RoundToInt(Body->GetHealth() - Health[Side][Index]);
					}
					Health[Side][Index] = Body->GetHealth();
				}
			}
			if (Now - StartedAt < (bRoyale ? 240.0 : 150.0) && !bOver)
			{
				return false;
			}
			if (bRoyale)
			{
				int32 Alive[2] = {0, 0};
				for (int32 Side = 0; Side < 2; ++Side)
				{
					for (const TWeakObjectPtr<AChaosImpactCharacter>& Body : Bodies[Side])
					{
						Alive[Side] += Body.IsValid() && !Body->IsEliminated() && !Match->IsRoyaleEliminated(Body->GetPlayerState()) ? 1 : 0;
					}
				}
				UE_LOG(LogTemp, Display, TEXT("CPUROYALE %d new: alive %d, hits taken %d, healed %d, went down %d | %d old: alive %d, hits taken %d, healed %d, went down %d (%.0f s)"),
					Bodies[0].Num(), Alive[0], Taken[0], Healed[0], Downs[0], Bodies[1].Num(), Alive[1], Taken[1], Healed[1], Downs[1], Now - StartedAt);
				Test->TestTrue(TEXT("The new play loses no more of its own than the old in a battle royale"), Downs[0] <= Downs[1]);
				return true;
			}
			int32 Points[2] = {0, 0};
			for (int32 Side = 0; Side < 2; ++Side)
			{
				for (const TWeakObjectPtr<AChaosImpactCharacter>& Body : Bodies[Side])
				{
					const AChaosImpactPlayerState* State = Body.IsValid() ? Body->GetPlayerState<AChaosImpactPlayerState>() : nullptr;
					Points[Side] += State ? State->Points : 0;
				}
			}
			UE_LOG(LogTemp, Display, TEXT("CPUBRAWL %d new: points %d, hits taken %d, went down %d | %d old: points %d, hits taken %d, went down %d"),
				Bodies[0].Num(), Points[0], Taken[0], Downs[0], Bodies[1].Num(), Points[1], Taken[1], Downs[1]);
			Test->TestTrue(TEXT("The new play scores more than the old in a brawl"), Points[0] > Points[1]);
			return true;
		}

	private:
		FAutomationTestBase* Test;
		double CreatedAt = FPlatformTime::Seconds();
		double StartedAt = 0.0;
		TArray<TWeakObjectPtr<AChaosImpactCharacter>> Bodies[2];
		TArray<float> Health[2];
		TArray<bool> WasDown[2];
		int32 Taken[2] = {0, 0};
		int32 Downs[2] = {0, 0};
		int32 Healed[2] = {0, 0};
		bool bRoyaleAsked = false;
		bool bOver = false;
		bool bTeamsConfirmed = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactCPUNewOldBrawlTest, "ChaosImpact.Versus.CPUNewOldBrawl",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactCPUNewOldBrawlTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FCPUNewOldBrawlCommand(this));
	return true;
}

#endif

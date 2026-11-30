#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactAchievementToast.h"
#include "ChaosImpactRecords.h"
#include "ChaosImpactOpening.h"
#include "EngineUtils.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * (2026-11-26) Skipping a scene of the アドベンチャー earns the hidden 実績 ドパガキ, its card top right at once and still
	 * up after the level changes. Run on /Game/ChaosImpact/Opening/L_Opening (skipped from here, as the player would).
	 * Pictures to Saved/OpeningQA.
	 */
	class FSkipAchievementCommand : public IAutomationLatentCommand
	{
	public:
		explicit FSkipAchievementCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 90.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d."), Step));
				return true;
			}
			if (Now < NextAt)
			{
				return false;
			}
			const auto Shot = [](const TCHAR* Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("OpeningQA"), Name), true, false);
			};
			const double Age = ChaosImpactAchievementToast::GetShownAge();
			switch (Step)
			{
			case 0:
			{
				// Once it is playing (the loading screen gone, a moment in): skipped.
				const UWorld* Game = nullptr;
				for (const FWorldContext& Context : GEngine->GetWorldContexts())
				{
					Game = Context.World() && Context.World()->IsGameWorld() ? Context.World() : Game;
				}
				if (!Game)
				{
					return false;
				}
				AChaosImpactOpening* Opening = nullptr;
				for (TActorIterator<AChaosImpactOpening> It(Game); It; ++It)
				{
					Opening = *It;
				}
				if (!Opening || Opening->IsWaitingForScreen())
				{
					return false;
				}
				NextAt = Now + 1.5;
				Step = 10;
				return false;
			}
			case 10:
			{
				for (const FWorldContext& Context : GEngine->GetWorldContexts())
				{
					if (!Context.World() || !Context.World()->IsGameWorld())
					{
						continue;
					}
					for (TActorIterator<AChaosImpactOpening> It(Context.World()); It; ++It)
					{
						It->SkipByPlayer();
					}
				}
				Step = 11;
				return false;
			}
			case 11:
				if (Age < 0.0)
				{
					return false;
				}
				Test->TestTrue(TEXT("ドパガキ earned"), ChaosImpactRecords::Get().HasAchievement(TEXT("adv_skip")));
				Test->TestTrue(TEXT("Not left for the stage clear's notices"), !ChaosImpactRecords::TakeNewlyEarned().Contains(FName(TEXT("adv_skip"))));
				Step = 1;
				return false;
			case 1:
				// (Its clock runs only while it is on screen: the level's loading holds it.)
				if (Age < 0.6)
				{
					return false;
				}
				Shot(TEXT("Skip_0_Toast.png"));
				Step = 2;
				return false;
			case 2:
				if (Age < 2.5)
				{
					return false;
				}
				Shot(TEXT("Skip_1_AfterTravel.png"));
				NextAt = Now + 0.5;
				Step = 3;
				return false;
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactSkipAchievementTest, "ChaosImpact.Solo.SkipAchievement",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactSkipAchievementTest::RunTest(const FString&)
{
	// (Records of its own: nothing of the player's is touched or saved.)
	ChaosImpactRecords::ResetForTests();
	ADD_LATENT_AUTOMATION_COMMAND(FSkipAchievementCommand(this));
	return true;
}

#endif

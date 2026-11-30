#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactWorldMap.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * (2026-11-22) The file's difficulty picked on the map (the pause menu's 難易度): its cards, one picked and made the
	 * file's, and kept when the map saves its own copy of the file afterwards (it used to be put back). The bosses' health by
	 * difficulty. Pictures to Saved/WorldMapQA/MapDifficulty_*.png.
	 */
	class FMapDifficultyCommand : public IAutomationLatentCommand
	{
	public:
		explicit FMapDifficultyCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* Game = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld())
				{
					Game = Context.World();
				}
			}
			if (Now - StartedAt > 90.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d."), Step));
				return true;
			}
			if (!Game || Now < NextAt)
			{
				return false;
			}
			AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(Game->GetFirstPlayerController());
			AChaosImpactWorldMap* Map = AChaosImpactWorldMap::Find(Game);
			switch (Step)
			{
			case 0:
			{
				if (!PC)
				{
					return false;
				}
				UChaosImpactSoloProgress* Progress = UChaosImpactSoloProgress::Load();
				Progress->ResetAll();
				Progress->MarkCleared(1);
				Progress->Shown.Add(1);
				Progress->Shown.Add(2);
				Progress->LastNode = 2;
				Progress->Save();
				PC->OpenSoloWorldMap(1, 2);
				Step = 1;
				NextAt = Now + 4.0;
				return false;
			}
			case 1:
				if (!Map || Map->IsRevealing() || !Map->IsReadyForInput())
				{
					return false;
				}
				Map->OpenDifficultyPick();
				Test->TestTrue(TEXT("The cards are up"), Map->IsDifficultyPick());
				Test->TestEqual(TEXT("On the file's difficulty"), Map->GetDifficultyPick(), ChaosImpactSolo::DifficultyNormal);
				Map->PickDifficulty(ChaosImpactSolo::DifficultyHard);
				Step = 2;
				NextAt = Now + 0.8;
				return false;
			case 2:
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WorldMapQA"), TEXT("MapDifficulty_1_Cards.png")), true, false);
				Step = 3;
				NextAt = Now + 0.4;
				return false;
			case 3:
				Map->ConfirmDifficulty();
				Test->TestFalse(TEXT("Closed"), Map->IsDifficultyPick());
				// The map saves its own copy afterwards (as a stage counted cleared does): the choice must stay.
				Map->ClearFocused();
				Test->TestEqual(TEXT("Kept after the map saves"), UChaosImpactSoloProgress::Load()->Difficulty, ChaosImpactSolo::DifficultyHard);
				Test->TestEqual(TEXT("Rooms play 難しい"), ChaosImpactSolo::GetActiveDifficulty(), ChaosImpactSolo::DifficultyHard);
				Step = 4;
				NextAt = Now + 3.0;
				return false;
			default:
				UChaosImpactSoloProgress::Load()->ResetAll();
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactMapDifficultyTest, "ChaosImpact.Solo.MapDifficulty",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactMapDifficultyTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FMapDifficultyCommand(this));
	return true;
}

#endif

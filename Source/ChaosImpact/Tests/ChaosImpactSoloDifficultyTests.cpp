#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactSoloTitle.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * (2026-11-22) The difficulty and what clearing the game opens: back on solo mode's title after the first clear, the two
	 * announcements one after the other (元ドッチ・ボール大統領, then カオス); a new file asks its difficulty first (カオス open now),
	 * and the file takes it; the rooms' plans by difficulty. Pictures to Saved/SoloQA/Difficulty_*.png.
	 */
	class FSoloDifficultyCommand : public IAutomationLatentCommand
	{
	public:
		explicit FSoloDifficultyCommand(FAutomationTestBase* InTest) : Test(InTest) {}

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
			if (Now - StartedAt > 120.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d."), Step));
				return true;
			}
			if (!Game || Now < NextAt)
			{
				return false;
			}
			AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(Game->GetFirstPlayerController());
			AChaosImpactSoloTitle* Title = AChaosImpactSoloTitle::Find(Game);
			const auto Shot = [](const TCHAR* Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SoloQA"), Name), true, false);
			};
			switch (Step)
			{
			case 0:
			{
				if (!PC)
				{
					return false;
				}
				// The rooms' plans: the first stage has no boss on 普通 (and has one on 難しい); 簡単 fewer, カオス more.
				using namespace ChaosImpactSolo;
				Test->TestFalse(TEXT("1-1 on 普通: no room boss"), GetDifficulty(1, DifficultyNormal).bRoomBoss);
				Test->TestTrue(TEXT("1-1 on 難しい: a room boss"), GetDifficulty(1, DifficultyHard).bRoomBoss);
				Test->TestTrue(TEXT("簡単 has fewer than 普通"), GetDifficulty(12, DifficultyEasy).Minions < GetDifficulty(12, DifficultyNormal).Minions);
				Test->TestTrue(TEXT("カオス has more than 難しい"), GetDifficulty(12, DifficultyExtreme).Minions > GetDifficulty(12, DifficultyHard).Minions);
				// As after the first clear: the game cleared, the announcements due.
				UChaosImpactSoloProgress::DeleteSlot(3);
				MarkGameCleared();
				Test->TestTrue(TEXT("カオス open once cleared"), UChaosImpactSoloProgress::IsExtremeUnlocked());
				SetUnlockNotice(true);
				PC->OpenSoloTitle(false);
				Step = 1;
				NextAt = Now + 4.0;
				return false;
			}
			case 1:
				if (!Title)
				{
					return false;
				}
				Test->TestEqual(TEXT("The first announcement"), Title->GetNotice(), 0);
				Shot(TEXT("Difficulty_1_Notice_President.png"));
				Step = 2;
				NextAt = Now + 0.5;
				return false;
			case 2:
				Title->NextNotice();
				Test->TestEqual(TEXT("Then カオス"), Title->GetNotice(), 1);
				Step = 3;
				NextAt = Now + 1.5;
				return false;
			case 3:
				Shot(TEXT("Difficulty_2_Notice_Extreme.png"));
				Step = 4;
				NextAt = Now + 0.4;
				return false;
			case 4:
				Title->NextNotice();
				Test->TestEqual(TEXT("Done"), Title->GetNotice(), -1);
				Title->OpenFiles();
				Step = 5;
				NextAt = Now + 1.0;
				return false;
			case 5:
				// File 3 is new: its difficulty first.
				Title->StartFile(2);
				Test->TestEqual(TEXT("A new file asks its difficulty"), static_cast<int32>(Title->GetStep()), static_cast<int32>(EChaosImpactSoloTitleStep::Difficulty));
				Test->TestTrue(TEXT("カオス may be picked"), Title->IsExtremeOpen());
				Title->PickDifficulty(ChaosImpactSolo::DifficultyHard);
				Step = 6;
				NextAt = Now + 0.8;
				return false;
			case 6:
				Shot(TEXT("Difficulty_3_NewFile.png"));
				Step = 7;
				NextAt = Now + 0.4;
				return false;
			case 7:
				Test->TestEqual(TEXT("難しい picked"), Title->GetDifficultyPick(), ChaosImpactSolo::DifficultyHard);
				Title->Back();
				Test->TestEqual(TEXT("Back to the files"), static_cast<int32>(Title->GetStep()), static_cast<int32>(EChaosImpactSoloTitleStep::Files));
				Step = 8;
				NextAt = Now + 0.5;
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactSoloDifficultyTest, "ChaosImpact.Solo.Difficulty",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactSoloDifficultyTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FSoloDifficultyCommand(this));
	return true;
}

#endif

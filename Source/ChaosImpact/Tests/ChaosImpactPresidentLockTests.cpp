#if WITH_DEV_AUTOMATION_TESTS
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactCharacterSelect.h"
#include "ChaosImpactColourEdit.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloStages.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"

// (2026-11-24) The former President is locked until solo mode is cleared: the colour edit must not take him either (it
// did). Uses the tests' own save files. Run on a stage level with training, e.g.
// /Game/ChaosImpact/Versus/Levels/Lvl_VS_Stage1?CITraining=1.
namespace
{
	class FPresidentLockCommand : public IAutomationLatentCommand
	{
	public:
		explicit FPresidentLockCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 60.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d"), Step));
				return true;
			}
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld())
				{
					World = Context.World();
				}
			}
			auto* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			UChaosImpactColourEdit* Edit = PC && PC->GetMenuWidget() ? PC->GetMenuWidget()->GetColourEdit() : nullptr;
			if (!PC || !PC->GetPawn() || Now < NextAt)
			{
				return false;
			}
			const int32 President = ChaosImpactRoster::PresidentIndex;
			switch (Step)
			{
			case 0:
				// Nothing cleared (the tests' files only): his lock comes back once the 2 s cache runs out.
				UGameplayStatics::DeleteGameInSlot(TEXT("ChaosImpactUnlocks_Test"), 0);
				for (int32 Slot = 1; Slot <= UChaosImpactSoloProgress::SlotCount; ++Slot)
				{
					UChaosImpactSoloProgress::DeleteSlot(Slot);
				}
				PC->OpenColourEdit(EChaosImpactScreen::Pause);
				Step = 1;
				NextAt = Now + 2.5;
				return false;
			case 1:
				if (!Edit || !Edit->IsOpen())
				{
					return false;
				}
				Test->TestFalse(TEXT("Not cleared: he is locked"), UChaosImpactCharacterSelect::IsTileUnlocked(President));
				Edit->SelectCharacter(1);
				Edit->SelectCharacter(President);
				Test->TestEqual(TEXT("The colour edit does not take him while locked"), Edit->GetCharacter(), 1);
				ChaosImpactSolo::MarkGameCleared();
				Step = 2;
				NextAt = Now + 0.2;
				return false;
			default:
				Test->TestTrue(TEXT("Cleared: he is open"), UChaosImpactCharacterSelect::IsTileUnlocked(President));
				Edit->SelectCharacter(President);
				Test->TestEqual(TEXT("…and then the colour edit takes him"), Edit->GetCharacter(), President);
				Edit->SelectCharacter(0);
				PC->CloseColourEdit();
				UGameplayStatics::DeleteGameInSlot(TEXT("ChaosImpactUnlocks_Test"), 0);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPresidentLockTest, "ChaosImpact.Solo.PresidentLock",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPresidentLockTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPresidentLockCommand(this));
	return true;
}

#endif

#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactLoadingScreen.h"
#include "ChaosImpactOpening.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloStages.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * (2026-11-23) A new file's opening movie starts from its very beginning on screen: it holds its first moment while
	 * the loading screen is up and only plays once that has gone (it used to start behind it and be seen from the
	 * middle). Run on the solo title (/Game/ChaosImpact/solo/Title/Lvl_SoloTitle?CISoloTitle=1). Pictures to
	 * Saved/OpeningQA.
	 */
	class FOpeningStartCommand : public IAutomationLatentCommand
	{
	public:
		explicit FOpeningStartCommand(FAutomationTestBase* InTest) : Test(InTest) {}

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
			const UChaosImpactLoadingSubsystem* Loading = UChaosImpactLoadingSubsystem::Get(Game);
			AChaosImpactOpening* Opening = nullptr;
			for (TActorIterator<AChaosImpactOpening> It(Game); It; ++It)
			{
				Opening = *It;
			}
			const auto Shot = [](const TCHAR* Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("OpeningQA"), Name), false, false);
			};
			switch (Step)
			{
			case 0:
				if (!PC || Game->GetMapName().Contains(TEXT("L_Opening")) || Now - StartedAt < 5.0)
				{
					return false;
				}
				// A new file in the third slot.
				UChaosImpactSoloProgress::DeleteSlot(2);
				PC->StartSoloFile(2);
				Step = 1;
				return false;
			case 1:
				if (!Opening)
				{
					return false;
				}
				if (Loading && Loading->IsShowing())
				{
					SawWaitBehindLoading |= Opening->IsWaitingForScreen();
					Test->TestTrue(TEXT("Holds while the loading screen is up"), Opening->IsWaitingForScreen());
					return false;
				}
				if (Opening->IsWaitingForScreen())
				{
					return false;
				}
				Test->TestTrue(TEXT("It waited behind the loading screen"), SawWaitBehindLoading);
				Shot(TEXT("Opening_0_Start.png"));
				Step = 2;
				NextAt = Now + 2.0;
				return false;
			case 2:
				Shot(TEXT("Opening_1_2s.png"));
				Step = 3;
				NextAt = Now + 0.5;
				return false;
			case 3:
				if (Opening)
				{
					Opening->Skip();
				}
				UChaosImpactSoloProgress::DeleteSlot(2);
				return true;
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		bool SawWaitBehindLoading = false;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactOpeningStartTest, "ChaosImpact.Solo.OpeningStart",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactOpeningStartTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FOpeningStartCommand(this));
	return true;
}

#endif

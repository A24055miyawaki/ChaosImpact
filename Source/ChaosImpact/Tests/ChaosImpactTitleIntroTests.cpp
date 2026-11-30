#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactScreen.h"
#include "ChaosImpactTitleIntro.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * (2026-11-26) The title's arrival, a picture at each of its moments (the dark parting, the ball in flight, the held
	 * breath, the landing, PRESS START, the waiting shine), and a press during it skipping to its end without going on.
	 * Saved/MenuQA/title_NN.png. Run on the default map.
	 */
	class FTitleIntroCommand : public IAutomationLatentCommand
	{
	public:
		explicit FTitleIntroCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 90.0)
			{
				Test->AddError(TEXT("Timed out"));
				return true;
			}
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				World = Context.World() && Context.World()->IsGameWorld() ? Context.World() : World;
			}
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			UChaosImpactMenuWidget* Menu = PC ? PC->GetMenuWidget() : nullptr;
			if (!Menu || Now - StartedAt < 5.0)
			{
				return false;
			}
			static const float Moments[] = {0.1f, 0.4f, 0.6f, 0.8f, 0.95f, 1.06f, 1.125f, 1.17f, 1.22f, 1.3f, 1.42f, 1.55f, 1.7f, 1.9f,
				2.2f, 2.7f, 3.4f, 4.4f};
			if (Shot < 0)
			{
				PC->ShowMenuScreen(EChaosImpactScreen::Title);
				Shot = 0;
				return false;
			}
			const float Since = static_cast<float>(Now - Menu->GetScreenStartedAt());
			// -CITitleSkip: a press during the arrival skips to its end and stays on the title (it does not go on yet).
			if (FParse::Param(FCommandLine::Get(), TEXT("CITitleSkip")))
			{
				if (Since < 0.5f)
				{
					return false;
				}
				if (Stage == 0)
				{
					Menu->ConfirmSelection();
					Test->TestEqual(TEXT("A press during the arrival stays on the title"), PC->GetCurrentScreen(), EChaosImpactScreen::Title);
					Test->TestTrue(TEXT("...skipped to its end"), static_cast<float>(FPlatformTime::Seconds() - Menu->GetScreenStartedAt()) >= ChaosImpactTitleIntro::SettledAt - 0.05f);
					Stage = 1;
					NextAt = Now + 0.4;
					return false;
				}
				if (Stage == 1 && Now >= NextAt)
				{
					FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MenuQA"), TEXT("title_skipped.png")), true, false);
					Stage = 3;
					NextAt = Now + 0.4;
				}
				return Stage == 3 && Now >= NextAt;
			}
			if (Shot < UE_ARRAY_COUNT(Moments))
			{
				if (Since >= Moments[Shot])
				{
					FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MenuQA"),
						FString::Printf(TEXT("title_%02d.png"), Shot)), true, false);
					++Shot;
				}
				return false;
			}
			if (Stage == 0)
			{
				// (Skipping is its own run: -CITitleSkip.)
				Stage = 3;
				NextAt = Now + 0.3;
				return false;
			}
			return Stage == 3 && Now >= NextAt;
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Shot = -1;
		int32 Stage = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactTitleIntroTest, "ChaosImpact.Menu.TitleIntro",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactTitleIntroTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FTitleIntroCommand(this));
	return true;
}

#endif

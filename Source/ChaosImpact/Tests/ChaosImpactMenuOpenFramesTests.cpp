#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactScreen.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * (2026-11-26, the user: opening マイルーム, the words shook for a moment.) マイルーム opened, a picture every frame of its
	 * first moments, to see what moves. Saved/MenuQA/open_NN.png. Run on the default map.
	 */
	class FMenuOpenFramesCommand : public IAutomationLatentCommand
	{
	public:
		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 60.0)
			{
				return true;
			}
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				World = Context.World() && Context.World()->IsGameWorld() ? Context.World() : World;
			}
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			if (!PC || !PC->GetMenuWidget() || Now - StartedAt < 4.0)
			{
				return false;
			}
			if (Frame < 0)
			{
				PC->ShowMenuScreen(EChaosImpactScreen::MyRoom);
				Frame = 0;
				return false;
			}
			if (Frame < 40)
			{
				// (Every other frame: a picture is taken on the frame after it is asked for.)
				if (Frame % 2 == 0)
				{
					FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MenuQA"),
						FString::Printf(TEXT("open_%02d.png"), Frame / 2)), true, false);
				}
				++Frame;
				return false;
			}
			return true;
		}

	private:
		double StartedAt = FPlatformTime::Seconds();
		int32 Frame = -1;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactMenuOpenFramesTest, "ChaosImpact.Menu.OpenFrames",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactMenuOpenFramesTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FMenuOpenFramesCommand());
	return true;
}

#endif

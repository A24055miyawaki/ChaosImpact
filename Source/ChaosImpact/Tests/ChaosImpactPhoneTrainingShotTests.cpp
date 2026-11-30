#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactCharacter.h"
#include "ChaosImpactPlayerController.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * (2026-11-27, the user: the phone version's training, upright and sideways.) A picture of the play screen as the phone
	 * shows it: run with -CITouch at the phone's size, 1560 x 720 (sideways) or 720 x 1560 (upright), on
	 * /Game/ThirdPerson/Lvl_ThirdPerson?CITraining=1?CICPUCount=1. A ball in each hand, the CPU in front.
	 * Saved/TouchQA/Training_<width>x<height>.png.
	 */
	class FPhoneTrainingShotCommand : public IAutomationLatentCommand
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
			AChaosImpactCharacter* Own = PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
			if (!Own || !PC->IsGameplayActive() || Now - StartedAt < 6.0 || Now < NextAt)
			{
				return false;
			}
			if (Step == 0)
			{
				Own->GiveBallsForTests(EChaosImpactBallType::Normal, EChaosImpactBallType::Fire);
				for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
				{
					if (*It != Own)
					{
						It->SetActorLocation(Own->GetActorLocation() + Own->GetActorForwardVector() * 800.0f + FVector(0.0f, 0.0f, 20.0f));
					}
				}
				Step = 1;
				NextAt = Now + 2.0;
				return false;
			}
			if (Step == 1)
			{
				const FIntPoint Size = GEngine->GameViewport && GEngine->GameViewport->Viewport ? GEngine->GameViewport->Viewport->GetSizeXY() : FIntPoint(0, 0);
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("TouchQA"),
					FString::Printf(TEXT("Training_%dx%d.png"), Size.X, Size.Y)), true, false);
				Step = 2;
				NextAt = Now + 1.0;
				return false;
			}
			return true;
		}

	private:
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPhoneTrainingShotTest, "ChaosImpact.Touch.TrainingShots",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPhoneTrainingShotTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPhoneTrainingShotCommand());
	return true;
}

#endif

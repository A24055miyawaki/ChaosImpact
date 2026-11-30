#if WITH_DEV_AUTOMATION_TESTS
// ラスボスの車の出入り (2026-11-20): only its car change, filmed from a fixed camera (Saved/PresidentQA/CarRig_*.png), quick to
// run while its car rig is being set right. Run on /Game/ChaosImpact/solo/Lvl_Solo_30_WhiteBallHouse?CISolo=1?CIStage=30
#include "Misc/AutomationTest.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactPresidentBoss.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HighResScreenshot.h"
#include "Misc/Paths.h"

namespace
{
	class FPresidentCarCommand : public IAutomationLatentCommand
	{
	public:
		explicit FPresidentCarCommand(FAutomationTestBase* InTest) : Test(InTest) {}
		bool Update() override
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); }
			}
			const double Now = FPlatformTime::Seconds();
			if (!World || Now < WaitUntil)
			{
				return false;
			}
			APlayerController* PC = World->GetFirstPlayerController();
			AChaosImpactPresidentBoss* Boss = nullptr;
			for (TActorIterator<AChaosImpactPresidentBoss> It(World); It; ++It) { Boss = *It; }
			if (!PC || !PC->GetPawn() || !Boss)
			{
				return false;
			}
			if (Step == 0)
			{
				WaitUntil = Now + 3.0;
				Step = 1;
				return false;
			}
			if (Step == 1)
			{
				// Woken in the middle of the hall, the player well off, its car change forced; a camera high to one side.
				PC->GetPawn()->SetActorLocation(FVector(1200.0f, 0.0f, 300.0f));
				Boss->SetDormant(false);
				Boss->SetSceneHold(false);
				Boss->bHarmless = true;
				Boss->bHoldMoves = true;
				Boss->SetActorLocation(FVector(3200.0f, 0.0f, Boss->GetActorLocation().Z));
				Boss->ForceMove(EChaosImpactPresidentMove::Car);
				const FVector At = Boss->GetActorLocation();
				const FVector From = At + FVector(-1900.0f, -900.0f, 450.0f);
				Camera = World->SpawnActor<ACameraActor>(From, (At - From).Rotation());
				Camera->GetCameraComponent()->bConstrainAspectRatio = false;
				Camera->GetCameraComponent()->SetFieldOfView(80.0f);
				Started = Now;
				Step = 2;
				return false;
			}
			// (The overhead view the car move asks for is the player's camera: this one is held over it.)
			if (Camera.IsValid() && PC->GetViewTarget() != Camera.Get())
			{
				PC->SetViewTarget(Camera.Get());
			}
			const float T = static_cast<float>(Now - Started);
			if (Frame < 26 && T >= 0.15f + Frame * 0.55f)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PresidentQA"),
					FString::Printf(TEXT("CarRig_%02d.png"), Frame)), false, false);
				++Frame;
			}
			return Frame >= 26 && T > 14.5f;
		}
	private:
		FAutomationTestBase* Test = nullptr;
		int32 Step = 0;
		int32 Frame = 0;
		double WaitUntil = 0.0;
		double Started = 0.0;
		TWeakObjectPtr<ACameraActor> Camera;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPresidentCarTest, "ChaosImpact.Tools.PresidentCar",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FChaosImpactPresidentCarTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPresidentCarCommand(this));
	return true;
}
#endif

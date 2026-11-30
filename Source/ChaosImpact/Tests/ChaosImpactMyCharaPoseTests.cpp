#if WITH_DEV_AUTOMATION_TESTS
// マイキャラ's poses in play (2026-11-20): balls in hand, a throw charged and let go, a tackle, filmed close from the side and
// from the front at each, to compare with another character (-CIQACharacter=<index>, the same poses). Saved/MyCharaQA/Pose<_cN>_*.png.
// Run on /Game/ThirdPerson/Lvl_ThirdPerson?CITraining=1?CITargets=0?CICPUCount=1
#include "Misc/AutomationTest.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactMyChara.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactTackleComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HighResScreenshot.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace
{
	class FMyCharaPoseCommand : public IAutomationLatentCommand
	{
	public:
		explicit FMyCharaPoseCommand(FAutomationTestBase* InTest) : Test(InTest) {}
		bool Update() override
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); }
			}
			const double Now = FPlatformTime::Seconds();
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			AChaosImpactCharacter* Me = PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
			if (!Me || Now < WaitUntil)
			{
				return false;
			}
			int32 Who = ChaosImpactRoster::MyCharaIndex;
			const bool bOther = FParse::Value(FCommandLine::Get(), TEXT("CIQACharacter="), Who);
			const FString Tag = bOther ? FString::Printf(TEXT("_c%d"), Who) : FString();
			const auto Film = [&](const TCHAR* Name)
			{
				const FVector At = Me->GetActorLocation();
				const FVector Ahead = Me->GetActorForwardVector();
				const FVector Side = Me->GetActorRightVector();
				const bool bFront = Shot % 2 == 1;
				const FVector From = At + (bFront ? Ahead * 230.0f + Side * 60.0f : Side * 260.0f) + FVector(0.0f, 0.0f, 40.0f);
				Camera->SetActorLocationAndRotation(From, (At + FVector(0.0f, 0.0f, 10.0f) - From).Rotation());
				PC->SetViewTarget(Camera.Get());
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MyCharaQA"),
					FString::Printf(TEXT("Pose%s_%s_%s.png"), *Tag, Name, bFront ? TEXT("front") : TEXT("side"))), false, false);
			};
			switch (Step)
			{
			case 0:
				if (AChaosImpactPlayerController* Mine = PC)
				{
					Mine->ServerSetLoadout_Implementation(Who, 0, TArray<uint8>());
					const UChaosImpactMyCharaSave* Made = UChaosImpactMyCharaSave::Load();
					Mine->ServerSetMyChara_Implementation(ChaosImpactMyChara::Encode(Made->GetLook(Made->LastSlot)));
				}
				Camera = World->SpawnActor<ACameraActor>(Me->GetActorLocation(), FRotator::ZeroRotator);
				Camera->GetCameraComponent()->bConstrainAspectRatio = false;
				Camera->GetCameraComponent()->SetFieldOfView(50.0f);
				WaitUntil = Now + 4.0;
				break;
			case 1:
				Me->GiveBallsForTests(EChaosImpactBallType::Normal, EChaosImpactBallType::Snow);
				WaitUntil = Now + 1.0;
				break;
			case 2: Film(TEXT("1hold")); WaitUntil = Now + 0.3; break;
			case 3: Film(TEXT("1hold")); WaitUntil = Now + 0.3; break;
			case 4:
				Me->BeginThrowInput();
				WaitUntil = Now + 0.9;
				break;
			case 5: Film(TEXT("2charge")); WaitUntil = Now + 0.25; break;
			case 6: Film(TEXT("2charge")); WaitUntil = Now + 0.25; break;
			case 7:
				Me->EndThrowInput();
				WaitUntil = Now + 0.12;
				break;
			case 8: Film(TEXT("3throw")); WaitUntil = Now + 1.5; break;
			case 9:
				if (UChaosImpactTackleComponent* Tackle = Me->GetTackle())
				{
					Tackle->QueueSimpleDash();
				}
				WaitUntil = Now + 0.15;
				break;
			case 10: Film(TEXT("4tackle")); WaitUntil = Now + 0.12; break;
			case 11: Film(TEXT("4tackle")); WaitUntil = Now + 1.0; break;
			default:
				return true;
			}
			if (Step >= 2 && (Step == 2 || Step == 3 || Step == 5 || Step == 6 || Step == 8 || Step == 10 || Step == 11))
			{
				++Shot;
			}
			++Step;
			return false;
		}
	private:
		FAutomationTestBase* Test = nullptr;
		int32 Step = 0;
		int32 Shot = 0;
		double WaitUntil = 0.0;
		TWeakObjectPtr<ACameraActor> Camera;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactMyCharaPoseTest, "ChaosImpact.Tools.MyCharaPoses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FChaosImpactMyCharaPoseTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FMyCharaPoseCommand(this));
	return true;
}
#endif

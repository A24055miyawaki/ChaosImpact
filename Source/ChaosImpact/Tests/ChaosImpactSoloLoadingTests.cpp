#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactLoadingScreen.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/** The solo stage's loading screen (2026-11-22), one stage of each world: pictures to Saved/SoloStageQA/Loading_<n>.png. */
	class FSoloLoadingCommand : public IAutomationLatentCommand
	{
	public:
		explicit FSoloLoadingCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld())
				{
					World = Context.World();
				}
			}
			if (!World || Now < NextAt)
			{
				return false;
			}
			UChaosImpactLoadingSubsystem* Loading = UChaosImpactLoadingSubsystem::Get(World);
			static const int32 Stages[] = {3, 9, 13, 20, 24, 27};
			if (Index >= UE_ARRAY_COUNT(Stages) * 2)
			{
				return true;
			}
			const int32 Stage = Stages[Index / 2];
			if (Index % 2 == 0)
			{
				Loading->ShowWaiting(EChaosImpactLoadingKind::SoloStage, []() { return -1.0f; });
				Loading->SetSoloStage(Stage);
				Test->TestTrue(TEXT("The loading screen is up"), Loading->IsShowing());
				NextAt = Now + 1.6;
			}
			else
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SoloStageQA"),
					FString::Printf(TEXT("Loading_%d.png"), Stage)), true, false);
				NextAt = Now + 0.6;
			}
			++Index;
			return false;
		}

	private:
		FAutomationTestBase* Test;
		double NextAt = 0.0;
		int32 Index = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactSoloLoadingTest, "ChaosImpact.Solo.LoadingScreen",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactSoloLoadingTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FSoloLoadingCommand(this));
	return true;
}

#endif

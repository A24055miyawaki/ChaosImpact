#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactCharacter.h"
#include "ChaosImpactPlayerController.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

namespace
{
	/**
	 * (2026-11-26, the user: two short dashes in a row with no cooldown between.) The second asked for while the first still
	 * goes follows at once (two dashes' length), a third right after waits for the cooldown, and after it a dash goes again.
	 * Run on /Game/ThirdPerson/Lvl_ThirdPerson?CITraining=1?CITargets=0?CICPUCount=0.
	 */
	class FDashChainCommand : public IAutomationLatentCommand
	{
	public:
		explicit FDashChainCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 60.0)
			{
				Test->AddError(TEXT("Timed out"));
				return true;
			}
			AChaosImpactCharacter* Player = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld())
				{
					if (const APlayerController* PC = Context.World()->GetFirstPlayerController())
					{
						Player = Cast<AChaosImpactCharacter>(PC->GetPawn());
					}
				}
			}
			const AChaosImpactPlayerController* Owner = Player ? Cast<AChaosImpactPlayerController>(Player->GetController()) : nullptr;
			if (!Player || !Owner || !Owner->IsGameplayActive() || Now - StartedAt < 4.0 || Now < NextAt)
			{
				return false;
			}
			switch (Step)
			{
			case 0:
				// Full stamina (two dashes' worth at least), standing.
				Test->TestTrue(TEXT("Stamina for two dashes"), Player->GetStamina() >= 2.0f);
				Start = Player->GetActorLocation();
				Player->StartDashForTests();
				Test->TestTrue(TEXT("The first dash goes"), Player->IsDashing());
				++Step;
				return false;
			case 1:
				// Still in the first: the second asked for now.
				Player->StartDashForTests();
				++Step;
				NextAt = Now + 0.6;
				return false;
			case 2:
			{
				const float Gone = static_cast<float>(FVector::Dist2D(Start, Player->GetActorLocation()));
				Test->TestTrue(FString::Printf(TEXT("Two dashes' length went (%.0f of %.0f)"), Gone, Player->GetDashDistanceForTests() * 2.0f),
					Gone > Player->GetDashDistanceForTests() * 1.6f);
				// A third at once: the cooldown holds it.
				Player->StartDashForTests();
				Test->TestFalse(TEXT("A third right after waits"), Player->IsDashing());
				Test->TestTrue(TEXT("...for the cooldown"), Player->GetDashReadyInSeconds() > 0.3f);
				++Step;
				NextAt = Now + 1.2;
				return false;
			}
			case 3:
				Player->StartDashForTests();
				Test->TestTrue(TEXT("After the cooldown a dash goes again"), Player->IsDashing());
				return true;
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Step = 0;
		FVector Start = FVector::ZeroVector;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactDashChainTest, "ChaosImpact.Dash.Chain",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactDashChainTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FDashChainCommand(this));
	return true;
}

#endif

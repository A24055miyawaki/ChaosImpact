#if WITH_DEV_AUTOMATION_TESTS
#include "ChaosImpactPresidentBoss.h"
#include "ChaosImpactWhiteHall.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"

// (2026-11-24) 大統領戦: the hall goes red as the President powers up at half health; knocked out, the player starts the
// room over and the President goes (unbeaten): the red must go with it. Run on
// /Game/ChaosImpact/solo/Lvl_Solo_30_WhiteBallHouse?CISolo=1?CIStage=30.
namespace
{
	class FPresidentRetryCommand : public IAutomationLatentCommand
	{
	public:
		explicit FPresidentRetryCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 90.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d (no hall or President?)"), Step));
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
			AChaosImpactWhiteHall* Hall = World ? AChaosImpactWhiteHall::Find(World) : nullptr;
			AChaosImpactPresidentBoss* Boss = nullptr;
			for (TActorIterator<AChaosImpactPresidentBoss> It(World); World && It && !Boss; ++It)
			{
				Boss = IsValid(*It) && !It->IsActorBeingDestroyed() ? *It : nullptr;
			}
			if (!Hall || Now < NextAt)
			{
				return false;
			}
			switch (Step)
			{
			case 0:
				if (!Boss)
				{
					return false;
				}
				// As at its power-up, then gone unbeaten (what the room does when the player is knocked out).
				Hall->SetAlarm(1.0f);
				Boss->Destroy();
				Step = 1;
				NextAt = Now + 0.5;
				return false;
			default:
				Test->TestEqual(TEXT("The hall's red goes out when the fight starts over"), Hall->GetAlarm(), 0.0f);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPresidentRetryTest, "ChaosImpact.Solo.PresidentRetry",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPresidentRetryTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPresidentRetryCommand(this));
	return true;
}

#endif

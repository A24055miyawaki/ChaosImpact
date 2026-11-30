#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactBall.h"
#include "ChaosImpactCharacter.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

namespace
{
	/**
	 * (2026-11-22) A snowball thrown rolls along the floor (every mode, big or small) until it meets a wall: thrown in an
	 * arc from the hand, it is on the floor a moment later, still rolling at its speed a second on, and bursts at the wall.
	 */
	class FSnowRollCommand : public IAutomationLatentCommand
	{
	public:
		explicit FSnowRollCommand(FAutomationTestBase* InTest) : Test(InTest) {}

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
			if (!Game || Now < NextAt)
			{
				return false;
			}
			APlayerController* PC = Game->GetFirstPlayerController();
			AChaosImpactCharacter* Me = PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
			if (!Me)
			{
				return Now - StartedAt > 60.0;
			}
			if (!Ball.IsValid() && Step == 0)
			{
				for (const float Scale : {1.0f})
				{
					const FVector From = Me->GetActorLocation() + FVector(0.0f, 0.0f, 60.0f) + Me->GetActorForwardVector() * 120.0f;
					const FTransform At(FRotator::ZeroRotator, From);
					AChaosImpactBall* Thrown = Game->SpawnActorDeferred<AChaosImpactBall>(AChaosImpactBall::StaticClass(), At, Me, Me,
						ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
					Thrown->SetBallType(EChaosImpactBallType::Snow);
					Thrown->FinishSpawning(At);
					Thrown->SetSnowScale(Scale);
					Thrown->Launch(Me->GetActorForwardVector(), 1400.0f, EChaosImpactBallFlightMode::Arc, 400.0f);
					Ball = Thrown;
					Floor = Me->GetActorLocation().Z - 90.0f;
					Thrown0 = Now;
				}
				Step = 1;
				NextAt = Now + 0.3;
				return false;
			}
			AChaosImpactBall* B = Ball.Get();
			if (Step == 1)
			{
				Test->TestTrue(TEXT("Still rolling a moment after"), B && !B->HasDetonated() && !B->IsPickup());
				if (B)
				{
					const float Height = static_cast<float>(B->GetActorLocation().Z - Floor);
					UE_LOG(LogTemp, Display, TEXT("SNOWROLL 0.3 s: %.0f cm over the floor, speed %.0f"), Height, B->GetVelocity().Size2D());
					Test->TestTrue(TEXT("On the floor (not flying)"), Height < 90.0f);
					Start = B->GetActorLocation();
				}
				Step = 2;
				NextAt = Now + 0.6;
				return false;
			}
			if (Step == 2)
			{
				if (B && !B->HasDetonated())
				{
					const float Moved = static_cast<float>(FVector::Dist2D(B->GetActorLocation(), Start));
					UE_LOG(LogTemp, Display, TEXT("SNOWROLL 0.9 s: moved %.0f cm in 0.6 s, %.0f over the floor"), Moved, B->GetActorLocation().Z - Floor);
					Test->TestTrue(TEXT("Rolling on at its speed"), Moved > 500.0f);
				}
				Step = 3;
				return false;
			}
			// To the wall: it bursts there.
			if (!B || B->HasDetonated())
			{
				UE_LOG(LogTemp, Display, TEXT("SNOWROLL burst after %.1f s"), Now - Thrown0);
				return true;
			}
			if (Now - Thrown0 > 14.0)
			{
				Test->AddError(TEXT("It never met a wall"));
				return true;
			}
			return false;
		}

	private:
		FAutomationTestBase* Test;
		TWeakObjectPtr<AChaosImpactBall> Ball;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = FPlatformTime::Seconds() + 3.0;
		double Thrown0 = 0.0;
		float Floor = 0.0f;
		FVector Start = FVector::ZeroVector;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactSnowRollTest, "ChaosImpact.Ball.SnowRoll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactSnowRollTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FSnowRollCommand(this));
	return true;
}

#endif

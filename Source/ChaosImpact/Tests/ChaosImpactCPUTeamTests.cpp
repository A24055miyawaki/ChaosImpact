#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpact.h"
#include "ChaosImpactCPUController.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameMode.h"
#include "ChaosImpactGameState.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"

namespace
{
	/**
	 * (2026-11-23, the user: in team battles the CPUs should work together.) Four CPUs in two teams of two, the player
	 * only watching (?CITraining=1?CIVersus=1?CIMatch=1?CIMatchCPU=4?CITeams=2?CISpectate=1, -CIMatchSeconds=200): for a
	 * minute, how often the two of a team are after the same opponent, and from how far apart (the angle at that opponent)
	 * they come at them.
	 */
	class FCPUTeamCommand : public IAutomationLatentCommand
	{
	public:
		explicit FCPUTeamCommand(FAutomationTestBase* InTest) : Test(InTest) {}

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
			const AChaosImpactGameState* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
			if (Now - StartedAt > 300.0)
			{
				Test->AddError(TEXT("The match never got going."));
				return true;
			}
			if (!Match || Match->Phase != EChaosImpactOnlinePhase::Match)
			{
				// (The teams as they were drawn: confirmed once, as the team screen would.)
				if (Match && Match->bVersusMatch && !bConfirmed && Now - StartedAt > 30.0)
				{
					if (AChaosImpactGameMode* GM = World->GetAuthGameMode<AChaosImpactGameMode>())
					{
						bConfirmed = true;
						GM->ConfirmTeamsAndStart();
					}
				}
				return false;
			}
			if (PlayStartedAt <= 0.0)
			{
				PlayStartedAt = Now;
				Test->TestTrue(TEXT("A team battle"), Match->Rules.IsTeamBattle());
			}
			if (Now < NextSampleAt)
			{
				return false;
			}
			NextSampleAt = Now + 0.25;
			TArray<AChaosImpactCPUController*> Brains;
			for (TActorIterator<AChaosImpactCPUController> It(World); It; ++It)
			{
				Brains.Add(*It);
			}
			for (int32 A = 0; A < Brains.Num(); ++A)
			{
				for (int32 B = A + 1; B < Brains.Num(); ++B)
				{
					const AChaosImpactCharacter* PawnA = Cast<AChaosImpactCharacter>(Brains[A]->GetPawn());
					const AChaosImpactCharacter* PawnB = Cast<AChaosImpactCharacter>(Brains[B]->GetPawn());
					if (!PawnA || !PawnB || PawnA->IsEliminated() || PawnB->IsEliminated() || !AChaosImpactGameState::AreTeammates(World, PawnA, PawnB))
					{
						continue;
					}
					++Samples;
					const AChaosImpactCharacter* TargetA = Brains[A]->GetCurrentTarget();
					if (TargetA && TargetA == Brains[B]->GetCurrentTarget())
					{
						++Shared;
						const FVector At = TargetA->GetActorLocation();
						const float Cos = static_cast<float>(FVector::DotProduct((PawnA->GetActorLocation() - At).GetSafeNormal2D(),
							(PawnB->GetActorLocation() - At).GetSafeNormal2D()));
						AngleSum += FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Cos, -1.0f, 1.0f)));
					}
				}
			}
			if (Now - PlayStartedAt < 60.0)
			{
				return false;
			}
			const float SharedShare = Samples > 0 ? static_cast<float>(Shared) / Samples : 0.0f;
			const float Angle = Shared > 0 ? AngleSum / Shared : 0.0f;
			const FString Line = FString::Printf(TEXT("CPU team: after the same opponent %.0f%% of the time, %.0f degrees apart round them on average"),
				SharedShare * 100.0f, Angle);
			UE_LOG(LogChaosImpact, Log, TEXT("%s"), *Line);
			Test->AddInfo(Line);
			Test->TestTrue(TEXT("Teammates mostly after the same opponent"), SharedShare > 0.5f);
			Test->TestTrue(TEXT("...from different sides"), Angle > 45.0f);
			return true;
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double PlayStartedAt = 0.0;
		double NextSampleAt = 0.0;
		bool bConfirmed = false;
		int32 Samples = 0;
		int32 Shared = 0;
		float AngleSum = 0.0f;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactCPUTeamTest, "ChaosImpact.Versus.CPUTeamwork",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactCPUTeamTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FCPUTeamCommand(this));
	return true;
}

#endif

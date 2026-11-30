#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpact.h"
#include "ChaosImpactCPUController.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactHazardZone.h"
#include "ChaosImpactPlayerController.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"

namespace
{
	/**
	 * (2026-11-23, the user: CPUs were weak against burning ground and black holes.) On a local VS level with one player
	 * and one CPU (?CITraining=1?CIMatch=1?CIMatchCPU=1, -CIMatchSeconds=600): at each strength in turn, a fire and a
	 * black hole are set off (the player's) right where the CPU stands, six times each; counted is how long the CPU stays
	 * in it (fire: in its reach; black hole: in its burning middle).
	 */
	class FCPUHazardCommand : public IAutomationLatentCommand
	{
	public:
		explicit FCPUHazardCommand(FAutomationTestBase* InTest) : Test(InTest) {}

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
			if (Now - StartedAt > 420.0)
			{
				Test->AddError(TEXT("Took too long."));
				return true;
			}
			if (!Match || Match->Phase != EChaosImpactOnlinePhase::Match)
			{
				return false;
			}
			AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController());
			AChaosImpactCharacter* Player = PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
			AChaosImpactCPUController* Brain = nullptr;
			for (TActorIterator<AChaosImpactCPUController> It(World); It; ++It)
			{
				Brain = *It;
			}
			AChaosImpactCharacter* CPU = Brain ? Cast<AChaosImpactCharacter>(Brain->GetPawn()) : nullptr;
			if (!Player || !CPU)
			{
				return false;
			}
			static const int32 Levels[] = {ChaosImpactMatch::CPULevelWeak, ChaosImpactMatch::CPULevelNormal, ChaosImpactMatch::CPULevelStrong};
			constexpr int32 Trials = 12;
			if (Level >= UE_ARRAY_COUNT(Levels))
			{
				return true;
			}
			if (Trial < 0)
			{
				Brain->SetDifficulty(Levels[Level]);
				Trial = 0;
				NextAt = Now + 2.0;
				return false;
			}
			const bool bBlack = Trial % 2 == 1;
			const float Body = CPU->GetCapsuleComponent()->GetScaledCapsuleRadius();
			if (PlacedAt > 0.0)
			{
				// In it still?
				const float Distance = static_cast<float>(FVector::Dist2D(CPU->GetActorLocation(), PlacedWhere));
				const bool bIn = bBlack ? Distance < AChaosImpactHazardZone::BlackHoleBurnRadius + Body + 40.0f
					: Distance < AChaosImpactHazardZone::FireRadius + Body;
				if (!bIn || Now - PlacedAt > 6.0 || CPU->IsEliminated())
				{
					const float Stayed = static_cast<float>(Now - PlacedAt);
					(bBlack ? Black : Fire)[Level].Add(Stayed);
					PlacedAt = 0.0;
					NextAt = Now + 3.5;
					if (++Trial >= Trials)
					{
						++Level;
						Trial = -1;
					}
				}
				if (Level >= UE_ARRAY_COUNT(Levels))
				{
					Report();
					return true;
				}
				return false;
			}
			if (Now < NextAt || CPU->IsDashing())
			{
				return false;
			}
			// Right where it stands (a black hole a little to one side, so its pull is felt from the start).
			PlacedWhere = CPU->GetActorLocation() - FVector(0.0f, 0.0f, CPU->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - 4.0f);
			if (bBlack)
			{
				PlacedWhere += CPU->GetActorRightVector() * 60.0f;
			}
			AChaosImpactHazardZone::Detonate(World, bBlack ? EChaosImpactBallType::Black : EChaosImpactBallType::Fire, PlacedWhere, Player, nullptr);
			PlacedAt = Now;
			return false;
		}

	private:
		void Report()
		{
			static const TCHAR* Names[] = {TEXT("よわい"), TEXT("ふつう"), TEXT("つよい")};
			for (int32 Index = 0; Index < 3; ++Index)
			{
				const auto Mean = [](const TArray<float>& Values)
				{
					float Sum = 0.0f;
					for (const float Value : Values) { Sum += Value; }
					return Values.IsEmpty() ? 0.0f : Sum / Values.Num();
				};
				const FString Line = FString::Printf(TEXT("CPU hazards %s: in fire %.2f s on average (%d), in a black hole's middle %.2f s (%d)"), Names[Index],
					Mean(Fire[Index]), Fire[Index].Num(), Mean(Black[Index]), Black[Index].Num());
				UE_LOG(LogChaosImpact, Log, TEXT("%s"), *Line);
				Test->AddInfo(Line);
				if (Index >= 1)
				{
					Test->TestTrue(FString::Printf(TEXT("%s: out of fire in under 1.2 s"), Names[Index]), Mean(Fire[Index]) < 1.2f);
					Test->TestTrue(FString::Printf(TEXT("%s: out of a black hole's middle in under 1.5 s"), Names[Index]), Mean(Black[Index]) < 1.5f);
				}
			}
		}

		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		double PlacedAt = 0.0;
		FVector PlacedWhere = FVector::ZeroVector;
		int32 Level = 0;
		int32 Trial = -1;
		TArray<float> Fire[3];
		TArray<float> Black[3];
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactCPUHazardTest, "ChaosImpact.Versus.CPUHazards",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactCPUHazardTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FCPUHazardCommand(this));
	return true;
}

#endif

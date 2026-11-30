// バトルロイヤル (2026-11-25, the user): CPUs use the heal ball too (fetch it hurt, set it down, stand on it), and anyone
// is healed by anyone's spot (an opponent's too).
#if WITH_DEV_AUTOMATION_TESTS
#include "ChaosImpactBall.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactCPUController.h"
#include "ChaosImpactGadget.h"
#include "ChaosImpactGameMode.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactPlayerController.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	class FRoyaleCpuHeal : public IAutomationLatentCommand
	{
	public:
		explicit FRoyaleCpuHeal(FAutomationTestBase* T) : Test(T) {}
		bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - Started > 150.0) { Test->AddError(FString::Printf(TEXT("Royale CPU heal timeout at step %d"), Step)); return true; }
			UWorld* World = nullptr;
			for (const auto& C : GEngine->GetWorldContexts()) { if (C.World() && C.World()->IsGameWorld()) { World = C.World(); break; } }
			auto* Mode = World ? World->GetAuthGameMode<AChaosImpactGameMode>() : nullptr;
			auto* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
			auto* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			if (!Mode || !Match || !PC || Now < NextAt) { return false; }
			const auto Shot = [](const TCHAR* Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("RoyaleQA"), Name), true, false);
			};
			const auto HealSpots = [World](const APawn* From) -> AChaosImpactGadget*
			{
				for (TActorIterator<AChaosImpactGadget> It(World); It; ++It)
				{
					if (It->IsHeal() && !It->HasEnded() && (!From || It->GetSourcePawn() == From)) { return *It; }
				}
				return nullptr;
			};
			switch (Step)
			{
			case 0:
			{
				PC->ResumeGameplay();
				FChaosImpactMatchRules Rules;
				Rules.bBattleRoyale = true;
				Rules.TeamCount = 0;
				Rules.CPUCount = 2;
				Rules.StageIndex = 0;
				Mode->ConfigureVersusMatch(Rules);
				Step = 1;
				return false;
			}
			case 1:
			{
				if (Match->Phase != EChaosImpactOnlinePhase::Match || Match->GetPhaseElapsedSeconds() < 1.0f) { return false; }
				AChaosImpactCharacter* Own = Cast<AChaosImpactCharacter>(PC->GetPawn());
				for (TActorIterator<AChaosImpactCPUController> It(World); It; ++It)
				{
					AChaosImpactCharacter* Pawn = Cast<AChaosImpactCharacter>(It->GetPawn());
					if (!Pawn) { continue; }
					if (!Healer.IsValid()) { Healer = Pawn; HealerBrain = *It; continue; }
					// The other CPU stands still (it would only confuse what is watched).
					Other = Pawn;
					It->SetActorTickEnabled(false);
					Pawn->SetTrainingMenuFrozen(true);
				}
				if (!Own || !Healer.IsValid() || !Other.IsValid()) { Test->AddError(TEXT("Need the player and two CPUs")); return true; }
				Own->SetTrainingMenuFrozen(true);
				// Healer: hurt by two; a heal ball lying a little way off.
				Healer->LoseHealthToStage(2.0f);
				HealthBefore = Healer->GetHealth();
				const FVector Dir = Healer->GetActorForwardVector().GetSafeNormal2D();
				const float Half = Healer->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
				const FVector At = Healer->GetActorLocation() + Dir * 450.0f - FVector(0.0f, 0.0f, Half - 40.0f);
				const FTransform Where(FRotator::ZeroRotator, At);
				AChaosImpactBall* Ball = World->SpawnActorDeferred<AChaosImpactBall>(AChaosImpactBall::StaticClass(), Where, nullptr, nullptr,
					ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
				Ball->SetBallType(EChaosImpactBallType::Heal);
				Ball->FinishSpawning(Where);
				Ball->MakePickup();
				HealBall = Ball;
				UE_LOG(LogTemp, Log, TEXT("ROYALEHEAL test: %s at %.0f HP, heal ball at %s"), *Healer->GetName(), HealthBefore, *At.ToCompactString());
				StepAt = Now;
				Step = 2;
				return false;
			}
			case 2:
			{
				// Fetched, set down, stood on, healed.
				if (!Healer.IsValid()) { Test->AddError(TEXT("The healer is gone")); return true; }
				bPickedUp |= !HealBall.IsValid() || !HealBall->IsPickup();
				for (int32 Slot = 0; Slot < Healer->GetCarriedBallCount(); ++Slot)
				{
					bHeld |= Healer->GetCarriedBallType(Slot) == EChaosImpactBallType::Heal;
				}
				if (const AChaosImpactGadget* Spot = HealSpots(Healer.Get()))
				{
					if (!bSpotSeen)
					{
						bSpotSeen = true;
						SpotDistance = static_cast<float>(FVector::Dist2D(Spot->GetActorLocation(), Healer->GetActorLocation()));
						Shot(TEXT("CpuHeal_Spot.png"));
					}
				}
				if (Healer->GetHealth() > HealthBefore + 0.5f)
				{
					Test->TestTrue(TEXT("The hurt CPU picked the heal ball up"), bPickedUp && bHeld);
					Test->TestTrue(TEXT("…set it down near itself (not thrown at anyone)"), bSpotSeen && SpotDistance < 700.0f);
					Test->TestEqual(TEXT("…and was healed by 1 on it"), Healer->GetHealth(), HealthBefore + 1.0f);
					UE_LOG(LogTemp, Log, TEXT("ROYALEHEAL CPU healed after %.1f s"), Now - StepAt);
					Shot(TEXT("CpuHeal_Healed.png"));
					Step = 3;
					return false;
				}
				if (Now - StepAt > 30.0)
				{
					Test->AddError(FString::Printf(TEXT("The CPU did not heal: picked %d held %d spot %d HP %.0f"), bPickedUp, bHeld, bSpotSeen,
						Healer->GetHealth()));
					return true;
				}
				return false;
			}
			case 3:
			{
				// An opponent's spot heals the player too: the other CPU's spot at the player's feet.
				if (HealerBrain.IsValid()) { HealerBrain->SetActorTickEnabled(false); }
				if (Healer.IsValid()) { Healer->SetTrainingMenuFrozen(true); }
				AChaosImpactCharacter* Own = Cast<AChaosImpactCharacter>(PC->GetPawn());
				if (!Own || !Other.IsValid()) { Test->AddError(TEXT("Player or opponent gone")); return true; }
				Own->LoseHealthToStage(1.0f);
				OwnBefore = Own->GetHealth();
				FVector Floor;
				if (!AChaosImpactGadget::FindFloor(World, Own->GetActorLocation(), Floor))
				{
					Test->AddError(TEXT("No floor under the player"));
					return true;
				}
				AChaosImpactGadget::Place(World, EChaosImpactBallType::Heal, Floor, Own->GetActorForwardVector(), Other.Get());
				StepAt = Now;
				Step = 4;
				return false;
			}
			case 4:
			{
				AChaosImpactCharacter* Own = Cast<AChaosImpactCharacter>(PC->GetPawn());
				if (Own && Own->GetHealth() > OwnBefore + 0.5f)
				{
					Test->TestEqual(TEXT("An opponent's heal spot heals the player in a royale"), Own->GetHealth(), OwnBefore + 1.0f);
					return true;
				}
				if (Now - StepAt > 6.0)
				{
					Test->AddError(FString::Printf(TEXT("The player was not healed on the opponent's spot (HP %.0f)"), Own ? Own->GetHealth() : -1.0f));
					return true;
				}
				return false;
			}
			default:
				return true;
			}
		}
	private:
		FAutomationTestBase* Test;
		double Started = FPlatformTime::Seconds(), NextAt = 0.0, StepAt = 0.0;
		int32 Step = 0;
		TWeakObjectPtr<AChaosImpactCharacter> Healer, Other;
		TWeakObjectPtr<AChaosImpactCPUController> HealerBrain;
		TWeakObjectPtr<AChaosImpactBall> HealBall;
		float HealthBefore = 0.0f, OwnBefore = 0.0f, SpotDistance = 0.0f;
		bool bPickedUp = false, bHeld = false, bSpotSeen = false;
	};
}

namespace
{
	// (2026-11-25, the user) Only CPUs left alive: the match can be skipped straight to the results.
	class FRoyaleSkipCpuOnly : public IAutomationLatentCommand
	{
	public:
		explicit FRoyaleSkipCpuOnly(FAutomationTestBase* T) : Test(T) {}
		bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - Started > 120.0) { Test->AddError(FString::Printf(TEXT("Royale skip timeout at step %d"), Step)); return true; }
			UWorld* World = nullptr;
			for (const auto& C : GEngine->GetWorldContexts()) { if (C.World() && C.World()->IsGameWorld()) { World = C.World(); break; } }
			auto* Mode = World ? World->GetAuthGameMode<AChaosImpactGameMode>() : nullptr;
			auto* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
			auto* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			if (!Mode || !Match || !PC || Now < NextAt) { return false; }
			switch (Step)
			{
			case 0:
			{
				PC->ResumeGameplay();
				FChaosImpactMatchRules Rules;
				Rules.bBattleRoyale = true;
				Rules.TeamCount = 0;
				Rules.CPUCount = 2;
				Rules.StageIndex = 1;
				Mode->ConfigureVersusMatch(Rules);
				Step = 1;
				return false;
			}
			case 1:
			{
				if (Match->Phase != EChaosImpactOnlinePhase::Match || Match->GetPhaseElapsedSeconds() < 1.0f) { return false; }
				// The CPUs stand still (their health stays as set): one of them a point down.
				bool bFirst = true;
				for (TActorIterator<AChaosImpactCPUController> It(World); It; ++It)
				{
					It->SetActorTickEnabled(false);
					if (AChaosImpactCharacter* Pawn = Cast<AChaosImpactCharacter>(It->GetPawn()))
					{
						Pawn->SetTrainingMenuFrozen(true);
						// (Balls in hand: the watched one's holder shows them in the spectator's HUD.)
						Pawn->GiveContestedPickup(EChaosImpactBallType::Fire);
						Pawn->GiveContestedPickup(EChaosImpactBallType::Normal);
						if (bFirst) { Pawn->LoseHealthToStage(1.0f); Hurt = Pawn->GetPlayerState(); bFirst = false; }
						else { Whole = Pawn->GetPlayerState(); }
					}
				}
				Test->TestFalse(TEXT("With a person alive it cannot be skipped"), Match->CanSkipRoyale(PC));
				if (AChaosImpactCharacter* Own = Cast<AChaosImpactCharacter>(PC->GetPawn())) { Own->EliminateFromBattleRoyale(); }
				StepAt = Now;
				Step = 2;
				return false;
			}
			case 2:
			{
				if (!Match->Royale.bOnlyCPUsLeft || !Match->CanSkipRoyale(PC))
				{
					if (Now - StepAt > 8.0) { Test->AddError(TEXT("Only CPUs left, but no skip offered")); return true; }
					return false;
				}
				if (!bShot)
				{
					// The call over the 観戦中 plate (after the place card has gone).
					bShot = true;
					NextAt = Now + 3.6;
					return false;
				}
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("RoyaleQA"), TEXT("Skip_Offer.png")), true, false);
				NextAt = Now + 0.5;
				Step = 3;
				return false;
			}
			case 3:
			{
				PC->RequestRoyaleSkip();
				Test->TestTrue(TEXT("Skipping finishes the royale at once"), Match->Royale.bFinished);
				Test->TestFalse(TEXT("No sudden death on a skip"), Match->Royale.bSuddenDeath);
				const auto* HurtEntry = Match->GetRoyaleEntry(Hurt.Get());
				const auto* WholeEntry = Match->GetRoyaleEntry(Whole.Get());
				const auto* OwnEntry = Match->GetRoyaleEntry(PC->PlayerState);
				Test->TestTrue(TEXT("The CPU with more health wins"), WholeEntry && WholeEntry->Place == 1);
				Test->TestTrue(TEXT("The hurt CPU is second"), HurtEntry && HurtEntry->Place == 2);
				Test->TestTrue(TEXT("The player out first is third"), OwnEntry && OwnEntry->Place == 3);
				StepAt = Now;
				Step = 4;
				return false;
			}
			case 4:
				if (Match->Phase == EChaosImpactOnlinePhase::Results) { return true; }
				if (Now - StepAt > 10.0) { Test->AddError(TEXT("No results after the skip")); return true; }
				return false;
			default:
				return true;
			}
		}
	private:
		FAutomationTestBase* Test;
		double Started = FPlatformTime::Seconds(), NextAt = 0.0, StepAt = 0.0;
		int32 Step = 0;
		bool bShot = false;
		TWeakObjectPtr<APlayerState> Hurt, Whole;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoyaleSkipCpuOnlyTest, "ChaosImpact.BattleRoyale.SkipCpuOnly",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FRoyaleSkipCpuOnlyTest::RunTest(const FString&) { ADD_LATENT_AUTOMATION_COMMAND(FRoyaleSkipCpuOnly(this)); return true; }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoyaleCpuHealTest, "ChaosImpact.BattleRoyale.CpuHeal",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FRoyaleCpuHealTest::RunTest(const FString&) { ADD_LATENT_AUTOMATION_COMMAND(FRoyaleCpuHeal(this)); return true; }
#endif

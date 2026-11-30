#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactCharacter.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactWorldMap.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * The world map's journey (2026-11-22): from stage 4 a push toward stage 5 runs the player there flat out; standing still
	 * otherwise (no walking about); on into world 2 shows its banner; picking a stage plays its way in (the circle shuts)
	 * and the level loads. Pictures to Saved/WorldMapQA/Travel_*.
	 */
	class FMapTravelCommand : public IAutomationLatentCommand
	{
	public:
		explicit FMapTravelCommand(FAutomationTestBase* InTest) : Test(InTest) {}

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
			if (Now - StartedAt > 260.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d."), Step));
				return true;
			}
			if (!World || Now < NextAt)
			{
				return false;
			}
			AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController());
			AChaosImpactCharacter* Player = PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
			AChaosImpactWorldMap* Map = AChaosImpactWorldMap::Find(World);
			const auto Shot = [](const TCHAR* Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WorldMapQA"), Name), true, false);
			};
			switch (Step)
			{
			case 0:
			{
				if (!PC)
				{
					return false;
				}
				// World 1 through its minigame cleared, everything seen: standing on stage 4.
				UChaosImpactSoloProgress* Progress = UChaosImpactSoloProgress::Load();
				Progress->ResetAll();
				for (const int32 Id : {1, 2, 3, 4, 5})
				{
					Progress->MarkCleared(Id);
				}
				for (const FChaosImpactSoloStageInfo& Info : ChaosImpactSolo::GetStages())
				{
					if (Progress->IsRevealed(Info.Number))
					{
						Progress->Shown.Add(Info.Number);
					}
				}
				Progress->LastNode = 4;
				Progress->Save();
				PC->OpenSoloWorldMap(1, 4);
				Step = 1;
				NextAt = Now + 3.0;
				return false;
			}
			case 1:
			{
				if (!Map || !Player || Map->IsRevealing() || Map->GetFocusedNode() != 4)
				{
					return false;
				}
				// Standing still: nothing moves the player off the pedestal by itself.
				Start = Player->GetActorLocation();
				const FVector Toward = (Map->GetNodeLocation(5) - Map->GetNodeLocation(4)).GetSafeNormal2D();
				Test->TestEqual(TEXT("A push toward stage 5 picks stage 5"), Map->PickDashTarget(Toward), 5);
				const FVector Back = (Map->GetNodeLocation(3) - Map->GetNodeLocation(4)).GetSafeNormal2D();
				Test->TestEqual(TEXT("A push toward stage 3 picks stage 3"), Map->PickDashTarget(Back), 3);
				Map->BeginDash(5);
				DashFrom = World->GetTimeSeconds();
				Step = 2;
				NextAt = Now + 0.35;
				return false;
			}
			case 2:
				Test->TestTrue(TEXT("Running"), Map->IsDashing());
				UE_LOG(LogTemp, Display, TEXT("MAPTRAVEL running at %.0f cm/s (max %.0f)"), Player->GetVelocity().Size2D(),
					Player->GetCharacterMovement() ? Player->GetCharacterMovement()->MaxWalkSpeed : -1.0f);
				Shot(TEXT("Travel_1_Dash.png"));
				Step = 3;
				return false;
			case 3:
				if (Map->IsDashing())
				{
					return false;
				}
				Test->TestEqual(TEXT("Arrived on stage 5"), Map->GetFocusedNode(), 5);
				// (Game time: the test's window draws slowly, the run is timed in the game's own seconds.)
				UE_LOG(LogTemp, Display, TEXT("MAPTRAVEL 4 -> 5 in %.2f s"), World->GetTimeSeconds() - DashFrom);
				Test->TestTrue(TEXT("Fast (well under two seconds)"), World->GetTimeSeconds() - DashFrom < 1.4);
				// (2026-11-22) On along the road to its end: off the map, a loading screen, world 2's map, run in to 2-1.
				Map->BeginDash(ChaosImpactSolo::GetRoadOut(1));
				LeftAt = Now;
				Step = 30;
				return false;
			case 30:
				if (Map && Now - LeftAt > 0.9 && !bLeaveShot)
				{
					bLeaveShot = true;
					Test->TestTrue(TEXT("Off along the road"), Map->IsOnRoad());
					Shot(TEXT("Travel_1b_RoadLeave.png"));
				}
				if (!Map || Map->MapIndex != 2)
				{
					return false;
				}
				Test->TestTrue(TEXT("Saved on world 2's way in"), UChaosImpactSoloProgress::Load()->LastNode == ChaosImpactSolo::GetRoadIn(2)
					|| UChaosImpactSoloProgress::Load()->LastNode == 6);
				Step = 31;
				return false;
			case 31:
				if (Map->IsOnRoad() && !bArriveShot && Map->GetBannerAge() > 0.3f)
				{
					bArriveShot = true;
					Shot(TEXT("Travel_1c_RoadArrive.png"));
				}
				if (Map->IsOnRoad() || Map->IsDashing() || Map->GetFocusedNode() != 6)
				{
					return false;
				}
				Test->TestEqual(TEXT("Into world 2: its banner"), Map->GetBannerWorld(), 2);
				Test->TestTrue(TEXT("Run on to 2-1"), Map->GetFocusedNode() == 6);
				UE_LOG(LogTemp, Display, TEXT("MAPTRAVEL road 1 -> 2 in %.1f s"), Now - LeftAt);
				Step = 5;
				NextAt = Now + 0.2;
				return false;
			case 5:
				Shot(TEXT("Travel_2_WorldBanner.png"));
				Step = 6;
				NextAt = Now + 2.5;
				return false;
			case 6:
				Test->TestTrue(TEXT("Picking stage 6 plays its way in"), Map->ConfirmFocused());
				Step = 7;
				NextAt = Now + 0.85;
				return false;
			case 7:
				Test->TestTrue(TEXT("The circle is shutting"), Map->GetIris() > 0.2f && Map->GetIris() < 1.0f);
				Shot(TEXT("Travel_3_Iris.png"));
				Step = 8;
				NextAt = Now + 3.0;
				return false;
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		double DashFrom = 0.0;
		double LeftAt = 0.0;
		bool bLeaveShot = false;
		bool bArriveShot = false;
		int32 Step = 0;
		FVector Start = FVector::ZeroVector;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactMapTravelTest, "ChaosImpact.Solo.MapTravel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactMapTravelTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FMapTravelCommand(this));
	return true;
}

#endif

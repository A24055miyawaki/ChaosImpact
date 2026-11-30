#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactCharacter.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloBowling.h"
#include "ChaosImpactSoloRings.h"
#include "ChaosImpactSoloBilliards.h"
#include "ChaosImpactSoloLavaCrossing.h"
#include "ChaosImpactSoloFactory.h"
#include "ChaosImpactSoloMinigame.h"
#include "Camera/CameraActor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "ShaderCompiler.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * A world's minigame (solo X-4), run on its own level (…?CISolo=1?CIStage=9): pictures (the start in the game's camera,
	 * a wide view, the game going on), a try lost and begun again, then the game played through to the win by the test
	 * (each game its own way) and the stage cleared. Pictures go to Saved/SoloStageQA/<level>.
	 */
	class FSoloMinigameCommand : public IAutomationLatentCommand
	{
	public:
		explicit FSoloMinigameCommand(FAutomationTestBase* InTest) : Test(InTest) {}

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
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			AChaosImpactCharacter* Player = PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
			if (Now - StartedAt > 400.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d."), Step));
				return true;
			}
			if (!World || !Player || Now < NextAt)
			{
				return false;
			}
			AChaosImpactSoloMinigame* Game = GamePtr.Get();
			const FString Folder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SoloStageQA"), World->GetMapName().Replace(TEXT("UEDPIE_0_"), TEXT("")));
			const auto Shot = [&Folder](const FString& Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder, Name), true, false);
			};
			const auto LookAt = [World, PC, this](const FVector& Target, const FVector& From)
			{
				if (!Camera.IsValid())
				{
					Camera = World->SpawnActor<ACameraActor>(From, FRotator::ZeroRotator);
				}
				if (ACameraActor* View = Camera.Get())
				{
					View->SetActorLocation(From);
					View->SetActorRotation((Target - From).Rotation());
					PC->SetViewTarget(View);
				}
			};
			switch (Step)
			{
			case 0:
				if (!PC->IsGameplayActive())
				{
					return false;
				}
				for (TActorIterator<AChaosImpactSoloMinigame> It(World); It; ++It)
				{
					GamePtr = *It;
				}
				Test->TestTrue(TEXT("The stage has its minigame"), GamePtr.IsValid());
				if (!GamePtr.IsValid())
				{
					return true;
				}
				if (GShaderCompilingManager)
				{
					GShaderCompilingManager->FinishAllCompilation();
				}
				Step = 1;
				NextAt = Now + 2.5;
				return false;
			case 1:
				Test->TestEqual(TEXT("The first try is on"), Game->GetTries(), 1);
				Test->TestTrue(TEXT("The player starts at its start"), FVector::Dist2D(Player->GetActorLocation(), Game->GetStartPoint()) < 300.0f);
				Shot(TEXT("1_Start.png"));
				Step = 2;
				NextAt = Now + 0.4;
				return false;
			case 2:
			{
				FVector Marker;
				const FVector Target = Game->GetNextMarker(Marker) ? Marker : Game->GetActorLocation();
				const FVector Middle = (Game->GetStartPoint() + Target) * 0.5f;
				const FVector Back = (Game->GetStartPoint() - Target).GetSafeNormal2D();
				LookAt(Middle, Game->GetStartPoint() + Back * 1800.0f + FVector(0.0f, 0.0f, 2600.0f));
				Step = 3;
				NextAt = Now + 1.2;
				return false;
			}
			case 3:
				Shot(TEXT("2_Wide.png"));
				Step = 4;
				NextAt = Now + 0.4;
				return false;
			case 4:
				PC->SetViewTarget(Player);
				// A try lost: the word, then the next try.
				Game->LoseForTests();
				Step = 5;
				NextAt = Now + 2.6;
				return false;
			case 5:
				Test->TestEqual(TEXT("A lost try begins again"), Game->GetTries(), 2);
				Test->TestEqual(TEXT("From nothing"), Game->GetDone(), 0);
				Step = 6;
				NextAt = Now + 0.5;
				return false;
			case 6:
				// Played through, each game its own way.
				if (Game->IsFinished())
				{
					Step = 7;
					NextAt = Now + 1.0;
					return false;
				}
				Play(Game, Player, Now);
				return false;
			case 7:
				Test->TestTrue(TEXT("Won: the stage is cleared"), PC->GetSoloClearedAt() >= 0.0);
				Shot(TEXT("4_Cleared.png"));
				Step = 8;
				NextAt = Now + 0.6;
				return false;
			default:
				return true;
			}
		}

	private:
		void Play(AChaosImpactSoloMinigame* Game, AChaosImpactCharacter* Player, const double Now)
		{
			if (AChaosImpactSoloBowling* Bowling = Cast<AChaosImpactSoloBowling>(Game))
			{
				// Big balls straight down the middle (a little off it on a second throw at what is left).
				if (!Bowling->IsRolling() && Bowling->MayRollForTests())
				{
					if (Moves == 1)
					{
						FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SoloStageQA"),
							Game->GetWorld()->GetMapName(), TEXT("3_Playing.png")), true, false);
					}
					const FVector From = Bowling->GetActorTransform().TransformPosition(FVector(-300.0f, Moves % 2 ? 60.0f : 0.0f, 100.0f));
					Bowling->RollForTests(From, Bowling->GetActorForwardVector(), 130.0f);
					++Moves;
					Test->TestTrue(TEXT("Not too many throws"), Moves < 12);
				}
				NextAt = Now + 0.5;
				return;
			}
			if (AChaosImpactSoloRings* Rings = Cast<AChaosImpactSoloRings>(Game))
			{
				// Through the next ring (straight through its middle), then at the bell; a miss first (round the ring).
				const TArray<AChaosImpactSoloRings::FRing>& All = AChaosImpactSoloRings::GetRings();
				const int32 Next = Rings->GetNextRing();
				if (Moves == 0)
				{
					const FVector Side = FRotator(0.0f, All[0].Yaw + 90.0f, 0.0f).Vector() * 400.0f;
					const FVector Through = FRotator(0.0f, All[0].Yaw, 0.0f).Vector() * 300.0f;
					Rings->FlyForTests(Rings->GetActorTransform().TransformPosition(All[0].Centre + Side - Through),
						Rings->GetActorTransform().TransformPosition(All[0].Centre + Side + Through));
					Test->TestEqual(TEXT("Round a ring is not through it"), Rings->GetNextRing(), 0);
				}
				else if (All.IsValidIndex(Next))
				{
					const FVector Through = FRotator(0.0f, All[Next].Yaw, 0.0f).Vector() * 300.0f;
					Rings->FlyForTests(Rings->GetActorTransform().TransformPosition(All[Next].Centre - Through),
						Rings->GetActorTransform().TransformPosition(All[Next].Centre + Through));
					Test->TestEqual(TEXT("Through the ring"), Rings->GetNextRing(), Next + 1);
					if (Next == 3)
					{
						FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SoloStageQA"),
							Game->GetWorld()->GetMapName(), TEXT("3_Playing.png")), true, false);
					}
				}
				else
				{
					const FVector Bell = AChaosImpactSoloRings::GetBellCentre();
					Rings->FlyForTests(Rings->GetActorTransform().TransformPosition(Bell - FVector(400.0f, 0.0f, 0.0f)),
						Rings->GetActorTransform().TransformPosition(Bell + FVector(50.0f, 0.0f, 0.0f)));
				}
				++Moves;
				NextAt = Now + 0.6;
				return;
			}
			if (AChaosImpactSoloBilliards* Billiards = Cast<AChaosImpactSoloBilliards>(Game))
			{
				// A throw straight up the middle (the statue there and the bumper's), then straight at each one left.
				const TArray<FVector2D>& Statues = AChaosImpactSoloBilliards::GetStatues();
				const FTransform Frame = Billiards->GetActorTransform();
				TArray<FVector> Path;
				Path.Add(Frame.TransformPosition(FVector(-AChaosImpactSoloBilliards::RinkHalfX, 0.0f, 140.0f)));
				if (Moves == 0)
				{
					Path.Add(Frame.TransformPosition(FVector(1000.0f, 0.0f, 140.0f)));
				}
				else
				{
					for (int32 Index = 0; Index < Statues.Num(); ++Index)
					{
						if (Billiards->IsStatueStanding(Index))
						{
							Path.Add(Frame.TransformPosition(FVector(Statues[Index], 140.0f)));
						}
					}
				}
				const int32 Before = Billiards->GetDone();
				Billiards->FlyForTests(Path);
				Test->TestTrue(TEXT("A throw shatters statues"), Billiards->GetDone() > Before || Billiards->IsFinished());
				if (Moves == 0)
				{
					FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SoloStageQA"),
						Game->GetWorld()->GetMapName(), TEXT("3_Playing.png")), true, false);
				}
				++Moves;
				NextAt = Now + 1.0;
				return;
			}
			if (AChaosImpactSoloLavaCrossing* Lava = Cast<AChaosImpactSoloLavaCrossing>(Game))
			{
				const TArray<FVector>& Islands = AChaosImpactSoloLavaCrossing::GetIslands();
				const FTransform Frame = Lava->GetActorTransform();
				const int32 From = Lava->GetReached();
				if (Moves == 0)
				{
					// A step off into the lava: one health less, back on the start island.
					const float Before = Player->GetHealth();
					Player->SetActorLocation(Frame.TransformPosition(FVector(900.0f, -900.0f, -300.0f)), false, nullptr, ETeleportType::TeleportPhysics);
					Lava->Tick(0.01f);
					Test->TestTrue(TEXT("The lava costs health"), Player->GetHealth() < Before);
					++Moves;
					NextAt = Now + 1.0;
					return;
				}
				if (Moves % 2 == 1)
				{
					// Ice on the lava between here and the next island.
					const FVector A(Islands[From].X, Islands[From].Y, 0.0f);
					const FVector B(Islands[From + 1].X, Islands[From + 1].Y, 0.0f);
					Lava->FreezeForTests(Frame.TransformPosition(FMath::Lerp(A, B, 0.5f)));
					Test->TestTrue(TEXT("The ice makes a crust"), Lava->GetCrustCount() > 0);
					if (Moves == 3)
					{
						FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SoloStageQA"),
							Game->GetWorld()->GetMapName(), TEXT("3_Playing.png")), true, false);
					}
				}
				else
				{
					// Across it and onto the next island.
					const FVector Next(Islands[From + 1].X, Islands[From + 1].Y, 120.0f);
					Player->SetActorLocation(Frame.TransformPosition(Next), false, nullptr, ETeleportType::TeleportPhysics);
				}
				++Moves;
				NextAt = Now + 1.2;
				return;
			}
			if (AChaosImpactSoloFactory* Factory = Cast<AChaosImpactSoloFactory>(Game))
			{
				// Balls come onto the belts; each one taken back counts.
				if (Moves == 0)
				{
					Test->TestTrue(TEXT("Balls ride the belts"), Factory->GetBallsOnBelts() > 0);
					FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SoloStageQA"),
						Game->GetWorld()->GetMapName(), TEXT("3_Playing.png")), true, false);
					++Moves;
					NextAt = Now + 1.0;
					return;
				}
				Factory->ReclaimForTests();
				++Moves;
				NextAt = Now + 0.25;
				return;
			}
			Test->AddError(TEXT("No way to play this minigame in the test."));
			Game->ForceWinForTests();
		}

		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Step = 0;
		int32 Moves = 0;
		TWeakObjectPtr<AChaosImpactSoloMinigame> GamePtr;
		TWeakObjectPtr<ACameraActor> Camera;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactSoloMinigameTest, "ChaosImpact.Solo.Minigame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactSoloMinigameTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FSoloMinigameCommand(this));
	return true;
}

#endif

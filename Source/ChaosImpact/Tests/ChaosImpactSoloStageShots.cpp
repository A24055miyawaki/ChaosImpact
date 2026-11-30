#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactCharacter.h"
#include "ChaosImpactLoadingScreen.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloMinigame.h"
#include "ChaosImpactSoloRoom.h"
#include "ChaosImpactSoloStages.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * Not a check but a tool (2026-11-22): the course select's stage cards, as the VS stage select's are made: each solo
	 * stage's level (its biggest room, or its minigame's ground) from a corner high up, no HUD, no characters, to
	 * Saved/CoursePreview/Stage<n>.png. Then _editor/solo/course_previews.py. -CIShotOnly=<n> for one stage.
	 */
	class FSoloStageShotCommand : public IAutomationLatentCommand
	{
	public:
		explicit FSoloStageShotCommand(FAutomationTestBase* InTest) : Test(InTest)
		{
			// (-CIShotOnly=4+12: just these.)
			FString Only;
			FParse::Value(FCommandLine::Get(), TEXT("CIShotOnly="), Only);
			TArray<FString> Picked;
			Only.ParseIntoArray(Picked, TEXT("+"));
			for (int32 Id = 1; Id <= ChaosImpactSolo::StageCount; ++Id)
			{
				if ((Picked.Num() == 0 || Picked.Contains(FString::FromInt(Id))) && !ChaosImpactSolo::GetLevelPackage(Id).IsEmpty())
				{
					Stages.Add(Id);
				}
			}
		}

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
			if (Now - StepAt > 120.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck on stage %d (step %d)."), Stages.IsValidIndex(Index) ? Stages[Index] : 0, Step));
				return true;
			}
			if (!Game || Now < NextAt)
			{
				return false;
			}
			if (!Stages.IsValidIndex(Index))
			{
				return true;
			}
			AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(Game->GetFirstPlayerController());
			const int32 Id = Stages[Index];
			switch (Step)
			{
			case 0:
				if (!PC)
				{
					return false;
				}
				PC->OpenSoloLevel(Id);
				Step = 1;
				StepAt = Now;
				NextAt = Now + 2.0;
				return false;
			case 1:
			{
				const UChaosImpactLoadingSubsystem* Loading = UChaosImpactLoadingSubsystem::Get(Game);
				if (!PC || !PC->IsSoloMode() || PC->GetCurrentSoloStage() != Id || (Loading && Loading->IsShowing()))
				{
					return false;
				}
				Step = 2;
				NextAt = Now + 2.5;
				return false;
			}
			case 2:
			{
				// What to frame: the biggest room; a minigame (no rooms) its own ground.
				FBox Area(ForceInit);
				float Best = 0.0f;
				for (TActorIterator<AChaosImpactSoloRoom> It(Game); It; ++It)
				{
					if (It->RoomArea)
					{
						const FVector Extent = It->RoomArea->GetScaledBoxExtent();
						if (Extent.X * Extent.Y > Best)
						{
							Best = Extent.X * Extent.Y;
							Area = FBox::BuildAABB(It->RoomArea->GetComponentLocation(), Extent);
						}
					}
				}
				for (TActorIterator<AChaosImpactCharacter> It(Game); It; ++It)
				{
					It->SetActorHiddenInGame(true);
				}
				// From behind and to one side, high up. A room: from behind its way in (the solo camera looks along +X). No
				// rooms (a minigame, the crane yard): from behind where the player starts, looking the way they set off.
				FVector Center, Forward(1.0f, 0.0f, 0.0f);
				float Reach = 0.0f;
				const APawn* Me = PC->GetPawn();
				if (Area.IsValid)
				{
					Center = FVector(Area.GetCenter().X, Area.GetCenter().Y, Area.Min.Z + 60.0);
					Reach = FMath::Clamp(static_cast<float>(FMath::Max(Area.GetExtent().X, Area.GetExtent().Y)), 800.0f, 3200.0f);
				}
				else
				{
					Forward = Me ? Me->GetActorForwardVector().GetSafeNormal2D() : Forward;
					const FVector Feet = Me ? Me->GetActorLocation() - FVector(0.0f, 0.0f, 90.0f) : FVector::ZeroVector;
					Reach = 1500.0f;
					Center = Feet + Forward * 1300.0f;
					// A minigame: its own ground round where the player plays (not its backdrop far below or off in the distance).
					for (TActorIterator<AChaosImpactSoloMinigame> It(Game); It; ++It)
					{
						FBox Ground(ForceInit);
						TArray<UPrimitiveComponent*> Parts;
						It->GetComponents(Parts);
						for (const UPrimitiveComponent* Part : Parts)
						{
							const FBox Box = Part->Bounds.GetBox();
							if (Part->IsVisible() && Box.GetCenter().Z > Feet.Z - 400.0 && Box.GetCenter().Z < Feet.Z + 1500.0
								&& Box.GetExtent().Size2D() < 4000.0)
							{
								Ground += Box;
							}
						}
						if (Ground.IsValid && Ground.GetExtent().Size2D() > 400.0)
						{
							Forward = FVector(1.0f, 0.0f, 0.0f);
							Center = FVector(Ground.GetCenter().X, Ground.GetCenter().Y, Feet.Z);
							Reach = FMath::Clamp(static_cast<float>(FMath::Max(Ground.GetExtent().X, Ground.GetExtent().Y)), 900.0f, 2800.0f);
						}
					}
				}
				// (-CIShotSide=-1: from the other side, where something tall stands in the way.)
				float Side = Id == 12 ? 1.0f : -1.0f;
				FParse::Value(FCommandLine::Get(), TEXT("CIShotSide="), Side);
				const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
				// (The wind bridge: its towers stand along the sides; from higher up, over them.)
				const float Rise = Id == 12 ? 1.8f : 0.95f;
				const float Back = Id == 12 ? 0.7f : 1.2f;
				const FVector Eye = Center - Forward * Reach * Back + Right * Side * Reach * (Id == 12 ? 0.3f : 0.75f) + FVector(0.0f, 0.0f, Reach * Rise);
				Camera = Game->SpawnActor<ACameraActor>(Eye, (Center - Eye).Rotation());
				Camera->GetCameraComponent()->SetFieldOfView(68.0f);
				Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
				PC->SetViewTarget(Camera.Get());
				UE_LOG(LogTemp, Display, TEXT("STAGESHOT %d framing %s reach %.0f"), Id, *Center.ToCompactString(), Reach);
				Step = 3;
				// (The eye's exposure settles on the new view.)
				NextAt = Now + 3.0;
				return false;
			}
			case 3:
				// (Something may take the view back: on it again, then the picture a moment later.)
				if (Camera.IsValid() && PC && PC->GetViewTarget() != Camera.Get())
				{
					PC->SetViewTarget(Camera.Get());
				}
				for (TActorIterator<AChaosImpactCharacter> It(Game); It; ++It)
				{
					It->SetActorHiddenInGame(true);
				}
				Step = 4;
				NextAt = Now + 0.5;
				return false;
			default:
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("CoursePreview"), FString::Printf(TEXT("Stage%d.png"), Id)),
					false, false);
				++Index;
				Step = 0;
				StepAt = Now;
				NextAt = Now + 1.0;
				return false;
			}
		}

	private:
		FAutomationTestBase* Test;
		TArray<int32> Stages;
		TWeakObjectPtr<ACameraActor> Camera;
		double StepAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Index = 0;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactSoloStageShots, "ChaosImpact.Tools.SoloStageShots",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactSoloStageShots::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FSoloStageShotCommand(this));
	return true;
}

#endif

#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactWorldMap.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * The course select's pictures (2026-11-22, a development tool): each world map with everything cleared (no fog), seen
	 * whole from above, and every stage close up, without the HUD or the player; where each stage stands in the whole
	 * picture (0-1 across and down). To Saved/CoursePreview/ (W<n>.png, S<id>.png, pins.txt); then
	 * _editor/solo/course_previews.py makes them the game's pictures (and ChaosImpactCoursePreviewData.h).
	 */
	class FCoursePreviewCommand : public IAutomationLatentCommand
	{
	public:
		explicit FCoursePreviewCommand(FAutomationTestBase* InTest) : Test(InTest) {}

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
			if (Now - StartedAt > 1200.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at world %d step %d."), World, Step));
				return true;
			}
			if (!Game || Now < NextAt)
			{
				return false;
			}
			AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(Game->GetFirstPlayerController());
			AChaosImpactWorldMap* Map = AChaosImpactWorldMap::Find(Game);
			const FString Folder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("CoursePreview"));
			if (Step == 0)
			{
				if (!PC)
				{
					return false;
				}
				UChaosImpactSoloProgress* Progress = UChaosImpactSoloProgress::Load();
				Progress->ResetAll();
				for (const FChaosImpactSoloStageInfo& Info : ChaosImpactSolo::GetStages())
				{
					Progress->MarkCleared(Info.Number);
					Progress->Shown.Add(Info.Number);
				}
				Progress->Save();
				PC->OpenSoloWorldMap(World, (World - 1) * ChaosImpactSolo::StagesPerWorld + 1);
				Step = 1;
				NextAt = Now + 4.0;
				return false;
			}
			if (!Map || Map->MapIndex != World || Map->IsRevealing() || !PC)
			{
				return false;
			}
			if (APawn* Me = PC->GetPawn())
			{
				Me->SetActorHiddenInGame(true);
			}
			if (Step == 1)
			{
				Map->SetOverview(true);
				Step = 2;
				NextAt = Now + 2.4;
				return false;
			}
			if (Step == 2)
			{
				int32 SizeX = 0, SizeY = 0;
				PC->GetViewportSize(SizeX, SizeY);
				for (const int32 Id : Map->GetNodeIds())
				{
					FVector2D Screen;
					if (Id >= 1 && Id <= ChaosImpactSolo::StageCount && PC->ProjectWorldLocationToScreen(Map->GetNodeLocation(Id), Screen) && SizeX > 0)
					{
						Pins += FString::Printf(TEXT("%d %d %.4f %.4f\n"), World, Id, Screen.X / SizeX, Screen.Y / SizeY);
					}
				}
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder, FString::Printf(TEXT("W%d.png"), World)), false, false);
				Step = 3;
				NextAt = Now + 0.6;
				return false;
			}
			if (Step == 3)
			{
				Map->SetOverview(false);
				Index = 0;
				Step = 4;
				NextAt = Now + 1.6;
				return false;
			}
			const int32 First = (World - 1) * ChaosImpactSolo::StagesPerWorld + 1;
			if (Index < ChaosImpactSolo::StagesPerWorld)
			{
				if (Step == 4)
				{
					Map->WarpToNode(First + Index);
					Step = 5;
					NextAt = Now + 2.4;
					return false;
				}
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder, FString::Printf(TEXT("S%d.png"), First + Index)), false, false);
				++Index;
				Step = 4;
				NextAt = Now + 0.6;
				return false;
			}
			if (World >= ChaosImpactSolo::WorldCount)
			{
				FFileHelper::SaveStringToFile(Pins, *FPaths::Combine(Folder, TEXT("pins.txt")));
				return true;
			}
			++World;
			Step = 0;
			NextAt = Now + 0.5;
			return false;
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 World = 1;
		int32 Step = 0;
		int32 Index = 0;
		FString Pins;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactCoursePreviewCapture, "ChaosImpact.Solo.CoursePreviewCapture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactCoursePreviewCapture::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FCoursePreviewCommand(this));
	return true;
}

#endif

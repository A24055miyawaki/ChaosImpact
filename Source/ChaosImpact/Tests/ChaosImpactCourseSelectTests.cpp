#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactHints.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactWorldMap.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * The world map's コースセレクト (2026-11-22): opened on world 2's map, its look with each device's buttons named
	 * (keyboard, Xbox, PlayStation, Switch), the worlds stepped through (a world not reached skipped), a stage in another
	 * world gone to (its map, the player on it), a stage of the same world warped to, the pause button closing it.
	 * Pictures to Saved/WorldMapQA/Course_*.png.
	 */
	class FCourseSelectCommand : public IAutomationLatentCommand
	{
	public:
		explicit FCourseSelectCommand(FAutomationTestBase* InTest) : Test(InTest) {}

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
			if (Now - StartedAt > 240.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d."), Step));
				return true;
			}
			if (!Game || Now < NextAt)
			{
				return false;
			}
			AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(Game->GetFirstPlayerController());
			AChaosImpactWorldMap* Map = AChaosImpactWorldMap::Find(Game);
			const auto Shot = [](const TCHAR* Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WorldMapQA"), Name), true, false);
			};
			const auto Wait = [this, Now](const double Seconds) { NextAt = Now + Seconds; };
			switch (Step)
			{
			case 0:
			{
				if (!PC)
				{
					return false;
				}
				// Worlds 1-3 and the first stage of world 4 cleared: worlds 1-4 open, 5 and 6 not yet.
				UChaosImpactSoloProgress* Progress = UChaosImpactSoloProgress::Load();
				Progress->ResetAll();
				for (int32 Id = 1; Id <= 16; ++Id)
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
				Progress->LastNode = 7;
				Progress->Save();
				PC->OpenSoloWorldMap(2, 7);
				Step = 1;
				Wait(4.0);
				return false;
			}
			case 1:
				if (!Map || Map->MapIndex != 2 || Map->IsRevealing() || !Map->IsReadyForInput())
				{
					return false;
				}
				ChaosImpactHints::SetLastDeviceForTests(EChaosImpactDevice::KeyboardMouse);
				Test->TestTrue(TEXT("It opens"), Map->OpenCourseSelect());
				Test->TestEqual(TEXT("On this world, at the stage underfoot"), Map->GetCourseStage(), 7);
				Step = 2;
				Wait(0.8);
				return false;
			case 2:
				if (!bShot)
				{
					bShot = true;
					Shot(TEXT("Course_1_Keyboard.png"));
					Wait(0.4);
					return false;
				}
				bShot = false;
				Map->StepCourseWorld(1);
				Test->TestEqual(TEXT("On to world 3"), Map->GetCourseWorld(), 3);
				ChaosImpactHints::SetLastDeviceForTests(EChaosImpactDevice::Xbox);
				Step = 3;
				Wait(0.8);
				return false;
			case 3:
				if (!bShot)
				{
					bShot = true;
					Shot(TEXT("Course_2_Xbox_W3.png"));
					Wait(0.4);
					return false;
				}
				bShot = false;
				ChaosImpactHints::SetLastDeviceForTests(EChaosImpactDevice::PlayStation);
				Map->StepCourseWorld(1);
				Map->PickCourse(1);
				Step = 4;
				Wait(0.8);
				return false;
			case 4:
				if (!bShot)
				{
					bShot = true;
					Shot(TEXT("Course_3_PS_W4.png"));
					Wait(0.4);
					return false;
				}
				bShot = false;
				Test->TestEqual(TEXT("World 4"), Map->GetCourseWorld(), 4);
				Map->StepCourseWorld(1);
				Test->TestEqual(TEXT("World 5 not reached: still world 4"), Map->GetCourseWorld(), 4);
				ChaosImpactHints::SetLastDeviceForTests(EChaosImpactDevice::Switch);
				Map->PickCourse(2);
				Step = 5;
				Wait(0.8);
				return false;
			case 5:
				if (!bShot)
				{
					bShot = true;
					Shot(TEXT("Course_4_Switch_Locked.png"));
					Wait(0.4);
					return false;
				}
				bShot = false;
				Test->TestFalse(TEXT("A sealed stage cannot be gone to"), Map->ConfirmCourse());
				Map->PickCourse(1);
				Test->TestTrue(TEXT("Stage 4-2 can be gone to"), Map->ConfirmCourse());
				Step = 6;
				return false;
			case 6:
				if (!Map || Map->MapIndex != 4 || Map->IsRevealing() || !Map->IsReadyForInput())
				{
					return false;
				}
				Test->TestEqual(TEXT("On world 4's map, on 4-2"), Map->GetFocusedNode(), 17);
				Shot(TEXT("Course_5_ArrivedW4.png"));
				// The same world: a warp.
				Map->OpenCourseSelect();
				Map->PickCourse(0);
				Test->TestTrue(TEXT("Back to 4-1"), Map->ConfirmCourse());
				Test->TestFalse(TEXT("Closed"), Map->IsCourseSelect());
				Step = 7;
				Wait(2.5);
				return false;
			case 7:
				Test->TestEqual(TEXT("Warped onto 4-1"), Map->GetFocusedNode(), 16);
				// The pause button closes it (it does not open the pause menu).
				Map->OpenCourseSelect();
				PC->TogglePauseMenu();
				Test->TestFalse(TEXT("The pause button closed it"), Map->IsCourseSelect());
				Test->TestTrue(TEXT("Not paused"), PC->IsGameplayActive());
				Step = 8;
				Wait(0.5);
				return false;
			default:
				ChaosImpactHints::SetLastDeviceForTests(EChaosImpactDevice::KeyboardMouse);
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Step = 0;
		bool bShot = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactCourseSelectTest, "ChaosImpact.Solo.CourseSelect",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactCourseSelectTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FCourseSelectCommand(this));
	return true;
}

#endif

#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactBall.h"
#include "ChaosImpactBallSpawner.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactLoadingScreen.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactOpening.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactScreen.h"
#include "ChaosImpactSoloRoom.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactSoloTitle.h"
#include "ChaosImpactWorldMap.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * From the title's menus (run on the title level, /Game/ThirdPerson/Lvl_ThirdPerson): ソロ opens solo mode's title, file
	 * 1 (erased first) starts the world map (the player on stage 1's pedestal), and the confirm button there opens the solo
	 * room level in solo mode, with its room and the player in it. A screenshot goes to Saved/SoloRoomQA. Uses the tests'
	 * progress slots.
	 */
	class FSoloMenuEntryCommand : public IAutomationLatentCommand
	{
	public:
		explicit FSoloMenuEntryCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 150.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d."), Step));
				return true;
			}
			if (Now < NextAt)
			{
				return false;
			}
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld())
				{
					World = Context.World();
				}
			}
			if (World && World->GetMapName().Contains(TEXT("L_Opening")))
			{
				// A new file's opening movie (AChaosImpactOpening): skipped, on to the file's world map.
				for (TActorIterator<AChaosImpactOpening> It(World); It; ++It)
				{
					if (It->GetGameTimeSinceCreation() > 1.0f)
					{
						bSawOpening = true;
						It->Skip();
					}
				}
				return false;
			}
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			if (!PC)
			{
				return false;
			}
			const auto Press = [](const FKey& Key)
			{
				FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(Key, FModifierKeysState(), 0, false, 0, 0));
				FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(Key, FModifierKeysState(), 0, false, 0, 0));
			};
			switch (Step)
			{
			case 0:
				if (Now - StartedAt < 3.0)
				{
					return false;
				}
				// The mode select starts on ソロ.
				UChaosImpactSoloProgress::DeleteSlot(1);
				PC->ShowMenuScreen(EChaosImpactScreen::ModeSelect);
				Step = 9;
				NextAt = Now + 1.2;
				return false;
			case 9:
				// ソロ (the first tile) chosen, as its button would.
				if (UChaosImpactMenuWidget* Menu = PC->GetMenuWidget())
				{
					Test->TestEqual(TEXT("Mode select starts on ソロ"), Menu->GetSelectedIndex(), 0);
					Menu->ConfirmSelection();
				}
				Step = 10;
				NextAt = Now + 0.5;
				return false;
			case 10:
			{
				// Solo mode's title: the files; file 1 (new) started.
				AChaosImpactSoloTitle* Title = AChaosImpactSoloTitle::Find(World);
				if (!Title || !PC->IsSoloTitle() || Title->GetAge() < 2.0f)
				{
					return false;
				}
				Test->TestTrue(TEXT("ソロ opens solo mode's title"), World->GetMapName().Contains(TEXT("Lvl_SoloTitle")));
				Title->OpenFiles();
				Step = 11;
				NextAt = Now + 0.6;
				return false;
			}
			case 11:
				if (AChaosImpactSoloTitle* Title = AChaosImpactSoloTitle::Find(World))
				{
					Test->TestFalse(TEXT("File 1 is empty"), Title->GetFile(0).bExists);
					Title->StartFile(0);
				}
				Step = 1;
				NextAt = Now + 0.5;
				return false;
			case 1:
			{
				// ソロ: the world map, standing on stage 1 once its fog has cleared.
				AChaosImpactWorldMap* Map = AChaosImpactWorldMap::Find(World);
				const UChaosImpactLoadingSubsystem* Loading = UChaosImpactLoadingSubsystem::Get(PC);
				if (!Map || !PC->IsSoloWorldMap() || Map->IsRevealing() || Map->GetFocusedNode() != 1 || (Loading && Loading->IsShowing()) || !Map->IsReadyForInput())
				{
					return false;
				}
				Test->TestTrue(TEXT("File 1 opens the world map"), World->GetMapName().Contains(TEXT("Lvl_SoloWorldMap1")));
				Test->TestTrue(TEXT("A new file plays the opening first"), bSawOpening);
				Test->TestTrue(TEXT("File 1 saved"), UChaosImpactSoloProgress::DoesSlotExist(1) && UChaosImpactSoloProgress::GetActiveSlot() == 1);
				Press(EKeys::Enter);
				Step = 2;
				NextAt = Now + 0.5;
				return false;
			}
			case 2:
			{
				// On to the solo room's level, playing.
				if (!World->GetMapName().Contains(TEXT("Lvl_SoloStage1")) || !PC->IsGameplayActive() || !PC->GetPawn())
				{
					return false;
				}
				Test->TestTrue(TEXT("Solo mode"), PC->IsSoloMode());
				int32 Rooms = 0;
				for (TActorIterator<AChaosImpactSoloRoom> It(World); It; ++It)
				{
					++Rooms;
				}
				Test->TestEqual(TEXT("The level has its room"), Rooms, 1);
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SoloRoomQA"), TEXT("5_FromMenu.png")),
					true, false);
				UE_LOG(LogTemp, Display, TEXT("SOLOMENU arrived in %s"), *World->GetMapName());
				Step = 3;
				NextAt = Now + 1.5;
				return false;
			}
			case 3:
			{
				// The pads placed in the level put out balls here too.
				int32 Pads = 0;
				int32 Balls = 0;
				for (TActorIterator<AChaosImpactBallSpawner> It(World); It; ++It)
				{
					++Pads;
					Balls += It->GetActiveBall() ? 1 : 0;
				}
				UE_LOG(LogTemp, Display, TEXT("SOLOMENU %d pads, %d with a ball"), Pads, Balls);
				Test->TestTrue(TEXT("The level has ball pads"), Pads > 0);
				Test->TestEqual(TEXT("Every pad has put out a ball"), Balls, Pads);
				return true;
			}
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		bool bSawOpening = false;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactSoloMenuEntryTest, "ChaosImpact.Solo.MenuEntry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactSoloMenuEntryTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FSoloMenuEntryCommand(this));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactBallChancesTest, "ChaosImpact.Training.BallChances",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

/** A pad's ball chances come from its weights, compared with each other. */
bool FChaosImpactBallChancesTest::RunTest(const FString& Parameters)
{
	const AChaosImpactBallSpawner* Defaults = GetDefault<AChaosImpactBallSpawner>();
	float Sum = 0.0f;
	for (int32 Index = 0; Index < ChaosImpactBallTypes::Count; ++Index)
	{
		Sum += Defaults->GetChance(static_cast<EChaosImpactBallType>(Index));
	}
	TestEqual(TEXT("The chances add up to one"), Sum, 1.0f, 0.001f);
	// The weights as before, less the nova's (a nova is put together from its parts now, never from a pad).
	TestEqual(TEXT("Normal balls as often as before by default"), Defaults->GetChance(EChaosImpactBallType::Normal), 0.185f / 0.975f, 0.001f);
	TestEqual(TEXT("A fire ball now and then"), Defaults->GetChance(EChaosImpactBallType::Fire), 0.11f / 0.975f, 0.001f);
	TestEqual(TEXT("Never a nova from a pad"), Defaults->GetChance(EChaosImpactBallType::Nova), 0.0f);

	AChaosImpactBallSpawner* Pad = NewObject<AChaosImpactBallSpawner>(GetTransientPackage());
	for (int32 Index = 0; Index < ChaosImpactBallTypes::Count; ++Index)
	{
		Pad->SetChanceWeight(static_cast<EChaosImpactBallType>(Index), 0.0f);
	}
	TestEqual(TEXT("All weights 0: only normal balls"), Pad->GetChance(EChaosImpactBallType::Normal), 1.0f);
	Pad->SetChanceWeight(EChaosImpactBallType::Normal, 3.0f);
	Pad->SetChanceWeight(EChaosImpactBallType::Fire, 1.0f);
	TestEqual(TEXT("Normal 3, Fire 1: three normal to one fire"), Pad->GetChance(EChaosImpactBallType::Normal), 0.75f, 0.001f);
	TestEqual(TEXT("...a quarter fire"), Pad->GetChance(EChaosImpactBallType::Fire), 0.25f, 0.001f);
	TestEqual(TEXT("...never ice"), Pad->GetChance(EChaosImpactBallType::Ice), 0.0f);
	return true;
}

#endif

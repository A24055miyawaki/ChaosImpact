#if WITH_DEV_AUTOMATION_TESTS
// (2026-11-30) リプレイ: a local CPU battle is recorded on its own from its intro (ChaosImpactReplays); what the recording
// costs the battle is measured (the game thread's time per frame with it on and paused, alternating, so the battle's own
// ups and downs even out; the recording's own time each frame held under 0.8 ms); the battle is cut short, kept as the last one,
// saved, listed, played back (the stage opens and the players are there) and the saved one deleted.
// Run: /Game/ChaosImpact/Versus/Levels/Lvl_VS_Stage1?CITraining=1?CILocalPlayers=1?CITargets=0?CIVersus=1?CIMatch=1?CIMinutes=3?CITeams=0?CIMatchCPU=4?CISpectate=1?CIStage=0
#include "Misc/AutomationTest.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameMode.h"
#include "ChaosImpactReplays.h"
#include "Engine/DemoNetDriver.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformTime.h"
#include "ReplaySubsystem.h"

namespace
{
	UWorld* ReplayTestWorld()
	{
		UWorld* Found = nullptr;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.World() && Context.World()->IsGameWorld())
			{
				Found = Context.World();
			}
		}
		return Found;
	}

	class FReplayCommand : public IAutomationLatentCommand
	{
	public:
		explicit FReplayCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - Started > 300.0)
			{
				Test->AddError(FString::Printf(TEXT("Replay test stalled at step %d"), Step));
				return true;
			}
			UWorld* World = ReplayTestWorld();
			if (!World || Now < WaitUntil)
			{
				return false;
			}
			UChaosImpactReplaySubsystem* Replays = UChaosImpactReplaySubsystem::Get(World);
			UGameInstance* GI = World->GetGameInstance();
			if (!Replays || !GI)
			{
				return false;
			}
			switch (Step)
			{
			case 0:
				// (The match's intro starts the recording.)
				if (!Replays->IsRecording())
				{
					return false;
				}
				WaitUntil = Now + 6.0;
				Step = 1;
				return false;
			case 1:
				Test->TestTrue(TEXT("The battle is being recorded from its intro"), Replays->IsRecording() && World->GetDemoNetDriver() != nullptr);
				PhaseStart = Now;
				bOn = true;
				Step = 2;
				return false;
			case 2:
			{
				// Six 3-second windows, on / off by turns (the first half second of each left out: starting and stopping).
				const double Since = Now - PhaseStart;
				if (Since > 0.5)
				{
					const double Ms = FPlatformTime::ToMilliseconds(GGameThreadTime);
					(bOn ? OnSum : OffSum) += Ms;
					++(bOn ? OnCount : OffCount);
				}
				if (Since >= 3.0)
				{
					++Windows;
					if (Windows >= 6)
					{
						const double On = OnSum / FMath::Max(OnCount, 1);
						const double Off = OffSum / FMath::Max(OffCount, 1);
						UE_LOG(LogTemp, Display, TEXT("REPLAYTEST game thread %.3f ms recording, %.3f ms not (%d / %d frames): cost %.3f ms"), On, Off, OnCount, OffCount, On - Off);
						// (The frame times wander by more than the recording takes: its own time is measured too, exactly, and that is
						// what is held to. 2026-12-01: no time limit any more, for an exact replay; about 0.4 ms here.)
						const float Own = Replays->GetRecordCostMs();
						UE_LOG(LogTemp, Display, TEXT("REPLAYTEST the recording's own time %.3f ms a frame"), Own);
						Test->TestTrue(FString::Printf(TEXT("Recording takes at most 0.8 ms a frame (%.3f)"), Own), Own > 0.0f && Own <= 0.8f);
						if (UDemoNetDriver* Demo = World->GetDemoNetDriver())
						{
							Demo->PauseRecording(false);
						}
						// The battle cut short: its results (the recording stops a moment after them).
						Replays->EndBattle(World);
						WaitUntil = Now + 4.0;
						Step = 3;
						return false;
					}
					bOn = !bOn;
					// (Off: the recording paused, so nothing of it runs; on again: it carries on.)
					if (UDemoNetDriver* Demo = World->GetDemoNetDriver())
					{
						Demo->PauseRecording(!bOn);
					}
					PhaseStart = Now;
				}
				return false;
			}
			case 3:
			{
				FChaosImpactReplayInfo Last;
				Test->TestFalse(TEXT("Recording stopped after the results"), Replays->IsRecording());
				Test->TestTrue(TEXT("The battle is kept as the last one"), Replays->GetLast(Last));
				Test->TestTrue(TEXT("Its card names its players"), Last.Players.Num() >= 2);
				const int32 Before = Replays->ListSaved().Num();
				const UChaosImpactReplaySubsystem::ESaveResult Result = Replays->SaveLast();
				Test->TestTrue(TEXT("保存 saves it (or the list is full)"), Result == UChaosImpactReplaySubsystem::ESaveResult::Saved
					|| (Result == UChaosImpactReplaySubsystem::ESaveResult::Full && Before >= UChaosImpactReplaySubsystem::MaxSaved));
				Test->TestTrue(TEXT("Saving it again says it is saved already"), Replays->SaveLast() != UChaosImpactReplaySubsystem::ESaveResult::Saved);
				const TArray<FChaosImpactReplayInfo> Saved = Replays->ListSaved();
				if (Result == UChaosImpactReplaySubsystem::ESaveResult::Saved)
				{
					Test->TestEqual(TEXT("It is in the list"), Saved.Num(), Before + 1);
					SavedId = Saved.IsEmpty() ? FString() : Saved[0].Id;
				}
				Test->TestTrue(TEXT("Playback starts"), Replays->Play(World, SavedId.IsEmpty() ? Last.Id : SavedId));
				WaitUntil = Now + 2.0;
				Step = 4;
				return false;
			}
			case 4:
			{
				UDemoNetDriver* Demo = World->GetDemoNetDriver();
				if (Demo && Demo->IsPlaying() && Demo->GetDemoCurrentTime() < 5.0f && Now - Started < 280.0)
				{
					return false;
				}
				Test->TestTrue(TEXT("The replay is playing"), Demo && Demo->IsPlaying() && World->IsPlayingReplay());
				UE_LOG(LogTemp, Display, TEXT("REPLAYTEST playing at %.2f of %.2f s"), Demo ? Demo->GetDemoCurrentTime() : -1.0f, Demo ? Demo->GetDemoTotalTime() : -1.0f);
				int32 Players = 0;
				for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
				{
					++Players;
				}
				Test->TestTrue(FString::Printf(TEXT("Its players are on the stage (%d)"), Players), Players >= 2);
				if (UReplaySubsystem* Engine = GI->GetSubsystem<UReplaySubsystem>())
				{
					Engine->StopReplay();
				}
				WaitUntil = Now + 2.0;
				Step = 5;
				return false;
			}
			case 5:
				if (!SavedId.IsEmpty())
				{
					Test->TestTrue(TEXT("The saved replay can be deleted"), Replays->Delete(SavedId));
				}
				return true;
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		int32 Step = 0;
		double Started = FPlatformTime::Seconds();
		double WaitUntil = 0.0;
		double PhaseStart = 0.0;
		bool bOn = true;
		int32 Windows = 0;
		double OnSum = 0.0;
		double OffSum = 0.0;
		int32 OnCount = 0;
		int32 OffCount = 0;
		FString SavedId;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactReplayTest, "ChaosImpact.Replay.RecordSavePlay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FChaosImpactReplayTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FReplayCommand(this));
	return true;
}
#endif

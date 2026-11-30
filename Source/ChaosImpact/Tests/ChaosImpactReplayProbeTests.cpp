#if WITH_DEV_AUTOMATION_TESTS
// (2026-11-30) リプレイの下調べ: does the engine's own replay recording (the demo net driver) bring a local VS match back
// exactly? A CPU-only match is recorded for 18 s; the same moments are then pictured and measured live and in playback
// (every player's place, the balls in play), from the same fixed camera. Pictures in Saved/ReplayProbe, numbers in the log
// (REPLAYPROBE lines). Run: /Game/ChaosImpact/Versus/Levels/Lvl_VS_Stage1?CIMatch=1?CIMinutes=3?CITeams=0?CIMatchCPU=3?CISpectate=0?CIStage=0
#include "Misc/AutomationTest.h"
#include "ChaosImpactBall.h"
#include "ChaosImpactCharacter.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/DemoNetDriver.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HighResScreenshot.h"
#include "Misc/Paths.h"

namespace
{
	UWorld* GameWorld()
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

	void Measure(UWorld* World, const TCHAR* Label)
	{
		TArray<FString> Lines;
		for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
		{
			const APlayerState* PS = It->GetPlayerState();
			const FVector At = It->GetMesh() ? It->GetMesh()->GetComponentLocation() : It->GetActorLocation();
			Lines.Add(FString::Printf(TEXT("%s char %s at %s hp %.1f hidden %d"), Label, PS ? *PS->GetPlayerName() : TEXT("?"), *At.ToCompactString(),
				It->GetHealth(), It->IsHidden() ? 1 : 0));
		}
		int32 Balls = 0;
		for (TActorIterator<AChaosImpactBall> It(World); It; ++It)
		{
			if (!It->IsHidden())
			{
				++Balls;
				Lines.Add(FString::Printf(TEXT("%s ball %s type %d"), Label, *It->GetActorLocation().ToCompactString(), static_cast<int32>(It->GetBallType())));
			}
		}
		Lines.Sort();
		for (const FString& Line : Lines)
		{
			UE_LOG(LogTemp, Display, TEXT("REPLAYPROBE %s"), *Line);
		}
		UE_LOG(LogTemp, Display, TEXT("REPLAYPROBE %s balls %d"), Label, Balls);
	}

	class FReplayProbeCommand : public IAutomationLatentCommand
	{
	public:
		explicit FReplayProbeCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - Started > 240.0)
			{
				Test->AddError(FString::Printf(TEXT("Replay probe stalled at step %d"), Step));
				return true;
			}
			UWorld* World = GameWorld();
			if (!World || Now < WaitUntil)
			{
				return false;
			}
			UGameInstance* GI = World->GetGameInstance();
			const auto Shot = [](const FString& Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ReplayProbe"), Name + TEXT(".png")), false, false);
			};
			const auto FixCamera = [this, World]()
			{
				APlayerController* PC = World->GetFirstPlayerController();
				if (!PC)
				{
					return;
				}
				FActorSpawnParameters Params;
				if (ACameraActor* Cam = World->SpawnActor<ACameraActor>(CamAt, CamRot, Params))
				{
					Cam->GetCameraComponent()->bConstrainAspectRatio = false;
					Cam->GetCameraComponent()->SetFieldOfView(70.0f);
					PC->SetViewTarget(Cam);
				}
			};
			switch (Step)
			{
			case 0:
				// (A local match opens in the lobby level and travels to its stage: wait for the stage's world.)
				if (!FirstWorld.IsValid() && !bTravelled)
				{
					FirstWorld = World;
					bTravelled = true;
					return false;
				}
				if (World == FirstWorld.Get())
				{
					return false;
				}
				WaitUntil = Now + 9.0;
				Step = 1;
				return false;
			case 1:
			{
				// Where the players are: a camera high over the middle of them, the same live and in playback.
				FVector Mid = FVector::ZeroVector;
				int32 Count = 0;
				for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
				{
					Mid += It->GetActorLocation();
					++Count;
				}
				Mid /= FMath::Max(Count, 1);
				CamAt = Mid + FVector(-1700.0f, 0.0f, 1500.0f);
				CamRot = (Mid - CamAt).Rotation();
				FixCamera();
				// (The engine records at 8 a second by default: every frame here.)
				GEngine->Exec(World, TEXT("demo.RecordHz 60"));
				GEngine->Exec(World, TEXT("demo.MinRecordHz 60"));
				GI->StartRecordingReplay(TEXT("CIProbe"), TEXT("CIProbe"));
				RecordStart = World->GetTimeSeconds();
				UE_LOG(LogTemp, Display, TEXT("REPLAYPROBE recording from %.2f, demo driver %s"), RecordStart, World->GetDemoNetDriver() ? TEXT("yes") : TEXT("no"));
				Step = 2;
				return false;
			}
			case 2:
			case 3:
			{
				const float Mark = Step == 2 ? 8.0f : 14.0f;
				if (World->GetTimeSeconds() - RecordStart >= Mark)
				{
					Shot(FString::Printf(TEXT("Live_%02d"), static_cast<int32>(Mark)));
					Measure(World, *FString::Printf(TEXT("live@%.0f"), Mark));
					++Step;
				}
				return false;
			}
			case 4:
				if (World->GetTimeSeconds() - RecordStart >= 18.0f)
				{
					GI->StopRecordingReplay();
					WaitUntil = Now + 1.0;
					Step = 5;
				}
				return false;
			case 5:
				GI->PlayReplay(TEXT("CIProbe"));
				WaitUntil = Now + 3.0;
				Step = 6;
				return false;
			case 6:
			case 7:
			{
				UDemoNetDriver* Demo = World->GetDemoNetDriver();
				if (!Demo || !Demo->IsPlaying())
				{
					return false;
				}
				if (!bReplayCamera)
				{
					FixCamera();
					bReplayCamera = true;
				}
				const float Mark = Step == 6 ? 8.0f : 14.0f;
				if (Demo->GetDemoCurrentTime() >= Mark)
				{
					Shot(FString::Printf(TEXT("Replay_%02d"), static_cast<int32>(Mark)));
					Measure(World, *FString::Printf(TEXT("replay@%.2f"), Demo->GetDemoCurrentTime()));
					++Step;
				}
				return false;
			}
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		int32 Step = 0;
		double Started = FPlatformTime::Seconds();
		double WaitUntil = 0.0;
		float RecordStart = 0.0f;
		FVector CamAt = FVector::ZeroVector;
		FRotator CamRot = FRotator::ZeroRotator;
		bool bReplayCamera = false;
		TWeakObjectPtr<UWorld> FirstWorld;
		bool bTravelled = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactReplayProbeTest, "ChaosImpact.Tools.ReplayProbe",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FChaosImpactReplayProbeTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FReplayProbeCommand(this));
	return true;
}
#endif

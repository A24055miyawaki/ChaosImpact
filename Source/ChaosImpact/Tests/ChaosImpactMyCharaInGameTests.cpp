#if WITH_DEV_AUTOMATION_TESTS
// マイキャラ in play (2026-11-20): the player's character as マイキャラ (its look sent with the loadout), filmed close from the
// front and the side, and its look checked to have reached the player's state. Saved/MyCharaQA/InGame_*.png.
// Run on /Game/ThirdPerson/Lvl_ThirdPerson?CITraining=1?CITargets=0?CICPUCount=1 with -CIDevCharacter=16 (マイキャラ)
#include "Misc/AutomationTest.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactGameState.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ChaosImpactMyChara.h"
#include "ChaosImpactPlayerController.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HighResScreenshot.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace
{
	FString RunTag()
	{
		int32 Who = -1;
		return FParse::Value(FCommandLine::Get(), TEXT("CIQACharacter="), Who) ? FString::Printf(TEXT("_c%d"), Who) : FString();
	}

	class FMyCharaInGameCommand : public IAutomationLatentCommand
	{
	public:
		explicit FMyCharaInGameCommand(FAutomationTestBase* InTest) : Test(InTest) {}
		bool Update() override
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); }
			}
			const double Now = FPlatformTime::Seconds();
			if (!World || Now < WaitUntil)
			{
				return false;
			}
			APlayerController* PC = World->GetFirstPlayerController();
			AChaosImpactCharacter* Me = PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
			if (!Me)
			{
				return false;
			}
			if (Step == 0)
			{
				// The player as マイキャラ (as the select screen's choice is sent): its character, then its look (the last slot).
				if (AChaosImpactPlayerController* Mine = Cast<AChaosImpactPlayerController>(PC))
				{
					const UChaosImpactMyCharaSave* Made = UChaosImpactMyCharaSave::Load();
					// (-CIQACharacter=<index>: another character the same way, to compare.)
					int32 Who = ChaosImpactRoster::MyCharaIndex;
					FParse::Value(FCommandLine::Get(), TEXT("CIQACharacter="), Who);
					Mine->ServerSetLoadout_Implementation(Who, 0, TArray<uint8>());
					Mine->ServerSetMyChara_Implementation(ChaosImpactMyChara::Encode(Made->GetLook(Made->LastSlot)));
				}
				WaitUntil = Now + 5.0;
				Step = 1;
				return false;
			}
			const FVector At = Me->GetActorLocation();
			const FVector Ahead = Me->GetActorForwardVector();
			const FVector Side = Me->GetActorRightVector();
			const FVector Views[][2] = {
				{At + Ahead * 260.0f + FVector(0.0f, 0.0f, 60.0f), At + FVector(0.0f, 0.0f, 50.0f)},
				{At + Ahead * 90.0f + FVector(0.0f, 0.0f, 95.0f), At + FVector(0.0f, 0.0f, 90.0f)},
				{At + Side * 260.0f + FVector(0.0f, 0.0f, 60.0f), At + FVector(0.0f, 0.0f, 50.0f)}};
			if (Shot < UE_ARRAY_COUNT(Views))
			{
				if (!Camera.IsValid())
				{
					Camera = World->SpawnActor<ACameraActor>(Views[0][0], FRotator::ZeroRotator);
					Camera->GetCameraComponent()->bConstrainAspectRatio = false;
					Camera->GetCameraComponent()->SetFieldOfView(50.0f);
					PC->SetViewTarget(Camera.Get());
					if (const AChaosImpactPlayerState* State = PC->GetPlayerState<AChaosImpactPlayerState>())
					{
						UE_LOG(LogTemp, Display, TEXT("MYCHARAQA character %d, look %d bytes"), State->CharacterIndex, State->MyCharaData.Num());
						Test->TestTrue(TEXT("Its look reached the player's state"), State->MyCharaData.Num() > 20);
					}
				}
				Camera->SetActorLocationAndRotation(Views[Shot][0], (Views[Shot][1] - Views[Shot][0]).Rotation());
				if (bShotNext)
				{
					FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MyCharaQA"),
						FString::Printf(TEXT("InGame_%d.png"), Shot)), false, false);
					bShotNext = false;
					++Shot;
				}
				else
				{
					bShotNext = true;
				}
				WaitUntil = Now + 0.5;
				return false;
			}
			// Then running (and jumping): filmed from the side as it goes, a shot every 0.25 s.
			if (RunShot < 8)
			{
				if (RunStartedAt == 0.0)
				{
					RunStartedAt = Now;
				}
				const float Turn = static_cast<float>(Now - RunStartedAt) * 1.5f;
				Me->AddMovementInput(FVector(FMath::Cos(Turn), FMath::Sin(Turn), 0.0f), 1.0f);
				if (RunShot == 4 && !bJumped)
				{
					Me->Jump();
					bJumped = true;
				}
				Camera->SetActorLocationAndRotation(At + FVector(0.0f, -320.0f, 70.0f), FVector(0.0f, 1.0f, -0.12f).Rotation());
				if (PC->GetViewTarget() != Camera.Get())
				{
					PC->SetViewTarget(Camera.Get());
				}
				// The face's parts stay on the head: the eyes as far from the head's bone as ever (each frame, moving).
				if (const UChaosImpactMyCharaParts* Parts = RunTag().IsEmpty() ? Me->FindComponentByClass<UChaosImpactMyCharaParts>() : nullptr)
				{
					const UStaticMeshComponent* Eyes = Parts->GetPartMesh(EChaosImpactMyCharaSlot::Eye);
					if (Eyes && Parts->GetBody())
					{
						const float Gap = static_cast<float>(FVector::Dist(Eyes->GetComponentLocation(), Parts->GetBody()->GetSocketLocation(TEXT("Character1_Head"))));
						GapMin = FMath::Min(GapMin, Gap);
						GapMax = FMath::Max(GapMax, Gap);
					}
				}
				if (Now >= NextRunShotAt)
				{
					FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MyCharaQA"),
						FString::Printf(TEXT("Run%s_%d.png"), *RunTag(), RunShot)), false, false);
					NextRunShotAt = Now + 0.25;
					++RunShot;
				}
				return false;
			}
			UE_LOG(LogTemp, Display, TEXT("MYCHARAQA eyes to head while running: %.2f .. %.2f"), GapMin, GapMax);
			if (RunTag().IsEmpty())
			{
				Test->TestTrue(TEXT("The eyes stay on the head while running and jumping"), GapMax - GapMin < 1.0f);
			}
			return true;
		}
	private:
		float GapMin = 1.0e9f;
		float GapMax = -1.0e9f;
		FAutomationTestBase* Test = nullptr;
		int32 Step = 0;
		int32 Shot = 0;
		int32 RunShot = 0;
		double RunStartedAt = 0.0;
		double NextRunShotAt = 0.0;
		bool bJumped = false;
		bool bShotNext = false;
		double WaitUntil = 0.0;
		TWeakObjectPtr<ACameraActor> Camera;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactMyCharaInGameTest, "ChaosImpact.Tools.MyCharaInGame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FChaosImpactMyCharaInGameTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FMyCharaInGameCommand(this));
	return true;
}
#endif

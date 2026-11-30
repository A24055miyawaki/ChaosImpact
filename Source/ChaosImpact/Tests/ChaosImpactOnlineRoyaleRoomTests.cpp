#if WITH_DEV_AUTOMATION_TESTS
#include "ChaosImpactBall.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactRoyaleField.h"
#include "ChaosImpactStageBase.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * (2026-11-24, the user: in a 合言葉 room, バトルロイヤル's players stand in different places on the host's screen and the
	 * guest's, and the guest cannot pick balls up.) The room's own way in: its lobby, the rules decided there, 準備OK, the
	 * room travelling to the stage's level; then the field, the stage and everyone's place logged on each machine
	 * (ROYALEROOM lines) to be laid side by side, and the guest's own player walked about. Host: Lvl_ThirdPerson
	 * ?listen?CITraining=1 with -CIAutoLobby=0:2:6:royale -CIAutoReady=2; guest: 127.0.0.1 with -CIAutoReady=2.
	 */
	class FOnlineRoyaleRoomCommand : public IAutomationLatentCommand
	{
	public:
		explicit FOnlineRoyaleRoomCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 300.0)
			{
				Test->AddError(FString::Printf(TEXT("Royale room: stuck at step %d"), Step));
				return true;
			}
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				World = Context.World() && Context.World()->IsGameWorld() ? Context.World() : World;
			}
			auto* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
			if (!Match || Now < NextAt || !World->GetGameInstance())
			{
				return false;
			}
			const bool bHost = World->GetNetMode() == NM_ListenServer;
			const TCHAR* Side = bHost ? TEXT("Host") : TEXT("Guest");
			auto* PC = Cast<AChaosImpactPlayerController>(World->GetGameInstance()->GetFirstLocalPlayerController());
			AChaosImpactCharacter* Mine = PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
			const AChaosImpactRoyaleField* Field = AChaosImpactRoyaleField::Get(World);
			if (Step == 0)
			{
				if (!World->URL.HasOption(TEXT("CIRoomMatch")) || !Match->IsBattleRoyale() || Match->Phase != EChaosImpactOnlinePhase::Match
					|| !Field || !Field->IsStageOpened() || !Mine)
				{
					return false;
				}
				UE_LOG(LogTemp, Display, TEXT("ROYALEROOM %s level %s field at %s half %.0f stage %d match centre %s"), Side, *World->GetMapName(),
					*Field->GetActorLocation().ToCompactString(), Field->GetHalfExtent(), Field->GetStageIndex(), *Match->StageCenter.ToCompactString());
				for (TActorIterator<AChaosImpactStageBase> It(World); It; ++It)
				{
					UE_LOG(LogTemp, Display, TEXT("ROYALEROOM %s stage %s at %s scale %s"), Side, *It->GetClass()->GetName(),
						*It->GetActorLocation().ToCompactString(), *It->GetActorScale3D().ToCompactString());
				}
				Step = 1;
				SampleAt = Now;
			}
			if (Step == 1)
			{
				// Everyone's place, twice a second (the guest's own player walking round in a square), and the balls.
				for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
				{
					const APlayerState* State = It->GetPlayerState();
					UE_LOG(LogTemp, Display, TEXT("ROYALEROOM %s t=%.1f %s %s ground=%d speed=%.0f"), Side, Match->GetServerWorldTimeSeconds(),
						State ? *State->GetPlayerName() : *It->GetName(), *It->GetActorLocation().ToCompactString(),
						It->GetCharacterMovement() && It->GetCharacterMovement()->IsMovingOnGround() ? 1 : 0, It->GetVelocity().Size());
				}
				if (!bLoggedBalls)
				{
					bLoggedBalls = true;
					int32 Count = 0;
					for (TActorIterator<AChaosImpactBall> It(World); It && Count < 6; ++It, ++Count)
					{
						UE_LOG(LogTemp, Display, TEXT("ROYALEROOM %s ball %s at %s pickup %d"), Side, *It->GetName(), *It->GetActorLocation().ToCompactString(),
							It->IsPickup() ? 1 : 0);
					}
				}
				if (!bHost && Mine)
				{
					const int32 Leg = static_cast<int32>((Now - SampleAt) / 1.5) % 4;
					const FVector Ways[] = {FVector::ForwardVector, FVector::RightVector, -FVector::ForwardVector, -FVector::RightVector};
					Mine->AddMovementInput(Ways[Leg], 1.0f);
				}
				if (Now - SampleAt > 12.0)
				{
					FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("RoyaleQA"),
						FString::Printf(TEXT("Room_%s.png"), Side)), true, false);
					Step = 2;
					NextAt = Now + (bHost ? 6.0 : 1.0);
					return false;
				}
				NextAt = Now + 0.5;
				return false;
			}
			return true;
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		double SampleAt = 0.0;
		int32 Step = 0;
		bool bLoggedBalls = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactOnlineRoyaleRoomTest, "ChaosImpact.Online.RoyaleRoom",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactOnlineRoyaleRoomTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FOnlineRoyaleRoomCommand(this));
	return true;
}

#endif

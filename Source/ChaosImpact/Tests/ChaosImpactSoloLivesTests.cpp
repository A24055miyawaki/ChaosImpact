#if WITH_DEV_AUTOMATION_TESTS
// ソロの残機 (2026-11-24): ×5 to begin; a 1UPボール (forced out with -CIOneUpChance=1) is +1; eight kills in a row are +1
// (the combo counted on the HUD, a hit ends it); a knockout is -1 (the respawn card says what is left); the last one is
// GAME OVER and the world map (the file back at ×5). Frames in Saved/SoloQA/Lives_*.png.
// Run: /Game/ChaosImpact/solo/Lvl_SoloStage1?CISolo=1?CIStage=1?CITargets=0?CICPUCount=0 with -CIOneUpChance=1 -CIDemoIdle=0
#include "Misc/AutomationTest.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloLives.h"
#include "ChaosImpactSoloStages.h"
#include "Engine/DamageEvents.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HighResScreenshot.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"

namespace
{
	class FSoloLivesCommand : public IAutomationLatentCommand
	{
	public:
		explicit FSoloLivesCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		bool Update() override
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); }
			}
			const double Now = FPlatformTime::Seconds();
			if (Now - Started > 150.0) { Test->AddError(FString::Printf(TEXT("Solo lives test stalled at step %d"), Step)); return true; }
			if (!World || Now < WaitUntil) { return false; }
			AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController());
			AChaosImpactCharacter* Own = PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
			const auto Shot = [](const TCHAR* Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SoloQA"), FString(Name) + TEXT(".png")), true, false);
			};
			if (Step < 20 && (!PC || !Own))
			{
				return false;
			}
			switch (Step)
			{
			case 0:
				PC->SetSoloLivesForTests(ChaosImpactSolo::StartLives);
				WaitUntil = Now + 2.0;
				Step = 1;
				return false;
			case 1:
			{
				Test->TestEqual(TEXT("×5 to begin"), PC->GetSoloLives(), 5);
				AChaosImpactSoloOneUp* OneUp = nullptr;
				for (TActorIterator<AChaosImpactSoloOneUp> It(World); It; ++It) { OneUp = *It; }
				Test->TestNotNull(TEXT("A 1UP ball out on a pad"), OneUp);
				if (OneUp)
				{
					Own->SetActorLocation(OneUp->GetActorLocation() + FVector(-320.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
					UE_LOG(LogTemp, Display, TEXT("LIVESTEST 1UP at %s, player at %s"), *OneUp->GetActorLocation().ToCompactString(), *Own->GetActorLocation().ToCompactString());
				}
				WaitUntil = Now + 1.5;
				Step = 11;
				return false;
			}
			case 11:
				Shot(TEXT("Lives_OneUpBall"));
				WaitUntil = Now + 0.5;
				Step = 2;
				return false;
			case 2:
			{
				for (TActorIterator<AChaosImpactSoloOneUp> It(World); It; ++It)
				{
					Own->SetActorLocation(It->GetActorLocation(), false, nullptr, ETeleportType::TeleportPhysics);
				}
				WaitUntil = Now + 0.4;
				Step = 3;
				return false;
			}
			case 3:
				Test->TestEqual(TEXT("The 1UP ball: a life more"), PC->GetSoloLives(), 6);
				Test->TestEqual(TEXT("...said why"), PC->GetSoloOneUpReason(), FString(TEXT("1UPボール")));
				Shot(TEXT("Lives_OneUp"));
				WaitUntil = Now + 2.8;
				Step = 4;
				Kills = 0;
				return false;
			case 4:
			{
				// Enemies knocked out one after another by the player: the combo.
				UClass* EnemyClass = LoadClass<AChaosImpactCharacter>(nullptr, TEXT("/Game/ChaosImpact/solo/BP_SoloEnemy.BP_SoloEnemy_C"));
				if (!EnemyClass)
				{
					Test->AddError(TEXT("No enemy class"));
					return true;
				}
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
				AChaosImpactCharacter* Enemy = World->SpawnActor<AChaosImpactCharacter>(EnemyClass,
					Own->GetActorLocation() + Own->GetActorForwardVector() * 600.0f + FVector(0.0f, 120.0f * (Kills % 3 - 1), 0.0f), FRotator::ZeroRotator, Params);
				if (Enemy)
				{
					Enemy->TakeDamage(100.0f, FDamageEvent(), PC, Own);
				}
				++Kills;
				if (Kills == 5)
				{
					WaitUntil = Now + 0.3;
					Step = 5;
					return false;
				}
				if (Kills >= 8)
				{
					WaitUntil = Now + 0.3;
					Step = 6;
					return false;
				}
				WaitUntil = Now + 0.25;
				return false;
			}
			case 5:
				Test->TestEqual(TEXT("Five kills in a row: combo 5"), PC->GetSoloCombo(), 5);
				Shot(TEXT("Lives_Combo5"));
				Step = 4;
				return false;
			case 6:
				Test->TestEqual(TEXT("The eighth: a life more"), PC->GetSoloLives(), 7);
				Shot(TEXT("Lives_Combo8"));
				// A hit ends the combo.
				Own->TakeDamage(1.0f, FDamageEvent(), nullptr, nullptr);
				WaitUntil = Now + 1.2;
				Step = 7;
				return false;
			case 7:
				Test->TestEqual(TEXT("A hit: the combo over"), PC->GetSoloCombo(), 0);
				// Down to the last two, then knocked out: one left (the respawn card says so).
				PC->SetSoloLivesForTests(2);
				Own->TakeDamage(100.0f, FDamageEvent(), nullptr, nullptr);
				WaitUntil = Now + 1.2;
				Step = 8;
				return false;
			case 8:
				Test->TestEqual(TEXT("A knockout: a life gone"), PC->GetSoloLives(), 1);
				Test->TestFalse(TEXT("...not over yet"), PC->IsSoloGameOver());
				Shot(TEXT("Lives_Respawn"));
				WaitUntil = Now + 3.5;
				Step = 9;
				return false;
			case 9:
				Test->TestFalse(TEXT("Back on their feet"), Own->IsEliminated());
				Own->TakeDamage(100.0f, FDamageEvent(), nullptr, nullptr);
				WaitUntil = Now + 2.4;
				Step = 10;
				return false;
			case 10:
				Test->TestTrue(TEXT("The last one: GAME OVER"), PC->IsSoloGameOver());
				Test->TestEqual(TEXT("...the file back at ×5 already"), UChaosImpactSoloProgress::Load()->Lives, ChaosImpactSolo::StartLives);
				Shot(TEXT("Lives_GameOver"));
				Step = 20;
				WaitUntil = Now + 1.0;
				return false;
			case 20:
				// Off the stage: the world map.
				if (!World->URL.HasOption(TEXT("CIWorldMap=1")) || !PC || !PC->GetPawn())
				{
					return false;
				}
				Test->TestEqual(TEXT("On the map with ×5"), PC->GetSoloLives(), ChaosImpactSolo::StartLives);
				WaitUntil = Now + 3.0;
				Step = 21;
				return false;
			case 21:
				Shot(TEXT("Lives_Map"));
				WaitUntil = Now + 0.5;
				Step = 22;
				return false;
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double Started = FPlatformTime::Seconds();
		double WaitUntil = 0.0;
		int32 Step = 0;
		int32 Kills = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactSoloLivesTest, "ChaosImpact.Solo.Lives",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactSoloLivesTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FSoloLivesCommand(this));
	return true;
}

#endif

#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactCharacter.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloRoom.h"
#include "ChaosImpactSoloGimmick.h"
#include "Camera/CameraActor.h"
#include "Components/ArrowComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/DamageEvents.h"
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
	 * A solo stage, run on its own level (e.g. /Game/ChaosImpact/solo/Lvl_SoloStage1?CISolo=1?CIStage=1?CITargets=0?CICPUCount=0):
	 * pictures along the way (the game's own camera at the start, halfway, at the door; two wide views), then its room
	 * played through: in past the door, five minions, the boss, cleared. Enemies are held still and knocked out by the
	 * test. Pictures go to Saved/SoloStageQA/<level>.
	 */
	class FSoloStageCommand : public IAutomationLatentCommand
	{
	public:
		explicit FSoloStageCommand(FAutomationTestBase* InTest) : Test(InTest) {}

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
			if (Now - StartedAt > 300.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d."), Step));
				return true;
			}
			if (!World || !Player || Now < NextAt)
			{
				return false;
			}
			AChaosImpactSoloRoom* Room = RoomPtr.Get();
			const FString Folder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SoloStageQA"), World->GetMapName().Replace(TEXT("UEDPIE_0_"), TEXT("")));
			const auto Shot = [&Folder, this](const TCHAR* Name)
			{
				// (Each room's own pictures after the first, R2_..., R3_...)
				const FString File = Step >= 11 && RoomIndex > 0 ? FString::Printf(TEXT("R%d_%s"), RoomIndex + 1, Name) : FString(Name);
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder, File), true, false);
			};
			const auto Place = [Player](const FVector& Where)
			{
				Player->SetActorLocation(Where + FVector(0.0f, 0.0f, 20.0f), false, nullptr, ETeleportType::TeleportPhysics);
				Player->SetActorRotation(FRotator::ZeroRotator);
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
			const auto Enemies = [World, Player](const bool bKnockOut)
			{
				for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
				{
					if (*It != Player && !It->IsEliminated())
					{
						It->SetTrainingMenuFrozen(true);
						if (bKnockOut)
						{
							It->TakeDamage(100.0f, FDamageEvent(), nullptr, nullptr);
						}
					}
				}
			};
			switch (Step)
			{
			case 0:
			{
				if (!PC->IsGameplayActive())
				{
					return false;
				}
				Start = Player->GetActorLocation();
				// Its rooms, in the order they are come to (the nearest the start first).
				for (TActorIterator<AChaosImpactSoloRoom> It(World); It; ++It)
				{
					AllRooms.Add(*It);
				}
				AllRooms.Sort([this](const TWeakObjectPtr<AChaosImpactSoloRoom>& A, const TWeakObjectPtr<AChaosImpactSoloRoom>& B)
				{
					return FVector::DistSquared(A->GetActorLocation(), Start) < FVector::DistSquared(B->GetActorLocation(), Start);
				});
				Room = AllRooms.Num() ? AllRooms[0].Get() : nullptr;
				Test->TestNotNull(TEXT("The stage has its room"), Room);
				if (!Room)
				{
					return true;
				}
				RoomPtr = Room;
				Door = Room->RespawnPoint->GetComponentLocation();
				UE_LOG(LogTemp, Display, TEXT("SOLOSTAGE %s: start %s, door %s, room %s"), *World->GetMapName(), *Start.ToCompactString(),
					*Door.ToCompactString(), *Room->RoomArea->GetComponentLocation().ToCompactString());
				// Every material ready before any picture.
				if (GShaderCompilingManager)
				{
					GShaderCompilingManager->FinishAllCompilation();
				}
				Step = 1;
				NextAt = Now + 2.0;
				return false;
			}
			case 1:
				Shot(TEXT("1_Start.png"));
				Step = 2;
				NextAt = Now + 0.3;
				return false;
			case 2:
				Place(FMath::Lerp(Start, Door, 0.5f));
				Step = 3;
				NextAt = Now + 1.2;
				return false;
			case 3:
				Shot(TEXT("2_Halfway.png"));
				Step = 4;
				NextAt = Now + 0.3;
				return false;
			case 4:
				Place(Door);
				Step = 5;
				NextAt = Now + 1.2;
				return false;
			case 5:
				Shot(TEXT("3_Door.png"));
				Step = 6;
				NextAt = Now + 0.3;
				return false;
			case 6:
			{
				// Wide: the whole way from behind and above the start, then the room from over its doorway.
				const FVector Middle = (Start + Room->RoomArea->GetComponentLocation()) * 0.5f;
				const FVector Back = (Start - Room->RoomArea->GetComponentLocation()).GetSafeNormal2D();
				LookAt(Middle, Start + Back * 1600.0f + FVector(0.0f, 0.0f, 2600.0f));
				Step = 7;
				NextAt = Now + 1.2;
				return false;
			}
			case 7:
				Shot(TEXT("4_Wide.png"));
				Step = 8;
				NextAt = Now + 0.3;
				return false;
			case 8:
			{
				const FVector Centre = Room->RoomArea->GetComponentLocation();
				const FVector Back = (Door - Centre).GetSafeNormal2D();
				const FVector Side = FVector::CrossProduct(FVector::UpVector, Back);
				LookAt(Centre, Door + Back * 300.0f + Side * 900.0f + FVector(0.0f, 0.0f, 1300.0f));
				Step = 9;
				NextAt = Now + 1.2;
				return false;
			}
			case 9:
				Shot(TEXT("5_Room.png"));
				Step = 10;
				NextAt = Now + 0.3;
				return false;
			case 10:
				PC->SetViewTarget(Player);
				// In past the door.
				Place(Room->EntryTrigger->GetComponentLocation());
				Step = 11;
				NextAt = Now + 0.4;
				return false;
			case 11:
				// A room with no minions (its boss waiting from the start) goes straight to the boss.
				Test->TestEqual(TEXT("Going in starts the room"), Room->GetPhase(),
					Room->MinionCount > 0 ? EChaosImpactSoloRoomPhase::Minions : EChaosImpactSoloRoomPhase::Boss);
				Test->TestTrue(TEXT("The door shuts"), Room->AreDoorsClosed());
				// (A boss waiting there from the start counts among them.)
				Test->TestEqual(TEXT("Its minions"), Room->GetAliveEnemyCount(), Room->GetFirstWaveCount() + (Room->bBossWaitsFromStart ? 1 : 0));
				Enemies(false);
				// The stage's gimmicks set off now, so the pictures show them coming.
				for (TActorIterator<AChaosImpactSoloGimmick> It(World); It; ++It)
				{
					It->TriggerNow();
				}
				// A few steps in, to see them.
				Place(FMath::Lerp(Room->EntryTrigger->GetComponentLocation(), Room->RoomArea->GetComponentLocation(), 0.55f));
				Step = 12;
				NextAt = Now + 1.4;
				return false;
			case 12:
				Shot(TEXT("6_Minions.png"));
				Step = 13;
				NextAt = Now + 0.3;
				return false;
			case 13:
				Enemies(true);
				Step = 14;
				return false;
			case 14:
				if (Room->GetPhase() == EChaosImpactSoloRoomPhase::Minions)
				{
					// They come in waves: each one stepping in is knocked out in turn.
					Enemies(true);
					NextAt = Now + 0.9;
					return false;
				}
				if (Room->bSpawnBoss)
				{
					Test->TestEqual(TEXT("Then the boss"), Room->GetPhase(), EChaosImpactSoloRoomPhase::Boss);
					Enemies(false);
					Step = 15;
					NextAt = Now + 1.4;
					return false;
				}
				Step = 17;
				return false;
			case 15:
				Shot(TEXT("7_Boss.png"));
				Step = 16;
				NextAt = Now + 0.3;
				return false;
			case 16:
				Enemies(true);
				Step = 17;
				return false;
			case 17:
				if (Room->GetPhase() != EChaosImpactSoloRoomPhase::Cleared)
				{
					// A boss that shrugs off a blow (the shima-enaga powers up at half health) takes another.
					Enemies(true);
					NextAt = Now + 0.5;
					return false;
				}
				Test->TestFalse(TEXT("Cleared: the door opens"), Room->AreDoorsClosed());
				Step = 18;
				NextAt = Now + 1.0;
				return false;
			case 18:
				Shot(TEXT("8_Cleared.png"));
				if (AllRooms.IsValidIndex(RoomIndex + 1))
				{
					// On to the next room: its door, then the same again.
					++RoomIndex;
					RoomPtr = AllRooms[RoomIndex];
					Door = RoomPtr->RespawnPoint->GetComponentLocation();
					Place(Door);
					Step = 10;
					NextAt = Now + 1.5;
					return false;
				}
				Test->TestTrue(TEXT("Every room cleared: the stage is"), PC->GetSoloClearedAt() >= 0.0 || AllRooms.Num() == 0);
				Step = 19;
				NextAt = Now + 0.5;
				return false;
			case 19:
			{
				// The stage's gimmicks going off (a train racing through, a geyser, the beam...), seen wide over the last room.
				bool bAny = false;
				for (TActorIterator<AChaosImpactSoloGimmick> It(World); It; ++It)
				{
					It->TriggerNow();
					bAny = true;
				}
				if (!bAny)
				{
					Step = 21;
					return false;
				}
				const FVector Centre = Room->RoomArea->GetComponentLocation();
				const FVector Back = (Door - Centre).GetSafeNormal2D();
				LookAt(Centre, Door + Back * 600.0f + FVector(0.0f, 0.0f, 2200.0f));
				Step = 20;
				NextAt = Now + 2.9;
				return false;
			}
			case 20:
				Shot(TEXT("9_Gimmick.png"));
				Step = 21;
				NextAt = Now + 0.5;
				return false;
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Step = 0;
		FVector Start = FVector::ZeroVector;
		FVector Door = FVector::ZeroVector;
		TWeakObjectPtr<AChaosImpactSoloRoom> RoomPtr;
		TArray<TWeakObjectPtr<AChaosImpactSoloRoom>> AllRooms;
		int32 RoomIndex = 0;
		TWeakObjectPtr<ACameraActor> Camera;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactSoloStageTest, "ChaosImpact.Solo.Stage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactSoloStageTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FSoloStageCommand(this));
	return true;
}

#endif

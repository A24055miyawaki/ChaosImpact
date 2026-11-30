#if WITH_DEV_AUTOMATION_TESTS
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ChaosImpactBallFormComponent.h"
#include "ChaosImpactBallSpawner.h"
#include "ChaosImpactBuddyBall.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactCPUController.h"
#include "ChaosImpactGameMode.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactRoyaleField.h"
#include "ChaosImpactSuddenDeathZone.h"
#include "ChaosImpactWarpPad.h"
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
	 * (2026-11-23) バトルロイヤル's field: on each of the six stages, the field round it (six times its size, the stage's
	 * walls opened), everyone on 5 HP, the area closing in and taking a point every 2 s outside it, the heal ball on the
	 * pads; and with two teams, each team starting together and the CPUs making for the area. Run on the training level
	 * (the stage's own level, e.g. Lvl_VS_Stage1?CIVersus=1?CIMatch=1?CIBattleRoyale=1?CIStage=0?CIMatchCPU=3). Pictures to Saved/RoyaleQA/Field_*.png. -CIRoyaleFieldCase=N runs one case
	 * (0-5: the stages, 6: two teams).
	 */
	class FRoyaleFieldCommand : public IAutomationLatentCommand
	{
	public:
		explicit FRoyaleFieldCommand(FAutomationTestBase* InTest) : Test(InTest)
		{
			bSingle = FParse::Value(FCommandLine::Get(), TEXT("CIRoyaleFieldCase="), Case);
		}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 600.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck: case %d step %d"), Case, Step));
				return true;
			}
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld())
				{
					World = Context.World();
					break;
				}
			}
			auto* Mode = World ? World->GetAuthGameMode<AChaosImpactGameMode>() : nullptr;
			auto* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
			auto* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			if (!Mode || !Match || !PC || Now < NextAt)
			{
				return false;
			}
			const bool bTeams = Case == 6;
			const int32 Stage = bTeams ? 0 : Case;
			const auto Shot = [&](const TCHAR* Name, const bool bUI)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("RoyaleQA"),
					FString::Printf(TEXT("Field_%s_%s.png"), bTeams ? TEXT("Teams") : *FString::Printf(TEXT("Stage%d"), Stage + 1), Name)), bUI, false);
			};
			const AChaosImpactRoyaleField* Field = AChaosImpactRoyaleField::Get(World);
			AChaosImpactSuddenDeathZone* Zone = nullptr;
			for (TActorIterator<AChaosImpactSuddenDeathZone> It(World); It; ++It)
			{
				Zone = It->IsRoyale() ? *It : Zone;
			}
			const auto View = [&](const FVector& At, const FRotator& Rotation)
			{
				if (!Camera.IsValid())
				{
					Camera = World->SpawnActor<ACameraActor>(At, Rotation);
					Camera->GetCameraComponent()->SetFieldOfView(60.0f);
					Camera->GetCameraComponent()->bConstrainAspectRatio = false;
				}
				Camera->SetActorLocationAndRotation(At, Rotation);
				PC->SetViewTarget(Camera.Get());
			};
			switch (Step)
			{
			case 0:
			{
				// (Opened on the stage's own level with the rule in its options, the match starts by itself.)
				if (Now - StartedAt < 4.0)
				{
					return false;
				}
				if (Match->IsBattleRoyale() && Match->Rules.StageIndex == Stage && Match->IsTeamBattle() == bTeams
					&& (Match->Phase == EChaosImpactOnlinePhase::Intro || Match->Phase == EChaosImpactOnlinePhase::Match))
				{
					Step = 1;
					return false;
				}
				PC->ResumeGameplay();
				FChaosImpactMatchRules Rules;
				Rules.bBattleRoyale = true;
				Rules.TeamCount = bTeams ? 2 : 0;
				Rules.CPUCount = bTeams ? 3 : 3;
				Rules.StageIndex = Stage;
				Mode->ConfigureVersusMatch(Rules);
				if (bTeams)
				{
					Mode->ConfirmTeamsAndStart();
				}
				Step = 1;
				return false;
			}
			case 1:
			{
				if (Match->Phase != EChaosImpactOnlinePhase::Match || !Field || !Field->IsStageOpened())
				{
					return false;
				}
				Test->TestEqual(TEXT("The field is six times a stage"), Match->StageHalfExtent, Field->GetHalfExtent());
				Test->TestEqual(TEXT("The field stands round the chosen stage"), Field->GetStageIndex(), Stage);
				// (2026-11-24: more ball pads out on the field: the layout's own and one on each patch of open ground.)
				Test->TestTrue(FString::Printf(TEXT("Plenty of ball pads out on the field (%d)"), Field->GetBallPoints().Num()),
					Field->GetBallPoints().Num() >= 40);
				// (2026-11-24) ステージ1: warp pads out on the new ground too, linked with the stage's own.
				if (Stage == 0)
				{
					int32 Out = 0, Linked = 0, Total = 0;
					const AActor* StageActor = nullptr;
					for (TActorIterator<AChaosImpactWarpPad> It(World); It; ++It)
					{
						++Total;
						const FVector Local = It->GetActorLocation() - Field->GetActorLocation();
						if (FMath::Max(FMath::Abs(Local.X), FMath::Abs(Local.Y)) > 4000.0)
						{
							++Out;
							Test->TestFalse(TEXT("The new warp pad stands on the field"), Field->IsOutside(It->GetActorLocation() + FVector(0.0f, 0.0f, 50.0f)));
						}
						else
						{
							StageActor = It->GetAttachParentActor();
						}
					}
					for (TActorIterator<AChaosImpactWarpPad> It(World); It; ++It)
					{
						Linked += It->GetAttachParentActor() == StageActor && StageActor ? 1 : 0;
					}
					Test->TestEqual(TEXT("Four warp pads out on the new ground"), Out, 4);
					Test->TestEqual(FString::Printf(TEXT("All %d warp pads link up"), Total), Linked, Total);
				}
				Test->TestNotNull(TEXT("The area is there"), Zone);
				for (const FChaosImpactRoyaleEntry& Entry : Match->Royale.Entries)
				{
					const AChaosImpactCharacter* Pawn = Entry.Member ? Cast<AChaosImpactCharacter>(Entry.Member->GetPawn()) : nullptr;
					Test->TestTrue(TEXT("Everyone is on the field"), Pawn && !Field->IsOutside(Pawn->GetActorLocation()));
					Test->TestEqual(TEXT("5 HP"), Pawn ? Pawn->GetMaxHealth() : 0.0f, ChaosImpactMatch::RoyaleHealth);
					Test->TestEqual(TEXT("5 HP in the roster"), Entry.Health, ChaosImpactMatch::RoyaleHealth);
				}
				if (bTeams)
				{
					// Each team together, the two far apart.
					for (const FChaosImpactRoyaleEntry& A : Match->Royale.Entries)
					{
						for (const FChaosImpactRoyaleEntry& B : Match->Royale.Entries)
						{
							const APawn* PA = A.Member ? A.Member->GetPawn() : nullptr;
							const APawn* PB = B.Member ? B.Member->GetPawn() : nullptr;
							if (!PA || !PB || PA == PB)
							{
								continue;
							}
							const float Apart = static_cast<float>(FVector::Dist2D(PA->GetActorLocation(), PB->GetActorLocation()));
							if (A.Team == B.Team)
							{
								Test->TestTrue(FString::Printf(TEXT("Team mates start together (%.0f)"), Apart), Apart < 700.0f);
							}
							else
							{
								Test->TestTrue(FString::Printf(TEXT("Teams start far apart (%.0f)"), Apart), Apart > 6000.0f);
							}
						}
					}
				}
				for (const FChaosImpactRoyaleEntry& Entry : Match->Royale.Entries)
				{
					if (AChaosImpactCharacter* Pawn = Entry.Member ? Cast<AChaosImpactCharacter>(Entry.Member->GetPawn()) : nullptr)
					{
						Pawn->SetTrainingMenuFrozen(!bTeams || !Entry.Member->IsABot());
					}
				}
				Center = Field->GetActorLocation();
				// Straight down over the whole field.
				View(Center + FVector(0.0f, 0.0f, 24500.0f), FRotator(-90.0f, 0.0f, 0.0f));
				Step = 2;
				NextAt = Now + 2.5;
				return false;
			}
			case 2:
			{
				// (Anything tall standing out on the new ground, by its owner: for finding strays in the pictures.)
				int32 Logged = 0;
				for (TActorIterator<AActor> It(World); It && Logged < 40; ++It)
				{
					TArray<UPrimitiveComponent*> Parts;
					It->GetComponents(Parts);
					for (const UPrimitiveComponent* Part : Parts)
					{
						if (!Part || !Part->IsVisible() || !Part->IsRegistered() || It->IsA<AChaosImpactRoyaleField>())
						{
							continue;
						}
						const FBox Box = Part->Bounds.GetBox();
						const FVector Lo = Box.Min - Center, Hi = Box.Max - Center;
						const float Reach = FMath::Max(FMath::Max(FMath::Abs(Lo.X), FMath::Abs(Hi.X)), FMath::Max(FMath::Abs(Lo.Y), FMath::Abs(Hi.Y)));
						if (Reach > 4300.0f && Reach < 9000.0f && Hi.Z > 250.0f && Box.GetExtent().Size() < 20000.0f && Logged++ < 40)
						{
							UE_LOG(LogTemp, Log, TEXT("ROYALEFIELD stray? %s.%s (%s) lo %s hi %s"), *It->GetName(), *Part->GetName(), *It->GetClass()->GetName(),
								*Lo.ToCompactString(), *Hi.ToCompactString());
						}
					}
				}
				// (2026-11-24) Nothing out on the field floats: whatever stands there (the field's own pieces and what the stage
				// kept) rests on something. Traced straight down from under its middle and four points toward its corners.
				{
					const float Inner = Field->GetHalfExtent();
					int32 Floating = 0;
					FCollisionQueryParams Query(TEXT("RoyaleFloat"), false);
					for (TActorIterator<AActor> It(World); It; ++It)
					{
						if (It->IsA<ACharacter>() || It->IsA<AChaosImpactSuddenDeathZone>() || It->IsA<ACameraActor>())
						{
							continue;
						}
						TArray<UPrimitiveComponent*> Parts;
						It->GetComponents(Parts);
						for (UPrimitiveComponent* Part : Parts)
						{
							if (!Part || !Part->IsRegistered() || !Part->IsVisible() || Part->bHiddenInGame || !Part->IsA<UStaticMeshComponent>())
							{
								continue;
							}
							const FBox Box = Part->Bounds.GetBox();
							const FVector Lo = Box.Min - Center, Hi = Box.Max - Center;
							const float Reach = FMath::Max(FMath::Max(FMath::Abs(Lo.X), FMath::Abs(Hi.X)), FMath::Max(FMath::Abs(Lo.Y), FMath::Abs(Hi.Y)));
							const FVector Extent = Box.GetExtent();
							if (Lo.Z < 4.0f || Lo.Z > 1500.0f || Reach > Inner + 200.0f || Extent.X > 3000.0f || Extent.Y > 3000.0f)
							{
								continue;
							}
							Query.ClearIgnoredSourceObjects();
							Query.AddIgnoredComponent(Part);
							float Gap = TNumericLimits<float>::Max();
							for (const FVector2D Toward : {FVector2D(0.0, 0.0), FVector2D(0.6, 0.6), FVector2D(-0.6, 0.6), FVector2D(0.6, -0.6), FVector2D(-0.6, -0.6)})
							{
								const FVector From(Box.GetCenter().X + Extent.X * Toward.X, Box.GetCenter().Y + Extent.Y * Toward.Y, Box.Min.Z + 2.0f);
								FHitResult Hit;
								const float Down = World->LineTraceSingleByChannel(Hit, From, From - FVector(0.0f, 0.0f, 4000.0f), ECC_Visibility, Query)
									? static_cast<float>(From.Z - Hit.ImpactPoint.Z) - 2.0f : 4000.0f;
								Gap = FMath::Min(Gap, Down);
							}
							if (Gap > 20.0f)
							{
								const bool bOurs = It->IsA<AChaosImpactRoyaleField>();
								UE_LOG(LogTemp, Log, TEXT("ROYALEFIELD floating %s.%s (%s) gap %.0f lo %s hi %s mesh %s"), *It->GetName(), *Part->GetName(),
									bOurs ? TEXT("field") : TEXT("stage"), Gap, *Lo.ToCompactString(), *Hi.ToCompactString(),
									*GetNameSafe(Cast<UStaticMeshComponent>(Part)->GetStaticMesh()));
								// (The field's own pieces must all stand on something; the stage's are only listed, as they were built.)
								Floating += bOurs && Part->IsCollisionEnabled() ? 1 : 0;
							}
						}
					}
					Test->TestEqual(TEXT("Nothing solid floats out on the field"), Floating, 0);
				}
				Shot(TEXT("0_Top"), false);
			}
				Step = 3;
				NextAt = Now + 0.5;
				return false;
			case 3:
				// Where the stage meets the new ground (its east side) and the cover beyond, from a little way off.
				View(Center + FVector(7000.0f, -4200.0f, 2600.0f), (Center + FVector(2600.0f, 0.0f, 0.0f) - (Center + FVector(7000.0f, -4200.0f, 2600.0f))).Rotation());
				Step = 4;
				NextAt = Now + 2.0;
				return false;
			case 4:
				Shot(TEXT("1_Edge"), false);
				Step = 5;
				NextAt = Now + 0.5;
				return false;
			case 5:
				View(Center + FVector(-6800.0f, 6800.0f, 3000.0f), (Center + FVector(-2000.0f, 2000.0f, 0.0f) - (Center + FVector(-6800.0f, 6800.0f, 3000.0f))).Rotation());
				Step = 6;
				NextAt = Now + 2.0;
				return false;
			case 6:
			{
				Shot(TEXT("2_Corner"), false);
				// (2026-11-24) The last circle was drawn somewhere on the field, the draw differs match to match, and every
				// circle on the way lies inside the one before.
				if (Zone)
				{
					const FVector2D Final = Zone->GetRoyaleFinal();
					const FVector FinalAt = Zone->GetActorLocation() + FVector(Final.X, Final.Y, 0.0f);
					Test->TestFalse(FString::Printf(TEXT("The last circle is on the field (%s)"), *Final.ToString()), Field->IsOutside(FinalAt + FVector(0.0f, 0.0f, 50.0f)));
					const float Half = Field->GetHalfExtent();
					const float Last = Half * AChaosImpactSuddenDeathZone::RoyaleSteps[AChaosImpactSuddenDeathZone::RoyaleStepCount - 2].Share;
					int32 Different = 0;
					const FVector First = Field->PickZoneFinal(Last);
					for (int32 Draw = 0; Draw < 6; ++Draw)
					{
						Different += FVector::Dist2D(Field->PickZoneFinal(Last), First) > 500.0f ? 1 : 0;
					}
					Test->TestTrue(FString::Printf(TEXT("The last circle's place is drawn at random (%d of 6 elsewhere)"), Different), Different >= 4);
					float Was = Half * AChaosImpactSuddenDeathZone::RoyaleStartShare;
					bool bNested = true;
					for (int32 Index = 0; Index + 1 < AChaosImpactSuddenDeathZone::RoyaleStepCount; ++Index)
					{
						const float Next = Half * AChaosImpactSuddenDeathZone::RoyaleSteps[Index].Share;
						bNested &= FVector::Dist2D(Zone->GetCenterFor(Was), Zone->GetCenterFor(Next)) + Next <= Was + 1.0f;
						Was = Next;
					}
					Test->TestTrue(TEXT("Each circle lies inside the one before"), bNested);
					// (2026-11-24) Never a last circle without a ball pad in it.
					float NearestPad = TNumericLimits<float>::Max();
					int32 PadsInStage = 0;
					for (TActorIterator<AChaosImpactBallSpawner> It(World); It; ++It)
					{
						NearestPad = FMath::Min(NearestPad, static_cast<float>(FVector::Dist2D(It->GetActorLocation(), FinalAt)));
						const FVector Local = It->GetActorLocation() - Center;
						PadsInStage += FMath::Max(FMath::Abs(Local.X), FMath::Abs(Local.Y)) < 2500.0 ? 1 : 0;
					}
					Test->TestTrue(FString::Printf(TEXT("A ball pad inside the last circle (nearest %.0f, radius %.0f)"), NearestPad, Last),
						NearestPad < Last * 0.8f);
					Test->TestTrue(FString::Printf(TEXT("Plenty of pads on the stage in the middle too (%d)"), PadsInStage), PadsInStage >= 8);
					// (The rest as before: round the stage's middle.)
					Zone->SetRoyaleFinal(FVector2D::ZeroVector);
				}
				// The area well on: small, round the stage; everyone out on the edge is outside it.
				if (Zone)
				{
					Zone->BeginRoyale(Field->GetHalfExtent(), Match->GetServerWorldTimeSeconds() - (bTeams ? 210.0 : 240.0));
				}
				const AChaosImpactCharacter* Mine = Cast<AChaosImpactCharacter>(PC->GetPawn());
				HealthBefore = Mine ? Mine->GetHealth() : 0.0f;
				CPUDistanceBefore = 0.0f;
				for (TActorIterator<AChaosImpactCPUController> It(World); It; ++It)
				{
					if (const APawn* Pawn = It->GetPawn())
					{
						CPUDistanceBefore += static_cast<float>(FVector::Dist2D(Pawn->GetActorLocation(), Center));
					}
				}
				PC->SetViewTarget(PC->GetPawn());
				Step = 7;
				NextAt = Now + 2.6;
				return false;
			}
			case 7:
			{
				const AChaosImpactCharacter* Mine = Cast<AChaosImpactCharacter>(PC->GetPawn());
				Test->TestTrue(TEXT("Outside the area"), Zone && Mine && !Zone->IsInside(Mine->GetActorLocation()));
				Test->TestEqual(TEXT("A point lost to the area in 2 s"), Mine ? Mine->GetHealth() : 0.0f, HealthBefore - 1.0f);
				Shot(TEXT("3_Outside"), true);
				Step = 8;
				NextAt = Now + 0.5;
				return false;
			}
			case 8:
				PC->SetOverviewMapOpen(true);
				Step = 9;
				NextAt = Now + 2.5;
				return false;
			case 9:
			{
				Shot(TEXT("4_Map"), true);
				PC->SetOverviewMapOpen(false);
				int32 Heal = 0;
				for (TActorIterator<AChaosImpactBallSpawner> It(World); It; ++It)
				{
					Heal += It->GetChance(EChaosImpactBallType::Heal) > 0.0f ? 1 : 0;
				}
				Test->TestTrue(TEXT("The pads put out heal balls"), Heal > 0);
				if (bTeams)
				{
					float After = 0.0f;
					for (TActorIterator<AChaosImpactCPUController> It(World); It; ++It)
					{
						if (const APawn* Pawn = It->GetPawn())
						{
							After += static_cast<float>(FVector::Dist2D(Pawn->GetActorLocation(), Center));
						}
					}
					Test->TestTrue(FString::Printf(TEXT("The CPUs make for the area (%.0f -> %.0f)"), CPUDistanceBefore, After), After < CPUDistanceBefore - 1500.0f);
				}
				if (!bTeams)
				{
					Step = 90;
					return false;
				}
				// Over: everyone but the first out.
				for (int32 Index = 1; Index < Match->Royale.Entries.Num(); ++Index)
				{
					if (AChaosImpactCharacter* Pawn = Match->Royale.Entries[Index].Member ? Cast<AChaosImpactCharacter>(Match->Royale.Entries[Index].Member->GetPawn()) : nullptr)
					{
						Pawn->EliminateFromBattleRoyale();
					}
				}
				Step = 10;
				return false;
			}
			case 90:
			{
				// (2026-11-24) A CPU holding the player caught in a prison ball, near the area's edge (inside it): it throws
				// them out into the red.
				AChaosImpactCharacter* Mine = Cast<AChaosImpactCharacter>(PC->GetPawn());
				AChaosImpactCharacter* Captor = nullptr;
				// (The CPU with a hand free: a full pair of hands cannot take a captive.)
				for (TActorIterator<AChaosImpactCPUController> It(World); It; ++It)
				{
					AChaosImpactCharacter* Each = Cast<AChaosImpactCharacter>(It->GetPawn());
					if (Each && !Each->IsEliminated() && (!Captor || Each->GetCarriedBallCount() < Captor->GetCarriedBallCount()))
					{
						Captor = Each;
					}
				}
				if (!Mine || !Captor || !Zone)
				{
					Test->AddError(TEXT("No player, CPU or area for the prison throw"));
					Step = 91;
					return false;
				}
				// (The area a little wider, its edge out on the new ground rather than among the stage's own walls.)
				Zone->BeginRoyale(Field->GetHalfExtent(), Match->GetServerWorldTimeSeconds() - 200.0);
				const float Radius = Zone->GetRadius();
				const FVector Middle = Zone->GetCenterFor(Radius);
				// A spot 600 inside the edge whose way out to the edge and beyond is open ground.
				FVector Spot = Middle + FVector(Radius - 600.0f, 0.0f, 120.0f);
				for (int32 Way = 0; Way < 36; ++Way)
				{
					const FVector Dir = FVector(1.0f, 0.0f, 0.0f).RotateAngleAxis(10.0f * Way, FVector::UpVector);
					const FVector Try = Middle + Dir * (Radius - 600.0f) + FVector(0.0f, 0.0f, 120.0f);
					FHitResult Block;
					const bool bOpen = !World->SweepSingleByObjectType(Block, Try - Dir * 200.0f, Try + Dir * 1300.0f, FQuat::Identity,
						FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(60.0f));
					// (On a floor: not over the harbour's water or a pit.)
					FHitResult Floor;
					const bool bFloor = World->LineTraceSingleByObjectType(Floor, Try, Try - FVector(0.0f, 0.0f, 300.0f), FCollisionObjectQueryParams(ECC_WorldStatic))
						&& World->LineTraceSingleByObjectType(Floor, Try + Dir * 300.0f, Try + Dir * 300.0f - FVector(0.0f, 0.0f, 300.0f), FCollisionObjectQueryParams(ECC_WorldStatic));
					if (bOpen && bFloor && !Field->IsOutside(Try + Dir * 1000.0f))
					{
						Spot = Try;
						break;
					}
				}
				Captor->SetTrainingMenuFrozen(false);
				Mine->SetTrainingMenuFrozen(false);
				// (Placed outright: a teleport refuses a spot with a container or a wall close by.)
				Captor->SetActorLocation(Spot, false, nullptr, ETeleportType::TeleportPhysics);
				Mine->SetActorLocation(Spot + FVector(0.0f, 160.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
				CaptiveHealthBefore = Mine->GetHealth();
				const bool bCaught = Mine->GetBallForm()->Capture(Captor);
				AChaosImpactBuddyBall* Cage = Mine->GetBallForm()->GetFormBall();
				const bool bHeld = false;
				UE_LOG(LogTemp, Log, TEXT("ROYALEFIELD prison: caught %d cage %d held %d (captor balls %d/%d, frozen %d, eliminated %d, prison mode %d, player move-proof %d dashing %d)"),
					bCaught ? 1 : 0, Cage ? 1 : 0, bHeld ? 1 : 0, Captor->GetCarriedBallCount(), Captor->GetMaximumCarriedBalls(),
					Captor->IsTrainingMenuFrozen() ? 1 : 0, Mine->IsEliminated() ? 1 : 0, ChaosImpactBallTypes::IsPrisonMode(World) ? 1 : 0,
					Mine->IsMoveProof() ? 1 : 0, Mine->IsDashing() ? 1 : 0);
				Test->TestTrue(TEXT("The player is caught in a prison ball"), bCaught && Cage);
				CaptiveRadius = Radius;
				CaptiveMiddle = Middle;
				CaptorCPU = Captor;
				PickupTries = 0;
				Step = 92;
				NextAt = Now + 0.7;
				return false;
			}
			case 92:
			{
				// (Once the cage has popped out: picked up by the CPU, if it has not taken it itself already.)
				AChaosImpactCharacter* Mine = Cast<AChaosImpactCharacter>(PC->GetPawn());
				AChaosImpactBuddyBall* Cage = Mine ? Mine->GetBallForm()->GetFormBall() : nullptr;
				AChaosImpactCharacter* Captor = CaptorCPU.Get();
				if (Captor && Captor->IsChargingThrow() && Cage && Cage->GetCarrier() != Captor)
				{
					Captor->CancelChargingThrow();
				}
				// (Both hands full, with ninety pads about: one put down to take the captive.)
				if (Captor && Cage && Cage->GetCarrier() != Captor && Captor->GetCarriedBallCount() >= Captor->GetMaximumCarriedBalls())
				{
					Captor->RequestDropBall();
				}
				const bool bHeld = Cage && Captor && (Cage->GetCarrier() == Captor || Cage->ConsumePickup(Captor));
				if (!bHeld && ++PickupTries < 40)
				{
					NextAt = Now + 0.05;
					return false;
				}
				Test->TestTrue(FString::Printf(TEXT("The CPU holds the player caught in a prison ball (try %d, its balls %d, cage free %d, can take %d, cage at %s, captor at %s)"),
					PickupTries, Captor ? Captor->GetCarriedBallCount() : -1, Cage && Cage->IsPickupAvailable() ? 1 : 0,
					Cage && Captor && Cage->CanBeCollectedBy(Captor) ? 1 : 0, Cage ? *Cage->GetActorLocation().ToCompactString() : TEXT("-"),
					Captor ? *Captor->GetActorLocation().ToCompactString() : TEXT("-")), bHeld);
				Step = 93;
				ThrowWatchUntil = Now + 3.2;
				bCaptiveThrown = false;
				return false;
			}
			case 93:
			{
				// Watched till it leaves the CPU's hands (or the time is up).
				const AChaosImpactCharacter* Mine = Cast<AChaosImpactCharacter>(PC->GetPawn());
				const AChaosImpactBuddyBall* Cage = Mine ? Mine->GetBallForm()->GetFormBall() : nullptr;
				bCaptiveThrown |= Cage && Cage->IsLaunched() && !Cage->GetCarrier();
				if (!bCaptiveThrown && Now < ThrowWatchUntil && Cage)
				{
					NextAt = Now + 0.03;
					return false;
				}
				Step = 91;
				NextAt = Now + 1.0;
				return false;
			}
			case 91:
			{
				const AChaosImpactCharacter* Mine = Cast<AChaosImpactCharacter>(PC->GetPawn());
				const AChaosImpactBuddyBall* Cage = Mine ? Mine->GetBallForm()->GetFormBall() : nullptr;
				const FVector Where = Cage ? Cage->GetActorLocation() : Mine ? Mine->GetActorLocation() : FVector::ZeroVector;
				const float Out = static_cast<float>(FVector::Dist2D(Where, Zone ? Zone->GetCenter() : CaptiveMiddle)) - (Zone ? Zone->GetRadius() : CaptiveRadius);
				// Put to use: out in the red, or smashed into a wall or an opponent (a point off the captive either way).
				const float Lost = CaptiveHealthBefore - (Mine ? Mine->GetHealth() : CaptiveHealthBefore);
				Test->TestTrue(FString::Printf(TEXT("The CPU threw its captive rather than hold on to it (%.0f past the edge, %.0f HP lost)"), Out, Lost),
					bCaptiveThrown || Out > 0.0f || Lost >= 1.0f);
				Shot(TEXT("5_CaptiveOut"), true);
				for (int32 Index = 1; Index < Match->Royale.Entries.Num(); ++Index)
				{
					if (AChaosImpactCharacter* Pawn = Match->Royale.Entries[Index].Member ? Cast<AChaosImpactCharacter>(Match->Royale.Entries[Index].Member->GetPawn()) : nullptr)
					{
						Pawn->EliminateFromBattleRoyale();
					}
				}
				Step = 10;
				return false;
			}
			case 10:
				if (Match->Phase != EChaosImpactOnlinePhase::Results)
				{
					return false;
				}
				if (bSingle || Case >= 6)
				{
					return true;
				}
				++Case;
				Step = 0;
				NextAt = Now + 2.0;
				return false;
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Case = 0;
		int32 Step = 0;
		bool bSingle = false;
		FVector Center = FVector::ZeroVector;
		float HealthBefore = 0.0f;
		float CPUDistanceBefore = 0.0f;
		float CaptiveRadius = 0.0f;
		FVector CaptiveMiddle = FVector::ZeroVector;
		TWeakObjectPtr<AChaosImpactCharacter> CaptorCPU;
		int32 PickupTries = 0;
		float CaptiveHealthBefore = 0.0f;
		double ThrowWatchUntil = 0.0;
		bool bCaptiveThrown = false;
		TWeakObjectPtr<ACameraActor> Camera;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactRoyaleFieldTest, "ChaosImpact.BattleRoyale.Field",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactRoyaleFieldTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FRoyaleFieldCommand(this));
	return true;
}

#endif

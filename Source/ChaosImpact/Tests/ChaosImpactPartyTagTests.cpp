#if WITH_DEV_AUTOMATION_TESTS
// ゾンビドッジ / 爆弾ドッジ (2026-11-24): a whole match of each on this machine against CPUs, and a guest's view of a host's
// match (ChaosImpact.Party.TagOnline, a second process joined to a listen host started with -CIAutoVersus=0:2:20:zombie or
// :bomb). Run the local ones on /Game/ChaosImpact/Versus/Levels/Lvl_VS_Stage1?CITraining=1?CIVersus=1?CITargets=0
// (stage 1 has warp pads: they must be put away). Pictures to Saved/PartyQA/Tag_*.png.
#include "Misc/AutomationTest.h"
#include "ChaosImpactBallSpawner.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameMode.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactMatchTypes.h"
#include "ChaosImpactPartyTag.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactWarpPad.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	UWorld* TagWorld()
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

	void TagShot(const FString& Name)
	{
		FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PartyQA"), Name), true, false);
	}

	/** A hit from By on Victim (as their ball would land: the host's judgement). */
	void TagHit(AChaosImpactCharacter* Victim, AChaosImpactCharacter* By)
	{
		UGameplayStatics::ApplyDamage(Victim, 1.0f, By ? By->GetController() : nullptr, By, nullptr);
	}

	/** ゾンビドッジ: a zombie's hits until the human is down to 0 and turns (at most 12). */
	void TagHitUntilTurned(AChaosImpactCharacter* Victim, AChaosImpactCharacter* By)
	{
		for (int32 Try = 0; Try < 12 && Victim && !ChaosImpactPartyTag::IsZombie(Victim); ++Try)
		{
			TagHit(Victim, By);
		}
	}

	int32 CountWarpPadsInPlay(UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<AChaosImpactWarpPad> It(World); It; ++It)
		{
			Count += It->IsSetAside() ? 0 : 1;
		}
		return Count;
	}

	TArray<AChaosImpactCharacter*> TagPawns(const AChaosImpactGameState* Match, const bool bZombies)
	{
		TArray<AChaosImpactCharacter*> Out;
		for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
		{
			if (AChaosImpactCharacter* Pawn = Cast<AChaosImpactCharacter>(Member->GetPawn()); Pawn && Member->bPartyZombie == bZombies)
			{
				Out.Add(Pawn);
			}
		}
		return Out;
	}

	class FZombieMatchCommand : public IAutomationLatentCommand
	{
	public:
		explicit FZombieMatchCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			UWorld* World = TagWorld();
			auto* GM = World ? World->GetAuthGameMode<AChaosImpactGameMode>() : nullptr;
			auto* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 240.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d"), Step));
				return true;
			}
			if (!GM || !Match || Now < WaitUntil)
			{
				return false;
			}
			switch (Step)
			{
			case 0:
			{
				FChaosImpactMatchRules Rules;
				Rules.PartyRule = ChaosImpactMatch::PartyZombie;
				Rules.Minutes = 3;
				Rules.CPUCount = 5;
				Rules.CPULevel = 1;
				GM->ConfigureVersusMatch(Rules);
				Test->TestTrue(TEXT("The rule is ゾンビドッジ"), Match->Rules.IsZombieDodge());
				Test->TestEqual(TEXT("Three minutes"), Match->Rules.Minutes, 3);
				GM->ConfirmTeamsAndStart();
				Step = 10;
				WaitUntil = Now + 2.4;
				return false;
			}
			case 10:
				// The opening: what this rule asks of everyone, before GO.
				TagShot(TEXT("Tag_Zombie_Intro.png"));
				Step = 1;
				return false;
			case 1:
				if (Match->Phase != EChaosImpactOnlinePhase::Match || Match->GetPhaseElapsedSeconds() < 1.6f)
				{
					return false;
				}
				{
					const TArray<AChaosImpactCharacter*> Zombies = TagPawns(Match, true);
					const TArray<AChaosImpactCharacter*> Humans = TagPawns(Match, false);
					Test->TestEqual(TEXT("Six competitors: two first zombies"), Zombies.Num(), 2);
					Test->TestEqual(TEXT("...and four humans"), Humans.Num(), 4);
					Test->TestEqual(TEXT("The warp pads are put away"), CountWarpPadsInPlay(World), 0);
					TagShot(TEXT("Tag_Zombie_Start.png"));
					if (Zombies.Num() < 1 || Humans.Num() < 2)
					{
						return true;
					}
					// (2026-11-24) A zombie's hit hurts a human as usual; only at 0 health do they turn (not knocked out).
					AChaosImpactCharacter* Zombie = Zombies[0];
					AChaosImpactCharacter* Human = Humans[0];
					const float Health = Human->GetHealth();
					TagHit(Human, Zombie);
					Test->TestFalse(TEXT("One zombie hit does not turn a human"), ChaosImpactPartyTag::IsZombie(Human));
					Test->TestEqual(TEXT("...but costs them 1"), Human->GetHealth(), Health - 1.0f);
					TagHitUntilTurned(Human, Zombie);
					Test->TestTrue(TEXT("At 0 health the human turns"), ChaosImpactPartyTag::IsZombie(Human));
					Test->TestFalse(TEXT("...without being knocked out"), Human->IsEliminated());
					Test->TestEqual(TEXT("...health back as a zombie"), Human->GetHealth(), Human->GetMaxHealth());
					// A human's hit stops a zombie (no health lost either).
					AChaosImpactCharacter* Stopper = Humans[1];
					const float ZombieHealth = Zombie->GetHealth();
					TagHit(Zombie, Stopper);
					Test->TestTrue(TEXT("A human's hit stuns a zombie"), ChaosImpactPartyTag::IsStunned(Zombie));
					Test->TestEqual(TEXT("...without hurting it"), Zombie->GetHealth(), ZombieHealth);
					Test->TestTrue(TEXT("A stunned zombie cannot act"), Zombie->IsMatchInputLocked());
					// Humans hitting humans: nothing.
					if (Humans.Num() >= 3)
					{
						TagHit(Humans[2], Stopper);
						Test->TestFalse(TEXT("A human's hit on a human does nothing"), ChaosImpactPartyTag::IsZombie(Humans[2]));
					}
					StunnedZombie = Zombie;
				}
				WaitUntil = Now + 0.4;
				Step = 2;
				return false;
			case 2:
			{
				AChaosImpactCharacter* Zombie = StunnedZombie.Get();
				Test->TestTrue(TEXT("Stunned: it stands still"), Zombie && Zombie->GetCharacterMovement()->MaxWalkSpeed < 1.0f);
				TagShot(TEXT("Tag_Zombie_Stun.png"));
				WaitUntil = Now + 2.6;
				Step = 3;
				return false;
			}
			case 3:
			{
				AChaosImpactCharacter* Zombie = StunnedZombie.Get();
				Test->TestFalse(TEXT("The stun wears off"), Zombie && ChaosImpactPartyTag::IsStunned(Zombie));
				Test->TestTrue(TEXT("A zombie always has a ball to hand"), Zombie && (Zombie->GetCarriedBallCount() >= 1 || Zombie->IsChargingThrow()
					|| Zombie->IsThrowReleasePending()));
				HumansBeforePlay = TagPawns(Match, false).Num();
				WaitUntil = Now + 45.0;
				Step = 4;
				return false;
			}
			case 4:
			{
				// Forty-five seconds of CPUs playing: the zombies hunt the humans down.
				const int32 HumansNow = TagPawns(Match, false).Num();
				UE_LOG(LogTemp, Display, TEXT("TAGTEST zombie CPUs: humans %d -> %d"), HumansBeforePlay, HumansNow);
				for (const AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
				{
					UE_LOG(LogTemp, Display, TEXT("TAGTEST %s zombie %d throws %d hits %d dodges %d points %d"), *Member->GetPlayerName(),
						Member->bPartyZombie ? 1 : 0, Member->Throws, Member->Hits, Member->Dodges, Member->Points);
				}
				Test->TestTrue(FString::Printf(TEXT("The CPU zombies turn humans (%d -> %d)"), HumansBeforePlay, HumansNow),
					HumansNow < HumansBeforePlay || Match->Phase != EChaosImpactOnlinePhase::Match);
				TagShot(TEXT("Tag_Zombie_Play.png"));
				// Everyone left turned: the match ends there.
				const TArray<AChaosImpactCharacter*> Zombies = TagPawns(Match, true);
				for (AChaosImpactCharacter* Human : TagPawns(Match, false))
				{
					if (!Zombies.IsEmpty())
					{
						TagHitUntilTurned(Human, Zombies[0]);
					}
				}
				WaitUntil = Now + 1.0;
				Step = 5;
				return false;
			}
			default:
				Test->TestTrue(TEXT("All turned: the match is over"), Match->Phase != EChaosImpactOnlinePhase::Match);
				Test->TestEqual(TEXT("...and the zombies won"), static_cast<int32>(Match->PartyTagWinner), 2);
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double WaitUntil = 0.0;
		int32 Step = 0;
		int32 HumansBeforePlay = 0;
		TWeakObjectPtr<AChaosImpactCharacter> StunnedZombie;
	};

	class FBombMatchCommand : public IAutomationLatentCommand
	{
	public:
		explicit FBombMatchCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		AChaosImpactPartyBomb* AnyBomb(const AChaosImpactGameState* Match) const
		{
			for (AChaosImpactPartyBomb* Bomb : Match->PartyBombs)
			{
				if (IsValid(Bomb) && !Bomb->IsSpent() && Bomb->GetHolder())
				{
					return Bomb;
				}
			}
			return nullptr;
		}

		virtual bool Update() override
		{
			UWorld* World = TagWorld();
			auto* GM = World ? World->GetAuthGameMode<AChaosImpactGameMode>() : nullptr;
			auto* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 240.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d"), Step));
				return true;
			}
			if (Step == 4 && Match)
			{
				// While the CPUs play: every time the bomb finds a new holder.
				const AChaosImpactPartyBomb* Bomb = Match->PartyBombs.Num() > 0 ? Match->PartyBombs[0].Get() : nullptr;
				APawn* Holder = Bomb && !Bomb->IsSpent() ? Bomb->GetHolder() : nullptr;
				if (Holder && FPlatformTime::Seconds() - NoteAt > 2.0)
				{
					NoteAt = FPlatformTime::Seconds();
					const AChaosImpactCharacter* Fighter = Cast<AChaosImpactCharacter>(Holder);
					UE_LOG(LogTemp, Log, TEXT("BombPlay: %s state %d balls %d frozen %d at %s ctrl %s"), *Holder->GetName(), static_cast<int32>(Bomb->GetState()),
						Fighter ? Fighter->GetCarriedBallCount() : -1, Fighter && Fighter->IsTrainingMenuFrozen() ? 1 : 0,
						*Holder->GetActorLocation().ToCompactString(), Holder->GetController() ? *Holder->GetController()->GetName() : TEXT("none"));
				}
				const bool bFlying = Bomb && Bomb->GetState() == EChaosImpactBombState::Flying;
				BombThrows += bFlying && !bWasFlying ? 1 : 0;
				bWasFlying = bFlying;
				if (Holder && Holder != LastHolder.Get())
				{
					HolderChanges += LastHolder.IsValid() ? 1 : 0;
					LastHolder = Holder;
				}
			}
			if (!GM || !Match || Now < WaitUntil)
			{
				return false;
			}
			switch (Step)
			{
			case 0:
			{
				FChaosImpactMatchRules Rules;
				Rules.PartyRule = ChaosImpactMatch::PartyBomb;
				Rules.Minutes = 3;
				Rules.CPUCount = 5;
				Rules.CPULevel = 1;
				GM->ConfigureVersusMatch(Rules);
				Test->TestTrue(TEXT("The rule is 爆弾ドッジ"), Match->Rules.IsBombDodge());
				GM->ConfirmTeamsAndStart();
				Step = 10;
				WaitUntil = Now + 2.4;
				return false;
			}
			case 10:
				TagShot(TEXT("Tag_Bomb_Intro.png"));
				Step = 1;
				return false;
			case 1:
				if (Match->Phase != EChaosImpactOnlinePhase::Match || Match->GetPhaseElapsedSeconds() < 1.0f)
				{
					return false;
				}
				{
					Test->TestEqual(TEXT("One bomb at a time"), Match->PartyBombs.Num(), 1);
					Test->TestTrue(TEXT("No bell: it goes on to the last one"), Match->GetPhaseRemainingSeconds() > 600.0f);
					Test->TestEqual(TEXT("Everyone on the survivors' list"), Match->Royale.Entries.Num(), 6);
					Test->TestEqual(TEXT("The warp pads are put away"), CountWarpPadsInPlay(World), 0);
					AChaosImpactPartyBomb* Bomb = AnyBomb(Match);
					AChaosImpactCharacter* Holder = Bomb ? Cast<AChaosImpactCharacter>(Bomb->GetHolder()) : nullptr;
					if (!Holder)
					{
						Test->AddError(TEXT("No bomb holder"));
						return true;
					}
					Test->TestTrue(FString::Printf(TEXT("A new bomb's fuse (%.1f)"), Bomb->GetFuseLeft()), Bomb->GetFuseLeft() > 10.0f);
					Test->TestEqual(TEXT("Three health each"), Holder->GetHealth(), 3.0f);
					Test->TestTrue(TEXT("The holder walks a little quicker"), ChaosImpactPartyTag::GetSpeedScale(Holder) > 1.0f);
					// The holder's hit passes it on (nobody hurt); it cannot come straight back.
					AChaosImpactCharacter* Next = nullptr;
					AChaosImpactCharacter* Third = nullptr;
					for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
					{
						AChaosImpactCharacter* Pawn = Cast<AChaosImpactCharacter>(Member->GetPawn());
						if (Pawn && !ChaosImpactPartyTag::FindBombOf(Pawn))
						{
							(Next ? Third : Next) = Next ? (Third ? Third : Pawn) : Pawn;
						}
					}
					if (!Next || !Third)
					{
						Test->AddError(TEXT("Not enough without a bomb"));
						return true;
					}
					TagHit(Next, Holder);
					Test->TestTrue(TEXT("The holder's hit passes the bomb"), Bomb->GetHolder() == Next);
					Test->TestEqual(TEXT("...hurting nobody"), Next->GetHealth(), 3.0f);
					TagHit(Holder, Next);
					Test->TestTrue(TEXT("It cannot come straight back"), Bomb->GetHolder() == Next);
					// No ball but the bomb: no pads, nothing lying about.
					int32 Pads = 0;
					for (TActorIterator<AChaosImpactBallSpawner> It(World); It; ++It) { ++Pads; }
					Test->TestEqual(TEXT("No ball pads at all"), Pads, 0);
					// A miss lands in its circle: whoever steps in has it. (Third is brought in front of the camera first, and the
					// bomb lands out of everyone's reach once for a picture of its circle.)
					APawn* Local = World->GetFirstPlayerController() ? World->GetFirstPlayerController()->GetPawn() : nullptr;
					if (Local && Local != Third)
					{
						Third->SetActorLocation(Local->GetActorLocation() + FVector(0.0f, 380.0f, 0.0f));
					}
					// (A floor spot near the camera, out of everyone's reach.)
					const FVector Centre = Local ? Local->GetActorLocation() : Third->GetActorLocation();
					FVector Spot = Centre;
					for (int32 Try = 0; Try < 16; ++Try)
					{
						// (Beside the player on screen first (+Y is to the right): above or below, it would be under the HUD.)
						const float Angle = (Try % 2 == 0 ? 0.5f : -0.5f) * UE_PI + (Try / 2) * UE_TWO_PI / 16.0f;
						const FVector Probe = Centre + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f) * 420.0f;
						FHitResult Floor;
						if (!World->LineTraceSingleByChannel(Floor, Probe + FVector(0.0f, 0.0f, 100.0f), Probe - FVector(0.0f, 0.0f, 300.0f), ECC_Visibility)
							|| FMath::Abs(Floor.ImpactPoint.Z - (Centre.Z - 90.0f)) > 40.0f)
						{
							continue;
						}
						bool bClear = true;
						for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
						{
							bClear &= !Member->GetPawn() || FVector::Dist2D(Member->GetPawn()->GetActorLocation(), Floor.ImpactPoint) > 330.0f;
						}
						if (bClear)
						{
							Spot = Floor.ImpactPoint;
							break;
						}
					}
					Bomb->Land(Spot, Match->GetServerWorldTimeSeconds());
					LandTaker = Third;
					// (Checked a moment later, below.) Then burnt right down: it goes off on them (everyone held still meanwhile).
					for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
					{
						if (AChaosImpactCharacter* Pawn = Cast<AChaosImpactCharacter>(Member->GetPawn()))
						{
							Pawn->SetTrainingMenuFrozen(true);
						}
					}

					Victim = Third;
					TagShot(TEXT("Tag_Bomb_Start.png"));
				}
				WaitUntil = Now + 0.35;
				Step = 12;
				return false;
			case 12:
				// The circle, waiting for someone; then it lands at Third's feet.
				TagShot(TEXT("Tag_Bomb_Land.png"));
				if (const AChaosImpactPartyBomb* Lying = AnyBomb(Match))
				{
					const APawn* Local = World->GetFirstPlayerController() ? World->GetFirstPlayerController()->GetPawn() : nullptr;
					FVector2D OnScreen(-1.0, -1.0);
					if (World->GetFirstPlayerController())
					{
						World->GetFirstPlayerController()->ProjectWorldLocationToScreen(Lying->GetShownLocation(), OnScreen);
					}
					UE_LOG(LogTemp, Log, TEXT("BombLand: state %d at %s, local at %s, hidden %d, on screen %s"), static_cast<int32>(Lying->GetState()),
						*Lying->GetShownLocation().ToCompactString(), Local ? *Local->GetActorLocation().ToCompactString() : TEXT("-"), Lying->IsHidden() ? 1 : 0,
						*OnScreen.ToString());
				}
				WaitUntil = Now + 2.9;
				Step = 15;
				return false;
			case 15:
				// (2026-11-23, the user: throw again at once.) Lying in its circle, its thrower has the next one in hand already;
				// throwing it takes the bomb (the circle gone that moment).
				if (AChaosImpactPartyBomb* Bomb = AnyBomb(Match))
				{
					AChaosImpactCharacter* Thrower = Cast<AChaosImpactCharacter>(Bomb->GetHolder());
					Test->TestTrue(TEXT("Lying in its circle, its thrower has the next one in hand"), Thrower && Thrower->GetCarriedBallCount() > 0);
					Test->TestTrue(TEXT("...the bomb still lies there (past its old 2.6 s too)"), Bomb->GetState() == EChaosImpactBombState::Landed);
					if (Thrower)
					{
						Thrower->ThrowForTests(Thrower->GetActorForwardVector(), 0.2f);
					}
				}
				WaitUntil = Now + 0.25;
				Step = 16;
				return false;
			case 16:
				if (AChaosImpactPartyBomb* Bomb = AnyBomb(Match))
				{
					Test->TestTrue(TEXT("Thrown again: the bomb goes with the new throw, its circle gone"), Bomb->GetState() != EChaosImpactBombState::Landed);
				}
				if (AChaosImpactPartyBomb* Bomb = AnyBomb(Match); Bomb && LandTaker.IsValid())
				{
					Bomb->Land(LandTaker->GetActorLocation() - FVector(0.0f, 0.0f, LandTaker->GetSimpleCollisionHalfHeight()), Match->GetServerWorldTimeSeconds());
				}
				WaitUntil = Now + 0.3;
				Step = 11;
				return false;
			case 13:
				TagShot(TEXT("Tag_Bomb_Blast.png"));
				WaitUntil = Now + 0.25;
				Step = 14;
				return false;
			case 14:
				TagShot(TEXT("Tag_Bomb_Blast2.png"));
				WaitUntil = Now + 0.5;
				Step = 2;
				return false;
			case 11:
			{
				AChaosImpactPartyBomb* Bomb = AnyBomb(Match);
				Test->TestTrue(TEXT("Stepping into a landed bomb's circle: it is theirs"), Bomb && Bomb->GetHolder() == LandTaker.Get()
					&& Bomb->GetState() == EChaosImpactBombState::Held);
				TagShot(TEXT("Tag_Bomb_Circle.png"));
				for (int32 Burn = 0; Bomb && Burn < 12; ++Burn)
				{
					Bomb->Burn(ChaosImpactPartyTag::BombHitBurnSeconds, Match->GetServerWorldTimeSeconds());
				}
				WaitUntil = Now + 1.3;
				Step = 13;
				return false;
			}
			case 2:
			{
				AChaosImpactCharacter* Hurt = Victim.Get();
				Test->TestTrue(TEXT("Caught holding it when it went off: out"), Hurt && (Hurt->IsEliminated() || Match->IsRoyaleEliminated(Hurt->GetPlayerState())));
				Test->TestEqual(TEXT("No bomb for a moment"), Match->PartyBombs.Num(), 0);
				WaitUntil = Now + 3.0;
				Step = 3;
				return false;
			}
			case 3:
				Test->TestEqual(TEXT("A new bomb came after a moment"), Match->PartyBombs.Num(), 1);
				for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
				{
					if (AChaosImpactCharacter* Pawn = Cast<AChaosImpactCharacter>(Member->GetPawn()))
					{
						Pawn->SetTrainingMenuFrozen(false);
					}
				}
				TagShot(TEXT("Tag_Bomb_New.png"));
				// The CPUs play it out a while: they pass it on. (The player's own fighter stands idle in this test: if the new
				// bomb went to them, a CPU has it instead.)
				if (AChaosImpactPartyBomb* Bomb = AnyBomb(Match); Bomb && Bomb->GetHolder() && Bomb->GetHolder()->IsPlayerControlled())
				{
					for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
					{
						APawn* Pawn = Member->GetPawn();
						if (Pawn && !Pawn->IsPlayerControlled() && !Match->IsRoyaleEliminated(Member))
						{
							Bomb->GiveTo(Pawn, nullptr, Match->GetServerWorldTimeSeconds(), 0.0f);
							break;
						}
					}
				}
				LastHolder = Match->PartyBombs.Num() > 0 && Match->PartyBombs[0] ? Match->PartyBombs[0]->GetHolder() : nullptr;
				HolderChanges = 0;
				WaitUntil = Now + 20.0;
				Step = 4;
				return false;
			case 4:
			{
				// (A throw may well miss and only land it in its circle: thrown at all is what is asked of them.)
				Test->TestTrue(FString::Printf(TEXT("The CPUs play the bomb (%d throws, %d changes of hands in 20 s)"), BombThrows, HolderChanges),
					BombThrows + HolderChanges > 0);
				TagShot(TEXT("Tag_Bomb_Play.png"));
				// Down to the last one (the first still in): the match ends with them first.
				Winner = nullptr;
				for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
				{
					AChaosImpactCharacter* Pawn = Cast<AChaosImpactCharacter>(Member->GetPawn());
					if (!Pawn || Match->IsRoyaleEliminated(Member) || Pawn->IsEliminated())
					{
						continue;
					}
					if (!Winner.IsValid())
					{
						Winner = Member;
						continue;
					}
					Pawn->EliminateFromBattleRoyale();
				}
				WaitUntil = Now + 1.5;
				Step = 5;
				return false;
			}
			default:
			{
				Test->TestTrue(TEXT("The last one standing: the match is over"), Match->Phase != EChaosImpactOnlinePhase::Match);
				const FChaosImpactRoyaleEntry* Entry = Winner.IsValid() ? Match->GetRoyaleEntry(Winner.Get()) : nullptr;
				Test->TestEqual(TEXT("...and they are first"), Entry ? Entry->Place : 0, 1);
				return true;
			}
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double WaitUntil = 0.0;
		int32 Step = 0;
		TWeakObjectPtr<AChaosImpactCharacter> Victim;
		TWeakObjectPtr<AChaosImpactCharacter> LandTaker;
		TWeakObjectPtr<APawn> LastHolder;
		int32 HolderChanges = 0;
		int32 BombThrows = 0;
		bool bWasFlying = false;
		double NoteAt = 0.0;
		TWeakObjectPtr<AChaosImpactPlayerState> Winner;
	};

	/**
	 * Online (合言葉マッチ): the host (a listen server started with -CIAutoVersus=0:2:20:zombie or :bomb) and a guest, both
	 * running this. The host turns the guest into a zombie, or passes the guest a bomb; the guest sees it on its own machine
	 * (and walks at the rule's speed there), and its screen is shot.
	 */
	class FTagOnlineCommand : public IAutomationLatentCommand
	{
	public:
		explicit FTagOnlineCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 200.0)
			{
				Test->AddError(FString::Printf(TEXT("Stuck at step %d"), Step));
				return true;
			}
			UWorld* World = TagWorld();
			auto* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
			if (!Match || Now < WaitUntil || !World->GetGameInstance())
			{
				return false;
			}
			const bool bHost = World->GetNetMode() == NM_ListenServer;
			auto* PC = Cast<AChaosImpactPlayerController>(World->GetGameInstance()->GetFirstLocalPlayerController());
			AChaosImpactCharacter* Mine = PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
			const TCHAR* Side = bHost ? TEXT("Host") : TEXT("Guest");
			if (Match->Phase != EChaosImpactOnlinePhase::Match || !Mine || Match->GetPhaseElapsedSeconds() < 2.0f
				|| !(Match->IsZombieDodge() || Match->IsBombDodge()))
			{
				return false;
			}
			const bool bZombie = Match->IsZombieDodge();
			switch (Step)
			{
			case 0:
				if (bHost)
				{
					// The guest: turned by a zombie, or handed a bomb by its holder.
					AChaosImpactCharacter* Guest = nullptr;
					for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
					{
						AChaosImpactCharacter* Pawn = Cast<AChaosImpactCharacter>(Member->GetPawn());
						Guest = Pawn && Pawn->IsRemotePlayerOnServer() ? Pawn : Guest;
					}
					if (!Guest)
					{
						return false;
					}
					if (bZombie)
					{
						const TArray<AChaosImpactCharacter*> Zombies = TagPawns(Match, true);
						if (!ChaosImpactPartyTag::IsZombie(Guest) && !Zombies.IsEmpty())
						{
							TagHitUntilTurned(Guest, Zombies[0]);
						}
						Test->TestTrue(TEXT("Host: the guest is a zombie"), ChaosImpactPartyTag::IsZombie(Guest));
					}
					else
					{
						AChaosImpactPartyBomb* Bomb = nullptr;
						for (AChaosImpactPartyBomb* Each : Match->PartyBombs)
						{
							Bomb = IsValid(Each) && Each->GetHolder() ? Each : Bomb;
						}
						if (Bomb && Bomb->GetHolder() != Guest && !ChaosImpactPartyTag::FindBombOf(Guest))
						{
							TagHit(Guest, Cast<AChaosImpactCharacter>(Bomb->GetHolder()));
						}
						Test->TestNotNull(TEXT("Host: the guest holds a bomb"), ChaosImpactPartyTag::FindBombOf(Guest));
					}
				}
				Step = 1;
				WaitUntil = Now + 2.0;
				return false;
			case 1:
				if (bZombie)
				{
					Test->TestTrue(FString::Printf(TEXT("%s: the guest is a zombie here too"), Side), bHost || ChaosImpactPartyTag::IsZombie(Mine));
					if (!bHost)
					{
						Test->TestTrue(FString::Printf(TEXT("Guest: walking at a zombie's pace here (%.0f)"), Mine->GetCharacterMovement()->MaxWalkSpeed),
							ChaosImpactPartyTag::GetSpeedScale(Mine) < 1.0f);
					}
				}
				else if (!bHost)
				{
					const AChaosImpactPartyBomb* Bomb = ChaosImpactPartyTag::FindBombOf(Mine);
					Test->TestNotNull(TEXT("Guest: the bomb is over its own head here"), Bomb);
					Test->TestTrue(FString::Printf(TEXT("Guest: its fuse burns here (%.1f)"), Bomb ? Bomb->GetFuseLeft() : -1.0f), Bomb && Bomb->GetFuseLeft() > 0.0f);
					Test->TestEqual(TEXT("Guest: three health"), Mine->GetHealth(), 3.0f);
				}
				TagShot(FString::Printf(TEXT("Tag_Online_%s_%s.png"), bZombie ? TEXT("Zombie") : TEXT("Bomb"), Side));
				Step = 2;
				WaitUntil = Now + (bHost ? 6.0 : 1.0);
				return false;
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double WaitUntil = 0.0;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartyZombieMatchTest, "ChaosImpact.Party.ZombieMatch", EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FPartyZombieMatchTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FZombieMatchCommand(this));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartyBombMatchTest, "ChaosImpact.Party.BombMatch", EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FPartyBombMatchTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FBombMatchCommand(this));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartyTagOnlineTest, "ChaosImpact.Party.TagOnline", EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FPartyTagOnlineTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FTagOnlineCommand(this));
	return true;
}

#endif

// ゾンビドッジ / 爆弾ドッジ in a VS match, the host's side (see ChaosImpactPartyTag.h): who is a zombie, who holds a bomb,
// what every hit does under these rules, and when a match is over.
#include "ChaosImpactGameMode.h"
#include "ChaosImpact.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactBall.h"
#include "ChaosImpactBuddyBall.h"
#include "ChaosImpactNovaParts.h"
#include "ChaosImpactPartyTag.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

namespace
{
	AChaosImpactCharacter* PTPawn(const APlayerState* Member)
	{
		return Member ? Cast<AChaosImpactCharacter>(Member->GetPawn()) : nullptr;
	}

	bool PTInPlay(const AChaosImpactGameState* Match, const AChaosImpactCharacter* Character)
	{
		return IsValid(Character) && !Character->IsEliminated() && Match
			&& !(Match->UsesSurvival() && Match->IsRoyaleEliminated(Character->GetPlayerState()));
	}
}

void AChaosImpactGameMode::ClearTagParty()
{
	if (AChaosImpactGameState* Match = GetGameState<AChaosImpactGameState>())
	{
		for (AChaosImpactPartyBomb* Bomb : Match->PartyBombs)
		{
			if (IsValid(Bomb))
			{
				Bomb->Destroy();
			}
		}
		Match->PartyBombs.Reset();
		for (APlayerState* Each : Match->PlayerArray)
		{
			if (AChaosImpactPlayerState* Member = Cast<AChaosImpactPlayerState>(Each))
			{
				Member->bPartyZombie = false;
				Member->PartyStunnedUntil = 0.0;
				Member->ForceNetUpdate();
			}
		}
	}
	if (AChaosImpactGameState* Ended = GetGameState<AChaosImpactGameState>())
	{
		Ended->PartyTagWinner = 0;
	}
	TagBombsDue.Reset();
	TagBombsHanded = 0;
	TagLastBlastHolder.Reset();
	TagLastUpdateAt = 0.0;
	TagBurnAt.Reset();
}

void AChaosImpactGameMode::StartTagParty()
{
	AChaosImpactGameState* Match = GetGameState<AChaosImpactGameState>();
	if (!Match || !(Match->IsZombieDodge() || Match->IsBombDodge()) || !GetWorld())
	{
		return;
	}
	const double Now = Match->GetServerWorldTimeSeconds();
	TagLastUpdateAt = Now;
	TArray<AChaosImpactPlayerState*> Players;
	for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
	{
		if (PTPawn(Member))
		{
			Players.Add(Member);
		}
	}
	for (int32 Index = Players.Num() - 1; Index > 0; --Index)
	{
		Players.Swap(Index, PartyStream.RandRange(0, Index));
	}
	if (Players.Num() < 2)
	{
		UE_LOG(LogChaosImpact, Warning, TEXT("Tag party: only %d of %d competitors have a pawn at GO: nothing drawn"), Players.Num(),
			Match->GetCompetitors(true).Num());
		return;
	}
	if (Match->IsZombieDodge())
	{
		// The first zombies, drawn at GO (nobody knows beforehand), with a ball in hand at once.
		const int32 Count = FMath::Clamp(ChaosImpactPartyTag::GetStartZombies(Players.Num()), 1, Players.Num() - 1);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			AChaosImpactPlayerState* Member = Players[Index];
			Member->bPartyZombie = true;
			Member->PartyZombieSince = 0.0;
			Member->PartyRefillAt = Now;
			Member->ForceNetUpdate();
			if (AChaosImpactCharacter* Character = PTPawn(Member))
			{
				Character->DropBallsForParty();
				Character->MulticastPartyTagEvent(static_cast<uint8>(EChaosImpactPartyTagEvent::ZombieRises));
			}
			UE_LOG(LogChaosImpact, Log, TEXT("Zombie dodge: %s is the first zombie"), *Member->GetPlayerName());
		}
		return;
	}
	// 爆弾ドッジ: the first bombs to whoever the draw falls on.
	const int32 Bombs = FMath::Min(ChaosImpactPartyTag::GetBombCount(Players.Num()), Players.Num() - 1);
	for (int32 Index = 0; Index < Bombs; ++Index)
	{
		GiveNewBomb(Now);
	}
}

void AChaosImpactGameMode::GiveNewBomb(const double Now)
{
	AChaosImpactGameState* Match = GetGameState<AChaosImpactGameState>();
	if (!Match || !GetWorld())
	{
		return;
	}
	// Someone still in, without a bomb already (not the last one it went off on, while there is anyone else).
	TArray<AChaosImpactCharacter*> Candidates;
	TArray<AChaosImpactCharacter*> Fallback;
	for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
	{
		AChaosImpactCharacter* Character = PTPawn(Member);
		if (!PTInPlay(Match, Character) || ChaosImpactPartyTag::FindBombOf(Character))
		{
			continue;
		}
		(Character == TagLastBlastHolder.Get() ? Fallback : Candidates).Add(Character);
	}
	if (Candidates.IsEmpty())
	{
		Candidates = Fallback;
	}
	if (Candidates.IsEmpty())
	{
		return;
	}
	AChaosImpactCharacter* Holder = Candidates[PartyStream.RandRange(0, Candidates.Num() - 1)];
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AChaosImpactPartyBomb* Bomb = GetWorld()->SpawnActor<AChaosImpactPartyBomb>(AChaosImpactPartyBomb::StaticClass(),
		Holder->GetActorLocation() + FVector(0.0f, 0.0f, 900.0f), FRotator::ZeroRotator, Params);
	if (!Bomb)
	{
		return;
	}
	// Every bomb burns the fuse the room chose.
	const float Fuse = static_cast<float>(ChaosImpactMatch::SanitizeBombFuse(Match->Rules.BombFuse));
	++TagBombsHanded;
	Bomb->GiveTo(Holder, nullptr, Now, Fuse);
	Match->PartyBombs.Add(Bomb);
	Match->ForceNetUpdate();
	UE_LOG(LogChaosImpact, Log, TEXT("Bomb dodge: a new bomb (%.1f s) to %s"), Fuse, *Holder->GetName());
}

void AChaosImpactGameMode::UpdateTagParty()
{
	AChaosImpactGameState* Match = GetGameState<AChaosImpactGameState>();
	if (!Match || Match->Phase != EChaosImpactOnlinePhase::Match || !GetWorld())
	{
		return;
	}
	const double Now = Match->GetServerWorldTimeSeconds();
	const double Step = FMath::Clamp(Now - TagLastUpdateAt, 0.0, 0.5);
	TagLastUpdateAt = Now;
	if (Match->IsZombieDodge())
	{
		int32 Humans = 0;
		for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
		{
			AChaosImpactCharacter* Character = PTPawn(Member);
			if (!Member->bPartyZombie)
			{
				++Humans;
				continue;
			}
			// A zombie is never without a ball for long.
			if (Character && !Character->IsEliminated() && Character->GetCarriedBallCount() < ChaosImpactPartyTag::ZombieBalls
				&& !Character->IsChargingThrow() && !Character->IsThrowReleasePending())
			{
				if (Member->PartyRefillAt <= 0.0)
				{
					Member->PartyRefillAt = Now + ChaosImpactPartyTag::RefillSeconds;
				}
				else if (Now >= Member->PartyRefillAt)
				{
					Member->PartyRefillAt = 0.0;
					Character->GivePartyBall(EChaosImpactBallType::Normal);
				}
			}
		}
		if (Humans == 0)
		{
			// Everyone turned: the zombies win (all of them).
			UE_LOG(LogChaosImpact, Log, TEXT("Zombie dodge: everyone turned: the zombies win"));
			Match->PartyTagWinner = 2;
			for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
			{
				Member->Points = 1;
				Member->ForceNetUpdate();
			}
			Match->ForceNetUpdate();
			EndMatch();
		}
		return;
	}
	if (!Match->IsBombDodge())
	{
		return;
	}
	// 爆弾ドッジ: no ball but the bomb. Anything else (a ball left lying, a stray from somewhere) goes at once.
	for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
	{
		if (It->IsPickup() && !It->IsA<AChaosImpactBuddyBall>())
		{
			bool bRidden = false;
			for (const AChaosImpactPartyBomb* Bomb : Match->PartyBombs)
			{
				bRidden |= IsValid(Bomb) && Bomb->GetFlightBall() == *It;
			}
			if (!bRidden)
			{
				It->Destroy();
			}
		}
	}
	// ...and never a nova part (nor one carried in).
	for (TActorIterator<AChaosImpactNovaPart> It(GetWorld()); It; ++It)
	{
		It->Destroy();
	}
	// The bomb: in the hand (a ball to throw it with), thrown (riding the ball), landed (handed to whoever steps in, or back
	// to its thrower).
	for (AChaosImpactPartyBomb* Bomb : Match->PartyBombs)
	{
		AChaosImpactCharacter* Holder = IsValid(Bomb) && !Bomb->IsSpent() ? Cast<AChaosImpactCharacter>(Bomb->GetHolder()) : nullptr;
		AChaosImpactPlayerState* Member = Holder ? Holder->GetPlayerState<AChaosImpactPlayerState>() : nullptr;
		if (!Member || Holder->IsEliminated())
		{
			continue;
		}
		// (2026-11-23, the user: throw again at once.) While it is away (flying or lying in its circle), its thrower has the
		// next one in hand already; throwing that takes the bomb with it, the one away gone in that moment.
		const auto NewThrow = [&]() -> AChaosImpactBall*
		{
			for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
			{
				if (!It->IsPickup() && !It->IsActorBeingDestroyed() && It->GetThrowingPawn() == Holder && *It != Bomb->GetFlightBall()
					&& !It->IsA<AChaosImpactBuddyBall>())
				{
					return *It;
				}
			}
			return nullptr;
		};
		const auto RefillAway = [&]()
		{
			if (Holder->GetCarriedBallCount() > 0 || Holder->IsChargingThrow() || Holder->IsThrowReleasePending())
			{
				Member->PartyRefillAt = 0.0;
				return;
			}
			if (Member->PartyRefillAt <= 0.0)
			{
				Member->PartyRefillAt = Now + ChaosImpactPartyTag::BombHolderRefillSeconds;
			}
			else if (Now >= Member->PartyRefillAt)
			{
				Member->PartyRefillAt = 0.0;
				Holder->GivePartyBall(EChaosImpactBallType::Normal);
			}
		};
		if (Bomb->GetState() != EChaosImpactBombState::Held)
		{
			if (AChaosImpactBall* Again = NewThrow())
			{
				// The one away goes (its ball with it, or its circle); the new throw is the bomb now.
				if (AChaosImpactBall* Old = Bomb->GetFlightBall(); IsValid(Old))
				{
					Old->Destroy();
				}
				Bomb->Launch(Again, Now);
				Member->PartyRefillAt = 0.0;
				UE_LOG(LogChaosImpact, Log, TEXT("Bomb dodge: %s threw again: the bomb goes with the new throw"), *Holder->GetName());
				continue;
			}
			RefillAway();
		}
		switch (Bomb->GetState())
		{
		case EChaosImpactBombState::Held:
		{
			// Thrown: the ball that left the hand carries it.
			AChaosImpactBall* Thrown = nullptr;
			if (Holder->GetCarriedBallCount() == 0)
			{
				for (TActorIterator<AChaosImpactBall> It(GetWorld()); It && !Thrown; ++It)
				{
					Thrown = !It->IsPickup() && !It->IsActorBeingDestroyed() && It->GetThrowingPawn() == Holder && !It->IsA<AChaosImpactBuddyBall>() ? *It : nullptr;
				}
			}
			if (Thrown)
			{
				Bomb->Launch(Thrown, Now);
				Member->PartyRefillAt = 0.0;
				break;
			}
			// Back in the hand (or just come): a ball to throw it with, once it has settled there.
			if (Holder->GetCarriedBallCount() > 0 || Holder->IsChargingThrow() || Holder->IsThrowReleasePending())
			{
				Member->PartyRefillAt = 0.0;
				break;
			}
			if (Member->PartyRefillAt <= 0.0)
			{
				Member->PartyRefillAt = FMath::Max(Now, Bomb->GetGivenAt() + ChaosImpactPartyTag::BombPassFlightSeconds)
					+ ChaosImpactPartyTag::BombHolderRefillSeconds;
			}
			else if (Now >= Member->PartyRefillAt)
			{
				Member->PartyRefillAt = 0.0;
				Holder->GivePartyBall(EChaosImpactBallType::Normal);
			}
			break;
		}
		case EChaosImpactBombState::Flying:
		{
			// It hit no one: where its ball came to rest (or was last seen), on the floor under it.
			const AChaosImpactBall* Ball = Bomb->GetFlightBall();
			if (!IsValid(Ball) || Ball->IsPickup())
			{
				const FVector Last = IsValid(Ball) ? Ball->GetActorLocation() : Bomb->GetLastFlightLocation();
				FHitResult Floor;
				FCollisionQueryParams Query(SCENE_QUERY_STAT(BombLand), false);
				const FVector At = GetWorld()->LineTraceSingleByObjectType(Floor, Last + FVector(0.0f, 0.0f, 60.0f), Last - FVector(0.0f, 0.0f, 900.0f),
					FCollisionObjectQueryParams(ECC_WorldStatic), Query) ? Floor.ImpactPoint : Last;
				// (Off the stage: straight back to its thrower.)
				if (IsOutsideStage(At + FVector(0.0f, 0.0f, 50.0f)))
				{
					Bomb->GiveTo(Holder, nullptr, Now, 0.0f);
				}
				else
				{
					Bomb->Land(At, Now);
					UE_LOG(LogChaosImpact, Log, TEXT("Bomb dodge: %s's throw missed: the bomb lies at %s"), *Holder->GetName(), *At.ToCompactString());
				}
			}
			break;
		}
		case EChaosImpactBombState::Landed:
		{
			// Whoever steps in first has it (its own thrower takes it back); nobody: back to the thrower.
			AChaosImpactCharacter* Taker = nullptr;
			float Nearest = ChaosImpactPartyTag::BombLandRadius;
			for (AChaosImpactPlayerState* Each : Match->GetCompetitors(true))
			{
				AChaosImpactCharacter* Pawn = PTPawn(Each);
				if (!PTInPlay(Match, Pawn) || FMath::Abs(Pawn->GetActorLocation().Z - Pawn->GetSimpleCollisionHalfHeight() - Bomb->GetLandedAt().Z) > 160.0f)
				{
					continue;
				}
				const float Distance = static_cast<float>(FVector::Dist2D(Pawn->GetActorLocation(), Bomb->GetLandedAt()));
				if (Distance <= Nearest && (Pawn == Holder || Bomb->CanPassTo(Pawn, Now)))
				{
					Nearest = Distance;
					Taker = Pawn;
				}
			}
			if (Taker && Taker != Holder)
			{
				// (The thrower's next one goes too: the bomb is the taker's now.)
				Holder->TakePartyBalls();
				Member->PartyRefillAt = 0.0;
				Bomb->GiveTo(Taker, Holder, Now, 0.0f);
				UE_LOG(LogChaosImpact, Log, TEXT("Bomb dodge: %s stepped into the bomb's circle: it is theirs (%.1f s left)"), *Taker->GetName(), Bomb->GetFuseLeft());
			}
			else if (Taker)
			{
				// Its thrower walked back in: picked up (the circle gone). Otherwise it lies there until they throw again.
				Bomb->GiveTo(Holder, nullptr, Now, 0.0f);
			}
			break;
		}
		}
	}
	for (int32 Index = Match->PartyBombs.Num() - 1; Index >= 0; --Index)
	{
		AChaosImpactPartyBomb* Bomb = Match->PartyBombs[Index];
		if (!IsValid(Bomb) || Bomb->IsSpent())
		{
			Match->PartyBombs.RemoveAt(Index);
			Match->ForceNetUpdate();
			continue;
		}
		AChaosImpactCharacter* Holder = Cast<AChaosImpactCharacter>(Bomb->GetHolder());
		if (!PTInPlay(Match, Holder))
		{
			Match->PartyBombs.RemoveAt(Index);
			Bomb->Destroy();
			TagBombsDue.Add(Now + 0.5);
			Match->ForceNetUpdate();
			continue;
		}
		if (Now >= Bomb->GetFuseEndsAt())
		{
			ExplodeBomb(Bomb);
		}
	}
	int32 Alive = 0;
	for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
	{
		Alive += PTInPlay(Match, PTPawn(Member)) ? 1 : 0;
	}
	const int32 Wanted = FMath::Min(ChaosImpactPartyTag::GetBombCount(Alive), FMath::Max(Alive - 1, 0));
	for (int32 Index = TagBombsDue.Num() - 1; Index >= 0; --Index)
	{
		if (Now < TagBombsDue[Index])
		{
			continue;
		}
		TagBombsDue.RemoveAt(Index);
		if (Match->PartyBombs.Num() < Wanted)
		{
			GiveNewBomb(Now);
		}
	}
	// (Fewer left than bombs due: a spare bomb in play just runs out; more left than bombs: one more comes.)
	if (TagBombsDue.IsEmpty() && Match->PartyBombs.Num() < Wanted)
	{
		TagBombsDue.Add(Now + ChaosImpactPartyTag::BombNextDelaySeconds);
	}
}

void AChaosImpactGameMode::ExplodeBomb(AChaosImpactPartyBomb* Bomb)
{
	AChaosImpactGameState* Match = GetGameState<AChaosImpactGameState>();
	if (!Match || !IsValid(Bomb) || Bomb->IsSpent())
	{
		return;
	}
	AChaosImpactCharacter* Holder = Cast<AChaosImpactCharacter>(Bomb->GetHolder());
	const FVector At = Bomb->GetShownLocation();
	Bomb->Explode();
	Match->PartyBombs.Remove(Bomb);
	Bomb->SetLifeSpan(1.5f);
	TagLastBlastHolder = Holder;
	TagBombsDue.Add(Match->GetServerWorldTimeSeconds() + ChaosImpactPartyTag::BombNextDelaySeconds);
	Match->ForceNetUpdate();
	// Those near are thrown back (never hurt), its holder loses a point of health.
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		AChaosImpactCharacter* Near = *It;
		if (Near == Holder || Near->IsEliminated())
		{
			continue;
		}
		const FVector Away = Near->GetActorLocation() - At;
		const float Distance = static_cast<float>(Away.Size2D());
		if (Distance < ChaosImpactPartyTag::BombBlastRadius)
		{
			const float Push = FMath::Lerp(900.0f, 350.0f, Distance / ChaosImpactPartyTag::BombBlastRadius);
			Near->LaunchCharacter(Away.GetSafeNormal2D() * Push + FVector(0.0f, 0.0f, 320.0f), true, true);
		}
	}
	if (Holder)
	{
		// Caught holding it: out.
		Holder->EliminateFromBattleRoyale();
		UE_LOG(LogChaosImpact, Log, TEXT("Bomb dodge: the bomb went off on %s: out"), *Holder->GetName());
	}
}

void AChaosImpactGameMode::TurnZombie(AChaosImpactCharacter* Victim, AChaosImpactCharacter* By)
{
	AChaosImpactGameState* Match = GetGameState<AChaosImpactGameState>();
	AChaosImpactPlayerState* Member = Victim ? Victim->GetPlayerState<AChaosImpactPlayerState>() : nullptr;
	if (!Match || !Member || Member->bPartyZombie || Match->Phase != EChaosImpactOnlinePhase::Match)
	{
		return;
	}
	const double Now = Match->GetServerWorldTimeSeconds();
	Member->bPartyZombie = true;
	Member->PartyZombieSince = Now;
	Member->PartyRefillAt = Now + ChaosImpactPartyTag::RefillSeconds;
	Member->PartyStunnedUntil = 0.0;
	Member->ForceNetUpdate();
	Victim->DropBallsForParty();
	Victim->MulticastPartyTagEvent(static_cast<uint8>(EChaosImpactPartyTagEvent::Infected));
	if (AChaosImpactPlayerState* Infector = By ? By->GetPlayerState<AChaosImpactPlayerState>() : nullptr)
	{
		++Infector->PartyInfections;
		Infector->ForceNetUpdate();
	}
	int32 Humans = 0;
	AChaosImpactCharacter* Last = nullptr;
	for (AChaosImpactPlayerState* Each : Match->GetCompetitors(true))
	{
		if (!Each->bPartyZombie)
		{
			++Humans;
			Last = PTPawn(Each);
		}
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Zombie dodge: %s turned %s (%d humans left)"), By ? *By->GetName() : TEXT("the stage"), *Victim->GetName(), Humans);
	if (Humans == 1 && Last)
	{
		Last->MulticastPartyTagEvent(static_cast<uint8>(EChaosImpactPartyTagEvent::LastHuman));
	}
	Match->ForceNetUpdate();
}

void AChaosImpactGameMode::StunZombie(AChaosImpactCharacter* Victim)
{
	AChaosImpactGameState* Match = GetGameState<AChaosImpactGameState>();
	AChaosImpactPlayerState* Member = Victim ? Victim->GetPlayerState<AChaosImpactPlayerState>() : nullptr;
	if (!Match || !Member || !Member->bPartyZombie)
	{
		return;
	}
	const double Now = Match->GetServerWorldTimeSeconds();
	if (Now < Member->PartyStunImmuneUntil)
	{
		return;
	}
	Member->PartyStunnedUntil = Now + ChaosImpactPartyTag::StunSeconds;
	Member->PartyStunImmuneUntil = Now + ChaosImpactPartyTag::StunSeconds + ChaosImpactPartyTag::StunImmuneSeconds;
	Member->ForceNetUpdate();
	Victim->RequestCancelThrow();
	Victim->GetCharacterMovement()->StopMovementImmediately();
	Victim->MulticastPartyTagEvent(static_cast<uint8>(EChaosImpactPartyTagEvent::Stunned));
	UE_LOG(LogChaosImpact, Log, TEXT("Zombie dodge: %s stunned"), *Victim->GetName());
}

bool AChaosImpactGameMode::HandlePartyTagHit(AChaosImpactCharacter* Victim, APawn* SourcePawn, AActor* Causer, const bool bLeftStage)
{
	AChaosImpactGameState* Match = GetGameState<AChaosImpactGameState>();
	if (!Match || !Victim || !(Match->IsZombieDodge() || Match->IsBombDodge()))
	{
		return false;
	}
	// The bomb's own blast is the one thing that hurts.
	if (Cast<AChaosImpactPartyBomb>(Causer))
	{
		return false;
	}
	if (Match->Phase != EChaosImpactOnlinePhase::Match)
	{
		return true;
	}
	AChaosImpactCharacter* Source = Cast<AChaosImpactCharacter>(SourcePawn);
	const double Now = Match->GetServerWorldTimeSeconds();
	if (Match->IsZombieDodge())
	{
		const bool bVictimZombie = ChaosImpactPartyTag::IsZombie(Victim);
		// Over the edge: never knocked out, put straight back (a human 1 down for it: CheckLeftStage).
		if (bLeftStage)
		{
			return true;
		}
		if (!Source || Source == Victim)
		{
			return true;
		}
		const bool bSourceZombie = ChaosImpactPartyTag::IsZombie(Source);
		// (2026-11-24) A zombie's hit on a human hurts as usual; only at 0 do they turn (TakeDamage).
		if (bSourceZombie && !bVictimZombie)
		{
			return false;
		}
		if (!bSourceZombie && bVictimZombie)
		{
			StunZombie(Victim);
		}
		return true;
	}
	// 爆弾ドッジ.
	if (bLeftStage || !Source || Source == Victim)
	{
		return true;
	}
	if (AChaosImpactPartyBomb* Mine = ChaosImpactPartyTag::FindBombOf(Source);
		Mine && !ChaosImpactPartyTag::FindBombOf(Victim) && Mine->CanPassTo(Victim, Now))
	{
		// (The thrower may have the next one in hand already: it goes, the bomb is the victim's now.)
		Source->TakePartyBalls();
		if (AChaosImpactPlayerState* SourceMember = Source->GetPlayerState<AChaosImpactPlayerState>())
		{
			SourceMember->PartyRefillAt = 0.0;
		}
		Mine->GiveTo(Victim, Source, Now, 0.0f);
		UE_LOG(LogChaosImpact, Log, TEXT("Bomb dodge: %s passed the bomb to %s (%.1f s left)"), *Source->GetName(), *Victim->GetName(), Mine->GetFuseLeft());
		return true;
	}
	return true;
}

void AChaosImpactGameMode::NotifyTagTackle(AChaosImpactCharacter* Victim, AChaosImpactCharacter* Tackler)
{
	// A tackle counts as a hit under these rules (a zombie's turns, the holder's passes the bomb...).
	if (!Victim || !Tackler)
	{
		return;
	}
	// ゾンビドッジ: a zombie's tackle costs a human 1, as a ball does (turning them only at 0).
	const AChaosImpactGameState* Match = GetGameState<AChaosImpactGameState>();
	if (Match && Match->IsZombieDodge() && ChaosImpactPartyTag::IsZombie(Tackler) && !ChaosImpactPartyTag::IsZombie(Victim))
	{
		Victim->TakeDamage(1.0f, FDamageEvent(), Tackler->GetController(), Tackler);
		return;
	}
	HandlePartyTagHit(Victim, Tackler, Tackler, false);
}

void AChaosImpactGameMode::AwardZombieSurvivors()
{
	AChaosImpactGameState* Match = GetGameState<AChaosImpactGameState>();
	if (!Match || !Match->IsZombieDodge())
	{
		return;
	}
	// The bell with a human still standing: the humans win (those still human).
	Match->PartyTagWinner = 1;
	for (AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
	{
		Member->Points = Member->bPartyZombie ? 0 : 1;
		Member->ForceNetUpdate();
		if (!Member->bPartyZombie)
		{
			UE_LOG(LogChaosImpact, Log, TEXT("Zombie dodge: %s survived: the humans win"), *Member->GetPlayerName());
		}
	}
	Match->ForceNetUpdate();
}

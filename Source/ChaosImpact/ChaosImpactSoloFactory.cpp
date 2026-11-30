#include "ChaosImpactSoloFactory.h"

#include "ChaosImpact.h"
#include "ChaosImpactBall.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactSfx.h"
#include "ChaosImpactSoloKit.h"
#include "ChaosImpactSoloStages.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	using namespace ChaosImpactSoloKit;
	constexpr float CatwalkEdge = 320.0f;
	constexpr float BeltHalfWidth = 190.0f;
	/** A ball lying on a belt: its middle a little over the belt (the belts' tops are just under the catwalk's floor). */
	constexpr float BallHeight = 0.0f;
}

const TArray<FVector2D>& AChaosImpactSoloFactory::GetBelts()
{
	static const TArray<FVector2D> Belts = {{750.0f, 1.0f}, {1300.0f, -1.0f}, {1850.0f, 1.0f}};
	return Belts;
}

AChaosImpactSoloFactory::AChaosImpactSoloFactory()
{
	GameBall = EChaosImpactBallType::Hook;
	Start = FVector(-150.0f, 0.0f, 0.0f);
	StartYaw = 0.0f;
	Total = Goal;
	TrySeconds = 100.0f;
	CameraScale = 1.8f;
}

FString AChaosImpactSoloFactory::GetSubLine() const
{
	return Lost > 0 ? FString::Printf(TEXT("焼却炉に落ちた %d"), Lost) : FString(TEXT("ベルトの上のボールを狙え"));
}

void AChaosImpactSoloFactory::Build()
{
	// (The difficulty: how many to take back, in how long.)
	Total = FMath::RoundToInt(ChaosImpactSolo::ByDifficulty(10.0f, Goal, 18.0f, 22.0f));
	TrySeconds = ChaosImpactSolo::ByDifficulty(120.0f, 100.0f, 90.0f, 80.0f);
	BuildFloor();
}

void AChaosImpactSoloFactory::BuildFloor()
{
	UMaterialInstanceDynamic* Grating = Paint(this, MatSteel, FLinearColor(0.2f, 0.2f, 0.22f));
	UMaterialInstanceDynamic* Yellow = Paint(this, MatGloss, FLinearColor(0.88f, 0.62f, 0.05f));
	UMaterialInstanceDynamic* Black = Paint(this, MatGloss, FLinearColor(0.02f, 0.02f, 0.02f));
	UMaterialInstanceDynamic* Pit = Paint(this, MatSteel, FLinearColor(0.05f, 0.05f, 0.06f));
	UMaterialInstanceDynamic* Fire = Glow(this, FLinearColor(1.0f, 0.35f, 0.06f), 8.0f);
	UMaterialInstanceDynamic* Hopper = Paint(this, MatGloss, FLinearColor(0.08f, 0.12f, 0.3f));
	UMaterialInstanceDynamic* Red = Paint(this, MatGloss, FLinearColor(0.7f, 0.06f, 0.05f));
	// The catwalk: a raised steel floor along Y, its yellow edge and rail at the belts' side (the rail stops people, not
	// the hook), a wall behind.
	Block(this, Root, Grating, FVector(-100.0f, 0.0f, -10.0f), FVector(840.0f, BeltHalfLength * 2.0f + 400.0f, 20.0f), 0.0f, true);
	Block(this, Root, Yellow, FVector(CatwalkEdge - 10.0f, 0.0f, 1.0f), FVector(20.0f, BeltHalfLength * 2.0f + 400.0f, 2.0f));
	for (float Y = -BeltHalfLength - 150.0f; Y <= BeltHalfLength + 150.0f; Y += 250.0f)
	{
		Column(this, Root, Yellow, FVector(CatwalkEdge, Y, 0.0f), 6.0f, 110.0f);
	}
	Block(this, Root, Yellow, FVector(CatwalkEdge, 0.0f, 108.0f), FVector(10.0f, BeltHalfLength * 2.0f + 300.0f, 8.0f));
	if (UStaticMeshComponent* Rail = Block(this, Root, nullptr, FVector(CatwalkEdge + 20.0f, 0.0f, 250.0f), FVector(40.0f, BeltHalfLength * 2.0f + 400.0f, 500.0f)))
	{
		Rail->SetHiddenInGame(true);
		Rail->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		// (Not the stage's own kind: the hook sweeps for that, and the rail stood in its way before the balls.)
		Rail->SetCollisionObjectType(ECC_WorldDynamic);
		Rail->SetCollisionResponseToAllChannels(ECR_Ignore);
		Rail->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	}
	for (const float Side : {-1.0f, 1.0f})
	{
		if (UStaticMeshComponent* End = Block(this, Root, nullptr, FVector(-100.0f, Side * (BeltHalfLength + 220.0f), 250.0f), FVector(840.0f, 40.0f, 500.0f), 0.0f, true))
		{
			End->SetHiddenInGame(true);
		}
	}
	if (UStaticMeshComponent* Back = Block(this, Root, nullptr, FVector(-540.0f, 0.0f, 250.0f), FVector(40.0f, BeltHalfLength * 2.0f + 400.0f, 500.0f), 0.0f, true))
	{
		Back->SetHiddenInGame(true);
	}
	// The floor of the belts' hall, a step down (nobody goes there).
	Block(this, Root, Pit, FVector(1300.0f, 0.0f, -40.0f), FVector(1900.0f, BeltHalfLength * 2.0f + 800.0f, 20.0f), 0.0f, true);
	// Each belt runs into a furnace at its far end and out of a hopper (where the confiscated balls are dropped on) at its
	// near end; hazard stripes on the furnaces.
	for (const FVector2D& Belt : GetBelts())
	{
		const float From = -Belt.Y * BeltHalfLength;
		const float To = Belt.Y * BeltHalfLength;
		Block(this, Root, Hopper, FVector(Belt.X, From - Belt.Y * 120.0f, 220.0f), FVector(360.0f, 220.0f, 260.0f));
		Block(this, Root, Hopper, FVector(Belt.X, From - Belt.Y * 120.0f, 380.0f), FVector(440.0f, 300.0f, 60.0f));
		Block(this, Root, Red, FVector(Belt.X, From - Belt.Y * 120.0f, 418.0f), FVector(300.0f, 160.0f, 14.0f));
		Block(this, Root, Black, FVector(Belt.X, To + Belt.Y * 160.0f, 160.0f), FVector(440.0f, 280.0f, 320.0f));
		UStaticMeshComponent* Mouth = Block(this, Root, Fire, FVector(Belt.X, To + Belt.Y * 18.0f, 110.0f), FVector(360.0f, 6.0f, 180.0f));
		Furnaces.Add(Mouth);
		for (int32 Stripe = 0; Stripe < 6; ++Stripe)
		{
			Block(this, Root, Yellow, FVector(Belt.X - 180.0f + Stripe * 72.0f, To + Belt.Y * 22.0f, 250.0f), FVector(30.0f, 4.0f, 60.0f), 0.0f);
		}
		Lamp(this, Root, FVector(Belt.X, To, 180.0f), FLinearColor(1.0f, 0.45f, 0.12f), 3000.0f, 900.0f);
	}
	Lamp(this, Root, FVector(900.0f, 0.0f, 900.0f), FLinearColor(0.9f, 0.95f, 1.0f), 4000.0f, 3500.0f);
}

void AChaosImpactSoloFactory::SpawnBall()
{
	const TArray<FVector2D>& Belts = GetBelts();
	const int32 Belt = SpawnCount++ % Belts.Num();
	const float Along = -Belts[Belt].Y * BeltHalfLength;
	const FVector At = World(FVector(Belts[Belt].X + (Hash(SpawnCount, 3) - 0.5f) * BeltHalfWidth, Along, BallHeight));
	const FTransform Where(FRotator::ZeroRotator, At);
	AChaosImpactBall* Ball = GetWorld()->SpawnActorDeferred<AChaosImpactBall>(AChaosImpactBall::StaticClass(), Where, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Ball)
	{
		return;
	}
	Ball->SetBallType(EChaosImpactBallType::Normal);
	Ball->FinishSpawning(Where);
	Ball->MakePickup();
	FRider& Rider = Riding.AddDefaulted_GetRef();
	Rider.Ball = Ball;
	Rider.Belt = Belt;
	Rider.Along = Along;
	Rider.LastSet = At;
}

void AChaosImpactSoloFactory::ResetTry()
{
	for (FRider& Rider : Riding)
	{
		if (AChaosImpactBall* Ball = Rider.Ball.Get())
		{
			Ball->Destroy();
		}
	}
	Riding.Reset();
	Lost = 0;
	NextSpawnAt = GetNow() + 0.5;
}

void AChaosImpactSoloFactory::Reclaimed()
{
	++Done;
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::BallReclaim, 1.0f, 1.0f + 0.02f * FMath::Min(Done, 15));
	if (Done >= Total)
	{
		ShowToast(TEXT("クリア！"), FString::Printf(TEXT("%d個 取り返した"), Done));
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchCheer, 0.8f);
		Win();
	}
}

void AChaosImpactSoloFactory::ReclaimForTests()
{
	if (Riding.Num())
	{
		if (AChaosImpactBall* Ball = Riding[0].Ball.Get())
		{
			Ball->Destroy();
		}
		Riding.RemoveAt(0);
	}
	Reclaimed();
}

void AChaosImpactSoloFactory::TickGame(const float DeltaSeconds)
{
	// New balls dropped onto the belts.
	if (GetNow() >= NextSpawnAt)
	{
		SpawnBall();
		NextSpawnAt = GetNow() + 1.3 + 0.6 * Hash(SpawnCount, 9);
	}
	// The belts carry them on; a ball the hook has taken (moved off where it was put) is left to it.
	const TArray<FVector2D>& Belts = GetBelts();
	for (int32 Index = Riding.Num() - 1; Index >= 0; --Index)
	{
		FRider& Rider = Riding[Index];
		AChaosImpactBall* Ball = Rider.Ball.Get();
		if (!Ball || !Ball->IsPickup() || FVector::Dist2D(Ball->GetActorLocation(), Rider.LastSet) > 60.0f)
		{
			Riding.RemoveAt(Index);
			continue;
		}
		Rider.Along += Belts[Rider.Belt].Y * BeltSpeed * DeltaSeconds;
		if (FMath::Abs(Rider.Along) > BeltHalfLength)
		{
			// Into the furnace.
			++Lost;
			Ball->Destroy();
			Riding.RemoveAt(Index);
			continue;
		}
		const FVector Here = Local(Ball->GetActorLocation());
		// (Its height is its own: a ball put down settles onto the belt.)
		FVector Next = World(FVector(Here.X, Rider.Along, BallHeight));
		Next.Z = Ball->GetActorLocation().Z;
		Ball->MovePickupTo(Next);
		Rider.LastSet = Next;
	}
	// A ball reeled into the player's hand: taken back (put away, the hook given again).
	AChaosImpactCharacter* Player = GetPlayer();
	if (Player && !Player->IsEliminated())
	{
		for (int32 Slot = 0; Slot < Player->GetCarriedBallCount(); ++Slot)
		{
			if (Player->GetCarriedBallType(Slot) == EChaosImpactBallType::Normal)
			{
				Player->ClearHeldBallsForStage();
				Reclaimed();
				break;
			}
		}
	}
	// The furnaces' mouths flicker.
	for (int32 Index = 0; Index < Furnaces.Num(); ++Index)
	{
		if (Furnaces[Index])
		{
			Furnaces[Index]->SetRelativeScale3D(FVector(3.6f, 0.06f, 1.8f * (0.9f + 0.1f * FMath::Sin(static_cast<float>(GetNow()) * 9.0f + Index))));
		}
	}
}

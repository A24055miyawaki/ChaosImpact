#include "ChaosImpactSoloBilliards.h"
#include "ChaosImpactSoloStages.h"

#include "ChaosImpact.h"
#include "ChaosImpactBall.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactSfx.h"
#include "ChaosImpactSoloKit.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	using namespace ChaosImpactSoloKit;
	constexpr float StatueReach = 85.0f;
	constexpr float BurstReach = 260.0f;
	constexpr float BoardHeight = 230.0f;
}

const TArray<FVector2D>& AChaosImpactSoloBilliards::GetStatues()
{
	// In the open, behind the bumpers (bank shots), in the far corners.
	static const TArray<FVector2D> Statues = {
		{-300.0f, 0.0f}, {300.0f, -450.0f}, {300.0f, 450.0f}, {900.0f, 0.0f},
		{-700.0f, -800.0f}, {-700.0f, 800.0f}, {600.0f, -880.0f}, {600.0f, 880.0f},
		{1300.0f, -500.0f}, {1300.0f, 500.0f}, {1350.0f, -900.0f}, {1350.0f, 900.0f},
	};
	return Statues;
}

const TArray<AChaosImpactSoloBilliards::FBumper>& AChaosImpactSoloBilliards::GetBumpers()
{
	static const TArray<FBumper> Bumpers = {
		{{-200.0f, -650.0f}, 520.0f, 20.0f},
		{{-200.0f, 650.0f}, 520.0f, -20.0f},
		{{600.0f, -500.0f}, 420.0f, 90.0f},
		{{600.0f, 500.0f}, 420.0f, 90.0f},
		{{1100.0f, 0.0f}, 360.0f, 90.0f},
	};
	return Bumpers;
}

AChaosImpactSoloBilliards::AChaosImpactSoloBilliards()
{
	GameBall = EChaosImpactBallType::Thunder;
	Start = FVector(-RinkHalfX - 450.0f, 0.0f, 60.0f);
	StartYaw = 0.0f;
	Total = GetStatues().Num();
	CameraScale = 2.4f;
}

FString AChaosImpactSoloBilliards::GetSubLine() const
{
	return FString::Printf(TEXT("残りボール %d"), BallsLeft);
}

bool AChaosImpactSoloBilliards::MayHoldGameBall() const
{
	if (BallsLeft <= 0)
	{
		return false;
	}
	// One at a time: the next once the last has finished.
	const AChaosImpactCharacter* Player = GetPlayer();
	for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
	{
		if (It->GetThrowingPawn() == Player && It->GetBallType() == EChaosImpactBallType::Thunder && !It->IsPickup() && !It->HasDetonated())
		{
			return false;
		}
	}
	return true;
}

void AChaosImpactSoloBilliards::Build()
{
	BuildRink();
	BuildStatues();
}

void AChaosImpactSoloBilliards::BuildRink()
{
	UMaterialInstanceDynamic* Ice = Paint(this, MatGloss, FLinearColor(0.7f, 0.86f, 0.98f));
	UMaterialInstanceDynamic* Board = Paint(this, MatGloss, FLinearColor(0.9f, 0.92f, 0.95f));
	UMaterialInstanceDynamic* BoardTop = Paint(this, MatGloss, FLinearColor(0.08f, 0.2f, 0.55f));
	UMaterialInstanceDynamic* Line = Glow(this, FLinearColor(0.9f, 0.1f, 0.1f), 2.0f);
	UMaterialInstanceDynamic* Blue = Glow(this, FLinearColor(0.15f, 0.4f, 1.0f), 2.0f);
	UMaterialInstanceDynamic* Bumper = Paint(this, MatGloss, FLinearColor(0.35f, 0.6f, 0.9f));
	UMaterialInstanceDynamic* Spark = Glow(this, FLinearColor(1.0f, 0.95f, 0.35f), 6.0f);
	UMaterialInstanceDynamic* Dais = Paint(this, MatGloss, FLinearColor(0.12f, 0.16f, 0.3f));
	UMaterialInstanceDynamic* Gold = Paint(this, MatGloss, FLinearColor(0.95f, 0.7f, 0.24f));
	// The ice, its lines (centre red, two blue), circles.
	Block(this, Root, Ice, FVector(0.0f, 0.0f, -10.0f), FVector(RinkHalfX * 2.0f, RinkHalfY * 2.0f, 20.0f), 0.0f, true);
	Block(this, Root, Line, FVector(0.0f, 0.0f, 0.6f), FVector(16.0f, RinkHalfY * 2.0f, 1.0f));
	for (const float X : {-500.0f, 500.0f})
	{
		Block(this, Root, Blue, FVector(X, 0.0f, 0.6f), FVector(16.0f, RinkHalfY * 2.0f, 1.0f));
	}
	for (const FVector2D& Spot : {FVector2D(0.0f, 0.0f), FVector2D(-900.0f, -550.0f), FVector2D(-900.0f, 550.0f), FVector2D(900.0f, -550.0f), FVector2D(900.0f, 550.0f)})
	{
		Part(this, Root, Cylinder(), Line, FVector(Spot.X, Spot.Y, 0.4f), FVector(4.6f, 4.6f, 0.005f));
		Part(this, Root, Cylinder(), Ice, FVector(Spot.X, Spot.Y, 0.5f), FVector(4.3f, 4.3f, 0.005f));
	}
	// The boards all round (a thunder ball rebounds off them), a gap at the dais end for the throw.
	for (const float Side : {-1.0f, 1.0f})
	{
		Block(this, Root, Board, FVector(0.0f, Side * (RinkHalfY + 30.0f), BoardHeight * 0.5f), FVector(RinkHalfX * 2.0f + 120.0f, 60.0f, BoardHeight), 0.0f, true);
		Block(this, Root, BoardTop, FVector(0.0f, Side * (RinkHalfY + 30.0f), BoardHeight + 8.0f), FVector(RinkHalfX * 2.0f + 130.0f, 70.0f, 16.0f));
		Block(this, Root, Board, FVector(-RinkHalfX - 30.0f, Side * (RinkHalfY + 360.0f) * 0.5f, BoardHeight * 0.5f), FVector(60.0f, RinkHalfY - 360.0f, BoardHeight), 0.0f, true);
		Block(this, Root, BoardTop, FVector(-RinkHalfX - 30.0f, Side * (RinkHalfY + 360.0f) * 0.5f, BoardHeight + 8.0f), FVector(70.0f, RinkHalfY - 350.0f, 16.0f));
		// Corners cut at 45 degrees (they turn a ball round the corner).
		Block(this, Root, Board, FVector(RinkHalfX - 140.0f, Side * (RinkHalfY - 140.0f), BoardHeight * 0.5f), FVector(420.0f, 60.0f, BoardHeight), Side * -45.0f, true);
	}
	Block(this, Root, Board, FVector(RinkHalfX + 30.0f, 0.0f, BoardHeight * 0.5f), FVector(60.0f, RinkHalfY * 2.0f + 120.0f, BoardHeight), 0.0f, true);
	Block(this, Root, BoardTop, FVector(RinkHalfX + 30.0f, 0.0f, BoardHeight + 8.0f), FVector(70.0f, RinkHalfY * 2.0f + 130.0f, 16.0f));
	// The bumpers: walls of ice in the rink, sparkling along their tops.
	for (const FBumper& B : GetBumpers())
	{
		Block(this, Root, Bumper, FVector(B.Centre.X, B.Centre.Y, BoardHeight * 0.5f), FVector(B.Length, 60.0f, BoardHeight), B.Yaw, true);
		Block(this, Root, Spark, FVector(B.Centre.X, B.Centre.Y, BoardHeight + 4.0f), FVector(B.Length, 20.0f, 8.0f), B.Yaw);
	}
	// The dais the player throws from (a step up), its rail, and the gap in the boards before it (no one walks onto the
	// ice; balls go through).
	Block(this, Root, Dais, FVector(-RinkHalfX - 450.0f, 0.0f, 30.0f), FVector(700.0f, 900.0f, 60.0f), 0.0f, true);
	Block(this, Root, Gold, FVector(-RinkHalfX - 450.0f, 0.0f, 61.0f), FVector(720.0f, 920.0f, 2.0f));
	Block(this, Root, Dais, FVector(-RinkHalfX - 450.0f, 0.0f, 62.0f), FVector(680.0f, 880.0f, 2.0f));
	if (UStaticMeshComponent* Rail = Block(this, Root, nullptr, FVector(-RinkHalfX - 60.0f, 0.0f, 250.0f), FVector(60.0f, 900.0f, 500.0f)))
	{
		Rail->SetHiddenInGame(true);
		Rail->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Rail->SetCollisionObjectType(ECC_WorldStatic);
		Rail->SetCollisionResponseToAllChannels(ECR_Ignore);
		Rail->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	}
	for (const float Side : {-1.0f, 1.0f})
	{
		Block(this, Root, Gold, FVector(-RinkHalfX - 60.0f, Side * 380.0f, 120.0f), FVector(20.0f, 20.0f, 120.0f));
		if (UStaticMeshComponent* Edge = Block(this, Root, nullptr, FVector(-RinkHalfX - 450.0f, Side * 480.0f, 250.0f), FVector(760.0f, 60.0f, 500.0f), 0.0f, true))
		{
			Edge->SetHiddenInGame(true);
		}
	}
	if (UStaticMeshComponent* Back = Block(this, Root, nullptr, FVector(-RinkHalfX - 830.0f, 0.0f, 250.0f), FVector(60.0f, 1000.0f, 500.0f), 0.0f, true))
	{
		Back->SetHiddenInGame(true);
	}
	Lamp(this, Root, FVector(0.0f, 0.0f, 900.0f), FLinearColor(0.85f, 0.92f, 1.0f), 20000.0f, 3000.0f);
}

void AChaosImpactSoloBilliards::BuildStatues()
{
	// Each: a little plinth and a statue of ice (a snowflake, a bear, a bird, a star in turn), glowing faintly.
	UMaterialInstanceDynamic* Plinth = Paint(this, MatGloss, FLinearColor(0.1f, 0.18f, 0.38f));
	UMaterialInstanceDynamic* IceGlow = Glow(this, FLinearColor(0.55f, 0.85f, 1.0f), 1.2f);
	UMaterialInstanceDynamic* IceClear = Paint(this, MatGloss, FLinearColor(0.75f, 0.92f, 1.0f));
	const TArray<FVector2D>& Statues = GetStatues();
	for (int32 Index = 0; Index < Statues.Num(); ++Index)
	{
		USceneComponent* Body = NewObject<USceneComponent>(this);
		Body->SetupAttachment(Root);
		Body->SetRelativeLocation(FVector(Statues[Index], 0.0f));
		Body->RegisterComponent();
		StatueBodies.Add(Body);
		Part(this, Body, Cylinder(), Plinth, FVector(0.0f, 0.0f, 20.0f), FVector(1.2f, 1.2f, 0.4f));
		// (2026-11-22) Marked to be seen from anywhere: a gold ring on the ice round it and a beam of light up from it
		// (they go with it when it shatters).
		Part(this, Body, Cylinder(), Glow(this, FLinearColor(1.0f, 0.72f, 0.15f), 3.0f), FVector(0.0f, 0.0f, 3.0f), FVector(2.3f, 2.3f, 0.03f));
		Part(this, Body, Cylinder(), Glow(this, FLinearColor(0.1f, 0.25f, 0.5f), 1.0f), FVector(0.0f, 0.0f, 4.0f), FVector(1.9f, 1.9f, 0.03f));
		Part(this, Body, Cylinder(), Glow(this, FLinearColor(1.0f, 0.8f, 0.3f), 1.6f), FVector(0.0f, 0.0f, 520.0f), FVector(0.08f, 0.08f, 6.0f));
		switch (Index % 4)
		{
		case 0: // A snowflake.
			for (int32 Arm = 0; Arm < 3; ++Arm)
			{
				Part(this, Body, Cube(), IceGlow, FVector(0.0f, 0.0f, 150.0f), FVector(0.14f, 1.4f, 0.14f), FRotator(0.0f, 0.0f, Arm * 60.0f));
			}
			Part(this, Body, Sphere(), IceClear, FVector(0.0f, 0.0f, 150.0f), FVector(0.4f));
			break;
		case 1: // A bear standing up.
			Part(this, Body, Sphere(), IceClear, FVector(0.0f, 0.0f, 110.0f), FVector(0.9f, 0.8f, 1.2f));
			Part(this, Body, Sphere(), IceClear, FVector(0.0f, 0.0f, 195.0f), FVector(0.6f));
			for (const float Side : {-1.0f, 1.0f})
			{
				Part(this, Body, Sphere(), IceGlow, FVector(0.0f, Side * 22.0f, 225.0f), FVector(0.18f));
			}
			break;
		case 2: // A bird, wings up.
			Part(this, Body, Sphere(), IceClear, FVector(0.0f, 0.0f, 130.0f), FVector(0.7f, 0.5f, 0.6f));
			for (const float Side : {-1.0f, 1.0f})
			{
				Part(this, Body, Cube(), IceGlow, FVector(0.0f, Side * 50.0f, 170.0f), FVector(0.4f, 0.9f, 0.06f), FRotator(0.0f, 0.0f, Side * 35.0f));
			}
			Part(this, Body, Cone(), IceGlow, FVector(-40.0f, 0.0f, 140.0f), FVector(0.14f, 0.14f, 0.3f), FRotator(90.0f, 0.0f, 0.0f));
			break;
		default: // A star.
			for (int32 Point = 0; Point < 5; ++Point)
			{
				Part(this, Body, Cone(), IceGlow, FVector(0.0f, FMath::Sin(Point * 72.0f * UE_PI / 180.0f) * 35.0f, 150.0f + FMath::Cos(Point * 72.0f * UE_PI / 180.0f) * 35.0f),
					FVector(0.22f, 0.12f, 0.6f), FRotator(0.0f, 0.0f, -Point * 72.0f));
			}
			Part(this, Body, Sphere(), IceClear, FVector(0.0f, 0.0f, 150.0f), FVector(0.45f, 0.2f, 0.45f));
			break;
		}
	}
	Standing.Init(true, Statues.Num());
}

bool AChaosImpactSoloBilliards::GetView(FVector& OutEye, FVector& OutLook, float& OutFov) const
{
	// The whole rink from behind the dais, high up: every statue in view.
	OutEye = World(FVector(-RinkHalfX - 2000.0f, 0.0f, 3000.0f));
	OutLook = World(FVector(-550.0f, 0.0f, 0.0f));
	OutFov = 62.0f;
	return true;
}

void AChaosImpactSoloBilliards::ResetTry()
{
	BallsThisTry = FMath::RoundToInt(ChaosImpactSolo::ByDifficulty(8.0f, BallsPerTry, 5.0f, 4.0f));
	BallsLeft = BallsThisTry;
	OutOfBallsAt = -1.0;
	LastAt.Reset();
	Standing.Init(true, GetStatues().Num());
	for (USceneComponent* Body : StatueBodies)
	{
		if (Body)
		{
			Body->SetVisibility(true, true);
		}
	}
}

void AChaosImpactSoloBilliards::Shatter(const int32 Index)
{
	if (!Standing.IsValidIndex(Index) || !Standing[Index])
	{
		return;
	}
	Standing[Index] = false;
	++Done;
	++ShatteredThisThrow;
	const FVector At = World(FVector(GetStatues()[Index], 150.0f));
	if (StatueBodies.IsValidIndex(Index) && StatueBodies[Index])
	{
		StatueBodies[Index]->SetVisibility(false, true);
	}
	ChaosImpactBallTypes::PlayIceShatter(this, At, 1.3f, 1.6f);
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::StatueShatter, At);
	if (Done >= Total)
	{
		ShowToast(TEXT("パーフェクト！"), TEXT("氷像を全部割った"));
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchCheer, 0.8f);
		Win();
	}
}

void AChaosImpactSoloBilliards::Sweep(const FVector& From, const FVector& To, const float Reach)
{
	const TArray<FVector2D>& Statues = GetStatues();
	for (int32 Index = 0; Index < Statues.Num(); ++Index)
	{
		if (!Standing[Index])
		{
			continue;
		}
		const FVector Statue(Statues[Index], 150.0f);
		const FVector Closest = FMath::ClosestPointOnSegment(Statue, From, To);
		if (FVector::Dist2D(Closest, Statue) < Reach && Closest.Z < 330.0f)
		{
			Shatter(Index);
		}
	}
}

void AChaosImpactSoloBilliards::FlyForTests(const TArray<FVector>& Path)
{
	ShatteredThisThrow = 0;
	for (int32 Index = 1; Index < Path.Num(); ++Index)
	{
		Sweep(Local(Path[Index - 1]), Local(Path[Index]), StatueReach);
	}
	if (Path.Num())
	{
		Sweep(Local(Path.Last()), Local(Path.Last()), BurstReach);
	}
	--BallsLeft;
}

void AChaosImpactSoloBilliards::TickGame(const float DeltaSeconds)
{
	const AChaosImpactCharacter* Player = GetPlayer();
	bool bFlying = false;
	for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
	{
		AChaosImpactBall* Thrown = *It;
		if (Thrown->GetThrowingPawn() != Player || Thrown->GetBallType() != EChaosImpactBallType::Thunder || Thrown->IsPickup())
		{
			continue;
		}
		const FVector Now = Local(Thrown->GetActorLocation());
		FVector* Before = LastAt.Find(Thrown);
		if (!Before && Thrown->IsFlyingOnServer() && !Thrown->HasDetonated())
		{
			// A new throw: one ball fewer.
			--BallsLeft;
			ShatteredThisThrow = 0;
			LastAt.Add(Thrown, Now);
			bFlying = true;
			continue;
		}
		if (!Before)
		{
			continue;
		}
		Sweep(*Before, Now, StatueReach);
		if (Thrown->HasDetonated())
		{
			// Its lightning at the end: those round it go too.
			Sweep(Now, Now, BurstReach);
			LastAt.Remove(Thrown);
			continue;
		}
		*Before = Now;
		bFlying = true;
	}
	// Balls gone from the world (burst and cleared): their lightning was where they were last.
	for (auto It = LastAt.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			Sweep(It.Value(), It.Value(), BurstReach);
			It.RemoveCurrent();
		}
	}
	if (IsFinished())
	{
		return;
	}
	if (BallsLeft <= 0 && !bFlying && LastAt.Num() == 0 && Done < Total)
	{
		if (OutOfBallsAt < 0.0)
		{
			OutOfBallsAt = GetNow();
		}
		else if (GetNow() - OutOfBallsAt > 1.0)
		{
			Lose(TEXT("ボール切れ"), FString::Printf(TEXT("残り%d体　もう一度"), Total - Done));
		}
	}
}

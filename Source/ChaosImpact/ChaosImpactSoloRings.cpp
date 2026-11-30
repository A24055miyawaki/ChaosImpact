#include "ChaosImpactSoloRings.h"
#include "ChaosImpactSoloStages.h"

#include "ChaosImpact.h"
#include "ChaosImpactBall.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactSfx.h"
#include "ChaosImpactSoloKit.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	using namespace ChaosImpactSoloKit;
	constexpr float ShrineRadius = 700.0f;
	constexpr int32 HoopSegments = 20;
	const FLinearColor NextColour(1.0f, 0.78f, 0.25f);
	const FLinearColor WaitColour(0.55f, 0.75f, 1.0f);
	const FLinearColor DoneColour(0.4f, 1.0f, 0.55f);
}

const TArray<AChaosImpactSoloRings::FRing>& AChaosImpactSoloRings::GetRings()
{
	// Round the shrine one way then back the other, near and far, through the gaps between the pillars. The yaw is the
	// way through (a ring is passed either way).
	static const TArray<FRing> Rings = {
		{{1300.0f, 0.0f, FlyHeight}, 0.0f},
		{{2300.0f, 900.0f, FlyHeight}, 35.0f},
		{{2200.0f, 2300.0f, FlyHeight}, 100.0f},
		{{800.0f, 2700.0f, FlyHeight}, 170.0f},
		{{-900.0f, 2000.0f, FlyHeight}, 220.0f},
		{{-1600.0f, 400.0f, FlyHeight}, 260.0f},
		{{-1200.0f, -1300.0f, FlyHeight}, 300.0f},
		{{300.0f, -2300.0f, FlyHeight}, 345.0f},
		{{2000.0f, -1900.0f, FlyHeight}, 30.0f},
	};
	return Rings;
}

FVector AChaosImpactSoloRings::GetBellCentre()
{
	return FVector(3600.0f, -600.0f, FlyHeight + 40.0f);
}

AChaosImpactSoloRings::AChaosImpactSoloRings()
{
	GameBall = EChaosImpactBallType::Drive;
	Start = FVector(-150.0f, 0.0f, 0.0f);
	StartYaw = 0.0f;
	Total = GetRings().Num() + 1;
	// (No clock: a number of balls, BallsPerTry, set by the difficulty as play begins.)
	TrySeconds = 0.0f;
	CameraScale = 1.5f;
}

FString AChaosImpactSoloRings::GetGoalLine() const
{
	return Done < GetRings().Num() ? TEXT("光の輪を 順にくぐれ") : TEXT("最後は 鐘を鳴らせ！");
}

FString AChaosImpactSoloRings::GetSubLine() const
{
	return FString::Printf(TEXT("%s　残りボール %d"), Done < GetRings().Num() ? *FString::Printf(TEXT("次はリング %d"), Done + 1) : TEXT("次は 鐘"),
		BallsLeft);
}

bool AChaosImpactSoloRings::GetNextMarker(FVector& Out) const
{
	const TArray<FRing>& Rings = GetRings();
	Out = World(Rings.IsValidIndex(Done) ? Rings[Done].Centre + FVector(0.0f, 0.0f, RingRadius + 40.0f) : GetBellCentre() + FVector(0.0f, 0.0f, 320.0f));
	return true;
}

void AChaosImpactSoloRings::Build()
{
	BuildShrine();
	BuildRings();
	BuildBell();
	BuildObstacles();
}

void AChaosImpactSoloRings::BuildShrine()
{
	// A round shrine floor of white stone (the player stays on it: a low wall round), red posts, a rope with paper
	// streamers, and the throwing mark in the middle.
	UMaterialInstanceDynamic* Stone = Paint(this, MatGloss, FLinearColor(0.82f, 0.78f, 0.7f));
	UMaterialInstanceDynamic* StoneDark = Paint(this, MatSteel, FLinearColor(0.32f, 0.3f, 0.28f));
	UMaterialInstanceDynamic* Red = Paint(this, MatGloss, FLinearColor(0.78f, 0.1f, 0.05f));
	UMaterialInstanceDynamic* GoldPaint = Paint(this, MatGloss, FLinearColor(0.95f, 0.68f, 0.2f));
	UMaterialInstanceDynamic* Rope = Paint(this, MatSteel, FLinearColor(0.62f, 0.5f, 0.32f));
	UMaterialInstanceDynamic* PaperGlow = Glow(this, FLinearColor(1.0f, 0.97f, 0.9f), 1.2f);
	Part(this, Root, Cylinder(), Stone, FVector(0.0f, 0.0f, -20.0f), FVector(ShrineRadius / 50.0f, ShrineRadius / 50.0f, 0.4f), FRotator::ZeroRotator, true);
	Part(this, Root, Cone(), StoneDark, FVector(0.0f, 0.0f, -1100.0f), FVector(ShrineRadius / 50.0f, ShrineRadius / 50.0f, 21.0f), FRotator(180.0f, 0.0f, 0.0f));
	Part(this, Root, Cylinder(), GoldPaint, FVector(0.0f, 0.0f, 0.5f), FVector(2.2f, 2.2f, 0.01f));
	Part(this, Root, Cylinder(), Stone, FVector(0.0f, 0.0f, 0.8f), FVector(1.8f, 1.8f, 0.01f));
	for (int32 Index = 0; Index < 8; ++Index)
	{
		const FVector Out = FRotator(0.0f, 22.5f + Index * 45.0f, 0.0f).Vector();
		Column(this, Root, Red, Out * (ShrineRadius - 40.0f), 22.0f, 260.0f, true);
		Part(this, Root, Sphere(), GoldPaint, Out * (ShrineRadius - 40.0f) + FVector(0.0f, 0.0f, 268.0f), FVector(0.34f));
		const FVector Next = FRotator(0.0f, 22.5f + (Index + 1) * 45.0f, 0.0f).Vector() * (ShrineRadius - 40.0f);
		const FVector Mid = (Out * (ShrineRadius - 40.0f) + Next) * 0.5f + FVector(0.0f, 0.0f, 230.0f);
		Part(this, Root, Cylinder(), Rope, Mid, FVector(0.06f, 0.06f, FVector::Dist(Out * (ShrineRadius - 40.0f), Next) / 100.0f),
			FRotationMatrix::MakeFromZ((Next - Out * (ShrineRadius - 40.0f)).GetSafeNormal()).Rotator());
		Block(this, Root, PaperGlow, Mid - FVector(0.0f, 0.0f, 40.0f), FVector(4.0f, 22.0f, 60.0f), (22.5f + Index * 45.0f) + 90.0f);
		// A low wall between the posts: the player stays on the shrine (a drive ball flies over it).
		if (UStaticMeshComponent* Fence = Block(this, Root, nullptr, (Out * (ShrineRadius - 40.0f) + Next) * 0.5f + FVector(0.0f, 0.0f, 50.0f),
			FVector(FVector::Dist(Out * (ShrineRadius - 40.0f), Next), 30.0f, 100.0f),
			FMath::RadiansToDegrees(FMath::Atan2((Next - Out * (ShrineRadius - 40.0f)).Y, (Next - Out * (ShrineRadius - 40.0f)).X))))
		{
			Fence->SetHiddenInGame(true);
			Fence->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Fence->SetCollisionObjectType(ECC_WorldStatic);
			Fence->SetCollisionResponseToAllChannels(ECR_Ignore);
			Fence->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		}
	}
	Lamp(this, Root, FVector(0.0f, 0.0f, 500.0f), FLinearColor(1.0f, 0.85f, 0.6f), 4000.0f, 1800.0f);
}

void AChaosImpactSoloRings::BuildRings()
{
	// Each ring: a hoop of light in segments, standing on a little cloud.
	UMaterialInstanceDynamic* Cloud = SnowPaint(this, FLinearColor(0.78f, 0.84f, 0.98f), FLinearColor(1.0f, 1.0f, 1.0f));
	const TArray<FRing>& Rings = GetRings();
	for (int32 Index = 0; Index < Rings.Num(); ++Index)
	{
		FRingLook& Look = RingLooks.AddDefaulted_GetRef();
		Look.Hoop = NewObject<USceneComponent>(this);
		Look.Hoop->SetupAttachment(Root);
		Look.Hoop->SetRelativeLocationAndRotation(Rings[Index].Centre, FRotator(0.0f, Rings[Index].Yaw, 0.0f));
		Look.Hoop->RegisterComponent();
		Keep.Add(Look.Hoop);
		Look.Look = Glow(this, WaitColour, 4.0f);
		Keep.Add(Look.Look);
		const float Segment = 2.0f * UE_PI * RingRadius / HoopSegments;
		for (int32 Piece = 0; Piece < HoopSegments; ++Piece)
		{
			const float Angle = 2.0f * UE_PI * (Piece + 0.5f) / HoopSegments;
			const FVector At(0.0f, FMath::Cos(Angle) * RingRadius, FMath::Sin(Angle) * RingRadius);
			Part(this, Look.Hoop, Cylinder(), Look.Look, At, FVector(0.5f, 0.5f, Segment * 1.08f / 100.0f),
				FRotator(0.0f, 0.0f, FMath::RadiansToDegrees(Angle)));
		}
		Look.Light = Lamp(this, Look.Hoop, FVector::ZeroVector, WaitColour, 800.0f, 700.0f);
		for (int32 Puff = 0; Puff < 3; ++Puff)
		{
			Part(this, Root, Sphere(), Cloud, Rings[Index].Centre + FVector(Hash(Index, Puff) * 160.0f - 80.0f, Hash(Puff, Index) * 160.0f - 80.0f,
				-RingRadius - 120.0f - Puff * 30.0f), FVector(2.0f - Puff * 0.4f, 1.6f - Puff * 0.3f, 0.8f));
		}
	}
}

void AChaosImpactSoloRings::BuildBell()
{
	// The great bell on its own island: a red frame, the bronze bell hung in it at the height the ball flies.
	UMaterialInstanceDynamic* Stone = Paint(this, MatGloss, FLinearColor(0.78f, 0.74f, 0.66f));
	UMaterialInstanceDynamic* Rock = Paint(this, MatSteel, FLinearColor(0.32f, 0.3f, 0.28f));
	UMaterialInstanceDynamic* Red = Paint(this, MatGloss, FLinearColor(0.78f, 0.1f, 0.05f));
	UMaterialInstanceDynamic* Black = Paint(this, MatGloss, FLinearColor(0.03f, 0.03f, 0.035f));
	UMaterialInstanceDynamic* Bronze = Paint(this, MatSteel, FLinearColor(0.75f, 0.5f, 0.2f));
	const FVector Bell0 = GetBellCentre();
	const FVector Foot(Bell0.X, Bell0.Y, -60.0f);
	Part(this, Root, Cylinder(), Stone, Foot, FVector(10.0f, 10.0f, 0.6f));
	Part(this, Root, Cone(), Rock, Foot - FVector(0.0f, 0.0f, 900.0f), FVector(10.0f, 10.0f, 17.0f), FRotator(180.0f, 0.0f, 0.0f));
	for (const float Side : {-1.0f, 1.0f})
	{
		Column(this, Root, Red, Foot + FVector(0.0f, Side * 260.0f, 0.0f), 26.0f, 620.0f, true);
	}
	Block(this, Root, Red, Foot + FVector(0.0f, 0.0f, 600.0f), FVector(60.0f, 640.0f, 50.0f));
	Block(this, Root, Black, Foot + FVector(0.0f, 0.0f, 650.0f), FVector(110.0f, 760.0f, 40.0f));
	Bell = NewObject<USceneComponent>(this);
	Bell->SetupAttachment(Root);
	Bell->SetRelativeLocation(Foot + FVector(0.0f, 0.0f, 580.0f));
	Bell->RegisterComponent();
	Keep.Add(Bell);
	// Hung from the beam: the bell's middle at the flying height.
	const float Drop = 580.0f - (Bell0.Z - Foot.Z);
	Part(this, Bell, Cylinder(), Bronze, FVector(0.0f, 0.0f, -Drop * 0.5f), FVector(0.08f, 0.08f, Drop / 100.0f));
	Part(this, Bell, Cylinder(), Bronze, FVector(0.0f, 0.0f, -Drop - 20.0f), FVector(2.6f, 2.6f, 2.6f));
	Part(this, Bell, Sphere(), Bronze, FVector(0.0f, 0.0f, -Drop + 110.0f), FVector(2.6f, 2.6f, 1.6f));
	Part(this, Bell, Cylinder(), Black, FVector(0.0f, 0.0f, -Drop - 150.0f), FVector(2.8f, 2.8f, 0.12f));
	Lamp(this, Root, Bell0 + FVector(-200.0f, 0.0f, 200.0f), FLinearColor(1.0f, 0.8f, 0.45f), 3000.0f, 1400.0f);
}

void AChaosImpactSoloRings::BuildObstacles()
{
	// Pillars of old stone standing up out of the clouds between the rings (a drive ball that meets one is spent).
	UMaterialInstanceDynamic* Stone = Paint(this, MatSteel, FLinearColor(0.55f, 0.52f, 0.48f));
	UMaterialInstanceDynamic* Moss = Paint(this, MatLit, FLinearColor(0.22f, 0.4f, 0.15f));
	const FVector2D Pillars[] = {{1800.0f, 300.0f}, {1600.0f, 1800.0f}, {-200.0f, 2500.0f}, {-1500.0f, 1300.0f}, {-1700.0f, -500.0f},
		{-300.0f, -1900.0f}, {1300.0f, -2300.0f}, {2800.0f, -1100.0f}, {2700.0f, 300.0f}};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Pillars); ++Index)
	{
		const float Radius = 110.0f + 50.0f * Hash(Index, 3);
		const FVector Foot(Pillars[Index].X, Pillars[Index].Y, -1400.0f);
		Column(this, Root, Stone, Foot, Radius, 1800.0f + 500.0f * Hash(Index, 5), true);
		Part(this, Root, Cylinder(), Moss, FVector(Foot.X, Foot.Y, Foot.Z + 1800.0f + 500.0f * Hash(Index, 5) + 2.0f),
			FVector(Radius / 50.0f * 1.05f, Radius / 50.0f * 1.05f, 0.06f));
	}
}

void AChaosImpactSoloRings::ResetTry()
{
	BallsPerTry = FMath::RoundToInt(ChaosImpactSolo::ByDifficulty(8.0f, 6.0f, 5.0f, 4.0f));
	BallsLeft = BallsPerTry;
	bBallOut = false;
	OutOfBallsAt = -1.0;
	LastAt.Reset();
	RungAt = -1.0;
	for (FRingLook& Look : RingLooks)
	{
		Look.PassedAt = -1.0f;
	}
}

void AChaosImpactSoloRings::FlyForTests(const FVector& From, const FVector& To)
{
	Passed(Local(From), Local(To));
}

void AChaosImpactSoloRings::Passed(const FVector& From, const FVector& To)
{
	const TArray<FRing>& Rings = GetRings();
	if (Rings.IsValidIndex(Done))
	{
		// Through the next ring: the line crosses its plane within its hoop.
		const FRing& Ring = Rings[Done];
		const FVector Normal = FRotator(0.0f, Ring.Yaw, 0.0f).Vector();
		const float A = static_cast<float>(FVector::DotProduct(From - Ring.Centre, Normal));
		const float B = static_cast<float>(FVector::DotProduct(To - Ring.Centre, Normal));
		if ((A <= 0.0f) != (B <= 0.0f) && !FMath::IsNearlyEqual(A, B))
		{
			const FVector Cross = From + (To - From) * (A / (A - B));
			if (FVector::Dist(Cross, Ring.Centre) < RingRadius - 10.0f)
			{
				RingLooks[Done].PassedAt = Clock;
				++Done;
				ChaosImpactSfx::Play2D(this, EChaosImpactSfx::RingPass, 1.0f, 1.0f + 0.04f * Done);
				ShowToast(FString::Printf(TEXT("リング %d！"), Done), Done < Rings.Num() ? FString::Printf(TEXT("あと%d"), Rings.Num() - Done)
					: FString(TEXT("鐘を鳴らせ！")));
			}
		}
		return;
	}
	// Every ring through: the bell.
	const FVector Bell0 = GetBellCentre();
	const FVector Closest = FMath::ClosestPointOnSegment(Bell0, From, To);
	if (FVector::Dist(Closest, Bell0) < 170.0f)
	{
		++Done;
		RungAt = GetNow();
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::BellRing);
		ShowToast(TEXT("ゴール！"), TEXT("天空の鐘が鳴った"));
		Win();
	}
}

void AChaosImpactSoloRings::UpdateLook(const float DeltaSeconds)
{
	Clock += DeltaSeconds;
	for (int32 Index = 0; Index < RingLooks.Num(); ++Index)
	{
		FRingLook& Look = RingLooks[Index];
		const bool bNext = Index == Done;
		const bool bPassed = Look.PassedAt >= 0.0f;
		const FLinearColor Colour = bPassed ? DoneColour : bNext ? NextColour : WaitColour;
		const float Since = bPassed ? Clock - Look.PassedAt : 0.0f;
		// The next one breathes bright; a ring passed flashes, grows a little and settles dim.
		const float Breath = bNext ? 0.5f + 0.5f * FMath::Sin(Clock * 5.0f) : 0.0f;
		const float Flash = bPassed ? FMath::Exp(-Since * 4.0f) : 0.0f;
		if (Look.Look)
		{
			Look.Look->SetVectorParameterValue(TEXT("Color"), Colour);
			Look.Look->SetScalarParameterValue(TEXT("Intensity"), bPassed ? 2.0f + 20.0f * Flash : bNext ? 14.0f + 10.0f * Breath : 5.0f);
		}
		if (Look.Light)
		{
			Look.Light->SetLightColor(Colour);
			Look.Light->SetIntensity(bPassed ? 300.0f + 6000.0f * Flash : bNext ? 2500.0f + 1500.0f * Breath : 500.0f);
		}
		if (Look.Hoop)
		{
			const float Scale = 1.0f + 0.25f * Flash + 0.04f * Breath;
			Look.Hoop->SetRelativeScale3D(FVector(Scale));
			Look.Hoop->AddRelativeRotation(FRotator(0.0f, 0.0f, (bNext ? 40.0f : 10.0f) * DeltaSeconds));
		}
	}
	if (Bell && RungAt >= 0.0)
	{
		const float Since = static_cast<float>(GetNow() - RungAt);
		Bell->SetRelativeRotation(FRotator(0.0f, 0.0f, 18.0f * FMath::Sin(Since * 6.0f) * FMath::Exp(-Since * 0.8f)));
	}
}

void AChaosImpactSoloRings::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateLook(DeltaSeconds);
}

void AChaosImpactSoloRings::TickGame(const float DeltaSeconds)
{
	const AChaosImpactCharacter* Player = GetPlayer();
	// Each drive ball of the player's: the line it flew this frame.
	for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
	{
		AChaosImpactBall* Thrown = *It;
		if (Thrown->GetThrowingPawn() != Player || Thrown->GetBallType() != EChaosImpactBallType::Drive || Thrown->IsPickup()
			|| Thrown->HasDetonated() || !Thrown->IsFlyingOnServer())
		{
			continue;
		}
		const FVector Now = Local(Thrown->GetActorLocation());
		if (const FVector* Before = LastAt.Find(Thrown))
		{
			Passed(*Before, Now);
		}
		else
		{
			// A new throw: one ball less.
			BallsLeft = FMath::Max(BallsLeft - 1, 0);
		}
		LastAt.Add(Thrown, Now);
	}
	for (auto It = LastAt.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || It.Key()->HasDetonated())
		{
			It.RemoveCurrent();
		}
	}
	bBallOut = LastAt.Num() > 0;
	// Out of balls with the bell not rung: the rings start over.
	if (BallsLeft <= 0 && !bBallOut && !IsFinished() && RungAt < 0.0)
	{
		if (OutOfBallsAt < 0.0)
		{
			OutOfBallsAt = GetNow();
		}
		else if (GetNow() - OutOfBallsAt > 0.8)
		{
			Lose(TEXT("ボール切れ"), TEXT("リングは最初から"));
		}
	}
}

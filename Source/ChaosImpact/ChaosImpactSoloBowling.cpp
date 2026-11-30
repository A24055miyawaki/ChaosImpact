#include "ChaosImpactSoloBowling.h"
#include "ChaosImpactSoloStages.h"

#include "ChaosImpact.h"
#include "ChaosImpactBall.h"
#include "ChaosImpactBallTypes.h"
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
	/** Where the rack stands: its head pin, and the rows' spacing. */
	constexpr float RackFront = 2780.0f;
	constexpr float RowStep = 108.0f;
	constexpr float PinStep = 124.0f;
	constexpr float PinFlySeconds = 1.6f;
}

AChaosImpactSoloBowling::AChaosImpactSoloBowling()
{
	GameBall = EChaosImpactBallType::Snow;
	Start = FVector(-650.0f, 0.0f, 0.0f);
	StartYaw = 0.0f;
	Total = PinGoal;
	CameraScale = 1.65f;
}

FString AChaosImpactSoloBowling::GetGoalLine() const
{
	return TEXT("雪玉を育てて 雪だるまピンを倒せ");
}

FString AChaosImpactSoloBowling::GetSubLine() const
{
	return FString::Printf(TEXT("フレーム %d/%d　%d投目"), FMath::Min(Frame + 1, Frames), Frames, ThrowInFrame + 1);
}

bool AChaosImpactSoloBowling::GetNextMarker(FVector& Out) const
{
	// (The lane is plain to see: no marker over it.)
	return false;
}

FVector AChaosImpactSoloBowling::GetPinLocation(const int32 Index) const
{
	return Pins.IsValidIndex(Index) && Pins[Index].Body ? Pins[Index].Body->GetComponentLocation() : FVector::ZeroVector;
}

int32 AChaosImpactSoloBowling::GetPinsStanding() const
{
	int32 Standing = 0;
	for (const FPin& Pin : Pins)
	{
		Standing += Pin.bDown ? 0 : 1;
	}
	return Standing;
}

void AChaosImpactSoloBowling::Build()
{
	// (The difficulty: how many pins over the three frames.)
	Total = FMath::RoundToInt(ChaosImpactSolo::ByDifficulty(18.0f, PinGoal, 26.0f, 28.0f));
	BuildLane();
	BuildPins();
	SnowLook = ChaosImpactBallTypes::MakeSnow(this);
	Ball = NewObject<USceneComponent>(this);
	Ball->SetupAttachment(Root);
	Ball->RegisterComponent();
	if (UStaticMeshComponent* Core = Part(this, Ball, Sphere(), SnowLook, FVector::ZeroVector, FVector(1.0f)))
	{
		ChaosImpactBallTypes::AttachSnowLumps(this, Core, SnowLook, 2404);
	}
	Ball->SetVisibility(false, true);
}

void AChaosImpactSoloBowling::BuildLane()
{
	UMaterialInstanceDynamic* Ice = Paint(this, MatGloss, FLinearColor(0.62f, 0.8f, 0.92f));
	UMaterialInstanceDynamic* IceDark = Paint(this, MatGloss, FLinearColor(0.2f, 0.34f, 0.5f));
	UMaterialInstanceDynamic* Wood = Paint(this, MatPlanks, FLinearColor(0.55f, 0.34f, 0.18f));
	UMaterialInstanceDynamic* Deck = Paint(this, MatGloss, FLinearColor(0.85f, 0.9f, 0.96f));
	UMaterialInstanceDynamic* Pit = Paint(this, MatSteel, FLinearColor(0.03f, 0.03f, 0.05f));
	UMaterialInstanceDynamic* Velvet = Paint(this, MatLit, FLinearColor(0.42f, 0.05f, 0.08f));
	UMaterialInstanceDynamic* Gold = Paint(this, MatSteel, FLinearColor(1.0f, 0.74f, 0.3f));
	UMaterialInstanceDynamic* Dot = Glow(this, FLinearColor(0.4f, 0.8f, 1.0f), 4.0f);
	UMaterialInstanceDynamic* Line = Glow(this, FLinearColor(1.0f, 0.3f, 0.25f), 6.0f);
	UMaterialInstanceDynamic* Bulb = Glow(this, FLinearColor(1.0f, 0.82f, 0.5f), 8.0f);
	// The lane (its top at the floor), the gutters either side a step down, wooden bumpers, the pin deck, the pit.
	Block(this, Root, Ice, FVector(LaneLength * 0.5f, 0.0f, -10.0f), FVector(LaneLength, LaneHalf * 2.0f, 20.0f), 0.0f, true);
	for (const float Side : {-1.0f, 1.0f})
	{
		Block(this, Root, IceDark, FVector(LaneLength * 0.5f, Side * (LaneHalf + 75.0f), -35.0f), FVector(LaneLength, 150.0f, 20.0f), 0.0f, true);
		Block(this, Root, Wood, FVector(LaneLength * 0.5f, Side * (LaneHalf + 175.0f), 20.0f), FVector(LaneLength, 50.0f, 110.0f), 0.0f, true);
		Block(this, Root, Gold, FVector(LaneLength * 0.5f, Side * (LaneHalf + 175.0f), 77.0f), FVector(LaneLength, 56.0f, 6.0f));
		for (float X = 150.0f; X < LaneLength; X += 300.0f)
		{
			Part(this, Root, Sphere(), Bulb, FVector(X, Side * (LaneHalf + 175.0f), 86.0f), FVector(0.14f));
		}
	}
	Block(this, Root, Deck, FVector(RackFront + 200.0f, 0.0f, -9.0f), FVector(700.0f, LaneHalf * 2.0f - 20.0f, 20.0f));
	Block(this, Root, Pit, FVector(LaneLength + 250.0f, 0.0f, -120.0f), FVector(500.0f, LaneHalf * 2.0f + 400.0f, 200.0f), 0.0f, true);
	Block(this, Root, Velvet, FVector(LaneLength + 520.0f, 0.0f, 250.0f), FVector(40.0f, LaneHalf * 2.0f + 400.0f, 700.0f), 0.0f, true);
	Block(this, Root, Wood, FVector(LaneLength + 300.0f, 0.0f, 640.0f), FVector(560.0f, LaneHalf * 2.0f + 460.0f, 80.0f));
	for (int32 Index = 0; Index < 7; ++Index)
	{
		Part(this, Root, Sphere(), Bulb, FVector(LaneLength + 40.0f, -LaneHalf - 100.0f + Index * (LaneHalf * 2.0f + 200.0f) / 6.0f, 590.0f), FVector(0.22f));
	}
	Lamp(this, Root, FVector(RackFront + 150.0f, 0.0f, 520.0f), FLinearColor(1.0f, 0.88f, 0.7f), 9000.0f, 1600.0f);
	// Aiming marks: dots and arrows down the lane; the foul line in red.
	for (int32 Index = 0; Index < 7; ++Index)
	{
		const float Y = (Index - 3) * 120.0f;
		Block(this, Root, Dot, FVector(520.0f, Y, 0.6f), FVector(18.0f, 18.0f, 1.0f), 45.0f);
		Block(this, Root, Dot, FVector(1300.0f + FMath::Abs(Index - 3) * 70.0f, Y, 0.6f), FVector(50.0f, 14.0f, 1.0f), 0.0f);
	}
	Block(this, Root, Line, FVector(2.0f, 0.0f, 0.6f), FVector(14.0f, LaneHalf * 2.0f + 340.0f, 1.0f));
	// The foul line stops the player (and anyone), never a ball: across the whole front of the plaza.
	if (UStaticMeshComponent* Foul = Block(this, Root, nullptr, FVector(-30.0f, 0.0f, 200.0f), FVector(60.0f, 4000.0f, 400.0f)))
	{
		Foul->SetHiddenInGame(true);
		Foul->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Foul->SetCollisionObjectType(ECC_WorldStatic);
		Foul->SetCollisionResponseToAllChannels(ECR_Ignore);
		Foul->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	}
}

void AChaosImpactSoloBowling::BuildPins()
{
	// Ten snowmen in the triangle: three balls of snow, coal eyes, a carrot, a scarf, a little hat.
	UMaterialInstanceDynamic* Snow = SnowPaint(this, FLinearColor(0.78f, 0.86f, 1.0f), FLinearColor(1.0f, 1.0f, 1.0f));
	UMaterialInstanceDynamic* Coal = Paint(this, MatLit, FLinearColor(0.02f, 0.02f, 0.025f));
	UMaterialInstanceDynamic* Carrot = Paint(this, MatLit, FLinearColor(1.0f, 0.42f, 0.05f));
	const FLinearColor Scarves[] = {{0.8f, 0.08f, 0.1f}, {0.1f, 0.35f, 0.85f}, {0.1f, 0.6f, 0.25f}, {0.9f, 0.6f, 0.05f}};
	TArray<UMaterialInstanceDynamic*> ScarfLooks;
	for (const FLinearColor& Colour : Scarves)
	{
		ScarfLooks.Add(Paint(this, MatLit, Colour));
	}
	int32 Index = 0;
	for (int32 Row = 0; Row < 4; ++Row)
	{
		for (int32 InRow = 0; InRow <= Row; ++InRow)
		{
			FPin& Pin = Pins.AddDefaulted_GetRef();
			Pin.Home = FVector(RackFront + Row * RowStep, (InRow - Row * 0.5f) * PinStep, 0.0f);
			USceneComponent* Body = NewObject<USceneComponent>(this);
			Body->SetupAttachment(Root);
			Body->SetRelativeLocation(Pin.Home);
			Body->RegisterComponent();
			PinBodies.Add(Body);
			Pin.Body = Body;
			Part(this, Body, Sphere(), Snow, FVector(0.0f, 0.0f, 34.0f), FVector(0.68f));
			Part(this, Body, Sphere(), Snow, FVector(0.0f, 0.0f, 86.0f), FVector(0.52f));
			Part(this, Body, Sphere(), Snow, FVector(0.0f, 0.0f, 127.0f), FVector(0.38f));
			Part(this, Body, Cylinder(), ScarfLooks[Index % ScarfLooks.Num()], FVector(0.0f, 0.0f, 106.0f), FVector(0.46f, 0.46f, 0.09f));
			Part(this, Body, Cone(), Carrot, FVector(-24.0f, 0.0f, 128.0f), FVector(0.09f, 0.09f, 0.26f), FRotator(90.0f, 0.0f, 0.0f));
			for (const float Side : {-1.0f, 1.0f})
			{
				Part(this, Body, Sphere(), Coal, FVector(-16.0f, Side * 7.0f, 137.0f), FVector(0.07f));
			}
			Part(this, Body, Cylinder(), Coal, FVector(0.0f, 0.0f, 152.0f), FVector(0.3f, 0.3f, 0.2f));
			Part(this, Body, Cylinder(), Coal, FVector(0.0f, 0.0f, 143.0f), FVector(0.44f, 0.44f, 0.03f));
			++Index;
		}
	}
}

void AChaosImpactSoloBowling::RackPins()
{
	for (FPin& Pin : Pins)
	{
		Pin.bDown = false;
		Pin.bFlying = false;
		Pin.Velocity = FVector::ZeroVector;
		Pin.Age = 0.0f;
		if (Pin.Body)
		{
			Pin.Body->SetRelativeLocationAndRotation(Pin.Home, FRotator::ZeroRotator);
			Pin.Body->SetVisibility(true, true);
		}
	}
}

void AChaosImpactSoloBowling::ResetTry()
{
	Frame = 0;
	ThrowInFrame = 0;
	bRolling = false;
	SettleAt = -1.0;
	if (Ball)
	{
		Ball->SetVisibility(false, true);
	}
	RackPins();
}

void AChaosImpactSoloBowling::RollForTests(const FVector& From, const FVector& Direction, const float Radius, const float Speed)
{
	StartRoll(From, Direction, Radius, Speed);
}

bool AChaosImpactSoloBowling::GetView(FVector& OutEye, FVector& OutLook, float& OutFov) const
{
	if (bRolling)
	{
		// Rolling: after the ball down the lane, the pins ahead of it.
		const float X = FMath::Min(static_cast<float>(RollAt.X), LaneLength - 900.0f);
		OutEye = World(FVector(X - 750.0f, RollAt.Y * 0.6f, 520.0f + RollRadius));
		OutLook = World(FVector(X + 700.0f, RollAt.Y * 0.3f, 60.0f));
		OutFov = 64.0f;
		return true;
	}
	if (SettleAt >= 0.0)
	{
		// The pins falling: on them.
		OutEye = World(FVector(LaneLength - 1500.0f, 0.0f, 640.0f));
		OutLook = World(FVector(LaneLength - 450.0f, 0.0f, 40.0f));
		OutFov = 60.0f;
		return true;
	}
	// Aiming: from behind the player, high, the lane and the pins at its end in view.
	const AChaosImpactCharacter* Player = GetPlayer();
	const FVector At = Player ? Local(Player->GetActorLocation()) : FVector(-600.0f, 0.0f, 0.0f);
	OutEye = World(FVector(At.X - 1150.0f, At.Y * 0.7f, 1050.0f));
	OutLook = World(FVector(1250.0f, At.Y * 0.2f, 0.0f));
	OutFov = 64.0f;
	return true;
}

void AChaosImpactSoloBowling::StartRoll(const FVector& From, const FVector& Direction, const float Radius, const float Speed)
{
	bRolling = true;
	bGutter = false;
	RollAge = 0.0f;
	RollRadius = FMath::Clamp(Radius, 18.0f, 200.0f);
	RollSpeed = FMath::Clamp(Speed, 900.0f, 1700.0f);
	const FVector LocalFrom = Local(From);
	RollAt = FVector(LocalFrom.X, LocalFrom.Y, RollRadius);
	const FVector LocalDir = GetActorTransform().InverseTransformVectorNoScale(Direction).GetSafeNormal2D();
	// Down the lane, however it was thrown (a throw backwards still rolls forwards, a little to its side).
	RollDir = LocalDir.X > 0.2f ? LocalDir : FVector(1.0f, FMath::Clamp(LocalDir.Y, -0.4f, 0.4f), 0.0f).GetSafeNormal();
	RollTurn = FQuat::Identity;
	DownBeforeThrow = Done;
	if (Ball)
	{
		Ball->SetRelativeLocation(RollAt);
		Ball->SetRelativeScale3D(FVector(RollRadius / 50.0f));
		Ball->SetVisibility(true, true);
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Bowling: roll from %s along %s, radius %.0f"), *RollAt.ToCompactString(), *RollDir.ToCompactString(), RollRadius);
}

void AChaosImpactSoloBowling::KnockPin(const int32 Index, const FVector& From, const FVector& Push)
{
	FPin& Pin = Pins[Index];
	if (Pin.bDown)
	{
		return;
	}
	Pin.bDown = true;
	Pin.bFlying = true;
	Pin.Age = 0.0f;
	const FVector Away = (Pin.Body->GetRelativeLocation() - From).GetSafeNormal2D();
	Pin.Velocity = Away * 420.0f + Push + FVector(0.0f, 0.0f, 320.0f + 120.0f * Hash(Index, Done));
	Pin.Spin = FVector(Away.Y, -Away.X, 0.0f) * -540.0f;
	++Done;
	const double Now = FPlatformTime::Seconds();
	if (Now - LastFallSound > 0.06)
	{
		LastFallSound = Now;
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::PinFall, World(Pin.Body->GetRelativeLocation()));
	}
}

void AChaosImpactSoloBowling::TickRoll(const float DeltaSeconds)
{
	RollAge += DeltaSeconds;
	RollAt += RollDir * RollSpeed * DeltaSeconds;
	// Off the lane's edge: into the gutter, where it slides on past the pins.
	if (!bGutter && RollAt.X > -50.0f && FMath::Abs(RollAt.Y) > LaneHalf - RollRadius * 0.25f)
	{
		bGutter = true;
		RollDir = FVector(1.0f, 0.0f, 0.0f);
	}
	if (bGutter)
	{
		RollAt.Y = FMath::FInterpTo(RollAt.Y, FMath::Sign(RollAt.Y) * (LaneHalf + 75.0f), DeltaSeconds, 8.0f);
		RollAt.Z = FMath::FInterpTo(RollAt.Z, FMath::Min(RollRadius, 60.0f) - 30.0f, DeltaSeconds, 8.0f);
	}
	else
	{
		// The pins it meets: the bigger the ball, the more it takes.
		bool bHitAny = false;
		for (int32 Index = 0; Index < Pins.Num(); ++Index)
		{
			if (!Pins[Index].bDown && FVector::Dist2D(Pins[Index].Body->GetRelativeLocation(), RollAt) < RollRadius + PinRadius)
			{
				KnockPin(Index, RollAt, RollDir * RollSpeed * 0.55f);
				bHitAny = true;
				// Each turns a small ball a little (2026-11-22: big or small, it rolls on at its speed to the end wall).
				RollDir = (RollDir + FVector(0.0f, (RollAt.Y - Pins[Index].Body->GetRelativeLocation().Y) * 0.002f * 60.0f / RollRadius, 0.0f)).GetSafeNormal2D();
			}
		}
		if (bHitAny && GetPinsStanding() == 0 && ThrowInFrame == 0)
		{
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::PinStrike);
		}
	}
	// It turns as it rolls.
	const FVector Axis = FVector::CrossProduct(FVector::UpVector, RollDir).GetSafeNormal();
	RollTurn = FQuat(Axis, RollSpeed * DeltaSeconds / FMath::Max(RollRadius, 1.0f)) * RollTurn;
	if (Ball)
	{
		Ball->SetRelativeLocationAndRotation(RollAt, RollTurn);
	}
	if (RollAt.X > LaneLength + 200.0f || RollAge > 9.0f)
	{
		bRolling = false;
		if (Ball)
		{
			Ball->SetVisibility(false, true);
		}
		ChaosImpactBallTypes::PlaySnowBurst(this, World(RollAt), RollRadius / 30.0f);
		SettleAt = GetNow() + 1.1;
	}
}

void AChaosImpactSoloBowling::TickPins(const float DeltaSeconds)
{
	for (int32 Index = 0; Index < Pins.Num(); ++Index)
	{
		FPin& Pin = Pins[Index];
		if (!Pin.bFlying || !Pin.Body)
		{
			continue;
		}
		Pin.Age += DeltaSeconds;
		FVector At = Pin.Body->GetRelativeLocation() + Pin.Velocity * DeltaSeconds;
		Pin.Velocity.Z -= 980.0f * DeltaSeconds;
		if (At.Z < 0.0f)
		{
			At.Z = 0.0f;
			Pin.Velocity = FVector(Pin.Velocity.X * 0.55f, Pin.Velocity.Y * 0.55f, FMath::Abs(Pin.Velocity.Z) * 0.25f);
		}
		Pin.Body->SetRelativeLocation(At);
		Pin.Body->AddRelativeRotation(FRotator(Pin.Spin.Y * DeltaSeconds, 0.0f, Pin.Spin.X * DeltaSeconds));
		// Flying, it knocks the ones it meets.
		if (Pin.Age < 0.8f)
		{
			for (int32 Other = 0; Other < Pins.Num(); ++Other)
			{
				if (Other != Index && !Pins[Other].bDown && FVector::Dist2D(Pins[Other].Body->GetRelativeLocation(), At) < PinRadius * 2.0f + 14.0f
					&& At.Z < 160.0f)
				{
					KnockPin(Other, At, Pin.Velocity * 0.5f);
				}
			}
		}
		if (Pin.Age > PinFlySeconds)
		{
			Pin.bFlying = false;
			Pin.Body->SetVisibility(false, true);
		}
	}
}

void AChaosImpactSoloBowling::EndThrow()
{
	SettleAt = -1.0;
	const int32 Knocked = Done - DownBeforeThrow;
	const bool bAllDown = GetPinsStanding() == 0;
	// Fallen pins that came to rest are cleared away.
	for (FPin& Pin : Pins)
	{
		if (Pin.bDown && Pin.Body)
		{
			Pin.bFlying = false;
			Pin.Body->SetVisibility(false, true);
		}
	}
	if (Done >= Total)
	{
		ShowToast(bAllDown && ThrowInFrame == 0 ? TEXT("STRIKE!") : TEXT("CLEAR!"), FString::Printf(TEXT("%d本 倒した！"), Done));
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchCheer, 0.8f);
		Win();
		return;
	}
	bool bNextFrame = false;
	if (bAllDown)
	{
		ShowToast(ThrowInFrame == 0 ? TEXT("STRIKE!") : TEXT("SPARE!"), FString::Printf(TEXT("あと%d本"), Total - Done));
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchCheer, 0.6f);
		bNextFrame = true;
	}
	else if (ThrowInFrame == 0)
	{
		ShowToast(FString::Printf(TEXT("%d本！"), Knocked), FString::Printf(TEXT("残り%d本を倒せ"), GetPinsStanding()), Knocked > 0);
		ThrowInFrame = 1;
	}
	else
	{
		ShowToast(FString::Printf(TEXT("%d本"), Knocked), FString::Printf(TEXT("あと%d本"), Total - Done), Knocked > 0);
		bNextFrame = true;
	}
	if (bNextFrame)
	{
		++Frame;
		ThrowInFrame = 0;
		if (Frame >= Frames)
		{
			Lose(TEXT("ゲームオーバー"), FString::Printf(TEXT("%d本　%d本倒せばクリア"), Done, Total));
			return;
		}
		RackPins();
	}
}

void AChaosImpactSoloBowling::TickGame(const float DeltaSeconds)
{
	TickPins(DeltaSeconds);
	if (bRolling)
	{
		TickRoll(DeltaSeconds);
		return;
	}
	if (SettleAt >= 0.0)
	{
		if (GetNow() >= SettleAt)
		{
			EndThrow();
		}
		return;
	}
	// A snowball the player has just let go: it rolls (taken over from its flight).
	AChaosImpactCharacter* Player = GetPlayer();
	for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
	{
		AChaosImpactBall* Thrown = *It;
		if (Thrown->GetThrowingPawn() == Player && Thrown->GetBallType() == EChaosImpactBallType::Snow && !Thrown->IsPickup()
			&& !Thrown->HasDetonated() && Thrown->IsFlyingOnServer())
		{
			const FVector Velocity = Thrown->GetBallVelocity();
			StartRoll(Thrown->GetActorLocation(), Velocity.IsNearlyZero() ? GetActorForwardVector() : Velocity, Thrown->GetHitRadius(),
				static_cast<float>(Velocity.Size2D()));
			Thrown->SetActorHiddenInGame(true);
			Thrown->Destroy();
			break;
		}
	}
}

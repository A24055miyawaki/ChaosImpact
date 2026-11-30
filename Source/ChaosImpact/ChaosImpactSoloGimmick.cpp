#include "ChaosImpactSoloGimmick.h"

#include "ChaosImpactBall.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactEase.h"
#include "ChaosImpactSfx.h"
#include "ChaosImpactSoloKit.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	using namespace ChaosImpactSoloKit;
	using EKind = EChaosImpactSoloGimmickKind;

	/** A train: its cars, how long each is, the gap between. */
	constexpr int32 TrainCars = 4;
	constexpr float CarLength = 1800.0f;
	constexpr float CarGap = 70.0f;
	constexpr float TrainLength = TrainCars * CarLength + (TrainCars - 1) * CarGap;
	/** Half the width a train sweeps (the track's danger area is a little wider). */
	constexpr float TrackHalf = 190.0f;
	/** How far into the tunnels it starts and ends. */
	constexpr float TrainLead = 900.0f;
	/** How hard the wind curves a ball (cm/s each second at full strength). */
	constexpr float WindBallAcceleration = 1500.0f;

	bool IsCyclic(const EKind Kind)
	{
		return Kind == EKind::CrossWind || Kind == EKind::Geysers || Kind == EKind::Lighthouse || Kind == EKind::Trains;
	}

	FVector FeetOf(const AChaosImpactCharacter* Character)
	{
		const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
		return Character ? Character->GetActorLocation() - FVector(0.0f, 0.0f, Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 96.0f)
			: FVector::ZeroVector;
	}

	bool IsGrounded(const AChaosImpactCharacter* Character)
	{
		const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
		return Movement && Movement->IsMovingOnGround();
	}
}

AChaosImpactSoloGimmick::AChaosImpactSoloGimmick()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AChaosImpactSoloGimmick::BeginPlay()
{
	Super::BeginPlay();
	switch (Kind)
	{
	case EKind::Conveyor: BuildConveyor(); break;
	case EKind::Turntable: BuildTurntable(); break;
	case EKind::CrossWind: BuildWind(); break;
	case EKind::Geysers: BuildGeysers(); break;
	case EKind::Lighthouse: BuildLighthouse(); break;
	case EKind::Trains: BuildTrains(); break;
	default: break;
	}
	Clock = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	NextAt = Clock + FirstAfter;
	UpdateLook(0.0f);
}

void AChaosImpactSoloGimmick::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock = GetWorld() ? GetWorld()->GetTimeSeconds() : Clock + DeltaSeconds;
	TickCycle(DeltaSeconds);
	UpdateLook(DeltaSeconds);
}

// ---------------------------------------------------------------------------------------------------- What it does

bool AChaosImpactSoloGimmick::IsInArea(const FVector& Point, const float Margin) const
{
	const FVector Local = GetActorTransform().InverseTransformPositionNoScale(Point);
	return FMath::Abs(Local.X) <= Extent.X + Margin && FMath::Abs(Local.Y) <= Extent.Y + Margin && Local.Z > -120.0f
		&& Local.Z < FMath::Max(Extent.Z * 2.0f, 200.0f);
}

float AChaosImpactSoloGimmick::GetCycle() const
{
	if (StartedAt < 0.0)
	{
		return 0.0f;
	}
	const float Age = static_cast<float>(Clock - StartedAt);
	return Age < WarnSeconds ? FMath::Max(Age / FMath::Max(WarnSeconds, 0.01f), 0.001f)
		: 1.0f + FMath::Clamp((Age - WarnSeconds) / FMath::Max(ActiveSeconds, 0.01f), 0.0f, 1.0f);
}

void AChaosImpactSoloGimmick::TriggerNow()
{
	if (IsCyclic(Kind) && StartedAt < 0.0)
	{
		Begin();
	}
}

FVector AChaosImpactSoloGimmick::WindDirection() const
{
	return GetActorRightVector().GetSafeNormal2D() * WindSign;
}

void AChaosImpactSoloGimmick::TickCycle(const float DeltaSeconds)
{
	if (!IsCyclic(Kind))
	{
		return;
	}
	if (StartedAt < 0.0)
	{
		WindEnvelope = FMath::FInterpTo(WindEnvelope, 0.0f, DeltaSeconds, 4.0f);
		if (!bQuiet && Clock >= NextAt)
		{
			Begin();
		}
		return;
	}
	const float Age = static_cast<float>(Clock - StartedAt);
	if (Age >= WarnSeconds)
	{
		if (!bStruck)
		{
			bStruck = true;
			Victims.Reset();
			Thrown.Reset();
			const FVector Here = GetActorLocation() + FVector(0.0f, 0.0f, 150.0f);
			switch (Kind)
			{
			case EKind::CrossWind: ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::WindGust, Here, 1.0f, 0.85f); break;
			case EKind::Geysers:
				for (const int32 Vent : {Chosen, SecondChosen})
				{
					if (Points.IsValidIndex(Vent))
					{
						ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::SoloGeyser, GetActorTransform().TransformPosition(Points[Vent]));
					}
				}
				break;
			case EKind::Lighthouse: ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::SoloBeacon, Here + FVector(0.0f, 0.0f, LampHeight)); break;
			case EKind::Trains: ChaosImpactSfx::Play2D(this, EChaosImpactSfx::SoloTrainPass); break;
			default: break;
			}
		}
		Strike(DeltaSeconds, Age - WarnSeconds);
	}
	if (Age >= WarnSeconds + ActiveSeconds)
	{
		StartedAt = -1.0;
		LastChosen = Chosen;
		Chosen = INDEX_NONE;
		SecondChosen = INDEX_NONE;
		bStruck = false;
		NextAt = Clock + FMath::FRandRange(IntervalMin, FMath::Max(IntervalMin, IntervalMax));
	}
}

void AChaosImpactSoloGimmick::Begin()
{
	StartedAt = Clock;
	bStruck = false;
	Chosen = 0;
	SecondChosen = INDEX_NONE;
	switch (Kind)
	{
	case EKind::CrossWind:
		// Mostly the other way from the last gust, so neither edge is always the safe one.
		WindSign = FMath::FRand() < 0.75f ? -WindSign : WindSign;
		Chosen = WindSign > 0.0f ? 1 : 0;
		break;
	case EKind::Geysers:
		if (Points.Num() > 0)
		{
			Chosen = FMath::RandRange(0, Points.Num() - 1);
			if (Chosen == LastChosen && Points.Num() > 1)
			{
				Chosen = (Chosen + FMath::RandRange(1, Points.Num() - 1)) % Points.Num();
			}
			// Four or more: two at once, never side by side (a way between them always stays open).
			if (Points.Num() >= 4)
			{
				float Farthest = -1.0f;
				for (int32 Index = 0; Index < Points.Num(); ++Index)
				{
					const float Apart = static_cast<float>(FVector::Dist2D(Points[Index], Points[Chosen]));
					if (Index != Chosen && Index != LastChosen && Apart > Radius * 3.0f && FMath::FRand() * Apart > Farthest)
					{
						Farthest = FMath::FRand() * Apart;
						SecondChosen = Index;
					}
				}
			}
		}
		break;
	case EKind::Lighthouse:
		// A new line, well turned from the last (the two beams go out either way from the lamp).
		BeamYaw = FMath::Fmod(BeamYaw + FMath::FRandRange(55.0f, 125.0f) + 360.0f, 180.0f);
		break;
	case EKind::Trains:
		if (Points.Num() > 0)
		{
			Chosen = FMath::RandRange(0, Points.Num() - 1);
			if (Chosen == LastChosen && Points.Num() > 1)
			{
				Chosen = (Chosen + FMath::RandRange(1, Points.Num() - 1)) % Points.Num();
			}
		}
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::SoloTrainBell);
		return;
	default:
		break;
	}
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::StageCharge, GetActorLocation() + FVector(0.0f, 0.0f, 120.0f), 0.8f);
}

void AChaosImpactSoloGimmick::Strike(const float DeltaSeconds, const float Age)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const FTransform Frame = GetActorTransform();
	switch (Kind)
	{
	case EKind::CrossWind:
	{
		// It rises, blows, dies down; balls flying through it curve downwind (the people are pushed in GetPushOffset).
		WindEnvelope = FMath::Clamp(Age / 0.45f, 0.0f, 1.0f) * FMath::Clamp((ActiveSeconds - Age) / 0.7f, 0.0f, 1.0f);
		const FVector Dir = WindDirection();
		for (TActorIterator<AChaosImpactBall> It(World); It; ++It)
		{
			AChaosImpactBall* Ball = *It;
			const EChaosImpactBallType Type = Ball->GetBallType();
			if (Ball->IsFlyingOnServer() && Type != EChaosImpactBallType::Beam && Type != EChaosImpactBallType::Nova
				&& IsInArea(Ball->GetActorLocation(), 200.0f))
			{
				Ball->DeflectByWind(Ball->GetBallVelocity() + Dir * (WindBallAcceleration * WindEnvelope * DeltaSeconds));
			}
		}
		break;
	}
	case EKind::Geysers:
	{
		if (Age > ActiveSeconds - 0.25f)
		{
			break;
		}
		for (const int32 Vent : {Chosen, SecondChosen})
		{
			if (!Points.IsValidIndex(Vent))
			{
				continue;
			}
			const FVector At = Frame.TransformPosition(Points[Vent]);
			for (AChaosImpactCharacter* Character : GetCharacters(World))
			{
				const FVector Delta = FeetOf(Character) - At;
				if (!Victims.Contains(Character) && Delta.Size2D() < Radius + 25.0f && Delta.Z > -80.0f && Delta.Z < 600.0f)
				{
					Victims.Add(Character);
					if (HitCharacter(Character, this, FVector(Delta.X, Delta.Y, 0.0f).GetSafeNormal() * 380.0f + FVector(0.0f, 0.0f, 840.0f)))
					{
						++Hits;
					}
				}
			}
			// A ball through the plume is thrown up with it.
			for (TActorIterator<AChaosImpactBall> It(World); It; ++It)
			{
				AChaosImpactBall* Ball = *It;
				const FVector Delta = Ball->GetActorLocation() - At;
				if (Ball->IsFlyingOnServer() && !Thrown.Contains(Ball) && Delta.Size2D() < Radius + 40.0f && Delta.Z > -40.0f && Delta.Z < 900.0f
					&& Ball->GetBallType() != EChaosImpactBallType::Beam && Ball->GetBallType() != EChaosImpactBallType::Nova)
				{
					Thrown.Add(Ball);
					Ball->DeflectByWind(Ball->GetBallVelocity() * 0.6f + FVector(0.0f, 0.0f, 1500.0f));
				}
			}
		}
		break;
	}
	case EKind::Lighthouse:
	{
		// The flash: anyone on either beam's line is struck once and thrown off it sideways.
		if (Age > 0.5f)
		{
			break;
		}
		const FVector Along = FRotator(0.0f, GetActorRotation().Yaw + BeamYaw, 0.0f).Vector();
		const FVector Across = FVector::CrossProduct(FVector::UpVector, Along);
		for (AChaosImpactCharacter* Character : GetCharacters(World))
		{
			const FVector Delta = FeetOf(Character) - GetActorLocation();
			const float Side = static_cast<float>(FVector::DotProduct(Delta, Across));
			const float Reach = static_cast<float>(FMath::Abs(FVector::DotProduct(Delta, Along)));
			if (!Victims.Contains(Character) && FMath::Abs(Side) < Radius + 20.0f && Reach < Extent.X && Reach > 250.0f && Delta.Z < 400.0f)
			{
				Victims.Add(Character);
				if (HitCharacter(Character, this, Across * (Side >= 0.0f ? 1.0f : -1.0f) * 560.0f + FVector(0.0f, 0.0f, 420.0f)))
				{
					++Hits;
				}
			}
		}
		break;
	}
	case EKind::Trains:
	{
		if (!Points.IsValidIndex(Chosen))
		{
			break;
		}
		// The train's front from one tunnel to the other over the time it is out.
		const float T = FMath::Clamp(Age / FMath::Max(ActiveSeconds, 0.1f), 0.0f, 1.0f);
		const float Front = FMath::Lerp(-Extent.X - TrainLead, Extent.X + TrainLength + TrainLead, T);
		const float TrackY = Points[Chosen].Y;
		for (AChaosImpactCharacter* Character : GetCharacters(World))
		{
			const FVector Local = Frame.InverseTransformPositionNoScale(FeetOf(Character));
			if (!Victims.Contains(Character) && FMath::Abs(Local.Y - TrackY) < TrackHalf + 30.0f && Local.X < Front + 60.0f
				&& Local.X > Front - TrainLength - 60.0f && Local.Z < 420.0f)
			{
				Victims.Add(Character);
				// Off the track, to whichever platform is nearer.
				const float Side = Local.Y >= TrackY ? 1.0f : -1.0f;
				const FVector Push = Frame.TransformVectorNoScale(FVector(500.0f, Side * 900.0f, 0.0f)) + FVector(0.0f, 0.0f, 520.0f);
				if (HitCharacter(Character, this, Push))
				{
					++Hits;
				}
			}
		}
		break;
	}
	default:
		break;
	}
}

// ---------------------------------------------------------------------------------------------------- The queries

float AChaosImpactSoloGimmick::GetSpeedScale(const AChaosImpactCharacter* Character)
{
	const UWorld* World = Character ? Character->GetWorld() : nullptr;
	float Scale = 1.0f;
	if (!World)
	{
		return Scale;
	}
	const FVector Feet = FeetOf(Character);
	for (TActorIterator<AChaosImpactSoloGimmick> It(World); It; ++It)
	{
		if (It->Kind == EKind::DeepSnow && It->IsInArea(Feet))
		{
			Scale = FMath::Min(Scale, It->SpeedScale);
		}
	}
	return Scale;
}

bool AChaosImpactSoloGimmick::IsSlipperyAt(const UWorld* World, const FVector& Feet)
{
	if (!World)
	{
		return false;
	}
	for (TActorIterator<AChaosImpactSoloGimmick> It(World); It; ++It)
	{
		if (It->Kind == EKind::Ice && It->IsInArea(Feet))
		{
			// Its points are firm ground in the ice (x, y and a radius): no sliding there.
			const FVector Local = It->GetActorTransform().InverseTransformPositionNoScale(Feet);
			const bool bFirm = It->Points.ContainsByPredicate([&Local](const FVector& Firm)
			{
				return FVector2D::Distance(FVector2D(Local.X, Local.Y), FVector2D(Firm.X, Firm.Y)) < Firm.Z;
			});
			if (!bFirm)
			{
				return true;
			}
		}
	}
	return false;
}

FVector AChaosImpactSoloGimmick::GetPushOffset(const UWorld* World, const AChaosImpactCharacter* Character, const float DeltaSeconds)
{
	FVector Offset = FVector::ZeroVector;
	if (!World || !Character || DeltaSeconds <= 0.0f)
	{
		return Offset;
	}
	const FVector Feet = FeetOf(Character);
	for (TActorIterator<AChaosImpactSoloGimmick> It(World); It; ++It)
	{
		const AChaosImpactSoloGimmick* Gimmick = *It;
		switch (Gimmick->Kind)
		{
		case EKind::Conveyor:
			if (IsGrounded(Character) && Gimmick->IsInArea(Feet))
			{
				Offset += Gimmick->GetActorForwardVector().GetSafeNormal2D() * Gimmick->Speed * DeltaSeconds;
			}
			break;
		case EKind::Turntable:
		{
			const FVector Centre = Gimmick->GetActorLocation();
			const FVector Delta = FVector(Feet.X - Centre.X, Feet.Y - Centre.Y, 0.0f);
			if (IsGrounded(Character) && Delta.Size2D() < Gimmick->Radius && FMath::Abs(Feet.Z - Centre.Z) < 120.0f)
			{
				Offset += Delta.RotateAngleAxis(Gimmick->Speed * DeltaSeconds, FVector::UpVector) - Delta;
			}
			break;
		}
		case EKind::CrossWind:
			if (Gimmick->WindEnvelope > 0.01f && Gimmick->IsInArea(Feet))
			{
				Offset += Gimmick->WindDirection() * Gimmick->Speed * Gimmick->WindEnvelope * DeltaSeconds;
			}
			break;
		default:
			break;
		}
	}
	return Offset;
}

void AChaosImpactSoloGimmick::GetDangerCircles(const UWorld* World, TArray<FVector>& Out)
{
	if (!World)
	{
		return;
	}
	for (TActorIterator<AChaosImpactSoloGimmick> It(World); It; ++It)
	{
		const AChaosImpactSoloGimmick* G = *It;
		if (G->StartedAt < 0.0)
		{
			continue;
		}
		const FTransform Frame = G->GetActorTransform();
		if (G->Kind == EKind::Geysers)
		{
			for (const int32 Vent : {G->Chosen, G->SecondChosen})
			{
				if (G->Points.IsValidIndex(Vent))
				{
					const FVector At = Frame.TransformPosition(G->Points[Vent]);
					Out.Add(FVector(At.X, At.Y, G->Radius + 90.0f));
				}
			}
		}
		else if (G->Kind == EKind::Lighthouse)
		{
			const FVector Along = FRotator(0.0f, G->GetActorRotation().Yaw + G->BeamYaw, 0.0f).Vector();
			for (float Reach = 300.0f; Reach < G->Extent.X; Reach += G->Radius * 1.4f)
			{
				for (const float Way : {-1.0f, 1.0f})
				{
					const FVector At = G->GetActorLocation() + Along * Reach * Way;
					Out.Add(FVector(At.X, At.Y, G->Radius + 70.0f));
				}
			}
		}
		else if (G->Kind == EKind::Trains && G->Points.IsValidIndex(G->Chosen))
		{
			for (float X = -G->Extent.X; X <= G->Extent.X; X += 300.0f)
			{
				const FVector At = Frame.TransformPosition(FVector(X, G->Points[G->Chosen].Y, 0.0f));
				Out.Add(FVector(At.X, At.Y, TrackHalf + 80.0f));
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------------- The looks

void AChaosImpactSoloGimmick::BuildConveyor()
{
	// A wide rubber belt flush with the floor, steel slats running along it, a painted frame, a roller at each end, and
	// arrows sliding along it the way it goes.
	const float L = Extent.X * 2.0f;
	const float W = Extent.Y * 2.0f;
	UMaterialInstanceDynamic* Rubber = Paint(this, MatSteel, FLinearColor(0.025f, 0.025f, 0.028f));
	UMaterialInstanceDynamic* Slat = Paint(this, MatSteel, FLinearColor(0.16f, 0.15f, 0.14f));
	UMaterialInstanceDynamic* Frame = Paint(this, MatGloss, Color);
	UMaterialInstanceDynamic* Black = Paint(this, MatGloss, FLinearColor(0.02f, 0.02f, 0.02f));
	Block(this, Root, Rubber, FVector(0.0f, 0.0f, 1.5f), FVector(L, W, 3.0f));
	const int32 Count = FMath::Max(FMath::CeilToInt(L / SlatPitch), 2);
	SlatPitch = L / Count;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		Moving.Add(Block(this, Root, Slat, FVector(-Extent.X + (Index + 0.5f) * SlatPitch, 0.0f, 3.5f), FVector(SlatPitch * 0.55f, W - 50.0f, 2.0f)));
	}
	for (const float Side : {-1.0f, 1.0f})
	{
		Block(this, Root, Frame, FVector(0.0f, Side * (Extent.Y + 14.0f), 5.0f), FVector(L + 40.0f, 28.0f, 10.0f));
		// Hazard stripes along the frame's outer edge.
		for (float X = -Extent.X + 60.0f; X < Extent.X - 40.0f; X += 160.0f)
		{
			Block(this, Root, Black, FVector(X, Side * (Extent.Y + 14.0f), 10.5f), FVector(60.0f, 30.0f, 1.0f), 35.0f);
		}
	}
	for (const float End : {-1.0f, 1.0f})
	{
		Part(this, Root, Cylinder(), Paint(this, MatSteel, FLinearColor(0.3f, 0.3f, 0.32f)), FVector(End * (Extent.X + 20.0f), 0.0f, 6.0f),
			FVector(0.3f, 0.3f, (W + 20.0f) / 100.0f), FRotator(0.0f, 0.0f, 90.0f));
	}
	if (UMaterialInstanceDynamic* Arrows = Warn(this, true, Color, L / FMath::Max(W * 0.5f, 1.0f)))
	{
		Arrows->SetScalarParameterValue(TEXT("Progress"), 1.0f);
		Arrows->SetScalarParameterValue(TEXT("Opacity"), 0.35f);
		Arrows->SetScalarParameterValue(TEXT("Flash"), 0.0f);
		Arrows->SetScalarParameterValue(TEXT("Intensity"), 0.9f);
		Arrows->SetScalarParameterValue(TEXT("Speed"), Speed / 260.0f);
		Decal(this, Root, Arrows, FVector(0.0f, 0.0f, 6.0f), FVector2D(L, W * 0.5f));
	}
	Lights.Add(Lamp(this, Root, FVector(0.0f, 0.0f, 260.0f), Color, 900.0f, FMath::Max(L, W) * 0.7f));
}

void AChaosImpactSoloGimmick::BuildTurntable()
{
	// A great round floor of polished marble, an inlaid star turning with it, a ring of lights round its edge.
	USceneComponent* Turning = NewObject<USceneComponent>(this);
	Turning->SetupAttachment(Root);
	Turning->RegisterComponent();
	Carriers.Add(Turning);
	UMaterialInstanceDynamic* Marble = Paint(this, MatGloss, FLinearColor(0.55f, 0.6f, 0.82f));
	UMaterialInstanceDynamic* Inlay = Paint(this, MatGloss, FLinearColor(0.12f, 0.16f, 0.42f));
	UMaterialInstanceDynamic* Gold = Paint(this, MatSteel, FLinearColor(1.0f, 0.75f, 0.3f));
	UMaterialInstanceDynamic* Glint = Glow(this, Color, 6.0f);
	Part(this, Turning, Cylinder(), Marble, FVector(0.0f, 0.0f, 1.5f), FVector(Radius / 50.0f, Radius / 50.0f, 0.03f));
	Part(this, Turning, Cylinder(), Inlay, FVector(0.0f, 0.0f, 3.2f), FVector(Radius * 0.82f / 50.0f, Radius * 0.82f / 50.0f, 0.004f));
	Part(this, Turning, Cylinder(), Marble, FVector(0.0f, 0.0f, 3.6f), FVector(Radius * 0.74f / 50.0f, Radius * 0.74f / 50.0f, 0.004f));
	for (int32 Point = 0; Point < 8; ++Point)
	{
		const float Yaw = Point * 45.0f;
		const FVector Out = FRotator(0.0f, Yaw, 0.0f).Vector();
		Part(this, Turning, Cube(), Point % 2 ? Inlay : Gold, Out * Radius * 0.36f + FVector(0.0f, 0.0f, 4.5f),
			FVector(Radius * 0.72f / 100.0f, Radius * (Point % 2 ? 0.07f : 0.11f) / 100.0f, 0.01f), FRotator(0.0f, Yaw, 0.0f));
	}
	Part(this, Turning, Cylinder(), Gold, FVector(0.0f, 0.0f, 5.0f), FVector(Radius * 0.12f / 50.0f, Radius * 0.12f / 50.0f, 0.01f));
	for (int32 Bulb = 0; Bulb < 24; ++Bulb)
	{
		const FVector Out = FRotator(0.0f, Bulb * 15.0f, 0.0f).Vector();
		Part(this, Turning, Sphere(), Glint, Out * (Radius - 30.0f) + FVector(0.0f, 0.0f, 4.0f), FVector(0.16f, 0.16f, 0.06f));
	}
	Part(this, Root, Cylinder(), Gold, FVector(0.0f, 0.0f, 1.0f), FVector((Radius + 30.0f) / 50.0f, (Radius + 30.0f) / 50.0f, 0.02f));
}

void AChaosImpactSoloGimmick::BuildWind()
{
	// Lanes across the area the wind's way (hidden until a gust comes), and streaks to fly with it.
	const int32 Lanes = FMath::Max(FMath::RoundToInt(Extent.X * 2.0f / 900.0f), 2);
	for (int32 Index = 0; Index < Lanes; ++Index)
	{
		const float X = -Extent.X + (Index + 0.5f) * (Extent.X * 2.0f / Lanes);
		UMaterialInstanceDynamic* Look = Warn(this, true, FLinearColor(0.6f, 0.85f, 1.0f), Extent.Y * 2.0f / 560.0f);
		UStaticMeshComponent* Lane = Decal(this, Root, Look, FVector(X, 0.0f, 4.0f), FVector2D(Extent.Y * 2.0f, 560.0f), 90.0f);
		Lane->SetVisibility(false);
		Areas.Add(Lane);
		AreaLooks.Add(Look);
	}
	UMaterialInstanceDynamic* Streak = Glow(this, FLinearColor(0.85f, 0.94f, 1.0f), 3.0f);
	for (int32 Index = 0; Index < 28; ++Index)
	{
		UStaticMeshComponent* Line = Block(this, Root, Streak, FVector::ZeroVector, FVector(420.0f, 5.0f, 5.0f));
		Line->SetCastShadow(false);
		Line->SetVisibility(false);
		Moving.Add(Line);
	}
}

void AChaosImpactSoloGimmick::BuildGeysers()
{
	// Each: a ring of dark volcanic stones round a pool of steaming water, a little steam always, its danger area, and
	// the plume it throws up.
	UMaterialInstanceDynamic* Rock = Paint(this, MatSteel, FLinearColor(0.12f, 0.1f, 0.09f));
	// (Sulphur yellow and pale stones: not to be taken for a bath's blue pool.)
	UMaterialInstanceDynamic* Water = Glow(this, FLinearColor(0.95f, 0.72f, 0.3f), 0.9f);
	Rock = Paint(this, MatSteel, FLinearColor(0.5f, 0.46f, 0.4f));
	if (Rock)
	{
		// Rough volcanic stone, not polished.
		Rock->SetScalarParameterValue(TEXT("Roughness"), 0.95f);
		Rock->SetScalarParameterValue(TEXT("Metallic"), 0.0f);
	}
	UMaterialInstanceDynamic* Wisp = MistPaint(this, FLinearColor(1.0f, 1.0f, 1.0f), 0.28f, FVector(0.0f, 0.0f, 30.0f));
	for (int32 Index = 0; Index < Points.Num(); ++Index)
	{
		const FVector At = Points[Index];
		Part(this, Root, Cylinder(), Water, At + FVector(0.0f, 0.0f, 2.0f), FVector(Radius * 0.85f / 50.0f, Radius * 0.85f / 50.0f, 0.02f));
		for (int32 Stone = 0; Stone < 12; ++Stone)
		{
			const float Yaw = Stone * 30.0f + Hash(Index, Stone) * 12.0f;
			const FVector Out = FRotator(0.0f, Yaw, 0.0f).Vector();
			const float Size = 0.5f + 0.35f * Hash(Index, Stone, 3);
			Part(this, Root, Sphere(), Rock, At + Out * Radius * 0.92f + FVector(0.0f, 0.0f, 4.0f), FVector(Size * 1.4f, Size * 1.1f, Size * 0.32f),
				FRotator(0.0f, Yaw, 0.0f), false);
		}
		Part(this, Root, Cylinder(), Wisp, At + FVector(0.0f, 0.0f, 90.0f), FVector(Radius * 0.6f / 50.0f, Radius * 0.6f / 50.0f, 1.8f))->SetCastShadow(false);
		UMaterialInstanceDynamic* Look = Warn(this);
		UStaticMeshComponent* Area = Decal(this, Root, Look, At + FVector(0.0f, 0.0f, 5.0f), FVector2D(Radius * 2.0f + 90.0f, Radius * 2.0f + 90.0f));
		Area->SetVisibility(false);
		Areas.Add(Area);
		AreaLooks.Add(Look);
		UMaterialInstanceDynamic* Steam = MistPaint(this, FLinearColor(1.0f, 0.98f, 0.95f), 0.0f, FVector(0.0f, 0.0f, 260.0f));
		UStaticMeshComponent* Plume = Part(this, Root, Cylinder(), Steam, At, FVector(1.0f));
		Plume->SetCastShadow(false);
		Plume->SetVisibility(false);
		Plumes.Add(Plume);
		PlumeLooks.Add(Steam);
		Lights.Add(Lamp(this, Root, At + FVector(0.0f, 0.0f, 120.0f), FLinearColor(1.0f, 0.75f, 0.5f), 0.0f, Radius * 4.0f));
	}
}

void AChaosImpactSoloGimmick::BuildLighthouse()
{
	// The lamp at the top of the tower (the tower is the stage's): a brass housing turning round a great lens; under it,
	// on the floor, the two lines of the beam (danger areas) and the strips that blaze when it flashes.
	LampHead = NewObject<USceneComponent>(this);
	LampHead->SetupAttachment(Root);
	LampHead->SetRelativeLocation(FVector(0.0f, 0.0f, LampHeight));
	LampHead->RegisterComponent();
	UMaterialInstanceDynamic* Brass = Paint(this, MatSteel, FLinearColor(0.75f, 0.52f, 0.22f));
	UMaterialInstanceDynamic* Lens = Glow(this, Color, 10.0f);
	BeamLook = Glow(this, Color, 0.0f);
	Part(this, LampHead, Cylinder(), Lens, FVector::ZeroVector, FVector(1.6f, 1.6f, 1.5f));
	for (const float Way : {-1.0f, 1.0f})
	{
		// The lens's two faces, and a shaft of light from each down to the far end of its line.
		Part(this, LampHead, Cylinder(), Brass, FVector(Way * 70.0f, 0.0f, 0.0f), FVector(1.3f, 1.3f, 0.2f), FRotator(90.0f, 0.0f, 0.0f));
		const FVector Far(Way * Extent.X, 0.0f, -LampHeight);
		const FVector Mid = Far * 0.5f;
		const float Length = static_cast<float>(Far.Size());
		UStaticMeshComponent* Shaft = Part(this, LampHead, Cylinder(), BeamLook, Mid, FVector(Radius * 0.9f / 50.0f, Radius * 0.3f / 50.0f, Length / 100.0f),
			FRotationMatrix::MakeFromZX(Far.GetSafeNormal(), FVector::UpVector).Rotator());
		Shaft->SetCastShadow(false);
		Shaft->SetVisibility(false);
		Plumes.Add(Shaft);
	}
	Part(this, LampHead, Cone(), Brass, FVector(0.0f, 0.0f, 110.0f), FVector(2.2f, 2.2f, 0.8f));
	Lights.Add(Lamp(this, LampHead, FVector::ZeroVector, Color, 6000.0f, 2800.0f));
	USceneComponent* Lines = NewObject<USceneComponent>(this);
	Lines->SetupAttachment(Root);
	Lines->RegisterComponent();
	Carriers.Add(Lines);
	UMaterialInstanceDynamic* Blaze = Glow(this, Color, 0.0f);
	PlumeLooks.Add(Blaze);
	for (const float Way : {-1.0f, 1.0f})
	{
		const float Inner = 250.0f;
		const float Length = Extent.X - Inner;
		UMaterialInstanceDynamic* Look = Warn(this);
		UStaticMeshComponent* Area = Decal(this, Lines, Look, FVector(Way * (Inner + Length * 0.5f), 0.0f, 5.0f), FVector2D(Length, Radius * 2.0f + 60.0f));
		Area->SetVisibility(false);
		Areas.Add(Area);
		AreaLooks.Add(Look);
		UStaticMeshComponent* Strip = Block(this, Lines, Blaze, FVector(Way * (Inner + Length * 0.5f), 0.0f, 3.0f), FVector(Length, Radius * 1.6f, 2.0f));
		Strip->SetCastShadow(false);
		Strip->SetVisibility(false);
		Moving.Add(Strip);
	}
}

void AChaosImpactSoloGimmick::BuildTrains()
{
	// Per track: its danger area, a signal at each end (green, red while a train comes), and a train waiting in the
	// tunnel: four cars in the livery, lit windows, headlights.
	SignalRed = Glow(this, FLinearColor(1.0f, 0.05f, 0.03f), 30.0f);
	SignalGreen = Glow(this, FLinearColor(0.1f, 1.0f, 0.35f), 8.0f);
	UMaterialInstanceDynamic* Post = Paint(this, MatSteel, FLinearColor(0.05f, 0.05f, 0.055f));
	UMaterialInstanceDynamic* Body = Paint(this, MatGloss, FLinearColor(0.75f, 0.76f, 0.78f));
	UMaterialInstanceDynamic* Livery = Paint(this, MatGloss, Color);
	UMaterialInstanceDynamic* Under = Paint(this, MatSteel, FLinearColor(0.04f, 0.04f, 0.045f));
	UMaterialInstanceDynamic* Roof = Paint(this, MatGloss, FLinearColor(0.6f, 0.62f, 0.65f));
	UMaterialInstanceDynamic* Window = Glow(this, FLinearColor(1.0f, 0.88f, 0.62f), 5.0f);
	UMaterialInstanceDynamic* Head = Glow(this, FLinearColor(1.0f, 0.98f, 0.9f), 40.0f);
	for (int32 Track = 0; Track < Points.Num(); ++Track)
	{
		const float Y = Points[Track].Y;
		UMaterialInstanceDynamic* Look = Warn(this);
		UStaticMeshComponent* Area = Decal(this, Root, Look, FVector(0.0f, Y, 6.0f), FVector2D(Extent.X * 2.0f, TrackHalf * 2.0f + 40.0f));
		Area->SetVisibility(false);
		Areas.Add(Area);
		AreaLooks.Add(Look);
		for (const float End : {-1.0f, 1.0f})
		{
			const FVector Foot(End * (Extent.X - 150.0f), Y + TrackHalf + 70.0f, 0.0f);
			Column(this, Root, Post, Foot, 9.0f, 260.0f);
			Block(this, Root, Post, Foot + FVector(0.0f, 0.0f, 300.0f), FVector(34.0f, 34.0f, 90.0f));
			UStaticMeshComponent* Red = Part(this, Root, Sphere(), SignalRed, Foot + FVector(-End * 18.0f, 0.0f, 320.0f), FVector(0.2f));
			UStaticMeshComponent* Green = Part(this, Root, Sphere(), SignalGreen, Foot + FVector(-End * 18.0f, 0.0f, 285.0f), FVector(0.2f));
			Red->SetVisibility(false);
			Signals.Add(Red);
			Signals.Add(Green);
		}
		USceneComponent* Train = NewObject<USceneComponent>(this);
		Train->SetupAttachment(Root);
		Train->SetRelativeLocation(FVector(-Extent.X - TrainLength - TrainLead * 3.0f, Y, 0.0f));
		Train->RegisterComponent();
		Carriers.Add(Train);
		// Each car on its own root (its middle at the root), so the part of it still in a tunnel can be cut off at the
		// tunnel's mouth (UpdateLook): a train is only ever seen between the station's two ends.
		for (int32 Car = 0; Car < TrainCars; ++Car)
		{
			USceneComponent* CarRoot = NewObject<USceneComponent>(this);
			CarRoot->SetupAttachment(Train);
			CarRoot->SetRelativeLocation(FVector(-(Car * (CarLength + CarGap) + CarLength * 0.5f), 0.0f, 0.0f));
			CarRoot->RegisterComponent();
			CarRoots.Add(CarRoot);
			Block(this, CarRoot, Under, FVector(0.0f, 0.0f, 55.0f), FVector(CarLength - 120.0f, TrackHalf * 1.6f, 70.0f));
			Block(this, CarRoot, Body, FVector(0.0f, 0.0f, 225.0f), FVector(CarLength, TrackHalf * 2.0f - 20.0f, 270.0f));
			Block(this, CarRoot, Livery, FVector(0.0f, 0.0f, 150.0f), FVector(CarLength + 2.0f, TrackHalf * 2.0f - 16.0f, 36.0f));
			Block(this, CarRoot, Window, FVector(0.0f, 0.0f, 260.0f), FVector(CarLength - 160.0f, TrackHalf * 2.0f - 14.0f, 70.0f));
			// The roof (what the camera sees from above): silver, the line's colour down its middle, vents.
			Block(this, CarRoot, Roof, FVector(0.0f, 0.0f, 372.0f), FVector(CarLength - 40.0f, TrackHalf * 1.8f, 24.0f));
			Block(this, CarRoot, Livery, FVector(0.0f, 0.0f, 386.0f), FVector(CarLength - 120.0f, 50.0f, 4.0f));
			for (const float Vent : {-0.3f, 0.3f})
			{
				Block(this, CarRoot, Under, FVector(CarLength * Vent, 70.0f, 392.0f), FVector(240.0f, 60.0f, 16.0f));
			}
			if (Car == 0)
			{
				// The front: its face in the livery, the headlights, their light.
				Block(this, CarRoot, Livery, FVector(CarLength * 0.5f - 20.0f, 0.0f, 225.0f), FVector(40.0f, TrackHalf * 2.0f - 20.0f, 270.0f));
				for (const float Side : {-1.0f, 1.0f})
				{
					Part(this, CarRoot, Sphere(), Head, FVector(CarLength * 0.5f + 4.0f, Side * 100.0f, 130.0f), FVector(0.3f, 0.3f, 0.2f));
				}
				Lamp(this, CarRoot, FVector(CarLength * 0.5f + 200.0f, 0.0f, 160.0f), FLinearColor(1.0f, 0.95f, 0.85f), 4000.0f, 1600.0f);
			}
		}
		Train->SetVisibility(false, true);
	}
}

void AChaosImpactSoloGimmick::UpdateLook(const float DeltaSeconds)
{
	const float Time = static_cast<float>(Clock);
	const float Cycle = GetCycle();
	const float Warn = Cycle > 0.0f && Cycle < 1.0f ? Cycle : 0.0f;
	const float Active = Cycle >= 1.0f ? Cycle - 1.0f : -1.0f;
	switch (Kind)
	{
	case EKind::Conveyor:
	{
		SlatSlide = FMath::Fmod(SlatSlide + Speed * DeltaSeconds, SlatPitch);
		for (int32 Index = 0; Index < Moving.Num(); ++Index)
		{
			if (UStaticMeshComponent* Slat = Moving[Index])
			{
				float X = -Extent.X + FMath::Fmod(Index * SlatPitch + SlatSlide, Extent.X * 2.0f) + SlatPitch * 0.5f;
				X = X > Extent.X ? X - Extent.X * 2.0f : X;
				Slat->SetRelativeLocation(FVector(X, 0.0f, 3.5f));
			}
		}
		break;
	}
	case EKind::Turntable:
		TurnAngle = FMath::Fmod(TurnAngle + Speed * DeltaSeconds, 360.0f);
		if (Carriers.Num() && Carriers[0])
		{
			Carriers[0]->SetRelativeRotation(FRotator(0.0f, TurnAngle, 0.0f));
		}
		break;
	case EKind::CrossWind:
	{
		// The lanes fill from the upwind side while it comes, the arrows race while it blows.
		for (int32 Index = 0; Index < Areas.Num(); ++Index)
		{
			UStaticMeshComponent* Lane = Areas[Index];
			UMaterialInstanceDynamic* Look = AreaLooks.IsValidIndex(Index) ? AreaLooks[Index].Get() : nullptr;
			const bool bShown = Warn > 0.0f || Active >= 0.0f;
			if (!Lane)
			{
				continue;
			}
			Lane->SetVisibility(bShown);
			Lane->SetRelativeRotation(FRotator(0.0f, WindSign > 0.0f ? 90.0f : -90.0f, 0.0f));
			if (Look && bShown)
			{
				const float Blink = 0.5f + 0.5f * FMath::Sin(Time * FMath::Lerp(5.0f, 16.0f, Warn * Warn));
				Look->SetScalarParameterValue(TEXT("Progress"), Active >= 0.0f ? 1.0f : Warn);
				Look->SetScalarParameterValue(TEXT("Flash"), Active >= 0.0f ? FMath::Max(0.0f, 1.0f - Active * 6.0f) * 0.8f : 0.1f * Blink * Warn);
				Look->SetScalarParameterValue(TEXT("Opacity"), Active >= 0.0f ? 0.8f * WindEnvelope + 0.05f : FMath::Clamp(Warn * 6.0f, 0.0f, 1.0f));
				Look->SetScalarParameterValue(TEXT("Speed"), Active >= 0.0f ? 3.2f : 1.0f);
				Look->SetScalarParameterValue(TEXT("Intensity"), 1.3f + 0.3f * Blink * Warn);
			}
		}
		const FVector Dir = FVector(0.0f, WindSign, 0.0f);
		for (int32 Index = 0; Index < Moving.Num(); ++Index)
		{
			UStaticMeshComponent* Line = Moving[Index];
			if (!Line)
			{
				continue;
			}
			const bool bShown = WindEnvelope > 0.05f;
			Line->SetVisibility(bShown);
			if (bShown)
			{
				const float Along = FMath::Fmod(Time * 2400.0f + Hash(Index, 7) * 9000.0f, Extent.Y * 2.0f + 900.0f) - Extent.Y - 450.0f;
				const float X = (Hash(Index, 1) * 2.0f - 1.0f) * Extent.X;
				const float Z = 60.0f + Hash(Index, 2) * 320.0f;
				Line->SetRelativeLocationAndRotation(FVector(X, Along * WindSign, Z), FRotator(0.0f, 90.0f, 0.0f));
				Line->SetRelativeScale3D(FVector(4.2f * WindEnvelope + 0.2f, 0.05f, 0.05f));
			}
		}
		break;
	}
	case EKind::Geysers:
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			const bool bThis = Index == Chosen || Index == SecondChosen;
			ShowWarning(Areas.IsValidIndex(Index) ? Areas[Index].Get() : nullptr, AreaLooks.IsValidIndex(Index) ? AreaLooks[Index].Get() : nullptr,
				bThis ? Warn : 0.0f, bThis && Active >= 0.0f ? Active : -1.0f, Time);
			UStaticMeshComponent* Plume = Plumes.IsValidIndex(Index) ? Plumes[Index].Get() : nullptr;
			const float Seconds = Active * ActiveSeconds;
			// Rises fast, hangs, sinks back; a little bubbling swell as the warning nears its end.
			const float Rise = bThis && Active >= 0.0f ? ChaosImpactEase::Out(FMath::Clamp(Seconds / 0.22f, 0.0f, 1.0f))
				* (1.0f - ChaosImpactEase::InOut(FMath::Clamp((Seconds - (ActiveSeconds - 0.6f)) / 0.6f, 0.0f, 1.0f))) : 0.0f;
			const float Swell = bThis && Warn > 0.6f ? (Warn - 0.6f) / 0.4f * 0.12f : 0.0f;
			const float Height = FMath::Max(Rise * 1500.0f, Swell * 1500.0f);
			if (Plume)
			{
				Plume->SetVisibility(Height > 5.0f);
				const FVector At = Points[Index];
				const float Wide = Radius * (0.75f + 0.12f * FMath::Sin(Time * 9.0f + Index)) / 50.0f;
				Plume->SetRelativeLocation(At + FVector(0.0f, 0.0f, Height * 0.5f));
				Plume->SetRelativeScale3D(FVector(Wide, Wide, FMath::Max(Height, 1.0f) / 100.0f));
			}
			if (UMaterialInstanceDynamic* Steam = PlumeLooks.IsValidIndex(Index) ? PlumeLooks[Index].Get() : nullptr)
			{
				Steam->SetScalarParameterValue(TEXT("Opacity"), 0.75f * FMath::Max(Rise, Swell * 4.0f));
			}
			if (UPointLightComponent* Light = Lights.IsValidIndex(Index) ? Lights[Index].Get() : nullptr)
			{
				Light->SetIntensity(5000.0f * FMath::Max(Rise, Warn * 0.15f));
			}
		}
		break;
	case EKind::Lighthouse:
	{
		// The lamp turns to its line while it warns (and drifts round slowly between), blazes as it flashes.
		const float Target = Warn > 0.0f || Active >= 0.0f ? BeamYaw : LampYaw + 12.0f * DeltaSeconds;
		LampYaw = Warn > 0.0f ? FMath::FInterpTo(LampYaw, LampYaw + FMath::FindDeltaAngleDegrees(LampYaw, Target), DeltaSeconds, 5.0f)
			: Active >= 0.0f ? BeamYaw : Target;
		if (LampHead)
		{
			LampHead->SetRelativeRotation(FRotator(0.0f, LampYaw, 0.0f));
		}
		if (Carriers.Num() && Carriers[0])
		{
			Carriers[0]->SetRelativeRotation(FRotator(0.0f, BeamYaw, 0.0f));
		}
		const float Flash = Active >= 0.0f ? FMath::Clamp(1.0f - Active * ActiveSeconds / 0.7f, 0.0f, 1.0f) : 0.0f;
		for (int32 Index = 0; Index < Areas.Num(); ++Index)
		{
			ShowWarning(Areas[Index], AreaLooks.IsValidIndex(Index) ? AreaLooks[Index].Get() : nullptr, Warn, Active >= 0.0f ? Active : -1.0f, Time);
		}
		for (UStaticMeshComponent* Strip : Moving)
		{
			if (Strip)
			{
				Strip->SetVisibility(Flash > 0.01f);
			}
		}
		for (UStaticMeshComponent* Shaft : Plumes)
		{
			if (Shaft)
			{
				Shaft->SetVisibility(Flash > 0.01f || Warn > 0.5f);
			}
		}
		if (BeamLook)
		{
			BeamLook->SetScalarParameterValue(TEXT("Intensity"), Flash > 0.0f ? 30.0f * Flash : Warn > 0.5f ? 1.2f * (Warn - 0.5f) * 2.0f : 0.0f);
		}
		if (PlumeLooks.Num() && PlumeLooks[0])
		{
			PlumeLooks[0]->SetScalarParameterValue(TEXT("Intensity"), 40.0f * Flash);
		}
		if (Lights.Num() && Lights[0])
		{
			Lights[0]->SetIntensity(3000.0f + 60000.0f * Flash);
		}
		break;
	}
	case EKind::Trains:
		for (int32 Track = 0; Track < Points.Num(); ++Track)
		{
			const bool bThis = Track == Chosen;
			// The track's area warns while the train comes and stays lit (no flash) while it goes by.
			ShowWarning(Areas.IsValidIndex(Track) ? Areas[Track].Get() : nullptr, AreaLooks.IsValidIndex(Track) ? AreaLooks[Track].Get() : nullptr,
				bThis && Warn > 0.0f ? Warn : bThis && Active >= 0.0f && Active < 0.9f ? 0.999f : 0.0f, -1.0f, Time);
			const bool bRed = bThis && (Warn > 0.0f || Active >= 0.0f) && FMath::Frac(Time * 2.5f) < 0.6f;
			for (int32 End = 0; End < 2; ++End)
			{
				const int32 Red = Track * 4 + End * 2;
				if (Signals.IsValidIndex(Red + 1))
				{
					Signals[Red]->SetVisibility(bRed);
					Signals[Red + 1]->SetVisibility(!(bThis && (Warn > 0.0f || Active >= 0.0f)));
				}
			}
			if (USceneComponent* Train = Carriers.IsValidIndex(Track) ? Carriers[Track].Get() : nullptr)
			{
				const bool bRunning = bThis && Active >= 0.0f && Active < 1.0f;
				Train->SetVisibility(bRunning, true);
				if (bRunning)
				{
					const float Front = FMath::Lerp(-Extent.X - TrainLead, Extent.X + TrainLength + TrainLead, Active);
					Train->SetRelativeLocation(FVector(Front, Points[Track].Y, 0.0f));
					// Each car cut to the station (from one tunnel's mouth to the other's): what is still inside a tunnel
					// is not seen.
					for (int32 Car = 0; Car < TrainCars; ++Car)
					{
						USceneComponent* CarRoot = CarRoots.IsValidIndex(Track * TrainCars + Car) ? CarRoots[Track * TrainCars + Car].Get() : nullptr;
						if (!CarRoot)
						{
							continue;
						}
						const float Middle = -(Car * (CarLength + CarGap) + CarLength * 0.5f);
						const float From = FMath::Max(Front + Middle - CarLength * 0.5f, -Extent.X);
						const float To = FMath::Min(Front + Middle + CarLength * 0.5f, Extent.X);
						const bool bSeen = To - From > 1.0f;
						CarRoot->SetVisibility(bSeen, true);
						if (bSeen)
						{
							CarRoot->SetRelativeLocationAndRotation(FVector((From + To) * 0.5f - Front, 0.0f, 0.0f), FRotator::ZeroRotator);
							CarRoot->SetRelativeScale3D(FVector((To - From) / CarLength, 1.0f, 1.0f));
						}
					}
				}
			}
		}
		break;
	default:
		break;
	}
}

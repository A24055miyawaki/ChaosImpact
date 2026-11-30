#include "ChaosImpactSoloLavaCrossing.h"
#include "ChaosImpactSoloStages.h"

#include "ChaosImpact.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactHazardZone.h"
#include "ChaosImpactSfx.h"
#include "ChaosImpactSoloKit.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	using namespace ChaosImpactSoloKit;
	constexpr float LavaLevel = -25.0f;
	/** Feet under this (stage frame): in the lava. */
	constexpr float SinkHeight = -120.0f;
}

const TArray<FVector>& AChaosImpactSoloLavaCrossing::GetIslands()
{
	// (x, y, radius): the start, four little islands between (wider gaps since 2026-11-22: two crusts or more each), the
	// far shore with the flag.
	static const TArray<FVector> Islands = {
		{0.0f, 0.0f, 700.0f},
		{2000.0f, 350.0f, 330.0f},
		{3700.0f, -400.0f, 310.0f},
		{5400.0f, 350.0f, 300.0f},
		{7100.0f, -250.0f, 300.0f},
		{8900.0f, 0.0f, 650.0f},
	};
	return Islands;
}

AChaosImpactSoloLavaCrossing::AChaosImpactSoloLavaCrossing()
{
	GameBall = EChaosImpactBallType::Ice;
	Start = FVector(-250.0f, 0.0f, 0.0f);
	StartYaw = 0.0f;
	Total = GetIslands().Num() - 1;
	CameraScale = 1.8f;
}

FString AChaosImpactSoloLavaCrossing::GetGoalLine() const
{
	return TEXT("アイスで溶岩を固めて 向こう岸へ");
}

FString AChaosImpactSoloLavaCrossing::GetSubLine() const
{
	return Reached + 1 < GetIslands().Num() - 1 ? FString::Printf(TEXT("次は島 %d"), Reached + 1) : TEXT("次は 向こう岸");
}

bool AChaosImpactSoloLavaCrossing::GetNextMarker(FVector& Out) const
{
	const TArray<FVector>& Islands = GetIslands();
	if (!Islands.IsValidIndex(Reached + 1))
	{
		return false;
	}
	Out = World(FVector(Islands[Reached + 1].X, Islands[Reached + 1].Y, 260.0f));
	return true;
}

void AChaosImpactSoloLavaCrossing::Build()
{
	BuildLake();
	BuildIslands();
}

void AChaosImpactSoloLavaCrossing::BuildLake()
{
	// The lava: glowing, a little below the islands' tops. It stops balls (an ice ball lands on it) but not people.
	UMaterialInstanceDynamic* Lava = Glow(this, FLinearColor(1.0f, 0.16f, 0.02f), 2.2f);
	UMaterialInstanceDynamic* Crust = Paint(this, MatLit, FLinearColor(0.18f, 0.05f, 0.02f));
	if (UStaticMeshComponent* Sea = Block(this, Root, Lava, FVector(3300.0f, 0.0f, LavaLevel - 10.0f), FVector(16000.0f, 9000.0f, 20.0f)))
	{
		Sea->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Sea->SetCollisionObjectType(ECC_WorldStatic);
		Sea->SetCollisionResponseToAllChannels(ECR_Block);
		Sea->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		Sea->SetCastShadow(false);
	}
	// Dark cooled crusts drifting on it (look only), and the floor under it all (where a fall is caught).
	for (int32 Index = 0; Index < 60; ++Index)
	{
		const FVector At(-2000.0f + Hash(Index, 1) * 11000.0f, -3800.0f + Hash(Index, 2) * 7600.0f, LavaLevel + 1.0f);
		Part(this, Root, Cylinder(), Crust, At, FVector(1.0f + 3.0f * Hash(Index, 3), 0.8f + 2.0f * Hash(Index, 4), 0.02f), FRotator(0.0f, Hash(Index, 5) * 180.0f, 0.0f));
	}
	if (UStaticMeshComponent* Catch = Block(this, Root, nullptr, FVector(3300.0f, 0.0f, -420.0f), FVector(16000.0f, 9000.0f, 40.0f), 0.0f, true))
	{
		Catch->SetHiddenInGame(true);
	}
	for (int32 Index = 0; Index < 8; ++Index)
	{
		Lamp(this, Root, FVector(-1000.0f + Index * 1200.0f, (Index % 2 ? -1.0f : 1.0f) * 900.0f, 120.0f), FLinearColor(1.0f, 0.4f, 0.1f), 2500.0f, 2200.0f);
	}
	// The crusts the ice makes (a pool of them, used in turn).
	UMaterialInstanceDynamic* IceTop = Paint(this, MatGloss, FLinearColor(0.62f, 0.85f, 1.0f));
	CrustLife = ChaosImpactSolo::ByDifficulty(7.0f, CrustSeconds, 4.2f, 3.6f);
	CrustSize = ChaosImpactSolo::ByDifficulty(340.0f, CrustRadius, 270.0f, 250.0f);
	for (int32 Index = 0; Index < CrustPool; ++Index)
	{
		FCrust& C = Crusts.AddDefaulted_GetRef();
		C.Floor = Part(this, Root, Cylinder(), IceTop, FVector(0.0f, 0.0f, -5000.0f), FVector(CrustSize / 50.0f, CrustSize / 50.0f, 0.3f),
			FRotator::ZeroRotator, true);
		C.RimLook = Glow(this, FLinearColor(0.5f, 0.85f, 1.0f), 4.0f);
		Keep.Add(C.RimLook);
		C.Rim = Part(this, Root, Cylinder(), C.RimLook, FVector(0.0f, 0.0f, -5000.0f), FVector((CrustSize + 18.0f) / 50.0f, (CrustSize + 18.0f) / 50.0f, 0.25f));
		C.Floor->SetVisibility(false);
		C.Rim->SetVisibility(false);
		C.Floor->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void AChaosImpactSoloLavaCrossing::BuildIslands()
{
	UMaterialInstanceDynamic* Basalt = Paint(this, MatSteel, FLinearColor(0.05f, 0.05f, 0.06f));
	if (Basalt)
	{
		// Rough black basalt, not polished.
		Basalt->SetScalarParameterValue(TEXT("Roughness"), 0.95f);
		Basalt->SetScalarParameterValue(TEXT("Metallic"), 0.0f);
	}
	UMaterialInstanceDynamic* Top = Paint(this, MatLit, FLinearColor(0.07f, 0.065f, 0.07f));
	UMaterialInstanceDynamic* Vein = Glow(this, FLinearColor(1.0f, 0.25f, 0.04f), 2.0f);
	UMaterialInstanceDynamic* Pole = Paint(this, MatSteel, FLinearColor(0.7f, 0.7f, 0.72f));
	UMaterialInstanceDynamic* Cloth = Paint(this, MatGloss, FLinearColor(0.1f, 0.5f, 1.0f));
	UMaterialInstanceDynamic* Mark = Glow(this, FLinearColor(1.0f, 0.85f, 0.4f), 3.0f);
	const TArray<FVector>& Islands = GetIslands();
	for (int32 Index = 0; Index < Islands.Num(); ++Index)
	{
		const FVector I = Islands[Index];
		Part(this, Root, Cylinder(), Basalt, FVector(I.X, I.Y, -200.0f), FVector(I.Z / 50.0f, I.Z / 50.0f, 4.0f), FRotator::ZeroRotator, true);
		Part(this, Root, Cylinder(), Top, FVector(I.X, I.Y, 0.5f), FVector((I.Z - 20.0f) / 50.0f, (I.Z - 20.0f) / 50.0f, 0.01f));
		for (int32 Rock = 0; Rock < 10; ++Rock)
		{
			const FVector Out = FRotator(0.0f, Rock * 36.0f + Hash(Index, Rock) * 20.0f, 0.0f).Vector();
			Part(this, Root, Sphere(), Basalt, FVector(I.X, I.Y, 10.0f) + Out * (I.Z - 30.0f), FVector(1.4f, 1.0f, 0.7f) * (0.8f + 0.6f * Hash(Rock, Index)),
				FRotator(0.0f, Rock * 36.0f, 0.0f));
		}
		for (int32 Crack = 0; Crack < 4; ++Crack)
		{
			Block(this, Root, Vein, FVector(I.X + (Hash(Index, Crack, 1) - 0.5f) * I.Z, I.Y + (Hash(Index, Crack, 2) - 0.5f) * I.Z, 1.2f),
				FVector(I.Z * 0.5f, 8.0f, 1.0f), Hash(Index, Crack, 3) * 180.0f);
		}
		// The way-mark on each island (a ring of light where the next one is to be reached).
		if (Index > 0)
		{
			Part(this, Root, Cylinder(), Mark, FVector(I.X, I.Y, 1.5f), FVector(1.6f, 1.6f, 0.01f));
		}
	}
	// The far shore's flag.
	const FVector Last = Islands.Last();
	Column(this, Root, Pole, FVector(Last.X + 150.0f, Last.Y, 0.0f), 8.0f, 520.0f);
	Flag = Block(this, Root, Cloth, FVector(Last.X + 150.0f, Last.Y + 90.0f, 460.0f), FVector(6.0f, 170.0f, 110.0f));
	Lamp(this, Root, FVector(Last.X, Last.Y, 400.0f), FLinearColor(0.6f, 0.85f, 1.0f), 4000.0f, 1500.0f);
}

int32 AChaosImpactSoloLavaCrossing::GetCrustCount() const
{
	int32 Count = 0;
	for (const FCrust& C : Crusts)
	{
		Count += C.FrozenAt >= 0.0 ? 1 : 0;
	}
	return Count;
}

int32 AChaosImpactSoloLavaCrossing::IslandUnder(const FVector& LocalFeet, const float Margin) const
{
	const TArray<FVector>& Islands = GetIslands();
	for (int32 Index = 0; Index < Islands.Num(); ++Index)
	{
		if (FVector2D::Distance(FVector2D(LocalFeet), FVector2D(Islands[Index].X, Islands[Index].Y)) < Islands[Index].Z + Margin)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

void AChaosImpactSoloLavaCrossing::Freeze(const FVector2D& At)
{
	// On an island (or mostly over one): no crust needed there.
	if (IslandUnder(FVector(At, 0.0f), -CrustSize * 0.5f) != INDEX_NONE)
	{
		return;
	}
	// The oldest crust (or a free one) is used.
	int32 Use = 0;
	for (int32 Index = 0; Index < Crusts.Num(); ++Index)
	{
		if (Crusts[Index].FrozenAt < 0.0)
		{
			Use = Index;
			break;
		}
		if (Crusts[Index].FrozenAt < Crusts[Use].FrozenAt)
		{
			Use = Index;
		}
	}
	FCrust& C = Crusts[Use];
	C.FrozenAt = GetNow();
	C.bCrackSounded = false;
	C.Floor->SetRelativeLocation(FVector(At, -15.0f));
	C.Rim->SetRelativeLocation(FVector(At, -16.0f));
	C.Floor->SetVisibility(true);
	C.Rim->SetVisibility(true);
	C.Floor->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	ChaosImpactBallTypes::PlayIceShatter(this, World(FVector(At, 20.0f)), 1.6f, 1.0f);
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::LavaFreeze, World(FVector(At, 0.0f)));
}

void AChaosImpactSoloLavaCrossing::FreezeForTests(const FVector& At)
{
	Freeze(FVector2D(Local(At)));
}

void AChaosImpactSoloLavaCrossing::UpdateCrusts()
{
	const double Now = GetNow();
	for (FCrust& C : Crusts)
	{
		if (C.FrozenAt < 0.0)
		{
			continue;
		}
		const float Age = static_cast<float>(Now - C.FrozenAt);
		const float CrackFrom = CrustLife - CrackSeconds;
		if (Age >= CrustLife)
		{
			// Melted.
			C.FrozenAt = -1.0;
			C.Floor->SetVisibility(false);
			C.Rim->SetVisibility(false);
			C.Floor->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C.Floor->SetRelativeLocation(FVector(0.0f, 0.0f, -5000.0f));
			C.Rim->SetRelativeLocation(FVector(0.0f, 0.0f, -5000.0f));
			continue;
		}
		if (Age >= CrackFrom && !C.bCrackSounded)
		{
			C.bCrackSounded = true;
			ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::LavaCrack, World(C.Floor->GetRelativeLocation()));
		}
		// The rim: cold blue while it holds; glowing red and blinking faster as it is about to go.
		const float Crack = FMath::Clamp((Age - CrackFrom) / CrackSeconds, 0.0f, 1.0f);
		if (C.RimLook)
		{
			const float Blink = Crack > 0.0f ? 0.5f + 0.5f * FMath::Sin(Clock * FMath::Lerp(8.0f, 26.0f, Crack)) : 1.0f;
			C.RimLook->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(FLinearColor(0.5f, 0.85f, 1.0f), FLinearColor(1.0f, 0.25f, 0.05f), Crack));
			C.RimLook->SetScalarParameterValue(TEXT("Intensity"), 4.0f + 10.0f * Crack * Blink);
		}
		// It sinks a little as it melts.
		C.Floor->SetRelativeLocation(FVector(FVector2D(C.Floor->GetRelativeLocation()), -15.0f - 12.0f * Crack));
	}
}

void AChaosImpactSoloLavaCrossing::ResetTry()
{
	Reached = 0;
	// Every crust melts away at once.
	for (FCrust& C : Crusts)
	{
		C.FrozenAt = GetNow() - CrustLife - 1.0;
	}
	UpdateCrusts();
}

void AChaosImpactSoloLavaCrossing::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	UpdateCrusts();
	if (Flag)
	{
		Flag->SetRelativeRotation(FRotator(0.0f, 8.0f * FMath::Sin(Clock * 3.0f), 0.0f));
	}
}

void AChaosImpactSoloLavaCrossing::TickGame(const float DeltaSeconds)
{
	// Where an ice ball has burst on the lava: a crust.
	for (TActorIterator<AChaosImpactHazardZone> It(GetWorld()); It; ++It)
	{
		if (It->GetZoneType() != EChaosImpactBallType::Ice || SeenZones.Contains(*It))
		{
			continue;
		}
		SeenZones.Add(*It);
		const FVector At = Local(It->GetActorLocation());
		if (At.Z < 120.0f)
		{
			Freeze(FVector2D(At));
		}
	}
	AChaosImpactCharacter* Player = GetPlayer();
	if (!Player || Player->IsEliminated())
	{
		return;
	}
	const FVector Feet = Local(GetFeet());
	const TArray<FVector>& Islands = GetIslands();
	// Into the lava.
	if (Feet.Z < SinkHeight)
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::LavaSink);
		const FVector Back = Islands[Reached];
		Fall(World(FVector(Back.X - Back.Z * 0.4f, Back.Y, 0.0f)), GetActorRotation().Yaw);
		return;
	}
	// On a new island (standing on it).
	const int32 On = IslandUnder(Feet, -40.0f);
	const bool bGrounded = Player->GetCharacterMovement() && Player->GetCharacterMovement()->IsMovingOnGround();
	if (On > Reached && bGrounded && Feet.Z > -40.0f)
	{
		Reached = On;
		Done = Reached;
		Player->SetRespawnPoint(World(FVector(Islands[On].X, Islands[On].Y, 120.0f)), FRotator(0.0f, GetActorRotation().Yaw, 0.0f));
		if (Reached >= Islands.Num() - 1)
		{
			ShowToast(TEXT("ゴール！"), TEXT("溶岩を渡りきった"));
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchCheer, 0.8f);
			Win();
			return;
		}
		ShowToast(FString::Printf(TEXT("島 %d"), Reached), TEXT("ここからやり直せる"));
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::RingPass, 0.8f);
	}
}

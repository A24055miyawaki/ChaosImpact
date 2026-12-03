#include "ChaosImpactDuelStages.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/RotatingMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float DuelHalf = AChaosImpactDuelStage::DuelHalfExtent;

	UMaterialInterface* DuelFindMaterial(const TCHAR* Path)
	{
		ConstructorHelpers::FObjectFinder<UMaterialInterface> Found(Path);
		return Found.Succeeded() ? Found.Object : nullptr;
	}

	/** One of the stage kit's looks (/Game/ChaosImpact/Versus/Kit). */
	UMaterialInterface* DuelFindKit(const TCHAR* Name)
	{
		ConstructorHelpers::FObjectFinder<UMaterialInterface> Found(*FString::Printf(TEXT("/Game/ChaosImpact/Versus/Kit/%s.%s"), Name, Name));
		return Found.Succeeded() ? Found.Object : nullptr;
	}

	UStaticMesh* DuelFindMesh(const TCHAR* Path)
	{
		ConstructorHelpers::FObjectFinder<UStaticMesh> Found(Path);
		return Found.Succeeded() ? Found.Object : nullptr;
	}

	UPointLightComponent* DuelAddLight(AActor* Owner, USceneComponent* Root, const FString& Name, const FVector& At, const FLinearColor& Colour,
		const float Intensity, const float Radius)
	{
		UPointLightComponent* Light = Owner->CreateDefaultSubobject<UPointLightComponent>(FName(*Name));
		Light->SetupAttachment(Root);
		Light->SetRelativeLocation(At);
		Light->SetLightColor(Colour);
		Light->SetIntensity(Intensity);
		Light->SetAttenuationRadius(Radius);
		Light->SetCastShadows(false);
		return Light;
	}

	/** The yaw of a line on the floor. */
	float DuelYawOf(const FVector& Line) { return FMath::RadiansToDegrees(FMath::Atan2(Line.Y, Line.X)); }
}

// ================================================================================================ 天空神殿

AChaosImpactDuelTempleStage::AChaosImpactDuelTempleStage()
	: Super(EBuild::Empty)
{
	// The solo temple's runes and clouds (as VS ステージ3); its stone (2026-12-02, "グラフィック上げてほしい") the stage
	// kit's: sandstone paving and masonry with their own relief, moss where the paving meets the edge.
	UMaterialInterface* Floor = DuelFindKit(TEXT("MI_CI_PavingSand"));
	UMaterialInterface* FloorEdge = DuelFindKit(TEXT("MI_CI_PavingSandMoss"));
	UMaterialInterface* Bridge = DuelFindKit(TEXT("MI_CI_PavingPale"));
	UMaterialInterface* Pale = DuelFindKit(TEXT("MI_CI_RockworkSandPale"));
	UMaterialInterface* Sand = DuelFindKit(TEXT("MI_CI_RockworkSand"));
	UMaterialInterface* Dark = DuelFindKit(TEXT("MI_CI_RockworkSandDark"));
	UMaterialInterface* Lawn = DuelFindKit(TEXT("MI_CI_Lawn"));
	UMaterialInterface* RuneTeal = DuelFindMaterial(TEXT("/Game/ChaosImpact/solo/Stage2/Materials/MI_Rune_Teal.MI_Rune_Teal"));
	UMaterialInterface* RuneGold = DuelFindMaterial(TEXT("/Game/ChaosImpact/solo/Stage2/Materials/MI_Rune_Gold.MI_Rune_Gold"));
	UMaterialInterface* Moss = DuelFindKit(TEXT("MI_CI_Moss"));
	UMaterialInterface* FieldSoft = DuelFindMaterial(TEXT("/Game/ChaosImpact/solo/Stage2/Materials/MI_Field_TealSoft.MI_Field_TealSoft"));
	UMaterialInterface* Cloud = DuelFindMaterial(TEXT("/Game/ChaosImpact/solo/Stage2/Materials/M_CI_CloudSea.M_CI_CloudSea"));

	SpawnPointOffsets = {FVector(-1500.0f, 0.0f, 0.0f), FVector(1500.0f, 0.0f, 0.0f),
		FVector(-1500.0f, 850.0f, 0.0f), FVector(1500.0f, -850.0f, 0.0f), FVector(-1500.0f, -850.0f, 0.0f), FVector(1500.0f, 850.0f, 0.0f)};
	// Just ahead of each start, on the altar, and on each side walkway.
	BallPointOffsets = {FVector(-1300.0f, 0.0f, 0.0f), FVector(1300.0f, 0.0f, 0.0f), FVector(0.0f, 0.0f, 0.0f),
		FVector(0.0f, 1550.0f, 0.0f), FVector(0.0f, -1550.0f, 0.0f)};

	constexpr float Thick = 60.0f;
	// ---- The floor (2026-11-16, as the user asked: one whole square, nothing standing on it): the temple's paving with a
	// paler path between the starts and the altar's circle in the middle, its runes laid flat.
	// (In slabs of the VS temple's size, so the paving keeps its own scale instead of one stretched picture.)
	constexpr int32 Slabs = 8;
	constexpr float Slab = DuelHalf * 2.0f / Slabs;
	for (int32 Row = 0; Row < Slabs; ++Row)
	{
		for (int32 Col = 0; Col < Slabs; ++Col)
		{
			const bool bEdge = Row == 0 || Col == 0 || Row == Slabs - 1 || Col == Slabs - 1;
			AddCube(FString::Printf(TEXT("Deck%d_%d"), Row, Col), bEdge ? FloorEdge : Floor,
				FVector(-DuelHalf + (Col + 0.5f) * Slab, -DuelHalf + (Row + 0.5f) * Slab, -Thick * 0.5f - ((Row + Col) % 2) * 0.2f), FVector(Slab, Slab, Thick));
		}
	}
	AddCube(TEXT("DeckPath"), Bridge, FVector(0.0f, 0.0f, 0.3f), FVector(DuelHalf * 2.0f - 120.0f, BridgeHalfWidth * 2.0f, 1.0f), 0.0f, false);
	AddCube(TEXT("DeckCross"), Bridge, FVector(0.0f, 0.0f, 0.3f), FVector(CrossHalfWidth * 2.0f, DuelHalf * 2.0f - 120.0f, 1.0f), 0.0f, false);
	AddDisc(TEXT("Altar"), Pale, FVector(0.0f, 0.0f, -0.5f), AltarRadius * 2.0f, 1.5f, false);
	AddBand(TEXT("AltarGold"), RuneGold, FVector(0.0f, 0.0f, 1.2f), AltarRadius - 40.0f, 5.0f);
	AddBand(TEXT("AltarRune"), RuneTeal, FVector(0.0f, 0.0f, 1.3f), 250.0f, 4.0f);
	AddBand(TEXT("AltarCore"), RuneGold, FVector(0.0f, 0.0f, 1.4f), 110.0f, 4.0f);
	for (int32 Index = 0; Index < 8; ++Index)
	{
		const float Angle = Index * 45.0f + 22.5f;
		const FVector Out(FMath::Cos(FMath::DegreesToRadians(Angle)), FMath::Sin(FMath::DegreesToRadians(Angle)), 0.0f);
		AddCube(FString::Printf(TEXT("AltarGlyph%d"), Index), RuneTeal, Out * 340.0f + FVector(0.0f, 0.0f, 1.5f), FVector(60.0f, 14.0f, 1.2f),
			Angle + 90.0f, false);
	}
	for (const float X : {-1.0f, 1.0f})
	{
		AddBand(X < 0.0f ? TEXT("StartRuneR") : TEXT("StartRuneB"), RuneTeal, FVector(X * 1500.0f, 0.0f, 1.2f), 170.0f, 4.0f);
	}
	// The rock the square floats on.
	for (const float X : {-1.0f, 0.0f, 1.0f})
	{
		AddPiece(nullptr, FString::Printf(TEXT("DeckRock%d"), FMath::RoundToInt(X) + 1), ConeMesh.Get(), X == 0.0f ? Sand : Dark,
			FVector(X * 1250.0f, 0.0f, -Thick - 900.0f), FVector(13.0f, 36.0f, 17.0f), FRotator(180.0f, 0.0f, 0.0f), false);
	}

	// ---- What stands on it: the temple's ruins (every one mirrored end for end).
	const auto Column = [this, Sand, Pale, RuneTeal, RuneGold](const FString& Name, const FVector& At, const float Height, const bool bBroken)
	{
		AddCube(Name + TEXT("Plinth"), Sand, At + FVector(0.0f, 0.0f, 20.0f), FVector(170.0f, 170.0f, 40.0f), 0.0f, true, true);
		// (Unseen: it stops players and balls; the turned shaft drawn in its place is made when play begins.)
		AddDisc(Name + TEXT("Shaft"), Pale, At + FVector(0.0f, 0.0f, 40.0f), 110.0f, Height)->SetVisibility(false);
		AddBand(Name + TEXT("Rune"), RuneTeal, At + FVector(0.0f, 0.0f, 110.0f), 57.0f, 10.0f);
		if (!bBroken)
		{
			AddBand(Name + TEXT("Gilt"), RuneGold, At + FVector(0.0f, 0.0f, 40.0f + Height - 26.0f), 58.0f, 10.0f);
			AddCube(Name + TEXT("Capital"), Sand, At + FVector(0.0f, 0.0f, 40.0f + Height + 18.0f), FVector(160.0f, 160.0f, 36.0f), 0.0f, true, true);
		}
	};
	// The colonnade round the altar: eight columns, open between every pair (the straight ways in and the diagonals).
	for (int32 Index = 0; Index < 8; ++Index)
	{
		const float Angle = FMath::DegreesToRadians(22.5f + Index * 45.0f);
		Column(FString::Printf(TEXT("Colonnade%d"), Index), FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f) * 640.0f, 280.0f, false);
	}
	for (const float X : {-1.0f, 1.0f})
	{
		const FString End = X < 0.0f ? TEXT("R") : TEXT("B");
		// A low rune wall before the start (jumpable), as in カオスアリーナ.
		AddCube(TEXT("RuneWall") + End, Sand, FVector(X * 1080.0f, 0.0f, 47.5f), FVector(80.0f, 520.0f, 95.0f), 0.0f, true, true);
		AddCube(TEXT("RuneWallGlow") + End, RuneTeal, FVector(X * 1080.0f, 0.0f, 96.0f), FVector(40.0f, 480.0f, 3.0f), 0.0f, false);
		for (const float Y : {-1.0f, 1.0f})
		{
			const FString Name = FString::Printf(TEXT("%s%s"), *End, Y < 0.0f ? TEXT("S") : TEXT("N"));
			// A broken column either side of the start's way out.
			Column(TEXT("Broken") + Name, FVector(X * 1250.0f, Y * 820.0f, 0.0f), 130.0f, true);
			AddCube(TEXT("BrokenTop") + Name, Pale, FVector(X * 1250.0f, Y * 820.0f, 175.0f), FVector(90.0f, 90.0f, 12.0f), 25.0f * Y, false, true);
			// A column fallen toward the corner, its capital broken off beside it (cover you can jump). (Pitched over and turned,
			// the cylinder runs from its base toward the corner: its middle at X 1450, Y 1450.)
			AddPiece(nullptr, TEXT("Fallen") + Name, CylinderMesh.Get(), Pale, FVector(X * 1450.0f, Y * 1450.0f, 52.0f) - FVector(X, Y, 0.0f).GetSafeNormal() * 170.0f,
				FVector(1.04f, 1.04f, 3.4f), FRotator(90.0f, DuelYawOf(FVector(X, Y, 0.0f)) + 180.0f, 0.0f), true)->SetVisibility(false);
			AddBand(TEXT("FallenRune") + Name, RuneTeal, FVector(X * 1450.0f, Y * 1450.0f, 52.0f), 54.0f, 10.0f)
				->SetRelativeRotation(FRotator(90.0f, DuelYawOf(FVector(X, Y, 0.0f)), 0.0f));
			AddCube(TEXT("FallenCap") + Name, Sand, FVector(X * 1620.0f, Y * 1250.0f, 18.0f), FVector(150.0f, 150.0f, 36.0f), 35.0f * X * Y, true, true);
			AddCube(TEXT("FallenMoss") + Name, Moss, FVector(X * 1620.0f, Y * 1250.0f, 37.0f), FVector(110.0f, 80.0f, 3.0f), 35.0f * X * Y, false);
			// The ruin's old wall on the way round each side (low: cover, and jumpable).
			AddCube(TEXT("SideWall") + Name, Sand, FVector(X * 520.0f, Y * 1250.0f, 50.0f), FVector(520.0f, 80.0f, 100.0f), 0.0f, true, true);
			AddCube(TEXT("SideWallRune") + Name, RuneGold, FVector(X * 520.0f, Y * 1250.0f, 101.0f), FVector(480.0f, 30.0f, 3.0f), 0.0f, false);
			AddCube(TEXT("SideWallEnd") + Name, Pale, FVector(X * 800.0f, Y * 1250.0f, 75.0f), FVector(100.0f, 100.0f, 150.0f), 0.0f, true, true);
		}
	}

	// The outer edge: a balustrade all round, and the same fence.
	const FVector Corners[] = {{-DuelHalf, -DuelHalf, 0.0f}, {DuelHalf, -DuelHalf, 0.0f}, {DuelHalf, DuelHalf, 0.0f}, {-DuelHalf, DuelHalf, 0.0f}};
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const FVector From = Corners[Index];
		const FVector To = Corners[(Index + 1) % 4];
		// (2026-12-01, the user: balls flew off the edge into the clouds. Players and balls both stopped now, as the other
		// 1v1 stages' edges do.)
		AddInvisibleWall(FString::Printf(TEXT("EdgeWall%d"), Index), From, To, 400.0f);
		const FVector Span = To - From;
		AddCube(FString::Printf(TEXT("Balustrade%d"), Index), Sand, (From + To) * 0.5f + FVector(0.0f, 0.0f, 22.0f),
			FVector(Span.Size2D() + 60.0f, 36.0f, 44.0f), DuelYawOf(Span), false, true);
		AddCube(FString::Printf(TEXT("BalustradeRune%d"), Index), RuneTeal, (From + To) * 0.5f + FVector(0.0f, 0.0f, 45.0f),
			FVector(Span.Size2D(), 10.0f, 2.0f), DuelYawOf(Span), false);
		for (int32 Post = 0; Post <= 8; ++Post)
		{
			const FVector At = From + Span * (Post / 8.0f);
			AddCube(FString::Printf(TEXT("BalustradePost%d_%d"), Index, Post), Pale, At + FVector(0.0f, 0.0f, 40.0f), FVector(60.0f, 60.0f, 80.0f),
				DuelYawOf(Span), false, true);
		}
	}

	// ---- Beyond: the sea of clouds below, the great ring turning slowly off the north side, islets with pines.
	AddPiece(nullptr, TEXT("CloudSea"), PlaneMesh.Get(), Cloud, FVector(0.0f, 0.0f, -2600.0f), FVector(86.0f, 86.0f, 1.0f),
		FRotator::ZeroRotator, false, false);
	RingRoot = CreateDefaultSubobject<USceneComponent>(TEXT("GreatRing"));
	RingRoot->SetupAttachment(SceneRoot);
	// (Clear of the opening's camera sweep, and inside the sky.)
	RingRoot->SetRelativeLocation(FVector(0.0f, 3600.0f, 800.0f));
	constexpr int32 Stones = 22;
	constexpr float RingRadius = 900.0f;
	for (int32 Index = 0; Index < Stones; ++Index)
	{
		const float Angle = Index * UE_TWO_PI / Stones;
		const FVector At(FMath::Cos(Angle) * RingRadius, 0.0f, FMath::Sin(Angle) * RingRadius);
		const FRotator Turn(-FMath::RadiansToDegrees(Angle), 0.0f, 0.0f);
		AddPiece(RingRoot, FString::Printf(TEXT("RingStone%d"), Index), ChamferMesh.Get(), Index % 2 ? Pale : Sand, At,
			FVector(1.6f, 2.0f, 2.6f), Turn, false);
		if (Index % 2 == 0)
		{
			AddPiece(RingRoot, FString::Printf(TEXT("RingRune%d"), Index), BoxMesh.Get(), RuneTeal, At - FVector(0.0f, 102.0f, 0.0f),
				FVector(0.4f, 0.04f, 0.4f), Turn, false, false);
		}
	}
	AddPiece(RingRoot, TEXT("RingVeil"), CylinderMesh.Get(), FieldSoft, FVector(0.0f, 0.0f, 0.0f), FVector(15.5f, 15.5f, 0.03f),
		FRotator(0.0f, 0.0f, 90.0f), false, false);
	RingTurn = CreateDefaultSubobject<URotatingMovementComponent>(TEXT("GreatRingTurn"));
	RingTurn->SetUpdatedComponent(RingRoot);
	// (The ring stands across the view, in its X-Z plane: it turns about its own Y.)
	RingTurn->RotationRate = FRotator(4.0f, 0.0f, 0.0f);
	RingTurn->bRotationInLocalSpace = true;
	AddDisc(TEXT("RingIsland"), FloorEdge, FVector(0.0f, 3600.0f, -400.0f), 1300.0f, 60.0f, false);
	AddPiece(nullptr, TEXT("RingIslandRock"), ConeMesh.Get(), Dark, FVector(0.0f, 3600.0f, -1100.0f), FVector(13.0f, 13.0f, 14.0f),
		FRotator(180.0f, 0.0f, 0.0f), false);
	// Islets, mirrored (end for end) so both players see the same around them.
	const FVector Islets[] = {{2700.0f, 2300.0f, -500.0f}, {3000.0f, -1800.0f, -800.0f}, {2400.0f, -3200.0f, -300.0f}, {3300.0f, 600.0f, -1200.0f}};
	int32 Islet = 0;
	for (const FVector& Place : Islets)
	{
		for (const float X : {-1.0f, 1.0f})
		{
			const FVector At(Place.X * X, Place.Y, Place.Z);
			const float Size = 4.0f + (Islet % 3) * 2.0f;
			const FString Name = FString::Printf(TEXT("Islet%d"), Islet++);
			AddDisc(Name + TEXT("Top"), Islet % 2 ? Lawn : FloorEdge, At, Size * 100.0f, 50.0f, false);
			AddPiece(nullptr, Name + TEXT("Rock"), ConeMesh.Get(), Dark, At + FVector(0.0f, 0.0f, -Size * 60.0f), FVector(Size, Size, Size * 1.2f),
				FRotator(180.0f, 0.0f, 0.0f), false);
		}
	}

	// Warm light over each half and the altar (the same each end).
	SideLights.Add(DuelAddLight(this, SceneRoot, TEXT("LightAltar"), FVector(0.0f, 0.0f, 700.0f), FLinearColor(1.0f, 0.8f, 0.55f), 2600.0f, 2400.0f));
	SideLights.Add(DuelAddLight(this, SceneRoot, TEXT("LightRed"), FVector(-1400.0f, 0.0f, 700.0f), FLinearColor(1.0f, 0.85f, 0.7f), 2000.0f, 2400.0f));
	SideLights.Add(DuelAddLight(this, SceneRoot, TEXT("LightBlue"), FVector(1400.0f, 0.0f, 700.0f), FLinearColor(1.0f, 0.85f, 0.7f), 2000.0f, 2400.0f));
	BuildDetailPass();
	AddSkyDome(4300.0f);
}

AChaosImpactDuelStage::FDuelLook AChaosImpactDuelTempleStage::GetArenaLook() const
{
	FDuelLook Look;
	Look.SunColor = FLinearColor(1.0f, 0.86f, 0.74f);
	Look.SunScale = 0.94f;
	Look.SkyLightScale = 1.7f;
	Look.FogColor = FLinearColor(0.55f, 0.45f, 0.48f, 1.0f);
	Look.FogStart = 9000.0f;
	return Look;
}

AChaosImpactDuelStage::FDuelSky AChaosImpactDuelTempleStage::GetSky() const
{
	FDuelSky Sky;
	Sky.Zenith = FLinearColor(0.22f, 0.3f, 0.62f);
	Sky.Horizon = FLinearColor(1.0f, 0.6f, 0.5f);
	Sky.Ground = FLinearColor(0.9f, 0.78f, 0.82f);
	Sky.SunDir = FVector(0.0f, 1.0f, 0.06f);
	Sky.SunColor = FLinearColor(1.0f, 0.78f, 0.5f);
	Sky.SunSize = 0.25f;
	Sky.SunGlow = 0.7f;
	Sky.Brightness = 1.0f;
	Sky.Haze = 0.35f;
	return Sky;
}

// ================================================================================================ 夕焼けコート

AChaosImpactDuelCourtStage::AChaosImpactDuelCourtStage()
	: Super(EBuild::Empty)
{
	// (2026-12-02, "グラフィック上げてほしい": the kit's drawn grounds in place of the flat paints: cast concrete with its
	// grain, pavement in slabs, asphalt, the court's own acrylic with its wear.)
	UMaterialInterface* Concrete = DuelFindKit(TEXT("MI_CI_ConcreteSmooth"));
	UMaterialInterface* Pavement = DuelFindKit(TEXT("MI_CI_Concrete"));
	UMaterialInterface* Asphalt = DuelFindKit(TEXT("MI_CI_Asphalt"));
	UMaterialInterface* CourtPaint = DuelFindKit(TEXT("MI_CI_CourtPaint"));
	UMaterialInterface* IronLook = DuelFindKit(TEXT("MI_CI_Iron"));
	UMaterialInterface* Planks = DuelFindMaterial(TEXT("/Game/ChaosImpact/Versus/Splash/M_CI_Planks.M_CI_Planks"));
	UStaticMesh* Graffiti = DuelFindMesh(TEXT("/Game/Cartoon_City_Free/Meshes/Props/SM_Graffiti_03.SM_Graffiti_03"));
	UStaticMesh* Dumpster = DuelFindMesh(TEXT("/Game/Cartoon_City_Free/Meshes/Props/SM_Trash_Can_05.SM_Trash_Can_05"));
	UStaticMesh* Lamp = DuelFindMesh(TEXT("/Game/Cartoon_City_Free/Meshes/Props/SM_Spotlight_01.SM_Spotlight_01"));
	UStaticMesh* Palm = DuelFindMesh(TEXT("/Game/Cartoon_City_Free/Meshes/Vegetation/SM_Palm_03.SM_Palm_03"));
	UStaticMesh* Terrace = DuelFindMesh(TEXT("/Game/Cartoon_City_Free/Meshes/Buildings/SM_Eco_Building_Terrace.SM_Eco_Building_Terrace"));
	UStaticMesh* Slope = DuelFindMesh(TEXT("/Game/Cartoon_City_Free/Meshes/Buildings/SM_Eco_Building_Slope.SM_Eco_Building_Slope"));
	UStaticMesh* Grid = DuelFindMesh(TEXT("/Game/Cartoon_City_Free/Meshes/Buildings/SM_Eco_Building_Grid.SM_Eco_Building_Grid"));
	UStaticMesh* Billboard = DuelFindMesh(TEXT("/Game/Cartoon_City_Free/Meshes/Billboards/SM_Billboard_4x1_03.SM_Billboard_4x1_03"));

	SpawnPointOffsets = {FVector(-1500.0f, 0.0f, 0.0f), FVector(1500.0f, 0.0f, 0.0f),
		FVector(-1500.0f, 850.0f, 0.0f), FVector(1500.0f, -850.0f, 0.0f), FVector(-1500.0f, -850.0f, 0.0f), FVector(1500.0f, 850.0f, 0.0f)};
	// Before each start, on the funbox, between the graffiti walls, and before the bleachers.
	BallPointOffsets = {FVector(-1300.0f, 0.0f, 0.0f), FVector(1300.0f, 0.0f, 0.0f), FVector(0.0f, 0.0f, FunboxHeight), FVector(0.0f, GraffitiY, 0.0f),
		FVector(0.0f, BleacherFront + 120.0f, 0.0f)};

	const FLinearColor Court(0.05f, 0.16f, 0.15f);
	const FLinearColor Apron(0.2f, 0.07f, 0.05f);
	const FLinearColor Line(0.85f, 0.82f, 0.74f);
	const FLinearColor Warm(0.5f, 0.38f, 0.3f);
	// ---- The ground: the court in its colours, the street round it.
	Tint(AddCube(TEXT("Court"), CourtPaint, FVector(0.0f, 0.0f, -10.0f), FVector(DuelHalf * 2.0f, DuelHalf * 2.0f, 20.0f)), Court);
	Tint(AddCube(TEXT("CourtKeyR"), CourtPaint, FVector(-DuelHalf + 330.0f, 0.0f, 0.4f), FVector(660.0f, 1100.0f, 1.0f), 0.0f, false), Apron);
	Tint(AddCube(TEXT("CourtKeyB"), CourtPaint, FVector(DuelHalf - 330.0f, 0.0f, 0.4f), FVector(660.0f, 1100.0f, 1.0f), 0.0f, false), Apron);
	Tint(AddCube(TEXT("Street"), Pavement, FVector(0.0f, 0.0f, -32.0f), FVector(DuelHalf * 2.0f + 1600.0f, DuelHalf * 2.0f + 1600.0f, 20.0f), 0.0f, false),
		FLinearColor(0.36f, 0.34f, 0.33f));
	AddCube(TEXT("Road"), Asphalt, FVector(0.0f, 0.0f, -48.0f), FVector(8000.0f, 8000.0f, 20.0f), 0.0f, false);
	// The lines: round the court, across the middle, the centre circle, each end's key.
	int32 Lines = 0;
	const auto Paint = [this, &Lines, &Line](const FVector& Middle, const FVector& Size)
	{
		UStaticMeshComponent* Mark = AddCube(FString::Printf(TEXT("CourtLine%d"), Lines++), FlatMaterial, Middle + FVector(0.0f, 0.0f, 0.8f), Size, 0.0f, false);
		Mark->SetCastShadow(false);
		Tint(Mark, Line);
	};
	Paint(FVector(0.0f, DuelHalf - 60.0f, 0.0f), FVector(DuelHalf * 2.0f - 120.0f, 18.0f, 1.0f));
	Paint(FVector(0.0f, -DuelHalf + 60.0f, 0.0f), FVector(DuelHalf * 2.0f - 120.0f, 18.0f, 1.0f));
	Paint(FVector(DuelHalf - 60.0f, 0.0f, 0.0f), FVector(18.0f, DuelHalf * 2.0f - 120.0f, 1.0f));
	Paint(FVector(-DuelHalf + 60.0f, 0.0f, 0.0f), FVector(18.0f, DuelHalf * 2.0f - 120.0f, 1.0f));
	Paint(FVector(0.0f, 0.0f, 0.0f), FVector(18.0f, DuelHalf * 2.0f - 120.0f, 1.0f));
	for (const float X : {-1.0f, 1.0f})
	{
		Paint(FVector(X * (DuelHalf - 660.0f), 0.0f, 0.0f), FVector(18.0f, 1100.0f, 1.0f));
		Paint(FVector(X * (DuelHalf - 360.0f), 550.0f, 0.0f), FVector(600.0f, 18.0f, 1.0f));
		Paint(FVector(X * (DuelHalf - 360.0f), -550.0f, 0.0f), FVector(600.0f, 18.0f, 1.0f));
	}

	// ---- (2026-12-01, the user: "地形つまらない") The court turned into the town's skate spot. Mirrored end for end as
	// before, but no longer one flat ring: high ground in the middle, a different lane down each side.
	//  - The middle: a funbox across the middle line (jumpable from either start's side, ramps up from both long sides),
	//    a rail along its top. High ground that neither player is nearer to.
	//  - North: two graffiti walls standing in the lane (tall cover; around them or between them).
	//  - South: stepped bleachers (each step one stride up: walk up for a higher throw, or hide in front).
	//  - Before each start: a low ledge on the line to the middle (jumpable cover), and a dumpster either side of the way
	//    out (tall cover close to home).
	const FLinearColor Ledge(0.46f, 0.4f, 0.36f);
	const FLinearColor LedgeTop(0.66f, 0.6f, 0.54f);
	// The funbox: its deck, its two ramps, its rail.
	Tint(AddCube(TEXT("FunboxDeck"), Concrete, FVector(0.0f, 0.0f, FunboxHeight * 0.5f), FVector(FunboxHalfX * 2.0f, FunboxHalfY * 2.0f, FunboxHeight),
		0.0f, true, true), Ledge);
	Tint(AddCube(TEXT("FunboxCoping"), Concrete, FVector(0.0f, 0.0f, FunboxHeight + 1.0f), FVector(FunboxHalfX * 2.0f + 8.0f, FunboxHalfY * 2.0f + 8.0f, 4.0f),
		0.0f, false), LedgeTop);
	{
		// (Each ramp a slab tilted up toward the deck: the run, its rise, the slab laid along its slope.)
		constexpr float Run = 260.0f;
		const float RampAngle = FMath::RadiansToDegrees(FMath::Atan2(FunboxHeight, Run));
		const float Length = FMath::Sqrt(FMath::Square(Run) + FMath::Square(FunboxHeight));
		constexpr float Slab = 20.0f;
		for (const float Y : {-1.0f, 1.0f})
		{
			const FString Side = Y < 0.0f ? TEXT("S") : TEXT("N");
			const FVector Middle(0.0f, Y * (FunboxHalfY + Run * 0.5f), FunboxHeight * 0.5f - Slab * 0.5f);
			Tint(AddPiece(nullptr, TEXT("FunboxRamp") + Side, BoxMesh.Get(), Concrete, Middle, FVector(Length / 100.0f, FunboxHalfX * 2.0f / 100.0f, Slab / 100.0f),
				FRotator(RampAngle, Y > 0.0f ? -90.0f : 90.0f, 0.0f), true), Ledge);
		}
	}
	{
		const FLinearColor Steel(0.62f, 0.62f, 0.66f);
		Tint(AddCube(TEXT("FunboxRail"), FlatMaterial, FVector(0.0f, 0.0f, FunboxHeight + 38.0f), FVector(8.0f, FunboxHalfY * 2.0f - 80.0f, 8.0f), 0.0f, false), Steel);
		for (const float Y : {-1.0f, 1.0f})
		{
			Tint(AddCube(Y < 0.0f ? TEXT("FunboxRailLegS") : TEXT("FunboxRailLegN"), FlatMaterial,
				FVector(0.0f, Y * (FunboxHalfY - 70.0f), FunboxHeight + 18.0f), FVector(8.0f, 8.0f, 36.0f), 0.0f, false), Steel);
		}
	}
	// North: the graffiti walls (a picture on each face).
	for (const float X : {-1.0f, 1.0f})
	{
		const FString Name = FString::Printf(TEXT("GraffitiWall%s"), X < 0.0f ? TEXT("R") : TEXT("B"));
		const FVector At(X * GraffitiX, GraffitiY, 0.0f);
		Tint(AddCube(Name, Concrete, At + FVector(0.0f, 0.0f, GraffitiHeight * 0.5f), FVector(GraffitiLength, 60.0f, GraffitiHeight), 0.0f, true, true),
			FLinearColor(0.38f, 0.34f, 0.33f));
		Tint(AddCube(Name + TEXT("Cap"), Concrete, At + FVector(0.0f, 0.0f, GraffitiHeight + 4.0f), FVector(GraffitiLength + 10.0f, 72.0f, 8.0f), 0.0f, false, true),
			LedgeTop);
		if (Graffiti)
		{
			// (The picture is a flat sheet 420 x 400, standing on its middle, seen from its +Y side only: one on each face,
			// turned to face out.)
			for (const float Face : {-1.0f, 1.0f})
			{
				UStaticMeshComponent* Art = AddPiece(nullptr, Name + (Face < 0.0f ? TEXT("ArtS") : TEXT("ArtN")), Graffiti, nullptr,
					At + FVector(0.0f, Face * 31.0f, GraffitiHeight * 0.5f), FVector(GraffitiLength / 440.0f, 1.0f, GraffitiHeight / 420.0f),
					FRotator(0.0f, Face < 0.0f ? 180.0f : 0.0f, 0.0f), false, false);
				Art->SetCastShadow(false);
			}
		}
	}
	// South: the bleachers, three steps up toward the fence.
	for (int32 Step = 0; Step < 3; ++Step)
	{
		const float Front = BleacherFront - Step * BleacherDepth;
		const float Back = BleacherFront - 3.0f * BleacherDepth;
		const float Height = BleacherRise * (Step + 1);
		Tint(AddCube(FString::Printf(TEXT("Bleacher%d"), Step), Concrete, FVector(0.0f, (Front + Back) * 0.5f, Height * 0.5f),
			FVector(BleacherHalfX * 2.0f, Front - Back, Height), 0.0f, true, true), FLinearColor(0.4f, 0.36f, 0.34f));
		// The seat planks along each step's front.
		Tint(AddCube(FString::Printf(TEXT("BleacherSeat%d"), Step), Planks, FVector(0.0f, Front - 45.0f, Height + 3.0f),
			FVector(BleacherHalfX * 2.0f - 30.0f, 70.0f, 6.0f), 0.0f, false), FLinearColor(0.55f, 0.32f, 0.16f));
	}
	for (const float X : {-1.0f, 1.0f})
	{
		const FString End = X < 0.0f ? TEXT("R") : TEXT("B");
		// The low ledge on the way to the middle.
		Tint(AddCube(TEXT("Ledge") + End, Concrete, FVector(X * LedgeX, 0.0f, LedgeHeight * 0.5f), FVector(110.0f, 440.0f, LedgeHeight), 0.0f, true, true), Ledge);
		Tint(AddCube(TEXT("LedgeCap") + End, Concrete, FVector(X * LedgeX, 0.0f, LedgeHeight + 2.0f), FVector(122.0f, 452.0f, 4.0f), 0.0f, false), LedgeTop);
		// A dumpster either side of the way out (its own model to look at, a box of its size to stop players and balls).
		for (const float Y : {-1.0f, 1.0f})
		{
			const FString Name = FString::Printf(TEXT("Dumpster%s%s"), *End, Y < 0.0f ? TEXT("S") : TEXT("N"));
			const FVector At(X * DumpsterX, Y * DumpsterY, 0.0f);
			if (Dumpster)
			{
				AddPiece(nullptr, Name, Dumpster, nullptr, At, FVector(1.0f), FRotator(0.0f, 90.0f, 0.0f), false);
			}
			UStaticMeshComponent* Block = AddCube(Name + TEXT("Block"), FlatMaterial, At + FVector(0.0f, 0.0f, 82.0f), FVector(120.0f, 210.0f, 164.0f), 0.0f, true);
			Block->SetVisibility(Dumpster == nullptr);
			Block->SetHiddenInGame(Dumpster != nullptr);
		}
	}

	// ---- The fence round the court: posts and rails to look at, an unseen wall that stops players and balls.
	const FVector Corners[] = {{-DuelHalf, -DuelHalf, 0.0f}, {DuelHalf, -DuelHalf, 0.0f}, {DuelHalf, DuelHalf, 0.0f}, {-DuelHalf, DuelHalf, 0.0f}};
	const FLinearColor Iron(0.05f, 0.055f, 0.06f);
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const FVector From = Corners[Index];
		const FVector To = Corners[(Index + 1) % 4];
		const FVector Span = To - From;
		AddInvisibleWall(FString::Printf(TEXT("FenceWall%d"), Index), From, To, 400.0f);
		for (const float Height : {90.0f, 300.0f})
		{
			Tint(AddCube(FString::Printf(TEXT("FenceRail%d_%d"), Index, FMath::RoundToInt(Height)), IronLook, (From + To) * 0.5f + FVector(0.0f, 0.0f, Height),
				FVector(Span.Size2D(), 8.0f, 8.0f), DuelYawOf(Span), false), Iron);
		}
		for (int32 Post = 0; Post < 8; ++Post)
		{
			const FVector At = From + Span * (Post / 8.0f);
			Tint(AddDisc(FString::Printf(TEXT("FencePost%d_%d"), Index, Post), IronLook, At, 14.0f, 310.0f, false), Iron);
		}
	}
	// A hoop behind each end.
	for (const float X : {-1.0f, 1.0f})
	{
		const FString End = X < 0.0f ? TEXT("R") : TEXT("B");
		const FVector Base(X * (DuelHalf + 140.0f), 0.0f, 0.0f);
		Tint(AddDisc(TEXT("HoopPole") + End, FlatMaterial, Base, 24.0f, 360.0f, false), Iron);
		Tint(AddCube(TEXT("HoopArm") + End, FlatMaterial, Base + FVector(-X * 60.0f, 0.0f, 350.0f), FVector(120.0f, 10.0f, 10.0f), 0.0f, false), Iron);
		Tint(AddCube(TEXT("HoopBoard") + End, FlatMaterial, Base + FVector(-X * 120.0f, 0.0f, 390.0f), FVector(8.0f, 180.0f, 110.0f), 0.0f, false),
			FLinearColor(0.85f, 0.85f, 0.82f));
		Tint(AddBand(TEXT("HoopRim") + End, FlatMaterial, Base + FVector(-X * 160.0f, 0.0f, 345.0f), 26.0f, 3.0f), FLinearColor(0.9f, 0.3f, 0.05f));
	}

	// ---- The street round it: lamps at the corners, palms, and the town beyond (the same at both ends).
	for (const float X : {-1.0f, 1.0f})
	{
		for (const float Y : {-1.0f, 1.0f})
		{
			const FString Name = FString::Printf(TEXT("Lamp%s%s"), X < 0.0f ? TEXT("R") : TEXT("B"), Y < 0.0f ? TEXT("S") : TEXT("N"));
			const FVector At(X * (DuelHalf + 260.0f), Y * (DuelHalf + 260.0f), -22.0f);
			// The lamp's arm reaches over the court's corner.
			AddPiece(nullptr, Name, Lamp, nullptr, At, FVector(1.0f), FRotator(0.0f, DuelYawOf(-At) - 90.0f, 0.0f), false);
			SideLights.Add(DuelAddLight(this, SceneRoot, Name + TEXT("Light"), At + (-At).GetSafeNormal2D() * 240.0f + FVector(0.0f, 0.0f, 780.0f),
				FLinearColor(1.0f, 0.72f, 0.42f), 3500.0f, 2600.0f));
			AddPiece(nullptr, Name + TEXT("Palm"), Palm, nullptr, FVector(X * (DuelHalf + 560.0f), Y * 700.0f, -22.0f), FVector(0.38f),
				FRotator(0.0f, 40.0f * X + 25.0f * Y, 0.0f), false);
			AddPiece(nullptr, Name + TEXT("Palm2"), Palm, nullptr, FVector(X * 900.0f, Y * (DuelHalf + 560.0f), -22.0f), FVector(0.34f),
				FRotator(0.0f, 70.0f * Y - 20.0f * X, 0.0f), false);
		}
	}
	// The town: buildings along both long sides and behind both ends.
	for (const float Y : {-1.0f, 1.0f})
	{
		const FString Side = Y < 0.0f ? TEXT("S") : TEXT("N");
		AddPiece(nullptr, TEXT("TownMid") + Side, Terrace, nullptr, FVector(0.0f, Y * 3300.0f, -48.0f), FVector(0.75f), FRotator(0.0f, 90.0f, 0.0f), false);
		for (const float X : {-1.0f, 1.0f})
		{
			AddPiece(nullptr, FString::Printf(TEXT("TownSide%s%s"), *Side, X < 0.0f ? TEXT("R") : TEXT("B")), Slope, nullptr,
				FVector(X * 2700.0f, Y * 3300.0f, -48.0f), FVector(0.55f), FRotator(0.0f, 90.0f * X, 0.0f), false);
		}
		// A sign on two posts over the street.
		AddPiece(nullptr, TEXT("TownSign") + Side, Billboard, nullptr, FVector(0.0f, Y * (DuelHalf + 900.0f), 330.0f), FVector(0.9f),
			FRotator(0.0f, 90.0f + 90.0f * Y, 0.0f), false);
		for (const float Leg : {-1.0f, 1.0f})
		{
			Tint(AddDisc(FString::Printf(TEXT("TownSignPost%s%d"), *Side, Leg > 0.0f ? 1 : 0), FlatMaterial,
				FVector(Leg * 330.0f, Y * (DuelHalf + 900.0f + 34.0f), -22.0f), 26.0f, 360.0f, false), FLinearColor(0.08f, 0.085f, 0.09f));
		}
	}
	for (const float X : {-1.0f, 1.0f})
	{
		AddPiece(nullptr, X < 0.0f ? TEXT("TownEndR") : TEXT("TownEndB"), Grid, nullptr, FVector(X * 3500.0f, 0.0f, -48.0f), FVector(0.5f),
			FRotator(0.0f, X < 0.0f ? 0.0f : 180.0f, 0.0f), false);
	}
	BuildDetailPass();
	AddSkyDome(4300.0f);
}

AChaosImpactDuelStage::FDuelLook AChaosImpactDuelCourtStage::GetArenaLook() const
{
	FDuelLook Look;
	Look.SunColor = FLinearColor(1.0f, 0.76f, 0.55f);
	Look.SunScale = 0.95f;
	Look.SkyLightScale = 1.0f;
	// (No haze over the court and its town: they keep their colours under the sunset sky.)
	Look.FogColor = FLinearColor(0.32f, 0.2f, 0.16f, 1.0f);
	Look.FogStart = 9000.0f;
	return Look;
}

AChaosImpactDuelStage::FDuelSky AChaosImpactDuelCourtStage::GetSky() const
{
	FDuelSky Sky;
	Sky.Zenith = FLinearColor(0.16f, 0.17f, 0.42f);
	Sky.Horizon = FLinearColor(1.0f, 0.42f, 0.16f);
	Sky.Ground = FLinearColor(0.2f, 0.12f, 0.1f);
	Sky.SunDir = FVector(0.0f, 1.0f, 0.045f);
	Sky.SunColor = FLinearColor(1.0f, 0.62f, 0.25f);
	Sky.SunSize = 0.35f;
	Sky.SunGlow = 0.9f;
	Sky.Brightness = 1.0f;
	Sky.Haze = 0.5f;
	return Sky;
}

// ================================================================================================ 夜の屋上

AChaosImpactDuelRooftopStage::AChaosImpactDuelRooftopStage()
	: Super(EBuild::Empty)
{
	// (2026-12-02, "グラフィック上げてほしい": the roof a dark slab with rain standing on it (the neon shows in the
	// puddles), the ducts and units painted steel in panels, their trims bare steel.)
	UMaterialInterface* Concrete = DuelFindKit(TEXT("MI_CI_ConcreteDark"));
	UMaterialInterface* Corrugated = DuelFindKit(TEXT("MI_CI_SteelPaint"));
	UMaterialInterface* SteelDark = DuelFindKit(TEXT("MI_CI_SteelDark"));
	UMaterialInterface* SteelPlain = DuelFindKit(TEXT("MI_CI_SteelPlain"));
	UMaterialInterface* PadPaint = DuelFindKit(TEXT("MI_CI_CourtPaint"));
	UStaticMesh* Flood = DuelFindMesh(TEXT("/Game/Cartoon_City_Free/Meshes/Props/SM_Spotlight_02.SM_Spotlight_02"));
	UStaticMesh* Tower = DuelFindMesh(TEXT("/Game/Cartoon_City_Free/Meshes/Buildings/SM_Regular_Building_TwistedTower_Large_NightLight.SM_Regular_Building_TwistedTower_Large_NightLight"));
	UStaticMesh* GridLit = DuelFindMesh(TEXT("/Game/Cartoon_City_Free/Meshes/Buildings/SM_Eco_Building_Grid_NightLight.SM_Eco_Building_Grid_NightLight"));
	// (The NightLight meshes are only a building's lit windows: each stands in its building.)
	UStaticMesh* TowerBody = DuelFindMesh(TEXT("/Game/Cartoon_City_Free/Meshes/Buildings/SM_Regular_Building_TwistedTower_Large.SM_Regular_Building_TwistedTower_Large"));
	UStaticMesh* GridBody = DuelFindMesh(TEXT("/Game/Cartoon_City_Free/Meshes/Buildings/SM_Eco_Building_Grid.SM_Eco_Building_Grid"));

	SpawnPointOffsets = {FVector(-1500.0f, 0.0f, 0.0f), FVector(1500.0f, 0.0f, 0.0f),
		FVector(-1500.0f, 850.0f, 0.0f), FVector(1500.0f, -850.0f, 0.0f), FVector(-1500.0f, -850.0f, 0.0f), FVector(1500.0f, 850.0f, 0.0f)};
	// Before each start, on the helipad, and down each side lane.
	BallPointOffsets = {FVector(-1300.0f, 0.0f, 0.0f), FVector(1300.0f, 0.0f, 0.0f), FVector(0.0f, 0.0f, 0.0f),
		FVector(0.0f, 1350.0f, 0.0f), FVector(0.0f, -1350.0f, 0.0f)};

	const FLinearColor Cyan(0.1f, 0.85f, 1.0f);
	const FLinearColor Magenta(1.0f, 0.15f, 0.65f);
	const FLinearColor Amber(1.0f, 0.62f, 0.1f);
	// ---- The roof: concrete, the helipad in the middle, hazard stripes along the lanes' ends.
	Tint(AddCube(TEXT("Roof"), Concrete, FVector(0.0f, 0.0f, -15.0f), FVector(DuelHalf * 2.0f + 400.0f, DuelHalf * 2.0f + 400.0f, 30.0f)),
		FLinearColor(0.13f, 0.14f, 0.17f));
	AddPiece(nullptr, TEXT("RoofBlock"), BoxMesh.Get(), Concrete, FVector(0.0f, 0.0f, -1800.0f), FVector(43.0f, 43.0f, 35.0f), FRotator::ZeroRotator, false);
	Tint(AddDisc(TEXT("Helipad"), PadPaint, FVector(0.0f, 0.0f, 0.2f), 1000.0f, 1.0f, false), FLinearColor(0.045f, 0.055f, 0.08f));
	Tint(AddBand(TEXT("HelipadRing"), PaintMaterial, FVector(0.0f, 0.0f, 0.8f), 470.0f, 1.0f), Amber);
	const FLinearColor HMark(0.85f, 0.85f, 0.8f);
	Tint(AddCube(TEXT("HelipadH1"), FlatMaterial, FVector(0.0f, -130.0f, 1.0f), FVector(320.0f, 40.0f, 1.0f), 0.0f, false), HMark);
	Tint(AddCube(TEXT("HelipadH2"), FlatMaterial, FVector(0.0f, 130.0f, 1.0f), FVector(320.0f, 40.0f, 1.0f), 0.0f, false), HMark);
	Tint(AddCube(TEXT("HelipadH3"), FlatMaterial, FVector(0.0f, 0.0f, 1.0f), FVector(40.0f, 220.0f, 1.0f), 0.0f, false), HMark);
	for (int32 Index = 0; Index < 12; ++Index)
	{
		const float Angle = FMath::DegreesToRadians(Index * 30.0f + 15.0f);
		UStaticMeshComponent* Light = AddCube(FString::Printf(TEXT("PadLight%d"), Index), GlowMaterial,
			FVector(FMath::Cos(Angle) * 520.0f, FMath::Sin(Angle) * 520.0f, 4.0f), FVector(26.0f, 26.0f, 8.0f), 0.0f, false);
		Light->SetCastShadow(false);
		Tint(Light, Index % 2 ? Cyan : Amber, 3.0f);
	}

	// ---- The two zigzag ducts: from end to end along both sides of the middle lane, crossing over at their peaks.
	const FVector Zig[] = {{-1450.0f, 650.0f, 0.0f}, {-725.0f, 980.0f, 0.0f}, {0.0f, 650.0f, 0.0f}, {725.0f, 980.0f, 0.0f}, {1450.0f, 650.0f, 0.0f}};
	constexpr float PeakGap = 170.0f;
	for (const float Y : {-1.0f, 1.0f})
	{
		const FString Side = Y < 0.0f ? TEXT("S") : TEXT("N");
		for (int32 Leg = 0; Leg < 4; ++Leg)
		{
			FVector From = Zig[Leg] * FVector(1.0f, Y, 1.0f);
			FVector To = Zig[Leg + 1] * FVector(1.0f, Y, 1.0f);
			const FVector Along = (To - From).GetSafeNormal();
			// Open at the peaks (the lanes cross there); joined in the valley at the middle.
			if (Leg == 0 || Leg == 2) { To -= Along * PeakGap; }
			if (Leg == 1 || Leg == 3) { From += Along * PeakGap; }
			const FVector Middle = (From + To) * 0.5f;
			const float Length = FVector::Dist(From, To) + (Leg == 1 || Leg == 2 ? 45.0f : 0.0f);
			const float Yaw = DuelYawOf(Along);
			const FString Name = FString::Printf(TEXT("Duct%s%d"), *Side, Leg);
			Tint(AddCube(Name, Corrugated, Middle + FVector(0.0f, 0.0f, 75.0f), FVector(Length, 90.0f, 150.0f), Yaw, true), FLinearColor(0.42f, 0.46f, 0.52f));
			AddCube(Name + TEXT("Lip"), SteelDark, Middle + FVector(0.0f, 0.0f, 152.0f), FVector(Length + 8.0f, 98.0f, 6.0f), Yaw, false);
			// A pipe along its top, and a neon strip low on both faces.
			// A pipe along its top on its saddles (galvanised, as the duct).
			AddPiece(nullptr, Name + TEXT("Pipe"), CylinderMesh.Get(), SteelPlain, Middle + FVector(0.0f, 0.0f, 178.0f) - Along * (Length * 0.5f - 20.0f),
				FVector(0.3f, 0.3f, (Length - 40.0f) / 100.0f), FRotator(-90.0f, Yaw, 0.0f), false);
			for (const float At : {-0.35f, 0.35f})
			{
				Tint(AddCube(FString::Printf(TEXT("%sSaddle%d"), *Name, At > 0.0f ? 1 : 0), FlatMaterial, Middle + Along * Length * At + FVector(0.0f, 0.0f, 165.0f),
					FVector(14.0f, 44.0f, 22.0f), Yaw, false), FLinearColor(0.12f, 0.12f, 0.13f));
			}
			UStaticMeshComponent* Neon = AddCube(Name + TEXT("Neon"), GlowMaterial, Middle + FVector(0.0f, 0.0f, 22.0f), FVector(Length - 30.0f, 94.0f, 5.0f), Yaw, false);
			Neon->SetCastShadow(false);
			Tint(Neon, Cyan, 2.4f);
		}
		// The duct ends against each end of the roof: a junction box.
		for (const float X : {-1.0f, 1.0f})
		{
			Tint(AddCube(FString::Printf(TEXT("DuctBox%s%s"), *Side, X < 0.0f ? TEXT("R") : TEXT("B")), Corrugated,
				FVector(X * 1450.0f, Y * 650.0f, 90.0f), FVector(200.0f, 200.0f, 180.0f), 0.0f, true, true), FLinearColor(0.3f, 0.33f, 0.38f));
		}
	}
	// The air units either side of the helipad (cover on the straight line between the starts), and vents on each half.
	for (const float X : {-1.0f, 1.0f})
	{
		const FString End = X < 0.0f ? TEXT("R") : TEXT("B");
		const FVector Unit(X * 760.0f, 0.0f, 0.0f);
		Tint(AddCube(TEXT("AirUnit") + End, Corrugated, Unit + FVector(0.0f, 0.0f, 70.0f), FVector(220.0f, 300.0f, 140.0f), 0.0f, true, true),
			FLinearColor(0.62f, 0.64f, 0.66f));
		for (const float Fan : {-1.0f, 1.0f})
		{
			Tint(AddDisc(FString::Printf(TEXT("AirFan%s%d"), *End, Fan > 0.0f ? 1 : 0), FlatMaterial, Unit + FVector(0.0f, Fan * 70.0f, 140.0f), 110.0f, 6.0f, false),
				FLinearColor(0.08f, 0.08f, 0.09f));
		}
		UStaticMeshComponent* Stripe = AddCube(TEXT("AirStripe") + End, GlowMaterial, Unit + FVector(-X * 112.0f, 0.0f, 40.0f), FVector(4.0f, 260.0f, 10.0f), 0.0f, false);
		Stripe->SetCastShadow(false);
		Tint(Stripe, Magenta, 2.6f);
		for (const float Y : {-1.0f, 1.0f})
		{
			const FString Name = FString::Printf(TEXT("Vent%s%s"), *End, Y < 0.0f ? TEXT("S") : TEXT("N"));
			const FVector At(X * 1250.0f, Y * 1500.0f, 0.0f);
			Tint(AddDisc(Name, Corrugated, At, 150.0f, 130.0f), FLinearColor(0.5f, 0.52f, 0.55f));
			AddDisc(Name + TEXT("Cap"), SteelDark, At + FVector(0.0f, 0.0f, 150.0f), 190.0f, 18.0f, false);
			AddDisc(Name + TEXT("Neck"), SteelDark, At + FVector(0.0f, 0.0f, 130.0f), 60.0f, 20.0f, false);
		}
	}
	// Hazard stripes where each lane meets the ends.
	for (const float X : {-1.0f, 1.0f})
	{
		for (int32 Stripe = 0; Stripe < 7; ++Stripe)
		{
			Tint(AddCube(FString::Printf(TEXT("Hazard%s%d"), X < 0.0f ? TEXT("R") : TEXT("B"), Stripe), PaintMaterial,
				FVector(X * (DuelHalf - 50.0f), -900.0f + Stripe * 300.0f, 0.6f), FVector(60.0f, 140.0f, 1.0f), 45.0f, false),
				Stripe % 2 ? FLinearColor(0.05f, 0.05f, 0.05f) : Amber);
		}
	}

	// ---- The parapet: low walls to look at with a neon rail, an unseen wall up to ball height.
	const FVector Corners[] = {{-DuelHalf, -DuelHalf, 0.0f}, {DuelHalf, -DuelHalf, 0.0f}, {DuelHalf, DuelHalf, 0.0f}, {-DuelHalf, DuelHalf, 0.0f}};
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const FVector From = Corners[Index];
		const FVector To = Corners[(Index + 1) % 4];
		const FVector Span = To - From;
		const FVector Out = ((From + To) * 0.5f).GetSafeNormal2D();
		Tint(AddCube(FString::Printf(TEXT("WallParapet%d"), Index), Concrete, (From + To) * 0.5f + Out * 40.0f + FVector(0.0f, 0.0f, 45.0f),
			FVector(Span.Size2D() + 160.0f, 80.0f, 90.0f), DuelYawOf(Span), true), FLinearColor(0.22f, 0.23f, 0.26f));
		AddInvisibleWall(FString::Printf(TEXT("ParapetWall%d"), Index), From, To, 400.0f);
		UStaticMeshComponent* Rail = AddCube(FString::Printf(TEXT("ParapetNeon%d"), Index), GlowMaterial, (From + To) * 0.5f + Out * 4.0f + FVector(0.0f, 0.0f, 92.0f),
			FVector(Span.Size2D(), 6.0f, 6.0f), DuelYawOf(Span), false);
		Rail->SetCastShadow(false);
		Tint(Rail, Index % 2 ? Magenta : Cyan, 2.6f);
	}
	// Floodlights in the corners.
	for (const float X : {-1.0f, 1.0f})
	{
		for (const float Y : {-1.0f, 1.0f})
		{
			const FString Name = FString::Printf(TEXT("Flood%s%s"), X < 0.0f ? TEXT("R") : TEXT("B"), Y < 0.0f ? TEXT("S") : TEXT("N"));
			const FVector At(X * (DuelHalf + 150.0f), Y * (DuelHalf + 150.0f), 0.0f);
			AddPiece(nullptr, Name, Flood, nullptr, At, FVector(1.0f), FRotator(0.0f, DuelYawOf(-At), 0.0f), false);
			SideLights.Add(DuelAddLight(this, SceneRoot, Name + TEXT("Light"), At * 0.8f + FVector(0.0f, 0.0f, 650.0f), FLinearColor(0.85f, 0.9f, 1.0f),
				4200.0f, 2800.0f));
		}
	}
	SideLights.Add(DuelAddLight(this, SceneRoot, TEXT("LightPad"), FVector(0.0f, 0.0f, 500.0f), FLinearColor(1.0f, 0.75f, 0.45f), 1800.0f, 1500.0f));
	for (const float Y : {-1.0f, 1.0f})
	{
		SideLights.Add(DuelAddLight(this, SceneRoot, Y < 0.0f ? TEXT("LightLaneS") : TEXT("LightLaneN"), FVector(0.0f, Y * 1350.0f, 400.0f), Cyan, 1400.0f, 1400.0f));
	}

	// ---- The city at night all round, its towers rising past the roof, a lit sign on each side, and stars.
	for (const float Y : {-1.0f, 1.0f})
	{
		const FString Side = Y < 0.0f ? TEXT("S") : TEXT("N");
		AddPiece(nullptr, TEXT("CityTower") + Side, TowerBody, nullptr, FVector(0.0f, Y * 3500.0f, -3200.0f), FVector(0.9f), FRotator(0.0f, 45.0f * Y, 0.0f), false);
		AddPiece(nullptr, TEXT("CityTowerLit") + Side, Tower, nullptr, FVector(0.0f, Y * 3500.0f, -3200.0f), FVector(0.9f), FRotator(0.0f, 45.0f * Y, 0.0f), false, false);
		for (const float X : {-1.0f, 1.0f})
		{
			const FString Name = FString::Printf(TEXT("CityGrid%s%s"), *Side, X < 0.0f ? TEXT("R") : TEXT("B"));
			AddPiece(nullptr, Name, GridBody, nullptr, FVector(X * 2700.0f, Y * 3000.0f, -3300.0f), FVector(0.8f), FRotator(0.0f, 90.0f * X, 0.0f), false);
			AddPiece(nullptr, Name + TEXT("Lit"), GridLit, nullptr, FVector(X * 2700.0f, Y * 3000.0f, -3300.0f), FVector(0.8f), FRotator(0.0f, 90.0f * X, 0.0f),
				false, false);
		}
	}
	for (const float X : {-1.0f, 1.0f})
	{
		// Behind each end, a lower block whose lit windows show below the roof's edge.
		AddPiece(nullptr, X < 0.0f ? TEXT("CityEndR") : TEXT("CityEndB"), GridBody, nullptr, FVector(X * 3300.0f, 0.0f, -4600.0f), FVector(0.85f),
			FRotator(0.0f, X < 0.0f ? 90.0f : -90.0f, 0.0f), false);
		AddPiece(nullptr, X < 0.0f ? TEXT("CityEndLitR") : TEXT("CityEndLitB"), GridLit, nullptr, FVector(X * 3300.0f, 0.0f, -4600.0f), FVector(0.85f),
			FRotator(0.0f, X < 0.0f ? 90.0f : -90.0f, 0.0f), false, false);
	}
	// Stars: the same pattern over both ends (mirrored), high in the dome.
	FRandomStream Stars(1116);
	for (int32 Index = 0; Index < 40; ++Index)
	{
		const float Yaw = Stars.FRandRange(-80.0f, 80.0f);
		const float Pitch = Stars.FRandRange(18.0f, 70.0f);
		const FVector Dir = FRotator(Pitch, Yaw, 0.0f).Vector();
		for (const float X : {-1.0f, 1.0f})
		{
			const FVector At = FVector(Dir.X * X, Dir.Y, Dir.Z) * 3900.0f;
			UStaticMeshComponent* Star = AddCube(FString::Printf(TEXT("Star%d%s"), Index, X < 0.0f ? TEXT("R") : TEXT("B")), GlowMaterial, At,
				FVector(10.0f + (Index % 3) * 6.0f), 0.0f, false);
			Star->SetCastShadow(false);
			Star->bHiddenInSceneCapture = true;
			Tint(Star, FLinearColor(0.85f, 0.9f, 1.0f), 4.0f);
		}
	}
	BuildDetailPass();
	AddSkyDome(4300.0f);
}

AChaosImpactDuelStage::FDuelLook AChaosImpactDuelRooftopStage::GetArenaLook() const
{
	FDuelLook Look;
	Look.SunColor = FLinearColor(0.55f, 0.66f, 1.0f);
	Look.SunScale = 0.32f;
	Look.SkyLightScale = 0.45f;
	Look.FogColor = FLinearColor(0.09f, 0.07f, 0.16f, 1.0f);
	Look.FogStart = 9000.0f;
	return Look;
}

AChaosImpactDuelStage::FDuelSky AChaosImpactDuelRooftopStage::GetSky() const
{
	FDuelSky Sky;
	Sky.Zenith = FLinearColor(0.002f, 0.003f, 0.01f);
	Sky.Horizon = FLinearColor(0.045f, 0.022f, 0.065f);
	Sky.Ground = FLinearColor(0.01f, 0.008f, 0.015f);
	Sky.SunDir = FVector(0.0f, 1.0f, 0.4f);
	Sky.SunColor = FLinearColor(0.7f, 0.78f, 0.95f);
	Sky.SunSize = 0.18f;
	Sky.SunGlow = 0.08f;
	Sky.Brightness = 1.0f;
	Sky.Haze = 0.35f;
	return Sky;
}

#include "ChaosImpactSnowStage.h"

#include "ChaosImpact.h"
#include "ChaosImpactBall.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactSfx.h"
#include "ChaosImpactStageDecor.h"
#include "Components/BoxComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraFunctionLibrary.h"
#include "UObject/ConstructorHelpers.h"

namespace SnowStage
{
	/** The frozen pond: a step down from the veranda (low enough to step back up anywhere). */
	constexpr float PondFloorZ = -20.0f;
	constexpr float VerandaZ = 0.0f;
	constexpr float BridgeCrownZ = 28.0f;
	/** The sanctuary's white plaster walls (low enough to see over, and so not to shade the veranda). */
	constexpr float WallHeight = 300.0f;
	/** The wind's lanes on the floor: how far apart across the wind the two crossing the pond and the two outside it run. */
	constexpr float WindLaneInner = 1000.0f;
	constexpr float WindLaneOuter = 2550.0f;
	constexpr float WindLaneWidth = 700.0f;

	const FVector QuarterSpawnOffsets[] =
	{
		FVector(2780.0f, 0.0f, VerandaZ),         // wooden veranda behind the Taiko bridge
		FVector(2320.0f, 1820.0f, VerandaZ),      // corner veranda sheltered by the folding screen
		FVector(1220.0f, -520.0f, PondFloorZ)     // open ice pond beside the bridge
	};

	const FVector QuarterBallOffsets[] =
	{
		FVector(2480.0f, 920.0f, VerandaZ),       // outer veranda flank pad
		FVector(960.0f, 0.0f, PondFloorZ)         // frozen pond pad in front of the bridge
	};

	FVector Turn(const FVector& Offset, const int32 Quarter)
	{
		return FRotator(0.0f, 90.0f * Quarter, 0.0f).RotateVector(Offset);
	}

	FVector Spread(const FVector& Layout)
	{
		return FVector(Layout.X * AChaosImpactSnowStage::LayoutScale, Layout.Y * AChaosImpactSnowStage::LayoutScale, Layout.Z);
	}
}

FVector AChaosImpactSnowStage::GetWindDirectionVector(const int32 WindDir)
{
	switch (WindDir & 3)
	{
	case 0: return FVector(1.0f, 0.0f, 0.0f);
	case 1: return FVector(0.0f, 1.0f, 0.0f);
	case 2: return FVector(-1.0f, 0.0f, 0.0f);
	default: return FVector(0.0f, -1.0f, 0.0f);
	}
}

AChaosImpactSnowStage::AChaosImpactSnowStage()
{
	CrashBallStartOffset = FVector(0, 0, 16);
	Team0GoalOffset = FVector(-2750, 0, 0);
	Team1GoalOffset = FVector(2750, 0, 0);
	// クラッシュボール: the goals (pedestals) at opposite corners (the ground round them is cleared), and the ways round to them.
	SetCrashDiagonalGoals(FVector(-2100, -2550, 0), FVector(2100, 2550, 0), {FVector(150, 150, 16), FVector(150, 750, -20), FVector(1050, 1650, -20), FVector(1650, 2100, 0)}, {FVector(-150, -150, 16), FVector(-150, -750, -20), FVector(-1050, -1650, -20), FVector(-1650, -2100, 0)});
	CrashBallExtraBallOffsets = {FVector(-900, 500, SnowStage::PondFloorZ), FVector(900, -500, SnowStage::PondFloorZ), FVector(-2200, 600, 0),
		FVector(2200, -600, 0)};
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicateMovement(false);
	SetNetUpdateFrequency(10.0f);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	QuarterColors = {
		FLinearColor(0.92f, 0.16f, 0.14f),   // Vermilion (North / +X)
		FLinearColor(0.12f, 0.72f, 0.98f),   // Ice Cyan (East / +Y)
		FLinearColor(0.98f, 0.72f, 0.14f),   // Amber Gold (South / -X)
		FLinearColor(0.18f, 0.85f, 0.52f)    // Pine Jade (West / -Y)
	};

	// Central Wind-Dial Island ball pad + 2 per quarter = 9 ball pads.
	BallPointOffsets.Add(FVector(0.0f, 0.0f, 16.0f));
	for (int32 Quarter = 0; Quarter < 4; ++Quarter)
	{
		for (const FVector& Offset : SnowStage::QuarterSpawnOffsets)
		{
			SpawnPointOffsets.Add(SnowStage::Spread(SnowStage::Turn(Offset, Quarter)));
		}
		for (const FVector& Offset : SnowStage::QuarterBallOffsets)
		{
			BallPointOffsets.Add(SnowStage::Spread(SnowStage::Turn(Offset, Quarter)));
		}
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Box(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Chamfer(TEXT("/Game/LevelPrototyping/Meshes/SM_ChamferCube.SM_ChamferCube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Game/LevelPrototyping/Meshes/SM_Cylinder.SM_Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Ring(
		TEXT("/Game/LevelPrototyping/Interactable/JumpPad/Assets/Meshes/SM_CircularBand.SM_CircularBand"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Flat(TEXT("/Game/LevelPrototyping/Materials/M_FlatCol.M_FlatCol"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Glowing(TEXT("/Game/ChaosImpact/Versus/M_StageGlow.M_StageGlow"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Planks(TEXT("/Game/ChaosImpact/Versus/Splash/M_CI_Planks.M_CI_Planks"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PaleStone(
		TEXT("/Game/ChaosImpact/solo/Stage2/Materials/MI_Stone_Pale.MI_Stone_Pale"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DarkStone(
		TEXT("/Game/ChaosImpact/solo/Stage2/Materials/MI_Stone_Dark.MI_Stone_Dark"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Gold(
		TEXT("/Game/ChaosImpact/solo/Stage2/Materials/MI_Gold.MI_Gold"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Paint(TEXT("/Game/ChaosImpact/Versus/Splash/M_CI_GlossPaint.M_CI_GlossPaint"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FieldSoft(
		TEXT("/Game/ChaosImpact/solo/Stage2/Materials/MI_Field_TealSoft.MI_Field_TealSoft"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Pine(
		TEXT("/Game/ChaosImpact/solo/Stage14/Materials/MI_Pine.MI_Pine"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Bark(
		TEXT("/Game/ChaosImpact/solo/Stage14/Materials/MI_PineBark.MI_PineBark"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> WarnMat(TEXT("/Game/ChaosImpact/FX/Kit/M_CIFX_Warn.M_CIFX_Warn"));

	BoxMesh = Box.Object;
	ConeMesh = Cone.Object;
	ChamferMesh = Chamfer.Succeeded() ? Chamfer.Object : Box.Object;
	CylinderMesh = Cylinder.Object;
	RingMesh = Ring.Object;
	FlatMaterial = Flat.Object;
	GlowMaterial = Glowing.Succeeded() ? Glowing.Object : Flat.Object;
	PlanksMaterial = Planks.Succeeded() ? Planks.Object : nullptr;
	PaleStoneMaterial = PaleStone.Succeeded() ? PaleStone.Object : nullptr;
	DarkStoneMaterial = DarkStone.Succeeded() ? DarkStone.Object : nullptr;
	GoldMaterial = Gold.Succeeded() ? Gold.Object : nullptr;
	GlossPaintMaterial = Paint.Succeeded() ? Paint.Object : nullptr;
	FieldSoftMaterial = FieldSoft.Succeeded() ? FieldSoft.Object : GlowMaterial;
	PineMaterial = Pine.Succeeded() ? Pine.Object : nullptr;
	BarkMaterial = Bark.Succeeded() ? Bark.Object : nullptr;
	PlaneMesh = Plane.Object;
	WarnMaterial = WarnMat.Succeeded() ? WarnMat.Object : nullptr;

	BuildFrozenPondAndCenter();

	for (int32 Quarter = 0; Quarter < 4; ++Quarter)
	{
		BuildQuarter(Quarter);
		BuildWinterScenery(Quarter);
	}

	// Crisp winter atmosphere grading.
	GradeVolume = CreateDefaultSubobject<UBoxComponent>(TEXT("GradeVolume"));
	GradeVolume->SetupAttachment(SceneRoot);
	GradeVolume->SetBoxExtent(FVector(15000.0f, 15000.0f, 6500.0f));
	GradeVolume->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GradeVolume->SetGenerateOverlapEvents(false);
	GradeVolume->SetHiddenInGame(true);

	Grade = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Grade"));
	Grade->SetupAttachment(GradeVolume);
	Grade->bUnbound = false;
	FPostProcessSettings& Look = Grade->Settings;
	Look.bOverride_ColorSaturation = true;
	Look.ColorSaturation = FVector4(1.08f, 1.1f, 1.14f, 1.0f);
	Look.bOverride_ColorContrast = true;
	Look.ColorContrast = FVector4(1.05f, 1.05f, 1.07f, 1.0f);
	Look.bOverride_BloomIntensity = true;
	Look.BloomIntensity = 0.6f;
	Look.bOverride_VignetteIntensity = true;
	Look.VignetteIntensity = 0.26f;
	Look.bOverride_WhiteTemp = true;
	Look.WhiteTemp = 5800.0f;
	ApplyLookUpgrade();
	BuildDetailPass();
}

void AChaosImpactSnowStage::BuildFrozenPondAndCenter()
{
	using SnowStage::PondFloorZ;
	// Deep dark-blue lake bed beneath the ice and the main frozen pond slab at Z = PondFloorZ (-60).
	AddBox(TEXT("LakeBed"), DarkTimber, FVector(0.0f, 0.0f, PondFloorZ - 95.0f), FVector(4400.0f, 4400.0f, 50.0f), 0.0f, false);
	AddBox(TEXT("FrozenPondMain"), Ice, FVector(0.0f, 0.0f, PondFloorZ - 30.0f), FVector(3800.0f, 3800.0f, 60.0f), 0.0f, true);

	// Frost rings embedded in the ice around the center.
	AddRing(TEXT("PondFrostOuter"), Glow, FVector(0.0f, 0.0f, PondFloorZ + 0.8f), 1320.0f, 4.0f);
	AddRing(TEXT("PondFrostInner"), Glow, FVector(0.0f, 0.0f, PondFloorZ + 1.0f), 780.0f, 3.5f);

	// Central Wind-Dial Island (0 cm, a step above the pond) with 4 wide step-ramps and a central dais (16 cm).
	AddCylinder(TEXT("CenterIslandBase"), SnowStone, FVector(0.0f, 0.0f, PondFloorZ), 940.0f, -PondFloorZ, true);
	AddCylinder(TEXT("CenterIslandDais"), GoldTrim, FVector(0.0f, 0.0f, 0.0f), 460.0f, 16.0f, true);
	AddRing(TEXT("CenterIslandGoldRing"), GoldTrim, FVector(0.0f, 0.0f, 16.8f), 225.0f, 4.5f);
	AddRing(TEXT("CenterIslandRuneRing"), Glow, FVector(0.0f, 0.0f, 1.0f), 450.0f, 4.0f);

	// Four directional compass arrows inlaid on the central island floor (N, E, S, W).
	for (int32 Dir = 0; Dir < 4; ++Dir)
	{
		const FVector Out = GetWindDirectionVector(Dir);
		UStaticMeshComponent* Arrow = AddBox(FString::Printf(TEXT("CompassArrow%d"), Dir), AccentGlow + Dir,
			Out * 330.0f + FVector(0.0f, 0.0f, 1.8f), FVector(160.0f, 34.0f, 2.4f), 90.0f * Dir, false);
		CompassArrows.Add(Arrow);
	}

	// Overhead Wind-Vane ring floating high above the central island (Z = 1080) so it never blocks balls or sightlines.
	WindVaneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("WindVaneRoot"));
	WindVaneRoot->SetupAttachment(SceneRoot);
	WindVaneRoot->SetRelativeLocation(FVector(0.0f, 0.0f, 1080.0f));
	AddPart(WindVaneRoot, TEXT("WindVaneRing"), GoldTrim, RingMesh.Get(), FVector::ZeroVector,
		FVector(420.0f * 100.0f / 70.0f, 420.0f * 100.0f / 70.0f, 16.0f * 100.0f / 13.0f), FRotator::ZeroRotator, false);
	AddPart(WindVaneRoot, TEXT("WindVaneShaft"), Glow, BoxMesh.Get(), FVector(120.0f, 0.0f, 0.0f),
		FVector(620.0f, 28.0f, 18.0f), FRotator::ZeroRotator, false);
	AddPart(WindVaneRoot, TEXT("WindVaneTip"), AccentGlow, ConeMesh.Get(), FVector(450.0f, 0.0f, 0.0f),
		FVector(90.0f, 90.0f, 160.0f), FRotator(-90.0f, 0.0f, 0.0f), false);

	// Group of translucent wind-ribbon streamers that orient with WindDirectionIndex and surge across the pond.
	WindStreamerGroup = CreateDefaultSubobject<USceneComponent>(TEXT("WindStreamerGroup"));
	WindStreamerGroup->SetupAttachment(SceneRoot);
	WindStreamerGroup->SetRelativeLocation(FVector(0.0f, 0.0f, 110.0f));
	for (int32 Index = 0; Index < 8; ++Index)
	{
		const float Y = -1400.0f + Index * 400.0f;
		const float X = (Index % 2 == 0) ? -600.0f : 600.0f;
		UStaticMeshComponent* Streamer = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("WindStreamer%d"), Index));
		Streamer->SetupAttachment(WindStreamerGroup);
		Streamer->SetStaticMesh(BoxMesh.Get());
		Streamer->SetMaterial(0, FieldSoftMaterial.Get());
		Streamer->SetRelativeLocation(FVector(X, Y, (Index % 3) * 45.0f));
		Streamer->SetRelativeScale3D(FVector(780.0f, 18.0f, 3.0f) / 100.0f);
		Streamer->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Streamer->SetCastShadow(false);
		Streamer->SetVisibility(false);
		WindStreamers.Add(Streamer);
	}

	// The wind's lanes on the floor, turned to the way it will blow: pale blue arrows (the boss's ground warning in the
	// colour of ice) racing downwind, filling from the upwind side while it is coming. Two cross the pond (a lane for
	// the veranda each side and one for the pond between, each lying on its own floor) and two run along the verandas.
	WindLaneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("WindLaneRoot"));
	WindLaneRoot->SetupAttachment(SceneRoot);
	const auto AddLane = [this](const FString& Name, const float FromX, const float ToX, const float Y, const float Z, const int32 Stage)
	{
		UStaticMeshComponent* Lane = CreateDefaultSubobject<UStaticMeshComponent>(*Name);
		Lane->SetupAttachment(WindLaneRoot);
		Lane->SetStaticMesh(PlaneMesh.Get());
		if (WarnMaterial)
		{
			Lane->SetMaterial(0, WarnMaterial.Get());
		}
		Lane->SetRelativeLocation(FVector((FromX + ToX) * 0.5f, Y, Z));
		Lane->SetRelativeScale3D(FVector((ToX - FromX) / 100.0f, SnowStage::WindLaneWidth / 100.0f, 1.0f));
		Lane->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Lane->SetCastShadow(false);
		Lane->SetGenerateOverlapEvents(false);
		Lane->SetVisibility(false);
		WindLanes.Add(Lane);
		WindLaneStages.Add(Stage);
		WindLaneAspects.Add((ToX - FromX) / SnowStage::WindLaneWidth);
	};
	constexpr float PondEdge = 1900.0f;
	constexpr float VerandaEnd = 3240.0f;
	for (const float Side : {-1.0f, 1.0f})
	{
		const FString Tag = Side > 0.0f ? TEXT("L") : TEXT("R");
		const float Y = Side * SnowStage::WindLaneInner;
		AddLane(TEXT("WindLaneUp") + Tag, -VerandaEnd, -PondEdge - 40.0f, Y, 3.0f, 0);
		AddLane(TEXT("WindLanePond") + Tag, -PondEdge + 20.0f, PondEdge - 20.0f, Y, PondFloorZ + 3.0f, 1);
		AddLane(TEXT("WindLaneDown") + Tag, PondEdge + 40.0f, VerandaEnd, Y, 3.0f, 2);
		const float OuterEnd = BevelLine - SnowStage::WindLaneOuter - SnowStage::WindLaneWidth * 0.5f - 120.0f;
		AddLane(TEXT("WindLaneOuter") + Tag, -OuterEnd, OuterEnd, Side * SnowStage::WindLaneOuter, 3.0f, -1);
	}
}

void AChaosImpactSnowStage::BuildStoneLantern(const FString& Name, const FVector& Location, const uint8 GlowPaint)
{
	// Traditional Yukimi stone lantern (雪見灯籠): pedestal, shaft, fire-box, and broad snow-laden roof cap.
	AddCylinder(Name + TEXT("Base"), SnowStone, Location, 150.0f, 36.0f, true);
	AddCylinder(Name + TEXT("Shaft"), DarkTimber, Location + FVector(0.0f, 0.0f, 36.0f), 86.0f, 84.0f, true);
	AddBox(Name + TEXT("FireBox"), GlowPaint, Location + FVector(0.0f, 0.0f, 148.0f), FVector(84.0f, 84.0f, 56.0f), 0.0f, true);
	AddCylinder(Name + TEXT("Roof"), DarkTimber, Location + FVector(0.0f, 0.0f, 176.0f), 210.0f, 24.0f, true);
	AddCylinder(Name + TEXT("SnowCap"), SnowStone, Location + FVector(0.0f, 0.0f, 200.0f), 196.0f, 18.0f, false);
	AddCylinder(Name + TEXT("Finial"), GoldTrim, Location + FVector(0.0f, 0.0f, 218.0f), 36.0f, 22.0f, false);
}

void AChaosImpactSnowStage::BuildQuarter(const int32 Quarter)
{
	using SnowStage::PondFloorZ;
	using SnowStage::VerandaZ;
	using SnowStage::BridgeCrownZ;
	using SnowStage::WallHeight;
	constexpr float Half = LayoutHalfExtent;
	const FString Q = FString::Printf(TEXT("_Q%d"), Quarter);
	const float Turned = 90.0f * Quarter;
	const uint8 AccentHere = Accent + Quarter;
	const uint8 DarkHere = AccentDark + Quarter;
	const uint8 GlowHere = AccentGlow + Quarter;
	const uint8 NextAccent = Accent + (Quarter + 1) % 4;
	const uint8 NextGlow = AccentGlow + (Quarter + 1) % 4;

	const auto At = [Quarter](const float X, const float Y, const float Z) { return SnowStage::Turn(FVector(X, Y, Z), Quarter); };
	const auto Box = [&](const TCHAR* Name, const uint8 Paint, const FVector& Location, const FVector& Size, const float Yaw,
		const bool bCollision, const bool bChamfer = false)
	{
		return AddBox(FString(Name) + Q, Paint, SnowStage::Turn(Location, Quarter), Size, Yaw + Turned, bCollision, bChamfer);
	};
	const auto Ramp = [&](const TCHAR* Name, const uint8 Paint, const FVector& Low, const FVector& High, const float Width,
		const uint8 Edge)
	{
		return AddRamp(FString(Name) + Q, Paint, SnowStage::Turn(Low, Quarter), SnowStage::Turn(High, Quarter), Width, Edge);
	};

	const float Diagonal = BevelLine / UE_SQRT_2;
	const FVector CornerDir = FVector(1.0f, 0.0f, 0.0f).RotateAngleAxis(45.0f, FVector::UpVector);

	// ---- Outer wooden Engawa veranda (Z = 0) & octagonal sanctuary walls ----------------------------------------
	Box(TEXT("VerandaSide"), Veranda, FVector(2550.0f, 0.0f, -40.0f), FVector(1500.0f, 3600.0f, 80.0f), 0.0f, true);
	Box(TEXT("VerandaCorner"), Veranda, FVector(2000.0f, 2000.0f, -40.0f), FVector(1440.0f, 2600.0f, 80.0f), 45.0f, true);
	// Snow-stone kerb along the inner edge of the veranda (leaving openings for the Taiko bridge and corner ramp).
	Box(TEXT("VerandaKerbL"), SnowStone, FVector(1810.0f, -820.0f, 6.0f), FVector(50.0f, 1080.0f, 12.0f), 0.0f, false);
	Box(TEXT("VerandaKerbR"), SnowStone, FVector(1810.0f, 820.0f, 6.0f), FVector(50.0f, 1080.0f, 12.0f), 0.0f, false);

	// Outer castle-garden walls with snow-topped roof tiles and warm glowing paper-screen windows.
	Box(TEXT("OuterWall"), Wall, FVector(Half + 30.0f, 0.0f, WallHeight * 0.5f), FVector(60.0f, 3460.0f, WallHeight), 0.0f, true);
	Box(TEXT("OuterWallFooting"), DarkTimber, FVector(Half - 2.0f, 0.0f, 35.0f), FVector(8.0f, 3440.0f, 70.0f), 0.0f, false);
	Box(TEXT("OuterWallGlowBand"), GlowHere, FVector(Half - 3.0f, 0.0f, 175.0f), FVector(6.0f, 3200.0f, 14.0f), 0.0f, false);
	Box(TEXT("OuterWallRoof"), DarkTimber, FVector(Half + 30.0f, 0.0f, WallHeight + 18.0f), FVector(170.0f, 3540.0f, 36.0f), 0.0f, false, true);
	Box(TEXT("OuterWallSnow"), SnowStone, FVector(Half + 30.0f, 0.0f, WallHeight + 42.0f), FVector(150.0f, 3520.0f, 14.0f), 0.0f, false, true);

	const FVector BevelMid = CornerDir * (Diagonal + 30.0f);
	Box(TEXT("BevelWall"), Wall, FVector(BevelMid.X, BevelMid.Y, WallHeight * 0.5f), FVector(60.0f, 2320.0f, WallHeight), 45.0f, true);
	const FVector BevelFace = CornerDir * (Diagonal - 3.0f);
	Box(TEXT("BevelWallFooting"), DarkTimber, FVector(BevelFace.X, BevelFace.Y, 35.0f), FVector(8.0f, 2300.0f, 70.0f), 45.0f, false);
	Box(TEXT("BevelWallGlow"), GlowHere, FVector(BevelFace.X, BevelFace.Y, 175.0f), FVector(6.0f, 2100.0f, 14.0f), 45.0f, false);
	Box(TEXT("BevelWallRoof"), DarkTimber, FVector(BevelMid.X, BevelMid.Y, WallHeight + 18.0f), FVector(170.0f, 2400.0f, 36.0f), 45.0f, false, true);
	Box(TEXT("BevelWallSnow"), SnowStone, FVector(BevelMid.X, BevelMid.Y, WallHeight + 42.0f), FVector(150.0f, 2380.0f, 14.0f), 45.0f, false, true);

	// ---- Center Wind-Dial Island step-ramp ----------------------------------------------------------------------
	Ramp(TEXT("CenterStepRamp"), SnowStone, FVector(560.0f, 0.0f, PondFloorZ), FVector(420.0f, 0.0f, 0.0f), 340.0f, GoldTrim);

	// ---- Arched Vermilion Taiko Bridge (太鼓橋) connecting the pond (-60) and veranda (0) -----------------------
	Ramp(TEXT("TaikoBridgeInner"), AccentHere, FVector(1280.0f, 0.0f, PondFloorZ), FVector(1560.0f, 0.0f, BridgeCrownZ), 460.0f, GoldTrim);
	Ramp(TEXT("TaikoBridgeOuter"), AccentHere, FVector(1840.0f, 0.0f, VerandaZ), FVector(1560.0f, 0.0f, BridgeCrownZ), 460.0f, GoldTrim);
	Box(TEXT("TaikoBridgeCrown"), AccentHere, FVector(1560.0f, 0.0f, BridgeCrownZ - 15.0f), FVector(120.0f, 460.0f, 30.0f), 0.0f, true);
	// Low vermilion railings and gold Giboshi finials on both sides of the bridge crown.
	for (const float Side : {-1.0f, 1.0f})
	{
		const FString SideTag = Side < 0.0f ? TEXT("L") : TEXT("R");
		const float RailY = Side * 238.0f;
		Box(*(TEXT("BridgeRail") + SideTag), AccentHere, FVector(1560.0f, RailY, BridgeCrownZ + 32.0f), FVector(540.0f, 28.0f, 44.0f), 0.0f, true, true);
		for (const float PostX : {1300.0f, 1560.0f, 1820.0f})
		{
			const float PostZ = (FMath::Abs(PostX - 1560.0f) < 20.0f) ? BridgeCrownZ : 0.0f;
			AddCylinder(FString::Printf(TEXT("BridgePost%s_%d"), *SideTag, FMath::RoundToInt(PostX)) + Q, DarkHere,
				At(PostX, RailY, PostZ), 44.0f, 76.0f, true);
			AddCylinder(FString::Printf(TEXT("BridgeGiboshi%s_%d"), *SideTag, FMath::RoundToInt(PostX)) + Q, GoldTrim,
				At(PostX, RailY, PostZ + 76.0f), 50.0f, 24.0f, false);
		}
	}

	// ---- Diagonal snow-stone ramp at the corner of the pond -----------------------------------------------------
	Ramp(TEXT("CornerPondRamp"), SnowStone, CornerDir * 1660.0f + FVector(0.0f, 0.0f, PondFloorZ),
		CornerDir * 2130.0f + FVector(0.0f, 0.0f, VerandaZ), 420.0f, GlowHere);

	// ---- Hexagonal Ice Crystal Pillar in the pond (bank-shot reflector) -----------------------------------------
	const FVector IcePillarAt = CornerDir * 1020.0f + FVector(0.0f, 0.0f, PondFloorZ);
	Box(TEXT("IcePillarA"), Crystal, IcePillarAt + FVector(0.0f, 0.0f, 145.0f), FVector(210.0f, 210.0f, 290.0f), 15.0f, true, true);
	Box(TEXT("IcePillarB"), Crystal, IcePillarAt + FVector(0.0f, 0.0f, 145.0f), FVector(210.0f, 210.0f, 290.0f), 60.0f, true, true);
	AddRing(TEXT("IcePillarGlowLow") + Q, Glow, IcePillarAt + FVector(0.0f, 0.0f, 80.0f), 118.0f, 10.0f);
	AddRing(TEXT("IcePillarGlowHigh") + Q, GlowHere, IcePillarAt + FVector(0.0f, 0.0f, 220.0f), 118.0f, 10.0f);
	Box(TEXT("IcePillarCap"), SnowStone, IcePillarAt + FVector(0.0f, 0.0f, 298.0f), FVector(190.0f, 190.0f, 16.0f), 45.0f, false, true);

	// ---- L-shaped Folding Screen Walls (屏風壁) on the outer veranda ---------------------------------------------
	Box(TEXT("ByobuScreenA"), DarkTimber, FVector(2180.0f, 1480.0f, 115.0f), FVector(520.0f, 56.0f, 230.0f), 0.0f, true, true);
	Box(TEXT("ByobuScreenB"), DarkTimber, FVector(1480.0f, 2180.0f, 115.0f), FVector(56.0f, 520.0f, 230.0f), 0.0f, true, true);
	Box(TEXT("ByobuPanelA"), AccentHere, FVector(2180.0f, 1480.0f, 115.0f), FVector(460.0f, 62.0f, 160.0f), 0.0f, false);
	Box(TEXT("ByobuPanelB"), NextAccent, FVector(1480.0f, 2180.0f, 115.0f), FVector(62.0f, 460.0f, 160.0f), 0.0f, false);
	Box(TEXT("ByobuGoldTopA"), GoldTrim, FVector(2180.0f, 1480.0f, 233.0f), FVector(526.0f, 64.0f, 8.0f), 0.0f, false);
	Box(TEXT("ByobuGoldTopB"), GoldTrim, FVector(1480.0f, 2180.0f, 233.0f), FVector(64.0f, 526.0f, 8.0f), 0.0f, false);
	Box(TEXT("ByobuGlowA"), GlowHere, FVector(2180.0f, 1480.0f, 115.0f), FVector(440.0f, 66.0f, 18.0f), 0.0f, false);
	Box(TEXT("ByobuGlowB"), NextGlow, FVector(1480.0f, 2180.0f, 115.0f), FVector(66.0f, 440.0f, 18.0f), 0.0f, false);

	// Jumpable snow-mound cover blocks and stone lanterns along the veranda.
	Box(TEXT("SnowMoundL"), SnowStone, FVector(2260.0f, -840.0f, 45.0f), FVector(340.0f, 90.0f, 90.0f), -25.0f, true, true);
	Box(TEXT("SnowMoundR"), SnowStone, FVector(2260.0f, 840.0f, 45.0f), FVector(340.0f, 90.0f, 90.0f), 25.0f, true, true);
	BuildStoneLantern(TEXT("VerandaLanternA") + Q, At(2650.0f, -1350.0f, 0.0f), GlowHere);
	BuildStoneLantern(TEXT("VerandaLanternB") + Q, At(2650.0f, 1350.0f, 0.0f), GlowHere);
}

void AChaosImpactSnowStage::BuildWinterScenery(const int32 Quarter)
{
	// Beyond 5900 units so the opening camera sweep never clips into trees or castle towers.
	const FString Q = FString::Printf(TEXT("_Q%d"), Quarter);
	const float Turned = 90.0f * Quarter;
	const uint8 AccentHere = Accent + Quarter;
	const uint8 GlowHere = AccentGlow + Quarter;

	// Snow-covered terrace outside the wall.
	AddPart(SceneRoot, TEXT("OuterSnowField") + Q, SnowStone, BoxMesh.Get(), SnowStage::Turn(FVector(7200.0f, 0.0f, -60.0f), Quarter),
		FVector(3200.0f, 12000.0f, 100.0f), FRotator(0.0f, Turned, 0.0f), false);

	// Three-tiered Japanese Castle Yagura Pagoda on the outer corner (7400, 7400).
	const FVector PagodaAt = SnowStage::Turn(FVector(7400.0f, 7400.0f, 0.0f), Quarter);
	AddPart(SceneRoot, TEXT("PagodaStoneBase") + Q, DarkTimber, BoxMesh.Get(), PagodaAt + FVector(0.0f, 0.0f, 180.0f),
		FVector(1500.0f, 1500.0f, 360.0f), FRotator(0.0f, Turned + 45.0f, 0.0f), false);
	for (int32 Tier = 0; Tier < 3; ++Tier)
	{
		const float Width = 1220.0f - Tier * 240.0f;
		const float Z = 360.0f + Tier * 380.0f;
		AddPart(SceneRoot, FString::Printf(TEXT("PagodaWall%d"), Tier) + Q, SnowStone, BoxMesh.Get(),
			PagodaAt + FVector(0.0f, 0.0f, Z + 150.0f), FVector(Width, Width, 300.0f), FRotator(0.0f, Turned + 45.0f, 0.0f), false);
		AddPart(SceneRoot, FString::Printf(TEXT("PagodaRoof%d"), Tier) + Q, DarkTimber, BoxMesh.Get(),
			PagodaAt + FVector(0.0f, 0.0f, Z + 320.0f), FVector(Width + 320.0f, Width + 320.0f, 50.0f), FRotator(0.0f, Turned + 45.0f, 0.0f), false);
		AddPart(SceneRoot, FString::Printf(TEXT("PagodaSnow%d"), Tier) + Q, SnowStone, BoxMesh.Get(),
			PagodaAt + FVector(0.0f, 0.0f, Z + 352.0f), FVector(Width + 280.0f, Width + 280.0f, 20.0f), FRotator(0.0f, Turned + 45.0f, 0.0f), false);
		AddPart(SceneRoot, FString::Printf(TEXT("PagodaWindow%d"), Tier) + Q, GlowHere, BoxMesh.Get(),
			PagodaAt + FVector(0.0f, 0.0f, Z + 160.0f), FVector(Width + 12.0f, Width * 0.55f, 44.0f), FRotator(0.0f, Turned + 45.0f, 0.0f), false);
	}
	AddPart(SceneRoot, TEXT("PagodaSpire") + Q, GoldTrim, CylinderMesh.Get(), PagodaAt + FVector(0.0f, 0.0f, 1500.0f),
		FVector(60.0f, 60.0f, 360.0f), FRotator::ZeroRotator, false);

	// Vermilion Torii gate and steaming outdoor hot-spring bath (露天風呂) behind the side wall.
	const FVector ToriiAt = SnowStage::Turn(FVector(6300.0f, 0.0f, 0.0f), Quarter);
	for (const float Side : {-420.0f, 420.0f})
	{
		AddPart(SceneRoot, FString::Printf(TEXT("ToriiPillar_%d"), Side < 0 ? 0 : 1) + Q, AccentHere, CylinderMesh.Get(),
			ToriiAt + SnowStage::Turn(FVector(0.0f, Side, 0.0f), Quarter), FVector(84.0f, 84.0f, 680.0f), FRotator::ZeroRotator, false);
	}
	AddPart(SceneRoot, TEXT("ToriiKasagi") + Q, AccentHere, BoxMesh.Get(), ToriiAt + FVector(0.0f, 0.0f, 700.0f),
		FVector(120.0f, 1180.0f, 60.0f), FRotator(0.0f, Turned, 0.0f), false);
	AddPart(SceneRoot, TEXT("ToriiSnow") + Q, SnowStone, BoxMesh.Get(), ToriiAt + FVector(0.0f, 0.0f, 738.0f),
		FVector(110.0f, 1160.0f, 18.0f), FRotator(0.0f, Turned, 0.0f), false);
	AddPart(SceneRoot, TEXT("ToriiNuki") + Q, AccentHere, BoxMesh.Get(), ToriiAt + FVector(0.0f, 0.0f, 540.0f),
		FVector(70.0f, 980.0f, 44.0f), FRotator(0.0f, Turned, 0.0f), false);

	// Outdoor hot-spring pool with rising steam ring.
	const FVector OnsenAt = SnowStage::Turn(FVector(6500.0f, -2200.0f, 0.0f), Quarter);
	AddCylinder(TEXT("OnsenRockRim") + Q, DarkTimber, FVector(6500.0f, -2200.0f, -10.0f), 960.0f, 55.0f, false)
		->SetRelativeLocation(OnsenAt + FVector(0.0f, 0.0f, -10.0f));
	AddCylinder(TEXT("OnsenWater") + Q, Glow, FVector(6500.0f, -2200.0f, 20.0f), 820.0f, 30.0f, false)
		->SetRelativeLocation(OnsenAt + FVector(0.0f, 0.0f, 20.0f));
	UStaticMeshComponent* Steam = AddRing(TEXT("OnsenSteam") + Q, Glow, FVector(6500.0f, -2200.0f, 120.0f), 320.0f, 10.0f);
	Steam->SetRelativeLocation(OnsenAt + FVector(0.0f, 0.0f, 120.0f));
	SteamRings.Add(Steam);

	// Snow-covered pine grove and distant white mountain peaks.
	const FVector PineLocations[] = {
		FVector(6200.0f, 1600.0f, 0.0f), FVector(6800.0f, 2500.0f, 0.0f),
		FVector(6400.0f, -3400.0f, 0.0f), FVector(7600.0f, -1400.0f, 0.0f)
	};
	for (int32 Tree = 0; Tree < UE_ARRAY_COUNT(PineLocations); ++Tree)
	{
		const FVector Foot = SnowStage::Turn(PineLocations[Tree], Quarter);
		AddPart(SceneRoot, FString::Printf(TEXT("PineTrunk%d"), Tree) + Q, DarkTimber, CylinderMesh.Get(),
			Foot, FVector(65.0f, 65.0f, 240.0f), FRotator::ZeroRotator, false);
		for (int32 Tier = 0; Tier < 3; ++Tier)
		{
			const float ConeW = 460.0f - Tier * 105.0f;
			UStaticMeshComponent* Foliage = AddPart(SceneRoot, FString::Printf(TEXT("PineCone%d_%d"), Tree, Tier) + Q,
				PineGreen, ConeMesh.Get(), Foot + FVector(0.0f, 0.0f, 320.0f + Tier * 190.0f),
				FVector(ConeW, ConeW, 310.0f - Tier * 40.0f), FRotator::ZeroRotator, false);
			if (PineMaterial)
			{
				Foliage->SetMaterial(0, PineMaterial);
			}
			AddPart(SceneRoot, FString::Printf(TEXT("PineSnow%d_%d"), Tree, Tier) + Q,
				SnowStone, ConeMesh.Get(), Foot + FVector(0.0f, 0.0f, 355.0f + Tier * 190.0f),
				FVector(ConeW * 0.88f, ConeW * 0.88f, 220.0f - Tier * 30.0f), FRotator::ZeroRotator, false);
		}
	}

	// Distant snow mountain peak on the horizon.
	AddPart(SceneRoot, TEXT("DistantPeak") + Q, Scenery, ConeMesh.Get(), SnowStage::Turn(FVector(10800.0f, -2600.0f, 1100.0f), Quarter),
		FVector(4600.0f, 4600.0f, 2600.0f), FRotator(0.0f, Turned + 20.0f, 0.0f), false);
}

UStaticMeshComponent* AChaosImpactSnowStage::AddPart(USceneComponent* Parent, const FString& Name, const uint8 Paint,
	UStaticMesh* Mesh, const FVector& Location, const FVector& Size, const FRotator& Rotation, const bool bCollision)
{
	UStaticMeshComponent* Block = CreateDefaultSubobject<UStaticMeshComponent>(*Name);
	Block->SetupAttachment(Parent ? Parent : SceneRoot.Get());
	Block->SetStaticMesh(Mesh ? Mesh : BoxMesh.Get());
	Block->SetRelativeLocation(Location);
	Block->SetRelativeRotation(Rotation);
	Block->SetRelativeScale3D(Size / 100.0f);
	if (bCollision)
	{
		Block->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Block->SetCollisionObjectType(ECC_WorldStatic);
		Block->SetCollisionResponseToAllChannels(ECR_Block);
		Block->CanCharacterStepUpOn = ECB_Yes;
	}
	else
	{
		Block->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Block->SetCastShadow(false);
	}
	Block->SetGenerateOverlapEvents(false);
	Block->bEditableWhenInherited = true;

	const bool bGlow = Paint == Glow || (Paint >= AccentGlow && Paint < AccentGlow + 4);
	UMaterialInterface* Surface = FlatMaterial.Get();
	if (bGlow)
	{
		Surface = GlowMaterial.Get();
	}
	else if (Paint == Veranda && PlanksMaterial)
	{
		Surface = PlanksMaterial.Get();
	}
	else if ((Paint == SnowStone || Paint == Scenery) && PaleStoneMaterial)
	{
		Surface = PaleStoneMaterial.Get();
	}
	else if (Paint == Wall && PaleStoneMaterial)
	{
		Surface = PaleStoneMaterial.Get();
	}
	else if (Paint == DarkTimber && DarkStoneMaterial)
	{
		Surface = DarkStoneMaterial.Get();
	}
	else if (Paint == GoldTrim && GoldMaterial)
	{
		Surface = GoldMaterial.Get();
	}
	else if (Paint == PineGreen && PineMaterial)
	{
		Surface = PineMaterial.Get();
	}
	else if (Paint == Ice)
	{
		// Matte (the gloss paint has no roughness to turn down, and its sun glint whited out the middle of the stage).
		Surface = FlatMaterial.Get();
	}
	else if (GlossPaintMaterial)
	{
		Surface = GlossPaintMaterial.Get();
	}
	Block->SetMaterial(0, Surface);
	Block->ComponentTags.Add(FName(*FString::Printf(TEXT("CIPaint%d"), Paint)));
	return Block;
}

UStaticMeshComponent* AChaosImpactSnowStage::AddBox(const FString& Name, const uint8 Paint, const FVector& Location,
	const FVector& Size, const float Yaw, const bool bCollision, const bool bChamfer)
{
	return AddPart(SceneRoot, Name, Paint, bChamfer ? ChamferMesh.Get() : BoxMesh.Get(), SnowStage::Spread(Location), SnowStage::Spread(Size),
		FRotator(0.0f, Yaw, 0.0f), bCollision);
}

UStaticMeshComponent* AChaosImpactSnowStage::AddCylinder(const FString& Name, const uint8 Paint, const FVector& Location,
	const float Diameter, const float Height, const bool bCollision)
{
	return AddPart(SceneRoot, Name, Paint, CylinderMesh.Get(), SnowStage::Spread(Location),
		FVector(Diameter * LayoutScale, Diameter * LayoutScale, Height), FRotator::ZeroRotator, bCollision);
}

UStaticMeshComponent* AChaosImpactSnowStage::AddRing(const FString& Name, const uint8 Paint, const FVector& Location,
	const float Radius, const float Thickness)
{
	return AddPart(SceneRoot, Name, Paint, RingMesh.Get(), SnowStage::Spread(Location),
		FVector(Radius * LayoutScale * 100.0f / 70.0f, Radius * LayoutScale * 100.0f / 70.0f, Thickness * 100.0f / 13.0f),
		FRotator::ZeroRotator, false);
}

UStaticMeshComponent* AChaosImpactSnowStage::AddRamp(const FString& Name, const uint8 Paint, const FVector& LayoutLow,
	const FVector& LayoutHigh, const float LayoutWidth, const uint8 EdgePaint)
{
	const FVector Low = SnowStage::Spread(LayoutLow);
	const FVector High = SnowStage::Spread(LayoutHigh);
	const float Width = LayoutWidth * LayoutScale;
	const FVector Along = High - Low;
	const float Run = Along.Size2D();
	const float Length = Along.Size();
	const FRotator Slope(FMath::RadiansToDegrees(FMath::Atan2(Along.Z, Run)), Along.Rotation().Yaw, 0.0f);
	const float Thickness = FMath::Max(70.0f, FMath::Abs(Along.Z) / FMath::Cos(FMath::DegreesToRadians(Slope.Pitch)) + 55.0f);
	const FVector TopCentre = (Low + High) * 0.5f;
	const FVector Normal = Slope.RotateVector(FVector::UpVector);

	UStaticMeshComponent* Block = AddPart(SceneRoot, Name, Paint, BoxMesh.Get(),
		TopCentre - Normal * Thickness * 0.5f, FVector(Length, Width, Thickness), Slope, true);
	if (EdgePaint != 255)
	{
		const FVector Across = Slope.RotateVector(FVector::RightVector);
		for (const float Side : {-1.0f, 1.0f})
		{
			AddPart(SceneRoot, Name + (Side < 0.0f ? TEXT("EdgeL") : TEXT("EdgeR")), EdgePaint, BoxMesh.Get(),
				TopCentre + Across * Side * (Width * 0.5f - 14.0f) + Normal * 0.8f,
				FVector(Length, 16.0f, 1.4f), Slope, false);
		}
	}
	return Block;
}

void AChaosImpactSnowStage::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	MakeWallsSeeThrough({TEXT("OuterWall"), TEXT("BevelWall")}, GlowMaterial);
	ApplyPalette();
}

void AChaosImpactSnowStage::BeginPlay()
{
	Super::BeginPlay();
	MakeWallsSeeThrough({TEXT("OuterWall"), TEXT("BevelWall")}, GlowMaterial);
	ApplyPalette();
	WindLaneLooks.Reset();
	for (int32 Index = 0; Index < WindLanes.Num(); ++Index)
	{
		UMaterialInstanceDynamic* Look = WindLanes[Index] ? WindLanes[Index]->CreateDynamicMaterialInstance(0) : nullptr;
		if (Look)
		{
			Look->SetScalarParameterValue(TEXT("Lane"), 1.0f);
			Look->SetScalarParameterValue(TEXT("Aspect"), WindLaneAspects.IsValidIndex(Index) ? WindLaneAspects[Index] : 4.0f);
			Look->SetVectorParameterValue(TEXT("Color"), WindLaneColor);
		}
		WindLaneLooks.Add(Look);
	}

	if (bSpawnWinterDecor && GetWorld() && GetNetMode() != NM_DedicatedServer)
	{
		bool bHasFlakes = false;
		for (TActorIterator<AChaosImpactDriftingFlakes> It(GetWorld()); It; ++It)
		{
			SpawnedFlakes = *It;
			bHasFlakes = true;
			break;
		}
		if (!bHasFlakes)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Params.ObjectFlags |= RF_Transient;
			SpawnedFlakes = GetWorld()->SpawnActor<AChaosImpactDriftingFlakes>(
				AChaosImpactDriftingFlakes::StaticClass(), GetActorLocation() + FVector(0.0f, 0.0f, 650.0f), FRotator::ZeroRotator, Params);
			if (SpawnedFlakes)
			{
				SpawnedFlakes->Area = FVector(3800.0f, 3800.0f, 950.0f);
				SpawnedFlakes->Count = 1000;
			}
		}

		// Spawn Shima-enaga birds on the 4 veranda lanterns if none were placed in the level.
		bool bHasBirds = false;
		for (TActorIterator<AChaosImpactSimaePerch> It(GetWorld()); It; ++It)
		{
			bHasBirds = true;
			break;
		}
		if (!bHasBirds)
		{
			for (int32 Quarter = 0; Quarter < 4; ++Quarter)
			{
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				Params.ObjectFlags |= RF_Transient;
				const FVector PerchAt = GetActorTransform().TransformPosition(SnowStage::Spread(SnowStage::Turn(FVector(2650.0f, 1350.0f, 240.0f), Quarter)));
				if (AChaosImpactSimaePerch* Bird = GetWorld()->SpawnActor<AChaosImpactSimaePerch>(
					AChaosImpactSimaePerch::StaticClass(), PerchAt, FRotator(0.0f, 90.0f * Quarter + 180.0f, 0.0f), Params))
				{
					SpawnedBirds.Add(Bird);
				}
			}
		}
	}
	UpdateWindLook(0.0f);
}

void AChaosImpactSnowStage::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(SpawnedFlakes) && SpawnedFlakes->HasAnyFlags(RF_Transient))
	{
		SpawnedFlakes->Destroy();
	}
	for (AChaosImpactSimaePerch* Bird : SpawnedBirds)
	{
		if (IsValid(Bird))
		{
			Bird->Destroy();
		}
	}
	SpawnedBirds.Reset();
	Super::EndPlay(EndPlayReason);
}

void AChaosImpactSnowStage::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AChaosImpactSnowStage, WindDirectionIndex);
	DOREPLIFETIME(AChaosImpactSnowStage, WindStartedAt);
}

FLinearColor AChaosImpactSnowStage::GetPaintColor(const uint8 Paint) const
{
	const auto QuarterAt = [this](const int32 Quarter)
	{
		return QuarterColors.IsValidIndex(Quarter) ? QuarterColors[Quarter] : FLinearColor(0.92f, 0.16f, 0.14f);
	};
	if (Paint >= AccentGlow) { return QuarterAt(Paint - AccentGlow); }
	if (Paint >= AccentDark) { return QuarterAt(Paint - AccentDark) * 0.35f; }
	if (Paint >= Accent) { return QuarterAt(Paint - Accent); }
	switch (Paint)
	{
	case Veranda: return VerandaColor;
	case Ice: return IceColor;
	case Crystal: return CrystalColor;
	case SnowStone: return SnowStoneColor;
	case Wall: return WallColor;
	case GoldTrim: return GoldTrimColor;
	case Glow: return GlowColor;
	case DarkTimber: return FLinearColor(0.07f, 0.06f, 0.08f);
	case PineGreen: return FLinearColor(0.08f, 0.28f, 0.18f);
	default: return SceneryColor;
	}
}

bool AChaosImpactSnowStage::ReadPaint(const UStaticMeshComponent* Block, uint8& OutPaint)
{
	for (const FName& Tag : Block->ComponentTags)
	{
		const FString Text = Tag.ToString();
		if (Text.StartsWith(TEXT("CIPaint")))
		{
			OutPaint = static_cast<uint8>(FCString::Atoi(*Text + 7));
			return true;
		}
	}
	return false;
}

void AChaosImpactSnowStage::ApplyPalette()
{
	if (!bApplyDefaultColors)
	{
		return;
	}
	TArray<UStaticMeshComponent*> Meshes;
	GetComponents(Meshes);
	for (UStaticMeshComponent* Block : Meshes)
	{
		uint8 Paint = 0;
		if (!ReadPaint(Block, Paint))
		{
			continue;
		}
		UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Block->GetMaterial(0));
		if (!Material)
		{
			Material = Block->CreateDynamicMaterialInstance(0);
		}
		if (!Material)
		{
			continue;
		}
		const FLinearColor Color = GetPaintColor(Paint);
		if (Paint == Glow || (Paint >= AccentGlow && Paint < AccentGlow + 4))
		{
			Material->SetVectorParameterValue(TEXT("Color"), Color);
			Material->SetScalarParameterValue(TEXT("Intensity"), GlowIntensity);
		}
		else
		{
			Material->SetVectorParameterValue(TEXT("Color"), Color);
			Material->SetVectorParameterValue(TEXT("Base Color"), Color);
			Material->SetVectorParameterValue(TEXT("BaseColor"), Color);
			const float Roughness = Paint == Ice ? 0.45f : Paint == Crystal ? 0.08f : Paint == GoldTrim ? 0.25f : 0.6f;
			Material->SetScalarParameterValue(TEXT("Roughness"), Roughness);
		}
	}
}

TArray<FVector> AChaosImpactSnowStage::GetSpawnPoints() const
{
	return ToWorld(SpawnPointOffsets);
}

TArray<FVector> AChaosImpactSnowStage::GetBallPoints() const
{
	return ToWorld(BallPointOffsets);
}

bool AChaosImpactSnowStage::IsOutside(const FVector& Location) const
{
	if (Super::IsOutside(Location))
	{
		return true;
	}
	const FVector Local = GetActorTransform().InverseTransformPositionNoScale(Location);
	return FMath::Abs(Local.X) + FMath::Abs(Local.Y) > BevelLine * LayoutScale + (60.0f + OutsideMargin) * UE_SQRT_2;
}

double AChaosImpactSnowStage::GetServerNow() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}
	const AGameStateBase* State = World->GetGameState();
	return State ? State->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

bool AChaosImpactSnowStage::IsMatchOn() const
{
	const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	return Match && Match->bVersusMatch && Match->Phase == EChaosImpactOnlinePhase::Match;
}

float AChaosImpactSnowStage::GetWindProgress() const
{
	if (WindDirectionIndex < 0)
	{
		return 0.0f;
	}
	const float Age = static_cast<float>(GetServerNow() - WindStartedAt);
	return Age < WindWarnSeconds
		? FMath::Clamp(Age / FMath::Max(WindWarnSeconds, 0.1f), 0.0f, 1.0f)
		: 1.0f + FMath::Clamp((Age - WindWarnSeconds) / FMath::Max(WindActiveSeconds, 0.1f), 0.0f, 1.0f);
}

void AChaosImpactSnowStage::StartWindGust(const int32 WindDir)
{
	if (!HasAuthority())
	{
		return;
	}
	const int32 Clamped = WindDir & 3;
	WindDirectionIndex = Clamped;
	LastWindDir = Clamped;
	WindStartedAt = static_cast<float>(GetServerNow());
	bWindBlowing = false;
	ForceNetUpdate();
	OnRep_WindState();
}

void AChaosImpactSnowStage::OnRep_WindState()
{
	if (WindDirectionIndex >= 0 && GetNetMode() != NM_DedicatedServer)
	{
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::StageCharge, GetActorLocation() + FVector(0.0f, 0.0f, 180.0f), 0.8f, 1.3f);
	}
}

void AChaosImpactSnowStage::MulticastWindGust_Implementation(const int32 WindDir)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::WindGust, GetActorLocation() + FVector(0.0f, 0.0f, 180.0f), 1.0f, 0.8f);
}

void AChaosImpactSnowStage::TickWindServer(const double Now, const float DeltaSeconds)
{
	if (!IsMatchOn())
	{
		NextWindAt = -1.0;
		if (WindDirectionIndex >= 0)
		{
			WindDirectionIndex = -1;
			ForceNetUpdate();
		}
		return;
	}
	if (NextWindAt < 0.0)
	{
		NextWindAt = Now + FirstWindAfter;
	}
	if (WindDirectionIndex < 0)
	{
		if (Now >= NextWindAt)
		{
			int32 NextDir = FMath::RandRange(0, 3);
			if (NextDir == LastWindDir)
			{
				NextDir = (NextDir + FMath::RandRange(1, 3)) % 4;
			}
			StartWindGust(NextDir);
		}
		return;
	}

	const float Age = static_cast<float>(Now - WindStartedAt);
	if (Age >= WindWarnSeconds && !bWindBlowing)
	{
		bWindBlowing = true;
		MulticastWindGust(WindDirectionIndex);
	}
	if (bWindBlowing && Age < WindWarnSeconds + WindActiveSeconds)
	{
		const FVector WorldWindDir = GetActorTransform().TransformVectorNoScale(GetWindDirectionVector(WindDirectionIndex)).GetSafeNormal2D();
		for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
		{
			AChaosImpactBall* Ball = *It;
			const EChaosImpactBallType Type = Ball->GetBallType();
			if (!Ball->IsFlyingOnServer() || Type == EChaosImpactBallType::Beam || Type == EChaosImpactBallType::Nova)
			{
				continue;
			}
			const FVector Vel = Ball->GetBallVelocity();
			Ball->DeflectByWind(Vel + WorldWindDir * (WindBallAcceleration * DeltaSeconds));
		}
	}
	if (Age >= WindWarnSeconds + WindActiveSeconds)
	{
		WindDirectionIndex = -1;
		ForceNetUpdate();
		NextWindAt = Now + FMath::FRandRange(WindIntervalMin, FMath::Max(WindIntervalMin, WindIntervalMax));
	}
}

void AChaosImpactSnowStage::UpdateWindLook(const float DeltaSeconds)
{
	const float Progress = GetWindProgress();
	const bool bWarning = WindDirectionIndex >= 0 && Progress < 1.0f;
	const bool bActive = WindDirectionIndex >= 0 && Progress >= 1.0f;
	const float TargetYaw = WindDirectionIndex >= 0 ? 90.0f * WindDirectionIndex : CurrentVaneYaw + 18.0f * DeltaSeconds;
	CurrentVaneYaw = FMath::FInterpTo(CurrentVaneYaw, CurrentVaneYaw + FMath::FindDeltaAngleDegrees(CurrentVaneYaw, TargetYaw), DeltaSeconds, WindDirectionIndex >= 0 ? 6.0f : 1.0f);

	if (WindVaneRoot)
	{
		WindVaneRoot->SetRelativeRotation(FRotator(0.0f, CurrentVaneYaw, 0.0f));
	}
	if (WindStreamerGroup)
	{
		WindStreamerGroup->SetRelativeRotation(FRotator(0.0f, CurrentVaneYaw, 0.0f));
	}
	for (int32 Index = 0; Index < WindStreamers.Num(); ++Index)
	{
		if (UStaticMeshComponent* Streamer = WindStreamers[Index])
		{
			Streamer->SetVisibility(bWarning || bActive);
			if (bWarning || bActive)
			{
				const float Speed = bActive ? 2200.0f : 750.0f;
				const float Slide = FMath::Fmod(LookClock * Speed + Index * 430.0f, 3400.0f) - 1700.0f;
				const float Y = -1400.0f + Index * 400.0f;
				Streamer->SetRelativeLocation(FVector(Slide, Y, (Index % 3) * 45.0f));
				Streamer->SetRelativeScale3D(FVector(bActive ? 9.5f : 4.2f, 0.18f, 0.03f));
			}
		}
	}
	if (WindLaneRoot && WindDirectionIndex >= 0)
	{
		WindLaneRoot->SetRelativeRotation(FRotator(0.0f, 90.0f * WindDirectionIndex, 0.0f));
	}
	UpdateGustStreaks(bActive, bActive ? Progress - 1.0f : 0.0f);
	// The lanes: fade in and fill from the upwind side, one floor after the next, while it is coming; arrows racing
	// downwind while it blows, fading as it dies down.
	const float Warn = bWarning ? Progress : 0.0f;
	const float Blow = bActive ? Progress - 1.0f : 0.0f;
	for (int32 Index = 0; Index < WindLanes.Num(); ++Index)
	{
		UStaticMeshComponent* Lane = WindLanes[Index];
		if (!Lane)
		{
			continue;
		}
		Lane->SetVisibility(bWarning || bActive);
		if (!(bWarning || bActive))
		{
			continue;
		}
		UMaterialInstanceDynamic* Look = WindLaneLooks.IsValidIndex(Index) ? WindLaneLooks[Index].Get() : nullptr;
		if (!Look)
		{
			continue;
		}
		const int32 Stage = WindLaneStages.IsValidIndex(Index) ? WindLaneStages[Index] : -1;
		const float Fill = Stage < 0 ? Warn : FMath::Clamp(Warn * 3.0f - Stage, 0.0f, 1.0f);
		const float Blink = 0.5f + 0.5f * FMath::Sin(LookClock * FMath::Lerp(5.0f, 16.0f, Warn * Warn));
		Look->SetScalarParameterValue(TEXT("Progress"), bActive ? 1.0f : Fill);
		Look->SetScalarParameterValue(TEXT("Flash"), bActive ? FMath::Max(0.0f, 1.0f - Blow * 6.0f) * 0.8f : 0.1f * Blink * Warn);
		Look->SetScalarParameterValue(TEXT("Opacity"), bActive ? 0.85f * (1.0f - FMath::Square(FMath::Max(0.0f, Blow - 0.7f) / 0.3f))
			: FMath::Clamp(Warn * 6.0f, 0.0f, 1.0f));
		Look->SetScalarParameterValue(TEXT("Speed"), bActive ? 3.2f : 1.0f);
		Look->SetScalarParameterValue(TEXT("Intensity"), 1.3f + 0.3f * Blink * Warn);
	}
	for (int32 Dir = 0; Dir < CompassArrows.Num(); ++Dir)
	{
		if (UStaticMeshComponent* Arrow = CompassArrows[Dir])
		{
			const bool bChosen = Dir == WindDirectionIndex;
			const float Scale = bChosen ? (1.25f + 0.2f * FMath::Sin(LookClock * 12.0f)) : 0.85f;
			Arrow->SetRelativeScale3D(FVector(1.6f * Scale, 0.34f * Scale, 0.025f));
		}
	}
	if (IsValid(SpawnedFlakes))
	{
		if (bActive)
		{
			const FVector Dir = GetActorTransform().TransformVectorNoScale(GetWindDirectionVector(WindDirectionIndex));
			SpawnedFlakes->Wind = Dir * 420.0f;
		}
		else if (bWarning)
		{
			const FVector Dir = GetActorTransform().TransformVectorNoScale(GetWindDirectionVector(WindDirectionIndex));
			SpawnedFlakes->Wind = Dir * 140.0f;
		}
		else
		{
			SpawnedFlakes->Wind = FVector(20.0f, 30.0f, 0.0f);
		}
	}
}

void AChaosImpactSnowStage::UpdateGustStreaks(const bool bActive, const float Blow)
{
	constexpr int32 Streaks = 40;
	if (GustStreaks.IsEmpty() && bActive && BoxMesh && GlowMaterial)
	{
		GustStreakLook = UMaterialInstanceDynamic::Create(GlowMaterial, this);
		GustStreakLook->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.82f, 0.93f, 1.0f));
		for (int32 Index = 0; Index < Streaks; ++Index)
		{
			UStaticMeshComponent* Streak = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
			Streak->SetStaticMesh(BoxMesh);
			Streak->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Streak->SetCastShadow(false);
			Streak->SetMobility(EComponentMobility::Movable);
			Streak->SetupAttachment(GetRootComponent());
			Streak->RegisterComponent();
			Streak->SetMaterial(0, GustStreakLook);
			GustStreaks.Add(Streak);
		}
	}
	const float Envelope = bActive ? FMath::Clamp(Blow * WindActiveSeconds / 0.4f, 0.0f, 1.0f) * FMath::Clamp((1.0f - Blow) * WindActiveSeconds / 0.7f, 0.0f, 1.0f)
		: 0.0f;
	if (GustStreakLook)
	{
		GustStreakLook->SetScalarParameterValue(TEXT("Intensity"), 8.0f * Envelope);
	}
	if (Envelope <= 0.0f || WindDirectionIndex < 0)
	{
		for (UStaticMeshComponent* Streak : GustStreaks)
		{
			if (Streak)
			{
				Streak->SetVisibility(false);
			}
		}
		return;
	}
	// Each streak its own lane, height, length and pace (the same numbers on every machine), flying downwind and coming
	// round again from the upwind side.
	const FVector Down = GetActorTransform().TransformVectorNoScale(GetWindDirectionVector(WindDirectionIndex));
	const FVector Across = FVector::CrossProduct(FVector::UpVector, Down);
	const float Since = static_cast<float>(GetServerNow() - WindStartedAt - WindWarnSeconds);
	const float Span = 2.0f * SnowHalfExtent + 900.0f;
	const float Yaw = Down.Rotation().Yaw;
	const auto Hash = [](const int32 Index, const float Salt) { return FMath::Frac(FMath::Sin(Index * 12.9898f + Salt * 78.233f) * 43758.5453f); };
	for (int32 Index = 0; Index < GustStreaks.Num(); ++Index)
	{
		UStaticMeshComponent* Streak = GustStreaks[Index];
		if (!Streak)
		{
			continue;
		}
		const float Lane = (Hash(Index, 1.0f) * 2.0f - 1.0f) * SnowHalfExtent * 0.95f;
		const float Height = 40.0f + Hash(Index, 2.0f) * 230.0f;
		const float Speed = 1500.0f + Hash(Index, 3.0f) * 1100.0f;
		const float Length = 200.0f + Hash(Index, 4.0f) * 300.0f;
		const float Along = FMath::Fmod(Hash(Index, 5.0f) * Span + Since * Speed, Span) - Span * 0.5f;
		Streak->SetVisibility(true);
		Streak->SetWorldLocationAndRotation(GetActorLocation() + Down * Along + Across * Lane + FVector(0.0f, 0.0f, Height), FRotator(0.0f, Yaw, 0.0f));
		Streak->SetWorldScale3D(FVector(Length / 100.0f, 0.09f, 0.05f));
	}
}

void AChaosImpactSnowStage::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!GetWorld())
	{
		return;
	}
	if (HasAuthority())
	{
		TickWindServer(GetServerNow(), DeltaSeconds);
	}
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	LookClock += DeltaSeconds;
	UpdateWindLook(DeltaSeconds);

	for (int32 Index = 0; Index < SteamRings.Num(); ++Index)
	{
		if (UStaticMeshComponent* Steam = SteamRings[Index])
		{
			const float Phase = FMath::Frac(LookClock * 0.32f + Index * 0.25f);
			const float Radius = FMath::Lerp(220.0f, 440.0f, Phase);
			Steam->SetRelativeScale3D(FVector(Radius / 70.0f, Radius / 70.0f, (12.0f * (1.0f - Phase)) / 13.0f));
		}
	}
}

// ===================================================================================================================
// The look upgrade and the detail pass (2026-12-02, the user: "既存ステージのクオリティも同じような感じで細部まで上げて
// ほしい", "追加パーツもそうだけどグラフィック上げてほしい"). Looks only: nothing below moves, resizes or adds a piece
// that stops a player or a ball.

void AChaosImpactSnowStage::ApplyLookUpgrade()
{
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> UpSnowRockFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_RockworkSnow.MI_CI_RockworkSnow"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> UpSnowFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Snow.MI_CI_Snow"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> UpDarkRockFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_RockworkDark.MI_CI_RockworkDark"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> UpTimberFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Timber.MI_CI_Timber"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> UpCrystalFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_CrystalCyan.MI_CI_CrystalCyan"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> UpNeedleFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_LeafPine.MI_CI_LeafPine"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> UpIceWaterFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_WaterIce.MI_CI_WaterIce"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> UpWaterPlaneFinder(TEXT("/Game/WaterMaterials/Meshes/SM_Water_Plane.SM_Water_Plane"));

	UMaterialInterface* const UpSnowRock = UpSnowRockFinder.Succeeded() ? UpSnowRockFinder.Object.Get() : nullptr;
	UMaterialInterface* const UpSnow = UpSnowFinder.Succeeded() ? UpSnowFinder.Object.Get() : nullptr;
	UMaterialInterface* const UpDarkRock = UpDarkRockFinder.Succeeded() ? UpDarkRockFinder.Object.Get() : nullptr;
	UMaterialInterface* const UpTimber = UpTimberFinder.Succeeded() ? UpTimberFinder.Object.Get() : nullptr;
	UMaterialInterface* const UpCrystal = UpCrystalFinder.Succeeded() ? UpCrystalFinder.Object.Get() : nullptr;
	UMaterialInterface* const UpNeedles = UpNeedleFinder.Succeeded() ? UpNeedleFinder.Object.Get() : nullptr;
	UMaterialInterface* const UpIceWater = UpIceWaterFinder.Succeeded() ? UpIceWaterFinder.Object.Get() : nullptr;
	UStaticMesh* const UpWaterPlane = UpWaterPlaneFinder.Succeeded() ? UpWaterPlaneFinder.Object.Get() : nullptr;

	// ---- Existing pieces: found by the paint they were built with (their "CIPaint<n>" tag) and their name.
	TInlineComponentArray<UStaticMeshComponent*> UpPieces(this);
	for (UStaticMeshComponent* UpPiece : UpPieces)
	{
		uint8 PaintOf = 0;
		if (!UpPiece || !ReadPaint(UpPiece, PaintOf))
		{
			continue;
		}
		const FString PieceName = UpPiece->GetFName().ToString();
		// (The outer walls and all that is named after them: MakeWallsSeeThrough gives these their fading material.)
		if (PieceName.StartsWith(TEXT("OuterWall")) || PieceName.StartsWith(TEXT("BevelWall")))
		{
			continue;
		}

		UMaterialInterface* NewLook = nullptr;
		// Kept: the palette goes on tinting the new material through its "Color". Dropped: the kit's own colour shows.
		bool bKeepTint = true;
		if (PaintOf == SnowStone)
		{
			// What is snow itself (snow fields, mounds, caps, the snow on roofs, gates and pines) gets the drawn snow;
			// the rest is snow-stone: cut stone with snow lying on every face that looks up.
			const bool bSnowItself = PieceName.Contains(TEXT("Snow"), ESearchCase::CaseSensitive) || PieceName.StartsWith(TEXT("IcePillarCap"));
			if (bSnowItself && UpSnow)
			{
				NewLook = UpSnow;
			}
			else if (!PieceName.StartsWith(TEXT("PineSnow")))
			{
				// (Never the far pines' snow cones: their sides are too steep for the stone's snow and would show masonry.)
				NewLook = UpSnowRock;
			}
		}
		else if (PaintOf == Scenery)
		{
			NewLook = UpSnowRock;
		}
		else if (PaintOf == Crystal)
		{
			// [P1] The ice pillars: deep face on, bright toward their edges. Brightness to be judged from a picture.
			NewLook = UpCrystal;
		}
		else if (PaintOf == PineGreen)
		{
			NewLook = UpNeedles;
		}
		else if (PaintOf >= Accent && PaintOf < Accent + 4)
		{
			// The taiko bridges' decks: painted planks in the quarter's own colour (rails, posts and screens stay lacquer).
			if (PieceName.StartsWith(TEXT("TaikoBridge")))
			{
				NewLook = PlanksMaterial.Get();
			}
		}
		else if (PaintOf == DarkTimber)
		{
			bKeepTint = false;
			if (PieceName.StartsWith(TEXT("VerandaLantern")) || PieceName.StartsWith(TEXT("OnsenRockRim")))
			{
				NewLook = UpDarkRock;
			}
			else if (PieceName.StartsWith(TEXT("ByobuScreen")))
			{
				NewLook = UpTimber;
			}
			else if (PieceName.StartsWith(TEXT("PineTrunk")))
			{
				NewLook = BarkMaterial ? BarkMaterial.Get() : UpTimber;
			}
			else if (PieceName.StartsWith(TEXT("PagodaStoneBase")))
			{
				NewLook = UpSnowRock;
			}
		}
		if (!NewLook)
		{
			continue;
		}
		UpPiece->SetMaterial(0, NewLook);
		if (!bKeepTint)
		{
			UpPiece->ComponentTags.RemoveAll([](const FName& InTag) { return InTag.ToString().StartsWith(TEXT("CIPaint")); });
		}
	}

	// ---- [P2] The frozen pond: the water pack's ice over the slab (the slab stays as it is: the floor players stand
	// on, and what shows through). Half a centimetre up, inside the verandas' edges all round, under the wind's lanes
	// (3 cm) and drawn before every other translucent thing so the lanes and floor effects stay on top of it.
	if (UpWaterPlane && UpIceWater)
	{
		UStaticMeshComponent* IceSheet = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DtIceSheet"));
		IceSheet->SetupAttachment(SceneRoot);
		IceSheet->SetStaticMesh(UpWaterPlane);
		IceSheet->SetMaterial(0, UpIceWater);
		IceSheet->SetRelativeLocation(FVector(0.0f, 0.0f, SnowStage::PondFloorZ + 0.5f));
		IceSheet->SetRelativeScale3D(FVector(3604.0f * LayoutScale / 1500.0f, 3604.0f * LayoutScale / 1500.0f, 1.0f));
		IceSheet->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		IceSheet->SetCanEverAffectNavigation(false);
		IceSheet->SetGenerateOverlapEvents(false);
		IceSheet->SetCastShadow(false);
		IceSheet->bReceivesDecals = false;
		IceSheet->TranslucencySortPriority = -100;
		IceSheet->bEditableWhenInherited = true;
	}
}

void AChaosImpactSnowStage::BuildDetailPass()
{
	using SnowStage::PondFloorZ;
	using SnowStage::VerandaZ;
	using SnowStage::BridgeCrownZ;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DtSphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> DtRockFinder(TEXT("/Game/WaterMaterials/Meshes/SM_River_Rock.SM_River_Rock"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtTimberFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Timber.MI_CI_Timber"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtDeckFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_DeckPale.MI_CI_DeckPale"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtThatchFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Thatch.MI_CI_Thatch"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtBlackFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_LacquerBlack.MI_CI_LacquerBlack"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtRedFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Lacquer.MI_CI_Lacquer"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtWhiteFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_PaintWhite.MI_CI_PaintWhite"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtNavyFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_TileNavy.MI_CI_TileNavy"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtTorchFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Torch.MI_CI_Torch"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtMapleFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_LeafMaple.MI_CI_LeafMaple"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtGoldLeafFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_LeafGold.MI_CI_LeafGold"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtGreenLeafFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_LeafGreen.MI_CI_LeafGreen"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtPineLeafFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_LeafPine.MI_CI_LeafPine"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtSnowRockFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_RockworkSnow.MI_CI_RockworkSnow"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtSnowFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Snow.MI_CI_Snow"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtPlasterFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Plaster.MI_CI_Plaster"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtSlateFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_RoofSlate.MI_CI_RoofSlate"));

	UStaticMesh* const BallShape = DtSphereFinder.Succeeded() ? DtSphereFinder.Object.Get() : BoxMesh.Get();
	UStaticMesh* const RockShape = DtRockFinder.Succeeded() ? DtRockFinder.Object.Get() : nullptr;
	UMaterialInterface* const TimberLook = DtTimberFinder.Succeeded() ? DtTimberFinder.Object.Get() : nullptr;
	UMaterialInterface* const DeckLook = DtDeckFinder.Succeeded() ? DtDeckFinder.Object.Get() : nullptr;
	UMaterialInterface* const ThatchLook = DtThatchFinder.Succeeded() ? DtThatchFinder.Object.Get() : nullptr;
	UMaterialInterface* const BlackLook = DtBlackFinder.Succeeded() ? DtBlackFinder.Object.Get() : nullptr;
	UMaterialInterface* const RedLook = DtRedFinder.Succeeded() ? DtRedFinder.Object.Get() : nullptr;
	UMaterialInterface* const WhiteLook = DtWhiteFinder.Succeeded() ? DtWhiteFinder.Object.Get() : nullptr;
	UMaterialInterface* const NavyLook = DtNavyFinder.Succeeded() ? DtNavyFinder.Object.Get() : nullptr;
	UMaterialInterface* const TorchLook = DtTorchFinder.Succeeded() ? DtTorchFinder.Object.Get() : nullptr;
	UMaterialInterface* const MapleLook = DtMapleFinder.Succeeded() ? DtMapleFinder.Object.Get() : nullptr;
	UMaterialInterface* const GoldLeafLook = DtGoldLeafFinder.Succeeded() ? DtGoldLeafFinder.Object.Get() : nullptr;
	UMaterialInterface* const GreenLeafLook = DtGreenLeafFinder.Succeeded() ? DtGreenLeafFinder.Object.Get() : nullptr;
	UMaterialInterface* const PineLeafLook = DtPineLeafFinder.Succeeded() ? DtPineLeafFinder.Object.Get() : nullptr;
	UMaterialInterface* const SnowRockLook = DtSnowRockFinder.Succeeded() ? DtSnowRockFinder.Object.Get() : nullptr;
	UMaterialInterface* const SnowLook = DtSnowFinder.Succeeded() ? DtSnowFinder.Object.Get() : nullptr;
	UMaterialInterface* const PlasterLook = DtPlasterFinder.Succeeded() ? DtPlasterFinder.Object.Get() : nullptr;
	UMaterialInterface* const SlateLook = DtSlateFinder.Succeeded() ? DtSlateFinder.Object.Get() : nullptr;
	UMaterialInterface* const BarkLook = BarkMaterial ? BarkMaterial.Get() : TimberLook;

	// Flat marks on the ice: over the ice sheet (+0.5), under the wind's lanes (+3).
	constexpr float MarkBase = PondFloorZ + 0.8f;

	// ---- The pass's pieces: none collide, none are tinted by the palette unless made with Tinted.
	// A piece in one of the kit's own materials. InSize: its size in cm for the 100 cm shapes.
	const auto KitPiece = [this](const FString& InName, UMaterialInterface* InLook, UStaticMesh* InMesh, const FVector& InAt,
		const FVector& InSize, const FRotator& InTurn, const bool bInShadow) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* Made = CreateDefaultSubobject<UStaticMeshComponent>(*InName);
		Made->SetupAttachment(SceneRoot);
		Made->SetStaticMesh(InMesh ? InMesh : BoxMesh.Get());
		Made->SetMaterial(0, InLook ? InLook : FlatMaterial.Get());
		Made->SetRelativeLocation(InAt);
		Made->SetRelativeRotation(InTurn);
		Made->SetRelativeScale3D(InSize / 100.0f);
		Made->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Made->SetCanEverAffectNavigation(false);
		Made->SetGenerateOverlapEvents(false);
		Made->SetCastShadow(bInShadow);
		Made->bEditableWhenInherited = true;
		return Made;
	};
	// A piece in one of the stage's own paints (it follows the palette like the stage's own pieces).
	const auto Tinted = [this](const FString& InPartName, const uint8 InPaint, UStaticMesh* InPartMesh, const FVector& InPartAt,
		const FVector& InPartSize, const FRotator& InPartTurn) -> UStaticMeshComponent*
	{
		return AddPart(SceneRoot, InPartName, InPaint, InPartMesh, InPartAt, InPartSize, InPartTurn, false);
	};
	// Snow: the kit's drawn snow, in the stage's own snow paint (the palette's SnowStoneColor goes on tinting it).
	const auto Snowy = [&Tinted, SnowLook](const FString& InSnowName, UStaticMesh* InSnowMesh, const FVector& InSnowAt,
		const FVector& InSnowSize, const FRotator& InSnowTurn) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* SnowPart = Tinted(InSnowName, SnowStone, InSnowMesh, InSnowAt, InSnowSize, InSnowTurn);
		if (SnowLook)
		{
			SnowPart->SetMaterial(0, SnowLook);
		}
		return SnowPart;
	};
	// A rod from one point to another (a handle, a pole, a rope, a trunk).
	const auto Rod = [this, &KitPiece](const FString& InRodName, UMaterialInterface* InRodLook, const FVector& InFrom, const FVector& InTo,
		const float InThick, const bool bInRodShadow) -> UStaticMeshComponent*
	{
		const FVector Way = InTo - InFrom;
		return KitPiece(InRodName, InRodLook, CylinderMesh.Get(), InFrom, FVector(InThick, InThick, Way.Size()),
			FRotationMatrix::MakeFromZ(Way.GetSafeNormal()).Rotator(), bInRodShadow);
	};
	// A real rock under snow (the water pack's: about 140 x 148 x 77 at size 1, its base at 0), sunk a little.
	const auto Stone = [this, &KitPiece, RockShape, SnowRockLook](const FString& InStoneName, const FVector& InBase, const FVector& InStoneSize,
		const float InStoneYaw) -> UStaticMeshComponent*
	{
		if (!RockShape)
		{
			return KitPiece(InStoneName, SnowRockLook, ChamferMesh.Get(), InBase + FVector(0.0f, 0.0f, InStoneSize.Z * 0.4f), InStoneSize,
				FRotator(0.0f, InStoneYaw, 0.0f), true);
		}
		return KitPiece(InStoneName, SnowRockLook, RockShape, InBase - FVector(0.0f, 0.0f, InStoneSize.Z * 0.12f),
			FVector(InStoneSize.X / 1.4f, InStoneSize.Y / 1.48f, InStoneSize.Z / 0.77f), FRotator(0.0f, InStoneYaw, 0.0f), true);
	};

	for (int32 Quarter = 0; Quarter < 4; ++Quarter)
	{
		const FString Qn = FString::Printf(TEXT("_Q%d"), Quarter);
		const float Turned = 90.0f * Quarter;
		const uint8 DeepHere = AccentDark + Quarter;

		// A place in this quarter (quarter 0's numbers, turned the way BuildQuarter turns them).
		const auto Here = [Quarter](const float InX, const float InY, const float InZ)
		{
			return SnowStage::Spread(SnowStage::Turn(FVector(InX, InY, InZ), Quarter));
		};
		// A flat line on a floor from one point to another, half a centimetre thick.
		const auto Streak = [&](const TCHAR* InStreakName, UMaterialInterface* InStreakLook, const float InX0, const float InY0,
			const float InX1, const float InY1, const float InFloor, const float InWide)
		{
			const float RunX = InX1 - InX0;
			const float RunY = InY1 - InY0;
			const float RunLength = FMath::Sqrt(RunX * RunX + RunY * RunY);
			const float RunYaw = FMath::RadiansToDegrees(FMath::Atan2(RunY, RunX));
			KitPiece(FString(InStreakName) + Qn, InStreakLook, BoxMesh.Get(), Here((InX0 + InX1) * 0.5f, (InY0 + InY1) * 0.5f, InFloor + 0.25f),
				FVector(RunLength + InWide, InWide, 0.5f), FRotator(0.0f, RunYaw + Turned, 0.0f), false);
		};
		// A disc or a drum standing on InDrumBase (an oval when its two widths differ).
		const auto Drum = [&](const FString& InDrumName, UMaterialInterface* InDrumLook, const float InDrumX, const float InDrumY,
			const float InDrumBase, const float InAcross, const float InDeep, const float InHigh, const float InDrumYaw, const bool bInDrumShadow)
		{
			return KitPiece(InDrumName + Qn, InDrumLook, CylinderMesh.Get(), Here(InDrumX, InDrumY, InDrumBase), FVector(InAcross, InDeep, InHigh),
				FRotator(0.0f, InDrumYaw + Turned, 0.0f), bInDrumShadow);
		};
		// A lump of snow (a squashed ball in the stage's own snow colour): InLumpMid is its middle's height.
		const auto SnowLump = [&](const FString& InLumpName, const float InLumpX, const float InLumpY, const float InLumpMid,
			const FVector& InLumpSize, const float InLumpYaw)
		{
			return Snowy(InLumpName + Qn, BallShape, Here(InLumpX, InLumpY, InLumpMid), InLumpSize,
				FRotator(0.0f, InLumpYaw + Turned, 0.0f));
		};

		// ============================================================ On the ice
		// Cracks: dark and hair-thin (they may cross the wind's lanes: nothing pale does). A bent main line and a
		// small branch each; A between the island and the pond pad's flank, B out toward the corner.
		Streak(TEXT("DtCrackA0"), NavyLook, 650.0f, 260.0f, 930.0f, 340.0f, MarkBase, 4.0f);
		Streak(TEXT("DtCrackA1"), NavyLook, 930.0f, 340.0f, 1240.0f, 280.0f, MarkBase, 3.2f);
		Streak(TEXT("DtCrackA2"), NavyLook, 930.0f, 340.0f, 1010.0f, 500.0f, MarkBase, 2.5f);
		Streak(TEXT("DtCrackB0"), NavyLook, 1150.0f, -760.0f, 1400.0f, -860.0f, MarkBase, 4.0f);
		Streak(TEXT("DtCrackB1"), NavyLook, 1400.0f, -860.0f, 1590.0f, -1090.0f, MarkBase, 3.2f);
		Streak(TEXT("DtCrackB2"), NavyLook, 1400.0f, -860.0f, 1450.0f, -700.0f, MarkBase, 2.5f);
		// Skate scratches, white: only where no lane runs (beside the bridge: x 1350..1800, |y| 252..650; by the
		// island: |x|, |y| < 650).
		Streak(TEXT("DtScratch0"), WhiteLook, 1365.0f, 300.0f, 1770.0f, 520.0f, MarkBase, 2.5f);
		Streak(TEXT("DtScratch1"), WhiteLook, 1380.0f, -610.0f, 1760.0f, -330.0f, MarkBase, 2.5f);
		Streak(TEXT("DtScratch2"), WhiteLook, 610.0f, 190.0f, 505.0f, 585.0f, MarkBase, 2.5f);
		// Leaves frozen in (beside the bridge, off the lanes).
		Drum(TEXT("DtLeaf0"), MapleLook, 1480.0f, 430.0f, MarkBase, 17.0f, 11.0f, 0.5f, 35.0f, false);
		Drum(TEXT("DtLeaf1"), GoldLeafLook, 1600.0f, -545.0f, MarkBase, 15.0f, 10.0f, 0.5f, -50.0f, false);
		// The pond's rim each side of the bridge's foot: a real rock under snow, and snow drifted into the step below
		// the veranda (17 cm deep at most: the step is 20).
		Stone(TEXT("DtRimRock0") + Qn, Here(1764.0f, 316.0f, PondFloorZ), FVector(58.0f, 52.0f, 30.0f), 20.0f + Turned);
		Stone(TEXT("DtRimRock1") + Qn, Here(1766.0f, -312.0f, PondFloorZ), FVector(50.0f, 56.0f, 26.0f), -35.0f + Turned);
		SnowLump(TEXT("DtRimDrift0"), 1792.0f, 470.0f, PondFloorZ, FVector(110.0f, 300.0f, 34.0f), 6.0f);
		SnowLump(TEXT("DtRimDrift1"), 1792.0f, -470.0f, PondFloorZ, FVector(120.0f, 290.0f, 32.0f), -5.0f);
		// Snow against the centre island's rim (radius 470), on the diagonal between two of its step-ramps.
		SnowLump(TEXT("DtIsleDrift"), 335.0f, 335.0f, PondFloorZ, FVector(90.0f, 300.0f, 32.0f), 45.0f);

		// ============================================================ On the taiko bridge's rails
		// (Rail: 540 x 28 x 44 round (1560, +-238), its top at BridgeCrownZ + 54, its underside at BridgeCrownZ + 10;
		// posts with giboshi at x 1300, 1560, 1820.)
		for (const float Side : {-1.0f, 1.0f})
		{
			const TCHAR* SideTag = Side < 0.0f ? TEXT("L") : TEXT("R");
			for (int32 Span = 0; Span < 2; ++Span)
			{
				// Snow lying on the rail between the giboshi.
				Snowy(FString::Printf(TEXT("DtRailSnow%s%d"), SideTag, Span) + Qn, BoxMesh.Get(),
					Here(1430.0f + Span * 260.0f, Side * 238.0f, BridgeCrownZ + 54.0f + 2.0f), FVector(200.0f, 18.0f, 5.0f), FRotator(0.0f, Turned, 0.0f));
			}
			// An icicle under the rail's outer edge (outside the deck's edge at 230: it hangs over the ice).
			Tinted(FString::Printf(TEXT("DtIcicle%s"), SideTag) + Qn, Crystal, ConeMesh.Get(),
				Here(Side < 0.0f ? 1470.0f : 1650.0f, Side * 244.0f, BridgeCrownZ + 11.5f - 8.0f), FVector(5.0f, 5.0f, 16.0f), FRotator(0.0f, Turned, 180.0f));
		}

		// ============================================================ The veranda's floor
		// Plank end-caps: a dark edge board behind the kerb along the pond side, and behind the corner ramp's head
		// (dark and flat: they may cross the lanes).
		KitPiece(TEXT("DtEdgeBoard") + Qn, TimberLook, BoxMesh.Get(), Here(1856.0f, 0.0f, VerandaZ + 0.4f),
			SnowStage::Spread(FVector(30.0f, 2720.0f, 0.8f)), FRotator(0.0f, Turned, 0.0f), false);
		KitPiece(TEXT("DtCornerBoard") + Qn, TimberLook, BoxMesh.Get(), Here(1526.0f, 1526.0f, VerandaZ + 0.4f),
			FVector(30.0f, 890.0f, 0.8f), FRotator(0.0f, 45.0f + Turned, 0.0f), false);
		// A straw mat laid where the bridge lands (as winter gardens lay them on their paths), its two long edges bound.
		KitPiece(TEXT("DtMat") + Qn, ThatchLook, BoxMesh.Get(), Here(2035.0f, 0.0f, VerandaZ + 0.6f), FVector(320.0f, 400.0f, 1.2f),
			FRotator(0.0f, Turned, 0.0f), false);
		KitPiece(TEXT("DtMatEdge0") + Qn, TimberLook, BoxMesh.Get(), Here(2035.0f, -196.0f, VerandaZ + 0.8f), FVector(320.0f, 9.0f, 1.6f),
			FRotator(0.0f, Turned, 0.0f), false);
		KitPiece(TEXT("DtMatEdge1") + Qn, TimberLook, BoxMesh.Get(), Here(2035.0f, 196.0f, VerandaZ + 0.8f), FVector(320.0f, 9.0f, 1.6f),
			FRotator(0.0f, Turned, 0.0f), false);
		// Snow blown in along the outer wall's foot, between the lanes (x > 2900, |y| < 650): two thin overlapping
		// patches, a heap against the wall, footprints through the thin snow.
		Snowy(TEXT("DtDustA") + Qn, CylinderMesh.Get(), Here(3190.0f, -180.0f, VerandaZ), FVector(300.0f, 620.0f, 1.4f), FRotator(0.0f, Turned, 0.0f));
		Snowy(TEXT("DtDustB") + Qn, CylinderMesh.Get(), Here(3215.0f, 330.0f, VerandaZ), FVector(230.0f, 480.0f, 1.8f), FRotator(0.0f, Turned, 0.0f));
		SnowLump(TEXT("DtHeapMid"), 3290.0f, 60.0f, VerandaZ, FVector(110.0f, 420.0f, 36.0f), 0.0f);
		for (int32 Step = 0; Step < 4; ++Step)
		{
			const float Foot = (Step % 2 == 0) ? 1.0f : -1.0f;
			Drum(FString::Printf(TEXT("DtPrint%d"), Step), TimberLook, 3165.0f - Foot * 13.0f, -420.0f + Step * 65.0f, VerandaZ + 1.4f,
				11.0f, 25.0f, 0.5f, Foot * 8.0f, false);
		}
		// Both nooks where the outer wall meets a bevel wall (x > 2900, |y| > 1350: no lane): snow on the floor, a heap
		// against each wall.
		for (const float Nook : {-1.0f, 1.0f})
		{
			const TCHAR* NookTag = Nook < 0.0f ? TEXT("L") : TEXT("R");
			Snowy(FString::Printf(TEXT("DtDustNook%s"), NookTag) + Qn, CylinderMesh.Get(), Here(3112.0f, Nook * 1754.0f, VerandaZ),
				FVector(250.0f, 360.0f, 1.5f), FRotator(0.0f, Nook * 45.0f + Turned, 0.0f));
			SnowLump(FString::Printf(TEXT("DtHeapNook%s"), NookTag), 3290.0f, Nook * 1560.0f, VerandaZ, FVector(120.0f, 300.0f, 40.0f), 0.0f);
			SnowLump(FString::Printf(TEXT("DtHeapBevel%s"), NookTag), 3161.0f, Nook * 1831.0f, VerandaZ, FVector(110.0f, 380.0f, 34.0f), Nook * 45.0f);
		}

		// ============================================================ Small things
		// A small snowman (34 cm) in the +Y nook, before the heap, looking at the pond.
		Snowy(TEXT("DtSnowmanBody") + Qn, BallShape, Here(3215.0f, 1475.0f, VerandaZ + 10.0f), FVector(22.0f, 22.0f, 22.0f),
			FRotator::ZeroRotator)->SetCastShadow(true);
		Snowy(TEXT("DtSnowmanHead") + Qn, BallShape, Here(3215.0f, 1475.0f, VerandaZ + 26.5f), FVector(15.0f, 15.0f, 15.0f),
			FRotator::ZeroRotator)->SetCastShadow(true);
		KitPiece(TEXT("DtSnowmanEye0") + Qn, BlackLook, BallShape, Here(3208.4f, 1472.2f, VerandaZ + 28.0f), FVector(2.6f, 2.6f, 2.6f), FRotator::ZeroRotator, false);
		KitPiece(TEXT("DtSnowmanEye1") + Qn, BlackLook, BallShape, Here(3208.4f, 1477.8f, VerandaZ + 28.0f), FVector(2.6f, 2.6f, 2.6f), FRotator::ZeroRotator, false);
		// A wooden pail full of snow and a wooden snow shovel in the -Y nook: the shovel stands in the heap and leans
		// on the outer wall (its face at x 3300; the wall's footing reaches 70 cm up at x 3294).
		Drum(TEXT("DtPail"), DeckLook, 3205.0f, -1455.0f, VerandaZ, 30.0f, 30.0f, 26.0f, 0.0f, true);
		Drum(TEXT("DtPailHoop"), TimberLook, 3205.0f, -1455.0f, VerandaZ + 17.0f, 31.6f, 31.6f, 3.0f, 0.0f, false);
		SnowLump(TEXT("DtPailSnow"), 3205.0f, -1455.0f, VerandaZ + 26.0f, FVector(26.0f, 26.0f, 10.0f), 0.0f);
		Rod(TEXT("DtShovelGrip") + Qn, DeckLook, Here(3266.7f, -1585.0f, VerandaZ + 26.6f), Here(3298.0f, -1585.0f, VerandaZ + 122.0f), 3.2f, true);
		KitPiece(TEXT("DtShovelBlade") + Qn, DeckLook, BoxMesh.Get(), Here(3263.3f, -1585.0f, VerandaZ + 16.2f), FVector(2.2f, 26.0f, 34.0f),
			FRotator(-18.15f, Turned, 0.0f), true);
		// A straw rope bound round each stone lantern's shaft (86 across, from 36 to 120 up; lanterns at (2650, +-1350)).
		Drum(TEXT("DtLanternRopeL"), ThatchLook, 2650.0f, -1350.0f, VerandaZ + 92.0f, 95.0f, 95.0f, 9.0f, 0.0f, false);
		Drum(TEXT("DtLanternRopeR"), ThatchLook, 2650.0f, 1350.0f, VerandaZ + 92.0f, 95.0f, 95.0f, 9.0f, 0.0f, false);
		// Snow viewing behind folding screen A (the screen: x 1920..2440, y 1452..1508; this is its sheltered side, no
		// lane here): two cushions, a brazier between them, a tray with two tea cups, a snow rabbit.
		Tinted(TEXT("DtCushion0") + Qn, DeepHere, ChamferMesh.Get(), Here(1985.0f, 1582.0f, VerandaZ + 3.5f), FVector(52.0f, 52.0f, 7.0f),
			FRotator(0.0f, 8.0f + Turned, 0.0f));
		Tinted(TEXT("DtCushion1") + Qn, DeepHere, ChamferMesh.Get(), Here(2138.0f, 1586.0f, VerandaZ + 3.5f), FVector(52.0f, 52.0f, 7.0f),
			FRotator(0.0f, -6.0f + Turned, 0.0f));
		Drum(TEXT("DtHibachi"), NavyLook, 2061.0f, 1596.0f, VerandaZ, 40.0f, 40.0f, 25.0f, 0.0f, true);
		Drum(TEXT("DtHibachiEmber"), TorchLook, 2061.0f, 1596.0f, VerandaZ + 25.0f, 14.0f, 14.0f, 0.8f, 0.0f, false);
		KitPiece(TEXT("DtTray") + Qn, BlackLook, BoxMesh.Get(), Here(2061.0f, 1668.0f, VerandaZ + 1.2f), FVector(46.0f, 30.0f, 2.4f),
			FRotator(0.0f, Turned, 0.0f), false);
		Drum(TEXT("DtCup0"), WhiteLook, 2051.0f, 1664.0f, VerandaZ + 2.4f, 7.5f, 7.5f, 6.0f, 0.0f, false);
		Drum(TEXT("DtCup1"), WhiteLook, 2071.0f, 1672.0f, VerandaZ + 2.4f, 7.5f, 7.5f, 6.0f, 0.0f, false);
		SnowLump(TEXT("DtRabbit"), 1985.0f, 1668.0f, VerandaZ + 6.0f, FVector(28.0f, 18.0f, 16.0f), 0.0f)->SetCastShadow(true);
		for (int32 Ear = 0; Ear < 2; ++Ear)
		{
			const float EarSide = Ear == 0 ? -1.0f : 1.0f;
			KitPiece(FString::Printf(TEXT("DtRabbitEar%d"), Ear) + Qn, GreenLeafLook, BallShape, Here(1988.0f, 1668.0f + EarSide * 3.2f, VerandaZ + 13.8f),
				FVector(10.0f, 3.4f, 1.8f), FRotator(0.0f, EarSide * 12.0f + Turned, 0.0f), false);
			KitPiece(FString::Printf(TEXT("DtRabbitEye%d"), Ear) + Qn, RedLook, BallShape, Here(1996.5f, 1668.0f + EarSide * 4.2f, VerandaZ + 8.6f),
				FVector(2.6f, 2.6f, 2.6f), FRotator::ZeroRotator, false);
		}

		// ============================================================ Outside the walls
		// "Apron": snow ground from the wall's foot out to the old snow field (x 5600), one long strip a quarter (the four
		// make a ring, pinwheel fashion), and the triangle behind the bevel wall (a little lower, under the strips where
		// they overlap). Nothing was there before.
		Snowy(TEXT("DtApron") + Qn, BoxMesh.Get(), Here(4451.0f, 1149.0f, -50.0f),
			SnowStage::Spread(FVector(2298.0f, 8902.0f, 100.0f)), FRotator(0.0f, Turned, 0.0f));
		Snowy(TEXT("DtApronCorner") + Qn, BoxMesh.Get(), Here(2923.5f, 2923.5f, -51.5f),
			FVector(1075.0f, 2146.0f, 100.0f), FRotator(0.0f, 45.0f + Turned, 0.0f));
		// A reed fence under snow on the +Y side (1030 cm outside the edge, 108 cm high).
		KitPiece(TEXT("DtFence") + Qn, ThatchLook, BoxMesh.Get(), Here(4330.0f, 1350.0f, 50.0f), FVector(10.0f, 1400.0f, 100.0f),
			FRotator(0.0f, Turned, 0.0f), true);
		KitPiece(TEXT("DtFenceRail") + Qn, TimberLook, BoxMesh.Get(), Here(4330.0f, 1350.0f, 72.0f), FVector(16.0f, 1400.0f, 7.0f),
			FRotator(0.0f, Turned, 0.0f), false);
		Snowy(TEXT("DtFenceSnow") + Qn, ChamferMesh.Get(), Here(4330.0f, 1350.0f, 104.0f), FVector(24.0f, 1400.0f, 10.0f),
			FRotator(0.0f, Turned, 0.0f));
		// A garden pine under snow on the -Y side, inside its yukitsuri: a tall pole beside the trunk, a straw knot at
		// its top, straw ropes from the top down to the ground all round.
		Rod(TEXT("DtGardenPineTrunk") + Qn, BarkLook, Here(4820.0f, -1450.0f, -6.0f), Here(4838.0f, -1438.0f, 262.0f), 34.0f, true);
		KitPiece(TEXT("DtGardenPinePad0") + Qn, PineLeafLook, BallShape, Here(4840.0f, -1436.0f, 300.0f), FVector(320.0f, 300.0f, 120.0f), FRotator(0.0f, Turned, 0.0f), true);
		KitPiece(TEXT("DtGardenPinePad1") + Qn, PineLeafLook, BallShape, Here(4722.0f, -1492.0f, 208.0f), FVector(240.0f, 220.0f, 88.0f), FRotator(0.0f, Turned, 0.0f), true);
		KitPiece(TEXT("DtGardenPinePad2") + Qn, PineLeafLook, BallShape, Here(4928.0f, -1372.0f, 196.0f), FVector(230.0f, 240.0f, 84.0f), FRotator(0.0f, Turned, 0.0f), true);
		SnowLump(TEXT("DtGardenPineSnow0"), 4840.0f, -1436.0f, 338.0f, FVector(245.0f, 225.0f, 66.0f), 0.0f);
		SnowLump(TEXT("DtGardenPineSnow1"), 4722.0f, -1492.0f, 236.0f, FVector(180.0f, 165.0f, 48.0f), 0.0f);
		SnowLump(TEXT("DtGardenPineSnow2"), 4928.0f, -1372.0f, 222.0f, FVector(172.0f, 180.0f, 46.0f), 0.0f);
		Rod(TEXT("DtYukiPole") + Qn, DeckLook, Here(4852.0f, -1452.0f, 0.0f), Here(4852.0f, -1452.0f, 650.0f), 11.0f, true);
		KitPiece(TEXT("DtYukiKnot") + Qn, ThatchLook, ConeMesh.Get(), Here(4852.0f, -1452.0f, 670.0f), FVector(20.0f, 20.0f, 44.0f), FRotator::ZeroRotator, false);
		for (int32 Cord = 0; Cord < 6; ++Cord)
		{
			const float CordAngle = FMath::DegreesToRadians(30.0f + 60.0f * Cord);
			Rod(FString::Printf(TEXT("DtYukiCord%d"), Cord) + Qn, ThatchLook, Here(4852.0f, -1452.0f, 640.0f),
				Here(4852.0f + 290.0f * FMath::Cos(CordAngle), -1452.0f + 290.0f * FMath::Sin(CordAngle), 0.0f), 3.2f, false);
		}
		// Real rocks under snow.
		Stone(TEXT("DtGardenRock0") + Qn, Here(4560.0f, -1150.0f, 0.0f), FVector(230.0f, 190.0f, 95.0f), 30.0f + Turned);
		Stone(TEXT("DtGardenRock1") + Qn, Here(4430.0f, 470.0f, 0.0f), FVector(190.0f, 160.0f, 80.0f), -50.0f + Turned);
		// The far castle wall, on the old snow field (its top at -10) near its outer edge: a snowed stone base, white
		// plaster, a slate roof pitched toward the stage (the roof tiles are drawn on sloped faces only), snow on the ridge.
		KitPiece(TEXT("DtCastleBase") + Qn, SnowRockLook, BoxMesh.Get(), Here(8560.0f, 0.0f, 140.0f), FVector(240.0f, 9600.0f, 300.0f),
			FRotator(0.0f, Turned, 0.0f), false);
		KitPiece(TEXT("DtCastleWall") + Qn, PlasterLook, BoxMesh.Get(), Here(8560.0f, 0.0f, 409.0f), FVector(110.0f, 9600.0f, 238.0f),
			FRotator(0.0f, Turned, 0.0f), false);
		KitPiece(TEXT("DtCastleRoof") + Qn, SlateLook, BoxMesh.Get(), Here(8500.0f, 0.0f, 540.0f), FVector(250.0f, 9700.0f, 16.0f),
			FRotator(22.0f, Turned, 0.0f), false);
		Snowy(TEXT("DtCastleSnow") + Qn, ChamferMesh.Get(), Here(8612.0f, 0.0f, 594.0f), FVector(70.0f, 9700.0f, 22.0f),
			FRotator(0.0f, Turned, 0.0f));
	}
}

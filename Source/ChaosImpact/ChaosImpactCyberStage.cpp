#include "ChaosImpactCyberStage.h"

#include "ChaosImpact.h"
#include "ChaosImpactBall.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactSfx.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/Paths.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraFunctionLibrary.h"
#include "UObject/ConstructorHelpers.h"

namespace CyberStage
{
	/** The hologram court in the middle: low enough to step up onto from anywhere round it (not only by its ramps). */
	constexpr float CenterCourtTop = 40.0f;
	constexpr float OverpassTop = 120.0f;
	/** The sound barriers round the junction (low enough not to throw the lanes along them into deep shadow). */
	constexpr float WallHeight = 320.0f;

	const FVector QuarterSpawnOffsets[] =
	{
		FVector(2950.0f, 0.0f, OverpassTop),    // elevated highway overpass
		FVector(2450.0f, 1750.0f, 0.0f),        // corner retreat pocket behind the sound barrier
		FVector(1750.0f, -700.0f, 0.0f)         // main asphalt lane beside the reflector wall
	};

	const FVector QuarterBallOffsets[] =
	{
		FVector(2750.0f, 780.0f, OverpassTop),  // overpass flank pad
		FVector(1550.0f, 0.0f, 0.0f)            // approach lane in front of the center ramp
	};

	FVector Turn(const FVector& Offset, const int32 Quarter)
	{
		return FRotator(0.0f, 90.0f * Quarter, 0.0f).RotateVector(Offset);
	}

	FVector Spread(const FVector& Layout)
	{
		return FVector(Layout.X * AChaosImpactCyberStage::LayoutScale, Layout.Y * AChaosImpactCyberStage::LayoutScale, Layout.Z);
	}
}

FVector AChaosImpactCyberStage::GetGateOffset(const int32 Gate)
{
	const FVector Corner = FVector(1.0f, 1.0f, 0.0f).GetSafeNormal() * 1160.0f;
	return CyberStage::Spread(CyberStage::Turn(Corner, FMath::Clamp(Gate, 0, 3)));
}

FVector AChaosImpactCyberStage::GetGateNormal(const int32 Gate)
{
	// Faces inward/outward along the diagonal (45 deg + Quarter * 90 deg).
	return CyberStage::Turn(FVector(1.0f, 1.0f, 0.0f).GetSafeNormal(), FMath::Clamp(Gate, 0, 3));
}

AChaosImpactCyberStage::AChaosImpactCyberStage()
{
	CrashBallStartOffset = FVector(0, 0, CyberStage::CenterCourtTop + 40.0f);
	CrashRouteMaterial = FSoftObjectPath(TEXT("/Game/ChaosImpact/Versus/M_StageMetalFloor.M_StageMetalFloor"));
	Team0GoalOffset = FVector(-2950, 0, 120);
	Team1GoalOffset = FVector(2950, 0, 120);
	// クラッシュボール: the goals (pedestals) at opposite corners (the ground round them is cleared), and the ways round to them.
	SetCrashDiagonalGoals(FVector(-2400, -2400, 0), FVector(2400, 2400, 0), {FVector(150, 150, 70), FVector(0, 600, 40), FVector(0, 1350, 0), FVector(150, 2700, 120), FVector(1500, 2850, 60), FVector(2100, 2400, 0)}, {FVector(-150, -150, 70), FVector(0, -600, 40), FVector(0, -1350, 0), FVector(-150, -2700, 120), FVector(-1500, -2850, 60), FVector(-2100, -2400, 0)});
	CrashBallExtraBallOffsets = {FVector(-900, 650, 0), FVector(900, -650, 0)};
	for (const float Sign : {-1.f, 1.f})
	{
		FChaosImpactCrashRoutePart Ramp;
		Ramp.Start = FVector(Sign * 600, 0, CyberStage::CenterCourtTop + 40.0f);
		Ramp.End = FVector(Sign * 1350, 0, 0);
		Ramp.Width = 880;
		CrashRouteParts.Add(Ramp);
		Ramp.Start = FVector(Sign * 2070, 0, 0);
		Ramp.End = FVector(Sign * 2600, 0, 120);
		CrashRouteParts.Add(Ramp);
	}
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicateMovement(false);
	SetNetUpdateFrequency(10.0f);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	NeonColors = {
		FLinearColor(0.0f, 0.85f, 1.0f),    // cyan (North / +X)
		FLinearColor(1.0f, 0.08f, 0.55f),   // magenta (East / +Y)
		FLinearColor(1.0f, 0.58f, 0.02f),   // amber (South / -X)
		FLinearColor(0.35f, 1.0f, 0.12f)    // lime (West / -Y)
	};

	BallPointOffsets.Add(FVector(0.0f, 0.0f, CyberStage::CenterCourtTop + 30.0f));
	for (int32 Quarter = 0; Quarter < 4; ++Quarter)
	{
		for (const FVector& Offset : CyberStage::QuarterSpawnOffsets)
		{
			SpawnPointOffsets.Add(CyberStage::Spread(CyberStage::Turn(Offset, Quarter)));
		}
		for (const FVector& Offset : CyberStage::QuarterBallOffsets)
		{
			BallPointOffsets.Add(CyberStage::Spread(CyberStage::Turn(Offset, Quarter)));
		}
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Box(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Chamfer(TEXT("/Game/LevelPrototyping/Meshes/SM_ChamferCube.SM_ChamferCube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Game/LevelPrototyping/Meshes/SM_Cylinder.SM_Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Ring(
		TEXT("/Game/LevelPrototyping/Interactable/JumpPad/Assets/Meshes/SM_CircularBand.SM_CircularBand"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Flat(TEXT("/Game/LevelPrototyping/Materials/M_FlatCol.M_FlatCol"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Grid(
		TEXT("/Game/LevelPrototyping/Materials/MI_PrototypeGrid_Gray.MI_PrototypeGrid_Gray"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Glowing(TEXT("/Game/ChaosImpact/Versus/M_StageGlow.M_StageGlow"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MetalFloor(
		TEXT("/Game/ChaosImpact/Versus/M_StageMetalFloor.M_StageMetalFloor"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Concrete(TEXT("/Game/ChaosImpact/Versus/Splash/M_CI_Concrete.M_CI_Concrete"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Panel(TEXT("/Game/ChaosImpact/Versus/Splash/M_CI_PanelWall.M_CI_PanelWall"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Paint(TEXT("/Game/ChaosImpact/Versus/Splash/M_CI_GlossPaint.M_CI_GlossPaint"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FieldTeal(
		TEXT("/Game/ChaosImpact/solo/Stage2/Materials/MI_Field_Teal.MI_Field_Teal"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FieldAmber(
		TEXT("/Game/ChaosImpact/solo/Stage1/Materials/MI_NeonField_Amber.MI_NeonField_Amber"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> WarnMat(TEXT("/Game/ChaosImpact/FX/Kit/M_CIFX_Warn.M_CIFX_Warn"));

	BoxMesh = Box.Object;
	ChamferMesh = Chamfer.Succeeded() ? Chamfer.Object : Box.Object;
	CylinderMesh = Cylinder.Object;
	RingMesh = Ring.Object;
	FlatMaterial = Flat.Object;
	GridMaterial = Grid.Succeeded() ? Grid.Object : Flat.Object;
	GlowMaterial = Glowing.Succeeded() ? Glowing.Object : Flat.Object;
	MetalFloorMaterial = MetalFloor.Succeeded() ? MetalFloor.Object : nullptr;
	ConcreteMaterial = Concrete.Succeeded() ? Concrete.Object : nullptr;
	PanelMaterial = Panel.Succeeded() ? Panel.Object : nullptr;
	PaintMaterial = Paint.Succeeded() ? Paint.Object : nullptr;
	FieldTealMaterial = FieldTeal.Succeeded() ? FieldTeal.Object : GlowMaterial;
	FieldAmberMaterial = FieldAmber.Succeeded() ? FieldAmber.Object : GlowMaterial;
	PlaneMesh = Plane.Object;
	WarnMaterial = WarnMat.Succeeded() ? WarnMat.Object : nullptr;

	static const TCHAR* const CityPaths[] =
	{
		TEXT("Buildings/SM_Regular_Building_TwistedTower_Large"),
		TEXT("Buildings/SM_Eco_Building_Slope"),
		TEXT("Buildings/SM_Eco_Building_Terrace"),
		TEXT("Billboards/SM_Billboard_4x1_03"),
		TEXT("Billboards/SM_Billboard_4x1_03_Line"),
		TEXT("Billboards/SM_Billboard_2x1_05"),
		TEXT("Props/SM_Graffiti_03"),
		TEXT("Props/SM_Spotlight_02"),
		TEXT("Props/SM_Trash_Can_04"),
		TEXT("Props/SM_Trash_03"),
		TEXT("Sidewalks/SM_Set_B_Tiles_01"),
		TEXT("Sidewalks/SM_Set_B_Tiles_04"),
		TEXT("Sidewalks/SM_Set_B_Tiles_05"),
		TEXT("Cars/SM_Car_06"),
		TEXT("Cars/SM_Car_16"),
		TEXT("Cars/SM_Van"),
		TEXT("Props/SM_Bus_Stop_02")
	};
	static_assert(UE_ARRAY_COUNT(CityPaths) == CityCount, "one path per ECity");
	for (const TCHAR* Path : CityPaths)
	{
		const FString Full = FString::Printf(TEXT("/Game/Cartoon_City_Free/Meshes/%s.%s"), Path, *FPaths::GetBaseFilename(Path));
		ConstructorHelpers::FObjectFinder<UStaticMesh> Finder(*Full);
		CityMeshes.Add(Finder.Object);
	}

	constexpr float Half = LayoutHalfExtent;
	// Main highway cross slabs and deep sub-structure.
	AddBox(TEXT("SubStructure"), Scenery, FVector(0.0f, 0.0f, -260.0f), FVector(Half * 2.4f, Half * 2.4f, 320.0f), 0.0f, false);
	AddBox(TEXT("HighwayX"), Asphalt, FVector(0.0f, 0.0f, -50.0f), FVector(Half * 2.0f, 3600.0f, 100.0f));
	AddBox(TEXT("HighwayY"), Asphalt, FVector(0.0f, 0.0f, -50.0f), FVector(3600.0f, Half * 2.0f, 100.0f));

	BuildCenterCourt();

	for (int32 Quarter = 0; Quarter < 4; ++Quarter)
	{
		BuildQuarter(Quarter);
		BuildPulseGate(Quarter);
		BuildWalkway(Quarter);
		BuildCyberCity(Quarter);
	}

	// Cyber night grading: crisp contrast, vibrant neon bloom, cool night white balance.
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
	Look.ColorSaturation = FVector4(1.16f, 1.16f, 1.2f, 1.0f);
	Look.bOverride_ColorContrast = true;
	Look.ColorContrast = FVector4(1.08f, 1.08f, 1.1f, 1.0f);
	Look.bOverride_BloomIntensity = true;
	Look.BloomIntensity = 0.85f;
	Look.bOverride_VignetteIntensity = true;
	Look.VignetteIntensity = 0.36f;
	Look.bOverride_WhiteTemp = true;
	Look.WhiteTemp = 5400.0f;
	ApplyLookUpgrade();
	BuildDetailPass();
}

void AChaosImpactCyberStage::BuildCenterCourt()
{
	using CyberStage::CenterCourtTop;
	// Raised octagonal hologram stage in the center (+70 cm), formed by two overlapping slabs and a central pedestal.
	AddBox(TEXT("CenterSlabA"), Deck, FVector(0.0f, 0.0f, CenterCourtTop * 0.5f), FVector(1640.0f, 1160.0f, CenterCourtTop));
	AddBox(TEXT("CenterSlabB"), Deck, FVector(0.0f, 0.0f, CenterCourtTop * 0.5f), FVector(1160.0f, 1640.0f, CenterCourtTop));
	AddBox(TEXT("CenterSlabDiagA"), Deck, FVector(0.0f, 0.0f, CenterCourtTop * 0.5f), FVector(1520.0f, 1280.0f, CenterCourtTop), 45.0f);
	AddBox(TEXT("CenterSlabDiagB"), Deck, FVector(0.0f, 0.0f, CenterCourtTop * 0.5f), FVector(1280.0f, 1520.0f, CenterCourtTop), 45.0f);

	// Central Holo-Core pedestal (+30 cm above the court) where the central ball pad sits.
	AddCylinder(TEXT("CenterPedestal"), Trim, FVector(0.0f, 0.0f, CenterCourtTop), 520.0f, 30.0f);
	AddRing(TEXT("CenterPedestalRing"), Glow, FVector(0.0f, 0.0f, CenterCourtTop + 31.0f), 260.0f, 5.0f);
	AddRing(TEXT("CenterOuterRing"), Glow, FVector(0.0f, 0.0f, CenterCourtTop + 1.2f), 740.0f, 4.0f);
	AddRing(TEXT("CenterInnerRing"), NeonGlow + 1, FVector(0.0f, 0.0f, CenterCourtTop + 1.4f), 460.0f, 3.5f);

	// Overhead hologram rings high above the center (purely visual, well above camera/ball arcs).
	HoloRingRoot = CreateDefaultSubobject<USceneComponent>(TEXT("HoloRingRoot"));
	HoloRingRoot->SetupAttachment(SceneRoot);
	HoloRingRoot->SetRelativeLocation(FVector(0.0f, 0.0f, 1180.0f));
	AddPart(HoloRingRoot, TEXT("OverheadHaloOuter"), Glow, RingMesh.Get(), FVector::ZeroVector,
		FVector(920.0f * 100.0f / 70.0f, 920.0f * 100.0f / 70.0f, 18.0f * 100.0f / 13.0f), FRotator::ZeroRotator, false);
	AddPart(HoloRingRoot, TEXT("OverheadHaloInner"), NeonGlow + 1, RingMesh.Get(), FVector(0.0f, 0.0f, -45.0f),
		FVector(640.0f * 100.0f / 70.0f, 640.0f * 100.0f / 70.0f, 12.0f * 100.0f / 13.0f), FRotator(8.0f, 45.0f, 0.0f), false);
}

void AChaosImpactCyberStage::BuildQuarter(const int32 Quarter)
{
	using CyberStage::CenterCourtTop;
	using CyberStage::OverpassTop;
	using CyberStage::WallHeight;
	constexpr float Half = LayoutHalfExtent;
	const FString Q = FString::Printf(TEXT("_Q%d"), Quarter);
	const float Turned = 90.0f * Quarter;
	const uint8 NeonHere = Neon + Quarter;
	const uint8 DarkHere = NeonDark + Quarter;
	const uint8 GlowHere = NeonGlow + Quarter;
	const uint8 NextNeon = Neon + (Quarter + 1) % 4;
	const uint8 NextGlow = NeonGlow + (Quarter + 1) % 4;

	const auto At = [Quarter](const float X, const float Y, const float Z) { return CyberStage::Turn(FVector(X, Y, Z), Quarter); };
	const auto Box = [&](const TCHAR* Name, const uint8 Paint, const FVector& Location, const FVector& Size, const float Yaw,
		const bool bCollision, const bool bChamfer = false)
	{
		return AddBox(FString(Name) + Q, Paint, CyberStage::Turn(Location, Quarter), Size, Yaw + Turned, bCollision, bChamfer);
	};
	const auto Ramp = [&](const TCHAR* Name, const uint8 Paint, const FVector& Low, const FVector& High, const float Width)
	{
		return AddRamp(FString(Name) + Q, Paint, CyberStage::Turn(Low, Quarter), CyberStage::Turn(High, Quarter), Width, GlowHere);
	};

	const float Diagonal = BevelLine / UE_SQRT_2;
	const FVector CornerDir = FVector(1.0f, 0.0f, 0.0f).RotateAngleAxis(45.0f, FVector::UpVector);

	// ---- Corner highway slab and outer sound-barrier walls ------------------------------------------------------
	Box(TEXT("HighwayCorner"), Asphalt, FVector(2100.0f, 2100.0f, -50.0f), FVector(1420.0f, 2540.0f, 100.0f), 45.0f, true);
	Box(TEXT("OuterWall"), Wall, FVector(Half + 30.0f, 0.0f, WallHeight * 0.5f), FVector(60.0f, 3660.0f, WallHeight), 0.0f, true);
	Box(TEXT("OuterWallCap"), GlowHere, FVector(Half + 30.0f, 0.0f, WallHeight + 6.0f), FVector(72.0f, 3660.0f, 12.0f), 0.0f, false);
	Box(TEXT("OuterWallNeonLow"), GlowHere, FVector(Half - 3.0f, 0.0f, 150.0f), FVector(6.0f, 3560.0f, 18.0f), 0.0f, false);
	Box(TEXT("OuterWallNeonHigh"), Glow, FVector(Half - 3.0f, 0.0f, 270.0f), FVector(6.0f, 3560.0f, 10.0f), 0.0f, false);

	const FVector BevelMid = CornerDir * (Diagonal + 30.0f);
	Box(TEXT("BevelWall"), Wall, FVector(BevelMid.X, BevelMid.Y, WallHeight * 0.5f), FVector(60.0f, 2320.0f, WallHeight), 45.0f, true);
	Box(TEXT("BevelWallCap"), NextGlow, FVector(BevelMid.X, BevelMid.Y, WallHeight + 6.0f), FVector(72.0f, 2320.0f, 12.0f), 45.0f, false);
	const FVector BevelFace = CornerDir * (Diagonal - 3.0f);
	Box(TEXT("BevelWallBand"), GlowHere, FVector(BevelFace.X, BevelFace.Y, 200.0f), FVector(6.0f, 2200.0f, 20.0f), 45.0f, false);

	// ---- Road markings & crosswalks on the asphalt deck ---------------------------------------------------------
	for (int32 StripeIdx = -2; StripeIdx <= 2; ++StripeIdx)
	{
		Box(*FString::Printf(TEXT("Crosswalk%d"), StripeIdx + 2), Stripe,
			FVector(1420.0f, StripeIdx * 150.0f, 0.7f), FVector(220.0f, 70.0f, 1.2f), 0.0f, false);
	}
	Box(TEXT("LaneLineL"), GlowHere, FVector(1950.0f, -920.0f, 0.7f), FVector(880.0f, 16.0f, 1.2f), 0.0f, false);
	Box(TEXT("LaneLineR"), GlowHere, FVector(1950.0f, 920.0f, 0.7f), FVector(880.0f, 16.0f, 1.2f), 0.0f, false);

	// ---- Center court cardinal ramp & corner reflector pylon ----------------------------------------------------
	Ramp(TEXT("CenterRamp"), Trim, FVector(1220.0f, 0.0f, 0.0f), FVector(820.0f, 0.0f, CenterCourtTop), 440.0f);
	Box(TEXT("CenterEdgeGlowL"), GlowHere, FVector(820.0f, 400.0f, CenterCourtTop + 1.5f), FVector(10.0f, 360.0f, 3.0f), 0.0f, false);
	Box(TEXT("CenterEdgeGlowR"), GlowHere, FVector(820.0f, -400.0f, CenterCourtTop + 1.5f), FVector(10.0f, 360.0f, 3.0f), 0.0f, false);

	// Angled hologram reflector pylon on the corner of the center court: banks shots cleanly across the middle.
	const FVector PylonAt(540.0f, 540.0f, CenterCourtTop + 95.0f);
	Box(TEXT("HoloPylon"), Trim, PylonAt, FVector(70.0f, 240.0f, 190.0f), 45.0f, true, true);
	Box(TEXT("HoloPylonNeon"), GlowHere, PylonAt + FVector(0.0f, 0.0f, 98.0f), FVector(76.0f, 244.0f, 8.0f), 45.0f, false);
	Box(TEXT("HoloPylonBand"), Glow, PylonAt, FVector(78.0f, 246.0f, 18.0f), 45.0f, false);

	// ---- Elevated Highway Overpass (+120 cm) along the outer wall -----------------------------------------------
	Box(TEXT("OverpassDeck"), Deck, FVector(2950.0f, 0.0f, OverpassTop * 0.5f), FVector(900.0f, 2500.0f, OverpassTop), 0.0f, true);
	Box(TEXT("OverpassFace"), DarkHere, FVector(2497.0f, 0.0f, OverpassTop * 0.5f), FVector(6.0f, 2500.0f, OverpassTop - 8.0f), 0.0f, false);
	Box(TEXT("OverpassEdgeGlow"), GlowHere, FVector(2504.0f, 0.0f, OverpassTop + 1.5f), FVector(10.0f, 2500.0f, 3.0f), 0.0f, false);
	AddRing(TEXT("OverpassSpawnRing") + Q, GlowHere, At(2950.0f, 0.0f, OverpassTop + 1.2f), 190.0f, 4.0f);

	// Wide ramps on both ends of the overpass so players and CPUs can ascend/descend smoothly without bottlenecks.
	Ramp(TEXT("OverpassRampN"), Trim, FVector(2900.0f, 1750.0f, 0.0f), FVector(2900.0f, 1250.0f, OverpassTop), 400.0f);
	Ramp(TEXT("OverpassRampS"), Trim, FVector(2900.0f, -1750.0f, 0.0f), FVector(2900.0f, -1250.0f, OverpassTop), 400.0f);
	// Central step block in front of the overpass so players can also hop/step up from the middle lane.
	Box(TEXT("OverpassCenterStep"), Trim, FVector(2360.0f, 0.0f, OverpassTop * 0.25f), FVector(280.0f, 520.0f, OverpassTop * 0.5f), 0.0f, true, true);

	// ---- Bank-shot reflector wall & corner retreat shelter ------------------------------------------------------
	// Tall 45-degree bank wall outside the Pulse Gate: bounces balls into the corner pocket or across the mid lane.
	Box(TEXT("ReflectorWall"), Trim, FVector(1620.0f, 1620.0f, 150.0f), FVector(64.0f, 640.0f, 300.0f), 45.0f, true, true);
	Box(TEXT("ReflectorGlowTop"), GlowHere, FVector(1620.0f, 1620.0f, 304.0f), FVector(70.0f, 620.0f, 8.0f), 45.0f, false);
	Box(TEXT("ReflectorGlowMid"), Glow, FVector(1620.0f, 1620.0f, 160.0f), FVector(72.0f, 644.0f, 14.0f), 45.0f, false);

	// L-shaped sound barrier sheltering the corner spawn/retreat pocket.
	Box(TEXT("CornerShelterA"), NeonHere, FVector(2220.0f, 1520.0f, 110.0f), FVector(460.0f, 64.0f, 220.0f), 0.0f, true, true);
	Box(TEXT("CornerShelterB"), NextNeon, FVector(1520.0f, 2220.0f, 110.0f), FVector(64.0f, 460.0f, 220.0f), 0.0f, true, true);
	Box(TEXT("CornerShelterCapA"), GlowHere, FVector(2220.0f, 1520.0f, 224.0f), FVector(464.0f, 70.0f, 8.0f), 0.0f, false);
	Box(TEXT("CornerShelterCapB"), NextGlow, FVector(1520.0f, 2220.0f, 224.0f), FVector(70.0f, 464.0f, 8.0f), 0.0f, false);

	// Jumpable cyber-bollard cover blocks in the mid lane.
	Box(TEXT("MidCoverL"), Trim, FVector(1920.0f, -680.0f, 47.5f), FVector(340.0f, 80.0f, 95.0f), -25.0f, true, true);
	Box(TEXT("MidCoverR"), Trim, FVector(1920.0f, 680.0f, 47.5f), FVector(340.0f, 80.0f, 95.0f), 25.0f, true, true);
	AddCylinder(TEXT("BollardA") + Q, NeonHere, At(1450.0f, -980.0f, 0.0f), 120.0f, 95.0f, true);
	AddRing(TEXT("BollardBandA") + Q, GlowHere, At(1450.0f, -980.0f, 70.0f), 64.0f, 8.0f);

	// Overhead highway gantry portal spanning the outer overpass.
	for (const float Side : {-1080.0f, 1080.0f})
	{
		const FString Leg = Side < 0.0f ? TEXT("S") : TEXT("N");
		AddCylinder(TEXT("GantryPost") + Leg + Q, Steel, At(3320.0f, Side, OverpassTop), 56.0f, 480.0f, false);
	}
	Box(TEXT("GantryBeam"), Steel, FVector(3320.0f, 0.0f, OverpassTop + 500.0f), FVector(80.0f, 2260.0f, 70.0f), 0.0f, false);
	Box(TEXT("GantrySign"), DarkHere, FVector(3270.0f, 0.0f, OverpassTop + 500.0f), FVector(20.0f, 1400.0f, 130.0f), 0.0f, false);
	Box(TEXT("GantrySignTrim"), GlowHere, FVector(3258.0f, 0.0f, OverpassTop + 500.0f), FVector(6.0f, 1360.0f, 18.0f), 0.0f, false);

	// ---- Urban props inside and along the perimeter -------------------------------------------------------------
	const auto Prop = [&](const TCHAR* Name, const uint8 Model, const FVector& LayoutLocation, const float Yaw, const float Scale,
		const bool bCollision)
	{
		return AddProp(FString(Name) + Q, CityMeshes[Model], CyberStage::Spread(CyberStage::Turn(LayoutLocation, Quarter)), Yaw + Turned, Scale, bCollision);
	};
	Prop(TEXT("WallBillboard"), Billboard, FVector(Half + 30.0f, 0.0f, WallHeight), 90.0f, 1.4f, false);
	Prop(TEXT("WallBillboardText"), BillboardText, FVector(Half + 30.0f, 0.0f, WallHeight), 90.0f, 1.4f, false);
	Prop(TEXT("BevelBillboard"), BillboardStand, FVector(BevelMid.X, BevelMid.Y, WallHeight), 135.0f, 1.15f, false);
	Prop(TEXT("WallGraffiti"), Graffiti, FVector(Half - 8.0f, -850.0f, 150.0f), 90.0f, 1.0f, false);
	Prop(TEXT("CornerBusStop"), BusStop, FVector(2820.0f, 2080.0f, 0.0f), 135.0f, 0.95f, true);
	Prop(TEXT("CornerBin"), TrashBin, FVector(2340.0f, 1390.0f, 0.0f), 0.0f, 1.0f, true);
}

void AChaosImpactCyberStage::BuildWalkway(const int32 Quarter)
{
	using CyberStage::OverpassTop;
	const FString Q = FString::Printf(TEXT("_%d"), Quarter);
	const float Yaw = 90.0f * Quarter;
	const auto At = [Quarter](const float X, const float Y, const float Z) { return CyberStage::Turn(FVector(X, Y, Z), Quarter); };
	const float Top = OverpassTop + 1.0f;
	// The belt (dark, a little raised), its two glowing rails, the steel comb plates at its ends.
	AddPart(nullptr, TEXT("WalkwayBelt") + Q, Steel, BoxMesh, At(WalkwayX, 0.0f, Top), FVector(WalkwayHalfWidth * 2.0f, WalkwayHalfLength * 2.0f, 2.0f),
		FRotator(0.0f, Yaw, 0.0f), false);
	for (const float Side : {-1.0f, 1.0f})
	{
		AddPart(nullptr, FString::Printf(TEXT("WalkwayRail%s"), Side < 0.0f ? TEXT("In") : TEXT("Out")) + Q, Glow, BoxMesh,
			At(WalkwayX + Side * (WalkwayHalfWidth + 6.0f), 0.0f, Top + 3.0f), FVector(10.0f, WalkwayHalfLength * 2.0f, 8.0f), FRotator(0.0f, Yaw, 0.0f), false);
		AddPart(nullptr, FString::Printf(TEXT("WalkwayComb%s"), Side < 0.0f ? TEXT("Start") : TEXT("End")) + Q, Steel, BoxMesh,
			At(WalkwayX, Side * (WalkwayHalfLength + 18.0f), Top + 1.0f), FVector(WalkwayHalfWidth * 2.0f + 24.0f, 36.0f, 4.0f), FRotator(0.0f, Yaw, 0.0f), false);
		AddPart(nullptr, FString::Printf(TEXT("WalkwayCombGlow%s"), Side < 0.0f ? TEXT("Start") : TEXT("End")) + Q, Glow, BoxMesh,
			At(WalkwayX, Side * (WalkwayHalfLength + 2.0f), Top + 3.5f), FVector(WalkwayHalfWidth * 2.0f, 4.0f, 2.0f), FRotator(0.0f, Yaw, 0.0f), false);
	}
	// The chevrons (">" pointing the way it goes), each two glowing bars under a root moved along the belt every frame.
	for (int32 Chevron = 0; Chevron < WalkwayChevrons; ++Chevron)
	{
		USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(*FString::Printf(TEXT("WalkwayChevron%d%s"), Chevron, *Q));
		Root->SetupAttachment(SceneRoot);
		Root->SetRelativeLocation(At(WalkwayX, -WalkwayHalfLength + Chevron * (2.0f * WalkwayHalfLength / WalkwayChevrons), Top + 2.0f));
		Root->SetRelativeRotation(FRotator(0.0f, Yaw, 0.0f));
		WalkwayChevronRoots.Add(Root);
		for (const float Side : {-1.0f, 1.0f})
		{
			// From the tip (on the line, ahead) back to the side: 74 long, leaning 42 degrees.
			AddPart(Root, FString::Printf(TEXT("WalkwayArm%d%s"), Chevron, Side < 0.0f ? TEXT("L") : TEXT("R")) + Q, Glow, BoxMesh,
				FVector(Side * 27.5f, 5.0f, 0.0f), FVector(74.0f, 14.0f, 2.0f), FRotator(0.0f, Side < 0.0f ? -137.7f : -42.3f, 0.0f), false);
		}
	}
}

bool AChaosImpactCyberStage::GetWalkwayPush(const FVector& FootLocation, FVector& OutVelocity) const
{
	const FVector Local = GetActorTransform().InverseTransformPosition(FootLocation);
	for (int32 Quarter = 0; Quarter < 4; ++Quarter)
	{
		const FVector Along = FRotator(0.0f, -90.0f * Quarter, 0.0f).RotateVector(Local);
		if (FMath::Abs(Along.X - WalkwayX) <= WalkwayHalfWidth && FMath::Abs(Along.Y) <= WalkwayHalfLength
			&& Along.Z > CyberStage::OverpassTop - 40.0f && Along.Z < CyberStage::OverpassTop + 60.0f)
		{
			OutVelocity = GetActorTransform().TransformVectorNoScale(CyberStage::Turn(FVector(0.0f, WalkwaySpeed, 0.0f), Quarter));
			return true;
		}
	}
	return false;
}

void AChaosImpactCyberStage::TickWalkways(const float DeltaSeconds)
{
	const float Step = FMath::Min(DeltaSeconds, 0.1f);
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		AChaosImpactCharacter* Character = *It;
		// The machine that moves them carries them: its own players, and the host its CPUs (a guest's own moves are trusted).
		if (!Character || !(Character->IsLocallyControlled() || (HasAuthority() && !Character->IsPlayerControlled())))
		{
			continue;
		}
		const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		if (!Movement || !Movement->IsMovingOnGround())
		{
			continue;
		}
		const float Half = Character->GetCapsuleComponent() ? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.0f;
		FVector Push;
		if (GetWalkwayPush(Character->GetActorLocation() - FVector(0.0f, 0.0f, Half), Push))
		{
			Character->AddActorWorldOffset(Push * Step, true);
		}
	}
}

void AChaosImpactCyberStage::UpdateWalkwaysLook()
{
	// The chevrons flow at the belt's own speed, from the start comb to the end one, shrinking in and out at the ends.
	const float Clock = static_cast<float>(FMath::Fmod(GetServerNow(), 3600.0));
	const float Length = 2.0f * WalkwayHalfLength;
	const float Spacing = Length / WalkwayChevrons;
	for (int32 Index = 0; Index < WalkwayChevronRoots.Num(); ++Index)
	{
		USceneComponent* Root = WalkwayChevronRoots[Index];
		if (!Root)
		{
			continue;
		}
		const int32 Quarter = Index / WalkwayChevrons;
		const int32 Chevron = Index % WalkwayChevrons;
		const float Along = FMath::Fmod(Chevron * Spacing + Clock * WalkwaySpeed, Length) - WalkwayHalfLength;
		const float Edge = FMath::Clamp((WalkwayHalfLength - FMath::Abs(Along)) / 160.0f, 0.0f, 1.0f);
		Root->SetRelativeLocation(CyberStage::Turn(FVector(WalkwayX, Along, CyberStage::OverpassTop + 3.0f), Quarter));
		Root->SetRelativeScale3D(FVector(FMath::Max(Edge, 0.01f)));
		Root->SetVisibility(Edge > 0.02f, true);
	}
}

void AChaosImpactCyberStage::BuildPulseGate(const int32 Gate)
{
	// Diagonal gate between the central court pillar (860, 860) and the outer reflector wall (1460, 1460).
	const FString Name = FString::Printf(TEXT("PulseGate%d"), Gate);
	const float Turned = 90.0f * Gate;
	const float Yaw = 45.0f + Turned;
	const uint8 GlowHere = NeonGlow + Gate;
	const FVector Center = GetGateOffset(Gate);
	const FVector Tangent = FRotator(0.0f, Yaw, 0.0f).RotateVector(FVector(0.0f, 1.0f, 0.0f));

	for (const float Sign : {-1.0f, 1.0f})
	{
		const FVector PostAt = Center + Tangent * Sign * (GateHalfWidth + 32.0f);
		AddPart(SceneRoot, FString::Printf(TEXT("%sPost%d"), *Name, Sign > 0 ? 1 : 0), Steel, ChamferMesh.Get(),
			PostAt + FVector(0.0f, 0.0f, GateHeight * 0.5f), FVector(70.0f, 70.0f, GateHeight), FRotator(0.0f, Yaw, 0.0f), true);
		AddPart(SceneRoot, FString::Printf(TEXT("%sEmitter%d"), *Name, Sign > 0 ? 1 : 0), GlowHere, BoxMesh.Get(),
			PostAt - Tangent * Sign * 34.0f + FVector(0.0f, 0.0f, GateHeight * 0.5f), FVector(14.0f, 10.0f, GateHeight - 40.0f),
			FRotator(0.0f, Yaw, 0.0f), false);
	}
	// Threshold strip on the asphalt so players always see where the barrier forms.
	AddPart(SceneRoot, Name + TEXT("Threshold"), GlowHere, BoxMesh.Get(), Center + FVector(0.0f, 0.0f, 1.0f),
		FVector(24.0f, GateHalfWidth * 2.0f, 2.0f), FRotator(0.0f, Yaw, 0.0f), false);

	// Overhead lintel bar.
	UStaticMeshComponent* TopBar = AddPart(SceneRoot, Name + TEXT("TopBar"), GlowHere, BoxMesh.Get(),
		Center + FVector(0.0f, 0.0f, GateHeight + 14.0f), FVector(36.0f, GateHalfWidth * 2.0f + 80.0f, 22.0f),
		FRotator(0.0f, Yaw, 0.0f), false);
	GateTopBars.Add(TopBar);

	// Translucent energy barrier plane (no static physics collision so dashing characters can pass through;
	// server handles ball reflection and non-dashing character knockback).
	UStaticMeshComponent* Field = CreateDefaultSubobject<UStaticMeshComponent>(*(Name + TEXT("Field")));
	Field->SetupAttachment(SceneRoot);
	Field->SetStaticMesh(BoxMesh.Get());
	Field->SetMaterial(0, Gate % 2 == 0 ? FieldTealMaterial.Get() : FieldAmberMaterial.Get());
	Field->SetRelativeLocation(Center + FVector(0.0f, 0.0f, GateHeight * 0.5f));
	Field->SetRelativeRotation(FRotator(0.0f, Yaw, 0.0f));
	Field->SetRelativeScale3D(FVector(10.0f, GateHalfWidth * 2.0f, GateHeight - 20.0f) / 100.0f);
	Field->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Field->SetCastShadow(false);
	Field->SetVisibility(false);
	GateFields.Add(Field);

	// While the barrier is coming: a pale red danger strip on the floor where it will stand (touching it hurts), filling
	// from one post to the other (the boss's ground warning).
	UStaticMeshComponent* Area = CreateDefaultSubobject<UStaticMeshComponent>(*(Name + TEXT("WarnArea")));
	Area->SetupAttachment(SceneRoot);
	Area->SetStaticMesh(PlaneMesh.Get());
	if (WarnMaterial)
	{
		Area->SetMaterial(0, WarnMaterial.Get());
	}
	Area->SetRelativeLocation(Center + FVector(0.0f, 0.0f, 4.0f));
	Area->SetRelativeRotation(FRotator(0.0f, Yaw + 90.0f, 0.0f));
	Area->SetRelativeScale3D(FVector(GateHalfWidth * 2.0f + 60.0f, GateWarnDepth, 100.0f) / 100.0f);
	Area->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Area->SetCastShadow(false);
	Area->SetGenerateOverlapEvents(false);
	Area->SetVisibility(false);
	GateWarnAreas.Add(Area);

	UPointLightComponent* Light = CreateDefaultSubobject<UPointLightComponent>(*(Name + TEXT("Light")));
	Light->SetupAttachment(SceneRoot);
	Light->SetRelativeLocation(Center + FVector(0.0f, 0.0f, 160.0f));
	Light->SetLightColor(Gate % 2 == 0 ? FLinearColor(0.0f, 0.9f, 1.0f) : FLinearColor(1.0f, 0.45f, 0.1f));
	Light->SetIntensity(1200.0f);
	Light->SetAttenuationRadius(950.0f);
	Light->SetCastShadows(false);
	GateLights.Add(Light);
}

void AChaosImpactCyberStage::BuildCyberCity(const int32 Quarter)
{
	// Placed beyond 6200 units so the opening camera sweep (radius 5600) never clips a building.
	const FString Q = FString::Printf(TEXT("_Q%d"), Quarter);
	const float Turned = 90.0f * Quarter;
	const uint8 GlowHere = NeonGlow + Quarter;
	const uint8 NextNeon = Neon + (Quarter + 1) % 4;
	const auto CityProp = [&](const FString& Name, const uint8 Model, const FVector& Location, const float Yaw, const float Scale)
	{
		return AddProp(Name + Q, CityMeshes[Model], CyberStage::Turn(Location, Quarter), Yaw + Turned, Scale, false);
	};

	// Outer elevated highway viaduct running parallel to this side wall.
	AddPart(SceneRoot, TEXT("ViaductDeck") + Q, Scenery, BoxMesh.Get(), CyberStage::Turn(FVector(6600.0f, 0.0f, -80.0f), Quarter),
		FVector(1400.0f, 11000.0f, 120.0f), FRotator(0.0f, Turned, 0.0f), false);
	AddPart(SceneRoot, TEXT("ViaductNeonIn") + Q, GlowHere, BoxMesh.Get(), CyberStage::Turn(FVector(5900.0f, 0.0f, -15.0f), Quarter),
		FVector(24.0f, 11000.0f, 18.0f), FRotator(0.0f, Turned, 0.0f), false);
	AddPart(SceneRoot, TEXT("ViaductNeonOut") + Q, Glow, BoxMesh.Get(), CyberStage::Turn(FVector(7300.0f, 0.0f, -15.0f), Quarter),
		FVector(24.0f, 11000.0f, 18.0f), FRotator(0.0f, Turned, 0.0f), false);

	const uint8 Tiles[] = {TileA, TileB, TileC};
	for (int32 Row = 0; Row < 5; ++Row)
	{
		CityProp(FString::Printf(TEXT("CityTile%d"), Row), Tiles[Row % 3],
			FVector(7800.0f, -3000.0f + Row * 1500.0f, -20.0f), 90.0f * (Row % 4), 1.0f);
	}
	CityProp(TEXT("SkyscraperMain"), TwistedTower, FVector(8200.0f, 7800.0f, -20.0f), 45.0f, 0.85f);
	CityProp(TEXT("SkyscraperNorth"), EcoTerrace, FVector(8300.0f, -2400.0f, -20.0f), 0.0f, 0.8f);
	CityProp(TEXT("SkyscraperSouth"), EcoSlope, FVector(8300.0f, 2400.0f, -20.0f), 0.0f, 0.8f);
	CityProp(TEXT("ViaductCarA"), CarA, FVector(6300.0f, -1800.0f, -18.0f), 90.0f, 1.0f);
	CityProp(TEXT("ViaductCarB"), CarB, FVector(6900.0f, 1400.0f, -18.0f), -90.0f, 1.0f);
	CityProp(TEXT("ViaductVan"), Van, FVector(6300.0f, 2600.0f, -18.0f), 90.0f, 1.0f);

	// Fallback cyber monoliths so the skyline still looks rich even if Cartoon City Free is absent.
	AddPart(SceneRoot, TEXT("CyberMonolithA") + Q, Scenery, BoxMesh.Get(), CyberStage::Turn(FVector(8800.0f, -3600.0f, 900.0f), Quarter),
		FVector(900.0f, 900.0f, 2400.0f), FRotator(0.0f, Turned, 0.0f), false);
	AddPart(SceneRoot, TEXT("CyberMonolithStripA") + Q, GlowHere, BoxMesh.Get(), CyberStage::Turn(FVector(8340.0f, -3600.0f, 1100.0f), Quarter),
		FVector(16.0f, 680.0f, 1800.0f), FRotator(0.0f, Turned, 0.0f), false);
	AddPart(SceneRoot, TEXT("CyberMonolithB") + Q, NextNeon, BoxMesh.Get(), CyberStage::Turn(FVector(9200.0f, 3800.0f, 1200.0f), Quarter),
		FVector(1100.0f, 1100.0f, 3000.0f), FRotator(0.0f, Turned + 15.0f, 0.0f), false);

	// Sweeping sky searchlight mounted on the outer viaduct.
	USceneComponent* SearchRoot = CreateDefaultSubobject<USceneComponent>(*(TEXT("SearchlightRoot") + Q));
	SearchRoot->SetupAttachment(SceneRoot);
	SearchRoot->SetRelativeLocation(CyberStage::Turn(FVector(6100.0f, 3100.0f, 80.0f), Quarter));
	SearchRoot->SetRelativeRotation(FRotator(0.0f, Turned, 0.0f));
	SearchlightRoots.Add(SearchRoot);
	AddPart(SearchRoot, TEXT("SearchBeam") + Q, GlowHere, CylinderMesh.Get(), FVector(0.0f, 0.0f, 0.0f),
		FVector(90.0f, 90.0f, 2800.0f), FRotator(22.0f, 0.0f, 14.0f), false);

	// Hovering traffic drone cruising above the outer highway.
	USceneComponent* Drone = CreateDefaultSubobject<USceneComponent>(*(TEXT("DroneRoot") + Q));
	Drone->SetupAttachment(SceneRoot);
	Drone->SetRelativeLocation(CyberStage::Turn(FVector(5100.0f, 0.0f, 520.0f), Quarter));
	Drone->SetRelativeRotation(FRotator(0.0f, Turned, 0.0f));
	DroneRoots.Add(Drone);
	AddPart(Drone, TEXT("DroneBody") + Q, Steel, ChamferMesh.Get(), FVector::ZeroVector, FVector(180.0f, 320.0f, 65.0f),
		FRotator::ZeroRotator, false);
	AddPart(Drone, TEXT("DroneHeadlight") + Q, GlowHere, BoxMesh.Get(), FVector(-92.0f, 0.0f, 0.0f), FVector(12.0f, 220.0f, 24.0f),
		FRotator::ZeroRotator, false);
}

UStaticMeshComponent* AChaosImpactCyberStage::AddPart(USceneComponent* Parent, const FString& Name, const uint8 Paint,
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

	const bool bGlow = Paint == Glow || (Paint >= NeonGlow && Paint < NeonGlow + 4);
	UMaterialInterface* Surface = FlatMaterial.Get();
	if (bGlow)
	{
		Surface = GlowMaterial.Get();
	}
	else if (Paint == Deck && MetalFloorMaterial)
	{
		Surface = MetalFloorMaterial.Get();
	}
	else if ((Paint == Asphalt || Paint == Trim) && ConcreteMaterial)
	{
		Surface = ConcreteMaterial.Get();
	}
	else if ((Paint == Wall || Paint == Scenery) && PanelMaterial)
	{
		Surface = PanelMaterial.Get();
	}
	else if (Paint != Steel && PaintMaterial)
	{
		Surface = PaintMaterial.Get();
	}
	Block->SetMaterial(0, Surface);
	Block->ComponentTags.Add(FName(*FString::Printf(TEXT("CIPaint%d"), Paint)));
	return Block;
}

UStaticMeshComponent* AChaosImpactCyberStage::AddBox(const FString& Name, const uint8 Paint, const FVector& Location,
	const FVector& Size, const float Yaw, const bool bCollision, const bool bChamfer)
{
	return AddPart(SceneRoot, Name, Paint, bChamfer ? ChamferMesh.Get() : BoxMesh.Get(), CyberStage::Spread(Location), CyberStage::Spread(Size),
		FRotator(0.0f, Yaw, 0.0f), bCollision);
}

UStaticMeshComponent* AChaosImpactCyberStage::AddCylinder(const FString& Name, const uint8 Paint, const FVector& Location,
	const float Diameter, const float Height, const bool bCollision)
{
	return AddPart(SceneRoot, Name, Paint, CylinderMesh.Get(), CyberStage::Spread(Location),
		FVector(Diameter * LayoutScale, Diameter * LayoutScale, Height), FRotator::ZeroRotator, bCollision);
}

UStaticMeshComponent* AChaosImpactCyberStage::AddRing(const FString& Name, const uint8 Paint, const FVector& Location,
	const float Radius, const float Thickness)
{
	UStaticMeshComponent* Block = AddPart(SceneRoot, Name, Paint, RingMesh.Get(), CyberStage::Spread(Location),
		FVector(Radius * LayoutScale * 100.0f / 70.0f, Radius * LayoutScale * 100.0f / 70.0f, Thickness * 100.0f / 13.0f),
		FRotator::ZeroRotator, false);
	return Block;
}

UStaticMeshComponent* AChaosImpactCyberStage::AddRamp(const FString& Name, const uint8 Paint, const FVector& LayoutLow,
	const FVector& LayoutHigh, const float LayoutWidth, const uint8 EdgePaint)
{
	const FVector Low = CyberStage::Spread(LayoutLow);
	const FVector High = CyberStage::Spread(LayoutHigh);
	const float Width = LayoutWidth * LayoutScale;
	const FVector Along = High - Low;
	const float Run = Along.Size2D();
	const float Length = Along.Size();
	const FRotator Slope(FMath::RadiansToDegrees(FMath::Atan2(Along.Z, Run)), Along.Rotation().Yaw, 0.0f);
	const float Thickness = FMath::Max(80.0f, Along.Z / FMath::Cos(FMath::DegreesToRadians(Slope.Pitch)) + 60.0f);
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

UStaticMeshComponent* AChaosImpactCyberStage::AddProp(const FString& Name, UStaticMesh* Mesh, const FVector& Location,
	const float Yaw, const float Scale, const bool bCollision)
{
	if (!Mesh)
	{
		return nullptr;
	}
	UStaticMeshComponent* Prop = CreateDefaultSubobject<UStaticMeshComponent>(*Name);
	Prop->SetupAttachment(SceneRoot);
	Prop->SetStaticMesh(Mesh);
	Prop->SetRelativeLocation(Location);
	Prop->SetRelativeRotation(FRotator(0.0f, Yaw, 0.0f));
	Prop->SetRelativeScale3D(FVector(Scale));
	if (bCollision)
	{
		Prop->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Prop->SetCollisionObjectType(ECC_WorldStatic);
		Prop->SetCollisionResponseToAllChannels(ECR_Block);
	}
	else
	{
		Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	Prop->SetGenerateOverlapEvents(false);
	Prop->bEditableWhenInherited = true;
	return Prop;
}

void AChaosImpactCyberStage::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	MakeWallsSeeThrough({TEXT("OuterWall"), TEXT("BevelWall"), TEXT("Gantry")}, GlowMaterial);
	ApplyPalette();
}

void AChaosImpactCyberStage::BeginPlay()
{
	Super::BeginPlay();
	MakeWallsSeeThrough({TEXT("OuterWall"), TEXT("BevelWall"), TEXT("Gantry")}, GlowMaterial);
	HideNearCamera({TEXT("WallBillboard"), TEXT("BevelBillboard"), TEXT("WallGraffiti")});
	ApplyPalette();
	GateFieldLooks.Reset();
	for (UStaticMeshComponent* Field : GateFields)
	{
		GateFieldLooks.Add(Field ? Field->CreateDynamicMaterialInstance(0) : nullptr);
	}
	GateWarnLooks.Reset();
	for (UStaticMeshComponent* Area : GateWarnAreas)
	{
		UMaterialInstanceDynamic* Look = Area ? Area->CreateDynamicMaterialInstance(0) : nullptr;
		if (Look)
		{
			Look->SetScalarParameterValue(TEXT("Lane"), 1.0f);
			Look->SetScalarParameterValue(TEXT("Aspect"), (GateHalfWidth * 2.0f + 60.0f) / GateWarnDepth);
			Look->SetScalarParameterValue(TEXT("Speed"), 0.6f);
		}
		GateWarnLooks.Add(Look);
	}
	UpdateGatesLook(0.0f);
}

void AChaosImpactCyberStage::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AChaosImpactCyberStage, GatePattern);
	DOREPLIFETIME(AChaosImpactCyberStage, GateStartedAt);
}

FLinearColor AChaosImpactCyberStage::GetPaintColor(const uint8 Paint) const
{
	const auto NeonAt = [this](const int32 Quarter)
	{
		return NeonColors.IsValidIndex(Quarter) ? NeonColors[Quarter] : FLinearColor(0.0f, 0.85f, 1.0f);
	};
	if (Paint >= NeonGlow) { return NeonAt(Paint - NeonGlow); }
	if (Paint >= NeonDark) { return NeonAt(Paint - NeonDark) * 0.3f; }
	if (Paint >= Neon) { return NeonAt(Paint - Neon); }
	switch (Paint)
	{
	case Asphalt: return AsphaltColor;
	case Deck: return DeckColor;
	case Wall: return WallColor;
	case Trim: return TrimColor;
	case Glow: return GlowColor;
	case Stripe: return StripeColor;
	case Steel: return FLinearColor(0.05f, 0.06f, 0.085f);
	default: return SceneryColor;
	}
}

bool AChaosImpactCyberStage::ReadPaint(const UStaticMeshComponent* Block, uint8& OutPaint)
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

void AChaosImpactCyberStage::ApplyPalette()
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
		if (Paint == Glow || (Paint >= NeonGlow && Paint < NeonGlow + 4))
		{
			Material->SetVectorParameterValue(TEXT("Color"), Color);
			Material->SetScalarParameterValue(TEXT("Intensity"), GlowIntensity);
		}
		else
		{
			Material->SetVectorParameterValue(TEXT("Color"), Color);
			Material->SetVectorParameterValue(TEXT("Base Color"), Color);
			Material->SetVectorParameterValue(TEXT("BaseColor"), Color);
			Material->SetScalarParameterValue(TEXT("Roughness"), Paint == Deck ? 0.35f : 0.58f);
		}
	}
}

TArray<FVector> AChaosImpactCyberStage::GetSpawnPoints() const
{
	return ToWorld(SpawnPointOffsets);
}

TArray<FVector> AChaosImpactCyberStage::GetBallPoints() const
{
	return ToWorld(BallPointOffsets);
}

bool AChaosImpactCyberStage::IsOutside(const FVector& Location) const
{
	if (Super::IsOutside(Location))
	{
		return true;
	}
	const FVector Local = GetActorTransform().InverseTransformPositionNoScale(Location);
	return FMath::Abs(Local.X) + FMath::Abs(Local.Y) > BevelLine * LayoutScale + (60.0f + OutsideMargin) * UE_SQRT_2;
}

double AChaosImpactCyberStage::GetServerNow() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}
	const AGameStateBase* State = World->GetGameState();
	return State ? State->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

bool AChaosImpactCyberStage::IsMatchOn() const
{
	const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	return Match && Match->bVersusMatch && Match->Phase == EChaosImpactOnlinePhase::Match;
}

bool AChaosImpactCyberStage::IsGateInPattern(const int32 Gate, const int32 Pattern) const
{
	if (Pattern < 0)
	{
		return false;
	}
	if (Pattern >= 2)
	{
		return true;
	}
	return (Gate % 2) == Pattern;
}

float AChaosImpactCyberStage::GetGateProgress() const
{
	if (GatePattern < 0)
	{
		return 0.0f;
	}
	const float Age = static_cast<float>(GetServerNow() - GateStartedAt);
	return Age < GateWarnSeconds
		? FMath::Clamp(Age / FMath::Max(GateWarnSeconds, 0.1f), 0.0f, 1.0f)
		: 1.0f + FMath::Clamp((Age - GateWarnSeconds) / FMath::Max(GateActiveSeconds, 0.1f), 0.0f, 1.0f);
}

void AChaosImpactCyberStage::StartGatePattern(const int32 Pattern)
{
	if (!HasAuthority())
	{
		return;
	}
	const int32 Clamped = FMath::Clamp(Pattern, 0, 2);
	GatePattern = Clamped;
	LastGatePattern = Clamped;
	GateStartedAt = static_cast<float>(GetServerNow());
	bGateLocked = false;
	GateHitCooldown.Reset();
	BallLastLocation.Reset();
	BallBounceCooldown.Reset();
	ForceNetUpdate();
	OnRep_GateState();
}

void AChaosImpactCyberStage::OnRep_GateState()
{
	if (GatePattern >= 0 && GetNetMode() != NM_DedicatedServer)
	{
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::StageCharge, GetActorLocation() + FVector(0.0f, 0.0f, 160.0f), 0.9f, 1.1f);
	}
}

void AChaosImpactCyberStage::MulticastGateActivated_Implementation(const int32 Pattern)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	for (int32 Gate = 0; Gate < 4; ++Gate)
	{
		if (!IsGateInPattern(Gate, Pattern))
		{
			continue;
		}
		const FVector At = GetActorTransform().TransformPosition(GetGateOffset(Gate));
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::StageGate, At);
		// The barrier forms: a ring of its colour spreads out over the floor from it.
		PlayFloorRing(At, Gate % 2 == 0 ? FLinearColor(0.0f, 0.9f, 1.0f) : FLinearColor(1.0f, 0.5f, 0.1f), GateHalfWidth * 0.5f, GateHalfWidth * 2.4f,
			0.6f, 12.0f, 12.0f);
		if (UNiagaraSystem* Burst = ChaosImpactBallTypes::LoadEffect(ChaosImpactBallTypes::Effects::WarpIn))
		{
			if (UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
				this, Burst, At + FVector(0.0f, 0.0f, 120.0f), FRotator::ZeroRotator, FVector(1.5f)))
			{
				ChaosImpactBallTypes::SetEffectColor(Effect, TEXT("Base Color"),
					Gate % 2 == 0 ? FLinearColor(0.0f, 0.9f, 1.0f) : FLinearColor(1.0f, 0.5f, 0.1f));
			}
		}
	}
}

void AChaosImpactCyberStage::MulticastGateBounce_Implementation(const FVector_NetQuantize At, const int32 Gate)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::StageBounce, At);
	if (UNiagaraSystem* Sparks = ChaosImpactBallTypes::LoadEffect(ChaosImpactBallTypes::Effects::SparkBurst))
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Sparks, At, FRotator::ZeroRotator, FVector(1.6f));
	}
}

void AChaosImpactCyberStage::TickGatesServer(const double Now)
{
	for (auto It = GateHitCooldown.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || It.Value() <= Now)
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = BallBounceCooldown.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || It.Value() <= Now)
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = BallLastLocation.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}

	if (!IsMatchOn())
	{
		NextGateAt = -1.0;
		if (GatePattern >= 0)
		{
			GatePattern = -1;
			ForceNetUpdate();
		}
		return;
	}
	if (NextGateAt < 0.0)
	{
		NextGateAt = Now + FirstGateAfter;
	}
	if (GatePattern < 0)
	{
		if (Now >= NextGateAt)
		{
			int32 Next = FMath::RandRange(0, 2);
			if (Next == LastGatePattern)
			{
				Next = (Next + 1) % 3;
			}
			StartGatePattern(Next);
		}
		return;
	}

	const float Age = static_cast<float>(Now - GateStartedAt);
	if (Age >= GateWarnSeconds && !bGateLocked)
	{
		bGateLocked = true;
		MulticastGateActivated(GatePattern);
	}
	if (bGateLocked && Age < GateWarnSeconds + GateActiveSeconds)
	{
		const FTransform& StageTransform = GetActorTransform();
		// 1. Non-dashing characters who walk into an active gate take contact damage and are knocked back.
		for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
		{
			AChaosImpactCharacter* Character = *It;
			if (Character->IsEliminated())
			{
				continue;
			}
			if (const double* Cooldown = GateHitCooldown.Find(Character); Cooldown && *Cooldown > Now)
			{
				continue;
			}
			for (int32 Gate = 0; Gate < 4; ++Gate)
			{
				if (!IsGateInPattern(Gate, GatePattern))
				{
					continue;
				}
				const FVector Origin = StageTransform.TransformPosition(GetGateOffset(Gate));
				const FVector Normal = StageTransform.TransformVectorNoScale(GetGateNormal(Gate));
				const FVector Tangent = FVector::CrossProduct(Normal, FVector::UpVector);
				const FVector Rel = Character->GetActorLocation() - Origin;
				const float Depth = FVector::DotProduct(Rel, Normal);
				const float Across = FVector::DotProduct(Rel, Tangent);
				if (FMath::Abs(Depth) < 62.0f && FMath::Abs(Across) < GateHalfWidth && Rel.Z > -40.0f && Rel.Z < GateHeight + 60.0f)
				{
					const float Applied = Character->TakeDamage(GateContactDamage, FDamageEvent(), nullptr, this);
					if (Applied > 0.0f)
					{
						GateHitCooldown.Add(Character, Now + 0.85);
						if (!Character->IsEliminated())
						{
							const float PushSign = Depth >= 0.0f ? 1.0f : -1.0f;
							Character->LaunchCharacter(Normal * (PushSign * 560.0f) + FVector(0.0f, 0.0f, 440.0f), true, true);
						}
					}
					break;
				}
			}
		}

		// 2. Flying balls reflect off active gates with a 1.25x speed boost.
		for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
		{
			AChaosImpactBall* Ball = *It;
			const EChaosImpactBallType Type = Ball->GetBallType();
			if (!Ball->IsFlyingOnServer() || Type == EChaosImpactBallType::Beam || Type == EChaosImpactBallType::Nova)
			{
				BallLastLocation.Remove(Ball);
				continue;
			}
			const FVector CurrentPos = Ball->GetActorLocation();
			const FVector* PrevPos = BallLastLocation.Find(Ball);
			const double* BounceUntil = BallBounceCooldown.Find(Ball);
			if (PrevPos && (!BounceUntil || *BounceUntil <= Now))
			{
				for (int32 Gate = 0; Gate < 4; ++Gate)
				{
					if (!IsGateInPattern(Gate, GatePattern))
					{
						continue;
					}
					const FVector Origin = StageTransform.TransformPosition(GetGateOffset(Gate));
					const FVector Normal = StageTransform.TransformVectorNoScale(GetGateNormal(Gate));
					const float Before = FVector::DotProduct(*PrevPos - Origin, Normal);
					const float After = FVector::DotProduct(CurrentPos - Origin, Normal);
					if (Before * After > 0.0f && FMath::Abs(After) > 36.0f)
					{
						continue;
					}
					const float Alpha = FMath::Abs(Before) / FMath::Max(FMath::Abs(Before - After), KINDA_SMALL_NUMBER);
					const FVector HitPoint = FMath::Lerp(*PrevPos, CurrentPos, FMath::Clamp(Alpha, 0.0f, 1.0f));
					const FVector Rel = HitPoint - Origin;
					const FVector Tangent = FVector::CrossProduct(Normal, FVector::UpVector);
					if (FMath::Abs(FVector::DotProduct(Rel, Tangent)) < GateHalfWidth && Rel.Z > -20.0f && Rel.Z < GateHeight + 40.0f)
					{
						const FVector Vel = Ball->GetBallVelocity();
						const FVector Reflected = (Vel - 2.0f * FVector::DotProduct(Vel, Normal) * Normal) * GateBallBoost;
						const float OutSign = Before >= 0.0f ? 1.0f : -1.0f;
						Ball->SetActorLocation(HitPoint + Normal * (OutSign * 44.0f), false, nullptr, ETeleportType::TeleportPhysics);
						Ball->DeflectByWind(Reflected);
						BallBounceCooldown.Add(Ball, Now + 0.22);
						MulticastGateBounce(HitPoint, Gate);
						break;
					}
				}
			}
			BallLastLocation.Add(Ball, Ball->GetActorLocation());
		}
	}
	if (Age >= GateWarnSeconds + GateActiveSeconds)
	{
		GatePattern = -1;
		BallLastLocation.Reset();
		ForceNetUpdate();
		NextGateAt = Now + FMath::FRandRange(GateIntervalMin, FMath::Max(GateIntervalMin, GateIntervalMax));
	}
}

void AChaosImpactCyberStage::UpdateGatesLook(const float DeltaSeconds)
{
	// The warning: each coming gate crackles with electricity between its posts, and a red ring closes in on it.
	if (GatePattern >= 0 && GetGateProgress() < 1.0f && GateWarnFxStartedAt != GateStartedAt)
	{
		GateWarnFxStartedAt = GateStartedAt;
		const float Left = GateWarnSeconds * (1.0f - GetGateProgress());
		for (int32 Gate = 0; Gate < 4; ++Gate)
		{
			if (!IsGateInPattern(Gate, GatePattern))
			{
				continue;
			}
			const FVector At = GetActorTransform().TransformPosition(GetGateOffset(Gate));
			PlayStageEffect(ChaosImpactBallTypes::Effects::Electricity, At + FVector(0.0f, 0.0f, 150.0f), FVector(2.4f, 2.4f, 2.8f), Left);
			PlayFloorRing(At, FLinearColor(1.0f, 0.3f, 0.2f), GateHalfWidth * 1.8f, GateHalfWidth * 0.6f, Left, 8.0f, 7.0f);
		}
	}
	const float Progress = GetGateProgress();
	for (int32 Gate = 0; Gate < GateFields.Num(); ++Gate)
	{
		const bool bSelected = IsGateInPattern(Gate, GatePattern);
		const float Warn = bSelected && Progress < 1.0f ? Progress : 0.0f;
		const bool bActive = bSelected && Progress >= 1.0f;
		const float ActiveT = bActive ? Progress - 1.0f : 0.0f;

		if (UStaticMeshComponent* Field = GateFields[Gate])
		{
			const bool bShow = bActive || (Warn > 0.0f && FMath::Sin(LookClock * (14.0f + 24.0f * Warn)) > -0.1f);
			Field->SetVisibility(bShow);
			const float HeightScale = bActive ? (GateHeight - 20.0f) / 100.0f
				: (GateHeight - 20.0f) * (0.2f + 0.8f * Warn) / 100.0f;
			Field->SetRelativeScale3D(FVector(0.1f, GateHalfWidth * 2.0f / 100.0f, HeightScale));
		}
		if (UMaterialInstanceDynamic* Look = GateFieldLooks.IsValidIndex(Gate) ? GateFieldLooks[Gate].Get() : nullptr)
		{
			const float Intensity = bActive ? (8.5f - 3.0f * ActiveT) : (1.5f + 5.0f * Warn);
			Look->SetScalarParameterValue(TEXT("Intensity"), Intensity);
		}
		if (UStaticMeshComponent* Area = GateWarnAreas.IsValidIndex(Gate) ? GateWarnAreas[Gate].Get() : nullptr)
		{
			// The danger strip: fades in and fills as the barrier nears, blinking faster; flashes as it forms, then stays
			// faintly under it while it stands (it still hurts to touch).
			const bool bShown = Warn > 0.0f || bActive;
			Area->SetVisibility(bShown);
			if (UMaterialInstanceDynamic* Look = bShown && GateWarnLooks.IsValidIndex(Gate) ? GateWarnLooks[Gate].Get() : nullptr)
			{
				const float Blink = 0.5f + 0.5f * FMath::Sin(LookClock * FMath::Lerp(6.0f, 22.0f, Warn * Warn));
				const float Formed = bActive ? FMath::Clamp(ActiveT * GateActiveSeconds / 0.35f, 0.0f, 1.0f) : 0.0f;
				const float Ending = bActive ? FMath::Clamp((1.0f - ActiveT) * GateActiveSeconds / 0.4f, 0.0f, 1.0f) : 1.0f;
				Look->SetScalarParameterValue(TEXT("Progress"), bActive ? 1.0f : Warn);
				Look->SetScalarParameterValue(TEXT("Flash"), bActive ? 1.0f - Formed : 0.12f * Blink * Warn);
				Look->SetScalarParameterValue(TEXT("Opacity"), bActive ? FMath::Lerp(1.0f, 0.45f, Formed) * Ending
					: FMath::Clamp(Warn * 8.0f, 0.0f, 1.0f));
				Look->SetScalarParameterValue(TEXT("Intensity"), 1.5f + 0.4f * Blink * Warn);
			}
		}
		if (UPointLightComponent* Light = GateLights.IsValidIndex(Gate) ? GateLights[Gate].Get() : nullptr)
		{
			Light->SetIntensity(bActive ? 26000.0f : Warn > 0.0f ? 9000.0f * Warn + 1500.0f : 1200.0f);
		}
	}
}

void AChaosImpactCyberStage::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!GetWorld())
	{
		return;
	}
	if (HasAuthority())
	{
		TickGatesServer(GetServerNow());
	}
	TickWalkways(DeltaSeconds);
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	LookClock += DeltaSeconds;
	UpdateGatesLook(DeltaSeconds);
	UpdateWalkwaysLook();

	if (HoloRingRoot)
	{
		HoloRingRoot->AddLocalRotation(FRotator(0.0f, 18.0f * DeltaSeconds, 0.0f));
	}
	for (int32 Index = 0; Index < SearchlightRoots.Num(); ++Index)
	{
		if (USceneComponent* Search = SearchlightRoots[Index])
		{
			const float Sweep = FMath::Sin(LookClock * 0.7f + Index * 1.57f) * 28.0f;
			Search->SetRelativeRotation(FRotator(0.0f, 90.0f * Index + Sweep, 0.0f));
		}
	}
	for (int32 Index = 0; Index < DroneRoots.Num(); ++Index)
	{
		if (USceneComponent* Drone = DroneRoots[Index])
		{
			const float Travel = FMath::Sin(LookClock * 0.55f + Index * 1.57f) * 2400.0f;
			const float Bob = FMath::Cos(LookClock * 2.1f + Index) * 35.0f;
			Drone->SetRelativeLocation(CyberStage::Turn(FVector(5100.0f, Travel, 520.0f + Bob), Index));
		}
	}
}

// ===================================================================================================================
// The look upgrade and the detail pass (2026-12-02, the user: "既存ステージのクオリティも同じような感じで細部まで上げて
// ほしい", "追加パーツもそうだけどグラフィック上げてほしい"). Looks only: nothing below moves, resizes or adds a piece
// that stops a player or a ball.

void AChaosImpactCyberStage::ApplyLookUpgrade()
{
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtWetRoad(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_SandWet.MI_CI_SandWet"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtRampTile(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_PavingDark.MI_CI_PavingDark"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtGlossTile(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_TileNavy.MI_CI_TileNavy"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtRibbed(TEXT("/Game/ChaosImpact/Versus/Splash/M_CI_Corrugated.M_CI_Corrugated"));

	UMaterialInterface* WetRoad = DtWetRoad.Succeeded() ? DtWetRoad.Object.Get() : nullptr;
	UMaterialInterface* RampTile = DtRampTile.Succeeded() ? DtRampTile.Object.Get() : nullptr;
	UMaterialInterface* GlossTile = DtGlossTile.Succeeded() ? DtGlossTile.Object.Get() : nullptr;
	UMaterialInterface* Ribbed = DtRibbed.Succeeded() ? DtRibbed.Object.Get() : nullptr;

	TInlineComponentArray<UStaticMeshComponent*> Pieces(this);
	// Every piece whose name starts with InPrefix (and holds InAlso, when given) and still wears InOld gets InNew. Its
	// CIPaint tag stays, so the palette goes on tinting it with the same colour.
	const auto Reskin = [&Pieces](const TCHAR* InPrefix, const TCHAR* InAlso, const UMaterialInterface* InOld, UMaterialInterface* InNew)
	{
		if (!InOld || !InNew)
		{
			return;
		}
		for (UStaticMeshComponent* Piece : Pieces)
		{
			if (!Piece || Piece->GetMaterial(0) != InOld)
			{
				continue;
			}
			const FString PieceName = Piece->GetFName().ToString();
			if (PieceName.StartsWith(InPrefix) && (!InAlso || PieceName.Contains(InAlso)))
			{
				Piece->SetMaterial(0, InNew);
			}
		}
	};

	// The road: wet night asphalt (the three slabs lie in one plane and must stay one material).
	Reskin(TEXT("Highway"), nullptr, ConcreteMaterial.Get(), WetRoad);
	// Ramps: paving tiles.
	Reskin(TEXT("CenterRamp"), nullptr, ConcreteMaterial.Get(), RampTile);
	Reskin(TEXT("OverpassRamp"), nullptr, ConcreteMaterial.Get(), RampTile);
	// Bank walls, pylons, cover blocks, the step, the pedestal: glossy tile panels in the trim colour.
	Reskin(TEXT("HoloPylon"), nullptr, ConcreteMaterial.Get(), GlossTile);
	Reskin(TEXT("ReflectorWall"), nullptr, ConcreteMaterial.Get(), GlossTile);
	Reskin(TEXT("MidCover"), nullptr, ConcreteMaterial.Get(), GlossTile);
	Reskin(TEXT("OverpassCenterStep"), nullptr, ConcreteMaterial.Get(), GlossTile);
	Reskin(TEXT("CenterPedestal"), nullptr, ConcreteMaterial.Get(), GlossTile);
	// The neon sound barriers of the corner pockets and the overpass's face: the same tiles in their own neon colour.
	Reskin(TEXT("CornerShelter"), nullptr, PaintMaterial.Get(), GlossTile);
	Reskin(TEXT("OverpassFace"), nullptr, PaintMaterial.Get(), GlossTile);
	// The far neon tower: panels instead of one flat colour.
	Reskin(TEXT("CyberMonolithB"), nullptr, PaintMaterial.Get(), PanelMaterial.Get());
	// Steel that was one flat colour: the walkway's belt (ribbed) and combs, the gates' posts, the drones.
	Reskin(TEXT("WalkwayBelt"), nullptr, FlatMaterial.Get(), Ribbed);
	Reskin(TEXT("WalkwayComb"), nullptr, FlatMaterial.Get(), MetalFloorMaterial.Get());
	Reskin(TEXT("PulseGate"), TEXT("Post"), FlatMaterial.Get(), MetalFloorMaterial.Get());
	Reskin(TEXT("DroneBody"), nullptr, FlatMaterial.Get(), MetalFloorMaterial.Get());
}

void AChaosImpactCyberStage::BuildDetailPass()
{
	using CyberStage::CenterCourtTop;
	using CyberStage::OverpassTop;
	using CyberStage::WallHeight;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DtConeFinder(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtPavingFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_PavingDark.MI_CI_PavingDark"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtWarmFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_PaperWarm.MI_CI_PaperWarm"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> DtTowerLitFinder(
		TEXT("/Game/Cartoon_City_Free/Meshes/Buildings/SM_Regular_Building_TwistedTower_Large_NightLight.SM_Regular_Building_TwistedTower_Large_NightLight"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> DtTerraceLitFinder(
		TEXT("/Game/Cartoon_City_Free/Meshes/Buildings/SM_Eco_Building_Terrace_NightLight.SM_Eco_Building_Terrace_NightLight"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> DtFarBoardFinder(
		TEXT("/Game/Cartoon_City_Free/Meshes/Billboards/SM_Billboard_4x1_04.SM_Billboard_4x1_04"));

	UStaticMesh* ConeMesh = DtConeFinder.Succeeded() ? DtConeFinder.Object.Get() : nullptr;
	UMaterialInterface* PavingSurface = DtPavingFinder.Succeeded() ? DtPavingFinder.Object.Get() : nullptr;
	UMaterialInterface* WarmSurface = DtWarmFinder.Succeeded() ? DtWarmFinder.Object.Get() : nullptr;
	UStaticMesh* TowerLitMesh = DtTowerLitFinder.Succeeded() ? DtTowerLitFinder.Object.Get() : nullptr;
	UStaticMesh* TerraceLitMesh = DtTerraceLitFinder.Succeeded() ? DtTerraceLitFinder.Object.Get() : nullptr;
	UStaticMesh* FarBoardMesh = DtFarBoardFinder.Succeeded() ? DtFarBoardFinder.Object.Get() : nullptr;

	// Road yellow: the palette's amber as lit gloss paint (the same in all four quarters).
	const uint8 RoadYellow = Neon + 2;
	// A kit material on a piece: off the palette, so it keeps the material's own colour.
	const auto KitLook = [](UStaticMeshComponent* InPiece, UMaterialInterface* InSurface)
	{
		if (InPiece && InSurface)
		{
			InPiece->SetMaterial(0, InSurface);
			InPiece->ComponentTags.Reset();
		}
	};
	// A point given along a quarter's diagonal (toward its corner) and across it (toward the next quarter).
	const auto Diag = [](const float InAlong, const float InAcross, const float InZ)
	{
		return FVector((InAlong - InAcross) * 0.70710678f, (InAlong + InAcross) * 0.70710678f, InZ);
	};
	const auto RingSize = [](const float InRadius, const float InThickness)
	{
		return FVector(InRadius * 100.0f / 70.0f, InRadius * 100.0f / 70.0f, InThickness * 100.0f / 13.0f);
	};

	for (int32 Quarter = 0; Quarter < 4; ++Quarter)
	{
		const FString Q = FString::Printf(TEXT("_Q%d"), Quarter);
		const float Turned = 90.0f * Quarter;
		const uint8 GlowHere = NeonGlow + Quarter;

		// A box piece without collision: quarter-local centre, size, yaw.
		const auto Put = [&](const FString& InLabel, const uint8 InPaint, const FVector& InAt, const FVector& InSize, const float InYaw) -> UStaticMeshComponent*
		{
			return AddPart(SceneRoot, InLabel + Q, InPaint, BoxMesh.Get(), CyberStage::Spread(CyberStage::Turn(InAt, Quarter)), InSize,
				FRotator(0.0f, InYaw + Turned, 0.0f), false);
		};
		// The same with another mesh (the cylinder and the ring have their base at the given height, the cone its middle).
		const auto PutMesh = [&](const FString& InLabel, const uint8 InPaint, UStaticMesh* InMesh, const FVector& InAt, const FVector& InSize) -> UStaticMeshComponent*
		{
			return AddPart(SceneRoot, InLabel + Q, InPaint, InMesh, CyberStage::Spread(CyberStage::Turn(InAt, Quarter)), InSize,
				FRotator(0.0f, Turned, 0.0f), false);
		};

		// ---- Centre court (+40) ---------------------------------------------------------------------------------------
		// The two step edges of the notch round the pylon (the other edges have their glow already).
		Put(TEXT("DtCourtEdgeA"), Stripe, FVector(700.0f, 574.0f, CenterCourtTop + 0.6f), FVector(236.0f, 8.0f, 1.2f), 0.0f);
		Put(TEXT("DtCourtEdgeB"), Stripe, FVector(574.0f, 700.0f, CenterCourtTop + 0.6f), FVector(8.0f, 236.0f, 1.2f), 0.0f);
		// Flush hologram projector lenses between the two floor rings.
		for (int32 Lens = 0; Lens < 2; ++Lens)
		{
			const float Angle = FMath::DegreesToRadians(Lens == 0 ? 22.5f : 67.5f);
			const FVector LensAt(600.0f * FMath::Cos(Angle), 600.0f * FMath::Sin(Angle), CenterCourtTop);
			PutMesh(FString::Printf(TEXT("DtCourtLens%d"), Lens), Steel, CylinderMesh.Get(), LensAt, FVector(64.0f, 64.0f, 3.0f));
			PutMesh(FString::Printf(TEXT("DtCourtLensRing%d"), Lens), GlowHere, RingMesh.Get(), LensAt + FVector(0.0f, 0.0f, 1.0f), RingSize(24.0f, 3.0f));
		}
		// A white bar across the foot of the centre ramp.
		Put(TEXT("DtRampBar"), Stripe, FVector(1250.0f, 0.0f, 0.7f), FVector(18.0f, 440.0f, 1.2f), 0.0f);

		// ---- Road arm (0) ---------------------------------------------------------------------------------------------
		int32 Pair = 0;
		for (const float Side : {-1.0f, 1.0f})
		{
			// Stop line outside the crosswalk (two halves: the ball pad in the middle stays clear).
			Put(FString::Printf(TEXT("DtStopLine%d"), Pair), Stripe, FVector(1610.0f, Side * 510.0f, 0.7f), FVector(30.0f, 760.0f, 1.2f), 0.0f);
			// Dashed lane divider, with cat's-eye studs in its gaps.
			for (int32 Dash = 0; Dash < 3; ++Dash)
			{
				Put(FString::Printf(TEXT("DtLaneDash%d_%d"), Pair, Dash), Stripe, FVector(1790.0f + Dash * 270.0f, Side * 460.0f, 0.7f),
					FVector(150.0f, 12.0f, 1.2f), 0.0f);
			}
			for (int32 Stud = 0; Stud < 2; ++Stud)
			{
				Put(FString::Printf(TEXT("DtCatEye%d_%d"), Pair, Stud), Glow, FVector(1925.0f + Stud * 270.0f, Side * 460.0f, 1.2f),
					FVector(10.0f, 10.0f, 2.4f), 0.0f);
			}
			// Double yellow centre line.
			Put(FString::Printf(TEXT("DtCentreLine%d"), Pair), RoadYellow, FVector(1940.0f, Side * 10.0f, 0.7f), FVector(500.0f, 8.0f, 1.2f), 0.0f);
			// White edge line along the foot of the overpass face, either side of the centre step.
			Put(FString::Printf(TEXT("DtKerbLine%d"), Pair), Stripe, FVector(2474.0f, Side * 755.0f, 0.7f), FVector(10.0f, 950.0f, 1.2f), 0.0f);
			++Pair;
		}
		// Lane arrows: a shaft and two head bars meeting at the tip. InWay +1 points outward (+X), -1 to the court.
		const auto Arrow = [&](const TCHAR* InLabel, const float InTipX, const float InLaneY, const float InWay)
		{
			Put(FString(InLabel) + TEXT("Shaft"), Stripe, FVector(InTipX - InWay * 210.0f, InLaneY, 0.7f), FVector(240.0f, 20.0f, 1.2f), 0.0f);
			for (const float Wing : {-1.0f, 1.0f})
			{
				Put(FString(InLabel) + (Wing < 0.0f ? TEXT("HeadL") : TEXT("HeadR")), Stripe,
					FVector(InTipX - InWay * 45.0f, InLaneY + Wing * 31.5f, 0.7f), FVector(110.0f, 20.0f, 1.2f), -InWay * Wing * 35.0f);
			}
		};
		Arrow(TEXT("DtArrowIn"), 1800.0f, -230.0f, -1.0f);
		Arrow(TEXT("DtArrowOut"), 2110.0f, 230.0f, 1.0f);
		// Manhole covers: a steel cover and its rim (one in the lane, one in the corner pocket).
		const auto Manhole = [&](const TCHAR* InLabel, const FVector& InSpot)
		{
			PutMesh(FString(InLabel) + TEXT("Cover"), Steel, CylinderMesh.Get(), InSpot, FVector(92.0f, 92.0f, 1.6f));
			PutMesh(FString(InLabel) + TEXT("Rim"), Trim, RingMesh.Get(), InSpot + FVector(0.0f, 0.0f, 0.2f), RingSize(50.0f, 2.2f));
		};
		Manhole(TEXT("DtManholeA"), FVector(2330.0f, -700.0f, 0.0f));
		Manhole(TEXT("DtManholeB"), FVector(1790.0f, 2330.0f, 0.0f));
		// Drain grate at the foot of the overpass face.
		Put(TEXT("DtGrateFrame"), Trim, FVector(2440.0f, 900.0f, 0.5f), FVector(56.0f, 112.0f, 1.0f), 0.0f);
		Put(TEXT("DtGratePlate"), Steel, FVector(2440.0f, 900.0f, 0.8f), FVector(44.0f, 100.0f, 1.6f), 0.0f);
		// Three small cones beside the centre step (base plate + cone: 30 cm in all).
		if (ConeMesh)
		{
			int32 ConeIndex = 0;
			for (const FVector& ConeSpot : {FVector(2300.0f, -320.0f, 0.0f), FVector(2380.0f, -380.0f, 0.0f), FVector(2450.0f, -450.0f, 0.0f)})
			{
				Put(FString::Printf(TEXT("DtConeBase%d"), ConeIndex), RoadYellow, ConeSpot + FVector(0.0f, 0.0f, 1.25f), FVector(24.0f, 24.0f, 2.5f), 0.0f);
				PutMesh(FString::Printf(TEXT("DtCone%d"), ConeIndex), RoadYellow, ConeMesh, ConeSpot + FVector(0.0f, 0.0f, 2.5f + 14.0f), FVector(17.0f, 17.0f, 28.0f));
				++ConeIndex;
			}
		}

		// ---- Corner (0) -----------------------------------------------------------------------------------------------
		// Yellow box hatching on the diagonal between the pulse gate and the reflector wall (its near edge is 345 cm
		// outside the gate's danger strip): a border and three diagonals cut to the box.
		{
			constexpr float BoxMid = 1850.0f;
			constexpr float BoxAlong = 220.0f;
			constexpr float BoxAcross = 230.0f;
			Put(TEXT("DtBoxNear"), RoadYellow, Diag(BoxMid - BoxAlong + 6.0f, 0.0f, 0.7f), FVector(12.0f, BoxAcross * 2.0f, 1.2f), 45.0f);
			Put(TEXT("DtBoxFar"), RoadYellow, Diag(BoxMid + BoxAlong - 6.0f, 0.0f, 0.7f), FVector(12.0f, BoxAcross * 2.0f, 1.2f), 45.0f);
			Put(TEXT("DtBoxSideA"), RoadYellow, Diag(BoxMid, -BoxAcross + 6.0f, 0.7f), FVector(BoxAlong * 2.0f, 12.0f, 1.2f), 45.0f);
			Put(TEXT("DtBoxSideB"), RoadYellow, Diag(BoxMid, BoxAcross - 6.0f, 0.7f), FVector(BoxAlong * 2.0f, 12.0f, 1.2f), 45.0f);
			for (int32 Line = 0; Line < 3; ++Line)
			{
				// A line through the box's middle line at Shift, running square to the quarter's X (so 45 degrees to the box).
				const float Shift = (Line - 1) * 170.0f;
				const float LineFrom = FMath::Max(-BoxAlong - Shift, -BoxAcross) + 8.0f;
				const float LineTo = FMath::Min(BoxAlong - Shift, BoxAcross) - 8.0f;
				const float Middle = (LineFrom + LineTo) * 0.5f;
				Put(FString::Printf(TEXT("DtBoxHatch%d"), Line), RoadYellow, Diag(BoxMid + Shift + Middle, Middle, 0.7f),
					FVector((LineTo - LineFrom) * UE_SQRT_2, 12.0f, 1.2f), 90.0f);
			}
		}
		// A paved pavement along the foot of the bevel wall (the bus stop stands on it), its kerb stone, and the yellow
		// tactile strip in front of the bus stop (the bus stop is 3465 along / -523 across).
		KitLook(Put(TEXT("DtSidewalk"), Asphalt, Diag(3502.0f, 0.0f, 0.5f), FVector(344.0f, 2200.0f, 1.0f), 45.0f), PavingSurface);
		Put(TEXT("DtSidewalkKerb"), Trim, Diag(3324.0f, 0.0f, 1.2f), FVector(14.0f, 2200.0f, 2.4f), 45.0f);
		Put(TEXT("DtTactile"), RoadYellow, Diag(3365.0f, -523.0f, 1.5f), FVector(30.0f, 420.0f, 1.0f), 45.0f);
		// A vending machine front on the road face of CornerShelterA (the face is at Y 1488), beside the bin.
		Put(TEXT("DtVendBody"), Stripe, FVector(2130.0f, 1482.5f, 93.0f), FVector(112.0f, 11.0f, 186.0f), 0.0f);
		KitLook(Put(TEXT("DtVendWindow"), Glow, FVector(2130.0f, 1476.0f, 128.0f), FVector(92.0f, 3.0f, 84.0f), 0.0f), WarmSurface);
		Put(TEXT("DtVendShelf"), Steel, FVector(2130.0f, 1475.5f, 128.0f), FVector(92.0f, 4.0f, 3.0f), 0.0f);
		// By the bin (2340, 1390): a flyer flat on the road and a paper cup.
		Put(TEXT("DtFlyer"), Neon + 1, FVector(2270.0f, 1325.0f, 0.3f), FVector(30.0f, 21.0f, 0.5f), -35.0f);
		PutMesh(TEXT("DtCup"), Stripe, CylinderMesh.Get(), FVector(2405.0f, 1335.0f, 0.0f), FVector(8.0f, 8.0f, 11.0f));

		// ---- Overpass (+120) ------------------------------------------------------------------------------------------
		Put(TEXT("DtDeckEdgeLine"), Stripe, FVector(2552.0f, 0.0f, OverpassTop + 0.6f), FVector(10.0f, 2460.0f, 1.2f), 0.0f);
		Pair = 0;
		for (const float Side : {-1.0f, 1.0f})
		{
			// Steel expansion joint across the deck (up to the walkway's rail), a little over the painted lines.
			Put(FString::Printf(TEXT("DtJoint%d"), Pair), Steel, FVector(2823.0f, Side * 415.0f, OverpassTop + 0.8f), FVector(622.0f, 16.0f, 1.6f), 0.0f);
			// Lane dashes along the deck (clear of the spawn ring at (2950, 0) and the ball pad at (2750, 780)).
			for (int32 Dash = 0; Dash < 3; ++Dash)
			{
				Put(FString::Printf(TEXT("DtDeckDash%d_%d"), Pair, Dash), Stripe, FVector(2860.0f, Side * (300.0f + Dash * 390.0f), OverpassTop + 0.6f),
					FVector(12.0f, 130.0f, 1.2f), 0.0f);
			}
			// Yellow line on the deck at each end of the moving walkway, beyond its comb plate (and short of the gantry post).
			Put(FString::Printf(TEXT("DtWalkLine%d"), Pair), RoadYellow, FVector(WalkwayX, Side * (WalkwayHalfLength + 45.0f), OverpassTop + 0.6f),
				FVector(WalkwayHalfWidth * 2.0f + 24.0f, 10.0f, 1.2f), 0.0f);
			++Pair;
		}

		// ---- Fixed on the outer wall and the gantry (named after them so they fade with them on the camera's side) -------
		constexpr float WallFace = LayoutHalfExtent;
		int32 PostIndex = 0;
		for (const float PostY : {-1350.0f, -450.0f, 450.0f, 1350.0f})
		{
			Put(FString::Printf(TEXT("OuterWallDtPost%d"), PostIndex), Steel, FVector(WallFace - 7.0f, PostY, WallHeight * 0.5f),
				FVector(14.0f, 24.0f, WallHeight), 0.0f);
			++PostIndex;
		}
		Pair = 0;
		for (const float Side : {-1.0f, 1.0f})
		{
			// A lamp arm lying on the wall's cap (its top is at WallHeight + 12), reaching in over the floor, with a lit head under it.
			Put(FString::Printf(TEXT("OuterWallDtLampArm%d"), Pair), Steel, FVector(WallFace - 55.0f, Side * 1350.0f, WallHeight + 16.0f),
				FVector(190.0f, 10.0f, 8.0f), 0.0f);
			Put(FString::Printf(TEXT("OuterWallDtLampHead%d"), Pair), Glow, FVector(WallFace - 128.0f, Side * 1350.0f, WallHeight + 9.5f),
				FVector(60.0f, 22.0f, 5.0f), 0.0f);
			// A lane-signal head on the front of the gantry beam (the beam's front face is at X 3280, its middle at +500).
			Put(FString::Printf(TEXT("GantryDtSignal%d"), Pair), Steel, FVector(3268.0f, Side * 900.0f, OverpassTop + 500.0f), FVector(24.0f, 74.0f, 74.0f), 0.0f);
			Put(FString::Printf(TEXT("GantryDtLens%d"), Pair), GlowHere, FVector(3254.5f, Side * 900.0f, OverpassTop + 500.0f), FVector(4.0f, 46.0f, 46.0f), 0.0f);
			++Pair;
		}

		// ---- Far (beyond 7000) ------------------------------------------------------------------------------------------
		// Lit windows standing in the two towers that have them (the same place, turn and size as SkyscraperMain/North).
		if (UStaticMeshComponent* TowerLit = AddProp(TEXT("DtTowerLit") + Q, TowerLitMesh, CyberStage::Turn(FVector(8200.0f, 7800.0f, -20.0f), Quarter),
			45.0f + Turned, 0.85f, false))
		{
			TowerLit->SetCastShadow(false);
		}
		if (UStaticMeshComponent* TerraceLit = AddProp(TEXT("DtTerraceLit") + Q, TerraceLitMesh, CyberStage::Turn(FVector(8300.0f, -2400.0f, -20.0f), Quarter),
			Turned, 0.8f, false))
		{
			TerraceLit->SetCastShadow(false);
		}
		// A billboard standing on the viaduct's outer edge (the deck's top is at -20).
		if (UStaticMeshComponent* FarBoard = AddProp(TEXT("DtFarBillboard") + Q, FarBoardMesh, CyberStage::Turn(FVector(7240.0f, -3900.0f, -20.0f), Quarter),
			90.0f + Turned, 2.4f, false))
		{
			FarBoard->SetCastShadow(false);
		}
		// A monorail along the viaduct's outer edge: piers standing on the deck, the beam (top at +400), one lit train.
		Put(TEXT("DtRailBeam"), Scenery, FVector(7200.0f, 0.0f, 380.0f), FVector(70.0f, 11000.0f, 40.0f), 0.0f);
		Put(TEXT("DtRailPier0"), Scenery, FVector(7200.0f, -2750.0f, 170.0f), FVector(60.0f, 60.0f, 380.0f), 0.0f);
		Put(TEXT("DtRailPier1"), Scenery, FVector(7200.0f, 2750.0f, 170.0f), FVector(60.0f, 60.0f, 380.0f), 0.0f);
		Put(TEXT("DtTrain"), Wall, FVector(7200.0f, -900.0f, 475.0f), FVector(150.0f, 1500.0f, 150.0f), 0.0f);
		Put(TEXT("DtTrainWindows"), Glow, FVector(7123.5f, -900.0f, 495.0f), FVector(3.0f, 1380.0f, 38.0f), 0.0f);
	}
}

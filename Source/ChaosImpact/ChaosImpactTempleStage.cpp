#include "ChaosImpactTempleStage.h"

#include "ChaosImpact.h"
#include "ChaosImpactBall.h"
#include "ChaosImpactBallSpawner.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactSfx.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraFunctionLibrary.h"
#include "UObject/ConstructorHelpers.h"

namespace TempleStage
{

	// Stage-relative layout. X is up the screen (the camera looks along +X), Y to the right.
	const FVector2D SideDirections[4] = {{1.0f, 0.0f}, {0.0f, 1.0f}, {-1.0f, 0.0f}, {0.0f, -1.0f}};
	const FVector2D CornerDirections[4] = {{1.0f, 1.0f}, {-1.0f, 1.0f}, {-1.0f, -1.0f}, {1.0f, -1.0f}};

	FVector SideCentre(const int32 Side)
	{
		return FVector(SideDirections[Side] * AChaosImpactTempleStage::SideDistance, 0.0f);
	}


	/** The corner islands stand at (±CornerDistance, ±CornerDistance). */
	FVector Corner(const int32 Index)
	{
		return FVector(CornerDirections[Index].X * AChaosImpactTempleStage::CornerDistance,
			CornerDirections[Index].Y * AChaosImpactTempleStage::CornerDistance, 0.0f);
	}

	float YawOf(const FVector& Direction)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X));
	}
}

FVector AChaosImpactTempleStage::GetSealOffset(const int32 Seal)
{
	return TempleStage::SideCentre(FMath::Clamp(Seal, 0, 3));
}

FVector AChaosImpactTempleStage::GetPortalFacing(const int32 Portal)
{
	return (-TempleStage::Corner(FMath::Clamp(Portal, 0, 3))).GetSafeNormal2D();
}

FVector AChaosImpactTempleStage::GetPortalOffset(const int32 Portal)
{
	// The gate stands on the outer half of its island, facing the middle.
	return TempleStage::Corner(FMath::Clamp(Portal, 0, 3)) - GetPortalFacing(Portal) * 200.0f;
}

AChaosImpactTempleStage::AChaosImpactTempleStage()
{
	CrashBallStartOffset = FVector(0, 0, 105);
	Team0GoalOffset = FVector(-3100, 0, 0);
	Team1GoalOffset = FVector(3100, 0, 0);
	// クラッシュボール: the goals (pedestals) at opposite corners (the ground round them is cleared), and the ways round to them.
	SetCrashDiagonalGoals(FVector(-1800, -2250, 0), FVector(1800, 2250, 0), {FVector(450, 450, 30), FVector(300, 900, 0), FVector(750, 1800, 0), FVector(1650, 2250, 0)}, {FVector(-450, -450, 30), FVector(-300, -900, 0), FVector(-750, -1800, 0), FVector(-1650, -2250, 0)});
	CrashBallExtraBallOffsets = {FVector(-1050, 250, 0), FVector(1050, -250, 0), FVector(-2550, 700, 0), FVector(2550, -700, 0)};
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetNetUpdateFrequency(10.0f);
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeMesh(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneMesh(TEXT("/Engine/BasicShapes/Plane.Plane"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Game/LevelPrototyping/Meshes/SM_Cylinder.SM_Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ChamferMesh(TEXT("/Game/LevelPrototyping/Meshes/SM_ChamferCube.SM_ChamferCube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> BandMesh(
		TEXT("/Game/LevelPrototyping/Interactable/JumpPad/Assets/Meshes/SM_CircularBand.SM_CircularBand"));
#define TEMPLE_MATERIAL(Var, Path) static ConstructorHelpers::FObjectFinder<UMaterialInterface> Var(TEXT(Path))
	TEMPLE_MATERIAL(FloorMat, "/Game/ChaosImpact/solo/Stage2/Materials/MI_Floor_Ruins.MI_Floor_Ruins");
	TEMPLE_MATERIAL(BridgeMat, "/Game/ChaosImpact/solo/Stage2/Materials/MI_Floor_Bridge.MI_Floor_Bridge");
	TEMPLE_MATERIAL(PaleMat, "/Game/ChaosImpact/solo/Stage2/Materials/MI_Stone_Pale.MI_Stone_Pale");
	TEMPLE_MATERIAL(SandMat, "/Game/ChaosImpact/solo/Stage2/Materials/MI_Stone_Sand.MI_Stone_Sand");
	TEMPLE_MATERIAL(DarkMat, "/Game/ChaosImpact/solo/Stage2/Materials/MI_Stone_Dark.MI_Stone_Dark");
	TEMPLE_MATERIAL(RuneTealMat, "/Game/ChaosImpact/solo/Stage2/Materials/MI_Rune_Teal.MI_Rune_Teal");
	TEMPLE_MATERIAL(RuneGoldMat, "/Game/ChaosImpact/solo/Stage2/Materials/MI_Rune_Gold.MI_Rune_Gold");
	TEMPLE_MATERIAL(GoldMat, "/Game/ChaosImpact/solo/Stage2/Materials/MI_Gold.MI_Gold");
	TEMPLE_MATERIAL(MossMat, "/Game/ChaosImpact/solo/Stage2/Materials/MI_Moss.MI_Moss");
	TEMPLE_MATERIAL(FieldTealMat, "/Game/ChaosImpact/solo/Stage2/Materials/MI_Field_Teal.MI_Field_Teal");
	TEMPLE_MATERIAL(FieldSoftMat, "/Game/ChaosImpact/solo/Stage2/Materials/MI_Field_TealSoft.MI_Field_TealSoft");
	TEMPLE_MATERIAL(FieldAmberMat, "/Game/ChaosImpact/solo/Stage1/Materials/MI_NeonField_Amber.MI_NeonField_Amber");
	TEMPLE_MATERIAL(NeonAmberMat, "/Game/ChaosImpact/solo/Stage1/Materials/MI_Neon_Amber.MI_Neon_Amber");
	TEMPLE_MATERIAL(CloudMat, "/Game/ChaosImpact/solo/Stage2/Materials/M_CI_CloudSea.M_CI_CloudSea");
	TEMPLE_MATERIAL(PineMat, "/Game/ChaosImpact/solo/Stage14/Materials/MI_Pine.MI_Pine");
	TEMPLE_MATERIAL(BarkMat, "/Game/ChaosImpact/solo/Stage14/Materials/MI_PineBark.MI_PineBark");
	TEMPLE_MATERIAL(WarnMat, "/Game/ChaosImpact/FX/Kit/M_CIFX_Warn.M_CIFX_Warn");
#undef TEMPLE_MATERIAL

	FChaosImpactTempleAssets A;
	A.Cube = CubeMesh.Object; A.Cone = ConeMesh.Object; A.Plane = PlaneMesh.Object; A.Cylinder = CylinderMesh.Object;
	A.Chamfer = ChamferMesh.Object; A.Band = BandMesh.Object;
	A.Floor = FloorMat.Object; A.Bridge = BridgeMat.Object; A.Pale = PaleMat.Object; A.Sand = SandMat.Object; A.Dark = DarkMat.Object;
	A.RuneTeal = RuneTealMat.Object; A.RuneGold = RuneGoldMat.Object; A.Gold = GoldMat.Object; A.Moss = MossMat.Object;
	A.FieldTeal = FieldTealMat.Object; A.FieldSoft = FieldSoftMat.Object; A.FieldAmber = FieldAmberMat.Object;
	A.NeonAmber = NeonAmberMat.Object; A.Cloud = CloudMat.Object; A.Pine = PineMat.Object; A.Bark = BarkMat.Object;
	A.Warn = WarnMat.Object;
	Assets = A;

	BuildDeck();

	// ---- The temple in the middle: the altar of blessing in a ring of columns.
	AddCylinder(SceneRoot, TEXT("AltarStep1"), A.Sand, FVector(0.0f, 0.0f, 0.0f), 1300.0f, 30.0f);
	AddCylinder(SceneRoot, TEXT("AltarStep2"), A.Bridge, FVector(0.0f, 0.0f, 0.0f), 880.0f, 60.0f);
	AddCylinder(SceneRoot, TEXT("AltarStep3"), A.Pale, FVector(0.0f, 0.0f, 0.0f), 480.0f, 90.0f);
	AltarGlows.Add(AddRing(SceneRoot, TEXT("AltarGold1"), A.RuneGold, FVector(0.0f, 0.0f, 30.5f), 650.0f, 6.0f));
	AltarGlows.Add(AddRing(SceneRoot, TEXT("AltarGold2"), A.RuneGold, FVector(0.0f, 0.0f, 60.5f), 440.0f, 6.0f));
	AltarGlows.Add(AddRing(SceneRoot, TEXT("AltarGold3"), A.RuneGold, FVector(0.0f, 0.0f, 90.5f), 240.0f, 6.0f));
	AddRing(SceneRoot, TEXT("CourtRune"), A.RuneTeal, FVector(0.0f, 0.0f, 0.6f), 1000.0f, 4.0f);
	AddRing(SceneRoot, TEXT("CourtGold"), A.RuneGold, FVector(0.0f, 0.0f, 0.6f), 1080.0f, 3.0f);
	for (int32 Index = 0; Index < 16; ++Index)
	{
		const float Angle = FMath::DegreesToRadians(Index * 22.5f + 11.25f);
		AddBox(SceneRoot, FString::Printf(TEXT("CourtGlyph%d"), Index), A.RuneTeal,
			FVector(FMath::Cos(Angle) * 1040.0f, FMath::Sin(Angle) * 1040.0f, 0.8f), FVector(70.0f, 18.0f, 1.2f),
			FMath::RadiansToDegrees(Angle), false);
	}
	// Four columns round the plaza (cover, with room between them).
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const float Angle = FMath::DegreesToRadians(45.0f + Index * 90.0f);
		BuildColumn(FString::Printf(TEXT("Column%d"), Index), FVector(FMath::Cos(Angle) * 1250.0f, FMath::Sin(Angle) * 1250.0f, 0.0f), 300.0f);
	}

	// ---- The side islands' seals (the pillars of light) and their cover; the corner islands' portal gates.
	for (int32 Side = 0; Side < 4; ++Side)
	{
		BuildSeal(Side);
		const FVector Centre = TempleStage::SideCentre(Side);
		const FVector Out = Centre.GetSafeNormal2D();
		const FVector Across(-Out.Y, Out.X, 0.0f);
		for (const float Sign : {-1.0f, 1.0f})
		{
			// A low wall either side, halfway to the corners (cover you can jump).
			AddBox(SceneRoot, FString::Printf(TEXT("LowWall%d_%d"), Side, Sign > 0 ? 1 : 0), A.Sand,
				Out * (SideDistance - 200.0f) + Across * Sign * 1150.0f + FVector(0.0f, 0.0f, 47.5f), FVector(480.0f, 80.0f, 95.0f),
				TempleStage::YawOf(Out), true, true);
			AddBox(SceneRoot, FString::Printf(TEXT("LowWallRune%d_%d"), Side, Sign > 0 ? 1 : 0), A.RuneTeal,
				Out * (SideDistance - 200.0f) + Across * Sign * 1150.0f + FVector(0.0f, 0.0f, 96.0f), FVector(440.0f, 30.0f, 3.0f),
				TempleStage::YawOf(Out), false);
			// A fallen column lying beside the seal: cover you can jump.
			const FVector At = Centre + Out * 380.0f + Across * Sign * 640.0f;
			AddPart(SceneRoot, FString::Printf(TEXT("Fallen%d_%d"), Side, Sign > 0 ? 1 : 0), Assets.Cylinder, A.Pale,
				At + FVector(0.0f, 0.0f, 55.0f) - Across * 150.0f, FVector(1.1f, 1.1f, 3.0f),
				FRotator(0.0f, TempleStage::YawOf(Across), 90.0f), true);
			AddRing(SceneRoot, FString::Printf(TEXT("FallenBand%d_%d"), Side, Sign > 0 ? 1 : 0), A.RuneTeal, At + FVector(0.0f, 0.0f, 55.0f), 58.0f, 10.0f)
				->SetRelativeRotation(FRotator(0.0f, TempleStage::YawOf(Across), 90.0f));
		}
	}
	for (int32 Portal = 0; Portal < 4; ++Portal)
	{
		BuildPortal(Portal);
	}
	BuildScenery();

	// Where players appear: behind each seal, and either side of it toward the corners.
	for (int32 Side = 0; Side < 4; ++Side)
	{
		const FVector Out(TempleStage::SideDirections[Side], 0.0f);
		SpawnPointOffsets.Add(Out * 2800.0f);
	}
	for (int32 Side = 0; Side < 4; ++Side)
	{
		const FVector Out(TempleStage::SideDirections[Side], 0.0f);
		const FVector Across(-Out.Y, Out.X, 0.0f);
		SpawnPointOffsets.Add(Out * 2700.0f + Across * 1500.0f);
		SpawnPointOffsets.Add(Out * 2700.0f - Across * 1500.0f);
	}
	// Ball pads: the altar's top, between the altar and each seal, and on each path to a gate.
	BallPointOffsets.Add(FVector(0.0f, 0.0f, 90.0f));
	for (int32 Side = 0; Side < 4; ++Side)
	{
		BallPointOffsets.Add(FVector(TempleStage::SideDirections[Side], 0.0f) * 1450.0f);
	}
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		BallPointOffsets.Add(FVector(TempleStage::CornerDirections[Corner] * 1750.0f, 0.0f));
	}
	ApplyLookUpgrade();
	BuildDetailPass();
}

UStaticMeshComponent* AChaosImpactTempleStage::AddPart(USceneComponent* Parent, const FString& Name, UStaticMesh* Mesh,
	UMaterialInterface* Material, const FVector& Location, const FVector& Scale, const FRotator& Rotation, const bool bCollision,
	const bool bShadow)
{
	UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(FName(*Name));
	Part->SetupAttachment(Parent);
	Part->SetStaticMesh(Mesh);
	if (Material)
	{
		Part->SetMaterial(0, Material);
	}
	Part->SetRelativeLocation(Location);
	Part->SetRelativeRotation(Rotation);
	Part->SetRelativeScale3D(Scale);
	Part->SetCollisionEnabled(bCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	if (bCollision)
	{
		Part->SetCollisionObjectType(ECC_WorldStatic);
		Part->SetCollisionResponseToAllChannels(ECR_Block);
	}
	Part->SetGenerateOverlapEvents(false);
	Part->SetCanEverAffectNavigation(false);
	Part->SetCastShadow(bShadow);
	return Part;
}

UStaticMeshComponent* AChaosImpactTempleStage::AddBox(USceneComponent* Parent, const FString& Name, UMaterialInterface* Material,
	const FVector& Location, const FVector& Size, const float Yaw, const bool bCollision, const bool bChamfer)
{
	// Both meshes are a metre each way about their middle.
	return AddPart(Parent, Name, bChamfer ? Assets.Chamfer : Assets.Cube, Material, Location, Size / 100.0f,
		FRotator(0.0f, Yaw, 0.0f), bCollision);
}

UStaticMeshComponent* AChaosImpactTempleStage::AddCylinder(USceneComponent* Parent, const FString& Name, UMaterialInterface* Material,
	const FVector& Location, const float Diameter, const float Height, const bool bCollision)
{
	// SM_Cylinder is 100 across with its base at 0.
	return AddPart(Parent, Name, Assets.Cylinder, Material, Location, FVector(Diameter / 100.0f, Diameter / 100.0f, Height / 100.0f),
		FRotator::ZeroRotator, bCollision);
}

UStaticMeshComponent* AChaosImpactTempleStage::AddRing(USceneComponent* Parent, const FString& Name, UMaterialInterface* Material,
	const FVector& Location, const float Radius, const float Thickness)
{
	// SM_CircularBand is a band of radius 70 and about 13 high, centred on its pivot.
	return AddPart(Parent, Name, Assets.Band, Material, Location, FVector(Radius / 70.0f, Radius / 70.0f, Thickness / 13.0f),
		FRotator::ZeroRotator, false, false);
}

void AChaosImpactTempleStage::AddFence(const FString& Name, const FVector& From, const FVector& To)
{
	const FVector Span = To - From;
	UStaticMeshComponent* Fence = AddPart(SceneRoot, Name, Assets.Cube, nullptr, (From + To) * 0.5f + FVector(0.0f, 0.0f, 300.0f),
		FVector(Span.Size2D() / 100.0f, 0.4f, 6.0f), FRotator(0.0f, TempleStage::YawOf(Span), 0.0f), false, false);
	// Stops characters only: balls fly on over the edge, and floor traces (which look for the world's static
	// geometry) never meet it.
	Fence->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Fence->SetCollisionObjectType(ECC_Destructible);
	Fence->SetCollisionResponseToAllChannels(ECR_Ignore);
	Fence->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	Fence->SetVisibility(false);
	Fence->SetHiddenInGame(true);
	Fence->ComponentTags.Add(TEXT("TempleFence"));
}

void AChaosImpactTempleStage::BuildDeck()
{
	const FChaosImpactTempleAssets& A = Assets;
	constexpr float Half = DeckHalf;
	constexpr float Round = DeckCornerRadius;
	constexpr float Straight = Half - Round;
	constexpr float Thick = 60.0f;
	// The floor: a long slab across, one at each end, and a disc in each corner (a hair lower, so no two tops meet flush).
	AddBox(SceneRoot, TEXT("DeckMain"), A.Floor, FVector(0.0f, 0.0f, -Thick * 0.5f), FVector(Half * 2.0f, Straight * 2.0f, Thick));
	for (const float Sign : {-1.0f, 1.0f})
	{
		AddBox(SceneRoot, FString::Printf(TEXT("DeckEnd%d"), Sign > 0 ? 1 : 0), A.Floor,
			FVector(0.0f, Sign * (Straight + Round * 0.5f), -Thick * 0.5f), FVector(Straight * 2.0f, Round, Thick));
	}
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		const FVector At(TempleStage::CornerDirections[Corner].X * Straight, TempleStage::CornerDirections[Corner].Y * Straight, 0.0f);
		AddCylinder(SceneRoot, FString::Printf(TEXT("DeckCorner%d"), Corner), A.Floor, At - FVector(0.0f, 0.0f, Thick + 0.5f), Round * 2.0f, Thick);
		// The stone lip under the edge, and the rock the corner hangs from.
		AddCylinder(SceneRoot, FString::Printf(TEXT("LipCorner%d"), Corner), A.Pale, At - FVector(0.0f, 0.0f, 138.0f), Round * 2.0f + 70.0f, 78.0f, false);
		AddPart(SceneRoot, FString::Printf(TEXT("RockCorner%d"), Corner), A.Cone, A.Sand, At + FVector(0.0f, 0.0f, -138.0f - 700.0f),
			FVector(Round * 2.04f / 100.0f, Round * 2.04f / 100.0f, 14.0f), FRotator(180.0f, Corner * 31.0f, 0.0f), false);
	}
	AddBox(SceneRoot, TEXT("LipMain"), A.Pale, FVector(0.0f, 0.0f, -99.0f), FVector(Half * 2.0f + 70.0f, Straight * 2.0f, 78.0f), 0.0f, false);
	AddBox(SceneRoot, TEXT("LipEnds"), A.Pale, FVector(0.0f, 0.0f, -99.5f), FVector(Straight * 2.0f, Half * 2.0f + 70.0f, 78.0f), 0.0f, false);
	// The rock the plateau floats on, tapering away into the clouds, and stones hanging under its edge.
	AddPart(SceneRoot, TEXT("Rock"), A.Cone, A.Sand, FVector(0.0f, 0.0f, -138.0f - 1700.0f),
		FVector(Half * 2.04f / 100.0f, Half * 2.04f / 100.0f, 34.0f), FRotator(180.0f, 0.0f, 0.0f), false);
	AddPart(SceneRoot, TEXT("RockDark"), A.Cone, A.Dark, FVector(0.0f, 0.0f, -400.0f - 2300.0f),
		FVector(Half * 1.3f / 100.0f, Half * 1.3f / 100.0f, 44.0f), FRotator(180.0f, 37.0f, 0.0f), false);
	FRandomStream Random(31);
	for (int32 Index = 0; Index < 16; ++Index)
	{
		const float Angle = Index * UE_TWO_PI / 16.0f + Random.FRandRange(-0.15f, 0.15f);
		const float Size = Random.FRandRange(260.0f, 520.0f);
		AddPart(SceneRoot, FString::Printf(TEXT("Hang%d"), Index), A.Chamfer, Index % 2 ? A.Dark : A.Sand,
			FVector(FMath::Cos(Angle) * Half * 0.86f, FMath::Sin(Angle) * Half * 0.86f, -300.0f - Random.FRandRange(0.0f, 380.0f)),
			FVector(Size, Size * 0.8f, Size * 1.4f) / 100.0f, FRotator(Random.FRandRange(-20.0f, 20.0f), Random.FRandRange(0.0f, 90.0f), 0.0f), false);
	}

	// Inlaid in the floor: the pale plaza in the middle and a path from it to each corner's gate (none of it
	// collides; each lies a hair above the one under it).
	AddCylinder(SceneRoot, TEXT("Plaza"), A.Pale, FVector(0.0f, 0.0f, -0.6f), PlazaRadius * 2.0f, 1.0f, false);
	AddRing(SceneRoot, TEXT("PlazaRim"), A.RuneGold, FVector(0.0f, 0.0f, 0.5f), PlazaRadius, 3.0f);
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		const FVector Way = FVector(TempleStage::CornerDirections[Corner], 0.0f).GetSafeNormal();
		constexpr float From = PlazaRadius - 20.0f, To = 3250.0f;
		AddBox(SceneRoot, FString::Printf(TEXT("Path%d"), Corner), A.Bridge, Way * (From + To) * 0.5f + FVector(0.0f, 0.0f, -0.1f),
			FVector(To - From, 520.0f, 1.0f), TempleStage::YawOf(Way), false);
		for (const float Sign : {-1.0f, 1.0f})
		{
			const FVector Across(-Way.Y * Sign, Way.X * Sign, 0.0f);
			AddBox(SceneRoot, FString::Printf(TEXT("PathEdge%d_%d"), Corner, Sign > 0 ? 1 : 0), A.Sand,
				Way * (From + To) * 0.5f + Across * 270.0f + FVector(0.0f, 0.0f, 0.1f), FVector(To - From, 24.0f, 1.2f), TempleStage::YawOf(Way), false);
		}
	}
	for (int32 Side = 0; Side < 4; ++Side)
	{
		AddCylinder(SceneRoot, FString::Printf(TEXT("SealStone%d"), Side), A.Pale, GetSealOffset(Side) - FVector(0.0f, 0.0f, 0.6f),
			(SealRadius + 170.0f) * 2.0f, 1.0f, false);
	}

	// The edge, walked round: kerb stones (moss here and there), and an invisible fence just outside them.
	int32 Kerb = 0;
	const auto PlaceKerb = [&](const FVector& Inner, const float Yaw)
	{
		const FVector Out(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)), 0.0f);
		AddBox(SceneRoot, FString::Printf(TEXT("Kerb%d"), Kerb), Kerb % 3 ? A.Pale : A.Sand, Inner + FVector(0.0f, 0.0f, 20.0f),
			FVector(70.0f, 200.0f, 40.0f), Yaw, true, true);
		if (Kerb % 4 == 1)
		{
			AddPart(SceneRoot, FString::Printf(TEXT("Moss%d"), Kerb), A.Cylinder, A.Moss, Inner - Out * 90.0f + FVector(0.0f, 0.0f, 0.4f),
				FVector(1.6f, 2.4f, 0.02f), FRotator(0.0f, Yaw, 0.0f), false, false);
		}
		++Kerb;
	};
	for (int32 Side = 0; Side < 4; ++Side)
	{
		const FVector Out(TempleStage::SideDirections[Side], 0.0f);
		const FVector Along(-Out.Y, Out.X, 0.0f);
		const int32 Count = FMath::RoundToInt(Straight * 2.0f / 230.0f);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			PlaceKerb(Out * (Half - 35.0f) + Along * (-Straight + (Index + 0.5f) * Straight * 2.0f / Count), TempleStage::YawOf(Out));
		}
		AddFence(FString::Printf(TEXT("FenceSide%d"), Side), Out * (Half + 15.0f) - Along * (Straight + 30.0f), Out * (Half + 15.0f) + Along * (Straight + 30.0f));
	}
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		const FVector Centre(TempleStage::CornerDirections[Corner].X * Straight, TempleStage::CornerDirections[Corner].Y * Straight, 0.0f);
		const float StartYaw = TempleStage::YawOf(Centre) - 45.0f;
		const int32 Count = FMath::Max(4, FMath::RoundToInt(Round * UE_HALF_PI / 230.0f));
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const float Yaw = StartYaw + (Index + 0.5f) * 90.0f / Count;
			PlaceKerb(Centre + FVector(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)), 0.0f) * (Round - 35.0f), Yaw);
		}
		constexpr int32 Segments = 6;
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			const auto At = [&](const float Yaw)
			{ return Centre + FVector(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)), 0.0f) * (Round + 15.0f); };
			const FVector From = At(StartYaw + Index * 90.0f / Segments), To = At(StartYaw + (Index + 1) * 90.0f / Segments);
			const FVector Extend = (To - From).GetSafeNormal() * 30.0f;
			AddFence(FString::Printf(TEXT("FenceCorner%d_%d"), Corner, Index), From - Extend, To + Extend);
		}
	}
}

void AChaosImpactTempleStage::BuildColumn(const FString& Name, const FVector& At, const float Height)
{
	const FChaosImpactTempleAssets& A = Assets;
	AddBox(SceneRoot, Name + TEXT("Plinth"), A.Sand, At + FVector(0.0f, 0.0f, 22.0f), FVector(210.0f, 210.0f, 44.0f), 0.0f, true, true);
	AddCylinder(SceneRoot, Name + TEXT("Shaft"), A.Pale, At + FVector(0.0f, 0.0f, 44.0f), 130.0f, Height);
	AddRing(SceneRoot, Name + TEXT("Rune"), A.RuneTeal, At + FVector(0.0f, 0.0f, 120.0f), 69.0f, 12.0f);
	AddRing(SceneRoot, Name + TEXT("Gilt"), A.Gold, At + FVector(0.0f, 0.0f, 44.0f + Height - 30.0f), 70.0f, 14.0f);
	AddBox(SceneRoot, Name + TEXT("Capital"), A.Sand, At + FVector(0.0f, 0.0f, 44.0f + Height + 20.0f), FVector(200.0f, 200.0f, 40.0f), 0.0f,
		true, true);
}

void AChaosImpactTempleStage::BuildSeal(const int32 Seal)
{
	const FChaosImpactTempleAssets& A = Assets;
	const FVector At = GetSealOffset(Seal);
	const FString Name = FString::Printf(TEXT("Seal%d"), Seal);
	SealRings.Add(AddRing(SceneRoot, Name + TEXT("Outer"), A.RuneGold, At + FVector(0.0f, 0.0f, 0.6f), SealRadius, 5.0f));
	AddRing(SceneRoot, Name + TEXT("Inner"), A.RuneTeal, At + FVector(0.0f, 0.0f, 0.7f), SealRadius * 0.82f, 4.0f);
	for (int32 Index = 0; Index < 8; ++Index)
	{
		const float Yaw = Index * 45.0f;
		const FVector Out(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)), 0.0f);
		AddBox(SceneRoot, FString::Printf(TEXT("%sGlyph%d"), *Name, Index), A.RuneTeal, At + Out * SealRadius * 0.9f + FVector(0.0f, 0.0f, 0.9f),
			FVector(60.0f, 16.0f, 1.2f), Yaw + 90.0f, false);
		if (Index % 2 == 0)
		{
			// Waist-high marker stones round the seal, so its edge can be seen from anywhere.
			AddBox(SceneRoot, FString::Printf(TEXT("%sStone%d"), *Name, Index), A.Pale, At + Out * (SealRadius + 70.0f) + FVector(0.0f, 0.0f, 30.0f),
				FVector(50.0f, 50.0f, 60.0f), Yaw + 45.0f, false, true);
			AddBox(SceneRoot, FString::Printf(TEXT("%sStoneRune%d"), *Name, Index), A.RuneGold, At + Out * (SealRadius + 70.0f) + FVector(0.0f, 0.0f, 62.0f),
				FVector(30.0f, 30.0f, 6.0f), Yaw + 45.0f, false);
		}
	}
	UStaticMeshComponent* Disc = AddCylinder(SceneRoot, Name + TEXT("Disc"), A.FieldSoft, At + FVector(0.0f, 0.0f, 1.0f), SealRadius * 2.0f, 2.0f, false);
	Disc->SetCastShadow(false);
	SealDiscs.Add(Disc);
	UStaticMeshComponent* Beam = AddCylinder(SceneRoot, Name + TEXT("Pillar"), A.FieldTeal, At, SealRadius * 2.0f, 3400.0f, false);
	Beam->SetCastShadow(false);
	Beam->SetVisibility(false);
	PillarBeams.Add(Beam);
	// While a pillar is coming: the seal becomes a pale red danger area filling toward its edge (as the boss's attacks).
	UStaticMeshComponent* Area = AddPart(SceneRoot, Name + TEXT("WarnArea"), A.Plane, A.Warn, At + FVector(0.0f, 0.0f, 4.0f),
		FVector((SealRadius * 2.0f + 90.0f) / 100.0f, (SealRadius * 2.0f + 90.0f) / 100.0f, 1.0f), FRotator::ZeroRotator, false, false);
	Area->SetVisibility(false);
	PillarWarnAreas.Add(Area);
	UStaticMeshComponent* Warn = AddCylinder(SceneRoot, Name + TEXT("WarnBeam"), A.FieldSoft, At, 90.0f, 3400.0f, false);
	Warn->SetCastShadow(false);
	Warn->SetVisibility(false);
	PillarWarnBeams.Add(Warn);
	UPointLightComponent* Light = CreateDefaultSubobject<UPointLightComponent>(FName(*(Name + TEXT("Light"))));
	Light->SetupAttachment(SceneRoot);
	Light->SetRelativeLocation(At + FVector(0.0f, 0.0f, 260.0f));
	Light->SetLightColor(FLinearColor(0.35f, 1.0f, 0.9f));
	Light->SetIntensity(0.0f);
	Light->SetAttenuationRadius(1400.0f);
	Light->SetCastShadows(false);
	SealLights.Add(Light);
}

void AChaosImpactTempleStage::BuildPortal(const int32 Portal)
{
	const FChaosImpactTempleAssets& A = Assets;
	const FVector At = GetPortalOffset(Portal);
	const FVector Facing = GetPortalFacing(Portal);
	const FVector Across(-Facing.Y, Facing.X, 0.0f);
	const float Yaw = TempleStage::YawOf(Facing);
	const bool bAmber = Portal % 2 == 1;
	const FString Name = FString::Printf(TEXT("Portal%d"), Portal);
	for (const float Sign : {-1.0f, 1.0f})
	{
		const FVector Foot = At + Across * Sign * 290.0f;
		AddBox(SceneRoot, FString::Printf(TEXT("%sPillar%d"), *Name, Sign > 0 ? 1 : 0), A.Pale, Foot + FVector(0.0f, 0.0f, 230.0f),
			FVector(120.0f, 120.0f, 460.0f), Yaw, true, true);
		AddBox(SceneRoot, FString::Printf(TEXT("%sBase%d"), *Name, Sign > 0 ? 1 : 0), A.Sand, Foot + FVector(0.0f, 0.0f, 25.0f),
			FVector(170.0f, 170.0f, 50.0f), Yaw, true, true);
		AddBox(SceneRoot, FString::Printf(TEXT("%sRune%d"), *Name, Sign > 0 ? 1 : 0), bAmber ? A.NeonAmber : A.RuneTeal,
			Foot + Facing * 62.0f + FVector(0.0f, 0.0f, 260.0f), FVector(6.0f, 40.0f, 260.0f), Yaw, false);
	}
	AddBox(SceneRoot, Name + TEXT("Lintel"), A.Sand, At + FVector(0.0f, 0.0f, 505.0f), FVector(150.0f, 760.0f, 90.0f), Yaw, true, true)
		->SetCastShadow(false);
	AddBox(SceneRoot, Name + TEXT("Gilt"), A.Gold, At + Facing * 76.0f + FVector(0.0f, 0.0f, 505.0f), FVector(8.0f, 700.0f, 30.0f), Yaw, false);
	// The opening: a disc of light filling the gate, and a band turning round its rim.
	UStaticMeshComponent* Disc = AddPart(SceneRoot, Name + TEXT("Field"), A.Cylinder, bAmber ? A.FieldAmber : A.FieldTeal,
		At + FVector(0.0f, 0.0f, 230.0f) - Facing * 4.0f, FVector(4.6f, 4.6f, 0.08f), FRotator(90.0f, Yaw, 0.0f), false, false);
	Disc->SetRelativeLocation(At + FVector(0.0f, 0.0f, 230.0f) - Facing * 4.0f + FVector(0.0f, 0.0f, 0.0f));
	USceneComponent* Swirl = CreateDefaultSubobject<USceneComponent>(FName(*(Name + TEXT("SwirlRoot"))));
	Swirl->SetupAttachment(SceneRoot);
	Swirl->SetRelativeLocation(At + FVector(0.0f, 0.0f, 230.0f) + Facing * 6.0f);
	Swirl->SetRelativeRotation(FRotator(0.0f, Yaw, 0.0f));
	PortalSwirls.Add(Swirl);
	AddPart(Swirl, Name + TEXT("Band"), A.Band, bAmber ? A.NeonAmber : A.RuneTeal, FVector::ZeroVector, FVector(3.4f, 3.4f, 1.2f),
		FRotator(90.0f, 0.0f, 0.0f), false, false);
	AddPart(Swirl, Name + TEXT("BandInner"), A.Band, A.RuneGold, FVector::ZeroVector, FVector(2.5f, 2.5f, 0.8f),
		FRotator(90.0f, 0.0f, 45.0f), false, false);
	// Arrows on the floor leading into the gate, in its pair's colour (the gate of the same colour is where you come out).
	for (int32 Arrow = 0; Arrow < 3; ++Arrow)
	{
		const FVector Tip = At + Facing * (260.0f + Arrow * 150.0f) + FVector(0.0f, 0.0f, 1.0f);
		for (const float Sign : {-1.0f, 1.0f})
		{
			const float ArmYaw = Yaw + Sign * 38.0f;
			const FVector Arm(FMath::Cos(FMath::DegreesToRadians(ArmYaw)), FMath::Sin(FMath::DegreesToRadians(ArmYaw)), 0.0f);
			AddBox(SceneRoot, FString::Printf(TEXT("%sArrow%d_%d"), *Name, Arrow, Sign > 0 ? 1 : 0), bAmber ? A.NeonAmber : A.RuneTeal,
				Tip + Arm * 60.0f, FVector(130.0f, 20.0f, 1.2f), ArmYaw, false);
		}
	}
	// A threshold step in front, so the way in is plain.
	AddBox(SceneRoot, Name + TEXT("Threshold"), bAmber ? A.NeonAmber : A.RuneTeal, At + Facing * 120.0f + FVector(0.0f, 0.0f, 0.8f),
		FVector(40.0f, 520.0f, 1.2f), Yaw, false);
	UPointLightComponent* Light = CreateDefaultSubobject<UPointLightComponent>(FName(*(Name + TEXT("Light"))));
	Light->SetupAttachment(SceneRoot);
	Light->SetRelativeLocation(At + Facing * 160.0f + FVector(0.0f, 0.0f, 240.0f));
	Light->SetLightColor(bAmber ? FLinearColor(1.0f, 0.55f, 0.12f) : FLinearColor(0.2f, 1.0f, 0.85f));
	Light->SetIntensity(9000.0f);
	Light->SetAttenuationRadius(900.0f);
	Light->SetCastShadows(false);
}

void AChaosImpactTempleStage::BuildScenery()
{
	const FChaosImpactTempleAssets& A = Assets;
	// The sea of clouds far below.
	AddPart(SceneRoot, TEXT("CloudSea"), A.Plane, A.Cloud, FVector(0.0f, 0.0f, -2800.0f), FVector(900.0f, 900.0f, 1.0f),
		FRotator::ZeroRotator, false, false);
	// The great ring behind the temple (beyond the north edge), turning slowly.
	RingRoot = CreateDefaultSubobject<USceneComponent>(TEXT("GreatRing"));
	RingRoot->SetupAttachment(SceneRoot);
	RingRoot->SetRelativeLocation(FVector(6600.0f, 0.0f, 1300.0f));
	constexpr int32 Stones = 28;
	constexpr float RingRadius = 1900.0f;
	for (int32 Index = 0; Index < Stones; ++Index)
	{
		const float Angle = Index * UE_TWO_PI / Stones;
		const FVector At(0.0f, FMath::Cos(Angle) * RingRadius, FMath::Sin(Angle) * RingRadius);
		const FRotator Turn(0.0f, 0.0f, FMath::RadiansToDegrees(Angle));
		AddPart(RingRoot, FString::Printf(TEXT("RingStone%d"), Index), A.Chamfer, Index % 2 ? A.Pale : A.Sand, At,
			FVector(3.2f, 2.6f, 4.4f), Turn, false);
		if (Index % 2 == 0)
		{
			AddPart(RingRoot, FString::Printf(TEXT("RingRune%d"), Index), A.Cube, A.RuneTeal, At - FVector(170.0f, 0.0f, 0.0f) * 1.0f,
				FVector(0.06f, 0.5f, 0.5f), Turn, false, false);
		}
	}
	AddPart(RingRoot, TEXT("RingVeil"), A.Cylinder, A.FieldSoft, FVector(0.0f, 0.0f, 0.0f), FVector(33.0f, 33.0f, 0.05f),
		FRotator(90.0f, 0.0f, 0.0f), false, false)->SetRelativeLocation(FVector(0.0f, 0.0f, 0.0f));
	// The ring's own island under it, and drifting islets round the temple with pines and broken columns.
	AddPart(SceneRoot, TEXT("RingIslandTop"), A.Cylinder, A.Floor, FVector(6600.0f, 0.0f, -700.0f), FVector(26.0f, 26.0f, 0.5f), FRotator::ZeroRotator, false);
	AddPart(SceneRoot, TEXT("RingIslandRock"), A.Cone, A.Sand, FVector(6600.0f, 0.0f, -2100.0f), FVector(27.0f, 27.0f, 28.0f), FRotator(180.0f, 0.0f, 0.0f), false);
	const FVector Islets[] = {{5200.0f, 5600.0f, -300.0f}, {5400.0f, -5800.0f, -100.0f}, {1200.0f, 6600.0f, -800.0f}, {1500.0f, -6800.0f, -600.0f},
		{-3800.0f, 6400.0f, -1300.0f}, {-3600.0f, -6200.0f, -1200.0f}, {8800.0f, 3200.0f, 400.0f}, {9200.0f, -3600.0f, 200.0f}};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Islets); ++Index)
	{
		USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(FName(*FString::Printf(TEXT("Islet%d"), Index)));
		Root->SetupAttachment(SceneRoot);
		Root->SetRelativeLocation(Islets[Index]);
		IsletRoots.Add(Root);
		const float Size = 6.0f + (Index % 3) * 3.0f;
		AddPart(Root, FString::Printf(TEXT("Islet%dTop"), Index), A.Cylinder, Index % 2 ? A.Moss : A.Floor, FVector(0.0f, 0.0f, -40.0f),
			FVector(Size, Size, 0.4f), FRotator::ZeroRotator, false);
		AddPart(Root, FString::Printf(TEXT("Islet%dRock"), Index), A.Cone, A.Sand, FVector(0.0f, 0.0f, -40.0f - Size * 70.0f),
			FVector(Size * 1.02f, Size * 1.02f, Size * 1.4f), FRotator(180.0f, Index * 23.0f, 0.0f), false);
		for (int32 Tree = 0; Tree < 2 + Index % 2; ++Tree)
		{
			const float Angle = Tree * 2.3f + Index;
			const FVector Foot(FMath::Cos(Angle) * Size * 24.0f, FMath::Sin(Angle) * Size * 24.0f, 0.0f);
			AddPart(Root, FString::Printf(TEXT("Islet%dTrunk%d"), Index, Tree), A.Cylinder, A.Bark, Foot, FVector(0.4f, 0.4f, 1.6f),
				FRotator::ZeroRotator, false);
			for (int32 Tier = 0; Tier < 3; ++Tier)
			{
				AddPart(Root, FString::Printf(TEXT("Islet%dPine%d_%d"), Index, Tree, Tier), A.Cone, A.Pine,
					Foot + FVector(0.0f, 0.0f, 260.0f + Tier * 150.0f), FVector(3.2f - Tier * 0.8f, 3.2f - Tier * 0.8f, 2.6f - Tier * 0.4f),
					FRotator(0.0f, Tier * 20.0f, 0.0f), false);
			}
		}
		if (Index % 2 == 0)
		{
			AddPart(Root, FString::Printf(TEXT("Islet%dColumn"), Index), A.Cylinder, A.Pale, FVector(-Size * 18.0f, Size * 10.0f, 0.0f),
				FVector(1.2f, 1.2f, 3.0f + Index % 3), FRotator(0.0f, 0.0f, Index % 4 == 0 ? 12.0f : 0.0f), false);
		}
	}
}

void AChaosImpactTempleStage::BeginPlay()
{
	Super::BeginPlay();
	// Fade-able looks for the seals and their pillars (each machine its own).
	for (UStaticMeshComponent* Disc : SealDiscs)
	{
		SealDiscLooks.Add(Disc ? Disc->CreateDynamicMaterialInstance(0) : nullptr);
	}
	for (UStaticMeshComponent* Beam : PillarBeams)
	{
		PillarLooks.Add(Beam ? Beam->CreateDynamicMaterialInstance(0) : nullptr);
	}
	for (UStaticMeshComponent* Beam : PillarWarnBeams)
	{
		WarnLooks.Add(Beam ? Beam->CreateDynamicMaterialInstance(0) : nullptr);
	}
	for (UStaticMeshComponent* Area : PillarWarnAreas)
	{
		UMaterialInstanceDynamic* Look = Area ? Area->CreateDynamicMaterialInstance(0) : nullptr;
		if (Look)
		{
			Look->SetScalarParameterValue(TEXT("Lane"), 0.0f);
		}
		WarnAreaLooks.Add(Look);
	}
	UpdatePillarLook(0.0f);
}

void AChaosImpactTempleStage::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AChaosImpactTempleStage, PillarSeal);
	DOREPLIFETIME(AChaosImpactTempleStage, PillarStartedAt);
}

TArray<FVector> AChaosImpactTempleStage::GetSpawnPoints() const
{
	return ToWorld(SpawnPointOffsets);
}

TArray<FVector> AChaosImpactTempleStage::GetBallPoints() const
{
	return ToWorld(BallPointOffsets);
}

bool AChaosImpactTempleStage::IsOutside(const FVector& Location) const
{
	if (Super::IsOutside(Location))
	{
		return true;
	}
	// Off every island and bridge, well below the floors: fallen into the clouds.
	const FVector Local = GetActorTransform().InverseTransformPositionNoScale(Location);
	return Local.Z < -400.0f;
}

double AChaosImpactTempleStage::GetServerNow() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}
	const AGameStateBase* State = World->GetGameState();
	return State ? State->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

bool AChaosImpactTempleStage::IsMatchOn() const
{
	const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	return Match && Match->bVersusMatch && Match->Phase == EChaosImpactOnlinePhase::Match;
}

float AChaosImpactTempleStage::GetPillarProgress() const
{
	if (PillarSeal < 0)
	{
		return 0.0f;
	}
	const float Age = static_cast<float>(GetServerNow() - PillarStartedAt);
	return Age < PillarWarnSeconds ? FMath::Clamp(Age / PillarWarnSeconds, 0.0f, 1.0f)
		: 1.0f + FMath::Clamp((Age - PillarWarnSeconds) / PillarStrikeSeconds, 0.0f, 1.0f);
}

void AChaosImpactTempleStage::StartPillar(const int32 Seal)
{
	if (!HasAuthority())
	{
		return;
	}
	PillarSeal = FMath::Clamp(Seal, 0, 3);
	PillarStartedAt = static_cast<float>(GetServerNow());
	bPillarStruck = false;
	PillarVictims.Reset();
	ForceNetUpdate();
	OnRep_Pillar();
	UE_LOG(LogChaosImpact, Log, TEXT("Temple: a pillar of light is coming down on seal %d"), PillarSeal);
}

void AChaosImpactTempleStage::OnRep_Pillar()
{
	if (PillarSeal >= 0 && GetNetMode() != NM_DedicatedServer)
	{
		// The warning: a rising hum over the seal.
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::StageCharge, GetActorTransform().TransformPosition(GetSealOffset(PillarSeal)), 0.9f, 1.15f);
	}
}

void AChaosImpactTempleStage::StrikePillar(const int32 Seal)
{
	bPillarStruck = true;
	MulticastPillarStrike(Seal);
}

void AChaosImpactTempleStage::MulticastPillarStrike_Implementation(const int32 Seal)
{
	StrikeFlash = 1.0f;
	LastStrikeShown = Seal;
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const FVector At = GetActorTransform().TransformPosition(GetSealOffset(Seal));
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::StageSmite, At);
	if (UNiagaraSystem* Burst = ChaosImpactBallTypes::LoadEffect(ChaosImpactBallTypes::Effects::WarpIn))
	{
		if (UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Burst, At + FVector(0.0f, 0.0f, 20.0f),
			FRotator::ZeroRotator, FVector(3.2f)))
		{
			ChaosImpactBallTypes::SetEffectColor(Effect, TEXT("Base Color"), FLinearColor(0.4f, 1.0f, 0.9f));
		}
	}
	if (UNiagaraSystem* Sparks = ChaosImpactBallTypes::LoadEffect(ChaosImpactBallTypes::Effects::SparkBurst))
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Sparks, At + FVector(0.0f, 0.0f, 60.0f), FRotator::ZeroRotator, FVector(2.6f));
	}
	// Where it lands: the stone dust thrown up, and two rings of light spreading over the floor from the seal.
	PlayStageEffect(ChaosImpactBallTypes::Effects::DirtBurstMedium, At + FVector(0.0f, 0.0f, 10.0f), FVector(1.5f), 0.0f);
	PlayFloorRing(At, FLinearColor(0.55f, 1.0f, 0.95f), SealRadius * 0.9f, SealRadius * 3.0f, 0.7f, 14.0f, 14.0f);
	PlayFloorRing(At, FLinearColor(1.0f, 0.9f, 0.6f), SealRadius * 0.6f, SealRadius * 2.0f, 1.0f, 8.0f, 9.0f);
}

void AChaosImpactTempleStage::TickPillarServer(const double Now)
{
	if (!IsMatchOn())
	{
		NextPillarAt = -1.0;
		if (PillarSeal >= 0)
		{
			PillarSeal = -1;
			ForceNetUpdate();
		}
		return;
	}
	if (NextPillarAt < 0.0)
	{
		NextPillarAt = Now + FirstPillarAfter;
	}
	if (PillarSeal < 0)
	{
		if (Now >= NextPillarAt)
		{
			int32 Seal = FMath::RandRange(0, 3);
			if (Seal == LastStrikeShown)
			{
				Seal = (Seal + FMath::RandRange(1, 3)) % 4;
			}
			StartPillar(Seal);
		}
		return;
	}
	const float Age = static_cast<float>(Now - PillarStartedAt);
	if (Age >= PillarWarnSeconds && !bPillarStruck)
	{
		StrikePillar(PillarSeal);
	}
	if (bPillarStruck && Age < PillarWarnSeconds + PillarStrikeSeconds)
	{
		// Whoever is in the light now (once each); a dash goes through untouched.
		const FVector At = GetActorTransform().TransformPosition(GetSealOffset(PillarSeal));
		for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
		{
			AChaosImpactCharacter* Character = *It;
			const FVector Delta = Character->GetActorLocation() - At;
			if (Character->IsEliminated() || PillarVictims.Contains(Character) || Delta.Size2D() > SealRadius + 30.0f
				|| Delta.Z < -100.0f || Delta.Z > 500.0f)
			{
				continue;
			}
			const float Applied = Character->TakeDamage(PillarDamage, FDamageEvent(), nullptr, this);
			if (Applied > 0.0f)
			{
				PillarVictims.Add(Character);
				if (!Character->IsEliminated())
				{
					Character->LaunchCharacter(FVector(Delta.X, Delta.Y, 0.0f).GetSafeNormal() * 350.0f + FVector(0.0f, 0.0f, 760.0f), true, true);
				}
				UE_LOG(LogChaosImpact, Log, TEXT("Temple: the pillar struck %s"), *Character->GetName());
			}
		}
	}
	if (Age >= PillarWarnSeconds + PillarStrikeSeconds)
	{
		PillarSeal = -1;
		ForceNetUpdate();
		NextPillarAt = Now + FMath::FRandRange(PillarIntervalMin, FMath::Max(PillarIntervalMin, PillarIntervalMax));
	}
}

void AChaosImpactTempleStage::UpdatePillarLook(const float DeltaSeconds)
{
	const float Progress = GetPillarProgress();
	// The warning: light gathering on the seal (motes rising, a ring of light closing in on it, a second faster one near
	// the end), every machine from the same replicated start.
	if (PillarSeal >= 0 && Progress < 1.0f)
	{
		const FVector At = GetActorTransform().TransformPosition(GetSealOffset(PillarSeal));
		const float Left = PillarWarnSeconds * (1.0f - Progress);
		if (WarnFxStartedAt != PillarStartedAt)
		{
			WarnFxStartedAt = PillarStartedAt;
			bWarnFxLate = false;
			const FLinearColor Mote(1.0f, 0.85f, 0.45f);
			PlayStageEffect(ChaosImpactBallTypes::Effects::WarpAura, At + FVector(0.0f, 0.0f, 12.0f), FVector(2.6f), Left, &Mote);
			PlayFloorRing(At, FLinearColor(1.0f, 0.42f, 0.22f), SealRadius * 2.4f, SealRadius * 1.02f, Left, 10.0f, 7.0f);
		}
		if (!bWarnFxLate && Progress >= 0.6f)
		{
			bWarnFxLate = true;
			PlayFloorRing(At, FLinearColor(1.0f, 0.75f, 0.4f), SealRadius * 1.8f, SealRadius * 1.02f, Left, 7.0f, 9.0f);
		}
	}
	StrikeFlash = FMath::Max(0.0f, StrikeFlash - DeltaSeconds * 2.5f);
	for (int32 Seal = 0; Seal < SealDiscs.Num(); ++Seal)
	{
		const bool bThis = Seal == PillarSeal;
		const float Warn = bThis && Progress < 1.0f ? Progress : 0.0f;
		const bool bStrike = bThis && Progress >= 1.0f;
		const float StrikeT = bStrike ? Progress - 1.0f : 0.0f;
		// The seal: a slow breath at rest; dimmed while it warns (so the red danger area over it reads); blinding while
		// it strikes.
		const float Rest = 0.6f + 0.25f * FMath::Sin(LookClock * 1.4f + Seal);
		if (UMaterialInstanceDynamic* Look = SealDiscLooks.IsValidIndex(Seal) ? SealDiscLooks[Seal].Get() : nullptr)
		{
			Look->SetScalarParameterValue(TEXT("Intensity"), bStrike ? 14.0f : Warn > 0.0f ? 0.15f : Rest);
		}
		if (UStaticMeshComponent* Ring = SealRings.IsValidIndex(Seal) ? SealRings[Seal].Get() : nullptr)
		{
			const float Scale = (SealRadius / 70.0f) * (1.0f + (Warn > 0.0f ? 0.05f * FMath::Sin(LookClock * 18.0f) : 0.0f));
			Ring->SetRelativeScale3D(FVector(Scale, Scale, (5.0f + Warn * 20.0f) / 13.0f));
		}
		if (UStaticMeshComponent* Warning = PillarWarnBeams.IsValidIndex(Seal) ? PillarWarnBeams[Seal].Get() : nullptr)
		{
			// (The thin shaft of old is not shown: the danger area on the floor says it all.)
			Warning->SetVisibility(false);
		}
		if (UStaticMeshComponent* Area = PillarWarnAreas.IsValidIndex(Seal) ? PillarWarnAreas[Seal].Get() : nullptr)
		{
			// The danger area: fades in, fills from the middle to the edge as the strike nears, blinking faster, then
			// flashes white as it strikes and fades with the pillar.
			const bool bShown = Warn > 0.0f || (bStrike && StrikeT < 1.0f);
			Area->SetVisibility(bShown);
			if (UMaterialInstanceDynamic* Look = bShown && WarnAreaLooks.IsValidIndex(Seal) ? WarnAreaLooks[Seal].Get() : nullptr)
			{
				const float Blink = 0.5f + 0.5f * FMath::Sin(LookClock * FMath::Lerp(6.0f, 22.0f, Warn * Warn));
				Look->SetScalarParameterValue(TEXT("Progress"), bStrike ? 1.0f : Warn);
				Look->SetScalarParameterValue(TEXT("Flash"), bStrike ? 1.0f - StrikeT : 0.12f * Blink * Warn);
				Look->SetScalarParameterValue(TEXT("Opacity"), bStrike ? 1.0f - StrikeT : FMath::Clamp(Warn * 8.0f, 0.0f, 1.0f));
				// (Strong enough to read on the sandstone from the far side of the plateau.)
				Look->SetScalarParameterValue(TEXT("Intensity"), 2.6f + 1.0f * Blink * Warn);
			}
		}
		if (UStaticMeshComponent* Beam = PillarBeams.IsValidIndex(Seal) ? PillarBeams[Seal].Get() : nullptr)
		{
			// The pillar slams down full width, then thins away.
			Beam->SetVisibility(bStrike);
			const float Width = SealRadius * 2.0f / 100.0f * (StrikeT < 0.15f ? 1.15f : 1.0f - 0.65f * FMath::Square((StrikeT - 0.15f) / 0.85f));
			Beam->SetRelativeScale3D(FVector(Width, Width, 34.0f));
			if (UMaterialInstanceDynamic* Look = PillarLooks.IsValidIndex(Seal) ? PillarLooks[Seal].Get() : nullptr)
			{
				Look->SetScalarParameterValue(TEXT("Intensity"), 10.0f * (1.0f - StrikeT) + 2.0f);
			}
		}
		if (UPointLightComponent* Light = SealLights.IsValidIndex(Seal) ? SealLights[Seal].Get() : nullptr)
		{
			// Red while it warns (the danger), the seal's own teal when the light comes down.
			Light->SetLightColor(Warn > 0.0f ? FLinearColor(1.0f, 0.25f, 0.2f) : FLinearColor(0.35f, 1.0f, 0.9f));
			Light->SetIntensity(bStrike ? 90000.0f * (1.0f - StrikeT) + 8000.0f : Warn * 14000.0f + 1500.0f);
		}
	}
}

void AChaosImpactTempleStage::TickAltarServer()
{
	// The altar's pad gives special balls only (the pads are made by the game mode when the match is set up).
	if (GetWorld()->GetTimeSeconds() < NextAltarCheckAt)
	{
		return;
	}
	NextAltarCheckAt = GetWorld()->GetTimeSeconds() + 1.0;
	for (TActorIterator<AChaosImpactBallSpawner> It(GetWorld()); It; ++It)
	{
		if (FVector::Dist2D(It->GetActorLocation(), GetActorLocation()) < 200.0f && It->GetChance(EChaosImpactBallType::Normal) > 0.0f)
		{
			It->SetChanceWeight(EChaosImpactBallType::Normal, 0.0f);
			// The rarer ones turn up a little more often here.
			It->SetChanceWeight(EChaosImpactBallType::Simae, 0.08f);
			It->SetChanceWeight(EChaosImpactBallType::Drive, 0.08f);
			if (AChaosImpactBall* Lying = It->GetActiveBall(); Lying && Lying->IsPickup() && Lying->GetBallType() == EChaosImpactBallType::Normal)
			{
				Lying->Destroy();
			}
			bAltarBlessed = true;
			UE_LOG(LogChaosImpact, Log, TEXT("Temple: the altar's pad %s now gives special balls only"), *It->GetName());
		}
	}
}

void AChaosImpactTempleStage::WarpCharacter(AChaosImpactCharacter* Character, const int32 Portal)
{
	const int32 Exit = GetLinkedPortal(Portal);
	const FVector Facing = GetActorTransform().TransformVectorNoScale(GetPortalFacing(Exit));
	const FVector From = Character->GetActorLocation();
	const FVector ExitAt = GetActorTransform().TransformPosition(GetPortalOffset(Exit));
	const float HalfHeight = Character->GetCapsuleComponent() ? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 96.0f;
	const FVector To = ExitAt + Facing * 230.0f + FVector(0.0f, 0.0f, HalfHeight + 5.0f);
	const float Speed = FMath::Max(static_cast<float>(Character->GetVelocity().Size2D()), 350.0f);
	PortalCooldown.Add(Character, GetWorld()->GetTimeSeconds() + 0.8);
	Character->WarpTo(To);
	Character->SetActorRotation(FRotator(0.0f, TempleStage::YawOf(Facing), 0.0f));
	// Out the far side at the pace it went in.
	Character->GetCharacterMovement()->Velocity = Facing * Speed;
	MulticastPortal(Portal, From, To);
	UE_LOG(LogChaosImpact, Log, TEXT("Temple: %s went through portal %d and came out of %d"), *Character->GetName(), Portal, Exit);
}

void AChaosImpactTempleStage::WarpBall(AChaosImpactBall* Ball, const int32 Portal)
{
	const int32 Exit = GetLinkedPortal(Portal);
	const FTransform& Stage = GetActorTransform();
	const FVector InFacing = Stage.TransformVectorNoScale(GetPortalFacing(Portal));
	const FVector OutFacing = Stage.TransformVectorNoScale(GetPortalFacing(Exit));
	const FVector InAt = Stage.TransformPosition(GetPortalOffset(Portal));
	const FVector OutAt = Stage.TransformPosition(GetPortalOffset(Exit));
	// The way it was going and its sideways drift carry over: it went in along -InFacing, it comes out along OutFacing.
	const FVector InTravel = -InFacing, InSide = FVector::CrossProduct(InTravel, FVector::UpVector);
	const FVector OutSide = FVector::CrossProduct(OutFacing, FVector::UpVector);
	const FVector Velocity = Ball->GetBallVelocity();
	const FVector NewVelocity = OutFacing * FVector::DotProduct(Velocity, InTravel) + OutSide * FVector::DotProduct(Velocity, InSide)
		+ FVector(0.0f, 0.0f, Velocity.Z);
	const FVector Offset = Ball->GetActorLocation() - InAt;
	const FVector From = Ball->GetActorLocation();
	const FVector To = OutAt + OutSide * FMath::Clamp(static_cast<float>(FVector::DotProduct(Offset, InSide)), -PortalAperture, PortalAperture)
		+ OutFacing * 70.0f + FVector(0.0f, 0.0f, Offset.Z);
	Ball->SetActorLocation(To, false, nullptr, ETeleportType::TeleportPhysics);
	Ball->DeflectByWind(NewVelocity);
	PortalCooldown.Add(Ball, GetWorld()->GetTimeSeconds() + 0.35);
	BallLastLocation.Add(Ball, To);
	MulticastPortal(Portal, From, To);
	UE_LOG(LogChaosImpact, Log, TEXT("Temple: a ball went through portal %d and came out of %d at %s"), Portal, Exit, *NewVelocity.ToCompactString());
}

void AChaosImpactTempleStage::TickPortalsServer()
{
	UWorld* World = GetWorld();
	const double Now = World->GetTimeSeconds();
	for (auto It = PortalCooldown.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || It.Value() < Now)
		{
			It.RemoveCurrent();
		}
	}
	const FTransform& Stage = GetActorTransform();
	for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
	{
		AChaosImpactCharacter* Character = *It;
		if (Character->IsEliminated() || PortalCooldown.Contains(Character))
		{
			continue;
		}
		for (int32 Portal = 0; Portal < 4; ++Portal)
		{
			const FVector Facing = Stage.TransformVectorNoScale(GetPortalFacing(Portal));
			const FVector Local = Character->GetActorLocation() - Stage.TransformPosition(GetPortalOffset(Portal));
			const FVector Side = FVector::CrossProduct(Facing, FVector::UpVector);
			const float Depth = FVector::DotProduct(Local, Facing);
			// Stepping into the opening from the front (not from round the back).
			if (Depth < 55.0f && Depth > -60.0f && FMath::Abs(FVector::DotProduct(Local, Side)) < PortalAperture
				&& Local.Z < 450.0f && FVector::DotProduct(Character->GetVelocity(), Facing) <= 10.0f)
			{
				WarpCharacter(Character, Portal);
				break;
			}
		}
	}
	for (TActorIterator<AChaosImpactBall> It(World); It; ++It)
	{
		AChaosImpactBall* Ball = *It;
		const EChaosImpactBallType Type = Ball->GetBallType();
		if (!Ball->IsFlyingOnServer() || Type == EChaosImpactBallType::Beam || Type == EChaosImpactBallType::Nova)
		{
			BallLastLocation.Remove(Ball);
			continue;
		}
		const FVector Now3 = Ball->GetActorLocation();
		const FVector* Last = BallLastLocation.Find(Ball);
		if (Last && !PortalCooldown.Contains(Ball))
		{
			for (int32 Portal = 0; Portal < 4; ++Portal)
			{
				const FVector Facing = Stage.TransformVectorNoScale(GetPortalFacing(Portal));
				const FVector Origin = Stage.TransformPosition(GetPortalOffset(Portal));
				const float Before = FVector::DotProduct(*Last - Origin, Facing);
				const float After = FVector::DotProduct(Now3 - Origin, Facing);
				if (Before <= 0.0f || After > 0.0f)
				{
					continue;
				}
				const FVector Cross = FMath::Lerp(*Last, Now3, Before / FMath::Max(Before - After, KINDA_SMALL_NUMBER)) - Origin;
				const FVector Side = FVector::CrossProduct(Facing, FVector::UpVector);
				if (FMath::Abs(FVector::DotProduct(Cross, Side)) < PortalAperture && Cross.Z > -20.0f && Cross.Z < 470.0f)
				{
					WarpBall(Ball, Portal);
					break;
				}
			}
		}
		if (!PortalCooldown.Contains(Ball) || !Last)
		{
			BallLastLocation.Add(Ball, Ball->GetActorLocation());
		}
	}
	for (auto It = BallLastLocation.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

void AChaosImpactTempleStage::MulticastPortal_Implementation(const int32 FromPortal, const FVector_NetQuantize From,
	const FVector_NetQuantize To)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::StageWarp, From, 0.8f, 1.2f);
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::StageWarp, To, 0.8f, 1.35f);
	const FLinearColor Colour = FromPortal % 2 == 1 ? FLinearColor(1.0f, 0.6f, 0.15f) : FLinearColor(0.3f, 1.0f, 0.9f);
	if (UNiagaraSystem* Out = ChaosImpactBallTypes::LoadEffect(ChaosImpactBallTypes::Effects::WarpOut))
	{
		if (UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Out, From, FRotator::ZeroRotator, FVector(1.2f)))
		{
			ChaosImpactBallTypes::SetEffectColor(Effect, TEXT("Base Color"), Colour);
		}
	}
	if (UNiagaraSystem* In = ChaosImpactBallTypes::LoadEffect(ChaosImpactBallTypes::Effects::WarpIn))
	{
		if (UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, In, To, FRotator::ZeroRotator, FVector(1.2f)))
		{
			ChaosImpactBallTypes::SetEffectColor(Effect, TEXT("Base Color"), Colour);
		}
	}
}

void AChaosImpactTempleStage::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!GetWorld())
	{
		return;
	}
	if (HasAuthority())
	{
		TickPillarServer(GetServerNow());
		TickPortalsServer();
		TickAltarServer();
	}
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	LookClock += DeltaSeconds;
	UpdatePillarLook(DeltaSeconds);
	if (RingRoot)
	{
		RingRoot->AddLocalRotation(FRotator(0.0f, 0.0f, 6.0f * DeltaSeconds));
	}
	for (int32 Index = 0; Index < PortalSwirls.Num(); ++Index)
	{
		if (USceneComponent* Swirl = PortalSwirls[Index])
		{
			Swirl->AddLocalRotation(FRotator(0.0f, 0.0f, (Index % 2 ? -70.0f : 70.0f) * DeltaSeconds));
		}
	}
	for (int32 Index = 0; Index < IsletRoots.Num(); ++Index)
	{
		if (USceneComponent* Islet = IsletRoots[Index])
		{
			const FVector Base = Islet->GetRelativeLocation();
			Islet->SetRelativeLocation(FVector(Base.X, Base.Y, Base.Z + FMath::Cos(LookClock * 0.5f + Index) * 18.0f * DeltaSeconds));
		}
	}
	for (int32 Index = 0; Index < AltarGlows.Num(); ++Index)
	{
		if (UStaticMeshComponent* Glow = AltarGlows[Index])
		{
			// The altar's gold rings swell in turn (outer to inner), round and round.
			const float Wave = 0.5f + 0.5f * FMath::Sin(LookClock * 2.2f - Index * 1.1f);
			const float Base = Index == 0 ? 700.0f : Index == 1 ? 480.0f : 280.0f;
			Glow->SetRelativeScale3D(FVector(Base / 70.0f, Base / 70.0f, (6.0f + 10.0f * Wave) / 13.0f));
		}
	}
}

// ===================================================================================================================
// The look upgrade and the detail pass (2026-12-02, the user: "既存ステージのクオリティも同じような感じで細部まで上げて
// ほしい", "追加パーツもそうだけどグラフィック上げてほしい"). Looks only: nothing below moves, resizes or adds a piece
// that stops a player or a ball.

void AChaosImpactTempleStage::ApplyLookUpgrade()
{
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> LkStone(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Rockwork.MI_CI_Rockwork"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> LkStonePale(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_RockworkPale.MI_CI_RockworkPale"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> LkStoneMoss(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_RockworkMoss.MI_CI_RockworkMoss"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> LkStoneDark(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_RockworkDark.MI_CI_RockworkDark"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> LkEarth(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Earth.MI_CI_Earth"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> LkMoss(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Moss.MI_CI_Moss"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> LkPine(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_LeafPine.MI_CI_LeafPine"));

	const FChaosImpactTempleAssets& A = Assets;
	TInlineComponentArray<UStaticMeshComponent*> Pieces(this);
	for (UStaticMeshComponent* Piece : Pieces)
	{
		// The great ring turns: a look drawn from world position would swim over its stones.
		if (!Piece || Piece->GetAttachParent() == RingRoot.Get())
		{
			continue;
		}
		// (To leave the bobbing islets as they were too, add here: if (Piece->GetAttachParent() != SceneRoot) { continue; })
		const FString PieceName = Piece->GetFName().ToString();
		const UMaterialInterface* Worn = Piece->GetMaterial(0);
		UMaterialInterface* Look = nullptr;
		if (Worn == A.Pale)
		{
			// The plaza and the seals' stones, shafts, pillars, the pale kerb stones, the lip under the edge.
			Look = LkStonePale.Object;
		}
		else if (Worn == A.Sand)
		{
			if (PieceName.StartsWith(TEXT("PathEdge")))
			{
				// A line inlaid along the paths: no surface to speak of.
				continue;
			}
			if (Piece->GetStaticMesh() == A.Cone)
			{
				// The rock each island floats on.
				Look = LkEarth.Object;
			}
			else if (PieceName.StartsWith(TEXT("LowWall")) || PieceName.StartsWith(TEXT("Kerb")) || PieceName.StartsWith(TEXT("Hang"))
				|| PieceName.EndsWith(TEXT("Capital")) || PieceName.EndsWith(TEXT("Lintel")))
			{
				// Old stone left to the weather: moss on what looks up.
				Look = LkStoneMoss.Object;
			}
			else
			{
				// Walked on or under cover: the altar's lowest step, plinths, the gates' bases.
				Look = LkStone.Object;
			}
		}
		else if (Worn == A.Dark)
		{
			Look = LkStoneDark.Object;
		}
		else if (Worn == A.Moss)
		{
			Look = LkMoss.Object;
		}
		else if (Worn == A.Pine)
		{
			Look = LkPine.Object;
		}
		if (Look)
		{
			Piece->SetMaterial(0, Look);
		}
	}
}

void AChaosImpactTempleStage::BuildDetailPass()
{
	static ConstructorHelpers::FObjectFinder<UStaticMesh> DtSphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> DtRockFinder(TEXT("/Game/WaterMaterials/Meshes/SM_River_Rock.SM_River_Rock"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtStoneFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Rockwork.MI_CI_Rockwork"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtStonePaleFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_RockworkPale.MI_CI_RockworkPale"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtStoneMossFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_RockworkMoss.MI_CI_RockworkMoss"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtStoneDarkFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_RockworkDark.MI_CI_RockworkDark"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtEarthFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Earth.MI_CI_Earth"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtMossFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Moss.MI_CI_Moss"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtRockSandFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_RockSand.MI_CI_RockSand"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtLeafGreenFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_LeafGreen.MI_CI_LeafGreen"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtLeafGoldFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_LeafGold.MI_CI_LeafGold"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DtTorchFinder(TEXT("/Game/ChaosImpact/Versus/Kit/MI_CI_Torch.MI_CI_Torch"));

	const FChaosImpactTempleAssets& A = Assets;
	UStaticMesh* const SphereMesh = DtSphereFinder.Object;
	UStaticMesh* const RockMesh = DtRockFinder.Object;
	// (Should a kit look ever be missing, the stage's own stone stands in.)
	UMaterialInterface* const Stone = DtStoneFinder.Succeeded() ? DtStoneFinder.Object.Get() : A.Sand;
	UMaterialInterface* const StonePale = DtStonePaleFinder.Succeeded() ? DtStonePaleFinder.Object.Get() : A.Pale;
	UMaterialInterface* const StoneMoss = DtStoneMossFinder.Succeeded() ? DtStoneMossFinder.Object.Get() : A.Sand;
	UMaterialInterface* const StoneDark = DtStoneDarkFinder.Succeeded() ? DtStoneDarkFinder.Object.Get() : A.Dark;
	UMaterialInterface* const Earth = DtEarthFinder.Succeeded() ? DtEarthFinder.Object.Get() : A.Sand;
	UMaterialInterface* const MossLook = DtMossFinder.Succeeded() ? DtMossFinder.Object.Get() : A.Moss;
	UMaterialInterface* const RockLook = DtRockSandFinder.Succeeded() ? DtRockSandFinder.Object.Get() : A.Sand;
	UMaterialInterface* const LeafGreen = DtLeafGreenFinder.Succeeded() ? DtLeafGreenFinder.Object.Get() : A.Moss;
	UMaterialInterface* const LeafGold = DtLeafGoldFinder.Succeeded() ? DtLeafGoldFinder.Object.Get() : A.Gold;
	UMaterialInterface* const Torch = DtTorchFinder.Succeeded() ? DtTorchFinder.Object.Get() : A.NeonAmber;

	// ---- Helpers (every piece: no collision).
	const auto Dir = [](const float Degrees)
	{
		const float Radians = FMath::DegreesToRadians(Degrees);
		return FVector(FMath::Cos(Radians), FMath::Sin(Radians), 0.0f);
	};
	// An inlay lying on a surface at Base (Base.Z the surface's height): Long along Yaw, Wide across, Top cm proud of it.
	const auto Flat = [&](const FString& Name, UMaterialInterface* Material, const FVector& Base, const float Long, const float Wide,
		const float Yaw, const float Top)
	{
		UStaticMeshComponent* Part = AddBox(SceneRoot, Name, Material, Base + FVector(0.0f, 0.0f, Top * 0.5f), FVector(Long, Wide, Top), Yaw, false, false);
		Part->SetCastShadow(false);
		return Part;
	};
	// The same from one point to another.
	const auto Line = [&](const FString& Name, UMaterialInterface* Material, const FVector& From, const FVector& To, const float Wide,
		const float Top)
	{
		const FVector Span = To - From;
		return Flat(Name, Material, (From + To) * 0.5f, static_cast<float>(Span.Size2D()), Wide,
			static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Span.Y, Span.X))), Top);
	};
	// A block: Size its full size about Middle.
	const auto Block = [&](USceneComponent* Parent, const FString& Name, UMaterialInterface* Material, const FVector& Middle,
		const FVector& Size, const float Yaw, const bool bChamfer)
	{
		return AddPart(Parent, Name, bChamfer ? Assets.Chamfer : Assets.Cube, Material, Middle, Size / 100.0f, FRotator(0.0f, Yaw, 0.0f), false, true);
	};
	// A flat patch of moss (an ellipse 2 cm thick) with its underside at Base.
	const auto MossPatch = [&](USceneComponent* Parent, const FString& Name, const FVector& Base, const float Long, const float Wide,
		const float Yaw)
	{
		// (Not one clean ellipse, which reads as a sticker: a ragged clump of three, the two smaller ones off its rim.)
		const FRotator Turned(0.0f, Yaw, 0.0f);
		AddPart(Parent, Name + TEXT("B"), Assets.Cylinder, MossLook, Base + Turned.RotateVector(FVector(Long * 0.3f, Wide * 0.22f, 0.05f)),
			FVector(Long * 0.44f / 100.0f, Wide * 0.5f / 100.0f, 0.02f), FRotator(0.0f, Yaw + 35.0f, 0.0f), false, false);
		AddPart(Parent, Name + TEXT("C"), Assets.Cylinder, MossLook, Base + Turned.RotateVector(FVector(-Long * 0.26f, -Wide * 0.3f, 0.1f)),
			FVector(Long * 0.36f / 100.0f, Wide * 0.3f / 100.0f, 0.02f), FRotator(0.0f, Yaw - 50.0f, 0.0f), false, false);
		return AddPart(Parent, Name, Assets.Cylinder, MossLook, Base, FVector(Long * 0.62f / 100.0f, Wide * 0.62f / 100.0f, 0.02f), Turned, false, false);
	};
	// A real stone standing on Base (SM_River_Rock: about 140 x 148 x 77 at scale 1, its base at 0; sunk a little).
	const auto Pebble = [&](USceneComponent* Parent, const FString& Name, const FVector& Base, const float Scale, const float Yaw)
	{
		return AddPart(Parent, Name, RockMesh, RockLook, Base - FVector(0.0f, 0.0f, 6.0f * Scale), FVector(Scale), FRotator(0.0f, Yaw, 0.0f), false, true);
	};
	// A clump of leaves: Size its full size about Middle.
	const auto Leaves = [&](USceneComponent* Parent, const FString& Name, UMaterialInterface* Material, const FVector& Middle, const FVector& Size)
	{
		return AddPart(Parent, Name, SphereMesh, Material, Middle, Size / 100.0f, FRotator::ZeroRotator, false, true);
	};

	constexpr float InlayTop = 1.3f;
	constexpr float Straight = DeckHalf - DeckCornerRadius;
	const FVector SideOut[4] = {FVector(1.0f, 0.0f, 0.0f), FVector(0.0f, 1.0f, 0.0f), FVector(-1.0f, 0.0f, 0.0f), FVector(0.0f, -1.0f, 0.0f)};
	// The kerb stones along a straight side, as BuildDeck lays them (18 of them, 227.8 apart, the same either side of the middle).
	const int32 KerbCount = FMath::RoundToInt(Straight * 2.0f / 230.0f);
	const float KerbStep = Straight * 2.0f / KerbCount;
	constexpr float KerbLine = DeckHalf - 35.0f;
	constexpr float KerbTop = 40.0f;

	// ================================================================================== The plaza: a mosaic ring round the altar
	for (int32 Index = 0; Index < 16; ++Index)
	{
		const float Yaw = Index * 22.5f;
		Flat(FString::Printf(TEXT("DtMosaic%d"), Index), Index % 2 ? StoneDark : Stone, Dir(Yaw) * 830.0f, 100.0f, 230.0f, Yaw, InlayTop);
	}
	AddRing(SceneRoot, TEXT("DtMosaicIn"), A.Dark, FVector(0.0f, 0.0f, 0.6f), 765.0f, 3.0f);
	AddRing(SceneRoot, TEXT("DtMosaicOut"), A.Dark, FVector(0.0f, 0.0f, 0.6f), 895.0f, 3.0f);
	// Joints carved in the altar's lowest step (its top at 30; the gold ring swells well above them).
	for (int32 Index = 0; Index < 8; ++Index)
	{
		const float Yaw = 22.5f + Index * 45.0f;
		Flat(FString::Printf(TEXT("DtAltarSeam%d"), Index), A.Dark, Dir(Yaw) * 545.0f + FVector(0.0f, 0.0f, 30.0f), 180.0f, 9.0f, Yaw, 1.0f);
	}

	// ================================================================================== The four sides (each with its mirror half)
	for (int32 Side = 0; Side < 4; ++Side)
	{
		const FVector Out = SideOut[Side];
		const FVector Across(-Out.Y, Out.X, 0.0f);
		const float SideYaw = Side * 90.0f;

		// The border course inside the kerb, and a line round the seal's stone (outside it: the pillar's ground stays bare).
		Flat(FString::Printf(TEXT("DtBand%d"), Side), A.Dark, Out * 2880.0f, 34.0f, Straight * 2.0f, SideYaw, InlayTop);
		AddRing(SceneRoot, FString::Printf(TEXT("DtSealBorder%d"), Side), A.Dark, GetSealOffset(Side) + FVector(0.0f, 0.0f, 0.6f), SealRadius + 195.0f, 3.0f);

		for (const float Sign : {-1.0f, 1.0f})
		{
			const int32 Mirror = Sign > 0.0f ? 1 : 0;
			const FVector AcS = Across * Sign;
			// A point Along cm out from the middle, Aside cm to this half's side, Height up.
			const auto Spot = [&](const float Along, const float Aside, const float Height)
			{
				return Out * Along + AcS * Aside + FVector(0.0f, 0.0f, Height);
			};

			// ---- Floor: the lane from the court to the seal, a crack from the border toward the low wall, moss.
			Line(FString::Printf(TEXT("DtLane%d_%d"), Side, Mirror), A.Sand, Spot(1100.0f, 200.0f, 0.0f), Spot(1606.0f, 200.0f, 0.0f), 20.0f, InlayTop);
			Line(FString::Printf(TEXT("DtCrack%d_%d_0"), Side, Mirror), A.Dark, Spot(2862.0f, 1330.0f, 0.0f), Spot(2640.0f, 1255.0f, 0.0f), 9.0f, 1.0f);
			Line(FString::Printf(TEXT("DtCrack%d_%d_1"), Side, Mirror), A.Dark, Spot(2640.0f, 1255.0f, 0.0f), Spot(2372.0f, 1304.0f, 0.0f), 9.0f, 1.0f);
			MossPatch(SceneRoot, FString::Printf(TEXT("DtMossWall%d_%d"), Side, Mirror), Spot(2140.0f, 1238.0f, 0.4f), 260.0f, 150.0f, SideYaw);
			// (A hair higher than the kerb's own moss patches, which it may meet.)
			MossPatch(SceneRoot, FString::Printf(TEXT("DtMossKerb%d_%d"), Side, Mirror), Spot(3012.0f, 912.0f, 0.7f), 136.0f, 300.0f, SideYaw);
			MossPatch(SceneRoot, FString::Printf(TEXT("DtMossFallen%d_%d"), Side, Mirror), Spot(2400.0f, 640.0f, 0.4f), 300.0f, 360.0f, SideYaw);

			// ---- Rubble: at the low wall's inner end, and a piece by the fallen column.
			Pebble(SceneRoot, FString::Printf(TEXT("DtRubble%d_%d_0"), Side, Mirror), Spot(1668.0f, 1126.0f, 0.0f), 0.34f, SideYaw + Sign * 40.0f);
			Pebble(SceneRoot, FString::Printf(TEXT("DtRubble%d_%d_1"), Side, Mirror), Spot(1640.0f, 1204.0f, 0.0f), 0.22f, SideYaw + Sign * 115.0f);
			Pebble(SceneRoot, FString::Printf(TEXT("DtRubble%d_%d_2"), Side, Mirror), Spot(2196.0f, 640.0f, 0.0f), 0.3f, SideYaw + Sign * 70.0f);

			// ---- The low wall (LowWall<Side>_<Mirror>: middle at 1950 / 1150, 480 long along Out, 80 thick, 95 high).
			// A footing course round its foot; a leafy band over it; a gilt-framed rune tablet through it (seen on both
			// faces). The band and the tablet are single pieces through the wall, toward its outer end, so that in
			// クラッシュボール they are cleared exactly when their wall is.
			Block(SceneRoot, FString::Printf(TEXT("DtWallFoot%d_%d"), Side, Mirror), StoneDark, Spot(1950.0f, 1150.0f, 4.5f), FVector(520.0f, 116.0f, 9.0f), SideYaw, false);
			Block(SceneRoot, FString::Printf(TEXT("DtWallVine%d_%d"), Side, Mirror), LeafGreen, Spot(2100.0f, 1150.0f, 49.9f), FVector(20.0f, 89.0f, 99.8f), SideYaw, false);
			Block(SceneRoot, FString::Printf(TEXT("DtWallPlaque%d_%d"), Side, Mirror), A.Gold, Spot(1930.0f, 1150.0f, 50.0f), FVector(76.0f, 87.0f, 44.0f), SideYaw, false);
			Block(SceneRoot, FString::Printf(TEXT("DtWallRune%d_%d"), Side, Mirror), A.RuneTeal, Spot(1930.0f, 1150.0f, 50.0f), FVector(56.0f, 89.0f, 24.0f), SideYaw, false);

			// ---- Kerb, straight sides (each kerb stone: 70 deep, 200 long, its top at 40).
			// A brazier on the third stone from the middle: a stem, a bronze bowl (a cone on its point), a flame.
			const FVector Brazier = Spot(KerbLine, 2.5f * KerbStep, KerbTop);
			AddCylinder(SceneRoot, FString::Printf(TEXT("DtBrazierStem%d_%d"), Side, Mirror), StoneDark, Brazier, 24.0f, 20.0f, false);
			AddPart(SceneRoot, FString::Printf(TEXT("DtBrazierBowl%d_%d"), Side, Mirror), A.Cone, A.Gold, Brazier + FVector(0.0f, 0.0f, 32.0f),
				FVector(0.62f, 0.62f, 0.32f), FRotator(180.0f, 0.0f, 0.0f), false, true);
			AddPart(SceneRoot, FString::Printf(TEXT("DtBrazierFlame%d_%d"), Side, Mirror), A.Cone, Torch, Brazier + FVector(0.0f, 0.0f, 70.0f),
				FVector(0.34f, 0.34f, 0.44f), FRotator::ZeroRotator, false, false);
			// What is left of the balustrade on the fifth and sixth stones: two balusters still under a piece of rail, a
			// broken one, a stump.
			const float StoneA = 4.5f * KerbStep;
			const float StoneB = 5.5f * KerbStep;
			const float PostAt[4] = {StoneA - 75.0f, StoneA, StoneA + 75.0f, StoneB};
			const float PostHigh[4] = {58.0f, 58.0f, 30.0f, 22.0f};
			for (int32 Index = 0; Index < 4; ++Index)
			{
				AddCylinder(SceneRoot, FString::Printf(TEXT("DtBaluster%d_%d_%d"), Side, Mirror, Index), StonePale,
					Spot(KerbLine + 8.0f, PostAt[Index], KerbTop), 24.0f, PostHigh[Index], false);
			}
			Block(SceneRoot, FString::Printf(TEXT("DtRail%d_%d"), Side, Mirror), Stone, Spot(KerbLine + 8.0f, StoneA - 37.5f, KerbTop + 58.0f + 7.0f),
				FVector(32.0f, 128.0f, 14.0f), SideYaw, true);

			// ---- Just off the edge: a boulder adrift, its top below the floor (the camera never meets it).
			Pebble(SceneRoot, FString::Printf(TEXT("DtPerch%d_%d"), Side, Mirror), Spot(3790.0f, 830.0f, -250.0f), 2.6f, SideYaw + Sign * 50.0f);
			AddPart(SceneRoot, FString::Printf(TEXT("DtPerchUnder%d_%d"), Side, Mirror), A.Cone, Earth, Spot(3790.0f, 830.0f, -390.0f),
				FVector(3.0f, 3.0f, 3.0f), FRotator(180.0f, SideYaw, 0.0f), false, true);
		}

		// ---- Far off this side (14 m and more beyond the play square): an islet with a broken arch, and one with a tree.
		// (They stand still: their looks are drawn from world position. Local X is Out, local Y is Across.)
		USceneComponent* ArchRoot = CreateDefaultSubobject<USceneComponent>(FName(*FString::Printf(TEXT("DtArchIslet%d"), Side)));
		ArchRoot->SetupAttachment(SceneRoot);
		ArchRoot->SetRelativeLocation(Out * 5600.0f + Across * 2400.0f + FVector(0.0f, 0.0f, -200.0f));
		ArchRoot->SetRelativeRotation(FRotator(0.0f, SideYaw, 0.0f));
		AddPart(ArchRoot, FString::Printf(TEXT("DtArchTop%d"), Side), A.Cylinder, A.Floor, FVector(0.0f, 0.0f, -40.0f), FVector(10.0f, 10.0f, 0.4f),
			FRotator::ZeroRotator, false, true);
		AddPart(ArchRoot, FString::Printf(TEXT("DtArchRock%d"), Side), A.Cone, Earth, FVector(0.0f, 0.0f, -740.0f), FVector(10.2f, 10.2f, 14.0f),
			FRotator(180.0f, 0.0f, 0.0f), false, true);
		// The arch faces the temple: one pillar whole with half its lintel, the other broken off, the fallen half on the ground.
		Block(ArchRoot, FString::Printf(TEXT("DtArchPillarA%d"), Side), StonePale, FVector(0.0f, -190.0f, 260.0f), FVector(110.0f, 110.0f, 520.0f), 0.0f, true);
		Block(ArchRoot, FString::Printf(TEXT("DtArchPillarB%d"), Side), StonePale, FVector(0.0f, 190.0f, 120.0f), FVector(110.0f, 110.0f, 240.0f), 9.0f, true);
		Block(ArchRoot, FString::Printf(TEXT("DtArchLintel%d"), Side), StoneMoss, FVector(0.0f, -95.0f, 560.0f), FVector(140.0f, 340.0f, 80.0f), 0.0f, true);
		Block(ArchRoot, FString::Printf(TEXT("DtArchFallen%d"), Side), StoneMoss, FVector(-170.0f, 90.0f, 40.0f), FVector(120.0f, 230.0f, 80.0f), 28.0f, true);
		MossPatch(ArchRoot, FString::Printf(TEXT("DtArchMoss%d"), Side), FVector(130.0f, 150.0f, 0.4f), 360.0f, 280.0f, 30.0f);
		AddCylinder(ArchRoot, FString::Printf(TEXT("DtArchTrunk%d"), Side), A.Bark, FVector(200.0f, -330.0f, 0.0f), 44.0f, 210.0f, false);
		Leaves(ArchRoot, FString::Printf(TEXT("DtArchLeafA%d"), Side), LeafGreen, FVector(200.0f, -330.0f, 290.0f), FVector(320.0f, 320.0f, 260.0f));
		Leaves(ArchRoot, FString::Printf(TEXT("DtArchLeafB%d"), Side), LeafGreen, FVector(275.0f, -265.0f, 215.0f), FVector(220.0f, 220.0f, 180.0f));

		USceneComponent* TreeRoot = CreateDefaultSubobject<USceneComponent>(FName(*FString::Printf(TEXT("DtTreeIslet%d"), Side)));
		TreeRoot->SetupAttachment(SceneRoot);
		TreeRoot->SetRelativeLocation(Out * 5300.0f - Across * 2700.0f + FVector(0.0f, 0.0f, -350.0f));
		TreeRoot->SetRelativeRotation(FRotator(0.0f, SideYaw, 0.0f));
		AddPart(TreeRoot, FString::Printf(TEXT("DtTreeTop%d"), Side), A.Cylinder, MossLook, FVector(0.0f, 0.0f, -40.0f), FVector(7.0f, 7.0f, 0.4f),
			FRotator::ZeroRotator, false, true);
		AddPart(TreeRoot, FString::Printf(TEXT("DtTreeRock%d"), Side), A.Cone, Earth, FVector(0.0f, 0.0f, -530.0f), FVector(7.14f, 7.14f, 9.8f),
			FRotator(180.0f, 40.0f, 0.0f), false, true);
		AddCylinder(TreeRoot, FString::Printf(TEXT("DtTreeTrunk%d"), Side), A.Bark, FVector(40.0f, -30.0f, 0.0f), 48.0f, 240.0f, false);
		Leaves(TreeRoot, FString::Printf(TEXT("DtTreeLeafA%d"), Side), LeafGold, FVector(40.0f, -30.0f, 330.0f), FVector(340.0f, 340.0f, 280.0f));
		Leaves(TreeRoot, FString::Printf(TEXT("DtTreeLeafB%d"), Side), LeafGold, FVector(125.0f, 45.0f, 255.0f), FVector(230.0f, 230.0f, 190.0f));
		Pebble(TreeRoot, FString::Printf(TEXT("DtTreeStone%d"), Side), FVector(-170.0f, 110.0f, 0.0f), 1.1f, 35.0f);
	}

	// ================================================================================== The four corners (diagonals)
	for (int32 Quarter = 0; Quarter < 4; ++Quarter)
	{
		const float WayYaw = 45.0f + Quarter * 90.0f;
		const FVector Way = Dir(WayYaw);

		// The border course carried round the rounded corner (it passes behind the gate), in five straight pieces.
		const FVector Centre = Way * (Straight * UE_SQRT_2);
		for (int32 Index = 0; Index < 5; ++Index)
		{
			const float Yaw = Quarter * 90.0f + (Index + 0.5f) * 18.0f;
			Flat(FString::Printf(TEXT("DtBandArc%d_%d"), Quarter, Index), A.Dark, Centre + Dir(Yaw) * 820.0f, 262.0f, 34.0f, Yaw + 90.0f, InlayTop);
		}

		// Joints across the path to the gate (clear of the ball pad at 2475 and of the arrows from 2795).
		const float SeamAt[3] = {1780.0f, 2080.0f, 2700.0f};
		for (int32 Index = 0; Index < 3; ++Index)
		{
			Flat(FString::Printf(TEXT("DtPathSeam%d_%d"), Quarter, Index), A.Sand, Way * SeamAt[Index], 14.0f, 516.0f, WayYaw, InlayTop);
		}

		// ---- The column (Column<Quarter>: foot at 1250 on the diagonal; plinth 210 square to 44, shaft 130 across to
		// 344 with its rune ring at 120 and gilt ring at 314, capital 200 square to 384).
		const FVector Column = Way * 1250.0f;
		MossPatch(SceneRoot, FString::Printf(TEXT("DtMossCol%d"), Quarter), Column + FVector(0.0f, 0.0f, 0.5f), 336.0f, 336.0f, 0.0f);
		AddRing(SceneRoot, FString::Printf(TEXT("DtColVineA%d"), Quarter), LeafGreen, Column + FVector(0.0f, 0.0f, 178.0f), 71.0f, 9.0f)
			->SetRelativeRotation(FRotator(10.0f, WayYaw, 0.0f));
		AddRing(SceneRoot, FString::Printf(TEXT("DtColVineB%d"), Quarter), LeafGreen, Column + FVector(0.0f, 0.0f, 250.0f), 71.0f, 8.0f)
			->SetRelativeRotation(FRotator(-9.0f, WayYaw + 70.0f, 0.0f));
		Block(SceneRoot, FString::Printf(TEXT("DtColStrand%d"), Quarter), LeafGreen, Column + Way * 66.0f + FVector(0.0f, 0.0f, 262.0f),
			FVector(10.0f, 20.0f, 166.0f), WayYaw, false);
		Flat(FString::Printf(TEXT("DtColCap%d"), Quarter), MossLook, Column + Way * 14.0f + FVector(0.0f, 0.0f, 384.0f), 150.0f, 110.0f, WayYaw + 20.0f, 2.0f);
		Leaves(SceneRoot, FString::Printf(TEXT("DtColTuft%d"), Quarter), LeafGreen, Column + Way * 72.0f + FVector(0.0f, 0.0f, 396.0f), FVector(64.0f, 64.0f, 34.0f));

		// ---- The gate (Portal<Quarter>: pillars 120 square at 290 either side of its middle, to 460; lintel 150 deep,
		// 760 wide, 460-550). Moss and a crest stone on the lintel's top; a vine down each pillar's outer side. Nothing
		// in the opening, on the rune strips or near the turning bands.
		const FVector Gate = GetPortalOffset(Quarter);
		const FVector Facing = GetPortalFacing(Quarter);
		const FVector GateAcross(-Facing.Y, Facing.X, 0.0f);
		const float GateYaw = WayYaw + 180.0f;
		Flat(FString::Printf(TEXT("DtGateMoss%d"), Quarter), MossLook, Gate + FVector(0.0f, 0.0f, 550.0f), 96.0f, 420.0f, GateYaw, 2.0f);
		// (No shadow, as the lintel itself casts none.)
		Block(SceneRoot, FString::Printf(TEXT("DtGateCrest%d"), Quarter), StoneMoss, Gate + FVector(0.0f, 0.0f, 568.0f), FVector(110.0f, 170.0f, 36.0f), GateYaw, true)
			->SetCastShadow(false);
		for (const float Sign : {-1.0f, 1.0f})
		{
			Block(SceneRoot, FString::Printf(TEXT("DtGateVine%d_%d"), Quarter, Sign > 0.0f ? 1 : 0), LeafGreen,
				Gate + GateAcross * Sign * 352.0f + Facing * 10.0f + FVector(0.0f, 0.0f, 340.0f), FVector(40.0f, 7.0f, 240.0f), GateYaw, false);
		}
	}
}

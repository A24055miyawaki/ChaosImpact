#include "ChaosImpactRoyaleField.h"

#include "ChaosImpact.h"
#include "ChaosImpactDuelStage.h"
#include "ChaosImpactStageBase.h"
#include "ChaosImpactWarpPad.h"
#include "Components/MeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** Each stage's ground round it: its floor, the painted lanes, the outer wall and four colours of cover. */
	struct FRoyalePalette
	{
		FLinearColor Floor, Lane, Wall, A, B, C, D;
	};

	const FRoyalePalette& PaletteFor(const int32 Stage)
	{
		static const FRoyalePalette Palettes[] = {
			// 1: the standard arena (night navy, red / blue / orange / violet).
			{{0.012f, 0.02f, 0.05f}, {0.03f, 0.06f, 0.12f}, {0.015f, 0.07f, 0.14f},
				{0.88f, 0.025f, 0.075f}, {0.0f, 0.42f, 0.85f}, {0.9f, 0.52f, 0.04f}, {0.32f, 0.12f, 0.7f}},
			// 2: the harbour (concrete, container colours).
			{{0.2f, 0.21f, 0.23f}, {0.32f, 0.33f, 0.35f}, {0.1f, 0.12f, 0.16f},
				{0.0f, 0.45f, 0.5f}, {0.85f, 0.32f, 0.04f}, {0.85f, 0.65f, 0.05f}, {0.6f, 0.05f, 0.35f}},
			// 3: the sky temple (pale stone, moss, lacquer red).
			{{0.42f, 0.38f, 0.3f}, {0.55f, 0.5f, 0.4f}, {0.3f, 0.27f, 0.22f},
				{0.6f, 0.5f, 0.34f}, {0.14f, 0.3f, 0.12f}, {0.6f, 0.08f, 0.05f}, {0.78f, 0.76f, 0.7f}},
			// 4: the neon city (near black, neon cover).
			{{0.015f, 0.015f, 0.03f}, {0.05f, 0.03f, 0.09f}, {0.03f, 0.03f, 0.06f},
				{0.0f, 0.6f, 0.75f}, {0.75f, 0.05f, 0.55f}, {0.08f, 0.08f, 0.14f}, {0.45f, 0.15f, 0.85f}},
			// 5: the snow field (snow, ice, wood, stone).
			{{0.72f, 0.78f, 0.86f}, {0.6f, 0.68f, 0.8f}, {0.4f, 0.48f, 0.6f},
				{0.35f, 0.58f, 0.85f}, {0.32f, 0.18f, 0.08f}, {0.36f, 0.37f, 0.42f}, {0.75f, 0.2f, 0.18f}},
			// 6: the foundry (dark steel, rust, hazard yellow).
			{{0.06f, 0.055f, 0.05f}, {0.12f, 0.1f, 0.08f}, {0.08f, 0.07f, 0.06f},
				{0.38f, 0.12f, 0.04f}, {0.2f, 0.21f, 0.23f}, {0.8f, 0.55f, 0.02f}, {0.55f, 0.2f, 0.08f}},
			// 7: the castle under cherry blossom (paving, plaster, vermilion, dark timber).
			{{0.42f, 0.4f, 0.38f}, {0.55f, 0.52f, 0.48f}, {0.2f, 0.13f, 0.08f},
				{0.85f, 0.84f, 0.8f}, {0.6f, 0.07f, 0.04f}, {0.4f, 0.38f, 0.35f}, {0.2f, 0.13f, 0.08f}},
			// 8: the lagoon (sand, pale boards, bright paint).
			{{0.82f, 0.72f, 0.52f}, {0.7f, 0.6f, 0.42f}, {0.5f, 0.36f, 0.22f},
				{0.05f, 0.6f, 0.75f}, {0.95f, 0.72f, 0.08f}, {0.78f, 0.62f, 0.42f}, {0.95f, 0.3f, 0.25f}},
			// 9: ホワイトボールハウス (marble, dark marble, wood, velvet red).
			{{0.8f, 0.8f, 0.78f}, {0.3f, 0.3f, 0.32f}, {0.86f, 0.86f, 0.84f},
				{0.9f, 0.9f, 0.88f}, {0.3f, 0.16f, 0.08f}, {0.09f, 0.085f, 0.1f}, {0.6f, 0.05f, 0.06f}},
		};
		return Palettes[FMath::Clamp(Stage, 0, static_cast<int32>(UE_ARRAY_COUNT(Palettes)) - 1)];
	}

	/** The parts each stage builds at its edge (walls, fences, rails, the things hung on them): put away to open it. */
	TArray<FString> EdgePrefixesFor(const int32 Stage)
	{
		switch (Stage)
		{
		case 0: return {TEXT("NorthWall"), TEXT("SouthWall"), TEXT("EastWall"), TEXT("WestWall")};
		case 1: return {TEXT("SideWall"), TEXT("BevelWall"), TEXT("WallLamp"), TEXT("WallBillboard"), TEXT("WallGraffiti")};
		case 2: return {TEXT("FenceSide"), TEXT("FenceCorner")};
		case 3: return {TEXT("OuterWall"), TEXT("BevelWall"), TEXT("Gantry"), TEXT("WallBillboard"), TEXT("BevelBillboard"), TEXT("WallGraffiti")};
		case 4: return {TEXT("OuterWall"), TEXT("BevelWall")};
		default: return {TEXT("Fence"), TEXT("Rail")};
		}
	}

	void Tint(UStaticMeshComponent* Block, const FLinearColor& Color)
	{
		UMaterialInstanceDynamic* Look = Block ? Block->CreateDynamicMaterialInstance(0) : nullptr;
		if (Look)
		{
			Look->SetVectorParameterValue(TEXT("Base Color"), Color);
			Look->SetVectorParameterValue(TEXT("BaseColor"), Color);
			Look->SetVectorParameterValue(TEXT("Color"), Color);
		}
	}

	FVector Turn(const FVector& East, const int32 Quarter)
	{
		return East.RotateAngleAxis(90.0f * Quarter, FVector::UpVector);
	}

}

AChaosImpactRoyaleField::AChaosImpactRoyaleField()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.1f;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Flat(TEXT("/Game/LevelPrototyping/Materials/M_FlatCol.M_FlatCol"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> WallFade(TEXT("/Game/ChaosImpact/Versus/M_CI_WallFade.M_CI_WallFade"));
	CubeMesh = Cube.Succeeded() ? Cube.Object : nullptr;
	CylinderMesh = Cylinder.Succeeded() ? Cylinder.Object : nullptr;
	FlatMaterial = Flat.Succeeded() ? Flat.Object : nullptr;
	WallFadeMaterial = WallFade.Succeeded() ? WallFade.Object : nullptr;
}

void AChaosImpactRoyaleField::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AChaosImpactRoyaleField, StageIndex);
	DOREPLIFETIME(AChaosImpactRoyaleField, InnerHalf);
}

void AChaosImpactRoyaleField::Setup(const int32 InStageIndex, const float InInnerHalf)
{
	StageIndex = InStageIndex;
	InnerHalf = InInnerHalf;
}

AChaosImpactRoyaleField* AChaosImpactRoyaleField::Get(const UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<AChaosImpactRoyaleField> It(const_cast<UWorld*>(World)); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed())
		{
			return *It;
		}
	}
	return nullptr;
}

void AChaosImpactRoyaleField::BeginPlay()
{
	Super::BeginPlay();
	Build();
}

void AChaosImpactRoyaleField::OnRep_Layout()
{
	Build();
}

void AChaosImpactRoyaleField::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	RestoreStage();
	for (const TWeakObjectPtr<AActor>& Pad : WarpPads)
	{
		if (Pad.IsValid())
		{
			Pad->Destroy();
		}
	}
	WarpPads.Reset();
	Super::EndPlay(EndPlayReason);
}

void AChaosImpactRoyaleField::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// The stage replicates on its own: open it once it is here (and built).
	if (bBuilt && !bOpened && OpenStage())
	{
		SetActorTickEnabled(false);
	}
}

UStaticMeshComponent* AChaosImpactRoyaleField::AddBlock(const FString& Name, const FVector& Location, const FVector& Size, const float Yaw,
	const FLook& Look, const bool bCollision)
{
	return AddPiece(Name, Location, Size, FRotator(0.0f, Yaw, 0.0f), Look, bCollision);
}

UStaticMeshComponent* AChaosImpactRoyaleField::AddPiece(const FString& Name, const FVector& Location, const FVector& Size, const FRotator& Rotation,
	const FLook& Look, const bool bCollision)
{
	UStaticMeshComponent* Block = NewObject<UStaticMeshComponent>(this, FName(*Name));
	Block->SetMobility(EComponentMobility::Movable);
	// (2026-11-24, the user: online the players stood in different places on each screen.) Someone standing on this piece is
	// sent as "where on it": every machine builds the same pieces by the same names, so each can be found by its name on
	// the other side. Without this the piece could not be named across, and a guest's place on it was read as a place in
	// the world (off by as far as the piece is from the middle).
	Block->SetNetAddressable();
	UStaticMesh* Mesh = Look.Mesh ? Look.Mesh : CubeMesh.Get();
	Block->SetStaticMesh(Mesh);
	Block->SetupAttachment(Root);
	// (2026-11-24) Fitted to the box asked for from the mesh's own bounds: a stage's meshes are not all 100 wide round
	// their middle (its cylinder stands on its pivot, so the crane legs floated half their height).
	FVector Scale = Size / 100.0f;
	FVector Offset = FVector::ZeroVector;
	if (Mesh)
	{
		const FBox Bounds = Mesh->GetBoundingBox();
		const FVector MeshSize = Bounds.GetSize();
		Scale = FVector(MeshSize.X > 1.0 ? Size.X / MeshSize.X : Size.X / 100.0, MeshSize.Y > 1.0 ? Size.Y / MeshSize.Y : Size.Y / 100.0,
			MeshSize.Z > 1.0 ? Size.Z / MeshSize.Z : Size.Z / 100.0);
		Offset = Rotation.RotateVector(-Bounds.GetCenter() * Scale);
	}
	Block->SetRelativeLocation(Location + Offset);
	Block->SetRelativeRotation(Rotation);
	Block->SetRelativeScale3D(Scale);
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
	if (!Look.Materials.IsEmpty())
	{
		// The stage's own materials (drawn from world position, so any size of block gets the same texture as on the stage).
		for (int32 Slot = 0; Slot < Look.Materials.Num(); ++Slot)
		{
			Block->SetMaterial(Slot, Look.Materials[Slot]);
		}
		Block->RegisterComponent();
	}
	else
	{
		if (FlatMaterial)
		{
			Block->SetMaterial(0, FlatMaterial);
		}
		Block->RegisterComponent();
		Tint(Block, Look.Color);
	}
	Blocks.Add(Block);
	return Block;
}

void AChaosImpactRoyaleField::AddQuartered(const FString& Name, const FVector& Location, const FVector& Size, const float Yaw,
	const FLook& Look, const bool bCollision)
{
	for (int32 Quarter = 0; Quarter < 4; ++Quarter)
	{
		AddBlock(FString::Printf(TEXT("%s_Q%d"), *Name, Quarter), Turn(Location, Quarter), Size, Yaw + 90.0f * Quarter, Look, bCollision);
	}
}

TArray<FVector> AChaosImpactRoyaleField::Quartered(const TArray<FVector>& East)
{
	TArray<FVector> All;
	for (int32 Quarter = 0; Quarter < 4; ++Quarter)
	{
		for (const FVector& Point : East)
		{
			All.Add(Turn(Point, Quarter));
		}
	}
	return All;
}

void AChaosImpactRoyaleField::AddTree(const FString& Name, const FVector& Foot, const float Scale)
{
	AddPiece(Name + TEXT("_Trunk"), Foot + FVector(0.0f, 0.0f, 90.0f * Scale), FVector(60.0f, 60.0f, 180.0f) * Scale, FRotator::ZeroRotator, TrunkLook);
	const float Tiers[3][3] = {{280.0f, 170.0f, 150.0f}, {210.0f, 150.0f, 250.0f}, {140.0f, 130.0f, 340.0f}};
	for (int32 Tier = 0; Tier < 3; ++Tier)
	{
		UStaticMeshComponent* Leaves = AddPiece(FString::Printf(TEXT("%s_Tier%d"), *Name, Tier), Foot + FVector(0.0f, 0.0f, Tiers[Tier][2] * Scale),
			FVector(Tiers[Tier][0], Tiers[Tier][0], Tiers[Tier][1]) * Scale, FRotator::ZeroRotator, FoliageLook, false);
		if (Leaves)
		{
			Leaves->SetCastShadow(true);
		}
	}
}

void AChaosImpactRoyaleField::Build()
{
	// Everything is built once the stage is here (the ground wears its looks): see OpenStage.
	if (bBuilt || InnerHalf <= 0.0f || !CubeMesh)
	{
		return;
	}
	bBuilt = true;
	OpenStage();
}

void AChaosImpactRoyaleField::TakeLooks(AChaosImpactStageBase* From, UPrimitiveComponent* FloorPart, UPrimitiveComponent* AltFloorPart)
{
	const FRoyalePalette& P = PaletteFor(StageIndex);
	const auto Flat = [this](const FLinearColor& Color)
	{
		FLook Look;
		Look.Mesh = CubeMesh;
		Look.Color = Color;
		return Look;
	};
	const auto LookOf = [](const UStaticMeshComponent* Part)
	{
		FLook Look;
		Look.Mesh = Part->GetStaticMesh();
		for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
		{
			Look.Materials.Add(Part->GetMaterial(Slot));
		}
		const FString MeshName = Look.Mesh ? Look.Mesh->GetName() : FString();
		Look.bCylinder = MeshName.Contains(TEXT("Cylinder"));
		return Look;
	};
	const auto IsBasic = [](const UStaticMesh* Mesh)
	{
		const FString MeshName = Mesh ? Mesh->GetName() : FString();
		return MeshName == TEXT("Cube") || MeshName == TEXT("SM_ChamferCube") || MeshName == TEXT("SM_Cube") || MeshName == TEXT("SM_Cylinder")
			|| MeshName == TEXT("Cylinder");
	};
	FloorLook = Flat(P.Floor);
	WallLook = Flat(P.Wall);
	DeckLook = Flat(P.C);
	PillarLook = Flat(P.C);
	CoverLooks = {Flat(P.A), Flat(P.B), Flat(P.C), Flat(P.D)};
	if (const UStaticMeshComponent* Floor = Cast<UStaticMeshComponent>(FloorPart); Floor && Floor->GetNumMaterials() > 0)
	{
		FloorLook = LookOf(Floor);
		FloorLook.Mesh = CubeMesh;
		FloorLook.Materials.SetNum(1);
	}
	bHasAltFloor = false;
	if (const UStaticMeshComponent* Alt = Cast<UStaticMeshComponent>(AltFloorPart); Alt && Alt->GetNumMaterials() > 0)
	{
		AltFloorLook = LookOf(Alt);
		AltFloorLook.Materials.SetNum(1);
		bHasAltFloor = true;
	}
	if (!From)
	{
		return;
	}
	// Its trees (anywhere, out in its scenery too): bark for the trunk, the needles for the foliage.
	bHasTrees = false;
	{
		TArray<UStaticMeshComponent*> All;
		From->GetComponents(All);
		bool bTrunk = false, bLeaves = false;
		for (const UStaticMeshComponent* Part : All)
		{
			const UMaterialInterface* Material = Part && Part->GetStaticMesh() && Part->GetNumMaterials() > 0 ? Part->GetMaterial(0) : nullptr;
			const FString MaterialName = Material ? Material->GetName() : FString();
			const FString PartName = Part ? Part->GetName() : FString();
			if (!bTrunk && (MaterialName.Contains(TEXT("Bark")) || PartName.Contains(TEXT("Trunk"))))
			{
				TrunkLook = LookOf(Part);
				bTrunk = true;
			}
			else if (!bLeaves && (MaterialName.Contains(TEXT("Pine")) || MaterialName.Contains(TEXT("Leaf")) || MaterialName.Contains(TEXT("Foliage"))
				|| PartName.Contains(TEXT("PineCone"))))
			{
				FoliageLook = LookOf(Part);
				bLeaves = true;
			}
		}
		bHasTrees = bTrunk && bLeaves;
	}
	// The stage's own blocks: what stands on its floor and blocks the way (cover, platforms, pillars), counted by material.
	const float H = InnerHalf;
	const FTransform Frame = From->GetActorTransform();
	struct FCount
	{
		FLook Look;
		int32 Count = 0;
	};
	TMap<UMaterialInterface*, FCount> Covers, Decks, Pillars, Flats;
	const UStaticMeshComponent* TallestWall = nullptr;
	float WallHeight = 0.0f;
	const TArray<FString> Edge = EdgePrefixesFor(StageIndex);
	TArray<UStaticMeshComponent*> Parts;
	From->GetComponents(Parts);
	for (const UStaticMeshComponent* Part : Parts)
	{
		if (!Part || !Part->IsRegistered() || !Part->GetStaticMesh() || Part->GetNumMaterials() == 0 || !Part->GetMaterial(0))
		{
			continue;
		}
		const FBox World = Part->CalcBounds(Part->GetComponentTransform()).GetBox();
		const FVector Min = Frame.InverseTransformPositionNoScale(World.Min);
		const FVector Max = Frame.InverseTransformPositionNoScale(World.Max);
		const FVector Lo = Min.ComponentMin(Max), Hi = Min.ComponentMax(Max);
		const float Height = static_cast<float>(Hi.Z - FMath::Max(Lo.Z, 0.0));
		const float Across = static_cast<float>(FMath::Max(Hi.X - Lo.X, Hi.Y - Lo.Y));
		const FString PartName = Part->GetName();
		if (Edge.ContainsByPredicate([&PartName](const FString& Prefix) { return PartName.StartsWith(Prefix); }))
		{
			if (Part->IsVisible() && !Part->bHiddenInGame && IsBasic(Part->GetStaticMesh()) && Height > WallHeight)
			{
				WallHeight = Height;
				TallestWall = Part;
			}
			continue;
		}
		const float FlatInner = H - 50.0f;
		if (Part->IsVisible() && !Part->bHiddenInGame && IsBasic(Part->GetStaticMesh()) && Hi.Z > 0.2f && Hi.Z < 40.0f && Lo.Z > -30.0f && Across > 400.0f
			&& Lo.X > -FlatInner && Hi.X < FlatInner && Lo.Y > -FlatInner && Hi.Y < FlatInner)
		{
			FCount& Entry = Flats.FindOrAdd(Part->GetMaterial(0));
			Entry.Look = LookOf(Part);
			++Entry.Count;
			continue;
		}
		const bool bBlocks = Part->IsVisible() && Part->GetCollisionEnabled() != ECollisionEnabled::NoCollision
			&& Part->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block;
		const float Inner = H - 50.0f;
		const bool bInside = Lo.X > -Inner && Hi.X < Inner && Lo.Y > -Inner && Hi.Y < Inner;
		if (!bBlocks || !bInside || !IsBasic(Part->GetStaticMesh()) || Lo.Z < -60.0f || Lo.Z > 90.0f || Height < 40.0f || Height > 600.0f
			|| Across > 2200.0f)
		{
			continue;
		}
		const FLook Look = LookOf(Part);
		TMap<UMaterialInterface*, FCount>& Into = Look.bCylinder ? Pillars : Height < 160.0f && Across > 500.0f ? Decks : Covers;
		FCount& Entry = Into.FindOrAdd(Part->GetMaterial(0));
		Entry.Look = Look;
		++Entry.Count;
	}
	const auto Ranked = [](const TMap<UMaterialInterface*, FCount>& Map)
	{
		TArray<FCount> List;
		Map.GenerateValueArray(List);
		List.StableSort([](const FCount& A, const FCount& B) { return A.Count > B.Count; });
		return List;
	};
	if (const TArray<FCount> CoverList = Ranked(Covers); !CoverList.IsEmpty())
	{
		CoverLooks.Reset();
		for (int32 Index = 0; Index < CoverList.Num() && CoverLooks.Num() < 4; ++Index)
		{
			CoverLooks.Add(CoverList[Index].Look);
		}
	}
	const TArray<FCount> DeckList = Ranked(Decks);
	DeckLook = DeckList.IsEmpty() ? CoverLooks[0] : DeckList[0].Look;
	const TArray<FCount> PillarList = Ranked(Pillars);
	PillarLook = PillarList.IsEmpty() ? CoverLooks[FMath::Min(1, CoverLooks.Num() - 1)] : PillarList[0].Look;
	const TArray<FCount> FlatList = Ranked(Flats);
	bHasFlatLook = !FlatList.IsEmpty();
	if (bHasFlatLook)
	{
		FlatLook = FlatList[0].Look;
	}
	if (TallestWall)
	{
		WallLook = LookOf(TallestWall);
		WallLook.Mesh = CubeMesh;
		WallLook.Materials.SetNum(1);
	}
	const auto NameOf = [](const FLook& Look)
	{
		return Look.Materials.IsEmpty() ? FString(TEXT("flat")) : GetNameSafe(Look.Materials[0]) + TEXT("/") + GetNameSafe(Look.Mesh);
	};
	UE_LOG(LogChaosImpact, Log, TEXT("Royale field: the stage's looks: floor %s (second %s), wall %s, deck %s, pillar %s, trees %s, cover %d kinds (first %s)"),
		*NameOf(FloorLook), bHasAltFloor ? *NameOf(AltFloorLook) : TEXT("-"), *NameOf(WallLook), *NameOf(DeckLook), *NameOf(PillarLook),
		bHasTrees ? *NameOf(FoliageLook) : TEXT("-"), CoverLooks.Num(), *NameOf(CoverLooks[0]));
}

// ---- Each stage's own outline and layout (2026-11-23: the user wants every stage's field its own shape).

AChaosImpactRoyaleField::EOutline AChaosImpactRoyaleField::GetOutline(const int32 Stage)
{
	switch (Stage)
	{
	case 1: return EOutline::Bevel;
	case 2: return EOutline::Round;
	case 3: return EOutline::Bevel;
	case 4: return EOutline::Round;
	case 5: return EOutline::Notch;
	case 6: return EOutline::Bevel;
	case 7: return EOutline::Round;
	default: return EOutline::Square;
	}
}

float AChaosImpactRoyaleField::GetCornerSize(const int32 Stage)
{
	switch (Stage)
	{
	case 1: return 2600.0f;
	case 2: return 3000.0f;
	case 3: return 1800.0f;
	case 4: return 2200.0f;
	case 5: return 1600.0f;
	case 6: return 2000.0f;
	case 7: return 2800.0f;
	default: return 0.0f;
	}
}

float AChaosImpactRoyaleField::GetHalfExtentFor(const int32 Stage)
{
	// The area of six standard stages (each 6000 square), whatever comes off the corners.
	constexpr double Area = 6.0 * 6000.0 * 6000.0;
	const double C = GetCornerSize(Stage);
	double Removed = 0.0;
	switch (GetOutline(Stage))
	{
	case EOutline::Bevel: Removed = 2.0 * C * C; break;
	case EOutline::Round: Removed = 4.0 * C * C * (1.0 - UE_DOUBLE_PI / 4.0); break;
	case EOutline::Notch: Removed = 4.0 * C * C; break;
	default: break;
	}
	return static_cast<float>(FMath::Sqrt((Area + Removed) / 4.0));
}

void AChaosImpactRoyaleField::AddWall(const FString& Name, const FVector2D& From, const FVector2D& To)
{
	const FVector2D Along = To - From;
	const float Length = static_cast<float>(Along.Size());
	if (Length < 1.0f)
	{
		return;
	}
	// (Corners go round anticlockwise: outward is to the right of the way along.)
	const FVector2D Out = FVector2D(Along.Y, -Along.X).GetSafeNormal();
	const FVector2D Middle = (From + To) * 0.5 + Out * 15.0;
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Along.Y), static_cast<float>(Along.X)));
	const UMaterialInterface* First = WallLook.Materials.IsEmpty() ? nullptr : WallLook.Materials[0];
	const UMaterialInstanceDynamic* Instance = Cast<UMaterialInstanceDynamic>(First);
	const UMaterialInterface* Source = Instance ? Instance->Parent.Get() : First;
	const bool bFades = Source && Source->GetName().Contains(TEXT("WallFade"));
	UStaticMeshComponent* Wall = AddPiece(Name, FVector(Middle.X, Middle.Y, 160.0f), FVector(Length + 40.0f, 30.0f, 320.0f), FRotator(0.0f, Yaw, 0.0f), WallLook);
	// The see-through wall look of the stages' own walls: it fades where it comes between the camera and the play.
	if (Wall && !bFades && WallFadeMaterial)
	{
		Wall->SetMaterial(0, WallFadeMaterial);
		Tint(Wall, WallLook.Color);
	}
	if (Wall)
	{
		const FVector World = GetActorTransform().TransformVectorNoScale(FVector(Out.X, Out.Y, 0.0));
		Wall->SetCustomPrimitiveDataFloat(0, static_cast<float>(World.X));
		Wall->SetCustomPrimitiveDataFloat(1, static_cast<float>(World.Y));
	}
}

void AChaosImpactRoyaleField::BuildOutline()
{
	const float F = GetHalfExtent();
	const float C = GetCornerSize(StageIndex);
	// One quarter, from straight east round to straight north; turned for the other three.
	TArray<FVector2D> Quarter;
	Quarter.Add(FVector2D(F, 0.0));
	switch (GetOutline(StageIndex))
	{
	case EOutline::Bevel:
		Quarter.Append({FVector2D(F, F - C), FVector2D(F - C, F)});
		break;
	case EOutline::Round:
		for (int32 Step = 0; Step <= 4; ++Step)
		{
			const float Angle = FMath::DegreesToRadians(22.5f * Step);
			Quarter.Add(FVector2D(F - C + C * FMath::Cos(Angle), F - C + C * FMath::Sin(Angle)));
		}
		break;
	case EOutline::Notch:
		// (The notch itself: a block of the stage's own, out of play.)
		Quarter.Append({FVector2D(F, F - C), FVector2D(F - C, F - C), FVector2D(F - C, F)});
		AddQuartered(TEXT("RoyaleNotch"), FVector(F - C * 0.5f, F - C * 0.5f, 129.0f), FVector(C, C, 302.0f), 0.0f, Cover(0));
		break;
	default:
		Quarter.Add(FVector2D(F, F));
		break;
	}
	Quarter.Add(FVector2D(0.0, F));
	for (int32 Turned = 0; Turned < 4; ++Turned)
	{
		for (int32 Index = 0; Index + 1 < Quarter.Num(); ++Index)
		{
			const FVector From = Turn(FVector(Quarter[Index].X, Quarter[Index].Y, 0.0f), Turned);
			const FVector To = Turn(FVector(Quarter[Index + 1].X, Quarter[Index + 1].Y, 0.0f), Turned);
			AddWall(FString::Printf(TEXT("RoyaleWall%d_%d"), Turned, Index), FVector2D(From.X, From.Y), FVector2D(To.X, To.Y));
		}
	}
}

void AChaosImpactRoyaleField::BuildLayout()
{
	BallPads.Reset();
	BuildOutline();
	switch (StageIndex)
	{
	case 1: LayoutHarbour(); break;
	case 2: LayoutRuins(); break;
	case 3: LayoutCity(); break;
	case 4: LayoutSnowfield(); break;
	case 5: LayoutFoundry(); break;
	case 6: LayoutCastle(); break;
	case 7: LayoutBeach(); break;
	case 8: LayoutHall(); break;
	default: LayoutArena(); break;
	}
}

// (Each layout: the east quarter, between the diagonals, turned into the other three. The start points stand on a circle
// F - 950 from the middle at 0 and +-30 degrees: everything keeps clear of them.)

void AChaosImpactRoyaleField::LayoutArena()
{
	// ステージ1: the standard arena's way: an outpost in the middle of each side, L shelters, bank walls, pillars.
	const float F = GetHalfExtent();
	const float H = InnerHalf;
	const float Xa = H + 650.0f;
	const float Xb = (H + F) * 0.5f;
	const float Xc = F - 900.0f;
	AddQuartered(TEXT("RoyaleDeck"), FVector(Xb, 0.0f, 30.0f), FVector(1100.0f, 1100.0f, 60.0f), 0.0f, DeckLook);
	AddQuartered(TEXT("RoyaleDeckStepIn"), FVector(Xb - 700.0f, 0.0f, 15.0f), FVector(300.0f, 600.0f, 30.0f), 0.0f, DeckLook);
	AddQuartered(TEXT("RoyaleDeckStepOut"), FVector(Xb + 700.0f, 0.0f, 15.0f), FVector(300.0f, 600.0f, 30.0f), 0.0f, DeckLook);
	for (const float Side : {-1.0f, 1.0f})
	{
		const TCHAR* S = Side > 0.0f ? TEXT("L") : TEXT("R");
		AddQuartered(FString::Printf(TEXT("RoyaleDeckPillar%s"), S), FVector(Xb, Side * 380.0f, 180.0f), FVector(160.0f, 160.0f, 240.0f), 0.0f, PillarLook);
		AddQuartered(FString::Printf(TEXT("RoyaleLowIn%s"), S), FVector(Xa, Side * 1000.0f, 47.5f), FVector(80.0f, 450.0f, 95.0f), 0.0f, Cover(3));
		AddQuartered(FString::Printf(TEXT("RoyaleShelterA%s"), S), FVector(Xb + 50.0f, Side * 2200.0f, 110.0f), FVector(700.0f, 60.0f, 220.0f), 0.0f,
			Cover(Side > 0.0f ? 0 : 1));
		AddQuartered(FString::Printf(TEXT("RoyaleShelterB%s"), S), FVector(Xb + 400.0f, Side * 1850.0f, 110.0f), FVector(60.0f, 700.0f, 220.0f), 0.0f,
			Cover(Side > 0.0f ? 0 : 1));
		AddQuartered(FString::Printf(TEXT("RoyaleBank%s"), S), FVector(Xa + 500.0f, Side * 2500.0f, 90.0f), FVector(700.0f, 50.0f, 180.0f),
			Side * 40.0f, Cover(Side > 0.0f ? 1 : 0));
		AddQuartered(FString::Printf(TEXT("RoyalePillar%s"), S), FVector(Xc + 100.0f, Side * 1500.0f, 150.0f), FVector(240.0f, 240.0f, 300.0f), 0.0f,
			PillarLook);
		AddQuartered(FString::Printf(TEXT("RoyaleCrate%s"), S), FVector(Xc - 200.0f, Side * 4300.0f, 130.0f), FVector(640.0f, 260.0f, 260.0f), 0.0f,
			Cover(Side > 0.0f ? 2 : 0));
		AddQuartered(FString::Printf(TEXT("RoyaleCrateTop%s"), S), FVector(Xc - 260.0f, Side * 4300.0f, 370.0f), FVector(480.0f, 240.0f, 220.0f), 0.0f,
			Cover(Side > 0.0f ? 1 : 2));
		AddQuartered(FString::Printf(TEXT("RoyaleLowOut%s"), S), FVector(Xb - 300.0f, Side * 3500.0f, 47.5f), FVector(420.0f, 80.0f, 95.0f), 0.0f, Cover(3));
		AddQuartered(FString::Printf(TEXT("RoyaleLowEdge%s"), S), FVector(Xc - 350.0f, Side * 850.0f, 47.5f), FVector(80.0f, 380.0f, 95.0f), 0.0f, Cover(2));
	}
	AddQuartered(TEXT("RoyaleCornerX"), FVector(F - 1300.0f, F - 750.0f, 110.0f), FVector(1100.0f, 60.0f, 220.0f), 0.0f, Cover(1));
	AddQuartered(TEXT("RoyaleCornerY"), FVector(F - 750.0f, F - 1300.0f, 110.0f), FVector(60.0f, 1100.0f, 220.0f), 0.0f, Cover(0));
	AddQuartered(TEXT("RoyaleCornerLow"), FVector(F - 1800.0f, F - 1800.0f, 47.5f), FVector(450.0f, 80.0f, 95.0f), -45.0f, Cover(3));
	BallPads = Quartered({FVector(Xb, 0.0f, 60.0f), FVector(Xa + 250.0f, 1800.0f, 0.0f), FVector(Xa + 250.0f, -1800.0f, 0.0f),
		FVector(Xc + 150.0f, 2600.0f, 0.0f), FVector(Xc + 150.0f, -2600.0f, 0.0f), FVector(F - 1250.0f, F - 1250.0f, 0.0f)});
}

void AChaosImpactRoyaleField::LayoutHarbour()
{
	// ステージ2 (the harbour): a container yard: an inner row of containers along the stage (gaps to run through), an outer
	// row turned the other way, stacked ones, crane legs, and a quay deck in each cut corner.
	const float H = InnerHalf;
	const float X1 = H + 700.0f;
	const float X2 = H + 2000.0f;
	int32 Paint = 0;
	for (const float Side : {-1.0f, 1.0f})
	{
		const TCHAR* S = Side > 0.0f ? TEXT("L") : TEXT("R");
		AddQuartered(FString::Printf(TEXT("RoyaleBoxNear%s"), S), FVector(X1, Side * 700.0f, 130.0f), FVector(240.0f, 600.0f, 260.0f), 0.0f, Cover(Paint++));
		AddQuartered(FString::Printf(TEXT("RoyaleBoxMid%s"), S), FVector(X1, Side * 2300.0f, 130.0f), FVector(240.0f, 600.0f, 260.0f), 0.0f, Cover(Paint++));
		AddQuartered(FString::Printf(TEXT("RoyaleBoxMidTop%s"), S), FVector(X1, Side * 2280.0f, 370.0f), FVector(230.0f, 560.0f, 220.0f), 0.0f, Cover(Paint++));
		AddQuartered(FString::Printf(TEXT("RoyaleBoxFar%s"), S), FVector(X2, Side * 1500.0f, 130.0f), FVector(600.0f, 240.0f, 260.0f), 0.0f, Cover(Paint++));
		AddQuartered(FString::Printf(TEXT("RoyaleBoxEdge%s"), S), FVector(X2, Side * 4300.0f, 130.0f), FVector(600.0f, 240.0f, 260.0f), 0.0f, Cover(Paint++));
		AddQuartered(FString::Printf(TEXT("RoyaleBoxEdgeTop%s"), S), FVector(X2 + 30.0f, Side * 4300.0f, 370.0f), FVector(560.0f, 230.0f, 220.0f), 0.0f,
			Cover(Paint++));
		// The crane's legs.
		AddQuartered(FString::Printf(TEXT("RoyaleCraneLegA%s"), S), FVector(H + 1300.0f, Side * 3000.0f, 190.0f), FVector(160.0f, 160.0f, 380.0f), 0.0f, PillarLook);
		AddQuartered(FString::Printf(TEXT("RoyaleCraneLegB%s"), S), FVector(H + 2300.0f, Side * 3000.0f, 190.0f), FVector(160.0f, 160.0f, 380.0f), 0.0f, PillarLook);
		// Crates by the way through the middle.
		AddQuartered(FString::Printf(TEXT("RoyaleCrate%s"), S), FVector(H + 1300.0f, Side * 350.0f, 47.5f), FVector(160.0f, 260.0f, 95.0f), 0.0f, Cover(3));
	}
	// The quay in the cut corner (a low deck, on at a step), with a crate on it.
	AddQuartered(TEXT("RoyaleQuay"), FVector(5300.0f, 5300.0f, 20.0f), FVector(1600.0f, 1600.0f, 40.0f), 45.0f, DeckLook);
	AddQuartered(TEXT("RoyaleQuayCrate"), FVector(5650.0f, 5650.0f, 87.5f), FVector(500.0f, 120.0f, 95.0f), 45.0f, Cover(1));
	BallPads = Quartered({FVector(H + 1300.0f, 0.0f, 0.0f), FVector(H + 1300.0f, 1500.0f, 0.0f), FVector(H + 1300.0f, -1500.0f, 0.0f),
		FVector(GetHalfExtent() - 700.0f, 1500.0f, 0.0f), FVector(GetHalfExtent() - 700.0f, -1500.0f, 0.0f), FVector(5200.0f, 5200.0f, 40.0f)});
}

void AChaosImpactRoyaleField::LayoutRuins()
{
	// ステージ3 (the sky temple): a ring of columns round the stage, broken wall arcs further out, low broken stones, and a
	// stepped terrace in each rounded corner.
	const float H = InnerHalf;
	const float Ring = H + 800.0f;
	const float Arc = H + 2000.0f;
	for (const float Angle : {-28.0f, -12.0f, 12.0f, 28.0f})
	{
		const FVector At = FVector(Ring, 0.0f, 150.0f).RotateAngleAxis(Angle, FVector::UpVector);
		AddQuartered(FString::Printf(TEXT("RoyaleColumn%.0f"), Angle + 100.0f), At, FVector(200.0f, 200.0f, 300.0f), 0.0f, PillarLook);
	}
	for (const float Angle : {-38.0f, -15.0f, 15.0f, 38.0f})
	{
		const FVector At = FVector(Arc, 0.0f, 100.0f).RotateAngleAxis(Angle, FVector::UpVector);
		AddQuartered(FString::Printf(TEXT("RoyaleArc%.0f"), Angle + 100.0f), At, FVector(900.0f, 70.0f, 200.0f), Angle + 90.0f, Cover(0));
	}
	for (const float Side : {-1.0f, 1.0f})
	{
		const TCHAR* S = Side > 0.0f ? TEXT("L") : TEXT("R");
		AddQuartered(FString::Printf(TEXT("RoyaleStone%s"), S), FVector(Arc + 600.0f, Side * 700.0f, 45.0f), FVector(300.0f, 80.0f, 90.0f), Side * 20.0f, Cover(1));
		AddQuartered(FString::Printf(TEXT("RoyaleStoneB%s"), S), FVector(Ring + 500.0f, Side * 2300.0f, 45.0f), FVector(80.0f, 340.0f, 90.0f), Side * 25.0f,
			Cover(1));
	}
	// The terrace: three tiers, each a step up.
	AddQuartered(TEXT("RoyaleTerrace1"), FVector(5000.0f, 5000.0f, 20.0f), FVector(1600.0f, 1600.0f, 40.0f), 45.0f, DeckLook);
	AddQuartered(TEXT("RoyaleTerrace2"), FVector(5000.0f, 5000.0f, 40.0f), FVector(1100.0f, 1100.0f, 80.0f), 45.0f, DeckLook);
	AddQuartered(TEXT("RoyaleTerrace3"), FVector(5000.0f, 5000.0f, 60.0f), FVector(600.0f, 600.0f, 120.0f), 45.0f, DeckLook);
	BallPads = Quartered({FVector(Ring + 600.0f, 0.0f, 0.0f), FVector(5500.0f, 2600.0f, 0.0f), FVector(5500.0f, -2600.0f, 0.0f),
		FVector(6800.0f, 1200.0f, 0.0f), FVector(6800.0f, -1200.0f, 0.0f), FVector(5000.0f, 5000.0f, 120.0f)});
}

void AChaosImpactRoyaleField::LayoutCity()
{
	// ステージ4 (the neon city): city blocks in a grid with streets between, an avenue straight out from the stage, low
	// planters, small plazas and a tower in each cut corner.
	const float H = InnerHalf;
	const float Near = H + 900.0f;
	const float Far = H + 2300.0f;
	int32 Paint = 0;
	for (const float Side : {-1.0f, 1.0f})
	{
		const TCHAR* S = Side > 0.0f ? TEXT("L") : TEXT("R");
		AddQuartered(FString::Printf(TEXT("RoyaleBlockN1%s"), S), FVector(Near, Side * 1000.0f, 130.0f), FVector(600.0f, 600.0f, 260.0f), 0.0f, Cover(Paint++));
		AddQuartered(FString::Printf(TEXT("RoyaleBlockN2%s"), S), FVector(Near, Side * 2400.0f, 130.0f), FVector(600.0f, 600.0f, 260.0f), 0.0f, Cover(Paint++));
		AddQuartered(FString::Printf(TEXT("RoyaleBlockF1%s"), S), FVector(Far, Side * 1000.0f, 130.0f), FVector(600.0f, 600.0f, 260.0f), 0.0f, Cover(Paint++));
		AddQuartered(FString::Printf(TEXT("RoyaleBlockF2%s"), S), FVector(Far, Side * 2400.0f, 130.0f), FVector(600.0f, 600.0f, 260.0f), 0.0f, Cover(Paint++));
		AddQuartered(FString::Printf(TEXT("RoyaleBlockF3%s"), S), FVector(Far, Side * 4100.0f, 130.0f), FVector(600.0f, 600.0f, 260.0f), 0.0f, Cover(Paint++));
		// Rooftops on some.
		AddQuartered(FString::Printf(TEXT("RoyaleRoofN2%s"), S), FVector(Near, Side * 2400.0f, 320.0f), FVector(380.0f, 380.0f, 120.0f), 0.0f, Cover(Paint++));
		AddQuartered(FString::Printf(TEXT("RoyaleRoofF1%s"), S), FVector(Far, Side * 1000.0f, 320.0f), FVector(380.0f, 380.0f, 120.0f), 0.0f, Cover(Paint++));
		// A small plaza between the blocks and planters along the avenue and further out.
		AddQuartered(FString::Printf(TEXT("RoyalePlaza%s"), S), FVector((Near + Far) * 0.5f, Side * 1700.0f, 15.0f), FVector(600.0f, 600.0f, 30.0f), 0.0f,
			bHasAltFloor ? AltFloorLook : bHasFlatLook ? FlatLook : DeckLook);
		AddQuartered(FString::Printf(TEXT("RoyalePlanter%s"), S), FVector(H + 1600.0f, Side * 300.0f, 47.5f), FVector(300.0f, 80.0f, 95.0f), 0.0f, Cover(3));
		AddQuartered(FString::Printf(TEXT("RoyalePlanterOut%s"), S), FVector(H + 3000.0f, Side * 900.0f, 47.5f), FVector(80.0f, 300.0f, 95.0f), 0.0f, Cover(3));
	}
	AddQuartered(TEXT("RoyaleTower"), FVector(5400.0f, 5400.0f, 150.0f), FVector(400.0f, 400.0f, 300.0f), 0.0f, PillarLook);
	AddQuartered(TEXT("RoyaleTowerLow"), FVector(4800.0f, 5100.0f, 47.5f), FVector(80.0f, 400.0f, 95.0f), 45.0f, Cover(2));
	BallPads = Quartered({FVector(H + 1600.0f, 0.0f, 0.0f), FVector((Near + Far) * 0.5f, 1700.0f, 30.0f), FVector((Near + Far) * 0.5f, -1700.0f, 30.0f),
		FVector(6600.0f, 1800.0f, 0.0f), FVector(6600.0f, -1800.0f, 0.0f), FVector(5800.0f, 4900.0f, 0.0f)});
}

void AChaosImpactRoyaleField::LayoutSnowfield()
{
	// ステージ5 (the snow field): frozen ponds, snow drifts at angles, pines and rocks scattered, a hut's walls in each
	// rounded corner.
	const float H = InnerHalf;
	for (const float Side : {-1.0f, 1.0f})
	{
		const TCHAR* S = Side > 0.0f ? TEXT("L") : TEXT("R");
		UStaticMeshComponent* Pond = nullptr;
		{
			FLook Ice = bHasAltFloor ? AltFloorLook : bHasFlatLook ? FlatLook : DeckLook;
			Ice.Mesh = CylinderMesh ? CylinderMesh.Get() : Ice.Mesh;
			for (int32 Quarter = 0; Quarter < 4; ++Quarter)
			{
				Pond = AddPiece(FString::Printf(TEXT("RoyalePond%s_Q%d"), S, Quarter), Turn(FVector(H + 1500.0f, Side * 1800.0f, 1.0f), Quarter),
					FVector(1500.0f, 1500.0f, 2.0f), FRotator(0.0f, 90.0f * Quarter, 0.0f), Ice, false);
			}
		}
		AddQuartered(FString::Printf(TEXT("RoyaleDrift%s"), S), FVector(H + 700.0f, Side * 600.0f, 45.0f), FVector(500.0f, 400.0f, 90.0f), Side * 15.0f, DeckLook);
		AddQuartered(FString::Printf(TEXT("RoyaleDriftOut%s"), S), FVector(H + 2600.0f, Side * 1400.0f, 45.0f), FVector(560.0f, 380.0f, 90.0f), Side * -20.0f,
			DeckLook);
		const FVector Pines[] = {FVector(4500.0f, Side * 3000.0f, 0.0f), FVector(5200.0f, Side * 2650.0f, 0.0f), FVector(6600.0f, Side * 2300.0f, 0.0f),
			FVector(6900.0f, Side * 900.0f, 0.0f)};
		for (int32 Pine = 0; Pine < UE_ARRAY_COUNT(Pines); ++Pine)
		{
			if (bHasTrees)
			{
				for (int32 Quarter = 0; Quarter < 4; ++Quarter)
				{
					AddTree(FString::Printf(TEXT("RoyalePine%d%s_Q%d"), Pine, S, Quarter), Turn(Pines[Pine], Quarter), Pine % 2 ? 1.15f : 0.9f);
				}
			}
			else
			{
				AddQuartered(FString::Printf(TEXT("RoyalePine%d%s"), Pine, S), Pines[Pine] + FVector(0.0f, 0.0f, 160.0f), FVector(120.0f, 120.0f, 320.0f), 0.0f,
					PillarLook);
			}
		}
		AddQuartered(FString::Printf(TEXT("RoyaleRockSmall%s"), S), FVector(5600.0f, Side * 320.0f, 60.0f), FVector(200.0f, 200.0f, 120.0f), Side * 30.0f, Cover(1));
		(void)Pond;
	}
	AddQuartered(TEXT("RoyaleRock"), FVector(5300.0f, 0.0f, 100.0f), FVector(300.0f, 300.0f, 200.0f), 30.0f, Cover(1));
	// The hut's two walls, open towards the middle.
	AddQuartered(TEXT("RoyaleHutA"), FVector(5900.0f, 5250.0f, 110.0f), FVector(60.0f, 900.0f, 220.0f), 0.0f, Cover(0));
	AddQuartered(TEXT("RoyaleHutB"), FVector(5250.0f, 5900.0f, 110.0f), FVector(900.0f, 60.0f, 220.0f), 0.0f, Cover(0));
	BallPads = Quartered({FVector(H + 1500.0f, 1800.0f, 2.0f), FVector(H + 1500.0f, -1800.0f, 2.0f), FVector(5300.0f, 800.0f, 0.0f),
		FVector(5300.0f, -800.0f, 0.0f), FVector(6800.0f, 1600.0f, 0.0f), FVector(5450.0f, 5450.0f, 0.0f)});
}

void AChaosImpactRoyaleField::LayoutFoundry()
{
	// ステージ6 (the foundry): a raised catwalk along each side with a ramp at each end, conveyor walls, crate stacks, smoke
	// stacks, and a works building filling each notched corner (BuildOutline).
	const float H = InnerHalf;
	constexpr float Rise = 120.0f;
	constexpr float RampRun = 700.0f;
	const float RampTilt = FMath::RadiansToDegrees(FMath::Atan2(Rise, RampRun));
	const float Walk = H + 1800.0f;
	AddQuartered(TEXT("RoyaleCatwalk"), FVector(Walk, 0.0f, Rise * 0.5f), FVector(600.0f, 2400.0f, Rise), 0.0f, DeckLook);
	for (const float Side : {-1.0f, 1.0f})
	{
		const TCHAR* S = Side > 0.0f ? TEXT("L") : TEXT("R");
		// The ramp: long along X, tipped down at its far end, then turned to run along Y away from the catwalk.
		for (int32 Quarter = 0; Quarter < 4; ++Quarter)
		{
			AddPiece(FString::Printf(TEXT("RoyaleRamp%s_Q%d"), S, Quarter), Turn(FVector(Walk, Side * (1200.0f + RampRun * 0.5f), Rise * 0.5f - 10.0f), Quarter),
				FVector(FMath::Sqrt(RampRun * RampRun + Rise * Rise), 600.0f, 20.0f), FRotator(-RampTilt, Side * 90.0f + 90.0f * Quarter, 0.0f), DeckLook);
		}
		AddQuartered(FString::Printf(TEXT("RoyaleConveyor%s"), S), FVector(H + 800.0f, Side * 2400.0f, 75.0f), FVector(1200.0f, 80.0f, 150.0f), 0.0f, Cover(0));
		AddQuartered(FString::Printf(TEXT("RoyaleConveyorOut%s"), S), FVector(6600.0f, Side * 1700.0f, 75.0f), FVector(80.0f, 1200.0f, 150.0f), 0.0f, Cover(0));
		AddQuartered(FString::Printf(TEXT("RoyaleStack%s"), S), FVector(5000.0f, Side * 3600.0f, 200.0f), FVector(360.0f, 360.0f, 400.0f), 0.0f, PillarLook);
		AddQuartered(FString::Printf(TEXT("RoyaleCrates%s"), S), FVector(H + 900.0f, Side * 900.0f, 100.0f), FVector(300.0f, 300.0f, 200.0f), 0.0f, Cover(1));
		AddQuartered(FString::Printf(TEXT("RoyaleCratesTop%s"), S), FVector(H + 900.0f, Side * 900.0f, 260.0f), FVector(200.0f, 200.0f, 120.0f), 15.0f, Cover(2));
	}
	// A low platform before each works building.
	AddQuartered(TEXT("RoyaleYard"), FVector(5300.0f, 5300.0f, 20.0f), FVector(900.0f, 900.0f, 40.0f), 0.0f, DeckLook);
	BallPads = Quartered({FVector(Walk, 0.0f, Rise), FVector(H + 900.0f, 0.0f, 0.0f), FVector(6000.0f, 2500.0f, 0.0f), FVector(6000.0f, -2500.0f, 0.0f),
		FVector(H + 800.0f, 3000.0f, 0.0f), FVector(5300.0f, 5300.0f, 40.0f)});
}

bool AChaosImpactRoyaleField::OpenStage()
{
	if (bOpened || !bBuilt || !GetWorld())
	{
		return bOpened;
	}
	AChaosImpactStageBase* Found = nullptr;
	for (TActorIterator<AChaosImpactStageBase> It(GetWorld()); It; ++It)
	{
		if (!It->IsA<AChaosImpactDuelStage>() && FVector::Dist2D(It->GetActorLocation(), GetActorLocation()) < 300.0f && It->HasActorBegunPlay())
		{
			Found = *It;
			break;
		}
	}
	if (!Found)
	{
		return false;
	}
	bOpened = true;
	Stage = Found;
	const float H = InnerHalf;
	const FTransform StageFrame = Found->GetActorTransform();
	const TArray<FString> Prefixes = EdgePrefixesFor(StageIndex);
	// Put away the stage's walls and whatever stood outside them (its scenery), but not what lies below the floor (the sea,
	// the clouds, the magma: under the new ground now) or high in the sky.
	TArray<UMeshComponent*> Parts;
	Found->GetComponents(Parts);
	// (Parts hung on a moving group of the stage's own (a turning ring, a bobbing islet) are judged as the whole group: where
	// one stone happens to be this moment is not where it will be.)
	const USceneComponent* StageRoot = Found->GetRootComponent();
	const auto LocalBox = [&StageFrame](const UPrimitiveComponent* Part)
	{
		const FBox World = Part->CalcBounds(Part->GetComponentTransform()).GetBox();
		const FVector Min = StageFrame.InverseTransformPositionNoScale(World.Min);
		const FVector Max = StageFrame.InverseTransformPositionNoScale(World.Max);
		return FBox(Min.ComponentMin(Max), Min.ComponentMax(Max));
	};
	TMap<const USceneComponent*, FBox> Groups;
	for (const UMeshComponent* Part : Parts)
	{
		const USceneComponent* Parent = Part ? Part->GetAttachParent() : nullptr;
		if (Parent && Parent != StageRoot && Part->IsRegistered())
		{
			FBox& Group = Groups.FindOrAdd(Parent, FBox(ForceInit));
			Group += LocalBox(Part);
			// (A turning group sweeps round its own middle: as far as its farthest part reaches, every way.)
			const FVector Pivot = StageFrame.InverseTransformPositionNoScale(Parent->GetComponentLocation());
			const FBox Own = LocalBox(Part);
			const float Reach = static_cast<float>(FMath::Max((Own.Min - Pivot).GetAbsMax(), (Own.Max - Pivot).GetAbsMax()));
			Group += FBox(Pivot - FVector(0.0f, 0.0f, Reach), Pivot + FVector(0.0f, 0.0f, Reach));
		}
	}
	for (UMeshComponent* Part : Parts)
	{
		if (!Part || !Part->IsRegistered())
		{
			continue;
		}
		const FString PartName = Part->GetName();
		bool bAway = Prefixes.ContainsByPredicate([&PartName](const FString& Prefix) { return PartName.StartsWith(Prefix); });
		if (!bAway)
		{
			const FBox* Group = Part->GetAttachParent() ? Groups.Find(Part->GetAttachParent()) : nullptr;
			const FBox Box = Group ? *Group : LocalBox(Part);
			const FVector Lo = Box.Min, Hi = Box.Max;
			const bool bBelow = Hi.Z < -30.0f;
			const bool bSky = Lo.Z > 1800.0f;
			const bool bBeyond = Hi.X > H + 80.0f || Lo.X < -H - 80.0f || Hi.Y > H + 80.0f || Lo.Y < -H - 80.0f;
			// (Wholly past the field's walls: it stays, a backdrop beyond them, as it was beyond the stage's.)
			const float Far = GetHalfExtent() + 400.0f;
			const bool bPastField = Lo.X > Far || Hi.X < -Far || Lo.Y > Far || Hi.Y < -Far;
			bAway = bBeyond && !bBelow && !bPastField && !(bSky && !bBeyond);
		}
		if (bAway)
		{
			PutAway.Add({Part, Part->IsVisible(), Part->GetCollisionEnabled()});
			// (Out of the way at once, so the traces below meet the floor where the walls stood.)
			Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}

	// Where the stage's own floor ends on each side (an island stage's deck stops short of its square), and along each
	// diagonal (a cut or rounded corner): the new ground reaches in to meet it, a little under it.
	UWorld* World = GetWorld();
	FCollisionObjectQueryParams Statics(ECC_WorldStatic);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(ChaosImpactRoyaleField), false, this);
	const FTransform Frame = GetActorTransform();
	TMap<UPrimitiveComponent*, int32> FloorHits;
	const auto FloorAt = [World, &Statics, &Query, &Frame, &FloorHits](const FVector2D& Local)
	{
		FHitResult Hit;
		const FVector Top = Frame.TransformPositionNoScale(FVector(Local.X, Local.Y, 400.0f));
		const FVector Bottom = Frame.TransformPositionNoScale(FVector(Local.X, Local.Y, -150.0f));
		if (!World->LineTraceSingleByObjectType(Hit, Top, Bottom, Statics, Query))
		{
			return false;
		}
		const float Z = static_cast<float>(Frame.InverseTransformPositionNoScale(Hit.ImpactPoint).Z);
		const bool bFloor = Z > -80.0f && Z < 140.0f && Hit.ImpactNormal.Z > 0.7f;
		if (bFloor && FMath::Abs(Z) < 15.0f && Hit.GetComponent())
		{
			++FloorHits.FindOrAdd(Hit.GetComponent());
		}
		return bFloor;
	};
	float Edge[4];
	for (int32 Side = 0; Side < 4; ++Side)
	{
		// (East, north, west, south: X along the side's outward direction in the east frame.)
		float Deepest = H;
		for (int32 Sample = -3; Sample <= 3; ++Sample)
		{
			const float Along = Sample * H * 0.2f;
			for (float Out = H + 40.0f; Out > H - 1600.0f; Out -= 25.0f)
			{
				const FVector P = Turn(FVector(Out, Along, 0.0f), Side);
				if (FloorAt(FVector2D(P.X, P.Y)))
				{
					Deepest = FMath::Min(Deepest, Out);
					break;
				}
			}
		}
		Edge[Side] = FMath::Clamp(Deepest - 40.0f, H - 1600.0f, H);
	}
	// What the stage's floor is made of, where the traces meet it at the players' height.
	for (float X = -H * 0.6f; X <= H * 0.61f; X += H * 0.3f)
	{
		for (float Y = -H * 0.6f; Y <= H * 0.61f; Y += H * 0.3f)
		{
			FloorAt(FVector2D(X, Y));
		}
	}
	UPrimitiveComponent* FloorPart = nullptr;
	UPrimitiveComponent* AltFloorPart = nullptr;
	int32 MostHits = 0;
	for (const TPair<UPrimitiveComponent*, int32>& Pair : FloorHits)
	{
		if (Pair.Value > MostHits && Pair.Key->GetOwner() == Found)
		{
			MostHits = Pair.Value;
			FloorPart = Pair.Key;
		}
	}
	// (The next most met, in another material: a second floor of the stage's.)
	int32 NextHits = 0;
	for (const TPair<UPrimitiveComponent*, int32>& Pair : FloorHits)
	{
		if (Pair.Key != FloorPart && Pair.Value > NextHits && Pair.Key->GetOwner() == Found && FloorPart
			&& Pair.Key->GetMaterial(0) && FloorPart->GetMaterial(0)
			&& Pair.Key->GetMaterial(0)->GetBaseMaterial() != FloorPart->GetMaterial(0)->GetBaseMaterial())
		{
			NextHits = Pair.Value;
			AltFloorPart = Pair.Key;
		}
	}
	TakeLooks(Found, FloorPart, AltFloorPart);
#if !UE_BUILD_SHIPPING
	// (Development: what still stands out on the new ground, kept by the rules above.)
	{
		int32 Logged = 0;
		TArray<UPrimitiveComponent*> Kept;
		for (TActorIterator<AActor> It(GetWorld()); It && Logged < 30; ++It)
		{
			if (*It == this || It->IsA<APawn>())
			{
				continue;
			}
			It->GetComponents(Kept);
			for (const UPrimitiveComponent* Part : Kept)
			{
				if (!Part || !Part->IsVisible() || !Part->IsRegistered() || PutAway.ContainsByPredicate([Part](const FPutAway& Item) { return Item.Part.Get() == Part; }))
				{
					continue;
				}
				const FBox Box = Part->CalcBounds(Part->GetComponentTransform()).GetBox();
				const FVector Lo = Frame.InverseTransformPositionNoScale(Box.Min), Hi = Frame.InverseTransformPositionNoScale(Box.Max);
				const bool bOut = FMath::Max(FMath::Abs(Lo.X), FMath::Abs(Hi.X)) > H + 200.0f || FMath::Max(FMath::Abs(Lo.Y), FMath::Abs(Hi.Y)) > H + 200.0f;
				if (bOut && Hi.Z > 0.0f && Box.GetExtent().Size() < 20000.0f && Logged++ < 30)
				{
					UE_LOG(LogChaosImpact, Verbose, TEXT("Royale field: still standing out there: %s.%s lo %s hi %s"), *It->GetName(), *Part->GetName(),
						*Lo.ToCompactString(), *Hi.ToCompactString());
				}
			}
		}
	}
#endif
	for (const FPutAway& Item : PutAway)
	{
		if (UMeshComponent* Part = Item.Part.Get())
		{
			Part->SetVisibility(false, false);
		}
	}
	BuildLayout();

	const float F = GetHalfExtent();
	constexpr float Thick = 40.0f;
	const float Z = -2.0f - Thick * 0.5f;
	const float E = Edge[0], N = Edge[1], W = Edge[2], S = Edge[3];
	// North and south across the field (short of cut corners), east and west between them; with cut corners, a strip down
	// each side past the north and south slabs, and the corner itself shaped like the outline (a diamond for a cut, a disc
	// for a rounded one; a notch has its building on it). Nothing out past the walls: the stage's backdrop shows there.
	const EOutline Shape = GetOutline(StageIndex);
	const float Cut = Shape == EOutline::Square ? 0.0f : GetCornerSize(StageIndex);
	const float Span = F - Cut;
	AddBlock(TEXT("RoyaleFloorN"), FVector(0.0f, (N + F) * 0.5f, Z), FVector(Span * 2.0f, F - N, Thick), 0.0f, FloorLook);
	AddBlock(TEXT("RoyaleFloorS"), FVector(0.0f, -(S + F) * 0.5f, Z), FVector(Span * 2.0f, F - S, Thick), 0.0f, FloorLook);
	AddBlock(TEXT("RoyaleFloorE"), FVector((E + F) * 0.5f, (N - S) * 0.5f, Z), FVector(F - E, N + S, Thick), 0.0f, FloorLook);
	AddBlock(TEXT("RoyaleFloorW"), FVector(-(W + F) * 0.5f, (N - S) * 0.5f, Z), FVector(F - W, N + S, Thick), 0.0f, FloorLook);
	if (Cut > 0.0f)
	{
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			const float SX = Corner == 0 || Corner == 3 ? 1.0f : -1.0f;
			const float SY = Corner < 2 ? 1.0f : -1.0f;
			const float Side = SY > 0.0f ? N : S;
			AddBlock(FString::Printf(TEXT("RoyaleFloorStrip%d"), Corner), FVector(SX * (F - Cut * 0.5f), SY * (Side + Span) * 0.5f, Z),
				FVector(Cut, Span - Side, Thick), 0.0f, FloorLook);
			const FVector Middle(SX * Span, SY * Span, Z - 1.0f);
			if (Shape == EOutline::Bevel)
			{
				AddBlock(FString::Printf(TEXT("RoyaleFloorCut%d"), Corner), Middle, FVector(Cut * UE_SQRT_2, Cut * UE_SQRT_2, Thick), 45.0f, FloorLook);
			}
			else if (Shape == EOutline::Round)
			{
				FLook Disc = FloorLook;
				Disc.Mesh = CylinderMesh ? CylinderMesh.Get() : Disc.Mesh;
				AddBlock(FString::Printf(TEXT("RoyaleFloorRound%d"), Corner), Middle, FVector(Cut * 2.0f, Cut * 2.0f, Thick), 0.0f, Disc);
			}
		}
	}
	// The corners: walk in along each diagonal to the stage's floor; a diamond fills a cut or rounded corner.
	int32 Corners = 0;
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		const float SX = Corner == 0 || Corner == 3 ? 1.0f : -1.0f;
		const float SY = Corner < 2 ? 1.0f : -1.0f;
		const float CX = SX > 0.0f ? E : W, CY = SY > 0.0f ? N : S;
		float Reach = -1.0f;
		for (float D = FMath::Min(CX, CY); D > FMath::Min(CX, CY) * 0.4f; D -= 25.0f)
		{
			if (FloorAt(FVector2D(SX * D, SY * D)))
			{
				Reach = D;
				break;
			}
		}
		if (Reach < 0.0f)
		{
			continue;
		}
		// Its inner edge on the line X + Y = 2 Reach - 150 (in this corner's frame), its middle on the corner.
		const float Inset = CX + CY - (2.0f * Reach - 150.0f);
		if (Inset <= 60.0f)
		{
			continue;
		}
		const float Side = Inset * UE_SQRT_2;
		AddBlock(FString::Printf(TEXT("RoyaleFloorCorner%d"), Corner), FVector(SX * CX, SY * CY, Z - 1.0f), FVector(Side, Side, Thick), 45.0f, FloorLook);
		++Corners;
	}
	AddWarpPads(Found);
	AddOpenPads();
	UE_LOG(LogChaosImpact, Log, TEXT("Royale field round stage %d: opened %s (%d parts put away), ground meets it at E %.0f N %.0f W %.0f S %.0f, %d corners filled, %d blocks"),
		StageIndex + 1, *Found->GetName(), PutAway.Num(), E, N, W, S, Corners, Blocks.Num());
	return true;
}

void AChaosImpactRoyaleField::RestoreStage()
{
	for (const FPutAway& Item : PutAway)
	{
		if (UMeshComponent* Part = Item.Part.Get())
		{
			Part->SetVisibility(Item.bWasVisible, false);
			Part->SetCollisionEnabled(Item.Collision);
		}
	}
	PutAway.Reset();
}

TArray<FVector> AChaosImpactRoyaleField::GetSpawnPoints() const
{
	TArray<FVector> Points;
	const float Radius = GetHalfExtent() - 950.0f;
	for (int32 Index = 0; Index < 12; ++Index)
	{
		const FVector Local = FVector(Radius, 0.0f, 0.0f).RotateAngleAxis(30.0f * Index, FVector::UpVector);
		Points.Add(GetActorTransform().TransformPositionNoScale(Local));
	}
	return Points;
}

TArray<FVector> AChaosImpactRoyaleField::GetBallPoints() const
{
	TArray<FVector> Points;
	for (const FVector& Local : BallPads)
	{
		Points.Add(GetActorTransform().TransformPositionNoScale(Local));
	}
	return Points;
}

bool AChaosImpactRoyaleField::IsOutside(const FVector& Location) const
{
	const FVector Local = GetActorTransform().InverseTransformPositionNoScale(Location);
	constexpr float Margin = 300.0f;
	const float F = GetHalfExtent();
	const float C = GetCornerSize(StageIndex);
	const float AX = static_cast<float>(FMath::Abs(Local.X)), AY = static_cast<float>(FMath::Abs(Local.Y));
	if (AX > F + Margin || AY > F + Margin || Local.Z < -500.0f)
	{
		return true;
	}
	switch (GetOutline(StageIndex))
	{
	case EOutline::Bevel:
		if (AX + AY > 2.0f * F - C + Margin * UE_SQRT_2)
		{
			return true;
		}
		break;
	case EOutline::Round:
		if (AX > F - C && AY > F - C && FVector2D::Distance(FVector2D(AX, AY), FVector2D(F - C, F - C)) > C + Margin)
		{
			return true;
		}
		break;
	case EOutline::Notch:
		if (AX > F - C + Margin && AY > F - C + Margin)
		{
			return true;
		}
		break;
	default:
		break;
	}
	// On the stage itself: fallen through its own floor (into its pits, clouds or magma), but not out past its old walls.
	const AChaosImpactStageBase* Middle = Stage.Get();
	if (Middle && AX <= InnerHalf && AY <= InnerHalf)
	{
		return Local.Z < -150.0f && Middle->IsOutside(Location);
	}
	return false;
}

FVector AChaosImpactRoyaleField::PickZoneFinal(const float Radius, const TArray<FVector>& BallPoints) const
{
	// (2026-11-24: the user: never a last circle with no ball pad in it.) Given the pads, the spot is drawn near one of
	// them (well inside the circle), so there is always at least one to fight over.
	if (!BallPoints.IsEmpty())
	{
		FCollisionQueryParams PadQuery(TEXT("RoyaleZoneFinalPad"), false);
		for (int32 Try = 0; Try < 120; ++Try)
		{
			const FVector& Pad = BallPoints[FMath::RandRange(0, BallPoints.Num() - 1)];
			const FVector2D Near = FMath::RandPointInCircle(Radius * 0.45f);
			const FVector At(Pad.X + Near.X, Pad.Y + Near.Y, GetActorLocation().Z);
			bool bOnField = !IsOutside(At);
			for (int32 Side = 0; Side < 8 && bOnField; ++Side)
			{
				bOnField = !IsOutside(At + FVector(Radius * 0.75f, 0.0f, 0.0f).RotateAngleAxis(45.0f * Side, FVector::UpVector));
			}
			FHitResult Hit;
			if (bOnField && GetWorld() && GetWorld()->LineTraceSingleByObjectType(Hit, At + FVector(0.0f, 0.0f, 3000.0f),
				At - FVector(0.0f, 0.0f, 600.0f), FCollisionObjectQueryParams(ECC_WorldStatic), PadQuery))
			{
				const float Height = static_cast<float>(Hit.ImpactPoint.Z - At.Z);
				if (Height > -60.0f && Height < 120.0f)
				{
					return At;
				}
			}
		}
		// (Nowhere better: right on a pad.)
		const FVector& Pad = BallPoints[FMath::RandRange(0, BallPoints.Num() - 1)];
		return FVector(Pad.X, Pad.Y, GetActorLocation().Z);
	}
	// (2026-11-24: the user wants the last circle somewhere new every match.) A spot on open ground (not up on a block,
	// not over a pit), with most of the circle round it on the field.
	const float F = GetHalfExtent();
	const float Reach = FMath::Max(F - Radius * 0.6f, 0.0f);
	FCollisionQueryParams Query(TEXT("RoyaleZoneFinal"), false);
	for (int32 Try = 0; Try < 80; ++Try)
	{
		const FVector Local(FMath::FRandRange(-Reach, Reach), FMath::FRandRange(-Reach, Reach), 0.0f);
		const FVector At = GetActorTransform().TransformPositionNoScale(Local);
		bool bOnField = !IsOutside(At);
		for (int32 Side = 0; Side < 8 && bOnField; ++Side)
		{
			bOnField = !IsOutside(At + FVector(Radius * 0.75f, 0.0f, 0.0f).RotateAngleAxis(45.0f * Side, FVector::UpVector));
		}
		if (!bOnField)
		{
			continue;
		}
		FHitResult Hit;
		if (GetWorld() && GetWorld()->LineTraceSingleByObjectType(Hit, At + FVector(0.0f, 0.0f, 3000.0f), At - FVector(0.0f, 0.0f, 600.0f),
			FCollisionObjectQueryParams(ECC_WorldStatic), Query))
		{
			const float Height = static_cast<float>(Hit.ImpactPoint.Z - At.Z);
			if (Height > -60.0f && Height < 120.0f)
			{
				return FVector(At.X, At.Y, GetActorLocation().Z);
			}
		}
	}
	return GetActorLocation();
}

void AChaosImpactRoyaleField::AddOpenPads()
{
	// (2026-11-24: the user wants more ball pads out on the field.) Besides each layout's own, a pad on every patch of open
	// ground on a grid across the new ground (the stage keeps its own pads): on the floor or a low deck, clear of blocks,
	// of the other pads and of the start points.
	const float F = GetHalfExtent();
	constexpr float Spacing = 1400.0f;
	const int32 Steps = FMath::FloorToInt((F - 700.0f) / Spacing);
	const FTransform Frame = GetActorTransform();
	const TArray<FVector> Starts = GetSpawnPoints();
	FCollisionQueryParams Query(TEXT("RoyalePads"), false);
	// (2026-11-24: more inside too.) The stage's own pads, kept clear of (in the field's frame).
	TArray<FVector> StagePads;
	if (const AChaosImpactStageBase* Middle = Stage.Get())
	{
		for (const FVector& Point : Middle->GetBallPoints())
		{
			StagePads.Add(Frame.InverseTransformPositionNoScale(Point));
		}
	}
	int32 Added = 0;
	for (int32 IX = -Steps; IX <= Steps; ++IX)
	{
		for (int32 IY = -Steps; IY <= Steps; ++IY)
		{
			// (Every other row shifted half a step: spread more evenly than a plain grid.)
			const float GX = (IX + ((IY & 1) ? 0.5f : 0.0f)) * Spacing;
			const float GY = IY * Spacing;
			if (FMath::Abs(GX) > F - 700.0f)
			{
				continue;
			}
			// The grid point, or the first clear spot near it (busy layouts: the harbour's containers, the city's blocks).
			for (const FVector2D Nudge : {FVector2D(0.0, 0.0), FVector2D(450.0, 0.0), FVector2D(-450.0, 0.0), FVector2D(0.0, 450.0),
				FVector2D(0.0, -450.0), FVector2D(450.0, 450.0), FVector2D(-450.0, 450.0), FVector2D(450.0, -450.0), FVector2D(-450.0, -450.0)})
			{
				const float X = GX + static_cast<float>(Nudge.X);
				const float Y = GY + static_cast<float>(Nudge.Y);
				const FVector At = Frame.TransformPositionNoScale(FVector(X, Y, 0.0f));
				bool bClear = !IsOutside(At + FVector(0.0f, 0.0f, 50.0f));
				for (int32 Side = 0; Side < 4 && bClear; ++Side)
				{
					bClear = !IsOutside(At + FVector(700.0f, 0.0f, 50.0f).RotateAngleAxis(90.0f * Side, FVector::UpVector));
				}
				for (const FVector& Pad : BallPads)
				{
					bClear &= FVector::Dist2D(Pad, FVector(X, Y, 0.0f)) > 950.0f;
				}
				for (const FVector& Pad : StagePads)
				{
					bClear &= FVector::Dist2D(Pad, FVector(X, Y, 0.0f)) > 950.0f;
				}
				// (Not right in the stage's middle, where its own centrepiece stands.)
				bClear &= FVector2D(X, Y).Size() > 700.0f;
				for (const FVector& Start : Starts)
				{
					bClear &= FVector::Dist2D(Start, At) > 650.0f;
				}
				FHitResult Hit;
				if (!bClear || !GetWorld()->LineTraceSingleByObjectType(Hit, At + FVector(0.0f, 0.0f, 2500.0f), At - FVector(0.0f, 0.0f, 400.0f),
					FCollisionObjectQueryParams(ECC_WorldStatic), Query))
				{
					continue;
				}
				const float Height = static_cast<float>(Hit.ImpactPoint.Z - At.Z);
				if (Height < -40.0f || Height > 90.0f
					|| GetWorld()->OverlapAnyTestByObjectType(Hit.ImpactPoint + FVector(0.0f, 0.0f, 140.0f), FQuat::Identity,
						FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(120.0f), Query))
				{
					continue;
				}
				BallPads.Add(FVector(X, Y, Height));
				++Added;
				break;
			}
		}
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Royale field: %d more ball pads on open ground (%d out on the field in all)"), Added, BallPads.Num());
}

void AChaosImpactRoyaleField::AddWarpPads(AActor* StageActor)
{
	// (2026-11-24: the user wants ステージ1's warp pads out on the new ground too.) The host puts four more pads out on the
	// diagonals, made like the stage's own (same group, attached to the stage, so they all link up); they replicate.
	if (StageIndex != 0 || !HasAuthority() || !StageActor || !WarpPads.IsEmpty())
	{
		return;
	}
	const AChaosImpactWarpPad* Model = nullptr;
	for (TActorIterator<AChaosImpactWarpPad> It(GetWorld()); It && !Model; ++It)
	{
		Model = It->GetAttachParentActor() == StageActor ? *It : nullptr;
	}
	if (!Model)
	{
		return;
	}
	const FTransform Frame = GetActorTransform();
	for (int32 Quarter = 0; Quarter < 4; ++Quarter)
	{
		const FVector Local = Turn(FVector(4400.0f, 4400.0f, 0.0f), Quarter);
		FVector At = Frame.TransformPositionNoScale(Local);
		FHitResult Hit;
		if (GetWorld()->LineTraceSingleByObjectType(Hit, At + FVector(0.0f, 0.0f, 1500.0f), At - FVector(0.0f, 0.0f, 400.0f),
			FCollisionObjectQueryParams(ECC_WorldStatic)))
		{
			At = Hit.ImpactPoint;
		}
		// Its steps toward the middle.
		const FVector ToMiddle = (GetActorLocation() - At).GetSafeNormal2D();
		const FRotator Facing(0.0f, FMath::RadiansToDegrees(FMath::Atan2(-ToMiddle.X, ToMiddle.Y)), 0.0f);
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Parameters.Template = const_cast<AChaosImpactWarpPad*>(Model);
		Parameters.bDeferConstruction = false;
		if (AChaosImpactWarpPad* Pad = GetWorld()->SpawnActor<AChaosImpactWarpPad>(Model->GetClass(), At, Facing, Parameters))
		{
			Pad->SetActorScale3D(Model->GetActorScale3D());
			Pad->AttachToActor(StageActor, FAttachmentTransformRules::KeepWorldTransform);
			WarpPads.Add(Pad);
		}
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Royale field: %d warp pads out on the new ground (like %s)"), WarpPads.Num(), *Model->GetName());
}

void AChaosImpactRoyaleField::LayoutCastle()
{
	// ステージ7 (the castle under cherry blossom): the outer baileys. A stone rampart along each side with a ramp at each
	// end, lengths of plaster wall, stone lantern posts, a turret's base in each corner, cherry trees.
	const float H = InnerHalf;
	constexpr float Rise = 88.0f;
	constexpr float RampRun = 620.0f;
	const float RampTilt = FMath::RadiansToDegrees(FMath::Atan2(Rise, RampRun));
	const float Walk = H + 1900.0f;
	AddQuartered(TEXT("RoyaleRampart"), FVector(Walk, 0.0f, Rise * 0.5f), FVector(700.0f, 2200.0f, Rise), 0.0f, DeckLook);
	for (const float Side : {-1.0f, 1.0f})
	{
		const TCHAR* S = Side > 0.0f ? TEXT("L") : TEXT("R");
		for (int32 Quarter = 0; Quarter < 4; ++Quarter)
		{
			AddPiece(FString::Printf(TEXT("RoyaleRamp%s_Q%d"), S, Quarter), Turn(FVector(Walk, Side * (1100.0f + RampRun * 0.5f), Rise * 0.5f - 10.0f), Quarter),
				FVector(FMath::Sqrt(RampRun * RampRun + Rise * Rise), 700.0f, 20.0f), FRotator(-RampTilt, Side * 90.0f + 90.0f * Quarter, 0.0f), DeckLook);
			if (bHasTrees)
			{
				AddTree(FString::Printf(TEXT("RoyaleCherry%s_Q%d"), S, Quarter), Turn(FVector(H + 2900.0f, Side * 2500.0f, 0.0f), Quarter), 1.3f);
				AddTree(FString::Printf(TEXT("RoyaleCherryOut%s_Q%d"), S, Quarter), Turn(FVector(6500.0f, Side * 900.0f, 0.0f), Quarter), 1.1f);
			}
		}
		AddQuartered(FString::Printf(TEXT("RoyaleYardWall%s"), S), FVector(H + 800.0f, Side * 1900.0f, 86.0f), FVector(70.0f, 1100.0f, 172.0f), 0.0f, Cover(0));
		AddQuartered(FString::Printf(TEXT("RoyaleYardWallOut%s"), S), FVector(6300.0f, Side * 2300.0f, 86.0f), FVector(1100.0f, 70.0f, 172.0f), 0.0f, Cover(0));
		AddQuartered(FString::Printf(TEXT("RoyaleLantern%s"), S), FVector(H + 900.0f, Side * 700.0f, 110.0f), FVector(110.0f, 110.0f, 220.0f), 0.0f, PillarLook);
		AddQuartered(FString::Printf(TEXT("RoyaleLanternOut%s"), S), FVector(5600.0f, Side * 3600.0f, 110.0f), FVector(110.0f, 110.0f, 220.0f), 0.0f, PillarLook);
		AddQuartered(FString::Printf(TEXT("RoyaleHurdle%s"), S), FVector(H + 2800.0f, Side * 1200.0f, 44.0f), FVector(60.0f, 620.0f, 88.0f), Side * 20.0f, Cover(1));
	}
	AddQuartered(TEXT("RoyaleTurret"), FVector(5350.0f, 5350.0f, 60.0f), FVector(900.0f, 900.0f, 120.0f), 0.0f, DeckLook);
	BallPads = Quartered({FVector(Walk, 0.0f, Rise), FVector(H + 900.0f, 0.0f, 0.0f), FVector(6200.0f, 1700.0f, 0.0f), FVector(6200.0f, -1700.0f, 0.0f),
		FVector(H + 900.0f, 2900.0f, 0.0f), FVector(5350.0f, 5350.0f, 120.0f)});
}

void AChaosImpactRoyaleField::LayoutBeach()
{
	// ステージ8 (the lagoon): the beach going on. A low boardwalk along each side, boats drawn up, surfboards stood in
	// the sand, rocks, palms' trunks.
	const float H = InnerHalf;
	AddQuartered(TEXT("RoyaleBoardwalk"), FVector(H + 1700.0f, 0.0f, 20.0f), FVector(600.0f, 2800.0f, 40.0f), 0.0f, DeckLook);
	for (const float Side : {-1.0f, 1.0f})
	{
		const TCHAR* S = Side > 0.0f ? TEXT("L") : TEXT("R");
		AddQuartered(FString::Printf(TEXT("RoyaleBoat%s"), S), FVector(H + 800.0f, Side * 1500.0f, 35.0f), FVector(420.0f, 160.0f, 70.0f), Side * 25.0f, Cover(0));
		AddQuartered(FString::Printf(TEXT("RoyaleBoatOut%s"), S), FVector(6100.0f, Side * 2600.0f, 35.0f), FVector(160.0f, 420.0f, 70.0f), Side * -20.0f, Cover(0));
		for (int32 Board = 0; Board < 3; ++Board)
		{
			AddQuartered(FString::Printf(TEXT("RoyaleSurf%s%d"), S, Board), FVector(H + 2700.0f + Board * 120.0f, Side * (900.0f + Board * 30.0f), 115.0f), FVector(66.0f, 14.0f, 230.0f),
				Side * 30.0f, Cover(Board + 1));
		}
		AddQuartered(FString::Printf(TEXT("RoyalePalm%s"), S), FVector(H + 900.0f, Side * 2700.0f, 170.0f), FVector(52.0f, 52.0f, 340.0f), 0.0f, PillarLook);
		AddQuartered(FString::Printf(TEXT("RoyalePalmOut%s"), S), FVector(5900.0f, Side * 900.0f, 170.0f), FVector(52.0f, 52.0f, 340.0f), 0.0f, PillarLook);
		AddQuartered(FString::Printf(TEXT("RoyaleCrates%s"), S), FVector(H + 1700.0f, Side * 1900.0f, 50.0f), FVector(200.0f, 200.0f, 100.0f), Side * 12.0f, Cover(3));
	}
	AddQuartered(TEXT("RoyaleBar"), FVector(5250.0f, 0.0f, 50.0f), FVector(90.0f, 700.0f, 100.0f), 0.0f, Cover(2));
	AddQuartered(TEXT("RoyaleCornerDeck"), FVector(5000.0f, 5000.0f, 22.0f), FVector(800.0f, 800.0f, 44.0f), 45.0f, DeckLook);
	BallPads = Quartered({FVector(H + 1700.0f, 0.0f, 40.0f), FVector(H + 800.0f, 0.0f, 0.0f), FVector(6000.0f, 1700.0f, 0.0f), FVector(6000.0f, -1700.0f, 0.0f),
		FVector(H + 900.0f, 3300.0f, 0.0f), FVector(5000.0f, 5000.0f, 44.0f)});
}

void AChaosImpactRoyaleField::LayoutHall()
{
	// ステージ9 (ホワイトボールハウス): the hall's wings. A marble gallery along each side with a ramp at each end, long
	// tables, plinths, columns' drums.
	const float H = InnerHalf;
	constexpr float Rise = 88.0f;
	constexpr float RampRun = 620.0f;
	const float RampTilt = FMath::RadiansToDegrees(FMath::Atan2(Rise, RampRun));
	const float Walk = H + 2000.0f;
	AddQuartered(TEXT("RoyaleGallery"), FVector(Walk, 0.0f, Rise * 0.5f), FVector(700.0f, 2400.0f, Rise), 0.0f, DeckLook);
	for (const float Side : {-1.0f, 1.0f})
	{
		const TCHAR* S = Side > 0.0f ? TEXT("L") : TEXT("R");
		for (int32 Quarter = 0; Quarter < 4; ++Quarter)
		{
			AddPiece(FString::Printf(TEXT("RoyaleRamp%s_Q%d"), S, Quarter), Turn(FVector(Walk, Side * (1200.0f + RampRun * 0.5f), Rise * 0.5f - 10.0f), Quarter),
				FVector(FMath::Sqrt(RampRun * RampRun + Rise * Rise), 700.0f, 20.0f), FRotator(-RampTilt, Side * 90.0f + 90.0f * Quarter, 0.0f), DeckLook);
		}
		AddQuartered(FString::Printf(TEXT("RoyaleTable%s"), S), FVector(H + 800.0f, Side * 1700.0f, 43.0f), FVector(160.0f, 720.0f, 86.0f), 0.0f, Cover(1));
		AddQuartered(FString::Printf(TEXT("RoyaleTableOut%s"), S), FVector(6300.0f, Side * 2400.0f, 43.0f), FVector(720.0f, 160.0f, 86.0f), 0.0f, Cover(1));
		AddQuartered(FString::Printf(TEXT("RoyalePlinth%s"), S), FVector(H + 900.0f, Side * 600.0f, 80.0f), FVector(140.0f, 140.0f, 160.0f), 0.0f, Cover(0));
		AddQuartered(FString::Printf(TEXT("RoyalePlinthOut%s"), S), FVector(5500.0f, Side * 3500.0f, 80.0f), FVector(140.0f, 140.0f, 160.0f), 0.0f, Cover(0));
		AddQuartered(FString::Printf(TEXT("RoyaleColumn%s"), S), FVector(H + 2900.0f, Side * 1300.0f, 200.0f), FVector(170.0f, 170.0f, 400.0f), 0.0f, PillarLook);
	}
	AddQuartered(TEXT("RoyaleCornerDais"), FVector(5350.0f, 5350.0f, 44.0f), FVector(900.0f, 900.0f, 88.0f), 0.0f, DeckLook);
	BallPads = Quartered({FVector(Walk, 0.0f, Rise), FVector(H + 900.0f, 0.0f, 0.0f), FVector(6200.0f, 1700.0f, 0.0f), FVector(6200.0f, -1700.0f, 0.0f),
		FVector(H + 900.0f, 3000.0f, 0.0f), FVector(5350.0f, 5350.0f, 88.0f)});
}

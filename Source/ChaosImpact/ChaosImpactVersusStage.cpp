#include "ChaosImpactVersusStage.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	void TintStageBlock(UStaticMeshComponent* Block, const FLinearColor& Color)
	{
		if (!Block)
		{
			return;
		}
		UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Block->GetMaterial(0));
		if (!Material)
		{
			Material = Block->CreateDynamicMaterialInstance(0);
		}
		if (Material)
		{
			Material->SetVectorParameterValue(TEXT("Base Color"), Color);
			Material->SetVectorParameterValue(TEXT("BaseColor"), Color);
			Material->SetVectorParameterValue(TEXT("Color"), Color);
		}
	}

	// Floor-surface offsets from the stage centre. Every point keeps clear of the cover blocks.
	const FVector StageSpawnOffsets[] =
	{
		// The corners behind the shelters hold the warp pads (child actors of BP_VersusStage).
		FVector(2650.0f, 0.0f, 0.0f), FVector(-2650.0f, 0.0f, 0.0f),
		FVector(0.0f, 2650.0f, 0.0f), FVector(0.0f, -2650.0f, 0.0f),
		FVector(1300.0f, 2650.0f, 0.0f), FVector(-1300.0f, -2650.0f, 0.0f),
		FVector(2650.0f, -1300.0f, 0.0f), FVector(-2650.0f, 1300.0f, 0.0f),
		FVector(-1300.0f, 2650.0f, 0.0f), FVector(1300.0f, -2650.0f, 0.0f),
		FVector(2650.0f, 1300.0f, 0.0f), FVector(-2650.0f, -1300.0f, 0.0f)
	};

	const FVector StageBallOffsets[] =
	{
		FVector(0.0f, 0.0f, 40.0f),
		FVector(1300.0f, 0.0f, 0.0f), FVector(-1300.0f, 0.0f, 0.0f),
		FVector(0.0f, 1300.0f, 0.0f), FVector(0.0f, -1300.0f, 0.0f),
		FVector(1850.0f, 1850.0f, 0.0f), FVector(-1850.0f, -1850.0f, 0.0f),
		FVector(1850.0f, -1850.0f, 0.0f), FVector(-1850.0f, 1850.0f, 0.0f)
	};
}

AChaosImpactVersusStage::AChaosImpactVersusStage()
{
	CrashBallStartOffset = FVector(0, 0, 40);
	// クラッシュボール: the goals (pedestals) at opposite corners (the ground round them is cleared), and the ways round to them.
	SetCrashDiagonalGoals(FVector(-2400, -2400, 0), FVector(2400, 2400, 0), {FVector(150, 150, 40), FVector(1200, 150, 0), FVector(1650, 300, 0), FVector(2400, 1050, 0), FVector(2700, 1800, 0), FVector(2400, 2250, 0)}, {FVector(-150, -150, 40), FVector(-1200, -150, 0), FVector(-1650, -300, 0), FVector(-2400, -1050, 0), FVector(-2700, -1800, 0), FVector(-2400, -2250, 0)});
	CrashRemovedObstaclePrefixes = {TEXT("PillarE"), TEXT("PillarW")};
	CrashBallExtraBallOffsets = {FVector(-900, 400, 0), FVector(900, -400, 0)};
	PrimaryActorTick.bCanEverTick = false;
	// Clients move their own characters, so they need the walls themselves, not just the server.
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicateMovement(false);
	SetNetUpdateFrequency(1.0f);
	SpawnPointOffsets.Append(StageSpawnOffsets, UE_ARRAY_COUNT(StageSpawnOffsets));
	BallPointOffsets.Append(StageBallOffsets, UE_ARRAY_COUNT(StageBallOffsets));
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	constexpr float Half = HalfExtent;
	FloorBlock = CreateBlock(TEXT("StageFloor"), FVector(0.0f, 0.0f, -12.0f), FVector(Half * 2.0f, Half * 2.0f, 24.0f));

	// Painted lanes and centre court; no collision.
	MarkingBlocks.Add(CreateBlock(TEXT("LaneX"), FVector(0.0f, 0.0f, 0.6f), FVector(Half * 2.0f, 140.0f, 1.2f),
		FRotator::ZeroRotator, false));
	MarkingBlocks.Add(CreateBlock(TEXT("LaneY"), FVector(0.0f, 0.0f, 0.7f), FVector(140.0f, Half * 2.0f, 1.2f),
		FRotator::ZeroRotator, false));
	MarkingBlocks.Add(CreateBlock(TEXT("CentreCourt"), FVector(0.0f, 0.0f, 0.5f), FVector(1700.0f, 1700.0f, 1.0f),
		FRotator::ZeroRotator, false));

	BoundaryBlocks.Add(CreateBlock(TEXT("NorthWall"), FVector(0.0f, Half + 15.0f, 160.0f), FVector(Half * 2.0f + 60.0f, 30.0f, 320.0f)));
	BoundaryBlocks.Add(CreateBlock(TEXT("SouthWall"), FVector(0.0f, -Half - 15.0f, 160.0f), FVector(Half * 2.0f + 60.0f, 30.0f, 320.0f)));
	BoundaryBlocks.Add(CreateBlock(TEXT("EastWall"), FVector(Half + 15.0f, 0.0f, 160.0f), FVector(30.0f, Half * 2.0f, 320.0f)));
	BoundaryBlocks.Add(CreateBlock(TEXT("WestWall"), FVector(-Half - 15.0f, 0.0f, 160.0f), FVector(30.0f, Half * 2.0f, 320.0f)));

	// Low centre deck with a step on each side.
	DeckBlocks.Add(CreateBlock(TEXT("CentreDeck"), FVector(0.0f, 0.0f, 20.0f), FVector(1000.0f, 1000.0f, 40.0f)));
	DeckBlocks.Add(CreateBlock(TEXT("DeckStepN"), FVector(0.0f, 620.0f, 10.0f), FVector(500.0f, 240.0f, 20.0f)));
	DeckBlocks.Add(CreateBlock(TEXT("DeckStepS"), FVector(0.0f, -620.0f, 10.0f), FVector(500.0f, 240.0f, 20.0f)));
	DeckBlocks.Add(CreateBlock(TEXT("DeckStepE"), FVector(620.0f, 0.0f, 10.0f), FVector(240.0f, 500.0f, 20.0f)));
	DeckBlocks.Add(CreateBlock(TEXT("DeckStepW"), FVector(-620.0f, 0.0f, 10.0f), FVector(240.0f, 500.0f, 20.0f)));

	// Bank-shot walls around the deck, tangent to it.
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const float SX = Index == 0 || Index == 3 ? 1.0f : -1.0f;
		const float SY = Index < 2 ? 1.0f : -1.0f;
		BankWallBlocks.Add(CreateBlock(*FString::Printf(TEXT("BankWall%d"), Index),
			FVector(SX * 1080.0f, SY * 1080.0f, 90.0f), FVector(620.0f, 46.0f, 180.0f),
			FRotator(0.0f, SX * SY > 0.0f ? -45.0f : 45.0f, 0.0f)));
	}

	PillarBlocks.Add(CreateBlock(TEXT("PillarN"), FVector(0.0f, 1750.0f, 130.0f), FVector(240.0f, 240.0f, 260.0f)));
	PillarBlocks.Add(CreateBlock(TEXT("PillarS"), FVector(0.0f, -1750.0f, 130.0f), FVector(240.0f, 240.0f, 260.0f)));
	PillarBlocks.Add(CreateBlock(TEXT("PillarE"), FVector(1750.0f, 0.0f, 130.0f), FVector(240.0f, 240.0f, 260.0f)));
	PillarBlocks.Add(CreateBlock(TEXT("PillarW"), FVector(-1750.0f, 0.0f, 130.0f), FVector(240.0f, 240.0f, 260.0f)));

	// L-shaped shelters that open towards each corner.
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const float SX = Index == 0 || Index == 3 ? 1.0f : -1.0f;
		const float SY = Index < 2 ? 1.0f : -1.0f;
		ShelterBlocks.Add(CreateBlock(*FString::Printf(TEXT("ShelterX%d"), Index),
			FVector(SX * 1830.0f, SY * 1550.0f, 105.0f), FVector(620.0f, 60.0f, 210.0f)));
		ShelterBlocks.Add(CreateBlock(*FString::Printf(TEXT("ShelterY%d"), Index),
			FVector(SX * 1550.0f, SY * 1830.0f, 105.0f), FVector(60.0f, 620.0f, 210.0f)));
	}

	// Jumpable cover along the outer ring.
	LowCoverBlocks.Add(CreateBlock(TEXT("LowCoverE"), FVector(2300.0f, -750.0f, 47.5f), FVector(380.0f, 80.0f, 95.0f)));
	LowCoverBlocks.Add(CreateBlock(TEXT("LowCoverW"), FVector(-2300.0f, 750.0f, 47.5f), FVector(380.0f, 80.0f, 95.0f)));
	LowCoverBlocks.Add(CreateBlock(TEXT("LowCoverN"), FVector(750.0f, 2300.0f, 47.5f), FVector(80.0f, 380.0f, 95.0f)));
	LowCoverBlocks.Add(CreateBlock(TEXT("LowCoverS"), FVector(-750.0f, -2300.0f, 47.5f), FVector(80.0f, 380.0f, 95.0f)));

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FlatMaterial(
		TEXT("/Game/LevelPrototyping/Materials/M_FlatCol.M_FlatCol"));
	if (FlatMaterial.Succeeded())
	{
		TArray<UStaticMeshComponent*> Components;
		GetComponents(Components);
		for (UStaticMeshComponent* Block : Components)
		{
			Block->SetMaterial(0, FlatMaterial.Object);
		}
	}
	ApplyLookUpgrade();
	BuildDetailPass();
}

UStaticMeshComponent* AChaosImpactVersusStage::CreateBlock(const FName& Name, const FVector& Location,
	const FVector& Size, const FRotator& Rotation, const bool bCollision)
{
	UStaticMeshComponent* Block = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	Block->SetupAttachment(SceneRoot);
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
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeAsset(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeAsset.Succeeded())
	{
		Block->SetStaticMesh(CubeAsset.Object);
	}
	return Block;
}

void AChaosImpactVersusStage::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (bApplyDefaultColors)
	{
		MakeWallsSeeThrough(BoundaryWallNames, nullptr);
	}
	ApplyStageColors();
}

void AChaosImpactVersusStage::BeginPlay()
{
	Super::BeginPlay();
	if (bApplyDefaultColors)
	{
		MakeWallsSeeThrough(BoundaryWallNames, nullptr);
	}
	ApplyStageColors();
}

const TArray<FString> AChaosImpactVersusStage::BoundaryWallNames = {TEXT("NorthWall"), TEXT("SouthWall"), TEXT("EastWall"), TEXT("WestWall")};

void AChaosImpactVersusStage::ApplyStageColors()
{
	if (!bApplyDefaultColors)
	{
		return;
	}
	ReassertLookUpgrade();
	TintStageBlock(FloorBlock, FLinearColor(0.012f, 0.02f, 0.05f));
	const FLinearColor MarkingColors[] =
	{
		FLinearColor(0.03f, 0.06f, 0.12f), FLinearColor(0.03f, 0.06f, 0.12f), FLinearColor(0.02f, 0.09f, 0.16f)
	};
	for (int32 Index = 0; Index < MarkingBlocks.Num(); ++Index)
	{
		TintStageBlock(MarkingBlocks[Index], MarkingColors[Index % UE_ARRAY_COUNT(MarkingColors)]);
	}
	for (UStaticMeshComponent* Block : BoundaryBlocks)
	{
		TintStageBlock(Block, FLinearColor(0.015f, 0.07f, 0.14f));
	}
	for (int32 Index = 0; Index < DeckBlocks.Num(); ++Index)
	{
		TintStageBlock(DeckBlocks[Index], Index == 0 ? FLinearColor(0.04f, 0.13f, 0.23f) : FLinearColor(0.02f, 0.55f, 0.9f));
	}
	for (int32 Index = 0; Index < BankWallBlocks.Num(); ++Index)
	{
		TintStageBlock(BankWallBlocks[Index], Index % 2 == 0 ? FLinearColor(0.88f, 0.025f, 0.075f)
			: FLinearColor(0.0f, 0.42f, 0.85f));
	}
	for (UStaticMeshComponent* Block : PillarBlocks)
	{
		TintStageBlock(Block, FLinearColor(0.9f, 0.52f, 0.04f));
	}
	for (int32 Index = 0; Index < ShelterBlocks.Num(); ++Index)
	{
		TintStageBlock(ShelterBlocks[Index], (Index / 2) % 2 == 0 ? FLinearColor(0.0f, 0.42f, 0.85f)
			: FLinearColor(0.88f, 0.025f, 0.075f));
	}
	for (UStaticMeshComponent* Block : LowCoverBlocks)
	{
		TintStageBlock(Block, FLinearColor(0.32f, 0.12f, 0.7f));
	}
}

TArray<FVector> AChaosImpactVersusStage::GetSpawnPoints() const
{
	return ToWorld(SpawnPointOffsets);
}

TArray<FVector> AChaosImpactVersusStage::GetBallPoints() const
{
	return ToWorld(BallPointOffsets);
}

// ===================================================================================================================
// The look upgrade and the detail pass (2026-12-02, the user: "既存ステージのクオリティも同じような感じで細部まで上げて
// ほしい", "追加パーツもそうだけどグラフィック上げてほしい"). Looks only: nothing below moves, resizes or adds a piece
// that stops a player or a ball.

void AChaosImpactVersusStage::ApplyLookUpgrade()
{
	const auto LookFind = [](const TCHAR* InFolder, const TCHAR* InAsset) -> UMaterialInterface*
	{
		ConstructorHelpers::FObjectFinder<UMaterialInterface> Found(*FString::Printf(TEXT("%s/%s.%s"), InFolder, InAsset, InAsset));
		return Found.Succeeded() ? Found.Object.Get() : nullptr;
	};
	const TCHAR* const KitLooks = TEXT("/Game/ChaosImpact/Versus/Kit");
	const TCHAR* const SplashLooks = TEXT("/Game/ChaosImpact/Versus/Splash");
	// (All of these take the palette's colour through their "Color" parameter: see TintStageBlock.)
	UMaterialInterface* const FloorTile = LookFind(KitLooks, TEXT("MI_CI_TileFloor"));
	UMaterialInterface* const CourtTile = LookFind(KitLooks, TEXT("MI_CI_TileNavy"));
	UMaterialInterface* const PouredConcrete = LookFind(SplashLooks, TEXT("M_CI_Concrete"));
	UMaterialInterface* const SteelPanel = LookFind(SplashLooks, TEXT("M_CI_PanelWall"));
	UMaterialInterface* const RibbedSteel = LookFind(SplashLooks, TEXT("M_CI_Corrugated"));

	// (A material that is missing leaves the block as it was.)
	const auto Wear = [](UStaticMeshComponent* InBlock, UMaterialInterface* InLook)
	{
		if (InBlock && InLook)
		{
			InBlock->SetMaterial(0, InLook);
		}
	};
	// The arena floor: glossy floor tiles. The lanes and the centre court: a finer navy tile inlaid in it.
	Wear(FloorBlock, FloorTile);
	for (UStaticMeshComponent* Marking : MarkingBlocks)
	{
		Wear(Marking, CourtTile);
	}
	// The centre deck and its steps, and the pillars: poured concrete under their paint.
	for (UStaticMeshComponent* Deck : DeckBlocks)
	{
		Wear(Deck, PouredConcrete);
	}
	for (UStaticMeshComponent* Pillar : PillarBlocks)
	{
		Wear(Pillar, PouredConcrete);
	}
	// The bank walls and the L shelters: painted steel panels (the team reds and blues stay, through the tint).
	for (UStaticMeshComponent* Bank : BankWallBlocks)
	{
		Wear(Bank, SteelPanel);
	}
	for (UStaticMeshComponent* Shelter : ShelterBlocks)
	{
		Wear(Shelter, SteelPanel);
	}
	// The low covers: ribbed steel.
	for (UStaticMeshComponent* Cover : LowCoverBlocks)
	{
		Wear(Cover, RibbedSteel);
	}
	// (The four boundary walls are left alone: MakeWallsSeeThrough gives them the see-through wall material.)
}

void AChaosImpactVersusStage::ReassertLookUpgrade()
{
	// A stage placed in a level and saved before the look upgrade carries its old dynamic instances of M_FlatCol, which
	// load over the constructor's materials. Wherever a piece still wears M_FlatCol while the class (its archetype) now
	// gives it something else, put the class's material back; the palette then tints a fresh instance of it. Materials
	// set by hand in the editor (anything but M_FlatCol) and the see-through walls are not touched.
	static const FName OldFlatName(TEXT("M_FlatCol"));
	TInlineComponentArray<UStaticMeshComponent*> Pieces(this);
	for (UStaticMeshComponent* Piece : Pieces)
	{
		const UStaticMeshComponent* Template = Piece ? Cast<UStaticMeshComponent>(Piece->GetArchetype()) : nullptr;
		UMaterialInterface* Wanted = Template ? Template->GetMaterial(0) : nullptr;
		if (!Wanted || Wanted->IsA<UMaterialInstanceDynamic>())
		{
			continue;
		}
		UMaterialInterface* Current = Piece->GetMaterial(0);
		const UMaterialInstanceDynamic* Instance = Cast<UMaterialInstanceDynamic>(Current);
		const UMaterialInterface* Source = Instance ? Instance->Parent.Get() : Current;
		if (Source && Source != Wanted && Source->GetFName() == OldFlatName)
		{
			Piece->SetMaterial(0, Wanted);
		}
	}
}

void AChaosImpactVersusStage::BuildDetailPass()
{
	// ---- Meshes and materials -------------------------------------------------------------------------------------------
	static ConstructorHelpers::FObjectFinder<UStaticMesh> DtCylinderAsset(TEXT("/Game/LevelPrototyping/Meshes/SM_Cylinder.SM_Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> DtConeAsset(TEXT("/Engine/BasicShapes/Cone.Cone"));
	// (SM_Cylinder: 100 across, 100 high, base at 0. Cone: 100 across, 100 high, about its middle.)
	UStaticMesh* const RoundMesh = DtCylinderAsset.Succeeded() ? DtCylinderAsset.Object.Get() : nullptr;
	UStaticMesh* const PointMesh = DtConeAsset.Succeeded() ? DtConeAsset.Object.Get() : nullptr;

	const auto DtFind = [](const TCHAR* InFolder, const TCHAR* InAsset) -> UMaterialInterface*
	{
		ConstructorHelpers::FObjectFinder<UMaterialInterface> Found(*FString::Printf(TEXT("%s/%s.%s"), InFolder, InAsset, InAsset));
		return Found.Succeeded() ? Found.Object.Get() : nullptr;
	};
	const TCHAR* const KitFolder = TEXT("/Game/ChaosImpact/Versus/Kit");
	UMaterialInterface* const PaintWhite = DtFind(KitFolder, TEXT("MI_CI_PaintWhite"));
	UMaterialInterface* const PaintCyan = DtFind(KitFolder, TEXT("MI_CI_PaintCyan"));
	UMaterialInterface* const PaintYellow = DtFind(KitFolder, TEXT("MI_CI_PaintYellow"));
	UMaterialInterface* const PaintCoral = DtFind(KitFolder, TEXT("MI_CI_PaintCoral"));
	UMaterialInterface* const GlossBlack = DtFind(KitFolder, TEXT("MI_CI_LacquerBlack"));
	UMaterialInterface* const TileNavy = DtFind(KitFolder, TEXT("MI_CI_TileNavy"));
	UMaterialInterface* const PavingDark = DtFind(KitFolder, TEXT("MI_CI_PavingDark"));
	UMaterialInterface* const NeonCyan = DtFind(KitFolder, TEXT("MI_CI_CrystalCyan"));
	UMaterialInterface* const NeonPink = DtFind(KitFolder, TEXT("MI_CI_CrystalPink"));
	UMaterialInterface* const NeonGold = DtFind(KitFolder, TEXT("MI_CI_CrystalGold"));
	UMaterialInterface* const NeonViolet = DtFind(KitFolder, TEXT("MI_CI_CrystalViolet"));
	UMaterialInterface* const LampWarm = DtFind(KitFolder, TEXT("MI_CI_PaperWarm"));
	UMaterialInterface* const StandConcrete = DtFind(TEXT("/Game/ChaosImpact/Versus/Splash"), TEXT("M_CI_Concrete"));

	// ---- Helpers --------------------------------------------------------------------------------------------------------
	// A point of the east quarter turned into another quarter (0 east, 1 north, 2 west, 3 south).
	const auto DtTurn = [](const FVector& InEast, const int32 InQuarter)
	{
		return InEast.RotateAngleAxis(90.0f * InQuarter, FVector::UpVector);
	};
	// A box that blocks nothing (the stage's own CreateBlock with bCollision false: no collision, no shadow).
	const auto DtBox = [this](const FString& InName, UMaterialInterface* InMat, const FVector& InAt, const FVector& InDim, const float InYaw,
		const float InPitch)
	{
		UStaticMeshComponent* Made = CreateBlock(FName(*InName), InAt, InDim, FRotator(InPitch, InYaw, 0.0f), false);
		Made->SetCanEverAffectNavigation(false);
		if (InMat)
		{
			Made->SetMaterial(0, InMat);
		}
	};
	// The same box in all four quarters ("<base>_Q0..3").
	const auto DtQuad = [&DtBox, &DtTurn](const FString& InBase, UMaterialInterface* InMat, const FVector& InAt, const FVector& InDim, const float InYaw,
		const float InPitch)
	{
		for (int32 Turned = 0; Turned < 4; ++Turned)
		{
			DtBox(FString::Printf(TEXT("%s_Q%d"), *InBase, Turned), InMat, DtTurn(InAt, Turned), InDim, InYaw + 90.0f * Turned, InPitch);
		}
	};
	// Paint on a surface at height InSurface: InLenX x InLenY about InSpot (its Z is not used), from just over the surface
	// up to InTop over it.
	const auto DtMark = [&DtBox](const FString& InName, UMaterialInterface* InMat, const FVector& InSpot, const float InLenX, const float InLenY,
		const float InSurface, const float InTop, const float InYaw)
	{
		DtBox(InName, InMat, FVector(InSpot.X, InSpot.Y, InSurface + (InTop + 0.2f) * 0.5f), FVector(InLenX, InLenY, InTop - 0.2f), InYaw, 0.0f);
	};
	const auto DtMark4 = [&DtMark, &DtTurn](const FString& InBase, UMaterialInterface* InMat, const FVector& InSpot, const float InLenX, const float InLenY,
		const float InSurface, const float InTop, const float InYaw)
	{
		for (int32 Turned = 0; Turned < 4; ++Turned)
		{
			DtMark(FString::Printf(TEXT("%s_Q%d"), *InBase, Turned), InMat, DtTurn(InSpot, Turned), InLenX, InLenY, InSurface, InTop,
				InYaw + 90.0f * Turned);
		}
	};
	// A painted band all round the middle between InInner and InOuter: one strip per side, each running on round one
	// corner (a pinwheel), so no two overlap.
	const auto DtFrame = [&DtMark4](const FString& InBase, UMaterialInterface* InMat, const float InInner, const float InOuter, const float InSurface,
		const float InTop)
	{
		DtMark4(InBase, InMat, FVector((InInner + InOuter) * 0.5f, (InInner - InOuter) * 0.5f, 0.0f), InOuter - InInner, InInner + InOuter, InSurface,
			InTop, 0.0f);
	};
	// A cylinder or cone that blocks nothing.
	const auto DtShape = [this](const FString& InName, UStaticMesh* InMesh, UMaterialInterface* InMat, const FVector& InAt, const FVector& InScale)
	{
		UStaticMeshComponent* Made = CreateDefaultSubobject<UStaticMeshComponent>(FName(*InName));
		Made->SetupAttachment(SceneRoot);
		Made->SetRelativeLocation(InAt);
		Made->SetRelativeScale3D(InScale);
		Made->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Made->SetCastShadow(false);
		Made->SetGenerateOverlapEvents(false);
		Made->SetCanEverAffectNavigation(false);
		Made->bEditableWhenInherited = true;
		if (InMesh)
		{
			Made->SetStaticMesh(InMesh);
		}
		if (InMat)
		{
			Made->SetMaterial(0, InMat);
		}
	};

	// ---- Heights --------------------------------------------------------------------------------------------------------
	// The floor's top is 0 (LaneX/LaneY/CentreCourt reach 1.0-1.3 over it). Paint goes on in layers, each over the last.
	constexpr float PanelTop = 1.7f;	// inlaid plates and bands
	constexpr float LineTop = 2.0f;		// straight court lines
	constexpr float RingTop = 2.3f;		// the emblem's rings (they cross the lines)
	constexpr float MarkTop = 2.6f;		// arrows, start bars, hazard paint, cover plates
	constexpr float LightTop = 2.9f;	// flush lights
	constexpr float DeckTop = 40.0f;	// CentreDeck's top
	constexpr float StepTop = 20.0f;	// DeckStep's top
	constexpr float Ground = -4.0f;		// the apron's top outside the walls

	// ---- The court's border, from the boundary line out to the walls' feet (the walls' inner faces are at 3000) ----------
	DtFrame(TEXT("DtBorderLine"), PaintWhite, 2853.0f, 2867.0f, 0.0f, LineTop);
	DtFrame(TEXT("DtBorderBand"), TileNavy, 2874.0f, 2938.0f, 0.0f, PanelTop);
	DtFrame(TEXT("DtBorderChannel"), GlossBlack, 2942.0f, 2988.0f, 0.0f, PanelTop);
	DtFrame(TEXT("DtBorderGlow"), NeonCyan, 2990.0f, 2999.0f, 0.0f, LightTop);
	for (const float Side : {-1.0f, 1.0f})
	{
		// Cover plates in the cable channel.
		DtMark4(FString::Printf(TEXT("DtGrate%s"), Side > 0.0f ? TEXT("L") : TEXT("R")), PavingDark, FVector(2965.0f, Side * 1650.0f, 0.0f), 38.0f, 130.0f,
			0.0f, MarkTop, 0.0f);
	}

	// ---- The lanes (LaneX/LaneY: 140 wide along the axes; a pillar stands on each at 1630-1870) --------------------------
	for (const float Side : {-1.0f, 1.0f})
	{
		const TCHAR* SideTag = Side > 0.0f ? TEXT("L") : TEXT("R");
		// Edge lines: from the centre court's edge to the pillar's plate, and from the plate to the boundary line.
		DtMark4(FString::Printf(TEXT("DtLaneEdgeIn%s"), SideTag), PaintCyan, FVector(1213.0f, Side * 78.0f, 0.0f), 698.0f, 8.0f, 0.0f, LineTop, 0.0f);
		DtMark4(FString::Printf(TEXT("DtLaneEdgeOut%s"), SideTag), PaintCyan, FVector(2392.0f, Side * 78.0f, 0.0f), 908.0f, 8.0f, 0.0f, LineTop, 0.0f);
		// Chevrons pointing in to the middle (two arms each, meeting on the lane's middle line).
		DtMark4(FString::Printf(TEXT("DtLaneArrowA%s"), SideTag), PaintWhite, FVector(2130.0f, Side * 27.5f, 0.0f), 76.0f, 12.0f, 0.0f, MarkTop, Side * 51.3f);
		DtMark4(FString::Printf(TEXT("DtLaneArrowB%s"), SideTag), PaintWhite, FVector(2330.0f, Side * 27.5f, 0.0f), 76.0f, 12.0f, 0.0f, MarkTop, Side * 51.3f);
		// Flush lights just outside the edge lines.
		for (int32 Quarter = 0; Quarter < 4; ++Quarter)
		{
			DtShape(FString::Printf(TEXT("DtLaneLightA%s_Q%d"), SideTag, Quarter), RoundMesh, NeonCyan, DtTurn(FVector(2230.0f, Side * 104.0f, 0.0f), Quarter),
				FVector(0.24f, 0.24f, LightTop / 100.0f));
			DtShape(FString::Printf(TEXT("DtLaneLightB%s_Q%d"), SideTag, Quarter), RoundMesh, NeonCyan, DtTurn(FVector(2430.0f, Side * 104.0f, 0.0f), Quarter),
				FVector(0.24f, 0.24f, LightTop / 100.0f));
		}
	}
	// A start bar in front of each of the twelve spawn points (2650 out, at 0 and 1300 either way along the wall).
	DtMark4(TEXT("DtStartMid"), PaintWhite, FVector(2590.0f, 0.0f, 0.0f), 12.0f, 110.0f, 0.0f, MarkTop, 0.0f);
	DtMark4(TEXT("DtStartL"), PaintWhite, FVector(2590.0f, 1300.0f, 0.0f), 12.0f, 110.0f, 0.0f, MarkTop, 0.0f);
	DtMark4(TEXT("DtStartR"), PaintWhite, FVector(2590.0f, -1300.0f, 0.0f), 12.0f, 110.0f, 0.0f, MarkTop, 0.0f);

	// ---- The centre: the court's outline and the emblem's rings ---------------------------------------------------------
	DtFrame(TEXT("DtCourtLine"), PaintWhite, 843.0f, 857.0f, 0.0f, LineTop);
	{
		// The outer ring, radius 1420: outside the ball pads on the lanes (1300), inside the bank walls (1504) and pillars (1630).
		constexpr int32 OuterCount = 32;
		constexpr float OuterRadius = 1420.0f;
		const float OuterLength = 2.0f * OuterRadius * FMath::Tan(PI / OuterCount) + 1.0f;
		for (int32 Segment = 0; Segment < OuterCount; ++Segment)
		{
			const float Degrees = (Segment + 0.5f) * 360.0f / OuterCount;
			const float Radians = FMath::DegreesToRadians(Degrees);
			DtMark(FString::Printf(TEXT("DtRing%d"), Segment), PaintWhite, FVector(OuterRadius * FMath::Cos(Radians), OuterRadius * FMath::Sin(Radians), 0.0f),
				OuterLength, 14.0f, 0.0f, RingTop, Degrees + 90.0f);
		}
	}
	{
		// A quarter arc, radius 800, in each corner of the centre court (between the steps, whose corners reach 781).
		constexpr float ArcRadius = 800.0f;
		const float ArcLength = 2.0f * ArcRadius * FMath::Tan(FMath::DegreesToRadians(7.0f)) + 1.0f;
		int32 ArcIndex = 0;
		for (const float Degrees : {31.0f, 45.0f, 59.0f})
		{
			const float Radians = FMath::DegreesToRadians(Degrees);
			DtMark4(FString::Printf(TEXT("DtArc%d"), ArcIndex), PaintCyan, FVector(ArcRadius * FMath::Cos(Radians), ArcRadius * FMath::Sin(Radians), 0.0f),
				ArcLength, 10.0f, 0.0f, RingTop, Degrees + 90.0f);
			++ArcIndex;
		}
	}
	{
		// A lit ring on the deck's top round the centre ball pad.
		constexpr int32 InnerCount = 12;
		constexpr float InnerRadius = 260.0f;
		const float InnerLength = 2.0f * InnerRadius * FMath::Tan(PI / InnerCount) + 1.0f;
		for (int32 Segment = 0; Segment < InnerCount; ++Segment)
		{
			const float Degrees = (Segment + 0.5f) * 360.0f / InnerCount;
			const float Radians = FMath::DegreesToRadians(Degrees);
			DtMark(FString::Printf(TEXT("DtDeckRing%d"), Segment), NeonCyan, FVector(InnerRadius * FMath::Cos(Radians), InnerRadius * FMath::Sin(Radians), 0.0f),
				InnerLength, 10.0f, DeckTop, 1.5f, Degrees + 90.0f);
		}
	}

	// ---- The deck (1000 square, top 40) and its steps (east: x 500-740, y -250..250, top 20) -----------------------------
	DtFrame(TEXT("DtDeckNosing"), PaintWhite, 480.0f, 496.0f, DeckTop, 1.5f);
	DtMark4(TEXT("DtStepNosing"), PaintYellow, FVector(729.0f, 0.0f, 0.0f), 14.0f, 492.0f, StepTop, 1.5f, 0.0f);
	for (const float Side : {-1.0f, 1.0f})
	{
		// Under-glow at the deck's foot where no step stands against it.
		DtMark4(FString::Printf(TEXT("DtDeckGlow%s"), Side > 0.0f ? TEXT("L") : TEXT("R")), NeonCyan, FVector(505.0f, Side * 377.0f, 0.0f), 8.0f, 246.0f, 0.0f,
			LightTop, 0.0f);
	}
	{
		// Hazard hatch on the floor in front of each step (between the step's face at 740 and the court line at 843).
		int32 HatchIndex = 0;
		for (const float Along : {-150.0f, -50.0f, 50.0f, 150.0f})
		{
			DtMark4(FString::Printf(TEXT("DtStepHatch%d"), HatchIndex), PaintYellow, FVector(793.0f, Along, 0.0f), 100.0f, 14.0f, 0.0f, MarkTop, 45.0f);
			++HatchIndex;
		}
	}

	// ---- The L shelters (north-east corner: ShelterX 620x60x210 at (1830, 1550), ShelterY 60x620x210 at (1550, 1830)) ----
	// (Turning the north-east corner's pair by quarters gives every corner's pair.)
	DtQuad(TEXT("DtShelterKickX"), GlossBlack, FVector(1830.0f, 1550.0f, 7.0f), FVector(626.0f, 66.0f, 14.0f), 0.0f, 0.0f);
	DtQuad(TEXT("DtShelterKickY"), GlossBlack, FVector(1550.0f, 1830.0f, 7.0f), FVector(66.0f, 626.0f, 14.0f), 0.0f, 0.0f);
	DtQuad(TEXT("DtShelterCapX"), GlossBlack, FVector(1830.0f, 1550.0f, 212.0f), FVector(624.0f, 64.0f, 4.0f), 0.0f, 0.0f);
	DtQuad(TEXT("DtShelterCapY"), GlossBlack, FVector(1550.0f, 1830.0f, 212.0f), FVector(64.0f, 624.0f, 4.0f), 0.0f, 0.0f);
	DtQuad(TEXT("DtShelterNeonX"), NeonCyan, FVector(1830.0f, 1550.0f, 214.75f), FVector(570.0f, 10.0f, 1.5f), 0.0f, 0.0f);
	DtQuad(TEXT("DtShelterNeonY"), NeonCyan, FVector(1550.0f, 1830.0f, 214.75f), FVector(10.0f, 570.0f, 1.5f), 0.0f, 0.0f);
	// The shelter's bay: an L line on the floor 110 inside the walls' inner faces (1580).
	DtMark4(TEXT("DtBayX"), PaintWhite, FVector(1912.5f, 1690.0f, 0.0f), 455.0f, 10.0f, 0.0f, LineTop, 0.0f);
	DtMark4(TEXT("DtBayY"), PaintWhite, FVector(1690.0f, 1915.0f, 0.0f), 10.0f, 450.0f, 0.0f, LineTop, 0.0f);
	// Two marker cones left in the L's inner corner.
	for (int32 Quarter = 0; Quarter < 4; ++Quarter)
	{
		DtShape(FString::Printf(TEXT("DtConeA_Q%d"), Quarter), PointMesh, PaintCoral, DtTurn(FVector(1622.0f, 1655.0f, 15.0f), Quarter), FVector(0.26f, 0.26f, 0.3f));
		DtShape(FString::Printf(TEXT("DtConeB_Q%d"), Quarter), PointMesh, PaintCoral, DtTurn(FVector(1655.0f, 1622.0f, 15.0f), Quarter), FVector(0.26f, 0.26f, 0.3f));
	}

	// ---- The bank walls (north-east: 620x46x180 at (1080, 1080), yaw -45) ------------------------------------------------
	DtMark4(TEXT("DtBankPlinth"), TileNavy, FVector(1080.0f, 1080.0f, 0.0f), 700.0f, 120.0f, 0.0f, PanelTop, -45.0f);
	DtQuad(TEXT("DtBankKick"), GlossBlack, FVector(1080.0f, 1080.0f, 7.0f), FVector(626.0f, 52.0f, 14.0f), -45.0f, 0.0f);
	DtQuad(TEXT("DtBankCap"), GlossBlack, FVector(1080.0f, 1080.0f, 182.0f), FVector(624.0f, 50.0f, 4.0f), -45.0f, 0.0f);
	DtQuad(TEXT("DtBankNeon"), NeonPink, FVector(1080.0f, 1080.0f, 184.75f), FVector(560.0f, 10.0f, 1.5f), -45.0f, 0.0f);

	// ---- The pillars (east: 240x240x260 at (1750, 0)) -------------------------------------------------------------------
	// (Named "Pillar<side>_Dt...": クラッシュボール hides PillarE/PillarW by name prefix, and these go with them.)
	DtMark4(TEXT("DtPillarPlate"), TileNavy, FVector(1750.0f, 0.0f, 0.0f), 360.0f, 360.0f, 0.0f, PanelTop, 0.0f);
	{
		const TCHAR* const PillarSides[] = {TEXT("E"), TEXT("N"), TEXT("W"), TEXT("S")};
		for (int32 Quarter = 0; Quarter < 4; ++Quarter)
		{
			const float QuarterYaw = 90.0f * Quarter;
			const FVector PillarAt = DtTurn(FVector(1750.0f, 0.0f, 0.0f), Quarter);
			DtBox(FString::Printf(TEXT("Pillar%s_DtFoot"), PillarSides[Quarter]), GlossBlack, PillarAt + FVector(0.0f, 0.0f, 8.0f), FVector(252.0f, 252.0f, 16.0f),
				QuarterYaw, 0.0f);
			DtBox(FString::Printf(TEXT("Pillar%s_DtBand"), PillarSides[Quarter]), NeonGold, PillarAt + FVector(0.0f, 0.0f, 200.0f), FVector(246.0f, 246.0f, 10.0f),
				QuarterYaw, 0.0f);
			DtBox(FString::Printf(TEXT("Pillar%s_DtCap"), PillarSides[Quarter]), GlossBlack, PillarAt + FVector(0.0f, 0.0f, 262.0f), FVector(248.0f, 248.0f, 4.0f),
				QuarterYaw, 0.0f);
			DtBox(FString::Printf(TEXT("Pillar%s_DtTopLight"), PillarSides[Quarter]), NeonGold, PillarAt + FVector(0.0f, 0.0f, 264.75f),
				FVector(120.0f, 120.0f, 1.5f), QuarterYaw, 0.0f);
		}
	}

	// ---- The low covers (east: 380x80x95 at (2300, -750); the others are that one turned by quarters) --------------------
	DtQuad(TEXT("DtLowKick"), GlossBlack, FVector(2300.0f, -750.0f, 6.0f), FVector(386.0f, 86.0f, 12.0f), 0.0f, 0.0f);
	DtQuad(TEXT("DtLowLid"), GlossBlack, FVector(2300.0f, -750.0f, 96.5f), FVector(384.0f, 84.0f, 3.0f), 0.0f, 0.0f);
	DtQuad(TEXT("DtLowNeon"), NeonViolet, FVector(2300.0f, -750.0f, 98.75f), FVector(330.0f, 10.0f, 1.5f), 0.0f, 0.0f);

	// ---- The warp pads' corners (a pad 720 across at (2400, 2400)): keep-clear bars across the four corners of its bay ---
	{
		int32 BayIndex = 0;
		for (const float Along : {-1.0f, 1.0f})
		{
			for (const float Across : {-1.0f, 1.0f})
			{
				DtMark4(FString::Printf(TEXT("DtWarpBay%d"), BayIndex), PaintYellow, FVector(2400.0f + Along * 370.0f, 2400.0f + Across * 370.0f, 0.0f), 170.0f,
					14.0f, 0.0f, MarkTop, Along * Across > 0.0f ? -45.0f : 45.0f);
				++BayIndex;
			}
		}
	}

	// ---- Outside the play square -----------------------------------------------------------------------------------------
	// (バトルロイヤル puts away every part that reaches past the walls, so all of this makes way for its ground by itself.)
	// Paved ground from the floor's edge out to 7400, a little under the floor's top: one slab per side, a pinwheel.
	DtQuad(TEXT("DtApron"), PavingDark, FVector(5200.0f, -2200.0f, Ground - 10.0f), FVector(4400.0f, 10400.0f, 20.0f), 0.0f, 0.0f);
	// A low parapet 900 out from the edge, with plain colour boards on its arena side.
	DtQuad(TEXT("DtParapet"), GlossBlack, FVector(3915.0f, 0.0f, (110.0f + Ground) * 0.5f), FVector(30.0f, 4800.0f, 110.0f - Ground), 0.0f, 0.0f);
	DtQuad(TEXT("DtBannerMid"), PaintCoral, FVector(3897.0f, 0.0f, 55.0f), FVector(6.0f, 1300.0f, 80.0f), 0.0f, 0.0f);
	DtQuad(TEXT("DtBannerL"), PaintCyan, FVector(3897.0f, 1500.0f, 55.0f), FVector(6.0f, 1300.0f, 80.0f), 0.0f, 0.0f);
	DtQuad(TEXT("DtBannerR"), PaintCyan, FVector(3897.0f, -1500.0f, 55.0f), FVector(6.0f, 1300.0f, 80.0f), 0.0f, 0.0f);
	// The stand behind it: three tiers, each 260 deep and 90 higher than the last, a seat board along each one's front.
	for (int32 Tier = 0; Tier < 3; ++Tier)
	{
		const float TierFront = 3950.0f + 260.0f * Tier;
		const float TierTop = 100.0f + 90.0f * Tier;
		DtQuad(FString::Printf(TEXT("DtTier%d"), Tier), StandConcrete, FVector(TierFront + 130.0f, 0.0f, (TierTop + Ground) * 0.5f),
			FVector(260.0f, 4800.0f, TierTop - Ground), 0.0f, 0.0f);
		DtQuad(FString::Printf(TEXT("DtSeat%d"), Tier), Tier == 1 ? PaintCoral : PaintCyan, FVector(TierFront + 70.0f, 0.0f, TierTop + 5.0f),
			FVector(90.0f, 4600.0f, 10.0f), 0.0f, 0.0f);
	}
	// A scoreboard's frame behind the stand: a post, the frame on it and a blank screen on its arena side.
	DtQuad(TEXT("DtBoardPost"), GlossBlack, FVector(4830.0f, 0.0f, (696.0f + Ground) * 0.5f), FVector(80.0f, 200.0f, 696.0f - Ground), 0.0f, 0.0f);
	DtQuad(TEXT("DtBoardFrame"), GlossBlack, FVector(4830.0f, 0.0f, 880.0f), FVector(70.0f, 1500.0f, 520.0f), 0.0f, 0.0f);
	DtQuad(TEXT("DtBoardScreen"), TileNavy, FVector(4792.0f, 0.0f, 880.0f), FVector(6.0f, 1380.0f, 400.0f), 0.0f, 0.0f);
	// A floodlight mast at each corner, 1350 out from both edges: a 15 m pole, its head tilted in over the court and the
	// lamp panel on the head's inner face.
	{
		constexpr float MastPitch = 25.0f;
		const FVector MastHead(4350.0f, 4350.0f, 1560.0f);
		const FVector MastOut = FRotator(MastPitch, 45.0f, 0.0f).Vector();
		for (int32 Quarter = 0; Quarter < 4; ++Quarter)
		{
			DtShape(FString::Printf(TEXT("DtMastPole_Q%d"), Quarter), RoundMesh, GlossBlack, DtTurn(FVector(4350.0f, 4350.0f, Ground), Quarter),
				FVector(0.4f, 0.4f, (1500.0f - Ground) / 100.0f));
		}
		DtQuad(TEXT("DtMastHead"), GlossBlack, MastHead, FVector(60.0f, 420.0f, 240.0f), 45.0f, MastPitch);
		DtQuad(TEXT("DtMastLamp"), LampWarm, MastHead - MastOut * 33.0f, FVector(6.0f, 380.0f, 200.0f), 45.0f, MastPitch);
	}
}

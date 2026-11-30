#include "ChaosImpactWorldMap.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "ChaosImpactEase.h"

#include "ChaosImpactBallTypes.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactHints.h"
#include "ChaosImpactLoadingScreen.h"
#include "ChaosImpactMenuWidget.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSettings.h"
#include "ChaosImpactSfx.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactWorldMapWidget.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "TextureResource.h"

#include "ChaosImpactWorldMapKit.h"

using namespace ChaosImpactMapKit;

AChaosImpactWorldMap::AChaosImpactWorldMap()
{
	PrimaryActorTick.bCanEverTick = true;
	// After the player has moved: the paths hold them, then the camera follows.
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

AChaosImpactWorldMap* AChaosImpactWorldMap::Find(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<AChaosImpactWorldMap> It(const_cast<UWorld*>(World)); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

void AChaosImpactWorldMap::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	// A preview in the editor (the game builds it at the start of play).
	if (GetWorld() && !GetWorld()->IsGameWorld())
	{
		Build();
	}
}

void AChaosImpactWorldMap::BeginPlay()
{
	Super::BeginPlay();
	Progress = UChaosImpactSoloProgress::Load();
	Build();
	ApplyProgress(true);
	// Everything here already cleared: no fog at all.
	FullClear = bComplete ? 1.0f : 0.0f;
	// (Come by the road: the fog clears once the player has run in along it, UpdateArrival.)
	const bool bByRoad = ChaosImpactSolo::IsRoadEnd(FCString::Atoi(GetWorld()->URL.GetOption(TEXT("CIMapAt="), TEXT("0"))));
	if (RevealQueue.Num() && !bByRoad)
	{
		RevealStep = ERevealStep::Wait;
		RevealTime = 0.0f;
		RevealStartedAt = FPlatformTime::Seconds();
		const int32 Last = Progress ? Progress->LastNode : 0;
		if (Last > 0 && ChaosImpactSolo::GetPlaceInWorld(Last) == ChaosImpactSolo::StagesPerWorld && Progress->IsCleared(Last))
		{
			ShowWorldBanner(ChaosImpactSolo::GetWorld(Last), true);
		}
	}
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		Widget = CreateWidget<UChaosImpactWorldMapWidget>(PC, UChaosImpactWorldMapWidget::StaticClass());
		if (Widget)
		{
			Widget->SetMap(this);
			Widget->AddToViewport(10);
		}
	}
}

void AChaosImpactWorldMap::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Widget)
	{
		Widget->RemoveFromParent();
		Widget = nullptr;
	}
	if (MapCamera)
	{
		MapCamera->Destroy();
		MapCamera = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

// =====================================================================================================================
// Building

void AChaosImpactWorldMap::LoadAssets()
{
	CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	ConeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	const TCHAR* Root = TEXT("/Game/ChaosImpact/solo/WorldMap/Materials/");
	LitMaterial = LoadObject<UMaterialInterface>(nullptr, *(FString(Root) + TEXT("M_CI_MapLit.M_CI_MapLit")));
	GlowMaterial = LoadObject<UMaterialInterface>(nullptr, *(FString(Root) + TEXT("M_CI_MapGlow.M_CI_MapGlow")));
	WaterMaterial = LoadObject<UMaterialInterface>(nullptr, *(FString(Root) + TEXT("M_CI_MapWater.M_CI_MapWater")));
	FogMaterial = LoadObject<UMaterialInterface>(nullptr, *(FString(Root) + TEXT("M_CI_MapFog.M_CI_MapFog")));
	CloudSeaMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/ChaosImpact/solo/Stage2/Materials/M_CI_CloudSea.M_CI_CloudSea"));
	TextMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultTextMaterialOpaque.DefaultTextMaterialOpaque"));
}

void AChaosImpactWorldMap::ClearBuilt()
{
	for (USceneComponent* Part : Built)
	{
		if (IsValid(Part))
		{
			Part->DestroyComponent();
		}
	}
	Built.Reset();
	MidCache.Reset();
	FogMaterials.Reset();
	FogSheets.Reset();
	Birds.Reset();
	BirdGround.Reset();
	Nodes.Reset();
	Edges.Reset();
}


TArray<FVector> AChaosImpactWorldMap::CurveBetween(const FVector2D& A, const FVector2D& B, const float Bend) const
{
	const FVector2D Dir = (B - A).GetSafeNormal();
	const FVector2D Side(-Dir.Y, Dir.X);
	const FVector2D Control = (A + B) * 0.5 + Side * Bend * 2.0f;
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(FVector2D::Distance(A, B) / 110.0f), 4, 40);
	TArray<FVector> Points;
	for (int32 S = 0; S <= Steps; ++S)
	{
		const float T = static_cast<float>(S) / Steps;
		const FVector2D P = A * FMath::Square(1.0f - T) + Control * (2.0f * T * (1.0f - T)) + B * FMath::Square(T);
		Points.Add(FVector(P.X, P.Y, 0.0));
	}
	return Points;
}

void AChaosImpactWorldMap::Build()
{
	ClearBuilt();
	LoadAssets();
	if (!CubeMesh || !LitMaterial || !GlowMaterial)
	{
		UE_LOG(LogTemp, Warning, TEXT("World map: its meshes or materials are missing"));
		return;
	}
	MakeLayout();
	BuildBoard();
	BuildPaths();
	BuildNodes();
	BuildScenery();
	BuildFog();
}

UMaterialInstanceDynamic* AChaosImpactWorldMap::Mid(UMaterialInterface* Base, const FLinearColor& Color, const float Extra)
{
	if (!Base)
	{
		return nullptr;
	}
	const FString Key = FString::Printf(TEXT("%s_%.3f_%.3f_%.3f_%.2f"), *Base->GetName(), Color.R, Color.G, Color.B, Extra);
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = MidCache.Find(Key))
	{
		return *Found;
	}
	UMaterialInstanceDynamic* Made = UMaterialInstanceDynamic::Create(Base, this);
	Made->SetVectorParameterValue(TEXT("Color"), Color);
	if (Extra >= 0.0f)
	{
		Made->SetScalarParameterValue(Base == GlowMaterial ? TEXT("Intensity") : TEXT("Emission"), Extra);
	}
	MidCache.Add(Key, Made);
	return Made;
}

void AChaosImpactWorldMap::Own(USceneComponent* Part, const int32 Node)
{
	Built.Add(Part);
	if (Node != 0)
	{
		const int32 Index = NodeIndex(Node);
		if (Nodes.IsValidIndex(Index))
		{
			Nodes[Index].Parts.Add(Part);
		}
	}
}

UStaticMeshComponent* AChaosImpactWorldMap::AddMesh(UStaticMesh* Mesh, const FVector& Location, const FRotator& Rotation,
	const FVector& Scale, UMaterialInterface* Material, const int32 Node, const bool bCollide)
{
	if (bCheckScenery && Location.Z < 380.0f && Location.Z > -40.0f && !IsClearOfPaths(FVector2D(Location), 125.0f))
	{
		++SceneryOverlaps;
		UE_LOG(LogTemp, Warning, TEXT("WORLDMAP %d scenery on a road: %s at %s (scale %s)"), MapIndex, Mesh ? *Mesh->GetName() : TEXT("?"),
			*Location.ToCompactString(), *Scale.ToCompactString());
	}
	UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	Part->SetupAttachment(RootComponent);
	Part->SetStaticMesh(Mesh);
	Part->SetRelativeLocationAndRotation(Location, Rotation);
	Part->SetRelativeScale3D(Scale);
	if (Material)
	{
		for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
		{
			Part->SetMaterial(Slot, Material);
		}
	}
	Part->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	Part->SetCanEverAffectNavigation(false);
	Part->RegisterComponent();
	Own(Part, Node);
	return Part;
}

UStaticMeshComponent* AChaosImpactWorldMap::AddBlock(const FVector& Center, const FVector& Size, const FLinearColor& Color,
	const int32 Node, const float Yaw)
{
	return AddMesh(CubeMesh, Center, FRotator(0.0f, Yaw, 0.0f), Size / 100.0f, Mid(LitMaterial, Color), Node);
}

UStaticMeshComponent* AChaosImpactWorldMap::AddShape(UStaticMesh* Mesh, const FVector& Location, const FVector& Scale,
	const FLinearColor& Color, const int32 Node, const FRotator& Rotation, const bool bGlow, const float GlowIntensity)
{
	return AddMesh(Mesh, Location, Rotation, Scale, bGlow ? Mid(GlowMaterial, Color, GlowIntensity) : Mid(LitMaterial, Color), Node);
}

UProceduralMeshComponent* AChaosImpactWorldMap::AddProc(const FString& Name, const int32 Node, UMaterialInterface* Material,
	const bool bCollide)
{
	UProceduralMeshComponent* Part = NewObject<UProceduralMeshComponent>(this, NAME_None, RF_Transient);
	Part->SetupAttachment(RootComponent);
	Part->bUseComplexAsSimpleCollision = true;
	Part->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	Part->SetCanEverAffectNavigation(false);
	Part->RegisterComponent();
	if (Material)
	{
		Part->SetMaterial(0, Material);
	}
	Own(Part, Node);
	return Part;
}

UProceduralMeshComponent* AChaosImpactWorldMap::AddSlab(const TArray<FVector2D>& Outline, const float Top, const float Thickness,
	const float Bevel, const FLinearColor& TopColor, const FLinearColor& SideColor, const int32 Node, const bool bCollide,
	UMaterialInterface* Material)
{
	TArray<FVector2D> Outer = Outline;
	if (MapArea(Outer) < 0.0)
	{
		Algo::Reverse(Outer);
	}
	const TArray<FVector2D> Inner = Bevel > 0.0f ? MapInset(Outer, Bevel) : Outer;
	FMapMesh M;
	TArray<int32> Tris;
	MapTriangulate(Inner, Tris);
	for (int32 I = 0; I + 2 < Tris.Num(); I += 3)
	{
		M.Tri(FVector(Inner[Tris[I]], Top), FVector(Inner[Tris[I + 1]], Top), FVector(Inner[Tris[I + 2]], Top), FVector::UpVector, TopColor);
	}
	const float Shoulder = Top - Bevel * 0.7f;
	const float Bottom = Top - Thickness;
	const FLinearColor Rim = MapScale(TopColor, 1.18f);
	const FLinearColor Low = MapScale(SideColor, 0.55f);
	for (int32 I = 0; I < Outer.Num(); ++I)
	{
		const int32 J = (I + 1) % Outer.Num();
		const FVector2D Along = (Outer[J] - Outer[I]).GetSafeNormal();
		const FVector Out(Along.Y, -Along.X, 0.0);
		if (Bevel > 0.0f)
		{
			M.Quad(FVector(Inner[I], Top), FVector(Inner[J], Top), FVector(Outer[J], Shoulder), FVector(Outer[I], Shoulder),
				(Out * 0.55 + FVector::UpVector * 0.85).GetSafeNormal(), Rim);
		}
		M.Quad(FVector(Outer[I], Shoulder), FVector(Outer[J], Shoulder), FVector(Outer[J], Bottom), FVector(Outer[I], Bottom), Out,
			SideColor, SideColor, Low, Low);
	}
	UProceduralMeshComponent* Part = AddProc(TEXT("Slab"), Node, Material ? Material : Mid(LitMaterial, FLinearColor::White), bCollide);
	Part->CreateMeshSection_LinearColor(0, M.V, M.T, M.N, M.UV, M.C, TArray<FProcMeshTangent>(), bCollide);
	return Part;
}

UTextRenderComponent* AChaosImpactWorldMap::AddText(const FString& Text, const FVector& Location, const FRotator& Rotation,
	const float Size, const FLinearColor& Color, const int32 Node)
{
	UTextRenderComponent* Part = NewObject<UTextRenderComponent>(this, NAME_None, RF_Transient);
	Part->SetupAttachment(RootComponent);
	Part->SetText(FText::FromString(Text));
	Part->SetWorldSize(Size);
	Part->SetHorizontalAlignment(EHTA_Center);
	Part->SetVerticalAlignment(EVRTA_TextCenter);
	Part->SetTextRenderColor(Color.ToFColor(true));
	if (TextMaterial)
	{
		Part->SetTextMaterial(TextMaterial);
	}
	Part->SetRelativeLocationAndRotation(Location, Rotation);
	Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Part->RegisterComponent();
	Own(Part, Node);
	return Part;
}

UPointLightComponent* AChaosImpactWorldMap::AddLight(const FVector& Location, const FLinearColor& Color, const float Intensity,
	const float Radius, const int32 Node)
{
	UPointLightComponent* Part = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
	Part->SetupAttachment(RootComponent);
	Part->SetMobility(EComponentMobility::Movable);
	Part->SetRelativeLocation(Location);
	Part->SetIntensityUnits(ELightUnits::Candelas);
	Part->SetIntensity(Intensity);
	Part->SetLightColor(Color);
	Part->SetAttenuationRadius(Radius);
	Part->SetCastShadows(false);
	Part->SetSourceRadius(30.0f);
	Part->RegisterComponent();
	Own(Part, Node);
	return Part;
}

TArray<FVector2D> AChaosImpactWorldMap::Blob(const FVector2D& Center, const FVector2D& Radius, const int32 Points, const float Jitter,
	const float Seed)
{
	TArray<FVector2D> Out;
	for (int32 I = 0; I < Points; ++I)
	{
		const float Angle = 2.0f * PI * I / Points;
		const float Noise = FMath::Frac(FMath::Sin((I + 1) * 12.9898f + Seed * 78.233f) * 43758.5453f);
		const float Scale = 1.0f - Jitter * Noise;
		Out.Add(Center + FVector2D(FMath::Cos(Angle) * Radius.X, FMath::Sin(Angle) * Radius.Y) * Scale);
	}
	return Out;
}

TArray<FVector2D> AChaosImpactWorldMap::HullAround(const TArray<FVector2D>& Points, const float Radius, const float Jitter, const float Seed)
{
	TArray<FVector2D> Cloud;
	for (const FVector2D& P : Points)
	{
		for (int32 I = 0; I < 24; ++I)
		{
			const float Angle = 2.0f * PI * I / 24;
			Cloud.Add(P + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
		}
	}
	Cloud.Sort([](const FVector2D& A, const FVector2D& B) { return A.X < B.X || (A.X == B.X && A.Y < B.Y); });
	TArray<FVector2D> Hull;
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		const int32 Start = Hull.Num();
		for (int32 K = 0; K < Cloud.Num(); ++K)
		{
			const FVector2D& P = Pass == 0 ? Cloud[K] : Cloud[Cloud.Num() - 1 - K];
			while (Hull.Num() >= Start + 2 && MapCross(Hull.Last() - Hull[Hull.Num() - 2], P - Hull.Last()) <= 0.0)
			{
				Hull.Pop();
			}
			Hull.Add(P);
		}
		Hull.Pop();
	}
	// Even edges, then a broken edge (like the logo's shards).
	TArray<FVector2D> Out;
	for (int32 I = 0; I < Hull.Num(); ++I)
	{
		const FVector2D A = Hull[I];
		const FVector2D B = Hull[(I + 1) % Hull.Num()];
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(FVector2D::Distance(A, B) / 240.0f));
		for (int32 S = 0; S < Steps; ++S)
		{
			const FVector2D P = FMath::Lerp(A, B, static_cast<double>(S) / Steps);
			const int32 Index = Out.Num();
			const float Noise = FMath::Frac(FMath::Sin((Index + 1) * 12.9898f + Seed * 78.233f) * 43758.5453f);
			const FVector2D Along = (B - A).GetSafeNormal();
			const FVector2D Outward(Along.Y, -Along.X);
			Out.Add(P + Outward * (Noise - 0.5f) * Jitter * 2.0f);
		}
	}
	return Out;
}


void AChaosImpactWorldMap::BuildPaths()
{
	const FTheme& Theme = GetTheme();
	const FLinearColor Border = Theme.RoadEdge;
	const FLinearColor Dash = Theme.RoadDash;
	for (FEdge& Edge : Edges)
	{
		const double Length = MapLength(Edge.Points);
		// A dark road edged on the board, dashes of light along it (from pedestal to pedestal).
		FMapMesh Road;
		MapStrip(Road, Edge.Points, 0.0, Length, 240.0f, PathTop - 1.0f, 6.0f, Border);
		UProceduralMeshComponent* RoadPart = AddProc(TEXT("Road"), 0, Mid(LitMaterial, FLinearColor::White), false);
		RoadPart->CreateMeshSection_LinearColor(0, Road.V, Road.T, Road.N, Road.UV, Road.C, TArray<FProcMeshTangent>(), false);
		Edge.Parts.Add(RoadPart);
		FMapMesh Dashes;
		constexpr double On = 70.0;
		constexpr double Off = 55.0;
		for (double At = NodeRadius; At + On < Length - NodeRadius; At += On + Off)
		{
			MapStrip(Dashes, Edge.Points, At, At + On, 70.0f, PathTop + 0.6f, 2.0f, FLinearColor::White);
		}
		if (Dashes.V.Num())
		{
			UProceduralMeshComponent* DashPart = AddProc(TEXT("Dashes"), 0, Mid(GlowMaterial, Dash, Theme.DashGlow), false);
			DashPart->CreateMeshSection_LinearColor(0, Dashes.V, Dashes.T, Dashes.N, Dashes.UV, Dashes.C, TArray<FProcMeshTangent>(), false);
			Edge.Parts.Add(DashPart);
		}
	}
}

void AChaosImpactWorldMap::BuildNodes()
{
	const bool bDark = IsDark();
	for (FNode& Node : Nodes)
	{
		if (ChaosImpactSolo::IsRoadEnd(Node.Id))
		{
			BuildRoadEnd(Node);
			continue;
		}
		const FChaosImpactSoloStageInfo* Info = ChaosImpactSolo::FindStage(Node.Id);
		const EChaosImpactSoloStageKind Kind = Info ? Info->Kind : EChaosImpactSoloStageKind::Normal;
		const bool bGate = Kind == EChaosImpactSoloStageKind::Gate;
		const bool bBig = Kind == EChaosImpactSoloStageKind::Boss || Kind == EChaosImpactSoloStageKind::Story;
		const float Radius = NodeRadius;
		const FVector At(Node.At, 0.0f);
		// The pedestal: a stepped round stone, its top coloured by the stage's state (see ApplyProgress).
		const FLinearColor Stone = GetTheme().Stone;
		AddSlab(Blob(Node.At, FVector2D(Radius + 40.0f, Radius + 40.0f), 40, 0.0f, 0.0f), 16.0f, 30.0f, 8.0f,
			MapScale(Stone, 0.8f), MapScale(Stone, 0.6f), Node.Id, true);
		Node.Top = AddSlab(Blob(Node.At, FVector2D(Radius, Radius), 40, 0.0f, 0.0f), PedestalTop, 26.0f, 10.0f, FLinearColor::White,
			MapScale(Stone, 0.9f), Node.Id, true, UMaterialInstanceDynamic::Create(LitMaterial, this));
		// A ring of light round its top.
		FMapMesh Ring;
		for (int32 I = 0; I < 48; ++I)
		{
			const float A0 = 2.0f * PI * I / 48;
			const float A1 = 2.0f * PI * (I + 1) / 48;
			const FVector2D D0(FMath::Cos(A0), FMath::Sin(A0));
			const FVector2D D1(FMath::Cos(A1), FMath::Sin(A1));
			const float Z = PedestalTop + 0.8f;
			Ring.Quad(FVector(Node.At + D0 * (Radius - 34.0f), Z), FVector(Node.At + D1 * (Radius - 34.0f), Z),
				FVector(Node.At + D1 * (Radius - 14.0f), Z), FVector(Node.At + D0 * (Radius - 14.0f), Z), FVector::UpVector, FLinearColor::White);
		}
		Node.Ring = AddProc(TEXT("Ring"), Node.Id, UMaterialInstanceDynamic::Create(GlowMaterial, this), false);
		Node.Ring->CreateMeshSection_LinearColor(0, Ring.V, Ring.T, Ring.N, Ring.UV, Ring.C, TArray<FProcMeshTangent>(), false);
		// Its number, lying on top (read from the camera behind and above).
		if (!bGate)
		{
			Node.Number = AddText(ChaosImpactSolo::GetLabel(Node.Id), At + FVector(-60.0f, 0.0f, PedestalTop + 1.2f), FRotator(90.0f, 180.0f, 0.0f),
				88.0f, FLinearColor::White, Node.Id);
		}
		// A crystal floating over it: lit while the stage waits to be played.
		const float CrystalSize = bBig ? 0.9f : 0.62f;
		Node.Crystal = AddMesh(CubeMesh, At + FVector(0.0f, 0.0f, 300.0f), FRotator(45.0f, 0.0f, 35.26f),
			FVector(CrystalSize, CrystalSize, CrystalSize * 1.4f), UMaterialInstanceDynamic::Create(GlowMaterial, this), Node.Id);
		Node.Light = AddLight(At + FVector(0.0f, 0.0f, 320.0f), FLinearColor::White, 40.0f, 900.0f, Node.Id);
		// A flag at its side: the United States' (red, a black ball) until it is cleared, then ours (blue, a gold ball).
		if (!bGate)
		{
			const FVector Pole = At + FVector(-90.0f, -Radius - 30.0f, 0.0f);
			AddShape(CylinderMesh, Pole + FVector(0.0f, 0.0f, 140.0f), FVector(0.07f, 0.07f, 2.8f), FLinearColor(0.75f, 0.75f, 0.78f), Node.Id);
			AddShape(SphereMesh, Pole + FVector(0.0f, 0.0f, 285.0f), FVector(0.16f), FLinearColor(1.0f, 0.8f, 0.2f), Node.Id);
			Node.FlagCloth = AddMesh(CubeMesh, Pole + FVector(0.0f, -62.0f, 238.0f), FRotator::ZeroRotator, FVector(0.04f, 1.2f, 0.78f),
				UMaterialInstanceDynamic::Create(LitMaterial, this), Node.Id);
			Node.FlagBall = AddMesh(SphereMesh, Pole + FVector(-4.0f, -62.0f, 238.0f), FRotator::ZeroRotator, FVector(0.06f, 0.42f, 0.42f),
				UMaterialInstanceDynamic::Create(LitMaterial, this), Node.Id);
		}
		// A padlock for a stage that shows but cannot be played yet.
		Node.Lock.Add(AddShape(CubeMesh, At + FVector(0.0f, 0.0f, 120.0f), FVector(0.9f, 0.5f, 0.75f), FLinearColor(0.35f, 0.34f, 0.38f), Node.Id));
		Node.Lock.Add(AddMesh(CylinderMesh, At + FVector(0.0f, 0.0f, 185.0f), FRotator(0.0f, 0.0f, 90.0f), FVector(0.62f, 0.62f, 0.18f),
			Mid(LitMaterial, FLinearColor(0.55f, 0.55f, 0.6f)), Node.Id));
		Node.Lock.Add(AddShape(SphereMesh, At + FVector(-26.0f, 0.0f, 118.0f), FVector(0.1f, 0.14f, 0.14f), FLinearColor(0.05f, 0.05f, 0.06f), Node.Id));
		// The gates: a great ring standing over the pedestal, the player walks into it.
		if (bGate)
		{
			const FLinearColor GateColor = FLinearColor(0.55f, 0.25f, 1.0f);
			for (int32 I = 0; I < 28; ++I)
			{
				const float Angle = 2.0f * PI * I / 28;
				const FVector Spot = At + FVector(30.0f, FMath::Cos(Angle) * 330.0f, 360.0f + FMath::Sin(Angle) * 330.0f);
				AddMesh(CubeMesh, Spot, FRotator(0.0f, 0.0f, -FMath::RadiansToDegrees(Angle)), FVector(0.5f, 0.82f, 0.42f),
					Mid(LitMaterial, bDark ? FLinearColor(0.12f, 0.1f, 0.14f) : FLinearColor(0.85f, 0.78f, 0.6f)), Node.Id);
				AddMesh(CubeMesh, Spot - FVector(28.0f, 0.0f, 0.0f), FRotator(0.0f, 0.0f, -FMath::RadiansToDegrees(Angle)),
					FVector(0.08f, 0.6f, 0.2f), Mid(GlowMaterial, GateColor, 6.0f), Node.Id);
			}
			AddShape(CylinderMesh, At + FVector(40.0f, 0.0f, 360.0f), FVector(5.8f, 5.8f, 0.04f), FLinearColor(0.35f, 0.12f, 0.8f), Node.Id,
				FRotator(90.0f, 0.0f, 0.0f), true, 1.4f);
			AddLight(At + FVector(-80.0f, 0.0f, 360.0f), GateColor, 120.0f, 1400.0f, Node.Id);
		}
	}
}

void AChaosImpactWorldMap::BuildFog()
{
	if (!FogMaterial || !PlaneMesh)
	{
		return;
	}
	const bool bDark = IsDark();
	const FTheme& Theme = GetTheme();
	const FBox2D Cover = BoardBounds.ExpandBy(FVector2D(7000.0, 7000.0));
	const UWorld* World = GetWorld();
	const bool bGame = World && World->IsGameWorld();
	if (bGame && !FogMask)
	{
		MaskWidth = 160;
		MaskHeight = FMath::Max(32, FMath::RoundToInt(MaskWidth * BoardBounds.GetSize().Y / BoardBounds.GetSize().X));
		FogMask = UTexture2D::CreateTransient(MaskWidth, MaskHeight, PF_B8G8R8A8);
		FogMask->SRGB = true;
		FogMask->Filter = TF_Bilinear;
		FogMask->AddressX = TA_Clamp;
		FogMask->AddressY = TA_Clamp;
		FogMask->UpdateResource();
		MaskPixels.SetNumZeroed(MaskWidth * MaskHeight * 4);
		bMaskDirty = true;
	}
	struct FLayer { float Z; float Density; float Bias; float Scale; float Opacity; };
	const FLayer FogLayers[] = {{60.0f, 1.6f, 0.08f, 1.0f, 0.97f}, {230.0f, 1.4f, -0.08f, 1.35f, 0.9f}, {430.0f, 1.25f, -0.22f, 1.8f, 0.75f}};
	for (int32 L = 0; L < UE_ARRAY_COUNT(FogLayers); ++L)
	{
		UMaterialInstanceDynamic* Fog = UMaterialInstanceDynamic::Create(FogMaterial, this);
		Fog->SetVectorParameterValue(TEXT("BoardMin"), FLinearColor(BoardBounds.Min.X, BoardBounds.Min.Y, 0.0f));
		Fog->SetVectorParameterValue(TEXT("BoardSize"), FLinearColor(BoardBounds.GetSize().X, BoardBounds.GetSize().Y, 0.0f));
		Fog->SetVectorParameterValue(TEXT("FogColor"), Theme.FogColor);
		Fog->SetVectorParameterValue(TEXT("FogShade"), Theme.FogShade);
		Fog->SetVectorParameterValue(TEXT("Drift"), FLinearColor(30.0f + L * 12.0f, 10.0f - L * 8.0f, 5.0f, 0.0f));
		Fog->SetScalarParameterValue(TEXT("Density"), FogLayers[L].Density);
		Fog->SetScalarParameterValue(TEXT("Bias"), FogLayers[L].Bias);
		Fog->SetScalarParameterValue(TEXT("NoiseScale"), FogLayers[L].Scale);
		Fog->SetScalarParameterValue(TEXT("MaxOpacity"), FogLayers[L].Opacity);
		Fog->SetScalarParameterValue(TEXT("Glow"), bDark ? 1.0f : 1.05f);
		if (FogMask)
		{
			Fog->SetTextureParameterValue(TEXT("RevealMask"), FogMask);
		}
		UStaticMeshComponent* Sheet = AddMesh(PlaneMesh, FVector(Cover.GetCenter(), FogLayers[L].Z), FRotator::ZeroRotator,
			FVector(Cover.GetSize().X / 100.0f, Cover.GetSize().Y / 100.0f, 1.0f), Fog);
		Sheet->SetTranslucentSortPriority(10 + L);
		Sheet->SetCastShadow(false);
		// In the editor (no mask yet) the fog is left off, so the board can be seen.
		Sheet->SetVisibility(bGame);
		FogMaterials.Add(Fog);
		FogSheets.Add(Sheet);
	}
}

// =====================================================================================================================
// Scenery

void AChaosImpactWorldMap::AddTree(const FVector2D& At, const float Height, const FLinearColor& Leaves, const int32 Node, const float Seed)
{
	const FVector Base(At, 0.0f);
	AddShape(CylinderMesh, Base + FVector(0.0f, 0.0f, Height * 0.2f), FVector(0.22f, 0.22f, Height * 0.4f / 100.0f),
		FLinearColor(0.32f, 0.2f, 0.11f), Node);
	const float Turn = FMath::Frac(Seed * 0.37f) * 90.0f;
	AddShape(ConeMesh, Base + FVector(0.0f, 0.0f, Height * 0.55f), FVector(Height / 160.0f, Height / 160.0f, Height * 0.6f / 100.0f), Leaves,
		Node, FRotator(0.0f, Turn, 0.0f));
	AddShape(ConeMesh, Base + FVector(0.0f, 0.0f, Height * 0.82f), FVector(Height / 230.0f, Height / 230.0f, Height * 0.42f / 100.0f),
		MapScale(Leaves, 1.18f), Node, FRotator(0.0f, Turn + 30.0f, 0.0f));
}

void AChaosImpactWorldMap::AddBuilding(const FVector2D& At, const FVector& Size, const FLinearColor& Color, const FLinearColor& Windows,
	const int32 Node, const float Yaw)
{
	AddBlock(FVector(At, Size.Z * 0.5f), Size, Color, Node, Yaw);
	AddBlock(FVector(At, Size.Z + 8.0f), FVector(Size.X * 0.7f, Size.Y * 0.7f, 16.0f), MapScale(Color, 1.4f), Node, Yaw);
	// Rows of lit windows on the faces the camera sees (the back, -X, and both sides).
	const FRotator Turn(0.0f, Yaw, 0.0f);
	for (float Z = 60.0f; Z < Size.Z - 30.0f; Z += 70.0f)
	{
		const FVector Back = Turn.RotateVector(FVector(-Size.X * 0.5f - 1.0f, 0.0f, 0.0f));
		AddMesh(CubeMesh, FVector(At, Z) + Back, Turn, FVector(0.02f, Size.Y * 0.0075f, 0.22f), Mid(GlowMaterial, Windows, 2.2f), Node);
		for (const float Side : {-1.0f, 1.0f})
		{
			const FVector Face = Turn.RotateVector(FVector(0.0f, Side * (Size.Y * 0.5f + 1.0f), 0.0f));
			AddMesh(CubeMesh, FVector(At, Z) + Face, Turn, FVector(Size.X * 0.0075f, 0.02f, 0.22f), Mid(GlowMaterial, Windows, 1.6f), Node);
		}
	}
}

void AChaosImpactWorldMap::AddFlagPole(const FVector2D& At, const FLinearColor& Color, const int32 Node, const float Height)
{
	AddShape(CylinderMesh, FVector(At, Height * 0.5f), FVector(0.08f, 0.08f, Height / 100.0f), FLinearColor(0.2f, 0.2f, 0.22f), Node);
	AddBlock(FVector(At + FVector2D(0.0f, -70.0f), Height - 50.0f), FVector(4.0f, 130.0f, 85.0f), Color, Node);
	AddShape(SphereMesh, FVector(At + FVector2D(-4.0f, -70.0f), Height - 50.0f), FVector(0.06f, 0.45f, 0.45f), FLinearColor(0.02f, 0.02f, 0.025f), Node);
}

void AChaosImpactWorldMap::AddCloudPuff(const FVector& At, const float Size, const int32 Node, const FLinearColor& Color)
{
	AddShape(SphereMesh, At, FVector(Size / 100.0f, Size / 100.0f, Size * 0.62f / 100.0f), Color, Node);
	AddShape(SphereMesh, At + FVector(Size * 0.45f, Size * 0.2f, -Size * 0.08f), FVector(Size * 0.7f / 100.0f, Size * 0.7f / 100.0f,
		Size * 0.45f / 100.0f), Color, Node);
	AddShape(SphereMesh, At + FVector(-Size * 0.4f, -Size * 0.25f, -Size * 0.1f), FVector(Size * 0.65f / 100.0f, Size * 0.65f / 100.0f,
		Size * 0.4f / 100.0f), Color, Node);
}

void AChaosImpactWorldMap::AddPillar(const FVector2D& At, const float Height, const float Radius, const FLinearColor& Color, const int32 Node)
{
	AddShape(CylinderMesh, FVector(At, 12.0f), FVector(Radius * 2.6f / 100.0f, Radius * 2.6f / 100.0f, 0.24f), MapScale(Color, 0.85f), Node);
	AddShape(CylinderMesh, FVector(At, Height * 0.5f), FVector(Radius * 2.0f / 100.0f, Radius * 2.0f / 100.0f, Height / 100.0f), Color, Node);
	AddShape(CubeMesh, FVector(At, Height + 10.0f), FVector(Radius * 2.8f / 100.0f, Radius * 2.8f / 100.0f, 0.2f), FLinearColor(1.0f, 0.75f, 0.3f), Node);
}

void AChaosImpactWorldMap::AddSnowTree(const FVector2D& At, const float Height, const int32 Node, const float Seed)
{
	const FVector Base(At, 0.0f);
	const float Turn = FMath::Frac(Seed * 0.37f) * 90.0f;
	const FLinearColor Fir(0.1f, 0.3f, 0.2f);
	const FLinearColor Snow(0.95f, 0.97f, 1.0f);
	AddShape(CylinderMesh, Base + FVector(0.0f, 0.0f, Height * 0.15f), FVector(0.2f, 0.2f, Height * 0.3f / 100.0f), FLinearColor(0.3f, 0.2f, 0.12f), Node);
	// Three tiers of fir, snow lying on each.
	for (int32 Tier = 0; Tier < 3; ++Tier)
	{
		const float Z = Height * (0.4f + Tier * 0.22f);
		const float W = Height * (0.62f - Tier * 0.16f) / 100.0f;
		const float H = Height * (0.42f - Tier * 0.06f) / 100.0f;
		AddShape(ConeMesh, Base + FVector(0.0f, 0.0f, Z), FVector(W, W, H), Fir, Node, FRotator(0.0f, Turn + Tier * 25.0f, 0.0f));
		AddShape(ConeMesh, Base + FVector(0.0f, 0.0f, Z + H * 22.0f), FVector(W * 0.72f, W * 0.72f, H * 0.5f), Snow, Node,
			FRotator(0.0f, Turn + Tier * 25.0f, 0.0f));
	}
}

void AChaosImpactWorldMap::AddSimae(const FVector& At, const float Yaw, const float Scale, const int32 Node)
{
	using namespace ChaosImpactBallTypes;
	USceneComponent* Bird = NewObject<USceneComponent>(this, NAME_None, RF_Transient);
	Bird->SetupAttachment(RootComponent);
	Bird->SetRelativeLocationAndRotation(At, FRotator(0.0f, Yaw, 0.0f));
	Bird->RegisterComponent();
	Own(Bird, Node);
	Birds.Add(Bird);
	BirdGround.Add(At.Z);
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, SimaeAssets::TexturedMaterial);
	UTexture* Texture = LoadObject<UTexture>(nullptr, SimaeAssets::BirdTexture);
	UMaterialInstanceDynamic* Look = Base && Texture ? Mid(Base, FLinearColor::White) : nullptr;
	if (Look)
	{
		Look->SetTextureParameterValue(TEXT("BodyTexture"), Texture);
	}
	for (const TCHAR* Path : {SimaeAssets::BirdBody, SimaeAssets::BirdTail, SimaeAssets::BirdWing, SimaeAssets::BirdEye, SimaeAssets::BirdCrest})
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Path);
		if (!Mesh)
		{
			continue;
		}
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		Part->SetupAttachment(Bird);
		Part->SetStaticMesh(Mesh);
		Part->SetRelativeScale3D(FVector(Scale));
		Part->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		if (Look)
		{
			for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
			{
				Part->SetMaterial(Slot, Look);
			}
		}
		Part->RegisterComponent();
		Own(Part, Node);
	}
}



// =====================================================================================================================
// Progress on the map

int32 AChaosImpactWorldMap::NodeIndex(const int32 Id) const
{
	return Nodes.IndexOfByPredicate([Id](const FNode& Node) { return Node.Id == Id; });
}

TArray<int32> AChaosImpactWorldMap::GetNodeIds() const
{
	TArray<int32> Ids;
	for (const FNode& Node : Nodes)
	{
		Ids.Add(Node.Id);
	}
	return Ids;
}

bool AChaosImpactWorldMap::HasNode(const int32 Id) const
{
	return NodeIndex(Id) != INDEX_NONE;
}

FVector AChaosImpactWorldMap::GetNodeLocation(const int32 Id) const
{
	const int32 Index = NodeIndex(Id);
	return Index == INDEX_NONE ? GetActorLocation() : GetActorTransform().TransformPosition(FVector(Nodes[Index].At, PedestalTop));
}

float AChaosImpactWorldMap::GetNodeReveal(const int32 Id) const
{
	const int32 Index = NodeIndex(Id);
	return Index == INDEX_NONE ? 0.0f : Nodes[Index].Reveal;
}

float AChaosImpactWorldMap::GetRevealSeconds() const
{
	return IsRevealing() ? static_cast<float>(FPlatformTime::Seconds() - RevealStartedAt) : -1.0f;
}

void AChaosImpactWorldMap::ApplyProgress(const bool bAnimate)
{
	if (!Progress)
	{
		return;
	}
	RevealQueue.Reset();
	for (FNode& Node : Nodes)
	{
		const bool bGateHome = ChaosImpactSolo::IsEntrance(Node.Id);
		Node.bRevealed = bGateHome || Progress->IsRevealed(Node.Id);
		const bool bShown = !bAnimate || bGateHome || Progress->Shown.Contains(Node.Id);
		if (!Node.bRevealed)
		{
			Node.Reveal = 0.0f;
		}
		else if (bShown)
		{
			Node.Reveal = 1.0f;
		}
		else if (Node.Reveal < 1.0f)
		{
			Node.Reveal = 0.0f;
			RevealQueue.Add(Node.Id);
		}
		if (!bAnimate && Node.bRevealed)
		{
			Progress->Shown.AddUnique(Node.Id);
		}
	}
	bComplete = IsMapComplete();
	if (!bAnimate || !bComplete)
	{
		FullClear = bComplete ? 1.0f : 0.0f;
	}
	bMaskDirty = true;
	UpdateNodeLook(0.0f);
}

bool AChaosImpactWorldMap::IsMapComplete() const
{
	if (!Progress)
	{
		return false;
	}
	int32 Stages = 0;
	for (const FNode& Node : Nodes)
	{
		const FChaosImpactSoloStageInfo* Info = ChaosImpactSolo::FindStage(Node.Id);
		if (!Info || Info->Kind == EChaosImpactSoloStageKind::Gate)
		{
			continue;
		}
		++Stages;
		if (!Progress->IsCleared(Node.Id))
		{
			return false;
		}
	}
	return Stages > 0;
}

void AChaosImpactWorldMap::UpdateEdgesOpen()
{
	for (FEdge& Edge : Edges)
	{
		const int32 A = NodeIndex(Edge.From);
		const int32 B = NodeIndex(Edge.To);
		const float Shown = FMath::Min(Nodes[A].Reveal, Nodes[B].Reveal);
		Edge.bOpen = Nodes[A].bRevealed && Nodes[B].bRevealed && Shown > 0.5f;
		for (USceneComponent* Part : Edge.Parts)
		{
			if (Part)
			{
				Part->SetVisibility(Shown > 0.2f);
			}
		}
	}
}

void AChaosImpactWorldMap::UpdateNodeLook(const float DeltaSeconds)
{
	const float Time = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	const FTheme& Theme = GetTheme();
	for (FNode& Node : Nodes)
	{
		const bool bVisible = Node.Reveal > 0.01f;
		for (USceneComponent* Part : Node.Parts)
		{
			if (Part)
			{
				Part->SetVisibility(bVisible);
			}
		}
		if (!bVisible || !Progress)
		{
			continue;
		}
		const FChaosImpactSoloStageInfo* Info = ChaosImpactSolo::FindStage(Node.Id);
		const bool bGate = Info && Info->Kind == EChaosImpactSoloStageKind::Gate;
		const bool bCleared = Progress->IsCleared(Node.Id);
		const bool bAvailable = ChaosImpactSolo::IsEntrance(Node.Id) || Progress->IsAvailable(Node.Id);
		const bool bReady = bGate || !ChaosImpactSolo::GetLevelPackage(Node.Id).IsEmpty();
		const bool bBoss = Info && (Info->Kind == EChaosImpactSoloStageKind::Boss || Info->Kind == EChaosImpactSoloStageKind::Story);
		const bool bChallenge = Info && Info->Kind == EChaosImpactSoloStageKind::MiniGame;
		const bool bRoad = ChaosImpactSolo::IsRoadEnd(Node.Id);
		// Colours by state: waiting to be played (fire), cleared (ice and gold), locked (grey), not made yet (dim).
		FLinearColor Glow = bRoad ? (bAvailable ? Theme.RoadDash : FLinearColor(0.3f, 0.3f, 0.34f))
			: bGate ? (bAvailable ? FLinearColor(0.6f, 0.3f, 1.0f) : FLinearColor(0.3f, 0.3f, 0.34f))
			: bCleared ? FLinearColor(0.3f, 0.75f, 1.0f)
			: !bAvailable ? FLinearColor(0.3f, 0.3f, 0.34f)
			: bBoss ? FLinearColor(1.0f, 0.12f, 0.1f)
			: bChallenge ? FLinearColor(0.75f, 0.35f, 1.0f)
			: FLinearColor(1.0f, 0.55f, 0.08f);
		if (bAvailable && !bCleared && !bReady)
		{
			Glow = MapScale(Glow, 0.5f);
		}
		const float Pulse = bAvailable && !bCleared ? 0.75f + 0.25f * FMath::Sin(Time * 3.2f + Node.Id) : 1.0f;
		const FLinearColor TopColor = bRoad ? MapScale(Theme.RoadEdge, 1.6f)
			: bGate ? FLinearColor(0.32f, 0.2f, 0.5f)
			: bCleared ? FLinearColor(0.82f, 0.9f, 1.0f)
			: bAvailable ? Theme.TopOpen
			: FLinearColor(0.32f, 0.31f, 0.33f);
		if (Node.Top)
		{
			if (UMaterialInstanceDynamic* M = Cast<UMaterialInstanceDynamic>(Node.Top->GetMaterial(0)))
			{
				M->SetVectorParameterValue(TEXT("Color"), TopColor);
			}
		}
		if (Node.Ring)
		{
			if (UMaterialInstanceDynamic* M = Cast<UMaterialInstanceDynamic>(Node.Ring->GetMaterial(0)))
			{
				M->SetVectorParameterValue(TEXT("Color"), Glow);
				M->SetScalarParameterValue(TEXT("Intensity"), (bAvailable && !bCleared ? 5.0f : 2.0f) * Pulse);
			}
		}
		if (Node.Number)
		{
			Node.Number->SetTextRenderColor((bCleared ? FLinearColor(0.1f, 0.25f, 0.55f) : bAvailable ? FLinearColor(0.35f, 0.12f, 0.03f)
				: FLinearColor(0.15f, 0.15f, 0.17f)).ToFColor(true));
		}
		if (Node.Crystal)
		{
			const bool bShowCrystal = (bAvailable || bCleared) && !bGate;
			Node.Crystal->SetVisibility(bShowCrystal);
			Node.Spin += DeltaSeconds * (bCleared ? 30.0f : 70.0f);
			const float Bob = FMath::Sin(Time * 2.0f + Node.Id) * 18.0f;
			Node.Crystal->SetRelativeLocationAndRotation(FVector(Node.At, (bCleared ? 380.0f : 440.0f) + Bob),
				FRotator(45.0f, Node.Spin, 35.26f));
			const float Size = (bBoss ? 0.75f : 0.5f) * (bCleared ? 0.7f : 1.0f);
			Node.Crystal->SetRelativeScale3D(FVector(Size, Size, Size * 1.4f));
			if (UMaterialInstanceDynamic* M = Cast<UMaterialInstanceDynamic>(Node.Crystal->GetMaterial(0)))
			{
				M->SetVectorParameterValue(TEXT("Color"), bCleared ? FLinearColor(1.0f, 0.78f, 0.3f) : Glow);
				M->SetScalarParameterValue(TEXT("Intensity"), (bCleared ? 3.0f : 6.0f) * Pulse);
			}
		}
		if (Node.Light)
		{
			Node.Light->SetVisibility(bAvailable || bCleared);
			Node.Light->SetLightColor(bCleared ? FLinearColor(1.0f, 0.85f, 0.55f) : Glow);
			Node.Light->SetIntensity((bAvailable && !bCleared ? 70.0f : 30.0f) * Pulse);
		}
		if (Node.FlagCloth)
		{
			if (UMaterialInstanceDynamic* M = Cast<UMaterialInstanceDynamic>(Node.FlagCloth->GetMaterial(0)))
			{
				M->SetVectorParameterValue(TEXT("Color"), bCleared ? FLinearColor(0.1f, 0.35f, 0.9f) : FLinearColor(0.8f, 0.06f, 0.08f));
			}
			const float Wave = FMath::Sin(Time * 4.0f + Node.Id) * 6.0f;
			Node.FlagCloth->SetRelativeRotation(FRotator(0.0f, Wave, 0.0f));
		}
		if (Node.FlagBall)
		{
			if (UMaterialInstanceDynamic* M = Cast<UMaterialInstanceDynamic>(Node.FlagBall->GetMaterial(0)))
			{
				M->SetVectorParameterValue(TEXT("Color"), bCleared ? FLinearColor(1.0f, 0.78f, 0.2f) : FLinearColor(0.02f, 0.02f, 0.025f));
			}
		}
		for (USceneComponent* Part : Node.Lock)
		{
			if (Part)
			{
				Part->SetVisibility(!bAvailable && !bCleared);
			}
		}
	}
	UpdateEdgesOpen();
}

void AChaosImpactWorldMap::PaintFogMask()
{
	if (!FogMask || !bMaskDirty || MaskWidth <= 0)
	{
		return;
	}
	bMaskDirty = false;
	const FVector2D Size = BoardBounds.GetSize();
	struct FCircle { FVector2D At; float Inner; float Outer; float Amount; };
	TArray<FCircle> Circles;
	struct FBand { FVector2D A; FVector2D B; float Amount; };
	TArray<FBand> Bands;
	for (const FNode& Node : Nodes)
	{
		if (Node.Reveal > 0.0f)
		{
			const float Grow = FMath::InterpEaseOut(0.0f, 1.0f, Node.Reveal, 2.0f);
			Circles.Add({Node.At, 480.0f * Grow, 1050.0f * FMath::Max(Grow, 0.2f), FMath::Min(1.0f, Node.Reveal * 3.0f)});
		}
	}
	for (const FEdge& Edge : Edges)
	{
		const float Amount = FMath::Min(Nodes[NodeIndex(Edge.From)].Reveal, Nodes[NodeIndex(Edge.To)].Reveal);
		if (Amount <= 0.0f)
		{
			continue;
		}
		for (int32 I = 0; I + 1 < Edge.Points.Num(); I += 2)
		{
			Bands.Add({FVector2D(Edge.Points[I]), FVector2D(Edge.Points[FMath::Min(I + 2, Edge.Points.Num() - 1)]), Amount});
		}
	}
	for (int32 Y = 0; Y < MaskHeight; ++Y)
	{
		for (int32 X = 0; X < MaskWidth; ++X)
		{
			const FVector2D P = BoardBounds.Min + FVector2D((X + 0.5) / MaskWidth * Size.X, (Y + 0.5) / MaskHeight * Size.Y);
			float Clear = 0.0f;
			for (const FCircle& C : Circles)
			{
				const float D = FVector2D::Distance(P, C.At);
				if (D < C.Outer)
				{
					Clear = FMath::Max(Clear, (1.0f - MapSmooth((D - C.Inner) / FMath::Max(C.Outer - C.Inner, 1.0f))) * C.Amount);
				}
			}
			for (const FBand& B : Bands)
			{
				FVector2D Closest;
				const float D = MapSegDist(P, B.A, B.B, Closest);
				if (D < 620.0f)
				{
					Clear = FMath::Max(Clear, (1.0f - MapSmooth((D - 280.0f) / 340.0f)) * B.Amount);
				}
			}
			Clear = FMath::Max(Clear, MapSmooth(FullClear));
			// The material reads the texture as sRGB: store the value so it reads back linear.
			const uint8 Value = static_cast<uint8>(FMath::RoundToInt(255.0f * FMath::Pow(FMath::Clamp(Clear, 0.0f, 1.0f), 1.0f / 2.2f)));
			uint8* Pixel = &MaskPixels[(Y * MaskWidth + X) * 4];
			Pixel[0] = Value;
			Pixel[1] = Value;
			Pixel[2] = Value;
			Pixel[3] = 255;
		}
	}
	// Texture rows run along +V (the material's U is X, V is Y).
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, MaskWidth, MaskHeight);
	uint8* Copy = static_cast<uint8*>(FMemory::Malloc(MaskPixels.Num()));
	FMemory::Memcpy(Copy, MaskPixels.GetData(), MaskPixels.Num());
	FogMask->UpdateTextureRegions(0, 1, Region, MaskWidth * 4, 4, Copy,
		[](uint8* Data, const FUpdateTextureRegion2D* Regions)
		{
			FMemory::Free(Data);
			delete Regions;
		});
}

void AChaosImpactWorldMap::RefreshFromProgress()
{
	Progress = UChaosImpactSoloProgress::Load();
	ApplyProgress(false);
	RevealQueue.Reset();
	RevealStep = ERevealStep::None;
	SetPlayerFrozen(false);
	Progress->Save();
}

// =====================================================================================================================
// Play

AChaosImpactCharacter* AChaosImpactWorldMap::GetPlayer() const
{
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	return PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
}

void AChaosImpactWorldMap::SetPlayerFrozen(const bool bFrozen)
{
	if (AChaosImpactCharacter* Player = GetPlayer())
	{
		Player->SetTrainingMenuFrozen(bFrozen);
	}
}

void AChaosImpactWorldMap::PlacePlayer()
{
	AChaosImpactCharacter* Player = GetPlayer();
	if (!Player || bPlaced)
	{
		return;
	}
	bPlaced = true;
	int32 At = FCString::Atoi(GetWorld()->URL.GetOption(TEXT("CIMapAt="), TEXT("0")));
	if (!HasNode(At) && Progress)
	{
		At = Progress->LastNode;
	}
	if (!HasNode(At) || !Nodes[NodeIndex(At)].bRevealed)
	{
		// (The map's first node: where it is come onto.)
		At = Nodes.Num() ? Nodes[0].Id : 1;
	}
	const float HalfHeight = Player->GetCapsuleComponent() ? Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.0f;
	const FVector Spot = GetNodeLocation(At) + FVector(0.0f, 0.0f, HalfHeight + 4.0f);
	Player->SetActorLocationAndRotation(Spot, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
	Player->SetMapWalker(true);
	// Stage to stage only (a push of the stick runs to the next): no walking about the board.
	Player->SetMapNodeTravel(true);
	Player->SetExplorationMode(true, 0.0f);
	LastWorld = At == ChaosImpactSolo::GateToMap1 ? 3 : At == ChaosImpactSolo::GateToMap2 ? 4 : MapIndex;
	if (At == ChaosImpactSolo::GateToMap1 || At == ChaosImpactSolo::GateToMap2)
	{
		// Out of the gate's white.
		ArriveWhiteAt = FPlatformTime::Seconds();
	}
	if (ChaosImpactSolo::IsRoadEnd(At))
	{
		// Come by the road: in from off the board's edge along it (UpdateArrival), then on to the stage beside it.
		bArriving = true;
		bArrivalStarted = false;
		ArriveNode = At;
		AutoDashNode = ChaosImpactSolo::GetRoadNeighbour(At);
		const FVector2D Out = GetRoadOutward(At);
		Player->SetActorLocation(Spot + FVector(Out.X, Out.Y, 0.0f) * 1300.0f, false, nullptr, ETeleportType::TeleportPhysics);
		Player->SetActorRotation(FRotator(0.0f, FMath::RadiansToDegrees(FMath::Atan2(-Out.Y, -Out.X)), 0.0f));
	}
	UE_LOG(LogTemp, Display, TEXT("World map %d: the player starts on %d at %s"), MapIndex, At, *Spot.ToString());
	CameraFocus = bArriving ? Player->GetActorLocation() : Spot;
	bCameraFocusSet = false;
	if (IsRevealing() && !bArriving)
	{
		SetPlayerFrozen(true);
	}
	if (!MapCamera)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		MapCamera = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), Spot, FRotator(-52.0f, 0.0f, 0.0f), Params);
		if (MapCamera)
		{
			MapCamera->GetCameraComponent()->SetFieldOfView(45.0f);
			MapCamera->GetCameraComponent()->bConstrainAspectRatio = false;
		}
	}
}

void AChaosImpactWorldMap::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!GetWorld() || !GetWorld()->IsGameWorld())
	{
		return;
	}
	PlacePlayer();
	AChaosImpactCharacter* Player = GetPlayer();
	UpdateReveal(DeltaSeconds);
	UpdateNodeLook(DeltaSeconds);
	if (bComplete && FullClear < 1.0f && !IsRevealing())
	{
		FullClear = FMath::Min(1.0f, FullClear + DeltaSeconds / 2.0f);
		bMaskDirty = true;
	}
	for (UStaticMeshComponent* Sheet : FogSheets)
	{
		if (Sheet && Sheet->IsVisible() == (FullClear >= 1.0f))
		{
			Sheet->SetVisibility(FullClear < 1.0f);
		}
	}
	PaintFogMask();
	if (Player && bPlaced)
	{
		UpdateArrival(Player, DeltaSeconds);
		if (!IsOnRoad())
		{
			UpdateConstraint(Player);
		}
		UpdateInput(Player);
		UpdateAutoWalk(Player);
		UpdateTravel(Player, DeltaSeconds);
		UpdateFocus(Player, DeltaSeconds);
		UpdateEnter();
	}
	// Over a second into the whole-map view and back, easing out of one view and into the other.
	ChaosImpactEase::Toggle(OverviewLinear, bOverview, DeltaSeconds, 1.3f);
	OverviewBlend = ChaosImpactEase::InOutStrong(OverviewLinear);
	// The birds hop now and then, turning a little.
	const float Time = GetWorld()->GetTimeSeconds();
	for (int32 I = 0; I < Birds.Num(); ++I)
	{
		if (USceneComponent* Bird = Birds[I])
		{
			const float Phase = FMath::Fmod(Time * 0.7f + I * 0.618f * 3.0f, 3.0f);
			const float Hop = Phase < 0.5f ? FMath::Sin(Phase / 0.5f * PI) * 22.0f : 0.0f;
			FVector At = Bird->GetRelativeLocation();
			At.Z = (BirdGround.IsValidIndex(I) ? BirdGround[I] : At.Z) + Hop;
			Bird->SetRelativeLocation(At);
		}
	}
	UpdateCamera(Player, DeltaSeconds);
}

void AChaosImpactWorldMap::SetOverview(const bool bOn)
{
	if (bOn == bOverview || (bOn && IsRevealing()))
	{
		return;
	}
	bOverview = bOn;
	AutoRoute.Reset();
	SetPlayerFrozen(bOn);
	ChaosImpactSfx::Play2D(this, bOn ? EChaosImpactSfx::UiOpen : EChaosImpactSfx::UiBack);
}

FVector AChaosImpactWorldMap::NearestOnNetwork(const FVector& Location, int32* OutEdge, int32* OutSegment) const
{
	const FVector Local = GetActorTransform().InverseTransformPosition(Location);
	const FVector2D P(Local);
	double Best = MAX_dbl;
	FVector2D BestPoint = P;
	for (int32 E = 0; E < Edges.Num(); ++E)
	{
		if (!Edges[E].bOpen)
		{
			continue;
		}
		const TArray<FVector>& Points = Edges[E].Points;
		for (int32 I = 0; I + 1 < Points.Num(); ++I)
		{
			FVector2D Closest;
			const double D = MapSegDist(P, FVector2D(Points[I]), FVector2D(Points[I + 1]), Closest);
			if (D < Best)
			{
				Best = D;
				BestPoint = Closest;
				if (OutEdge)
				{
					*OutEdge = E;
				}
				if (OutSegment)
				{
					*OutSegment = I;
				}
			}
		}
	}
	return GetActorTransform().TransformPosition(FVector(BestPoint, Local.Z));
}

bool AChaosImpactWorldMap::IsWalkable(const FVector& Location) const
{
	const FVector2D P(GetActorTransform().InverseTransformPosition(Location));
	bool bAnything = false;
	for (const FNode& Node : Nodes)
	{
		if (Node.bRevealed && Node.Reveal > 0.5f)
		{
			bAnything = true;
			if (FVector2D::Distance(P, Node.At) <= NodeRadius - 20.0f)
			{
				return true;
			}
		}
	}
	for (const FEdge& Edge : Edges)
	{
		if (!Edge.bOpen)
		{
			continue;
		}
		bAnything = true;
		for (int32 I = 0; I + 1 < Edge.Points.Num(); ++I)
		{
			FVector2D Closest;
			if (MapSegDist(P, FVector2D(Edge.Points[I]), FVector2D(Edge.Points[I + 1]), Closest) <= PathHalfWidth)
			{
				return true;
			}
		}
	}
	return !bAnything;
}

FVector AChaosImpactWorldMap::ClampToPaths(const FVector& Location) const
{
	const FVector Local = GetActorTransform().InverseTransformPosition(Location);
	const FVector2D P(Local);
	double Best = MAX_dbl;
	FVector2D BestPoint = P;
	const auto Consider = [&](const FVector2D& Candidate)
	{
		const double D = FVector2D::DistSquared(P, Candidate);
		if (D < Best)
		{
			Best = D;
			BestPoint = Candidate;
		}
	};
	for (const FNode& Node : Nodes)
	{
		if (Node.bRevealed && Node.Reveal > 0.5f)
		{
			const FVector2D Away = (P - Node.At).GetSafeNormal();
			Consider(Node.At + Away * (NodeRadius - 21.0f));
		}
	}
	for (const FEdge& Edge : Edges)
	{
		if (!Edge.bOpen)
		{
			continue;
		}
		for (int32 I = 0; I + 1 < Edge.Points.Num(); ++I)
		{
			FVector2D Closest;
			MapSegDist(P, FVector2D(Edge.Points[I]), FVector2D(Edge.Points[I + 1]), Closest);
			Consider(Closest + (P - Closest).GetSafeNormal() * (PathHalfWidth - 1.0f));
		}
	}
	return Best == MAX_dbl ? Location : GetActorTransform().TransformPosition(FVector(BestPoint, Local.Z));
}

void AChaosImpactWorldMap::UpdateConstraint(AChaosImpactCharacter* Player)
{
	const FVector Here = Player->GetActorLocation();
	if (IsWalkable(Here))
	{
		return;
	}
	const FVector Held = ClampToPaths(Here);
	const FVector Out = FVector(Here.X - Held.X, Here.Y - Held.Y, 0.0).GetSafeNormal();
	Player->SetActorLocation(FVector(Held.X, Held.Y, Here.Z), false, nullptr, ETeleportType::None);
	if (UCharacterMovementComponent* Movement = Player->GetCharacterMovement())
	{
		const double Away = FVector::DotProduct(Movement->Velocity, Out);
		if (Away > 0.0)
		{
			Movement->Velocity -= Out * Away;
		}
	}
}

void AChaosImpactWorldMap::UpdateFocus(AChaosImpactCharacter* Player, const float DeltaSeconds)
{
	const FVector2D P(GetActorTransform().InverseTransformPosition(Player->GetActorLocation()));
	int32 Found = 0;
	for (const FNode& Node : Nodes)
	{
		if (Node.bRevealed && Node.Reveal >= 0.99f && FVector2D::Distance(P, Node.At) < NodeRadius)
		{
			Found = Node.Id;
			break;
		}
	}
	if (Found != FocusedNode)
	{
		if (Found)
		{
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiMove);
			ArrivedAt = FPlatformTime::Seconds();
			NoteWorldEntered(Found);
		}
		FocusedNode = Found;
	}
	if (FocusedNode)
	{
		CardNode = FocusedNode;
	}
	CardAlpha = FMath::FInterpConstantTo(CardAlpha, FocusedNode && !IsRevealing() ? 1.0f : 0.0f, DeltaSeconds, 4.0f);
	if (Widget)
	{
		Widget->SetCardNode(CardNode);
	}
}

void AChaosImpactWorldMap::UpdateInput(AChaosImpactCharacter* Player)
{
	AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(Player->GetController());
	if (!PC || !PC->IsGameplayActive() || bLeaving || bArriving)
	{
		bConfirmHeld = true;
		bClickHeld = true;
		return;
	}
	if (!PC->IsUsingGamepad() && !PC->bShowMouseCursor)
	{
		PC->SetShowMouseCursor(true);
	}
	// Just arrived (or the loading screen still fading out): nothing counts until the map has been up a moment and
	// every confirm button has been let go once.
	const UChaosImpactLoadingSubsystem* Loading = UChaosImpactLoadingSubsystem::Get(this);
	const double Now = FPlatformTime::Seconds();
	if (Loading && Loading->IsShowing())
	{
		InputReadyAt = -1.0;
	}
	else if (InputReadyAt < 0.0)
	{
		InputReadyAt = Now + 0.5;
		bInputReleasedSinceArrival = false;
	}
	if (!bInputReleasedSinceArrival)
	{
		const bool bAnyDown = PC->IsInputKeyDown(EKeys::LeftMouseButton) || PC->IsInputKeyDown(EKeys::Enter) || PC->IsInputKeyDown(EKeys::SpaceBar)
			|| PC->IsInputKeyDown(EKeys::Gamepad_FaceButton_Bottom) || PC->IsInputKeyDown(EKeys::Gamepad_FaceButton_Right) || ChaosImpactSettings::IsActionDown(PC, EChaosImpactAction::Throw);
		bInputReleasedSinceArrival = InputReadyAt >= 0.0 && Now >= InputReadyAt && !bAnyDown;
		bConfirmHeld = true;
		bClickHeld = true;
		return;
	}
	// (2026-11-22) コースセレクト: open, it takes every button; Tab or the View / Select button opens it.
	if (bCourse)
	{
		UpdateCourseInput(PC);
		return;
	}
	if (bDifficultyPick)
	{
		UpdateDifficultyInput(PC);
		return;
	}
	if (!IsRevealing() && (PC->WasInputKeyJustPressed(EKeys::Tab) || PC->WasInputKeyJustPressed(EKeys::Gamepad_Special_Left)))
	{
		OpenCourseSelect();
		return;
	}
	const bool bClick = PC->IsInputKeyDown(EKeys::LeftMouseButton);
	bool bClickEdge = (bClick && !bClickHeld) || PC->WasInputKeyJustPressed(EKeys::LeftMouseButton);
	// (Where a click points into the world: the mouse, or a phone's tap.)
	bool bTapPoint = false;
	FVector2D TapPoint = FVector2D::ZeroVector;
	const auto PointInto = [PC, &bTapPoint, &TapPoint](FVector& Origin, FVector& Direction)
	{
		return bTapPoint ? UGameplayStatics::DeprojectScreenToWorld(PC, TapPoint, Origin, Direction)
			: PC->DeprojectMousePositionToWorld(Origin, Direction);
	};
	bClickHeld = bClick;
	// (The pad's decide as the player has it: a Switch's right button when set so.)
	const EChaosImpactDevice PadDevice = ChaosImpactHints::IsPad(ChaosImpactHints::GetDevice(PC)) ? ChaosImpactHints::GetDevice(PC) : EChaosImpactDevice::Xbox;
	const FKey PadConfirm = ChaosImpactHints::ConfirmKey(PadDevice);
	const FKey PadBack = ChaosImpactHints::BackKey(PadDevice);
	const bool bConfirm = PC->IsInputKeyDown(EKeys::Enter) || PC->IsInputKeyDown(EKeys::SpaceBar)
		|| PC->IsInputKeyDown(PadConfirm)
		|| (!bClick && ChaosImpactSettings::IsActionDown(PC, EChaosImpactAction::Throw));
	const bool bConfirmEdge = (bConfirm && !bConfirmHeld) || PC->WasInputKeyJustPressed(EKeys::Enter)
		|| PC->WasInputKeyJustPressed(EKeys::SpaceBar) || PC->WasInputKeyJustPressed(PadConfirm);
	bConfirmHeld = bConfirm;
	if (IsRevealing())
	{
		// The confirm button skips the reveal.
		if (bConfirmEdge || bClickEdge)
		{
			for (FNode& Node : Nodes)
			{
				if (Node.bRevealed)
				{
					Node.Reveal = 1.0f;
					Progress->Shown.AddUnique(Node.Id);
				}
			}
			RevealQueue.Reset();
			RevealStep = ERevealStep::Return;
			RevealTime = 0.5f;
			bMaskDirty = true;
		}
		return;
	}
	// スマホ版: a tap (a finger, or -CITouch's mouse) on the whole map's button, or on the card of the stage underfoot.
	if (UChaosImpactMenuWidget::IsPhoneBuild())
	{
		float TouchX = 0.0f, TouchY = 0.0f;
		bool bFinger = false;
		PC->GetInputTouchState(ETouchIndex::Touch1, TouchX, TouchY, bFinger);
		FVector2D Point(TouchX, TouchY);
		if (!bFinger && bClick)
		{
			bFinger = PC->GetMousePosition(TouchX, TouchY);
			Point = FVector2D(TouchX, TouchY);
		}
		// (A quick tap can go down and up between two frames: seen only as pressed and let go at once.)
		const bool bQuickTap = !bFinger && !bTapDown && PC->WasInputKeyJustPressed(EKeys::TouchKeys[ETouchIndex::Touch1]);
		if ((bFinger && !bTapDown) || bQuickTap)
		{
			TapStart = Point;
			TapStartAt = Now;
		}
		if (bFinger || bQuickTap)
		{
			TapLast = Point;
		}
		const bool bTap = bQuickTap || (!bFinger && bTapDown && Now - TapStartAt < 0.4 && FVector2D::Distance(TapLast, TapStart) < 24.0);
		bTapDown = bFinger;
		if (bTap)
		{
			const float DpiScale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(PC), 0.01f);
			int32 SizeX = 0, SizeY = 0;
			PC->GetViewportSize(SizeX, SizeY);
			const FVector2D Size(SizeX / DpiScale, SizeY / DpiScale);
			const FVector2D Local = TapStart / DpiScale;
			if (!bOverview && UChaosImpactWorldMapWidget::PhoneCourseRect(Size).ExpandBy(8.0).IsInside(Local))
			{
				OpenCourseSelect();
				return;
			}
			if (UChaosImpactWorldMapWidget::PhoneOverviewRect(Size).ExpandBy(8.0).IsInside(Local))
			{
				SetOverview(!bOverview);
				ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiSelect);
				return;
			}
			if (!bOverview && FocusedNode && CardAlpha > 0.5f && UChaosImpactWorldMapWidget::PhoneCardRect(Size).IsInside(Local))
			{
				ConfirmFocused();
				return;
			}
			// Anywhere else: as a click there (a pedestal or a path walked to; from above, a stage picked).
			bTapPoint = true;
			TapPoint = TapStart;
			bClickEdge = true;
		}
		else if (bFinger)
		{
			// (A finger on the screen is not a mouse click: what it does is settled when it lifts, as a tap.)
			bClickEdge = false;
		}
	}
	// The whole map: M or the pad's Y open and close it, the wheel pulls out to it and back in.
	const bool bOverviewKey = PC->IsInputKeyDown(EKeys::M) || PC->IsInputKeyDown(EKeys::Gamepad_FaceButton_Top);
	const bool bOverviewEdge = (bOverviewKey && !bOverviewKeyHeld) || PC->WasInputKeyJustPressed(EKeys::M)
		|| PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Top);
	bOverviewKeyHeld = bOverviewKey;
	if (bOverviewEdge)
	{
		SetOverview(!bOverview);
		return;
	}
	if (PC->WasInputKeyJustPressed(EKeys::MouseScrollDown))
	{
		SetOverview(true);
	}
	else if (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp))
	{
		SetOverview(false);
	}
	if (bOverview)
	{
		if (bConfirmEdge || PC->WasInputKeyJustPressed(PadBack))
		{
			SetOverview(false);
		}
		else if (bClickEdge)
		{
			// A click on a stage seen from above: back down onto it at once if it is open, else walk toward it.
			FVector Origin;
			FVector Direction;
			if (PointInto(Origin, Direction) && FMath::Abs(Direction.Z) > 0.05)
			{
				const FVector Hit = Origin + Direction * ((GetActorLocation().Z + PathTop - Origin.Z) / Direction.Z);
				const FVector2D P(GetActorTransform().InverseTransformPosition(Hit));
				for (const FNode& Node : Nodes)
				{
					if (Node.bRevealed && Node.Reveal >= 0.99f && FVector2D::Distance(P, Node.At) < NodeRadius * 2.2f)
					{
						SetOverview(false);
						const bool bOpen = ChaosImpactSolo::IsEntrance(Node.Id) || Progress->IsAvailable(Node.Id) || Progress->IsCleared(Node.Id);
						if (bOpen)
						{
							WarpToNode(Node.Id);
						}
						else
						{
							BeginDash(Node.Id);
						}
						break;
					}
				}
			}
		}
		return;
	}
	if (bConfirmEdge && FocusedNode)
	{
		ConfirmFocused();
		return;
	}
	// Development: C on a pedestal counts that stage as cleared.
	if (FocusedNode && PC->WasInputKeyJustPressed(EKeys::C))
	{
		DevClearFocused();
		return;
	}
	if (bClickEdge)
	{
		// A click on the board: a pedestal walks there (or plays it, if already standing on it), a path walks to that point.
		FVector Origin;
		FVector Direction;
		if (!PointInto(Origin, Direction) || FMath::Abs(Direction.Z) < 0.05)
		{
			return;
		}
		const double Along = (GetActorLocation().Z + PathTop - Origin.Z) / Direction.Z;
		const FVector Hit = Origin + Direction * Along;
		const FVector2D P(GetActorTransform().InverseTransformPosition(Hit));
		for (const FNode& Node : Nodes)
		{
			if (Node.bRevealed && Node.Reveal >= 0.99f && FVector2D::Distance(P, Node.At) < NodeRadius * 1.25f)
			{
				if (Node.Id == FocusedNode)
				{
					ConfirmFocused();
				}
				else
				{
					BeginDash(Node.Id);
				}
				return;
			}
		}
		int32 Nearest = 0;
		double NearestDistance = 900.0;
		for (const FNode& Node : Nodes)
		{
			const double Distance = FVector2D::Distance(P, Node.At);
			if (Node.bRevealed && Node.Reveal >= 0.99f && Distance < NearestDistance)
			{
				Nearest = Node.Id;
				NearestDistance = Distance;
			}
		}
		if (Nearest && Nearest != FocusedNode)
		{
			BeginDash(Nearest);
		}
	}
}

bool AChaosImpactWorldMap::PlanRoute(const FVector& From, const FVector& To, TArray<FVector>& OutRoute) const
{
	OutRoute.Reset();
	int32 EdgeFrom = INDEX_NONE;
	int32 SegFrom = 0;
	int32 EdgeTo = INDEX_NONE;
	int32 SegTo = 0;
	const FVector StartOn = NearestOnNetwork(From, &EdgeFrom, &SegFrom);
	const FVector EndOn = NearestOnNetwork(To, &EdgeTo, &SegTo);
	const FVector2D Start2(GetActorTransform().InverseTransformPosition(From));
	const FVector2D End2(GetActorTransform().InverseTransformPosition(To));
	// Standing on a pedestal, that node is where the route starts.
	int32 StartNode = 0;
	int32 EndNode = 0;
	for (const FNode& Node : Nodes)
	{
		if (Node.bRevealed && FVector2D::Distance(Start2, Node.At) < NodeRadius)
		{
			StartNode = Node.Id;
		}
		if (Node.bRevealed && FVector2D::Distance(End2, Node.At) < NodeRadius)
		{
			EndNode = Node.Id;
		}
	}
	const auto LocalPoint = [this](const FVector2D& P) { return GetActorTransform().TransformPosition(FVector(P, PathTop)); };
	// Same path, no node between: straight along it.
	if (!StartNode && !EndNode && EdgeFrom != INDEX_NONE && EdgeFrom == EdgeTo)
	{
		const TArray<FVector>& Points = Edges[EdgeFrom].Points;
		OutRoute.Add(StartOn);
		if (SegFrom < SegTo)
		{
			for (int32 I = SegFrom + 1; I <= SegTo; ++I) { OutRoute.Add(GetActorTransform().TransformPosition(Points[I])); }
		}
		else
		{
			for (int32 I = SegFrom; I > SegTo; --I) { OutRoute.Add(GetActorTransform().TransformPosition(Points[I])); }
		}
		OutRoute.Add(EndOn);
		return true;
	}
	// Otherwise through the nodes: Dijkstra from the start's ends to the goal's ends.
	TMap<int32, double> Cost;
	TMap<int32, int32> Came;
	TArray<int32> Open;
	const auto Seed = [&](const int32 Node, const double C)
	{
		if (!Cost.Contains(Node) || Cost[Node] > C)
		{
			Cost.Add(Node, C);
			Came.Add(Node, 0);
			Open.AddUnique(Node);
		}
	};
	if (StartNode)
	{
		Seed(StartNode, 0.0);
	}
	else if (EdgeFrom != INDEX_NONE)
	{
		const FEdge& E = Edges[EdgeFrom];
		Seed(E.From, FVector::Dist2D(StartOn, GetNodeLocation(E.From)));
		Seed(E.To, FVector::Dist2D(StartOn, GetNodeLocation(E.To)));
	}
	while (Open.Num())
	{
		int32 Best = 0;
		for (const int32 Node : Open)
		{
			if (!Best || Cost[Node] < Cost[Best])
			{
				Best = Node;
			}
		}
		Open.Remove(Best);
		for (const FEdge& E : Edges)
		{
			if (!E.bOpen || (E.From != Best && E.To != Best))
			{
				continue;
			}
			const int32 Other = E.From == Best ? E.To : E.From;
			const double C = Cost[Best] + MapLength(E.Points);
			if (!Cost.Contains(Other) || Cost[Other] > C)
			{
				Cost.Add(Other, C);
				Came.Add(Other, Best);
				Open.AddUnique(Other);
			}
		}
	}
	// The goal's end reached most cheaply.
	int32 Goal = 0;
	double GoalCost = MAX_dbl;
	const auto TryGoal = [&](const int32 Node, const double Extra)
	{
		if (Cost.Contains(Node) && Cost[Node] + Extra < GoalCost)
		{
			GoalCost = Cost[Node] + Extra;
			Goal = Node;
		}
	};
	if (EndNode)
	{
		TryGoal(EndNode, 0.0);
	}
	else if (EdgeTo != INDEX_NONE)
	{
		TryGoal(Edges[EdgeTo].From, FVector::Dist2D(EndOn, GetNodeLocation(Edges[EdgeTo].From)));
		TryGoal(Edges[EdgeTo].To, FVector::Dist2D(EndOn, GetNodeLocation(Edges[EdgeTo].To)));
	}
	if (!Goal)
	{
		return false;
	}
	TArray<int32> Chain;
	for (int32 Node = Goal; Node; Node = Came.FindRef(Node))
	{
		Chain.Insert(Node, 0);
		if (Chain.Num() > Nodes.Num())
		{
			break;
		}
	}
	// From where the player stands onto the first node, then along each path's points, then off to the goal.
	const auto AppendEdge = [&](const int32 A, const int32 B)
	{
		for (const FEdge& E : Edges)
		{
			if (E.From == A && E.To == B)
			{
				for (const FVector& P : E.Points) { OutRoute.Add(GetActorTransform().TransformPosition(P)); }
				return;
			}
			if (E.From == B && E.To == A)
			{
				for (int32 I = E.Points.Num() - 1; I >= 0; --I) { OutRoute.Add(GetActorTransform().TransformPosition(E.Points[I])); }
				return;
			}
		}
	};
	if (!StartNode && EdgeFrom != INDEX_NONE)
	{
		// Along the path the player stands on, toward the chain's first node.
		const FEdge& E = Edges[EdgeFrom];
		OutRoute.Add(StartOn);
		if (Chain[0] == E.To)
		{
			for (int32 I = SegFrom + 1; I < E.Points.Num(); ++I) { OutRoute.Add(GetActorTransform().TransformPosition(E.Points[I])); }
		}
		else
		{
			for (int32 I = SegFrom; I >= 0; --I) { OutRoute.Add(GetActorTransform().TransformPosition(E.Points[I])); }
		}
	}
	else
	{
		OutRoute.Add(LocalPoint(Nodes[NodeIndex(Chain[0])].At));
	}
	for (int32 I = 0; I + 1 < Chain.Num(); ++I)
	{
		AppendEdge(Chain[I], Chain[I + 1]);
	}
	if (!EndNode && EdgeTo != INDEX_NONE)
	{
		const FEdge& E = Edges[EdgeTo];
		if (Goal == E.From)
		{
			for (int32 I = 1; I <= SegTo; ++I) { OutRoute.Add(GetActorTransform().TransformPosition(E.Points[I])); }
		}
		else
		{
			for (int32 I = E.Points.Num() - 2; I > SegTo; --I) { OutRoute.Add(GetActorTransform().TransformPosition(E.Points[I])); }
		}
		OutRoute.Add(EndOn);
	}
	return OutRoute.Num() > 0;
}

void AChaosImpactWorldMap::WalkTo(const int32 Id)
{
	// (Every way to a stage is a run there now: the stick, a click, a tap.)
	BeginDash(Id);
}

void AChaosImpactWorldMap::RouteTo(const int32 Id)
{
	AChaosImpactCharacter* Player = GetPlayer();
	if (!Player || !HasNode(Id))
	{
		return;
	}
	TArray<FVector> Route;
	if (PlanRoute(Player->GetActorLocation(), GetNodeLocation(Id), Route))
	{
		Route.Add(GetNodeLocation(Id));
		AutoRoute = MoveTemp(Route);
		AutoIndex = 0;
		AutoWalkTime = 0.0f;
		AutoGoalNode = Id;
	}
}

void AChaosImpactWorldMap::WarpToNode(const int32 Id)
{
	AChaosImpactCharacter* Player = GetPlayer();
	if (!Player || !HasNode(Id))
	{
		return;
	}
	AutoRoute.Reset();
	const float HalfHeight = Player->GetCapsuleComponent() ? Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.0f;
	const FVector Spot = GetNodeLocation(Id) + FVector(0.0f, 0.0f, HalfHeight + 4.0f);
	Player->SetActorLocation(Spot, false, nullptr, ETeleportType::TeleportPhysics);
	if (UCharacterMovementComponent* Movement = Player->GetCharacterMovement())
	{
		Movement->StopMovementImmediately();
	}
	// (The camera glides over to it: UpdateCamera sees its target jump.)
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::StageWarp);
}

void AChaosImpactWorldMap::UpdateAutoWalk(AChaosImpactCharacter* Player)
{
	if (!AutoRoute.IsValidIndex(AutoIndex) || IsRevealing())
	{
		return;
	}
	// (A run from stage to stage goes on to its stage whatever is pushed meanwhile.)
	const FVector Here = Player->GetActorLocation();
	while (AutoRoute.IsValidIndex(AutoIndex) && FVector::Dist2D(Here, AutoRoute[AutoIndex]) < (AutoIndex + 1 == AutoRoute.Num() ? 30.0f : 70.0f))
	{
		++AutoIndex;
	}
	if (!AutoRoute.IsValidIndex(AutoIndex))
	{
		AutoRoute.Reset();
		return;
	}
	// The walk eases too: gathering speed as it sets off, slowing as it comes up to where it is going (the camera
	// following it then eases in and out with it instead of sliding along at one speed).
	AutoWalkTime += GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.0f;
	float Left = static_cast<float>(FVector::Dist2D(Here, AutoRoute[AutoIndex]));
	for (int32 Index = AutoIndex + 1; Index < AutoRoute.Num(); ++Index)
	{
		Left += static_cast<float>(FVector::Dist2D(AutoRoute[Index - 1], AutoRoute[Index]));
	}
	// A run lands right on the stage: within a step of it, it is there (fast, it would overshoot and come back).
	if (bDashing)
	{
		const float Step = FMath::Max(static_cast<float>(Player->GetVelocity().Size2D()) * (GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.016f) * 1.5f, 60.0f);
		if (Left < Step)
		{
			const FVector End = AutoRoute.Last();
			Player->SetActorLocation(FVector(End.X, End.Y, Here.Z), false, nullptr, ETeleportType::TeleportPhysics);
			if (UCharacterMovementComponent* Movement = Player->GetCharacterMovement())
			{
				Movement->StopMovementImmediately();
			}
			AutoRoute.Reset();
			return;
		}
	}
	// (A run between stages: off almost at once, and only the last stretch eases into the stop.)
	const float SetOff = FMath::Lerp(bDashing ? 0.6f : 0.3f, 1.0f, ChaosImpactEase::InOut(AutoWalkTime / (bDashing ? 0.15f : 0.5f)));
	const float Arrive = FMath::Lerp(bDashing ? 0.25f : 0.3f, 1.0f, ChaosImpactEase::InOut(Left / (bDashing ? 260.0f : 420.0f)));
	Player->AddMovementInput((AutoRoute[AutoIndex] - Here).GetSafeNormal2D(), FMath::Min(SetOff, Arrive));
}

void AChaosImpactWorldMap::UpdateCamera(AChaosImpactCharacter* Player, const float DeltaSeconds)
{
	if (!MapCamera)
	{
		return;
	}
	// Following the player the focus rides a soft spring (it lags as they set off and settles after they stop); a long
	// move is a clear イージーイーズ glide instead (never a constant-speed slide).
	FVector Want = CameraFocus;
	if (RevealStep == ERevealStep::Travel || RevealStep == ERevealStep::Clear)
	{
		Want = RevealTarget;
	}
	else if (Player && RevealStep != ERevealStep::Wait)
	{
		Want = Player->GetActorLocation() + FVector(450.0f, 0.0f, 0.0f);
	}
	Want.Z = GetActorLocation().Z + 60.0f;
	if (bCameraFocusSet && !IsCameraGliding() && FVector::Dist2D(Want, LastWant) > 500.0f && FVector::Dist2D(Want, CameraFocus) > 500.0f)
	{
		// The target jumped (a new stage to show, back to the player, a warp): glide there, longer the further it is.
		TweenFrom = CameraFocus;
		TweenTime = 0.0f;
		TweenSeconds = FMath::Clamp(static_cast<float>(FVector::Dist2D(Want, CameraFocus)) / 2600.0f, 0.8f, 1.6f);
	}
	LastWant = Want;
	if (bCameraFocusSet && IsCameraGliding())
	{
		TweenTime += DeltaSeconds;
		CameraFocus = FMath::Lerp(TweenFrom, Want, ChaosImpactEase::InOutStrong(TweenTime / TweenSeconds));
		CameraFocusVelocity = FVector::ZeroVector;
	}
	else if (bCameraFocusSet)
	{
		CameraFocus = ChaosImpactEase::SpringTo(CameraFocus, Want, CameraFocusVelocity, DeltaSeconds, 0.45f);
	}
	else
	{
		CameraFocus = Want;
		CameraFocusVelocity = FVector::ZeroVector;
		LastWant = Want;
		TweenTime = -1.0f;
	}
	bCameraFocusSet = true;
	const FRotator View(-55.0f, 0.0f, 0.0f);
	const float Enter = ChaosImpactEase::InOut(FMath::Clamp(GetEnterTime() / 1.1f, 0.0f, 1.0f));
	const float Distance = 4300.0f * (1.0f - 0.45f * Enter);
	FVector Location = CameraFocus - View.Vector() * Distance;
	FRotator Rotation = View;
	if (OverviewBlend > 0.0f)
	{
		// The whole map from high above, turned so the journey runs left to right across the screen.
		FVector2D ViewportSize(16.0, 9.0);
		// (The player's own view's size: the screen as it is held.)
		int32 ViewX = 0, ViewY = 0;
		if (const APlayerController* Viewer = GetWorld()->GetFirstPlayerController(); Viewer)
		{
			Viewer->GetViewportSize(ViewX, ViewY);
		}
		if (ViewX > 0 && ViewY > 0)
		{
			ViewportSize = FVector2D(ViewX, ViewY);
		}
		else if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->GetViewportSize(ViewportSize);
		}
		const float Aspect = FMath::Max(1.0f, static_cast<float>(ViewportSize.X / FMath::Max(ViewportSize.Y, 1.0)));
		const FRotator Above(-68.0f, -90.0f, 0.0f);
		const float HalfTan = FMath::Tan(FMath::DegreesToRadians(45.0f * 0.5f));
		// (A screen held upright keeps the angle up and down, so the map's width needs the camera further off.)
		const float RealAspect = static_cast<float>(ViewportSize.X / FMath::Max(ViewportSize.Y, 1.0));
		const bool bUpright = RealAspect < 1.0f;
		const float HalfWide = (NodeBounds.GetExtent().X + 1500.0f) / HalfTan;
		const float HalfTall = (NodeBounds.GetExtent().Y + 1500.0f) * FMath::Sin(FMath::DegreesToRadians(68.0f)) / (HalfTan / Aspect);
		const FVector Center = GetActorTransform().TransformPosition(FVector(NodeBounds.GetCenter(), 0.0f));
		// OverviewBlend is already eased. The look-at point and the turn go across with it; the distance changes by
		// the same ratio each moment, so the pull-back reads as one even zoom instead of rushing off and crawling in.
		const float A = OverviewBlend;
		// (Upright: the board's width across a narrow screen, further off by as much as the screen is narrower.)
		const float AboveDistance = FMath::Max(FMath::Max(HalfWide, HalfTall), Distance) * (bUpright ? FMath::Clamp(1.6f / RealAspect, 1.0f, 3.0f) : 1.0f);
		const FVector Focus = FMath::Lerp(CameraFocus, Center, A);
		Rotation = FQuat::Slerp(View.Quaternion(), Above.Quaternion(), A).Rotator();
		Location = Focus - Rotation.Vector() * (Distance * FMath::Pow(AboveDistance / Distance, A));
	}
	MapCamera->SetActorLocationAndRotation(Location, Rotation);
	// Development: -CIMapCamLog writes the camera's path each frame (to check its easing).
	static const bool bLogCamera = FParse::Param(FCommandLine::Get(), TEXT("CIMapCamLog"));
	if (bLogCamera)
	{
		int32 LogX = 0, LogY = 0;
		if (const APlayerController* Viewer = GetWorld()->GetFirstPlayerController()) { Viewer->GetViewportSize(LogX, LogY); }
		UE_LOG(LogTemp, Display, TEXT("MAPCAM t=%.4f x=%.1f y=%.1f z=%.1f glide=%d over=%.3f view=%dx%d"), GetWorld()->GetTimeSeconds(), Location.X, Location.Y,
			Location.Z, IsCameraGliding() ? 1 : 0, OverviewBlend, LogX, LogY);
	}
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		const AChaosImpactPlayerController* Menu = Cast<AChaosImpactPlayerController>(PC);
		if (PC->GetViewTarget() != MapCamera && (!Menu || Menu->IsGameplayActive()))
		{
			PC->SetViewTarget(MapCamera);
		}
	}
}

void AChaosImpactWorldMap::UpdateReveal(const float DeltaSeconds)
{
	if (RevealStep == ERevealStep::None)
	{
		return;
	}
	RevealTime += DeltaSeconds;
	switch (RevealStep)
	{
	case ERevealStep::Wait:
		if (bPlaced && RevealTime > 0.8f)
		{
			if (!RevealQueue.Num())
			{
				RevealStep = ERevealStep::Return;
				RevealTime = 0.0f;
				break;
			}
			RevealTarget = GetNodeLocation(RevealQueue[0]);
			RevealStep = ERevealStep::Travel;
			RevealTime = 0.0f;
		}
		break;
	case ERevealStep::Travel:
		if (RevealTime > 0.25f && !IsCameraGliding() && FVector::Dist2D(CameraFocus, RevealTarget) < 300.0f)
		{
			RevealStep = ERevealStep::Clear;
			RevealTime = 0.0f;
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiReveal);
		}
		break;
	case ERevealStep::Clear:
	{
		const int32 Index = RevealQueue.Num() ? NodeIndex(RevealQueue[0]) : INDEX_NONE;
		if (Nodes.IsValidIndex(Index))
		{
			Nodes[Index].Reveal = FMath::Clamp(RevealTime / 1.6f, 0.0f, 1.0f);
			bMaskDirty = true;
		}
		if (RevealTime > 2.0f)
		{
			if (Nodes.IsValidIndex(Index))
			{
				Nodes[Index].Reveal = 1.0f;
				Progress->Shown.AddUnique(Nodes[Index].Id);
			}
			RevealQueue.RemoveAt(0);
			RevealTime = 0.0f;
			if (RevealQueue.Num())
			{
				RevealTarget = GetNodeLocation(RevealQueue[0]);
				RevealStep = ERevealStep::Travel;
			}
			else
			{
				RevealStep = ERevealStep::Return;
			}
		}
		break;
	}
	case ERevealStep::Return:
		if (RevealTime > 0.6f && !IsCameraGliding())
		{
			RevealStep = ERevealStep::None;
			SetPlayerFrozen(false);
			if (Progress)
			{
				Progress->Save();
			}
		}
		break;
	default:
		break;
	}
}

bool AChaosImpactWorldMap::ConfirmFocused()
{
	if (!FocusedNode || IsRevealing() || bLeaving || !Progress)
	{
		return false;
	}
	AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(GetWorld()->GetFirstPlayerController());
	const FChaosImpactSoloStageInfo* Info = ChaosImpactSolo::FindStage(FocusedNode);
	if (!PC || !Info)
	{
		return false;
	}
	const bool bAvailable = ChaosImpactSolo::IsEntrance(FocusedNode) || Progress->IsAvailable(FocusedNode);
	if (!bAvailable)
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiDeny);
		return false;
	}
	if (ChaosImpactSolo::IsRoadEnd(FocusedNode))
	{
		// On along the road to the next map.
		BeginRoadLeave(FocusedNode);
		return true;
	}
	if (Info->Kind == EChaosImpactSoloStageKind::Gate)
	{
		// Through the gate: into white, the other map out of it (UpdateEnter).
		BeginEnter(FocusedNode, true);
		return true;
	}
	if (ChaosImpactSolo::GetLevelPackage(FocusedNode).IsEmpty())
	{
		// Not made yet (準備中): picking it counts as clearing it (every build), so the way on opens.
		if (Progress->IsCleared(FocusedNode))
		{
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiDeny);
			return false;
		}
		return ClearFocused();
	}
	// Its way in plays, then it loads (UpdateEnter).
	BeginEnter(FocusedNode, false);
	return true;
}

bool AChaosImpactWorldMap::DevClearFocused()
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return ClearFocused();
#endif
}

bool AChaosImpactWorldMap::ClearFocused()
{
	const FChaosImpactSoloStageInfo* Info = FocusedNode ? ChaosImpactSolo::FindStage(FocusedNode) : nullptr;
	if (!Info || Info->Kind == EChaosImpactSoloStageKind::Gate || IsRevealing() || bLeaving || !Progress)
	{
		return false;
	}
	if (Progress->IsCleared(FocusedNode))
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiDeny);
		return false;
	}
	// Development: this stage counts as cleared, and what it opens comes out of the fog as after a real clear.
	Progress->MarkCleared(FocusedNode);
	Progress->LastNode = FocusedNode;
	ApplyProgress(true);
	if (RevealQueue.Num())
	{
		RevealStep = ERevealStep::Wait;
		RevealTime = 0.3f;
		RevealStartedAt = FPlatformTime::Seconds();
		SetPlayerFrozen(true);
	}
	Progress->Save();
	if (ChaosImpactSolo::GetPlaceInWorld(Info->Number) == ChaosImpactSolo::StagesPerWorld)
	{
		// A world's boss counted as beaten: WORLD CLEAR (its fanfare instead of the clear's sound).
		ShowWorldBanner(ChaosImpactSolo::GetWorld(Info->Number), true);
	}
	else
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::SoloClear);
	}
	UE_LOG(LogTemp, Display, TEXT("World map: stage %d counted as cleared"), Info->Number);
	return true;
}

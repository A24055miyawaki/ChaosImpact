// Solo mode's six world maps (2026-11-22): each world on a board of its own, the road running off one board's edge and
// onto the next. Their layouts (the road through each world's five stages), their colours, their land and what stands on
// it. 1 the occupied harbour town at sunset, 2 the frosted forest, 3 islands in the sky, 4 the ice state at night, 5 the
// fire state, 6 the capital.
#include "ChaosImpactWorldMap.h"

#include "ChaosImpactSoloStages.h"
#include "ChaosImpactWorldMapKit.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

using namespace ChaosImpactMapKit;

namespace
{
	using namespace ChaosImpactSolo;

	// The camera looks along +X from behind and above: each world's road runs along +X, snaking from side to side. A road's
	// end (into a world, out of it) stands at the board's edge, the road going on off it.
	const FMapLayoutNode World1Nodes[] = {
		{1, 0, 0}, {2, 1050, -850}, {3, 2100, -1350}, {4, 3000, -350}, {5, 4100, -1100}, {GetRoadOut(1), 5550, -650}};
	const FMapLayoutEdge World1Edges[] = {
		{1, 2, 160}, {2, 3, -140}, {3, 4, 220}, {4, 5, 200}, {5, GetRoadOut(1), -120}};
	const FMapLayoutNode World2Nodes[] = {
		{GetRoadIn(2), -1450, 0}, {6, 0, 0}, {7, 1050, 850}, {8, 2150, 250}, {9, 3100, -600}, {10, 4200, 200}, {GetRoadOut(2), 5650, 250}};
	const FMapLayoutEdge World2Edges[] = {
		{GetRoadIn(2), 6, 80}, {6, 7, -160}, {7, 8, 140}, {8, 9, -180}, {9, 10, 200}, {10, GetRoadOut(2), -100}};
	const FMapLayoutNode World3Nodes[] = {
		{GetRoadIn(3), -1450, 0}, {11, 0, 0}, {12, 1100, -850}, {13, 2200, -250}, {14, 3150, 650}, {15, 4300, 0}, {GateToMap2, 5500, 0}};
	const FMapLayoutEdge World3Edges[] = {
		{GetRoadIn(3), 11, 60}, {11, 12, -160}, {12, 13, 140}, {13, 14, 200}, {14, 15, -120}, {15, GateToMap2, 0}};
	const FMapLayoutNode World4Nodes[] = {
		{GateToMap1, 0, 0}, {16, 1150, -600}, {17, 2250, -1200}, {18, 3300, -450}, {19, 4250, -1150}, {20, 5350, -350}, {GetRoadOut(4), 6800, -150}};
	const FMapLayoutEdge World4Edges[] = {
		{GateToMap1, 16, 160}, {16, 17, -140}, {17, 18, 180}, {18, 19, -160}, {19, 20, 200}, {20, GetRoadOut(4), -80}};
	const FMapLayoutNode World5Nodes[] = {
		{GetRoadIn(5), -1450, 0}, {21, 0, 0}, {22, 1050, 800}, {23, 2150, 1300}, {24, 3100, 450}, {25, 4250, 1000}, {GetRoadOut(5), 5700, 800}};
	const FMapLayoutEdge World5Edges[] = {
		{GetRoadIn(5), 21, -80}, {21, 22, 160}, {22, 23, -140}, {23, 24, -200}, {24, 25, 180}, {25, GetRoadOut(5), 60}};
	const FMapLayoutNode World6Nodes[] = {
		{GetRoadIn(6), -1450, 0}, {26, 0, 0}, {27, 1100, -750}, {28, 2250, -100}, {29, 3300, -850}, {30, 4700, 0}};
	const FMapLayoutEdge World6Edges[] = {
		{GetRoadIn(6), 26, 0}, {26, 27, -160}, {27, 28, 160}, {28, 29, -160}, {29, 30, 120}};

	using FTheme = AChaosImpactWorldMap::FTheme;
	FTheme MakeTheme(const int32 World)
	{
		FTheme T;
		switch (World)
		{
		case 1:
			// The harbour town at sunset: sand and paving, a warm road, the sea of clouds pink below.
			T.BoardTop = FLinearColor(0.74f, 0.6f, 0.42f);
			T.BoardSide = FLinearColor(0.34f, 0.2f, 0.11f);
			T.RoadEdge = FLinearColor(0.16f, 0.1f, 0.07f);
			T.RoadDash = FLinearColor(1.0f, 0.78f, 0.35f);
			T.Stone = FLinearColor(0.36f, 0.28f, 0.22f);
			T.TopOpen = FLinearColor(0.98f, 0.82f, 0.58f);
			T.FogColor = FLinearColor(1.0f, 0.93f, 0.88f);
			T.FogShade = FLinearColor(0.62f, 0.5f, 0.62f);
			T.BelowHollow = FLinearColor(0.55f, 0.42f, 0.62f);
			T.BelowCrest = FLinearColor(1.0f, 0.82f, 0.7f);
			T.BelowIntensity = 1.2f;
			T.Dust = FLinearColor(0.85f, 0.72f, 0.55f);
			T.Ring = FLinearColor(1.0f, 0.75f, 0.3f);
			break;
		case 2:
			// The frosted forest: deep snow, a trodden blue road, pale cloud below.
			T.BoardTop = FLinearColor(0.88f, 0.92f, 0.98f);
			T.BoardSide = FLinearColor(0.42f, 0.48f, 0.62f);
			T.RoadEdge = FLinearColor(0.42f, 0.48f, 0.62f);
			T.RoadDash = FLinearColor(0.55f, 0.88f, 1.0f);
			T.Stone = FLinearColor(0.48f, 0.52f, 0.62f);
			T.TopOpen = FLinearColor(0.95f, 0.93f, 0.8f);
			T.FogColor = FLinearColor(0.97f, 0.99f, 1.0f);
			T.FogShade = FLinearColor(0.6f, 0.7f, 0.86f);
			T.BelowHollow = FLinearColor(0.6f, 0.68f, 0.86f);
			T.BelowCrest = FLinearColor(1.0f, 1.0f, 1.0f);
			T.BelowIntensity = 1.15f;
			T.Dust = FLinearColor(0.95f, 0.97f, 1.0f);
			T.Ring = FLinearColor(0.6f, 0.9f, 1.0f);
			T.BoardRadius = 1850.0f;
			break;
		case 3:
			// The islands in the sky: green tops, golden roads, the sea of clouds all round.
			T.BoardTop = FLinearColor(0.42f, 0.66f, 0.3f);
			T.BoardSide = FLinearColor(0.42f, 0.3f, 0.2f);
			T.RoadEdge = FLinearColor(0.78f, 0.72f, 0.62f);
			T.RoadDash = FLinearColor(1.0f, 0.82f, 0.35f);
			T.Stone = FLinearColor(0.78f, 0.74f, 0.66f);
			T.TopOpen = FLinearColor(0.98f, 0.9f, 0.68f);
			T.FogColor = FLinearColor(1.0f, 0.99f, 0.97f);
			T.FogShade = FLinearColor(0.55f, 0.62f, 0.8f);
			T.BelowHollow = FLinearColor(0.5f, 0.62f, 0.88f);
			T.BelowCrest = FLinearColor(1.0f, 0.98f, 0.95f);
			T.BelowIntensity = 1.25f;
			T.Dust = FLinearColor(1.0f, 0.97f, 0.9f);
			T.Ring = FLinearColor(1.0f, 0.82f, 0.35f);
			break;
		case 4:
			// The ice state at night: dark blue ice, cold light, a black void with a faint aurora's glow below.
			T.BoardTop = FLinearColor(0.16f, 0.24f, 0.38f);
			T.BoardSide = FLinearColor(0.05f, 0.07f, 0.13f);
			T.RoadEdge = FLinearColor(0.03f, 0.04f, 0.08f);
			T.RoadDash = FLinearColor(0.4f, 0.9f, 1.0f);
			T.DashGlow = 5.0f;
			T.Stone = FLinearColor(0.08f, 0.1f, 0.16f);
			T.TopOpen = FLinearColor(0.25f, 0.42f, 0.6f);
			T.FogColor = FLinearColor(0.42f, 0.55f, 0.78f);
			T.FogShade = FLinearColor(0.03f, 0.05f, 0.1f);
			T.BelowHollow = FLinearColor(0.005f, 0.01f, 0.04f);
			T.BelowCrest = FLinearColor(0.08f, 0.25f, 0.35f);
			T.BelowIntensity = 0.5f;
			T.Dust = FLinearColor(0.7f, 0.82f, 0.95f);
			T.Ring = FLinearColor(0.45f, 0.9f, 1.0f);
			break;
		case 5:
			// The fire state: black basalt, roads edged in ember, a sea of magma far below.
			T.BoardTop = FLinearColor(0.13f, 0.075f, 0.06f);
			T.BoardSide = FLinearColor(0.05f, 0.02f, 0.02f);
			T.RoadEdge = FLinearColor(0.04f, 0.02f, 0.02f);
			T.RoadDash = FLinearColor(1.0f, 0.45f, 0.1f);
			T.DashGlow = 6.0f;
			T.Stone = FLinearColor(0.09f, 0.05f, 0.045f);
			T.TopOpen = FLinearColor(0.45f, 0.16f, 0.08f);
			T.FogColor = FLinearColor(0.34f, 0.18f, 0.13f);
			T.FogShade = FLinearColor(0.05f, 0.02f, 0.015f);
			T.BelowHollow = FLinearColor(0.1f, 0.008f, 0.0f);
			T.BelowCrest = FLinearColor(0.85f, 0.22f, 0.02f);
			T.BelowIntensity = 0.55f;
			T.Dust = FLinearColor(0.35f, 0.22f, 0.18f);
			T.Ring = FLinearColor(1.0f, 0.45f, 0.15f);
			break;
		default:
			// The capital at night: asphalt, red light everywhere, a dark churning void below.
			T.BoardTop = FLinearColor(0.07f, 0.065f, 0.085f);
			T.BoardSide = FLinearColor(0.025f, 0.015f, 0.035f);
			T.RoadEdge = FLinearColor(0.012f, 0.008f, 0.02f);
			T.RoadDash = FLinearColor(1.0f, 0.18f, 0.25f);
			T.DashGlow = 6.0f;
			T.Stone = FLinearColor(0.06f, 0.05f, 0.08f);
			T.TopOpen = FLinearColor(0.35f, 0.08f, 0.08f);
			T.FogColor = FLinearColor(0.2f, 0.09f, 0.26f);
			T.FogShade = FLinearColor(0.025f, 0.008f, 0.045f);
			T.BelowHollow = FLinearColor(0.02f, 0.0f, 0.035f);
			T.BelowCrest = FLinearColor(0.32f, 0.04f, 0.12f);
			T.BelowIntensity = 0.9f;
			T.Dust = FLinearColor(0.55f, 0.35f, 0.4f);
			T.Ring = FLinearColor(1.0f, 0.3f, 0.35f);
			T.BoardRadius = 1900.0f;
			break;
		}
		return T;
	}

	const FLinearColor UsRed(0.85f, 0.08f, 0.1f);
	const FLinearColor RedGlow(1.0f, 0.08f, 0.12f);
	const FLinearColor Wood(0.45f, 0.28f, 0.15f);
}

const AChaosImpactWorldMap::FTheme& AChaosImpactWorldMap::GetTheme() const
{
	static const FTheme Themes[] = {MakeTheme(1), MakeTheme(2), MakeTheme(3), MakeTheme(4), MakeTheme(5), MakeTheme(6)};
	return Themes[FMath::Clamp(MapIndex, 1, 6) - 1];
}

void AChaosImpactWorldMap::MakeLayout()
{
	TArrayView<const FMapLayoutNode> NodeSource;
	TArrayView<const FMapLayoutEdge> EdgeSource;
	switch (FMath::Clamp(MapIndex, 1, 6))
	{
	case 1: NodeSource = MakeArrayView(World1Nodes); EdgeSource = MakeArrayView(World1Edges); break;
	case 2: NodeSource = MakeArrayView(World2Nodes); EdgeSource = MakeArrayView(World2Edges); break;
	case 3: NodeSource = MakeArrayView(World3Nodes); EdgeSource = MakeArrayView(World3Edges); break;
	case 4: NodeSource = MakeArrayView(World4Nodes); EdgeSource = MakeArrayView(World4Edges); break;
	case 5: NodeSource = MakeArrayView(World5Nodes); EdgeSource = MakeArrayView(World5Edges); break;
	default: NodeSource = MakeArrayView(World6Nodes); EdgeSource = MakeArrayView(World6Edges); break;
	}
	for (const FMapLayoutNode& Source : NodeSource)
	{
		FNode& Node = Nodes.AddDefaulted_GetRef();
		Node.Id = Source.Id;
		Node.At = FVector2D(Source.X, Source.Y);
		Node.Spin = FMath::Frac(Source.Id * 0.618f) * 360.0f;
	}
	for (const FMapLayoutEdge& Source : EdgeSource)
	{
		const int32 A = NodeIndex(Source.From);
		const int32 B = NodeIndex(Source.To);
		if (A == INDEX_NONE || B == INDEX_NONE)
		{
			continue;
		}
		FEdge& Edge = Edges.AddDefaulted_GetRef();
		Edge.From = Source.From;
		Edge.To = Source.To;
		Edge.Points = CurveBetween(Nodes[A].At, Nodes[B].At, Source.Bend);
	}
	BoardBounds = FBox2D(ForceInit);
	for (const FNode& Node : Nodes)
	{
		BoardBounds += Node.At;
	}
	NodeBounds = BoardBounds;
	BoardBounds = BoardBounds.ExpandBy(FVector2D(2600.0, 2600.0));
}

// =====================================================================================================================
// Helpers for the scenery

bool AChaosImpactWorldMap::IsClearOfPaths(const FVector2D& P, const float Margin) const
{
	for (const FEdge& Edge : Edges)
	{
		for (int32 I = 0; I + 1 < Edge.Points.Num(); ++I)
		{
			FVector2D Closest;
			if (MapSegDist(P, FVector2D(Edge.Points[I]), FVector2D(Edge.Points[I + 1]), Closest) < Margin)
			{
				return false;
			}
		}
	}
	for (const FNode& Node : Nodes)
	{
		if (FVector2D::Distance(P, Node.At) < NodeRadius + Margin)
		{
			return false;
		}
		// (A road's end: its bridge goes on off the board.)
		if (IsRoadEnd(Node.Id))
		{
			FVector2D Closest;
			const FVector2D Out = GetRoadOutward(Node.Id);
			if (MapSegDist(P, Node.At, Node.At + Out * 3500.0f, Closest) < Margin + 120.0f)
			{
				return false;
			}
		}
	}
	return true;
}

FVector2D AChaosImpactWorldMap::FindClearSpot(const FVector2D& Want, const float Margin) const
{
	if (IsClearOfPaths(Want, Margin))
	{
		return Want;
	}
	for (float Radius = 60.0f; Radius < 900.0f; Radius += 60.0f)
	{
		for (int32 I = 0; I < 16; ++I)
		{
			const float Angle = 2.0f * PI * I / 16;
			const FVector2D Spot = Want + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius;
			if (IsClearOfPaths(Spot, Margin))
			{
				return Spot;
			}
		}
	}
	return Want;
}

FVector2D AChaosImpactWorldMap::NodeAt(const int32 Id) const
{
	const int32 Index = NodeIndex(Id);
	return Nodes.IsValidIndex(Index) ? Nodes[Index].At : FVector2D::ZeroVector;
}

int32 AChaosImpactWorldMap::NearestStage(const FVector2D& P, float& OutDistance) const
{
	int32 Best = 0;
	OutDistance = MAX_flt;
	for (const FNode& Node : Nodes)
	{
		if (IsRoadEnd(Node.Id))
		{
			continue;
		}
		const float D = static_cast<float>(FVector2D::Distance(P, Node.At));
		if (D < OutDistance)
		{
			OutDistance = D;
			Best = Node.Id;
		}
	}
	return Best;
}

FVector2D AChaosImpactWorldMap::GetRoadOutward(const int32 Id) const
{
	const int32 Neighbour = GetRoadNeighbour(Id);
	const FVector2D Away = NodeAt(Id) - NodeAt(Neighbour);
	return Away.IsNearlyZero() ? FVector2D(1.0, 0.0) : Away.GetSafeNormal();
}

UProceduralMeshComponent* AChaosImpactWorldMap::AddStrip(const TArray<FVector>& Points, const float Width, const float Top, const float Thick,
	const FLinearColor& Color, const int32 Node, const bool bGlow, const float Glow, const bool bCollide)
{
	FMapMesh M;
	MapStrip(M, Points, 0.0, MapLength(Points), Width, Top, Thick, bGlow ? FLinearColor::White : Color);
	UProceduralMeshComponent* Part = AddProc(TEXT("Strip"), Node, bGlow ? Mid(GlowMaterial, Color, Glow) : Mid(LitMaterial, FLinearColor::White), bCollide);
	Part->CreateMeshSection_LinearColor(0, M.V, M.T, M.N, M.UV, M.C, TArray<FProcMeshTangent>(), bCollide);
	return Part;
}

// =====================================================================================================================
// The board

void AChaosImpactWorldMap::BuildBoard()
{
	const FTheme& Theme = GetTheme();
	// The land: round the stages and gates (a road's end stands at its edge, the road going on off it).
	TArray<FVector2D> Land;
	for (const FNode& Node : Nodes)
	{
		if (!IsRoadEnd(Node.Id))
		{
			Land.Add(Node.At);
		}
	}
	FRandomStream Random(MapIndex * 31 + 7);
	if (MapIndex == 3)
	{
		// Islands in the sky: one under each stage, stone bridges between them (BuildWorld3), little ones drifting by.
		for (int32 I = 0; I < Land.Num(); ++I)
		{
			const float Size = I == Land.Num() - 2 ? 950.0f : 720.0f;
			AddSlab(Blob(Land[I], FVector2D(Size, Size * 0.85f), 18, 0.22f, I * 5.0f + 1.0f), 0.0f, 120.0f, 26.0f, Theme.BoardTop,
				Theme.BoardSide, 0, true);
			// Its rock hanging below, in two tiers, narrowing.
			AddSlab(Blob(Land[I], FVector2D(Size * 0.78f, Size * 0.66f), 14, 0.3f, I * 5.0f + 2.0f), -120.0f, 260.0f, 0.0f,
				MapScale(Theme.BoardSide, 0.9f), MapScale(Theme.BoardSide, 0.7f));
			AddSlab(Blob(Land[I], FVector2D(Size * 0.42f, Size * 0.36f), 10, 0.35f, I * 5.0f + 3.0f), -380.0f, 380.0f, 0.0f,
				MapScale(Theme.BoardSide, 0.75f), MapScale(Theme.BoardSide, 0.55f));
		}
	}
	else
	{
		// A thick slab whose broken edge drops away to what lies below, a second rougher layer under it.
		AddSlab(HullAround(Land, Theme.BoardRadius, 90.0f, 3.0f + MapIndex), 0.0f, 320.0f, 30.0f, Theme.BoardTop, Theme.BoardSide, 0, true);
		AddSlab(HullAround(Land, Theme.BoardRadius - 150.0f, 140.0f, 9.0f + MapIndex), -320.0f, 260.0f, 0.0f, MapScale(Theme.BoardSide, 0.8f),
			MapScale(Theme.BoardSide, 0.6f));
	}
	// Pieces broken away, drifting below the edge.
	for (int32 I = 0; I < 16; ++I)
	{
		const float Angle = Random.FRandRange(0.0f, 2.0f * PI);
		const FVector2D Center = BoardBounds.GetCenter() + FVector2D(FMath::Cos(Angle) * BoardBounds.GetExtent().X * 0.98f,
			FMath::Sin(Angle) * BoardBounds.GetExtent().Y * 1.1f);
		if (!IsClearOfPaths(Center, 600.0f))
		{
			continue;
		}
		const float Size = Random.FRandRange(140.0f, 420.0f);
		const float Height = Random.FRandRange(-1300.0f, -250.0f);
		AddSlab(Blob(Center, FVector2D(Size, Size * 0.8f), 9, 0.35f, I + MapIndex * 10.0f), Height, Size * 0.7f, 10.0f,
			MapScale(Theme.BoardTop, 0.85f), Theme.BoardSide);
	}
	// Far below: a sea of cloud (or of magma, or a dark churning void).
	if (CloudSeaMaterial && PlaneMesh)
	{
		UMaterialInstanceDynamic* Sea = UMaterialInstanceDynamic::Create(CloudSeaMaterial, this);
		Sea->SetVectorParameterValue(TEXT("Hollow"), Theme.BelowHollow);
		Sea->SetVectorParameterValue(TEXT("Crest"), Theme.BelowCrest);
		Sea->SetScalarParameterValue(TEXT("Intensity"), Theme.BelowIntensity);
		AddMesh(PlaneMesh, FVector(BoardBounds.GetCenter(), -1800.0f), FRotator::ZeroRotator, FVector(600.0f, 600.0f, 1.0f), Sea);
	}
}

void AChaosImpactWorldMap::BuildRoadEnd(const FNode& InNode)
{
	FNode& Node = Nodes[NodeIndex(InNode.Id)];
	const FTheme& Theme = GetTheme();
	const FVector2D Out = GetRoadOutward(Node.Id);
	const FVector2D Side(-Out.Y, Out.X);
	const FVector At(Node.At, 0.0f);
	int32 Map = 0;
	GetPortalDestination(Node.Id, Map);
	const FLinearColor Post = IsDark() ? MapScale(Theme.BoardSide, 2.2f) : FLinearColor(0.42f, 0.27f, 0.15f);
	// Its landing: a flat round of road, ringed with light (lit while the way on is open).
	AddSlab(Blob(Node.At, FVector2D(NodeRadius + 40.0f, NodeRadius + 40.0f), 40, 0.0f, 0.0f), 14.0f, 26.0f, 6.0f, MapScale(Theme.RoadEdge, 0.8f),
		MapScale(Theme.Stone, 0.6f), Node.Id, true);
	Node.Top = AddSlab(Blob(Node.At, FVector2D(NodeRadius - 10.0f, NodeRadius - 10.0f), 40, 0.0f, 0.0f), 24.0f, 12.0f, 4.0f, FLinearColor::White,
		MapScale(Theme.Stone, 0.8f), Node.Id, true, UMaterialInstanceDynamic::Create(LitMaterial, this));
	FMapMesh Ring;
	for (int32 I = 0; I < 48; ++I)
	{
		const float A0 = 2.0f * PI * I / 48;
		const float A1 = 2.0f * PI * (I + 1) / 48;
		const FVector2D D0(FMath::Cos(A0), FMath::Sin(A0));
		const FVector2D D1(FMath::Cos(A1), FMath::Sin(A1));
		constexpr float Z = 25.0f;
		Ring.Quad(FVector(Node.At + D0 * (NodeRadius - 40.0f), Z), FVector(Node.At + D1 * (NodeRadius - 40.0f), Z),
			FVector(Node.At + D1 * (NodeRadius - 22.0f), Z), FVector(Node.At + D0 * (NodeRadius - 22.0f), Z), FVector::UpVector, FLinearColor::White);
	}
	Node.Ring = AddProc(TEXT("Ring"), Node.Id, UMaterialInstanceDynamic::Create(GlowMaterial, this), false);
	Node.Ring->CreateMeshSection_LinearColor(0, Ring.V, Ring.T, Ring.N, Ring.UV, Ring.C, TArray<FProcMeshTangent>(), false);
	// Chevrons on it pointing the way on.
	for (int32 I = 0; I < 3; ++I)
	{
		const FVector2D C = Node.At + Out * (-70.0f + I * 70.0f);
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Out.Y, Out.X));
		for (const float S : {-1.0f, 1.0f})
		{
			AddMesh(CubeMesh, FVector(C + Side * S * 34.0f - Out * 22.0f, 27.0f), FRotator(0.0f, Yaw + S * 40.0f, 0.0f), FVector(0.75f, 0.14f, 0.02f),
				Mid(GlowMaterial, Theme.RoadDash, Theme.DashGlow), Node.Id);
		}
	}
	// The road on: a bridge off the board's edge into the distance (the player runs along it to the next world), posts
	// and rails either side, lights along it.
	TArray<FVector> Bridge;
	for (int32 I = 0; I <= 24; ++I)
	{
		const FVector2D P = Node.At + Out * (NodeRadius * 0.6f + I * 150.0f);
		Bridge.Add(FVector(P.X, P.Y, 0.0f));
	}
	AddStrip(Bridge, 300.0f, 4.0f, 40.0f, MapScale(Theme.RoadEdge, 1.3f), Node.Id, false, 0.0f, true);
	{
		FMapMesh Dashes;
		const double Length = MapLength(Bridge);
		for (double D = 120.0; D + 70.0 < Length; D += 125.0)
		{
			MapStrip(Dashes, Bridge, D, D + 70.0, 60.0f, 5.0f, 1.0f, FLinearColor::White);
		}
		UProceduralMeshComponent* DashPart = AddProc(TEXT("BridgeDashes"), Node.Id, Mid(GlowMaterial, Theme.RoadDash, Theme.DashGlow), false);
		DashPart->CreateMeshSection_LinearColor(0, Dashes.V, Dashes.T, Dashes.N, Dashes.UV, Dashes.C, TArray<FProcMeshTangent>(), false);
	}
	for (int32 I = 1; I <= 12; ++I)
	{
		const FVector2D P = Node.At + Out * (NodeRadius + I * 280.0f);
		for (const float S : {-1.0f, 1.0f})
		{
			const FVector2D Spot = P + Side * S * 165.0f;
			AddShape(CylinderMesh, FVector(Spot, -60.0f), FVector(0.16f, 0.16f, 2.2f), Post, Node.Id);
			if (I % 3 == 0)
			{
				AddShape(SphereMesh, FVector(Spot, 70.0f), FVector(0.22f), Theme.RoadDash, Node.Id, FRotator::ZeroRotator, true, 6.0f);
			}
		}
	}
	for (const float S : {-1.0f, 1.0f})
	{
		TArray<FVector> Rail;
		for (int32 I = 0; I <= 12; ++I)
		{
			const FVector2D P = Node.At + Out * (NodeRadius + I * 280.0f) + Side * S * 165.0f;
			Rail.Add(FVector(P.X, P.Y, 0.0f));
		}
		AddStrip(Rail, 14.0f, 52.0f, 10.0f, Post, Node.Id);
	}
	// The arch over the road's end, its sign naming the world the road goes on to.
	const FVector2D ArchAt = Node.At + Out * 150.0f;
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Side.Y, Side.X));
	for (const float S : {-1.0f, 1.0f})
	{
		const FVector2D Foot = ArchAt + Side * S * 230.0f;
		AddShape(CylinderMesh, FVector(Foot, 210.0f), FVector(0.34f, 0.34f, 4.2f), Post, Node.Id);
		AddShape(CylinderMesh, FVector(Foot, 18.0f), FVector(0.55f, 0.55f, 0.36f), MapScale(Post, 0.8f), Node.Id);
		AddShape(SphereMesh, FVector(Foot, 445.0f), FVector(0.32f), Theme.RoadDash, Node.Id, FRotator::ZeroRotator, true, 6.0f);
	}
	AddBlock(FVector(ArchAt, 410.0f), FVector(36.0f, 560.0f, 30.0f), Post, Node.Id, Yaw - 90.0f);
	AddBlock(FVector(ArchAt, 350.0f), FVector(26.0f, 400.0f, 90.0f), MapScale(Theme.RoadEdge, 0.7f), Node.Id, Yaw - 90.0f);
	// (The sign read from the camera behind the board: facing -X.)
	AddMesh(CubeMesh, FVector(ArchAt - FVector2D(14.0f, 0.0f), 350.0f), FRotator(0.0f, Yaw - 90.0f, 0.0f), FVector(0.02f, 3.7f, 0.72f),
		Mid(GlowMaterial, Theme.RoadDash, 1.4f), Node.Id);
	AddText(FString::Printf(TEXT("WORLD %d"), Map), FVector(ArchAt - FVector2D(30.0f, 0.0f), 350.0f), FRotator(0.0f, 180.0f, 0.0f), 62.0f,
		FLinearColor(0.08f, 0.05f, 0.04f), Node.Id);
	Node.Light = AddLight(FVector(ArchAt, 300.0f), Theme.RoadDash, 40.0f, 900.0f, Node.Id);
}

// =====================================================================================================================
// The worlds

void AChaosImpactWorldMap::BuildScenery()
{
	bCheckScenery = !UE_BUILD_SHIPPING && GetWorld() && GetWorld()->IsGameWorld();
	SceneryOverlaps = 0;
	switch (FMath::Clamp(MapIndex, 1, 6))
	{
	case 1: BuildWorld1(); break;
	case 2: BuildWorld2(); break;
	case 3: BuildWorld3(); break;
	case 4: BuildWorld4(); break;
	case 5: BuildWorld5(); break;
	default: BuildWorld6(); break;
	}
	bCheckScenery = false;
	UE_LOG(LogTemp, Display, TEXT("WORLDMAP %d built: %d parts, %d on a road"), MapIndex, Built.Num(), SceneryOverlaps);
}

// ---- World 1 占領された港町: the neon district by night, the waterfront at sunset (the pier, the fish market, the crane
// yard, the wholesale market), the town's houses on the hill side, the sea along the other.
void AChaosImpactWorldMap::BuildWorld1()
{
	FRandomStream Random(1234);
	const auto N = [this](const int32 Id) { return NodeAt(Id); };
	const int32 Out = GetRoadOut(1);
	// The ground's own parts: the neon district's dark streets, the quay's paving, the yard's concrete.
	AddSlab(HullAround({N(1), N(1) + FVector2D(-600, 0)}, 1050.0f, 40.0f, 21.0f), 4.0f, 30.0f, 6.0f, FLinearColor(0.08f, 0.08f, 0.14f),
		FLinearColor(0.05f, 0.05f, 0.08f), 0, true);
	AddSlab(HullAround({N(2), N(3), N(5)}, 700.0f, 45.0f, 22.0f), 5.0f, 30.0f, 6.0f, FLinearColor(0.62f, 0.57f, 0.5f),
		FLinearColor(0.36f, 0.32f, 0.28f), 0, true);
	AddSlab(HullAround({N(4)}, 760.0f, 30.0f, 23.0f), 5.5f, 30.0f, 6.0f, FLinearColor(0.5f, 0.5f, 0.52f), FLinearColor(0.3f, 0.3f, 0.32f), 0, true);
	// The yard's painted lines.
	for (int32 I = 0; I < 4; ++I)
	{
		AddBlock(FVector(N(4) + FVector2D(-420 + I * 280, 520), 6.5f), FVector(12, 260, 1), FLinearColor(1.0f, 0.8f, 0.15f), 4);
	}

	// 1-1 宣言の夜: the neon district at night: towers lit up, the president's big screen.
	{
		const FVector2D C = N(1);
		const FLinearColor Night(0.07f, 0.07f, 0.13f);
		AddBuilding(C + FVector2D(-650, -820), FVector(320, 300, 430), Night, FLinearColor(0.1f, 0.8f, 1.0f), 1);
		AddBuilding(C + FVector2D(-700, 820), FVector(300, 320, 520), Night, FLinearColor(1.0f, 0.15f, 0.6f), 1);
		AddBuilding(C + FVector2D(-1150, -330), FVector(260, 260, 300), MapScale(Night, 1.3f), FLinearColor(1.0f, 0.6f, 0.15f), 1);
		AddBuilding(C + FVector2D(-1150, 380), FVector(260, 260, 340), MapScale(Night, 1.3f), FLinearColor(0.6f, 0.3f, 1.0f), 1);
		AddBuilding(C + FVector2D(-1500, 0), FVector(300, 340, 640), Night, FLinearColor(0.1f, 0.8f, 1.0f), 1);
		AddBuilding(C + FVector2D(200, 1000), FVector(340, 420, 760), Night, FLinearColor(0.1f, 0.8f, 1.0f), 1);
		AddBuilding(C + FVector2D(-250, 1350), FVector(280, 300, 520), Night, FLinearColor(1.0f, 0.15f, 0.6f), 1);
		// The big screen by the street: the president's face (a ball), declaring.
		const FVector Screen(C + FVector2D(650, 450), 0.0f);
		AddBlock(Screen + FVector(0, 0, 330), FVector(80, 520, 330), FLinearColor(0.05f, 0.05f, 0.08f), 1);
		AddMesh(CubeMesh, Screen + FVector(-42, 0, 360), FRotator::ZeroRotator, FVector(0.02f, 4.6f, 2.6f), Mid(GlowMaterial, FLinearColor(0.9f, 0.05f, 0.08f), 2.5f), 1);
		AddShape(SphereMesh, Screen + FVector(-48, 0, 370), FVector(0.05f, 1.5f, 1.5f), FLinearColor(0.02f, 0.02f, 0.02f), 1);
		AddShape(CylinderMesh, Screen + FVector(0, -200, 80), FVector(0.25f, 0.25f, 1.6f), FLinearColor(0.12f, 0.12f, 0.15f), 1);
		AddShape(CylinderMesh, Screen + FVector(0, 200, 80), FVector(0.25f, 0.25f, 1.6f), FLinearColor(0.12f, 0.12f, 0.15f), 1);
		for (int32 I = 0; I < 12; ++I)
		{
			const float Angle = 2.0f * PI * (I + 0.5f) / 12;
			const FVector2D Spot = C + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 640.0f;
			if (!IsClearOfPaths(Spot, 120.0f))
			{
				continue;
			}
			AddShape(CylinderMesh, FVector(Spot, 110), FVector(0.1f, 0.1f, 2.2f), FLinearColor(0.15f, 0.15f, 0.2f), 1);
			AddShape(SphereMesh, FVector(Spot, 225), FVector(0.32f), I % 2 ? FLinearColor(1.0f, 0.2f, 0.7f) : FLinearColor(0.1f, 0.85f, 1.0f), 1,
				FRotator::ZeroRotator, true, 6.0f);
		}
		AddLight(FVector(C + FVector2D(-300, 0), 400), FLinearColor(0.5f, 0.4f, 1.0f), 60.0f, 1800.0f, 1);
		AddLight(Screen + FVector(-100, 0, 300), FLinearColor(1.0f, 0.2f, 0.3f), 50.0f, 1000.0f, 1);
	}
	// The sea along the shore (the left of the road), from the pier past the markets and on under the road's end.
	{
		const TArray<FVector2D> Coast = {N(1) + FVector2D(700, -1500), N(2) + FVector2D(0, -1150), N(3) + FVector2D(0, -1150),
			N(5) + FVector2D(0, -1150), N(Out) + FVector2D(300, -1150)};
		AddSlab(HullAround(Coast, 700.0f, 50.0f, 41.0f), 6.0f, 30.0f, 0.0f, FLinearColor::White, FLinearColor(0.04f, 0.2f, 0.4f), 0, false,
			WaterMaterial ? UMaterialInstanceDynamic::Create(WaterMaterial, this) : nullptr);
		// A strip of beach between the town and the water.
		AddSlab(HullAround(Coast, 820.0f, 50.0f, 42.0f), 2.0f, 30.0f, 0.0f, FLinearColor(0.92f, 0.8f, 0.58f), FLinearColor(0.5f, 0.38f, 0.22f));
	}
	// 1-2 霧の桟橋: a long pier out into the water, banks of mist.
	{
		const FVector2D C = N(2);
		AddBlock(FVector(C + FVector2D(60, -720), 16), FVector(170, 760, 12), Wood, 2);
		for (int32 I = 0; I < 5; ++I)
		{
			AddShape(CylinderMesh, FVector(C + FVector2D(-10 + (I % 2) * 140, -420 - I * 160), 0), FVector(0.18f, 0.18f, 0.5f), MapScale(Wood, 0.7f), 2);
		}
		for (int32 I = 0; I < 6; ++I)
		{
			AddCloudPuff(FVector(C + FVector2D(-300 + I * 160, -1250 - (I % 3) * 120), 60), 170.0f, 2, FLinearColor(0.88f, 0.86f, 0.9f));
		}
	}
	// 1-3 朝どれ大漁市場: rows of stalls under striped awnings at the water's edge, a great tuna on a pole over them.
	{
		const FVector2D C = N(3);
		for (int32 Row = 0; Row < 2; ++Row)
		{
			for (int32 I = 0; I < 5; ++I)
			{
				const FVector2D Spot = C + FVector2D(-420 + I * 190, 380 + Row * 190);
				if (!IsClearOfPaths(Spot, 160.0f))
				{
					continue;
				}
				AddBlock(FVector(Spot, 30), FVector(150, 110, 60), Wood, 3);
				AddBlock(FVector(Spot, 135), FVector(170, 130, 10), (I + Row) % 2 ? FLinearColor(0.85f, 0.12f, 0.1f) : FLinearColor(0.95f, 0.95f, 0.92f), 3);
				for (int32 F = 0; F < 3; ++F)
				{
					AddShape(SphereMesh, FVector(Spot + FVector2D(-40 + F * 40, 0), 66), FVector(0.32f, 0.12f, 0.1f), FLinearColor(0.35f, 0.45f, 0.6f), 3);
				}
			}
		}
		const FVector Pole(C + FVector2D(-380, 250), 0.0f);
		AddShape(CylinderMesh, Pole + FVector(0, 0, 200), FVector(0.12f, 0.12f, 4.0f), FLinearColor(0.3f, 0.3f, 0.32f), 3);
		AddShape(SphereMesh, Pole + FVector(0, 0, 430), FVector(2.2f, 0.65f, 0.8f), FLinearColor(0.16f, 0.22f, 0.42f), 3);
		AddShape(SphereMesh, Pole + FVector(0, 0, 400), FVector(1.9f, 0.6f, 0.5f), FLinearColor(0.75f, 0.78f, 0.82f), 3);
		AddMesh(ConeMesh, Pole + FVector(-130, 0, 430), FRotator(90.0f, 0.0f, 0.0f), FVector(0.6f, 0.15f, 0.5f), Mid(LitMaterial, FLinearColor(0.16f, 0.22f, 0.42f)), 3);
	}
	// A lighthouse on the breakwater out in the sea, red and white, its lamp lit.
	{
		const FVector2D C = N(3) + FVector2D(450, -1500);
		AddBlock(FVector(C + FVector2D(-300, 0), 10), FVector(700, 120, 30), FLinearColor(0.55f, 0.52f, 0.5f), 3);
		for (int32 I = 0; I < 4; ++I)
		{
			AddShape(CylinderMesh, FVector(C, 60 + I * 90), FVector(0.95f - I * 0.1f, 0.95f - I * 0.1f, 0.9f),
				I % 2 ? FLinearColor(0.85f, 0.1f, 0.1f) : FLinearColor(0.95f, 0.95f, 0.92f), 3);
		}
		AddShape(SphereMesh, FVector(C, 440), FVector(0.65f), FLinearColor(1.0f, 0.92f, 0.6f), 3, FRotator::ZeroRotator, true, 8.0f);
		AddShape(ConeMesh, FVector(C, 510), FVector(0.8f, 0.8f, 0.55f), FLinearColor(0.2f, 0.2f, 0.25f), 3);
		AddLight(FVector(C, 470), FLinearColor(1.0f, 0.88f, 0.6f), 80.0f, 1400.0f, 3);
	}
	// 1-4 クレーン操車場 (MINI GAME, the anchor): stacked containers and a gantry crane.
	{
		const FVector2D C = N(4);
		const FLinearColor Boxes[] = {{0.8f, 0.15f, 0.1f}, {0.1f, 0.35f, 0.75f}, {0.95f, 0.65f, 0.1f}, {0.15f, 0.55f, 0.3f}};
		for (int32 I = 0; I < 16; ++I)
		{
			const FVector2D Spot = C + FVector2D(-380 + (I % 4) * 130, 460 + (I / 4 % 2) * 70);
			AddBlock(FVector(Spot, 30 + (I / 8) * 60), FVector(120, 55, 60), Boxes[(I * 3) % 4], 4);
		}
		const FLinearColor Yellow(1.0f, 0.75f, 0.1f);
		const FVector2D Crane = C + FVector2D(420, 560);
		for (const float Y : {-220.0f, 220.0f})
		{
			AddBlock(FVector(Crane + FVector2D(-120, Y), 260), FVector(30, 30, 520), Yellow, 4);
			AddBlock(FVector(Crane + FVector2D(120, Y), 260), FVector(30, 30, 520), Yellow, 4);
		}
		AddBlock(FVector(Crane, 530), FVector(320, 520, 30), Yellow, 4);
		AddBlock(FVector(Crane + FVector2D(0, 380), 530), FVector(60, 400, 26), Yellow, 4);
		AddBlock(FVector(Crane + FVector2D(0, 500), 380), FVector(110, 50, 55), Boxes[1], 4);
		AddShape(CylinderMesh, FVector(Crane + FVector2D(0, -60), 430), FVector(0.05f, 0.05f, 1.6f), FLinearColor(0.3f, 0.3f, 0.32f), 4);
		AddShape(ConeMesh, FVector(Crane + FVector2D(0, -60), 330), FVector(0.6f, 0.6f, 0.5f), FLinearColor(0.25f, 0.25f, 0.3f), 4, FRotator(180.0f, 0.0f, 0.0f));
		// More stacks on the other side of the road.
		for (int32 I = 0; I < 6; ++I)
		{
			const FVector2D Spot = C + FVector2D(-250 + (I % 3) * 130, -560 - (I / 3) * 70);
			if (IsClearOfPaths(Spot, 90.0f))
			{
				AddBlock(FVector(Spot, 30), FVector(120, 55, 60), Boxes[I % 4], 4);
			}
		}
	}
	// 1-5 右斜め上卸売市場 (BOSS サカサ・ニコラ): long auction sheds, tuna crates, a great tuna hung upside down over the
	// gate (the market master stands on his hands), the United States' flag.
	{
		const FVector2D C = N(5);
		for (int32 I = 0; I < 2; ++I)
		{
			const FVector2D Spot = C + FVector2D(330 + I * 420, 900);
			AddBlock(FVector(Spot, 110), FVector(380, 300, 220), FLinearColor(0.78f, 0.8f, 0.82f), 5);
			AddMesh(CylinderMesh, FVector(Spot, 220), FRotator(0.0f, 0.0f, 90.0f), FVector(3.0f, 1.4f, 3.0f), Mid(LitMaterial, FLinearColor(0.2f, 0.42f, 0.62f)), 5);
		}
		const FVector Gate(FindClearSpot(C + FVector2D(-60, 700), 260.0f), 0.0f);
		AddBlock(Gate + FVector(0, -170, 170), FVector(40, 40, 340), FLinearColor(0.7f, 0.1f, 0.1f), 5);
		AddBlock(Gate + FVector(0, 170, 170), FVector(40, 40, 340), FLinearColor(0.7f, 0.1f, 0.1f), 5);
		AddBlock(Gate + FVector(0, 0, 345), FVector(50, 420, 40), FLinearColor(0.7f, 0.1f, 0.1f), 5);
		AddShape(SphereMesh, Gate + FVector(0, 0, 250), FVector(0.65f, 2.2f, 0.8f), FLinearColor(0.16f, 0.22f, 0.42f), 5);
		AddMesh(ConeMesh, Gate + FVector(0, 0, 135), FRotator(180.0f, 0.0f, 0.0f), FVector(0.15f, 0.6f, 0.5f), Mid(LitMaterial, FLinearColor(0.16f, 0.22f, 0.42f)), 5);
		for (int32 I = 0; I < 8; ++I)
		{
			const FVector2D Spot = C + FVector2D(-620 + (I % 4) * 90, 420 + (I / 4) * 90);
			if (IsClearOfPaths(Spot, 150.0f))
			{
				AddBlock(FVector(Spot, 25 + (I % 3 == 0) * 50), FVector(80, 80, 50), FLinearColor(0.12f, 0.35f, 0.75f), 5);
			}
		}
		// Tuna leaping out of the water.
		for (int32 I = 0; I < 3; ++I)
		{
			AddMesh(SphereMesh, FVector(C + FVector2D(-200 + I * 330, -1300 - (I % 2) * 180), 90 + I * 30), FRotator(-35.0f + I * 25.0f, 0.0f, 0.0f),
				FVector(1.4f, 0.4f, 0.5f), Mid(LitMaterial, FLinearColor(0.2f, 0.28f, 0.5f)), 5);
		}
		AddFlagPole(FindClearSpot(C + FVector2D(-150, -380), 140.0f), UsRed, 5, 420.0f);
	}
	// Boats on the water.
	for (const FVector2D& Spot : {N(2) + FVector2D(350, -1650), N(3) + FVector2D(-300, -1250), N(5) + FVector2D(700, -1500), N(Out) + FVector2D(-200, -1500)})
	{
		AddBlock(FVector(Spot, 22), FVector(260, 90, 40), FLinearColor(0.9f, 0.9f, 0.88f), 0);
		AddBlock(FVector(Spot + FVector2D(-30, 0), 60), FVector(90, 70, 40), FLinearColor(0.2f, 0.4f, 0.75f), 0);
		AddShape(CylinderMesh, FVector(Spot + FVector2D(40, 0), 120), FVector(0.05f, 0.05f, 1.4f), FLinearColor(0.85f, 0.85f, 0.8f), 0);
	}
	// Gulls over the sea.
	for (int32 I = 0; I < 9; ++I)
	{
		const FVector Spot(N(2).X + I * 520.0f, N(3).Y - 900.0f - (I % 3) * 260.0f, 320.0f + (I % 4) * 60.0f);
		for (const float S : {-1.0f, 1.0f})
		{
			AddMesh(CubeMesh, Spot + FVector(0.0f, S * 28.0f, 6.0f), FRotator(0.0f, 0.0f, S * 22.0f), FVector(0.18f, 0.55f, 0.03f),
				Mid(LitMaterial, FLinearColor(0.97f, 0.97f, 0.95f)), 0);
		}
	}
	// The town's houses on the hill side of the road: white walls, red and blue roofs, in little rows.
	const FLinearColor Roofs[] = {{0.75f, 0.18f, 0.12f}, {0.2f, 0.35f, 0.6f}, {0.62f, 0.32f, 0.14f}};
	TArray<FVector2D> Houses;
	for (int32 Try = 0, Placed = 0; Try < 900 && Placed < 40; ++Try)
	{
		const FVector2D Spot(Random.FRandRange(N(2).X - 400.0f, N(Out).X), Random.FRandRange(150.0f, 1900.0f));
		float Distance = 0.0f;
		const int32 PartOwner = NearestStage(Spot, Distance);
		if (Distance > 1500.0f || !IsClearOfPaths(Spot, 260.0f)
			|| Houses.ContainsByPredicate([&Spot](const FVector2D& Other) { return FVector2D::Distance(Spot, Other) < 290.0f; })
			|| FVector2D::Distance(Spot, N(4) + FVector2D(-120, 520)) < 480.0f || FVector2D::Distance(Spot, N(4) + FVector2D(420, 560)) < 420.0f
			|| FVector2D::Distance(Spot, N(5) + FVector2D(540, 900)) < 560.0f || FVector2D::Distance(Spot, N(3) + FVector2D(-40, 470)) < 560.0f)
		{
			continue;
		}
		Houses.Add(Spot);
		const float W = Random.FRandRange(150.0f, 220.0f);
		const float H = Random.FRandRange(110.0f, 180.0f);
		const float Yaw = Random.FRandRange(-12.0f, 12.0f);
		AddBlock(FVector(Spot, H * 0.5f), FVector(W, W * 0.8f, H), FLinearColor(0.93f, 0.9f, 0.84f), PartOwner, Yaw);
		// A gabled roof (a block turned on its edge).
		AddMesh(CubeMesh, FVector(Spot, H + 10.0f), FRotator(0.0f, Yaw, 45.0f), FVector(W * 1.08f / 100.0f, W * 0.6f / 100.0f, W * 0.6f / 100.0f),
			Mid(LitMaterial, Roofs[Placed % 3]), PartOwner);
		AddMesh(CubeMesh, FVector(Spot - FVector2D(W * 0.5f + 1.0f, 0.0f).GetRotated(Yaw), H * 0.5f), FRotator(0.0f, Yaw, 0.0f), FVector(0.02f, 0.3f, 0.35f),
			Mid(GlowMaterial, FLinearColor(1.0f, 0.75f, 0.4f), 1.8f), PartOwner);
		++Placed;
	}
	// Street lamps along the road, warm.
	for (const FEdge& Edge : Edges)
	{
		const double Length = MapLength(Edge.Points);
		for (double D = 380.0; D < Length - 380.0; D += 520.0)
		{
			FVector Dir;
			const FVector P = MapAlong(Edge.Points, D, Dir);
			const FVector2D Spot = FVector2D(P) + FVector2D(-Dir.Y, Dir.X) * 190.0f;
			if (!IsClearOfPaths(Spot, 60.0f))
			{
				continue;
			}
			AddShape(CylinderMesh, FVector(Spot, 110), FVector(0.07f, 0.07f, 2.2f), FLinearColor(0.12f, 0.1f, 0.1f), 0);
			AddShape(SphereMesh, FVector(Spot, 228), FVector(0.24f), FLinearColor(1.0f, 0.78f, 0.45f), 0, FRotator::ZeroRotator, true, 5.0f);
		}
	}
}

// ---- World 2 霧氷の森 (the shima-enaga's snowy forest): snowy firs everywhere, drifts, the little white birds; a frozen pond,
// a woodcutter's hut, the ant mound, the fairies' ring, the snow lane, the great frosted tree.
void AChaosImpactWorldMap::BuildWorld2()
{
	FRandomStream Random(2234);
	const auto N = [this](const int32 Id) { return NodeAt(Id); };
	// A frozen pond beside the first stretch, and one under the fairies' ring.
	AddSlab(Blob(N(6) + FVector2D(450, -900), FVector2D(560, 380), 26, 0.12f, 5.0f), 6.0f, 6.0f, 2.0f, FLinearColor(0.62f, 0.82f, 0.95f),
		FLinearColor(0.4f, 0.55f, 0.7f), 6, false, Mid(GlowMaterial, FLinearColor(0.72f, 0.88f, 1.0f), 1.05f));
	for (int32 I = 0; I < 3; ++I)
	{
		// Skates' marks on it.
		AddMesh(CubeMesh, FVector(N(6) + FVector2D(330 + I * 110, -900 + (I - 1) * 90), 7.0f), FRotator(0.0f, 30.0f + I * 40.0f, 0.0f),
			FVector(2.2f, 0.03f, 0.01f), Mid(LitMaterial, FLinearColor(0.92f, 0.97f, 1.0f)), 6);
	}
	// Snowy firs off the road, drifts among them.
	for (int32 Try = 0, Placed = 0; Try < 1400 && Placed < 140; ++Try)
	{
		const FVector2D Spot(Random.FRandRange(BoardBounds.Min.X + 1200.0f, BoardBounds.Max.X - 1200.0f), Random.FRandRange(BoardBounds.Min.Y + 900.0f, BoardBounds.Max.Y - 900.0f));
		float Distance = 0.0f;
		const int32 PartOwner = NearestStage(Spot, Distance);
		if (Distance > 1650.0f || !IsClearOfPaths(Spot, 220.0f) || FVector2D::Distance(Spot, N(6) + FVector2D(450, -900)) < 650.0f)
		{
			continue;
		}
		if (Random.FRand() < 0.8f)
		{
			AddSnowTree(Spot, Random.FRandRange(170.0f, Distance > 1100.0f ? 460.0f : 320.0f), PartOwner, static_cast<float>(Try));
		}
		else
		{
			const float S = Random.FRandRange(1.2f, 2.6f);
			AddShape(SphereMesh, FVector(Spot, 0.0f), FVector(S, S * 0.8f, S * 0.45f), FLinearColor(0.93f, 0.96f, 1.0f), PartOwner);
		}
		++Placed;
	}
	for (int32 Try = 0, Placed = 0; Try < 600 && Placed < 18; ++Try)
	{
		const FVector2D Spot(Random.FRandRange(N(6).X - 600.0f, N(10).X + 600.0f), Random.FRandRange(-1400.0f, 1700.0f));
		float Distance = 0.0f;
		const int32 PartOwner = NearestStage(Spot, Distance);
		if (Distance > 900.0f || !IsClearOfPaths(Spot, 140.0f))
		{
			continue;
		}
		const int32 Flock = 1 + Placed % 3;
		for (int32 B = 0; B < Flock; ++B)
		{
			AddSimae(FVector(Spot + FVector2D(B * 55.0f, (B % 2) * 40.0f), 0.0f), Random.FRandRange(120.0f, 240.0f), 2.2f, PartOwner);
		}
		++Placed;
	}
	// The woodcutter's hut near the way in, smoke from its chimney, logs stacked by it.
	{
		const FVector2D C = N(6) + FVector2D(-650, 700);
		AddBlock(FVector(C, 80), FVector(240, 200, 160), FLinearColor(0.42f, 0.26f, 0.14f), 6);
		AddMesh(CubeMesh, FVector(C, 175), FRotator(0.0f, 0.0f, 45.0f), FVector(2.6f, 1.5f, 1.5f), Mid(LitMaterial, FLinearColor(0.93f, 0.96f, 1.0f)), 6);
		AddBlock(FVector(C + FVector2D(60, 60), 250), FVector(40, 40, 120), FLinearColor(0.35f, 0.3f, 0.3f), 6);
		AddMesh(CubeMesh, FVector(C - FVector2D(121, 0), 80), FRotator::ZeroRotator, FVector(0.02f, 0.4f, 0.4f), Mid(GlowMaterial, FLinearColor(1.0f, 0.7f, 0.35f), 2.0f), 6);
		for (int32 I = 0; I < 3; ++I)
		{
			AddCloudPuff(FVector(C + FVector2D(60 + I * 30, 60 + I * 40), 330 + I * 70), 60.0f + I * 20.0f, 6, FLinearColor(0.75f, 0.76f, 0.8f));
		}
		for (int32 I = 0; I < 5; ++I)
		{
			AddMesh(CylinderMesh, FVector(C + FVector2D(-200, -60 + (I % 3) * 40), 18 + (I / 3) * 34), FRotator(0.0f, 0.0f, 90.0f), FVector(0.32f, 0.32f, 1.2f),
				Mid(LitMaterial, FLinearColor(0.5f, 0.32f, 0.18f)), 6);
		}
		AddLight(FVector(C - FVector2D(200, 0), 150), FLinearColor(1.0f, 0.7f, 0.4f), 40.0f, 700.0f, 6);
	}
	// 2-2 ぬくぬく地下迷宮: an ant mound poking out of the snow, dark holes, an ant keeping watch.
	{
		const FVector2D C = N(7) + FVector2D(150, 620);
		AddShape(ConeMesh, FVector(C, 100), FVector(5.5f, 5.5f, 2.0f), FLinearColor(0.45f, 0.3f, 0.16f), 7);
		AddShape(ConeMesh, FVector(C, 175), FVector(3.0f, 3.0f, 0.6f), FLinearColor(0.95f, 0.97f, 1.0f), 7);
		for (const FVector2D& Hole : {FVector2D(-170, -50), FVector2D(-50, -170), FVector2D(-100, 110)})
		{
			AddShape(SphereMesh, FVector(C + Hole, 80), FVector(0.4f, 0.4f, 0.25f), FLinearColor(0.03f, 0.02f, 0.01f), 7);
		}
		const FVector Ant(C + FVector2D(-330, -120), 0.0f);
		for (int32 I = 0; I < 3; ++I)
		{
			AddShape(SphereMesh, Ant + FVector(I * -38.0f, 0, 34 + I * 4), FVector(0.36f - I * 0.04f), FLinearColor(0.35f, 0.15f, 0.08f), 7);
		}
	}
	// 2-3 星降る舞踏会: a ring of glowing snowflakes over a round of ice (the dodge fairies' ballroom).
	{
		const FVector2D C = N(8) + FVector2D(0, 700);
		AddSlab(Blob(C, FVector2D(380, 380), 36, 0.0f, 0.0f), 7.0f, 6.0f, 2.0f, FLinearColor(0.75f, 0.85f, 1.0f), FLinearColor(0.4f, 0.5f, 0.7f), 8, false,
			Mid(GlowMaterial, FLinearColor(0.72f, 0.82f, 1.0f), 1.1f));
		for (int32 I = 0; I < 12; ++I)
		{
			const float Angle = 2.0f * PI * I / 12;
			AddShape(SphereMesh, FVector(C + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 300.0f, 60 + (I % 3) * 30), FVector(0.22f),
				I % 2 ? FLinearColor(0.5f, 0.9f, 1.0f) : FLinearColor(0.9f, 0.7f, 1.0f), 8, FRotator::ZeroRotator, true, 8.0f);
		}
		AddLight(FVector(C, 150), FLinearColor(0.5f, 0.9f, 1.0f), 60.0f, 900.0f, 8);
	}
	// 2-4 雪だるまボウリング (MINI GAME, the snow ball): a lane of packed snow, ten snowman pins, a great snowball at its end.
	{
		const FVector2D C = N(9) + FVector2D(0, -650);
		AddBlock(FVector(C, 4), FVector(900, 240, 8), FLinearColor(0.82f, 0.9f, 1.0f), 9);
		for (int32 Row = 0, K = 0; Row < 4; ++Row)
		{
			for (int32 I = 0; I <= Row; ++I, ++K)
			{
				const FVector2D Pin = C + FVector2D(220 + Row * 70, (I - Row * 0.5f) * 70);
				AddShape(SphereMesh, FVector(Pin, 28), FVector(0.5f), FLinearColor(0.96f, 0.97f, 1.0f), 9);
				AddShape(SphereMesh, FVector(Pin, 70), FVector(0.34f), FLinearColor(0.96f, 0.97f, 1.0f), 9);
			}
		}
		AddShape(SphereMesh, FVector(C + FVector2D(-330, 0), 95), FVector(1.9f), FLinearColor(0.93f, 0.96f, 1.0f), 9);
	}
	// Snowmen here and there.
	for (const FVector2D& Spot : {N(7) + FVector2D(-500, -500), N(9) + FVector2D(450, 600), N(10) + FVector2D(700, -700)})
	{
		if (!IsClearOfPaths(Spot, 100.0f))
		{
			continue;
		}
		float Distance = 0.0f;
		const int32 PartOwner = NearestStage(Spot, Distance);
		AddShape(SphereMesh, FVector(Spot, 45), FVector(0.95f), FLinearColor(0.96f, 0.97f, 1.0f), PartOwner);
		AddShape(SphereMesh, FVector(Spot, 125), FVector(0.62f), FLinearColor(0.96f, 0.97f, 1.0f), PartOwner);
		AddShape(ConeMesh, FVector(Spot - FVector2D(34, 0), 128), FVector(0.08f, 0.08f, 0.3f), FLinearColor(1.0f, 0.45f, 0.1f), PartOwner, FRotator(90.0f, 180.0f, 0.0f));
		AddShape(CylinderMesh, FVector(Spot, 172), FVector(0.45f, 0.45f, 0.35f), FLinearColor(0.1f, 0.1f, 0.12f), PartOwner);
	}
	// 2-5 霧氷の巣 (BOSS シマエナガ): the great frosted tree, its nest at the top, birds on it.
	{
		const FVector2D C = N(10) + FVector2D(300, 700);
		AddShape(CylinderMesh, FVector(C, 350), FVector(2.4f, 2.4f, 7.0f), FLinearColor(0.35f, 0.24f, 0.16f), 10);
		AddShape(SphereMesh, FVector(C, 760), FVector(7.0f, 7.0f, 4.0f), FLinearColor(0.85f, 0.92f, 0.98f), 10);
		AddShape(SphereMesh, FVector(C + FVector2D(-250, -200), 640), FVector(4.0f, 4.0f, 2.6f), FLinearColor(0.78f, 0.88f, 0.96f), 10);
		AddShape(SphereMesh, FVector(C + FVector2D(250, 200), 650), FVector(4.0f, 4.0f, 2.6f), FLinearColor(0.78f, 0.88f, 0.96f), 10);
		AddShape(CylinderMesh, FVector(C + FVector2D(-120, -260), 950), FVector(1.8f, 1.8f, 0.4f), FLinearColor(0.5f, 0.38f, 0.22f), 10);
		AddSimae(FVector(C + FVector2D(-150, -250), 930), 200.0f, 2.6f, 10);
		AddSimae(FVector(C + FVector2D(-70, -290), 935), 160.0f, 2.6f, 10);
		AddFlagPole(N(10) + FVector2D(-150, -380), UsRed, 10, 420.0f);
	}
	// Lanterns along the road.
	for (const FEdge& Edge : Edges)
	{
		const double Length = MapLength(Edge.Points);
		for (double D = 420.0; D < Length - 420.0; D += 560.0)
		{
			FVector Dir;
			const FVector P = MapAlong(Edge.Points, D, Dir);
			const FVector2D Spot = FVector2D(P) - FVector2D(-Dir.Y, Dir.X) * 185.0f;
			if (!IsClearOfPaths(Spot, 60.0f))
			{
				continue;
			}
			AddShape(CylinderMesh, FVector(Spot, 70), FVector(0.08f, 0.08f, 1.4f), FLinearColor(0.3f, 0.2f, 0.12f), 0);
			AddShape(CubeMesh, FVector(Spot, 150), FVector(0.22f, 0.22f, 0.26f), FLinearColor(1.0f, 0.72f, 0.38f), 0, FRotator::ZeroRotator, true, 4.0f);
			AddShape(ConeMesh, FVector(Spot, 180), FVector(0.3f, 0.3f, 0.12f), FLinearColor(0.93f, 0.96f, 1.0f), 0);
		}
	}
}

// ---- World 3 天空の参道: islands above the sea of clouds, stone bridges between them, red gates, the windy bridge, the
// lighthouse, the rings, the temple and its gate.
void AChaosImpactWorldMap::BuildWorld3()
{
	FRandomStream Random(3234);
	const auto N = [this](const int32 Id) { return NodeAt(Id); };
	const FLinearColor Marble(0.92f, 0.88f, 0.8f);
	// Stone bridges along the road between the islands (the player runs on them), lanterns on their rails.
	for (const FEdge& Edge : Edges)
	{
		AddStrip(Edge.Points, 330.0f, 2.0f, 70.0f, FLinearColor(0.72f, 0.68f, 0.6f), 0, false, 0.0f, true);
		const double Length = MapLength(Edge.Points);
		for (const float S : {-1.0f, 1.0f})
		{
			// (To the side of the road, clear of the pedestals at its ends.)
			TArray<FVector> Rail;
			for (double D = 340.0; D <= Length - 340.0; D += 60.0)
			{
				FVector Dir;
				const FVector P = MapAlong(Edge.Points, D, Dir);
				Rail.Add(P + FVector(-Dir.Y, Dir.X, 0.0f) * 175.0f * S);
			}
			if (Rail.Num() > 1)
			{
				AddStrip(Rail, 22.0f, 42.0f, 40.0f, FLinearColor(0.85f, 0.15f, 0.1f), 0);
			}
		}
		for (double D = 420.0; D < Length - 420.0; D += 400.0)
		{
			FVector Dir;
			const FVector P = MapAlong(Edge.Points, D, Dir);
			for (const float S : {-1.0f, 1.0f})
			{
				const FVector2D Spot = FVector2D(P) + FVector2D(-Dir.Y, Dir.X) * 175.0f * S;
				AddShape(CylinderMesh, FVector(Spot, 60), FVector(0.14f, 0.14f, 1.0f), FLinearColor(0.85f, 0.15f, 0.1f), 0);
				AddShape(SphereMesh, FVector(Spot, 120), FVector(0.16f), FLinearColor(1.0f, 0.82f, 0.45f), 0, FRotator::ZeroRotator, true, 4.0f);
			}
		}
	}
	// The road's end island: a little one of its own at the way in.
	{
		const FVector2D C = N(GetRoadIn(3));
		AddSlab(Blob(C, FVector2D(420, 380), 14, 0.2f, 61.0f), 0.0f, 100.0f, 20.0f, GetTheme().BoardTop, GetTheme().BoardSide, 0, true);
		AddSlab(Blob(C, FVector2D(280, 240), 10, 0.3f, 62.0f), -100.0f, 300.0f, 0.0f, MapScale(GetTheme().BoardSide, 0.8f), MapScale(GetTheme().BoardSide, 0.6f));
	}
	// Clouds drifting round the islands.
	for (int32 I = 0; I < 40; ++I)
	{
		const FVector2D Spot(Random.FRandRange(BoardBounds.Min.X + 900.0f, BoardBounds.Max.X - 900.0f), Random.FRandRange(-2600.0f, 2300.0f));
		if (!IsClearOfPaths(Spot, 420.0f))
		{
			continue;
		}
		float Distance = 0.0f;
		const int32 PartOwner = NearestStage(Spot, Distance);
		AddCloudPuff(FVector(Spot, Random.FRandRange(-260.0f, 80.0f)), Random.FRandRange(180.0f, 340.0f), PartOwner, FLinearColor(0.98f, 0.97f, 1.0f));
	}
	// Waterfalls pouring off the islands' edges into the clouds.
	for (const int32 Id : {11, 13, 15})
	{
		const FVector2D Edge = N(Id) + FVector2D(-200.0f, Id == 13 ? 690.0f : -640.0f);
		AddMesh(CubeMesh, FVector(Edge, -300.0f), FRotator::ZeroRotator, FVector(1.1f, 0.06f, 6.0f), Mid(GlowMaterial, FLinearColor(0.75f, 0.9f, 1.0f), 1.3f), Id);
		AddCloudPuff(FVector(Edge, -620.0f), 160.0f, Id, FLinearColor(0.95f, 0.97f, 1.0f));
	}
	// Trees and stone lanterns on the islands.
	for (int32 Try = 0, Placed = 0; Try < 800 && Placed < 46; ++Try)
	{
		const int32 Pick = Random.RandRange(0, Nodes.Num() - 1);
		if (IsRoadEnd(Nodes[Pick].Id))
		{
			continue;
		}
		const float Angle = Random.FRandRange(0.0f, 2.0f * PI);
		const float Dist = Random.FRandRange(320.0f, 600.0f);
		const FVector2D Spot = Nodes[Pick].At + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle) * 0.85f) * Dist;
		if (!IsClearOfPaths(Spot, 200.0f))
		{
			continue;
		}
		if (Placed % 4 == 3)
		{
			AddShape(CylinderMesh, FVector(Spot, 40), FVector(0.3f, 0.3f, 0.8f), Marble, Nodes[Pick].Id);
			AddShape(CubeMesh, FVector(Spot, 95), FVector(0.45f, 0.45f, 0.3f), FLinearColor(1.0f, 0.8f, 0.45f), Nodes[Pick].Id, FRotator::ZeroRotator, true, 2.5f);
			AddShape(ConeMesh, FVector(Spot, 130), FVector(0.7f, 0.7f, 0.3f), MapScale(Marble, 0.8f), Nodes[Pick].Id);
		}
		else
		{
			AddTree(Spot, Random.FRandRange(160.0f, 280.0f), Placed % 2 ? FLinearColor(0.15f, 0.48f, 0.18f) : FLinearColor(0.95f, 0.6f, 0.75f), Nodes[Pick].Id,
				static_cast<float>(Try));
		}
		++Placed;
	}
	// 3-1 雲海の参道: a row of red gates beside the road.
	for (int32 I = 0; I < 4; ++I)
	{
		const FVector2D Spot = N(11) + FVector2D(-300 + I * 200, 620);
		const FLinearColor Red(0.85f, 0.12f, 0.08f);
		AddShape(CylinderMesh, FVector(Spot + FVector2D(0, -150), 160), FVector(0.26f, 0.26f, 3.2f), Red, 11);
		AddShape(CylinderMesh, FVector(Spot + FVector2D(0, 150), 160), FVector(0.26f, 0.26f, 3.2f), Red, 11);
		AddBlock(FVector(Spot, 330), FVector(40, 420, 30), Red, 11);
		AddBlock(FVector(Spot, 355), FVector(50, 480, 22), FLinearColor(0.08f, 0.06f, 0.06f), 11);
	}
	// 3-2 風の吊り橋: a rope bridge between two cloud peaks, its towers leaning in the wind.
	{
		const FVector2D C = N(12) + FVector2D(0, -560);
		for (const float X : {-330.0f, 330.0f})
		{
			AddCloudPuff(FVector(C + FVector2D(X, 0), 40), 260.0f, 12, FLinearColor(0.97f, 0.97f, 1.0f));
			AddBlock(FVector(C + FVector2D(X, -90), 180), FVector(30, 30, 300), Wood, 12);
			AddBlock(FVector(C + FVector2D(X, 90), 180), FVector(30, 30, 300), Wood, 12);
		}
		AddBlock(FVector(C, 70), FVector(640, 120, 10), Wood, 12);
		for (const float Y : {-90.0f, 90.0f})
		{
			AddMesh(CubeMesh, FVector(C + FVector2D(0, Y), 210), FRotator::ZeroRotator, FVector(6.6f, 0.03f, 0.03f), Mid(LitMaterial, FLinearColor(0.7f, 0.6f, 0.4f)), 12);
		}
		for (int32 I = 0; I < 4; ++I)
		{
			AddMesh(CubeMesh, FVector(C + FVector2D(-200 + I * 130, -260 - (I % 2) * 120), 240 + I * 30), FRotator(0.0f, 70.0f, 0.0f),
				FVector(3.0f, 0.03f, 0.03f), Mid(GlowMaterial, FLinearColor(0.8f, 0.95f, 1.0f), 1.5f), 12);
		}
	}
	// 3-3 雲間の灯台: a lighthouse on a cloud, its lamp lit.
	{
		const FVector2D C = N(13) + FVector2D(0, -560);
		AddCloudPuff(FVector(C, 20), 320.0f, 13, FLinearColor(0.95f, 0.95f, 1.0f));
		for (int32 I = 0; I < 5; ++I)
		{
			AddShape(CylinderMesh, FVector(C, 80 + I * 100), FVector(1.3f - I * 0.12f, 1.3f - I * 0.12f, 1.0f),
				I % 2 ? FLinearColor(0.85f, 0.1f, 0.1f) : FLinearColor(0.95f, 0.95f, 0.92f), 13);
		}
		AddShape(SphereMesh, FVector(C, 590), FVector(0.9f), FLinearColor(1.0f, 0.95f, 0.6f), 13, FRotator::ZeroRotator, true, 8.0f);
		AddShape(ConeMesh, FVector(C, 680), FVector(1.1f, 1.1f, 0.8f), FLinearColor(0.2f, 0.2f, 0.25f), 13);
		AddLight(FVector(C, 630), FLinearColor(1.0f, 0.9f, 0.6f), 120.0f, 1600.0f, 13);
	}
	// 3-4 雲のリングくぐり (MINI GAME, the drive ball): rings of light over the clouds, a golden bell at the end.
	{
		const FVector2D C = N(14) + FVector2D(0, 560);
		for (int32 R = 0; R < 3; ++R)
		{
			const FVector Center(C + FVector2D(-260 + R * 260, (R % 2) * 120), 220 + R * 40);
			for (int32 I = 0; I < 16; ++I)
			{
				const float Angle = 2.0f * PI * I / 16;
				AddShape(SphereMesh, Center + FVector(0, FMath::Cos(Angle) * 110, FMath::Sin(Angle) * 110), FVector(0.14f),
					FLinearColor(0.55f, 0.85f, 1.0f), 14, FRotator::ZeroRotator, true, 6.0f);
			}
		}
		const FVector Bell(C + FVector2D(420, 0), 0.0f);
		AddShape(CylinderMesh, Bell + FVector(0, -110, 180), FVector(0.12f, 0.12f, 3.6f), FLinearColor(0.85f, 0.12f, 0.08f), 14);
		AddShape(CylinderMesh, Bell + FVector(0, 110, 180), FVector(0.12f, 0.12f, 3.6f), FLinearColor(0.85f, 0.12f, 0.08f), 14);
		AddBlock(Bell + FVector(0, 0, 365), FVector(30, 260, 20), FLinearColor(0.85f, 0.12f, 0.08f), 14);
		AddShape(ConeMesh, Bell + FVector(0, 0, 300), FVector(0.9f, 0.9f, 1.0f), FLinearColor(1.0f, 0.78f, 0.3f), 14);
	}
	// 3-5 空中神殿: colonnades either side, a golden ring round the altar.
	{
		const FVector2D C = N(15);
		for (const float Side : {-1.0f, 1.0f})
		{
			for (int32 I = 0; I < 5; ++I)
			{
				AddPillar(C + FVector2D(-400 + I * 220, Side * 560), 440.0f, 34.0f, Marble, 15);
			}
			AddBlock(FVector(C + FVector2D(40, Side * 560), 470), FVector(1100, 150, 40), FLinearColor(1.0f, 0.75f, 0.3f), 15);
			AddBlock(FVector(C + FVector2D(40, Side * 620), 500), FVector(1060, 90, 30), Marble, 15);
		}
		AddSlab(Blob(C, FVector2D(470, 470), 48, 0.0f, 0.0f), 14.0f, 10.0f, 4.0f, FLinearColor(1.0f, 0.8f, 0.35f), FLinearColor(0.6f, 0.4f, 0.1f), 15);
		AddLight(FVector(C, 500), FLinearColor(1.0f, 0.8f, 0.5f), 80.0f, 1600.0f, 15);
	}
	// Little islands drifting off the edges.
	for (int32 I = 0; I < 10; ++I)
	{
		const FVector2D Spot(BoardBounds.Min.X + 1800.0f + I * 900.0f, (I % 2 ? 1.0f : -1.0f) * Random.FRandRange(2300.0f, 3000.0f));
		const float Size = Random.FRandRange(220.0f, 420.0f);
		const float Z = Random.FRandRange(-400.0f, 200.0f);
		AddSlab(Blob(Spot, FVector2D(Size, Size * 0.8f), 12, 0.25f, I * 3.0f), Z, Size * 0.9f, 12.0f, GetTheme().BoardTop, GetTheme().BoardSide);
		AddTree(Spot, Size * 0.6f, FLinearColor(0.15f, 0.45f, 0.15f), 0, I * 7.0f);
	}
}

// ---- World 4 合衆国 氷の州: the border's watchtowers by the sky gate; the railway across the snow to the station, the
// crystal cave, the mirrors, the rink of statues, the ski field; ice spikes everywhere, an aurora over the far side.
void AChaosImpactWorldMap::BuildWorld4()
{
	FRandomStream Random(4321);
	const auto N = [this](const int32 Id) { return NodeAt(Id); };
	const int32 Border = GateToMap1;
	// The border: watchtowers with searchlights either side of the gate, walls going off.
	for (const float Side : {-1.0f, 1.0f})
	{
		const FVector2D Spot = N(Border) + FVector2D(-200, Side * 760);
		AddBlock(FVector(Spot, 260), FVector(180, 180, 520), FLinearColor(0.08f, 0.07f, 0.1f), Border);
		AddBlock(FVector(Spot, 540), FVector(260, 260, 60), FLinearColor(0.25f, 0.03f, 0.05f), Border);
		AddShape(SphereMesh, FVector(Spot, 600), FVector(0.5f), RedGlow, Border, FRotator::ZeroRotator, true, 10.0f);
		AddLight(FVector(Spot, 640), RedGlow, 80.0f, 1300.0f, Border);
	}
	for (int32 I = 0; I < 7; ++I)
	{
		for (const float Side : {-1.0f, 1.0f})
		{
			const FVector2D Spot = N(Border) + FVector2D(-500 + I * 40, Side * (1100 + I * 120));
			AddBlock(FVector(Spot, 70), FVector(60, 180, 140), FLinearColor(0.1f, 0.09f, 0.12f), Border, Side * 30.0f);
		}
	}
	// Sheets of ice (lit from beneath) by the cave and the rink.
	for (const FVector2D& Spot : {N(18) + FVector2D(-100, 1000), N(16) + FVector2D(-700, 900)})
	{
		float Distance = 0.0f;
		const int32 PartOwner = NearestStage(Spot, Distance);
		AddSlab(Blob(Spot, FVector2D(620, 380), 24, 0.15f, Spot.X * 0.01f), 6.0f, 6.0f, 2.0f, FLinearColor::White, FLinearColor(0.2f, 0.4f, 0.6f), PartOwner, false,
			Mid(GlowMaterial, FLinearColor(0.25f, 0.5f, 0.8f), 0.9f));
	}
	// The railway: across the board past the station, sleepers under the rails.
	{
		// (Past the station, then curving away from the road to run off the board's far side.)
		TArray<FVector> Rail;
		for (int32 I = 0; I <= 34; ++I)
		{
			const float X = N(16).X - 1800.0f + I * 200.0f;
			const float Away = FMath::SmoothStep(static_cast<float>(N(16).X) + 400.0f, static_cast<float>(N(16).X) + 1500.0f, X);
			Rail.Add(FVector(X, N(16).Y - 880.0f - Away * 1200.0f, 0.0f));
		}
		AddStrip(Rail, 150.0f, 5.0f, 6.0f, FLinearColor(0.28f, 0.22f, 0.18f), 16);
		for (const float S : {-1.0f, 1.0f})
		{
			TArray<FVector> One = Rail;
			for (FVector& P : One)
			{
				P.Y += S * 45.0f;
			}
			AddStrip(One, 10.0f, 12.0f, 6.0f, FLinearColor(0.65f, 0.68f, 0.75f), 16);
		}
	}
	// 4-1 雪原の駅: a platform and a train at it, a station roof.
	{
		const FVector2D C = N(16);
		AddBlock(FVector(C + FVector2D(50, -690), 30), FVector(700, 160, 60), FLinearColor(0.3f, 0.32f, 0.38f), 16);
		AddBlock(FVector(C + FVector2D(50, -690), 230), FVector(720, 200, 16), FLinearColor(0.5f, 0.12f, 0.12f), 16);
		for (const float X : {-260.0f, 50.0f, 360.0f})
		{
			AddShape(CylinderMesh, FVector(C + FVector2D(X, -690), 130), FVector(0.1f, 0.1f, 2.0f), FLinearColor(0.2f, 0.2f, 0.24f), 16);
		}
		for (int32 I = 0; I < 3; ++I)
		{
			AddBlock(FVector(C + FVector2D(-200 + I * 260, -880), 90), FVector(240, 130, 150), I == 0 ? RedGlow * 0.5f : FLinearColor(0.15f, 0.18f, 0.3f), 16);
			AddMesh(CubeMesh, FVector(C + FVector2D(-200 + I * 260, -814), 110), FRotator::ZeroRotator, FVector(1.9f, 0.02f, 0.3f),
				Mid(GlowMaterial, FLinearColor(1.0f, 0.85f, 0.5f), 1.6f), 16);
		}
		AddLight(FVector(C + FVector2D(50, -690), 200), FLinearColor(1.0f, 0.85f, 0.6f), 50.0f, 900.0f, 16);
	}
	// Ice spikes and drifts off the road.
	for (int32 Try = 0, Placed = 0; Try < 1000 && Placed < 90; ++Try)
	{
		const FVector2D Spot(Random.FRandRange(BoardBounds.Min.X + 1200.0f, BoardBounds.Max.X - 1200.0f), Random.FRandRange(BoardBounds.Min.Y + 900.0f, BoardBounds.Max.Y - 900.0f));
		float Distance = 0.0f;
		const int32 PartOwner = NearestStage(Spot, Distance);
		if (Distance > 1650.0f || !IsClearOfPaths(Spot, 210.0f))
		{
			continue;
		}
		if (Random.FRand() < 0.8f)
		{
			const float H = Random.FRandRange(120.0f, Distance > 1100.0f ? 560.0f : 380.0f);
			AddShape(ConeMesh, FVector(Spot, H * 0.5f), FVector(H / 260.0f, H / 260.0f, H / 100.0f), FLinearColor(0.35f, 0.75f, 1.0f), PartOwner,
				FRotator(Random.FRandRange(-12.0f, 12.0f), 0.0f, Random.FRandRange(-12.0f, 12.0f)), true, 0.9f);
		}
		else
		{
			AddShape(SphereMesh, FVector(Spot, 0), FVector(Random.FRandRange(2.0f, 4.0f), Random.FRandRange(2.0f, 4.0f), 0.55f),
				FLinearColor(0.3f, 0.4f, 0.58f), PartOwner);
		}
		++Placed;
	}
	// 4-2 氷晶の洞窟: a mound of glowing crystals round a cave mouth.
	{
		const FVector2D C = N(17) + FVector2D(0, 650);
		AddShape(SphereMesh, FVector(C, 60), FVector(5.0f, 4.0f, 2.4f), FLinearColor(0.45f, 0.58f, 0.8f), 17);
		AddShape(SphereMesh, FVector(C + FVector2D(-230, 0), 70), FVector(1.2f, 1.6f, 1.2f), FLinearColor(0.04f, 0.06f, 0.12f), 17);
		for (int32 I = 0; I < 9; ++I)
		{
			const float Angle = 2.0f * PI * I / 9;
			const float H = 180.0f + (I % 3) * 70.0f;
			AddShape(ConeMesh, FVector(C + FVector2D(FMath::Cos(Angle) * 220, FMath::Sin(Angle) * 180), 120 + H * 0.4f), FVector(0.5f, 0.5f, H / 100.0f),
				FLinearColor(0.45f, 0.85f, 1.0f), 17, FRotator(FMath::Cos(Angle) * 18.0f, 0.0f, FMath::Sin(Angle) * 18.0f), true, 2.0f);
		}
		AddLight(FVector(C, 200), FLinearColor(0.4f, 0.8f, 1.0f), 60.0f, 900.0f, 17);
	}
	// 4-3 氷鏡の回廊: tall mirror panels and the president's statues between them.
	for (int32 I = 0; I < 5; ++I)
	{
		AddMesh(CubeMesh, FVector(N(18) + FVector2D(-300 + I * 160, 620 + (I % 2) * 80), 200), FRotator(0.0f, 20.0f * (I % 2 ? 1 : -1), 0.0f),
			FVector(0.08f, 1.2f, 4.0f), Mid(GlowMaterial, FLinearColor(0.4f, 0.8f, 1.0f), 1.6f), 18);
		if (I < 4)
		{
			const FVector2D Statue = N(18) + FVector2D(-220 + I * 160, 820);
			AddShape(CylinderMesh, FVector(Statue, 40), FVector(0.5f, 0.5f, 0.8f), FLinearColor(0.3f, 0.32f, 0.4f), 18);
			AddShape(SphereMesh, FVector(Statue, 140), FVector(0.7f), FLinearColor(0.75f, 0.9f, 1.0f), 18);
		}
	}
	// 4-4 氷像ビリヤード (MINI GAME, the thunder ball): an ice rink with banked walls, statues of the president to break.
	{
		const FVector2D C = N(19) + FVector2D(0, -650);
		AddBlock(FVector(C, 5), FVector(820, 460, 10), FLinearColor(0.7f, 0.88f, 1.0f), 19);
		for (const float Y : {-240.0f, 240.0f})
		{
			AddBlock(FVector(C + FVector2D(0, Y), 30), FVector(840, 24, 50), FLinearColor(0.5f, 0.75f, 0.95f), 19);
		}
		for (const float X : {-420.0f, 420.0f})
		{
			AddBlock(FVector(C + FVector2D(X, 0), 30), FVector(24, 480, 50), FLinearColor(0.5f, 0.75f, 0.95f), 19);
		}
		for (int32 I = 0; I < 4; ++I)
		{
			const FVector2D Spot = C + FVector2D(-240 + I * 160, (I % 2 ? 1 : -1) * 110);
			AddShape(CylinderMesh, FVector(Spot, 60), FVector(0.6f, 0.6f, 1.0f), FLinearColor(0.6f, 0.85f, 1.0f), 19);
			AddShape(SphereMesh, FVector(Spot, 150), FVector(0.65f), FLinearColor(0.75f, 0.92f, 1.0f), 19, FRotator::ZeroRotator, true, 0.8f);
		}
		AddShape(SphereMesh, FVector(C + FVector2D(-360, 0), 40), FVector(0.4f), FLinearColor(1.0f, 0.95f, 0.3f), 19, FRotator::ZeroRotator, true, 6.0f);
	}
	// 4-5 吹雪のスキー場 (BOSS Robo): a ski slope with its lift and a lodge, the United States' flag.
	{
		const FVector2D C = N(20) + FVector2D(250, 720);
		AddMesh(CubeMesh, FVector(C, 160), FRotator(-16.0f, 0.0f, 0.0f), FVector(9.0f, 4.0f, 1.0f), Mid(LitMaterial, FLinearColor(0.85f, 0.9f, 1.0f)), 20);
		for (int32 I = 0; I < 4; ++I)
		{
			const FVector2D Spot = C + FVector2D(-380 + I * 250, -230);
			AddShape(CylinderMesh, FVector(Spot, 140 + I * 70), FVector(0.1f, 0.1f, 2.8f + I * 1.4f), FLinearColor(0.3f, 0.3f, 0.35f), 20);
			AddBlock(FVector(Spot, 280 + I * 140), FVector(20, 120, 14), FLinearColor(0.85f, 0.12f, 0.1f), 20);
		}
		AddBuilding(C + FVector2D(-650, 150), FVector(240, 260, 220), FLinearColor(0.35f, 0.22f, 0.15f), FLinearColor(1.0f, 0.75f, 0.35f), 20);
		AddFlagPole(N(20) + FVector2D(-150, -380), RedGlow * 0.8f, 20, 420.0f);
		AddLight(FVector(C, 500), FLinearColor(0.6f, 0.8f, 1.0f), 70.0f, 1500.0f, 20);
	}
	// The aurora over the far side: tall curtains of green and blue light, high above.
	for (int32 I = 0; I < 70; ++I)
	{
		const float T = I / 69.0f;
		const FVector Spot(FMath::Lerp(N(16).X - 400.0f, BoardBounds.Max.X - 300.0f, T), BoardBounds.Max.Y - 800.0f + FMath::Sin(T * 9.0f) * 500.0f,
			1300.0f + FMath::Sin(T * 23.0f) * 120.0f);
		const float Tall = 4.0f + 3.0f * FMath::Abs(FMath::Sin(T * 17.0f + 0.4f));
		AddMesh(CubeMesh, Spot, FRotator::ZeroRotator, FVector(0.05f, 0.05f, Tall), Mid(GlowMaterial, FMath::Lerp(FLinearColor(0.2f, 1.0f, 0.6f),
			FLinearColor(0.3f, 0.55f, 1.0f), 0.5f + 0.5f * FMath::Sin(T * 7.0f)), 1.2f), 0);
	}
	// Street lamps, cold white, along the road.
	for (const FEdge& Edge : Edges)
	{
		const double Length = MapLength(Edge.Points);
		for (double D = 400.0; D < Length - 400.0; D += 540.0)
		{
			FVector Dir;
			const FVector P = MapAlong(Edge.Points, D, Dir);
			const FVector2D Spot = FVector2D(P) + FVector2D(-Dir.Y, Dir.X) * 190.0f;
			if (!IsClearOfPaths(Spot, 60.0f))
			{
				continue;
			}
			AddShape(CylinderMesh, FVector(Spot, 120), FVector(0.07f, 0.07f, 2.4f), FLinearColor(0.12f, 0.13f, 0.18f), 0);
			AddShape(SphereMesh, FVector(Spot, 245), FVector(0.24f), FLinearColor(0.75f, 0.9f, 1.0f), 0, FRotator::ZeroRotator, true, 5.0f);
		}
	}
}

// ---- World 5 合衆国 炎の州: rivers of lava, a volcano smoking behind; the hot spring town, the foundry, the arena, the
// lava crossing, the data centre; glowing cracks in the black rock.
void AChaosImpactWorldMap::BuildWorld5()
{
	FRandomStream Random(5321);
	const auto N = [this](const int32 Id) { return NodeAt(Id); };
	// Rivers of lava across the far side (behind the road), a crossing one ahead of the arena.
	for (int32 River = 0; River < 3; ++River)
	{
		TArray<FVector> Flow;
		const float Y0 = N(23).Y + 1000.0f + River * 330.0f;
		for (int32 S = 0; S <= 26; ++S)
		{
			const float X = N(21).X - 1200.0f + S * 260.0f;
			Flow.Add(FVector(X, Y0 + FMath::Sin(S * 0.6f + River) * 200.0f, 0.0f));
		}
		AddStrip(Flow, 150.0f - River * 30.0f, 9.0f, 4.0f, FLinearColor(1.0f, 0.16f, 0.01f), River == 0 ? 23 : River == 1 ? 22 : 24, true, 0.9f);
		// Its banks a little raised and dark.
		AddStrip(Flow, 230.0f - River * 30.0f, 7.0f, 4.0f, FLinearColor(0.06f, 0.03f, 0.02f), River == 0 ? 23 : River == 1 ? 22 : 24);
	}
	// Glowing cracks in the rock.
	for (int32 Try = 0, Placed = 0; Try < 400 && Placed < 14; ++Try)
	{
		const FVector2D Spot(Random.FRandRange(N(21).X - 800.0f, N(25).X + 900.0f), Random.FRandRange(N(24).Y - 1400.0f, N(23).Y + 600.0f));
		float Distance = 0.0f;
		const int32 PartOwner = NearestStage(Spot, Distance);
		if (Distance > 1500.0f || !IsClearOfPaths(Spot, 160.0f))
		{
			continue;
		}
		TArray<FVector> Crack;
		FVector2D P = Spot;
		float Angle = Random.FRandRange(0.0f, 2.0f * PI);
		for (int32 I = 0; I < 5; ++I)
		{
			Crack.Add(FVector(P.X, P.Y, 0.0f));
			Angle += Random.FRandRange(-0.6f, 0.6f);
			P += FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Random.FRandRange(60.0f, 120.0f);
		}
		AddStrip(Crack, Random.FRandRange(10.0f, 20.0f), 7.0f, 2.0f, FLinearColor(1.0f, 0.18f, 0.01f), PartOwner, true, 0.9f);
		++Placed;
	}
	// The volcano behind it all, smoking, its crater aglow.
	{
		const FVector2D C(N(23).X + 300.0f, N(23).Y + 2100.0f);
		AddSlab(Blob(C, FVector2D(950, 900), 20, 0.18f, 71.0f), 2.0f, 700.0f, 20.0f, MapScale(GetTheme().BoardTop, 0.9f), GetTheme().BoardSide, 23, true);
		AddShape(ConeMesh, FVector(C, 520), FVector(15.0f, 15.0f, 10.4f), FLinearColor(0.12f, 0.05f, 0.04f), 23);
		AddShape(CylinderMesh, FVector(C, 1025), FVector(2.4f, 2.4f, 0.12f), FLinearColor(1.0f, 0.25f, 0.02f), 23, FRotator::ZeroRotator, true, 2.5f);
		for (int32 I = 0; I < 4; ++I)
		{
			AddCloudPuff(FVector(C + FVector2D(I * 120.0f, I * 60.0f), 1150 + I * 220), 260.0f + I * 70.0f, 23, FLinearColor(0.22f, 0.18f, 0.18f));
		}
		// Its lava running down the slope.
		AddMesh(CubeMesh, FVector(C + FVector2D(-560, -380), 500), FRotator(0.0f, 34.0f, -45.0f), FVector(0.4f, 9.0f, 0.05f), Mid(GlowMaterial, FLinearColor(1.0f, 0.2f, 0.01f), 1.2f), 23);
		AddLight(FVector(C, 1200), FLinearColor(1.0f, 0.35f, 0.05f), 220.0f, 3200.0f, 23);
	}
	// 5-1 湯けむり温泉街: small houses round a steaming pool.
	{
		const FVector2D C = N(21);
		AddSlab(Blob(C + FVector2D(0, -700), FVector2D(260, 190), 20, 0.15f, 3.0f), 8.0f, 6.0f, 2.0f, FLinearColor(0.35f, 0.75f, 0.7f), FLinearColor(0.3f, 0.25f, 0.2f), 21,
			false, Mid(GlowMaterial, FLinearColor(0.35f, 0.62f, 0.58f), 0.6f));
		for (int32 I = 0; I < 6; ++I)
		{
			const FVector2D Spot = C + FVector2D(-560 + I * 220, -660 - (I % 2) * 300);
			if (!IsClearOfPaths(Spot, 150.0f) || FVector2D::Distance(Spot, C + FVector2D(0, -700)) < 270.0f)
			{
				continue;
			}
			AddBlock(FVector(Spot, 70), FVector(160, 140, 140), FLinearColor(0.25f, 0.12f, 0.08f), 21);
			AddMesh(ConeMesh, FVector(Spot, 175), FRotator(0.0f, 45.0f, 0.0f), FVector(2.4f, 2.4f, 0.8f), Mid(LitMaterial, FLinearColor(0.1f, 0.06f, 0.05f)), 21);
			AddMesh(CubeMesh, FVector(Spot - FVector2D(81, 0), 70), FRotator::ZeroRotator, FVector(0.02f, 0.5f, 0.35f), Mid(GlowMaterial, FLinearColor(1.0f, 0.6f, 0.3f), 2.0f), 21);
		}
		for (int32 I = 0; I < 4; ++I)
		{
			AddCloudPuff(FVector(C + FVector2D(-120 + I * 80, -680 - (I % 2) * 60), 120 + I * 50), 90.0f, 21, FLinearColor(0.8f, 0.78f, 0.8f));
		}
	}
	// 5-2 溶岩の鋳造所: blocks, chimneys, glowing vents, a conveyor.
	{
		const FVector2D C = N(22) + FVector2D(150, -760);
		AddBlock(FVector(C, 160), FVector(520, 380, 320), FLinearColor(0.12f, 0.1f, 0.1f), 22);
		for (int32 I = 0; I < 3; ++I)
		{
			AddShape(CylinderMesh, FVector(C + FVector2D(-150 + I * 150, -80), 450), FVector(0.6f, 0.6f, 3.2f), FLinearColor(0.15f, 0.12f, 0.12f), 22);
			AddCloudPuff(FVector(C + FVector2D(-150 + I * 150, -80), 640), 70.0f, 22, FLinearColor(0.25f, 0.2f, 0.2f));
			AddMesh(CubeMesh, FVector(C + FVector2D(-262, -120 + I * 110), 120), FRotator::ZeroRotator, FVector(0.02f, 0.7f, 0.5f),
				Mid(GlowMaterial, FLinearColor(1.0f, 0.35f, 0.02f), 6.0f), 22);
		}
		AddBlock(FVector(C + FVector2D(-480, 0), 25), FVector(420, 90, 20), FLinearColor(0.2f, 0.2f, 0.22f), 22);
	}
	// 5-3 炎の闘技場: a ring of walls, the cheering mugs' red banners round it.
	{
		const FVector2D C = N(23) + FVector2D(150, 850);
		AddSlab(Blob(C, FVector2D(380, 380), 32, 0.0f, 0.0f), 6.0f, 6.0f, 2.0f, FLinearColor(0.28f, 0.14f, 0.08f), FLinearColor(0.1f, 0.05f, 0.03f), 23);
		for (int32 I = 0; I < 16; ++I)
		{
			const float Angle = 2.0f * PI * I / 16;
			AddBlock(FVector(C + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 420.0f, 90), FVector(60, 160, 180),
				FLinearColor(0.22f, 0.08f, 0.06f), 23, FMath::RadiansToDegrees(Angle));
			if (I % 2 == 0 && IsClearOfPaths(C + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 500.0f, 240.0f))
			{
				AddFlagPole(C + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 500.0f, FLinearColor(0.9f, 0.1f, 0.1f), 23, 280.0f);
			}
		}
		AddLight(FVector(C, 300), FLinearColor(1.0f, 0.4f, 0.1f), 60.0f, 1000.0f, 23);
	}
	// 5-4 溶岩わたり (MINI GAME, the ice ball): a lava pool, a line of ice blocks across it.
	{
		const FVector2D C = N(24) + FVector2D(100, -680);
		AddSlab(Blob(C, FVector2D(460, 240), 24, 0.18f, 5.0f), 9.0f, 6.0f, 2.0f, FLinearColor::White, FLinearColor(0.4f, 0.1f, 0.0f), 24, false,
			Mid(GlowMaterial, FLinearColor(1.0f, 0.2f, 0.01f), 1.1f));
		for (int32 I = 0; I < 6; ++I)
		{
			AddBlock(FVector(C + FVector2D(-330 + I * 130, (I % 2) * 40 - 20), 16), FVector(90, 90, 24), FLinearColor(0.6f, 0.88f, 1.0f), 24, I * 12.0f);
		}
		AddLight(FVector(C, 200), FLinearColor(1.0f, 0.4f, 0.05f), 80.0f, 1000.0f, 24);
	}
	// 5-5 炎のデータセンター (BOSS セル): rows of server racks with blinking lights, a cooling tower, the flag.
	{
		const FVector2D C = N(25) + FVector2D(250, -700);
		for (int32 Row = 0; Row < 3; ++Row)
		{
			for (int32 I = 0; I < 4; ++I)
			{
				const FVector2D Spot = C + FVector2D(-240 + I * 160, -120 + Row * 120);
				AddBlock(FVector(Spot, 90), FVector(120, 70, 180), FLinearColor(0.06f, 0.06f, 0.08f), 25);
				AddMesh(CubeMesh, FVector(Spot + FVector2D(-61, 0), 90), FRotator::ZeroRotator, FVector(0.02f, 0.5f, 1.4f),
					Mid(GlowMaterial, (I + Row) % 3 ? FLinearColor(0.1f, 0.9f, 1.0f) : FLinearColor(1.0f, 0.2f, 0.1f), 3.0f), 25);
			}
		}
		AddShape(CylinderMesh, FVector(C + FVector2D(420, 0), 260), FVector(1.6f, 1.6f, 5.2f), FLinearColor(0.25f, 0.22f, 0.22f), 25);
		AddCloudPuff(FVector(C + FVector2D(420, 0), 560), 140.0f, 25, FLinearColor(0.6f, 0.55f, 0.55f));
		AddFlagPole(FindClearSpot(N(25) + FVector2D(-150, -420), 150.0f), RedGlow * 0.8f, 25, 420.0f);
	}
	// Rocks of the fire state.
	for (int32 Try = 0, Placed = 0; Try < 800 && Placed < 60; ++Try)
	{
		const FVector2D Spot(Random.FRandRange(BoardBounds.Min.X + 1200.0f, BoardBounds.Max.X - 1200.0f), Random.FRandRange(BoardBounds.Min.Y + 900.0f, BoardBounds.Max.Y - 900.0f));
		float Distance = 0.0f;
		const int32 PartOwner = NearestStage(Spot, Distance);
		if (Distance > 1650.0f || !IsClearOfPaths(Spot, 200.0f))
		{
			continue;
		}
		const float S = Random.FRandRange(0.6f, Distance > 1100.0f ? 2.6f : 1.6f);
		AddMesh(CubeMesh, FVector(Spot, 30.0f * S), FRotator(Random.FRandRange(0.0f, 30.0f), Random.FRandRange(0.0f, 90.0f), Random.FRandRange(0.0f, 30.0f)),
			FVector(S, S * 0.8f, S * 0.7f), Mid(LitMaterial, FLinearColor(0.1f, 0.05f, 0.04f)), PartOwner);
		++Placed;
	}
	// Ember lamps along the road.
	for (const FEdge& Edge : Edges)
	{
		const double Length = MapLength(Edge.Points);
		for (double D = 420.0; D < Length - 420.0; D += 600.0)
		{
			FVector Dir;
			const FVector P = MapAlong(Edge.Points, D, Dir);
			const FVector2D Spot = FVector2D(P) + FVector2D(-Dir.Y, Dir.X) * 190.0f;
			if (!IsClearOfPaths(Spot, 60.0f))
			{
				continue;
			}
			AddShape(CylinderMesh, FVector(Spot, 60), FVector(0.3f, 0.3f, 1.2f), FLinearColor(0.08f, 0.05f, 0.04f), 0);
			AddShape(SphereMesh, FVector(Spot, 130), FVector(0.3f), FLinearColor(1.0f, 0.45f, 0.1f), 0, FRotator::ZeroRotator, true, 6.0f);
		}
	}
}

// ---- World 6 合衆国 首都: the capital at night, blocks of lit towers on every side; the avenue, the subway, the Capitol,
// the ball confiscation factory, the White Ball House under searchlights.
void AChaosImpactWorldMap::BuildWorld6()
{
	FRandomStream Random(6321);
	const auto N = [this](const int32 Id) { return NodeAt(Id); };
	// The city: a grid of blocks of towers, lit windows, wherever the road and the landmarks leave room.
	const FLinearColor Towers[] = {{0.07f, 0.06f, 0.09f}, {0.1f, 0.08f, 0.1f}, {0.05f, 0.05f, 0.07f}};
	const FLinearColor Windows[] = {{1.0f, 0.25f, 0.3f}, {1.0f, 0.75f, 0.45f}, {0.55f, 0.6f, 1.0f}};
	const TArray<FVector2D> Landmarks = {N(28) + FVector2D(150, 750), N(29) + FVector2D(100, -750), N(30) + FVector2D(650, 0), N(27) + FVector2D(0, -650)};
	for (float X = BoardBounds.Min.X + 1300.0f; X < BoardBounds.Max.X - 1100.0f; X += 400.0f)
	{
		for (float Y = BoardBounds.Min.Y + 1000.0f; Y < BoardBounds.Max.Y - 1000.0f; Y += 400.0f)
		{
			const FVector2D Spot(X + Random.FRandRange(-30.0f, 30.0f), Y + Random.FRandRange(-30.0f, 30.0f));
			float Distance = 0.0f;
			const int32 PartOwner = NearestStage(Spot, Distance);
			if (Distance > 1700.0f || !IsClearOfPaths(Spot, 300.0f))
			{
				continue;
			}
			bool bNear = false;
			for (const FVector2D& Mark : Landmarks)
			{
				bNear |= FVector2D::Distance(Spot, Mark) < (Mark == Landmarks[2] ? 1150.0f : 650.0f);
			}
			if (bNear || Random.FRand() < 0.25f)
			{
				continue;
			}
			// Taller further from the road.
			const float H = Random.FRandRange(180.0f, 360.0f) + FMath::Max(0.0f, Distance - 700.0f) * 0.35f;
			const int32 K = Random.RandRange(0, 2);
			AddBuilding(Spot, FVector(Random.FRandRange(200.0f, 260.0f), Random.FRandRange(200.0f, 260.0f), H), Towers[K], Windows[(K + Random.RandRange(0, 2)) % 3], PartOwner);
		}
	}
	// 6-1 首都の大通り: red banners and lamps lining the avenue, ball statues.
	for (int32 I = 0; I < 6; ++I)
	{
		for (const float Side : {-1.0f, 1.0f})
		{
			const FVector2D Spot = N(26) + FVector2D(-1150 + I * 190, Side * 300);
			if (!IsClearOfPaths(Spot, 150.0f))
			{
				continue;
			}
			AddShape(CylinderMesh, FVector(Spot, 200), FVector(0.12f, 0.12f, 4.0f), FLinearColor(0.2f, 0.18f, 0.2f), 26);
			AddMesh(CubeMesh, FVector(Spot + FVector2D(0, Side * 50), 260), FRotator::ZeroRotator, FVector(0.04f, 0.8f, 2.2f), Mid(GlowMaterial, RedGlow, 1.6f), 26);
			AddShape(SphereMesh, FVector(Spot, 410), FVector(0.3f), FLinearColor(1.0f, 0.75f, 0.4f), 26, FRotator::ZeroRotator, true, 5.0f);
		}
	}
	AddLight(FVector(N(26), 500), RedGlow, 70.0f, 1800.0f, 26);
	// 6-2 地下鉄の追走: rails running into a tunnel mouth, a train on them.
	{
		const FVector2D C = N(27) + FVector2D(0, -650);
		for (const float Y : {-45.0f, 45.0f})
		{
			AddBlock(FVector(C + FVector2D(0, Y), 8), FVector(1300, 10, 10), FLinearColor(0.55f, 0.55f, 0.6f), 27);
		}
		for (int32 I = 0; I < 3; ++I)
		{
			AddBlock(FVector(C + FVector2D(-320 + I * 230, 0), 80), FVector(210, 120, 130), I == 0 ? RedGlow * 0.6f : FLinearColor(0.7f, 0.72f, 0.78f), 27);
			AddMesh(CubeMesh, FVector(C + FVector2D(-320 + I * 230, 61), 95), FRotator::ZeroRotator, FVector(1.7f, 0.02f, 0.3f),
				Mid(GlowMaterial, FLinearColor(1.0f, 0.9f, 0.7f), 1.8f), 27);
		}
		AddBlock(FVector(C + FVector2D(620, 0), 150), FVector(120, 360, 300), FLinearColor(0.12f, 0.11f, 0.13f), 27);
		AddBlock(FVector(C + FVector2D(560, 0), 110), FVector(20, 200, 220), FLinearColor(0.02f, 0.02f, 0.03f), 27);
		// The station's sign, a red M.
		AddShape(SphereMesh, FVector(C + FVector2D(-700, 200), 220), FVector(0.6f), RedGlow, 27, FRotator::ZeroRotator, true, 4.0f);
		AddShape(CylinderMesh, FVector(C + FVector2D(-700, 200), 100), FVector(0.1f, 0.1f, 2.0f), FLinearColor(0.2f, 0.2f, 0.22f), 27);
	}
	// 6-3 合衆国議事堂: the Capitol, a dome on columns.
	{
		const FVector2D C = N(28) + FVector2D(150, 750);
		const FLinearColor Stone(0.85f, 0.84f, 0.86f);
		AddBlock(FVector(C, 120), FVector(500, 1000, 240), Stone, 28);
		for (int32 I = 0; I < 6; ++I)
		{
			AddPillar(C + FVector2D(-290, -300 + I * 120), 240.0f, 22.0f, Stone, 28);
		}
		AddShape(CylinderMesh, FVector(C, 300), FVector(2.8f, 2.8f, 1.2f), MapScale(Stone, 0.95f), 28);
		AddShape(SphereMesh, FVector(C, 380), FVector(2.6f), Stone, 28);
		AddShape(CylinderMesh, FVector(C, 540), FVector(0.4f, 0.4f, 0.8f), Stone, 28);
		AddFlagPole(C + FVector2D(0, 560), RedGlow * 0.8f, 28, 520.0f);
		AddLight(FVector(C - FVector2D(500, 0), 250), FLinearColor(1.0f, 0.85f, 0.7f), 60.0f, 1200.0f, 28);
	}
	// 6-4 ボール没収工場 (MINI GAME, the hook): the factory, a mountain of confiscated balls, a great hook over it.
	{
		const FVector2D C = N(29) + FVector2D(100, -750);
		AddBlock(FVector(C + FVector2D(350, 0), 250), FVector(500, 500, 500), FLinearColor(0.14f, 0.13f, 0.15f), 29);
		for (int32 I = 0; I < 3; ++I)
		{
			AddShape(CylinderMesh, FVector(C + FVector2D(200 + I * 150, -150), 650), FVector(0.6f, 0.6f, 4.0f), FLinearColor(0.16f, 0.14f, 0.16f), 29);
			AddShape(SphereMesh, FVector(C + FVector2D(200 + I * 150, -150), 880), FVector(0.45f), RedGlow, 29, FRotator::ZeroRotator, true, 6.0f);
		}
		const FLinearColor BallColors[] = {{1.0f, 0.2f, 0.1f}, {0.1f, 0.5f, 1.0f}, {1.0f, 0.8f, 0.1f}, {0.2f, 0.85f, 0.4f}, {0.95f, 0.95f, 0.95f}};
		for (int32 I = 0; I < 40; ++I)
		{
			const float Angle = Random.FRandRange(0.0f, 2.0f * PI);
			const float Dist = Random.FRandRange(0.0f, 280.0f);
			const FVector2D Spot = C + FVector2D(-250, 0) + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Dist;
			AddShape(SphereMesh, FVector(Spot, 30 + (280.0f - Dist) * 0.7f), FVector(0.55f), BallColors[I % 5], 29);
		}
		AddShape(CylinderMesh, FVector(C + FVector2D(-250, 0), 560), FVector(0.06f, 0.06f, 2.4f), FLinearColor(0.35f, 0.35f, 0.38f), 29);
		AddMesh(CubeMesh, FVector(C + FVector2D(-250, 0), 420), FRotator(0.0f, 0.0f, 40.0f), FVector(0.12f, 0.9f, 0.12f), Mid(LitMaterial, FLinearColor(0.45f, 0.45f, 0.5f)), 29);
	}
	// 6-5 ホワイトボールハウス: the white house with a great ball for a dome, lit red from below, searchlights sweeping up.
	{
		const FVector2D C = N(30);
		const FLinearColor White(0.92f, 0.92f, 0.95f);
		AddSlab(Blob(C + FVector2D(600, 0), FVector2D(1050, 1100), 40, 0.0f, 0.0f), 6.0f, 30.0f, 6.0f, FLinearColor(0.2f, 0.35f, 0.18f), FLinearColor(0.1f, 0.15f, 0.08f), 30, true);
		AddBlock(FVector(C + FVector2D(850, 0), 220), FVector(700, 1600, 440), White, 30);
		AddBlock(FVector(C + FVector2D(850, 0), 455), FVector(760, 1660, 30), MapScale(White, 0.85f), 30);
		for (int32 I = 0; I < 8; ++I)
		{
			AddPillar(C + FVector2D(460, -630 + I * 180), 420.0f, 30.0f, White, 30);
		}
		AddShape(SphereMesh, FVector(C + FVector2D(850, 0), 780), FVector(6.2f), White, 30);
		AddShape(SphereMesh, FVector(C + FVector2D(550, 0), 780), FVector(0.2f, 3.0f, 3.0f), FLinearColor(0.85f, 0.1f, 0.12f), 30);
		AddFlagPole(C + FVector2D(850, 0), RedGlow * 0.8f, 30, 1280.0f);
		AddLight(FVector(C + FVector2D(100, -700), 120), RedGlow, 160.0f, 1800.0f, 30);
		AddLight(FVector(C + FVector2D(100, 700), 120), RedGlow, 160.0f, 1800.0f, 30);
		for (int32 I = 0; I < 4; ++I)
		{
			const FVector2D Foot = C + FVector2D(-150 + (I / 2) * 1500, (I % 2 ? 1.0f : -1.0f) * 1050);
			AddMesh(CylinderMesh, FVector(Foot, 1000), FRotator((I % 2 ? -1.0f : 1.0f) * 12.0f, 0.0f, (I / 2 ? 1.0f : -1.0f) * 10.0f), FVector(0.22f, 0.22f, 20.0f),
				Mid(GlowMaterial, FLinearColor(1.0f, 0.82f, 0.7f), 0.45f), 30);
			AddShape(CylinderMesh, FVector(Foot, 30), FVector(0.8f, 0.8f, 0.6f), FLinearColor(0.15f, 0.14f, 0.16f), 30);
		}
	}
	// Dark spires round the edge of the land.
	for (int32 I = 0; I < 22; ++I)
	{
		const float Angle = 2.0f * PI * I / 22;
		const FVector2D Spot = BoardBounds.GetCenter() + FVector2D(FMath::Cos(Angle) * (BoardBounds.GetExtent().X - 1100.0f),
			FMath::Sin(Angle) * (BoardBounds.GetExtent().Y - 900.0f));
		if (!IsClearOfPaths(Spot, 500.0f) || Spot.X < BoardBounds.GetCenter().X - BoardBounds.GetExtent().X * 0.6f)
		{
			continue;
		}
		const float H = Random.FRandRange(500.0f, 1100.0f);
		AddShape(ConeMesh, FVector(Spot, H * 0.5f), FVector(H / 400.0f, H / 400.0f, H / 100.0f), FLinearColor(0.05f, 0.03f, 0.07f), 0);
		AddShape(SphereMesh, FVector(Spot, H), FVector(0.25f), RedGlow, 0, FRotator::ZeroRotator, true, 6.0f);
	}
}

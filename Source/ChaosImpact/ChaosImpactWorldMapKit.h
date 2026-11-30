#pragma once

// The world map's drawing kit (shared by ChaosImpactWorldMap.cpp and ChaosImpactWorldMapWorlds.cpp): polygons, procedural
// strips and plates with flat normals and vertex colours.
#include "CoreMinimal.h"

namespace ChaosImpactMapKit
{
	/** Flip if the board's faces turn out inside out (one-sided materials then show the faces from below only). */
	constexpr bool bMapFlipWinding = false;

	inline float MapSmooth(float X)
	{
		X = FMath::Clamp(X, 0.0f, 1.0f);
		return X * X * (3.0f - 2.0f * X);
	}

	inline FLinearColor MapScale(const FLinearColor& C, const float S)
	{
		return FLinearColor(FMath::Min(C.R * S, 1.0f), FMath::Min(C.G * S, 1.0f), FMath::Min(C.B * S, 1.0f), C.A);
	}

	inline double MapCross(const FVector2D& A, const FVector2D& B) { return A.X * B.Y - A.Y * B.X; }

	inline double MapArea(const TArray<FVector2D>& P)
	{
		double Sum = 0.0;
		for (int32 I = 0; I < P.Num(); ++I)
		{
			Sum += MapCross(P[I], P[(I + 1) % P.Num()]);
		}
		return Sum * 0.5;
	}

	/** Distance in the plane from P to segment AB, and the closest point. */
	inline double MapSegDist(const FVector2D& P, const FVector2D& A, const FVector2D& B, FVector2D& Closest)
	{
		const FVector2D AB = B - A;
		const double Len = AB.SizeSquared();
		const double T = Len > 1e-6 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / Len, 0.0, 1.0) : 0.0;
		Closest = A + AB * T;
		return FVector2D::Distance(P, Closest);
	}

	inline bool MapInTri(const FVector2D& P, const FVector2D& A, const FVector2D& B, const FVector2D& C)
	{
		const double D1 = MapCross(B - A, P - A);
		const double D2 = MapCross(C - B, P - B);
		const double D3 = MapCross(A - C, P - C);
		return D1 >= 0.0 && D2 >= 0.0 && D3 >= 0.0;
	}

	/** Ear clipping of a counter-clockwise polygon. */
	inline void MapTriangulate(const TArray<FVector2D>& Poly, TArray<int32>& Out)
	{
		TArray<int32> Left;
		for (int32 I = 0; I < Poly.Num(); ++I)
		{
			Left.Add(I);
		}
		int32 Guard = 0;
		while (Left.Num() > 3 && Guard++ < 20000)
		{
			bool bCut = false;
			const int32 Count = Left.Num();
			for (int32 I = 0; I < Count; ++I)
			{
				const int32 A = Left[(I + Count - 1) % Count];
				const int32 B = Left[I];
				const int32 C = Left[(I + 1) % Count];
				if (MapCross(Poly[B] - Poly[A], Poly[C] - Poly[B]) <= 1e-6)
				{
					continue;
				}
				bool bInside = false;
				for (const int32 J : Left)
				{
					if (J != A && J != B && J != C && MapInTri(Poly[J], Poly[A], Poly[B], Poly[C]))
					{
						bInside = true;
						break;
					}
				}
				if (bInside)
				{
					continue;
				}
				Out.Append({A, B, C});
				Left.RemoveAt(I);
				bCut = true;
				break;
			}
			if (!bCut)
			{
				break;
			}
		}
		for (int32 I = 1; I + 1 < Left.Num(); ++I)
		{
			Out.Append({Left[0], Left[I], Left[I + 1]});
		}
	}

	/** The polygon moved inward by Amount (counter-clockwise polygons). */
	inline TArray<FVector2D> MapInset(const TArray<FVector2D>& Poly, const float Amount)
	{
		TArray<FVector2D> Out;
		const int32 Count = Poly.Num();
		for (int32 I = 0; I < Count; ++I)
		{
			const FVector2D Prev = Poly[(I + Count - 1) % Count];
			const FVector2D Here = Poly[I];
			const FVector2D Next = Poly[(I + 1) % Count];
			const FVector2D D1 = (Here - Prev).GetSafeNormal();
			const FVector2D D2 = (Next - Here).GetSafeNormal();
			// Outward normals of a counter-clockwise polygon point right of each edge.
			const FVector2D N1(D1.Y, -D1.X);
			const FVector2D N2(D2.Y, -D2.X);
			const FVector2D Mid = (N1 + N2).GetSafeNormal();
			const double Cos = FMath::Max(FVector2D::DotProduct(Mid, N1), 0.4);
			Out.Add(Here - Mid * (Amount / Cos));
		}
		return Out;
	}

	/** Triangles with flat normals and vertex colours for a procedural mesh. */
	struct FMapMesh
	{
		TArray<FVector> V;
		TArray<int32> T;
		TArray<FVector> N;
		TArray<FVector2D> UV;
		TArray<FLinearColor> C;

		void Tri(const FVector& A, FVector B, FVector Cc, const FVector& Normal, const FLinearColor& Ca, FLinearColor Cb, FLinearColor Ccol)
		{
			// The engine draws a face whose corners (A, B, C) give a cross product pointing away from the viewer.
			bool bFront = FVector::DotProduct(FVector::CrossProduct(B - A, Cc - A), Normal) < 0.0;
			if (bMapFlipWinding)
			{
				bFront = !bFront;
			}
			if (!bFront)
			{
				Swap(B, Cc);
				Swap(Cb, Ccol);
			}
			const int32 Base = V.Num();
			const FVector Points[] = {A, B, Cc};
			const FLinearColor Colors[] = {Ca, Cb, Ccol};
			for (int32 K = 0; K < 3; ++K)
			{
				V.Add(Points[K]);
				N.Add(Normal);
				UV.Add(FVector2D(Points[K].X / 200.0, Points[K].Y / 200.0));
				C.Add(Colors[K]);
			}
			T.Append({Base, Base + 1, Base + 2});
		}
		void Tri(const FVector& A, const FVector& B, const FVector& Cc, const FVector& Normal, const FLinearColor& Col)
		{
			Tri(A, B, Cc, Normal, Col, Col, Col);
		}
		void Quad(const FVector& A, const FVector& B, const FVector& Cc, const FVector& D, const FVector& Normal,
			const FLinearColor& Ca, const FLinearColor& Cb, const FLinearColor& Ccol, const FLinearColor& Cd)
		{
			Tri(A, B, Cc, Normal, Ca, Cb, Ccol);
			Tri(A, Cc, D, Normal, Ca, Ccol, Cd);
		}
		void Quad(const FVector& A, const FVector& B, const FVector& Cc, const FVector& D, const FVector& Normal, const FLinearColor& Col)
		{
			Quad(A, B, Cc, D, Normal, Col, Col, Col, Col);
		}
	};

	/** A point a distance along a polyline, and its direction there. */
	inline FVector MapAlong(const TArray<FVector>& Points, double Distance, FVector& OutDirection)
	{
		for (int32 I = 0; I + 1 < Points.Num(); ++I)
		{
			const double Len = FVector::Dist2D(Points[I], Points[I + 1]);
			OutDirection = (Points[I + 1] - Points[I]).GetSafeNormal2D();
			if (Distance <= Len || I + 2 == Points.Num())
			{
				return Points[I] + OutDirection * FMath::Min(Distance, Len);
			}
			Distance -= Len;
		}
		OutDirection = FVector::ForwardVector;
		return Points.Num() ? Points.Last() : FVector::ZeroVector;
	}

	inline double MapLength(const TArray<FVector>& Points)
	{
		double Sum = 0.0;
		for (int32 I = 0; I + 1 < Points.Num(); ++I)
		{
			Sum += FVector::Dist2D(Points[I], Points[I + 1]);
		}
		return Sum;
	}

	/** A strip along a polyline (flat top, short sides), from Start to End along it. */
	inline void MapStrip(FMapMesh& M, const TArray<FVector>& Points, const double Start, const double End, const float Width,
		const float Top, const float Thick, const FLinearColor& Color)
	{
		const int32 Steps = FMath::Max(1, FMath::CeilToInt((End - Start) / 60.0));
		const FLinearColor SideColor = MapScale(Color, 0.6f);
		FVector PrevL, PrevR;
		for (int32 S = 0; S <= Steps; ++S)
		{
			FVector Dir;
			const FVector P = MapAlong(Points, FMath::Lerp(Start, End, static_cast<double>(S) / Steps), Dir);
			const FVector Side(-Dir.Y, Dir.X, 0.0);
			const FVector L = FVector(P.X, P.Y, Top) - Side * Width * 0.5f;
			const FVector R = FVector(P.X, P.Y, Top) + Side * Width * 0.5f;
			if (S > 0)
			{
				M.Quad(PrevL, PrevR, R, L, FVector::UpVector, Color);
				M.Quad(PrevL, L, L - FVector(0, 0, Thick), PrevL - FVector(0, 0, Thick), -Side, SideColor);
				M.Quad(PrevR, PrevR - FVector(0, 0, Thick), R - FVector(0, 0, Thick), R, Side, SideColor);
			}
			PrevL = L;
			PrevR = R;
		}
	}

	struct FMapLayoutNode { int32 Id; float X; float Y; };
	struct FMapLayoutEdge { int32 From; int32 To; float Bend; };

	constexpr float PedestalTop = 38.0f;
	constexpr float PathTop = 10.0f;
}

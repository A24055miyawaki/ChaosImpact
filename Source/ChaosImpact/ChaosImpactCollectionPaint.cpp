#include "ChaosImpactCollectionPaint.h"

#include "ChaosImpactChargeWidget.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactFusion.h"
#include "ChaosImpactRecords.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Misc/Paths.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"

using namespace ChaosImpactPaint;

namespace
{
	const FLinearColor StarNavy(0.03f, 0.03f, 0.1f, 1.0f);

	FVector2D StarPoint(const FVector2D& Center, const float Radius, const int32 Index)
	{
		// Ten points round the middle: even ones the tips (the first straight up), odd ones the hollows between.
		const float Angle = FMath::DegreesToRadians(-90.0f + 36.0f * Index);
		const float Reach = Index % 2 == 0 ? Radius : Radius * 0.47f;
		return Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Reach;
	}

	/** A star as ten triangles round its middle, a colour for the middle and one per point (from Shade). */
	void StarFan(const FPainter& P, const FVector2D& Center, const float Radius, const FLinearColor& Middle,
		const TFunctionRef<FLinearColor(int32 Facet, bool bTip)> Shade)
	{
		TArray<FVector2D> Points;
		TArray<FLinearColor> Colors;
		TArray<SlateIndex> Indexes;
		for (int32 Facet = 0; Facet < 10; ++Facet)
		{
			// Each facet its own three corners, so its colours are its own (a cut gem's faces).
			const SlateIndex Base = static_cast<SlateIndex>(Points.Num());
			const int32 A = Facet;
			const int32 B = (Facet + 1) % 10;
			Points.Add(Center);
			Colors.Add(Middle);
			Points.Add(StarPoint(Center, Radius, A));
			Colors.Add(Shade(Facet, A % 2 == 0));
			Points.Add(StarPoint(Center, Radius, B));
			Colors.Add(Shade(Facet, B % 2 == 0));
			Indexes.Append({Base, static_cast<SlateIndex>(Base + 1), static_cast<SlateIndex>(Base + 2)});
		}
		HudTriangles(P, Points, Colors, Indexes);
	}

	/** How much a facet faces the light (from the upper left), 0..1. */
	float FacetLight(const int32 Facet)
	{
		const float Mid = FMath::DegreesToRadians(-90.0f + 36.0f * Facet + 18.0f);
		const float Light = FMath::DegreesToRadians(-135.0f);
		return 0.5f + 0.5f * FMath::Cos(Mid - Light);
	}

	/** A four-pointed glint (two thin diamonds across each other). */
	void Glint(const FPainter& P, const FVector2D& At, const float Size, const float Alpha)
	{
		if (Alpha <= 0.01f || Size <= 0.1f)
		{
			return;
		}
		const FLinearColor White(1.0f, 1.0f, 1.0f, Alpha);
		const float Thin = Size * 0.16f;
		HudPoly(P, {At + FVector2D(0.0, -Size), At + FVector2D(Thin, 0.0), At + FVector2D(0.0, Size), At + FVector2D(-Thin, 0.0)}, SolidFill(White), 1);
		HudPoly(P, {At + FVector2D(-Size, 0.0), At + FVector2D(0.0, -Thin), At + FVector2D(Size, 0.0), At + FVector2D(0.0, Thin)}, SolidFill(White), 1);
		P.Disc(At, Size * 0.22f, White);
	}

	/** A cheap repeatable 0..1 from a number. */
	float Hash01(const float Seed)
	{
		return FMath::Frac(FMath::Sin(Seed * 12.9898f) * 43758.5453f);
	}

	struct FPictureCache
	{
		TStrongObjectPtr<UTexture2D> Texture;
		FSlateBrush Brush;
		bool bTried = false;
	};
	TMap<int32, FPictureCache>& Pictures()
	{
		static TMap<int32, FPictureCache> Cache;
		return Cache;
	}
}

namespace ChaosImpactCollectionPaint
{
	void PaintStar(const FPainter& P, const FVector2D& Center, const float Radius, const int32 Kind, const float Time, const float Phase)
	{
		if (Radius <= 0.5f)
		{
			return;
		}
		// The dark edge all round, and a little shadow under it.
		StarFan(FPainter{P.Geometry, P.Elements, P.Layer, P.Alpha * 0.45f}, Center + FVector2D(Radius * 0.06f, Radius * 0.09f), Radius * 1.2f,
			FLinearColor::Black, [](int32, bool) { return FLinearColor::Black; });
		StarFan(FPainter{P.Geometry, P.Elements, P.Layer + 1, P.Alpha}, Center, Radius * 1.17f, StarNavy, [](int32, bool) { return StarNavy; });
		const FPainter Face{P.Geometry, P.Elements, P.Layer + 2, P.Alpha};
		if (Kind <= 0)
		{
			// Not reached yet: a dim hollow star.
			StarFan(Face, Center, Radius, FLinearColor(0.12f, 0.14f, 0.24f, 0.9f),
				[](const int32 Facet, bool) { return FMath::Lerp(FLinearColor(0.07f, 0.08f, 0.15f, 0.9f), FLinearColor(0.2f, 0.23f, 0.36f, 0.9f), FacetLight(Facet)); });
			return;
		}
		if (Kind == 1 || Kind == 2)
		{
			// Silver or gold: each face lit by how it faces the light, the halves of each point one lighter, one darker.
			const bool bGold = Kind == 2;
			const FLinearColor Dark = bGold ? FLinearColor(0.72f, 0.38f, 0.04f) : FLinearColor(0.42f, 0.48f, 0.62f);
			const FLinearColor Light = bGold ? FLinearColor(1.0f, 0.93f, 0.45f) : FLinearColor(0.97f, 0.98f, 1.0f);
			const FLinearColor Middle = bGold ? FLinearColor(1.0f, 0.98f, 0.78f) : FLinearColor(1.0f, 1.0f, 1.0f);
			StarFan(Face, Center, Radius, Middle, [&](const int32 Facet, const bool bTip)
			{
				const float Lit = FMath::Clamp(FacetLight(Facet) * 0.8f + (Facet % 2 == 0 ? 0.18f : -0.05f), 0.0f, 1.0f);
				return FMath::Lerp(Dark, Light, bTip ? Lit * 0.85f : Lit);
			});
			// A glint sliding across now and then.
			const float Sweep = FMath::Frac(Time * 0.35f + Phase * 0.13f);
			if (Sweep < 0.18f)
			{
				Glint(HudAbove(Face, 1), Center + FVector2D(-Radius * 0.35f, -Radius * 0.3f), Radius * 0.45f * FMath::Sin(Sweep / 0.18f * PI), 0.9f);
			}
			return;
		}
		// 虹 (Lv10): pearly white in the middle, every face a colour of the rainbow, the colours flowing round.
		// (A thin white rim inside the dark edge, like a cut gem's.)
		StarFan(Face, Center, Radius * 1.06f, FLinearColor(1.0f, 1.0f, 1.0f), [](int32, bool) { return FLinearColor(0.96f, 0.97f, 1.0f); });
		StarFan(HudAbove(Face, 1), Center, Radius * 0.97f, FLinearColor(1.0f, 1.0f, 1.0f), [&](const int32 Facet, const bool bTip)
		{
			const float Hue = FMath::Frac(Phase * 0.17f + Facet * 0.1f + Time * 0.22f + (bTip ? 0.0f : 0.06f));
			const FLinearColor Colour = FLinearColor::MakeFromHSV8(static_cast<uint8>(Hue * 255.0f), bTip ? 215 : 185, 255);
			const float Lit = FacetLight(Facet);
			return FMath::Lerp(Colour, FLinearColor(1.0f, 1.0f, 1.0f), (bTip ? 0.0f : 0.12f) + Lit * 0.12f);
		});
		Glint(HudAbove(Face, 2), Center + FVector2D(-Radius * 0.3f, -Radius * 0.28f), Radius * (0.32f + 0.12f * FMath::Sin(Time * 5.0f + Phase)), 0.95f);
	}

	void PaintMasteryStars(const FPainter& P, const FVector2D& Left, const float Size, const int32 Level, const float Time)
	{
		const int32 Lv = FMath::Clamp(Level, 1, ChaosImpactRecords::MaxLevel);
		const float Radius = Size * 0.46f;
		const bool bTop = Lv >= ChaosImpactRecords::MaxLevel;
		if (bTop)
		{
			// Lv10: a warm light behind the row.
			for (int32 Ring = 0; Ring < 4; ++Ring)
			{
				const float Breath = 1.0f + 0.06f * FMath::Sin(Time * 2.2f + Ring);
				const FVector2D Mid = Left + FVector2D(Size * 2.0f, 0.0f);
				for (int32 Star = 0; Star < 5; ++Star)
				{
					P.Disc(Left + FVector2D(Size * Star, 0.0f), Size * (0.95f - Ring * 0.17f) * Breath, FLinearColor(1.0f, 0.9f, 0.7f, 0.1f));
				}
				P.Disc(Mid, Size * (1.3f - Ring * 0.2f) * Breath, FLinearColor(1.0f, 0.85f, 0.6f, 0.07f));
			}
		}
		const FPainter Stars{P.Geometry, P.Elements, P.Layer + 1, P.Alpha};
		for (int32 Index = 0; Index < 5; ++Index)
		{
			const FVector2D Center = Left + FVector2D(Size * Index, 0.0f);
			const FPainter One{Stars.Geometry, Stars.Elements, Stars.Layer + Index * 4, Stars.Alpha};
			if (bTop)
			{
				PaintStar(One, Center, Radius * 1.04f, 3, Time, static_cast<float>(Index));
				continue;
			}
			const bool bSilver = Lv > Index;
			const bool bGold = Lv - 5 > Index;
			// Gold is laid over the silver (a little bigger), so the silver row turns gold one star at a time.
			PaintStar(One, Center, bGold ? Radius * 1.06f : Radius, bGold ? 2 : bSilver ? 1 : 0, Time, static_cast<float>(Index));
		}
		if (bTop)
		{
			// Glitter round them, each sparkle coming and going on its own.
			const FPainter Sparks{P.Geometry, P.Elements, Stars.Layer + 24, P.Alpha};
			for (int32 Spark = 0; Spark < 12; ++Spark)
			{
				const float Period = 1.1f + Hash01(Spark * 3.1f) * 0.9f;
				const float Cycle = FMath::Frac((Time + Hash01(Spark * 7.7f) * 5.0f) / Period);
				const float Seed = FMath::FloorToFloat((Time + Hash01(Spark * 7.7f) * 5.0f) / Period) + Spark * 13.0f;
				const FVector2D At = Left + FVector2D(Size * (Hash01(Seed) * 4.6f - 0.3f), Size * (Hash01(Seed * 1.7f) - 0.5f) * 1.2f);
				Glint(Sparks, At, Size * (0.1f + 0.14f * Hash01(Seed * 2.3f)) * FMath::Sin(Cycle * PI), 0.95f);
			}
		}
	}

	FIcon FIcon::Unpack(const uint16 Value)
	{
		FIcon Icon;
		Icon.Kind = (Value >> 12) == 1 ? EIconKind::Ball : (Value >> 12) == 2 ? EIconKind::Fusion : EIconKind::Character;
		Icon.Index = (Value >> 4) & 0xFF;
		Icon.Frame = Value & 0xF;
		return Icon;
	}

	void PaintFusionBall(const FPainter& P, const FVector2D& Center, const float Radius, const int32 Fusion, const float Time)
	{
		EChaosImpactBallType A, B;
		ChaosImpactFusion::GetFusionPair(Fusion, A, B);
		const EChaosImpactBallType Primary = ChaosImpactFusion::PickPrimary(A, B);
		const EChaosImpactBallType Secondary = ChaosImpactFusion::PickSecondary(A, B);
		// A ring of both colours round them, turning.
		const FLinearColor ColourA = ChaosImpactBallTypes::GetColor(Primary);
		const FLinearColor ColourB = ChaosImpactBallTypes::GetColor(Secondary);
		constexpr int32 Bits = 16;
		for (int32 Bit = 0; Bit < Bits; ++Bit)
		{
			const float Angle = Time * 1.2f + UE_TWO_PI * Bit / Bits;
			P.Disc(Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius * 1.02f, Radius * 0.07f,
				WithAlpha(Bit % 2 == 0 ? ColourA : ColourB, 0.8f));
		}
		if (Primary == Secondary)
		{
			// 強化ボール: the one kind, big, with 超 on it.
			UChaosImpactChargeWidget::PaintBallIcon(HudAbove(P, 1), Center, Radius * 0.86f, true, Primary, 1.0f, Time);
			const FPainter Tag = HudAbove(P, 6);
			Tag.Disc(Center + FVector2D(Radius * 0.62f, Radius * 0.62f), Radius * 0.36f, Fire);
			Tag.Text(TEXT("超"), static_cast<float>(Center.X + Radius * 0.62f), static_cast<float>(Center.Y + Radius * 0.62f - Radius * 0.3f), Radius * 0.42f,
				Paper, ETextAlign::Center, TEXT("Black"));
			return;
		}
		// The one that flies, big up and left; the one riding along, smaller over its lower right.
		UChaosImpactChargeWidget::PaintBallIcon(HudAbove(P, 1), Center - FVector2D(Radius * 0.2f, Radius * 0.2f), Radius * 0.7f, true, Primary, 1.0f, Time);
		UChaosImpactChargeWidget::PaintBallIcon(HudAbove(P, 4), Center + FVector2D(Radius * 0.45f, Radius * 0.45f), Radius * 0.46f, true, Secondary, 1.0f, Time);
	}

	const TCHAR* GetFrameName(const int32 Frame)
	{
		switch (Frame)
		{
		case 1: return TEXT("ブロンズ");
		case 2: return TEXT("シルバー");
		case 3: return TEXT("ゴールド");
		case 4: return TEXT("カオス");
		default: return TEXT("なし");
		}
	}

	int32 GetUnlockedFrame(const FIcon& Icon)
	{
		if (Icon.Kind == EIconKind::Character)
		{
			return ChaosImpactRecords::GetBadge(ChaosImpactRecords::GetCharacterLevel(Icon.Index));
		}
		if (Icon.Kind == EIconKind::Fusion)
		{
			const FChaosImpactFusionRecord* Fusion = ChaosImpactRecords::Get().FindFusion(Icon.Index);
			const int32 Times = Fusion ? Fusion->Thrown : 0;
			return Times >= FusionFrameThrows[3] ? 3 : Times >= FusionFrameThrows[2] ? 2 : Times >= FusionFrameThrows[1] ? 1 : 0;
		}
		const FChaosImpactBallRecord* Ball = ChaosImpactRecords::Get().FindBall(static_cast<EChaosImpactBallType>(Icon.Index));
		const int32 Thrown = Ball ? Ball->Thrown : 0;
		return Thrown >= 500 ? 3 : Thrown >= 100 ? 2 : Thrown >= 10 ? 1 : 0;
	}

	const FSlateBrush* GetPicture(const FString& ContentPath)
	{
		static TMap<FString, FPictureCache> Cache;
		FPictureCache& Entry = Cache.FindOrAdd(ContentPath);
		if (!Entry.bTried)
		{
			Entry.bTried = true;
			const FString File = FPaths::Combine(FPaths::ProjectContentDir(), ContentPath);
			if (UTexture2D* Loaded = FPaths::FileExists(File) ? FImageUtils::ImportFileAsTexture2D(File) : nullptr)
			{
				Entry.Texture.Reset(Loaded);
				Entry.Brush.SetResourceObject(Loaded);
				Entry.Brush.ImageSize = FVector2D(Loaded->GetSizeX(), Loaded->GetSizeY());
				Entry.Brush.DrawAs = ESlateBrushDrawType::Image;
			}
		}
		return Entry.Texture.IsValid() ? &Entry.Brush : nullptr;
	}

	const FSlateBrush* GetCharacterPicture(const int32 Character)
	{
		FPictureCache& Entry = Pictures().FindOrAdd(Character);
		if (!Entry.bTried)
		{
			Entry.bTried = true;
			const FString File = FPaths::Combine(FPaths::ProjectContentDir(), FString::Printf(TEXT("ChaosImpact/Icons/Char_%d.png"), Character));
			if (UTexture2D* Loaded = FPaths::FileExists(File) ? FImageUtils::ImportFileAsTexture2D(File) : nullptr)
			{
				Entry.Texture.Reset(Loaded);
				Entry.Brush.SetResourceObject(Loaded);
				Entry.Brush.ImageSize = FVector2D(Loaded->GetSizeX(), Loaded->GetSizeY());
				Entry.Brush.DrawAs = ESlateBrushDrawType::Image;
			}
		}
		return Entry.Texture.IsValid() ? &Entry.Brush : nullptr;
	}

	void PaintIcon(const FPainter& P, const FBox2D& Box, const FIcon& Icon, const float Time, const bool bLocked)
	{
		const FVector2D Min = Box.Min;
		const FVector2D Size = Box.GetSize();
		const float S = static_cast<float>(FMath::Min(Size.X, Size.Y));
		const float Edge = FMath::Max(2.0f, S * (Icon.Frame > 0 ? 0.09f : 0.035f));
		// The square behind (a deep night), the picture, then the frame over its edge.
		HudPoly(P, {Min, Min + FVector2D(S, 0.0), Min + FVector2D(S, S), Min + FVector2D(0.0, S)},
			MakeFill(FLinearColor(0.16f, 0.12f, 0.3f), FLinearColor(0.04f, 0.04f, 0.12f)), 4);
		const FPainter Picture{P.Geometry, P.Elements, P.Layer + 1, P.Alpha * (bLocked ? 0.35f : 1.0f)};
		if (Icon.Kind == EIconKind::Character)
		{
			if (const FSlateBrush* Brush = GetCharacterPicture(Icon.Index))
			{
				FSlateDrawElement::MakeBox(Picture.Elements, Picture.Layer,
					Picture.Geometry.ToPaintGeometry(FVector2f(S - Edge * 2.0f, S - Edge * 2.0f), FSlateLayoutTransform(FVector2f(static_cast<float>(Min.X) + Edge, static_cast<float>(Min.Y) + Edge))),
					Brush, ESlateDrawEffect::None, WithAlpha(bLocked ? FLinearColor(0.1f, 0.1f, 0.14f) : FLinearColor::White, Picture.Alpha));
			}
			else
			{
				// No picture yet: the name's first letter.
				const FString Letter = FString(ChaosImpactRoster::Get(Icon.Index).Name).Left(1);
				Picture.Text(Letter, Min.X + S * 0.5f, Min.Y + S * 0.18f, S * 0.45f, Paper, ETextAlign::Center, TEXT("Black"));
			}
		}
		else if (Icon.Kind == EIconKind::Fusion)
		{
			PaintFusionBall(Picture, Min + FVector2D(S * 0.5f, S * 0.5f), S * 0.36f, Icon.Index, Time);
		}
		else
		{
			UChaosImpactChargeWidget::PaintBallIcon(Picture, Min + FVector2D(S * 0.5f, S * 0.5f), S * 0.33f, true,
				static_cast<EChaosImpactBallType>(Icon.Index), 1.0f, Time);
		}
		if (bLocked)
		{
			HudAbove(Picture, 4).Text(TEXT("？"), Min.X + S * 0.5f, Min.Y + S * 0.2f, S * 0.42f, WithAlpha(Paper, 0.8f), ETextAlign::Center, TEXT("Black"));
		}
		// The frame: four bars (metal by its tier, the rainbow flowing round for カオス), a fine dark line inside it.
		const FPainter Frame{P.Geometry, P.Elements, P.Layer + 8, P.Alpha};
		const FHudFill Metal = Icon.Frame == 1 ? BronzeFill : Icon.Frame == 2 ? SilverFill
			: Icon.Frame == 3 ? FHudFill{FLinearColor(1.0f, 0.96f, 0.6f), FLinearColor(1.0f, 0.74f, 0.16f), FLinearColor(0.62f, 0.34f, 0.04f)}
			: SolidFill(FLinearColor(0.2f, 0.24f, 0.4f));
		const auto Bar = [&](const TArray<FVector2D>& Poly, const int32 Side)
		{
			if (Icon.Frame >= 4)
			{
				const float Hue = FMath::Frac(Time * 0.25f + Side * 0.25f);
				const FLinearColor A = FLinearColor::MakeFromHSV8(static_cast<uint8>(Hue * 255.0f), 160, 255);
				const FLinearColor B = FLinearColor::MakeFromHSV8(static_cast<uint8>(FMath::Frac(Hue + 0.2f) * 255.0f), 200, 230);
				HudPoly(Frame, Poly, MakeFill(A, B), 3);
			}
			else
			{
				HudPoly(Frame, Poly, Metal, 3);
			}
		};
		const FVector2D TL = Min, TR = Min + FVector2D(S, 0.0), BR = Min + FVector2D(S, S), BL = Min + FVector2D(0.0, S);
		const FVector2D In(Edge, Edge);
		Bar({TL, TR, TR + FVector2D(-Edge, Edge), TL + In}, 0);
		Bar({TR, BR, BR - In, TR + FVector2D(-Edge, Edge)}, 1);
		Bar({BR, BL, BL + FVector2D(Edge, -Edge), BR - In}, 2);
		Bar({BL, TL, TL + In, BL + FVector2D(Edge, -Edge)}, 3);
		HudStroke(HudAbove(Frame, 1), {TL + In, TR + FVector2D(-Edge, Edge), BR - In, BL + FVector2D(Edge, -Edge), TL + In},
			FLinearColor(0.0f, 0.0f, 0.05f, 0.7f), 1.5f);
		HudStroke(HudAbove(Frame, 1), {TL, TR, BR, BL, TL}, StarNavy, 2.0f);
		// A bright line along the top of the bars (light on the metal's edge).
		if (Icon.Frame > 0)
		{
			HudStroke(HudAbove(Frame, 1), {TL + FVector2D(Edge * 0.4f, Edge * 0.35f), TR + FVector2D(-Edge * 0.4f, Edge * 0.35f)},
				FLinearColor(1.0f, 1.0f, 1.0f, 0.45f), FMath::Max(1.0f, Edge * 0.18f));
		}
		// 銀 and up: a gem on each corner (a little diamond of the frame's metal).
		if (Icon.Frame >= 2)
		{
			const FVector2D Corners[4] = {TL + In * 0.5f, TR + FVector2D(-Edge, Edge) * 0.5f, BR - In * 0.5f, BL + FVector2D(Edge, -Edge) * 0.5f};
			const float Gem = Edge * 0.95f;
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const FVector2D C = Corners[Corner];
				const TArray<FVector2D> Diamond{C + FVector2D(0.0, -Gem), C + FVector2D(Gem, 0.0), C + FVector2D(0.0, Gem), C + FVector2D(-Gem, 0.0)};
				if (Icon.Frame >= 4)
				{
					const float Hue = FMath::Frac(Time * 0.3f + Corner * 0.25f);
					HudShard(HudAbove(Frame, 2), Diamond, MakeFill(FLinearColor::White, FLinearColor::MakeFromHSV8(static_cast<uint8>(Hue * 255.0f), 200, 255)), 1.5f,
						FVector2D::ZeroVector, StarNavy);
				}
				else
				{
					HudShard(HudAbove(Frame, 2), Diamond, Icon.Frame == 3 ? FHudFill{FLinearColor(1.0f, 1.0f, 0.85f), FLinearColor(1.0f, 0.8f, 0.25f), FLinearColor(0.7f, 0.4f, 0.05f)}
						: SilverFill, 1.5f, FVector2D::ZeroVector, StarNavy);
				}
			}
		}
		// Rare frames move (the user, 2026-11-25): 金, a gleam running round the frame; カオス, the rainbow flowing round, a
		// soft light behind, two gleams and glitter on the frame.
		const auto AlongFrame = [&](float T)
		{
			T = FMath::Frac(T) * 4.0f;
			const int32 Side = FMath::Min(3, FMath::FloorToInt(T));
			const float F = T - Side;
			const FVector2D A[4] = {TL + In * 0.5f, TR + FVector2D(-Edge, Edge) * 0.5f, BR - In * 0.5f, BL + FVector2D(Edge, -Edge) * 0.5f};
			return FMath::Lerp(A[Side], A[(Side + 1) % 4], F);
		};
		if (Icon.Frame >= 3)
		{
			const int32 Gleams = Icon.Frame >= 4 ? 2 : 1;
			for (int32 Gleam = 0; Gleam < Gleams; ++Gleam)
			{
				const float T = Time * 0.32f + Gleam * 0.5f;
				for (int32 Trail = 0; Trail < 6; ++Trail)
				{
					const FVector2D At = AlongFrame(T - Trail * 0.012f);
					HudAbove(Frame, 4).Disc(At, Edge * (0.75f - Trail * 0.1f), FLinearColor(1.0f, 1.0f, 0.92f, 0.55f - Trail * 0.08f));
				}
				Glint(HudAbove(Frame, 5), AlongFrame(T), Edge * 1.4f, 0.95f);
			}
			PaintStar(HudAbove(Frame, 6), TR + FVector2D(-Edge * 0.5f, Edge * 0.5f), S * 0.12f, Icon.Frame >= 4 ? 3 : 2, Time, 2.0f);
		}
		if (Icon.Frame >= 4)
		{
			for (int32 Ring = 0; Ring < 3; ++Ring)
			{
				const float Hue = FMath::Frac(Time * 0.2f + Ring * 0.3f);
				const FLinearColor Glow = WithAlpha(FLinearColor::MakeFromHSV8(static_cast<uint8>(Hue * 255.0f), 120, 255), 0.08f);
				FPainter{P.Geometry, P.Elements, P.Layer - 1, P.Alpha}.Disc(Min + FVector2D(S * 0.5f, S * 0.5f), S * (0.78f - Ring * 0.07f)
					* (1.0f + 0.04f * FMath::Sin(Time * 2.0f + Ring)), Glow);
			}
			for (int32 Spark = 0; Spark < 4; ++Spark)
			{
				const float Cycle = FMath::Frac(Time * 0.8f + Spark * 0.25f);
				const float Along = Hash01(FMath::FloorToFloat(Time * 0.8f + Spark * 0.25f) + Spark * 5.0f);
				Glint(HudAbove(Frame, 7), AlongFrame(Along), S * 0.1f * FMath::Sin(Cycle * PI), 0.95f);
			}
		}
	}
}

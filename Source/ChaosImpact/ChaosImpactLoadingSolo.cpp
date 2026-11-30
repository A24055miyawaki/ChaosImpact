// ソロモードのロード画面 (2026-11-22): from picking a stage on the world map to the stage itself, a screen of its own
// instead of the little games: the world's colours and its look drifting by behind (the harbour's waves, the frosted firs,
// the clouds, ice, flames, the capital's towers), the stage's number large (2-3) with its name, its world, what kind it is
// and its line, and along the foot the world's five stages with the hero running on to this one; NOW LOADING at the corner.
#include "ChaosImpactLoadingScreen.h"

#include "ChaosImpactPaint.h"
#include "ChaosImpactSoloStages.h"

namespace
{
	using namespace ChaosImpactPaint;

	struct FWorldLook
	{
		FLinearColor Sky;
		FLinearColor Ground;
		FLinearColor Motif;
		FLinearColor Accent;
	};

	FWorldLook WorldLook(const int32 World)
	{
		switch (World)
		{
		case 1: return {{0.2f, 0.32f, 0.6f, 1.0f}, {0.03f, 0.08f, 0.2f, 1.0f}, {0.4f, 0.7f, 1.0f, 1.0f}, {1.0f, 0.6f, 0.25f, 1.0f}};
		case 2: return {{0.45f, 0.62f, 0.9f, 1.0f}, {0.08f, 0.14f, 0.3f, 1.0f}, {0.9f, 0.96f, 1.0f, 1.0f}, {0.55f, 0.85f, 1.0f, 1.0f}};
		case 3: return {{0.35f, 0.65f, 0.95f, 1.0f}, {0.12f, 0.2f, 0.45f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 0.75f, 0.3f, 1.0f}};
		case 4: return {{0.16f, 0.3f, 0.55f, 1.0f}, {0.02f, 0.05f, 0.14f, 1.0f}, {0.6f, 0.9f, 1.0f, 1.0f}, {0.45f, 0.95f, 1.0f, 1.0f}};
		case 5: return {{0.6f, 0.18f, 0.08f, 1.0f}, {0.12f, 0.02f, 0.02f, 1.0f}, {1.0f, 0.5f, 0.12f, 1.0f}, {1.0f, 0.75f, 0.2f, 1.0f}};
		default: return {{0.14f, 0.14f, 0.3f, 1.0f}, {0.03f, 0.02f, 0.08f, 1.0f}, {0.7f, 0.75f, 0.9f, 1.0f}, {1.0f, 0.2f, 0.25f, 1.0f}};
		}
	}

	TArray<FVector2D> Circle(const FVector2D& C, const float R, const int32 Sides = 18)
	{
		TArray<FVector2D> Out;
		for (int32 I = 0; I < Sides; ++I)
		{
			const float A = 2.0f * PI * I / Sides;
			Out.Add(C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R);
		}
		return Out;
	}

	/** The world's look drifting by in the lower half, faint. */
	void PaintMotif(const FPainter& P, const int32 World, const float T, const FLinearColor& Colour)
	{
		const FHudFill Faint = SolidFill(WithAlpha(Colour, 0.16f));
		const FHudFill Fainter = SolidFill(WithAlpha(Colour, 0.09f));
		const auto Scroll = [T](const float Speed, const float Spacing, const int32 Index)
		{
			return FMath::Fmod(Index * Spacing - T * Speed + Spacing * 100.0f, 1600.0f + Spacing) - Spacing * 0.5f;
		};
		switch (World)
		{
		case 1:
			// Waves rolling in rows.
			for (int32 Row = 0; Row < 4; ++Row)
			{
				for (int32 I = 0; I < 12; ++I)
				{
					const float X = Scroll(30.0f + Row * 12.0f, 160.0f, I);
					const float Y = 620.0f + Row * 70.0f;
					HudPoly(P, {{X - 70.0f, Y + 20.0f}, {X - 30.0f, Y - 6.0f}, {X, Y - 14.0f}, {X + 30.0f, Y - 6.0f}, {X + 70.0f, Y + 20.0f}},
						Row % 2 ? Faint : Fainter, 1);
				}
			}
			break;
		case 2:
			// Firs, and snow falling.
			for (int32 I = 0; I < 14; ++I)
			{
				const float X = Scroll(24.0f, 130.0f, I);
				const float H = 160.0f + 60.0f * FMath::Frac(I * 0.37f);
				for (int32 Tier = 0; Tier < 3; ++Tier)
				{
					const float Y = 900.0f - Tier * H * 0.28f;
					HudPoly(P, {{X - H * (0.32f - Tier * 0.07f), Y}, {X, Y - H * 0.42f}, {X + H * (0.32f - Tier * 0.07f), Y}}, Faint, 1);
				}
			}
			for (int32 I = 0; I < 40; ++I)
			{
				const float X = FMath::Fmod(I * 97.0f + T * 18.0f, 1600.0f);
				const float Y = FMath::Fmod(I * 53.0f + T * 60.0f, 900.0f);
				HudPoly(P, Circle(FVector2D(X, Y), 3.0f + (I % 3), 8), SolidFill(WithAlpha(Colour, 0.4f)), 1);
			}
			break;
		case 3:
			// Clouds drifting, a shrine gate far off.
			for (int32 I = 0; I < 8; ++I)
			{
				const float X = Scroll(20.0f, 260.0f, I);
				const float Y = 640.0f + 60.0f * FMath::Frac(I * 0.61f);
				for (int32 Puff = 0; Puff < 3; ++Puff)
				{
					HudPoly(P, Circle(FVector2D(X + Puff * 50.0f - 50.0f, Y - (Puff == 1 ? 24.0f : 0.0f)), Puff == 1 ? 56.0f : 42.0f), Faint, 1);
				}
			}
			HudPoly(P, {{1330.0f, 560.0f}, {1342.0f, 560.0f}, {1342.0f, 700.0f}, {1330.0f, 700.0f}}, Fainter, 1);
			HudPoly(P, {{1438.0f, 560.0f}, {1450.0f, 560.0f}, {1450.0f, 700.0f}, {1438.0f, 700.0f}}, Fainter, 1);
			HudPoly(P, {{1300.0f, 548.0f}, {1480.0f, 540.0f}, {1480.0f, 556.0f}, {1300.0f, 564.0f}}, Fainter, 1);
			break;
		case 4:
			// Ice crystals turning, snow.
			for (int32 I = 0; I < 12; ++I)
			{
				const float X = Scroll(16.0f, 150.0f, I);
				const float Y = 640.0f + 140.0f * FMath::Frac(I * 0.43f);
				const float R = 30.0f + 30.0f * FMath::Frac(I * 0.71f);
				HudPoly(P, {{X, Y - R * 1.6f}, {X + R * 0.6f, Y}, {X, Y + R * 1.6f}, {X - R * 0.6f, Y}}, Faint, 1);
			}
			for (int32 I = 0; I < 30; ++I)
			{
				const float X = FMath::Fmod(I * 113.0f + T * 40.0f, 1600.0f);
				const float Y = FMath::Fmod(I * 71.0f + T * 90.0f, 900.0f);
				HudPoly(P, Circle(FVector2D(X, Y), 3.0f, 6), SolidFill(WithAlpha(Colour, 0.35f)), 1);
			}
			break;
		case 5:
			// Flames licking up, embers rising.
			for (int32 I = 0; I < 16; ++I)
			{
				const float X = Scroll(22.0f, 110.0f, I);
				const float H = 120.0f + 90.0f * (0.5f + 0.5f * FMath::Sin(T * 3.0f + I));
				HudPoly(P, {{X - 40.0f, 900.0f}, {X - 10.0f, 900.0f - H * 0.6f}, {X, 900.0f - H}, {X + 14.0f, 900.0f - H * 0.55f}, {X + 40.0f, 900.0f}}, Faint, 1);
			}
			for (int32 I = 0; I < 30; ++I)
			{
				const float X = FMath::Fmod(I * 131.0f + T * 12.0f, 1600.0f);
				const float Y = 900.0f - FMath::Fmod(I * 67.0f + T * 80.0f, 900.0f);
				HudPoly(P, Circle(FVector2D(X, Y), 3.0f, 6), SolidFill(WithAlpha(Colour, 0.5f)), 1);
			}
			break;
		default:
			// The capital's towers, their windows lit.
			for (int32 I = 0; I < 14; ++I)
			{
				const float X = Scroll(26.0f, 130.0f, I);
				const float H = 180.0f + 220.0f * FMath::Frac(I * 0.57f);
				const float W = 70.0f + 30.0f * FMath::Frac(I * 0.29f);
				HudPoly(P, {{X - W * 0.5f, 900.0f}, {X - W * 0.5f, 900.0f - H}, {X + W * 0.5f, 900.0f - H}, {X + W * 0.5f, 900.0f}}, Faint, 1);
				for (int32 Row = 0; Row < static_cast<int32>(H / 40.0f) - 1; ++Row)
				{
					if ((Row + I) % 3 == 0)
					{
						HudPoly(P, {{X - W * 0.3f, 900.0f - H + 20.0f + Row * 40.0f}, {X + W * 0.3f, 900.0f - H + 20.0f + Row * 40.0f},
							{X + W * 0.3f, 900.0f - H + 30.0f + Row * 40.0f}, {X - W * 0.3f, 900.0f - H + 30.0f + Row * 40.0f}},
							SolidFill(WithAlpha(FLinearColor(1.0f, 0.85f, 0.5f), 0.25f)), 1);
					}
				}
			}
			break;
		}
	}
}

int32 SChaosImpactLoadingScreen::PaintSoloStage(const FGeometry& AllottedGeometry, const FGeometry& Design, FSlateWindowElementList& OutDrawElements,
	const int32 LayerId, const FChaosImpactLoadingState& S, const float Fade, const float T) const
{
	const int32 World = FMath::Max(ChaosImpactSolo::GetWorld(S.SoloStage), 1);
	const int32 Place = ChaosImpactSolo::GetPlaceInWorld(S.SoloStage);
	const FWorldLook Look = WorldLook(World);
	const FVector2f Size = AllottedGeometry.GetLocalSize();

	// The sky of the world, top to bottom, over the whole screen.
	const FPainter Full{AllottedGeometry, OutDrawElements, LayerId, Fade};
	HudPoly(Full, {{0.0f, 0.0f}, {Size.X, 0.0f}, {Size.X, Size.Y}, {0.0f, Size.Y}}, MakeFill(Look.Sky, Look.Ground), 8);
	const FPainter Back{Design, OutDrawElements, LayerId + 1, Fade};
	PaintMotif(Back, World, T, Look.Motif);

	// ---- The title card: in from the left as the screen comes up.
	const float In = EaseOut(FMath::Clamp(T / 0.4f, 0.0f, 1.0f));
	const FGeometry Card = MakeAnchor(Design, -60.0f * (1.0f - In), 0.0f, 1.0f);
	const FPainter Low{Card, OutDrawElements, LayerId + 4, Fade * In};
	const FPainter Top{Card, OutDrawElements, LayerId + 10, Fade * In};
	// The band across the screen it sits on.
	HudShard(Low, {{120.0f, 230.0f}, {1520.0f, 200.0f}, {1490.0f, 520.0f}, {90.0f, 548.0f}}, NightFill, 4.0f, FVector2D(10.0, 12.0));
	HudShard(HudAbove(Low), {{120.0f, 230.0f}, {1520.0f, 200.0f}, {1518.0f, 212.0f}, {119.0f, 242.0f}}, SolidFill(Look.Accent), 1.0f,
		FVector2D::ZeroVector);
	// WORLD n and its name.
	const FChaosImpactSoloStageInfo* First = ChaosImpactSolo::FindStage((World - 1) * ChaosImpactSolo::StagesPerWorld + 1);
	const FString WorldLine = FString::Printf(TEXT("WORLD %d　%s"), World, First ? First->Area : TEXT(""));
	Top.Text(WorldLine, 200.0f, 252.0f, HudFit(WorldLine, 32.0f, 1100.0f, TEXT("Black")), Look.Accent, ETextAlign::Left, TEXT("Black"), 2.5f, Navy);
	// The number large, the name beside it.
	const FString Label = ChaosImpactSolo::GetLabel(S.SoloStage);
	HudText3D(Top, Label, 200.0f, 296.0f, 150.0f, Gold, ETextAlign::Left, TEXT("BlackItalic"));
	const float NameX = 200.0f + 95.0f * Label.Len() + 70.0f;
	const FString Name = S.SoloName;
	HudText3D(Top, Name, NameX, 330.0f, HudFit(Name, 84.0f, 1440.0f - NameX, TEXT("BlackItalic")), Paper, ETextAlign::Left, TEXT("BlackItalic"));
	// What kind of stage it is: a chip under the name.
	const bool bBoss = S.SoloKind == static_cast<int32>(EChaosImpactSoloStageKind::Boss) || S.SoloKind == static_cast<int32>(EChaosImpactSoloStageKind::Story);
	const bool bMini = S.SoloKind == static_cast<int32>(EChaosImpactSoloStageKind::MiniGame);
	const FString Kind = bBoss ? TEXT("BOSS") : bMini ? TEXT("MINI GAME") : TEXT("STAGE");
	const FHudFill KindFill = bBoss ? FireFill : bMini ? MakeFill(FLinearColor(1.0f, 0.75f, 1.0f), FLinearColor(0.55f, 0.15f, 0.8f)) : IceFill;
	// (At the band's top right, clear of the number and the name.)
	HudShard(HudAbove(Low, 2), {{1240.0f, 250.0f}, {1460.0f, 244.0f}, {1452.0f, 282.0f}, {1234.0f, 288.0f}}, KindFill, 2.0f, FVector2D(3.0, 4.0));
	Top.Text(Kind, 1347.0f, 252.0f, 24.0f, Navy, ETextAlign::Center, TEXT("BlackItalic"));
	// Its line.
	const FString Blurb = S.SoloBlurb;
	Top.Text(Blurb, 200.0f, 486.0f, HudFit(Blurb, 26.0f, 1240.0f, TEXT("Bold")), FLinearColor(0.9f, 0.93f, 1.0f, 1.0f), ETextAlign::Left, TEXT("Bold"),
		2.0f, Navy);

	// ---- 残機 (2026-11-24): the hero's head and ×N under the band, at its left.
	{
		const float LivesIn = EaseOut(FMath::Clamp((T - 0.25f) / 0.35f, 0.0f, 1.0f));
		const FPainter Lives{Design, OutDrawElements, LayerId + 12, Fade * LivesIn};
		const FVector2D Head(222.0f, 604.0f);
		HudShard(Lives, Circle(Head, 22.0f, 18), SolidFill(Paper), 2.0f, FVector2D(2.0, 3.0));
		HudPoly(HudAbove(Lives, 2), {Head + FVector2D(-14.0f, -9.0f), Head + FVector2D(18.0f, -9.0f), Head + FVector2D(18.0f, -1.0f),
			Head + FVector2D(-14.0f, -1.0f)}, SolidFill(Ink), 1);
		const FString Count = FString::Printf(TEXT("×%d"), S.SoloLives);
		HudText3D(HudAbove(Lives, 2), Count, 256.0f, 578.0f, HudFit(Count, 50.0f, 140.0f, TEXT("BlackItalic")), Paper, ETextAlign::Left, TEXT("BlackItalic"));
	}

	// ---- The world's five stages along the foot, the hero running on from the one before to this one.
	const FPainter Road{Design, OutDrawElements, LayerId + 14, Fade};
	const float Y = 700.0f;
	const float X0 = 420.0f;
	const float Step = 190.0f;
	Road.Line(FVector2D(X0, Y), FVector2D(X0 + Step * 4.0f, Y), WithAlpha(Paper, 0.5f), 4.0f);
	for (int32 I = 0; I < ChaosImpactSolo::StagesPerWorld; ++I)
	{
		const FVector2D At(X0 + Step * I, Y);
		const bool bHere = I + 1 == Place;
		const bool bDone = S.SoloCleared.IsValidIndex(I) && S.SoloCleared[I];
		const float Pulse = bHere ? 1.0f + 0.12f * FMath::Sin(T * 6.0f) : 1.0f;
		const float R = (I == 4 ? 30.0f : 22.0f) * Pulse;
		HudShard(Road, Circle(At, R + 6.0f, 20), SolidFill(Navy), 1.0f, FVector2D(2.0, 3.0));
		HudPoly(HudAbove(Road, 2), Circle(At, R, 20), bHere ? SolidFill(Look.Accent) : bDone ? SolidFill(Gold) : SolidFill(FLinearColor(0.25f, 0.3f, 0.42f)), 1);
		const FString Number = I == 4 ? TEXT("B") : I == 3 ? TEXT("M") : FString::FromInt(I + 1);
		HudAbove(Road, 4).Text(Number, At.X, At.Y - 13.0f, 22.0f, Navy, ETextAlign::Center, TEXT("Black"));
	}
	// The hero: a little round figure hopping from the stage before to this one.
	const float Run = EaseOut(FMath::Clamp((T - 0.2f) / 0.9f, 0.0f, 1.0f));
	const float FromX = X0 + Step * FMath::Max(Place - 2, 0);
	const float ToX = X0 + Step * FMath::Max(Place - 1, 0);
	const float HeroX = FMath::Lerp(FromX, ToX, Run);
	const float Hop = Run < 1.0f ? FMath::Abs(FMath::Sin(Run * PI * 3.0f)) * 26.0f : FMath::Abs(FMath::Sin(T * 4.0f)) * 6.0f;
	const FPainter Hero = HudAbove(Road, 6);
	HudShard(Hero, Circle(FVector2D(HeroX, Y - 64.0f - Hop), 18.0f, 16), SolidFill(Paper), 1.5f, FVector2D(2.0, 3.0));
	HudShard(Hero, {{HeroX - 16.0f, Y - 46.0f - Hop}, {HeroX + 16.0f, Y - 46.0f - Hop}, {HeroX + 12.0f, Y - 30.0f - Hop}, {HeroX - 12.0f, Y - 30.0f - Hop}},
		SolidFill(Paper), 1.5f, FVector2D(2.0, 3.0));
	HudPoly(HudAbove(Hero, 2), {{HeroX - 10.0f, Y - 70.0f - Hop}, {HeroX + 14.0f, Y - 70.0f - Hop}, {HeroX + 14.0f, Y - 62.0f - Hop}, {HeroX - 10.0f, Y - 62.0f - Hop}},
		SolidFill(Ink), 1);

	// ---- NOW LOADING at the corner.
	const int32 Dots = static_cast<int32>(T * 3.0f) % 4;
	const FString Loading = FString(TEXT("NOW LOADING")) + FString::ChrN(Dots, TEXT('.'));
	HudText3D(FPainter{Design, OutDrawElements, LayerId + 16, Fade}, Loading, 1240.0f, 820.0f, 34.0f, Paper, ETextAlign::Left, TEXT("BlackItalic"));
	return LayerId + 20;
}

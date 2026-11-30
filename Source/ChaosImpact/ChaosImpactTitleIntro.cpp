#include "ChaosImpactTitleIntro.h"
#include "ChaosImpactEase.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactSfx.h"
#include "Rendering/DrawElements.h"
#include "Styling/SlateBrush.h"

using namespace ChaosImpactPaint;

namespace
{
	/** The logo picture's own numbers (TitleLogoTransparent.png, 1346 x 492): where its ball is, and how big. */
	constexpr float LogoBallU = 0.7348f;
	constexpr float LogoBallV = 0.3557f;
	constexpr float LogoBallR = 0.0246f;
	/** Where its 炎 カオス ends and its 氷 インパクト begins, across the top and the foot (the letters lean). */
	constexpr float SplitTopU = 0.49f;
	constexpr float SplitFootU = 0.445f;
	/** TitleLogoGlow.png: the logo's shape blurred, 90 px of room round it. */
	constexpr float GlowPad = 90.0f;
	constexpr float LogoPixelsW = 1346.0f;
	constexpr float LogoPixelsH = 492.0f;

	const FLinearColor Ember(1.0f, 0.45f, 0.08f, 1.0f);
	const FLinearColor Flame(1.0f, 0.78f, 0.25f, 1.0f);
	const FLinearColor Frost(0.55f, 0.88f, 1.0f, 1.0f);

	float Hash(const int32 N)
	{
		const float S = FMath::Sin(static_cast<float>(N) * 12.9898f + 78.233f) * 43758.5453f;
		return S - FMath::FloorToFloat(S);
	}

	float Window(const float Time, const float From, const float Length)
	{
		return FMath::Clamp((Time - From) / FMath::Max(Length, 0.001f), 0.0f, 1.0f);
	}

	FVector2D Dir(const float Radians)
	{
		return FVector2D(FMath::Cos(Radians), FMath::Sin(Radians));
	}

	/** A brush drawn over a box (its tint, and alpha). */
	void Picture(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const FSlateBrush* Brush, const FVector2D& Min,
		const FVector2D& Size, const FLinearColor& Tint)
	{
		if (!Brush || Tint.A <= 0.002f)
		{
			return;
		}
		FSlateDrawElement::MakeBox(Elements, Layer, Design.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(Min))), Brush,
			ESlateDrawEffect::None, Tint);
	}

	/** A four-cornered clip in the design's space (corners clockwise from the top left). */
	void PushClip(const FGeometry& Design, FSlateWindowElementList& Elements, const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D)
	{
		Elements.PushClip(FSlateClippingZone(Design.LocalToAbsolute(FVector2f(A)), Design.LocalToAbsolute(FVector2f(B)),
			Design.LocalToAbsolute(FVector2f(D)), Design.LocalToAbsolute(FVector2f(C))));
	}

	/**
	 * The ball, as the logo's: white, lit from the top left, three seams meeting at a pole (a "Y"), a dark rim. Spin and Tilt
	 * turn it (the seams going round and over); at Spin 0 and Tilt 0 it faces as the logo's does.
	 */
	void PaintBall(const FPainter& P, const FVector2D& C, const float R, const float Spin, const float Tilt)
	{
		if (R < 0.5f)
		{
			return;
		}
		P.Disc(C, R, FLinearColor(0.015f, 0.025f, 0.075f, 1.0f));
		// The body: lighter and smaller discs toward the light, each inside the last (a smooth round shading).
		const FVector2D Light(-0.42, -0.5);
		const float Body = R * 0.9f;
		constexpr int32 Steps = 10;
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const float K = static_cast<float>(Step) / Steps;
			const FLinearColor Shade = FMath::Lerp(FLinearColor(0.36f, 0.42f, 0.58f, 1.0f), FLinearColor(1.0f, 1.0f, 1.0f, 1.0f), FMath::Pow(K, 0.75f));
			HudAbove(P, 1 + Step).Disc(C + Light * (Body * 0.38f * K), Body * (1.0f - 0.42f * K), Shade);
		}
		// The seams: from the pole, three ways, over to the far side (only the near half drawn).
		const FVector Pole = FVector(FMath::Sin(Spin) * FMath::Cos(Tilt), FMath::Sin(Tilt), FMath::Cos(Spin) * FMath::Cos(Tilt)).GetSafeNormal();
		FVector Across = FVector::CrossProduct(Pole, FVector(0.0, 1.0, 0.0));
		Across = Across.IsNearlyZero() ? FVector(1.0, 0.0, 0.0) : Across.GetSafeNormal();
		const FVector Down = FVector::CrossProduct(Pole, Across).GetSafeNormal();
		const FPainter Seams = HudAbove(P, 14);
		const FLinearColor SeamColour(0.04f, 0.07f, 0.2f, 1.0f);
		for (int32 Arm = 0; Arm < 3; ++Arm)
		{
			const float A = UE_TWO_PI * Arm / 3.0f + Spin * 0.6f - UE_HALF_PI;
			const FVector Out = Across * FMath::Cos(A) + Down * FMath::Sin(A);
			FVector2D Last = FVector2D::ZeroVector;
			bool bLast = false;
			for (int32 Step = 0; Step <= 18; ++Step)
			{
				const float S = FMath::DegreesToRadians(Step * 6.0f);
				const FVector Q = Pole * FMath::Cos(S) + Out * FMath::Sin(S);
				const FVector2D At = C + FVector2D(Q.X, -Q.Y) * Body * 0.97f;
				const bool bNear = Q.Z > 0.02f;
				if (bNear && bLast)
				{
					Seams.Line(Last, At, SeamColour, FMath::Max(1.0f, R * 0.1f));
				}
				Last = At;
				bLast = bNear;
			}
		}
		Seams.Ring(C, Body, WithAlpha(SeamColour, 0.85f), FMath::Max(1.0f, R * 0.06f), 40);
		// A shine on it, and the light of the blue side along its lower edge.
		HudAbove(P, 16).Disc(C + FVector2D(-0.34, -0.4) * R, R * 0.13f, WithAlpha(FLinearColor::White, 0.9f));
		HudAbove(P, 16).Disc(C + FVector2D(-0.17, -0.2) * R, R * 0.06f, WithAlpha(FLinearColor::White, 0.7f));
		HudAbove(P, 16).Arc(C, R * 0.88f, 15.0f, 105.0f, WithAlpha(Frost, 0.65f), FMath::Max(1.0f, R * 0.07f));
	}

	/**
	 * The ball's way in (2026-11-26, the user: across the front, not from far behind): from just in front of the screen at
	 * the left, big, sweeping across and up past the logo, then hooking back down into the logo's ball. U 0 to 1.
	 */
	struct FFlight
	{
		FVector2D From, Bend, To;
		float FinalR;

		FVector2D At(const float U) const
		{
			const float V = 1.0f - U;
			return From * (V * V) + Bend * (2.0f * V * U) + To * (U * U);
		}
		float Radius(const float U) const
		{
			// Big as it passes in front, smaller as it goes in toward the logo, then slammed into its place.
			if (U < 0.92f)
			{
				return FMath::Lerp(FinalR * 3.6f, FinalR * 1.3f, FMath::Pow(U / 0.92f, 0.8f));
			}
			return FMath::Lerp(FinalR * 1.3f, FinalR, (U - 0.92f) / 0.08f);
		}
	};

	/** How far along the ball is at Time: speeding in, slowed right before the logo (the held breath), then slammed home. */
	float FlightU(const float Time)
	{
		const float B = (Time - ChaosImpactTitleIntro::BallStart) / (ChaosImpactTitleIntro::ImpactAt - ChaosImpactTitleIntro::BallStart);
		if (B <= 0.0f)
		{
			return 0.0f;
		}
		if (B < 0.62f)
		{
			return 0.86f * FMath::Pow(B / 0.62f, 1.35f);
		}
		if (B < 0.9f)
		{
			return 0.86f + 0.06f * (B - 0.62f) / 0.28f;
		}
		return FMath::Min(1.0f, 0.92f + 0.08f * FMath::Square((B - 0.9f) / 0.1f));
	}
}

namespace ChaosImpactTitleIntro
{
	float GetOpen(const float Time)
	{
		// (2026-11-26, the user: dark while the ball comes across; it splits open as the ball lands.)
		return ChaosImpactEase::Out(Window(Time, ImpactAt, 0.46f));
	}

	void PaintOpening(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time)
	{
		const float Since = Time - ImpactAt;
		if (Since < 0.0f || Since > 1.2f)
		{
			return;
		}
		// In the backdrop's own leaning space: the blue slab's edge at 280, the red's at 1340, the seam at 810.
		const FGeometry Slant = MakeSkewed(Design, 0.0f, 0.0f, 1600.0f, 900.0f, -0.36f);
		const FPainter S{Slant, Elements, Layer};
		// The seam lights first: a white line down the middle, flaring and gone as the dark parts.
		const float Seam = Window(Since, 0.0f, 0.16f);
		if (Since < 0.5f)
		{
			const float Fade = 1.0f - Window(Since, 0.12f, 0.34f);
			S.Box(810.0f - 2.0f - 16.0f * Seam, -40.0f, 4.0f + 32.0f * Seam, 980.0f, WithAlpha(Paper, 0.95f * Fade));
			S.Box(810.0f - 40.0f - 90.0f * Seam, -40.0f, 80.0f + 180.0f * Seam, 980.0f, WithAlpha(Paper, 0.12f * Fade));
		}
		// Each slab sheds bits from its leading edge as it runs in: ice off the blue, embers off the red.
		for (int32 Bit = 0; Bit < 44; ++Bit)
		{
			const bool bIce = Bit % 2 == 0;
			const float Born = ImpactAt + 0.05f + 0.42f * Hash(Bit * 7 + 1);
			const float Age = Time - Born;
			const float Life = 0.45f + 0.35f * Hash(Bit * 7 + 2);
			if (Age <= 0.0f || Age >= Life)
			{
				continue;
			}
			const float Shift = (1.0f - GetOpen(Born)) * 1500.0f;
			const float X0 = bIce ? 280.0f - Shift : 1340.0f + Shift;
			const float Y0 = -20.0f + 940.0f * Hash(Bit * 7 + 3);
			// Thrown back off the moving edge, slowing, drifting a little up or down.
			const float Speed = 320.0f + 380.0f * Hash(Bit * 7 + 4);
			const float Drift = (Hash(Bit * 7 + 5) - 0.5f) * 160.0f;
			const float Travel = Speed * Age * (1.0f - 0.5f * Age / Life);
			const FVector2D At(X0 + (bIce ? -Travel : Travel), Y0 + Drift * Age);
			const float K = Age / Life;
			const float Size = (2.0f + 3.0f * Hash(Bit * 7 + 6)) * (1.0f - K * 0.6f);
			HudAbove(S, 2).Disc(At, Size, WithAlpha(bIce ? Frost : (Hash(Bit) > 0.5f ? Ember : Flame), 0.9f * (1.0f - K)));
		}
	}

	int32 Paint(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const float Time, const FLook& Look)
	{
		const float W = Look.Width;
		const float H = W * LogoPixelsH / LogoPixelsW;
		const float Since = Time - ImpactAt;
		const bool bLanded = Since >= 0.0f;

		// ---- The shake and the logo's pop as it lands.
		const float ShakeK = bLanded ? FMath::Clamp(1.0f - Since / 0.42f, 0.0f, 1.0f) : 0.0f;
		const FVector2D Shake = ShakeK > 0.0f ? FVector2D(FMath::Sin(Time * 91.0f), FMath::Cos(Time * 73.0f) * 0.6f) * 34.0f * ShakeK * ShakeK : FVector2D::ZeroVector;
		// (A spring: slammed big, back past its size and settling.)
		const float Pop = bLanded ? 1.0f + 0.17f * FMath::Exp(-Since * 8.5f) * FMath::Cos(Since * 24.0f) : 1.0f;
		const float Breathe = 1.0f + 0.004f * FMath::Sin(Time * 1.7f);
		const FVector2D Centre = Look.LogoAt + Shake;
		const FVector2D LogoSize(W * Pop * Breathe, H * Pop * Breathe);
		const FVector2D LogoMin = Centre - LogoSize * 0.5;
		const FVector2D BallHome = Look.LogoAt + FVector2D((LogoBallU - 0.5f) * W, (LogoBallV - 0.5f) * H);
		const float BallR = LogoBallR * W;

		// ---- Waiting: embers rising on the left, ice falling on the right, faint (behind everything of the logo's).
		const float Calm = Window(Since, 0.35f, 1.1f);
		if (Calm > 0.0f)
		{
			const FPainter Drift{Design, Elements, Layer + 1, Calm};
			const float Top = Look.bUpright ? 0.0f : 40.0f;
			const float Foot = Look.bUpright ? 1600.0f : 870.0f;
			const float Span = Look.bUpright ? 900.0f : 1600.0f;
			for (int32 Mote = 0; Mote < 46; ++Mote)
			{
				const bool bEmber = Mote % 2 == 0;
				const float Speed = 26.0f + 40.0f * Hash(Mote * 5 + 11);
				const float Phase = (Foot - Top) * Hash(Mote * 5 + 12);
				const float Run = FMath::Fmod(Time * Speed + Phase, Foot - Top);
				const float Y = bEmber ? Foot - Run : Top + Run;
				const float BaseX = bEmber ? Span * (0.05f + 0.5f * Hash(Mote * 5 + 13)) : Span * (0.45f + 0.5f * Hash(Mote * 5 + 13));
				const float X = BaseX + FMath::Sin(Time * (0.6f + Hash(Mote * 5 + 14)) + Mote) * 22.0f;
				// Fading in from one end and out at the other.
				const float Along = Run / (Foot - Top);
				const float Edge = FMath::Min(Along / 0.15f, (1.0f - Along) / 0.25f);
				const float Twinkle = 0.65f + 0.35f * FMath::Sin(Time * (3.0f + 4.0f * Hash(Mote * 5 + 15)) + Mote * 1.7f);
				const float Alpha = FMath::Clamp(Edge, 0.0f, 1.0f) * Twinkle * (0.22f + 0.2f * Hash(Mote * 5 + 16));
				const float Size = 1.3f + 2.2f * Hash(Mote * 5 + 17);
				Drift.Disc(FVector2D(X, Y), Size * 2.6f, WithAlpha(bEmber ? Ember : Frost, Alpha * 0.25f));
				HudAbove(Drift, 1).Disc(FVector2D(X, Y), Size, WithAlpha(bEmber ? Flame : FLinearColor::White, Alpha));
			}
		}

		// ---- The rays behind the logo as it lands.
		if (bLanded && Since < 0.6f)
		{
			// (Soft and few: light through the dust, not a spiky burst.)
			const float Rays = (1.0f - Window(Since, 0.08f, 0.5f)) * ChaosImpactEase::Out(Window(Since, 0.0f, 0.05f));
			const FPainter R{Design, Elements, Layer + 5, Rays};
			for (int32 Ray = 0; Ray < 12; ++Ray)
			{
				const float A = UE_TWO_PI * Ray / 12.0f + Since * 0.3f + Hash(Ray) * 0.35f;
				const float Half = FMath::DegreesToRadians(2.5f + 2.5f * Hash(Ray + 40));
				const float Reach = (520.0f + 520.0f * Hash(Ray + 80)) * (0.6f + 0.4f * ChaosImpactEase::Out(Window(Since, 0.0f, 0.4f)));
				const FLinearColor Colour = Ray % 3 == 0 ? Frost : Ray % 3 == 1 ? Flame : FLinearColor::White;
				HudPoly(R, {Centre, Centre + Dir(A - Half) * Reach, Centre + Dir(A + Half) * Reach}, SolidFill(WithAlpha(Colour, 0.12f)), 1);
			}
		}

		// ---- (2026-11-26, the user) The background cracking where the ball lands: lines of light running out from it like
		// broken glass, branching, a ring of breaks round the spot; glowing, then fading (the title ends as it always was).
		if (bLanded && Since < 1.8f)
		{
			const float Fade = 1.0f - Window(Since, 0.75f, 1.0f);
			const FPainter Crack{Design, Elements, Layer + 6, Fade};
			const auto Draw = [&](const TArray<FVector2D>& Path, const float Grown)
			{
				// Grown: how much of its length is there yet (0 to 1).
				const int32 Segments = Path.Num() - 1;
				const float Upto = Grown * Segments;
				for (int32 Seg = 0; Seg < Segments && Seg < Upto; ++Seg)
				{
					const float Part = FMath::Min(1.0f, Upto - Seg);
					const FVector2D A = Path[Seg];
					const FVector2D B = FMath::Lerp(Path[Seg], Path[Seg + 1], static_cast<double>(Part));
					const bool bLeft = (A.X + B.X) * 0.5 < Look.LogoAt.X;
					const float Thin = 1.0f - static_cast<float>(Seg) / Segments * 0.7f;
					Crack.Line(A, B, WithAlpha(bLeft ? Ember : Frost, 0.32f), 9.0f * Thin);
					HudAbove(Crack, 1).Line(A, B, WithAlpha(FLinearColor::White, 0.9f), 2.6f * Thin);
				}
			};
			for (int32 Main = 0; Main < 10; ++Main)
			{
				TArray<FVector2D> Path{BallHome};
				float Angle = UE_TWO_PI * Main / 10.0f + (Hash(Main + 3000) - 0.5f) * 0.45f;
				const float Length = (420.0f + 680.0f * Hash(Main + 3100)) * (Look.bUpright ? 0.8f : 1.0f);
				constexpr int32 Steps = 9;
				for (int32 Step = 1; Step <= Steps; ++Step)
				{
					Angle += (Hash(Main * 31 + Step + 3200) - 0.5f) * 0.7f;
					Path.Add(Path.Last() + Dir(Angle) * (Length / Steps) * (0.6f + 0.8f * Hash(Main * 31 + Step + 3300)));
				}
				const float Grown = ChaosImpactEase::Out(Window(Since, 0.0f, 0.13f + 0.08f * Hash(Main + 3400)));
				Draw(Path, Grown);
				// Its branches, a moment later.
				for (int32 Branch = 0; Branch < 2; ++Branch)
				{
					const int32 From = 2 + Branch * 3 + (Hash(Main * 7 + Branch + 3500) > 0.5f ? 1 : 0);
					TArray<FVector2D> Twig{Path[From]};
					float TwigAngle = FMath::Atan2(static_cast<float>(Path[From + 1].Y - Path[From].Y), static_cast<float>(Path[From + 1].X - Path[From].X)) + (Branch == 0 ? 0.75f : -0.75f) * (0.6f + 0.8f * Hash(Main * 7 + Branch + 3600));
					for (int32 Step = 1; Step <= 4; ++Step)
					{
						TwigAngle += (Hash(Main * 53 + Branch * 11 + Step + 3700) - 0.5f) * 0.8f;
						Twig.Add(Twig.Last() + Dir(TwigAngle) * (Length * 0.07f));
					}
					Draw(Twig, ChaosImpactEase::Out(Window(Since, 0.06f, 0.14f)));
				}
			}
			// The ring of breaks round where it struck.
			TArray<FVector2D> Ring;
			for (int32 Corner = 0; Corner <= 14; ++Corner)
			{
				const float A = UE_TWO_PI * (Corner % 14) / 14.0f;
				Ring.Add(BallHome + Dir(A) * (BallR * (2.6f + 1.2f * Hash(Corner % 14 + 3800))));
			}
			Draw(Ring, ChaosImpactEase::Out(Window(Since, 0.02f, 0.1f)));
		}

		// ---- The logo's glow: a burst as it lands, then breathing (the fire side warm, the ice side cold).
		// (2026-11-26, the user: no pulse running through it now and then.)
		if (bLanded && Look.Glow)
		{
			const float Burst = 1.0f - Window(Since, 0.0f, 0.55f);
			const float Base = Window(Since, 0.2f, 0.8f) * (0.26f + 0.08f * FMath::Sin(Time * 2.3f));
			const float Grow = 1.0f + 0.16f * (1.0f - Burst);
			const FVector2D GlowSize = LogoSize * FVector2D((LogoPixelsW + GlowPad * 2.0f) / LogoPixelsW, (LogoPixelsH + GlowPad * 2.0f) / LogoPixelsH) * (Burst > 0.0f ? Grow : 1.0f);
			const FVector2D GlowMin = Centre - GlowSize * 0.5;
			const float SplitTop = LogoMin.X + LogoSize.X * SplitTopU;
			const float SplitFoot = LogoMin.X + LogoSize.X * SplitFootU;
			const float Up = static_cast<float>(GlowMin.Y) - 200.0f;
			const float Low = static_cast<float>(GlowMin.Y + GlowSize.Y) + 200.0f;
			// (The split line carried up and down to the glow's own top and foot.)
			const float Slope = (SplitFoot - SplitTop) / static_cast<float>(LogoSize.Y);
			const float TopX = SplitTop + Slope * (Up - static_cast<float>(LogoMin.Y));
			const float FootX = SplitTop + Slope * (Low - static_cast<float>(LogoMin.Y));
			PushClip(Design, Elements, FVector2D(-4000.0, Up), FVector2D(TopX, Up), FVector2D(FootX, Low), FVector2D(-4000.0, Low));
			Picture(Design, Elements, Layer + 8, Look.Glow, GlowMin, GlowSize, WithAlpha(Ember, FMath::Max(Base, 0.95f * Burst)));
			Elements.PopClip();
			PushClip(Design, Elements, FVector2D(TopX, Up), FVector2D(6000.0, Up), FVector2D(6000.0, Low), FVector2D(FootX, Low));
			Picture(Design, Elements, Layer + 8, Look.Glow, GlowMin, GlowSize, WithAlpha(Frost, FMath::Max(Base, 0.95f * Burst)));
			Elements.PopClip();
		}

		// ---- Colour split as it lands (red one way, blue the other), under the logo, gone in a moment.
		if (bLanded && Since < 0.3f && Look.White)
		{
			const float Split = 1.0f - Window(Since, 0.0f, 0.28f);
			const FVector2D Off(16.0f * Split, 3.0f * Split);
			Picture(Design, Elements, Layer + 10, Look.White, LogoMin - Off, LogoSize, FLinearColor(1.0f, 0.18f, 0.2f, 0.85f * Split));
			Picture(Design, Elements, Layer + 10, Look.White, LogoMin + Off, LogoSize, FLinearColor(0.15f, 0.6f, 1.0f, 0.85f * Split));
		}

		// ---- The logo itself, from the moment the ball lands; white for an instant, then its own colours.
		if (bLanded)
		{
			Picture(Design, Elements, Layer + 12, Look.Logo, LogoMin, LogoSize, FLinearColor::White);
			if (Look.White && Since < 0.35f)
			{
				Picture(Design, Elements, Layer + 13, Look.White, LogoMin, LogoSize, WithAlpha(FLinearColor::White, 0.95f * (1.0f - Window(Since, 0.0f, 0.33f))));
			}
			// (No band of light across the letters: 2026-11-26, the user.)
		}

		// ---- The landing's burst: embers off the fire side, ice splinters off the ice side.
		if (bLanded && Since < 1.3f)
		{
			const FPainter Bits{Design, Elements, Layer + 16};
			for (int32 Bit = 0; Bit < 64; ++Bit)
			{
				const bool bIce = Bit % 2 == 1;
				const float Life = 0.6f + 0.6f * Hash(Bit * 3 + 200);
				const float Age = Since - 0.02f * Hash(Bit * 3 + 201);
				if (Age <= 0.0f || Age >= Life)
				{
					continue;
				}
				const float K = Age / Life;
				const float U = bIce ? 0.52f + 0.44f * Hash(Bit * 3 + 202) : 0.04f + 0.44f * Hash(Bit * 3 + 202);
				const FVector2D Start = Look.LogoAt + FVector2D((U - 0.5f) * W, (Hash(Bit * 3 + 203) - 0.5f) * H * 0.7f);
				FVector2D Away = (Start - Look.LogoAt).GetSafeNormal();
				Away = (Away + FVector2D(0.0, bIce ? 0.15 : -0.35)).GetSafeNormal();
				const float Speed = 380.0f + 620.0f * Hash(Bit * 3 + 204);
				// Slowing as it goes; embers float up a little after, ice falls.
				const float Travel = Speed * Age * (1.0f - 0.55f * K);
				const FVector2D At = Start + Away * Travel + FVector2D(0.0, (bIce ? 520.0f : -90.0f) * Age * Age);
				const float Size = (bIce ? 4.0f + 6.0f * Hash(Bit + 500) : 2.5f + 4.0f * Hash(Bit + 500)) * (1.0f - 0.5f * K);
				const float Alpha = 1.0f - K * K;
				if (bIce)
				{
					// A splinter: a thin turning diamond.
					const float Turn = Hash(Bit + 600) * 6.0f + Age * (6.0f + 8.0f * Hash(Bit + 700));
					const FVector2D L = Dir(Turn) * Size, S = Dir(Turn + UE_HALF_PI) * Size * 0.35f;
					HudPoly(Bits, {At - L, At - S, At + L, At + S}, SolidFill(WithAlpha(Hash(Bit + 800) > 0.4f ? Frost : FLinearColor::White, Alpha)), 1);
				}
				else
				{
					Bits.Disc(At, Size * 2.4f, WithAlpha(Ember, Alpha * 0.3f));
					HudAbove(Bits, 1).Disc(At, Size, WithAlpha(K < 0.4f ? FLinearColor(1.0f, 0.95f, 0.7f, 1.0f) : Flame, Alpha));
				}
			}
		}

		// ---- The ball coming in (gone into the logo as it lands).
		if (!bLanded && Time > BallStart)
		{
			const FFlight Flight{BallHome + FVector2D(-1.05f * W, 0.6f * H), BallHome + FVector2D(0.55f * W, -0.62f * H), BallHome, BallR};
			const float U = FlightU(Time);
			const FVector2D At = Flight.At(U);
			const float R = Flight.Radius(U);
			// The held breath before it lands: lines rushing in on it.
			const float Hold = Window(Time, BallStart + (ImpactAt - BallStart) * 0.6f, 0.08f) * (1.0f - Window(Time, ImpactAt - 0.04f, 0.04f));
			if (Hold > 0.0f)
			{
				const FPainter Lines{Design, Elements, Layer + 18, Hold};
				for (int32 Line = 0; Line < 26; ++Line)
				{
					const float A = UE_TWO_PI * Hash(Line + 900);
					const float Run = FMath::Fmod(Time * 2.6f + Hash(Line + 950), 1.0f);
					const float Far = FMath::Lerp(900.0f, 140.0f, Run);
					const float Len = 80.0f + 160.0f * Hash(Line + 990);
					Lines.Line(At + Dir(A) * Far, At + Dir(A) * (Far + Len), WithAlpha(FLinearColor::White, 0.35f * (1.0f - Run)), 2.0f + 2.0f * Hash(Line + 1000));
				}
			}
			// The trail: two ribbons, red and blue, twisting round each other behind it, and a white core.
			const FPainter Trail{Design, Elements, Layer + 20};
			constexpr int32 Samples = 26;
			for (int32 Ribbon = 0; Ribbon < 2; ++Ribbon)
			{
				const FLinearColor Colour = Ribbon == 0 ? FLinearColor(1.0f, 0.3f, 0.1f, 1.0f) : FLinearColor(0.2f, 0.65f, 1.0f, 1.0f);
				FVector2D LastLeft = FVector2D::ZeroVector, LastRight = FVector2D::ZeroVector;
				for (int32 Step = 0; Step <= Samples; ++Step)
				{
					const float Uj = FMath::Max(0.0f, U - Step * 0.02f);
					const FVector2D C = Flight.At(Uj);
					const FVector2D Ahead = Flight.At(FMath::Min(1.0f, Uj + 0.01f)) - C;
					const FVector2D Side = FVector2D(-Ahead.Y, Ahead.X).GetSafeNormal();
					const float Rj = Flight.Radius(Uj);
					const float Fade = 1.0f - static_cast<float>(Step) / Samples;
					const float Twist = FMath::Sin(Uj * 34.0f + Ribbon * UE_PI);
					const FVector2D Mid = C + Side * Twist * Rj * 0.7f;
					const float Half = Rj * (0.18f + 0.22f * FMath::Abs(FMath::Cos(Uj * 34.0f))) * Fade;
					const FVector2D Left = Mid + Side * Half, Right = Mid - Side * Half;
					if (Step > 0)
					{
						HudPoly(HudAbove(Trail, Ribbon), {LastLeft, Left, Right, LastRight}, SolidFill(WithAlpha(Colour, 0.8f * Fade)), 1);
					}
					LastLeft = Left;
					LastRight = Right;
				}
			}
			for (int32 Step = 1; Step <= 10; ++Step)
			{
				const float Uj = FMath::Max(0.0f, U - Step * 0.015f);
				const float Fade = 1.0f - Step / 11.0f;
				HudAbove(Trail, 2).Disc(Flight.At(Uj), Flight.Radius(Uj) * 0.55f * Fade, WithAlpha(FLinearColor::White, 0.18f * Fade));
			}
			// Bits left along its way, drifting off.
			for (int32 Bit = 0; Bit < 36; ++Bit)
			{
				const float Born = BallStart + Bit * 0.022f;
				const float Age = Time - Born;
				if (Age <= 0.0f || Age > 0.55f)
				{
					continue;
				}
				const FVector2D From = Flight.At(FlightU(Born));
				const FVector2D Away = Dir(UE_TWO_PI * Hash(Bit + 1200)) * (40.0f + 70.0f * Hash(Bit + 1250)) * Age;
				const float K = Age / 0.55f;
				HudAbove(Trail, 3).Disc(From + Away, (1.5f + 2.5f * Hash(Bit + 1300)) * (1.0f - K), WithAlpha(Bit % 2 ? Frost : Flame, 0.85f * (1.0f - K)));
			}
			// A glow round the ball, then the ball turning (it ends facing as the logo's ball does).
			const FPainter Ball{Design, Elements, Layer + 24};
			Ball.Disc(At, R * 1.6f, WithAlpha(FLinearColor(0.6f, 0.8f, 1.0f, 1.0f), 0.16f));
			const float Left = 1.0f - U;
			PaintBall(HudAbove(Ball, 1), At, R, Left * 19.0f, Left * 5.0f);
		}

		// (No rings rippling out: 2026-11-26, the user. The impact frames below carry the blow.)

		// ---- PRESS START: its bars running out from the middle (a spark at each tip), then the words, breathing.
		const float BarsOut = ChaosImpactEase::Out(Window(Time, PromptAt, 0.3f));
		if (BarsOut > 0.0f)
		{
			const FGeometry Prompt = Look.bUpright ? MakeSkewed(Design, 170, 1200, 560, 70, -0.25f) : MakeSkewed(Design, 520, 716, 560, 70, -0.25f);
			const FPainter Row{Prompt, Elements, Layer + 40};
			Row.Box(280.0f - 260.0f * BarsOut, 28, 80, 12, Ice);
			Row.Box(200.0f + 260.0f * BarsOut, 28, 80, 12, Fire);
			if (BarsOut < 1.0f)
			{
				const float Tip = 1.0f - BarsOut;
				Row.Disc(FVector2D(280.0f - 260.0f * BarsOut, 34.0f), 7.0f * Tip + 2.0f, WithAlpha(FLinearColor::White, Tip));
				Row.Disc(FVector2D(280.0f + 260.0f * BarsOut, 34.0f), 7.0f * Tip + 2.0f, WithAlpha(FLinearColor::White, Tip));
			}
			const float Words = ChaosImpactEase::Out(Window(Time, PromptAt + 0.18f, 0.3f));
			const float Glow = 0.55f + 0.45f * (0.5f + 0.5f * FMath::Cos((Time - PromptAt) * 2.6f));
			HudAbove(Row, 1).Text(Look.bTouch ? TEXT("TAP TO START") : TEXT("PRESS START"), 280, 4, 44, WithAlpha(Paper, Words * Glow), ETextAlign::Center);
		}

		// ---- The flash of the landing, over everything.
		// ---- The impact frames (as a cartoon's): first the screen black, only the logo and the cracks white; then turned
		// over, the screen white and the logo dark; then the colours, the white fading.
		if (bLanded && Since < 0.06f)
		{
			FPainter{Design, Elements, Layer + 5}.Box(-2000.0f, -2000.0f, 6000.0f, 6000.0f, WithAlpha(Ink, 0.94f));
		}
		else if (bLanded && Since < 0.11f)
		{
			FPainter{Design, Elements, Layer + 60}.Box(-2000.0f, -2000.0f, 6000.0f, 6000.0f, FLinearColor::White);
			Picture(Design, Elements, Layer + 61, Look.White, LogoMin, LogoSize, Ink);
		}
		else if (bLanded && Since < 0.24f)
		{
			FPainter{Design, Elements, Layer + 60}.Box(-2000.0f, -2000.0f, 6000.0f, 6000.0f,
				WithAlpha(FLinearColor::White, 0.75f * (1.0f - Window(Since, 0.11f, 0.13f))));
		}
		return Layer + 70;
	}

	void PlaySounds(const UObject* WorldContext, const float From, const float To)
	{
		const auto Crossed = [From, To](const float At) { return From < At && To >= At; };
		if (Crossed(ImpactAt + 0.04f))
		{
			ChaosImpactSfx::Play2D(WorldContext, EChaosImpactSfx::TitleOpen);
		}
		if (Crossed(ImpactAt - 0.68f))
		{
			ChaosImpactSfx::Play2D(WorldContext, EChaosImpactSfx::TitleBallFly);
		}
		if (Crossed(ImpactAt))
		{
			ChaosImpactSfx::Play2D(WorldContext, EChaosImpactSfx::TitleImpact);
		}
		if (Crossed(PromptAt + 0.12f))
		{
			ChaosImpactSfx::Play2D(WorldContext, EChaosImpactSfx::TitlePrompt);
		}
	}
}

#include "ChaosImpactSoloTitleWidget.h"

#include "ChaosImpactHints.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactSoloTitle.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Misc/Paths.h"

void UChaosImpactSoloTitleWidget::SetTitle(AChaosImpactSoloTitle* InTitle)
{
	Title = InTitle;
}

namespace
{
	// The plan: 1600 x 900, or (スマホ版, upright) 900 x 1600 with the files under each other.
	constexpr float CardGap = 40.0f;

	FVector2D PlanSize(const bool bUpright)
	{
		return bUpright ? FVector2D(900.0, 1600.0) : FVector2D(1600.0, 900.0);
	}

	FVector2D CardSize(const bool bUpright)
	{
		return bUpright ? FVector2D(780.0, 268.0) : FVector2D(400.0, 290.0);
	}

	FVector2D CardPlan(const int32 Index, const bool bUpright)
	{
		if (bUpright)
		{
			return FVector2D(60.0, 560.0 + Index * (268.0 + 34.0));
		}
		const float Left = (1600.0f - (400.0f * 3.0f + CardGap * 2.0f)) * 0.5f;
		return FVector2D(Left + Index * (400.0f + CardGap), 505.0f);
	}
}

bool UChaosImpactSoloTitleWidget::IsPhone()
{
#if PLATFORM_ANDROID || PLATFORM_IOS
	return true;
#else
	static const bool bTouch = FParse::Param(FCommandLine::Get(), TEXT("CITouch"));
	return bTouch;
#endif
}

bool UChaosImpactSoloTitleWidget::IsUpright(const FVector2D& Size)
{
	return IsPhone() && Size.Y > Size.X;
}

float UChaosImpactSoloTitleWidget::PlanScale(const FVector2D& Size)
{
	const FVector2D Plan = PlanSize(IsUpright(Size));
	return static_cast<float>(FMath::Max(0.1, FMath::Min(Size.X / Plan.X, Size.Y / Plan.Y)));
}

FVector2D UChaosImpactSoloTitleWidget::PlanOrigin(const FVector2D& Size)
{
	const float S = PlanScale(Size);
	const FVector2D Plan = PlanSize(IsUpright(Size));
	return FVector2D((Size.X - Plan.X * S) * 0.5, (Size.Y - Plan.Y * S) * 0.5);
}

FBox2D UChaosImpactSoloTitleWidget::CardRect(const FVector2D& Size, const int32 Index)
{
	const float S = PlanScale(Size);
	const bool bUpright = IsUpright(Size);
	const FVector2D O = PlanOrigin(Size) + CardPlan(Index, bUpright) * S;
	return FBox2D(O, O + CardSize(bUpright) * S);
}

FBox2D UChaosImpactSoloTitleWidget::EraseRect(const FVector2D& Size, const int32 Index)
{
	const float S = PlanScale(Size);
	const bool bUpright = IsUpright(Size);
	const FVector2D Card = CardSize(bUpright);
	const FVector2D O = PlanOrigin(Size) + (CardPlan(Index, bUpright) + FVector2D(Card.X - 150.0, Card.Y - 60.0)) * S;
	return FBox2D(O, O + FVector2D(126.0f, 42.0f) * S);
}

FBox2D UChaosImpactSoloTitleWidget::AnswerRect(const FVector2D& Size, const bool bYes)
{
	const float S = PlanScale(Size);
	const bool bUpright = IsUpright(Size);
	const FVector2D O = PlanOrigin(Size) + (bUpright ? FVector2D(bYes ? 150.0f : 470.0f, 880.0f) : FVector2D(bYes ? 560.0f : 820.0f, 560.0f)) * S;
	return FBox2D(O, O + FVector2D(bUpright ? 280.0f : 220.0f, 70.0f) * S);
}

namespace
{
	/** The difficulty cards in the plan: four across (upright: two by two). */
	FBox2D DifficultyPlan(const int32 Mode, const bool bUpright)
	{
		if (bUpright)
		{
			const FVector2D O(70.0 + (Mode % 2) * 390.0, 620.0 + (Mode / 2) * 330.0);
			return FBox2D(O, O + FVector2D(370.0, 300.0));
		}
		const FVector2D O(130.0 + Mode * 345.0, 380.0);
		return FBox2D(O, O + FVector2D(320.0, 300.0));
	}
}

FBox2D UChaosImpactSoloTitleWidget::DifficultyRect(const FVector2D& Size, const int32 Mode)
{
	const float S = PlanScale(Size);
	const FBox2D Plan = DifficultyPlan(Mode, IsUpright(Size));
	const FVector2D O = PlanOrigin(Size);
	return FBox2D(O + Plan.Min * S, O + Plan.Max * S);
}

FBox2D UChaosImpactSoloTitleWidget::BackRect(const FVector2D& Size)
{
	if (!IsPhone())
	{
		return FBox2D(ForceInit);
	}
	const float S = PlanScale(Size);
	const FVector2D O = PlanOrigin(Size) + FVector2D(30.0, 28.0) * S;
	return FBox2D(O, O + FVector2D(210.0f, 64.0f) * S);
}

void UChaosImpactSoloTitleWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// The game's own logo, as the main title shows it.
	if (!LogoTexture)
	{
		LogoTexture = FImageUtils::ImportFileAsTexture2D(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("UI/TitleLogoTransparent.png")));
		if (LogoTexture)
		{
			LogoBrush.SetResourceObject(LogoTexture);
			LogoBrush.ImageSize = FVector2D(LogoTexture->GetSizeX(), LogoTexture->GetSizeY());
			LogoBrush.DrawAs = ESlateBrushDrawType::Image;
		}
	}
	// The mode's own title (Scripts/UI/make_solo_subtitle_logo.py).
	if (!SubtitleTexture)
	{
		SubtitleTexture = FImageUtils::ImportFileAsTexture2D(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("UI/SoloSubtitleLogo.png")));
		if (SubtitleTexture)
		{
			SubtitleBrush.SetResourceObject(SubtitleTexture);
			SubtitleBrush.ImageSize = FVector2D(SubtitleTexture->GetSizeX(), SubtitleTexture->GetSizeY());
			SubtitleBrush.DrawAs = ESlateBrushDrawType::Image;
		}
	}
}

namespace
{
	using namespace ChaosImpactPaint;

	// (Linear colours: these show as a deep navy.)
	const FLinearColor StGlass(0.006f, 0.008f, 0.025f, 0.86f);
	const FLinearColor StGlassOn(0.014f, 0.02f, 0.065f, 0.94f);
	const FLinearColor StSoft(0.86f, 0.89f, 1.0f, 1.0f);
	const FLinearColor StMuted(0.62f, 0.67f, 0.82f, 1.0f);
	/** Each file's own colour (its strip and its number). */
	const FLinearColor StFileColours[3] = {FLinearColor(0.0f, 0.62f, 1.0f, 1.0f), FLinearColor(1.0f, 0.3f, 0.36f, 1.0f), FLinearColor(1.0f, 0.72f, 0.12f, 1.0f)};

	/** A smooth run of colour down (or across) a box. */
	void StGradient(const FPainter& P, const float X, const float Y, const float W, const float H, const FLinearColor& From, const FLinearColor& To,
		const bool bDown = true)
	{
		TArray<FSlateGradientStop> Stops;
		Stops.Add(FSlateGradientStop(FVector2f(0.0f, 0.0f), WithAlpha(From, From.A * P.Alpha)));
		Stops.Add(FSlateGradientStop(FVector2f(W, H), WithAlpha(To, To.A * P.Alpha)));
		FSlateDrawElement::MakeGradient(P.Elements, P.Layer, P.Geometry.ToPaintGeometry(FVector2f(W, H), FSlateLayoutTransform(FVector2f(X, Y))),
			MoveTemp(Stops), bDown ? Orient_Horizontal : Orient_Vertical);
	}

	/** A rounded frame: a rounded box of the line's colour with the inside drawn over it on the layer above. */
	void StFramed(const FPainter& P, const float X, const float Y, const float W, const float H, const float Radius, const FLinearColor& Line,
		const float Width, const FLinearColor& Inside)
	{
		RoundedBox(P, X - Width, Y - Width, W + Width * 2.0f, H + Width * 2.0f, Radius + Width, Line);
		RoundedBox(HudAbove(P, 1), X, Y, W, H, Radius, Inside);
	}

	/** Text with a soft dark shadow under it (readable over the bright sky without a heavy outline). */
	void StText(const FPainter& P, const FString& Value, const float X, const float Y, const float Size, const FLinearColor& Color,
		const ETextAlign Align = ETextAlign::Center, const FName Face = TEXT("Black"))
	{
		FPainter{P.Geometry, P.Elements, P.Layer, P.Alpha * 0.55f}.Text(Value, X + Size * 0.05f, Y + Size * 0.07f, Size, FLinearColor(0.02f, 0.01f, 0.06f, 1.0f), Align, Face);
		HudAbove(P, 1).Text(Value, X, Y, Size, Color, Align, Face);
	}

	/** Words between two bars (the main title's PRESS START): ice on the left, fire on the right. */
	void StBarred(const FPainter& P, const FString& Value, const float X, const float Y, const float Size, const FLinearColor& Color, const float Bar)
	{
		const float Half = HudMeasure(Value, Size, TEXT("BlackItalic")) * 0.5f;
		const float MidY = Y + Size * 0.68f;
		P.Box(X - Half - 24.0f - Bar, MidY - 3.0f, Bar, 7.0f, Ice);
		P.Box(X + Half + 24.0f, MidY - 3.0f, Bar, 7.0f, Fire);
		StText(P, Value, X, Y, Size, Color, ETextAlign::Center, TEXT("BlackItalic"));
	}
}

int32 UChaosImpactSoloTitleWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, const int32 LayerId, const FWidgetStyle& InWidgetStyle, const bool bParentEnabled) const
{
	using namespace ChaosImpactPaint;
	using EStep = EChaosImpactSoloTitleStep;

	const int32 Base = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const AChaosImpactSoloTitle* T = Title.Get();
	const FVector2f Size2f = AllottedGeometry.GetLocalSize();
	if (!T || Size2f.X < 1.0f)
	{
		return Base;
	}
	const FVector2D Size(Size2f.X, Size2f.Y);
	const float S = PlanScale(Size);
	// (スマホ版: upright, the plan is 900 wide; CX is its middle.)
	const bool bUpright = IsUpright(Size);
	const bool bPhone = IsPhone();
	const float CX = bUpright ? 450.0f : 800.0f;
	const FVector2D CardDims = CardSize(bUpright);
	const float CardW = static_cast<float>(CardDims.X);
	const float CardH = static_cast<float>(CardDims.Y);
	const FVector2D Origin = PlanOrigin(Size);
	const FGeometry Plan = MakeAnchor(AllottedGeometry, static_cast<float>(Origin.X), static_cast<float>(Origin.Y), S);
	const FGeometry Whole = MakeAnchor(AllottedGeometry, 0.0f, 0.0f, 1.0f);
	const float Time = T->GetAge();
	const EStep Step = T->GetStep();
	const float StepAge = T->GetStepAge();
	// Hints in the names of what is being played with right now (the title reads the face buttons by where they are).
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(GetOwningPlayer());
	const bool bPad = ChaosImpactHints::IsPad(Device);
	const FLinearColor Dusk(0.03f, 0.02f, 0.09f, 1.0f);
	const float ToFiles = Step == EStep::Press ? 0.0f : Step == EStep::Leaving ? 1.0f : EaseOut(StepAge / 0.45f);

	// ---- The temple kept clear: only a soft darkening at the foot (the cards stand on it) and at the sides.
	{
		const FPainter Shade{Whole, OutDrawElements, Base};
		const float Foot = 0.5f + 0.1f * (1.0f - ToFiles);
		StGradient(Shade, 0.0f, Size2f.Y * Foot, Size2f.X, Size2f.Y * (1.0f - Foot) + 1.0f, WithAlpha(Dusk, 0.0f), WithAlpha(Dusk, 0.55f + 0.2f * ToFiles));
		const float Side = Size2f.X * 0.16f;
		StGradient(Shade, 0.0f, 0.0f, Side, Size2f.Y, WithAlpha(Dusk, 0.35f), WithAlpha(Dusk, 0.0f), false);
		StGradient(Shade, Size2f.X - Side, 0.0f, Side, Size2f.Y, WithAlpha(Dusk, 0.0f), WithAlpha(Dusk, 0.35f), false);
	}

	// ---- The titles, as a Conan film's poster has them: the game's logo on top and right under it, as wide, the mode's
	// own title: 革命の避球 (ホワイトボール), the dodgeball of the revolution against デットボール合衆国, read as the
	// White Ball: it goes for the president's ホワイトボールハウス (Content/UI/SoloSubtitleLogo.png, made by
	// Scripts/UI/make_solo_subtitle_logo.py). Large while waiting, smaller and higher with the files.
	{
		const float LogoIn = EaseOut((Time - 0.5f) / 1.1f);
		const auto Picture = [&](const FSlateBrush& Brush, const UTexture2D* Texture, const float Width, const float CentreY, const float Alpha,
			const int32 Layer)
		{
			const float PicH = Width * Texture->GetSizeY() / FMath::Max(1, Texture->GetSizeX());
			FSlateDrawElement::MakeBox(OutDrawElements, Layer, Plan.ToPaintGeometry(FVector2f(Width, PicH),
				FSlateLayoutTransform(FVector2f(CX - Width * 0.5f, CentreY - PicH * 0.5f))), &Brush, ESlateDrawEffect::None,
				WithAlpha(FLinearColor::White, Alpha));
			return PicH;
		};
		// The game's logo on top, nearly as wide as the title under it (as a Conan film's poster has 名探偵コナン over its title).
		const float TitleW = FMath::Lerp(bUpright ? 840.0f : 900.0f, bUpright ? 540.0f : 520.0f, ToFiles);
		const float LogoW = TitleW * 0.87f * (1.0f + 0.05f * (1.0f - LogoIn));
		const float LogoTop = FMath::Lerp(bUpright ? 260.0f : 40.0f, bUpright ? 70.0f : 16.0f, ToFiles);
		float LogoH = LogoW * 0.36f;
		if (LogoTexture)
		{
			LogoH = LogoW * LogoTexture->GetSizeY() / FMath::Max(1, LogoTexture->GetSizeX());
			Picture(LogoBrush, LogoTexture, LogoW, LogoTop + LogoH * 0.5f, LogoIn, Base + 8);
		}
		else
		{
			HudText3D(FPainter{Plan, OutDrawElements, Base + 8, LogoIn}, TEXT("カオスインパクト"), CX, LogoTop, LogoW * 0.1f, Paper, ETextAlign::Center);
		}
		// The mode's title right under it: it lands a little after (settling from slightly larger).
		const float SubIn = EaseOut((Time - 0.9f) / 0.7f);
		const float TitleIn = EaseOut((Time - 1.2f) / 0.7f);
		// (Close under it, nearly touching, as a film poster sets its title under the series logo.)
		const float TitleTop = LogoTop + LogoH - TitleW * 0.1f;
		float TitleH = TitleW * 0.45f;
		const float Shown = TitleW * (1.0f + 0.1f * (1.0f - TitleIn));
		if (SubtitleTexture)
		{
			TitleH = TitleW * SubtitleTexture->GetSizeY() / FMath::Max(1, SubtitleTexture->GetSizeX());
			Picture(SubtitleBrush, SubtitleTexture, Shown, TitleTop + TitleH * 0.5f, TitleIn, Base + 16);
		}
		else
		{
			HudText3D(FPainter{Plan, OutDrawElements, Base + 16, TitleIn}, TEXT("革命の避球"), CX, TitleTop, TitleW * 0.14f, Paper, ETextAlign::Center);
		}
		(void)SubIn;

	}

	// ---- Waiting for a press (as the main title's).
	if (Step == EStep::Press && Time > 1.6f)
	{
		const float Pulse = 0.6f + 0.4f * (0.5f + 0.5f * FMath::Sin(Time * 2.6f));
		const FPainter Press{Plan, OutDrawElements, Base + 30, EaseOut((Time - 1.6f) / 0.6f)};
		// (スマホ版: a tap, no keys named.)
		const float PressY = bUpright ? 1180.0f : 700.0f;
		StBarred(FPainter{Plan, OutDrawElements, Base + 30, Press.Alpha * Pulse}, bPhone ? TEXT("TAP TO START") : TEXT("PRESS START"), CX, PressY,
			bUpright ? 52.0f : 44.0f, Paper, 64.0f);
		if (!bPhone)
		{
			StText(Press, ChaosImpactHints::Text(Device, TEXT("{pad:{A} ボタン}{kb:クリック / Enter}")), CX, PressY + 66.0f, 17.0f, StMuted,
				ETextAlign::Center, TEXT("Bold"));
		}
	}

	// ---- The files.
	if (Step == EStep::Files || Step == EStep::ConfirmErase || Step == EStep::Leaving)
	{
		const float In = Step == EStep::Files ? EaseOut(StepAge / 0.4f) : 1.0f;
		StText(FPainter{Plan, OutDrawElements, Base + 30, In}, TEXT("ファイルをえらんでください"), CX, bUpright ? 492.0f : 440.0f, 22.0f, StSoft,
			ETextAlign::Center, TEXT("Bold"));
		for (int32 I = 0; I < 3; ++I)
		{
			const FChaosImpactSoloFileView& File = T->GetFile(I);
			const bool bPicked = I == T->GetSelected();
			const float Lift = bPicked ? -8.0f - 2.0f * FMath::Sin(Time * 3.0f) : 0.0f;
			const FVector2D C = CardPlan(I, bUpright) + FVector2D(0.0, Lift + (1.0f - EaseOut((StepAge - I * 0.06f) / 0.4f)) * 50.0f * (Step == EStep::Files ? 1.0f : 0.0f));
			const float L = static_cast<float>(C.X);
			const float Tp = static_cast<float>(C.Y);
			const float Dim = bPicked || Step != EStep::ConfirmErase ? 1.0f : 0.5f;
			const FPainter Card{Plan, OutDrawElements, Base + 40 + I * 14, In * Dim};
			const FLinearColor Own = StFileColours[I];
			// A soft light round the one picked.
			if (bPicked)
			{
				for (int32 G = 0; G < 4; ++G)
				{
					const float Out = 6.0f + G * 6.0f;
					RoundedBox(Card, L - Out, Tp - Out, CardW + Out * 2.0f, CardH + Out * 2.0f, 20.0f + Out, WithAlpha(Gold, 0.07f));
				}
			}
			StFramed(HudAbove(Card, 1), L, Tp, CardW, CardH, 18.0f, bPicked ? Gold : FLinearColor(1.0f, 1.0f, 1.0f, 0.14f), bPicked ? 3.0f : 1.5f,
				bPicked ? StGlassOn : StGlass);
			const FPainter Top = HudAbove(Card, 3);
			// Its own colour along the top, and its number large and faint in the corner.
			RoundedBox(Top, L + 22.0f, Tp + 14.0f, 54.0f, 6.0f, 3.0f, Own);
			Top.Text(FString::Printf(TEXT("%02d"), I + 1), L + CardW - 22.0f, Tp + 2.0f, 70.0f, WithAlpha(Own, 0.22f), ETextAlign::Right, TEXT("BlackItalic"));
			const FPainter Words = HudAbove(Top, 1);
			Words.Text(FString::Printf(TEXT("ファイル %d"), I + 1), L + 22.0f, Tp + 28.0f, 26.0f, Paper, ETextAlign::Left, TEXT("BlackItalic"));
			if (!File.bExists)
			{
				// NEW GAME: a ring with a cross in it, and the words.
				const FVector2D Mark(L + CardW * 0.5f, Tp + 128.0f);
				Words.Ring(Mark, 26.0f, WithAlpha(Gold, 0.9f), 3.0f);
				Words.Box(static_cast<float>(Mark.X) - 12.0f, static_cast<float>(Mark.Y) - 2.0f, 24.0f, 4.0f, Gold);
				Words.Box(static_cast<float>(Mark.X) - 2.0f, static_cast<float>(Mark.Y) - 12.0f, 4.0f, 24.0f, Gold);
				Words.Text(TEXT("NEW GAME"), L + CardW * 0.5f, Tp + 168.0f, 32.0f, FLinearColor(1.0f, 0.9f, 0.62f), ETextAlign::Center, TEXT("BlackItalic"));
				Words.Text(TEXT("はじめから冒険をはじめる"), L + CardW * 0.5f, Tp + 216.0f, 16.0f, StMuted, ETextAlign::Center, TEXT("Bold"));
				continue;
			}
			// How far it has come: the world, cleared stages and a bar, where it stands, when it was played.
			const FString World = File.Map >= 4 ? TEXT("デットボール合衆国") : TEXT("占領された世界");
			const FLinearColor WorldColour = File.Map >= 4 ? FLinearColor(1.0f, 0.6f, 0.55f) : FLinearColor(0.6f, 0.85f, 1.0f);
			Words.Text(World, L + 22.0f, Tp + 68.0f, 15.0f, WorldColour, ETextAlign::Left, TEXT("Bold"));
			// (2026-11-22) Its difficulty, at the right.
			Words.Text(FString::Printf(TEXT("難易度 %s"), ChaosImpactSolo::GetDifficultyName(File.Difficulty)), L + CardW - 22.0f, Tp + 68.0f, 15.0f,
				File.Difficulty >= ChaosImpactSolo::DifficultyHard ? FLinearColor(1.0f, 0.55f, 0.45f) : FLinearColor(0.75f, 0.9f, 1.0f), ETextAlign::Right, TEXT("Bold"));
			const float Label = HudMeasure(TEXT("クリア"), 18.0f, TEXT("Bold"));
			Words.Text(TEXT("クリア"), L + 22.0f, Tp + 106.0f, 18.0f, StMuted, ETextAlign::Left, TEXT("Bold"));
			Words.Text(FString::Printf(TEXT("%d"), File.Cleared), L + 32.0f + Label, Tp + 92.0f, 36.0f, Paper, ETextAlign::Left, TEXT("BlackItalic"));
			Words.Text(FString::Printf(TEXT("/ %d"), File.Total), L + 40.0f + Label + HudMeasure(FString::FromInt(File.Cleared), 36.0f, TEXT("BlackItalic")),
				Tp + 106.0f, 18.0f, StMuted, ETextAlign::Left, TEXT("Bold"));
			if (File.bAllClear)
			{
				Words.Text(TEXT("ALL CLEAR"), L + CardW - 22.0f, Tp + 106.0f, 18.0f, Gold, ETextAlign::Right, TEXT("BlackItalic"));
			}
			const float Fill = File.Total > 0 ? static_cast<float>(File.Cleared) / File.Total : 0.0f;
			const float BarW = CardW - 44.0f;
			RoundedBox(Words, L + 22.0f, Tp + 150.0f, BarW, 8.0f, 4.0f, FLinearColor(1.0f, 1.0f, 1.0f, 0.1f));
			if (Fill > 0.0f)
			{
				RoundedBox(HudAbove(Words, 1), L + 22.0f, Tp + 150.0f, FMath::Max(8.0f, BarW * Fill), 8.0f, 4.0f, Own);
			}
			Words.Text(File.Area, L + 22.0f, Tp + 172.0f, 14.0f, StMuted, ETextAlign::Left, TEXT("Bold"));
			Words.Text(File.Place, L + 22.0f, Tp + 192.0f, HudFit(File.Place, 21.0f, CardW - 44.0f), Paper, ETextAlign::Left, TEXT("Black"));
			Words.Text(File.LastPlayed.GetTicks() > 0 ? File.LastPlayed.ToString(TEXT("%Y/%m/%d %H:%M")) : FString(), L + 22.0f, Tp + CardH - 40.0f, 14.0f,
				StMuted, ETextAlign::Left, TEXT("Bold"));
			// Its erase button (the picked file's; スマホ版: every file's, as there is no picking before a tap).
			if ((bPicked || bPhone) && Step == EStep::Files)
			{
				const float EL = L + CardW - 150.0f;
				const float ET = Tp + CardH - 60.0f;
				const bool bHover = bPicked && T->IsEraseHovered();
				StFramed(HudAbove(Words, 2), EL, ET, 126.0f, 42.0f, 21.0f, FLinearColor(1.0f, 0.35f, 0.4f, bHover ? 1.0f : 0.7f), 1.5f,
					bHover ? FLinearColor(0.75f, 0.12f, 0.2f, 1.0f) : FLinearColor(0.2f, 0.03f, 0.08f, 0.9f));
				HudAbove(Words, 5).Text(bPhone ? FString(TEXT("けす")) : ChaosImpactHints::Text(Device, TEXT("{pad:{Y}：}けす")), EL + 63.0f, ET + 9.0f, 17.0f, Paper,
					ETextAlign::Center, TEXT("Black"));
			}
		}
		// What the buttons do (スマホ版: what to tap).
		const FString Hint = bPhone ? FString(TEXT("ファイルをタップではじめる"))
			: bPad ? ChaosImpactHints::Text(Device, TEXT("左右：えらぶ　{A}：はじめる　{Y}：けす　{B}：もどる"))
			: FString(TEXT("←→ / クリック：えらぶ　Enter / クリック：はじめる　Delete：けす　Esc：もどる"));
		StText(FPainter{Plan, OutDrawElements, Base + 90, In}, Hint, CX, bUpright ? 1500.0f : 846.0f, 16.0f, StSoft, ETextAlign::Center, TEXT("Bold"));
	}

	// ---- The question before erasing.
	if (Step == EStep::ConfirmErase)
	{
		const float In = EaseOut(StepAge / 0.25f);
		FPainter{Whole, OutDrawElements, Base + 100, In}.Box(0.0f, 0.0f, Size2f.X, Size2f.Y, FLinearColor(0.01f, 0.0f, 0.04f, 0.65f));
		const FPainter Panel{Plan, OutDrawElements, Base + 104, In};
		const float PanelDY = bUpright ? 320.0f : 0.0f;
		const float PanelHalf = bUpright ? 390.0f : 340.0f;
		StFramed(Panel, CX - PanelHalf, 320.0f + PanelDY, PanelHalf * 2.0f, 350.0f, 22.0f, FLinearColor(1.0f, 0.35f, 0.4f, 0.8f), 2.0f, StGlassOn);
		RoundedBox(HudAbove(Panel, 2), CX - 40.0f, 336.0f + PanelDY, 80.0f, 6.0f, 3.0f, Fire);
		const FChaosImpactSoloFileView& File = T->GetFile(T->GetSelected());
		const FPainter Words{Plan, OutDrawElements, Base + 110, In};
		Words.Text(FString::Printf(TEXT("ファイル %d をけしますか？"), T->GetSelected() + 1), CX, 368.0f + PanelDY, 34.0f, Paper, ETextAlign::Center, TEXT("Black"));
		Words.Text(FString::Printf(TEXT("クリア %d / %d の記録がなくなります。"), File.Cleared, File.Total), CX, 440.0f + PanelDY, 20.0f, StSoft,
			ETextAlign::Center, TEXT("Bold"));
		Words.Text(TEXT("けしたファイルはもとに戻せません。"), CX, 474.0f + PanelDY, 18.0f, FLinearColor(1.0f, 0.55f, 0.55f), ETextAlign::Center, TEXT("Bold"));
		for (const bool bYes : {true, false})
		{
			// (Where AnswerRect has them, in the plan.)
			const bool bOn = T->IsEraseYes() == bYes;
			const float X = bUpright ? (bYes ? 150.0f : 470.0f) : (bYes ? 560.0f : 820.0f);
			const float Y = bUpright ? 880.0f : 560.0f;
			const float W = bUpright ? 280.0f : 220.0f;
			const FLinearColor Accent = bYes ? Fire : Ice;
			StFramed(HudAbove(Words, 2), X, Y, W, 70.0f, 35.0f, bOn ? Accent : FLinearColor(1.0f, 1.0f, 1.0f, 0.2f), bOn ? 3.0f : 1.5f,
				bOn ? WithAlpha(Accent, 0.85f) : StGlass);
			HudAbove(Words, 5).Text(bYes ? TEXT("はい") : TEXT("いいえ"), X + W * 0.5f, Y + 16.0f, 28.0f, Paper, ETextAlign::Center, TEXT("Black"));
		}
	}

	// ---- (2026-11-22) A new file: its difficulty.
	if (Step == EStep::Difficulty || (Step == EStep::Leaving && T->GetFile(T->GetSelected()).bExists == false))
	{
		const float In = Step == EStep::Difficulty ? EaseOut(StepAge / 0.25f) : 1.0f;
		FPainter{Whole, OutDrawElements, Base + 100, In}.Box(0.0f, 0.0f, Size2f.X, Size2f.Y, FLinearColor(0.01f, 0.0f, 0.04f, 0.72f));
		const FPainter Words{Plan, OutDrawElements, Base + 110, In};
		Words.Text(FString::Printf(TEXT("ファイル %d　難易度をえらんでください"), T->GetSelected() + 1), CX, bUpright ? 470.0f : 250.0f, 34.0f, Paper,
			ETextAlign::Center, TEXT("Black"));
		Words.Text(TEXT("あとからワールドマップのメニューで変えられます"), CX, bUpright ? 530.0f : 304.0f, 18.0f, StSoft, ETextAlign::Center, TEXT("Bold"));
		static const FLinearColor Accents[] = {FLinearColor(0.4f, 0.9f, 0.55f), FLinearColor(0.35f, 0.75f, 1.0f), FLinearColor(1.0f, 0.55f, 0.25f),
			FLinearColor(1.0f, 0.2f, 0.35f)};
		for (int32 Mode = 0; Mode < 4; ++Mode)
		{
			const FBox2D R = DifficultyPlan(Mode, bUpright);
			const float X = static_cast<float>(R.Min.X), Y = static_cast<float>(R.Min.Y);
			const float W = static_cast<float>(R.GetSize().X), Hh = static_cast<float>(R.GetSize().Y);
			const bool bOn = T->GetDifficultyPick() == Mode;
			const bool bLocked = Mode == ChaosImpactSolo::DifficultyExtreme && !T->IsExtremeOpen();
			const FLinearColor Accent = bLocked ? FLinearColor(0.4f, 0.4f, 0.46f) : Accents[Mode];
			const float Lift = bOn ? -10.0f : 0.0f;
			StFramed(HudAbove(Words, 2), X, Y + Lift, W, Hh, 24.0f, bOn ? Accent : FLinearColor(1.0f, 1.0f, 1.0f, 0.22f), bOn ? 3.5f : 1.5f,
				bOn ? FLinearColor(Accent.R * 0.35f, Accent.G * 0.35f, Accent.B * 0.35f, 0.95f) : StGlass);
			const FPainter Inside = HudAbove(Words, 6);
			Inside.Text(ChaosImpactSolo::GetDifficultyName(Mode), X + W * 0.5f, Y + Lift + 34.0f, 52.0f, bLocked ? StMuted : Paper, ETextAlign::Center,
				TEXT("Black"));
			// Its stars: how hard.
			FString Stars;
			for (int32 Star = 0; Star <= Mode; ++Star)
			{
				Stars += TEXT("★");
			}
			Inside.Text(Stars, X + W * 0.5f, Y + Lift + 112.0f, 22.0f, bLocked ? StMuted : Accent, ETextAlign::Center, TEXT("Black"));
			const FString Blurb = bLocked ? FString(TEXT("ゲームをクリアすると選べる")) : FString(ChaosImpactSolo::GetDifficultyBlurb(Mode));
			// (Broken to fit the card: two or three short lines.)
			TArray<FString> Lines;
			FString Line;
			for (const TCHAR C : Blurb)
			{
				// (A full line breaks before the next letter; 、 and 。 stay on the line they end.)
				const bool bMark = C == TEXT('。') || C == TEXT('、');
				if (!bMark && !Line.IsEmpty() && HudMeasure(Line + C, 17.0f, TEXT("Bold")) > W - 46.0f)
				{
					Lines.Add(Line);
					Line.Reset();
				}
				Line.AppendChar(C);
				if (C == TEXT('。'))
				{
					Lines.Add(Line);
					Line.Reset();
				}
			}
			if (!Line.IsEmpty())
			{
				Lines.Add(Line);
			}
			for (int32 L = 0; L < FMath::Min(Lines.Num(), 4); ++L)
			{
				Inside.Text(Lines[L], X + W * 0.5f, Y + Lift + 160.0f + L * 26.0f, 17.0f, bLocked ? StMuted : StSoft, ETextAlign::Center, TEXT("Bold"));
			}
			if (bLocked)
			{
				Inside.Text(TEXT("LOCK"), X + W * 0.5f, Y + Lift + Hh - 44.0f, 20.0f, StMuted, ETextAlign::Center, TEXT("BlackItalic"));
			}
		}
		const FString Hint = bPhone ? FString(TEXT("タップでえらぶ　もう一度タップではじめる"))
			: bPad ? ChaosImpactHints::Text(Device, TEXT("左右：えらぶ　{Confirm}：はじめる　{Back}：もどる"))
			: FString(TEXT("←→ / クリック：えらぶ　Enter / クリック：はじめる　Esc：もどる"));
		StText(FPainter{Plan, OutDrawElements, Base + 112, In}, Hint, CX, bUpright ? 1500.0f : 846.0f, 16.0f, StSoft, ETextAlign::Center, TEXT("Bold"));
	}

	// ---- (2026-11-22) After the first clear: what it opened, one after the other.
	if (T->GetNotice() >= 0)
	{
		const int32 Notice = T->GetNotice();
		// (The first comes up out of the dark the title opens from.)
		const float Wait = Notice == 0 ? 1.4f : 0.0f;
		const float NA = T->GetNoticeAge() - Wait;
		const float In = EaseOut(FMath::Clamp(NA / 0.4f, 0.0f, 1.0f));
		FPainter{Whole, OutDrawElements, Base + 150, FMath::Clamp((T->GetNoticeAge()) / 0.3f, 0.0f, 1.0f)}.Box(0.0f, 0.0f, Size2f.X, Size2f.Y,
			FLinearColor(0.0f, 0.0f, 0.02f, 0.86f));
		if (NA > 0.0f)
		{
			const FLinearColor Accent = Notice == 0 ? Gold : FLinearColor(1.0f, 0.22f, 0.35f);
			const float PY = bUpright ? 560.0f : 250.0f;
			const float PW = bUpright ? 820.0f : 1080.0f;
			const FPainter Panel{Plan, OutDrawElements, Base + 152, In};
			// Rays behind it, turning slowly.
			for (int32 Ray = 0; Ray < 14; ++Ray)
			{
				const float A = Ray * PI * 2.0f / 14.0f + Time * 0.25f;
				const FVector2D C(CX, PY + 190.0f);
				const FVector2D D(FMath::Cos(A), FMath::Sin(A));
				const FVector2D Sd(-D.Y, D.X);
				HudPoly(Panel, {C, C + D * 900.0f + Sd * 70.0f, C + D * 900.0f - Sd * 70.0f}, SolidFill(WithAlpha(Accent, 0.07f)), 1);
			}
			StFramed(HudAbove(Panel, 2), CX - PW * 0.5f, PY, PW, 380.0f, 28.0f, Accent, 3.0f, FLinearColor(0.04f, 0.03f, 0.1f, 0.96f));
			const FPainter Words{Plan, OutDrawElements, Base + 160, In};
			const float Pop = 1.0f + 0.25f * FMath::Max(0.0f, 1.0f - NA / 0.3f);
			Words.Text(TEXT("NEW!"), CX, PY + 30.0f, 44.0f * Pop, Accent, ETextAlign::Center, TEXT("BlackItalic"), 3.0f, Ink);
			const FString Head = Notice == 0 ? FString(TEXT("元ドッチ・ボール大統領が解放されました"))
				: FString(TEXT("難易度「カオス」が解放されました"));
			Words.Text(Head, CX, PY + 110.0f, HudFit(Head, bUpright ? 38.0f : 46.0f, PW - 80.0f, TEXT("Black")), Paper, ETextAlign::Center, TEXT("Black"), 3.0f, Ink);
			const FString Line = Notice == 0 ? FString(TEXT("キャラクター選択で使えるようになりました。"))
				: FString(TEXT("新しいファイルを作るときや、ワールドマップのメニューで選べます。"));
			Words.Text(Line, CX, PY + 196.0f, HudFit(Line, 22.0f, PW - 80.0f, TEXT("Bold")), StSoft, ETextAlign::Center, TEXT("Bold"));
			if (NA > (Notice == 0 ? 1.0f : 1.0f))
			{
				const FString Next = bPhone ? FString(TEXT("タップで次へ"))
					: bPad ? ChaosImpactHints::Text(Device, TEXT("{Confirm}：次へ")) : FString(TEXT("Enter / クリック：次へ"));
				Words.Text(Next, CX, PY + 300.0f, 18.0f, WithAlpha(StSoft, 0.6f + 0.4f * FMath::Sin(Time * 4.0f)), ETextAlign::Center, TEXT("Bold"));
			}
		}
	}

	// ---- スマホ版: もどる at the top left (a pill with an arrow).
	if (bPhone && Step != EStep::Leaving && Step != EStep::ConfirmErase)
	{
		const FPainter BackBar{Plan, OutDrawElements, Base + 90, EaseOut((Time - 1.0f) / 0.5f)};
		const float BX = 30.0f;
		const float BY = 28.0f;
		StFramed(BackBar, BX, BY, 210.0f, 64.0f, 32.0f, FLinearColor(1.0f, 1.0f, 1.0f, 0.25f), 1.5f, StGlass);
		const FPainter Mark = HudAbove(BackBar, 3);
		Mark.Line(FVector2D(BX + 46.0f, BY + 20.0f), FVector2D(BX + 34.0f, BY + 32.0f), Paper, 5.0f);
		Mark.Line(FVector2D(BX + 34.0f, BY + 32.0f), FVector2D(BX + 46.0f, BY + 44.0f), Paper, 5.0f);
		Mark.Text(TEXT("もどる"), BX + 64.0f, BY + 14.0f, 26.0f, Paper, ETextAlign::Left, TEXT("Black"));
	}

	// ---- Coming in from the dark; going out into the light.
	{
		const FPainter Cover{Whole, OutDrawElements, Base + 200};
		const float Dark = 1.0f - FMath::Clamp(Time / 1.4f, 0.0f, 1.0f);
		Cover.Box(0.0f, 0.0f, Size2f.X, Size2f.Y, FLinearColor(0.0f, 0.0f, 0.02f, Dark));
		if (Step == EStep::Leaving)
		{
			Cover.Box(0.0f, 0.0f, Size2f.X, Size2f.Y, FLinearColor(1.0f, 0.97f, 0.9f, FMath::Clamp(StepAge / 0.8f, 0.0f, 1.0f)));
		}
	}
	return Base + 210;
}

// The world map's コースセレクト, painted (2026-11-22): a world at a time across the top (its arrows), what the picked stage
// is on the left, the world's whole map on the right with its stages pinned on it, a card for each of its five stages
// along the bottom (its own picture, its number and name, a star once cleared), and what the buttons do.
#include "ChaosImpactWorldMapWidget.h"

#include "ChaosImpactCoursePreviewData.h"
#include "ChaosImpactHints.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactWorldMap.h"
#include "Engine/Texture2D.h"

namespace
{
	/** The course select is laid out on a 1600 x 900 canvas, scaled to fit the screen and centred. */
	float CourseScale(const FVector2D& Size)
	{
		return FMath::Clamp(FMath::Min(Size.X / 1600.0, Size.Y / 900.0), 0.3, 2.0);
	}

	FVector2D CourseOrigin(const FVector2D& Size)
	{
		const float S = CourseScale(Size);
		return FVector2D(Size.X * 0.5 - 800.0 * S, Size.Y * 0.5 - 450.0 * S);
	}

	FBox2D CourseBox(const FVector2D& Size, const float X, const float Y, const float W, const float H)
	{
		const float S = CourseScale(Size);
		const FVector2D O = CourseOrigin(Size);
		return FBox2D(O + FVector2D(X, Y) * S, O + FVector2D(X + W, Y + H) * S);
	}

	constexpr float CardW = 270.0f;
	constexpr float CardH = 170.0f;
	constexpr float CardGap = 18.0f;
	constexpr float CardsX = 800.0f - (CardW * 5.0f + CardGap * 4.0f) * 0.5f;
	constexpr float CardsY = 640.0f;
	// The world's whole picture (16:9) and the panel about the stage beside it.
	constexpr float PicX = 680.0f;
	constexpr float PicY = 142.0f;
	constexpr float PicW = 820.0f;
	constexpr float PicH = 461.25f;

	/** Words broken into lines no wider than Width (Japanese: anywhere). */
	TArray<FString> WrapWords(const FString& Text, const float Size, const float Width)
	{
		TArray<FString> Lines;
		FString Line;
		for (const TCHAR C : Text)
		{
			const FString Next = Line + C;
			if (!Line.IsEmpty() && ChaosImpactPaint::HudMeasure(Next, Size, TEXT("Bold")) > Width)
			{
				// (Punctuation stays with the line before it.)
				if (C == TEXT('。') || C == TEXT('、') || C == TEXT('！') || C == TEXT('？'))
				{
					Lines.Add(Next);
					Line.Reset();
					continue;
				}
				Lines.Add(Line);
				Line = FString::Chr(C);
				continue;
			}
			Line = Next;
		}
		if (!Line.IsEmpty())
		{
			Lines.Add(Line);
		}
		return Lines;
	}

	FLinearColor Darker(const FLinearColor& C)
	{
		return FLinearColor(C.R * 0.42f, C.G * 0.42f, C.B * 0.42f, C.A);
	}

	/** Each world's own colour (its tabs, its frame). */
	FLinearColor WorldColour(const int32 World)
	{
		static const FLinearColor Colours[] = {{1.0f, 0.62f, 0.3f}, {0.62f, 0.86f, 1.0f}, {1.0f, 0.86f, 0.4f}, {0.45f, 0.8f, 1.0f},
			{1.0f, 0.38f, 0.16f}, {1.0f, 0.28f, 0.4f}};
		return Colours[FMath::Clamp(World, 1, 6) - 1];
	}
}

FBox2D UChaosImpactWorldMapWidget::PhoneCourseRect(const FVector2D& Size)
{
	const float S = HudScale(Size);
	return FBox2D(FVector2D(36.0f * S, 262.0f * S), FVector2D(316.0f * S, 334.0f * S));
}

FBox2D UChaosImpactWorldMapWidget::CourseCardRect(const FVector2D& Size, const int32 Index)
{
	return CourseBox(Size, CardsX + Index * (CardW + CardGap), CardsY, CardW, CardH);
}

FBox2D UChaosImpactWorldMapWidget::CourseArrowRect(const FVector2D& Size, const int32 Direction)
{
	return Direction < 0 ? CourseBox(Size, 440.0f, 34.0f, 84.0f, 72.0f) : CourseBox(Size, 1076.0f, 34.0f, 84.0f, 72.0f);
}

FBox2D UChaosImpactWorldMapWidget::CourseBackRect(const FVector2D& Size)
{
	return CourseBox(Size, 1360.0f, 36.0f, 200.0f, 64.0f);
}

int32 UChaosImpactWorldMapWidget::PaintCourse(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, const int32 BaseLayer) const
{
	using namespace ChaosImpactPaint;
	const AChaosImpactWorldMap* World = Map.Get();
	const UChaosImpactSoloProgress* Progress = World ? World->GetProgress() : nullptr;
	const AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	if (!World || !Progress)
	{
		return BaseLayer;
	}
	const FVector2D Size(AllottedGeometry.GetLocalSize());
	const float S = CourseScale(Size);
	const FVector2D O = CourseOrigin(Size);
	const float Time = static_cast<float>(FMath::Fmod(FPlatformTime::Seconds(), 3600.0));
	const float In = EaseOut(FMath::Clamp(World->GetCourseAge() / 0.22f, 0.0f, 1.0f));
	const int32 Shown = World->GetCourseWorld();
	const FLinearColor Tint = WorldColour(Shown);
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(PC);
	const bool bPad = ChaosImpactHints::IsPad(Device);
	const bool bPhone = UChaosImpactMenuWidget::IsPhoneBuild() && !bPad;
	const auto At = [](const float X, const float Y) { return FVector2D(X, Y); };
	// (Changing world: the picture and the cards come in from the side they were stepped to.)
	const float Slide = (1.0f - EaseOut(FMath::Clamp(World->GetCourseWorldAge() / 0.28f, 0.0f, 1.0f))) * 90.0f * World->GetCourseWorldDirection();

	// ---- The map behind, dimmed, a band of the world's colour slanting across.
	{
		const FPainter Shade{AllottedGeometry, OutDrawElements, BaseLayer + 1, In};
		HudPoly(Shade, {At(0, 0), At(Size.X, 0), At(Size.X, Size.Y), At(0, Size.Y)}, MakeFill(FLinearColor(0.02f, 0.03f, 0.08f, 0.82f),
			FLinearColor(0.01f, 0.01f, 0.03f, 0.9f)), 1);
		const FGeometry Canvas = MakeAnchor(AllottedGeometry, static_cast<float>(O.X), static_cast<float>(O.Y), S);
		const FPainter Band{Canvas, OutDrawElements, BaseLayer + 2, In * 0.5f};
		HudPoly(Band, {At(-400, 560), At(2000, 380), At(2000, 520), At(-400, 700)}, MakeFill(WithAlpha(Tint, 0.16f), WithAlpha(Tint, 0.04f)), 1);
		for (int32 I = 0; I < 14; ++I)
		{
			const float X = -300.0f + I * 150.0f + FMath::Fmod(Time * 18.0f, 150.0f);
			HudPoly(Band, {At(X, 0), At(X + 40, 0), At(X - 160, 900), At(X - 200, 900)}, SolidFill(WithAlpha(Tint, 0.035f)), 1);
		}
	}
	const FGeometry Canvas = MakeAnchor(AllottedGeometry, static_cast<float>(O.X), static_cast<float>(O.Y), S);
	const FPainter Low{Canvas, OutDrawElements, BaseLayer + 4, In};
	const FPainter Top{Canvas, OutDrawElements, BaseLayer + 12, In};

	// ---- Its name, top left.
	HudShard(Low, {At(36, 30), At(400, 22), At(388, 106), At(46, 112)}, NightFill, 3.5f, FVector2D(6.0, 7.0));
	HudShard(HudAbove(Low), {At(36, 30), At(150, 27), At(144, 44), At(39, 47)}, MakeFill(Tint, Darker(Tint)), 2.0f, FVector2D(3.0, 3.0));
	HudText3D(Top, TEXT("COURSE SELECT"), 62.0f, 42.0f, 34.0f, Paper);
	Top.Text(TEXT("コースセレクト"), 66.0f, 82.0f, 17.0f, Tint, ETextAlign::Left, TEXT("Black"), 2.0f, Navy);

	// ---- The world, between its arrows (the shoulder buttons / Q E), and a dot for each world (lit where it can be gone).
	{
		HudShard(Low, {At(470, 34), At(1130, 28), At(1122, 104), At(478, 110)}, NightFill, 3.5f, FVector2D(6.0, 7.0));
		const FChaosImpactSoloStageInfo* First = ChaosImpactSolo::FindStage((Shown - 1) * ChaosImpactSolo::StagesPerWorld + 1);
		const FString Name = FString::Printf(TEXT("W%d  %s"), Shown, First ? First->Area : TEXT(""));
		HudText3D(Top, Name, 800.0f, 40.0f, HudFit(Name, 36.0f, 520.0f, TEXT("BlackItalic")), Paper, ETextAlign::Center);
		int32 Done = 0;
		for (int32 I = 0; I < ChaosImpactSolo::StagesPerWorld; ++I)
		{
			Done += Progress->IsCleared((Shown - 1) * ChaosImpactSolo::StagesPerWorld + 1 + I) ? 1 : 0;
		}
		for (int32 W = 1; W <= ChaosImpactSolo::WorldCount; ++W)
		{
			const float X = 800.0f + (W - 3.5f) * 26.0f;
			const bool bOpen = World->IsCourseWorldOpen(W);
			const float R = W == Shown ? 8.0f : 5.5f;
			HudShard(HudAbove(Low, 2), {At(X, 94 - R), At(X + R, 94), At(X, 94 + R), At(X - R, 94)},
				W == Shown ? MakeFill(FLinearColor(1.0f, 0.93f, 0.55f), Gold) : SolidFill(bOpen ? WithAlpha(Paper, 0.85f) : FLinearColor(0.25f, 0.28f, 0.36f, 1.0f)),
				1.5f, FVector2D::ZeroVector);
		}
		Top.Text(FString::Printf(TEXT("★ %d / 5"), Done), 1060.0f, 82.0f, 15.0f, Gold, ETextAlign::Right, TEXT("Black"), 2.0f, Navy);
		for (const int32 Direction : {-1, 1})
		{
			bool bAny = false;
			for (int32 W = Shown + Direction; W >= 1 && W <= ChaosImpactSolo::WorldCount; W += Direction)
			{
				bAny |= World->IsCourseWorldOpen(W);
			}
			const float X = Direction < 0 ? 482.0f : 1118.0f;
			const float Nudge = bAny ? FMath::Sin(Time * 6.0f) * 3.0f * Direction : 0.0f;
			const FHudFill Fill = bAny ? MakeFill(FLinearColor(1.0f, 0.93f, 0.55f), Gold) : SolidFill(FLinearColor(0.25f, 0.28f, 0.36f, 1.0f));
			HudShard(HudAbove(Low, 4), {At(X + Nudge - Direction * 14.0f, 52), At(X + Nudge + Direction * 18.0f, 70), At(X + Nudge - Direction * 14.0f, 88)},
				Fill, 2.5f, FVector2D(2.0, 3.0));
			// The button that does it.
			const FString Key = bPhone ? FString() : bPad ? ChaosImpactHints::Text(Device, Direction < 0 ? TEXT("{LB}") : TEXT("{RB}"))
				: FString(Direction < 0 ? TEXT("Q") : TEXT("E"));
			Top.Text(Key, X + Direction * 34.0f, 60.0f, 15.0f, Muted, Direction < 0 ? ETextAlign::Right : ETextAlign::Left, TEXT("Black"), 2.0f, Navy);
		}
	}
	// (The phone and the mouse: back, top right.)
	if (!bPad)
	{
		HudShard(Low, {At(1362, 40), At(1560, 36), At(1552, 98), At(1368, 102)}, NightFill, 3.0f, FVector2D(4.0, 5.0));
		HudText3D(Top, TEXT("もどる"), 1460.0f, 50.0f, 28.0f, Paper, ETextAlign::Center);
	}

	const int32 First = (Shown - 1) * ChaosImpactSolo::StagesPerWorld + 1;
	const int32 Picked = World->GetCourseStage();
	const FChaosImpactSoloStageInfo* Info = ChaosImpactSolo::FindStage(Picked);
	const bool bPickedOpen = World->IsCourseStageOpen(Picked);
	const bool bPickedShown = Progress->IsRevealed(Picked) || Progress->bUnlockAll;

	// ---- The picked stage: its number, its kind, its name, a line about it, its state.
	{
		const FPainter PL{Canvas, OutDrawElements, BaseLayer + 4, In};
		HudShard(PL, {At(92, 150), At(650, 142), At(642, 600), At(100, 608)}, NightFill, 3.5f, FVector2D(7.0, 8.0));
		if (Info)
		{
			const bool bBoss = Info->Kind == EChaosImpactSoloStageKind::Boss || Info->Kind == EChaosImpactSoloStageKind::Story;
			const bool bMini = Info->Kind == EChaosImpactSoloStageKind::MiniGame;
			const FHudFill KindFill = bBoss ? FireFill : bMini ? MakeFill(FLinearColor(1.0f, 0.75f, 1.0f), FLinearColor(0.55f, 0.15f, 0.8f)) : IceFill;
			const FString Kind = bBoss ? TEXT("BOSS") : bMini ? TEXT("MINI GAME") : TEXT("STAGE");
			HudShard(HudAbove(PL), {At(130, 172), At(380, 166), At(374, 196), At(126, 200)}, KindFill, 2.5f, FVector2D(3.0, 4.0));
			Top.Text(Kind, 252.0f, 172.0f, 16.0f, Navy, ETextAlign::Center, TEXT("BlackItalic"));
			HudText3D(Top, ChaosImpactSolo::GetLabel(Picked), 128.0f, 210.0f, 76.0f, bPickedOpen ? Paper : Muted, ETextAlign::Left);
			const bool bReady = !ChaosImpactSolo::GetLevelPackage(Picked).IsEmpty();
			const FString Name = !bPickedShown ? FString(TEXT("？？？")) : bReady ? FString(Info->Name) : FString(TEXT("準備中"));
			HudText3D(Top, Name, 130.0f, 310.0f, HudFit(Name, 40.0f, 490.0f, TEXT("BlackItalic")), bPickedOpen ? Paper : Muted);
			// A line about it, broken to fit.
			if (bPickedShown)
			{
				const TArray<FString> Lines = WrapWords(Info->Blurb, 19.0f, 480.0f);
				for (int32 L = 0; L < FMath::Min(Lines.Num(), 4); ++L)
				{
					Top.Text(Lines[L], 132.0f, 380.0f + L * 30.0f, 19.0f, FLinearColor(0.85f, 0.9f, 1.0f), ETextAlign::Left, TEXT("Bold"), 1.5f, Navy);
				}
			}
			// Its state.
			const bool bCleared = Progress->IsCleared(Picked);
			const FString State = bCleared ? TEXT("★ クリア済み") : bPickedOpen ? TEXT("未クリア") : TEXT("封印中：まだ行けない");
			const FHudFill StateFill = bCleared ? MakeFill(FLinearColor(1.0f, 0.93f, 0.55f), Gold) : bPickedOpen ? FireFill
				: SolidFill(FLinearColor(0.3f, 0.32f, 0.4f, 1.0f));
			HudShard(HudAbove(PL), {At(128, 530), At(420, 524), At(414, 568), At(124, 574)}, StateFill, 2.5f, FVector2D(3.0, 4.0));
			Top.Text(State, 270.0f, 534.0f, HudFit(State, 22.0f, 270.0f, TEXT("Black")), Navy, ETextAlign::Center, TEXT("Black"));
		}
	}

	// ---- The world's whole map, the stages pinned on it (the picked one ringed, "YOU" where the player is).
	{
		const FPainter PL{Canvas, OutDrawElements, BaseLayer + 4, In};
		const float X0 = PicX + Slide;
		HudShard(PL, {At(X0 - 12, PicY - 10), At(X0 + PicW + 12, PicY - 14), At(X0 + PicW + 8, PicY + PicH + 12), At(X0 - 8, PicY + PicH + 14)},
			MakeFill(Tint, Darker(Tint)), 3.0f, FVector2D(8.0, 9.0));
		if (CourseBrushes.IsValidIndex(Shown) && CourseBrushes[Shown].GetResourceObject())
		{
			FSlateDrawElement::MakeBox(OutDrawElements, BaseLayer + 8, Canvas.ToPaintGeometry(FVector2f(PicW, PicH), FSlateLayoutTransform(FVector2f(X0, PicY))),
				&CourseBrushes[Shown], ESlateDrawEffect::None, FLinearColor(1.0f, 1.0f, 1.0f, In));
		}
		const int32 Here = World->GetCourseHere(Shown);
		for (const ChaosImpactCoursePreview::FPin& Pin : ChaosImpactCoursePreview::Pins)
		{
			if (Pin.World != Shown)
			{
				continue;
			}
			const FVector2D Spot(X0 + Pin.U * PicW, PicY + Pin.V * PicH);
			const bool bOpen = World->IsCourseStageOpen(Pin.Stage);
			const bool bDone = Progress->IsCleared(Pin.Stage);
			const bool bThis = Pin.Stage == Picked;
			const FPainter PinP{Canvas, OutDrawElements, BaseLayer + 14, In};
			if (bThis)
			{
				const float Pulse = 0.5f + 0.5f * FMath::Sin(Time * 7.0f);
				PinP.Ring(Spot, 30.0f + Pulse * 6.0f, WithAlpha(Gold, 0.95f), 4.0f);
			}
			const float R = bThis ? 20.0f : 15.0f;
			const FHudFill Tag = bDone ? MakeFill(FLinearColor(1.0f, 0.92f, 0.55f), FLinearColor(0.9f, 0.55f, 0.05f)) : bOpen ? FireFill
				: MakeFill(FLinearColor(0.6f, 0.62f, 0.68f), FLinearColor(0.25f, 0.27f, 0.32f));
			HudShard(PinP, {Spot + FVector2D(2.0, -R), Spot + FVector2D(R, 0.0), Spot + FVector2D(-2.0, R), Spot + FVector2D(-R, 0.0)}, Tag, 2.0f,
				FVector2D(2.0, 3.0));
			FPainter{Canvas, OutDrawElements, BaseLayer + 18, In}.Text(ChaosImpactSolo::GetLabel(Pin.Stage), static_cast<float>(Spot.X),
				static_cast<float>(Spot.Y) - (bThis ? 10.0f : 8.0f), bThis ? 15.0f : 12.0f, Navy, ETextAlign::Center, TEXT("Black"));
			if (Pin.Stage == Here)
			{
				const float Bob = FMath::Sin(Time * 4.0f) * 4.0f;
				const FVector2D Tip = Spot + FVector2D(0.0, -R - 6.0 + Bob);
				HudShard(FPainter{Canvas, OutDrawElements, BaseLayer + 20, In}, {Tip + FVector2D(-22.0, -28.0), Tip + FVector2D(22.0, -28.0), Tip}, IceFill, 2.5f,
					FVector2D(2.0, 3.0));
				FPainter{Canvas, OutDrawElements, BaseLayer + 24, In}.Text(TEXT("YOU"), static_cast<float>(Tip.X), static_cast<float>(Tip.Y) - 26.0f, 11.0f, Navy,
					ETextAlign::Center, TEXT("BlackItalic"));
			}
		}
	}

	// ---- The cards: each stage of the world, its own picture.
	for (int32 I = 0; I < ChaosImpactSolo::StagesPerWorld; ++I)
	{
		const int32 Stage = First + I;
		const FChaosImpactSoloStageInfo* Card = ChaosImpactSolo::FindStage(Stage);
		const bool bThis = I == World->GetCourseIndex();
		const bool bOpen = World->IsCourseStageOpen(Stage);
		const bool bSeen = Progress->IsRevealed(Stage) || Progress->bUnlockAll;
		const bool bDone = Progress->IsCleared(Stage);
		const float Lift = bThis ? -14.0f - FMath::Abs(FMath::Sin(Time * 3.0f)) * 3.0f : 0.0f;
		const float X = CardsX + I * (CardW + CardGap) + Slide * (0.6f + I * 0.12f);
		const float Y = CardsY + Lift;
		const int32 Layer = BaseLayer + 44 + (bThis ? 20 : 0);
		const FPainter CL{Canvas, OutDrawElements, Layer, In};
		HudShard(CL, {At(X - 6, Y - 4), At(X + CardW + 6, Y - 8), At(X + CardW + 4, Y + CardH + 6), At(X - 4, Y + CardH + 8)},
			bThis ? MakeFill(FLinearColor(1.0f, 0.95f, 0.55f), Gold) : NightFill, bThis ? 4.0f : 3.0f, FVector2D(6.0, 7.0));
		const int32 BrushIndex = 6 + Stage;
		const FVector2f PicSize(CardW - 12.0f, CardH - 12.0f);
		if (bSeen && CourseBrushes.IsValidIndex(BrushIndex) && CourseBrushes[BrushIndex].GetResourceObject())
		{
			FSlateDrawElement::MakeBox(OutDrawElements, Layer + 4, Canvas.ToPaintGeometry(PicSize, FSlateLayoutTransform(FVector2f(X + 6.0f, Y + 6.0f))),
				&CourseBrushes[BrushIndex], ESlateDrawEffect::None, bOpen ? FLinearColor(1.0f, 1.0f, 1.0f, In) : FLinearColor(0.35f, 0.35f, 0.42f, In));
		}
		else
		{
			FPainter{Canvas, OutDrawElements, Layer + 4, In}.Box(X + 6.0f, Y + 6.0f, PicSize.X, PicSize.Y, FLinearColor(0.06f, 0.07f, 0.12f, 1.0f));
			HudText3D(FPainter{Canvas, OutDrawElements, Layer + 6, In}, TEXT("？"), X + CardW * 0.5f, Y + 34.0f, 64.0f, Muted, ETextAlign::Center);
		}
		const FPainter CT{Canvas, OutDrawElements, Layer + 8, In};
		// Its number, top left; a star once cleared, top right; its name along the foot.
		HudShard(CT, {At(X + 2, Y + 2), At(X + 92, Y), At(X + 86, Y + 36), At(X, Y + 38)},
			bOpen ? MakeFill(Tint, Darker(Tint)) : SolidFill(FLinearColor(0.3f, 0.32f, 0.4f, 1.0f)), 2.0f, FVector2D(2.0, 3.0));
		FPainter{Canvas, OutDrawElements, Layer + 12, In}.Text(ChaosImpactSolo::GetLabel(Stage), X + 45.0f, Y + 4.0f, 22.0f, Navy, ETextAlign::Center, TEXT("BlackItalic"));
		if (bDone)
		{
			HudBurst(FPainter{Canvas, OutDrawElements, Layer + 12, In}, FVector2D(X + CardW - 26.0f, Y + 24.0f), 9.0f, 20.0f, 5,
				MakeFill(FLinearColor(1.0f, 0.95f, 0.6f), Gold), Time * 20.0f, FVector2D(1.0, 1.0), 2.0f, FVector2D(2.0, 2.0), static_cast<float>(Stage));
		}
		if (Card && Card->Kind != EChaosImpactSoloStageKind::Normal)
		{
			const bool bBoss = Card->Kind != EChaosImpactSoloStageKind::MiniGame;
			const FString Tag = bBoss ? TEXT("BOSS") : TEXT("MINI");
			HudShard(CT, {At(X + 98, Y + 6), At(X + 160, Y + 4), At(X + 156, Y + 28), At(X + 96, Y + 30)},
				bBoss ? FireFill : MakeFill(FLinearColor(1.0f, 0.75f, 1.0f), FLinearColor(0.55f, 0.15f, 0.8f)), 1.5f, FVector2D(2.0, 2.0));
			FPainter{Canvas, OutDrawElements, Layer + 12, In}.Text(Tag, X + 128.0f, Y + 7.0f, 13.0f, Navy, ETextAlign::Center, TEXT("BlackItalic"));
		}
		const FPainter Foot{Canvas, OutDrawElements, Layer + 8, In};
		Foot.Box(X + 6.0f, Y + CardH - 44.0f, CardW - 12.0f, 38.0f, FLinearColor(0.02f, 0.03f, 0.08f, 0.78f));
		const bool bReady = !ChaosImpactSolo::GetLevelPackage(Stage).IsEmpty();
		const FString Name = !bSeen ? FString(TEXT("？？？")) : !Card ? FString() : bReady ? FString(Card->Name) : FString(TEXT("準備中"));
		FPainter{Canvas, OutDrawElements, Layer + 12, In}.Text(Name, X + CardW * 0.5f, Y + CardH - 40.0f, HudFit(Name, 20.0f, CardW - 28.0f, TEXT("Black")),
			bOpen ? Paper : Muted, ETextAlign::Center, TEXT("Black"), 1.5f, Navy);
		if (!bOpen && bSeen)
		{
			FPainter{Canvas, OutDrawElements, Layer + 12, In}.Text(TEXT("封印中"), X + CardW * 0.5f, Y + 62.0f, 22.0f, Paper, ETextAlign::Center, TEXT("Black"), 2.0f, Navy);
		}
	}

	// ---- What the buttons do, bottom right.
	{
		const FString Hint = bPhone ? FString(TEXT("カードをタップ：選ぶ　もう一度タップ：移動　矢印：ワールド"))
			: bPad ? ChaosImpactHints::Text(Device, TEXT("{LStick} / {DPad}：ステージ　{LB} {RB}：ワールド　{Back}：もどる　{Confirm}：移動"))
			: FString(TEXT("←→ / A D / ホイール：ステージ　Q E：ワールド　クリック：選ぶ・移動　Esc：もどる　Enter：移動"));
		const float Width = HudFit(Hint, 18.0f, 1500.0f, TEXT("Black"));
		Top.Text(Hint, 1560.0f, 846.0f, Width, FLinearColor(0.92f, 0.94f, 1.0f, 0.95f), ETextAlign::Right, TEXT("Black"), 2.0f, Navy);
	}
	return BaseLayer + 80;
}

FBox2D UChaosImpactWorldMapWidget::DifficultyCardRect(const FVector2D& Size, const int32 Mode)
{
	return CourseBox(Size, 130.0f + Mode * 345.0f, 300.0f, 320.0f, 320.0f);
}

int32 UChaosImpactWorldMapWidget::PaintDifficultyPick(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements,
	const int32 BaseLayer) const
{
	using namespace ChaosImpactPaint;
	const AChaosImpactWorldMap* World = Map.Get();
	const AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(GetOwningPlayer());
	if (!World)
	{
		return BaseLayer;
	}
	const FVector2D Size(AllottedGeometry.GetLocalSize());
	const FVector2D O = CourseOrigin(Size);
	const float S = CourseScale(Size);
	const float In = EaseOut(FMath::Clamp(World->GetDifficultyPickAge() / 0.22f, 0.0f, 1.0f));
	const float Time = static_cast<float>(FMath::Fmod(FPlatformTime::Seconds(), 3600.0));
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(PC);
	const bool bPad = ChaosImpactHints::IsPad(Device);
	const bool bPhone = UChaosImpactMenuWidget::IsPhoneBuild() && !bPad;
	const auto At = [](const float X, const float Y) { return FVector2D(X, Y); };
	HudPoly(FPainter{AllottedGeometry, OutDrawElements, BaseLayer + 1, In}, {At(0, 0), At(Size.X, 0), At(Size.X, Size.Y), At(0, Size.Y)},
		MakeFill(FLinearColor(0.02f, 0.03f, 0.08f, 0.84f), FLinearColor(0.01f, 0.01f, 0.03f, 0.9f)), 1);
	const FGeometry Canvas = MakeAnchor(AllottedGeometry, static_cast<float>(O.X), static_cast<float>(O.Y), S);
	const FPainter Low{Canvas, OutDrawElements, BaseLayer + 4, In};
	const FPainter Top{Canvas, OutDrawElements, BaseLayer + 12, In};
	HudShard(Low, {At(36, 30), At(400, 22), At(388, 106), At(46, 112)}, NightFill, 3.5f, FVector2D(6.0, 7.0));
	HudText3D(Top, TEXT("DIFFICULTY"), 62.0f, 42.0f, 34.0f, Paper);
	Top.Text(TEXT("難易度"), 66.0f, 82.0f, 17.0f, Gold, ETextAlign::Left, TEXT("Black"), 2.0f, Navy);
	Top.Text(TEXT("難易度をえらんでください"), 800.0f, 190.0f, 32.0f, Paper, ETextAlign::Center, TEXT("Black"), 2.5f, Navy);
	Top.Text(TEXT("敵の数・強さ、ボスの体力、ミニゲームのきびしさが変わります（クリアした記録はそのまま）"), 800.0f, 238.0f, 17.0f,
		FLinearColor(0.8f, 0.86f, 1.0f), ETextAlign::Center, TEXT("Bold"), 1.5f, Navy);
	if (!bPad)
	{
		HudShard(Low, {At(1362, 40), At(1560, 36), At(1552, 98), At(1368, 102)}, NightFill, 3.0f, FVector2D(4.0, 5.0));
		HudText3D(Top, TEXT("もどる"), 1460.0f, 50.0f, 28.0f, Paper, ETextAlign::Center);
	}
	static const FLinearColor Accents[] = {FLinearColor(0.4f, 0.9f, 0.55f), FLinearColor(0.35f, 0.75f, 1.0f), FLinearColor(1.0f, 0.55f, 0.25f),
		FLinearColor(1.0f, 0.2f, 0.35f)};
	const int32 Current = World->GetProgress() ? World->GetProgress()->Difficulty : 1;
	for (int32 Mode = 0; Mode < 4; ++Mode)
	{
		const bool bOn = World->GetDifficultyPick() == Mode;
		const bool bLocked = (Mode == ChaosImpactSolo::DifficultyExtreme && !World->IsDifficultyExtremeOpen())
			|| (World->IsDifficultyFixed() && Mode != ChaosImpactSolo::DifficultyExtreme);
		const FLinearColor Accent = bLocked ? FLinearColor(0.4f, 0.4f, 0.46f, 1.0f) : Accents[Mode];
		const float X = 130.0f + Mode * 345.0f;
		const float Y = 300.0f + (bOn ? -12.0f - FMath::Abs(FMath::Sin(Time * 3.0f)) * 3.0f : 0.0f);
		const float W = 320.0f, H = 320.0f;
		const int32 Layer = BaseLayer + 20 + (bOn ? 20 : 0);
		HudShard(FPainter{Canvas, OutDrawElements, Layer, In}, {At(X - 4, Y - 2), At(X + W + 4, Y - 6), At(X + W + 2, Y + H + 4), At(X - 2, Y + H + 6)},
			bOn ? MakeFill(Accent, FLinearColor(Accent.R * 0.45f, Accent.G * 0.45f, Accent.B * 0.45f, 1.0f)) : NightFill, bOn ? 4.0f : 3.0f, FVector2D(6.0, 7.0));
		const FPainter Words{Canvas, OutDrawElements, Layer + 6, In};
		HudText3D(Words, ChaosImpactSolo::GetDifficultyName(Mode), X + W * 0.5f, Y + 28.0f, 52.0f, bLocked ? Muted : Paper, ETextAlign::Center);
		FString Stars;
		for (int32 Star = 0; Star <= Mode; ++Star)
		{
			Stars += TEXT("★");
		}
		Words.Text(Stars, X + W * 0.5f, Y + 104.0f, 22.0f, bLocked ? Muted : (bOn ? Paper : Accent), ETextAlign::Center, TEXT("Black"), 1.5f, Navy);
		const FString LockedWhy = World->IsDifficultyFixed() ? FString(TEXT("カオスのデータは、ほかの難易度に変えられない"))
			: FString(TEXT("クリア後、新しいデータを作るときだけ選べる（2周目用）"));
		const TArray<FString> Lines = WrapWords(bLocked ? LockedWhy : FString(ChaosImpactSolo::GetDifficultyBlurb(Mode)), 17.0f, W - 46.0f);
		for (int32 L = 0; L < FMath::Min(Lines.Num(), 4); ++L)
		{
			Words.Text(Lines[L], X + W * 0.5f, Y + 152.0f + L * 26.0f, 17.0f, bLocked ? Muted : Paper, ETextAlign::Center, TEXT("Bold"), 1.5f, Navy);
		}
		if (Mode == Current)
		{
			// The file's difficulty now.
			HudShard(FPainter{Canvas, OutDrawElements, Layer + 4, In}, {At(X + W * 0.5f - 62, Y + H - 50), At(X + W * 0.5f + 64, Y + H - 52),
				At(X + W * 0.5f + 60, Y + H - 20), At(X + W * 0.5f - 64, Y + H - 18)}, MakeFill(FLinearColor(1.0f, 0.93f, 0.55f), Gold), 2.0f, FVector2D(2.0, 3.0));
			FPainter{Canvas, OutDrawElements, Layer + 8, In}.Text(TEXT("いまの難易度"), X + W * 0.5f, Y + H - 47.0f, 15.0f, Navy, ETextAlign::Center, TEXT("Black"));
		}
		else if (bLocked)
		{
			Words.Text(TEXT("LOCK"), X + W * 0.5f, Y + H - 46.0f, 20.0f, Muted, ETextAlign::Center, TEXT("BlackItalic"));
		}
	}
	const FString Hint = bPhone ? FString(TEXT("タップでえらぶ　もう一度タップで決定"))
		: bPad ? ChaosImpactHints::Text(Device, TEXT("{LStick} / {DPad}：えらぶ　{Back}：もどる　{Confirm}：決定"))
		: FString(TEXT("←→ / A D：えらぶ　クリック：えらぶ・決定　Esc：もどる　Enter：決定"));
	Top.Text(Hint, 1560.0f, 846.0f, HudFit(Hint, 18.0f, 1500.0f, TEXT("Black")), FLinearColor(0.92f, 0.94f, 1.0f, 0.95f), ETextAlign::Right, TEXT("Black"),
		2.0f, Navy);
	return BaseLayer + 80;
}

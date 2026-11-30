#include "ChaosImpactPaintStudio.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Widgets/SWindow.h"
#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <commdlg.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactCharacterPreview.h"
#include "ChaosImpactCustomColour.h"
#include "ChaosImpactHints.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactPuppetComponent.h"
#include "ChaosImpactSettings.h"
#include "ChaosImpactSfx.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Input/Events.h"
#include "TextureResource.h"

namespace
{
	using namespace ChaosImpactPaint;
	using StudioTool = UChaosImpactPaintStudio::ETool;

	// Layout in the 1600 x 900 design space: the tools on the left, the model in the middle, the colours on the right.
	constexpr float StViewLeft = 312.0f;
	constexpr float StViewTop = 110.0f;
	constexpr float StViewWidth = 880.0f;
	constexpr float StViewHeight = 716.0f;
	/** The view's picture is filmed a little finer than it is shown. */
	constexpr int32 StPictureWidth = 1100;
	constexpr int32 StPictureHeight = 895;
	constexpr float StLeft = 32.0f;
	constexpr float StLeftWidth = 260.0f;
	constexpr float StRight = 1212.0f;
	constexpr float StRightWidth = 356.0f;
	constexpr float StSwatch = 23.0f;
	constexpr float StSwatchStep = 27.0f;
	constexpr float StRecent = 25.0f;
	constexpr float StRecentStep = 29.0f;
	constexpr float StBarTop = 842.0f;
	// The colours, as on the カラーエディット: the palette, or the hue ring round the saturation x brightness square with
	// H S B / R G B under it.
	constexpr float StPickerTop = 226.0f;
	constexpr float StRingOuter = 98.0f;
	constexpr float StRingWidth = 18.0f;
	constexpr float StSquareHalf = 54.0f;
	constexpr float StColourSlidersTop = 434.0f;
	constexpr float StColourSliderHeight = 26.0f;
	constexpr float StColourSliderGap = 4.0f;
	constexpr int32 StColourSliders = 6;
	/** A colour slider's track: after its letter, before its number. */
	constexpr float StTrackLeft = 28.0f;
	constexpr float StTrackRight = 64.0f;
	const TCHAR* const StColourSliderNames[StColourSliders] = {TEXT("H"), TEXT("S"), TEXT("B"), TEXT("R"), TEXT("G"), TEXT("B")};
	constexpr int32 StSliders = 3;
	const TCHAR* const StSliderNames[StSliders] = {TEXT("太さ"), TEXT("かたさ"), TEXT("こさ")};
	const TCHAR* const StToolNames[UChaosImpactPaintStudio::ToolCount] = {TEXT("ペン"), TEXT("消しゴム"), TEXT("バケツ"), TEXT("スポイト")};
	const TCHAR* const StToolKeys[UChaosImpactPaintStudio::ToolCount] = {TEXT("B"), TEXT("E"), TEXT("G"), TEXT("I")};
	const TCHAR* const StToolTips[UChaosImpactPaintStudio::ToolCount] = {
		TEXT("なぞったところに色をぬる"), TEXT("ぬった色をけす"), TEXT("つながった部分をまるごとぬる"), TEXT("ふれた色をひろう")};
	const TCHAR* const StButtonNames[4] = {TEXT("もどす"), TEXT("やりなおす"), TEXT("全部けす"), TEXT("視点リセット")};
	const TCHAR* const StLeaveNames[3] = {TEXT("完了してもどる"), TEXT("描いたものをすててもどる"), TEXT("つづける")};
	const FLinearColor StBack(0.008f, 0.012f, 0.03f, 1.0f);
	const FLinearColor StCard(0.03f, 0.07f, 0.18f, 1.0f);
	const FLinearColor StCardOn(0.06f, 0.2f, 0.5f, 1.0f);
	constexpr float MinZoom = 0.6f;
	constexpr float MaxZoom = 8.0f;

	/**
	 * スマホ版 (2026-11-18): the same tools, everything a thumb's size. Sideways: the tools down the left, the view in the
	 * middle (the recent colours under it), the colours on the right (the palette turned on its side: the hues down, pale to
	 * deep across). Upright: the view on top, the recent colours, the tools, the brush and the buttons in rows under it,
	 * the colours at the foot; 完了 and やめる by the title. The view keeps the picture's shape (1100 x 895).
	 */
	struct FStPhone
	{
		bool bUpright = false;
		FBox2D View;
		FBox2D Tools[4];
		/** A slider's track (its name above it). */
		FBox2D Tracks[3];
		FBox2D Mirror;
		FBox2D Buttons[4];
		FBox2D Finish[2];
		FBox2D Now;
		FBox2D Tabs[2];
		/** The palette's first swatch and the step between them; the palette laid out on its side (sideways) or not. */
		FVector2D SwatchAt = FVector2D::ZeroVector;
		float Swatch = 50.0f, SwatchStep = 56.0f;
		bool bPaletteOnSide = false;
		FVector2D Wheel = FVector2D::ZeroVector;
		float RingOuter = 120.0f, RingWidth = 26.0f, SquareHalf = 66.0f;
		FBox2D ColourSliders[6];
		FVector2D RecentAt = FVector2D::ZeroVector;
		float Recent = 58.0f, RecentStep = 70.0f;
		FBox2D LeaveCard;
		FBox2D Leave[3];
	};

	bool IsStPhone()
	{
		return UChaosImpactMenuWidget::IsPhoneBuild();
	}

	FStPhone MakeStPhone(const bool bUpright)
	{
		FStPhone L;
		L.bUpright = bUpright;
		const float MidX = bUpright ? 450.0f : 800.0f;
		const float MidY = bUpright ? 800.0f : 450.0f;
		L.LeaveCard = FBox2D(FVector2D(MidX - 330.0f, MidY - 200.0f), FVector2D(MidX + 330.0f, MidY + 200.0f));
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const float Top = MidY - 104.0f + Index * 100.0f;
			L.Leave[Index] = FBox2D(FVector2D(MidX - 290.0f, Top), FVector2D(MidX + 290.0f, Top + 86.0f));
		}
		if (!bUpright)
		{
			L.View = FBox2D(FVector2D(330.0f, 92.0f), FVector2D(1190.0f, 792.0f));
			for (int32 Index = 0; Index < 4; ++Index)
			{
				const FVector2D At(24.0f + (Index % 2) * 146.0f, 92.0f + (Index / 2) * 98.0f);
				L.Tools[Index] = FBox2D(At, At + FVector2D(140.0f, 88.0f));
			}
			for (int32 Index = 0; Index < 3; ++Index)
			{
				const float Top = 326.0f + Index * 70.0f;
				L.Tracks[Index] = FBox2D(FVector2D(30.0f, Top), FVector2D(304.0f, Top + 22.0f));
			}
			L.Mirror = FBox2D(FVector2D(24.0f, 512.0f), FVector2D(310.0f, 580.0f));
			for (int32 Index = 0; Index < 4; ++Index)
			{
				const FVector2D At(24.0f + (Index % 2) * 146.0f, 592.0f + (Index / 2) * 74.0f);
				L.Buttons[Index] = FBox2D(At, At + FVector2D(140.0f, 64.0f));
			}
			L.Finish[0] = FBox2D(FVector2D(24.0f, 750.0f), FVector2D(164.0f, 870.0f));
			L.Finish[1] = FBox2D(FVector2D(170.0f, 750.0f), FVector2D(310.0f, 870.0f));
			L.Now = FBox2D(FVector2D(1210.0f, 92.0f), FVector2D(1300.0f, 152.0f));
			L.Tabs[0] = FBox2D(FVector2D(1210.0f, 166.0f), FVector2D(1390.0f, 222.0f));
			L.Tabs[1] = FBox2D(FVector2D(1400.0f, 166.0f), FVector2D(1580.0f, 222.0f));
			// The palette on its side: six across (pale to deep), thirteen down (the hues).
			L.bPaletteOnSide = true;
			L.SwatchStep = 49.0f;
			L.Swatch = 44.0f;
			L.SwatchAt = FVector2D(1395.0f - (6.0f * 49.0f - 5.0f) * 0.5f, 236.0f);
			L.RingOuter = 120.0f;
			L.RingWidth = 26.0f;
			L.SquareHalf = 66.0f;
			L.Wheel = FVector2D(1395.0f, 236.0f + 124.0f);
			for (int32 Slider = 0; Slider < 6; ++Slider)
			{
				const float Top = 500.0f + Slider * 56.0f;
				L.ColourSliders[Slider] = FBox2D(FVector2D(1210.0f, Top), FVector2D(1580.0f, Top + 48.0f));
			}
			L.Recent = 58.0f;
			L.RecentStep = 70.0f;
			L.RecentAt = FVector2D(340.0f, 808.0f);
		}
		else
		{
			L.View = FBox2D(FVector2D(20.0f, 104.0f), FVector2D(880.0f, 804.0f));
			L.Finish[0] = FBox2D(FVector2D(540.0f, 16.0f), FVector2D(700.0f, 94.0f));
			L.Finish[1] = FBox2D(FVector2D(712.0f, 16.0f), FVector2D(872.0f, 94.0f));
			L.Recent = 60.0f;
			L.RecentStep = 70.0f;
			L.RecentAt = FVector2D(30.0f, 816.0f);
			const float ToolW = (860.0f - 3.0f * 12.0f) / 4.0f;
			for (int32 Index = 0; Index < 4; ++Index)
			{
				const FVector2D At(20.0f + Index * (ToolW + 12.0f), 890.0f);
				L.Tools[Index] = FBox2D(At, At + FVector2D(ToolW, 88.0f));
			}
			const float SliderW = (860.0f - 2.0f * 28.0f) / 3.0f;
			for (int32 Index = 0; Index < 3; ++Index)
			{
				const float Left = 20.0f + Index * (SliderW + 28.0f);
				L.Tracks[Index] = FBox2D(FVector2D(Left + 6.0f, 1030.0f), FVector2D(Left + SliderW - 6.0f, 1052.0f));
			}
			const float ButtonW = (860.0f - 4.0f * 10.0f) / 5.0f;
			L.Mirror = FBox2D(FVector2D(20.0f, 1078.0f), FVector2D(20.0f + ButtonW, 1150.0f));
			for (int32 Index = 0; Index < 4; ++Index)
			{
				const FVector2D At(20.0f + (Index + 1) * (ButtonW + 10.0f), 1078.0f);
				L.Buttons[Index] = FBox2D(At, At + FVector2D(ButtonW, 72.0f));
			}
			L.Now = FBox2D(FVector2D(20.0f, 1166.0f), FVector2D(110.0f, 1218.0f));
			L.Tabs[0] = FBox2D(FVector2D(540.0f, 1164.0f), FVector2D(700.0f, 1218.0f));
			L.Tabs[1] = FBox2D(FVector2D(712.0f, 1164.0f), FVector2D(872.0f, 1218.0f));
			L.bPaletteOnSide = false;
			L.SwatchStep = 62.0f;
			L.Swatch = 56.0f;
			L.SwatchAt = FVector2D(450.0f - (13.0f * 62.0f - 6.0f) * 0.5f, 1228.0f);
			L.RingOuter = 172.0f;
			L.RingWidth = 32.0f;
			L.SquareHalf = 96.0f;
			L.Wheel = FVector2D(206.0f, 1228.0f + 182.0f);
			for (int32 Slider = 0; Slider < 6; ++Slider)
			{
				const float Top = 1232.0f + Slider * 60.0f;
				L.ColourSliders[Slider] = FBox2D(FVector2D(410.0f, Top), FVector2D(880.0f, Top + 52.0f));
			}
		}
		return L;
	}

	const FStPhone& StPhone()
	{
		static const FStPhone Sideways = MakeStPhone(false);
		static const FStPhone Upright = MakeStPhone(true);
		return UChaosImpactMenuWidget::IsUprightCanvas() ? Upright : Sideways;
	}

	/** How long a first finger's stroke may be when a second lands and it is taken back (it was the start of two fingers). */
	constexpr double StrayStrokeSeconds = 0.35;

	bool StIsAny(const FKey& Key, std::initializer_list<FKey> Keys)
	{
		for (const FKey& Candidate : Keys)
		{
			if (Key == Candidate)
			{
				return true;
			}
		}
		return false;
	}

	void StRound(const FPainter& P, const FBox2D& R, const float Radius, const FLinearColor& Color)
	{
		const FVector2D S = R.GetSize();
		RoundedBox(P, static_cast<float>(R.Min.X), static_cast<float>(R.Min.Y), static_cast<float>(S.X), static_cast<float>(S.Y), Radius, Color);
	}

	void StFrame(const FPainter& P, const FBox2D& R, const FLinearColor& Color, const float Width)
	{
		const FVector2D S = R.GetSize();
		P.Outline(static_cast<float>(R.Min.X), static_cast<float>(R.Min.Y), static_cast<float>(S.X), static_cast<float>(S.Y), Color, Width);
	}

	FBox2D StGrow(const FBox2D& R, const float By)
	{
		return FBox2D(R.Min - FVector2D(By), R.Max + FVector2D(By));
	}

	/** A smooth run of colours across R (left to right, or top to bottom). */
	void StGradient(const FPainter& P, const FBox2D& R, const TArray<FLinearColor>& Colours, const bool bAcross = true)
	{
		const FVector2D Size = R.GetSize();
		if (Colours.Num() < 2 || Size.X <= 0.0 || Size.Y <= 0.0)
		{
			return;
		}
		TArray<FSlateGradientStop> Stops;
		for (int32 Index = 0; Index < Colours.Num(); ++Index)
		{
			const float T = Index / static_cast<float>(Colours.Num() - 1);
			Stops.Add(FSlateGradientStop(FVector2f(Size.X * T, Size.Y * T), WithAlpha(Colours[Index], P.Alpha * Colours[Index].A)));
		}
		FSlateDrawElement::MakeGradient(P.Elements, P.Layer,
			P.Geometry.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(R.Min))),
			MoveTemp(Stops), bAcross ? Orient_Vertical : Orient_Horizontal);
	}

	/** A label that never runs out of its width. */
	void StText(const FPainter& P, const FString& Value, const float X, const float Y, const float Size, const float Width, const FLinearColor& Color,
		const ETextAlign Align = ETextAlign::Left, const FName Face = TEXT("Bold"))
	{
		P.Text(Value, X, Y, HudFit(Value, Size, Width, Face), Color, Align, Face);
	}

	/** The tools' small pictures. */
	void StToolIcon(const FPainter& P, const StudioTool Tool, const FVector2D& C, const FLinearColor& Line, const FLinearColor& Tint)
	{
		switch (Tool)
		{
		case StudioTool::Pen:
			P.Line(C + FVector2D(-15.0, 15.0), C + FVector2D(11.0, -11.0), Line, 7.0f);
			P.Line(C + FVector2D(11.0, -11.0), C + FVector2D(16.0, -16.0), WithAlpha(Line, 0.6f), 7.0f);
			P.Disc(C + FVector2D(-15.0, 15.0), 4.5f, Tint);
			break;
		case StudioTool::Eraser:
			P.Line(C + FVector2D(-12.0, 12.0), C + FVector2D(12.0, -12.0), FLinearColor(1.0f, 0.55f, 0.65f, 1.0f), 16.0f);
			P.Line(C + FVector2D(-12.0, 12.0), C + FVector2D(-4.0, 4.0), Line, 16.0f);
			P.Line(C + FVector2D(-18.0, 18.0), C + FVector2D(8.0, 18.0), WithAlpha(Line, 0.5f), 2.0f);
			break;
		case StudioTool::Fill:
			P.Line(C + FVector2D(-13.0, -6.0), C + FVector2D(-9.0, 14.0), Line, 3.0f);
			P.Line(C + FVector2D(-9.0, 14.0), C + FVector2D(9.0, 14.0), Line, 3.0f);
			P.Line(C + FVector2D(9.0, 14.0), C + FVector2D(13.0, -6.0), Line, 3.0f);
			P.Line(C + FVector2D(-13.0, -6.0), C + FVector2D(13.0, -6.0), Line, 3.0f);
			P.Box(static_cast<float>(C.X) - 9.0f, static_cast<float>(C.Y) + 2.0f, 18.0f, 10.0f, Tint);
			P.Disc(C + FVector2D(17.0, 6.0), 4.0f, Tint);
			break;
		case StudioTool::Picker:
			P.Line(C + FVector2D(-12.0, 12.0), C + FVector2D(8.0, -8.0), Line, 4.0f);
			P.Disc(C + FVector2D(11.0, -11.0), 6.5f, Line);
			P.Disc(C + FVector2D(-13.0, 13.0), 4.5f, Tint);
			break;
		}
	}

	FLinearColor StShown(const FColor& Colour)
	{
		return FLinearColor(Colour);
	}
}

// ---- Opening and closing -----------------------------------------------------------------------------------------------

void UChaosImpactPaintStudio::Open(AChaosImpactPlayerController* InController, AChaosImpactCharacterPreview* InPreview,
	const TArray<UChaosImpactPaintLayer*>& InLayers, const FColor& StartColour, const float InStartYaw)
{
	Controller = InController;
	Preview = InPreview;
	LayerObjects.Reset();
	Layers = InLayers;
	Before.Reset();
	for (UChaosImpactPaintLayer* Layer : Layers)
	{
		LayerObjects.Add(Layer);
		Before.Add(Layer ? Layer->GetPixels() : TArray<FColor>());
	}
	bOpen = true;
	Result = EResult::None;
	bChanged = false;
	Fingers.Reset();
	TouchMode = ETouchMode::None;
	bCancelArmed = false;
	bLeaveMenu = false;
	bShapePanel = false;
	bPenDown = false;
	bPadA = false;
	Dragging = INDEX_NONE;
	bTurning = false;
	bSliding = false;
	LeftStick = RightStick = FVector2D::ZeroVector;
	ZoomIn = ZoomOut = 0.0f;
	OpenedAt = FPlatformTime::Seconds();
	NoticeAt = -100.0;
	LoadStamps();
	StampChoice = INDEX_NONE;
	Tool = ETool::Pen;
	ToolBeforePicker = ETool::Pen;
	Brush = FChaosImpactBrush();
	Brush.Radius = SizeToRadius(0.32f);
	Brush.Hardness = 0.75f;
	Brush.Opacity = 1.0f;
	Brush.bMirror = false;
	SetColour(StartColour, false);
	// The camera starts where the model was seen from on the カラーエディット (the model turned by StartYaw, seen from +Y).
	StartYaw = 90.0f - InStartYaw;
	if (Preview)
	{
		Preview->BeginPaintView(StPictureWidth, StPictureHeight);
		Surface.Build(Preview->GetModel());
		PictureBrush = FSlateBrush();
		PictureBrush.SetResourceObject(Preview->GetPicture());
		PictureBrush.ImageSize = FVector2D(StPictureWidth, StPictureHeight);
		PictureBrush.DrawAs = ESlateBrushDrawType::Image;
	}
	ResetView();
	const FBox2D View = GetViewRect();
	Cursor = View.GetCenter();
	LastMouse = Cursor;
	if (!Surface.IsBuilt())
	{
		Notify(TEXT("このキャラはペイントできません"));
	}
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiOpen);
}

UChaosImpactPaintStudio::EResult UChaosImpactPaintStudio::ConsumeResult()
{
	const EResult Was = Result;
	Result = EResult::None;
	return Was;
}

void UChaosImpactPaintStudio::Finish(const bool bKeep)
{
	if (!bOpen)
	{
		return;
	}
	if (Surface.IsStroking())
	{
		Surface.EndStroke();
	}
	if (!bKeep)
	{
		// Put back as they were.
		for (int32 Index = 0; Index < Layers.Num(); ++Index)
		{
			UChaosImpactPaintLayer* Layer = Layers[Index];
			if (Layer && Before.IsValidIndex(Index) && Before[Index].Num() == Layer->GetPixels().Num())
			{
				Layer->GetPixels() = Before[Index];
				Layer->MarkDirty(FIntRect(0, 0, ChaosImpactBodyPaint::Size, ChaosImpactBodyPaint::Size));
				Layer->Flush();
			}
		}
	}
	Surface.ForgetHistory();
	Before.Reset();
	if (Preview)
	{
		Preview->EndPaintView();
	}
	bOpen = false;
	Result = bKeep ? EResult::Done : EResult::Cancelled;
	ChaosImpactSfx::Play2D(Controller.Get(), bKeep ? EChaosImpactSfx::UiReady : EChaosImpactSfx::UiBack);
}

// ---- The brush and the colours -------------------------------------------------------------------------------------------

float UChaosImpactPaintStudio::SizeToRadius(const float Amount)
{
	// 0.4 to 36 world units, finer at the small end.
	return 0.4f * FMath::Pow(90.0f, FMath::Clamp(Amount, 0.0f, 1.0f));
}

float UChaosImpactPaintStudio::RadiusToSize(const float Radius)
{
	return FMath::Clamp(FMath::Loge(FMath::Max(Radius, 0.4f) / 0.4f) / FMath::Loge(90.0f), 0.0f, 1.0f);
}

void UChaosImpactPaintStudio::SetTool(const ETool InTool)
{
	if (InTool == ETool::Picker && Tool != ETool::Picker)
	{
		ToolBeforePicker = Tool;
	}
	Tool = InTool;
	Brush.bErase = Tool == ETool::Eraser;
}

void UChaosImpactPaintStudio::CycleTool(const int32 Direction)
{
	SetTool(static_cast<ETool>((static_cast<int32>(Tool) + Direction + ToolCount) % ToolCount));
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove);
}

void UChaosImpactPaintStudio::SetColour(const FColor& Colour, const bool bRemember)
{
	Brush.Colour = FColor(Colour.R, Colour.G, Colour.B, 255);
	SyncHSB();
	bKeepColour = false;
	if (bRemember)
	{
		if (UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get()))
		{
			Colours->AddRecent(Brush.Colour);
		}
	}
}

void UChaosImpactPaintStudio::SyncHSB()
{
	float Hue = EditHue, Saturation = 0.0f, Value = 0.0f;
	ChaosImpactCustomColour::ToHSV(Brush.Colour, Hue, Saturation, Value);
	// (A grey keeps the hue it had, and black its saturation too, as on the カラーエディット.)
	if (Saturation > 0.001f && Value > 0.001f)
	{
		EditHue = Hue;
	}
	if (Value > 0.001f)
	{
		EditSaturation = Saturation;
	}
	EditBrightness = Value;
}

void UChaosImpactPaintStudio::ApplyHSB()
{
	Brush.Colour = ChaosImpactCustomColour::FromHSV(EditHue, EditSaturation, EditBrightness);
	KeepColourLater();
	if (Tool == ETool::Eraser || Tool == ETool::Picker)
	{
		SetTool(ETool::Pen);
	}
}

void UChaosImpactPaintStudio::KeepColourNow()
{
	if (bKeepColour)
	{
		bKeepColour = false;
		if (UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get()))
		{
			Colours->AddRecent(Brush.Colour);
		}
	}
}

void UChaosImpactPaintStudio::ToggleFine()
{
	bFine = !bFine;
	if (Dragging >= 700 && Dragging < 800)
	{
		Dragging = INDEX_NONE;
	}
	SyncHSB();
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
}

int32 UChaosImpactPaintStudio::Accelerated()
{
	const double Now = FPlatformTime::Seconds();
	AdjustRun = Now - LastAdjustAt < 0.25 ? AdjustRun + 1 : 0;
	LastAdjustAt = Now;
	return AdjustRun > 24 ? 10 : AdjustRun > 8 ? 4 : 1;
}

void UChaosImpactPaintStudio::NudgeColour(const int32 Control, const int32 Columns, const int32 Rows)
{
	const int32 Steps = Accelerated();
	if (Control == 700)
	{
		// Saturation across, brightness up.
		EditSaturation = FMath::Clamp(EditSaturation + Columns * Steps * 0.01f, 0.0f, 1.0f);
		EditBrightness = FMath::Clamp(EditBrightness - Rows * Steps * 0.01f, 0.0f, 1.0f);
		ApplyHSB();
		return;
	}
	const int32 Slider = Control == 701 ? 0 : Control - 710;
	const int32 By = (Columns != 0 ? Columns : -Rows) * Steps;
	if (Slider == 0)
	{
		EditHue = FMath::Fmod(EditHue + By + 360.0f, 360.0f);
		ApplyHSB();
	}
	else if (Slider <= 2)
	{
		float& Value = Slider == 1 ? EditSaturation : EditBrightness;
		Value = FMath::Clamp(Value + By * 0.01f, 0.0f, 1.0f);
		ApplyHSB();
	}
	else if (Slider < StColourSliders)
	{
		FColor Colour = Brush.Colour;
		uint8& Channel = Slider == 3 ? Colour.R : Slider == 4 ? Colour.G : Colour.B;
		Channel = static_cast<uint8>(FMath::Clamp(Channel + By, 0, 255));
		ApplyHSB();
		// (R G B exactly as set, not through H S B and back.)
		Brush.Colour = Colour;
		SyncHSB();
	}
}

float UChaosImpactPaintStudio::GetSlider(const int32 Slider) const
{
	return Slider == 0 ? RadiusToSize(Brush.Radius) : Slider == 1 ? Brush.Hardness : (Brush.Opacity - 0.05f) / 0.95f;
}

void UChaosImpactPaintStudio::SetSlider(const int32 Slider, const float Amount)
{
	const float A = FMath::Clamp(Amount, 0.0f, 1.0f);
	if (Slider == 0)
	{
		Brush.Radius = SizeToRadius(A);
	}
	else if (Slider == 1)
	{
		Brush.Hardness = A;
	}
	else
	{
		Brush.Opacity = 0.05f + A * 0.95f;
	}
}

void UChaosImpactPaintStudio::PickSquare(const FVector2D& Point)
{
	const FBox2D R = SquareRect();
	EditSaturation = FMath::Clamp(static_cast<float>((Point.X - R.Min.X) / R.GetSize().X), 0.0f, 1.0f);
	EditBrightness = FMath::Clamp(static_cast<float>(1.0 - (Point.Y - R.Min.Y) / R.GetSize().Y), 0.0f, 1.0f);
	ApplyHSB();
}

void UChaosImpactPaintStudio::PickRing(const FVector2D& Point)
{
	const FVector2D Offset = Point - WheelCentre();
	if (Offset.SizeSquared() < 1.0)
	{
		return;
	}
	// Red to the right, round anticlockwise (as the カラーエディット's wheel); screen y runs down.
	EditHue = FMath::Fmod(FMath::RadiansToDegrees(static_cast<float>(FMath::Atan2(-Offset.Y, Offset.X))) + 360.0f, 360.0f);
	if (EditSaturation < 0.05f || EditBrightness < 0.05f)
	{
		// Choosing a hue on a grey or black: a colour of it.
		EditSaturation = FMath::Max(EditSaturation, 0.85f);
		EditBrightness = FMath::Max(EditBrightness, 0.6f);
	}
	ApplyHSB();
}

void UChaosImpactPaintStudio::PickColourSlider(const int32 Slider, const FVector2D& Point)
{
	const FBox2D R = ColourSliderRect(Slider);
	const float Track0 = static_cast<float>(R.Min.X) + (IsStPhone() ? 40.0f : StTrackLeft);
	const float Track1 = static_cast<float>(R.Max.X) - (IsStPhone() ? 74.0f : StTrackRight);
	const float Amount = FMath::Clamp(static_cast<float>((Point.X - Track0) / (Track1 - Track0)), 0.0f, 1.0f);
	if (Slider == 0) { EditHue = Amount * 359.9f; ApplyHSB(); return; }
	if (Slider == 1) { EditSaturation = Amount; ApplyHSB(); return; }
	if (Slider == 2) { EditBrightness = Amount; ApplyHSB(); return; }
	FColor Colour = Brush.Colour;
	(Slider == 3 ? Colour.R : Slider == 4 ? Colour.G : Colour.B) = static_cast<uint8>(FMath::RoundToInt(Amount * 255.0f));
	ApplyHSB();
	Brush.Colour = Colour;
	SyncHSB();
}

// ---- The view ---------------------------------------------------------------------------------------------------------

FBox2D UChaosImpactPaintStudio::GetViewRect()
{
	if (IsStPhone())
	{
		return StPhone().View;
	}
	return FBox2D(FVector2D(StViewLeft, StViewTop), FVector2D(StViewLeft + StViewWidth, StViewTop + StViewHeight));
}

void UChaosImpactPaintStudio::SetView(const float Yaw, const float Pitch, const float Zoom, const FVector2D& Pan)
{
	ViewYaw = Yaw;
	ViewPitch = FMath::Clamp(Pitch, -80.0f, 80.0f);
	ViewZoom = FMath::Clamp(Zoom, MinZoom, MaxZoom);
	ViewPan = Pan;
	ApplyView();
}

void UChaosImpactPaintStudio::ResetView()
{
	SetView(StartYaw, 8.0f, 1.0f, FVector2D::ZeroVector);
}

void UChaosImpactPaintStudio::ApplyView()
{
	ViewYaw = FMath::UnwindDegrees(ViewYaw);
	const float Reach = Surface.IsBuilt() ? static_cast<float>(Surface.GetBounds().GetExtent().Size()) : 120.0f;
	ViewPan.X = FMath::Clamp(ViewPan.X, -Reach, Reach);
	ViewPan.Y = FMath::Clamp(ViewPan.Y, -Reach, Reach);
	if (Preview)
	{
		Preview->SetPaintView(ViewYaw, ViewPitch, ViewZoom, ViewPan);
	}
}

bool UChaosImpactPaintStudio::ToPicture(const FVector2D& Point, FVector2D& OutUV) const
{
	const FBox2D View = GetViewRect();
	if (!View.IsInside(Point))
	{
		return false;
	}
	OutUV = (Point - View.Min) / View.GetSize();
	return true;
}

bool UChaosImpactPaintStudio::HitAt(const FVector2D& Point, FChaosImpactPaintSurface::FHit& OutHit, FVector& OutDirection) const
{
	FVector2D UV;
	if (!Preview || !Surface.IsBuilt() || !ToPicture(Point, UV))
	{
		return false;
	}
	FVector Origin;
	Preview->GetPictureRay(UV, Origin, OutDirection);
	return Surface.Raycast(Origin, OutDirection, OutHit);
}

FVector2D UChaosImpactPaintStudio::GetModelCentreOnScreen() const
{
	FVector2D UV(0.5, 0.5);
	if (Preview && Surface.IsBuilt())
	{
		Preview->ProjectToPicture(Surface.GetBounds().GetCenter(), UV);
	}
	const FBox2D View = GetViewRect();
	return View.Min + UV * View.GetSize();
}

void UChaosImpactPaintStudio::UpdateCursorRing()
{
	bCursorOnModel = false;
	bMirrorCursorShown = false;
	CursorRing = 0.0f;
	FChaosImpactPaintSurface::FHit Hit;
	FVector Direction;
	if (bLeaveMenu || bShapePanel || !HitAt(Cursor, Hit, Direction))
	{
		return;
	}
	bCursorOnModel = true;
	const FBox2D View = GetViewRect();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Direction).GetSafeNormal();
	FVector2D A, B;
	if (Preview->ProjectToPicture(Hit.Location, A) && Preview->ProjectToPicture(Hit.Location + Side * Brush.Radius, B))
	{
		CursorRing = static_cast<float>(((B - A) * View.GetSize()).Size());
	}
	if (Brush.bMirror && (Tool == ETool::Pen || Tool == ETool::Eraser))
	{
		FVector Mirrored;
		FVector2D UV;
		if (Surface.GetMirrorLocation(Hit, Mirrored) && Preview->ProjectToPicture(Mirrored, UV))
		{
			MirrorCursor = View.Min + UV * View.GetSize();
			bMirrorCursorShown = View.IsInside(MirrorCursor) && (MirrorCursor - Cursor).Size() > 2.0;
		}
	}
}

// ---- Drawing on the model ---------------------------------------------------------------------------------------------

void UChaosImpactPaintStudio::PaintAlong(const FVector2D& From, const FVector2D& To, const bool bFirst)
{
	if (!Surface.IsStroking())
	{
		return;
	}
	// Along the screen, a little at a time, each point found on the model (off it, the line breaks there).
	const float Step = FMath::Max(1.5f, CursorRing > 0.0f ? CursorRing * 0.3f : 3.0f);
	const float Distance = static_cast<float>((To - From).Size());
	const int32 Steps = bFirst ? 0 : FMath::Clamp(FMath::CeilToInt(Distance / Step), 1, 96);
	for (int32 Index = bFirst ? 0 : 1; Index <= Steps; ++Index)
	{
		const FVector2D At = Steps > 0 ? FMath::Lerp(From, To, Index / static_cast<double>(Steps)) : To;
		FChaosImpactPaintSurface::FHit Hit;
		FVector Direction;
		if (HitAt(At, Hit, Direction))
		{
			Surface.StrokeTo(Hit, Direction);
			bChanged = true;
		}
		else
		{
			Surface.Lift();
		}
	}
}

void UChaosImpactPaintStudio::DrawLine(const FVector2D& From, const FVector2D& To)
{
	if (!Surface.IsBuilt() || (Tool != ETool::Pen && Tool != ETool::Eraser))
	{
		return;
	}
	Surface.BeginStroke(Layers, Brush);
	PaintAlong(From, From, true);
	PaintAlong(From, To, false);
	Surface.EndStroke();
}

void UChaosImpactPaintStudio::ClickView(const FVector2D& Point)
{
	if (Tool == ETool::Pen || Tool == ETool::Eraser)
	{
		DrawLine(Point, Point);
		return;
	}
	if (Tool == ETool::Picker)
	{
		PickAt(Point);
		return;
	}
	FChaosImpactPaintSurface::FHit Hit;
	FVector Direction;
	if (HitAt(Point, Hit, Direction))
	{
		FChaosImpactBrush FillBrush = Brush;
		FillBrush.bErase = false;
		KeepColourNow();
		Surface.Fill(Layers, Hit, FillBrush);
		bChanged = true;
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
	}
}

void UChaosImpactPaintStudio::PickAt(const FVector2D& Point)
{
	FChaosImpactPaintSurface::FHit Hit;
	FVector Direction;
	FColor Picked;
	bool bPicked = HitAt(Point, Hit, Direction) && Surface.PickColour(Layers, Hit, Picked);
	FVector2D UV;
	UTextureRenderTarget2D* Picture = Preview ? Preview->GetPicture() : nullptr;
	if (!bPicked && Picture && ToPicture(Point, UV))
	{
		// Not drawn on there: the colour as it is seen.
		if (FTextureRenderTargetResource* Resource = Picture->GameThread_GetRenderTargetResource())
		{
			const int32 X = FMath::Clamp(FMath::FloorToInt(UV.X * Picture->SizeX), 0, Picture->SizeX - 1);
			const int32 Y = FMath::Clamp(FMath::FloorToInt(UV.Y * Picture->SizeY), 0, Picture->SizeY - 1);
			TArray<FColor> Pixels;
			if (Resource->ReadPixels(Pixels, FReadSurfaceDataFlags(), FIntRect(X, Y, X + 1, Y + 1)) && Pixels.Num() > 0)
			{
				Picked = Pixels[0];
				bPicked = true;
			}
		}
	}
	if (!bPicked)
	{
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
		return;
	}
	SetColour(Picked, true);
	// Back to the tool it was picked up from.
	SetTool(ToolBeforePicker == ETool::Picker ? ETool::Pen : ToolBeforePicker);
	Notify(FString::Printf(TEXT("色をひろいました #%02X%02X%02X"), Picked.R, Picked.G, Picked.B));
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
}

void UChaosImpactPaintStudio::Undo()
{
	if (Surface.IsStroking())
	{
		return;
	}
	if (!Surface.CanUndo())
	{
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
		return;
	}
	Surface.UndoStep(Layers);
	bChanged = true;
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
}

void UChaosImpactPaintStudio::Redo()
{
	if (Surface.IsStroking())
	{
		return;
	}
	if (!Surface.CanRedo())
	{
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
		return;
	}
	Surface.RedoStep(Layers);
	bChanged = true;
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
}

void UChaosImpactPaintStudio::ClearAll()
{
	if (!Surface.IsBuilt() || Surface.IsStroking())
	{
		return;
	}
	Surface.ClearAll(Layers);
	bChanged = true;
	Notify(TEXT("全部けしました（もどすで元にもどせます）"));
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiErase);
}

// ---- Pressing, dragging, letting go ------------------------------------------------------------------------------------

int32 UChaosImpactPaintStudio::HitTest(const FVector2D& Point) const
{
	if (bLeaveMenu)
	{
		for (int32 Index = 0; Index < 3; ++Index)
		{
			if (LeaveRect(Index).IsInside(Point)) { return 900 + Index; }
		}
		return INDEX_NONE;
	}
	if (bShapePanel)
	{
		// ペンの形: its own choices; anywhere else round it closes it.
		if (ShapeCloseRect().IsInside(Point)) { return 1240; }
		for (int32 Index = 0; Index < static_cast<int32>(EChaosImpactPenShape::Count); ++Index)
		{
			if (ShapeRect(Index).IsInside(Point)) { return 1200 + Index; }
		}
		for (int32 Index = 0; Index < 2; ++Index)
		{
			if (StGrow(ShapeSliderTrack(Index), 12.0f).IsInside(Point)) { return 1210 + Index; }
		}
		if (!IsStPhone() && StampFileRect().IsInside(Point)) { return 1220; }
		for (int32 Index = 0; Index < Stamps.Num() && Index < MaxStampsShown; ++Index)
		{
			if (StampRect(Index).IsInside(Point)) { return 1230 + Index; }
		}
		return ShapePanelRect().IsInside(Point) ? 1250 : 1241;
	}
	if (GetViewRect().IsInside(Point)) { return 1; }
	if (!IsStPhone() && BrushCardRect().IsInside(Point)) { return 1100; }
	for (int32 Index = 0; Index < ToolCount; ++Index)
	{
		if (ToolRect(Index).IsInside(Point)) { return 100 + Index; }
	}
	for (int32 Index = 0; Index < StSliders; ++Index)
	{
		if (StGrow(SliderTrack(Index), IsStPhone() ? 22.0f : 8.0f).IsInside(Point)) { return 200 + Index; }
	}
	if (MirrorRect().IsInside(Point)) { return 300; }
	for (int32 Index = 0; Index < 4; ++Index)
	{
		if (ButtonRect(Index).IsInside(Point)) { return 400 + Index; }
	}
	for (int32 Index = 0; Index < 2; ++Index)
	{
		if (FinishRect(Index).IsInside(Point)) { return 500 + Index; }
	}
	if (TabRect(false).IsInside(Point)) { return 720; }
	if (TabRect(true).IsInside(Point)) { return 721; }
	if (!bFine)
	{
		for (int32 Index = 0; Index < ChaosImpactCustomColour::PaletteColumns * ChaosImpactCustomColour::PaletteRows; ++Index)
		{
			if (StGrow(SwatchRect(Index), 2.0f).IsInside(Point)) { return 600 + Index; }
		}
	}
	else
	{
		if (SquareRect().IsInside(Point)) { return 700; }
		const float Distance = static_cast<float>((Point - WheelCentre()).Size());
		// (By touch a little wider: a fingertip is not a pointer.)
		const float Outer = IsStPhone() ? StPhone().RingOuter + 10.0f : StRingOuter + 3.0f;
		const float Inner = IsStPhone() ? StPhone().RingOuter - StPhone().RingWidth - 12.0f : StRingOuter - StRingWidth - 4.0f;
		if (Distance <= Outer && Distance >= Inner) { return 701; }
		for (int32 Slider = 0; Slider < StColourSliders; ++Slider)
		{
			if (ColourSliderRect(Slider).IsInside(Point)) { return 710 + Slider; }
		}
	}
	const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
	const int32 Recent = Colours ? Colours->GetRecent().Num() : 0;
	for (int32 Index = 0; Index < Recent; ++Index)
	{
		if (RecentRect(Index).IsInside(Point)) { return 800 + Index; }
	}
	return INDEX_NONE;
}

void UChaosImpactPaintStudio::Press(const FVector2D& Point, const bool bAlt)
{
	const int32 Hit = HitTest(Point);
	if (Hit != 501)
	{
		bCancelArmed = false;
	}
	// (Only the leaving menu's own: ペンの形's numbers are above them.)
	if (Hit >= 900 && Hit < 1000)
	{
		ChooseLeave(Hit - 900);
		return;
	}
	if (bLeaveMenu)
	{
		return;
	}
	if (bShapePanel)
	{
		if (Hit == 1240 || Hit == 1241)
		{
			SetShapePanel(false);
		}
		else if (Hit >= 1200 && Hit < 1200 + static_cast<int32>(EChaosImpactPenShape::Count))
		{
			const EChaosImpactPenShape Chosen = static_cast<EChaosImpactPenShape>(Hit - 1200);
			if (Chosen == EChaosImpactPenShape::Stamp && !Brush.Stamp.IsValid())
			{
				// (No picture yet: the first kept one, or the computer's files.)
				if (!Stamps.IsEmpty()) { PickStamp(0); } else if (!IsStPhone()) { ChooseStampFile(); }
				else { Notify(TEXT("スタンプにする画像がありません")); ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny); }
			}
			else
			{
				SetShape(Chosen);
			}
		}
		else if (Hit == 1210 || Hit == 1211)
		{
			Dragging = Hit;
			DragTo(Point);
		}
		else if (Hit == 1220)
		{
			ChooseStampFile();
		}
		else if (Hit >= 1230 && Hit < 1230 + MaxStampsShown)
		{
			PickStamp(Hit - 1230);
		}
		return;
	}
	if (Hit == 1100)
	{
		SetShapePanel(true);
		return;
	}
	if (Hit == 1)
	{
		if (!Surface.IsBuilt())
		{
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
			return;
		}
		if (bAlt || Tool == ETool::Picker || Tool == ETool::Fill)
		{
			if (bAlt) { PickAt(Point); } else { ClickView(Point); }
			return;
		}
		if (Tool == ETool::Pen)
		{
			KeepColourNow();
		}
		Surface.BeginStroke(Layers, Brush);
		bPenDown = true;
		LastPaintPoint = Point;
		PaintAlong(Point, Point, true);
		return;
	}
	if (Hit >= 100 && Hit < 100 + ToolCount)
	{
		SetTool(static_cast<ETool>(Hit - 100));
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiSelect);
	}
	else if (Hit >= 200 && Hit < 200 + StSliders)
	{
		Dragging = Hit;
		DragTo(Point);
	}
	else if (Hit == 300)
	{
		Brush.bMirror = !Brush.bMirror;
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
	}
	else if (Hit >= 400 && Hit < 404)
	{
		Button(Hit - 400);
	}
	else if (Hit == 500)
	{
		Finish(true);
	}
	else if (Hit == 501)
	{
		if (bChanged && !bCancelArmed)
		{
			bCancelArmed = true;
			Notify(TEXT("もう一度おすと、描いたものをすててもどります"));
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
			return;
		}
		Finish(false);
	}
	else if (Hit >= 600 && Hit < 600 + ChaosImpactCustomColour::PaletteColumns * ChaosImpactCustomColour::PaletteRows)
	{
		const int32 Index = Hit - 600;
		SetColour(ChaosImpactCustomColour::GetPaletteSwatch(Index % ChaosImpactCustomColour::PaletteColumns,
			Index / ChaosImpactCustomColour::PaletteColumns), true);
		if (Tool == ETool::Eraser || Tool == ETool::Picker)
		{
			SetTool(ETool::Pen);
		}
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
	}
	else if (IsColourControl(Hit))
	{
		Dragging = Hit;
		DragTo(Point);
	}
	else if (Hit == 720 || Hit == 721)
	{
		if (bFine != (Hit == 721))
		{
			ToggleFine();
		}
	}
	else if (Hit >= 800 && Hit < 900)
	{
		const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
		if (Colours && Colours->GetRecent().IsValidIndex(Hit - 800))
		{
			SetColour(Colours->GetRecent()[Hit - 800], false);
			if (Tool == ETool::Eraser || Tool == ETool::Picker)
			{
				SetTool(ETool::Pen);
			}
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
		}
	}
}

void UChaosImpactPaintStudio::DragTo(const FVector2D& Point)
{
	if (Dragging == 1210 || Dragging == 1211)
	{
		const FBox2D Track = ShapeSliderTrack(Dragging - 1210);
		SetShapeSlider(Dragging - 1210, static_cast<float>((Point.X - Track.Min.X) / Track.GetSize().X));
		return;
	}
	if (Dragging >= 200 && Dragging < 200 + StSliders)
	{
		const FBox2D Track = SliderTrack(Dragging - 200);
		SetSlider(Dragging - 200, static_cast<float>((Point.X - Track.Min.X) / Track.GetSize().X));
	}
	else if (Dragging == 700)
	{
		PickSquare(Point);
	}
	else if (Dragging == 701)
	{
		PickRing(Point);
	}
	else if (Dragging >= 710 && Dragging < 710 + StColourSliders)
	{
		PickColourSlider(Dragging - 710, Point);
	}
}

void UChaosImpactPaintStudio::Release()
{
	if (bPenDown)
	{
		bPenDown = false;
		Surface.EndStroke();
	}
	if (IsColourControl(Dragging))
	{
		// The colour made on the ring, the square or a slider: into the recent ones.
		KeepColourNow();
	}
	Dragging = INDEX_NONE;
}

void UChaosImpactPaintStudio::Button(const int32 Index)
{
	switch (Index)
	{
	case 0: Undo(); break;
	case 1: Redo(); break;
	case 2: ClearAll(); break;
	default:
		ResetView();
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
		break;
	}
}

void UChaosImpactPaintStudio::OpenLeaveMenu()
{
	Release();
	bLeaveMenu = true;
	LeaveChoice = 0;
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiOpen);
}

void UChaosImpactPaintStudio::ChooseLeave(const int32 Choice)
{
	bLeaveMenu = false;
	if (Choice == 0)
	{
		Finish(true);
	}
	else if (Choice == 1)
	{
		Finish(false);
	}
	else
	{
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
	}
}

void UChaosImpactPaintStudio::Notify(const FString& Text)
{
	NoticeText = Text;
	NoticeAt = FPlatformTime::Seconds();
}

// ---- Input ------------------------------------------------------------------------------------------------------------

bool UChaosImpactPaintStudio::HandleKeyDown(const FKeyEvent& Event)
{
	if (!bOpen)
	{
		return false;
	}
	const FKey Raw = Event.GetKey();
	if (Raw.IsMouseButton())
	{
		return false;
	}
	const FKey Key = ChaosImpactSettings::ToMenuKey(Raw, Event.GetInputDeviceId().GetId());
	const bool bRepeat = Event.IsRepeat();
	const bool bPad = Key.IsGamepadKey();
	if (bPad)
	{
		bPadCursor = true;
	}
	if (bLeaveMenu)
	{
		if (StIsAny(Key, {EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::W, EKeys::Gamepad_LeftStick_Up}))
		{
			LeaveChoice = (LeaveChoice + 2) % 3;
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove);
		}
		else if (StIsAny(Key, {EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::S, EKeys::Gamepad_LeftStick_Down}))
		{
			LeaveChoice = (LeaveChoice + 1) % 3;
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove);
		}
		else if (!bRepeat && StIsAny(Key, {EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar}))
		{
			ChooseLeave(LeaveChoice);
		}
		else if (!bRepeat && StIsAny(Key, {EKeys::Gamepad_FaceButton_Right, EKeys::Escape, EKeys::BackSpace, EKeys::Gamepad_Special_Right}))
		{
			ChooseLeave(2);
		}
		return true;
	}
	if (bShapePanel)
	{
		const int32 Over = HitTest(Cursor);
		if (Key == EKeys::Gamepad_FaceButton_Bottom)
		{
			if (!bRepeat && !bPadA)
			{
				bPadA = true;
				Press(Cursor, false);
			}
		}
		else if (!bRepeat && StIsAny(Key, {EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_Special_Right, EKeys::Escape, EKeys::Gamepad_LeftThumbstick})
			|| (!bRepeat && Raw == EKeys::P))
		{
			SetShapePanel(false);
		}
		else if (StIsAny(Key, {EKeys::Gamepad_DPad_Left, EKeys::Gamepad_DPad_Right, EKeys::Left, EKeys::Right}))
		{
			// A slider under the cursor (or the turn's, from the keys): a step each press.
			const int32 Slider = Over == 1211 ? 1 : 0;
			const float Step = Slider == 0 ? 5.0f / 360.0f : 0.025f;
			const bool bLess = StIsAny(Key, {EKeys::Gamepad_DPad_Left, EKeys::Left});
			SetShapeSlider(Slider, GetShapeSlider(Slider) + (bLess ? -Step : Step));
		}
		else if (!bRepeat && StIsAny(Key, {EKeys::Gamepad_LeftShoulder, EKeys::Gamepad_RightShoulder, EKeys::Up, EKeys::Down}))
		{
			// The shapes in turn.
			const int32 Count = static_cast<int32>(EChaosImpactPenShape::Count) - (Stamps.IsEmpty() && !Brush.Stamp.IsValid() ? 1 : 0);
			const int32 Way = StIsAny(Key, {EKeys::Gamepad_LeftShoulder, EKeys::Up}) ? -1 : 1;
			const EChaosImpactPenShape Next = static_cast<EChaosImpactPenShape>((static_cast<int32>(Brush.Shape) + Way + Count) % Count);
			if (Next == EChaosImpactPenShape::Stamp && !Brush.Stamp.IsValid()) { PickStamp(0); } else { SetShape(Next); }
		}
		return true;
	}
	const bool bCtrl = Event.IsControlDown();
	if (!bRepeat && (Key == EKeys::Gamepad_LeftThumbstick || (!bCtrl && Raw == EKeys::P)) && !IsStPhone())
	{
		SetShapePanel(true);
		return true;
	}
	// The controller.
	if (Key == EKeys::Gamepad_FaceButton_Bottom)
	{
		if (!bRepeat && !bPadA)
		{
			bPadA = true;
			Press(Cursor, false);
		}
	}
	else if (!bRepeat && StIsAny(Key, {EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_Special_Right, EKeys::Escape}))
	{
		OpenLeaveMenu();
	}
	else if (!bRepeat && Key == EKeys::Gamepad_FaceButton_Left) { Undo(); }
	else if (!bRepeat && Key == EKeys::Gamepad_FaceButton_Top) { Redo(); }
	else if (!bRepeat && Key == EKeys::Gamepad_LeftShoulder) { CycleTool(-1); }
	else if (!bRepeat && Key == EKeys::Gamepad_RightShoulder) { CycleTool(1); }
	else if (bPad && IsColourControl(HitTest(Cursor))
		&& StIsAny(Key, {EKeys::Gamepad_DPad_Left, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_DPad_Up, EKeys::Gamepad_DPad_Down}))
	{
		// The cursor on the ring, the square or a slider: the d-pad sets it finely (faster held down).
		const int32 Columns = Key == EKeys::Gamepad_DPad_Left ? -1 : Key == EKeys::Gamepad_DPad_Right ? 1 : 0;
		const int32 Rows = Key == EKeys::Gamepad_DPad_Up ? -1 : Key == EKeys::Gamepad_DPad_Down ? 1 : 0;
		NudgeColour(HitTest(Cursor), Columns, Rows);
	}
	else if (!bRepeat && !bCtrl && Raw == EKeys::T) { ToggleFine(); }
	else if (StIsAny(Key, {EKeys::Gamepad_DPad_Left, EKeys::LeftBracket})) { SetSlider(0, GetSlider(0) - 0.04f); }
	else if (StIsAny(Key, {EKeys::Gamepad_DPad_Right, EKeys::RightBracket})) { SetSlider(0, GetSlider(0) + 0.04f); }
	else if (Key == EKeys::Gamepad_DPad_Up) { SetSlider(2, GetSlider(2) + 0.05f); }
	else if (Key == EKeys::Gamepad_DPad_Down) { SetSlider(2, GetSlider(2) - 0.05f); }
	else if (!bRepeat && StIsAny(Key, {EKeys::Gamepad_Special_Left, EKeys::M}))
	{
		Brush.bMirror = !Brush.bMirror;
		Notify(Brush.bMirror ? TEXT("左右対称：オン") : TEXT("左右対称：オフ"));
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
	}
	else if (!bRepeat && StIsAny(Key, {EKeys::Gamepad_RightThumbstick, EKeys::Home, EKeys::F}))
	{
		ResetView();
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
	}
	// The keys.
	else if (bCtrl && Raw == EKeys::Z) { if (Event.IsShiftDown()) { Redo(); } else { Undo(); } }
	else if (bCtrl && Raw == EKeys::Y) { Redo(); }
	else if (!bRepeat && StIsAny(Raw, {EKeys::B, EKeys::One})) { SetTool(ETool::Pen); ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove); }
	else if (!bRepeat && StIsAny(Raw, {EKeys::E, EKeys::Two})) { SetTool(ETool::Eraser); ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove); }
	else if (!bRepeat && StIsAny(Raw, {EKeys::G, EKeys::Three})) { SetTool(ETool::Fill); ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove); }
	else if (!bRepeat && StIsAny(Raw, {EKeys::I, EKeys::Four})) { SetTool(ETool::Picker); ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove); }
	else if (StIsAny(Raw, {EKeys::Equals, EKeys::Add})) { SetView(ViewYaw, ViewPitch, ViewZoom * 1.15f, ViewPan); }
	else if (StIsAny(Raw, {EKeys::Hyphen, EKeys::Subtract})) { SetView(ViewYaw, ViewPitch, ViewZoom / 1.15f, ViewPan); }
	else if (StIsAny(Raw, {EKeys::Left, EKeys::A})) { SetView(ViewYaw + 8.0f, ViewPitch, ViewZoom, ViewPan); }
	else if (StIsAny(Raw, {EKeys::Right, EKeys::D})) { SetView(ViewYaw - 8.0f, ViewPitch, ViewZoom, ViewPan); }
	else if (StIsAny(Raw, {EKeys::Up, EKeys::W})) { SetView(ViewYaw, ViewPitch + 6.0f, ViewZoom, ViewPan); }
	else if (StIsAny(Raw, {EKeys::Down, EKeys::S})) { SetView(ViewYaw, ViewPitch - 6.0f, ViewZoom, ViewPan); }
	return true;
}

bool UChaosImpactPaintStudio::HandleKeyUp(const FKeyEvent& Event)
{
	if (!bOpen)
	{
		return false;
	}
	const FKey Key = ChaosImpactSettings::ToMenuKey(Event.GetKey(), Event.GetInputDeviceId().GetId());
	if (Key == EKeys::Gamepad_FaceButton_Bottom && bPadA)
	{
		bPadA = false;
		Release();
		return true;
	}
	return false;
}

bool UChaosImpactPaintStudio::HandleAnalog(const FAnalogInputEvent& Event)
{
	if (!bOpen)
	{
		return false;
	}
	const FKey Key = Event.GetKey();
	const float Value = Event.GetAnalogValue();
	if (Key == EKeys::Gamepad_LeftX) { LeftStick.X = Value; }
	else if (Key == EKeys::Gamepad_LeftY) { LeftStick.Y = Value; }
	else if (Key == EKeys::Gamepad_RightX) { RightStick.X = Value; }
	else if (Key == EKeys::Gamepad_RightY) { RightStick.Y = Value; }
	else if (Key == EKeys::Gamepad_LeftTriggerAxis) { ZoomOut = Value; }
	else if (Key == EKeys::Gamepad_RightTriggerAxis) { ZoomIn = Value; }
	else { return false; }
	if (FMath::Abs(Value) > 0.2f)
	{
		bPadCursor = true;
	}
	return true;
}

void UChaosImpactPaintStudio::HandleMouseDown(const FVector2D& Point, const FKey& Button, const bool bAlt)
{
	if (!bOpen)
	{
		return;
	}
	Cursor = Point;
	LastMouse = Point;
	bPadCursor = false;
	if (Button == EKeys::LeftMouseButton)
	{
		Press(Point, bAlt);
	}
	else if (Button == EKeys::RightMouseButton && !bLeaveMenu)
	{
		bTurning = true;
	}
	else if (Button == EKeys::MiddleMouseButton && !bLeaveMenu)
	{
		bSliding = true;
	}
}

void UChaosImpactPaintStudio::HandleMouseUp(const FVector2D& Point, const FKey& Button)
{
	if (!bOpen)
	{
		return;
	}
	if (Button == EKeys::LeftMouseButton)
	{
		Release();
	}
	else if (Button == EKeys::RightMouseButton)
	{
		bTurning = false;
	}
	else if (Button == EKeys::MiddleMouseButton)
	{
		bSliding = false;
	}
}

void UChaosImpactPaintStudio::HandleMouseMove(const FVector2D& Point)
{
	if (!bOpen)
	{
		return;
	}
	const FVector2D Delta = Point - LastMouse;
	LastMouse = Point;
	Cursor = Point;
	bPadCursor = false;
	if (bLeaveMenu)
	{
		for (int32 Index = 0; Index < 3; ++Index)
		{
			if (LeaveRect(Index).IsInside(Point)) { LeaveChoice = Index; }
		}
		return;
	}
	if (bTurning)
	{
		// (The camera goes round the model, so it goes the other way to the drag: the model turns with the hand, its near
		// side following the mouse, as on the カラーエディット.)
		SetView(ViewYaw + static_cast<float>(Delta.X) * 0.4f, ViewPitch + static_cast<float>(Delta.Y) * 0.3f, ViewZoom, ViewPan);
	}
	else if (bSliding)
	{
		const float Reach = Surface.IsBuilt() ? static_cast<float>(Surface.GetBounds().GetExtent().Size()) : 120.0f;
		const float PerPixel = Reach * 2.2f / StViewHeight / ViewZoom;
		SetView(ViewYaw, ViewPitch, ViewZoom, ViewPan + FVector2D(-Delta.X, Delta.Y) * PerPixel);
	}
	if (Dragging != INDEX_NONE)
	{
		DragTo(Point);
	}
	if (bPenDown)
	{
		PaintAlong(LastPaintPoint, Point, false);
		LastPaintPoint = Point;
	}
}

void UChaosImpactPaintStudio::HandleWheel(const FVector2D& Point, const float Delta, const bool bCtrl)
{
	if (!bOpen || bLeaveMenu || Delta == 0.0f)
	{
		return;
	}
	if (bCtrl)
	{
		SetSlider(0, GetSlider(0) + Delta * 0.04f);
		return;
	}
	if (GetViewRect().IsInside(Point))
	{
		SetView(ViewYaw, ViewPitch, ViewZoom * FMath::Pow(1.15f, Delta), ViewPan);
	}
	else if (IsColourControl(HitTest(Point)))
	{
		// On the ring or a colour slider, a step a notch (on the square, brightness).
		const int32 Notches = FMath::Clamp(FMath::RoundToInt(Delta), -10, 10);
		const int32 Control = HitTest(Point);
		NudgeColour(Control, Control == 700 ? 0 : (Notches != 0 ? Notches : (Delta > 0.0f ? 1 : -1)),
			Control == 700 ? (Delta > 0.0f ? -1 : 1) : 0);
		KeepColourLater();
	}
	else
	{
		for (int32 Index = 0; Index < StSliders; ++Index)
		{
			if (StGrow(SliderTrack(Index), 14.0f).IsInside(Point))
			{
				SetSlider(Index, GetSlider(Index) + Delta * 0.03f);
			}
		}
	}
}

// ---- Every frame ------------------------------------------------------------------------------------------------------

void UChaosImpactPaintStudio::Tick(const float DeltaSeconds)
{
	if (!bOpen)
	{
		return;
	}
	const float Step = FMath::Min(DeltaSeconds, 0.1f);
	// The controller's cursor: faster the further the stick goes, slower while drawing.
	const float Lean = static_cast<float>(LeftStick.Size());
	if (Lean > 0.15f)
	{
		const float Amount = FMath::Square((FMath::Min(Lean, 1.0f) - 0.15f) / 0.85f);
		const float Speed = (bPenDown ? 520.0f : 900.0f) * (0.12f + 0.88f * Amount);
		const FVector2D Way = FVector2D(LeftStick.X, -LeftStick.Y) / Lean;
		Cursor += Way * Speed * Step;
		Cursor.X = FMath::Clamp(Cursor.X, 0.0, 1600.0);
		Cursor.Y = FMath::Clamp(Cursor.Y, 0.0, 900.0);
		if (bLeaveMenu)
		{
			for (int32 Index = 0; Index < 3; ++Index)
			{
				if (LeaveRect(Index).IsInside(Cursor)) { LeaveChoice = Index; }
			}
		}
		if (Dragging != INDEX_NONE)
		{
			DragTo(Cursor);
		}
	}
	bool bViewMoved = false;
	if (!bLeaveMenu)
	{
		if (RightStick.Size() > 0.2f)
		{
			// (As the mouse: the model's near side goes the way the stick is pushed, as on the カラーエディット.)
			ViewYaw += static_cast<float>(RightStick.X) * 150.0f * Step;
			ViewPitch = FMath::Clamp(ViewPitch - static_cast<float>(RightStick.Y) * 100.0f * Step, -80.0f, 80.0f);
			bViewMoved = true;
		}
		const float Zooming = (ZoomIn > 0.1f ? ZoomIn : 0.0f) - (ZoomOut > 0.1f ? ZoomOut : 0.0f);
		if (Zooming != 0.0f)
		{
			ViewZoom = FMath::Clamp(ViewZoom * FMath::Exp(Zooming * 1.6f * Step), MinZoom, MaxZoom);
			bViewMoved = true;
		}
	}
	ApplyView();
	if (bPenDown && (Lean > 0.15f || bViewMoved))
	{
		// (Held still on a turning model, the pen still draws where it now is.)
		PaintAlong(LastPaintPoint, Cursor, false);
		LastPaintPoint = Cursor;
	}
	if (IsValid(Preview))
	{
		Preview->Animate(Step);
		Preview->FilmNow();
	}
	UpdateCursorRing();
}

// ---- Layout -----------------------------------------------------------------------------------------------------------

FBox2D UChaosImpactPaintStudio::ToolRect(const int32 Index)
{
	if (IsStPhone())
	{
		return StPhone().Tools[FMath::Clamp(Index, 0, 3)];
	}
	const FVector2D At(StLeft + (Index % 2) * 138.0f, 144.0f + (Index / 2) * 90.0f);
	return FBox2D(At, At + FVector2D(122.0f, 80.0f));
}

FBox2D UChaosImpactPaintStudio::SliderTrack(const int32 Index)
{
	if (IsStPhone())
	{
		return StPhone().Tracks[FMath::Clamp(Index, 0, 2)];
	}
	const float Top = 384.0f + Index * 58.0f;
	return FBox2D(FVector2D(StLeft + 4.0f, Top), FVector2D(StLeft + StLeftWidth - 4.0f, Top + 14.0f));
}

FBox2D UChaosImpactPaintStudio::MirrorRect()
{
	if (IsStPhone())
	{
		return StPhone().Mirror;
	}
	return FBox2D(FVector2D(StLeft, 548.0f), FVector2D(StLeft + StLeftWidth, 594.0f));
}

FBox2D UChaosImpactPaintStudio::ButtonRect(const int32 Index)
{
	if (IsStPhone())
	{
		return StPhone().Buttons[FMath::Clamp(Index, 0, 3)];
	}
	const FVector2D At(StLeft + (Index % 2) * 134.0f, 608.0f + (Index / 2) * 56.0f);
	return FBox2D(At, At + FVector2D(126.0f, 48.0f));
}

FBox2D UChaosImpactPaintStudio::FinishRect(const int32 Index)
{
	if (IsStPhone())
	{
		return StPhone().Finish[FMath::Clamp(Index, 0, 1)];
	}
	return Index == 0 ? FBox2D(FVector2D(StLeft, 734.0f), FVector2D(StLeft + 156.0f, 812.0f))
		: FBox2D(FVector2D(StLeft + 166.0f, 734.0f), FVector2D(StLeft + StLeftWidth, 812.0f));
}

FBox2D UChaosImpactPaintStudio::SwatchRect(const int32 Index)
{
	if (IsStPhone())
	{
		// (Sideways the palette lies on its side: its columns down, its rows across.)
		const FStPhone& L = StPhone();
		const int32 Column = Index % ChaosImpactCustomColour::PaletteColumns;
		const int32 Row = Index / ChaosImpactCustomColour::PaletteColumns;
		const FVector2D At = L.SwatchAt + (L.bPaletteOnSide ? FVector2D(Row, Column) : FVector2D(Column, Row)) * L.SwatchStep;
		return FBox2D(At, At + FVector2D(L.Swatch));
	}
	const FVector2D At(StRight + (Index % ChaosImpactCustomColour::PaletteColumns) * StSwatchStep,
		StPickerTop + (Index / ChaosImpactCustomColour::PaletteColumns) * StSwatchStep);
	return FBox2D(At, At + FVector2D(StSwatch));
}

FVector2D UChaosImpactPaintStudio::WheelCentre()
{
	if (IsStPhone())
	{
		return StPhone().Wheel;
	}
	return FVector2D(StRight + StRightWidth * 0.5f, StPickerTop + StRingOuter + 2.0f);
}

FBox2D UChaosImpactPaintStudio::SquareRect()
{
	const FVector2D Centre = WheelCentre();
	const float Half = IsStPhone() ? StPhone().SquareHalf : StSquareHalf;
	return FBox2D(Centre - FVector2D(Half), Centre + FVector2D(Half));
}

FVector2D UChaosImpactPaintStudio::RingPoint(const float Hue)
{
	const float Radians = FMath::DegreesToRadians(Hue);
	const float Outer = IsStPhone() ? StPhone().RingOuter : StRingOuter;
	const float Width = IsStPhone() ? StPhone().RingWidth : StRingWidth;
	return WheelCentre() + FVector2D(FMath::Cos(Radians), -FMath::Sin(Radians)) * (Outer - Width * 0.5f);
}

FBox2D UChaosImpactPaintStudio::ColourSliderRect(const int32 Slider)
{
	if (IsStPhone())
	{
		return StPhone().ColourSliders[FMath::Clamp(Slider, 0, 5)];
	}
	const FVector2D At(StRight, StColourSlidersTop + Slider * (StColourSliderHeight + StColourSliderGap));
	return FBox2D(At, At + FVector2D(StRightWidth, StColourSliderHeight));
}

FBox2D UChaosImpactPaintStudio::TabRect(const bool bFineTab)
{
	if (IsStPhone())
	{
		return StPhone().Tabs[bFineTab ? 1 : 0];
	}
	const FVector2D At(StRight + StRightWidth - (bFineTab ? 108.0f : 222.0f), 108.0f);
	return FBox2D(At, At + FVector2D(108.0f, 30.0f));
}

FBox2D UChaosImpactPaintStudio::RecentRect(const int32 Index)
{
	if (IsStPhone())
	{
		const FStPhone& L = StPhone();
		const FVector2D At = L.RecentAt + FVector2D(Index * L.RecentStep, 0.0f);
		return FBox2D(At, At + FVector2D(L.Recent));
	}
	const FVector2D At(StRight + Index * StRecentStep, 668.0f);
	return FBox2D(At, At + FVector2D(StRecent));
}

FBox2D UChaosImpactPaintStudio::LeaveRect(const int32 Index)
{
	if (IsStPhone())
	{
		return StPhone().Leave[FMath::Clamp(Index, 0, 2)];
	}
	const FVector2D At(560.0f, 392.0f + Index * 72.0f);
	return FBox2D(At, At + FVector2D(480.0f, 60.0f));
}

// ---- スマホ版: fingers ---------------------------------------------------------------------------------------------------
// One finger on the model draws (or, with バケツ / スポイト, is used where it lifts); one finger off the model, in the view,
// turns it; two fingers pinch to zoom and move together to slide it. Drawing and moving the view never happen at once: a
// second finger landing just after the first (its stroke still short) takes that stroke back without a trace, and once two
// fingers are down nothing draws until every finger has lifted.

void UChaosImpactPaintStudio::TouchStart(const int32 Finger, const FVector2D& Point)
{
	if (!bOpen)
	{
		return;
	}
	Fingers.Add(Finger, Point);
	bPadCursor = false;
	if (Fingers.Num() == 1)
	{
		TouchFinger = Finger;
		TouchFrom = Point;
		TouchStartedAt = FPlatformTime::Seconds();
		Cursor = Point;
		LastMouse = Point;
		const int32 Hit = HitTest(Point);
		if (Hit == 1 && !bLeaveMenu)
		{
			FChaosImpactPaintSurface::FHit SurfaceHit;
			FVector Direction;
			const bool bOnModel = HitAt(Point, SurfaceHit, Direction);
			if (bOnModel && (Tool == ETool::Pen || Tool == ETool::Eraser))
			{
				TouchMode = ETouchMode::Draw;
				Press(Point, false);
			}
			else
			{
				// バケツ / スポイト: used where the finger lifts (a drag turns the view instead); off the model: turning.
				TouchMode = bOnModel ? ETouchMode::Tap : ETouchMode::Turn;
			}
		}
		else
		{
			TouchMode = ETouchMode::Controls;
			Press(Point, false);
		}
		return;
	}
	if (Fingers.Num() == 2 && TouchMode != ETouchMode::Controls && TouchMode != ETouchMode::Spent)
	{
		// A second finger: the view is being moved. A stroke just begun was the first finger of the two: taken back.
		if (bPenDown)
		{
			bPenDown = false;
			if (FPlatformTime::Seconds() - TouchStartedAt < StrayStrokeSeconds)
			{
				Surface.CancelStroke();
			}
			else
			{
				Surface.EndStroke();
			}
		}
		TArray<FVector2D> Two;
		Fingers.GenerateValueArray(Two);
		PinchDistance = FMath::Max(static_cast<float>((Two[0] - Two[1]).Size()), 1.0f);
		PinchMiddle = (Two[0] + Two[1]) * 0.5;
		PinchZoom = ViewZoom;
		PinchPan = ViewPan;
		TouchMode = ETouchMode::Pinch;
	}
}

void UChaosImpactPaintStudio::TouchMove(const int32 Finger, const FVector2D& Point)
{
	if (!bOpen || !Fingers.Contains(Finger))
	{
		return;
	}
	Fingers[Finger] = Point;
	if (TouchMode == ETouchMode::Pinch)
	{
		if (Fingers.Num() < 2)
		{
			return;
		}
		TArray<FVector2D> Two;
		Fingers.GenerateValueArray(Two);
		const float Distance = FMath::Max(static_cast<float>((Two[0] - Two[1]).Size()), 1.0f);
		const FVector2D Middle = (Two[0] + Two[1]) * 0.5;
		const float Zoom = PinchZoom * Distance / PinchDistance;
		const float Reach = Surface.IsBuilt() ? static_cast<float>(Surface.GetBounds().GetExtent().Size()) : 120.0f;
		const float PerPoint = Reach * 2.2f / static_cast<float>(GetViewRect().GetSize().Y) / FMath::Max(Zoom, MinZoom);
		const FVector2D Moved = Middle - PinchMiddle;
		SetView(ViewYaw, ViewPitch, Zoom, PinchPan + FVector2D(-Moved.X, Moved.Y) * PerPoint);
		return;
	}
	if (Finger != TouchFinger)
	{
		return;
	}
	Cursor = Point;
	switch (TouchMode)
	{
	case ETouchMode::Draw:
		if (bPenDown)
		{
			PaintAlong(LastPaintPoint, Point, false);
			LastPaintPoint = Point;
		}
		break;
	case ETouchMode::Tap:
		if ((Point - TouchFrom).Size() > 16.0)
		{
			// Dragged: not a tap, the view turning.
			TouchMode = ETouchMode::Turn;
			LastMouse = Point;
		}
		break;
	case ETouchMode::Turn:
	{
		const FVector2D Delta = Point - LastMouse;
		LastMouse = Point;
		SetView(ViewYaw + static_cast<float>(Delta.X) * 0.4f, ViewPitch + static_cast<float>(Delta.Y) * 0.3f, ViewZoom, ViewPan);
		break;
	}
	case ETouchMode::Controls:
		if (Dragging != INDEX_NONE)
		{
			DragTo(Point);
		}
		break;
	default:
		break;
	}
}

void UChaosImpactPaintStudio::TouchEnd(const int32 Finger, const FVector2D& Point)
{
	const bool bWasDown = Fingers.Remove(Finger) > 0;
	if (!bOpen || !bWasDown)
	{
		if (Fingers.IsEmpty())
		{
			TouchMode = ETouchMode::None;
		}
		return;
	}
	if (TouchMode == ETouchMode::Pinch)
	{
		// One of the two lifted: nothing more until they all have.
		TouchMode = Fingers.IsEmpty() ? ETouchMode::None : ETouchMode::Spent;
		return;
	}
	if (Finger == TouchFinger)
	{
		if (TouchMode == ETouchMode::Draw || TouchMode == ETouchMode::Controls)
		{
			Release();
		}
		else if (TouchMode == ETouchMode::Tap)
		{
			ClickView(Point);
		}
		TouchMode = Fingers.IsEmpty() ? ETouchMode::None : ETouchMode::Spent;
	}
	if (Fingers.IsEmpty())
	{
		TouchMode = ETouchMode::None;
	}
}

// ---- スマホ版: the screen --------------------------------------------------------------------------------------------------

int32 UChaosImpactPaintStudio::PaintPhone(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer) const
{
	const FStPhone& L = StPhone();
	const double Now = FPlatformTime::Seconds();
	const float Pulse = 0.65f + 0.35f * FMath::Sin(static_cast<float>(Now - OpenedAt) * 6.0f);
	const FPainter Back{Design, Elements, Layer};
	const FPainter P{Design, Elements, Layer + 1};
	const FPainter Over{Design, Elements, Layer + 2};
	const FPainter Top{Design, Elements, Layer + 3};
	// (A controller on the phone: its cursor and its hover show; by touch, only what is chosen.)
	const bool bPad = bPadCursor;
	const int32 Hover = bPad ? HitTest(Cursor) : INDEX_NONE;
	Back.Box(-1400.0f, -400.0f, 4400.0f, 2600.0f, StBack);
	HudText3D(P, TEXT("ペイント"), L.bUpright ? 30.0f : 30.0f, L.bUpright ? 22.0f : 14.0f, L.bUpright ? 48.0f : 44.0f, Paper, ETextAlign::Left,
		TEXT("BlackItalic"), 3.0f);

	// ---- The view.
	const FBox2D View = GetViewRect();
	StRound(Back, StGrow(View, 6.0f), 14.0f, FLinearColor(0.02f, 0.035f, 0.09f, 1.0f));
	if (PictureBrush.GetResourceObject())
	{
		FSlateDrawElement::MakeBox(P.Elements, P.Layer,
			P.Geometry.ToPaintGeometry(FVector2f(View.GetSize()), FSlateLayoutTransform(FVector2f(View.Min))),
			&PictureBrush, ESlateDrawEffect::None, WithAlpha(FLinearColor::White, P.Alpha));
	}
	StFrame(Over, View, WithAlpha(Ice, 0.25f), 2.0f);
	{
		// Over the view's top: the zoom, the tool, and how fingers work it.
		const FString Zoom = FString::Printf(TEXT("ズーム %d%%"), FMath::RoundToInt(ViewZoom * 100.0f));
		StRound(Over, FBox2D(View.Min + FVector2D(10.0, 10.0), View.Min + FVector2D(160.0, 50.0)), 10.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
		StText(Top, Zoom, static_cast<float>(View.Min.X) + 85.0f, static_cast<float>(View.Min.Y) + 16.0f, 20.0f, 140.0f, Paper, ETextAlign::Center);
		const FString ToolLine = FString::Printf(TEXT("%s%s"), StToolNames[static_cast<int32>(Tool)],
			Brush.bMirror && (Tool == ETool::Pen || Tool == ETool::Eraser) ? TEXT("・左右対称") : TEXT(""));
		const float ToolW = FMath::Min(HudMeasure(ToolLine, 22.0f, TEXT("Black")) + 30.0f, 300.0f);
		StRound(Over, FBox2D(FVector2D(View.Max.X - 10.0 - ToolW, View.Min.Y + 10.0), FVector2D(View.Max.X - 10.0, View.Min.Y + 50.0)), 10.0f,
			FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
		StText(Top, ToolLine, static_cast<float>(View.Max.X) - 10.0f - ToolW * 0.5f, static_cast<float>(View.Min.Y) + 15.0f, 22.0f, ToolW - 20.0f, Gold,
			ETextAlign::Center, TEXT("Black"));
		if (!bPad)
		{
			const FString How = TEXT("モデルをなぞって描く　・　外をドラッグで回す　・　2本指で拡大・移動");
			const float Size = HudFit(How, 20.0f, static_cast<float>(View.GetSize().X) - 40.0f, TEXT("Bold"));
			const float Width = HudMeasure(How, Size, TEXT("Bold")) + 30.0f;
			StRound(Over, FBox2D(FVector2D(View.GetCenter().X - Width * 0.5f, View.Max.Y - 50.0), FVector2D(View.GetCenter().X + Width * 0.5f, View.Max.Y - 12.0)),
				10.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
			Top.Text(How, static_cast<float>(View.GetCenter().X), static_cast<float>(View.Max.Y) - 31.0f - Size * 0.74f, Size, WithAlpha(Paper, 0.8f),
				ETextAlign::Center, TEXT("Bold"));
		}
	}
	if (!Surface.IsBuilt())
	{
		StText(Over, TEXT("このキャラはペイントできません"), static_cast<float>(View.GetCenter().X), static_cast<float>(View.GetCenter().Y) - 18.0f,
			30.0f, static_cast<float>(View.GetSize().X) - 40.0f, Paper, ETextAlign::Center, TEXT("Black"));
	}
	// The brush's reach round the finger while it draws (or the controller's cursor on the view).
	if (!bLeaveMenu && GetViewRect().IsInside(Cursor) && (bPenDown || bPad) && bCursorOnModel && (Tool == ETool::Pen || Tool == ETool::Eraser))
	{
		const float R = FMath::Max(CursorRing, 2.0f);
		Top.Ring(Cursor, R, WithAlpha(Ink, 0.8f), 4.0f, 64);
		Top.Ring(Cursor, R, Tool == ETool::Eraser ? FLinearColor(1.0f, 0.6f, 0.7f, 1.0f) : Paper, 2.0f, 64);
		if (bMirrorCursorShown)
		{
			Top.Ring(MirrorCursor, R, WithAlpha(Ice, 0.7f), 2.0f, 48);
		}
	}
	if (Dragging == 200)
	{
		// The size being changed: shown at the model's middle.
		const float R = FMath::Max(CursorRing > 0.0f ? CursorRing : 4.0f + 60.0f * GetSlider(0), 3.0f);
		const FVector2D C = View.GetCenter();
		Top.Ring(C, R, WithAlpha(Ink, 0.8f), 4.0f, 64);
		Top.Ring(C, R, Paper, 2.0f, 64);
	}

	// ---- The tools.
	for (int32 Index = 0; Index < ToolCount; ++Index)
	{
		const FBox2D R = ToolRect(Index);
		const bool bOn = static_cast<int32>(Tool) == Index;
		StRound(Back, R, 12.0f, bOn ? StCardOn : StCard);
		StToolIcon(P, static_cast<ETool>(Index), FVector2D(R.GetCenter().X, R.Min.Y + 30.0f), bOn ? Paper : WithAlpha(Paper, 0.8f), StShown(Brush.Colour));
		StText(P, StToolNames[Index], static_cast<float>(R.GetCenter().X), static_cast<float>(R.Max.Y) - 34.0f, 22.0f,
			static_cast<float>(R.GetSize().X) - 12.0f, Paper, ETextAlign::Center, TEXT("Black"));
		if (bOn)
		{
			StFrame(Top, StGrow(R, 2.0f), Gold, 3.0f);
		}
		else if (Hover == 100 + Index)
		{
			StFrame(Top, StGrow(R, 1.0f), WithAlpha(Ice, 0.9f), 2.0f);
		}
	}

	// ---- The brush's size, edge and strength.
	for (int32 Index = 0; Index < StSliders; ++Index)
	{
		const FBox2D Track = SliderTrack(Index);
		const float Amount = GetSlider(Index);
		const bool bActive = Dragging == 200 + Index || Hover == 200 + Index;
		const float Width = static_cast<float>(Track.GetSize().X);
		StText(P, StSliderNames[Index], static_cast<float>(Track.Min.X) - 4.0f, static_cast<float>(Track.Min.Y) - 34.0f, 22.0f, Width * 0.6f, Paper,
			ETextAlign::Left, TEXT("Black"));
		const int32 Number = Index == 0 ? FMath::Max(1, FMath::RoundToInt(Amount * 100.0f))
			: FMath::RoundToInt((Index == 1 ? Brush.Hardness : Brush.Opacity) * 100.0f);
		StText(P, Index == 0 ? FString::FromInt(Number) : FString::Printf(TEXT("%d%%"), Number), static_cast<float>(Track.Max.X) + 4.0f,
			static_cast<float>(Track.Min.Y) - 34.0f, 22.0f, Width * 0.4f, bActive ? Gold : Paper, ETextAlign::Right, TEXT("Bold"));
		StRound(Back, Track, 10.0f, StCard);
		StRound(P, FBox2D(Track.Min, FVector2D(Track.Min.X + Track.GetSize().X * Amount, Track.Max.Y)), 10.0f, bActive ? Gold : Ice);
		const FVector2D Knob(Track.Min.X + Track.GetSize().X * Amount, Track.GetCenter().Y);
		Over.Disc(Knob, bActive ? 17.0f : 15.0f, Paper);
		Over.Ring(Knob, bActive ? 17.0f : 15.0f, Ink, 2.5f, 24);
	}

	// ---- 左右対称, もどす / やりなおす / 全部けす / 視点リセット.
	{
		const FBox2D R = MirrorRect();
		StRound(Back, R, 12.0f, Brush.bMirror ? StCardOn : StCard);
		const bool bNarrow = R.GetSize().X < 200.0;
		if (bNarrow)
		{
			// (Upright: a button of its own size; ON / OFF under the name.)
			StText(P, TEXT("左右対称"), static_cast<float>(R.GetCenter().X), static_cast<float>(R.Min.Y) + 8.0f, 22.0f, static_cast<float>(R.GetSize().X) - 14.0f,
				Paper, ETextAlign::Center, TEXT("Black"));
			StText(P, Brush.bMirror ? TEXT("ON") : TEXT("OFF"), static_cast<float>(R.GetCenter().X), static_cast<float>(R.Max.Y) - 30.0f, 18.0f, 80.0f,
				Brush.bMirror ? Gold : Muted, ETextAlign::Center, TEXT("Black"));
		}
		else
		{
			StText(P, TEXT("左右対称"), static_cast<float>(R.Min.X) + 16.0f, static_cast<float>(R.GetCenter().Y) - 18.0f, 24.0f, static_cast<float>(R.GetSize().X) - 110.0f,
				Paper, ETextAlign::Left, TEXT("Black"));
			const FBox2D Pill(FVector2D(R.Max.X - 84.0f, R.Min.Y + 14.0f), FVector2D(R.Max.X - 14.0f, R.Max.Y - 14.0f));
			StRound(P, Pill, 18.0f, Brush.bMirror ? Gold : FLinearColor(0.12f, 0.15f, 0.24f, 1.0f));
			P.Disc(FVector2D(Brush.bMirror ? Pill.Max.X - 18.0f : Pill.Min.X + 18.0f, Pill.GetCenter().Y), 15.0f, Paper);
		}
	}
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const FBox2D R = ButtonRect(Index);
		const bool bUsable = Index == 0 ? Surface.CanUndo() : Index == 1 ? Surface.CanRedo() : Index == 2 ? Surface.IsBuilt() : true;
		StRound(Back, R, 12.0f, Hover == 400 + Index && bUsable ? StCardOn : StCard);
		const float Size = HudFit(StButtonNames[Index], 22.0f, static_cast<float>(R.GetSize().X) - 14.0f);
		P.Text(StButtonNames[Index], static_cast<float>(R.GetCenter().X), static_cast<float>(R.GetCenter().Y) - Size * 0.74f, Size,
			bUsable ? Paper : WithAlpha(Muted, 0.7f), ETextAlign::Center, TEXT("Black"));
	}

	// ---- 完了 / やめる.
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FBox2D R = FinishRect(Index);
		const FLinearColor Accent = Index == 0 ? Gold : (bCancelArmed ? Fire : Muted);
		if (Index == 0 || bCancelArmed)
		{
			FLinearColor Deep = Accent * 0.3f;
			Deep.A = 0.97f;
			HudPoly(Back, {R.Min, FVector2D(R.Max.X, R.Min.Y), R.Max, FVector2D(R.Min.X, R.Max.Y)}, MakeFill(FMath::Lerp(Accent, Ink, 0.5f), Deep));
		}
		else
		{
			StRound(Back, R, 12.0f, StCard);
		}
		P.Box(static_cast<float>(R.Min.X) + 10.0f, static_cast<float>(R.Max.Y) - 7.0f, static_cast<float>(R.GetSize().X) - 20.0f, 3.0f, Accent);
		const TCHAR* Label = Index == 0 ? TEXT("完了") : TEXT("やめる");
		const float Size = HudFit(Label, 30.0f, static_cast<float>(R.GetSize().X) - 16.0f);
		P.Text(Label, static_cast<float>(R.GetCenter().X), static_cast<float>(R.GetCenter().Y) - Size * 0.74f, Size, Paper, ETextAlign::Center, TEXT("Black"));
		if (Hover == 500 + Index)
		{
			StFrame(Top, StGrow(R, 2.0f), WithAlpha(Gold, Pulse), 3.0f);
		}
	}

	// ---- The colours: the colour now, パレット / こまかく, then the palette or the wheel.
	{
		const FBox2D R = L.Now;
		StRound(P, R, 12.0f, StShown(Brush.Colour));
		StFrame(Over, R, WithAlpha(Paper, 0.5f), 2.0f);
		const FString Code = FString::Printf(TEXT("#%02X%02X%02X"), Brush.Colour.R, Brush.Colour.G, Brush.Colour.B);
		const float Room = static_cast<float>((L.bUpright ? L.Tabs[0].Min.X : 1580.0) - R.Max.X) - 24.0f;
		StText(P, Code, static_cast<float>(R.Max.X) + 14.0f, static_cast<float>(R.GetCenter().Y) - 18.0f, 26.0f, Room, Paper, ETextAlign::Left, TEXT("Black"));
	}
	for (const bool bFineTab : {false, true})
	{
		const FBox2D R = TabRect(bFineTab);
		const bool bChosen = bFine == bFineTab;
		StRound(Back, R, 10.0f, bChosen ? Gold : StCard);
		const TCHAR* Label = bFineTab ? TEXT("こまかく") : TEXT("パレット");
		const float Size = HudFit(Label, 24.0f, static_cast<float>(R.GetSize().X) - 14.0f);
		P.Text(Label, static_cast<float>(R.GetCenter().X), static_cast<float>(R.GetCenter().Y) - Size * 0.74f, Size, bChosen ? Ink : Paper, ETextAlign::Center,
			TEXT("Black"));
	}
	if (!bFine)
	{
		const int32 Swatches = ChaosImpactCustomColour::PaletteColumns * ChaosImpactCustomColour::PaletteRows;
		for (int32 Index = 0; Index < Swatches; ++Index)
		{
			const FBox2D R = SwatchRect(Index);
			const FColor Colour = ChaosImpactCustomColour::GetPaletteSwatch(Index % ChaosImpactCustomColour::PaletteColumns,
				Index / ChaosImpactCustomColour::PaletteColumns);
			StRound(P, R, 8.0f, StShown(Colour));
			if (Colour == Brush.Colour)
			{
				StFrame(Over, StGrow(R, 2.0f), Paper, 3.0f);
			}
			if (Hover == 600 + Index)
			{
				StFrame(Top, StGrow(R, 3.0f), WithAlpha(Gold, Pulse), 2.0f);
			}
		}
	}
	else
	{
		const FVector2D Centre = WheelCentre();
		TArray<FVector2f> RingPoints;
		TArray<FLinearColor> RingColours;
		constexpr int32 RingSteps = 180;
		const float RingMid = L.RingOuter - L.RingWidth * 0.5f;
		for (int32 Step = 0; Step <= RingSteps; ++Step)
		{
			const float Angle = 360.0f * Step / RingSteps;
			const float Radians = FMath::DegreesToRadians(Angle);
			RingPoints.Add(FVector2f(Centre + FVector2D(FMath::Cos(Radians), -FMath::Sin(Radians)) * RingMid));
			RingColours.Add(WithAlpha(StShown(ChaosImpactCustomColour::FromHSV(Angle, 1.0f, 1.0f)), P.Alpha));
		}
		FSlateDrawElement::MakeLines(P.Elements, P.Layer, P.Geometry.ToPaintGeometry(), MoveTemp(RingPoints), MoveTemp(RingColours),
			ESlateDrawEffect::None, FLinearColor::White, true, L.RingWidth);
		const float HueRadians = FMath::DegreesToRadians(EditHue);
		const FVector2D HueKnob = Centre + FVector2D(FMath::Cos(HueRadians), -FMath::Sin(HueRadians)) * RingMid;
		Top.Ring(HueKnob, L.RingWidth * 0.5f + 3.0f, Ink, 5.0f, 24);
		Top.Ring(HueKnob, L.RingWidth * 0.5f + 3.0f, Paper, 2.5f, 24);
		const FBox2D Square = SquareRect();
		StGradient(P, Square, {FLinearColor::White, StShown(ChaosImpactCustomColour::FromHSV(EditHue, 1.0f, 1.0f))});
		StGradient(Over, Square, {FLinearColor(0.0f, 0.0f, 0.0f, 0.0f), FLinearColor(0.0f, 0.0f, 0.0f, 1.0f)}, false);
		const FVector2D SquareKnob(Square.Min.X + Square.GetSize().X * EditSaturation, Square.Max.Y - Square.GetSize().Y * EditBrightness);
		Top.Ring(SquareKnob, 11.0f, Ink, 5.0f, 24);
		Top.Ring(SquareKnob, 11.0f, EditBrightness > 0.6f && EditSaturation < 0.4f ? Ink : Paper, 2.5f, 24);
		const FColor Fine = Brush.Colour;
		for (int32 Slider = 0; Slider < StColourSliders; ++Slider)
		{
			const FBox2D R = ColourSliderRect(Slider);
			const bool bActive = Dragging == 710 + Slider;
			StRound(Back, R, 10.0f, bActive ? StCardOn : StCard);
			P.Text(StColourSliderNames[Slider], static_cast<float>(R.Min.X) + 12.0f, static_cast<float>(R.GetCenter().Y) - 22.0f * 0.74f, 22.0f,
				Slider == 3 ? FLinearColor(1.0f, 0.4f, 0.4f) : Slider == 4 ? FLinearColor(0.4f, 1.0f, 0.5f) : Slider == 5 ? FLinearColor(0.5f, 0.65f, 1.0f) : Paper,
				ETextAlign::Left, TEXT("Black"));
			const FBox2D Track(FVector2D(R.Min.X + 40.0f, R.Min.Y + 12.0f), FVector2D(R.Max.X - 74.0f, R.Max.Y - 12.0f));
			TArray<FLinearColor> Run;
			float Amount = 0.0f;
			FString Number;
			if (Slider == 0)
			{
				for (int32 Stop = 0; Stop <= 6; ++Stop) { Run.Add(StShown(ChaosImpactCustomColour::FromHSV(60.0f * Stop, 1.0f, 1.0f))); }
				Amount = EditHue / 360.0f;
				Number = FString::Printf(TEXT("%d°"), FMath::RoundToInt(EditHue));
			}
			else if (Slider <= 2)
			{
				const bool bSat = Slider == 1;
				Run = {StShown(ChaosImpactCustomColour::FromHSV(EditHue, bSat ? 0.0f : EditSaturation, bSat ? EditBrightness : 0.0f)),
					StShown(ChaosImpactCustomColour::FromHSV(EditHue, bSat ? 1.0f : EditSaturation, bSat ? EditBrightness : 1.0f))};
				Amount = bSat ? EditSaturation : EditBrightness;
				Number = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Amount * 100.0f));
			}
			else
			{
				FColor Low = Fine, High = Fine;
				(Slider == 3 ? Low.R : Slider == 4 ? Low.G : Low.B) = 0;
				(Slider == 3 ? High.R : Slider == 4 ? High.G : High.B) = 255;
				Run = {StShown(Low), StShown(High)};
				const uint8 Channel = Slider == 3 ? Fine.R : Slider == 4 ? Fine.G : Fine.B;
				Amount = Channel / 255.0f;
				Number = FString::FromInt(Channel);
			}
			StGradient(P, Track, Run);
			Over.Box(static_cast<float>(Track.Min.X + Track.GetSize().X * Amount) - 4.0f, static_cast<float>(R.Min.Y) + 5.0f, 8.0f,
				static_cast<float>(R.GetSize().Y) - 10.0f, Paper);
			StText(P, Number, static_cast<float>(R.Max.X) - 10.0f, static_cast<float>(R.GetCenter().Y) - 20.0f * 0.74f, 20.0f, 60.0f, bActive ? Gold : Paper,
				ETextAlign::Right, TEXT("Bold"));
		}
	}
	// ---- The colours used last.
	{
		const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
		const int32 Recent = Colours ? Colours->GetRecent().Num() : 0;
		for (int32 Index = 0; Index < ChaosImpactCustomColour::MaxRecent; ++Index)
		{
			const FBox2D R = RecentRect(Index);
			if (Index < Recent)
			{
				StRound(P, R, 8.0f, StShown(Colours->GetRecent()[Index]));
				if (Colours->GetRecent()[Index] == Brush.Colour)
				{
					StFrame(Over, StGrow(R, 2.0f), Paper, 3.0f);
				}
			}
			else
			{
				StRound(Back, R, 8.0f, FLinearColor(0.05f, 0.08f, 0.16f, 1.0f));
			}
			if (Hover == 800 + Index)
			{
				StFrame(Top, StGrow(R, 3.0f), WithAlpha(Gold, Pulse), 2.0f);
			}
		}
	}

	// The controller's cursor.
	if (bPad && Hover != 1)
	{
		const FVector2D C = Cursor;
		Top.Line(C, C + FVector2D(0.0, 26.0), Ink, 6.0f);
		Top.Line(C, C + FVector2D(18.0, 18.0), Ink, 6.0f);
		Top.Line(C, C + FVector2D(0.0, 24.0), Paper, 3.0f);
		Top.Line(C, C + FVector2D(16.0, 16.0), Paper, 3.0f);
	}

	// Notices: on a plate over the view's foot.
	if (Now - NoticeAt < 2.5)
	{
		const float Fade = FMath::Clamp(static_cast<float>(2.5 - (Now - NoticeAt)) / 0.4f, 0.0f, 1.0f);
		const FPainter Note{Design, Elements, Layer + 4, Fade};
		const FPainter NoteText{Design, Elements, Layer + 5, Fade};
		const FBox2D Band(FVector2D(View.Min.X + 40.0, View.Max.Y - 120.0), FVector2D(View.Max.X - 40.0, View.Max.Y - 64.0));
		StRound(Note, Band, 12.0f, FLinearColor(0.004f, 0.006f, 0.016f, 0.95f));
		const float Size = HudFit(NoticeText, 26.0f, static_cast<float>(Band.GetSize().X) - 30.0f, TEXT("Bold"));
		NoteText.Text(NoticeText, static_cast<float>(Band.GetCenter().X), static_cast<float>(Band.GetCenter().Y) - Size * 0.74f, Size, Gold, ETextAlign::Center, TEXT("Bold"));
	}

	// Leaving: keep, throw away, or go on drawing.
	if (bLeaveMenu)
	{
		const FPainter Dim{Design, Elements, Layer + 6};
		const FPainter Card{Design, Elements, Layer + 7};
		const FPainter Text{Design, Elements, Layer + 8};
		Dim.Box(-1400.0f, -400.0f, 4400.0f, 2600.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));
		const FBox2D R = L.LeaveCard;
		StRound(Card, StGrow(R, 2.0f), 20.0f, WithAlpha(Ice, 0.45f));
		StRound(Card, R, 18.0f, FLinearColor(0.025f, 0.05f, 0.13f, 1.0f));
		StText(Text, TEXT("ペイントをおわる？"), static_cast<float>(R.GetCenter().X), static_cast<float>(R.Min.Y) + 26.0f, 36.0f,
			static_cast<float>(R.GetSize().X) - 40.0f, Paper, ETextAlign::Center, TEXT("Black"));
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const FBox2D B = LeaveRect(Index);
			const bool bOn = bPad && LeaveChoice == Index;
			const FLinearColor Accent = Index == 0 ? Gold : Index == 1 ? Fire : Ice;
			StRound(Card, B, 12.0f, bOn ? Accent : StCard);
			Text.Box(static_cast<float>(B.Min.X), static_cast<float>(B.Min.Y) + 14.0f, 5.0f, static_cast<float>(B.GetSize().Y) - 28.0f, Accent);
			const float Size = HudFit(StLeaveNames[Index], 28.0f, static_cast<float>(B.GetSize().X) - 30.0f);
			Text.Text(StLeaveNames[Index], static_cast<float>(B.GetCenter().X), static_cast<float>(B.GetCenter().Y) - Size * 0.74f, Size, bOn ? Ink : Paper,
				ETextAlign::Center, TEXT("Black"));
		}
		return Layer + 9;
	}
	return Layer + 6;
}

// ---- Drawing the screen -----------------------------------------------------------------------------------------------

int32 UChaosImpactPaintStudio::Paint(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer) const
{
	if (!bOpen)
	{
		return Layer;
	}
	const double Now = FPlatformTime::Seconds();
	const float Pulse = 0.65f + 0.35f * FMath::Sin(static_cast<float>(Now - OpenedAt) * 6.0f);
	if (IsStPhone())
	{
		return PaintPhone(Design, Elements, Layer);
	}
	const FPainter Back{Design, Elements, Layer};
	const FPainter P{Design, Elements, Layer + 1};
	const FPainter Over{Design, Elements, Layer + 2};
	const FPainter Top{Design, Elements, Layer + 3};
	const int32 Hover = HitTest(Cursor);
	// Hints: the controller's names (its kind) while it moves the cursor, the keyboard and mouse's otherwise.
	const EChaosImpactDevice LastUsed = ChaosImpactHints::GetDevice(Controller.Get());
	const EChaosImpactDevice Device = bPadCursor && ChaosImpactHints::IsPad(LastUsed) ? LastUsed : EChaosImpactDevice::KeyboardMouse;
	const bool bPadHints = ChaosImpactHints::IsPad(Device);
	Back.Box(-1400.0f, 0.0f, 4400.0f, 900.0f, StBack);
	P.Text(TEXT("ペイント"), 40.0f, 22.0f, 40.0f, Paper, ETextAlign::Left, TEXT("BlackItalic"));
	P.Text(TEXT("キャラに直接、自由にえがこう"), 40.0f + HudMeasure(TEXT("ペイント"), 40.0f, TEXT("BlackItalic")) + 28.0f, 42.0f, 18.0f, Muted,
		ETextAlign::Left, TEXT("Bold"));

	// The view.
	const FBox2D View = GetViewRect();
	StRound(Back, StGrow(View, 6.0f), 14.0f, FLinearColor(0.02f, 0.035f, 0.09f, 1.0f));
	if (PictureBrush.GetResourceObject())
	{
		FSlateDrawElement::MakeBox(P.Elements, P.Layer,
			P.Geometry.ToPaintGeometry(FVector2f(View.GetSize()), FSlateLayoutTransform(FVector2f(View.Min))),
			&PictureBrush, ESlateDrawEffect::None, WithAlpha(FLinearColor::White, P.Alpha));
	}
	StFrame(Over, View, WithAlpha(Ice, Hover == 1 ? 0.55f : 0.25f), 2.0f);
	Over.Text(FString::Printf(TEXT("ズーム %d%%"), FMath::RoundToInt(ViewZoom * 100.0f)), static_cast<float>(View.Min.X) + 14.0f,
		static_cast<float>(View.Min.Y) + 10.0f, 15.0f, WithAlpha(Paper, 0.75f), ETextAlign::Left, TEXT("Bold"));
	const FString ToolLine = FString::Printf(TEXT("%s%s"), StToolNames[static_cast<int32>(Tool)],
		Brush.bMirror && (Tool == ETool::Pen || Tool == ETool::Eraser) ? TEXT("　・　左右対称") : TEXT(""));
	Over.Text(ToolLine, static_cast<float>(View.Max.X) - 14.0f, static_cast<float>(View.Min.Y) + 10.0f, 15.0f, WithAlpha(Gold, 0.9f),
		ETextAlign::Right, TEXT("Bold"));
	if (!Surface.IsBuilt())
	{
		StText(Over, TEXT("このキャラはペイントできません"), static_cast<float>(View.GetCenter().X), static_cast<float>(View.GetCenter().Y) - 14.0f,
			24.0f, StViewWidth - 40.0f, Paper, ETextAlign::Center, TEXT("Black"));
	}

	// The brush on the model: its reach round the cursor (and where its mirror draws).
	if (Hover == 1 && !bLeaveMenu)
	{
		const FVector2D C = Cursor;
		if (bCursorOnModel && (Tool == ETool::Pen || Tool == ETool::Eraser))
		{
			const float R = FMath::Max(CursorRing, 2.0f);
			Top.Ring(C, R, WithAlpha(Ink, 0.8f), 4.0f, 64);
			Top.Ring(C, R, Tool == ETool::Eraser ? FLinearColor(1.0f, 0.6f, 0.7f, 1.0f) : Paper, 2.0f, 64);
			if (Brush.Hardness < 0.95f && R > 6.0f)
			{
				Top.Ring(C, R * FMath::Max(Brush.Hardness, 0.1f), WithAlpha(Paper, 0.35f), 1.0f, 48);
			}
			if (bMirrorCursorShown)
			{
				Top.Ring(MirrorCursor, R, WithAlpha(Ice, 0.7f), 2.0f, 48);
			}
		}
		else
		{
			// Off the model, or a tool used at a point: a small cross.
			Top.Line(C + FVector2D(-9.0, 0.0), C + FVector2D(9.0, 0.0), WithAlpha(Ink, 0.8f), 4.0f);
			Top.Line(C + FVector2D(0.0, -9.0), C + FVector2D(0.0, 9.0), WithAlpha(Ink, 0.8f), 4.0f);
			Top.Line(C + FVector2D(-8.0, 0.0), C + FVector2D(8.0, 0.0), bCursorOnModel ? Paper : Muted, 2.0f);
			Top.Line(C + FVector2D(0.0, -8.0), C + FVector2D(0.0, 8.0), bCursorOnModel ? Paper : Muted, 2.0f);
		}
		if (Tool == ETool::Fill || Tool == ETool::Picker)
		{
			StToolIcon(Top, Tool, C + FVector2D(24.0, -22.0), Paper, StShown(Brush.Colour));
		}
	}

	// Tools.
	P.Text(TEXT("どうぐ"), StLeft, 110.0f, 20.0f, Paper, ETextAlign::Left, TEXT("Black"));
	for (int32 Index = 0; Index < ToolCount; ++Index)
	{
		const FBox2D R = ToolRect(Index);
		const bool bOn = static_cast<int32>(Tool) == Index;
		StRound(Back, R, 12.0f, bOn ? StCardOn : StCard);
		StToolIcon(P, static_cast<ETool>(Index), FVector2D(R.GetCenter().X, R.Min.Y + 30.0f), bOn ? Paper : WithAlpha(Paper, 0.8f), StShown(Brush.Colour));
		StText(P, StToolNames[Index], static_cast<float>(R.GetCenter().X), static_cast<float>(R.Max.Y) - 27.0f, 16.0f, 110.0f,
			Paper, ETextAlign::Center, TEXT("Black"));
		if (!bPadHints)
		{
			// (The keyboard's; a controller goes round them with LB / RB.)
			P.Text(StToolKeys[Index], static_cast<float>(R.Max.X) - 8.0f, static_cast<float>(R.Min.Y) + 4.0f, 12.0f, WithAlpha(Muted, 0.9f),
				ETextAlign::Right, TEXT("Bold"));
		}
		if (bOn)
		{
			StFrame(Top, StGrow(R, 2.0f), WithAlpha(Gold, Pulse), 3.0f);
		}
		else if (Hover == 100 + Index)
		{
			StFrame(Top, StGrow(R, 1.0f), WithAlpha(Ice, 0.9f), 2.0f);
		}
	}
	StText(P, StToolTips[static_cast<int32>(Tool)], StLeft, 322.0f, 14.0f, StLeftWidth, Muted);

	// The brush's size, edge and strength.
	for (int32 Index = 0; Index < StSliders; ++Index)
	{
		const FBox2D Track = SliderTrack(Index);
		const float Amount = GetSlider(Index);
		const bool bActive = Dragging == 200 + Index || Hover == 200 + Index;
		P.Text(StSliderNames[Index], StLeft, static_cast<float>(Track.Min.Y) - 24.0f, 16.0f, Paper, ETextAlign::Left, TEXT("Black"));
		const int32 Number = Index == 0 ? FMath::Max(1, FMath::RoundToInt(Amount * 100.0f))
			: FMath::RoundToInt((Index == 1 ? Brush.Hardness : Brush.Opacity) * 100.0f);
		P.Text(Index == 0 ? FString::FromInt(Number) : FString::Printf(TEXT("%d%%"), Number), StLeft + StLeftWidth, static_cast<float>(Track.Min.Y) - 24.0f,
			16.0f, bActive ? Gold : Paper, ETextAlign::Right, TEXT("Bold"));
		StRound(Back, Track, 7.0f, StCard);
		StRound(P, FBox2D(Track.Min, FVector2D(Track.Min.X + Track.GetSize().X * Amount, Track.Max.Y)), 7.0f, bActive ? Gold : Ice);
		const FVector2D Knob(Track.Min.X + Track.GetSize().X * Amount, Track.GetCenter().Y);
		Over.Disc(Knob, bActive ? 11.0f : 9.0f, Paper);
		Over.Ring(Knob, bActive ? 11.0f : 9.0f, Ink, 2.0f, 24);
	}
	// (The keyboard has no key for the strength.)
	P.Text(ChaosImpactHints::Text(Device, TEXT("{kb:[ ]}{pad:{DPad}←→}")), StLeft + 56.0f, SliderTrack(0).Min.Y - 20.0f, 11.0f,
		WithAlpha(Muted, 0.85f), ETextAlign::Left, TEXT("Bold"));
	P.Text(ChaosImpactHints::Text(Device, TEXT("{pad:{DPad}↑↓}")), StLeft + 56.0f, SliderTrack(2).Min.Y - 20.0f, 11.0f,
		WithAlpha(Muted, 0.85f), ETextAlign::Left, TEXT("Bold"));

	// 左右対称.
	{
		const FBox2D R = MirrorRect();
		StRound(Back, R, 10.0f, Brush.bMirror ? StCardOn : StCard);
		StText(P, TEXT("左右対称"), static_cast<float>(R.Min.X) + 14.0f, static_cast<float>(R.Min.Y) + 11.0f, 18.0f, 120.0f, Paper,
			ETextAlign::Left, TEXT("Black"));
		// (Fitted between the name and the switch: クリエイト is wider than M.)
		StText(P, ChaosImpactHints::Text(Device, TEXT("{Select|M}")), static_cast<float>(R.Min.X) + 132.0f, static_cast<float>(R.Min.Y) + 15.0f, 12.0f,
			static_cast<float>(R.GetSize().X) - 210.0f, Muted, ETextAlign::Left, TEXT("Bold"));
		const FBox2D Pill(FVector2D(R.Max.X - 74.0f, R.Min.Y + 10.0f), FVector2D(R.Max.X - 12.0f, R.Max.Y - 10.0f));
		StRound(P, Pill, 14.0f, Brush.bMirror ? Gold : FLinearColor(0.12f, 0.15f, 0.24f, 1.0f));
		P.Disc(FVector2D(Brush.bMirror ? Pill.Max.X - 14.0f : Pill.Min.X + 14.0f, Pill.GetCenter().Y), 11.0f, Paper);
		if (Hover == 300)
		{
			StFrame(Top, StGrow(R, 1.0f), WithAlpha(Ice, 0.9f), 2.0f);
		}
	}

	// もどす, やりなおす, 全部けす, 視点リセット.
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const FBox2D R = ButtonRect(Index);
		const bool bUsable = Index == 0 ? Surface.CanUndo() : Index == 1 ? Surface.CanRedo() : Index == 2 ? Surface.IsBuilt() : true;
		StRound(Back, R, 10.0f, Hover == 400 + Index && bUsable ? StCardOn : StCard);
		StText(P, StButtonNames[Index], static_cast<float>(R.GetCenter().X), static_cast<float>(R.Min.Y) + 14.0f, 16.0f, 104.0f,
			bUsable ? Paper : WithAlpha(Muted, 0.7f), ETextAlign::Center, TEXT("Black"));
		if (Hover == 400 + Index)
		{
			StFrame(Top, StGrow(R, 1.0f), WithAlpha(Ice, 0.9f), 2.0f);
		}
	}
	{
		// Their keys in the corner (the keyboard's or the controller's).
		static const TCHAR* const Keys[4] = {TEXT("{X|Ctrl+Z}"), TEXT("{Y|Ctrl+Y}"), TEXT(""), TEXT("{R3|F}")};
		for (int32 Index = 0; Index < 4; ++Index)
		{
			const FBox2D R = ButtonRect(Index);
			StText(P, ChaosImpactHints::Text(Device, Keys[Index]), static_cast<float>(R.Max.X) - 6.0f, static_cast<float>(R.Min.Y) + 2.0f, 10.0f,
				static_cast<float>(R.GetSize().X) - 12.0f, WithAlpha(Muted, 0.9f), ETextAlign::Right, TEXT("Bold"));
		}
	}

	// 完了 / やめる.
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FBox2D R = FinishRect(Index);
		const bool bHover = Hover == 500 + Index;
		const FLinearColor Accent = Index == 0 ? Gold : (bCancelArmed ? Fire : Muted);
		StRound(Back, R, 12.0f, bHover ? Accent : StCard);
		P.Box(static_cast<float>(R.Min.X) + 10.0f, static_cast<float>(R.Max.Y) - 7.0f, static_cast<float>(R.GetSize().X) - 20.0f, 3.0f, Accent);
		StText(P, Index == 0 ? TEXT("完了") : TEXT("やめる"), static_cast<float>(R.GetCenter().X), static_cast<float>(R.Min.Y) + 22.0f, 24.0f,
			static_cast<float>(R.GetSize().X) - 16.0f, bHover ? Ink : Paper, ETextAlign::Center, TEXT("Black"));
	}

	// The colours, as on the カラーエディット: the colour now, then パレット or こまかく (T).
	P.Text(TEXT("いろ"), StRight, 110.0f, 20.0f, Paper, ETextAlign::Left, TEXT("Black"));
	for (const bool bFineTab : {false, true})
	{
		const FBox2D R = TabRect(bFineTab);
		const bool bChosen = bFine == bFineTab;
		StRound(Back, R, 8.0f, bChosen ? Gold : StCard);
		StText(P, bFineTab ? TEXT("こまかく") : TEXT("パレット"), static_cast<float>(R.GetCenter().X), static_cast<float>(R.Min.Y) + 5.0f, 16.0f,
			static_cast<float>(R.GetSize().X) - 12.0f, bChosen ? Ink : Paper, ETextAlign::Center, TEXT("Black"));
		if (Hover == (bFineTab ? 721 : 720) && !bChosen)
		{
			StFrame(Top, StGrow(R, 1.0f), WithAlpha(Ice, 0.9f), 2.0f);
		}
	}
	if (!bPadHints)
	{
		// (T is the keyboard's only.)
		P.Text(TEXT("T"), static_cast<float>(TabRect(false).Min.X) - 8.0f, 115.0f, 14.0f, Muted, ETextAlign::Right, TEXT("Bold"));
	}
	{
		const FBox2D Now2(FVector2D(StRight, 148.0f), FVector2D(StRight + 110.0f, 208.0f));
		StRound(P, Now2, 12.0f, StShown(Brush.Colour));
		StFrame(Over, Now2, WithAlpha(Paper, 0.5f), 2.0f);
		P.Text(FString::Printf(TEXT("#%02X%02X%02X"), Brush.Colour.R, Brush.Colour.G, Brush.Colour.B), StRight + 124.0f, 152.0f, 20.0f, Paper,
			ETextAlign::Left, TEXT("Black"));
		StText(P, ChaosImpactHints::Text(Device, TEXT("スポイト{kb:（I・Alt+クリック）}でキャラの色もひろえる")), StRight + 124.0f, 184.0f, 12.0f, StRightWidth - 124.0f, Muted);
	}
	if (!bFine)
	{
		// The palette: hues across, pale to deep down, the greys at the end.
		const int32 Swatches = ChaosImpactCustomColour::PaletteColumns * ChaosImpactCustomColour::PaletteRows;
		for (int32 Index = 0; Index < Swatches; ++Index)
		{
			const FBox2D R = SwatchRect(Index);
			const FColor Colour = ChaosImpactCustomColour::GetPaletteSwatch(Index % ChaosImpactCustomColour::PaletteColumns,
				Index / ChaosImpactCustomColour::PaletteColumns);
			StRound(P, R, 5.0f, StShown(Colour));
			if (Colour == Brush.Colour)
			{
				StFrame(Over, StGrow(R, 2.0f), Paper, 2.0f);
			}
			if (Hover == 600 + Index)
			{
				StFrame(Top, StGrow(R, 3.0f), WithAlpha(Gold, Pulse), 2.0f);
			}
		}
	}
	else
	{
		// The colour wheel: the hue ring, smooth all round; inside it the square of saturation (across) and brightness (up).
		const FVector2D Centre = WheelCentre();
		TArray<FVector2f> RingPoints;
		TArray<FLinearColor> RingColours;
		constexpr int32 RingSteps = 180;
		const float RingMid = StRingOuter - StRingWidth * 0.5f;
		for (int32 Step = 0; Step <= RingSteps; ++Step)
		{
			const float Angle = 360.0f * Step / RingSteps;
			const float Radians = FMath::DegreesToRadians(Angle);
			RingPoints.Add(FVector2f(Centre + FVector2D(FMath::Cos(Radians), -FMath::Sin(Radians)) * RingMid));
			RingColours.Add(WithAlpha(StShown(ChaosImpactCustomColour::FromHSV(Angle, 1.0f, 1.0f)), P.Alpha));
		}
		FSlateDrawElement::MakeLines(P.Elements, P.Layer, P.Geometry.ToPaintGeometry(), MoveTemp(RingPoints), MoveTemp(RingColours),
			ESlateDrawEffect::None, FLinearColor::White, true, StRingWidth);
		if (Hover == 701 || Dragging == 701)
		{
			Over.Ring(Centre, StRingOuter + 3.0f, WithAlpha(Gold, Pulse), 3.0f, 96);
		}
		const float HueRadians = FMath::DegreesToRadians(EditHue);
		const FVector2D HueKnob = Centre + FVector2D(FMath::Cos(HueRadians), -FMath::Sin(HueRadians)) * RingMid;
		Top.Ring(HueKnob, StRingWidth * 0.5f + 2.0f, Ink, 4.0f, 24);
		Top.Ring(HueKnob, StRingWidth * 0.5f + 2.0f, Paper, 2.0f, 24);
		const FBox2D Square = SquareRect();
		StGradient(P, Square, {FLinearColor::White, StShown(ChaosImpactCustomColour::FromHSV(EditHue, 1.0f, 1.0f))});
		StGradient(Over, Square, {FLinearColor(0.0f, 0.0f, 0.0f, 0.0f), FLinearColor(0.0f, 0.0f, 0.0f, 1.0f)}, false);
		if (Hover == 700 || Dragging == 700)
		{
			StFrame(Top, StGrow(Square, 3.0f), WithAlpha(Gold, Pulse), 3.0f);
		}
		const FVector2D SquareKnob(Square.Min.X + Square.GetSize().X * EditSaturation, Square.Max.Y - Square.GetSize().Y * EditBrightness);
		Top.Ring(SquareKnob, 8.0f, Ink, 4.0f, 24);
		Top.Ring(SquareKnob, 8.0f, EditBrightness > 0.6f && EditSaturation < 0.4f ? Ink : Paper, 2.0f, 24);

		// H S B and R G B: each track is what moving along it gives; the number at the end.
		const FColor Fine = Brush.Colour;
		for (int32 Slider = 0; Slider < StColourSliders; ++Slider)
		{
			const FBox2D R = ColourSliderRect(Slider);
			const bool bActive = Hover == 710 + Slider || Dragging == 710 + Slider;
			StRound(Back, R, 8.0f, bActive ? StCardOn : StCard);
			P.Text(StColourSliderNames[Slider], static_cast<float>(R.Min.X) + 10.0f, static_cast<float>(R.Min.Y) + 3.0f, 15.0f,
				Slider == 3 ? FLinearColor(1.0f, 0.4f, 0.4f) : Slider == 4 ? FLinearColor(0.4f, 1.0f, 0.5f) : Slider == 5 ? FLinearColor(0.5f, 0.65f, 1.0f) : Paper,
				ETextAlign::Left, TEXT("Black"));
			const FBox2D Track(FVector2D(R.Min.X + StTrackLeft, R.Min.Y + 8.0f), FVector2D(R.Max.X - StTrackRight, R.Max.Y - 8.0f));
			TArray<FLinearColor> Run;
			float Amount = 0.0f;
			FString Number;
			if (Slider == 0)
			{
				for (int32 Stop = 0; Stop <= 6; ++Stop) { Run.Add(StShown(ChaosImpactCustomColour::FromHSV(60.0f * Stop, 1.0f, 1.0f))); }
				Amount = EditHue / 360.0f;
				Number = FString::Printf(TEXT("%d°"), FMath::RoundToInt(EditHue));
			}
			else if (Slider <= 2)
			{
				const bool bSat = Slider == 1;
				Run = {StShown(ChaosImpactCustomColour::FromHSV(EditHue, bSat ? 0.0f : EditSaturation, bSat ? EditBrightness : 0.0f)),
					StShown(ChaosImpactCustomColour::FromHSV(EditHue, bSat ? 1.0f : EditSaturation, bSat ? EditBrightness : 1.0f))};
				Amount = bSat ? EditSaturation : EditBrightness;
				Number = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Amount * 100.0f));
			}
			else
			{
				FColor Low = Fine, High = Fine;
				(Slider == 3 ? Low.R : Slider == 4 ? Low.G : Low.B) = 0;
				(Slider == 3 ? High.R : Slider == 4 ? High.G : High.B) = 255;
				Run = {StShown(Low), StShown(High)};
				const uint8 Channel = Slider == 3 ? Fine.R : Slider == 4 ? Fine.G : Fine.B;
				Amount = Channel / 255.0f;
				Number = FString::FromInt(Channel);
			}
			StGradient(P, Track, Run);
			Over.Box(static_cast<float>(Track.Min.X + Track.GetSize().X * Amount) - 2.5f, static_cast<float>(R.Min.Y) + 3.0f, 5.0f,
				StColourSliderHeight - 6.0f, Paper);
			StText(P, Number, static_cast<float>(R.Max.X) - 8.0f, static_cast<float>(R.Min.Y) + 4.0f, 14.0f, StTrackRight - 16.0f, bActive ? Gold : Paper,
				ETextAlign::Right, TEXT("Bold"));
			if (bActive)
			{
				StFrame(Top, StGrow(R, 1.0f), WithAlpha(Gold, Pulse), 2.0f);
			}
		}
	}
	// The colours used last.
	P.Text(TEXT("最近つかった色"), StRight, 640.0f, 15.0f, Muted, ETextAlign::Left, TEXT("Bold"));
	{
		const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
		const int32 Recent = Colours ? Colours->GetRecent().Num() : 0;
		for (int32 Index = 0; Index < ChaosImpactCustomColour::MaxRecent; ++Index)
		{
			const FBox2D R = RecentRect(Index);
			if (Index < Recent)
			{
				StRound(P, R, 6.0f, StShown(Colours->GetRecent()[Index]));
			}
			else
			{
				StRound(Back, R, 6.0f, FLinearColor(0.05f, 0.08f, 0.16f, 1.0f));
			}
			if (Hover == 800 + Index)
			{
				StFrame(Top, StGrow(R, 3.0f), WithAlpha(Gold, Pulse), 2.0f);
			}
		}
	}
	// The brush as it draws: its size (to the view's scale at the cursor), edge and strength.
	{
		const FBox2D R(FVector2D(StRight, 712.0f), FVector2D(StRight + StRightWidth, 812.0f));
		StRound(Back, R, 12.0f, StCard);
		P.Text(TEXT("ブラシ"), static_cast<float>(R.Min.X) + 14.0f, static_cast<float>(R.Min.Y) + 10.0f, 15.0f, Muted, ETextAlign::Left, TEXT("Bold"));
		const FVector2D C(R.GetCenter().X + 90.0, R.GetCenter().Y);
		const float Radius = 4.0f + 40.0f * GetSlider(0);
		const FLinearColor Ink2 = Tool == ETool::Eraser ? FLinearColor(1.0f, 0.6f, 0.7f, 1.0f) : StShown(Brush.Colour);
		if (Brush.Shape == EChaosImpactPenShape::Circle && FMath::IsNearlyEqual(Brush.Aspect, 1.0f, 0.01f))
		{
			const float Hard = FMath::Clamp(Brush.Hardness, 0.0f, 0.98f);
			constexpr int32 Rings = 8;
			for (int32 K = 0; K < Rings; ++K)
			{
				const float T = 1.0f - K / static_cast<float>(Rings);
				if (T <= Hard)
				{
					break;
				}
				P.Disc(C, Radius * T, WithAlpha(Ink2, Brush.Opacity / Rings * 1.6f));
			}
			P.Disc(C, Radius * FMath::Max(Hard, 0.08f), WithAlpha(Ink2, Brush.Opacity));
		}
		else
		{
			PaintTip(P, C, FMath::Max(Radius, 14.0f), Brush.Shape, WithAlpha(Ink2, Brush.Opacity), true);
		}
		P.Text(Tool == ETool::Eraser ? TEXT("消しゴム") : TEXT("ペン"), static_cast<float>(R.Min.X) + 14.0f, static_cast<float>(R.Min.Y) + 34.0f, 18.0f,
			Paper, ETextAlign::Left, TEXT("Black"));
		// (Its shape changed here: the card opens ペンの形.)
		const bool bCardHover = Hover == 1100;
		StText(P, ChaosImpactHints::Text(Device, TEXT("形をかえる {kb:P}{pad:{L3}}")), static_cast<float>(R.Min.X) + 14.0f, static_cast<float>(R.Min.Y) + 64.0f,
			14.0f, 170.0f, bCardHover ? Gold : Muted);
		if (bCardHover)
		{
			StFrame(Top, StGrow(R, 1.0f), WithAlpha(Gold, Pulse), 2.0f);
		}
	}

	// The controller's cursor (the mouse has its own).
	if (bPadCursor && Hover != 1)
	{
		const FVector2D C = Cursor;
		Top.Line(C, C + FVector2D(0.0, 22.0), Ink, 5.0f);
		Top.Line(C, C + FVector2D(15.0, 15.0), Ink, 5.0f);
		Top.Line(C, C + FVector2D(0.0, 20.0), Paper, 2.5f);
		Top.Line(C, C + FVector2D(13.0, 13.0), Paper, 2.5f);
	}

	// Notices.
	if (Now - NoticeAt < 2.5)
	{
		const float Fade = FMath::Clamp(static_cast<float>(2.5 - (Now - NoticeAt)) / 0.4f, 0.0f, 1.0f);
		const FPainter Note{Design, Elements, Layer + 4, Fade};
		const FBox2D Band(FVector2D(View.Min.X + 120.0, View.Max.Y - 62.0), FVector2D(View.Max.X - 120.0, View.Max.Y - 18.0));
		StRound(Note, Band, 12.0f, FLinearColor(0.004f, 0.006f, 0.016f, 0.9f));
		StText(Note, NoticeText, static_cast<float>(Band.GetCenter().X), static_cast<float>(Band.Min.Y) + 10.0f, 19.0f,
			static_cast<float>(Band.GetSize().X) - 24.0f, Gold, ETextAlign::Center, TEXT("Bold"));
	}

	// The keys along the bottom (the controller's when it was used last).
	Back.Box(0.0f, StBarTop, 1600.0f, 58.0f, FLinearColor(0.004f, 0.006f, 0.016f, 0.95f));
	const TCHAR* const GuideLine = bLeaveMenu
		? (bPadHints ? TEXT("↑↓：えらぶ　　{Confirm}：決定　　{Back}：つづける") : TEXT("クリック・↑↓ Enter：えらぶ　　Esc：つづける"))
		: bShapePanel
			? (bPadHints ? TEXT("{Confirm}：えらぶ　　{LB} / {RB}：形　　{DPad}←→：回転・たてよこ　　{Back}：とじる")
				: TEXT("クリック：えらぶ　　↑↓：形　　←→：回転　　ドラッグ：回転・たてよこ　　P・Esc：とじる"))
		: bPadHints && IsColourControl(Hover)
			? TEXT("{Confirm}（おしたまま動かす）：色をえらぶ　　{DPad}：こまかく調整（長押しで速く）　　{LB} / {RB}：どうぐ　　{X}：もどす　　{Y}：やりなおす　　{Back}：おわる")
		: bPadHints
			? TEXT("{Confirm}：描く　　{RStick}：回す　　{LT} / {RT}：拡大縮小　　{LB} / {RB}：どうぐ　　{X}：もどす　　{Y}：やりなおす　　{DPad}：太さ・こさ　　{Select}：左右対称　　{Back}：おわる")
			: TEXT("左ドラッグ：描く　　右ドラッグ：回す　　中ドラッグ：ずらす　　ホイール：拡大縮小　　Ctrl+Z：もどす　　[ ]：太さ　　B E G I：どうぐ　　Esc：おわる");
	StText(P, ChaosImpactHints::Text(Device, GuideLine), 800.0f, StBarTop + 16.0f, 17.0f, 1560.0f, Paper, ETextAlign::Center);

	if (bShapePanel)
	{
		PaintShapePanel(Design, Elements, Layer + 5, Hover);
		return Layer + 12;
	}
	// Leaving: keep, throw away, or go on drawing.
	if (bLeaveMenu)
	{
		const FPainter Dim{Design, Elements, Layer + 5};
		const FPainter Card{Design, Elements, Layer + 6};
		const FPainter Text{Design, Elements, Layer + 7};
		Dim.Box(-1400.0f, 0.0f, 4400.0f, 900.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));
		const FBox2D R(FVector2D(520.0f, 300.0f), FVector2D(1080.0f, 628.0f));
		StRound(Card, StGrow(R, 2.0f), 20.0f, WithAlpha(Ice, 0.45f));
		StRound(Card, R, 18.0f, FLinearColor(0.025f, 0.05f, 0.13f, 1.0f));
		StText(Text, TEXT("ペイントをおわる？"), 800.0f, 326.0f, 28.0f, 520.0f, Paper, ETextAlign::Center, TEXT("Black"));
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const FBox2D B = LeaveRect(Index);
			const bool bOn = LeaveChoice == Index;
			const FLinearColor Accent = Index == 0 ? Gold : Index == 1 ? Fire : Ice;
			StRound(Card, B, 12.0f, bOn ? Accent : StCard);
			StText(Text, StLeaveNames[Index], static_cast<float>(B.GetCenter().X), static_cast<float>(B.Min.Y) + 16.0f, 22.0f,
				static_cast<float>(B.GetSize().X) - 30.0f, bOn ? Ink : Paper, ETextAlign::Center, TEXT("Black"));
		}
		if (bPadCursor)
		{
			const FVector2D C = Cursor;
			Text.Line(C, C + FVector2D(0.0, 22.0), Ink, 5.0f);
			Text.Line(C, C + FVector2D(15.0, 15.0), Ink, 5.0f);
			Text.Line(C, C + FVector2D(0.0, 20.0), Paper, 2.5f);
			Text.Line(C, C + FVector2D(13.0, 13.0), Paper, 2.5f);
		}
		return Layer + 8;
	}
	return Layer + 5;
}

// ---- ペンの形 --------------------------------------------------------------------------------------------------------

namespace
{
	const TCHAR* const StShapeNames[] = {TEXT("まる"), TEXT("しかく"), TEXT("さんかく"), TEXT("ひしがた"), TEXT("ほし"), TEXT("ハート"), TEXT("画像")};

	FString StStampFolder()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Stamps"));
	}

	UTexture2D* StMakeStampTexture(const FChaosImpactStamp& Stamp, UObject* Outer)
	{
		if (Stamp.Width <= 0 || Stamp.Height <= 0 || Stamp.Pixels.Num() != Stamp.Width * Stamp.Height)
		{
			return nullptr;
		}
		UTexture2D* Texture = UTexture2D::CreateTransient(Stamp.Width, Stamp.Height, PF_B8G8R8A8);
		if (!Texture)
		{
			return nullptr;
		}
		Texture->SRGB = true;
		void* Data = Texture->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, Stamp.Pixels.GetData(), Stamp.Pixels.Num() * sizeof(FColor));
		Texture->GetPlatformData()->Mips[0].BulkData.Unlock();
		Texture->UpdateResource();
		return Texture;
	}
}

FBox2D UChaosImpactPaintStudio::BrushCardRect()
{
	return FBox2D(FVector2D(StRight, 712.0f), FVector2D(StRight + StRightWidth, 812.0f));
}

FBox2D UChaosImpactPaintStudio::ShapePanelRect()
{
	return FBox2D(FVector2D(420.0f, 140.0f), FVector2D(1180.0f, 808.0f));
}

FBox2D UChaosImpactPaintStudio::ShapeRect(const int32 Index)
{
	const FVector2D At(452.0f + Index * 102.0f, 226.0f);
	return FBox2D(At, At + FVector2D(90.0f, 104.0f));
}

FBox2D UChaosImpactPaintStudio::ShapeSliderTrack(const int32 Index)
{
	const float Top = 398.0f + Index * 76.0f;
	return FBox2D(FVector2D(470.0f, Top), FVector2D(1130.0f, Top + 14.0f));
}

FBox2D UChaosImpactPaintStudio::StampFileRect()
{
	return FBox2D(FVector2D(900.0f, 548.0f), FVector2D(1148.0f, 594.0f));
}

FBox2D UChaosImpactPaintStudio::StampRect(const int32 Index)
{
	const FVector2D At(452.0f + Index * 87.0f, 610.0f);
	return FBox2D(At, At + FVector2D(78.0f, 78.0f));
}

FBox2D UChaosImpactPaintStudio::ShapeCloseRect()
{
	return FBox2D(FVector2D(690.0f, 734.0f), FVector2D(910.0f, 786.0f));
}

void UChaosImpactPaintStudio::SetShapePanel(const bool bInOpen)
{
	if (bShapePanel == bInOpen)
	{
		return;
	}
	Release();
	bShapePanel = bInOpen;
	ChaosImpactSfx::Play2D(Controller.Get(), bInOpen ? EChaosImpactSfx::UiOpen : EChaosImpactSfx::UiBack);
}

void UChaosImpactPaintStudio::SetShape(const EChaosImpactPenShape Shape)
{
	const bool bWasStamp = Brush.Shape == EChaosImpactPenShape::Stamp;
	Brush.Shape = Shape;
	if (Shape == EChaosImpactPenShape::Stamp && Brush.Stamp.IsValid() && Brush.Stamp->Height > 0)
	{
		// A picture keeps its own proportions.
		Brush.Aspect = static_cast<float>(Brush.Stamp->Width) / Brush.Stamp->Height;
	}
	else if (bWasStamp)
	{
		Brush.Aspect = 1.0f;
	}
	if (Tool == ETool::Fill || Tool == ETool::Picker)
	{
		SetTool(ETool::Pen);
	}
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
}

void UChaosImpactPaintStudio::UseStamp(const TSharedPtr<FChaosImpactStamp>& Stamp)
{
	Brush.Stamp = Stamp;
	if (Stamp.IsValid())
	{
		SetShape(EChaosImpactPenShape::Stamp);
	}
}

float UChaosImpactPaintStudio::GetShapeSlider(const int32 Slider) const
{
	if (Slider == 0)
	{
		return FMath::Fmod(Brush.Angle + 360.0f, 360.0f) / 360.0f;
	}
	// Width to height from a quarter to four times, even in the middle (on a doubling scale).
	return FMath::Clamp((FMath::Log2(FMath::Clamp(Brush.Aspect, 0.25f, 4.0f)) + 2.0f) / 4.0f, 0.0f, 1.0f);
}

void UChaosImpactPaintStudio::SetShapeSlider(const int32 Slider, const float Amount)
{
	const float A = FMath::Clamp(Amount, 0.0f, 1.0f);
	if (Slider == 0)
	{
		// (Whole degrees; straight once it is close.)
		float Angle = FMath::RoundToFloat(A * 360.0f);
		for (const float Snap : {0.0f, 90.0f, 180.0f, 270.0f, 360.0f})
		{
			Angle = FMath::Abs(Angle - Snap) <= 2.0f ? Snap : Angle;
		}
		Brush.Angle = Angle >= 360.0f ? 0.0f : Angle;
	}
	else
	{
		const float Doubling = A * 4.0f - 2.0f;
		Brush.Aspect = FMath::Abs(Doubling) < 0.06f ? 1.0f : FMath::Pow(2.0f, Doubling);
	}
}

void UChaosImpactPaintStudio::LoadStamps()
{
	Stamps.Reset();
	StampTextures.Reset();
	StampBrushes.Reset();
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(StStampFolder(), TEXT("*.png")), true, false);
	// Newest first.
	Files.Sort([](const FString& A, const FString& B)
	{
		return IFileManager::Get().GetTimeStamp(*FPaths::Combine(StStampFolder(), A)) > IFileManager::Get().GetTimeStamp(*FPaths::Combine(StStampFolder(), B));
	});
	for (const FString& File : Files)
	{
		if (Stamps.Num() >= MaxStampsShown)
		{
			break;
		}
		TSharedPtr<FChaosImpactStamp> Stamp = MakeShared<FChaosImpactStamp>();
		if (!ChaosImpactBodyPaint::LoadStamp(FPaths::Combine(StStampFolder(), File), *Stamp))
		{
			continue;
		}
		UTexture2D* Texture = StMakeStampTexture(*Stamp, this);
		Stamps.Add(Stamp);
		StampTextures.Add(Texture);
		FSlateBrush Picture;
		Picture.SetResourceObject(Texture);
		Picture.ImageSize = FVector2D(Stamp->Width, Stamp->Height);
		Picture.DrawAs = ESlateBrushDrawType::Image;
		StampBrushes.Add(Picture);
	}
}

void UChaosImpactPaintStudio::PickStamp(const int32 Index)
{
	if (!Stamps.IsValidIndex(Index))
	{
		return;
	}
	StampChoice = Index;
	UseStamp(Stamps[Index]);
}

void UChaosImpactPaintStudio::ChooseStampFile()
{
#if PLATFORM_WINDOWS
	// The computer's own file window (the game waits while it is open).
	HWND Owner = nullptr;
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->GetWindow().IsValid() && GEngine->GameViewport->GetWindow()->GetNativeWindow().IsValid())
	{
		Owner = static_cast<HWND>(GEngine->GameViewport->GetWindow()->GetNativeWindow()->GetOSWindowHandle());
	}
	wchar_t Chosen[2048] = {};
	OPENFILENAMEW Dialog = {};
	Dialog.lStructSize = sizeof(Dialog);
	Dialog.hwndOwner = Owner;
	Dialog.lpstrFilter = L"画像 (PNG, JPEG, BMP)\0*.png;*.jpg;*.jpeg;*.bmp\0\0";
	Dialog.lpstrFile = Chosen;
	Dialog.nMaxFile = UE_ARRAY_COUNT(Chosen);
	Dialog.lpstrTitle = L"スタンプにする画像をえらぶ";
	Dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
	Release();
	if (!GetOpenFileNameW(&Dialog))
	{
		return;
	}
	TSharedPtr<FChaosImpactStamp> Stamp = MakeShared<FChaosImpactStamp>();
	if (!ChaosImpactBodyPaint::LoadStamp(FString(Chosen), *Stamp))
	{
		Notify(TEXT("この画像は読みこめませんでした"));
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
		return;
	}
	// Kept (made small) to stamp with again next time.
	IFileManager::Get().MakeDirectory(*StStampFolder(), true);
	FString Name = FPaths::MakeValidFileName(Stamp->Name).Left(40);
	Name = Name.IsEmpty() ? FString(TEXT("stamp")) : Name;
	FString File = FPaths::Combine(StStampFolder(), Name + TEXT(".png"));
	for (int32 Number = 2; IFileManager::Get().FileExists(*File) && Number < 1000; ++Number)
	{
		File = FPaths::Combine(StStampFolder(), FString::Printf(TEXT("%s_%d.png"), *Name, Number));
	}
	ChaosImpactBodyPaint::SaveStamp(*Stamp, File);
	LoadStamps();
	PickStamp(0);
	Notify(TEXT("画像をスタンプにしました。キャラをクリックすると押せます"));
#endif
}

void UChaosImpactPaintStudio::PaintTip(const FPainter& P, const FVector2D& Centre, const float Radius, const EChaosImpactPenShape Shape,
	const FLinearColor& Colour, const bool bWithTurn) const
{
	const float Turn = bWithTurn ? FMath::DegreesToRadians(Brush.Angle) : 0.0f;
	const float Aspect = bWithTurn ? FMath::Clamp(Brush.Aspect, 0.1f, 10.0f) : 1.0f;
	const float HalfW = Aspect >= 1.0f ? 1.0f : Aspect;
	const float HalfH = Aspect >= 1.0f ? 1.0f / Aspect : 1.0f;
	if (Shape == EChaosImpactPenShape::Stamp)
	{
		const int32 Index = bWithTurn ? StampChoice : INDEX_NONE;
		const FSlateBrush* Picture = StampBrushes.IsValidIndex(Index) ? &StampBrushes[Index] : nullptr;
		if (!Picture)
		{
			// (No picture: a framed square with a little mountain and sun.)
			StFrame(P, FBox2D(Centre - FVector2D(Radius * 0.8f), Centre + FVector2D(Radius * 0.8f)), Colour, 2.5f);
			P.Line(Centre + FVector2D(-Radius * 0.6f, Radius * 0.5f), Centre + FVector2D(-Radius * 0.1f, -Radius * 0.15f), Colour, 2.5f);
			P.Line(Centre + FVector2D(-Radius * 0.1f, -Radius * 0.15f), Centre + FVector2D(Radius * 0.6f, Radius * 0.5f), Colour, 2.5f);
			P.Disc(Centre + FVector2D(Radius * 0.35f, -Radius * 0.4f), Radius * 0.14f, Colour);
			return;
		}
		const FVector2f Size(Radius * 2.0f * HalfW, Radius * 2.0f * HalfH);
		FSlateDrawElement::MakeBox(P.Elements, P.Layer,
			P.Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(FVector2f(Centre) - Size * 0.5f), FSlateRenderTransform(FQuat2f(Turn)), FVector2f(0.5f, 0.5f)),
			Picture, ESlateDrawEffect::None, WithAlpha(FLinearColor::White, P.Alpha * Colour.A));
		return;
	}
	const TArray<FVector2f> Outline = ChaosImpactBodyPaint::ShapeOutline(Shape);
	const float Cos = FMath::Cos(Turn), Sin = FMath::Sin(Turn);
	const auto ToScreen = [&](const FVector2f& Point)
	{
		const float X = Point.X * HalfW, Y = Point.Y * HalfH;
		const float TX = X * Cos + Y * Sin, TY = -X * Sin + Y * Cos;
		return Centre + FVector2D(TX, -TY) * Radius;
	};
	// A fan of triangles from the middle (the star and the heart are not convex).
	for (int32 Index = 0; Index < Outline.Num(); ++Index)
	{
		HudPoly(P, {Centre, ToScreen(Outline[Index]), ToScreen(Outline[(Index + 1) % Outline.Num()])}, SolidFill(Colour), 1);
	}
}

void UChaosImpactPaintStudio::PaintShapePanel(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer, const int32 Hover) const
{
	const float Pulse = 0.65f + 0.35f * FMath::Sin(static_cast<float>(FPlatformTime::Seconds() - OpenedAt) * 6.0f);
	const FPainter Dim{Design, Elements, Layer};
	const FPainter Card{Design, Elements, Layer + 1};
	const FPainter P{Design, Elements, Layer + 2};
	const FPainter Top{Design, Elements, Layer + 3};
	Dim.Box(-1400.0f, 0.0f, 4400.0f, StBarTop, FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
	const FBox2D R = ShapePanelRect();
	StRound(Card, StGrow(R, 2.0f), 20.0f, WithAlpha(Ice, 0.45f));
	StRound(Card, R, 18.0f, FLinearColor(0.025f, 0.05f, 0.13f, 1.0f));
	P.Text(TEXT("ペンの形"), 452.0f, 160.0f, 30.0f, Paper, ETextAlign::Left, TEXT("BlackItalic"));
	{
		const float After = 452.0f + HudMeasure(TEXT("ペンの形"), 30.0f, TEXT("BlackItalic")) + 24.0f;
		StText(P, TEXT("形・回転・たてよこを決めて描こう（消しゴムも同じ形で消せます）"), After, 174.0f, 16.0f, 1148.0f - After, Muted);
	}
	const FLinearColor Ink2 = Tool == ETool::Eraser ? FLinearColor(1.0f, 0.6f, 0.7f, 1.0f) : StShown(Brush.Colour);
	// The shapes.
	for (int32 Index = 0; Index < static_cast<int32>(EChaosImpactPenShape::Count); ++Index)
	{
		const FBox2D B = ShapeRect(Index);
		const bool bOn = static_cast<int32>(Brush.Shape) == Index;
		const bool bOver = Hover == 1200 + Index;
		StRound(Card, B, 12.0f, bOn ? StCardOn : StCard);
		if (bOn)
		{
			StFrame(Top, StGrow(B, 1.0f), Gold, 3.0f);
		}
		else if (bOver)
		{
			StFrame(Top, StGrow(B, 1.0f), WithAlpha(Gold, Pulse), 2.0f);
		}
		PaintTip(P, FVector2D(B.GetCenter().X, B.Min.Y + 40.0f), 24.0f, static_cast<EChaosImpactPenShape>(Index),
			Index == static_cast<int32>(EChaosImpactPenShape::Stamp) ? Paper : Ink2, false);
		StText(P, StShapeNames[Index], static_cast<float>(B.GetCenter().X), static_cast<float>(B.Max.Y) - 28.0f, 16.0f, 84.0f, bOn ? Gold : Paper,
			ETextAlign::Center, TEXT("Black"));
	}
	// Its turn and its width to height.
	for (int32 Slider = 0; Slider < 2; ++Slider)
	{
		const FBox2D Track = ShapeSliderTrack(Slider);
		const float Amount = GetShapeSlider(Slider);
		const bool bActive = Dragging == 1210 + Slider || Hover == 1210 + Slider;
		P.Text(Slider == 0 ? TEXT("回転") : TEXT("たて・よこ"), static_cast<float>(Track.Min.X), static_cast<float>(Track.Min.Y) - 28.0f, 18.0f, Paper,
			ETextAlign::Left, TEXT("Black"));
		const FString Value = Slider == 0 ? FString::Printf(TEXT("%d°"), FMath::RoundToInt(Brush.Angle))
			: FMath::IsNearlyEqual(Brush.Aspect, 1.0f, 0.01f) ? FString(TEXT("おなじ"))
			: Brush.Aspect > 1.0f ? FString::Printf(TEXT("よこ長 %.1f倍"), Brush.Aspect) : FString::Printf(TEXT("たて長 %.1f倍"), 1.0f / Brush.Aspect);
		P.Text(Value, static_cast<float>(Track.Max.X), static_cast<float>(Track.Min.Y) - 28.0f, 18.0f, bActive ? Gold : Paper, ETextAlign::Right, TEXT("Bold"));
		StRound(Card, Track, 7.0f, StCard);
		if (Slider == 0)
		{
			StRound(P, FBox2D(Track.Min, FVector2D(Track.Min.X + Track.GetSize().X * Amount, Track.Max.Y)), 7.0f, bActive ? Gold : Ice);
		}
		else
		{
			// (Even in the middle: the bar from there to the knob.)
			const double Mid = Track.Min.X + Track.GetSize().X * 0.5;
			const double Knob = Track.Min.X + Track.GetSize().X * Amount;
			StRound(P, FBox2D(FVector2D(FMath::Min(Mid, Knob), Track.Min.Y), FVector2D(FMath::Max(Mid, Knob) + 1.0, Track.Max.Y)), 7.0f, bActive ? Gold : Ice);
			P.Box(static_cast<float>(Mid) - 1.0f, static_cast<float>(Track.Min.Y) - 4.0f, 2.0f, static_cast<float>(Track.GetSize().Y) + 8.0f, WithAlpha(Paper, 0.6f));
		}
		const FVector2D Knob(Track.Min.X + Track.GetSize().X * Amount, Track.GetCenter().Y);
		Top.Disc(Knob, bActive ? 12.0f : 10.0f, Paper);
		Top.Ring(Knob, bActive ? 12.0f : 10.0f, Ink, 2.0f, 24);
	}
	// The pictures to stamp.
	P.Text(TEXT("画像スタンプ"), 452.0f, 534.0f, 20.0f, Paper, ETextAlign::Left, TEXT("Black"));
	StText(P, IsStPhone() ? TEXT("PC版で入れた画像が使えます") : TEXT("PNGの透明はそのまま。キャラをクリックした所に1回ずつ押せます"),
		452.0f, 566.0f, 15.0f, IsStPhone() ? 680.0f : 430.0f, Muted);
	if (!IsStPhone())
	{
		const FBox2D B = StampFileRect();
		StRound(Card, B, 10.0f, Hover == 1220 ? StCardOn : StCard);
		if (Hover == 1220)
		{
			StFrame(Top, StGrow(B, 1.0f), WithAlpha(Gold, Pulse), 2.0f);
		}
		StText(P, TEXT("画像をえらぶ…"), static_cast<float>(B.GetCenter().X), static_cast<float>(B.Min.Y) + 11.0f, 18.0f, 220.0f, Paper, ETextAlign::Center,
			TEXT("Black"));
	}
	for (int32 Index = 0; Index < MaxStampsShown && !Stamps.IsEmpty(); ++Index)
	{
		const FBox2D B = StampRect(Index);
		const bool bHas = StampBrushes.IsValidIndex(Index);
		const bool bOn = bHas && StampChoice == Index && Brush.Shape == EChaosImpactPenShape::Stamp;
		StRound(Card, B, 10.0f, bHas ? FLinearColor(0.12f, 0.14f, 0.2f, 1.0f) : FLinearColor(0.035f, 0.055f, 0.12f, 1.0f));
		if (bHas)
		{
			// The picture in its tile, its proportions kept.
			const FVector2D Size = StampBrushes[Index].ImageSize;
			const float Fit = static_cast<float>(FMath::Min((B.GetSize().X - 10.0) / FMath::Max(Size.X, 1.0), (B.GetSize().Y - 10.0) / FMath::Max(Size.Y, 1.0)));
			const FVector2f Shown(Size.X * Fit, Size.Y * Fit);
			FSlateDrawElement::MakeBox(P.Elements, P.Layer, P.Geometry.ToPaintGeometry(Shown, FSlateLayoutTransform(FVector2f(B.GetCenter()) - Shown * 0.5f)),
				&StampBrushes[Index], ESlateDrawEffect::None, FLinearColor::White);
		}
		if (bOn)
		{
			StFrame(Top, StGrow(B, 1.0f), Gold, 3.0f);
		}
		else if (bHas && Hover == 1230 + Index)
		{
			StFrame(Top, StGrow(B, 1.0f), WithAlpha(Gold, Pulse), 2.0f);
		}
	}
	if (Stamps.IsEmpty())
	{
		StText(P, IsStPhone() ? TEXT("まだ画像がありません") : TEXT("まだ画像がありません（「画像をえらぶ…」から入れられます）"), 800.0f, 638.0f, 17.0f, 680.0f,
			WithAlpha(Muted, 0.9f), ETextAlign::Center);
	}
	// とじる.
	const FBox2D Close = ShapeCloseRect();
	StRound(Card, Close, 12.0f, Hover == 1240 ? Ice : StCard);
	StText(P, ChaosImpactHints::Text(ChaosImpactHints::GetDevice(Controller.Get()), TEXT("とじる")), static_cast<float>(Close.GetCenter().X),
		static_cast<float>(Close.Min.Y) + 12.0f, 22.0f, 200.0f, Hover == 1240 ? Ink : Paper, ETextAlign::Center, TEXT("Black"));
	if (bPadCursor)
	{
		const FVector2D C = Cursor;
		Top.Line(C, C + FVector2D(0.0, 22.0), Ink, 5.0f);
		Top.Line(C, C + FVector2D(15.0, 15.0), Ink, 5.0f);
		Top.Line(C, C + FVector2D(0.0, 20.0), Paper, 2.5f);
		Top.Line(C, C + FVector2D(13.0, 13.0), Paper, 2.5f);
	}
}

// ---- スマホから ---------------------------------------------------------------------------------------------------------

UTexture* UChaosImpactPaintStudio::GetViewPicture() const
{
	return Cast<UTexture>(PictureBrush.GetResourceObject());
}

void UChaosImpactPaintStudio::RemotePen(const int32 Phase, const FVector2D& ViewUV)
{
	if (!bOpen || bLeaveMenu || bShapePanel)
	{
		return;
	}
	const FBox2D View = GetViewRect();
	const FVector2D Point = View.Min + FVector2D(FMath::Clamp(ViewUV.X, 0.0, 1.0), FMath::Clamp(ViewUV.Y, 0.0, 1.0)) * View.GetSize();
	// (The PC's screen shows where the phone draws.)
	Cursor = Point;
	bPadCursor = false;
	if (Phase == 0)
	{
		Release();
		Press(Point, false);
	}
	else if (Phase == 1)
	{
		if (bPenDown)
		{
			PaintAlong(LastPaintPoint, Point, false);
			LastPaintPoint = Point;
		}
	}
	else if (Phase == 3)
	{
		if (bPenDown)
		{
			bPenDown = false;
			Surface.CancelStroke();
		}
	}
	else
	{
		Release();
	}
	UpdateCursorRing();
}

void UChaosImpactPaintStudio::RemoteView(const float TurnYaw, const float TurnPitch, const float ZoomBy, const FVector2D& SlideBy)
{
	if (!bOpen || bLeaveMenu)
	{
		return;
	}
	const float Reach = Surface.IsBuilt() ? static_cast<float>(Surface.GetBounds().GetExtent().Size()) : 120.0f;
	// (A slide of the whole view's height moves it by about the model's own size, as the PC's middle drag does.)
	const float PerView = Reach * 2.2f / ViewZoom;
	SetView(ViewYaw + TurnYaw, ViewPitch + TurnPitch, ViewZoom * FMath::Max(ZoomBy, 0.01f), ViewPan + FVector2D(-SlideBy.X, SlideBy.Y) * PerView);
}

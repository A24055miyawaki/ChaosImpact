#include "ChaosImpactColourEdit.h"
#include "ChaosImpactCharacterSelect.h"

#include "ChaosImpactCharacterPreview.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactBodyPaint.h"
#include "ChaosImpactCustomColour.h"
#include "ChaosImpactHints.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactPaintStudio.h"
#include "ChaosImpactPuppetComponent.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactScreen.h"
#include "ChaosImpactSettings.h"
#include "ChaosImpactSfx.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	using namespace ChaosImpactPaint;
	using namespace ChaosImpactCustomColour;
	using EArea = UChaosImpactColourEdit::EArea;

	// Layout in the 1600 x 900 design space (as the character select): icons left, the model in the middle with the
	// buttons under it, on the right the presets, the parts and the colour picker, the guide bar along the bottom.
	constexpr int32 GridColumns = 4;
	constexpr float Tile = 104.0f;
	constexpr float TileGap = 8.0f;
	constexpr float CeGridLeft = 70.0f;
	constexpr float CeGridTop = 150.0f;
	constexpr float PreviewLeft = 560.0f;
	constexpr float PreviewTop = 118.0f;
	constexpr float PreviewWidth = 420.0f;
	constexpr float PreviewHeight = 560.0f;
	constexpr float ButtonsTop = 702.0f;
	constexpr float RightLeft = 1010.0f;
	constexpr float RightWidth = 540.0f;
	constexpr float ChipTop = 150.0f;
	constexpr float ChipSize = 52.0f;
	constexpr float ChipGap = 8.0f;
	constexpr float PartsTop = 248.0f;
	constexpr float PartHeight = 38.0f;
	constexpr float PartGap = 5.0f;
	constexpr float PickerTop = 556.0f;
	// The palette.
	constexpr float Swatch = 33.0f;
	constexpr float SwatchGap = 5.0f;
	// The fine picker (Photoshop's colour wheel): a hue ring round a saturation x brightness square.
	constexpr float RingOuter = 114.0f;
	constexpr float RingWidth = 20.0f;
	constexpr float SquareHalf = 62.0f;
	constexpr float SlidersLeft = 1262.0f;
	constexpr float SliderWidth = 288.0f;
	constexpr float SliderHeight = 28.0f;
	constexpr float SliderGap = 6.0f;
	constexpr int32 Sliders = 6;
	const TCHAR* const SliderNames[Sliders] = {TEXT("H"), TEXT("S"), TEXT("B"), TEXT("R"), TEXT("G"), TEXT("B")};
	// The colours used last, then 元の色.
	constexpr float RecentTop = 800.0f;
	constexpr float RecentSize = 28.0f;
	constexpr float RecentGap = 4.0f;
	constexpr float CeBarTop = 842.0f;
	const TCHAR* const ButtonNames[] = {TEXT("保存"), TEXT("別に保存"), TEXT("名前"), TEXT("けす"), TEXT("もどる")};
	constexpr int32 Buttons = UE_ARRAY_COUNT(ButtonNames);
	/** A drag on the model turns it. */
	constexpr int32 DragModel = 100;

	/**
	 * スマホ版 (2026-11-17, as the settings screen): the model always large, three tabs (キャラ / 色をぬる / プリセット) choosing
	 * what the panel beside it shows, and 保存 / もどる as big buttons. Sideways: the tabs, ペイント, 保存 and もどる down the
	 * left, the model in the middle (the preset buttons under it), the panel on the right. Upright: the model top left with
	 * its name, ペイント and the preset buttons beside it, the tabs as chips across, the panel under them, 保存 and もどる at the
	 * foot. No keys named; every word fitted.
	 */
	struct FCePhone
	{
		bool bUpright = false;
		FBox2D Preview, Panel, Inner, Save, Back, Paint;
		FBox2D Tabs[3];
		/** 別に保存, 名前, けす. */
		FBox2D Small[3];
		float PartH = 64.0f, PartGap = 10.0f, ModeH = 54.0f;
	};

	bool IsCePhone()
	{
		return UChaosImpactMenuWidget::IsPhoneBuild();
	}

	FCePhone MakeCePhone(const bool bUpright)
	{
		FCePhone L;
		L.bUpright = bUpright;
		if (!bUpright)
		{
			for (int32 Tab = 0; Tab < 3; ++Tab)
			{
				L.Tabs[Tab] = FBox2D(FVector2D(40.0f, 108.0f + Tab * 104.0f), FVector2D(340.0f, 200.0f + Tab * 104.0f));
			}
			L.Paint = FBox2D(FVector2D(40.0f, 440.0f), FVector2D(340.0f, 540.0f));
			L.Save = FBox2D(FVector2D(40.0f, 636.0f), FVector2D(340.0f, 736.0f));
			L.Back = FBox2D(FVector2D(40.0f, 756.0f), FVector2D(340.0f, 856.0f));
			L.Preview = FBox2D(FVector2D(362.0f, 92.0f), FVector2D(758.0f, 620.0f));
			for (int32 Button = 0; Button < 3; ++Button)
			{
				const float X = 362.0f + Button * 136.0f;
				L.Small[Button] = FBox2D(FVector2D(X, 676.0f), FVector2D(X + 124.0f, 776.0f));
			}
			L.Panel = FBox2D(FVector2D(780.0f, 90.0f), FVector2D(1570.0f, 860.0f));
		}
		else
		{
			L.Preview = FBox2D(FVector2D(40.0f, 120.0f), FVector2D(430.0f, 640.0f));
			L.Paint = FBox2D(FVector2D(450.0f, 300.0f), FVector2D(860.0f, 396.0f));
			for (int32 Button = 0; Button < 3; ++Button)
			{
				const float Y = 412.0f + Button * 86.0f;
				L.Small[Button] = FBox2D(FVector2D(450.0f, Y), FVector2D(860.0f, Y + 76.0f));
			}
			const float ChipW = (840.0f - 24.0f) / 3.0f;
			for (int32 Tab = 0; Tab < 3; ++Tab)
			{
				const float X = 30.0f + Tab * (ChipW + 12.0f);
				L.Tabs[Tab] = FBox2D(FVector2D(X, 680.0f), FVector2D(X + ChipW, 776.0f));
			}
			L.Panel = FBox2D(FVector2D(30.0f, 796.0f), FVector2D(870.0f, 1430.0f));
			L.Save = FBox2D(FVector2D(30.0f, 1450.0f), FVector2D(440.0f, 1556.0f));
			L.Back = FBox2D(FVector2D(460.0f, 1450.0f), FVector2D(870.0f, 1556.0f));
		}
		L.Inner = FBox2D(L.Panel.Min + FVector2D(20.0f, 20.0f), L.Panel.Max - FVector2D(20.0f, 20.0f));
		return L;
	}

	const FCePhone& CePhone()
	{
		static const FCePhone Sideways = MakeCePhone(false);
		static const FCePhone Upright = MakeCePhone(true);
		return UChaosImpactMenuWidget::IsUprightCanvas() ? Upright : Sideways;
	}

	/** The panel's 色 page: the parts (three across, two lines), then パレット / こまかく with the recent colours, then the picker. */
	float CeModeTop()
	{
		const FCePhone& L = CePhone();
		return static_cast<float>(L.Inner.Min.Y) + 2.0f * (L.PartH + L.PartGap);
	}
	float CePickerTop()
	{
		return CeModeTop() + CePhone().ModeH + 16.0f;
	}
	/** The fine picker's ring on a phone (a thumb's size). */
	constexpr float PhoneRingOuter = 120.0f;
	constexpr float PhoneRingWidth = 26.0f;
	constexpr float PhoneSquareHalf = 64.0f;
	/** The recent colours a phone's row has room for. */
	int32 CeRecentSlots()
	{
		const FCePhone& L = CePhone();
		const float Room = static_cast<float>(L.Inner.GetSize().X) - 330.0f - 140.0f;
		return FMath::Clamp(FMath::FloorToInt((Room + 6.0f) / 50.0f), 1, MaxRecent);
	}

	bool CeIsAny(const FKey& Key, std::initializer_list<FKey> Keys)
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

	const FSlateBrush& CeRoundBrush(const float Radius)
	{
		static const FSlateRoundedBoxBrush Small(FLinearColor::White, 8.0f);
		static const FSlateRoundedBoxBrush Medium(FLinearColor::White, 16.0f);
		static const FSlateRoundedBoxBrush Large(FLinearColor::White, 28.0f);
		return Radius <= 10.0f ? Small : Radius <= 18.0f ? Medium : Large;
	}

	void RoundBox(const FPainter& P, const FBox2D& R, const float Radius, const FLinearColor& Color)
	{
		const FVector2D Size = R.GetSize();
		if (Size.X <= 0.0 || Size.Y <= 0.0 || P.Alpha * Color.A <= 0.001f)
		{
			return;
		}
		FSlateDrawElement::MakeBox(P.Elements, P.Layer,
			P.Geometry.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(R.Min))),
			&CeRoundBrush(Radius), ESlateDrawEffect::None, WithAlpha(Color, P.Alpha));
	}

	void DrawFrame(const FPainter& P, const FBox2D& R, const FLinearColor& Color, const float Width)
	{
		const FVector2D S = R.GetSize();
		P.Box(R.Min.X, R.Min.Y, S.X, Width, Color);
		P.Box(R.Min.X, R.Max.Y - Width, S.X, Width, Color);
		P.Box(R.Min.X, R.Min.Y, Width, S.Y, Color);
		P.Box(R.Max.X - Width, R.Min.Y, Width, S.Y, Color);
	}

	FBox2D Grow(const FBox2D& R, const float By)
	{
		return FBox2D(R.Min - FVector2D(By), R.Max + FVector2D(By));
	}

	/** Screen colours: the colours are sRGB values, drawn as such. */
	FLinearColor Shown(const FColor& Colour)
	{
		return FLinearColor(Colour);
	}

	/** A smooth run of colours across R (left to right, or top to bottom). */
	void Gradient(const FPainter& P, const FBox2D& R, const TArray<FLinearColor>& Colours, const bool bAcross = true)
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

	void PaintSwatch(const FPainter& P, const FBox2D& R, const bool bOn, const FColor& Colour)
	{
		if (bOn)
		{
			RoundBox(P, R, 8.0f, Shown(Colour));
			return;
		}
		// As it is: crossed out.
		RoundBox(P, R, 8.0f, FLinearColor(0.08f, 0.1f, 0.16f, 1.0f));
		P.Line(FVector2D(R.Min.X + 6.0f, R.Max.Y - 6.0f), FVector2D(R.Max.X - 6.0f, R.Min.Y + 6.0f), WithAlpha(Paper, 0.7f), 3.0f);
	}

	FSlateBrush CeMakePictureBrush(AChaosImpactCharacterPreview* Stage)
	{
		FSlateBrush Brush;
		if (Stage && Stage->GetPicture())
		{
			Brush.SetResourceObject(Stage->GetPicture());
		}
		Brush.ImageSize = FVector2D(AChaosImpactCharacterPreview::PictureWidth, AChaosImpactCharacterPreview::PictureHeight);
		Brush.DrawAs = ESlateBrushDrawType::Image;
		return Brush;
	}

	void PaintPicture(const FPainter& P, const FSlateBrush& Brush, const FBox2D& R, const FLinearColor& Tint = FLinearColor::White)
	{
		if (!Brush.GetResourceObject())
		{
			return;
		}
		FSlateDrawElement::MakeBox(P.Elements, P.Layer,
			P.Geometry.ToPaintGeometry(FVector2f(R.GetSize()), FSlateLayoutTransform(FVector2f(R.Min))),
			&Brush, ESlateDrawEffect::None, WithAlpha(Tint, P.Alpha));
	}

	/** (2026-11-24) As in the character select: the former President only once solo mode is cleared (black shape, a ??? name, till then). */
	bool IsUnlocked(const int32 Index)
	{
		return UChaosImpactCharacterSelect::IsTileUnlocked(Index);
	}
}

void UChaosImpactColourEdit::Open(AChaosImpactPlayerController* InController)
{
	Close();
	Controller = InController;
	UWorld* World = InController ? InController->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	bOpen = true;
	OpenedAt = FPlatformTime::Seconds();
	PhonePage = 0;
	PhonePageAt = OpenedAt;
	bOfferApply = InController->IsColourEditApplyOffered();
	bApplyAsk = false;
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Parameters.ObjectFlags |= RF_Transient;
	Preview = World->SpawnActor<AChaosImpactCharacterPreview>(AChaosImpactCharacterPreview::StaticClass(),
		FVector(0.0f, -110000.0f, 40000.0f), FRotator::ZeroRotator, Parameters);
	PreviewBrush = CeMakePictureBrush(Preview);
	Portraits.Init(nullptr, ChaosImpactRoster::Num());
	PortraitBrushes.Init(FSlateBrush(), ChaosImpactRoster::Num());
	PortraitBornAt.Init(0.0, ChaosImpactRoster::Num());
	PortraitsMade = 0;
	ViewYaw = -22.0f;
#if !UE_BUILD_SHIPPING
	// Development: -CIDevCharacter=<index> opens on that character, -CIColourEditFine on the fine picker, and
	// -CIColourEditYaw=<degrees> turns the model (screenshots of each one's parts from all round).
	FParse::Value(FCommandLine::Get(), TEXT("CIDevCharacter="), Character);
	bFine = FParse::Param(FCommandLine::Get(), TEXT("CIColourEditFine"));
	FParse::Value(FCommandLine::Get(), TEXT("CIColourEditYaw="), ViewYaw);
#endif
	SelectCharacter(Character);
	Area = EArea::Characters;
#if !UE_BUILD_SHIPPING
	// Development: -CIColourEditNaming opens on the name entry (a screenshot of it).
	if (FParse::Param(FCommandLine::Get(), TEXT("CIColourEditNaming")))
	{
		OpenNaming();
	}
#endif
}

void UChaosImpactColourEdit::Close()
{
	if (Studio && Studio->IsOpen())
	{
		Studio->Finish(true);
		Studio->ConsumeResult();
	}
	if (IsValid(Preview))
	{
		Preview->Destroy();
	}
	Preview = nullptr;
	for (AChaosImpactCharacterPreview* Stage : Portraits)
	{
		if (IsValid(Stage))
		{
			Stage->Destroy();
		}
	}
	Portraits.Reset();
	PortraitBrushes.Reset();
	PortraitBornAt.Reset();
	Dragging = INDEX_NONE;
	Naming.Close();
	bOpen = false;
}

int32 UChaosImpactColourEdit::PartCount() const
{
	return GetPartCount(Character);
}

int32 UChaosImpactColourEdit::PresetChips() const
{
	const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
	const int32 Saved = Colours ? Colours->GetPresets(Character).Num() : 0;
	// Each saved one, then 新規 while there is room.
	return Saved + (Saved < MaxPresets ? 1 : 0);
}

int32 UChaosImpactColourEdit::RecentCount() const
{
	const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
	const int32 Count = Colours ? Colours->GetRecent().Num() : 0;
	// (スマホ版: as many as its row has room for.)
	return IsCePhone() ? FMath::Min(Count, CeRecentSlots()) : Count;
}

FColor UChaosImpactColourEdit::RecentColour(const int32 Index) const
{
	const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
	return Colours && Colours->GetRecent().IsValidIndex(Index) ? Colours->GetRecent()[Index] : FColor::White;
}

FColor UChaosImpactColourEdit::PartColour(const int32 Part, bool* bOutOn) const
{
	FColor Colour(200, 200, 200);
	const bool bOn = GetPart(Working, Part, Colour);
	if (bOutOn)
	{
		*bOutOn = bOn;
	}
	return Colour;
}

void UChaosImpactColourEdit::SelectCharacter(const int32 InCharacter)
{
	if (!IsUnlocked(ChaosImpactRoster::ClampIndex(InCharacter)))
	{
		// Not open yet: the cursor may rest on it, but it is not taken.
		CharacterCursor = ChaosImpactRoster::ClampIndex(InCharacter);
		if (!IsUnlocked(Character))
		{
			Character = 0;
		}
		return;
	}
	Character = ChaosImpactRoster::ClampIndex(InCharacter);
	CharacterCursor = Character;
	if (Preview)
	{
		Preview->ShowLoadout(Character, 0, Ice);
		Preview->SetFacing(ViewYaw, 0.0f);
	}
	const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
	LoadPreset(Colours && Colours->GetPresets(Character).Num() > 0 ? 0 : INDEX_NONE);
	PartCursor = 0;
	SyncHSB();
#if !UE_BUILD_SHIPPING
	// Development (-CIColourTest): every part in its own strong colour (red, blue, yellow, green, purple, orange).
	if (FParse::Param(FCommandLine::Get(), TEXT("CIColourTest")))
	{
		const FColor Test[] = {FColor(255, 0, 0), FColor(0, 80, 255), FColor(255, 230, 0), FColor(0, 220, 40), FColor(170, 0, 255), FColor(255, 120, 0)};
		for (int32 Part = 0; Part < PartCount(); ++Part)
		{
			ChaosImpactCustomColour::SetPart(Working, Part, true, Test[Part % UE_ARRAY_COUNT(Test)]);
		}
		RefreshPreview();
	}
#endif
}

void UChaosImpactColourEdit::LoadPreset(const int32 Slot)
{
	const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
	const TArray<uint8> Parts = Colours ? Colours->GetPresetParts(Character, Slot) : TArray<uint8>();
	Preset = Parts.IsEmpty() ? INDEX_NONE : Slot;
	Working = Clean(Character, Parts);
	LoadPaint(Colours && Preset != INDEX_NONE ? Colours->GetPresetPaint(Character, Preset) : TArray<FChaosImpactPaintLayerData>());
	ChipCursor = Preset == INDEX_NONE ? PresetChips() - 1 : Preset;
	bDirty = false;
	bLeaveArmed = false;
	RefreshPreview();
	SyncHSB();
}

void UChaosImpactColourEdit::SetPart(const int32 Part, const bool bOn, const FColor& Colour)
{
	if (Part < 0 || Part >= PartCount())
	{
		return;
	}
	bool bWasOn = false;
	const FColor Was = PartColour(Part, &bWasOn);
	if (bWasOn == bOn && (!bOn || Was == Colour))
	{
		return;
	}
	ChaosImpactCustomColour::SetPart(Working, Part, bOn, Colour);
	bDirty = true;
	bLeaveArmed = false;
	RefreshPreview();
}

void UChaosImpactColourEdit::SyncHSB()
{
	bool bOn = false;
	const FColor Colour = PartColour(PartCursor, &bOn);
	float Hue = 0.0f, Saturation = 0.0f, Brightness = 0.0f;
	ToHSV(Colour, Hue, Saturation, Brightness);
	// A grey has no hue and black no saturation either: what the picker showed stays.
	if (Saturation > 0.001f && Brightness > 0.001f)
	{
		EditHue = Hue;
	}
	if (Brightness > 0.001f)
	{
		EditSaturation = Saturation;
	}
	EditBrightness = Brightness;
}

void UChaosImpactColourEdit::ApplyHSB()
{
	SetPart(PartCursor, true, FromHSV(EditHue, EditSaturation, EditBrightness));
}

void UChaosImpactColourEdit::Remember(const FColor& Colour)
{
	if (UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get()))
	{
		Colours->AddRecent(Colour);
	}
}

void UChaosImpactColourEdit::EnterPicker(const EArea To)
{
	const bool bIn = Area == EArea::Palette || Area == EArea::Ring || Area == EArea::Square || Area == EArea::Sliders || Area == EArea::Recent;
	if (!bIn)
	{
		PickerBefore = Working;
		SyncHSB();
	}
	Area = To;
}

int32 UChaosImpactColourEdit::Accelerated()
{
	const double Now = FPlatformTime::Seconds();
	AdjustRun = Now - LastAdjustAt < 0.25 ? AdjustRun + 1 : 0;
	LastAdjustAt = Now;
	return AdjustRun > 24 ? 10 : AdjustRun > 8 ? 4 : 1;
}

void UChaosImpactColourEdit::AdjustSlider(const int32 Slider, const int32 Steps)
{
	// H in degrees, S and B in per cent, R G B one by one (all faster held down).
	if (Slider == 0)
	{
		EditHue = FMath::Fmod(EditHue + Steps + 360.0f, 360.0f);
		ApplyHSB();
		return;
	}
	if (Slider <= 2)
	{
		float& Value = Slider == 1 ? EditSaturation : EditBrightness;
		Value = FMath::Clamp(Value + Steps * 0.01f, 0.0f, 1.0f);
		ApplyHSB();
		return;
	}
	FColor Colour = PartColour(PartCursor);
	uint8& Channel = Slider == 3 ? Colour.R : Slider == 4 ? Colour.G : Colour.B;
	Channel = static_cast<uint8>(FMath::Clamp(Channel + Steps, 0, 255));
	SetPart(PartCursor, true, Colour);
	SyncHSB();
}

void UChaosImpactColourEdit::MoveSquare(const int32 Columns, const int32 Rows)
{
	// Saturation across, brightness up.
	const float Step = 0.01f * Accelerated();
	EditSaturation = FMath::Clamp(EditSaturation + Columns * Step, 0.0f, 1.0f);
	EditBrightness = FMath::Clamp(EditBrightness - Rows * Step, 0.0f, 1.0f);
	ApplyHSB();
}

FVector2D UChaosImpactColourEdit::WheelCentre() const
{
	if (IsCePhone())
	{
		return FVector2D(CePhone().Inner.Min.X + PhoneRingOuter + 6.0f, CePickerTop() + PhoneRingOuter + 6.0f);
	}
	return FVector2D(RightLeft + RingOuter + 4.0f, PickerTop + RingOuter + 4.0f);
}

FBox2D UChaosImpactColourEdit::SquareRect() const
{
	const FVector2D Centre = WheelCentre();
	const float Half = IsCePhone() ? PhoneSquareHalf : SquareHalf;
	return FBox2D(Centre - FVector2D(Half), Centre + FVector2D(Half));
}

bool UChaosImpactColourEdit::PickRing(const FVector2D& Point, const bool bAnywhere)
{
	const FVector2D Offset = Point - WheelCentre();
	const float Distance = static_cast<float>(Offset.Size());
	const float Outer = IsCePhone() ? PhoneRingOuter : RingOuter;
	const float Width = IsCePhone() ? PhoneRingWidth : RingWidth;
	// (By touch a little wider: a fingertip is not a pointer.)
	const float Slack = IsCePhone() ? 10.0f : 0.0f;
	if (!bAnywhere && (Distance > Outer + Slack || Distance < Outer - Width - 4.0f - Slack))
	{
		return false;
	}
	// Red to the right, round anticlockwise (as Photoshop's wheel); screen y runs down.
	EditHue = FMath::Fmod(FMath::RadiansToDegrees(static_cast<float>(FMath::Atan2(-Offset.Y, Offset.X))) + 360.0f, 360.0f);
	ApplyHSB();
	return true;
}

bool UChaosImpactColourEdit::PickSquare(const FVector2D& Point, const bool bAnywhere)
{
	const FBox2D R = SquareRect();
	if (!bAnywhere && !R.IsInside(Point))
	{
		return false;
	}
	EditSaturation = FMath::Clamp(static_cast<float>((Point.X - R.Min.X) / R.GetSize().X), 0.0f, 1.0f);
	EditBrightness = FMath::Clamp(static_cast<float>((R.Max.Y - Point.Y) / R.GetSize().Y), 0.0f, 1.0f);
	ApplyHSB();
	return true;
}

void UChaosImpactColourEdit::PickSlider(const int32 Slider, const FVector2D& Point)
{
	const FBox2D R = SliderRect(Slider);
	const float Track0 = R.Min.X + (IsCePhone() ? 40.0f : 30.0f), Track1 = R.Max.X - (IsCePhone() ? 74.0f : 52.0f);
	const float Amount = FMath::Clamp(static_cast<float>((Point.X - Track0) / (Track1 - Track0)), 0.0f, 1.0f);
	if (Slider == 0) { EditHue = Amount * 359.9f; ApplyHSB(); return; }
	if (Slider == 1) { EditSaturation = Amount; ApplyHSB(); return; }
	if (Slider == 2) { EditBrightness = Amount; ApplyHSB(); return; }
	FColor Colour = PartColour(PartCursor);
	(Slider == 3 ? Colour.R : Slider == 4 ? Colour.G : Colour.B) = static_cast<uint8>(FMath::RoundToInt(Amount * 255.0f));
	SetPart(PartCursor, true, Colour);
	SyncHSB();
}

void UChaosImpactColourEdit::CyclePicker(const int32 Direction)
{
	// The palette (or the ring, the square and the six values), then the colours used last; round again.
	TArray<TPair<EArea, int32>> Stops;
	if (bFine)
	{
		Stops.Add({EArea::Ring, 0});
		Stops.Add({EArea::Square, 0});
		for (int32 Slider = 0; Slider < Sliders; ++Slider)
		{
			Stops.Add({EArea::Sliders, Slider});
		}
	}
	else
	{
		Stops.Add({EArea::Palette, 0});
	}
	Stops.Add({EArea::Recent, 0});
	int32 At = INDEX_NONE;
	for (int32 Index = 0; Index < Stops.Num(); ++Index)
	{
		if (Stops[Index].Key == Area && (Area != EArea::Sliders || Stops[Index].Value == SliderCursor))
		{
			At = Index;
		}
	}
	At = At == INDEX_NONE ? 0 : (At + Direction + Stops.Num()) % Stops.Num();
	if (Stops[At].Key == EArea::Sliders)
	{
		SliderCursor = Stops[At].Value;
	}
	EnterPicker(Stops[At].Key);
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove);
}

void UChaosImpactColourEdit::ToggleFine()
{
	bFine = !bFine;
	const bool bIn = Area == EArea::Palette || Area == EArea::Ring || Area == EArea::Square || Area == EArea::Sliders;
	if (bIn)
	{
		Area = bFine ? EArea::Square : EArea::Palette;
	}
	SyncHSB();
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
}

void UChaosImpactColourEdit::RefreshPreview()
{
	if (Preview)
	{
		Preview->ShowCustomColours(Working);
	}
}

void UChaosImpactColourEdit::EnsurePaintLayers()
{
	const UChaosImpactPuppetComponent* Model = Preview ? Preview->GetModel() : nullptr;
	const int32 Count = FMath::Clamp(Model ? Model->GetPaintLayerCount() : 1, 1, ChaosImpactBodyPaint::MaxLayers);
	while (PaintLayers.Num() < Count)
	{
		UChaosImpactPaintLayer* Layer = NewObject<UChaosImpactPaintLayer>(this);
		Layer->Init();
		PaintLayers.Add(Layer);
	}
	if (PaintLayers.Num() > Count)
	{
		PaintLayers.SetNum(Count);
	}
}

void UChaosImpactColourEdit::LoadPaint(const TArray<FChaosImpactPaintLayerData>& Paint)
{
	EnsurePaintLayers();
	for (UChaosImpactPaintLayer* Layer : PaintLayers)
	{
		if (Layer && !Layer->IsBlank())
		{
			Layer->Clear();
		}
	}
	for (const FChaosImpactPaintLayerData& Data : Paint)
	{
		if (PaintLayers.IsValidIndex(Data.Layer) && PaintLayers[Data.Layer])
		{
			PaintLayers[Data.Layer]->FromPng(Data.Png);
		}
	}
	ShowPaintOnPreview();
}

TArray<FChaosImpactPaintLayerData> UChaosImpactColourEdit::MakePaintData() const
{
	TArray<FChaosImpactPaintLayerData> Out;
	for (int32 Index = 0; Index < PaintLayers.Num(); ++Index)
	{
		if (PaintLayers[Index] && !PaintLayers[Index]->IsBlank())
		{
			FChaosImpactPaintLayerData& Data = Out.AddDefaulted_GetRef();
			Data.Layer = Index;
			Data.Png = PaintLayers[Index]->ToPng();
		}
	}
	return Out;
}

bool UChaosImpactColourEdit::HasPaint() const
{
	for (const UChaosImpactPaintLayer* Layer : PaintLayers)
	{
		if (Layer && !Layer->IsBlank())
		{
			return true;
		}
	}
	return false;
}

void UChaosImpactColourEdit::ShowPaintOnPreview()
{
	if (!Preview)
	{
		return;
	}
	TArray<UTexture*> Textures;
	for (UChaosImpactPaintLayer* Layer : PaintLayers)
	{
		Textures.Add(Layer ? Layer->GetTexture() : nullptr);
	}
	Preview->ShowPaint(Textures);
}

bool UChaosImpactColourEdit::IsPainting() const
{
	return Studio && Studio->IsOpen();
}

void UChaosImpactColourEdit::OpenPaint()
{
	if (!Preview || !Preview->GetModel())
	{
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
		return;
	}
	if (!Studio)
	{
		Studio = NewObject<UChaosImpactPaintStudio>(this);
	}
	EnsurePaintLayers();
	ShowPaintOnPreview();
	TArray<UChaosImpactPaintLayer*> Layers;
	for (UChaosImpactPaintLayer* Layer : PaintLayers)
	{
		Layers.Add(Layer);
	}
	Dragging = INDEX_NONE;
	StickTurn = 0.0f;
	bool bOn = false;
	const FColor PartNow = PartColour(PartCursor, &bOn);
	const FColor Start = bOn ? PartNow : RecentCount() > 0 ? RecentColour(0) : FColor(255, 70, 90);
	// The colours chosen the same way as here (パレット or こまかく).
	Studio->SetFine(bFine);
	Studio->Open(Controller.Get(), Preview, Layers, Start, ViewYaw);
}

FBox2D UChaosImpactColourEdit::PaintButtonRect() const
{
	if (IsCePhone())
	{
		return CePhone().Paint;
	}
	return FBox2D(FVector2D(PreviewLeft, ButtonsTop + 64.0f), FVector2D(PreviewLeft + PreviewWidth, ButtonsTop + 122.0f));
}

void UChaosImpactColourEdit::Notify(const FString& Text)
{
	NoticeText = Text;
	NoticeAt = FPlatformTime::Seconds();
}

void UChaosImpactColourEdit::OpenNaming()
{
	const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
	const TArray<FChaosImpactColourPreset> NoPresets;
	const TArray<FChaosImpactColourPreset>& Presets = Colours ? Colours->GetPresets(Character) : NoPresets;
	Dragging = INDEX_NONE;
	Naming.Open(Presets.IsValidIndex(Preset) ? Presets[Preset].Name : FString(),
		FString::Printf(TEXT("%s のカラーの名前"), ChaosImpactRoster::Get(Character).Name));
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiSelect);
}

void UChaosImpactColourEdit::FinishNaming()
{
	FString Name;
	if (Naming.ConsumeResult(Name) != FChaosImpactNameEntry::EResult::Done)
	{
		return;
	}
	Name = Name.TrimStartAndEnd().Left(MaxNameLength);
	UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
	if (Name.IsEmpty() || !Colours)
	{
		return;
	}
	const TArray<FChaosImpactColourPreset>& Presets = Colours->GetPresets(Character);
	if (!Presets.IsValidIndex(Preset))
	{
		// Not saved yet: saved now, under that name.
		SavePreset(true, Name);
		return;
	}
	// Only the name changes (the preset's saved colours stay; colours being changed stay unsaved).
	FChaosImpactColourPreset Renamed = Presets[Preset];
	Renamed.Name = Name;
	Colours->SetPreset(Character, Preset, Renamed);
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiReady);
	Notify(FString::Printf(TEXT("名前を「%s」にしました"), *Name));
}

bool UChaosImpactColourEdit::HandleCharacter(const TCHAR Letter)
{
	if (!bOpen || !Naming.IsOpen())
	{
		return false;
	}
	const bool bUsed = Naming.HandleCharacter(Letter);
	FinishNaming();
	return bUsed;
}

void UChaosImpactColourEdit::SavePreset(const bool bAsNew, const FString& Name)
{
	UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
	if (!Colours)
	{
		return;
	}
	const TArray<FChaosImpactColourPreset>& Presets = Colours->GetPresets(Character);
	const bool bNew = bAsNew || !Presets.IsValidIndex(Preset);
	FChaosImpactColourPreset Saved;
	Saved.Parts = Working;
	Saved.Paint = MakePaintData();
	if (ChaosImpactBodyPaint::WeightOf(Saved.Paint) > ChaosImpactBodyPaint::MaxBytes)
	{
		// (Everyone online is sent the pictures: they are kept small enough for that.)
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
		Notify(TEXT("ペイントがこまかすぎて保存できません。少しけしてください"));
		return;
	}
	Saved.Name = !Name.IsEmpty() ? Name : bNew ? FString::Printf(TEXT("カラー%d"), Presets.Num() + 1) : Presets[Preset].Name;
	const int32 Stored = Colours->SetPreset(Character, bNew ? INDEX_NONE : Preset, Saved);
	if (Stored == INDEX_NONE)
	{
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
		Notify(FString::Printf(TEXT("プリセットは%dつまでです"), MaxPresets));
		return;
	}
	Preset = Stored;
	ChipCursor = Stored;
	bDirty = false;
	bLeaveArmed = false;
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiReady);
	Notify(FString::Printf(TEXT("「%s」に保存しました"), *Saved.Name));
	if (bOfferApply && Controller.IsValid() && Controller->IsColourEditApplyOffered())
	{
		// From a room's pause menu: play as this character in the colours just saved?
		bApplyAsk = true;
		ApplyChoice = 0;
		ApplyAskAt = FPlatformTime::Seconds();
	}
}

void UChaosImpactColourEdit::ShiftPreset(const int32 Direction)
{
	const int32 Chips = PresetChips();
	if (Chips <= 1)
	{
		return;
	}
	ChipCursor = (ChipCursor + Direction + Chips) % Chips;
	LoadPreset(ChipCursor);
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
}

void UChaosImpactColourEdit::Move(const int32 Columns, const int32 Rows)
{
	const int32 Count = ChaosImpactRoster::Num();
	switch (Area)
	{
	case EArea::Characters:
	{
		const int32 Column = CharacterCursor % GridColumns;
		if (Columns > 0 && (Column == GridColumns - 1 || CharacterCursor == Count - 1))
		{
			Area = EArea::Presets;
			break;
		}
		const int32 Next = CharacterCursor + Columns + Rows * GridColumns;
		if (Next >= 0 && Next < Count && !(Columns < 0 && Column == 0))
		{
			SelectCharacter(Next);
		}
		break;
	}
	case EArea::Presets:
		if (Rows > 0)
		{
			Area = EArea::Parts;
		}
		else if (Columns < 0 && ChipCursor == 0)
		{
			Area = EArea::Characters;
		}
		else if (Columns != 0)
		{
			ShiftPreset(Columns);
			return;
		}
		break;
	case EArea::Parts:
		if (Columns != 0)
		{
			// Left/right: round the hue at once.
			SyncHSB();
			EditHue = FMath::Fmod(EditHue + Columns * 10.0f * Accelerated() + 360.0f, 360.0f);
			bool bOn = false;
			PartColour(PartCursor, &bOn);
			if (!bOn)
			{
				EditSaturation = 0.8f;
				EditBrightness = 0.9f;
			}
			ApplyHSB();
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
			return;
		}
		if (Rows < 0 && PartCursor == 0)
		{
			Area = EArea::Presets;
		}
		else if (Rows > 0 && PartCursor >= PartCount() - 1)
		{
			EnterPicker(bFine ? EArea::Ring : EArea::Palette);
		}
		else
		{
			PartCursor = FMath::Clamp(PartCursor + Rows, 0, PartCount() - 1);
			SyncHSB();
		}
		break;
	case EArea::Palette:
	{
		const int32 Column = SwatchCursor % PaletteColumns;
		const int32 Row = SwatchCursor / PaletteColumns;
		if (Rows < 0 && Row == 0) { Area = EArea::Parts; break; }
		if (Rows > 0 && Row == PaletteRows - 1) { Area = EArea::Recent; break; }
		if ((Columns < 0 && Column == 0) || (Columns > 0 && Column == PaletteColumns - 1)) { break; }
		SwatchCursor += Columns + Rows * PaletteColumns;
		// Tried on the model as the cursor goes.
		SetPart(PartCursor, true, GetPaletteSwatch(SwatchCursor % PaletteColumns, SwatchCursor / PaletteColumns));
		SyncHSB();
		break;
	}
	case EArea::Ring:
		if (Columns != 0)
		{
			EditHue = FMath::Fmod(EditHue - Columns * 2.0f * Accelerated() + 360.0f, 360.0f);
			ApplyHSB();
			return;
		}
		if (Rows < 0) { Area = EArea::Parts; }
		else { Area = EArea::Square; }
		break;
	case EArea::Square:
	{
		// Past an edge: on to what is that way (the ring above, the values to the right, the colours used last below).
		if (Rows < 0 && EditBrightness >= 1.0f) { Area = EArea::Ring; break; }
		if (Columns > 0 && EditSaturation >= 1.0f) { Area = EArea::Sliders; break; }
		if (Rows > 0 && EditBrightness <= 0.0f) { Area = EArea::Recent; break; }
		MoveSquare(Columns, Rows);
		return;
	}
	case EArea::Sliders:
		if (Columns != 0)
		{
			AdjustSlider(SliderCursor, Columns * Accelerated());
			return;
		}
		if (Rows < 0 && SliderCursor == 0) { Area = EArea::Ring; }
		else if (Rows > 0 && SliderCursor == Sliders - 1) { Area = EArea::Recent; }
		else { SliderCursor = FMath::Clamp(SliderCursor + Rows, 0, Sliders - 1); }
		break;
	case EArea::Recent:
		if (Rows < 0) { Area = bFine ? EArea::Square : EArea::Palette; }
		else if (Rows > 0) { Area = EArea::Buttons; }
		else
		{
			// The colours used last, then 元の色 at the end.
			RecentCursor = FMath::Clamp(RecentCursor + Columns, 0, RecentCount());
			if (RecentCursor < RecentCount())
			{
				SetPart(PartCursor, true, RecentColour(RecentCursor));
			}
			else
			{
				SetPart(PartCursor, false);
			}
			SyncHSB();
		}
		break;
	case EArea::Buttons:
		// The row of buttons, and ペイント under it.
		if (ButtonCursor == Buttons)
		{
			if (Rows < 0) { ButtonCursor = Buttons / 2; }
			else { return; }
		}
		else if (Rows < 0) { EnterPicker(EArea::Recent); }
		else if (Rows > 0) { ButtonCursor = Buttons; }
		else { ButtonCursor = FMath::Clamp(ButtonCursor + Columns, 0, Buttons - 1); }
		break;
	}
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove);
}

void UChaosImpactColourEdit::Confirm()
{
	switch (Area)
	{
	case EArea::Characters:
		if (!IsUnlocked(CharacterCursor))
		{
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
			break;
		}
		SelectCharacter(CharacterCursor);
		Area = EArea::Parts;
		break;
	case EArea::Presets:
		LoadPreset(ChipCursor);
		Area = EArea::Parts;
		break;
	case EArea::Parts:
		EnterPicker(bFine ? EArea::Square : EArea::Palette);
		break;
	case EArea::Palette:
	case EArea::Ring:
	case EArea::Square:
	case EArea::Sliders:
	case EArea::Recent:
	{
		if (Area == EArea::Palette)
		{
			SetPart(PartCursor, true, GetPaletteSwatch(SwatchCursor % PaletteColumns, SwatchCursor / PaletteColumns));
		}
		bool bOn = false;
		const FColor Kept = PartColour(PartCursor, &bOn);
		if (bOn)
		{
			Remember(Kept);
		}
		// Kept; on to the next part (the usual way of painting a whole model).
		PartCursor = FMath::Min(PartCursor + 1, PartCount() - 1);
		SyncHSB();
		Area = EArea::Parts;
		break;
	}
	case EArea::Buttons:
		if (ButtonCursor == Buttons)
		{
			OpenPaint();
			return;
		}
		if (ButtonCursor == 0 || ButtonCursor == 1)
		{
			SavePreset(ButtonCursor == 1);
			return;
		}
		if (ButtonCursor == 2)
		{
			OpenNaming();
			return;
		}
		if (ButtonCursor == 3)
		{
			UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
			if (Colours && Preset != INDEX_NONE)
			{
				Colours->RemovePreset(Character, Preset);
				Notify(TEXT("プリセットをけしました"));
				LoadPreset(INDEX_NONE);
				ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
			}
			else
			{
				ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
			}
			return;
		}
		Area = EArea::Characters;
		Back();
		return;
	}
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiSelect);
}

void UChaosImpactColourEdit::Back()
{
	switch (Area)
	{
	case EArea::Palette:
	case EArea::Ring:
	case EArea::Square:
	case EArea::Sliders:
	case EArea::Recent:
		// The colours as they were before the picker was entered.
		Working = PickerBefore;
		RefreshPreview();
		SyncHSB();
		Area = EArea::Parts;
		break;
	case EArea::Parts:
	case EArea::Presets:
	case EArea::Buttons:
		Area = EArea::Characters;
		break;
	case EArea::Characters:
		if (bDirty && !bLeaveArmed)
		{
			bLeaveArmed = true;
			Notify(TEXT("保存していない色があります。もう一度でもどる"));
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
			return;
		}
		if (AChaosImpactPlayerController* Owner = Controller.Get())
		{
			// Back to the menu it was opened from (the mode select, the online menu, a room's pause menu).
			Owner->CloseColourEdit();
		}
		break;
	}
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
}

bool UChaosImpactColourEdit::HandleKeyDown(const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (!bOpen || Key.IsMouseButton())
	{
		return false;
	}
	if (IsPainting())
	{
		return Studio->HandleKeyDown(Event);
	}
	const FKey MenuKey = ChaosImpactSettings::ToMenuKey(Key, Event.GetInputDeviceId().GetId());
	const bool bRepeat = Event.IsRepeat();
	if (Naming.IsOpen())
	{
		// The name entry has every key while it is up.
		Naming.HandleKey(MenuKey, bRepeat);
		FinishNaming();
		return true;
	}
	if (bApplyAsk)
	{
		const int32 Choices = ApplyPlayers() + 1;
		if (CeIsAny(MenuKey, {EKeys::Gamepad_DPad_Left, EKeys::Left, EKeys::A, EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::W}))
		{
			ApplyChoice = (ApplyChoice + Choices - 1) % Choices;
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove);
		}
		else if (CeIsAny(MenuKey, {EKeys::Gamepad_DPad_Right, EKeys::Right, EKeys::D, EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::S}))
		{
			ApplyChoice = (ApplyChoice + 1) % Choices;
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove);
		}
		else if (!bRepeat && CeIsAny(MenuKey, {EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar}))
		{
			ChooseApply(ApplyChoice);
		}
		else if (!bRepeat && CeIsAny(MenuKey, {EKeys::Gamepad_FaceButton_Right, EKeys::Escape, EKeys::BackSpace}))
		{
			// しない (still in カラーエディット).
			bApplyAsk = false;
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
		}
		return true;
	}
	if (!bRepeat && CeIsAny(MenuKey, {EKeys::Gamepad_Special_Left, EKeys::N})) { OpenNaming(); return true; }
	if (!bRepeat && MenuKey == EKeys::P) { OpenPaint(); return true; }
	if (CeIsAny(MenuKey, {EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::W})) { Move(0, -1); }
	else if (CeIsAny(MenuKey, {EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::S})) { Move(0, 1); }
	else if (CeIsAny(MenuKey, {EKeys::Gamepad_DPad_Left, EKeys::Left, EKeys::A})) { Move(-1, 0); }
	else if (CeIsAny(MenuKey, {EKeys::Gamepad_DPad_Right, EKeys::Right, EKeys::D})) { Move(1, 0); }
	else if (!bRepeat && CeIsAny(MenuKey, {EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar})) { Confirm(); }
	else if (!bRepeat && CeIsAny(MenuKey, {EKeys::Gamepad_FaceButton_Right, EKeys::Escape, EKeys::BackSpace})) { Back(); }
	else if (CeIsAny(MenuKey, {EKeys::Gamepad_LeftShoulder, EKeys::Q})) { ShiftPreset(-1); }
	else if (CeIsAny(MenuKey, {EKeys::Gamepad_RightShoulder, EKeys::E})) { ShiftPreset(1); }
	else if (!bRepeat && MenuKey == EKeys::Tab) { CyclePicker(Event.IsShiftDown() ? -1 : 1); }
	else if (!bRepeat && MenuKey == EKeys::Gamepad_RightTrigger) { CyclePicker(1); }
	else if (!bRepeat && MenuKey == EKeys::Gamepad_LeftTrigger) { CyclePicker(-1); }
	else if (!bRepeat && CeIsAny(MenuKey, {EKeys::Gamepad_FaceButton_Top, EKeys::T})) { ToggleFine(); }
	else if (!bRepeat && CeIsAny(MenuKey, {EKeys::Gamepad_FaceButton_Left, EKeys::F})) { SavePreset(false); }
	else if (!bRepeat && MenuKey == EKeys::R && Area != EArea::Characters && Area != EArea::Presets)
	{
		SetPart(PartCursor, false);
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
	}
	else if (CeIsAny(MenuKey, {EKeys::Z, EKeys::X}))
	{
		// The model turned round.
		ViewYaw += MenuKey == EKeys::Z ? -10.0f : 10.0f;
		if (Preview) { Preview->SetFacing(ViewYaw, 0.0f); }
	}
	return true;
}

bool UChaosImpactColourEdit::HandleAnalog(const FAnalogInputEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (!bOpen)
	{
		return false;
	}
	if (IsPainting())
	{
		return Studio->HandleAnalog(Event);
	}
	if (Naming.IsOpen())
	{
		Naming.HandleAnalog(Key, Event.GetAnalogValue());
		return true;
	}
	if (Key == EKeys::Gamepad_RightX)
	{
		// The right stick turns the model (Tick, as long as it is held over).
		StickTurn = FMath::Abs(Event.GetAnalogValue()) > 0.25f ? Event.GetAnalogValue() : 0.0f;
		return true;
	}
	if (Key != EKeys::Gamepad_LeftX && Key != EKeys::Gamepad_LeftY)
	{
		return false;
	}
	const bool bY = Key == EKeys::Gamepad_LeftY;
	const float Value = Event.GetAnalogValue();
	bool& bHeld = bStickHeld[bY ? 1 : 0];
	if (FMath::Abs(Value) < 0.35f)
	{
		bHeld = false;
		return true;
	}
	// In the picker the values glide with the stick; elsewhere a step, repeating while held over.
	const bool bGlide = Area == EArea::Ring || Area == EArea::Square || Area == EArea::Sliders;
	if (FMath::Abs(Value) >= (bGlide ? 0.4f : 0.65f) && (!bHeld || FPlatformTime::Seconds() >= NextStickRepeatAt))
	{
		NextStickRepeatAt = FPlatformTime::Seconds() + (bGlide ? 0.03 : bHeld ? 0.09 : 0.35);
		bHeld = true;
		// Up on the stick is positive.
		Move(bY ? 0 : (Value > 0.0f ? 1 : -1), bY ? (Value > 0.0f ? -1 : 1) : 0);
	}
	return true;
}

FBox2D UChaosImpactColourEdit::TileRect(const int32 Index) const
{
	if (IsCePhone())
	{
		// Five across, upright cards.
		const FBox2D Inner = CePhone().Inner;
		const float W = (static_cast<float>(Inner.GetSize().X) - 4.0f * 14.0f) / 5.0f;
		const float H = W * 1.18f;
		const FVector2D At(Inner.Min.X + (Index % 5) * (W + 14.0f), Inner.Min.Y + (Index / 5) * (H + 14.0f));
		return FBox2D(At, At + FVector2D(W, H));
	}
	const FVector2D At(CeGridLeft + (Index % GridColumns) * (Tile + TileGap), CeGridTop + (Index / GridColumns) * (Tile + TileGap));
	return FBox2D(At, At + FVector2D(Tile));
}

FBox2D UChaosImpactColourEdit::ChipRect(const int32 Chip) const
{
	if (IsCePhone())
	{
		// Five across, big enough for a thumb (the 新規 chip after the saved ones).
		const FBox2D Inner = CePhone().Inner;
		const float W = (static_cast<float>(Inner.GetSize().X) - 4.0f * 14.0f) / 5.0f;
		const float H = W * 0.95f;
		const FVector2D At(Inner.Min.X + (Chip % 5) * (W + 14.0f), Inner.Min.Y + 56.0f + (Chip / 5) * (H + 14.0f));
		return FBox2D(At, At + FVector2D(W, H));
	}
	const FVector2D At(RightLeft + Chip * (ChipSize + ChipGap), ChipTop);
	return FBox2D(At, At + FVector2D(ChipSize, ChipSize + 12.0f));
}

FBox2D UChaosImpactColourEdit::PartRect(const int32 Part) const
{
	if (IsCePhone())
	{
		const FCePhone& L = CePhone();
		const float W = (static_cast<float>(L.Inner.GetSize().X) - 2.0f * 12.0f) / 3.0f;
		const FVector2D At(L.Inner.Min.X + (Part % 3) * (W + 12.0f), L.Inner.Min.Y + (Part / 3) * (L.PartH + L.PartGap));
		return FBox2D(At, At + FVector2D(W, L.PartH));
	}
	const FVector2D At(RightLeft, PartsTop + Part * (PartHeight + PartGap));
	return FBox2D(At, At + FVector2D(RightWidth, PartHeight));
}

FBox2D UChaosImpactColourEdit::TabRect(const bool bFineTab) const
{
	if (IsCePhone())
	{
		const FVector2D At(CePhone().Inner.Min.X + (bFineTab ? 160.0f : 0.0f), CeModeTop());
		return FBox2D(At, At + FVector2D(150.0f, CePhone().ModeH));
	}
	const FVector2D At(RightLeft + RightWidth - (bFineTab ? 130.0f : 264.0f), PickerTop - 40.0f);
	return FBox2D(At, At + FVector2D(126.0f, 32.0f));
}

FBox2D UChaosImpactColourEdit::SwatchRect(const int32 Index) const
{
	if (IsCePhone())
	{
		const FBox2D Inner = CePhone().Inner;
		constexpr float Gap = 5.0f;
		const float Size = FMath::Min(54.0f, (static_cast<float>(Inner.GetSize().X) - (PaletteColumns - 1) * Gap) / PaletteColumns);
		const FVector2D At(Inner.Min.X + (Index % PaletteColumns) * (Size + Gap), CePickerTop() + (Index / PaletteColumns) * (Size + Gap));
		return FBox2D(At, At + FVector2D(Size));
	}
	const FVector2D At(RightLeft + (Index % PaletteColumns) * (Swatch + SwatchGap), PickerTop + (Index / PaletteColumns) * (Swatch + SwatchGap));
	return FBox2D(At, At + FVector2D(Swatch));
}

FBox2D UChaosImpactColourEdit::SliderRect(const int32 Slider) const
{
	if (IsCePhone())
	{
		// Beside the ring, each tall enough for a thumb.
		const FBox2D Inner = CePhone().Inner;
		const float Left = Inner.Min.X + PhoneRingOuter * 2.0f + 40.0f;
		const FVector2D At(Left, CePickerTop() + Slider * 50.0f);
		return FBox2D(At, FVector2D(Inner.Max.X, At.Y + 42.0f));
	}
	const FVector2D At(SlidersLeft, PickerTop + Slider * (SliderHeight + SliderGap));
	return FBox2D(At, At + FVector2D(SliderWidth, SliderHeight));
}

FBox2D UChaosImpactColourEdit::RecentRect(const int32 Index) const
{
	if (IsCePhone())
	{
		const FVector2D At(CePhone().Inner.Min.X + 330.0f + Index * 50.0f, CeModeTop() + 5.0f);
		return FBox2D(At, At + FVector2D(44.0f));
	}
	const FVector2D At(RightLeft + 56.0f + Index * (RecentSize + RecentGap), RecentTop + 1.0f);
	return FBox2D(At, At + FVector2D(RecentSize));
}

FBox2D UChaosImpactColourEdit::OriginalRect() const
{
	if (IsCePhone())
	{
		const float Right = static_cast<float>(CePhone().Inner.Max.X);
		return FBox2D(FVector2D(Right - 126.0f, CeModeTop()), FVector2D(Right, CeModeTop() + CePhone().ModeH));
	}
	return FBox2D(FVector2D(RightLeft + RightWidth - 82.0f, RecentTop), FVector2D(RightLeft + RightWidth, RecentTop + 30.0f));
}

FBox2D UChaosImpactColourEdit::ButtonRect(const int32 Button) const
{
	if (IsCePhone())
	{
		// 保存 and もどる the big buttons; 別に保存, 名前, けす by the model.
		const FCePhone& L = CePhone();
		return Button == 0 ? L.Save : Button == Buttons - 1 ? L.Back : L.Small[FMath::Clamp(Button - 1, 0, 2)];
	}
	const float Width = (PreviewWidth - (Buttons - 1) * 8.0f) / Buttons;
	const FVector2D At(PreviewLeft + Button * (Width + 8.0f), ButtonsTop);
	return FBox2D(At, At + FVector2D(Width, 54.0f));
}

void UChaosImpactColourEdit::HandleMouseMove(const FVector2D& Point, const bool bDraggingNow)
{
	if (!bOpen)
	{
		return;
	}
	if (IsPainting())
	{
		Studio->HandleMouseMove(Point);
		return;
	}
	if (bApplyAsk)
	{
		for (int32 Choice = 0; Choice <= ApplyPlayers(); ++Choice)
		{
			if (ApplyButtonRect(Choice).IsInside(Point)) { ApplyChoice = Choice; }
		}
		return;
	}
	if (Naming.IsOpen())
	{
		Naming.HandleMouseMove(Point);
		return;
	}
	if (!bDraggingNow)
	{
		if (Dragging != INDEX_NONE && Dragging != DragModel)
		{
			// Let go of the ring, the square or a slider: that colour into the recent ones.
			bool bOn = false;
			const FColor Kept = PartColour(PartCursor, &bOn);
			if (bOn) { Remember(Kept); }
		}
		Dragging = INDEX_NONE;
	}
	else if (Dragging == DragModel)
	{
		ViewYaw -= static_cast<float>(Point.X - LastMouse.X) * 0.6f;
		if (Preview) { Preview->SetFacing(ViewYaw, 0.0f); }
		LastMouse = Point;
		return;
	}
	else if (Dragging == 0) { PickRing(Point, true); return; }
	else if (Dragging == 1) { PickSquare(Point, true); return; }
	else if (Dragging >= 2) { PickSlider(Dragging - 2, Point); return; }
	if (IsCePhone())
	{
		// (By touch nothing hovers: what is pressed is what is chosen.)
		return;
	}
	for (int32 Index = 0; Index < ChaosImpactRoster::Num(); ++Index)
	{
		if (TileRect(Index).IsInside(Point)) { CharacterCursor = Index; Area = EArea::Characters; return; }
	}
	for (int32 Chip = 0; Chip < PresetChips(); ++Chip)
	{
		if (ChipRect(Chip).IsInside(Point)) { ChipCursor = Chip; Area = EArea::Presets; return; }
	}
	for (int32 Button = 0; Button < Buttons; ++Button)
	{
		if (ButtonRect(Button).IsInside(Point)) { ButtonCursor = Button; Area = EArea::Buttons; return; }
	}
	if (PaintButtonRect().IsInside(Point)) { ButtonCursor = Buttons; Area = EArea::Buttons; }
}

bool UChaosImpactColourEdit::HandleMouseDown(const FVector2D& Point, const FKey& Button, const bool bAlt)
{
	if (!bOpen)
	{
		return false;
	}
	if (IsPainting())
	{
		Studio->HandleMouseDown(Point, Button, bAlt);
		return true;
	}
	return HandleClick(Point);
}

bool UChaosImpactColourEdit::HandleMouseUp(const FVector2D& Point, const FKey& Button)
{
	if (!bOpen || !IsPainting())
	{
		return false;
	}
	Studio->HandleMouseUp(Point, Button);
	return true;
}

bool UChaosImpactColourEdit::HandleWheel(const FVector2D& Point, const float Delta, const bool bCtrl)
{
	if (!bOpen || !IsPainting())
	{
		return false;
	}
	Studio->HandleWheel(Point, Delta, bCtrl);
	return true;
}

bool UChaosImpactColourEdit::HandleKeyUp(const FKeyEvent& Event)
{
	return bOpen && IsPainting() && Studio->HandleKeyUp(Event);
}

bool UChaosImpactColourEdit::HandleClick(const FVector2D& Point)
{
	if (!bOpen)
	{
		return false;
	}
	if (Naming.IsOpen())
	{
		Naming.HandleClick(Point);
		FinishNaming();
		return true;
	}
	if (bApplyAsk)
	{
		for (int32 Choice = 0; Choice <= ApplyPlayers(); ++Choice)
		{
			if (ApplyButtonRect(Choice).IsInside(Point))
			{
				ChooseApply(Choice);
				return true;
			}
		}
		return true;
	}
	LastMouse = Point;
	if (IsCePhone())
	{
		return HandlePhoneClick(Point);
	}
	for (int32 Index = 0; Index < ChaosImpactRoster::Num(); ++Index)
	{
		if (TileRect(Index).IsInside(Point)) { CharacterCursor = Index; Area = EArea::Characters; Confirm(); return true; }
	}
	if (FBox2D(FVector2D(PreviewLeft, PreviewTop), FVector2D(PreviewLeft + PreviewWidth, PreviewTop + PreviewHeight)).IsInside(Point))
	{
		// Dragged across: the model turns.
		Dragging = DragModel;
		return true;
	}
	for (int32 Chip = 0; Chip < PresetChips(); ++Chip)
	{
		if (ChipRect(Chip).IsInside(Point)) { ChipCursor = Chip; Area = EArea::Presets; Confirm(); return true; }
	}
	if (ClickColours(Point))
	{
		return true;
	}
	for (int32 Button = 0; Button < Buttons; ++Button)
	{
		if (ButtonRect(Button).IsInside(Point)) { ButtonCursor = Button; Area = EArea::Buttons; Confirm(); return true; }
	}
	if (PaintButtonRect().IsInside(Point)) { ButtonCursor = Buttons; Area = EArea::Buttons; Confirm(); return true; }
	return true;
}

bool UChaosImpactColourEdit::ClickColours(const FVector2D& Point)
{
	for (int32 Part = 0; Part < PartCount(); ++Part)
	{
		if (PartRect(Part).IsInside(Point))
		{
			// A part clicked: the one the picker paints.
			PartCursor = Part;
			Area = EArea::Parts;
			SyncHSB();
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiSelect);
			return true;
		}
	}
	for (const bool bFineTab : {false, true})
	{
		if (TabRect(bFineTab).IsInside(Point))
		{
			if (bFine != bFineTab) { ToggleFine(); }
			return true;
		}
	}
	if (bFine)
	{
		if (PickSquare(Point, false)) { EnterPicker(EArea::Square); Dragging = 1; return true; }
		if (PickRing(Point, false)) { EnterPicker(EArea::Ring); Dragging = 0; return true; }
		for (int32 Slider = 0; Slider < Sliders; ++Slider)
		{
			if (SliderRect(Slider).IsInside(Point))
			{
				SliderCursor = Slider;
				EnterPicker(EArea::Sliders);
				Dragging = 2 + Slider;
				PickSlider(Slider, Point);
				return true;
			}
		}
	}
	else
	{
		for (int32 Index = 0; Index < PaletteColumns * PaletteRows; ++Index)
		{
			if (SwatchRect(Index).IsInside(Point))
			{
				SwatchCursor = Index;
				EnterPicker(EArea::Palette);
				const FColor Colour = GetPaletteSwatch(Index % PaletteColumns, Index / PaletteColumns);
				SetPart(PartCursor, true, Colour);
				Remember(Colour);
				SyncHSB();
				ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
				return true;
			}
		}
	}
	for (int32 Index = 0; Index < RecentCount(); ++Index)
	{
		if (RecentRect(Index).IsInside(Point))
		{
			RecentCursor = Index;
			EnterPicker(EArea::Recent);
			SetPart(PartCursor, true, RecentColour(Index));
			SyncHSB();
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
			return true;
		}
	}
	if (OriginalRect().IsInside(Point))
	{
		SetPart(PartCursor, false);
		SyncHSB();
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
		return true;
	}
	return false;
}

void UChaosImpactColourEdit::SetPhonePage(const int32 Page)
{
	const int32 Clamped = FMath::Clamp(Page, 0, 2);
	if (Clamped != PhonePage)
	{
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiTab);
		PhonePageAt = FPlatformTime::Seconds();
	}
	PhonePage = Clamped;
	// (What the keys and a controller work follows the page.)
	if (PhonePage == 0) { Area = EArea::Characters; }
	else if (PhonePage == 2) { Area = EArea::Presets; }
	else if (Area == EArea::Characters || Area == EArea::Presets) { Area = EArea::Parts; }
}

bool UChaosImpactColourEdit::HandlePhoneClick(const FVector2D& Point)
{
	const FCePhone& L = CePhone();
	for (int32 Tab = 0; Tab < 3; ++Tab)
	{
		if (L.Tabs[Tab].ExpandBy(4.0).IsInside(Point))
		{
			SetPhonePage(Tab);
			return true;
		}
	}
	if (L.Preview.IsInside(Point))
	{
		// Dragged across: the model turns (only the model: nothing under it is pressed).
		Dragging = DragModel;
		return true;
	}
	for (int32 Button = 0; Button < Buttons; ++Button)
	{
		if (ButtonRect(Button).IsInside(Point)) { ButtonCursor = Button; Area = EArea::Buttons; Confirm(); return true; }
	}
	if (PaintButtonRect().IsInside(Point)) { ButtonCursor = Buttons; Area = EArea::Buttons; Confirm(); return true; }
	if (!L.Panel.IsInside(Point))
	{
		return true;
	}
	if (PhonePage == 0)
	{
		for (int32 Index = 0; Index < ChaosImpactRoster::Num(); ++Index)
		{
			if (TileRect(Index).IsInside(Point))
			{
				CharacterCursor = Index;
				Area = EArea::Characters;
				Confirm();
				// Picked: on to colouring it (a locked one stays here).
				if (IsUnlocked(Index))
				{
					SetPhonePage(1);
				}
				return true;
			}
		}
	}
	else if (PhonePage == 2)
	{
		for (int32 Chip = 0; Chip < PresetChips(); ++Chip)
		{
			if (ChipRect(Chip).IsInside(Point))
			{
				ChipCursor = Chip;
				Area = EArea::Presets;
				Confirm();
				Area = EArea::Presets;
				return true;
			}
		}
	}
	else
	{
		ClickColours(Point);
	}
	return true;
}

void UChaosImpactColourEdit::Tick(const float DeltaSeconds)
{
	if (!bOpen)
	{
		return;
	}
	const float Step = FMath::Min(DeltaSeconds, 0.1f);
	++Frame;
	if (Studio)
	{
		if (Studio->IsOpen())
		{
			Studio->Tick(Step);
			return;
		}
		const UChaosImpactPaintStudio::EResult Painted = Studio->ConsumeResult();
		if (Painted == UChaosImpactPaintStudio::EResult::Done && Studio->HasChanges())
		{
			bDirty = true;
			bLeaveArmed = false;
			Notify(TEXT("ペイントしました。保存ボタンで保存できます"));
		}
		if (Painted != UChaosImpactPaintStudio::EResult::None && Preview)
		{
			Preview->SetFacing(ViewYaw, 0.0f);
		}
	}
	if (StickTurn != 0.0f)
	{
		ViewYaw -= StickTurn * 200.0f * Step;
	}
	if (IsValid(Preview))
	{
		Preview->SetFacing(ViewYaw, 0.0f);
		Preview->Animate(Step);
		Preview->FilmNow();
		PreviewBrush = CeMakePictureBrush(Preview);
	}
	// The icon faces, two more each frame; each filmed now and then for its first seconds (until its textures are
	// in), then held still.
	UWorld* World = Controller.IsValid() ? Controller->GetWorld() : nullptr;
	for (int32 Made = 0; Made < 2 && World && PortraitsMade < Portraits.Num(); ++Made, ++PortraitsMade)
	{
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Parameters.ObjectFlags |= RF_Transient;
		AChaosImpactCharacterPreview* Portrait = World->SpawnActor<AChaosImpactCharacterPreview>(AChaosImpactCharacterPreview::StaticClass(),
			FVector(PortraitsMade * 1600.0f, -116000.0f, 40000.0f), FRotator::ZeroRotator, Parameters);
		if (Portrait)
		{
			Portrait->ShowLoadout(PortraitsMade, 0, Paper);
			Portrait->UseAsPortrait();
		}
		Portraits[PortraitsMade] = Portrait;
		PortraitBrushes[PortraitsMade] = CeMakePictureBrush(Portrait);
		PortraitBornAt[PortraitsMade] = FPlatformTime::Seconds();
	}
	const double Now = FPlatformTime::Seconds();
	for (int32 Index = 0; Index < PortraitsMade; ++Index)
	{
		AChaosImpactCharacterPreview* Stage = Portraits[Index];
		if (IsValid(Stage) && Now - PortraitBornAt[Index] < 12.0 && (Frame + Index) % 6 == 0)
		{
			Stage->Animate(0.1f);
			Stage->FilmNow();
		}
	}
}

int32 UChaosImpactColourEdit::Paint(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer) const
{
	if (!bOpen)
	{
		return Layer;
	}
	if (IsPainting())
	{
		return Studio->Paint(Design, Elements, Layer);
	}
	if (IsCePhone())
	{
		return PaintPhone(Design, Elements, Layer);
	}
	const double Now = FPlatformTime::Seconds();
	const float Pulse = 0.65f + 0.35f * FMath::Sin(static_cast<float>(Now - OpenedAt) * 6.0f);
	const FLinearColor Card(0.03f, 0.07f, 0.18f, 1.0f);
	const FLinearColor CardOn(0.06f, 0.2f, 0.5f, 1.0f);
	const FPainter Back{Design, Elements, Layer};
	const FPainter P{Design, Elements, Layer + 1};
	const FPainter Over{Design, Elements, Layer + 2};
	const FPainter Top{Design, Elements, Layer + 3};
	// Hints in the names of what is being played with right now.
	const EChaosImpactDevice Device = ChaosImpactHints::GetDevice(Controller.Get());
	Back.Box(-1400.0f, 0.0f, 4400.0f, 900.0f, FLinearColor(0.008f, 0.012f, 0.03f, 1.0f));
	Back.Box(PreviewLeft - 18.0f, 96.0f, PreviewWidth + 36.0f, 740.0f, FLinearColor(0.02f, 0.035f, 0.09f, 1.0f));
	P.Text(TEXT("カラーエディット"), 70.0f, 24.0f, 42.0f, Paper, ETextAlign::Left, TEXT("BlackItalic"));
	P.Text(TEXT("キャラクターを選んで、部位ごとに色をえらぼう"), 74.0f, 96.0f, 18.0f, Muted, ETextAlign::Left, TEXT("Bold"));

	// Characters.
	for (int32 Index = 0; Index < ChaosImpactRoster::Num(); ++Index)
	{
		const FBox2D R = TileRect(Index);
		RoundBox(Back, R, 16.0f, Index == Character ? CardOn : Card);
		if (PortraitBrushes.IsValidIndex(Index) && PortraitBrushes[Index].GetResourceObject())
		{
			FSlateBrush Face = PortraitBrushes[Index];
			const EChaosImpactModelKind Kind = ChaosImpactRoster::Get(Index).Kind;
			const bool bWhole = Kind == EChaosImpactModelKind::Authored || Kind == EChaosImpactModelKind::Handstand;
			Face.SetUVRegion(bWhole ? FBox2f(FVector2f(0.03f, 0.2f), FVector2f(0.97f, 0.8f))
				: Index == ChaosImpactRoster::CapIndex ? FBox2f(FVector2f(0.14f, 0.06f), FVector2f(0.86f, 0.62f))
				: FBox2f(FVector2f(0.2f, 0.04f), FVector2f(0.8f, 0.5f)));
			PaintPicture(P, Face, FBox2D(R.Min + FVector2D(6.0f, 4.0f), R.Max - FVector2D(6.0f, 24.0f)),
				IsUnlocked(Index) ? FLinearColor::White : FLinearColor::Black);
		}
		Over.Box(R.Min.X + 4.0f, R.Max.Y - 24.0f, Tile - 8.0f, 20.0f, FLinearColor(0.005f, 0.01f, 0.025f, 0.9f));
		const bool bTileOpen = IsUnlocked(Index);
		const TCHAR* const TileName = bTileOpen ? ChaosImpactRoster::Get(Index).Name : TEXT("？？？");
		// (Fitted to the tile: a long name never runs into the next tile's.)
		const float NameSize = HudFit(TileName, 13.0f, Tile - 12.0f, TEXT("Bold"));
		Over.Text(TileName, R.GetCenter().X, R.Max.Y - 14.0f - NameSize * 0.7f, NameSize, bTileOpen ? Paper : Muted,
			ETextAlign::Center, TEXT("Bold"));
		if (Area == EArea::Characters && Index == CharacterCursor)
		{
			DrawFrame(Top, Grow(R, 3.0f), WithAlpha(Gold, Pulse), 4.0f);
		}
		else if (Index == Character)
		{
			DrawFrame(Top, Grow(R, 1.0f), WithAlpha(Ice, 0.8f), 2.0f);
		}
	}

	// The model, as it is being coloured (dragged across, Z / X or the right stick: it turns).
	PaintPicture(P, PreviewBrush, FBox2D(FVector2D(PreviewLeft, PreviewTop), FVector2D(PreviewLeft + PreviewWidth, PreviewTop + PreviewHeight)));
	P.Text(ChaosImpactRoster::Get(Character).Name, PreviewLeft + PreviewWidth * 0.5f, PreviewTop + 8.0f, 28.0f, Paper,
		ETextAlign::Center, TEXT("Black"), 2.0f, Ink);
	P.Text(ChaosImpactHints::Text(Device, TEXT("{kb:ドラッグ・Z / X}{pad:{RStick}}で回転")), PreviewLeft + PreviewWidth * 0.5f, PreviewTop + 46.0f, 14.0f, WithAlpha(Paper, 0.6f),
		ETextAlign::Center, TEXT("Bold"));
	const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
	const TArray<FChaosImpactColourPreset> NoPresets;
	const TArray<FChaosImpactColourPreset>& Presets = Colours ? Colours->GetPresets(Character) : NoPresets;
	const FString PresetName = Presets.IsValidIndex(Preset) ? Presets[Preset].Name : FString(TEXT("新しいカラー"));
	P.Text(PresetName + (bDirty ? TEXT("（未保存）") : TEXT("")), PreviewLeft + PreviewWidth * 0.5f, PreviewTop + PreviewHeight - 36.0f, 20.0f,
		bDirty ? Gold : Paper, ETextAlign::Center, TEXT("Bold"), 2.0f, Ink);

	// Buttons.
	for (int32 Button = 0; Button < Buttons; ++Button)
	{
		const FBox2D R = ButtonRect(Button);
		const bool bCursor = Area == EArea::Buttons && Button == ButtonCursor;
		const FLinearColor Accent = Button == 0 ? Gold : Button == 1 ? Ice : Button == 2 ? Paper : Button == 3 ? Fire : Muted;
		RoundBox(Back, R, 8.0f, bCursor ? Accent : Card);
		P.Box(R.Min.X + 8.0f, R.Max.Y - 6.0f, R.GetSize().X - 16.0f, 3.0f, Accent);
		P.Text(ButtonNames[Button], R.GetCenter().X, R.Min.Y + 16.0f, 16.0f, bCursor ? Ink : Paper, ETextAlign::Center, TEXT("Black"));
	}
	{
		// ペイント: under the buttons.
		const FBox2D R = PaintButtonRect();
		const bool bCursor = Area == EArea::Buttons && ButtonCursor == Buttons;
		const FLinearColor Accent(1.0f, 0.42f, 0.72f, 1.0f);
		RoundBox(Back, R, 10.0f, bCursor ? Accent : Card);
		P.Box(R.Min.X + 10.0f, R.Max.Y - 7.0f, R.GetSize().X - 20.0f, 3.0f, Accent);
		const FLinearColor Line = bCursor ? Ink : Paper;
		const FVector2D Pen(R.Min.X + 40.0f, R.GetCenter().Y - 2.0f);
		P.Line(Pen + FVector2D(-12.0, 12.0), Pen + FVector2D(10.0, -10.0), Line, 6.0f);
		P.Disc(Pen + FVector2D(-12.0, 12.0), 4.0f, bCursor ? Ink : Accent);
		const FString Label = HasPaint() ? TEXT("ペイント（描いた絵あり）") : TEXT("ペイント　キャラに自由に描く");
		P.Text(Label, R.Min.X + 66.0f, R.Min.Y + 15.0f, HudFit(Label, 19.0f, R.GetSize().X - 120.0f), Line, ETextAlign::Left, TEXT("Black"));
		if (!ChaosImpactHints::IsPad(Device))
		{
			// (P is the keyboard's shortcut only.)
			P.Text(TEXT("P"), R.Max.X - 16.0f, R.Min.Y + 19.0f, 13.0f, bCursor ? Ink : Muted, ETextAlign::Right, TEXT("Bold"));
		}
		if (bCursor)
		{
			DrawFrame(Top, Grow(R, 2.0f), WithAlpha(Gold, Pulse), 3.0f);
		}
	}

	// Presets.
	P.Text(TEXT("プリセット"), RightLeft, ChipTop - 34.0f, 22.0f, Paper, ETextAlign::Left, TEXT("Black"));
	P.Text(ChaosImpactHints::Text(Device, TEXT("{LB|Q} / {RB|E}")), RightLeft + RightWidth, ChipTop - 30.0f, 15.0f, Muted, ETextAlign::Right, TEXT("Bold"));
	for (int32 Chip = 0; Chip < PresetChips(); ++Chip)
	{
		const FBox2D R = ChipRect(Chip);
		const bool bNewChip = !Presets.IsValidIndex(Chip);
		const bool bCurrent = bNewChip ? Preset == INDEX_NONE : Chip == Preset;
		RoundBox(Back, R, 8.0f, bCurrent ? CardOn : Card);
		if (bNewChip)
		{
			P.Text(TEXT("＋"), R.GetCenter().X, R.Min.Y + 6.0f, 26.0f, Paper, ETextAlign::Center, TEXT("Black"));
			P.Text(TEXT("新規"), R.GetCenter().X, R.Max.Y - 20.0f, 12.0f, Muted, ETextAlign::Center, TEXT("Bold"));
		}
		else
		{
			const int32 Stripes = FMath::Max(1, FMath::Min(GetPartCount(Character), 4));
			for (int32 Stripe = 0; Stripe < Stripes; ++Stripe)
			{
				FColor Colour;
				const bool bOn = GetPart(Presets[Chip].Parts, Stripe, Colour);
				P.Box(R.Min.X + 6.0f + Stripe * (ChipSize - 12.0f) / Stripes, R.Min.Y + 6.0f, (ChipSize - 12.0f) / Stripes, 28.0f,
					bOn ? Shown(Colour) : FLinearColor(0.2f, 0.22f, 0.28f, 1.0f));
			}
			P.Text(FString::FromInt(Chip + 1), R.GetCenter().X, R.Max.Y - 22.0f, 14.0f, Paper, ETextAlign::Center, TEXT("Black"));
		}
		if (Area == EArea::Presets && Chip == ChipCursor)
		{
			DrawFrame(Top, Grow(R, 3.0f), WithAlpha(Gold, Pulse), 3.0f);
		}
	}

	// Parts.
	const bool bPicking = Area == EArea::Palette || Area == EArea::Ring || Area == EArea::Square || Area == EArea::Sliders || Area == EArea::Recent;
	P.Text(TEXT("部位"), RightLeft, PartsTop - 34.0f, 22.0f, Paper, ETextAlign::Left, TEXT("Black"));
	P.Text(TEXT("← → で色相をまわす"), RightLeft + RightWidth, PartsTop - 30.0f, 15.0f, Muted, ETextAlign::Right, TEXT("Bold"));
	const TArray<FString>& Names = GetPartNames(Character);
	for (int32 Part = 0; Part < PartCount(); ++Part)
	{
		const FBox2D R = PartRect(Part);
		const bool bPainting = Part == PartCursor && (Area == EArea::Parts || bPicking);
		RoundBox(Back, R, 8.0f, bPainting ? CardOn : Card);
		P.Text(Names.IsValidIndex(Part) ? Names[Part] : FString(), R.Min.X + 16.0f, R.Min.Y + 6.0f, 20.0f, Paper, ETextAlign::Left, TEXT("Bold"));
		bool bOn = false;
		const FColor Colour = PartColour(Part, &bOn);
		const FBox2D SwatchBox(FVector2D(R.Max.X - 150.0f, R.Min.Y + 5.0f), FVector2D(R.Max.X - 40.0f, R.Max.Y - 5.0f));
		PaintSwatch(P, SwatchBox, bOn, Colour);
		if (!bOn)
		{
			P.Text(TEXT("元の色"), SwatchBox.GetCenter().X, R.Min.Y + 9.0f, 14.0f, Paper, ETextAlign::Center, TEXT("Bold"));
		}
		if (bPainting && Area == EArea::Parts)
		{
			P.Text(TEXT("◀"), R.Max.X - 168.0f, R.Min.Y + 7.0f, 18.0f, WithAlpha(Gold, Pulse), ETextAlign::Center, TEXT("Black"));
			P.Text(TEXT("▶"), R.Max.X - 20.0f, R.Min.Y + 7.0f, 18.0f, WithAlpha(Gold, Pulse), ETextAlign::Center, TEXT("Black"));
			DrawFrame(Top, Grow(R, 2.0f), WithAlpha(Gold, Pulse), 3.0f);
		}
		else if (bPainting)
		{
			DrawFrame(Top, Grow(R, 1.0f), WithAlpha(Ice, 0.9f), 2.0f);
		}
	}

	// The picker's heading and its two ways (T / Y).
	bool bPartOn = false;
	const FColor Current = PartColour(PartCursor, &bPartOn);
	P.Text(FString::Printf(TEXT("「%s」の色"), Names.IsValidIndex(PartCursor) ? *Names[PartCursor] : TEXT("")), RightLeft, PickerTop - 38.0f, 20.0f,
		Paper, ETextAlign::Left, TEXT("Black"));
	for (const bool bFineTab : {false, true})
	{
		const FBox2D R = TabRect(bFineTab);
		const bool bChosen = bFine == bFineTab;
		RoundBox(Back, R, 8.0f, bChosen ? Gold : Card);
		P.Text(bFineTab ? TEXT("こまかく") : TEXT("パレット"), R.GetCenter().X, R.Min.Y + 6.0f, 16.0f, bChosen ? Ink : Paper, ETextAlign::Center,
			TEXT("Black"));
	}
	P.Text(ChaosImpactHints::Text(Device, TEXT("{Y|T}")), RightLeft + RightWidth - 270.0f, PickerTop - 34.0f, 14.0f, Muted, ETextAlign::Right, TEXT("Bold"));

	if (!bFine)
	{
		// The palette: hues across, pale to deep down, the greys at the end.
		for (int32 Index = 0; Index < PaletteColumns * PaletteRows; ++Index)
		{
			const FBox2D R = SwatchRect(Index);
			const FColor Colour = GetPaletteSwatch(Index % PaletteColumns, Index / PaletteColumns);
			RoundBox(P, R, 8.0f, Shown(Colour));
			if (bPartOn && Colour == Current)
			{
				DrawFrame(Over, Grow(R, 2.0f), WithAlpha(Paper, 0.9f), 3.0f);
			}
			if (Area == EArea::Palette && Index == SwatchCursor)
			{
				DrawFrame(Top, Grow(R, 4.0f), WithAlpha(Gold, Pulse), 3.0f);
			}
		}
	}
	else
	{
		// Photoshop's colour wheel: the hue ring, smooth all round; inside it the square of saturation (across)
		// and brightness (up) for that hue.
		const FVector2D Centre = WheelCentre();
		TArray<FVector2f> RingPoints;
		TArray<FLinearColor> RingColours;
		constexpr int32 RingSteps = 180;
		const float RingMid = RingOuter - RingWidth * 0.5f;
		for (int32 Step = 0; Step <= RingSteps; ++Step)
		{
			const float Angle = 360.0f * Step / RingSteps;
			const float Radians = FMath::DegreesToRadians(Angle);
			RingPoints.Add(FVector2f(Centre + FVector2D(FMath::Cos(Radians), -FMath::Sin(Radians)) * RingMid));
			RingColours.Add(Shown(FromHSV(Angle, 1.0f, 1.0f)));
		}
		FSlateDrawElement::MakeLines(P.Elements, P.Layer, P.Geometry.ToPaintGeometry(), MoveTemp(RingPoints), MoveTemp(RingColours),
			ESlateDrawEffect::None, FLinearColor::White, true, RingWidth);
		if (Area == EArea::Ring)
		{
			Over.Ring(Centre, RingOuter + 3.0f, WithAlpha(Gold, Pulse), 3.0f, 96);
		}
		const float HueRadians = FMath::DegreesToRadians(EditHue);
		const FVector2D HueKnob = Centre + FVector2D(FMath::Cos(HueRadians), -FMath::Sin(HueRadians)) * RingMid;
		Top.Ring(HueKnob, RingWidth * 0.5f + 2.0f, Ink, 4.0f);
		Top.Ring(HueKnob, RingWidth * 0.5f + 2.0f, Paper, 2.0f);
		const FBox2D Square = SquareRect();
		Gradient(P, Square, {FLinearColor::White, Shown(FromHSV(EditHue, 1.0f, 1.0f))});
		Gradient(Over, Square, {FLinearColor(0.0f, 0.0f, 0.0f, 0.0f), FLinearColor(0.0f, 0.0f, 0.0f, 1.0f)}, false);
		if (Area == EArea::Square)
		{
			DrawFrame(Top, Grow(Square, 3.0f), WithAlpha(Gold, Pulse), 3.0f);
		}
		const FVector2D SquareKnob(Square.Min.X + Square.GetSize().X * EditSaturation, Square.Max.Y - Square.GetSize().Y * EditBrightness);
		Top.Ring(SquareKnob, 8.0f, EditBrightness > 0.6f && EditSaturation < 0.4f ? Ink : Paper, 2.5f);

		// H S B and R G B: each track is what moving along it gives; the number at the end.
		const FColor Fine = bPartOn ? Current : FromHSV(EditHue, EditSaturation, EditBrightness);
		for (int32 Slider = 0; Slider < Sliders; ++Slider)
		{
			const FBox2D R = SliderRect(Slider);
			const bool bCursor = Area == EArea::Sliders && Slider == SliderCursor;
			RoundBox(Back, R, 8.0f, bCursor ? CardOn : Card);
			P.Text(SliderNames[Slider], R.Min.X + 10.0f, R.Min.Y + 4.0f, 16.0f, Slider == 3 ? FLinearColor(1.0f, 0.4f, 0.4f) : Slider == 4
				? FLinearColor(0.4f, 1.0f, 0.5f) : Slider == 5 ? FLinearColor(0.5f, 0.65f, 1.0f) : Paper, ETextAlign::Left, TEXT("Black"));
			const FBox2D Track(FVector2D(R.Min.X + 30.0f, R.Min.Y + 9.0f), FVector2D(R.Max.X - 52.0f, R.Max.Y - 9.0f));
			TArray<FLinearColor> Run;
			float Amount = 0.0f;
			FString Number;
			if (Slider == 0)
			{
				for (int32 Stop = 0; Stop <= 6; ++Stop) { Run.Add(Shown(FromHSV(60.0f * Stop, 1.0f, 1.0f))); }
				Amount = EditHue / 360.0f;
				Number = FString::Printf(TEXT("%d°"), FMath::RoundToInt(EditHue));
			}
			else if (Slider <= 2)
			{
				const bool bSat = Slider == 1;
				Run = {Shown(FromHSV(EditHue, bSat ? 0.0f : EditSaturation, bSat ? EditBrightness : 0.0f)),
					Shown(FromHSV(EditHue, bSat ? 1.0f : EditSaturation, bSat ? EditBrightness : 1.0f))};
				Amount = bSat ? EditSaturation : EditBrightness;
				Number = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Amount * 100.0f));
			}
			else
			{
				FColor Low = Fine, High = Fine;
				(Slider == 3 ? Low.R : Slider == 4 ? Low.G : Low.B) = 0;
				(Slider == 3 ? High.R : Slider == 4 ? High.G : High.B) = 255;
				Run = {Shown(Low), Shown(High)};
				const uint8 Channel = Slider == 3 ? Fine.R : Slider == 4 ? Fine.G : Fine.B;
				Amount = Channel / 255.0f;
				Number = FString::FromInt(Channel);
			}
			Gradient(P, Track, Run);
			Over.Box(static_cast<float>(Track.Min.X + Track.GetSize().X * Amount) - 2.5f, R.Min.Y + 4.0f, 5.0f, SliderHeight - 8.0f, Paper);
			P.Text(Number, R.Max.X - 8.0f, R.Min.Y + 5.0f, 15.0f, Paper, ETextAlign::Right, TEXT("Bold"));
			if (bCursor)
			{
				DrawFrame(Top, Grow(R, 2.0f), WithAlpha(Gold, Pulse), 3.0f);
			}
		}
		// The colour itself, with its code.
		const float SampleTop = PickerTop + Sliders * (SliderHeight + SliderGap);
		PaintSwatch(P, FBox2D(FVector2D(SlidersLeft, SampleTop), FVector2D(SlidersLeft + 70.0f, SampleTop + 28.0f)), bPartOn, Current);
		P.Text(bPartOn ? FString::Printf(TEXT("#%02X%02X%02X"), Current.R, Current.G, Current.B) : FString(TEXT("元の色のまま")),
			SlidersLeft + 82.0f, SampleTop + 3.0f, 17.0f, Paper, ETextAlign::Left, TEXT("Bold"));
	}

	// The colours used last (newest first), then 元の色.
	P.Text(TEXT("最近"), RightLeft, RecentTop + 4.0f, 17.0f, Muted, ETextAlign::Left, TEXT("Bold"));
	for (int32 Index = 0; Index < MaxRecent; ++Index)
	{
		const FBox2D R = RecentRect(Index);
		if (Index < RecentCount())
		{
			RoundBox(P, R, 8.0f, Shown(RecentColour(Index)));
		}
		else
		{
			RoundBox(Back, R, 8.0f, FLinearColor(0.05f, 0.08f, 0.16f, 1.0f));
		}
		if (Area == EArea::Recent && Index == RecentCursor && Index < RecentCount())
		{
			DrawFrame(Top, Grow(R, 3.0f), WithAlpha(Gold, Pulse), 3.0f);
		}
	}
	const FBox2D Original = OriginalRect();
	RoundBox(Back, Original, 8.0f, !bPartOn ? CardOn : Card);
	P.Text(TEXT("元の色"), Original.GetCenter().X, Original.Min.Y + 6.0f, 15.0f, Paper, ETextAlign::Center, TEXT("Bold"));
	if (Area == EArea::Recent && RecentCursor >= RecentCount())
	{
		DrawFrame(Top, Grow(Original, 3.0f), WithAlpha(Gold, Pulse), 3.0f);
	}

	// Guide bar and notices.
	Back.Box(0.0f, CeBarTop, 1600.0f, 58.0f, FLinearColor(0.004f, 0.006f, 0.016f, 0.95f));
	// (R and P are the keyboard's only.)
	const TCHAR* GuideLine = Area == EArea::Characters ? TEXT("{Confirm}：このキャラにする　　{Back}：もどる")
		: Area == EArea::Palette ? TEXT("{DPad|矢印}：色をえらぶ（すぐ反映）　　{Confirm}：決定して次の部位へ　　{Y|T}：こまかく　　{Back}：やめる")
		: Area == EArea::Ring ? TEXT("←→：色相　　↓：四角へ　　{kb:Tab}{pad:{LT} {RT}}：次へ　　{Confirm}：決定　　{Back}：やめる")
		: Area == EArea::Square ? TEXT("{pad:{DPad} / {LStick}}{kb:矢印}：彩度（横）・明るさ（縦）　　端の先：となりへ　　{Confirm}：決定　　{Back}：やめる")
		: Area == EArea::Sliders ? TEXT("←→：調整（長押しで速く）　　↑↓：H S B R G B　　{Confirm}：決定　　{Back}：やめる")
		: Area == EArea::Recent ? TEXT("←→：最近の色・元の色　　{Confirm}：決定　　↑：もどる　　{Back}：やめる")
		: Area == EArea::Parts ? TEXT("↑↓：部位　　←→：色相　　{Confirm}：色をえらぶ　　{kb:R：元の色　　}{X|F}：保存　　{Select|N}：名前")
		: Area == EArea::Presets ? TEXT("←→：プリセット　　{Confirm}：よびだす　　{Back}：キャラへ")
		: ButtonCursor == Buttons ? TEXT("{Confirm}：ペイントをひらく（キャラに直接描く）　　↑：ボタンへ{kb:　　P：ペイント}")
		: TEXT("←→：ボタン　　{Confirm}：決定　　↑：最近の色へ　　↓：ペイント　　{Select|N}：名前");
	const FString Guide = ChaosImpactHints::Text(Device, GuideLine);
	// (The name entry shows its own keys.)
	if (!Naming.IsOpen()) P.Text(Guide, 800.0f, CeBarTop + 15.0f, HudFit(Guide, 18.0f, 1560.0f, TEXT("Bold")), Paper, ETextAlign::Center, TEXT("Bold"));
	if (Now - NoticeAt < 2.5)
	{
		const float Fade = FMath::Clamp(static_cast<float>(2.5 - (Now - NoticeAt)) / 0.4f, 0.0f, 1.0f);
		const FPainter Note{Design, Elements, Layer + 4, Fade};
		Note.Box(PreviewLeft - 18.0f, PreviewTop + PreviewHeight - 90.0f, PreviewWidth + 36.0f, 44.0f, FLinearColor(0.004f, 0.006f, 0.016f, 0.92f));
		Note.Text(NoticeText, PreviewLeft + PreviewWidth * 0.5f, PreviewTop + PreviewHeight - 80.0f, 19.0f, Gold, ETextAlign::Center, TEXT("Bold"));
	}
	if (Naming.IsOpen())
	{
		return Naming.Paint(Design, Elements, Layer + 6);
	}
	if (bApplyAsk)
	{
		PaintApplyAsk(Design, Elements, Layer + 6, Now);
		return Layer + 10;
	}
	return Layer + 4;
}

int32 UChaosImpactColourEdit::PaintPhone(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer) const
{
	const FCePhone& L = CePhone();
	const double Now = FPlatformTime::Seconds();
	const FLinearColor Card(0.03f, 0.07f, 0.18f, 1.0f);
	const FLinearColor CardOn(0.06f, 0.2f, 0.5f, 1.0f);
	const FPainter Back{Design, Elements, Layer};
	const FPainter P{Design, Elements, Layer + 1};
	const FPainter Over{Design, Elements, Layer + 2};
	const FPainter Top{Design, Elements, Layer + 3};
	const FLinearColor TabColors[] = {Ice, Gold, Violet};
	const FLinearColor Accent = TabColors[PhonePage];
	// (A controller on the phone: its cursor shows; by touch, none.)
	const bool bPad = ChaosImpactHints::IsPad(ChaosImpactHints::GetDevice(Controller.Get()));
	const float Pulse = 0.65f + 0.35f * FMath::Sin(static_cast<float>(Now - OpenedAt) * 6.0f);
	Back.Box(-1400.0f, -400.0f, 4400.0f, 2600.0f, FLinearColor(0.008f, 0.012f, 0.03f, 1.0f));

	// ---- The title.
	if (L.bUpright)
	{
		HudText3D(P, TEXT("カラーエディット"), 40.0f, 34.0f, 54.0f, Paper, ETextAlign::Left, TEXT("BlackItalic"), 3.0f);
	}
	else
	{
		HudText3D(P, TEXT("カラーエディット"), 40.0f, 16.0f, 50.0f, Paper, ETextAlign::Left, TEXT("BlackItalic"), 3.0f);
	}

	// ---- The tabs.
	const TCHAR* const TabTitles[] = {TEXT("キャラ"), TEXT("色をぬる"), TEXT("プリセット")};
	const TCHAR* const TabNotes[] = {TEXT("色を変えるキャラをえらぶ"), TEXT("部位ごとに色をえらぶ"), TEXT("保存した色をよびだす")};
	for (int32 Tab = 0; Tab < 3; ++Tab)
	{
		const FBox2D R = L.Tabs[Tab];
		const float X = static_cast<float>(R.Min.X), Y = static_cast<float>(R.Min.Y);
		const float W = static_cast<float>(R.GetSize().X), H = static_cast<float>(R.GetSize().Y);
		const bool bCurrent = Tab == PhonePage;
		if (bCurrent)
		{
			FLinearColor Deep = TabColors[Tab] * 0.35f;
			Deep.A = 0.97f;
			HudPoly(Back, {FVector2D(X, Y), FVector2D(X + W, Y), FVector2D(X + W, Y + H), FVector2D(X, Y + H)},
				MakeFill(FMath::Lerp(TabColors[Tab], Paper, 0.1f) * FLinearColor(0.55f, 0.55f, 0.55f, 1.0f), Deep));
			if (L.bUpright) { P.Box(X, Y + H - 6.0f, W, 6.0f, TabColors[Tab]); }
			else { P.Box(X, Y, 6.0f, H, TabColors[Tab]); }
			P.Outline(X, Y, W, H, WithAlpha(Paper, 0.25f), 1.0f);
		}
		else
		{
			RoundBox(Back, R, 10.0f, FLinearColor(0.02f, 0.03f, 0.06f, 0.9f));
			if (L.bUpright) { P.Box(X + 14.0f, Y + H - 5.0f, W - 28.0f, 4.0f, WithAlpha(TabColors[Tab], 0.6f)); }
			else { P.Box(X, Y + 14.0f, 4.0f, H - 28.0f, WithAlpha(TabColors[Tab], 0.6f)); }
		}
		const FLinearColor NameColour = bCurrent ? Paper : WithAlpha(Paper, 0.7f);
		if (L.bUpright)
		{
			const float Size = HudFit(TabTitles[Tab], 32.0f, W - 24.0f);
			P.Text(TabTitles[Tab], X + W * 0.5f, Y + H * 0.5f - Size * 0.72f - 2.0f, Size, NameColour, ETextAlign::Center, TEXT("Black"));
		}
		else
		{
			P.Text(TabTitles[Tab], X + 26.0f, Y + 8.0f, HudFit(TabTitles[Tab], 32.0f, W - 40.0f), NameColour, ETextAlign::Left, TEXT("Black"));
			P.Text(TabNotes[Tab], X + 27.0f, Y + 56.0f, HudFit(TabNotes[Tab], 18.0f, W - 40.0f, TEXT("Bold")), bCurrent ? WithAlpha(Paper, 0.85f) : Muted,
				ETextAlign::Left, TEXT("Bold"));
		}
	}

	// ---- The model (dragged across: it turns), its name and the preset's.
	const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
	const TArray<FChaosImpactColourPreset> NoPresets;
	const TArray<FChaosImpactColourPreset>& Presets = Colours ? Colours->GetPresets(Character) : NoPresets;
	const FString PresetName = (Presets.IsValidIndex(Preset) ? Presets[Preset].Name : FString(TEXT("新しいカラー"))) + (bDirty ? TEXT("（未保存）") : TEXT(""));
	const FString CharacterName = ChaosImpactRoster::Get(Character).Name;
	{
		const FBox2D R = L.Preview;
		RoundBox(Back, Grow(R, 8.0f), 18.0f, FLinearColor(0.02f, 0.035f, 0.09f, 1.0f));
		PaintPicture(P, PreviewBrush, R);
		if (L.bUpright)
		{
			// Beside it (upright): the name, the preset's name, how to turn it.
			const float X = static_cast<float>(L.Paint.Min.X);
			const float W = static_cast<float>(L.Paint.GetSize().X);
			P.Text(CharacterName, X, 128.0f, HudFit(CharacterName, 42.0f, W), Paper, ETextAlign::Left, TEXT("Black"), 2.0f, Ink);
			P.Text(PresetName, X, 190.0f, HudFit(PresetName, 26.0f, W, TEXT("Bold")), bDirty ? Gold : WithAlpha(Paper, 0.85f), ETextAlign::Left, TEXT("Bold"));
			P.Text(TEXT("モデルをドラッグで回転"), X, 240.0f, HudFit(TEXT("モデルをドラッグで回転"), 20.0f, W, TEXT("Bold")), Muted, ETextAlign::Left, TEXT("Bold"));
		}
		else
		{
			const float CX = static_cast<float>(R.GetCenter().X);
			const float W = static_cast<float>(R.GetSize().X) - 20.0f;
			P.Text(CharacterName, CX, R.Min.Y + 8.0f, HudFit(CharacterName, 34.0f, W), Paper, ETextAlign::Center, TEXT("Black"), 2.0f, Ink);
			P.Text(PresetName, CX, R.Max.Y - 44.0f, HudFit(PresetName, 24.0f, W, TEXT("Bold")), bDirty ? Gold : Paper, ETextAlign::Center, TEXT("Bold"), 2.0f, Ink);
			P.Text(TEXT("ドラッグで回転"), CX, R.Max.Y + 16.0f, 20.0f, Muted, ETextAlign::Center, TEXT("Bold"));
		}
	}

	// ---- The buttons: 保存, もどる, 別に保存 / 名前 / けす, ペイント.
	for (int32 Button = 0; Button < Buttons; ++Button)
	{
		const FBox2D R = ButtonRect(Button);
		const bool bCursor = bPad && Area == EArea::Buttons && Button == ButtonCursor;
		const bool bSave = Button == 0;
		const bool bBack = Button == Buttons - 1;
		const bool bDisabled = Button == 3 && Preset == INDEX_NONE;
		const FLinearColor Tint = bSave ? Gold : Button == 1 ? Ice : Button == 2 ? Paper : Button == 3 ? Fire : Muted;
		if (bSave && bDirty)
		{
			FLinearColor Deep = Gold * 0.3f;
			Deep.A = 0.95f;
			HudPoly(Back, {R.Min, FVector2D(R.Max.X, R.Min.Y), R.Max, FVector2D(R.Min.X, R.Max.Y)}, MakeFill(FMath::Lerp(Gold, Ink, 0.55f), Deep));
			P.Outline(R.Min.X, R.Min.Y, R.GetSize().X, R.GetSize().Y, WithAlpha(Gold, Pulse), 1.5f);
		}
		else
		{
			RoundBox(Back, R, 12.0f, FLinearColor(0.02f, 0.03f, 0.06f, 0.95f));
			P.Outline(R.Min.X, R.Min.Y, R.GetSize().X, R.GetSize().Y, WithAlpha(Paper, 0.14f), 1.0f);
		}
		P.Box(R.Min.X, R.Min.Y + 12.0f, 4.0f, R.GetSize().Y - 24.0f, WithAlpha(Tint, bDisabled ? 0.3f : 0.9f));
		const FString Label = bSave ? FString(bDirty ? TEXT("保存する") : TEXT("保存")) : FString(ButtonNames[Button]);
		const float Size = HudFit(Label, bSave || bBack ? 32.0f : 26.0f, R.GetSize().X - 24.0f);
		P.Text(Label, R.GetCenter().X, R.GetCenter().Y - Size * 0.74f, Size, bDisabled ? WithAlpha(Muted, 0.6f) : Paper, ETextAlign::Center, TEXT("Black"));
		if (bCursor)
		{
			DrawFrame(Top, Grow(R, 3.0f), WithAlpha(Gold, Pulse), 3.0f);
		}
	}
	{
		const FBox2D R = PaintButtonRect();
		const bool bCursor = bPad && Area == EArea::Buttons && ButtonCursor == Buttons;
		const FLinearColor Pink(1.0f, 0.42f, 0.72f, 1.0f);
		FLinearColor Deep = Pink * 0.3f;
		Deep.A = 0.97f;
		HudPoly(Back, {R.Min, FVector2D(R.Max.X, R.Min.Y), R.Max, FVector2D(R.Min.X, R.Max.Y)}, MakeFill(FMath::Lerp(Pink, Ink, 0.5f), Deep));
		P.Outline(R.Min.X, R.Min.Y, R.GetSize().X, R.GetSize().Y, WithAlpha(Pink, 0.7f), 1.5f);
		const FVector2D Pen(R.Min.X + 44.0f, R.GetCenter().Y);
		P.Line(Pen + FVector2D(-14.0, 14.0), Pen + FVector2D(12.0, -12.0), Paper, 7.0f);
		P.Disc(Pen + FVector2D(-14.0, 14.0), 5.0f, Pink);
		const FString Label = HasPaint() ? TEXT("ペイント（絵あり）") : TEXT("ペイント");
		const float Size = HudFit(Label, 32.0f, R.GetSize().X - 96.0f);
		P.Text(Label, R.Min.X + 80.0f, R.GetCenter().Y - Size * 0.74f, Size, Paper, ETextAlign::Left, TEXT("Black"));
		if (bCursor)
		{
			DrawFrame(Top, Grow(R, 3.0f), WithAlpha(Gold, Pulse), 3.0f);
		}
	}

	// ---- The panel, and its page.
	{
		const FBox2D R = L.Panel;
		const float X = static_cast<float>(R.Min.X), Y = static_cast<float>(R.Min.Y);
		const float W = static_cast<float>(R.GetSize().X), H = static_cast<float>(R.GetSize().Y);
		Back.Box(X + 12.0f, Y + 14.0f, W, H, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
		HudPoly(Back, {FVector2D(X, Y), FVector2D(X + W, Y), FVector2D(X + W, Y + H), FVector2D(X, Y + H)},
			MakeFill(FLinearColor(0.035f, 0.05f, 0.1f, 0.97f), FLinearColor(0.006f, 0.008f, 0.02f, 0.98f)));
		P.Box(X, Y, W, 6.0f, Accent);
	}
	const FBox2D Inner = L.Inner;
	// (The page over the panel: its own layers, so nothing of it sinks under the panel's fill.)
	const FPainter PB{Design, Elements, Layer + 1}, PP{Design, Elements, Layer + 2}, PO{Design, Elements, Layer + 3}, PT{Design, Elements, Layer + 4};
	if (PhonePage == 0)
	{
		for (int32 Index = 0; Index < ChaosImpactRoster::Num(); ++Index)
		{
			const FBox2D R = TileRect(Index);
			const bool bChosen = Index == Character;
			RoundBox(PB, R, 16.0f, bChosen ? CardOn : Card);
			const float PlateH = 36.0f;
			if (PortraitBrushes.IsValidIndex(Index) && PortraitBrushes[Index].GetResourceObject())
			{
				FSlateBrush Face = PortraitBrushes[Index];
				const EChaosImpactModelKind Kind = ChaosImpactRoster::Get(Index).Kind;
				const bool bWhole = Kind == EChaosImpactModelKind::Authored || Kind == EChaosImpactModelKind::Handstand;
				FBox2f Region = bWhole ? FBox2f(FVector2f(0.03f, 0.2f), FVector2f(0.97f, 0.8f))
					: Index == ChaosImpactRoster::CapIndex ? FBox2f(FVector2f(0.14f, 0.06f), FVector2f(0.86f, 0.62f))
					: FBox2f(FVector2f(0.2f, 0.04f), FVector2f(0.8f, 0.5f));
				const FBox2D FaceBox(R.Min + FVector2D(6.0f, 4.0f), R.Max - FVector2D(6.0f, PlateH + 6.0f));
				// (A tall card: the picture taller too, keeping its shape.)
				const float Tall = (Region.Max.X - Region.Min.X) * (static_cast<float>(AChaosImpactCharacterPreview::PictureWidth)
					/ AChaosImpactCharacterPreview::PictureHeight) * static_cast<float>(FaceBox.GetSize().Y / FMath::Max(FaceBox.GetSize().X, 1.0));
				Region.Max.Y = FMath::Min(1.0f, Region.Min.Y + Tall);
				Region.Min.Y = FMath::Max(0.0f, Region.Max.Y - Tall);
				Face.SetUVRegion(Region);
				PaintPicture(PP, Face, FaceBox, IsUnlocked(Index) ? FLinearColor::White : FLinearColor::Black);
			}
			const FBox2D Plate(FVector2D(R.Min.X + 4.0f, R.Max.Y - PlateH - 4.0f), FVector2D(R.Max.X - 4.0f, R.Max.Y - 4.0f));
			RoundBox(PO, Plate, 8.0f, FLinearColor(0.005f, 0.01f, 0.025f, 0.92f));
			const bool bTileOpen = IsUnlocked(Index);
			const FString Name = bTileOpen ? FString(ChaosImpactRoster::Get(Index).Name) : FString(TEXT("？？？"));
			const float Size = HudFit(Name, 20.0f, static_cast<float>(Plate.GetSize().X) - 10.0f);
			PT.Text(Name, Plate.GetCenter().X, Plate.GetCenter().Y - Size * 0.74f, Size, bTileOpen ? Paper : Muted, ETextAlign::Center, TEXT("Black"));
			if (bChosen)
			{
				DrawFrame(PT, Grow(R, 2.0f), WithAlpha(Ice, 0.95f), 3.0f);
			}
			if (bPad && Area == EArea::Characters && Index == CharacterCursor)
			{
				DrawFrame(PT, Grow(R, 5.0f), WithAlpha(Gold, Pulse), 4.0f);
			}
		}
	}
	else if (PhonePage == 2)
	{
		const FString Head = TEXT("タップでよびだす（＋：新しい色）");
		PP.Text(Head, Inner.Min.X, Inner.Min.Y + 4.0f, HudFit(Head, 24.0f, static_cast<float>(Inner.GetSize().X), TEXT("Bold")), Muted, ETextAlign::Left, TEXT("Bold"));
		for (int32 Chip = 0; Chip < PresetChips(); ++Chip)
		{
			const FBox2D R = ChipRect(Chip);
			const bool bNewChip = !Presets.IsValidIndex(Chip);
			const bool bCurrent = bNewChip ? Preset == INDEX_NONE : Chip == Preset;
			RoundBox(PB, R, 14.0f, bCurrent ? CardOn : Card);
			if (bNewChip)
			{
				PP.Text(TEXT("＋"), R.GetCenter().X, R.Min.Y + R.GetSize().Y * 0.2f, 48.0f, Paper, ETextAlign::Center, TEXT("Black"));
				PP.Text(TEXT("新規"), R.GetCenter().X, R.Max.Y - 40.0f, 22.0f, Muted, ETextAlign::Center, TEXT("Bold"));
			}
			else
			{
				const int32 Stripes = FMath::Max(1, FMath::Min(GetPartCount(Character), 4));
				const float StripeW = (static_cast<float>(R.GetSize().X) - 20.0f) / Stripes;
				for (int32 Stripe = 0; Stripe < Stripes; ++Stripe)
				{
					FColor Colour;
					const bool bOn = GetPart(Presets[Chip].Parts, Stripe, Colour);
					PP.Box(R.Min.X + 10.0f + Stripe * StripeW, R.Min.Y + 10.0f, StripeW, R.GetSize().Y * 0.5f,
						bOn ? Shown(Colour) : FLinearColor(0.2f, 0.22f, 0.28f, 1.0f));
				}
				const FString Name = Presets[Chip].Name.IsEmpty() ? FString::FromInt(Chip + 1) : Presets[Chip].Name;
				const float Size = HudFit(Name, 22.0f, static_cast<float>(R.GetSize().X) - 16.0f, TEXT("Bold"));
				PP.Text(Name, R.GetCenter().X, R.Max.Y - 14.0f - Size * 1.3f, Size, Paper, ETextAlign::Center, TEXT("Bold"));
			}
			if (bCurrent)
			{
				DrawFrame(PT, Grow(R, 2.0f), WithAlpha(Violet, 0.95f), 3.0f);
			}
			if (bPad && Area == EArea::Presets && Chip == ChipCursor)
			{
				DrawFrame(PT, Grow(R, 5.0f), WithAlpha(Gold, Pulse), 4.0f);
			}
		}
	}
	else
	{
		// ---- 色をぬる: the parts, パレット / こまかく with the recent colours and 元の色, then the picker.
		const TArray<FString>& Names = GetPartNames(Character);
		for (int32 Part = 0; Part < PartCount(); ++Part)
		{
			const FBox2D R = PartRect(Part);
			const bool bChosen = Part == PartCursor;
			RoundBox(PB, R, 12.0f, bChosen ? CardOn : Card);
			bool bOn = false;
			const FColor Colour = PartColour(Part, &bOn);
			// The colour along its foot; its name over it.
			const FBox2D Strip(FVector2D(R.Min.X + 8.0f, R.Max.Y - 18.0f), FVector2D(R.Max.X - 8.0f, R.Max.Y - 8.0f));
			if (bOn) { RoundBox(PP, Strip, 4.0f, Shown(Colour)); }
			else { RoundBox(PP, Strip, 4.0f, FLinearColor(0.12f, 0.14f, 0.2f, 1.0f)); }
			const FString Name = Names.IsValidIndex(Part) ? Names[Part] : FString();
			const FString Shown2 = bOn ? Name : Name + TEXT("（元の色）");
			const float Size = HudFit(Shown2, 24.0f, static_cast<float>(R.GetSize().X) - 20.0f, TEXT("Bold"));
			PP.Text(Shown2, R.Min.X + 12.0f, R.Min.Y + 22.0f - Size * 0.74f, Size, Paper, ETextAlign::Left, TEXT("Bold"));
			if (bChosen)
			{
				DrawFrame(PT, Grow(R, 2.0f), WithAlpha(bPad && Area == EArea::Parts ? Gold : Accent, bPad && Area == EArea::Parts ? Pulse : 0.95f), 3.0f);
			}
		}
		bool bPartOn = false;
		const FColor Current = PartColour(PartCursor, &bPartOn);
		for (const bool bFineTab : {false, true})
		{
			const FBox2D R = TabRect(bFineTab);
			const bool bChosen = bFine == bFineTab;
			RoundBox(PB, R, 10.0f, bChosen ? Gold : Card);
			const TCHAR* Label = bFineTab ? TEXT("こまかく") : TEXT("パレット");
			const float Size = HudFit(Label, 24.0f, static_cast<float>(R.GetSize().X) - 16.0f);
			PP.Text(Label, R.GetCenter().X, R.GetCenter().Y - Size * 0.74f, Size, bChosen ? Ink : Paper, ETextAlign::Center, TEXT("Black"));
		}
		for (int32 Index = 0; Index < CeRecentSlots(); ++Index)
		{
			const FBox2D R = RecentRect(Index);
			if (Index < RecentCount()) { RoundBox(PP, R, 8.0f, Shown(RecentColour(Index))); }
			else { RoundBox(PB, R, 8.0f, FLinearColor(0.05f, 0.08f, 0.16f, 1.0f)); }
			if (bPad && Area == EArea::Recent && Index == RecentCursor && Index < RecentCount())
			{
				DrawFrame(PT, Grow(R, 3.0f), WithAlpha(Gold, Pulse), 3.0f);
			}
		}
		{
			const FBox2D Original = OriginalRect();
			RoundBox(PB, Original, 10.0f, !bPartOn ? CardOn : Card);
			const float Size = HudFit(TEXT("元の色"), 22.0f, static_cast<float>(Original.GetSize().X) - 12.0f, TEXT("Bold"));
			PP.Text(TEXT("元の色"), Original.GetCenter().X, Original.GetCenter().Y - Size * 0.74f, Size, Paper, ETextAlign::Center, TEXT("Bold"));
			if (bPad && Area == EArea::Recent && RecentCursor >= RecentCount())
			{
				DrawFrame(PT, Grow(Original, 3.0f), WithAlpha(Gold, Pulse), 3.0f);
			}
		}
		if (!bFine)
		{
			for (int32 Index = 0; Index < PaletteColumns * PaletteRows; ++Index)
			{
				const FBox2D R = SwatchRect(Index);
				const FColor Colour = GetPaletteSwatch(Index % PaletteColumns, Index / PaletteColumns);
				RoundBox(PP, R, 8.0f, Shown(Colour));
				if (bPartOn && Colour == Current)
				{
					DrawFrame(PO, Grow(R, 2.0f), WithAlpha(Paper, 0.95f), 4.0f);
				}
				if (bPad && Area == EArea::Palette && Index == SwatchCursor)
				{
					DrawFrame(PT, Grow(R, 4.0f), WithAlpha(Gold, Pulse), 3.0f);
				}
			}
		}
		else
		{
			const FVector2D Centre = WheelCentre();
			TArray<FVector2f> RingPoints;
			TArray<FLinearColor> RingColours;
			constexpr int32 RingSteps = 180;
			const float RingMid = PhoneRingOuter - PhoneRingWidth * 0.5f;
			for (int32 Step = 0; Step <= RingSteps; ++Step)
			{
				const float Angle = 360.0f * Step / RingSteps;
				const float Radians = FMath::DegreesToRadians(Angle);
				RingPoints.Add(FVector2f(Centre + FVector2D(FMath::Cos(Radians), -FMath::Sin(Radians)) * RingMid));
				RingColours.Add(Shown(FromHSV(Angle, 1.0f, 1.0f)));
			}
			FSlateDrawElement::MakeLines(PP.Elements, PP.Layer, PP.Geometry.ToPaintGeometry(), MoveTemp(RingPoints), MoveTemp(RingColours),
				ESlateDrawEffect::None, FLinearColor::White, true, PhoneRingWidth);
			const float HueRadians = FMath::DegreesToRadians(EditHue);
			const FVector2D HueKnob = Centre + FVector2D(FMath::Cos(HueRadians), -FMath::Sin(HueRadians)) * RingMid;
			PT.Ring(HueKnob, PhoneRingWidth * 0.5f + 3.0f, Ink, 5.0f);
			PT.Ring(HueKnob, PhoneRingWidth * 0.5f + 3.0f, Paper, 2.5f);
			const FBox2D Square = SquareRect();
			Gradient(PP, Square, {FLinearColor::White, Shown(FromHSV(EditHue, 1.0f, 1.0f))});
			Gradient(PO, Square, {FLinearColor(0.0f, 0.0f, 0.0f, 0.0f), FLinearColor(0.0f, 0.0f, 0.0f, 1.0f)}, false);
			const FVector2D SquareKnob(Square.Min.X + Square.GetSize().X * EditSaturation, Square.Max.Y - Square.GetSize().Y * EditBrightness);
			PT.Ring(SquareKnob, 10.0f, EditBrightness > 0.6f && EditSaturation < 0.4f ? Ink : Paper, 3.0f);
			const FColor Fine = bPartOn ? Current : FromHSV(EditHue, EditSaturation, EditBrightness);
			for (int32 Slider = 0; Slider < Sliders; ++Slider)
			{
				const FBox2D R = SliderRect(Slider);
				RoundBox(PB, R, 10.0f, bPad && Area == EArea::Sliders && Slider == SliderCursor ? CardOn : Card);
				PP.Text(SliderNames[Slider], R.Min.X + 12.0f, R.GetCenter().Y - 22.0f * 0.74f, 22.0f, Slider == 3 ? FLinearColor(1.0f, 0.4f, 0.4f)
					: Slider == 4 ? FLinearColor(0.4f, 1.0f, 0.5f) : Slider == 5 ? FLinearColor(0.5f, 0.65f, 1.0f) : Paper, ETextAlign::Left, TEXT("Black"));
				const FBox2D Track(FVector2D(R.Min.X + 40.0f, R.Min.Y + 12.0f), FVector2D(R.Max.X - 74.0f, R.Max.Y - 12.0f));
				TArray<FLinearColor> Run;
				float Amount = 0.0f;
				FString Number;
				if (Slider == 0)
				{
					for (int32 Stop = 0; Stop <= 6; ++Stop) { Run.Add(Shown(FromHSV(60.0f * Stop, 1.0f, 1.0f))); }
					Amount = EditHue / 360.0f;
					Number = FString::Printf(TEXT("%d°"), FMath::RoundToInt(EditHue));
				}
				else if (Slider <= 2)
				{
					const bool bSat = Slider == 1;
					Run = {Shown(FromHSV(EditHue, bSat ? 0.0f : EditSaturation, bSat ? EditBrightness : 0.0f)),
						Shown(FromHSV(EditHue, bSat ? 1.0f : EditSaturation, bSat ? EditBrightness : 1.0f))};
					Amount = bSat ? EditSaturation : EditBrightness;
					Number = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Amount * 100.0f));
				}
				else
				{
					FColor Low = Fine, High = Fine;
					(Slider == 3 ? Low.R : Slider == 4 ? Low.G : Low.B) = 0;
					(Slider == 3 ? High.R : Slider == 4 ? High.G : High.B) = 255;
					Run = {Shown(Low), Shown(High)};
					const uint8 Channel = Slider == 3 ? Fine.R : Slider == 4 ? Fine.G : Fine.B;
					Amount = Channel / 255.0f;
					Number = FString::FromInt(Channel);
				}
				Gradient(PP, Track, Run);
				PO.Box(static_cast<float>(Track.Min.X + Track.GetSize().X * Amount) - 4.0f, R.Min.Y + 5.0f, 8.0f, static_cast<float>(R.GetSize().Y) - 10.0f, Paper);
				PP.Text(Number, R.Max.X - 10.0f, R.GetCenter().Y - 20.0f * 0.74f, HudFit(Number, 20.0f, 60.0f, TEXT("Bold")), Paper, ETextAlign::Right, TEXT("Bold"));
			}
			// The colour itself, with its code, under the sliders.
			const FBox2D Last = SliderRect(Sliders - 1);
			const FBox2D Sample(FVector2D(Last.Min.X, Last.Max.Y + 10.0f), FVector2D(Last.Min.X + 80.0f, Last.Max.Y + 50.0f));
			PaintSwatch(PP, Sample, bPartOn, Current);
			const FString Code = bPartOn ? FString::Printf(TEXT("#%02X%02X%02X"), Current.R, Current.G, Current.B) : FString(TEXT("元の色のまま"));
			PP.Text(Code, Sample.Max.X + 14.0f, Sample.GetCenter().Y - 22.0f * 0.74f, HudFit(Code, 22.0f, static_cast<float>(Last.Max.X - Sample.Max.X) - 20.0f, TEXT("Bold")),
				Paper, ETextAlign::Left, TEXT("Bold"));
		}
	}

	// ---- A notice (over the model's foot, on a plate of its own).
	if (Now - NoticeAt < 2.5)
	{
		const float Fade = FMath::Clamp(static_cast<float>(2.5 - (Now - NoticeAt)) / 0.4f, 0.0f, 1.0f);
		const FPainter Note{Design, Elements, Layer + 5, Fade};
		const FPainter NoteText{Design, Elements, Layer + 6, Fade};
		const float CX = static_cast<float>(L.bUpright ? 450.0f : L.Preview.GetCenter().X);
		const float W = L.bUpright ? 820.0f : static_cast<float>(L.Preview.GetSize().X) + 40.0f;
		const float Y = static_cast<float>(L.Preview.Max.Y) - 120.0f;
		const float Size = HudFit(NoticeText, 26.0f, W - 40.0f, TEXT("Bold"));
		Note.Box(CX - W * 0.5f, Y, W, 56.0f, FLinearColor(0.004f, 0.006f, 0.016f, 0.96f));
		NoteText.Text(NoticeText, CX, Y + 28.0f - Size * 0.74f, Size, Gold, ETextAlign::Center, TEXT("Bold"));
	}
	if (Naming.IsOpen())
	{
		return Naming.Paint(Design, Elements, Layer + 8);
	}
	if (bApplyAsk)
	{
		PaintApplyAsk(Design, Elements, Layer + 8, Now);
		return Layer + 12;
	}
	return Layer + 8;
}

int32 UChaosImpactColourEdit::ApplyPlayers() const
{
	const UGameInstance* GameInstance = Controller.IsValid() ? Controller->GetGameInstance() : nullptr;
	const int32 Players = GameInstance ? GameInstance->GetNumLocalPlayers() : 1;
	// One player: one choice (このキャラにする); a split screen: one per player.
	return FMath::Clamp(Players, 1, 4);
}

FBox2D UChaosImpactColourEdit::ApplyButtonRect(const int32 Choice) const
{
	const int32 Count = ApplyPlayers() + 1;
	const bool bUpright = UChaosImpactMenuWidget::IsUprightCanvas();
	const float W = Count > 2 ? 170.0f : bUpright ? 300.0f : 230.0f;
	const float H = IsCePhone() ? 86.0f : 58.0f;
	constexpr float Gap = 16.0f;
	const float MidX = bUpright ? 450.0f : 800.0f;
	const float Left = MidX - (Count * W + (Count - 1) * Gap) * 0.5f;
	const FVector2D Min(Left + Choice * (W + Gap), bUpright ? 864.0f : 464.0f);
	return FBox2D(Min, Min + FVector2D(W, H));
}

void UChaosImpactColourEdit::ChooseApply(const int32 Choice)
{
	AChaosImpactPlayerController* Owner = Controller.Get();
	bApplyAsk = false;
	if (!Owner)
	{
		return;
	}
	if (Choice < ApplyPlayers())
	{
		if (Owner->ApplyRoomLoadout(Choice, Character, Preset))
		{
			ChaosImpactSfx::Play2D(Owner, EChaosImpactSfx::UiReady);
			Notify(ApplyPlayers() > 1 ? FString::Printf(TEXT("%dPをこのキャラにしました"), Choice + 1) : FString(TEXT("このキャラにしました")));
		}
		else
		{
			ChaosImpactSfx::Play2D(Owner, EChaosImpactSfx::UiDeny);
			Notify(TEXT("いまはキャラを変えられません"));
		}
	}
	else
	{
		ChaosImpactSfx::Play2D(Owner, EChaosImpactSfx::UiBack);
	}
	// (Still in カラーエディット: leaving it is up to the player.)
}

void UChaosImpactColourEdit::PaintApplyAsk(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer,
	const double Now) const
{
	const float In = EaseOut(static_cast<float>(Now - ApplyAskAt) / 0.2f);
	const FPainter Shade{Design, Elements, Layer, In};
	Shade.Box(-1400.0f, -400.0f, 4400.0f, 2600.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));
	const FPainter Panel{Design, Elements, Layer + 1, In};
	const FPainter Words{Design, Elements, Layer + 3, In};
	const bool bUpright = UChaosImpactMenuWidget::IsUprightCanvas();
	const float PW = bUpright ? 820.0f : 720.0f;
	const float PX = (bUpright ? 450.0f : 800.0f) - PW * 0.5f;
	const float PY = bUpright ? 718.0f : 318.0f;
	const float PH = IsCePhone() ? 300.0f : 260.0f;
	RoundedBox(Panel, PX, PY + (1.0f - In) * 24.0f, PW, PH, 26.0f, FLinearColor(0.02f, 0.03f, 0.07f, 0.98f));
	Panel.Box(PX + 40.0f, PY + 8.0f, PW - 80.0f, 5.0f, Gold);
	Words.Text(TEXT("このキャラにしますか？"), PX + PW * 0.5f, PY + 30.0f, 34.0f, Paper, ETextAlign::Center, TEXT("Black"));
	const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
	const TArray<FChaosImpactColourPreset>* Presets = Colours ? &Colours->GetPresets(Character) : nullptr;
	const FString ColourName = Presets && Presets->IsValidIndex(Preset) ? FString::Printf(TEXT("カスタム：%s"), *(*Presets)[Preset].Name)
		: FString(TEXT("いつもの色"));
	const FString What = FString::Printf(TEXT("%s　（%s）"), ChaosImpactRoster::Get(Character).Name, *ColourName);
	Words.Text(What, PX + PW * 0.5f, PY + 92.0f, HudFit(What, IsCePhone() ? 26.0f : 22.0f, PW - 60.0f, TEXT("Bold")), Gold, ETextAlign::Center, TEXT("Bold"));
	const int32 Players = ApplyPlayers();
	for (int32 Choice = 0; Choice <= Players; ++Choice)
	{
		const FBox2D Rect = ApplyButtonRect(Choice);
		const float BX = static_cast<float>(Rect.Min.X), BY = static_cast<float>(Rect.Min.Y);
		const float BW = static_cast<float>(Rect.GetSize().X), BH = static_cast<float>(Rect.GetSize().Y);
		const bool bChosen = Choice == ApplyChoice;
		const bool bNo = Choice == Players;
		const FLinearColor Accent = bNo ? Muted : Players > 1 ? PlayerAccents[Choice % 4] : Gold;
		RoundedBox(Panel, BX, BY, BW, BH, 14.0f, bChosen ? Accent : FLinearColor(0.05f, 0.07f, 0.13f, 1.0f));
		if (!bChosen)
		{
			Panel.Outline(BX, BY, BW, BH, WithAlpha(Accent, 0.6f), 2.0f);
		}
		const FString Label = bNo ? FString(TEXT("しない")) : Players > 1 ? FString::Printf(TEXT("%dPにする"), Choice + 1) : FString(TEXT("このキャラにする"));
		Words.Text(Label, BX + BW * 0.5f, BY + (BH - 24.0f * 1.32f) * 0.5f, HudFit(Label, 24.0f, BW - 20.0f, TEXT("Black")),
			bChosen ? Ink : Paper, ETextAlign::Center, TEXT("Black"));
	}
	if (!IsCePhone())
	{
		const FString Guide = ChaosImpactHints::Text(Controller.Get(), TEXT("決定：{Confirm} ・ {Back}：しない"));
		Words.Text(Guide, 800.0f, PY + PH - 34.0f, HudFit(Guide, 15.0f, PW - 60.0f, TEXT("Bold")), Muted, ETextAlign::Center, TEXT("Bold"));
	}
}

#include "ChaosImpactCharacterSelect.h"
#include "ChaosImpactRecords.h"
#include "ChaosImpactCollectionPaint.h"
#include "ChaosImpactPhonePad.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactSfx.h"

#include "ChaosImpact.h"
#include "ChaosImpactCharacterPreview.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactCustomColour.h"
#include "ChaosImpactHints.h"
#include "ChaosImpactLoadoutSubsystem.h"
#include "ChaosImpactMyChara.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSettings.h"
#include "Engine/GameInstance.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Engine/LocalPlayer.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"

namespace
{
	using namespace ChaosImpactPaint;
	using EStep = UChaosImpactCharacterSelect::EStep;

	/** Player N's own controller on this machine (null when there is none). */
	const APlayerController* LocalPlayerController(const AChaosImpactPlayerController* Owner, const int32 Player)
	{
		const UGameInstance* GameInstance = Owner ? Owner->GetGameInstance() : nullptr;
		const TArray<ULocalPlayer*>* Locals = GameInstance ? &GameInstance->GetLocalPlayers() : nullptr;
		return Locals && Locals->IsValidIndex(Player) && (*Locals)[Player] ? (*Locals)[Player]->GetPlayerController(Owner->GetWorld()) : nullptr;
	}

	/** The same accents the controller assignment screen gives P1-P4. */
	FLinearColor SlotAccent(const int32 Player)
	{
		return PlayerAccents[FMath::Clamp(Player, 0, 3)];
	}

	/** Seconds between "start" and the next screen, so the GO! can land. */
	constexpr double StartDelay = 0.55;

	// Layout in the menus' design space: 1600 x 900, icons on the left, player windows on the right, guide bar below;
	// or (スマホ版, upright) 900 x 1600: the icons on top, the window under them, the bar at the bottom.
	struct FCsLayout
	{
		float IconSize, IconGap, GridLeft, GridTop, PanelLeft, PanelWidth, SelectPanelTop, SelectPanelBottom, WindowsLeft, WindowsTop,
			WindowsBottom, WindowsWidth, BarLeft, BarWidth, BarTop, BarHeight;
	};
	const FCsLayout& CsL()
	{
		static const FCsLayout Wide{ 112.0f, 8.0f, 160.0f, 180.0f, 56.0f, 688.0f, 136.0f, 792.0f, 770.0f, 136.0f, 792.0f, 774.0f, 56.0f, 1488.0f, 806.0f, 64.0f };
		// (スマホ版 sideways: the panels a little shorter, the bar taller for a thumb.)
		static const FCsLayout PhoneWide{ 108.0f, 8.0f, 168.0f, 178.0f, 56.0f, 688.0f, 136.0f, 770.0f, 770.0f, 136.0f, 770.0f, 774.0f, 56.0f, 1488.0f, 786.0f, 92.0f };
		static const FCsLayout Upright{ 144.0f, 8.0f, 156.0f, 196.0f, 40.0f, 820.0f, 150.0f, 966.0f, 40.0f, 984.0f, 1440.0f, 820.0f, 40.0f, 820.0f, 1458.0f, 92.0f };
		return UChaosImpactMenuWidget::IsUprightCanvas() ? Upright : UChaosImpactMenuWidget::IsPhoneBuild() ? PhoneWide : Wide;
	}

	/**
	 * スマホ版 (one player): the roster as big upright cards, three across, scrolled with a finger. Where they show (the
	 * panel's inside, under its head), each card's size, and how far the list scrolls.
	 */
	struct FPhoneGrid
	{
		FBox2D View;
		float CardW = 0.0f, CardH = 0.0f, Gap = 14.0f, Margin = 16.0f;
		int32 Columns = 3;
	};
	FPhoneGrid PhoneGrid()
	{
		FPhoneGrid G;
		const bool bUpright = UChaosImpactMenuWidget::IsUprightCanvas();
		G.View = FBox2D(FVector2D(CsL().PanelLeft + 12.0f, CsL().SelectPanelTop + 48.0f),
			FVector2D(CsL().PanelLeft + CsL().PanelWidth - 12.0f, CsL().SelectPanelBottom - 12.0f));
		const float Inner = static_cast<float>(G.View.GetSize().X) - G.Margin * 2.0f - 14.0f;
		G.CardW = (Inner - G.Gap * (G.Columns - 1)) / G.Columns;
		G.CardH = G.CardW * (bUpright ? 1.2f : 1.25f);
		return G;
	}
	int32 PhoneCardCount()
	{
		return ChaosImpactRoster::Num();
	}
	float PhoneGridMaxScroll()
	{
		const FPhoneGrid G = PhoneGrid();
		const int32 Lines = (PhoneCardCount() + G.Columns - 1) / G.Columns;
		const float Content = Lines * G.CardH + (Lines - 1) * G.Gap + G.Margin * 2.0f;
		return FMath::Max(0.0f, Content - static_cast<float>(G.View.GetSize().Y));
	}
	constexpr float WindowGap = 20.0f;

	bool IsAny(const FKey& Key, std::initializer_list<FKey> Keys)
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

	// Rounded shapes. The brushes live for the whole run: draw elements refer to them until the frame is drawn.
	const FSlateBrush& RoundBrush(const float Radius)
	{
		static const FSlateRoundedBoxBrush Small(FLinearColor::White, 12.0f);
		static const FSlateRoundedBoxBrush Medium(FLinearColor::White, 22.0f);
		static const FSlateRoundedBoxBrush Large(FLinearColor::White, 30.0f);
		return Radius <= 14.0f ? Small : Radius <= 24.0f ? Medium : Large;
	}

	void RoundBox(const FPainter& P, const float X, const float Y, const float W, const float H, const float Radius,
		const FLinearColor& Color)
	{
		if (W <= 0.0f || H <= 0.0f || P.Alpha * Color.A <= 0.001f)
		{
			return;
		}
		FSlateDrawElement::MakeBox(P.Elements, P.Layer,
			P.Geometry.ToPaintGeometry(FVector2f(W, H), FSlateLayoutTransform(FVector2f(X, Y))),
			&RoundBrush(Radius), ESlateDrawEffect::None, WithAlpha(Color, P.Alpha));
	}

	/** A hollow rounded frame: straight sides and quarter arcs (a rounded brush's outline draws filled here). */
	void RoundFrame(const FPainter& P, const float X, const float Y, const float W, const float H, const float Radius,
		const FLinearColor& Color, const float Width)
	{
		const float R = FMath::Min(Radius, FMath::Min(W, H) * 0.5f);
		const float Half = Width * 0.5f;
		P.Box(X + R, Y, W - R * 2.0f, Width, Color);
		P.Box(X + R, Y + H - Width, W - R * 2.0f, Width, Color);
		P.Box(X, Y + R, Width, H - R * 2.0f, Color);
		P.Box(X + W - Width, Y + R, Width, H - R * 2.0f, Color);
		const float ArcRadius = R - Half;
		P.Arc(FVector2D(X + R, Y + R), ArcRadius, 180.0f, 270.0f, Color, Width);
		P.Arc(FVector2D(X + W - R, Y + R), ArcRadius, 270.0f, 360.0f, Color, Width);
		P.Arc(FVector2D(X + W - R, Y + H - R), ArcRadius, 0.0f, 90.0f, Color, Width);
		P.Arc(FVector2D(X + R, Y + H - R), ArcRadius, 90.0f, 180.0f, Color, Width);
	}

	/** Draws a preview picture with Brush (its UV region already set) into X, Y, W, H. */
	void PaintPicture(const FPainter& P, const FSlateBrush& Brush, const float X, const float Y, const float W, const float H,
		const FLinearColor& Tint = FLinearColor::White)
	{
		if (!Brush.GetResourceObject() || W <= 0.0f || H <= 0.0f)
		{
			return;
		}
		FSlateDrawElement::MakeBox(P.Elements, P.Layer,
			P.Geometry.ToPaintGeometry(FVector2f(W, H), FSlateLayoutTransform(FVector2f(X, Y))),
			&Brush, ESlateDrawEffect::None, WithAlpha(Tint, P.Alpha));
	}

	FSlateBrush MakePictureBrush(AChaosImpactCharacterPreview* Stage)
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
}

int32 UChaosImpactCharacterSelect::GetRandomTileIndex()
{
	// スマホ版はリストの最後、PC/TV版（4x5グリッド）は20マス目（インデックス19＝一番右下）
	return UChaosImpactMenuWidget::IsPhoneBuild() ? ChaosImpactRoster::Num() : (GetTileCount() - 1);
}

bool UChaosImpactCharacterSelect::IsTileUnlocked(const int32 Tile)
{
	if (Tile == GetRandomTileIndex())
	{
		return true;
	}
	// (2026-11-22) 元ドッチ・ボール大統領: once solo mode has been cleared (a silhouette, ？？？, till then).
	if (Tile == ChaosImpactRoster::PresidentIndex && !ChaosImpactSolo::IsGameCleared())
	{
		return false;
	}
	return Tile >= 0 && Tile < ChaosImpactRoster::Num();
}

void UChaosImpactCharacterSelect::PickRandomCharacter(const int32 Player)
{
	if (!Slots.IsValidIndex(Player))
	{
		return;
	}
	// 解放済みのキャラだけを候補に集める
	TArray<int32> Candidates;
	for (int32 i = 0; i < ChaosImpactRoster::Num(); ++i)
	{
		if (IsTileUnlocked(i))
		{
			Candidates.Add(i);
		}
	}
	if (Candidates.IsEmpty())
	{
		return;
	}
	FSlot& Slot = Slots[Player];
	Slot.Character = Candidates[FMath::RandRange(0, Candidates.Num() - 1)];
	Slot.Preset = INDEX_NONE;
	// 色も被らない範囲でランダムに選ぶ
	const int32 RandomStartColour = FMath::RandRange(0, ChaosImpactRoster::ColourCount - 1);
	Slot.Colour = FindFreeColour(Player, Slot.Character, RandomStartColour, 1);
}

bool UChaosImpactCharacterSelect::IsPhoneGrid() const
{
	return UChaosImpactMenuWidget::IsPhoneBuild() && Slots.Num() == 1;
}

FVector2D UChaosImpactCharacterSelect::TileOrigin(const int32 Tile) const
{
	if (IsPhoneGrid())
	{
		const FPhoneGrid G = PhoneGrid();
		return FVector2D(G.View.Min.X + G.Margin + (Tile % G.Columns) * (G.CardW + G.Gap),
			G.View.Min.Y + G.Margin + (Tile / G.Columns) * (G.CardH + G.Gap) - GridScroll);
	}
	return FVector2D(CsL().GridLeft + (Tile % GridColumns) * (CsL().IconSize + CsL().IconGap), CsL().GridTop + (Tile / GridColumns) * (CsL().IconSize + CsL().IconGap));
}

FVector2D UChaosImpactCharacterSelect::TileSize() const
{
	if (IsPhoneGrid())
	{
		const FPhoneGrid G = PhoneGrid();
		return FVector2D(G.CardW, G.CardH);
	}
	return FVector2D(CsL().IconSize, CsL().IconSize);
}

FBox2D UChaosImpactCharacterSelect::GetTileRect(const int32 Tile) const
{
	const FVector2D Origin = TileOrigin(Tile);
	return FBox2D(Origin, Origin + TileSize());
}

int32 UChaosImpactCharacterSelect::GetShownTileCount() const
{
	// スマホ版はキャラ数+1、PC/TV版は全マス（20マス）を表示する
	return IsPhoneGrid() ? PhoneCardCount() + 1 : GetTileCount();
}

bool UChaosImpactCharacterSelect::IsTileInView(const int32 Tile) const
{
	if (!IsPhoneGrid())
	{
		return true;
	}
	const FBox2D View = PhoneGrid().View;
	const FBox2D Rect = GetTileRect(Tile);
	return Rect.Max.Y > View.Min.Y && Rect.Min.Y < View.Max.Y;
}

void UChaosImpactCharacterSelect::ScrollToTile(const int32 Tile)
{
	if (!IsPhoneGrid())
	{
		return;
	}
	const FPhoneGrid G = PhoneGrid();
	const float Top = G.Margin + (Tile / G.Columns) * (G.CardH + G.Gap);
	const float ViewH = static_cast<float>(G.View.GetSize().Y);
	if (Top - G.Margin < GridScroll)
	{
		GridScroll = Top - G.Margin;
	}
	else if (Top + G.CardH + G.Margin > GridScroll + ViewH)
	{
		GridScroll = Top + G.CardH + G.Margin - ViewH;
	}
	GridScroll = FMath::Clamp(GridScroll, 0.0f, PhoneGridMaxScroll());
	GridVelocity = 0.0f;
}

FBox2D UChaosImpactCharacterSelect::PhoneBackRect() const
{
	// スマホ版: もどる at the guide bar's left end.
	return FBox2D(FVector2D(CsL().BarLeft + 12.0f, CsL().BarTop + 10.0f), FVector2D(CsL().BarLeft + 212.0f, CsL().BarTop + CsL().BarHeight - 10.0f));
}

FBox2D UChaosImpactCharacterSelect::RowRect(const int32 Player) const
{
	// Along the window's bottom: on the right in a wide window (the picture is on the left), in the middle otherwise.
	const FBox2D Window = WindowRect(Player);
	const float W = static_cast<float>(Window.GetSize().X);
	const float H = static_cast<float>(Window.GetSize().Y);
	const bool bWide = W > H * 1.3f;
	const float RowW = bWide ? FMath::Min(W - 320.0f, 470.0f) : FMath::Min(W - 28.0f, 470.0f);
	const float RowX = bWide ? W - RowW - 18.0f : (W - RowW) * 0.5f;
	// (Small windows, three or four players: a shorter row under the name, the bio making room for it.)
	const bool bCompact = !bWide && W <= 400.0f;
	const float RowH = bCompact ? 76.0f : 94.0f;
	const float RowY = bCompact ? H - 80.0f : H - 102.0f;
	return FBox2D(Window.Min + FVector2D(RowX, RowY), Window.Min + FVector2D(RowX + RowW, RowY + RowH));
}

FBox2D UChaosImpactCharacterSelect::GetRowButtonRect(const int32 Player) const
{
	if (!Slots.IsValidIndex(Player) || Slots[Player].Step != EStep::Colour)
	{
		return FBox2D(ForceInit);
	}
	const FBox2D Row = RowRect(Player);
	const bool bCompact = Row.GetSize().Y < 90.0f;
	return FBox2D(FVector2D(Row.Max.X - 102.0f, Row.Min.Y + (bCompact ? 28.0f : 40.0f)), FVector2D(Row.Max.X - 10.0f, Row.Max.Y - (bCompact ? 8.0f : 10.0f)));
}

void UChaosImpactCharacterSelect::GetChipWindow(const int32 Player, int32& OutFirst, int32& OutCount, float& OutChipWidth) const
{
	OutFirst = 0;
	OutCount = 0;
	OutChipWidth = 0.0f;
	if (!Slots.IsValidIndex(Player) || Slots[Player].Step == EStep::Character || ChaosImpactRoster::Get(Slots[Player].Character).bColourVariants)
	{
		return;
	}
	const int32 Choices = PresetCount(Slots[Player].Character) + 1;
	if (Choices <= 1)
	{
		return;
	}
	const FBox2D Row = RowRect(Player);
	OutChipWidth = Row.GetSize().X > 400.0f ? 58.0f : 46.0f;
	// From the row's left edge to the 決定 button (kept clear once done, too, so nothing moves).
	const float Room = static_cast<float>(Row.GetSize().X) - 12.0f - 112.0f;
	OutCount = FMath::Min(Choices, FMath::Max(1, FMath::FloorToInt((Room + 6.0f) / (OutChipWidth + 6.0f))));
	// The chosen one stays in view.
	OutFirst = FMath::Clamp(Slots[Player].Preset + 1 - OutCount / 2, 0, Choices - OutCount);
}

FBox2D UChaosImpactCharacterSelect::GetChipRect(const int32 Player, const int32 Choice) const
{
	int32 First = 0, Count = 0;
	float ChipW = 0.0f;
	GetChipWindow(Player, First, Count, ChipW);
	if (Choice < First || Choice >= First + Count)
	{
		return FBox2D(ForceInit);
	}
	const FBox2D Row = RowRect(Player);
	const bool bCompact = Row.GetSize().Y < 90.0f;
	const FVector2D At(Row.Min.X + 12.0f + (Choice - First) * (ChipW + 6.0f), Row.Min.Y + (bCompact ? 30.0f : 42.0f));
	return FBox2D(At, At + FVector2D(ChipW, bCompact ? 36.0f : 40.0f));
}

int32 UChaosImpactCharacterSelect::GetMousePlayer() const
{
	const AChaosImpactPlayerController* Owner = Controller.Get();
	const int32 Player = Owner ? Owner->GetLocalPlayerIndexForDevice(true, 0) : INDEX_NONE;
	return Slots.IsValidIndex(Player) ? Player : Slots.Num() == 1 ? 0 : INDEX_NONE;
}

FBox2D UChaosImpactCharacterSelect::WindowRect(const int32 Player) const
{
	const float WinTop = CsL().WindowsTop;
	const float WinBottom = CsL().WindowsBottom;
	const float Height = WinBottom - WinTop;
	if (Slots.Num() <= 1)
	{
		return FBox2D(FVector2D(CsL().WindowsLeft, WinTop), FVector2D(CsL().WindowsLeft + CsL().WindowsWidth, WinBottom));
	}
	if (Slots.Num() == 2)
	{
		const float Each = (Height - WindowGap) * 0.5f;
		const float Top = WinTop + Player * (Each + WindowGap);
		return FBox2D(FVector2D(CsL().WindowsLeft, Top), FVector2D(CsL().WindowsLeft + CsL().WindowsWidth, Top + Each));
	}
	const float EachWidth = (CsL().WindowsWidth - WindowGap) * 0.5f;
	const float EachHeight = (Height - WindowGap) * 0.5f;
	const float Left = CsL().WindowsLeft + (Player % 2) * (EachWidth + WindowGap);
	const float Top = WinTop + (Player / 2) * (EachHeight + WindowGap);
	return FBox2D(FVector2D(Left, Top), FVector2D(Left + EachWidth, Top + EachHeight));
}

void UChaosImpactCharacterSelect::Open(AChaosImpactPlayerController* InController)
{
	Close();
	Controller = InController;
	UWorld* World = InController ? InController->GetWorld() : nullptr;
	const UChaosImpactLoadoutSubsystem* Loadouts = UChaosImpactLoadoutSubsystem::Get(InController);
	if (!World)
	{
		return;
	}
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Parameters.ObjectFlags |= RF_Transient;
	const auto SpawnStage = [World, &Parameters](const FVector& Location)
	{
		return World->SpawnActor<AChaosImpactCharacterPreview>(AChaosImpactCharacterPreview::StaticClass(), Location,
			FRotator::ZeroRotator, Parameters);
	};

	// Icon faces: every roster character in its first colour, filmed far away from the level. They are made a
	// couple per frame in Tick (all at once held the screen up for most of a second as it opened).
	Portraits.Init(nullptr, ChaosImpactRoster::Num());
	PortraitBrushes.Init(FSlateBrush(), ChaosImpactRoster::Num());
	PortraitPendingSeconds.Init(0.0f, ChaosImpactRoster::Num());
	PortraitsMade = 0;

	int32 DevPlayers = 0, DevCharacter = INDEX_NONE;
	FParse::Value(FCommandLine::Get(), TEXT("CIDevSelectPlayers="), DevPlayers);
	FParse::Value(FCommandLine::Get(), TEXT("CIDevSelectCharacter="), DevCharacter);
	const int32 PlayerCount = FMath::Clamp(DevPlayers > 0 ? DevPlayers : InController->GetRequestedLocalPlayerCount(), 1, 4);
	Slots.SetNum(PlayerCount);
	for (int32 Player = 0; Player < PlayerCount; ++Player)
	{
		FSlot& Slot = Slots[Player];
		const FChaosImpactLoadout Saved = Loadouts ? Loadouts->GetLoadout(Player) : FChaosImpactLoadout();
		Slot.Character = ChaosImpactRoster::ClampIndex(DevCharacter >= 0 ? DevCharacter : Saved.Character);
		Slot.Cursor = Slot.Character;
		// Keep the last colour unless an earlier player already wears it on the same character.
		Slot.Colour = FindFreeColour(Player, Slot.Character,
			Saved.Colour >= 0 ? Saved.Colour : Player % ChaosImpactRoster::ColourCount, 1);
		Slot.Preset = ChaosImpactRoster::IsMyChara(Slot.Character)
			// (マイキャラ: the loadout keeps which of the ten; the row offers the made ones in order.)
			? ChaosImpactMyChara::GetMadeSlots().IndexOfByKey(Saved.ColourPreset)
			: Saved.ColourPreset >= 0 && Saved.ColourPreset < PresetCount(Slot.Character) ? Saved.ColourPreset : INDEX_NONE;
		Slot.bKeyboard = InController->IsKeyboardMouseAssignedToPlayer(Player);
		Slot.Profile = FMath::Max(ChaosImpactSettings::FindProfile(Saved.Nickname), 0);
		AChaosImpactCharacterPreview* Stage = SpawnStage(FVector(Player * 1600.0f, -90000.0f, 40000.0f));
		Previews.Add(Stage);
		PictureBrushes.Add(MakePictureBrush(Stage));
		RefreshPreview(Player);
	}
	OpenedAt = FPlatformTime::Seconds();
	AllReadyAt = -100.0;
	bStarting = false;
	NamePickerOwner = INDEX_NONE;
	NameEntry.Close();
	bOpen = true;
	// スマホ版: the cards scrolled so the last pick shows.
	GridScroll = 0.0f;
	GridVelocity = 0.0f;
	bGridPress = false;
	bGridDrag = false;
	if (Slots.IsValidIndex(0))
	{
		ScrollToTile(Slots[0].Cursor);
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Character select opened for %d player(s)"), PlayerCount);
}

void UChaosImpactCharacterSelect::Close()
{
	for (AChaosImpactCharacterPreview* Stage : Previews)
	{
		if (IsValid(Stage))
		{
			Stage->Destroy();
		}
	}
	for (AChaosImpactCharacterPreview* Stage : Portraits)
	{
		if (IsValid(Stage))
		{
			Stage->Destroy();
		}
	}
	Previews.Reset();
	Portraits.Reset();
	PortraitPendingSeconds.Reset();
	PortraitBornAt.Reset();
	PortraitFrame = 0;
	PortraitsMade = 0;
	PictureBrushes.Reset();
	PortraitBrushes.Reset();
	Slots.Reset();
	bOpen = false;
	bStarting = false;
}

bool UChaosImpactCharacterSelect::AreAllReady() const
{
	if (Slots.IsEmpty())
	{
		return false;
	}
	for (const FSlot& Slot : Slots)
	{
		if (Slot.Step != EStep::Done)
		{
			return false;
		}
	}
	return true;
}

bool UChaosImpactCharacterSelect::IsColourTaken(const int32 Player, const int32 Character, const int32 Colour) const
{
	for (int32 Other = 0; Other < Slots.Num(); ++Other)
	{
		// While opening, earlier players' saved colours count; afterwards only players who have chosen a character.
		const bool bCounts = bOpen ? Slots[Other].Step != EStep::Character : Other < Player;
		if (Other != Player && bCounts && Slots[Other].Character == Character && Slots[Other].Colour == Colour)
		{
			return true;
		}
	}
	return false;
}

int32 UChaosImpactCharacterSelect::FindFreeColour(const int32 Player, const int32 Character, const int32 Start,
	const int32 Direction) const
{
	const int32 Count = ChaosImpactRoster::ColourCount;
	const int32 Step = Direction < 0 ? -1 : 1;
	for (int32 Offset = 0; Offset < Count; ++Offset)
	{
		const int32 Colour = ((Start + Step * Offset) % Count + Count) % Count;
		if (!IsColourTaken(Player, Character, Colour))
		{
			return Colour;
		}
	}
	return (Start % Count + Count) % Count;
}

int32 UChaosImpactCharacterSelect::PresetCount(const int32 Character) const
{
	if (ChaosImpactRoster::IsMyChara(Character))
	{
		// マイキャラ: the ones made in キャラクリエイト are its "presets".
		return ChaosImpactMyChara::GetMadeSlots().Num();
	}
	const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
	return Colours ? Colours->GetPresets(Character).Num() : 0;
}

bool UChaosImpactCharacterSelect::HasColourStep(const int32 Character) const
{
	return ChaosImpactRoster::Get(Character).bColourVariants || PresetCount(Character) > 0;
}

void UChaosImpactCharacterSelect::RefreshPreview(const int32 Player)
{
	if (Slots.IsValidIndex(Player) && Previews.IsValidIndex(Player) && IsValid(Previews[Player]))
	{
		const FSlot& Slot = Slots[Player];
		Previews[Player]->ShowLoadout(Slot.Character, Slot.Colour, SlotAccent(Player));
		const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
		Previews[Player]->ShowCustomColours(Colours ? Colours->GetPresetParts(Slot.Character, Slot.Preset) : TArray<uint8>());
		Previews[Player]->ShowPresetPaint(Slot.Character, PresetToKeep(Slot.Character, Slot.Preset));
	}
}

int32 UChaosImpactCharacterSelect::PresetToKeep(const int32 Character, const int32 Preset)
{
	if (!ChaosImpactRoster::IsMyChara(Character))
	{
		return Preset;
	}
	const TArray<int32> Made = ChaosImpactMyChara::GetMadeSlots();
	return Made.IsValidIndex(Preset) ? Made[Preset] : INDEX_NONE;
}

void UChaosImpactCharacterSelect::Commit(const int32 Player)
{
	if (!Slots.IsValidIndex(Player))
	{
		return;
	}
	const FSlot& Slot = Slots[Player];
	if (UChaosImpactLoadoutSubsystem* Loadouts = UChaosImpactLoadoutSubsystem::Get(Controller.Get()))
	{
		FChaosImpactLoadout Loadout;
		Loadout.Character = Slot.Character;
		Loadout.Colour = Slot.Colour;
		Loadout.ColourPreset = PresetToKeep(Slot.Character, Slot.Preset);
		Loadouts->SetLoadout(Player, Loadout);
	}
}

void UChaosImpactCharacterSelect::SetStep(const int32 Player, const EStep Step)
{
	FSlot& Slot = Slots[Player];
	Slot.Step = Step;
	Slot.StepAt = FPlatformTime::Seconds();
	AllReadyAt = AreAllReady() ? Slot.StepAt : -100.0;
}

void UChaosImpactCharacterSelect::MoveCursor(const int32 Player, const int32 Columns, const int32 Rows)
{
	if (!bOpen || bStarting || !Slots.IsValidIndex(Player))
	{
		return;
	}
	FSlot& Slot = Slots[Player];
	if (Slot.Step == EStep::Colour)
	{
		// The colour row is worked with left and right; up and down go through the カスタムカラー presets. (Without colours
		// to choose, the row is the カスタムカラー, so left and right go through them.)
		if (Columns != 0)
		{
			if (ChaosImpactRoster::Get(Slot.Character).bColourVariants)
			{
				ChangeColour(Player, Columns);
			}
			else
			{
				ChangePreset(Player, Columns);
			}
		}
		else if (Rows != 0)
		{
			ChangePreset(Player, Rows);
		}
		return;
	}
	if (Slot.Step != EStep::Character)
	{
		return;
	}
	const int32 Across = IsPhoneGrid() ? PhoneGrid().Columns : GridColumns;
	const int32 Down = IsPhoneGrid() ? (PhoneCardCount() + Across - 1) / Across : GridRows;
	const int32 Column = FMath::Clamp(Slot.Cursor % Across + FMath::Sign(Columns), 0, Across - 1);
	const int32 Row = FMath::Clamp(Slot.Cursor / Across + FMath::Sign(Rows), 0, Down - 1);
	const int32 Tile = FMath::Min(Row * Across + Column, GetShownTileCount() - 1);
	ScrollToTile(Tile);
	if (Tile == Slot.Cursor)
	{
		return;
	}
	Slot.Cursor = Tile;
	Slot.MovedAt = FPlatformTime::Seconds();
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove);
	// The window shows the character under the cursor straight away.
	if (IsTileUnlocked(Tile) && Tile != Slot.Character)
	{
		Slot.Character = Tile;
		Slot.Preset = INDEX_NONE;
		RefreshPreview(Player);
	}
}

void UChaosImpactCharacterSelect::ChangeColour(const int32 Player, const int32 Direction)
{
	if (!bOpen || bStarting || !Slots.IsValidIndex(Player) || Slots[Player].Step != EStep::Colour)
	{
		return;
	}
	if (!ChaosImpactRoster::Get(Slots[Player].Character).bColourVariants)
	{
		// LB / RB (Q / E): the カスタムカラー, the only colours there are.
		ChangePreset(Player, Direction);
		return;
	}
	FSlot& Slot = Slots[Player];
	const int32 Step = Direction < 0 ? -1 : 1;
	const int32 Next = FindFreeColour(Player, Slot.Character, Slot.Colour + Step, Step);
	if (Next == Slot.Colour)
	{
		return;
	}
	Slot.Colour = Next;
	Slot.LastDirection = Step;
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
	Slot.ChangedAt = FPlatformTime::Seconds();
	RefreshPreview(Player);
	Commit(Player);
}

void UChaosImpactCharacterSelect::ChangePreset(const int32 Player, const int32 Direction)
{
	if (!bOpen || bStarting || !Slots.IsValidIndex(Player) || Slots[Player].Step != EStep::Colour)
	{
		return;
	}
	FSlot& Slot = Slots[Player];
	const int32 Count = PresetCount(Slot.Character);
	if (Count <= 0)
	{
		return;
	}
	// None, then each preset, round again.
	const int32 Choices = Count + 1;
	Slot.Preset = ((Slot.Preset + 1 + (Direction < 0 ? -1 : 1)) % Choices + Choices) % Choices - 1;
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
	Slot.ChangedAt = FPlatformTime::Seconds();
	RefreshPreview(Player);
	Commit(Player);
}

void UChaosImpactCharacterSelect::SetPreset(const int32 Player, const int32 Preset)
{
	if (!bOpen || bStarting || !Slots.IsValidIndex(Player) || Slots[Player].Step != EStep::Colour)
	{
		return;
	}
	FSlot& Slot = Slots[Player];
	const int32 Wanted = Preset >= 0 && Preset < PresetCount(Slot.Character) ? Preset : INDEX_NONE;
	if (Wanted == Slot.Preset)
	{
		return;
	}
	Slot.LastDirection = Wanted > Slot.Preset ? 1 : -1;
	Slot.Preset = Wanted;
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiValue);
	Slot.ChangedAt = FPlatformTime::Seconds();
	RefreshPreview(Player);
	Commit(Player);
}

void UChaosImpactCharacterSelect::PointAt(const int32 Player, const int32 Tile)
{
	if (!bOpen || bStarting || !Slots.IsValidIndex(Player) || Slots[Player].Step != EStep::Character
		|| Tile < 0 || Tile >= GetTileCount() || Tile == Slots[Player].Cursor)
	{
		return;
	}
	FSlot& Slot = Slots[Player];
	Slot.Cursor = Tile;
	Slot.MovedAt = FPlatformTime::Seconds();
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiMove);
	// The window shows the character under the cursor straight away.
	if (IsTileUnlocked(Tile) && Tile != Slot.Character)
	{
		Slot.Character = Tile;
		Slot.Preset = INDEX_NONE;
		RefreshPreview(Player);
	}
}

void UChaosImpactCharacterSelect::PressConfirm(const int32 Player)
{
	if (!bOpen || bStarting || !Slots.IsValidIndex(Player))
	{
		return;
	}
	if (AreAllReady())
	{
		// Everyone is done: whoever presses again starts.
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiStart);
		bStarting = true;
		StartAt = FPlatformTime::Seconds() + StartDelay;
		for (AChaosImpactCharacterPreview* Stage : Previews)
		{
			if (IsValid(Stage))
			{
				Stage->PlayReady();
			}
		}
		UE_LOG(LogChaosImpact, Log, TEXT("Character select: starting (pressed by P%d)"), Player + 1);
		return;
	}
	FSlot& Slot = Slots[Player];
	if (Slot.Step == EStep::Character)
	{
		if (!IsTileUnlocked(Slot.Cursor))
		{
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiDeny);
			return;
		}
		if (Slot.Cursor == GetRandomTileIndex())
		{
			ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiReady);
			PickRandomCharacter(Player);
			SetStep(Player, EStep::Done);
			Slot.ChangedAt = Slot.StepAt;
			RefreshPreview(Player);
			Commit(Player);
			if (Previews.IsValidIndex(Player) && IsValid(Previews[Player]))
			{
				Previews[Player]->PlayReady();
			}
			return;
		}
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiSelect);
		if (Slot.Character != Slot.Cursor)
		{
			Slot.Preset = INDEX_NONE;
		}
		Slot.Character = Slot.Cursor;
		const bool bVariants = HasColourStep(Slot.Character);
		SetStep(Player, bVariants ? EStep::Colour : EStep::Done);
		// The row opens on a colour nobody else has on this character.
		Slot.Colour = FindFreeColour(Player, Slot.Character, Slot.Colour, 1);
		Slot.ChangedAt = Slot.StepAt;
		RefreshPreview(Player);
		Commit(Player);
		if (!bVariants && Previews.IsValidIndex(Player) && IsValid(Previews[Player]))
		{
			Previews[Player]->PlayReady();
		}
	}
	else if (Slot.Step == EStep::Colour)
	{
		ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiReady);
		SetStep(Player, EStep::Done);
		Commit(Player);
		if (Previews.IsValidIndex(Player) && IsValid(Previews[Player]))
		{
			Previews[Player]->PlayReady();
		}
	}
}

void UChaosImpactCharacterSelect::PressBack(const int32 Player)
{
	if (!bOpen || bStarting || !Slots.IsValidIndex(Player))
	{
		return;
	}
	const FSlot& Slot = Slots[Player];
	ChaosImpactSfx::Play2D(Controller.Get(), EChaosImpactSfx::UiBack);
	if (Slot.Step == EStep::Done)
	{
		SetStep(Player, HasColourStep(Slot.Character) ? EStep::Colour : EStep::Character);
		return;
	}
	if (Slot.Step == EStep::Colour)
	{
		SetStep(Player, EStep::Character);
		return;
	}
	// Only 1P leaves the screen, so another player stepping back never throws everyone out.
	if (Player == 0 && Controller.IsValid())
	{
		Controller->CancelCharacterSelection();
	}
}

UTextureRenderTarget2D* UChaosImpactCharacterSelect::GetPortraitPicture(const int32 Character, double& OutBornAt) const
{
	const double* Born = PortraitBornAt.Find(Character);
	OutBornAt = Born ? *Born : -1.0;
	const AChaosImpactCharacterPreview* Portrait = Portraits.IsValidIndex(Character) ? Portraits[Character].Get() : nullptr;
	return IsValid(Portrait) ? Portrait->GetPicture() : nullptr;
}

UTextureRenderTarget2D* UChaosImpactCharacterSelect::GetPlayerPicture(const int32 Player) const
{
	const AChaosImpactCharacterPreview* Stage = Previews.IsValidIndex(Player) ? Previews[Player].Get() : nullptr;
	return IsValid(Stage) ? Stage->GetPicture() : nullptr;
}

void UChaosImpactCharacterSelect::SetProfileFromPhone(const int32 Player, const int32 Profile)
{
	if (bOpen && Slots.IsValidIndex(Player) && Profile >= 0 && Profile < ChaosImpactSettings::GetProfileCount())
	{
		SetProfile(Player, Profile);
	}
}

void UChaosImpactCharacterSelect::SetNewNameFromPhone(const int32 Player, const FString& Name)
{
	const FString Clean = Name.TrimStartAndEnd().Left(ChaosImpactSettings::MaxNameLength);
	if (!bOpen || !Slots.IsValidIndex(Player) || Clean.IsEmpty())
	{
		return;
	}
	// (A name already made is simply picked.)
	const int32 Profile = ChaosImpactSettings::AddProfile(Clean);
	if (Profile != INDEX_NONE)
	{
		SetProfile(Player, Profile);
	}
}

void UChaosImpactCharacterSelect::Tick(const float DeltaSeconds)
{
	// A name written on a phone's own keyboard closes the entry from there: its result is taken here (2026-11-24).
	if (bOpen && !NameEntry.IsOpen())
	{
		FinishNameEntry();
	}
	if (bOpen && IsPhoneGrid() && !bGridPress && !FMath::IsNearlyZero(GridVelocity, 1.0f))
	{
		// スマホ版: let go moving, the list glides on and slows (stopping at its ends).
		const float Max = PhoneGridMaxScroll();
		GridScroll += GridVelocity * DeltaSeconds;
		GridVelocity *= FMath::Exp(-4.5f * DeltaSeconds);
		if (GridScroll <= 0.0f || GridScroll >= Max)
		{
			GridScroll = FMath::Clamp(GridScroll, 0.0f, Max);
			GridVelocity = 0.0f;
		}
	}
	else if (bOpen && !bGridPress && FMath::Abs(GridVelocity) <= 1.0f)
	{
		GridVelocity = 0.0f;
	}
	if (bOpen && IsPhoneGrid())
	{
		// (Turned the other way, the list is a different length: kept inside it.)
		GridScroll = FMath::Clamp(GridScroll, 0.0f, PhoneGridMaxScroll());
	}
	if (bOpen)
	{
		const float Step = FMath::Min(DeltaSeconds, 0.1f);
		for (AChaosImpactCharacterPreview* Stage : Previews)
		{
			if (IsValid(Stage))
			{
				Stage->Animate(Step);
				Stage->FilmNow();
			}
		}
		// The icon faces, two more each frame until all are made.
		for (int32 Made = 0; Made < 2 && PortraitsMade < Portraits.Num(); ++Made, ++PortraitsMade)
		{
			FActorSpawnParameters Parameters;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Parameters.ObjectFlags |= RF_Transient;
			AChaosImpactCharacterPreview* Portrait = Controller.IsValid() && Controller->GetWorld()
				? Controller->GetWorld()->SpawnActor<AChaosImpactCharacterPreview>(AChaosImpactCharacterPreview::StaticClass(),
					FVector(PortraitsMade * 1600.0f, -96000.0f, 40000.0f), FRotator::ZeroRotator, Parameters)
				: nullptr;
			if (Portrait)
			{
				Portrait->ShowLoadout(PortraitsMade, 0, Paper);
				Portrait->UseAsPortrait();
			}
			Portraits[PortraitsMade] = Portrait;
			PortraitBrushes[PortraitsMade] = MakePictureBrush(Portrait);
			PortraitBornAt.Add(PortraitsMade, FPlatformTime::Seconds());
		}
		// Each icon face is a whole scene filmed: only the faces the players' cursors are on keep moving (filmed every
		// other frame, with the time they missed). The rest hold still after their first second, when their textures
		// have arrived; a tile left keeps its last frame.
		++PortraitFrame;
		const double NowSeconds = FPlatformTime::Seconds();
		for (int32 Index = 0; Index < Portraits.Num(); ++Index)
		{
			PortraitPendingSeconds[Index] += Step;
			AChaosImpactCharacterPreview* Stage = Portraits[Index];
			if (!IsValid(Stage))
			{
				continue;
			}
			bool bHovered = false;
			for (const FSlot& Slot : Slots)
			{
				bHovered |= Slot.Cursor == Index;
			}
			const double* Born = PortraitBornAt.Find(Index);
			const bool bSettling = Born && NowSeconds - *Born < 1.2;
			if ((bHovered || bSettling) && (PortraitFrame + Index) % (bHovered ? 2 : 4) == 0)
			{
				Stage->Animate(FMath::Min(PortraitPendingSeconds[Index], 0.1f));
				Stage->FilmNow();
				PortraitPendingSeconds[Index] = 0.0f;
			}
		}
	}
	if (!bOpen || !bStarting || FPlatformTime::Seconds() < StartAt)
	{
		return;
	}
	for (int32 Player = 0; Player < Slots.Num(); ++Player)
	{
		Commit(Player);
	}
	bStarting = false;
	// Going on closes this screen through the menu, so nothing may follow it.
	if (AChaosImpactPlayerController* Owner = Controller.Get())
	{
		Owner->ConfirmCharacterSelection();
	}
}

bool UChaosImpactCharacterSelect::HandleKeyDown(const FKeyEvent& Event)
{
	AChaosImpactPlayerController* Owner = Controller.Get();
	const FKey Key = Event.GetKey();
	if (!bOpen || !Owner || Key.IsMouseButton())
	{
		return false;
	}
	const int32 Player = Owner->GetLocalPlayerIndexForDevice(!Key.IsGamepadKey(), Event.GetInputDeviceId().GetId());
	if (!Slots.IsValidIndex(Player))
	{
		// A device nobody holds does nothing here, and must not reach the rest of the menu either.
		return true;
	}
	const bool bRepeat = Event.IsRepeat();
	// A Switch controller decides with A (its right button) when that option is on.
	const FKey MenuKey = ChaosImpactSettings::ToMenuKey(Key, Event.GetInputDeviceId().GetId());
	if (NameEntry.IsOpen())
	{
		if (Player == NameEntry.GetOwner())
		{
			NameEntry.HandleKey(MenuKey, bRepeat);
			FinishNameEntry();
		}
		return true;
	}
	if (NamePickerOwner != INDEX_NONE)
	{
		if (Player != NamePickerOwner)
		{
			return true;
		}
		if (IsAny(MenuKey, {EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::W}))
		{
			NamePickerChoice = (NamePickerChoice + NamePickerLines() - 1) % NamePickerLines();
		}
		else if (IsAny(MenuKey, {EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::S}))
		{
			NamePickerChoice = (NamePickerChoice + 1) % NamePickerLines();
		}
		else if (!bRepeat && IsAny(MenuKey, {EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar}))
		{
			PickName(NamePickerChoice);
		}
		else if (!bRepeat && IsAny(MenuKey, {EKeys::Gamepad_FaceButton_Right, EKeys::Escape, EKeys::BackSpace,
			EKeys::Gamepad_FaceButton_Top, EKeys::N, EKeys::Tab}))
		{
			CloseNamePicker();
		}
		return true;
	}
	if (!bRepeat && !bStarting && IsAny(MenuKey, {EKeys::Gamepad_FaceButton_Top, EKeys::N, EKeys::Tab}))
	{
		OpenNamePicker(Player);
		return true;
	}
	if (IsAny(MenuKey, {EKeys::Gamepad_DPad_Left, EKeys::Left, EKeys::A}))
	{
		MoveCursor(Player, -1, 0);
	}
	else if (IsAny(Key, {EKeys::Gamepad_DPad_Right, EKeys::Right, EKeys::D}))
	{
		MoveCursor(Player, 1, 0);
	}
	else if (IsAny(Key, {EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::W}))
	{
		MoveCursor(Player, 0, -1);
	}
	else if (IsAny(Key, {EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::S}))
	{
		MoveCursor(Player, 0, 1);
	}
	else if (IsAny(Key, {EKeys::Gamepad_LeftShoulder, EKeys::Q}))
	{
		ChangeColour(Player, -1);
	}
	else if (IsAny(Key, {EKeys::Gamepad_RightShoulder, EKeys::E}))
	{
		ChangeColour(Player, 1);
	}
	else if (!bRepeat && IsAny(MenuKey, {EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_Special_Right, EKeys::Enter,
		EKeys::SpaceBar}))
	{
		PressConfirm(Player);
	}
	else if (!bRepeat && IsAny(MenuKey, {EKeys::Gamepad_FaceButton_Right, EKeys::Escape, EKeys::BackSpace}))
	{
		PressBack(Player);
	}
	return true;
}

bool UChaosImpactCharacterSelect::HandleAnalog(const FAnalogInputEvent& Event)
{
	AChaosImpactPlayerController* Owner = Controller.Get();
	const FKey Key = Event.GetKey();
	if (!bOpen || !Owner || (Key != EKeys::Gamepad_LeftX && Key != EKeys::Gamepad_LeftY))
	{
		return false;
	}
	const int32 Player = Owner->GetLocalPlayerIndexForDevice(false, Event.GetInputDeviceId().GetId());
	if (!Slots.IsValidIndex(Player))
	{
		return true;
	}
	if (NameEntry.IsOpen())
	{
		if (Player == NameEntry.GetOwner())
		{
			NameEntry.HandleAnalog(Key, Event.GetAnalogValue());
		}
		return true;
	}
	if (NamePickerOwner != INDEX_NONE)
	{
		const double When = FPlatformTime::Seconds();
		if (Player == NamePickerOwner && Key == EKeys::Gamepad_LeftY && FMath::Abs(Event.GetAnalogValue()) >= 0.65f
			&& When >= NextPickerStickAt)
		{
			NextPickerStickAt = When + 0.2;
			NamePickerChoice = (NamePickerChoice + NamePickerLines() + (Event.GetAnalogValue() > 0.0f ? -1 : 1)) % NamePickerLines();
		}
		return true;
	}
	FSlot& Slot = Slots[Player];
	const float Value = Event.GetAnalogValue();
	const double Now = FPlatformTime::Seconds();
	const int32 Axis = Key == EKeys::Gamepad_LeftX ? 0 : 1;
	if (FMath::Abs(Value) < 0.3f)
	{
		Slot.bStickHeld[Axis] = false;
		return true;
	}
	// A flick moves once; holding repeats.
	if (FMath::Abs(Value) >= 0.65f && (!Slot.bStickHeld[Axis] || Now >= Slot.NextStickAt[Axis]))
	{
		Slot.NextStickAt[Axis] = Now + (Slot.bStickHeld[Axis] ? 0.16 : 0.38);
		Slot.bStickHeld[Axis] = true;
		if (Axis == 0)
		{
			MoveCursor(Player, Value > 0.0f ? 1 : -1, 0);
		}
		else
		{
			// Stick up is positive Y, the row above.
			MoveCursor(Player, 0, Value > 0.0f ? -1 : 1);
		}
	}
	return true;
}

bool UChaosImpactCharacterSelect::HandleClick(const FVector2D& DesignPoint)
{
	AChaosImpactPlayerController* Owner = Controller.Get();
	if (!bOpen || !Owner)
	{
		return false;
	}
	MousePoint = DesignPoint;
	const int32 Player = GetMousePlayer();
	if (!Slots.IsValidIndex(Player))
	{
		return false;
	}
	if (NameEntry.IsOpen())
	{
		if (Player == NameEntry.GetOwner())
		{
			NameEntry.HandleClick(DesignPoint);
			FinishNameEntry();
		}
		return true;
	}
	if (NamePickerOwner != INDEX_NONE)
	{
		if (Player == NamePickerOwner)
		{
			for (int32 Line = 0; Line < NamePickerLines(); ++Line)
			{
				if (PickerLineRect(Line).IsInside(DesignPoint))
				{
					PickName(Line);
					return true;
				}
			}
			CloseNamePicker();
		}
		return true;
	}
	if (!bStarting && NameTagRect(Player).IsInside(DesignPoint))
	{
		OpenNamePicker(Player);
		return true;
	}
	if (UChaosImpactMenuWidget::IsPhoneBuild() && !bStarting && PhoneBackRect().IsInside(DesignPoint))
	{
		PressBack(Player);
		return true;
	}
	if (AreAllReady() && DesignPoint.Y >= CsL().BarTop)
	{
		PressConfirm(Player);
		return true;
	}
	if (bStarting)
	{
		return true;
	}
	FSlot& Slot = Slots[Player];
	// Their window's colour row: a chip wears that colour, the button is 決定.
	for (int32 Choice = 0; Choice <= PresetCount(Slot.Character); ++Choice)
	{
		const FBox2D Chip = GetChipRect(Player, Choice);
		if (Chip.bIsValid && Chip.IsInside(DesignPoint))
		{
			SetPreset(Player, Choice - 1);
			return true;
		}
	}
	if (const FBox2D Button = GetRowButtonRect(Player); Button.bIsValid && Button.IsInside(DesignPoint))
	{
		PressConfirm(Player);
		return true;
	}
	if (IsPhoneGrid() && PhoneGrid().View.IsInside(DesignPoint))
	{
		bGridPress = true;
		bGridDrag = false;
		GridPressPoint = DesignPoint;
		GridPressScroll = GridScroll;
		GridLastMoveAt = FPlatformTime::Seconds();
		GridLastY = static_cast<float>(DesignPoint.Y);
		GridVelocity = 0.0f;
		return true;
	}
	return ClickTile(Player, DesignPoint);
}

bool UChaosImpactCharacterSelect::ClickTile(const int32 Player, const FVector2D& DesignPoint)
{
	if (!Slots.IsValidIndex(Player) || bStarting)
	{
		return false;
	}
	FSlot& Slot = Slots[Player];
	for (int32 Tile = 0; Tile < GetShownTileCount(); ++Tile)
	{
		if (!GetTileRect(Tile).IsInside(DesignPoint) || !IsTileInView(Tile))
		{
			continue;
		}
		if (Slot.Step != EStep::Character)
		{
			if (Tile == Slot.Character)
			{
				// The one already picked: as 決定 (a second click on it finishes its colour).
				if (Slot.Step == EStep::Colour)
				{
					PressConfirm(Player);
				}
				return true;
			}
			// Another icon: that one is picked instead.
			SetStep(Player, EStep::Character);
		}
		PointAt(Player, Tile);
		Slot.Cursor = Tile;
		PressConfirm(Player);
		return true;
	}
	return false;
}

bool UChaosImpactCharacterSelect::HandleRightClick()
{
	if (!bOpen)
	{
		return false;
	}
	if (NameEntry.IsOpen())
	{
		return true;
	}
	if (NamePickerOwner != INDEX_NONE)
	{
		CloseNamePicker();
		return true;
	}
	PressBack(GetMousePlayer());
	return true;
}

int32 UChaosImpactCharacterSelect::Paint(const FGeometry& Design, FSlateWindowElementList& Elements, const int32 Layer) const
{
	if (!bOpen)
	{
		return Layer;
	}
	const double Now = FPlatformTime::Seconds();
	const float T = static_cast<float>(Now - OpenedAt);
	const AChaosImpactPlayerController* Owner = Controller.Get();
	const float Shimmer = 0.5f + 0.5f * FMath::Sin(static_cast<float>(Now) * 3.2f);

	// ---- Heading ------------------------------------------------------------------------------
	{
		const float In = EaseOut(T / 0.35f);
		const float HeadX = 56.0f - (1.0f - In) * 70.0f;
		const FGeometry SkewHead = MakeSkewed(Design, HeadX, 20.0f, 850.0f, 102.0f, -0.22f);
		const FPainter HBack{SkewHead, Elements, Layer + 1, In};
		RoundBox(HBack, 0.0f, 8.0f, 640.0f, 82.0f, 18.0f, FLinearColor(0.012f, 0.02f, 0.048f, 0.92f));
		HBack.Box(12.0f, 16.0f, 10.0f, 66.0f, Ice);
		HBack.Box(28.0f, 16.0f, 4.0f, 66.0f, Fire);
		HBack.Box(12.0f, 84.0f, 420.0f * In, 6.0f, Ice);
		HBack.Box(440.0f * In, 84.0f, 150.0f * In, 6.0f, Fire);
		for (int32 Chev = 0; Chev < 4; ++Chev)
		{
			const float Pulse = 0.25f + 0.55f * FMath::Max(0.0f, FMath::Sin(static_cast<float>(Now) * 5.0f - Chev * 0.7f));
			HBack.Box(535.0f + Chev * 20.0f, 26.0f, 10.0f, 46.0f, WithAlpha(Ice, Pulse));
		}

		const FPainter Title{Design, Elements, Layer + 2, In};
		Title.Text(TEXT("CHARACTER SELECT"), HeadX + 42.0f, 22.0f, 44.0f, Paper, ETextAlign::Left,
			TEXT("BlackItalic"), 3.0f, Ink);
		Title.Text(TEXT("ファイターセレクト  //  CHOOSE YOUR FIGHTER"), HeadX + 46.0f, 75.0f, 15.0f,
			FMath::Lerp(Ice, Paper, 0.55f), ETextAlign::Left, TEXT("Bold"), 1.0f, Ink);

		// Active player count status pill on the right side of the header (not upright: no room, and one player).
		if (!UChaosImpactMenuWidget::IsUprightCanvas())
		{
		const FGeometry StatusSkew = MakeSkewed(Design, 1250.0f + (1.0f - In) * 50.0f, 36.0f, 294.0f, 54.0f, -0.2f);
		const FPainter Status{StatusSkew, Elements, Layer + 1, In};
		RoundBox(Status, 0.0f, 0.0f, 294.0f, 54.0f, 16.0f, FLinearColor(0.015f, 0.025f, 0.055f, 0.9f));
		RoundFrame(Status, 0.0f, 0.0f, 294.0f, 54.0f, 16.0f, WithAlpha(Ice, 0.45f), 2.5f);
		int32 ReadyCount = 0;
		for (const FSlot& S : Slots) { if (S.Step == EStep::Done) { ++ReadyCount; } }
		const FPainter StatusText{Design, Elements, Layer + 2, In};
		StatusText.Text(FString::Printf(TEXT("%dP BATTLE  •  %d/%d READY"), Slots.Num(), ReadyCount, Slots.Num()),
			1397.0f + (1.0f - In) * 50.0f, 49.0f, 18.0f, ReadyCount == Slots.Num() ? Gold : Paper,
			ETextAlign::Center, TEXT("Black"), 2.0f, Ink);
		}
	}

	// ---- Icon grid ----------------------------------------------------------------------------
	{
		const float In = EaseOut((T - 0.05f) / 0.3f);
		const FPainter Panel{Design, Elements, Layer + 1, In};
		const float PanelW = CsL().PanelWidth;
		const float PanelX = CsL().PanelLeft;
		const float PanelH = CsL().SelectPanelBottom - CsL().SelectPanelTop;
		RoundBox(Panel, PanelX, CsL().SelectPanelTop, PanelW, PanelH, 30.0f, FLinearColor(0.012f, 0.02f, 0.048f, 0.92f));
		RoundBox(Panel, PanelX + 8.0f, CsL().SelectPanelTop + 8.0f, PanelW - 16.0f, 36.0f, 18.0f, FLinearColor(0.04f, 0.09f, 0.22f, 0.45f));
		RoundFrame(Panel, PanelX, CsL().SelectPanelTop, PanelW, PanelH, 30.0f, FLinearColor(0.14f, 0.32f, 0.68f, 0.55f), 3.0f);
		// Corner tech accents on the roster container
		Panel.Box(PanelX + 30.0f, CsL().SelectPanelTop + 2.0f, 140.0f, 4.0f, WithAlpha(Ice, 0.85f));
		Panel.Box(PanelX + PanelW - 226.0f, CsL().SelectPanelBottom - 6.0f, 140.0f, 4.0f, WithAlpha(Fire, 0.85f));
		Panel.Text(FString::Printf(TEXT("ROSTER // %d FIGHTERS"), ChaosImpactRoster::Num()), PanelX + 30.0f, CsL().SelectPanelTop + 12.0f, 14.0f,
			WithAlpha(Ice, 0.8f), ETextAlign::Left, TEXT("BlackItalic"));
	}
	const bool bPhoneGrid = IsPhoneGrid();
	const float TW = static_cast<float>(TileSize().X);
	const float TH = static_cast<float>(TileSize().Y);
	// (スマホ版: a card's name plate taller, its words bigger.)
	const float PlateH = bPhoneGrid ? 42.0f : 28.0f;
	if (bPhoneGrid)
	{
		// The cards only inside their view (they scroll under its edges); a bar at its right says where the list is.
		const FPhoneGrid G = PhoneGrid();
		Elements.PushClip(FSlateClippingZone(Design.ToPaintGeometry(FVector2f(G.View.GetSize()), FSlateLayoutTransform(FVector2f(G.View.Min)))));
		const float Max = PhoneGridMaxScroll();
		if (Max > 0.0f)
		{
			const float ViewH = static_cast<float>(G.View.GetSize().Y);
			const float Thumb = ViewH * ViewH / (ViewH + Max);
			const float BarX = static_cast<float>(G.View.Max.X) - 10.0f;
			const FPainter ScrollBar{Design, Elements, Layer + 1, 1.0f};
			RoundBox(ScrollBar, BarX, static_cast<float>(G.View.Min.Y) + 6.0f, 6.0f, ViewH - 12.0f, 3.0f, FLinearColor(1.0f, 1.0f, 1.0f, 0.08f));
			RoundBox(ScrollBar, BarX, static_cast<float>(G.View.Min.Y) + 6.0f + (ViewH - 12.0f - Thumb) * GridScroll / Max, 6.0f, Thumb, 3.0f, WithAlpha(Ice, 0.8f));
		}
	}
	for (int32 Tile = 0; Tile < GetShownTileCount(); ++Tile)
	{
		if (!IsTileInView(Tile))
		{
			continue;
		}
		const float In = EaseOut((T - 0.1f - Tile * 0.025f) / 0.28f);
		const FVector2D Origin = TileOrigin(Tile);
		const bool bUnlocked = IsTileUnlocked(Tile);
		TArray<int32, TInlineAllocator<4>> Here;
		bool bAnyLockedInHere = false;
		FLinearColor ActiveAccent = Ice;
		for (int32 Player = 0; Player < Slots.Num(); ++Player)
		{
			if (Slots[Player].Cursor == Tile)
			{
				Here.Add(Player);
				if (Slots[Player].Step != EStep::Character)
				{
					bAnyLockedInHere = true;
				}
			}
		}
		if (!Here.IsEmpty())
		{
			ActiveAccent = SlotAccent(Here[0]);
		}
		const float Pop = Here.IsEmpty() ? 1.0f : 1.055f;
		const FGeometry IconSpace = MakeSkewed(Design, Origin.X, Origin.Y + (1.0f - In) * 40.0f, TW, TH, 0.0f, (bPhoneGrid ? 1.0f : Pop) * In);
		const int32 IconLayer = Layer + 2 + (Here.IsEmpty() ? 0 : 3);
		const FPainter I{IconSpace, Elements, IconLayer, In};
		const FPainter IFace{IconSpace, Elements, IconLayer + 1, In};
		const FPainter ILabel{IconSpace, Elements, IconLayer + 2, In};
		if (Tile == GetRandomTileIndex())
		{
			// おまかせタイルの描画
			RoundBox(I, 0.0f, 0.0f, TW, TH, 22.0f, Here.IsEmpty()
				? FLinearColor(0.08f, 0.05f, 0.22f, 1.0f)
				: FMath::Lerp(FLinearColor(0.14f, 0.08f, 0.36f, 1.0f), ActiveAccent, 0.35f));
			RoundFrame(I, 1.5f, 1.5f, TW - 3.0f, TH - 3.0f, 21.0f,
				Here.IsEmpty() ? WithAlpha(Gold, 0.55f) : WithAlpha(Paper, 0.85f), 2.5f);
			I.Text(TEXT("?"), TW * 0.5f, TH * 0.12f, bPhoneGrid ? 72.0f : 56.0f,
				Here.IsEmpty() ? Gold : Paper, ETextAlign::Center, TEXT("BlackItalic"), 2.0f, Ink);

			const float PlateY = TH - PlateH - 6.0f;
			RoundBox(ILabel, 6.0f, PlateY, TW - 12.0f, PlateH, 10.0f, FLinearColor(0.005f, 0.01f, 0.025f, 0.92f));
			ILabel.Box(14.0f, PlateY + 1.0f, TW - 28.0f, 2.5f, Here.IsEmpty() ? WithAlpha(Gold, 0.75f) : ActiveAccent);
			const float FontSize = bPhoneGrid ? 22.0f : 15.0f;
			ILabel.Text(TEXT("おまかせ"), TW * 0.5f, bPhoneGrid ? PlateY + PlateH * 0.5f - FontSize * 0.72f : PlateY + 2.5f,
				FontSize, Here.IsEmpty() ? Gold : Paper, ETextAlign::Center, TEXT("Black"), 1.5f, Ink);
		}
		else if (bUnlocked)
		{
			const auto ModelKind = ChaosImpactRoster::Get(Tile).Kind;
			const FLinearColor TopCard = Here.IsEmpty()
				? FLinearColor(0.06f, 0.16f, 0.42f, 1.0f)
				: FMath::Lerp(FLinearColor(0.09f, 0.24f, 0.58f, 1.0f), ActiveAccent, bAnyLockedInHere ? 0.45f : 0.22f);
			const FLinearColor BotCard = Here.IsEmpty()
				? FLinearColor(0.02f, 0.065f, 0.2f, 1.0f)
				: FMath::Lerp(FLinearColor(0.03f, 0.1f, 0.28f, 1.0f), ActiveAccent, 0.15f);
			RoundBox(I, 0.0f, 0.0f, TW, TH, 22.0f, TopCard);
			RoundBox(I, 0.0f, TH * 0.45f, TW, TH * 0.55f, 22.0f, BotCard);
			// Subtle inner highlight studio rim
			RoundBox(I, 6.0f, 6.0f, TW - 12.0f, TH * 0.38f, 16.0f, FLinearColor(0.25f, 0.55f, 1.0f, Here.IsEmpty() ? 0.12f : 0.24f));
			RoundFrame(I, 1.5f, 1.5f, TW - 3.0f, TH - 3.0f, 21.0f,
				Here.IsEmpty() ? FLinearColor(0.2f, 0.45f, 0.88f, 0.42f) : WithAlpha(Paper, 0.75f), 2.0f);
			// Fighter number tag in top-left corner
			I.Text(FString::Printf(TEXT("%02d"), Tile + 1), 13.0f, 8.0f, bPhoneGrid ? 18.0f : 13.0f,
				WithAlpha(Paper, Here.IsEmpty() ? 0.38f : 0.75f), ETextAlign::Left, TEXT("BlackItalic"));

			if (PortraitBrushes.IsValidIndex(Tile) && PortraitBrushes[Tile].GetResourceObject())
			{
				FSlateBrush& Face = PortraitBrushes[Tile];
				// Nicola's face is below its waist: the normal upper-body crop would show only its raised feet.
				const bool bWholeBody = ModelKind == EChaosImpactModelKind::Authored || ModelKind == EChaosImpactModelKind::Handstand;
				const bool bMugCarp = Tile == ChaosImpactRoster::CapIndex;
				FBox2f Region = bWholeBody
					? FBox2f(FVector2f(0.03f, 0.2f), FVector2f(0.97f, 0.8f))
					: bMugCarp
						? FBox2f(FVector2f(0.14f, 0.06f), FVector2f(0.86f, 0.62f))
						: FBox2f(FVector2f(0.2f, 0.04f), FVector2f(0.8f, 0.5f));
				const float FaceW = TW - 20.0f;
				const float FaceH = TH - PlateH - 10.0f;
				if (bPhoneGrid)
				{
					// A tall card: as much more of the picture downwards as keeps its shape (inside the picture).
					const float Tall = (Region.Max.X - Region.Min.X) * (static_cast<float>(AChaosImpactCharacterPreview::PictureWidth)
						/ AChaosImpactCharacterPreview::PictureHeight) * FaceH / FMath::Max(FaceW, 1.0f);
					Region.Max.Y = FMath::Min(1.0f, Region.Min.Y + Tall);
					Region.Min.Y = FMath::Max(0.0f, Region.Max.Y - Tall);
				}
				Face.SetUVRegion(Region);
				PaintPicture(IFace, Face, 10.0f, 4.0f, FaceW, FaceH);
			}
			// (2026-11-25) 熟練度: the stars at the top of a character played on this PC.
			if (const FChaosImpactCharacterRecord* Played = ChaosImpactRoster::IsMyChara(Tile) ? nullptr : ChaosImpactRecords::Get().FindCharacter(Tile);
				Played && Played->Xp > 0)
			{
				const float Star = FMath::Clamp(TW * 0.075f, 7.0f, 15.0f);
				RoundBox(ILabel, 8.0f, 6.0f, Star * 5.0f + 8.0f, Star + 6.0f, (Star + 6.0f) * 0.5f, FLinearColor(0.0f, 0.0f, 0.03f, 0.55f));
				ChaosImpactCollectionPaint::PaintMasteryStars(ChaosImpactPaint::HudAbove(ILabel, 1), FVector2D(12.0f + Star * 0.5f, 9.0f + Star * 0.5f), Star,
					ChaosImpactRecords::GetLevel(Played->Xp), Shimmer * 3.0f);
			}
			if (*ChaosImpactRoster::Get(Tile).Name)
			{
				const float PlateY = TH - PlateH - 6.0f;
				RoundBox(ILabel, 6.0f, PlateY, TW - 12.0f, PlateH, 10.0f, FLinearColor(0.005f, 0.01f, 0.025f, 0.92f));
				ILabel.Box(14.0f, PlateY + 1.0f, TW - 28.0f, 2.5f, Here.IsEmpty() ? WithAlpha(Ice, 0.65f) : ActiveAccent);
				const int32 NameLen = FCString::Strlen(ChaosImpactRoster::Get(Tile).Name);
				// (A long name is made to fit its plate: never over the next tile. スマホ版: one big size, fitted, in the middle.)
				const float Wanted = bPhoneGrid ? 24.0f : NameLen >= 9 ? 11.5f : (ModelKind == EChaosImpactModelKind::Handstand || NameLen >= 6 ? 13.5f : 16.0f);
				const float FontSize = FMath::Min(Wanted, HudFit(ChaosImpactRoster::Get(Tile).Name, Wanted, TW - 26.0f, TEXT("Black")));
				ILabel.Text(ChaosImpactRoster::Get(Tile).Name, TW * 0.5f, bPhoneGrid ? PlateY + PlateH * 0.5f - FontSize * 0.72f
					: PlateY + (NameLen >= 9 ? 5.0f : NameLen >= 6 ? 3.5f : 1.5f) + (Wanted - FontSize) * 0.6f,
					FontSize, Here.IsEmpty() ? Paper : FMath::Lerp(Paper, ActiveAccent, 0.2f),
					ETextAlign::Center, TEXT("Black"), 1.5f, Ink);
			}
		}
		else if (Tile == ChaosImpactRoster::PresidentIndex && PortraitBrushes.IsValidIndex(Tile) && PortraitBrushes[Tile].GetResourceObject())
		{
			// Not yet his: his shape in black, ？？？ for a name (solo mode cleared opens him).
			RoundBox(I, 0.0f, 0.0f, TW, TH, 22.0f, Here.IsEmpty() ? FLinearColor(0.05f, 0.06f, 0.1f, 1.0f) : FLinearColor(0.09f, 0.1f, 0.16f, 1.0f));
			RoundFrame(I, 2.0f, 2.0f, TW - 4.0f, TH - 4.0f, 20.0f, FLinearColor(0.2f, 0.24f, 0.36f, 0.6f), 2.0f);
			FSlateBrush& Face = PortraitBrushes[Tile];
			Face.SetUVRegion(FBox2f(FVector2f(0.2f, 0.04f), FVector2f(0.8f, 0.5f)));
			PaintPicture(IFace, Face, 10.0f, 4.0f, TW - 20.0f, TH - PlateH - 10.0f, FLinearColor(0.0f, 0.0f, 0.0f, 1.0f));
			const float PlateY = TH - PlateH - 6.0f;
			RoundBox(ILabel, 6.0f, PlateY, TW - 12.0f, PlateH, 10.0f, FLinearColor(0.005f, 0.01f, 0.025f, 0.92f));
			ILabel.Text(TEXT("？？？"), TW * 0.5f, bPhoneGrid ? PlateY + PlateH * 0.5f - 17.0f : PlateY + 1.5f, bPhoneGrid ? 24.0f : 16.0f, Muted,
				ETextAlign::Center, TEXT("Black"), 1.5f, Ink);
		}
		else
		{
			RoundBox(I, 0.0f, 0.0f, TW, TH, 20.0f, FLinearColor(0.025f, 0.032f, 0.058f, 0.95f));
			RoundFrame(I, 2.0f, 2.0f, TW - 4.0f, TH - 4.0f, 18.0f, FLinearColor(0.12f, 0.16f, 0.26f, 0.5f), 2.0f);
			I.Ring(FVector2D(TW * 0.5f, TH * 0.44f), 32.0f, WithAlpha(Muted, 0.18f), 2.0f);
			I.Text(TEXT("?"), TW * 0.5f, 24.0f, 56.0f, WithAlpha(Muted, 0.35f + 0.1f * Shimmer), ETextAlign::Center, TEXT("BlackItalic"));
			I.Text(TEXT("LOCKED"), TW * 0.5f, TH - 28.0f, 12.0f, WithAlpha(Muted, 0.3f), ETextAlign::Center, TEXT("BlackItalic"));
		}

		// Cursors: a thick rounded frame per player, the later ones outside the earlier, and a name tag.
		const FPainter F{IconSpace, Elements, IconLayer + 3, In};
		const FPainter Tags{IconSpace, Elements, IconLayer + 4, In};
		const FPainter TagText{IconSpace, Elements, IconLayer + 5, In};
		// Lower-row tags sit inside the icon rather than covering the previous row's character names.
		const float TagY = Tile >= GridColumns ? 8.0f : -(6.0f + (Here.Num() - 1) * 9.0f) - 38.0f;
		for (int32 Order = 0; Order < Here.Num(); ++Order)
		{
			const int32 Player = Here[Order];
			const float Moved = static_cast<float>(Now - Slots[Player].MovedAt);
			const float Grow = Moved < 0.15f ? 8.0f * (1.0f - Moved / 0.15f) : 0.0f;
			const float Out = 5.0f + Order * 9.0f + Grow;
			const FLinearColor PCol = SlotAccent(Player);
			RoundFrame(F, -Out - 2.0f, -Out - 2.0f, TW + (Out + 2.0f) * 2.0f, TH + (Out + 2.0f) * 2.0f,
				28.0f + Out, WithAlpha(PCol, 0.32f), 9.0f);
			RoundFrame(F, -Out, -Out, TW + Out * 2.0f, TH + Out * 2.0f, 26.0f + Out, PCol, 5.5f);
		}
		// (スマホ版, one player: the frame says it; no 1P tag over the card.)
		for (int32 Order = 0; Order < Here.Num() && !bPhoneGrid; ++Order)
		{
			const int32 Player = Here[Order];
			const FSlot& Slot = Slots[Player];
			const bool bChosen = Slot.Step != EStep::Character;
			const float Bob = bChosen ? 0.0f : 3.0f * FMath::Sin(static_cast<float>(Now) * 6.0f + Player);
			const float TagX = -8.0f + Order * 60.0f;
			// A chosen player's tag turns white with their colour on it.
			RoundBox(Tags, TagX - 2.0f, TagY + Bob - 2.0f, 58.0f, 36.0f, 14.0f, WithAlpha(Ink, 0.85f));
			RoundBox(Tags, TagX, TagY + Bob, 54.0f, 32.0f, 12.0f, bChosen ? Paper : SlotAccent(Player));
			TagText.Text(FString::Printf(TEXT("%dP"), Player + 1), TagX + 27.0f, TagY - 1.0f + Bob, 20.0f,
				bChosen ? SlotAccent(Player) : Ink, ETextAlign::Center, TEXT("BlackItalic"));
		}
	}
	if (bPhoneGrid)
	{
		Elements.PopClip();
	}

	// ---- Player windows -----------------------------------------------------------------------
	for (int32 Player = 0; Player < Slots.Num(); ++Player)
	{
		PaintWindow(Player, Design, Elements, Layer + 10, Now);
	}
	if (NamePickerOwner != INDEX_NONE || NameEntry.IsOpen())
	{
		PaintNamePicker(Design, Elements, Layer + 22, Now);
		return NameEntry.Paint(Design, Elements, Layer + 26);
	}

	// ---- Guide bar / start --------------------------------------------------------------------
	const float BarIn = EaseOut((T - 0.25f) / 0.3f);
	// The bar is shared: it names the keys of whatever was pressed last (alone: with the nickname's controller kind; a device
	// no one here holds: 1P's).
	EChaosImpactDevice GuideDevice = Owner && Owner->FollowsLastDevice() ? ChaosImpactHints::GetDevice(Owner)
		: ChaosImpactHints::GetLastDevice();
	if (Owner && !Owner->FollowsLastDevice() && Slots.Num() > 0
		&& !Slots.ContainsByPredicate([bPad = ChaosImpactHints::IsPad(GuideDevice)](const FSlot& S) { return S.bKeyboard != bPad; }))
	{
		GuideDevice = ChaosImpactHints::GetDevice(LocalPlayerController(Owner, 0));
	}
	if (AreAllReady() || bStarting)
	{
		const float Since = static_cast<float>(Now - AllReadyAt);
		const float In = EaseOut(Since / 0.25f);
		// スマホ版: もどる stays at the left (a tap there takes the choice back); the start bar beside it.
		const bool bReadyBack = UChaosImpactMenuWidget::IsPhoneBuild() && !ChaosImpactHints::IsPad(GuideDevice) && !bStarting;
		const float BackRoom = bReadyBack ? static_cast<float>(PhoneBackRect().Max.X - CsL().BarLeft) + 18.0f : 0.0f;
		if (bReadyBack)
		{
			const FPainter BKeys{Design, Elements, Layer + 17, In};
			const FPainter KeyText{Design, Elements, Layer + 18, In};
			const FBox2D BackBox = PhoneBackRect();
			const float BX = static_cast<float>(BackBox.Min.X);
			const float BY = static_cast<float>(BackBox.Min.Y);
			const float BW = static_cast<float>(BackBox.GetSize().X);
			const float BH = static_cast<float>(BackBox.GetSize().Y);
			RoundBox(BKeys, BX, BY, BW, BH, 14.0f, FLinearColor(0.1f, 0.24f, 0.55f, 0.95f));
			KeyText.Line(FVector2D(BX + 40.0f, BY + BH * 0.5f - 13.0f), FVector2D(BX + 27.0f, BY + BH * 0.5f), Paper, 5.0f);
			KeyText.Line(FVector2D(BX + 27.0f, BY + BH * 0.5f), FVector2D(BX + 40.0f, BY + BH * 0.5f + 13.0f), Paper, 5.0f);
			KeyText.Text(TEXT("もどる"), BX + 54.0f, BY + BH * 0.5f - 20.0f, HudFit(TEXT("もどる"), 28.0f, BW - 64.0f), Paper, ETextAlign::Left, TEXT("Black"));
		}
		const float BarW = CsL().BarWidth - BackRoom;
		const FGeometry Bar = MakeSkewed(Design, CsL().BarLeft + BackRoom, CsL().BarTop + (CsL().BarHeight - 64.0f) * 0.5f + (1.0f - In) * 60.0f, BarW, 78.0f, -0.14f, 0.92f + 0.08f * In);
		const FPainter B{Bar, Elements, Layer + 16, In};
		RoundBox(B, -4.0f, -4.0f, BarW + 8.0f, 86.0f, 32.0f, WithAlpha(Fire, 0.55f));
		RoundBox(B, 0.0f, 0.0f, BarW, 78.0f, 28.0f, Gold);
		RoundBox(B, 10.0f, 6.0f, BarW - 20.0f, 30.0f, 18.0f, WithAlpha(Paper, 0.28f));
		const float Pulse = 0.7f + 0.3f * FMath::Sin(static_cast<float>(Now) * 6.0f);
		for (int32 Stripe = 0; Stripe < 6; ++Stripe)
		{
			B.Box(BarW * 0.23f + Stripe * 32.0f, 14.0f, 14.0f, 50.0f, WithAlpha(Ink, 0.12f + 0.08f * Pulse));
		}
		if (bStarting)
		{
			const float Go = static_cast<float>(Now - (StartAt - StartDelay));
			RoundBox(B, 0.0f, 0.0f, BarW, 78.0f, 28.0f, WithAlpha(Paper, 0.75f * FMath::Clamp(1.0f - Go / 0.25f, 0.0f, 1.0f)));
			B.Text(TEXT("GO!"), BarW * 0.5f, -6.0f, 62.0f * (1.0f + 0.3f * FMath::Exp(-10.0f * Go)), Ink, ETextAlign::Center,
				TEXT("BlackItalic"));
		}
		else
		{
			// (By touch: the bar itself is tapped. Upright: the call and the start under each other's room.)
			const bool bTouchStart = UChaosImpactMenuWidget::IsPhoneBuild() && !ChaosImpactHints::IsPad(GuideDevice);
			const FString Start = bTouchStart ? FString(TEXT("タップでスタート!")) : ChaosImpactHints::Text(GuideDevice, TEXT("{pad:{Confirm}ボタン}{kb:Enter }でスタート!"));
			const float StartW = FMath::Min(424.0f, BarW * 0.46f);
			const float CallW = BarW - StartW - 70.0f;
			B.Text(TEXT("READY TO BATTLE!"), 44.0f, -1.0f, HudFit(TEXT("READY TO BATTLE!"), 52.0f, CallW, TEXT("BlackItalic")), Ink, ETextAlign::Left, TEXT("BlackItalic"));
			RoundBox(B, BarW - StartW - 24.0f, 14.0f, StartW, 50.0f, 18.0f, WithAlpha(Ink, 0.88f));
			B.Text(Start, BarW - 24.0f - StartW * 0.5f, 18.0f, HudFit(Start, 30.0f, StartW - 20.0f), FMath::Lerp(Gold, Paper, Pulse * 0.5f), ETextAlign::Center, TEXT("Black"));
		}
	}
	else
	{
		const FPainter B{Design, Elements, Layer + 16, BarIn};
		const FPainter BKeys{Design, Elements, Layer + 17, BarIn};
		const FPainter KeyText{Design, Elements, Layer + 18, BarIn};
		const float BarX = CsL().BarLeft;
		const float BarW = CsL().BarWidth;
		RoundBox(B, BarX, CsL().BarTop, BarW, CsL().BarHeight, 26.0f, FLinearColor(0.012f, 0.02f, 0.048f, 0.92f));
		RoundFrame(B, BarX, CsL().BarTop, BarW, CsL().BarHeight, 26.0f, FLinearColor(0.14f, 0.3f, 0.62f, 0.45f), 2.0f);
		if (UChaosImpactMenuWidget::IsPhoneBuild() && !ChaosImpactHints::IsPad(GuideDevice))
		{
			// スマホ版: もどる at the bar's left (a leaning chip with its arrow), then what to tap.
			const FBox2D BackBox = PhoneBackRect();
			const float BX = static_cast<float>(BackBox.Min.X);
			const float BY = static_cast<float>(BackBox.Min.Y);
			const float BW = static_cast<float>(BackBox.GetSize().X);
			const float BH = static_cast<float>(BackBox.GetSize().Y);
			RoundBox(BKeys, BX, BY, BW, BH, 14.0f, FLinearColor(0.1f, 0.24f, 0.55f, 0.95f));
			KeyText.Line(FVector2D(BX + 40.0f, BY + BH * 0.5f - 13.0f), FVector2D(BX + 27.0f, BY + BH * 0.5f), Paper, 5.0f);
			KeyText.Line(FVector2D(BX + 27.0f, BY + BH * 0.5f), FVector2D(BX + 40.0f, BY + BH * 0.5f + 13.0f), Paper, 5.0f);
			KeyText.Text(TEXT("もどる"), BX + 54.0f, BY + BH * 0.5f - 20.0f, HudFit(TEXT("もどる"), 28.0f, BW - 64.0f), Paper, ETextAlign::Left, TEXT("Black"));
			const bool bColour = Slots.IsValidIndex(0) && Slots[0].Step == EStep::Colour;
			const FString Tip = bColour ? FString(TEXT("色をタップ → けってい")) : FString(TEXT("キャラをタップしてえらぶ　・　名前をタップでニックネーム"));
			const float TipX = BX + BW + 24.0f;
			// (Upright the bar is narrow: the tip on two lines, at a size both fit.)
			const float TipRoom = BarX + BarW - TipX - 20.0f;
			const float MidY = CsL().BarTop + CsL().BarHeight * 0.5f;
			if (UChaosImpactMenuWidget::IsUprightCanvas() && !bColour)
			{
				const FString First = TEXT("キャラをタップしてえらぶ");
				const FString Second = TEXT("名前をタップでニックネーム");
				const float Size = FMath::Min(HudFit(First, 24.0f, TipRoom), HudFit(Second, 24.0f, TipRoom));
				BKeys.Text(First, TipX, MidY - Size * 1.45f, Size, Paper, ETextAlign::Left, TEXT("Black"));
				BKeys.Text(Second, TipX, MidY + Size * 0.05f, Size, WithAlpha(Paper, 0.8f), ETextAlign::Left, TEXT("Black"));
			}
			else
			{
				const float Size = HudFit(Tip, 26.0f, TipRoom);
				BKeys.Text(Tip, TipX, MidY - Size * 0.72f, Size, Paper, ETextAlign::Left, TEXT("Black"));
			}
			return Layer + 20;
		}
		struct FGuide { FString Key; FString Label; };
		TArray<FGuide> Guides = {{TEXT("{DPad|矢印 / WASD}"), TEXT("いどう")}, {TEXT("{Confirm}"), TEXT("けってい")},
			{TEXT("{Back}"), TEXT("もどる")}, {TEXT("{Y|N}"), TEXT("ニックネーム")}};
		if (Slots.ContainsByPredicate([](const FSlot& S) { return S.Step == EStep::Colour; }))
		{
			Guides.Add({TEXT("← → / {LB|Q} {RB|E}"), TEXT("カスタムカラー")});
		}
		// The mouse only for the keyboard.
		if (GetMousePlayer() != INDEX_NONE && !ChaosImpactHints::IsPad(GuideDevice))
		{
			Guides.Add({TEXT("マウス"), TEXT("クリックでえらぶ・右クリックでもどる")});
		}
		for (FGuide& Guide : Guides)
		{
			Guide.Key = ChaosImpactHints::Text(GuideDevice, Guide.Key);
		}
		// Everything at one size that fits the bar.
		constexpr float Gap = 40.0f;
		float Total = -Gap;
		for (const FGuide& Guide : Guides)
		{
			Total += Gap + HudMeasure(Guide.Key, 19.0f, TEXT("Black")) + 22.0f + 10.0f + HudMeasure(Guide.Label, 21.0f, TEXT("Black"));
		}
		const float Fit = FMath::Min(1.0f, (BarW - 60.0f) / FMath::Max(Total, 1.0f));
		float X = BarX + 30.0f;
		for (const FGuide& Guide : Guides)
		{
			const float KeyWidth = HudMeasure(Guide.Key, 19.0f * Fit, TEXT("Black")) + 22.0f * Fit;
			RoundBox(BKeys, X, CsL().BarTop + 13.0f, KeyWidth, 38.0f, 11.0f, FLinearColor(0.1f, 0.24f, 0.55f, 0.95f));
			RoundBox(BKeys, X + 2.0f, CsL().BarTop + 15.0f, KeyWidth - 4.0f, 34.0f, 9.0f, Paper);
			KeyText.Text(Guide.Key, X + KeyWidth * 0.5f, CsL().BarTop + 32.0f - 19.0f * Fit * 0.66f, 19.0f * Fit, Ink, ETextAlign::Center, TEXT("Black"));
			BKeys.Text(Guide.Label, X + KeyWidth + 10.0f * Fit, CsL().BarTop + 32.0f - 21.0f * Fit * 0.66f, 21.0f * Fit, Paper, ETextAlign::Left, TEXT("Black"));
			X += KeyWidth + 10.0f * Fit + HudMeasure(Guide.Label, 21.0f * Fit, TEXT("Black")) + Gap * Fit;
		}
	}
	return Layer + 20;
}

void UChaosImpactCharacterSelect::PaintWindow(const int32 Player, const FGeometry& Design, FSlateWindowElementList& Elements,
	const int32 Layer, const double Now) const
{
	const FSlot& Slot = Slots[Player];
	const FBox2D Rect = WindowRect(Player);
	const float W = static_cast<float>(Rect.GetSize().X);
	const float H = static_cast<float>(Rect.GetSize().Y);
	const float Since = static_cast<float>(Now - OpenedAt) - 0.15f - Player * 0.06f;
	const float In = EaseOut(Since / 0.35f);
	const FLinearColor Accent = SlotAccent(Player);
	const FLinearColor Swatch = ChaosImpactRoster::GetColourSwatch(Slot.Colour);
	const bool bDone = Slot.Step == EStep::Done;
	const float StepAge = static_cast<float>(Now - Slot.StepAt);
	const FGeometry Space = MakeSkewed(Design, static_cast<float>(Rect.Min.X) + (1.0f - In) * 80.0f,
		static_cast<float>(Rect.Min.Y), W, H, 0.0f);
	const FPainter C{Space, Elements, Layer + 2, In};
	const FPainter Back{Space, Elements, Layer, In};
	const FPainter Photo{Space, Elements, Layer + 1, In};
	const bool bOnLockedTile = Slot.Step == EStep::Character && !IsTileUnlocked(Slot.Cursor);
	const bool bOnRandomTile = Slot.Step == EStep::Character && Slot.Cursor == GetRandomTileIndex();
	// Window: dark, rounded, lit in the player's colour once they are done.
	RoundBox(Back, 0.0f, 0.0f, W, H, 30.0f, FLinearColor(0.012f, 0.02f, 0.048f, 0.94f));
	RoundBox(Back, 0.0f, 0.0f, W, H, 30.0f, WithAlpha(Swatch, bDone ? 0.22f : 0.08f));
	RoundBox(Back, 8.0f, 8.0f, W - 16.0f, 52.0f, 20.0f, WithAlpha(Accent, 0.16f));
	RoundFrame(Back, 0.0f, 0.0f, W, H, 30.0f, WithAlpha(Accent, bDone ? 0.95f : 0.38f), bDone ? 5.5f : 2.5f);

	const bool bWide = W > H * 1.3f;
	RoundBox(C, 14.0f, 12.0f, 70.0f, 38.0f, 12.0f, Accent);
	C.Text(FString::Printf(TEXT("%dP"), Player + 1), 49.0f, 10.0f, 26.0f, Ink, ETextAlign::Center, TEXT("BlackItalic"));
	{
		const FBox2D Tag = NameTagRect(Player);
		const float TagW = static_cast<float>(Tag.GetSize().X);
		const bool bGuest = Slot.Profile <= 0;
		const FPainter TagText{Space, Elements, Layer + 3, In};
		RoundBox(C, 92.0f, 12.0f, TagW, 38.0f, 12.0f, bGuest ? FLinearColor(0.01f, 0.015f, 0.035f, 0.72f) : WithAlpha(Accent, 0.32f));
		RoundFrame(C, 92.0f, 12.0f, TagW, 38.0f, 12.0f, WithAlpha(Accent, bGuest ? 0.25f : 0.6f), 1.5f);
		TagText.Text(ChaosImpactSettings::GetProfile(Slot.Profile).Name, 104.0f, 16.0f, 20.0f, bGuest ? Muted : Paper,
			ETextAlign::Left, TEXT("Black"));
		// Which button opens the list: N on a keyboard, the top face button (Y / △ / X) on this player's controller.
		// (By touch: the tag itself is tapped; a pencil mark says so.)
		const bool bTouchTag = UChaosImpactMenuWidget::IsPhoneBuild()
			&& !ChaosImpactHints::IsPad(ChaosImpactHints::GetDevice(LocalPlayerController(Controller.Get(), Player)));
		RoundBox(TagText, 92.0f + TagW - 34.0f, 18.0f, 26.0f, 26.0f, 8.0f, WithAlpha(Paper, 0.9f));
		const FPainter HintText{Space, Elements, Layer + 4, In};
		if (bTouchTag)
		{
			HintText.Text(TEXT("▼"), 92.0f + TagW - 21.0f, 21.0f, 14.0f, Ink, ETextAlign::Center, TEXT("Black"));
		}
		else
		{
			const FString Hint = ChaosImpactHints::Text(LocalPlayerController(Controller.Get(), Player), TEXT("{Y|N}"));
			HintText.Text(Hint, 92.0f + TagW - 21.0f, 19.0f, 16.0f, Ink, ETextAlign::Center, TEXT("Black"));
		}
	}
	if ((bWide || W > 400.0f) && !UChaosImpactMenuWidget::IsPhoneBuild())
	{
		RoundBox(C, W - 148.0f, 15.0f, 132.0f, 32.0f, 10.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
		// (What this player is using now: alone, whatever was pressed last; several, their own.)
		const bool bPadNow = ChaosImpactHints::IsPad(ChaosImpactHints::GetDevice(LocalPlayerController(Controller.Get(), Player)));
		// (A phone as a controller: スマートフォン.)
		const TCHAR* DeviceName = UChaosImpactPhonePadSubsystem::IsPhonePlayer(Controller.Get(), Player) ? TEXT("スマートフォン")
			: bPadNow ? TEXT("コントローラー") : TEXT("キーボード");
		C.Text(DeviceName, W - 82.0f, 19.0f, HudFit(DeviceName, 15.0f, 124.0f, TEXT("Bold")), Muted, ETextAlign::Center, TEXT("Bold"));
	}

	// Picture: the character under the cursor idling in this player's colour. Wide windows put it on the left.
	const float AreaTop = 58.0f;
	const bool bTall = !bWide && W > 400.0f;
	// Tall windows keep the bottom for the name, character description, and the hint or colour row.
	// (A long bio in a small window takes some of the picture's height, so it stays readable.)
	const float LongBioLift = !bWide && !bTall && !bOnLockedTile && *ChaosImpactRoster::Get(Slot.Character).DescriptionLine3 ? 34.0f : 0.0f;
	const float AreaHeight = H - AreaTop - (bWide ? 14.0f : bTall ? 210.0f : 114.0f + LongBioLift);
	float PictureW = AreaHeight * 0.75f;
	float PictureH = AreaHeight;
	float VisibleTop = 0.0f;
	float VisibleHeight = 1.0f;
	if (bWide)
	{
		// Crop to the upper body so the character is not tiny in a short window.
		VisibleHeight = 0.72f;
		const auto ModelKind = ChaosImpactRoster::Get(Slot.Character).Kind;
		VisibleTop = ModelKind == EChaosImpactModelKind::Authored ? 0.14f : 0.02f;
		if (ModelKind == EChaosImpactModelKind::Handstand) { VisibleHeight = 0.94f; VisibleTop = 0.03f; }
		if (Slot.Character == ChaosImpactRoster::BirdIndex) { VisibleHeight = 0.94f; VisibleTop = 0.02f; }
		PictureW = AreaHeight * 0.75f / VisibleHeight;
	}
	else if (PictureW > W - 28.0f)
	{
		PictureW = W - 28.0f;
		PictureH = PictureW / 0.75f;
	}
	const float PictureX = bWide ? 18.0f : (W - PictureW) * 0.5f;
	const float PictureY = AreaTop;
	// Framed 3D viewport card behind the character render
	RoundBox(Back, PictureX - 4.0f, PictureY - 2.0f, PictureW + 8.0f, PictureH + 4.0f, 20.0f, FLinearColor(0.008f, 0.012f, 0.03f, 0.85f));
	RoundFrame(C, PictureX - 4.0f, PictureY - 2.0f, PictureW + 8.0f, PictureH + 4.0f, 20.0f, WithAlpha(Accent, 0.32f), 2.0f);
	if (bOnRandomTile)
	{
		// おまかせ選択中は3Dモデルの代わりに大きな「？」を表示
		C.Text(TEXT("?"), PictureX + PictureW * 0.5f, PictureY + PictureH * 0.25f, PictureH * 0.45f,
			Gold, ETextAlign::Center, TEXT("BlackItalic"), 4.0f, Ink);
	}
	else if (PictureBrushes.IsValidIndex(Player))
	{
		FSlateBrush& Picture = PictureBrushes[Player];
		Picture.SetUVRegion(FBox2f(FVector2f(0.0f, VisibleTop), FVector2f(1.0f, VisibleTop + VisibleHeight)));
		PaintPicture(Photo, Picture, PictureX, PictureY, PictureW, PictureH,
			bOnLockedTile ? FLinearColor(0.2f, 0.2f, 0.25f) : FLinearColor::White);
	}

	// Name, fighter number banner & character description lines.
	const FChaosImpactCharacterInfo& Info = ChaosImpactRoster::Get(Slot.Character);
	const bool bBigWindow = W > 400.0f;
	const float NameX = bWide ? PictureX + PictureW + 26.0f : W * 0.5f;
	const float NameY = bWide ? 68.0f : bBigWindow ? H - 202.0f : H - 110.0f - LongBioLift;
	const ETextAlign NameAlign = bWide ? ETextAlign::Left : ETextAlign::Center;
	// (A small window's カスタムカラー row takes the bio's place while it is open.)
	const bool bRowOverBio = Slot.Step != EStep::Character && !Info.bColourVariants && PresetCount(Slot.Character) > 0
		&& !bWide && !bBigWindow;
	const bool bHasDesc1 = !bOnLockedTile && !bRowOverBio && (bOnRandomTile || (Info.DescriptionLine1 && *Info.DescriptionLine1));
	const bool bHasDesc2 = !bOnLockedTile && !bRowOverBio && (bOnRandomTile || (Info.DescriptionLine2 && *Info.DescriptionLine2));
	// A bio of more than two lines takes the room down to whatever is below it, all its lines at one size that fits.
	TArray<FString> LongBio;
	if (!bOnLockedTile && !bOnRandomTile && !bRowOverBio && *Info.DescriptionLine3)
	{
		for (const TCHAR* Line : { Info.DescriptionLine1, Info.DescriptionLine2, Info.DescriptionLine3, Info.DescriptionLine4, Info.DescriptionLine5 })
		{
			if (*Line) { LongBio.Add(Line); }
		}
	}
	const bool bRoomy = bWide || bBigWindow;
	// (スマホ版: the name and the bio bigger, to read on a phone; everything still fitted to its room.)
	const float BigName = UChaosImpactMenuWidget::IsPhoneBuild() ? 1.25f : 1.0f;
	const float Big = UChaosImpactMenuWidget::IsPhoneBuild() ? 1.4f : 1.0f;
	const float BioTop = NameY + (bRoomy ? 48.0f * BigName : 30.0f);
	float BioStep = (bRoomy ? 21.0f : 16.0f) * Big;
	float BioSize = (bWide ? 14.5f : bBigWindow ? 15.5f : 11.5f) * Big;
	const bool bPill = Slot.Step != EStep::Character && PresetCount(Slot.Character) > 0;
	if (bPill && !bRoomy)
	{
		// No room for it all over the custom colour pill: the bio's first two lines, as any other character's.
		LongBio.Reset();
	}
	if (!LongBio.IsEmpty())
	{
		const float Floor = bPill ? H - (bRoomy ? 76.0f : 70.0f)
			: Slot.Step != EStep::Character ? H - 16.0f
			: bWide ? H - 56.0f : bBigWindow ? H - 54.0f : H - 42.0f;
		BioStep = FMath::Min(BioStep, (Floor - BioTop) / LongBio.Num());
		BioSize = FMath::Min(BioSize, BioStep * 0.76f);
		const float BioWidth = bWide ? W - NameX - 28.0f : bBigWindow ? W - 76.0f : W - 40.0f;
		for (const FString& Line : LongBio)
		{
			BioSize = FMath::Min(BioSize, ChaosImpactPaint::HudFit(Line, BioSize, BioWidth, TEXT("Bold")));
		}
	}
	if (bBigWindow || bWide)
	{
		const float BannerX = bWide ? NameX - 10.0f : 28.0f;
		const float BannerW = bWide ? W - BannerX - 18.0f : W - 56.0f;
		const float BannerH = !LongBio.IsEmpty() ? 48.0f * BigName + LongBio.Num() * BioStep + 6.0f
			: bHasDesc1 ? 48.0f * BigName + (bHasDesc2 ? 2.0f : 1.0f) * 21.0f * Big + 8.0f : 50.0f * BigName;
		RoundBox(Back, BannerX, NameY - 4.0f, BannerW, BannerH, 14.0f, FLinearColor(0.006f, 0.01f, 0.025f, 0.82f));
		C.Box(BannerX + 10.0f, NameY + 42.0f * BigName, BannerW - 20.0f, 2.5f, WithAlpha(Accent, 0.75f));
		C.Text(bOnLockedTile ? FString(TEXT("NO.??"))
			: bOnRandomTile ? FString(TEXT("RANDOM"))
			: FString::Printf(TEXT("FIGHTER NO.%02d"), Slot.Character + 1),
			bWide ? NameX : W * 0.5f, NameY - 19.0f * BigName, 12.5f * BigName, WithAlpha(Accent, 0.9f), NameAlign, TEXT("BlackItalic"));
	}
	else
	{
		RoundBox(Back, 10.0f, NameY - 2.0f, W - 20.0f, !LongBio.IsEmpty() ? 30.0f + LongBio.Num() * BioStep + 6.0f : bHasDesc1 ? 72.0f : 32.0f, 10.0f,
			FLinearColor(0.006f, 0.01f, 0.025f, 0.82f));
	}
	// (A long name, as 元ドッチ・ボール大統領, shrinks to stay inside its banner.)
	const FString ShownName = bOnLockedTile ? FString(TEXT("？？？"))
		: bOnRandomTile ? FString(TEXT("おまかせ"))
		: FString(Info.Name);
	const float NameRoom = bWide ? W - NameX - 34.0f : bBigWindow ? W - 76.0f : W - 40.0f;
	const float NameSize = ChaosImpactPaint::HudFit(ShownName, (bWide || bBigWindow ? 32.0f : 20.0f) * BigName, NameRoom, TEXT("Black"));
	C.Text(ShownName, NameX, NameY, NameSize, bOnLockedTile ? Muted : Paper, NameAlign, TEXT("Black"), 2.0f, Ink);
	for (int32 Line = 0; Line < LongBio.Num(); ++Line)
	{
		C.Text(LongBio[Line], NameX, BioTop + Line * BioStep, BioSize, FMath::Lerp(Paper, Muted, 0.2f), NameAlign, TEXT("Bold"), 1.0f, Ink);
	}
	if (bHasDesc1 && LongBio.IsEmpty())
	{
		const TCHAR* Desc1 = bOnRandomTile ? TEXT("全ファイターの中からランダムでえらびます") : Info.DescriptionLine1;
		const TCHAR* Desc2 = bOnRandomTile ? TEXT("どのキャラが出るかはおたのしみ！") : Info.DescriptionLine2;
		// (Both lines at one size that fits the banner.)
		const float DescRoom = bWide ? W - NameX - 28.0f : bBigWindow ? W - 76.0f : W - 40.0f;
		float DescFontSize = (bWide ? 14.5f : bBigWindow ? 15.5f : 11.5f) * Big;
		DescFontSize = FMath::Min(DescFontSize, ChaosImpactPaint::HudFit(Desc1, DescFontSize, DescRoom, TEXT("Bold")));
		if (bHasDesc2)
		{
			DescFontSize = FMath::Min(DescFontSize, ChaosImpactPaint::HudFit(Desc2, DescFontSize, DescRoom, TEXT("Bold")));
		}
		const float DescY1 = NameY + (bWide || bBigWindow ? 48.0f * BigName : 30.0f);
		const float DescY2 = DescY1 + (bWide || bBigWindow ? 21.0f : 16.0f) * Big;
		const FLinearColor DescCol = FMath::Lerp(Paper, Muted, 0.2f);
		C.Text(Desc1, NameX, DescY1, DescFontSize, DescCol, NameAlign, TEXT("Bold"), 1.0f, Ink);
		if (bHasDesc2)
		{
			C.Text(Desc2, NameX, DescY2, DescFontSize, DescCol, NameAlign, TEXT("Bold"), 1.0f, Ink);
		}
	}
	if (!bWide && Slot.Step == EStep::Character)
	{
		// Before a pick the bottom band says how to pick.
		const float HintY = H - (bBigWindow ? 46.0f : 34.0f);
		const bool bTouchPick = UChaosImpactMenuWidget::IsPhoneBuild()
			&& !ChaosImpactHints::IsPad(ChaosImpactHints::GetDevice(LocalPlayerController(Controller.Get(), Player)));
		if (bTouchPick)
		{
			// (By touch: a card is picked as it is tapped; nothing to press here.)
		}
		else if (!bOnLockedTile)
		{
			RoundBox(Back, W * 0.5f - 110.0f, HintY - 4.0f, 220.0f, 32.0f, 12.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
		}
		C.Text(bOnLockedTile || bTouchPick ? FString() : ChaosImpactHints::Text(LocalPlayerController(Controller.Get(), Player),
			TEXT("{Confirm} でけってい")), W * 0.5f, HintY, 17.0f,
			WithAlpha(Paper, 0.75f + 0.25f * FMath::Sin(static_cast<float>(Now) * 4.0f)), ETextAlign::Center, TEXT("Bold"));
	}
	else if (bWide && Slot.Step == EStep::Character && !bOnLockedTile && !UChaosImpactMenuWidget::IsPhoneBuild())
	{
		RoundBox(Back, NameX - 6.0f, H - 50.0f, 210.0f, 34.0f, 12.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
		C.Text(ChaosImpactHints::Text(LocalPlayerController(Controller.Get(), Player), TEXT("{Confirm} でけってい")),
			NameX + 99.0f, H - 46.0f, 17.0f,
			WithAlpha(Paper, 0.75f + 0.25f * FMath::Sin(static_cast<float>(Now) * 4.0f)), ETextAlign::Center, TEXT("Bold"));
	}

	// Colour row: opens when the character is chosen; the chosen colour is ringed, colours in use are crossed out.
	if (Slot.Step != EStep::Character && Info.bColourVariants)
	{
		const float Open = EaseOut(StepAge / 0.2f);
		const float Changed = static_cast<float>(Now - Slot.ChangedAt);
		const int32 Count = ChaosImpactRoster::ColourCount;
		const float Spacing = FMath::Min(62.0f, (W - 120.0f) / Count);
		const float RowWidth = Spacing * Count + 70.0f;
		const float RowX = bWide ? NameX - 8.0f : (W - RowWidth) * 0.5f;
		const float RowY = bWide ? H - 102.0f : bBigWindow ? H - 102.0f : H - 96.0f;
		const FPainter Row{Space, Elements, Layer + 3, In * (bDone ? 1.0f : Open)};
		// The colour's name sits inside the row, above the colours.
		RoundBox(Row, RowX, RowY, RowWidth, 94.0f, 22.0f, FLinearColor(0.005f, 0.01f, 0.025f, 0.85f));
		RoundFrame(Row, RowX, RowY, RowWidth, 94.0f, 22.0f, WithAlpha(Swatch, 0.55f), 2.0f);
		Row.Text(ChaosImpactRoster::ColourNames[Slot.Colour], RowX + RowWidth * 0.5f, RowY + 4.0f, 18.0f, Swatch,
			ETextAlign::Center, TEXT("Black"), 2.0f, Ink);
		if (!bDone)
		{
			const float Nudge = Changed < 0.15f ? 5.0f * (1.0f - Changed / 0.15f) : 0.0f;
			Row.Text(TEXT("<"), RowX + 16.0f - (Slot.LastDirection < 0 ? Nudge : 0.0f), RowY + 38.0f, 30.0f, Paper,
				ETextAlign::Center, TEXT("Black"));
			Row.Text(TEXT(">"), RowX + RowWidth - 16.0f + (Slot.LastDirection > 0 ? Nudge : 0.0f), RowY + 38.0f, 30.0f, Paper,
				ETextAlign::Center, TEXT("Black"));
		}
		for (int32 Colour = 0; Colour < Count; ++Colour)
		{
			const FVector2D Centre(RowX + 35.0f + Spacing * (Colour + 0.5f), RowY + 62.0f);
			const bool bChosen = Colour == Slot.Colour;
			const bool bTaken = !bChosen && IsColourTaken(Player, Slot.Character, Colour);
			const float Pop = bChosen && Changed < 0.22f ? 1.0f + 0.35f * (1.0f - Changed / 0.22f) : 1.0f;
			Row.Disc(Centre, (bChosen ? 19.0f : 14.0f) * Pop, WithAlpha(ChaosImpactRoster::GetColourSwatch(Colour), bTaken ? 0.25f : 1.0f));
			if (bChosen)
			{
				Row.Ring(Centre, 25.0f * Pop, Paper, 3.5f);
			}
			if (bTaken)
			{
				Row.Line(Centre + FVector2D(-9.0f, -9.0f), Centre + FVector2D(9.0f, 9.0f), WithAlpha(Paper, 0.7f), 3.0f);
			}
		}
	}

	// No colours to choose, but カスタムカラー made in カラーエディット: they are the row (いつもの色 first). Left and right
	// (LB / RB) or a click choose; the 決定 button at its end is for the mouse.
	if (Slot.Step != EStep::Character && !Info.bColourVariants && PresetCount(Slot.Character) > 0)
	{
		const FBox2D RowBox = RowRect(Player);
		const float RowX = static_cast<float>(RowBox.Min.X - Rect.Min.X);
		const float RowY = static_cast<float>(RowBox.Min.Y - Rect.Min.Y);
		const float RowW = static_cast<float>(RowBox.GetSize().X);
		const float Changed = static_cast<float>(Now - Slot.ChangedAt);
		const FPainter Row{Space, Elements, Layer + 3, In * (bDone ? 1.0f : EaseOut(StepAge / 0.2f))};
		const FPainter RowTop{Space, Elements, Layer + 4, In * (bDone ? 1.0f : EaseOut(StepAge / 0.2f))};
		// The choices' names and colour stripes: カラーエディット's presets, or (マイキャラ) the ones made in キャラクリエイト.
		const bool bMine = ChaosImpactRoster::IsMyChara(Slot.Character);
		TArray<FString> ChoiceNames;
		TArray<TArray<FLinearColor>> ChoiceStripes;
		if (bMine)
		{
			const FLinearColor AsMade[] = {FLinearColor(FColor(0xff, 0x9a, 0x00)), FLinearColor(FColor(0x8a, 0x8a, 0x8a)),
				FLinearColor(FColor(0xfc, 0xe2, 0xc4)), FLinearColor(FColor(0x10, 0x10, 0x10))};
			for (const int32 Made : ChaosImpactMyChara::GetMadeSlots())
			{
				const FChaosImpactMyCharaLook Look = ChaosImpactMyChara::GetSavedLook(Made);
				ChoiceNames.Add(Look.Name);
				TArray<FLinearColor>& Stripes = ChoiceStripes.AddDefaulted_GetRef();
				for (int32 Part = 0; Part < 4; ++Part)
				{
					const FLinearColor Colour = Look.BodyColors.IsValidIndex(Part) ? Look.BodyColors[Part] : FLinearColor::Transparent;
					Stripes.Add(Colour.A > 0.0f ? FLinearColor(Colour.R, Colour.G, Colour.B, 1.0f) : AsMade[Part]);
				}
			}
		}
		else if (const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get()))
		{
			const int32 StripeCount = FMath::Clamp(ChaosImpactCustomColour::GetPartCount(Slot.Character), 1, 4);
			for (const FChaosImpactColourPreset& Preset : Colours->GetPresets(Slot.Character))
			{
				ChoiceNames.Add(Preset.Name);
				TArray<FLinearColor>& Stripes = ChoiceStripes.AddDefaulted_GetRef();
				for (int32 Stripe = 0; Stripe < StripeCount; ++Stripe)
				{
					FColor Colour;
					const bool bOn = ChaosImpactCustomColour::GetPart(Preset.Parts, Stripe, Colour);
					Stripes.Add(bOn ? FLinearColor(Colour) : FLinearColor(0.25f, 0.27f, 0.33f, 1.0f));
				}
			}
		}
		const bool bWorn = ChoiceNames.IsValidIndex(Slot.Preset);
		// (No hover marks from a cursor put away while this player is on a controller.)
		const bool bMouseHere = GetMousePlayer() == Player && !bStarting && NamePickerOwner == INDEX_NONE && !NameEntry.IsOpen()
			&& !ChaosImpactHints::IsPad(ChaosImpactHints::GetDevice(LocalPlayerController(Controller.Get(), Player)));
		const float RowH = static_cast<float>(RowBox.GetSize().Y);
		const bool bCompact = RowH < 90.0f;
		RoundBox(Row, RowX, RowY, RowW, RowH, bCompact ? 14.0f : 22.0f, FLinearColor(0.005f, 0.01f, 0.025f, 0.96f));
		RoundFrame(Row, RowX, RowY, RowW, RowH, bCompact ? 14.0f : 22.0f, WithAlpha(bWorn ? Gold : Paper, bWorn ? 0.7f : 0.3f), 2.0f);
		const FString Title = bMine ? (bWorn ? FString::Printf(TEXT("マイキャラ：%s"), *ChoiceNames[Slot.Preset]) : FString(TEXT("前回のマイキャラ")))
			: bWorn ? FString::Printf(TEXT("カスタム：%s"), *ChoiceNames[Slot.Preset]) : FString(TEXT("いつもの色"));
		const float TitleSize = bCompact ? 15.0f : 18.0f;
		Row.Text(Title, RowX + 14.0f, RowY + (bCompact ? 5.0f : 8.0f), HudFit(Title, TitleSize, RowW - (bDone ? 32.0f : 70.0f), TEXT("Black")), bWorn ? Gold : Paper,
			ETextAlign::Left, TEXT("Black"), 2.0f, Ink);
		if (!bDone)
		{
			Row.Text(TEXT("← →"), RowX + RowW - 14.0f, RowY + (bCompact ? 6.0f : 10.0f), 14.0f, WithAlpha(Paper, 0.6f), ETextAlign::Right, TEXT("Black"));
		}
		for (int32 Choice = 0; Choice <= ChoiceNames.Num(); ++Choice)
		{
			const FBox2D ChipBox = GetChipRect(Player, Choice);
			if (!ChipBox.bIsValid)
			{
				continue;
			}
			const float CX = static_cast<float>(ChipBox.Min.X - Rect.Min.X), CY = static_cast<float>(ChipBox.Min.Y - Rect.Min.Y);
			const float CW = static_cast<float>(ChipBox.GetSize().X), CH = static_cast<float>(ChipBox.GetSize().Y);
			const bool bChosen = Choice == Slot.Preset + 1;
			const bool bHover = bMouseHere && !bDone && ChipBox.IsInside(MousePoint);
			const float Pop = bChosen && Changed < 0.22f ? 3.0f * (1.0f - Changed / 0.22f) : 0.0f;
			const float Dim = bDone && !bChosen ? 0.35f : 1.0f;
			const FPainter Chip{Space, Elements, Layer + 3, Row.Alpha * Dim};
			const FPainter ChipTop{Space, Elements, Layer + 4, Row.Alpha * Dim};
			RoundBox(Chip, CX - Pop, CY - Pop, CW + Pop * 2.0f, CH + Pop * 2.0f, 9.0f,
				bHover ? FLinearColor(0.14f, 0.25f, 0.5f, 1.0f) : FLinearColor(0.035f, 0.05f, 0.1f, 1.0f));
			if (Choice == 0)
			{
				const TCHAR* Usual = bMine ? TEXT("前回") : TEXT("いつも");
				ChipTop.Text(Usual, CX + CW * 0.5f, CY + 10.0f, HudFit(Usual, 14.0f, CW - 8.0f, TEXT("Black")), Paper,
					ETextAlign::Center, TEXT("Black"));
			}
			else
			{
				const TArray<FLinearColor>& Stripes = ChoiceStripes[Choice - 1];
				const float StripeW = (CW - 12.0f) / FMath::Max(Stripes.Num(), 1);
				for (int32 Stripe = 0; Stripe < Stripes.Num(); ++Stripe)
				{
					ChipTop.Box(CX + 6.0f + Stripe * StripeW, CY + 7.0f, StripeW - 1.0f, CH - 14.0f, Stripes[Stripe]);
				}
			}
			const FPainter Ring{Space, Elements, Layer + 5, Row.Alpha * Dim};
			RoundFrame(Ring, CX - Pop - (bChosen ? 3.0f : 0.0f), CY - Pop - (bChosen ? 3.0f : 0.0f), CW + (Pop + (bChosen ? 3.0f : 0.0f)) * 2.0f,
				CH + (Pop + (bChosen ? 3.0f : 0.0f)) * 2.0f, 11.0f, bChosen ? Paper : WithAlpha(Paper, bHover ? 0.6f : 0.2f), bChosen ? 3.0f : 1.5f);
		}
		if (const FBox2D Button = GetRowButtonRect(Player); Button.bIsValid)
		{
			const float BX = static_cast<float>(Button.Min.X - Rect.Min.X), BY = static_cast<float>(Button.Min.Y - Rect.Min.Y);
			const float BW = static_cast<float>(Button.GetSize().X), BH = static_cast<float>(Button.GetSize().Y);
			const bool bHover = bMouseHere && Button.IsInside(MousePoint);
			RoundBox(Row, BX, BY, BW, BH, 12.0f, FMath::Lerp(Accent, Paper, bHover ? 0.3f : 0.0f));
			RowTop.Text(TEXT("決定"), BX + BW * 0.5f, BY + (BH - 22.0f * 1.32f) * 0.5f, 22.0f, Ink, ETextAlign::Center, TEXT("BlackItalic"));
		}
	}

	// カスタムカラー: the preset worn (up and down choose), over the colour row (characters that come in colours).
	if (Slot.Step != EStep::Character && Info.bColourVariants && PresetCount(Slot.Character) > 0)
	{
		const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Controller.Get());
		const TArray<FChaosImpactColourPreset>& Presets = Colours->GetPresets(Slot.Character);
		const bool bWorn = Presets.IsValidIndex(Slot.Preset);
		const float PillW = 300.0f;
		const float PillX = bWide ? NameX - 8.0f : (W - PillW) * 0.5f;
		const float RowTop = bWide ? H - 102.0f : bBigWindow ? H - 102.0f : H - 96.0f;
		const float PillY = Info.bColourVariants ? RowTop - 46.0f : RowTop + 30.0f;
		const FPainter Pill{Space, Elements, Layer + 3, In * (bDone ? 1.0f : EaseOut(StepAge / 0.2f))};
		RoundBox(Pill, PillX, PillY, PillW, 40.0f, 14.0f, FLinearColor(0.005f, 0.01f, 0.025f, 0.85f));
		RoundFrame(Pill, PillX, PillY, PillW, 40.0f, 14.0f, WithAlpha(bWorn ? Gold : Paper, bWorn ? 0.8f : 0.35f), 2.0f);
		const int32 Stripes = bWorn ? FMath::Min(ChaosImpactCustomColour::GetPartCount(Slot.Character), 4) : 0;
		for (int32 Stripe = 0; Stripe < Stripes; ++Stripe)
		{
			FColor Colour;
			const bool bOn = ChaosImpactCustomColour::GetPart(Presets[Slot.Preset].Parts, Stripe, Colour);
			Pill.Box(PillX + 14.0f + Stripe * 9.0f, PillY + 9.0f, 8.0f, 22.0f, bOn ? FLinearColor(Colour) : FLinearColor(0.25f, 0.27f, 0.33f, 1.0f));
		}
		const FString Label = bWorn ? FString::Printf(TEXT("カスタム：%s"), *Presets[Slot.Preset].Name) : FString(TEXT("カスタムカラー：なし"));
		Pill.Text(Label, PillX + PillW * 0.5f + (Stripes > 0 ? 14.0f : 0.0f), PillY + 8.0f, 17.0f, bWorn ? Gold : Paper,
			ETextAlign::Center, TEXT("Bold"));
		if (!bDone)
		{
			Pill.Text(TEXT("↑↓"), PillX + PillW - 22.0f, PillY + 8.0f, 17.0f, WithAlpha(Paper, 0.7f), ETextAlign::Center, TEXT("Black"));
		}
	}

	// Done: an OK! lands on the window and its frame lights up.
	if (bDone)
	{
		RoundFrame(C, 0.0f, 0.0f, W, H, 30.0f, Accent, 6.0f);
		const float Stamp = 1.0f + 0.45f * FMath::Exp(-16.0f * StepAge);
		// Never over the face: low on the picture, over the legs (small windows: smaller, beside the feet).
		const bool bSmall = !bWide && !bTall;
		const float StampScale = bSmall ? 0.58f : bWide ? 0.78f : 1.0f;
		const float StampCX = bSmall ? PictureX + PictureW + 12.0f : PictureX + PictureW * 0.5f;
		const float StampCY = PictureY + PictureH - (bSmall ? 30.0f : bWide ? 42.0f : 56.0f);
		const FGeometry StampSpace = MakeSkewed(Space, StampCX - 110.0f, StampCY - 50.0f, 220.0f, 100.0f, -0.18f, Stamp * StampScale);
		const FPainter S{StampSpace, Elements, Layer + 4, In * FMath::Clamp(StepAge / 0.06f, 0.0f, 1.0f)};
		RoundBox(S, -4.0f, 10.0f, 228.0f, 80.0f, 24.0f, WithAlpha(Ink, 0.85f));
		RoundBox(S, 0.0f, 14.0f, 220.0f, 72.0f, 22.0f, Accent);
		RoundFrame(S, 0.0f, 14.0f, 220.0f, 72.0f, 22.0f, Paper, 3.0f);
		S.Text(TEXT("OK!"), 110.0f, 2.0f, 74.0f, Paper, ETextAlign::Center, TEXT("BlackItalic"), 5.0f, Ink);
	}
}

FBox2D UChaosImpactCharacterSelect::NameTagRect(const int32 Player) const
{
	if (!Slots.IsValidIndex(Player))
	{
		return FBox2D(FVector2D::ZeroVector, FVector2D::ZeroVector);
	}
	const FBox2D Window = WindowRect(Player);
	const FString& Name = ChaosImpactSettings::GetProfile(Slots[Player].Profile).Name;
	// About a letter's width each, room for the button, and never over the window's right edge.
	const float Width = FMath::Min(30.0f + Name.Len() * 21.0f + 42.0f, static_cast<float>(Window.GetSize().X) - 110.0f);
	const FVector2D Origin = Window.Min + FVector2D(92.0f, 12.0f);
	return FBox2D(Origin, Origin + FVector2D(Width, 38.0f));
}

int32 UChaosImpactCharacterSelect::NamePickerLines() const
{
	const int32 Count = ChaosImpactSettings::GetProfileCount();
	return Count + (Count < ChaosImpactSettings::MaxProfiles ? 1 : 0);
}

FBox2D UChaosImpactCharacterSelect::PickerLineRect(const int32 Line) const
{
	const float Top = 450.0f - NamePickerLines() * 23.0f + 60.0f;
	const FVector2D Origin(560.0f, Top + Line * 46.0f);
	return FBox2D(Origin, Origin + FVector2D(480.0f, 40.0f));
}

void UChaosImpactCharacterSelect::OpenNamePicker(const int32 Player)
{
	if (!bOpen || !Slots.IsValidIndex(Player) || NameEntry.IsOpen())
	{
		return;
	}
	NamePickerOwner = Player;
	NamePickerChoice = FMath::Clamp(Slots[Player].Profile, 0, NamePickerLines() - 1);
	NamePickerAt = FPlatformTime::Seconds();
}

void UChaosImpactCharacterSelect::PickName(const int32 Choice)
{
	const int32 Player = NamePickerOwner;
	if (!Slots.IsValidIndex(Player))
	{
		NamePickerOwner = INDEX_NONE;
		return;
	}
	if (Choice >= ChaosImpactSettings::GetProfileCount())
	{
		NameEntry.Open(FString(), FString::Printf(TEXT("%dP のニックネーム"), Player + 1), Player);
		NameEntry.SetHintPlayer(LocalPlayerController(Controller.Get(), Player));
		NamePickerOwner = INDEX_NONE;
		return;
	}
	SetProfile(Player, FMath::Max(Choice, 0));
	NamePickerOwner = INDEX_NONE;
}

void UChaosImpactCharacterSelect::SetProfile(const int32 Player, const int32 Profile)
{
	if (!Slots.IsValidIndex(Player))
	{
		return;
	}
	Slots[Player].Profile = Profile;
	if (UChaosImpactLoadoutSubsystem* Loadouts = UChaosImpactLoadoutSubsystem::Get(Controller.Get()))
	{
		Loadouts->SetNickname(Player, Profile > 0 ? ChaosImpactSettings::GetProfile(Profile).Name : FString());
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Character select: P%d plays as %s"), Player + 1, *ChaosImpactSettings::GetProfile(Profile).Name);
}

void UChaosImpactCharacterSelect::FinishNameEntry()
{
	FString Name;
	const FChaosImpactNameEntry::EResult Result = NameEntry.ConsumeResult(Name);
	if (Result == FChaosImpactNameEntry::EResult::Done)
	{
		// A name already made is simply picked.
		const int32 Profile = ChaosImpactSettings::AddProfile(Name);
		if (Profile != INDEX_NONE)
		{
			SetProfile(NameEntry.GetOwner(), Profile);
		}
	}
	else if (Result == FChaosImpactNameEntry::EResult::Cancelled)
	{
		OpenNamePicker(NameEntry.GetOwner());
	}
}

bool UChaosImpactCharacterSelect::HandleCharacter(const TCHAR Character)
{
	// Only the keyboard player's own name takes typed letters.
	const AChaosImpactPlayerController* Owner = Controller.Get();
	return bOpen && NameEntry.IsOpen() && Owner && Owner->GetLocalPlayerIndexForDevice(true, 0) == NameEntry.GetOwner()
		&& NameEntry.HandleCharacter(Character);
}

void UChaosImpactCharacterSelect::HandleMouseUp(const FVector2D& DesignPoint)
{
	if (!bOpen || !bGridPress)
	{
		return;
	}
	bGridPress = false;
	if (bGridDrag)
	{
		// Let go moving: it glides (see Tick); held still at the end, it stops there.
		if (FPlatformTime::Seconds() - GridLastMoveAt > 0.08)
		{
			GridVelocity = 0.0f;
		}
		bGridDrag = false;
		return;
	}
	ClickTile(GetMousePlayer(), GridPressPoint);
}

void UChaosImpactCharacterSelect::HandleMouseMove(const FVector2D& DesignPoint)
{
	if (!bOpen)
	{
		return;
	}
	MousePoint = DesignPoint;
	if (bGridPress)
	{
		// スマホ版: a finger moved up or down the cards scrolls them (and is no longer a tap).
		const float Moved = static_cast<float>(DesignPoint.Y - GridPressPoint.Y);
		if (!bGridDrag && (FMath::Abs(Moved) > 18.0f || FMath::Abs(DesignPoint.X - GridPressPoint.X) > 30.0))
		{
			bGridDrag = true;
		}
		if (bGridDrag)
		{
			const double Now = FPlatformTime::Seconds();
			const float Before = GridScroll;
			GridScroll = FMath::Clamp(GridPressScroll - Moved, 0.0f, PhoneGridMaxScroll());
			const float Step = static_cast<float>(FMath::Max(Now - GridLastMoveAt, 0.004));
			// (The speed it is let go at: smoothed over the last moves.)
			GridVelocity = FMath::Lerp(GridVelocity, (GridScroll - Before) / Step, 0.5f);
			GridLastMoveAt = Now;
		}
		return;
	}
	if (IsPhoneGrid())
	{
		// (By touch nothing hovers: a card is shown when it is tapped.)
		return;
	}
	if (NameEntry.IsOpen())
	{
		NameEntry.HandleMouseMove(DesignPoint);
		return;
	}
	if (NamePickerOwner != INDEX_NONE)
	{
		for (int32 Line = 0; Line < NamePickerLines(); ++Line)
		{
			if (PickerLineRect(Line).IsInside(DesignPoint))
			{
				NamePickerChoice = Line;
			}
		}
		return;
	}
	// Pointing at an icon shows that character in the mouse player's window.
	const int32 Player = GetMousePlayer();
	for (int32 Tile = 0; Tile < GetShownTileCount() && Slots.IsValidIndex(Player) && Slots[Player].Step == EStep::Character; ++Tile)
	{
		if (GetTileRect(Tile).IsInside(DesignPoint))
		{
			PointAt(Player, Tile);
			return;
		}
	}
}

void UChaosImpactCharacterSelect::PaintNamePicker(const FGeometry& Design, FSlateWindowElementList& Elements,
	const int32 Layer, const double Now) const
{
	if (NamePickerOwner == INDEX_NONE)
	{
		return;
	}
	const float In = EaseOut(static_cast<float>(Now - NamePickerAt) / 0.2f);
	const FPainter Shade{Design, Elements, Layer, In};
	Shade.Box(-1400.0f, -200.0f, 4400.0f, 1300.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
	const int32 Lines = NamePickerLines();
	const FBox2D First = PickerLineRect(0);
	const float Top = static_cast<float>(First.Min.Y) - 80.0f;
	const float Height = Lines * 46.0f + 130.0f;
	const FPainter Panel{Design, Elements, Layer + 1, In};
	RoundBox(Panel, 520.0f, Top, 560.0f, Height, 30.0f, FLinearColor(0.02f, 0.03f, 0.07f, 0.98f));
	RoundBox(Panel, 520.0f, Top, 560.0f, 8.0f, 4.0f, SlotAccent(NamePickerOwner));
	const FPainter Words{Design, Elements, Layer + 3, In};
	Words.Text(FString::Printf(TEXT("%dP のニックネーム"), NamePickerOwner + 1), 800.0f, Top + 20.0f, 28.0f, Paper,
		ETextAlign::Center, TEXT("Black"));
	Words.Text(TEXT("そのニックネームの操作設定で遊びます"), 800.0f, Top + Height - 40.0f, 17.0f, Muted, ETextAlign::Center, TEXT("Bold"));
	const FPainter Lights{Design, Elements, Layer + 2, In};
	for (int32 Line = 0; Line < Lines; ++Line)
	{
		const FBox2D Rect = PickerLineRect(Line);
		const bool bChosen = Line == NamePickerChoice;
		const bool bNew = Line >= ChaosImpactSettings::GetProfileCount();
		const bool bCurrent = !bNew && Slots.IsValidIndex(NamePickerOwner) && Slots[NamePickerOwner].Profile == Line;
		RoundBox(Lights, static_cast<float>(Rect.Min.X), static_cast<float>(Rect.Min.Y), 480.0f, 40.0f, 12.0f,
			bChosen ? FLinearColor(0.08f, 0.2f, 0.42f, 1.0f) : FLinearColor(0.035f, 0.05f, 0.09f, 1.0f));
		Words.Text(bNew ? FString(TEXT("＋ 新しく作る")) : ChaosImpactSettings::GetProfile(Line).Name,
			static_cast<float>(Rect.Min.X) + 24.0f, static_cast<float>(Rect.Min.Y) + 6.0f, 22.0f,
			bNew ? Gold : Paper, ETextAlign::Left, TEXT("Black"));
		if (bCurrent)
		{
			Words.Text(TEXT("いまの"), static_cast<float>(Rect.Max.X) - 20.0f, static_cast<float>(Rect.Min.Y) + 9.0f, 17.0f,
				SlotAccent(NamePickerOwner), ETextAlign::Right, TEXT("Bold"));
		}
	}
}

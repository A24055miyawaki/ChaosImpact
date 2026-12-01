#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Styling/SlateBrush.h"
#include "ChaosImpactNameEntry.h"
#include "ChaosImpactCharacterSelect.generated.h"

class AChaosImpactCharacterPreview;
class AChaosImpactPlayerController;
class FSlateWindowElementList;
struct FAnalogInputEvent;
struct FGeometry;
struct FKeyEvent;

/**
 * The character select screen, between controller assignment and the game, laid out like a kart racer's:
 * the roster as a grid of character icons on the left, and on the right one window per local player (up to
 * four) showing the character under their cursor at full size. Each player works it with their own device at
 * the same time: move over the icons, 決定 a character, pick one of its カスタムカラー (made in カラーエディット) from
 * the row that opens in their window if it has any, 決定 again. When everyone is done, any of them starts. The mouse
 * works it too (for the player who has it): pointing at an icon shows it, a click picks it, the colour chips and the
 * 決定 button in their window, a right click steps back. Drawn by the menu widget in its 1600 x 900 design space.
 */
UCLASS()
class UChaosImpactCharacterSelect : public UObject
{
	GENERATED_BODY()

public:
	static constexpr int32 GridColumns = 4;
	static constexpr int32 GridRows = 5;

	/** Where a player is: moving over the icons, choosing a colour for their character, or done. */
	enum class EStep : uint8
	{
		Character,
		Colour,
		Done
	};

	void Open(AChaosImpactPlayerController* InController);
	void Close();
	bool IsOpen() const { return bOpen; }
	void Tick(float DeltaSeconds);
	int32 Paint(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer) const;

	/** Keys and sticks from every device; true when consumed. */
	bool HandleKeyDown(const FKeyEvent& Event);
	bool HandleAnalog(const FAnalogInputEvent& Event);
	/** A click in design space, for the keyboard and mouse player: an icon, the start bar, or their nickname. */
	bool HandleClick(const FVector2D& DesignPoint);
	/** A right click: the mouse player steps back (as B / Esc), or the nickname list closes. */
	bool HandleRightClick();
	void HandleMouseMove(const FVector2D& DesignPoint);
	/** The button let go (スマホ版: a tap on a card is decided here, so that a drag can scroll instead). */
	void HandleMouseUp(const FVector2D& DesignPoint);
	/** Letters typed on a keyboard for a nickname being written. */
	bool HandleCharacter(TCHAR Character);

	/**
	 * Nicknames: each window shows the nickname its player plays as (whose controls they use). Y (N or Tab on a
	 * keyboard) opens the list for that player: pick one, or 「＋ 新しく作る」 to write one. The tests call these too.
	 */
	void OpenNamePicker(int32 Player);
	void CloseNamePicker() { NamePickerOwner = INDEX_NONE; }
	bool IsNamePickerOpen() const { return NamePickerOwner != INDEX_NONE; }
	/** A nickname (by its index), or the profile count for a new one (which opens the name entry). */
	void PickName(int32 Choice);
	int32 GetProfile(int32 Player) const { return Slots.IsValidIndex(Player) ? Slots[Player].Profile : 0; }
	bool IsNameEntryOpen() const { return NameEntry.IsOpen(); }
	FChaosImpactNameEntry& GetNameEntry() { return NameEntry; }

	// What each player does; the device handlers above call these, and so do the tests.
	/** On the icons this moves the cursor; on the colour row, left and right change the colour. */
	void MoveCursor(int32 Player, int32 Columns, int32 Rows);
	void ChangeColour(int32 Player, int32 Direction);
	/** カスタムカラー: the next or previous of this machine's presets for the character (or none). */
	void ChangePreset(int32 Player, int32 Direction);
	/** カスタムカラー: a preset by its index (INDEX_NONE: none), as a click on its chip. */
	void SetPreset(int32 Player, int32 Preset);
	/** Puts a player's cursor on an icon (the mouse pointing at it). */
	void PointAt(int32 Player, int32 Tile);
	int32 GetPreset(int32 Player) const { return Slots.IsValidIndex(Player) ? Slots[Player].Preset : INDEX_NONE; }
	void PressConfirm(int32 Player);
	void PressBack(int32 Player);

	int32 GetPlayerCount() const { return Slots.Num(); }
	EStep GetStep(int32 Player) const { return Slots.IsValidIndex(Player) ? Slots[Player].Step : EStep::Character; }
	int32 GetCursorTile(int32 Player) const { return Slots.IsValidIndex(Player) ? Slots[Player].Cursor : INDEX_NONE; }
	int32 GetCharacter(int32 Player) const { return Slots.IsValidIndex(Player) ? Slots[Player].Character : INDEX_NONE; }
	int32 GetColour(int32 Player) const { return Slots.IsValidIndex(Player) ? Slots[Player].Colour : INDEX_NONE; }
	/** True once the player has picked both a character and its colour. */
	bool IsReady(int32 Player) const { return Slots.IsValidIndex(Player) && Slots[Player].Step == EStep::Done; }
	bool AreAllReady() const;
	bool IsStarting() const { return bStarting; }
	static int32 GetTileCount() { return GridColumns * GridRows; }
	static bool IsTileUnlocked(int32 Tile);
	static int32 GetRandomTileIndex();
	/** Where an icon is, in design space (スマホ版: a card, where the list is scrolled to now). */
	FBox2D GetTileRect(int32 Tile) const;
	/** The icons shown: every tile, or (スマホ版) only the fighters there are. */
	int32 GetShownTileCount() const;
	/** スマホ版, one player: the roster as big cards, three across, scrolled with a finger. */
	bool IsPhoneGrid() const;
	/** スマホ版: how far the cards are scrolled (design units), and scrolling so a card shows. */
	float GetGridScroll() const { return GridScroll; }
	void ScrollToTile(int32 Tile);
	/** The colour row's chip for Choice (0 いつもの色, 1.. the presets) and its 決定 button, in design space (invalid when not shown). */
	FBox2D GetChipRect(int32 Player, int32 Choice) const;
	FBox2D GetRowButtonRect(int32 Player) const;
	/** スマホ版: its own もどる, at the guide bar's left. */
	FBox2D PhoneBackRect() const;

	/**
	 * スマホコントローラー (2026-11-24): the phones show the roster and pick on it. A character's face picture (null until made)
	 * and since when it is (its textures arrive in its first moments); a player's own picture (the character in its colour).
	 */
	class UTextureRenderTarget2D* GetPortraitPicture(int32 Character, double& OutBornAt) const;
	class UTextureRenderTarget2D* GetPlayerPicture(int32 Player) const;
	/** A phone's player plays as this nickname (by its index), or a new one by its name (made, or picked when it exists). */
	void SetProfileFromPhone(int32 Player, int32 Profile);
	void SetNewNameFromPhone(int32 Player, const FString& Name);

private:
	struct FSlot
	{
		EStep Step = EStep::Character;
		/** Icon under this player's cursor. */
		int32 Cursor = 0;
		/** The character shown in this player's window: the pick, or the last character the cursor was on. */
		int32 Character = 0;
		int32 Colour = 0;
		/** カスタムカラー preset for Character (INDEX_NONE: none). */
		int32 Preset = INDEX_NONE;
		bool bKeyboard = false;
		double MovedAt = -100.0;
		double ChangedAt = -100.0;
		double StepAt = -100.0;
		int32 LastDirection = 1;
		double NextStickAt[2] = {0.0, 0.0};
		bool bStickHeld[2] = {false, false};
		/** The nickname (ChaosImpactSettings profile) this player plays as; 0 is the guest. */
		int32 Profile = 0;
	};

	void SetProfile(int32 Player, int32 Profile);
	void FinishNameEntry();
	/** How many lines the nickname list has: every nickname, and 「＋ 新しく作る」 while there is room. */
	int32 NamePickerLines() const;
	FBox2D NameTagRect(int32 Player) const;
	FBox2D PickerLineRect(int32 Line) const;
	void PaintNamePicker(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, double Now) const;
	int32 NamePickerOwner = INDEX_NONE;
	int32 NamePickerChoice = 0;
	double NamePickerAt = 0.0;
	double NextPickerStickAt = 0.0;
	FChaosImpactNameEntry NameEntry;

	/** How many カスタムカラー presets this machine has for the character. */
	int32 PresetCount(int32 Character) const;
	/** What the loadout keeps for a preset chosen: itself, or for マイキャラ which of the ten (the made ones in order). */
	static int32 PresetToKeep(int32 Character, int32 Preset);
	/** The colour step opens for a character with colours to choose, or presets. */
	bool HasColourStep(int32 Character) const;
	bool IsColourTaken(int32 Player, int32 Character, int32 Colour) const;
	/** The nearest colour from Start in Direction that no other player has on the same character. */
	int32 FindFreeColour(int32 Player, int32 Character, int32 Start, int32 Direction) const;
	void Commit(int32 Player);
	void RefreshPreview(int32 Player);
	void SetStep(int32 Player, EStep Step);
	void PickRandomCharacter(int32 Player);
	FVector2D TileOrigin(int32 Tile) const;
	FVector2D TileSize() const;
	bool IsTileInView(int32 Tile) const;
	/** A press on an icon (the mouse's at once; a finger's when it lifts without dragging). */
	bool ClickTile(int32 Player, const FVector2D& DesignPoint);
	float GridScroll = 0.0f;
	float GridVelocity = 0.0f;
	bool bGridPress = false;
	bool bGridDrag = false;
	FVector2D GridPressPoint = FVector2D::ZeroVector;
	float GridPressScroll = 0.0f;
	float GridLastY = 0.0f;
	double GridLastMoveAt = 0.0;
	/** The colour row in a player's window (design space), and the chips it has room for (the first shown, how many). */
	FBox2D RowRect(int32 Player) const;
	void GetChipWindow(int32 Player, int32& OutFirst, int32& OutCount, float& OutChipWidth) const;
	/** Which local player the mouse belongs to (the only one, when there is one). */
	int32 GetMousePlayer() const;
	/** This player's window on the right, in design space. */
	FBox2D WindowRect(int32 Player) const;
	void PaintWindow(int32 Player, const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, double Now) const;

	TWeakObjectPtr<AChaosImpactPlayerController> Controller;
	TArray<FSlot> Slots;

	/** One per player: the picture in their window. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<AChaosImpactCharacterPreview>> Previews;

	/** One per roster character: the face on its icon. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<AChaosImpactCharacterPreview>> Portraits;

	/** Brushes for those pictures; painting adjusts their visible part each frame. */
	mutable TArray<FSlateBrush> PictureBrushes;
	mutable TArray<FSlateBrush> PortraitBrushes;
	/** Icon faces are filmed in turns (half of them each frame); each keeps the time it has yet to animate. */
	TArray<float> PortraitPendingSeconds;
	/** When each icon face was made (each is filmed steadily for its first second while its textures arrive). */
	TMap<int32, double> PortraitBornAt;
	int32 PortraitFrame = 0;
	/** Icon faces made so far (a couple per frame after opening). */
	int32 PortraitsMade = 0;

	/** Where the mouse is (design space), for what it lights up; far away until it moves. */
	FVector2D MousePoint = FVector2D(-1000.0, -1000.0);
	double OpenedAt = 0.0;
	double AllReadyAt = -100.0;
	double StartAt = 0.0;
	bool bOpen = false;
	bool bStarting = false;
};

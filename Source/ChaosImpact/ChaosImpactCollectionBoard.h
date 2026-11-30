// マイルーム's コレクション (2026-11-25, Docs/コレクション企画.md): プロフィールカード, 実績, キャラ図鑑, ボール図鑑 and 熟練度 as
// tabs of one page, drawn here like the online menu's boards (UChaosImpactRecordBoards).
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "ChaosImpactCollectionBoard.generated.h"

class AChaosImpactCharacterPreview;
class AChaosImpactPlayerController;
class FSlateWindowElementList;
struct FAnalogInputEvent;
struct FGeometry;
struct FKeyEvent;

UCLASS()
class UChaosImpactCollectionBoard : public UObject
{
	GENERATED_BODY()
public:
	enum class ETab : uint8 { Profile, Achievements, CharacterDex, BallDex, FusionDex, BallHistory, Mastery, Shop, Count };

	void Open(AChaosImpactPlayerController* InController, ETab InTab);
	void Close();
	bool IsOpen() const { return bOpen; }
	ETab GetTab() const { return Tab; }
	/**
	 * (2026-11-25, the user: マイルーム's tiles already choose the page.) Each page stands alone: プロフィール, 実績, 熟練度; only
	 * 図鑑 has tabs (キャラ / ボール / 合体). The tabs shown with the page, and its title for the header.
	 */
	void GetTabGroup(int32& OutFirst, int32& OutCount) const;
	const TCHAR* GetPageTitle() const;
	void SetTab(ETab InTab);
	/** Back was asked for: the menu goes on to マイルーム (once). */
	bool ConsumeLeave();
	void Tick(float DeltaSeconds);
	int32 Paint(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer) const;
	bool HandleKeyDown(const FKeyEvent& Event);
	bool HandleAnalog(const FAnalogInputEvent& Event);
	void HandleMouseMove(const FVector2D& DesignPoint);
	void HandleMouseDown(const FVector2D& DesignPoint);
	void HandleWheel(const FVector2D& DesignPoint, float Delta);

	/** Tests: what is chosen on each tab. */
	int32 GetSelected() const;
	int32 GetProfileRow() const { return ProfileRow; }
	/**
	 * (2026-11-25, the user: icons are collected — every frame a character or ball has reached stays choosable, a bronze
	 * シマエナガ too at 熟練度 MAX.) The icon list over the profile tab: one row per character / ball, its frames across.
	 */
	void OpenIconPicker();
	bool IsIconPickerOpen() const { return bIconPicker; }
	/**
	 * (2026-11-25, the user: chosen from a list of what one has, not ◀ ▶.) A profile row's list: 0 the icons, 1 称号, 2 お気に入り,
	 * 3-5 飾る実績, 6 the 背景 (every one, those not yet opened shown dark with how to open them).
	 */
	void OpenProfilePicker(int32 Row);
	bool IsAnyPickerOpen() const { return bIconPicker || bListPicker || bBackgroundPicker; }
	bool IsBackgroundPickerOpen() const { return bBackgroundPicker; }
	void SetBackgroundSectionForTests(int32 Section) { BgSection = Section; BgCursor = 0; BgScroll = 0; }
	void SelectCharacterForTests(int32 Index) { CharacterSelected = Index; }
	/** Tests: the profile row's value one step on (as ◀ ▶). */
	void StepProfileForTests(int32 Row, int32 Step) { ProfileRow = Row; StepProfile(Step); }

private:
	void Move(int32 DX, int32 DY);
	void Back();
	void Sound(bool bMoved) const;
	void StepProfile(int32 Step);
	/** Writes a profile row's choice (its value or 実績 id) to the records. */
	void ApplyChoice(int32 Row, int32 Value, FName Id);
	void RebuildAchievementList();
	int32 CountInTab() const;
	void KeepScroll();
	bool HandleIconPickerKey(const FKey& Key, bool bRepeat);
	bool HandleListPickerKey(const FKey& Key, bool bRepeat);
	bool HandleBackgroundPickerKey(const FKey& Key, bool bRepeat);
	void MoveListCursor(int32 DY);
	void MoveBackgroundCursor(int32 DX, int32 DY);
	void ChooseListItem();
	void ChooseBackground();
	void ClosePickers(bool bSound);
	void PaintListPicker(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;
	void PaintBackgroundPicker(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;
	FBox2D ListItemRect(int32 Visible) const;
	FBox2D BackgroundCell(int32 Visible) const;
	FBox2D BackgroundSectionRect(int32 Section) const;
	void MoveIconCursor(int32 DX, int32 DY);
	void ChooseIcon();
	void PaintIconPicker(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;
	FBox2D IconCell(int32 VisibleRow, int32 Frame) const;
	FBox2D IconSectionRect(int32 Section) const;

	void PaintTabs(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;
	void PaintProfile(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;
	void PaintAchievements(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;
	void PaintCharacterDex(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;
	void PaintBallDex(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;
	void PaintFusionDex(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;
	FBox2D FusionCell(int32 Row, int32 Col) const;
	/** ショップ (2026-11-25): backgrounds or 称号 (LB RB / Q E), the coins, the card wearing what is chosen, 買う with a question. */
	void PaintShop(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;
	bool HandleShopKey(const FKey& Key, bool bRepeat);
	FBox2D ShopCell(int32 Visible) const;
	FBox2D ShopSectionRect(int32 Section) const;
	FBox2D ShopAskRect(int32 Choice) const;
	void TryBuy();
	void PaintMastery(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;
	/**
	 * (2026-11-26, the user: like a ブキヒストリー.) 図鑑's ヒストリー: how the balls were used as a ring chart and a ranking,
	 * switched between 使用率 (throws), 持った数, 当てた数 and KO数.
	 */
	void PaintBallHistory(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;
	FBox2D HistoryModeRect(int32 Mode) const;
	void SetHistoryMode(int32 Mode);
	void PaintFooter(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;

	FBox2D TabRect(int32 Index) const;
	FBox2D BackRect() const;
	FBox2D ProfileRowRect(int32 Row) const;
	FBox2D AchievementRowRect(int32 Visible) const;
	FBox2D AchievementGroupRect(int32 Group) const;
	FBox2D CharacterCell(int32 Index) const;
	FBox2D BallCell(int32 Index) const;
	FBox2D MasteryCell(int32 Index) const;

	TWeakObjectPtr<AChaosImpactPlayerController> Controller;
	bool bOpen = false;
	bool bLeave = false;
	ETab Tab = ETab::Profile;
	double OpenedAt = 0.0;
	double TabAt = 0.0;
	double MovedAt = 0.0;
	int32 ProfileRow = 0;
	int32 AchievementGroup = 0;
	int32 AchievementSelected = 0;
	int32 AchievementScroll = 0;
	TArray<int32> AchievementList;
	/** Earned but not looked at when this page opened (NEW on them until it closes). */
	TSet<FName> UnseenAtOpen;
	int32 CharacterSelected = 0;
	int32 BallSelected = 0;
	int32 MasterySelected = 0;
	/** ヒストリー: 0 使用率, 1 持った数, 2 当てた数, 3 KO数; when it last changed (the ring grows in again). */
	int32 HistoryMode = 0;
	double HistoryAt = 0.0;
	/** 合体図鑑: the chart's row and column (column <= row: each pair once, 強化ボール on the diagonal). */
	int32 FusionRow = 0;
	int32 FusionCol = 0;
	int32 Hovered = INDEX_NONE;
	/**
	 * (2026-11-25, the user: the 図鑑 shows the model to look at.) キャラ図鑑's 3D view: the character turned by a drag, the right
	 * stick (or J L I K), zoomed by the wheel; it turns slowly by itself until touched.
	 */
	UPROPERTY(Transient)
	TObjectPtr<AChaosImpactCharacterPreview> Viewer;
	mutable FSlateBrush ViewerBrush;
	int32 ViewerCharacter = INDEX_NONE;
	float ViewYaw = 90.0f;
	float ViewPitch = 8.0f;
	float ViewZoom = 1.0f;
	double ViewTouchedAt = -100.0;
	bool bViewDrag = false;
	/** A click choosing on the 図鑑 pages (hovering alone does not). */
	bool bClickSelect = false;
	FVector2D ViewDragFrom = FVector2D::ZeroVector;
	FVector2D ViewStick = FVector2D::ZeroVector;
	void UpdateViewer(float DeltaSeconds);
	void DropViewer();
	FBox2D ViewerRect() const;
	/**
	 * (2026-11-26, the user) The ボール図鑑 shows its ball in 3D too, and either 図鑑's model fills the whole screen (Y / F or
	 * its button; もどる closes it). ViewerKey: a character's index, or 1000 + a ball's kind; the picture's size.
	 */
	bool bFullView = false;
	double FullViewAt = 0.0;
	int32 ViewerKey = INDEX_NONE;
	FIntPoint ViewerSize = FIntPoint::ZeroValue;
	bool IsViewerUp() const;
	void SetFullView(bool bOn);
	FBox2D FullButtonRect() const;
	FBox2D FullCloseRect() const;
	void PaintViewerPicture(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, const FBox2D& Box) const;
	void PaintFullButton(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer) const;
	void PaintFullView(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time) const;
public:
	/** Tests: the 図鑑's 3D view across the screen. */
	bool IsFullView() const { return bFullView; }
	void SetFullViewForTests(const bool bOn) { SetFullView(bOn); }
	void SelectBallForTests(const int32 Index) { BallSelected = Index; }
private:
	bool bIconPicker = false;
	double IconPickerAt = 0.0;
	int32 IconRow = 0;
	int32 IconFrame = 0;
	int32 IconScroll = 0;
	/** The icon list's part: 0 キャラ, 1 ボール, 2 合体ボール. */
	int32 IconSection = 0;
	/** The list of a row's choices (称号, お気に入り, 飾る実績). */
	bool bListPicker = false;
	int32 ListRow = 1;
	int32 ListCursor = 0;
	int32 ListScroll = 0;
	double ListPickerAt = 0.0;
	/** The 背景 grid: its part (基本, VSステージ, アドベンチャー, ワールド), the cursor and the first row shown. */
	bool bBackgroundPicker = false;
	int32 BgSection = 0;
	int32 BgCursor = 0;
	int32 BgScroll = 0;
	int32 ShopSection = 0;
	int32 ShopCursor = 0;
	int32 ShopScroll = 0;
	/** 買いますか？ open, and which answer is chosen (0 はい, 1 いいえ). */
	bool bShopAsk = false;
	int32 ShopAskChoice = 0;
	double ShopBoughtAt = -100.0;
	double ShopDeniedAt = -100.0;
	bool bStickHeld = false;
	double StickRepeatAt = 0.0;
};

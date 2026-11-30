// キャラクリエイト (2026-11-20): making マイキャラ, as Mii スタジオ does. Two pages:
//  - the ten slots (つくる / へんしゅう, コピー, けす), the chosen one's model beside them;
//  - the maker: the model large in the middle (turned by a drag or the right stick, brought close by the wheel or the
//    triggers; the camera goes to the face, the head or the wrist with the tab), the tabs on the left (からだ, then each kind
//    of part), and on the right the tab's page: the body's sleeves and colours and its name, or a part's choices, its colour
//    and how it sits (左右・上下・前後, 大きさ・よこはば・たてはば, 回転・向き・かたむき). ペイント draws on the body as
//    カラーエディット does (UChaosImpactPaintStudio). Changes show at once and are kept only by 保存; leaving unsaved asks.
// Keys, a controller (the cursor goes to the nearest control that way), the mouse and touch all work it; on a phone held
// upright the same controls are laid out down the screen.
#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactMyChara.h"
#include "ChaosImpactNameEntry.h"
#include "Styling/SlateBrush.h"
#include "UObject/Object.h"
#include "ChaosImpactMyCharaMaker.generated.h"

class AChaosImpactCharacterPreview;
class USceneCaptureComponent2D;
class UStaticMeshComponent;
class UTextureRenderTarget2D;
class AChaosImpactPlayerController;
class UChaosImpactPaintLayer;
class UChaosImpactPaintStudio;
class FSlateWindowElementList;
struct FAnalogInputEvent;
struct FGeometry;
struct FKeyEvent;

UCLASS()
class UChaosImpactMyCharaMaker : public UObject
{
	GENERATED_BODY()
public:
	enum class EPage : uint8 { Slots, Edit };
	enum class EDialog : uint8 { None, Delete, Leave };
	/** The maker's tabs: からだ, then each kind of part. */
	static constexpr int32 TabCount = 1 + static_cast<int32>(EChaosImpactMyCharaSlot::Count);
	/** How a part sits: 左右, 上下, 前後, 大きさ, よこはば, たてはば, 回転, 向き, かたむき. */
	static constexpr int32 SliderCount = 9;

	// The controls, by id (what is pressed, what the cursor is on).
	static constexpr int32 IdCard = 1000;        // + slot
	static constexpr int32 IdSlotButton = 1100;  // + 0 つくる/へんしゅう, 1 コピー, 2 けす, 3 もどる
	static constexpr int32 IdTab = 2000;         // + tab
	static constexpr int32 IdChoice = 2100;      // + chip (なし first where a part may be left off)
	static constexpr int32 IdSwatch = 2200;      // + 0 元の色, then the palette
	static constexpr int32 IdBodyPart = 2300;    // + シャツ, ズボン, はだ, かみ, くつ
	static constexpr int32 IdSleeves = 2310;     // + 0 半袖, 1 長袖
	static constexpr int32 IdName = 2320;
	static constexpr int32 IdSlider = 2400;      // + slider
	static constexpr int32 IdMinus = 2420;       // + slider
	static constexpr int32 IdPlus = 2440;        // + slider
	static constexpr int32 IdResetPart = 2500;
	static constexpr int32 IdUndo = 2530;
	static constexpr int32 IdPaint = 2600;
	static constexpr int32 IdSave = 2601;
	static constexpr int32 IdBack = 2602;
	static constexpr int32 IdModel = 2700;
	/** Over the model on a part's tab: what a drag on it does (the part moves, or the camera turns). */
	static constexpr int32 IdMoveMode = 2710;
	static constexpr int32 IdTurnMode = 2711;
	static constexpr int32 IdDialog = 3000;      // + choice

	void Open(AChaosImpactPlayerController* InController);
	void Close();
	bool IsOpen() const { return bOpen; }
	void Tick(float DeltaSeconds);
	int32 Paint(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer) const;
	bool HandleKeyDown(const FKeyEvent& Event);
	bool HandleKeyUp(const FKeyEvent& Event);
	bool HandleAnalog(const FAnalogInputEvent& Event);
	bool HandleMouseDown(const FVector2D& Point, const FKey& Button, bool bAlt);
	bool HandleMouseUp(const FVector2D& Point, const FKey& Button);
	/** bDragging: the left button (or a finger) held. */
	void HandleMouseMove(const FVector2D& Point, bool bDragging);
	bool HandleWheel(const FVector2D& Point, float Delta, bool bCtrl);
	bool HandleCharacter(TCHAR Character);
	/**
	 * スマホ版: fingers (each by its number). One works as the mouse (presses, drags on the model and the sliders); two on the
	 * model pinch and twist: a part's size and turn on a part's tab, the camera's closeness on からだ.
	 */
	void TouchStart(int32 Finger, const FVector2D& Point);
	void TouchMove(int32 Finger, const FVector2D& Point);
	void TouchEnd(int32 Finger, const FVector2D& Point);
	bool IsPainting() const;
	UChaosImpactPaintStudio* GetStudio() const { return Studio; }

	// For tests and the screen's own controls.
	EPage GetPage() const { return Page; }
	EDialog GetDialog() const { return Dialog; }
	int32 GetSlotCursor() const { return SlotCursor; }
	int32 GetTab() const { return Tab; }
	int32 GetCursor() const { return Cursor; }
	const FChaosImpactMyCharaLook& GetWorking() const { return Working; }
	bool IsDirty() const { return bDirty; }
	AChaosImpactCharacterPreview* GetPreview() const { return Preview; }
	/** A control pressed (as a click or 決定 on it). */
	void Press(int32 Id);
	void SelectSlot(int32 Slot);
	void SetTab(int32 InTab);
	/** A slider's value (its own units: cm, a size, degrees). */
	void SetSliderValue(int32 Slider, float Value);
	float GetSliderValue(int32 Slider) const;
	/** Where a control is on the screen (design space; invalid when it is not shown). */
	FBox2D FindControl(int32 Id) const;
	void Back();
	/** One step back (the look as it was before the last change). */
	void Undo();
	bool CanUndo() const { return UndoLooks.Num() > 0; }
	/** A part's picture is made (tests). */
	bool HasThumb(EChaosImpactMyCharaSlot Slot, int32 Choice) const;

private:
	struct FControl
	{
		int32 Id = 0;
		FBox2D Rect;
	};
	/** Every control shown now, where it is (with a question up, only its answers; bUnderDialog: the page under it, to draw). */
	void GetControls(TArray<FControl>& Out, bool bUnderDialog = false) const;
	struct FLayout
	{
		bool bUpright = false;
		FBox2D Model, Panel, Bottom;
	};
	FLayout GetLayout() const;
	/** The part being edited (the tab's kind), or none on からだ. */
	bool IsPartTab() const { return Tab > 0; }
	EChaosImpactMyCharaSlot TabSlot() const { return static_cast<EChaosImpactMyCharaSlot>(FMath::Clamp(Tab - 1, 0, TabCount - 2)); }
	FChaosImpactMyCharaPiece& EditedPiece() { return Working.Pieces[Tab - 1]; }
	const FChaosImpactMyCharaPiece& EditedPiece() const { return Working.Pieces[Tab - 1]; }
	/** A slider's range and step (the position's range wider for hair). */
	void GetSliderRange(int32 Slider, float& OutMin, float& OutMax, float& OutStep) const;
	FString SliderText(int32 Slider) const;
	void NudgeSlider(int32 Slider, int32 Steps);
	void PickSlider(int32 Slider, const FVector2D& Point);
	/** The slider's track (where a press or a drag sets it). */
	FBox2D SliderTrack(int32 Slider) const;
	/** The look changed: on the model, unsaved. */
	void Changed();
	/** The look as it is now kept for ひとつもどす (changes of one control close together kept once). */
	void PushUndo(int32 Key);
	/** A drag on the model moving the part (screen design units). */
	void DragPart(const FVector2D& Delta);
	/** The parts' pictures: made a few a frame, kept for the run. */
	void UpdateThumbs();
	static FName ThumbKey(EChaosImpactMyCharaSlot Slot, int32 Choice);
	void ShowOnModel(bool bWithPaint);
	void BeginEdit(int32 Slot);
	void SaveWorking();
	void LeaveEdit();
	void CopySlot(int32 Slot);
	void DeleteSlot(int32 Slot);
	void MoveCursor(int32 Columns, int32 Rows);
	/** Held keys speed up: how many steps this press is worth. */
	int32 Accelerated();
	void Notify(const FString& Text);
	void OpenNaming();
	void FinishNaming();
	void OpenPaint();
	void EnsurePaintLayers();
	void LoadPaint(const TArray<FChaosImpactPaintLayerData>& PaintData);
	TArray<FChaosImpactPaintLayerData> MakePaintData() const;
	/** The camera: where it looks (the whole body, the face, the head or the wrist) and how close. */
	void UpdateCamera(float DeltaSeconds);
	void PaintSlotsPage(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, double Now) const;
	void PaintEditPage(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, double Now) const;
	void PaintDialog(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer) const;
	int32 DialogChoices() const { return Dialog == EDialog::Leave ? 3 : 2; }
	FBox2D DialogRect(int32 Choice) const;

	TWeakObjectPtr<AChaosImpactPlayerController> Controller;
	bool bOpen = false;
	EPage Page = EPage::Slots;
	EDialog Dialog = EDialog::None;
	int32 DialogCursor = 0;
	int32 SlotCursor = 0;
	/** The slot being made (Page Edit). */
	int32 EditSlot = 0;
	int32 Tab = 0;
	/** The body's part the palette colours (からだ). */
	int32 BodyPart = 0;
	/** The control the cursor is on (its id). */
	int32 Cursor = IdCard;
	FChaosImpactMyCharaLook Working;
	bool bDirty = false;
	FChaosImpactNameEntry Naming;
	FString NoticeText;
	double NoticeAt = -100.0;
	double OpenedAt = 0.0;
	double LastAdjustAt = 0.0;
	int32 AdjustRun = 0;
	bool bStickHeld[2] = {false, false};
	double NextStickRepeatAt = 0.0;
	/** What the mouse is dragging: the model, a slider (IdSlider + n), or nothing. */
	int32 Dragging = 0;
	/** The control under the mouse (lit), and whether the cursor is being moved by keys or a controller (then it shows). */
	int32 Hover = 0;
	bool bKeyNav = false;
	/** On a part's tab: a drag on the model moves the part (else it turns the camera). */
	bool bMovePart = true;
	TArray<FChaosImpactMyCharaLook> UndoLooks;
	TMap<int32, FVector2D> Fingers;
	int32 FirstFinger = INDEX_NONE;
	bool bPinching = false;
	/** (A pinch is one step back as a whole: its own changes are not kept one by one.) */
	bool bQuietUndo = false;
	float PinchStartDistance = 1.0f;
	float PinchStartAngle = 0.0f;
	float PinchStartSize = 1.0f;
	float PinchStartTurn = 0.0f;
	float PinchStartZoom = 1.0f;
	int32 LastUndoKey = 0;
	double LastUndoAt = -100.0;
	FVector2D LastMouse = FVector2D::ZeroVector;
	/** The camera: its turn (90 in front), how close, and the stick's turn and zoom now. */
	float ViewYaw = 90.0f;
	float ViewZoom = 1.0f;
	float StickTurn = 0.0f;
	float StickZoom = 0.0f;
	FVector FocusNow = FVector::ZeroVector;
	float RadiusNow = 0.0f;
	bool bFocusSet = false;
	FVector BodyFocus = FVector::ZeroVector;
	float BodyRadius = 100.0f;
	float BodyHeight = 180.0f;
	int32 Frame = 0;

	UPROPERTY(Transient)
	TObjectPtr<AChaosImpactCharacterPreview> Preview;
	UPROPERTY(Transient)
	TObjectPtr<UChaosImpactPaintStudio> Studio;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UChaosImpactPaintLayer>> PaintLayers;
	FSlateBrush PreviewBrush;

	// The parts' pictures (each part alone on a grey card, filmed once).
	UPROPERTY(Transient)
	TObjectPtr<AActor> ThumbRig;
	UPROPERTY(Transient)
	TObjectPtr<USceneCaptureComponent2D> ThumbCamera;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> ThumbMesh;
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> ThumbTarget;
	/** Each part's picture, copied off the filming (solid: the filming leaves its alpha empty). */
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UTexture2D>> Thumbs;
	TMap<FName, FSlateBrush> ThumbBrushes;
};

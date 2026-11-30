#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactBodyPaint.h"
#include "InputCoreTypes.h"
#include "Styling/SlateBrush.h"
#include "UObject/Object.h"
#include "ChaosImpactPaintStudio.generated.h"

class AChaosImpactCharacterPreview;
class UTexture2D;
namespace ChaosImpactPaint { struct FPainter; }
class AChaosImpactPlayerController;
class FSlateWindowElementList;
class UChaosImpactPaintLayer;
struct FAnalogInputEvent;
struct FGeometry;
struct FKeyEvent;

/**
 * ペイント (カラーエディットの中): drawing freely on the character itself. The model large in the middle, held still,
 * the camera going round it (turned, slid and brought close); on the left the tools (ペン, 消しゴム, バケツ, スポイト),
 * the brush's size, edge and strength, 左右対称, もどす / やりなおす; on the right the colours. A mouse, the keys and a
 * controller (a cursor on the left stick) all work it the same way.
 */
UCLASS()
class UChaosImpactPaintStudio : public UObject
{
	GENERATED_BODY()
public:
	enum class ETool : uint8 { Pen, Eraser, Fill, Picker };
	enum class EResult : uint8 { None, Done, Cancelled };
	static constexpr int32 ToolCount = 4;

	/** StartYaw: the model's facing on the カラーエディット (the camera starts from where it was seen). */
	void Open(AChaosImpactPlayerController* InController, AChaosImpactCharacterPreview* InPreview, const TArray<UChaosImpactPaintLayer*>& InLayers,
		const FColor& StartColour, float StartYaw);
	bool IsOpen() const { return bOpen; }
	/** Once, after it has closed: Done (the pictures as drawn) or Cancelled (put back as they were). */
	EResult ConsumeResult();
	/** Something was drawn, rubbed out or taken back since it opened. */
	bool HasChanges() const { return bChanged; }
	void Tick(float DeltaSeconds);
	AChaosImpactCharacterPreview* GetPreviewForTests() const { return Preview; }
	int32 Paint(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer) const;
	bool HandleKeyDown(const FKeyEvent& Event);
	bool HandleKeyUp(const FKeyEvent& Event);
	bool HandleAnalog(const FAnalogInputEvent& Event);
	void HandleMouseDown(const FVector2D& Point, const FKey& Button, bool bAlt);
	void HandleMouseUp(const FVector2D& Point, const FKey& Button);
	/** The camera's turn round the model (tests). */
	float GetViewYaw() const { return ViewYaw; }
	void HandleMouseMove(const FVector2D& Point);
	void HandleWheel(const FVector2D& Point, float Delta, bool bCtrl);
	/**
	 * スマホ版: fingers (each by its own number). One on the model draws; one off it turns the view; two pinch and slide it.
	 * Drawing and moving the view never happen together (see the cpp).
	 */
	void TouchStart(int32 Finger, const FVector2D& Point);
	void TouchMove(int32 Finger, const FVector2D& Point);
	void TouchEnd(int32 Finger, const FVector2D& Point);
	bool IsDrawing() const { return bPenDown; }
	/** Something drawn can be taken back (tests). */
	bool CanUndoForTests() const { return Surface.CanUndo(); }

	// For tests and the screen's own buttons.
	void SetTool(ETool InTool);
	ETool GetTool() const { return Tool; }
	FChaosImpactBrush& GetBrush() { return Brush; }
	void SetColour(const FColor& Colour, bool bRemember = true);
	/** The colours as on the カラーエディット: the palette, or (こまかく) the hue ring round its square with H S B / R G B. */
	void SetFine(bool bInFine) { bFine = bInFine; }
	bool IsFine() const { return bFine; }
	void ToggleFine();
	/** A stroke from one point of the view to another (design space), as a drag with the tool would draw it. */
	void DrawLine(const FVector2D& From, const FVector2D& To);
	/** The tool used once at a point of the view (a dab, a fill, a colour picked). */
	void ClickView(const FVector2D& Point);
	void Undo();
	void Redo();
	void ClearAll();
	/** Closes: bKeep, the pictures as drawn; otherwise put back as they were when it opened. */
	void Finish(bool bKeep);
	void SetView(float Yaw, float Pitch, float Zoom, const FVector2D& Pan = FVector2D::ZeroVector);
	void ResetView();
	bool CanPaint() const { return Surface.IsBuilt(); }
	/** The view's box on the screen (1600 x 900 design space). */
	static FBox2D GetViewRect();
	/** The middle of the model on the screen (for tests). */
	FVector2D GetModelCentreOnScreen() const;
	/** The brush's size on its 0..1 slider and back (world units). */
	static float SizeToRadius(float Amount);
	static float RadiusToSize(float Radius);
	/** The colours' controls on the screen (design space): the wheel's middle, the square in it, a point on the hue ring,
	 * a slider (0..5: H S B R G B) and the two tabs (パレット / こまかく). */
	static FVector2D WheelCentre();
	static FBox2D SquareRect();
	static FVector2D RingPoint(float Hue);
	static FBox2D ColourSliderRect(int32 Slider);
	static FBox2D TabRect(bool bFineTab);

	/**
	 * ペンの形 (2026-11-23, the user): the brush's card opens a panel: the tip's shape (〇 □ △ ◇ ☆ ♡, or a picture to stamp),
	 * its turn and its width to height; the pictures (PC: chosen from the computer's files) kept in Saved/Stamps.
	 */
	void SetShapePanel(bool bInOpen);
	bool IsShapePanelOpen() const { return bShapePanel; }
	void SetShape(EChaosImpactPenShape Shape);
	/** A picture to stamp with (tests; the panel's files). */
	void UseStamp(const TSharedPtr<FChaosImpactStamp>& Stamp);
	static FBox2D BrushCardRect();
	static FBox2D ShapePanelRect();
	static FBox2D ShapeRect(int32 Index);
	static FBox2D ShapeSliderTrack(int32 Index);
	static FBox2D StampFileRect();
	static FBox2D StampRect(int32 Index);
	static FBox2D ShapeCloseRect();
	static constexpr int32 MaxStampsShown = 8;

	/**
	 * スマホコントローラー (2026-11-23, the user): a phone draws on the model as seen on it. The view's picture (as the screen
	 * shows it), and the phone's pen, view and controls brought in (where on the view, 0..1 each way).
	 */
	class UTexture* GetViewPicture() const;
	/** Phase: 0 down, 1 moved, 2 up, 3 called off (a second finger came: the stroke taken back). */
	void RemotePen(int32 Phase, const FVector2D& ViewUV);
	/** The view turned (degrees), brought closer (times) and slid (in the view's own sizes). */
	void RemoteView(float TurnYaw, float TurnPitch, float ZoomBy, const FVector2D& SlideBy);
	float GetBrushAmount(int32 Slider) const { return GetSlider(Slider); }
	void SetBrushAmount(int32 Slider, float Amount) { SetSlider(Slider, Amount); }
	bool CanUndo() const { return Surface.CanUndo(); }
	bool CanRedo() const { return Surface.CanRedo(); }
	bool IsBusyWithMenu() const { return bLeaveMenu || bShapePanel; }

private:
	/** What is at a point: 1 the view, 100 + n a tool, 200 + n a slider, 300 左右対称, 400 + n a button, 500 + n 完了 / やめる,
	 * 600 + n a palette colour, 700 the square, 701 the hue ring, 710 + n a colour slider (H S B R G B), 720 パレット / 721 こまかく,
	 * 800 + n a recent colour, 900 + n the leaving menu's choices. */
	int32 HitTest(const FVector2D& Point) const;
	void Press(const FVector2D& Point, bool bAlt);
	void Release();
	void DragTo(const FVector2D& Point);
	void PaintAlong(const FVector2D& From, const FVector2D& To, bool bFirst);
	bool HitAt(const FVector2D& Point, FChaosImpactPaintSurface::FHit& OutHit, FVector& OutDirection) const;
	bool ToPicture(const FVector2D& Point, FVector2D& OutUV) const;
	void PickAt(const FVector2D& Point);
	void SetSlider(int32 Slider, float Amount);
	float GetSlider(int32 Slider) const;
	void PickSquare(const FVector2D& Point);
	void PickRing(const FVector2D& Point);
	void PickColourSlider(int32 Slider, const FVector2D& Point);
	/** A colour control nudged (the controller's d-pad, the wheel): Steps of a degree, a per cent or one of 255. */
	void NudgeColour(int32 Control, int32 Columns, int32 Rows);
	/** Held keys speed up: how many steps this press is worth. */
	int32 Accelerated();
	void ApplyHSB();
	/** The colour made from the controls: into the colours to keep in 最近 (on letting go, or when it is first used). */
	void KeepColourLater() { bKeepColour = true; }
	void KeepColourNow();
	bool IsColourControl(int32 Hit) const { return Hit == 700 || Hit == 701 || (Hit >= 710 && Hit < 716); }
	void SyncHSB();
	void ApplyView();
	void Notify(const FString& Text);
	void Button(int32 Index);
	void CycleTool(int32 Direction);
	void OpenLeaveMenu();
	void ChooseLeave(int32 Choice);
	/** Where the brush reaches on screen round the cursor (its outline's radius in design units; 0 off the model). */
	void UpdateCursorRing();
	const TArray<UChaosImpactPaintLayer*>& LiveLayers() const { return Layers; }

	// Layout (1600 x 900 design space).
	static FBox2D ToolRect(int32 Index);
	static FBox2D SliderTrack(int32 Index);
	static FBox2D MirrorRect();
	static FBox2D ButtonRect(int32 Index);
	static FBox2D FinishRect(int32 Index);
	static FBox2D SwatchRect(int32 Index);
	static FBox2D RecentRect(int32 Index);
	static FBox2D LeaveRect(int32 Index);

	TWeakObjectPtr<AChaosImpactPlayerController> Controller;
	UPROPERTY(Transient)
	TObjectPtr<AChaosImpactCharacterPreview> Preview;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UChaosImpactPaintLayer>> LayerObjects;
	TArray<UChaosImpactPaintLayer*> Layers;
	/** The pictures as they were when it opened (やめる puts them back). */
	TArray<TArray<FColor>> Before;
	FChaosImpactPaintSurface Surface;
	FSlateBrush PictureBrush;
	bool bOpen = false;
	EResult Result = EResult::None;
	bool bChanged = false;
	double OpenedAt = 0.0;

	ETool Tool = ETool::Pen;
	/** スポイト goes back to the tool it was picked up from. */
	ETool ToolBeforePicker = ETool::Pen;
	FChaosImpactBrush Brush;
	float EditHue = 0.0f;
	float EditSaturation = 1.0f;
	float EditBrightness = 1.0f;
	/** こまかく (the ring, the square and the sliders) rather than the palette. */
	bool bFine = false;
	bool bKeepColour = false;
	double LastAdjustAt = 0.0;
	int32 AdjustRun = 0;

	// The view.
	float ViewYaw = 90.0f;
	float ViewPitch = 8.0f;
	float ViewZoom = 1.0f;
	FVector2D ViewPan = FVector2D::ZeroVector;
	float StartYaw = 90.0f;

	// The pointer: the mouse, or the controller's cursor.
	FVector2D Cursor = FVector2D(752.0, 468.0);
	bool bPadCursor = false;
	bool bPenDown = false;
	FVector2D LastPaintPoint = FVector2D::ZeroVector;
	/** What a press is dragging (a slider, the square, the hue bar; INDEX_NONE none). */
	int32 Dragging = INDEX_NONE;
	bool bTurning = false;
	bool bSliding = false;
	FVector2D LastMouse = FVector2D::ZeroVector;
	float CursorRing = 0.0f;
	bool bCursorOnModel = false;
	FVector2D MirrorCursor = FVector2D::ZeroVector;
	bool bMirrorCursorShown = false;
	FVector2D LeftStick = FVector2D::ZeroVector;
	FVector2D RightStick = FVector2D::ZeroVector;
	float ZoomIn = 0.0f;
	float ZoomOut = 0.0f;
	bool bPadA = false;

	/** スマホ版: the fingers down, and what the first one is doing. */
	enum class ETouchMode : uint8 { None, Draw, Tap, Turn, Controls, Pinch, Spent };
	TMap<int32, FVector2D> Fingers;
	ETouchMode TouchMode = ETouchMode::None;
	int32 TouchFinger = INDEX_NONE;
	FVector2D TouchFrom = FVector2D::ZeroVector;
	double TouchStartedAt = 0.0;
	float PinchDistance = 1.0f;
	FVector2D PinchMiddle = FVector2D::ZeroVector;
	float PinchZoom = 1.0f;
	FVector2D PinchPan = FVector2D::ZeroVector;
	int32 PaintPhone(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer) const;

	bool bShapePanel = false;
	/** The pictures in Saved/Stamps (newest first) and their small pictures; which is in use. */
	TArray<TSharedPtr<FChaosImpactStamp>> Stamps;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTexture2D>> StampTextures;
	TArray<FSlateBrush> StampBrushes;
	int32 StampChoice = INDEX_NONE;
	void LoadStamps();
	void ChooseStampFile();
	void PickStamp(int32 Index);
	/** The turn (0..1 of a round) and the width to height (0..1, even in the middle) as on their sliders. */
	void SetShapeSlider(int32 Slider, float Amount);
	float GetShapeSlider(int32 Slider) const;
	void PaintShapePanel(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, int32 Hover) const;
	/** A tip drawn on the screen as it paints (its shape, turn and stretch; a stamp's picture). */
	void PaintTip(const ChaosImpactPaint::FPainter& P, const FVector2D& Centre, float Radius, EChaosImpactPenShape Shape,
		const FLinearColor& Colour, bool bWithTurn) const;

	bool bLeaveMenu = false;
	int32 LeaveChoice = 0;
	bool bCancelArmed = false;
	FString NoticeText;
	double NoticeAt = -100.0;
};

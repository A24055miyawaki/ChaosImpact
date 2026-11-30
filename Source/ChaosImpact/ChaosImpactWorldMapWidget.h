#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ChaosImpactWorldMapWidget.generated.h"

class AChaosImpactWorldMap;

/**
 * The world map's HUD, painted like the battle HUD (shards, outlined letters): the map's name and how much of it is
 * cleared, the card of the stage the player stands on (its number, name, region, a line about it, what the confirm
 * button does), the call-out while the fog clears, and the controls.
 */
UCLASS()
class CHAOSIMPACT_API UChaosImpactWorldMapWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetMap(AChaosImpactWorldMap* InMap);
	void SetCardNode(const int32 Node) { CardNode = Node; }
	/** The HUD's scale on a screen this big (its own units). */
	static float HudScale(const FVector2D& Size);
	/** スマホ版: where the stage's card stands (top right, out of the thumbs' way; a tap on it plays the stage). */
	static FBox2D PhoneCardRect(const FVector2D& Size);
	static float PhoneCardAnchorY(const FVector2D& Size);
	/** スマホ版: the button for the whole map (and back), under the map's name. */
	static FBox2D PhoneOverviewRect(const FVector2D& Size);
	/** スマホ版: the course select's button, under the whole map's. */
	static FBox2D PhoneCourseRect(const FVector2D& Size);
	/** The course select's parts on the screen (for the mouse and a finger): a stage's card, the world arrows (-1, 1), back. */
	static FBox2D CourseCardRect(const FVector2D& Size, int32 Index);
	static FBox2D CourseArrowRect(const FVector2D& Size, int32 Direction);
	static FBox2D CourseBackRect(const FVector2D& Size);
	/** The difficulty picker's cards (0 簡単 - 3 カオス). */
	static FBox2D DifficultyCardRect(const FVector2D& Size, int32 Mode);

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	int32 PaintCourse(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 BaseLayer) const;
	int32 PaintDifficultyPick(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 BaseLayer) const;
	/** The course select's pictures: 0 unused, 1-6 each world whole (W), 7-36 each stage close up (S1-S30). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UTexture2D>> CourseTextures;
	TArray<FSlateBrush> CourseBrushes;
	TWeakObjectPtr<AChaosImpactWorldMap> Map;
	int32 CardNode = 0;
};

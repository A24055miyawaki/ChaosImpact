// The title screen's arrival (2026-11-26, the user: 案1 + 案3 + 案4, the effects bold, quality high). Ends on the title as it
// always was (the logo, PRESS START, the demo behind): in the dark a ball flies across the front, turning, and lands on
// the logo's own ball; as it lands the dark splits open (the blue and red slabs running in, the camera pulling back) and
// the logo comes down; then it lives while it waits (its glow breathing, embers and ice drifting).
#pragma once

#include "CoreMinimal.h"

class FSlateWindowElementList;
struct FGeometry;
struct FSlateBrush;

namespace ChaosImpactTitleIntro
{
	/** When things happen, in seconds from the title showing. */
	inline constexpr float BallStart = 0.32f;
	inline constexpr float ImpactAt = 1.12f;
	inline constexpr float PromptAt = 1.75f;
	/** All settled: a press before this skips to here (and does not start the game). */
	inline constexpr float SettledAt = 2.5f;

	/** How far open the dark is (0 shut, 1 open: the slabs where they always stand). */
	float GetOpen(float Time);

	struct FLook
	{
		const FSlateBrush* Logo = nullptr;
		/** The logo's shape in white, and its soft glow (TitleLogoWhite.png / TitleLogoGlow.png, Content/UI). */
		const FSlateBrush* White = nullptr;
		const FSlateBrush* Glow = nullptr;
		FVector2D LogoAt = FVector2D(800.0, 408.0);
		float Width = 1080.0f;
		bool bUpright = false;
		bool bTouch = false;
	};

	/** Everything over the backdrop: the ball, the logo and its effects, PRESS START. Returns the next free layer. */
	int32 Paint(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time, const FLook& Look);

	/** The slabs' edges shedding ice and embers as they run in, and the seam's light (over the backdrop, under the logo). */
	void PaintOpening(const FGeometry& Design, FSlateWindowElementList& Elements, int32 Layer, float Time);

	/** Each moment's own sound, once, as the time passes it (From exclusive, To inclusive). */
	void PlaySounds(const class UObject* WorldContext, float From, float To);
}

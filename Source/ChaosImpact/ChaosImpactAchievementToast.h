// A 実績's notice on its own (2026-11-26, ドパガキ): top right over whatever is on screen, the moment it is earned,
// kept through a change of level (the skipped opening goes straight on to the world map).
#pragma once

#include "CoreMinimal.h"

namespace ChaosImpactAchievementToast
{
	/** Shows the card for this 実績 (with its sound) for a few seconds. */
	CHAOSIMPACT_API void Show(const UWorld* World, FName Id);
	/** Seconds the last one has been on screen (negative: none). */
	CHAOSIMPACT_API double GetShownAge();
}

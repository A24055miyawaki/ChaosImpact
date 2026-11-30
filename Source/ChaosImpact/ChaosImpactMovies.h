// ムービーモード (2026-11-26, the user: the アドベンチャー's opening and scenes, to watch again): what can be watched, whether
// it has been seen (or the file has got that far), and how each is played: the opening's own level, or the boss stage with
// its room started at once and only its scene played (CIMovie=<id>), back to the movie list after.
#pragma once

#include "CoreMinimal.h"

class UWorld;

namespace ChaosImpactMovies
{
	enum class EMovie : uint8 { Opening, SimaeArrival, SimaeAfter, PresidentArrival, Ending, Count };

	CHAOSIMPACT_API const TCHAR* GetTitle(EMovie Movie);
	CHAOSIMPACT_API const TCHAR* GetBlurb(EMovie Movie);
	/** Its picture on the list (under Content). */
	CHAOSIMPACT_API FString GetPicture(EMovie Movie);
	/** Seen in the アドベンチャー (or the file got past it). */
	CHAOSIMPACT_API bool IsOpen(EMovie Movie);
	/** The アドベンチャー played it: kept for the list. */
	CHAOSIMPACT_API void NoteSeen(EMovie Movie);
	/** The movie this world plays (INDEX_NONE: not a movie). */
	CHAOSIMPACT_API int32 GetWorldMovie(const UWorld* World);
	inline bool IsMovieWorld(const UWorld* World) { return GetWorldMovie(World) >= 0; }
}

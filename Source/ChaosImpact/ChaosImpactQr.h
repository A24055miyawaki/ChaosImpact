#pragma once

#include "CoreMinimal.h"

/**
 * A QR code (ISO/IEC 18004) of a short text, for the スマホコントローラー's address on the screen (2026-11-23). Byte mode,
 * error correction M, the smallest version (1 to 10) that holds it, the mask that reads best. Modules: true is dark.
 */
namespace ChaosImpactQr
{
	struct FCode
	{
		int32 Size = 0;
		TArray<bool> Modules;
		bool IsDark(const int32 X, const int32 Y) const { return X >= 0 && Y >= 0 && X < Size && Y < Size && Modules[Y * Size + X]; }
	};

	/** False when the text is too long for version 10 (about 210 bytes). */
	CHAOSIMPACT_API bool Encode(const FString& Text, FCode& Out);
}

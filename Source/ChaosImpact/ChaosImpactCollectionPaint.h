// コレクション's pictures (2026-11-25, Docs/コレクション企画.md): 熟練度 as five stars (silver, gold laid over them from Lv6,
// all prismatic and glittering at Lv10), and the square player icons (a character's face or a ball) in their frames.
#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactPaint.h"

struct FSlateBrush;

namespace ChaosImpactCollectionPaint
{
	/** One star: 0 empty, 1 silver, 2 gold, 3 prismatic (Lv10). Phase: where it is in the shimmer (each star its own). */
	CHAOSIMPACT_API void PaintStar(const ChaosImpactPaint::FPainter& P, const FVector2D& Center, float Radius, int32 Kind, float Time,
		float Phase = 0.0f);
	/** 熟練度 Lv1..10 as five stars from Left (their centres Size apart, Size high); Lv10 glows and glitters. */
	CHAOSIMPACT_API void PaintMasteryStars(const ChaosImpactPaint::FPainter& P, const FVector2D& Left, float Size, int32 Level, float Time);
	/** How wide PaintMasteryStars draws at Size. */
	inline float MasteryStarsWidth(const float Size) { return Size * 5.0f; }

	/** A player icon's frame: 0 none, 1 銅, 2 銀, 3 金, 4 カオス. */
	enum class EIconKind : uint8 { Character, Ball, Fusion };
	struct FIcon
	{
		EIconKind Kind = EIconKind::Character;
		/** The character's roster index, the ball's type, or the 合体ボール's number (ChaosImpactFusion::GetFusionIndex). */
		int32 Index = 0;
		int32 Frame = 0;
		/** Packed as sent online (kind, index, frame) and back. */
		uint16 Pack() const { return static_cast<uint16>((static_cast<int32>(Kind) << 12) | ((Index & 0xFF) << 4) | (Frame & 0xF)); }
		static FIcon Unpack(uint16 Value);
	};
	/** A square icon in Box (its frame round it), as the menus and cards show it. */
	CHAOSIMPACT_API void PaintIcon(const ChaosImpactPaint::FPainter& P, const FBox2D& Box, const FIcon& Icon, float Time, bool bLocked = false);
	/** The frame an icon can have now: characters by 熟練度, balls by how often they were thrown. */
	CHAOSIMPACT_API int32 GetUnlockedFrame(const FIcon& Icon);
	/** 合体ボール: throws for its frames (1 for the plain one, then ブロンズ / シルバー / ゴールド). */
	inline constexpr int32 FusionFrameThrows[4] = {1, 10, 30, 100};
	/** A 合体ボール's two kinds drawn as one picture (the one that flies big, the one riding along on it). */
	CHAOSIMPACT_API void PaintFusionBall(const ChaosImpactPaint::FPainter& P, const FVector2D& Center, float Radius, int32 Fusion, float Time);
	CHAOSIMPACT_API const TCHAR* GetFrameName(int32 Frame);

	/** A picture under Content (e.g. ChaosImpact/Backgrounds/VS_1.jpg), loaded once; null when there is none. */
	CHAOSIMPACT_API const FSlateBrush* GetPicture(const FString& ContentPath);
	/** A character's square picture (Content/ChaosImpact/Icons/Char_<n>.png), or null while there is none. */
	CHAOSIMPACT_API const FSlateBrush* GetCharacterPicture(int32 Character);
}

// プロフィールカード (2026-11-25, Docs/コレクション企画.md): a player's card, made in マイルーム and shown online (the 1v1
// opponent card, the 合言葉 lobby, the match's opening and results, the ranking and the history).
#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactProfileCard.generated.h"

class FJsonObject;

USTRUCT()
struct FChaosImpactProfileCard
{
	GENERATED_BODY()

	/** Filled in (an empty card is not shown). */
	UPROPERTY() bool bValid = false;
	UPROPERTY() FString Name;
	/** ChaosImpactCollectionPaint::FIcon packed. */
	UPROPERTY() uint16 Icon = 0;
	/** A 実績 earned, as the title under the name (none: empty). */
	UPROPERTY() FName Title;
	/** Up to three 実績 shown on it. */
	UPROPERTY() TArray<FName> Showcase;
	/** The favourite character (roster index) and its 熟練度. */
	UPROPERTY() uint8 Favorite = 0;
	UPROPERTY() uint8 FavoriteLevel = 1;
	UPROPERTY() uint8 Background = 0;
	UPROPERTY() int32 Matches = 0;
	UPROPERTY() int32 Wins = 0;
	UPROPERTY() int32 Knockouts = 0;
	UPROPERTY() int32 Achievements = 0;

	/** As the relay keeps it (JSON), and back. */
	TSharedPtr<FJsonObject> ToJson() const;
	static FChaosImpactProfileCard FromJson(const TSharedPtr<FJsonObject>& Json);
	bool operator==(const FChaosImpactProfileCard& Other) const;
};

namespace ChaosImpactProfileCard
{
	/** This player's ニックネーム (empty when none has been chosen yet). */
	CHAOSIMPACT_API FString GetOwnName(const UObject* WorldContext);
	/** This PC's card as set in マイルーム, under Name. */
	CHAOSIMPACT_API FChaosImpactProfileCard MakeOwn(const FString& Name);
	/**
	 * The card backgrounds (2026-11-25: collected): 0-5 drawn (ナイト…カオス), 6-11 the VS stages' pictures, 12-15 the 1v1
	 * stages', 16-45 アドベンチャー's 30 stages, 46-51 its six world maps. Their names, whether this PC has opened each (and
	 * how it is opened), the part of the list each is in (0 基本, 1 VSステージ, 2 アドベンチャー, 3 ワールド).
	 */
	inline constexpr int32 DrawnBackgrounds = 6;
	inline constexpr int32 VersusBackgrounds = 10;
	/** (The stages that have a background: the first six 8-player stages and the first four 1v1 stages. The list's order
	 *  is saved with each card, so stages added later do not move it.) */
	inline constexpr int32 VersusStageBackgrounds = 6;
	inline constexpr int32 AdventureBackgrounds = 30;
	inline constexpr int32 WorldBackgrounds = 6;
	/** (2026-11-25) 特別: given by a 実績 each (the reward); ショップ: bought with coins. */
	inline constexpr int32 SpecialBackgrounds = 6;
	inline constexpr int32 ShopBackgrounds = 24;
	inline constexpr int32 FirstSpecialBackground = DrawnBackgrounds + VersusBackgrounds + AdventureBackgrounds + WorldBackgrounds;
	inline constexpr int32 FirstShopBackground = FirstSpecialBackground + SpecialBackgrounds;
	inline constexpr int32 BackgroundCount = FirstShopBackground + ShopBackgrounds;
	inline constexpr int32 BackgroundSections = 6;
	/** The 実績 that gives a 特別 background (NAME_None for the others). */
	CHAOSIMPACT_API FName GetRewardAchievement(int32 Background);
	CHAOSIMPACT_API int32 GetBackgroundSection(int32 Background);
	CHAOSIMPACT_API const TCHAR* GetBackgroundSectionName(int32 Section);
	CHAOSIMPACT_API FString GetBackgroundName(int32 Background);
	/** The picture of a stage background (null for the drawn ones). */
	CHAOSIMPACT_API const FSlateBrush* GetBackgroundPicture(int32 Background);
	/** A background alone in Box (the 背景 list's tiles). */
	CHAOSIMPACT_API void PaintBackgroundTile(const ChaosImpactPaint::FPainter& P, const FBox2D& Box, int32 Background, float Time);
	/** A background filling Box as the card shows it (cut to its shape, darker on the left): name plates. */
	CHAOSIMPACT_API void PaintBackgroundArea(const ChaosImpactPaint::FPainter& P, const FBox2D& Box, int32 Background, float Time);
	CHAOSIMPACT_API bool IsBackgroundUnlocked(int32 Background);
	CHAOSIMPACT_API FString GetBackgroundHint(int32 Background);
	/** The card itself in Box (2 : 1 reads best); bSmall: a compact one (lobby rows, the results). */
	CHAOSIMPACT_API void Paint(const ChaosImpactPaint::FPainter& P, const FBox2D& Box, const FChaosImpactProfileCard& Card, float Time);
	/** A 実績 as a medal (its tier's metal, a star when earned). */
	CHAOSIMPACT_API void PaintMedal(const ChaosImpactPaint::FPainter& P, const FVector2D& Center, float Radius, int32 Tier, bool bEarned, float Time);
}

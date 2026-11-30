// マイルームのショップ (2026-11-25, the user: コイン＋ショップ): coins come from matches, アドベンチャー stages and 実績; they buy
// card backgrounds and 称号 that are only sold here. Never real money.
#pragma once

#include "CoreMinimal.h"

namespace ChaosImpactShop
{
	enum class EKind : uint8 { Background, Title };

	struct FItem
	{
		FName Id;
		EKind Kind = EKind::Background;
		/** A background's number (ChaosImpactProfileCard), or INDEX_NONE for a title. */
		int32 Background = INDEX_NONE;
		/** A title's words (as shown on the card). */
		const TCHAR* Title = TEXT("");
		int32 Price = 0;
	};

	/** Everything sold, backgrounds first. */
	CHAOSIMPACT_API const TArray<FItem>& GetItems();
	CHAOSIMPACT_API const FItem* FindItem(FName Id);
	/** The item selling this background (null: not a shop background). */
	CHAOSIMPACT_API const FItem* FindBackgroundItem(int32 Background);
	CHAOSIMPACT_API bool IsOwned(FName Id);
	/** Pays its price and keeps it; false when it is had already or the coins are short. */
	CHAOSIMPACT_API bool Buy(FName Id);
	CHAOSIMPACT_API int64 GetCoins();

	/** What earns coins. */
	inline constexpr int32 CoinsPerMatch = 20;
	inline constexpr int32 CoinsPerWin = 15;
	inline constexpr int32 CoinsPerKnockout = 2;
	inline constexpr int32 CoinsPerStage = 25;
	inline constexpr int32 CoinsFirstStage = 75;
	/** (2026-11-25 balance: there are some 250 実績; so they help, not flood.) */
	inline constexpr int32 CoinsPerAchievement[3] = {20, 60, 150};
}

#include "ChaosImpactShop.h"

#include "ChaosImpactProfileCard.h"
#include "ChaosImpactRecords.h"

namespace ChaosImpactShop
{
	const TArray<FItem>& GetItems()
	{
		static TArray<FItem> Items;
		if (!Items.IsEmpty())
		{
			return Items;
		}
		// The shop's backgrounds (ChaosImpactProfileCard's last part), cheap to dear.
		// (2026-11-25 balance: a few matches buy the first; the dearest are long goals.)
		static const int32 BackgroundPrices[ChaosImpactProfileCard::ShopBackgrounds] = {300, 300, 400, 600, 300, 500, 900, 900, 1200, 1800,
			600, 1000, 1000, 1500, 1500, 1000, 700, 1200, 400, 600, 700, 2000, 1200, 3000};
		for (int32 Index = 0; Index < ChaosImpactProfileCard::ShopBackgrounds; ++Index)
		{
			FItem Item;
			Item.Id = FName(*FString::Printf(TEXT("shop_bg_%d"), Index));
			Item.Kind = EKind::Background;
			Item.Background = ChaosImpactProfileCard::FirstShopBackground + Index;
			Item.Price = BackgroundPrices[Index];
			Items.Add(Item);
		}
		// 称号 sold here (the 実績 ones are earned).
		struct FTitle { const TCHAR* Words; int32 Price; };
		static const FTitle Titles[] = {
			{TEXT("初心者です"), 100}, {TEXT("よろしく！"), 100}, {TEXT("ドッジが好き"), 150}, {TEXT("エンジョイ勢"), 200}, {TEXT("ガチ勢"), 200},
			{TEXT("のんびり屋"), 200}, {TEXT("負けず嫌い"), 300}, {TEXT("夜ふかし避球士"), 300}, {TEXT("シマエナガ推し"), 300}, {TEXT("スマイリー推し"), 300},
			{TEXT("ボールは友達"), 500}, {TEXT("合衆国に抗う者"), 800}, {TEXT("伝説になる者"), 1500}, {TEXT("カオスの化身"), 3000},
			{TEXT("ナイスファイト！"), 100}, {TEXT("今日も避球日和"), 200}, {TEXT("カオス見習い"), 300}, {TEXT("ボール職人"), 500},
			{TEXT("コインコレクター"), 1000}, {TEXT("大統領の好敵手"), 2000},
		};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Titles); ++Index)
		{
			FItem Item;
			Item.Id = FName(*FString::Printf(TEXT("shop_title_%d"), Index));
			Item.Kind = EKind::Title;
			Item.Title = Titles[Index].Words;
			Item.Price = Titles[Index].Price;
			Items.Add(Item);
		}
		return Items;
	}

	const FItem* FindItem(const FName Id)
	{
		return GetItems().FindByPredicate([Id](const FItem& Item) { return Item.Id == Id; });
	}

	const FItem* FindBackgroundItem(const int32 Background)
	{
		return GetItems().FindByPredicate([Background](const FItem& Item) { return Item.Kind == EKind::Background && Item.Background == Background; });
	}

	bool IsOwned(const FName Id)
	{
		return ChaosImpactRecords::Get().Bought.Contains(Id);
	}

	int64 GetCoins()
	{
		return ChaosImpactRecords::Get().Coins;
	}

	bool Buy(const FName Id)
	{
		const FItem* Item = FindItem(Id);
		UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
		if (!Item || R.Bought.Contains(Id) || R.Coins < Item->Price)
		{
			return false;
		}
		R.Coins -= Item->Price;
		R.Bought.Add(Id);
		ChaosImpactRecords::Save();
		return true;
	}
}

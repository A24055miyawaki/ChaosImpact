#include "ChaosImpactMovies.h"

#include "ChaosImpactRecords.h"
#include "Engine/World.h"

namespace ChaosImpactMovies
{
	const TCHAR* GetTitle(const EMovie Movie)
	{
		switch (Movie)
		{
		case EMovie::Opening: return TEXT("オープニング");
		case EMovie::SimaeArrival: return TEXT("シマエナガ 襲来");
		case EMovie::SimaeAfter: return TEXT("シマエナガ 撃破");
		case EMovie::PresidentArrival: return TEXT("ドッチ・ボール大統領 登場");
		default: return TEXT("エンディング");
		}
	}

	const TCHAR* GetBlurb(const EMovie Movie)
	{
		switch (Movie)
		{
		case EMovie::Opening: return TEXT("避球が奪われた日");
		case EMovie::SimaeArrival: return TEXT("霧氷の巣に降り立つもの");
		case EMovie::SimaeAfter: return TEXT("戦いのあとの言葉");
		case EMovie::PresidentArrival: return TEXT("ホワイトボールハウスの決戦前夜");
		default: return TEXT("暁 ・ そして避球は");
		}
	}

	FString GetPicture(const EMovie Movie)
	{
		switch (Movie)
		{
		case EMovie::Opening: return TEXT("ChaosImpact/Backgrounds/World_1.jpg");
		case EMovie::SimaeArrival: return TEXT("ChaosImpact/Backgrounds/Adv_10.jpg");
		case EMovie::SimaeAfter: return TEXT("ChaosImpact/Backgrounds/World_2.jpg");
		case EMovie::PresidentArrival: return TEXT("ChaosImpact/Backgrounds/Adv_30.jpg");
		default: return TEXT("ChaosImpact/Backgrounds/World_6.jpg");
		}
	}

	bool IsOpen(const EMovie Movie)
	{
		const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
		if ((R.MoviesSeen >> static_cast<int32>(Movie)) & 1)
		{
			return true;
		}
		// A file that got past it before the list kept them: open too.
		switch (Movie)
		{
		case EMovie::Opening: return R.StagesCleared != 0;
		case EMovie::SimaeArrival:
		case EMovie::SimaeAfter: return ((R.StagesCleared >> 9) & 1) != 0;
		default: return ((R.StagesCleared >> 29) & 1) != 0;
		}
	}

	void NoteSeen(const EMovie Movie)
	{
		UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
		const int32 Bit = 1 << static_cast<int32>(Movie);
		if ((R.MoviesSeen & Bit) == 0)
		{
			R.MoviesSeen |= Bit;
			ChaosImpactRecords::Save();
		}
	}

	int32 GetWorldMovie(const UWorld* World)
	{
		if (!World)
		{
			return INDEX_NONE;
		}
		const FString Value = World->URL.GetOption(TEXT("CIMovie="), nullptr) ? FString(World->URL.GetOption(TEXT("CIMovie="), TEXT(""))) : FString();
		return Value.IsEmpty() ? INDEX_NONE : FMath::Clamp(FCString::Atoi(*Value), 0, static_cast<int32>(EMovie::Count) - 1);
	}
}

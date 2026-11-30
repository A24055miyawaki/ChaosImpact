// コレクション (2026-11-25): the records, 実績 and 熟練度 from a match's results; and a picture of the stars and icons.
#if WITH_DEV_AUTOMATION_TESTS
#include "ChaosImpactFusion.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactCollectionPaint.h"
#include "ChaosImpactProfileCard.h"
#include "ChaosImpactShop.h"
#include "ChaosImpactRecords.h"
#include "ChaosImpactResults.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Widgets/SLeafWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCollectionRecordsTest, "ChaosImpact.Collection.Records",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCollectionRecordsTest::RunTest(const FString&)
{
	ChaosImpactRecords::ResetForTests();
	const auto Match = [](const int32 Character, const int32 Rank, const int32 Knockouts, const int32 Hits)
	{
		FChaosImpactResultsData Data;
		FChaosImpactResultEntry Me;
		Me.Character = Character;
		Me.LocalIndex = 0;
		Me.Rank = Rank;
		Me.Knockouts = Knockouts;
		Me.Hits = Hits;
		FChaosImpactResultEntry Cpu;
		Cpu.Character = ChaosImpactRoster::RoboIndex;
		Cpu.bBot = true;
		Cpu.Rank = Rank == 1 ? 2 : 1;
		Data.Entries = {Me, Cpu};
		return Data;
	};
	ChaosImpactRecords::NoteMatch(Match(ChaosImpactRoster::SmileyIndex, 1, 3, 7), 10.0);
	ChaosImpactRecords::NoteMatch(Match(ChaosImpactRoster::SmileyIndex, 1, 3, 7), 10.0);
	const UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
	TestEqual(TEXT("One match counted once"), R.Matches, static_cast<int64>(1));
	TestEqual(TEXT("A win"), R.Wins, static_cast<int64>(1));
	TestEqual(TEXT("KOs"), R.Knockouts, static_cast<int64>(3));
	TestEqual(TEXT("Hits"), R.Hits, static_cast<int64>(7));
	const FChaosImpactCharacterRecord* Smiley = R.FindCharacter(ChaosImpactRoster::SmileyIndex);
	TestTrue(TEXT("Smiley's record"), Smiley && Smiley->Matches == 1 && Smiley->Wins == 1 && Smiley->Knockouts == 3);
	TestEqual(TEXT("Smiley's experience: match + 3 KO + win"), Smiley ? Smiley->Xp : 0,
		ChaosImpactRecords::XpMatch + 3 * ChaosImpactRecords::XpKnockout + ChaosImpactRecords::XpWin);
	TestFalse(TEXT("The CPU's character is not registered (図鑑: only the ones this player used)"),
		R.FindCharacter(ChaosImpactRoster::RoboIndex) && R.FindCharacter(ChaosImpactRoster::RoboIndex)->bMet);
	TestTrue(TEXT("Smiley, used, is registered"), Smiley && Smiley->bMet);
	TestTrue(TEXT("First win earned 勝者 Ⅰ"), R.HasAchievement(TEXT("win_0")));
	const TArray<FName> New = ChaosImpactRecords::TakeNewlyEarned();
	TestTrue(TEXT("…and is new for the results"), New.Contains(TEXT("win_0")));
	TestTrue(TEXT("…given once"), ChaosImpactRecords::TakeNewlyEarned().IsEmpty());
	for (int32 Game = 0; Game < 4; ++Game)
	{
		ChaosImpactRecords::NoteMatch(Match(ChaosImpactRoster::SmileyIndex, 2, 0, 1), 20.0 + Game);
	}
	TestTrue(TEXT("Smiley used 5 times: スマイリー使い Ⅰ"), R.HasAchievement(TEXT("char_0_0")));
	// Levels and stars.
	TestEqual(TEXT("Lv1 at 0"), ChaosImpactRecords::GetLevel(0), 1);
	TestEqual(TEXT("Lv2 at 50"), ChaosImpactRecords::GetLevel(50), 2);
	TestEqual(TEXT("Lv10 at 3300"), ChaosImpactRecords::GetLevel(3300), 10);
	TestEqual(TEXT("Badge: gold at Lv7"), ChaosImpactRecords::GetBadge(7), 3);
	// Icons pack for sending.
	ChaosImpactCollectionPaint::FIcon Icon;
	Icon.Kind = ChaosImpactCollectionPaint::EIconKind::Ball;
	Icon.Index = static_cast<int32>(EChaosImpactBallType::Fire);
	Icon.Frame = 3;
	const ChaosImpactCollectionPaint::FIcon Back = ChaosImpactCollectionPaint::FIcon::Unpack(Icon.Pack());
	TestTrue(TEXT("An icon survives packing"), Back.Kind == Icon.Kind && Back.Index == Icon.Index && Back.Frame == Icon.Frame);
	TestTrue(TEXT("Hundreds of 実績"), ChaosImpactRecords::GetAchievements().Num() > 100);
	// 熟練度 gone up in a match: kept for the results' notice.
	ChaosImpactRecords::NoteMatch(Match(ChaosImpactRoster::SimaeIndex, 1, 10, 10), 40.0);
	const TArray<FIntPoint> Ups = ChaosImpactRecords::TakeLevelUps();
	TestTrue(TEXT("シマエナガ up to Lv2 (results notice)"), Ups.Num() == 1 && Ups[0].X == ChaosImpactRoster::SimaeIndex && Ups[0].Y == 2);
	// マイキャラ is left out of the collection.
	TestEqual(TEXT("The collection's characters leave マイキャラ out"), ChaosImpactRecords::CharacterCount(), ChaosImpactRoster::Num() - 1);
	// 合体ボール: every pair has a number, both ways round, and counts once thrown.
	TestEqual(TEXT("153 合体ボール"), ChaosImpactFusion::GetFusionCount(), 153);
	const int32 FireWind = ChaosImpactFusion::GetFusionIndex(EChaosImpactBallType::Fire, EChaosImpactBallType::Wind);
	TestEqual(TEXT("…either way round"), ChaosImpactFusion::GetFusionIndex(EChaosImpactBallType::Wind, EChaosImpactBallType::Fire), FireWind);
	EChaosImpactBallType PairA, PairB;
	ChaosImpactFusion::GetFusionPair(FireWind, PairA, PairB);
	TestTrue(TEXT("…and back"), (PairA == EChaosImpactBallType::Fire && PairB == EChaosImpactBallType::Wind) || (PairA == EChaosImpactBallType::Wind && PairB == EChaosImpactBallType::Fire));
	FChaosImpactFusionRecord& Thrown = ChaosImpactRecords::Get().Fusions.AddDefaulted_GetRef();
	Thrown.Id = FireWind;
	Thrown.Thrown = 12;
	TestEqual(TEXT("One 合体ボール found"), ChaosImpactRecords::CountFoundFusions(), 1);
	ChaosImpactCollectionPaint::FIcon FusionIcon;
	FusionIcon.Kind = ChaosImpactCollectionPaint::EIconKind::Fusion;
	FusionIcon.Index = FireWind;
	TestEqual(TEXT("12 throws: the bronze frame"), ChaosImpactCollectionPaint::GetUnlockedFrame(FusionIcon), 1);
	FusionIcon.Index = 152;
	FusionIcon.Frame = 3;
	const ChaosImpactCollectionPaint::FIcon FusionBack = ChaosImpactCollectionPaint::FIcon::Unpack(FusionIcon.Pack());
	TestTrue(TEXT("A 合体ボール icon survives packing"), FusionBack.Kind == FusionIcon.Kind && FusionBack.Index == 152 && FusionBack.Frame == 3);
	// プロフィール背景: a VS stage played opens its picture; an アドベンチャー stage cleared, its own; the worn one is kept for the card.
	UChaosImpactRecordSave& W = ChaosImpactRecords::Get();
	W.StagePlays.SetNum(10);
	W.StagePlays[1] = 2;
	W.StagesCleared |= 1 | (1 << 2);
	W.CardBackground = ChaosImpactProfileCard::DrawnBackgrounds + 1;
	TestTrue(TEXT("VS stage 2's picture is open"), ChaosImpactProfileCard::IsBackgroundUnlocked(ChaosImpactProfileCard::DrawnBackgrounds + 1));
	TestFalse(TEXT("…stage 3's is not"), ChaosImpactProfileCard::IsBackgroundUnlocked(ChaosImpactProfileCard::DrawnBackgrounds + 2));
	TestTrue(TEXT("1-1's picture is open"), ChaosImpactProfileCard::IsBackgroundUnlocked(ChaosImpactProfileCard::DrawnBackgrounds + ChaosImpactProfileCard::VersusBackgrounds));
	TestTrue(TEXT("A stage background has its picture"), ChaosImpactProfileCard::GetBackgroundPicture(ChaosImpactProfileCard::DrawnBackgrounds) != nullptr);
	TestEqual(TEXT("82 backgrounds"), ChaosImpactProfileCard::BackgroundCount, 82);
	// What all the 実績 pay, and what all the shop costs (for balancing).
	int64 AchievementCoins = 0;
	for (const FChaosImpactAchievement& A : ChaosImpactRecords::GetAchievements())
	{
		AchievementCoins += ChaosImpactShop::CoinsPerAchievement[FMath::Clamp(A.Tier, 0, 2)];
	}
	int64 ShopTotal = 0;
	for (const ChaosImpactShop::FItem& Item : ChaosImpactShop::GetItems())
	{
		ShopTotal += Item.Price;
	}
	UE_LOG(LogTemp, Display, TEXT("COINBALANCE achievements %d pay %lld coins; shop %d items cost %lld"), ChaosImpactRecords::GetAchievements().Num(),
		AchievementCoins, ChaosImpactShop::GetItems().Num(), ShopTotal);
	// ショップ: coins from matches, a purchase, its title's words.
	TestTrue(TEXT("Matches earned coins"), W.Coins > 0);
	W.Coins = 1000;
	TestTrue(TEXT("A title is bought"), ChaosImpactShop::Buy(TEXT("shop_title_3")));
	TestEqual(TEXT("…for its price"), W.Coins, static_cast<int64>(800));
	TestFalse(TEXT("…not twice"), ChaosImpactShop::Buy(TEXT("shop_title_3")));
	TestEqual(TEXT("A bought title's words"), ChaosImpactRecords::GetTitleText(TEXT("shop_title_3")), FString(TEXT("エンジョイ勢")));
	TestTrue(TEXT("A shop background is bought"), ChaosImpactShop::Buy(TEXT("shop_bg_0")));
	TestTrue(TEXT("…and opened"), ChaosImpactProfileCard::IsBackgroundUnlocked(ChaosImpactProfileCard::FirstShopBackground));
	TestEqual(TEXT("アドベンチャー clear's title"), ChaosImpactRecords::FindAchievement(TEXT("adv_world6"))->Title, FString(TEXT("カオススマッチャー")));
	return true;
}

namespace
{
	/** Every star level and some icons, for a look. */
	class SCollectionQA : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SCollectionQA) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&) {}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1280.0, 720.0); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Elements,
			int32 Layer, const FWidgetStyle&, bool) const override
		{
			using namespace ChaosImpactPaint;
			const FPainter P{Geometry, Elements, Layer};
			P.Box(0.0f, 0.0f, 1280.0f, 720.0f, FLinearColor(0.05f, 0.06f, 0.14f, 1.0f));
			const float Time = static_cast<float>(FPlatformTime::Seconds() - Started);
			for (int32 Level = 1; Level <= 10; ++Level)
			{
				const float Y = 40.0f + (Level - 1) * 44.0f;
				P.Text(FString::Printf(TEXT("Lv%d"), Level), 30.0f, Y - 14.0f, 22.0f, Paper);
				ChaosImpactCollectionPaint::PaintMasteryStars(FPainter{Geometry, Elements, Layer + 2}, FVector2D(140.0, Y), 38.0f, Level, Time);
			}
			for (int32 Frame = 0; Frame <= 4; ++Frame)
			{
				ChaosImpactCollectionPaint::FIcon Char;
				Char.Index = ChaosImpactRoster::SmileyIndex;
				Char.Frame = Frame;
				ChaosImpactCollectionPaint::PaintIcon(FPainter{Geometry, Elements, Layer + 40}, FBox2D(FVector2D(420.0 + Frame * 160.0, 60.0),
					FVector2D(560.0 + Frame * 160.0, 200.0)), Char, Time);
				ChaosImpactCollectionPaint::FIcon Ball;
				Ball.Kind = ChaosImpactCollectionPaint::EIconKind::Ball;
				Ball.Index = static_cast<int32>(EChaosImpactBallType::Fire);
				Ball.Frame = FMath::Min(Frame, 3);
				ChaosImpactCollectionPaint::PaintIcon(FPainter{Geometry, Elements, Layer + 40}, FBox2D(FVector2D(420.0 + Frame * 160.0, 240.0),
					FVector2D(560.0 + Frame * 160.0, 380.0)), Ball, Time);
				P.Text(ChaosImpactCollectionPaint::GetFrameName(Frame), 490.0f + Frame * 160.0f, 400.0f, 20.0f, Paper, ETextAlign::Center);
			}
			// Two cards: plain, and one with everything on it (カオス background).
			FChaosImpactProfileCard Plain;
			Plain.bValid = true;
			Plain.Name = TEXT("テスト");
			ChaosImpactProfileCard::Paint(FPainter{Geometry, Elements, Layer + 100}, FBox2D(FVector2D(30.0, 470.0), FVector2D(530.0, 720.0)), Plain, Time);
			FChaosImpactProfileCard Full;
			Full.bValid = true;
			Full.Name = TEXT("カオスインパクト王");
			ChaosImpactCollectionPaint::FIcon Face;
			Face.Index = ChaosImpactRoster::SmileyIndex;
			Face.Frame = 4;
			Full.Icon = Face.Pack();
			Full.Title = TEXT("win_2");
			Full.Showcase = {TEXT("ko_2"), TEXT("adv_chaos"), TEXT("throw_1")};
			Full.Favorite = ChaosImpactRoster::SmileyIndex;
			Full.FavoriteLevel = 10;
			Full.Background = 5;
			Full.Matches = 1234;
			Full.Wins = 567;
			Full.Knockouts = 8901;
			Full.Achievements = 88;
			ChaosImpactProfileCard::Paint(FPainter{Geometry, Elements, Layer + 140}, FBox2D(FVector2D(560.0, 450.0), FVector2D(1100.0, 720.0)), Full, Time);
			return Layer + 200;
		}
		double Started = FPlatformTime::Seconds();
	};

	class FCollectionLook : public IAutomationLatentCommand
	{
	public:
		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (!GEngine || !GEngine->GameViewport)
			{
				return true;
			}
			if (Step == 0)
			{
				Widget = SNew(SCollectionQA);
				GEngine->GameViewport->AddViewportWidgetContent(Widget.ToSharedRef(), 1000);
				At = Now + 1.2;
				Step = 1;
				return false;
			}
			if (Step == 1 && Now >= At)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("CollectionQA"), TEXT("Stars.png")), true, false);
				At = Now + 1.0;
				Step = 2;
				return false;
			}
			if (Step == 2 && Now >= At)
			{
				GEngine->GameViewport->RemoveViewportWidgetContent(Widget.ToSharedRef());
				return true;
			}
			return false;
		}
		int32 Step = 0;
		double At = 0.0;
		TSharedPtr<SCollectionQA> Widget;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCollectionLookTest, "ChaosImpact.Collection.Look",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCollectionLookTest::RunTest(const FString&) { ADD_LATENT_AUTOMATION_COMMAND(FCollectionLook()); return true; }
#endif

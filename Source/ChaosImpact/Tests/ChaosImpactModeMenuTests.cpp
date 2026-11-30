#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactCollectionBoard.h"
#include "ChaosImpactRecords.h"
#include "ChaosImpactFusion.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactScreen.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * The mode select and the VS mode screens: opened, walked round with the arrow keys (each key's landing checked),
	 * a screenshot at each stop. Saved/MenuQA.
	 */
	class FModeMenuShotsCommand : public IAutomationLatentCommand
	{
	public:
		explicit FModeMenuShotsCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 120.0)
			{
				Test->AddError(TEXT("Timed out."));
				return true;
			}
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld())
				{
					World = Context.World();
				}
			}
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			UChaosImpactMenuWidget* Menu = PC ? PC->GetMenuWidget() : nullptr;
			if (!PC || !Menu || !PC->GetPawn() || Now < NextAt)
			{
				return false;
			}
			const auto Shot = [](const FString& Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MenuQA"), Name), true, false);
			};
			// The walk (2026-11-25 layout): a key, then where it must land. Indices 0 アドベンチャー 1 VS 2 練習 3 タイトルへ 4 設定
			// 5 マイルーム, (PC版) 6 ゲーム終了 7 スマホをつなぐ; it opens on VS.
			struct FStep { FKey Key; int32 Want; };
			static const FStep ModeWalk[] = {{EKeys::Right, 2}, {EKeys::Right, 5}, {EKeys::Up, 0}, {EKeys::Left, 1}, {EKeys::Down, 4},
				{EKeys::Left, 3}, {EKeys::Right, 4}, {EKeys::Up, 1}};
			static const FStep PcModeWalk[] = {{EKeys::Right, 2}, {EKeys::Right, 5}, {EKeys::Up, 0}, {EKeys::Left, 1}, {EKeys::Down, 4},
				{EKeys::Left, 3}, {EKeys::Right, 4}, {EKeys::Right, 7}, {EKeys::Right, 6}, {EKeys::Up, 2}, {EKeys::Left, 1}};
			const FStep* Walk = UChaosImpactMenuWidget::IsPhoneBuild() ? ModeWalk : PcModeWalk;
			const int32 WalkCount = UChaosImpactMenuWidget::IsPhoneBuild() ? UE_ARRAY_COUNT(ModeWalk) : UE_ARRAY_COUNT(PcModeWalk);
			switch (Stage)
			{
			case 0:
				PC->ShowMenuScreen(EChaosImpactScreen::ModeSelect);
				NextAt = Now + 1.6;
				Stage = 1;
				return false;
			case 1:
				Test->TestEqual(TEXT("Mode select has its six tiles (and ゲーム終了, スマホをつなぐ on the PC)"), Menu->GetEntryCount(), UChaosImpactMenuWidget::IsPhoneBuild() ? 6 : 8);
				Test->TestEqual(TEXT("Mode select opens on VS"), Menu->GetSelectedIndex(), 1);
				Shot(TEXT("mode_00.png"));
				Step = 0;
				Stage = 2;
				NextAt = Now + 0.6;
				return false;
			case 2:
				if (Step < WalkCount)
				{
					Menu->Navigate(Walk[Step].Key);
					Test->TestEqual(FString::Printf(TEXT("Mode select step %d"), Step), Menu->GetSelectedIndex(), Walk[Step].Want);
					++Step;
					Stage = 3;
					NextAt = Now + 0.7;
					return false;
				}
				PC->ShowMenuScreen(EChaosImpactScreen::VSSelect);
				Stage = 4;
				NextAt = Now + 1.6;
				return false;
			case 3:
				Shot(FString::Printf(TEXT("mode_%02d.png"), Step));
				Stage = 2;
				NextAt = Now + 0.3;
				return false;
			case 4:
				Test->TestEqual(TEXT("VS mode has its four tiles"), Menu->GetEntryCount(), 4);
				Shot(TEXT("vs_00.png"));
				Stage = 5;
				NextAt = Now + 0.5;
				return false;
			case 5:
				Menu->Navigate(EKeys::Right);
				Stage = 6;
				NextAt = Now + 0.7;
				return false;
			case 6:
				Shot(TEXT("vs_01.png"));
				Menu->Navigate(EKeys::Right);
				Stage = 7;
				NextAt = Now + 0.7;
				return false;
			case 7:
				Test->TestEqual(TEXT("VS: right twice reaches トーナメント"), Menu->GetSelectedIndex(), 3);
				Shot(TEXT("vs_02.png"));
				Menu->Navigate(EKeys::Down);
				Stage = 8;
				NextAt = Now + 0.7;
				return false;
			case 8:
				Shot(TEXT("vs_03.png"));
				PC->ShowMenuScreen(EChaosImpactScreen::PracticeSelect);
				Stage = 9;
				NextAt = Now + 1.6;
				return false;
			case 9:
				Test->TestEqual(TEXT("練習 has トレーニング, 訓練場 and back"), Menu->GetEntryCount(), 3);
				Shot(TEXT("practice_00.png"));
				Stage = 13;
				NextAt = Now + 0.5;
				return false;
			case 13:
				Menu->Navigate(EKeys::Right);
				Test->TestEqual(TEXT("練習: right reaches 訓練場"), Menu->GetSelectedIndex(), 1);
				PC->ShowMenuScreen(EChaosImpactScreen::MyRoom);
				Stage = 10;
				NextAt = Now + 1.6;
				return false;
			case 10:
				Test->TestEqual(TEXT("マイルーム has eight tiles and back"), Menu->GetEntryCount(), 9);
				Shot(TEXT("myroom_00.png"));
				Menu->Navigate(EKeys::Right);
				Menu->Navigate(EKeys::Down);
				Test->TestEqual(TEXT("マイルーム: right, down reaches カラーエディット"), Menu->GetSelectedIndex(), 4);
				Stage = 11;
				NextAt = Now + 0.7;
				return false;
			case 11:
				Shot(TEXT("myroom_01.png"));
				Stage = 14;
				NextAt = Now + 0.5;
				return false;
			case 14:
			{
				// The コレクション, tab by tab, on records of the test's own (never saved): some balls used, a character met, a 実績.
				ChaosImpactRecords::ResetForTests();
				UChaosImpactRecordSave& R = ChaosImpactRecords::Get();
				R.Character(0).bMet = true;
				R.Character(0).Matches = 12;
				const EChaosImpactBallType Used[] = {EChaosImpactBallType::Normal, EChaosImpactBallType::Fire, EChaosImpactBallType::Ice,
					EChaosImpactBallType::Thunder, EChaosImpactBallType::Drive, EChaosImpactBallType::Hook, EChaosImpactBallType::Snow};
				for (int32 Index = 0; Index < UE_ARRAY_COUNT(Used); ++Index)
				{
					FChaosImpactBallRecord& Ball = R.Ball(Used[Index]);
					Ball.bUsed = true;
					Ball.Thrown = 400 / (Index + 1);
					Ball.Picked = 300 / (Index + 1) + Index * 7;
					Ball.Hits = 120 / (Index + 2) + Index;
					Ball.Knockouts = 40 / (Index + 1);
					R.Throws += Ball.Thrown;
				}
				// (A 合体ボール found: the chart's first cell, shown in 3D.)
				{
					const TArray<EChaosImpactBallType>& Kinds = ChaosImpactFusion::GetFusionKinds();
					FChaosImpactFusionRecord& Fused = R.Fusions.AddDefaulted_GetRef();
					Fused.Id = ChaosImpactFusion::GetFusionIndex(Kinds[0], Kinds[0]);
					Fused.Thrown = 3;
				}
				FChaosImpactAchievementRecord Earned;
				Earned.Id = TEXT("throw_0");
				Earned.At = FDateTime::Now();
				R.Achievements.Add(Earned);
				Menu->SetCollectionTab(0);
				PC->ShowMenuScreen(EChaosImpactScreen::Collection);
				Step = 0;
				Stage = 15;
				NextAt = Now + 1.6;
				return false;
			}
			case 15:
				Test->TestTrue(TEXT("The collection is open"), Menu->GetCollectionBoard() && Menu->GetCollectionBoard()->IsOpen());
				Shot(FString::Printf(TEXT("collection_%d.png"), Step));
				Stage = 16;
				NextAt = Now + 0.5;
				return false;
			case 16:
				if (++Step < static_cast<int32>(UChaosImpactCollectionBoard::ETab::Count) && Menu->GetCollectionBoard())
				{
					Menu->GetCollectionBoard()->SetTab(static_cast<UChaosImpactCollectionBoard::ETab>(Step));
					// キャラ図鑑 on a character used (its 3D model).
					Menu->GetCollectionBoard()->SelectCharacterForTests(0);
					Stage = 15;
					NextAt = Now + (Step == static_cast<int32>(UChaosImpactCollectionBoard::ETab::CharacterDex)
						|| Step == static_cast<int32>(UChaosImpactCollectionBoard::ETab::BallDex)
						|| Step == static_cast<int32>(UChaosImpactCollectionBoard::ETab::FusionDex) ? 2.0 : 0.9);
					return false;
				}
				// The icon list, over the profile.
				if (Menu->GetCollectionBoard())
				{
					Menu->GetCollectionBoard()->SetTab(UChaosImpactCollectionBoard::ETab::Profile);
					Menu->GetCollectionBoard()->OpenIconPicker();
				}
				Stage = 17;
				NextAt = Now + 0.8;
				return false;
			case 17:
				Test->TestTrue(TEXT("The icon list is open"), Menu->GetCollectionBoard() && Menu->GetCollectionBoard()->IsIconPickerOpen());
				Shot(TEXT("collection_icons.png"));
				Stage = 30;
				NextAt = Now + 0.4;
				return false;
			case 30:
				if (Menu->GetCollectionBoard())
				{
					// 称号: chosen from the 実績 one has.
					Menu->GetCollectionBoard()->SetTab(UChaosImpactCollectionBoard::ETab::Profile);
					Menu->GetCollectionBoard()->OpenProfilePicker(1);
				}
				Stage = 18;
				NextAt = Now + 0.8;
				return false;
			case 18:
				Shot(TEXT("collection_titles.png"));
				Stage = 31;
				NextAt = Now + 0.4;
				return false;
			case 31:
				if (Menu->GetCollectionBoard())
				{
					Menu->GetCollectionBoard()->SetTab(UChaosImpactCollectionBoard::ETab::Profile);
					Menu->GetCollectionBoard()->OpenProfilePicker(6);
					Menu->GetCollectionBoard()->SetBackgroundSectionForTests(1);
				}
				Stage = 19;
				NextAt = Now + 0.8;
				return false;
			case 19:
				Test->TestTrue(TEXT("The 背景 list is open"), Menu->GetCollectionBoard() && Menu->GetCollectionBoard()->IsBackgroundPickerOpen());
				Shot(TEXT("collection_backgrounds.png"));
				Stage = 32;
				NextAt = Now + 0.4;
				return false;
			case 32:
				if (Menu->GetCollectionBoard())
				{
					Menu->GetCollectionBoard()->SetBackgroundSectionForTests(5);
				}
				Stage = 20;
				NextAt = Now + 0.6;
				return false;
			case 20:
				Shot(TEXT("collection_backgrounds_shop.png"));
				Stage = 33;
				NextAt = Now + 0.4;
				return false;
			case 33:
				if (Menu->GetCollectionBoard())
				{
					Menu->GetCollectionBoard()->SetTab(UChaosImpactCollectionBoard::ETab::Shop);
				}
				Stage = 34;
				NextAt = Now + 0.8;
				return false;
			case 34:
				Shot(TEXT("collection_shop.png"));
				// (2026-11-26) The 図鑑's 3D view across the whole screen: a ball, then a character.
				if (Menu->GetCollectionBoard())
				{
					Menu->GetCollectionBoard()->SetTab(UChaosImpactCollectionBoard::ETab::BallDex);
					Menu->GetCollectionBoard()->SelectBallForTests(0);
					Menu->GetCollectionBoard()->SetFullViewForTests(true);
				}
				Stage = 36;
				NextAt = Now + 2.0;
				return false;
			case 36:
				Test->TestTrue(TEXT("The full view is open"), Menu->GetCollectionBoard() && Menu->GetCollectionBoard()->IsFullView());
				Shot(TEXT("collection_full_ball.png"));
				Stage = 39;
				NextAt = Now + 0.4;
				return false;
			case 39:
				if (Menu->GetCollectionBoard())
				{
					Menu->GetCollectionBoard()->SetTab(UChaosImpactCollectionBoard::ETab::CharacterDex);
					Menu->GetCollectionBoard()->SelectCharacterForTests(0);
				}
				Stage = 37;
				NextAt = Now + 2.0;
				return false;
			case 37:
				Shot(TEXT("collection_full_char.png"));
				Stage = 38;
				NextAt = Now + 0.4;
				return false;
			case 38:
				if (Menu->GetCollectionBoard())
				{
					Menu->GetCollectionBoard()->SetFullViewForTests(false);
				}
				PC->ShowMenuScreen(EChaosImpactScreen::MovieRoom);
				Stage = 35;
				NextAt = Now + 1.2;
				return false;
			case 35:
				Test->TestEqual(TEXT("ムービー: five films and back"), Menu->GetEntryCount(), 6);
				Shot(TEXT("movie_room.png"));
				Stage = 21;
				NextAt = Now + 0.5;
				return false;
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test = nullptr;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Stage = 0;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactModeMenuShotsTest, "ChaosImpact.Menu.ModeShots",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactModeMenuShotsTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FModeMenuShotsCommand(this));
	return true;
}

#endif

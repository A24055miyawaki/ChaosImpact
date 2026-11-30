#if WITH_DEV_AUTOMATION_TESTS
// キャラクリエイト (2026-11-20): the way in from the mode select (the cursor walked onto its tile), the slots page, the maker's
// tabs (each part's pictures made), a part changed, sized and dragged on the face, ひとつもどす, and leaving unsaved (asked,
// then left without saving: the save is not touched). Screenshots in Saved/MyCharaQA/Maker_<side|upright>_*.png.
// Run on /Game/ThirdPerson/Lvl_ThirdPerson (PC: 1600x900; upright: -CITouch at 540x960).
#include "Misc/AutomationTest.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactMyChara.h"
#include "ChaosImpactMyCharaMaker.h"
#include "ChaosImpactPaintStudio.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactScreen.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	class FMyCharaMakerCommand : public IAutomationLatentCommand
	{
	public:
		explicit FMyCharaMakerCommand(FAutomationTestBase* InTest) : Test(InTest) {}
		bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now < NextAt)
			{
				return false;
			}
			if (StartedAt == 0.0)
			{
				StartedAt = Now;
			}
			if (Now - StartedAt > 150.0)
			{
				Test->AddError(FString::Printf(TEXT("Timed out at stage %d"), Stage));
				return true;
			}
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); }
			}
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			UChaosImpactMenuWidget* Menu = PC ? PC->GetMenuWidget() : nullptr;
			if (!PC || !Menu || !PC->GetPawn())
			{
				return false;
			}
			UChaosImpactMyCharaMaker* Maker = Menu->GetMyCharaMaker();
			const FString Side = UChaosImpactMenuWidget::IsUprightCanvas() ? TEXT("upright") : TEXT("side");
			const auto Shot = [&Side](const TCHAR* Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MyCharaQA"),
					FString::Printf(TEXT("Maker_%s_%s.png"), *Side, Name)), true, false);
			};
			using M = UChaosImpactMyCharaMaker;
			switch (Stage)
			{
			case 0:
				SavedBefore = ChaosImpactMyChara::Encode(UChaosImpactMyCharaSave::Load()->GetLook(9));
				bMadeBefore = UChaosImpactMyCharaSave::Load()->Slots[9].bMade;
				PC->ShowMenuScreen(EChaosImpactScreen::ModeSelect);
				NextAt = Now + 1.6;
				break;
			case 1:
			{
				// マイルーム, then the cursor onto キャラクリエイト, key by key, as a player would.
				PC->ShowMenuScreen(EChaosImpactScreen::MyRoom);
				const TArray<FKey> Walk = UChaosImpactMenuWidget::IsUprightCanvas()
					? TArray<FKey>{EKeys::Down, EKeys::Down, EKeys::Right}
					: TArray<FKey>{EKeys::Right, EKeys::Right, EKeys::Down};
				for (const FKey& Key : Walk)
				{
					Menu->Navigate(Key);
				}
				Test->TestEqual(TEXT("The cursor is on キャラクリエイト"), Menu->GetSelectedIndex(), 5);
				NextAt = Now + 0.8;
				break;
			}
			case 2:
				Shot(TEXT("00_mode"));
				NextAt = Now + 0.6;
				break;
			case 3:
				Menu->ConfirmSelection();
				NextAt = Now + 2.5;
				break;
			case 4:
				Test->TestEqual(TEXT("キャラクリエイト opened"), Menu->GetScreen(), EChaosImpactScreen::MyCharaMaker);
				if (!Maker || !Maker->IsOpen())
				{
					Test->AddError(TEXT("The maker is not open"));
					return true;
				}
				Shot(TEXT("01_slots"));
				NextAt = Now + 0.6;
				break;
			case 5:
				Maker->SelectSlot(9);
				Maker->Press(M::IdSlotButton + 0);
				Test->TestTrue(TEXT("The maker page"), Maker->GetPage() == M::EPage::Edit);
				// The hair red and the shoes blue: two colours of their own.
				Maker->Press(M::IdBodyPart + 3);
				Maker->Press(M::IdSwatch + 7);
				Maker->Press(M::IdBodyPart + 4);
				Maker->Press(M::IdSwatch + 12);
				Test->TestTrue(TEXT("The hair and the shoes coloured apart"), !Maker->GetWorking().BodyColors[3].Equals(Maker->GetWorking().BodyColors[4]));
				NextAt = Now + 2.5;
				break;
			case 6:
				Shot(TEXT("02_body"));
				NextAt = Now + 0.6;
				break;
			case 7:
				// Hair: アフロ (なし comes first).
				Maker->SetTab(1);
				Maker->Press(M::IdChoice + 1);
				NextAt = Now + 2.5;
				break;
			case 8:
				Test->TestEqual(TEXT("Hair chosen"), Maker->GetWorking().Pieces[0].Choice, 0);
				Test->TestTrue(TEXT("Hair pictures made"), Maker->HasThumb(EChaosImpactMyCharaSlot::Hair, 4));
				Shot(TEXT("03_hair"));
				NextAt = Now + 0.6;
				break;
			case 9:
				// Eyes: しかく目, bigger, then dragged right on the face.
				Maker->SetTab(3);
				Maker->Press(M::IdChoice + 1);
				Maker->SetSliderValue(3, 1.5f);
				NextAt = Now + 2.0;
				break;
			case 10:
			{
				const FBox2D Model = Maker->FindControl(M::IdModel);
				const FVector2D From = Model.GetCenter();
				Maker->HandleMouseDown(From, EKeys::LeftMouseButton, false);
				Maker->HandleMouseMove(From + FVector2D(20.0, 0.0), true);
				Maker->HandleMouseMove(From + FVector2D(40.0, -10.0), true);
				Maker->HandleMouseUp(From + FVector2D(40.0, -10.0), EKeys::LeftMouseButton);
				const FVector Moved = Maker->GetWorking().Pieces[2].Offset;
				UE_LOG(LogTemp, Display, TEXT("MAKERQA eyes moved %s"), *Moved.ToString());
				Test->TestTrue(TEXT("A drag on the face moved the eyes across"), FMath::Abs(Moved.X) > 0.3);
				Test->TestTrue(TEXT("...and up"), Moved.Z > 0.05);
				NextAt = Now + 1.0;
				break;
			}
			case 11:
				Shot(TEXT("04_eyes"));
				NextAt = Now + 0.6;
				break;
			case 12:
				Maker->Undo();
				Test->TestTrue(TEXT("ひとつもどす puts the eyes back"), Maker->GetWorking().Pieces[2].Offset.IsNearlyZero(0.01));
				Test->TestEqual(TEXT("...keeping the size"), static_cast<float>(Maker->GetWorking().Pieces[2].Scale.Y), 1.5f, 0.01f);
				{
					// Two fingers on the face: spread (bigger) and twisted, then one step back.
					const FVector2D Mid = Maker->FindControl(M::IdModel).GetCenter();
					Maker->TouchStart(0, Mid - FVector2D(40.0, 0.0));
					Maker->TouchStart(1, Mid + FVector2D(40.0, 0.0));
					Maker->TouchMove(1, Mid + FVector2D(70.0, 40.0));
					Maker->TouchMove(1, Mid + FVector2D(80.0, 60.0));
					const FChaosImpactMyCharaPiece Pinched = Maker->GetWorking().Pieces[2];
					Maker->TouchEnd(1, Mid + FVector2D(80.0, 60.0));
					Maker->TouchEnd(0, Mid - FVector2D(40.0, 0.0));
					UE_LOG(LogTemp, Display, TEXT("MAKERQA pinch size %.2f turn %.1f, offset %s"), Pinched.Scale.Y, Pinched.Rotation.Pitch, *Pinched.Offset.ToString());
					Test->TestTrue(TEXT("A pinch made the eyes bigger"), Pinched.Scale.Y > 1.9);
					Test->TestTrue(TEXT("...and turned them"), FMath::Abs(Pinched.Rotation.Pitch) > 10.0);
					Test->TestTrue(TEXT("...without moving them"), Pinched.Offset.IsNearlyZero(0.01));
					Maker->Undo();
					Test->TestEqual(TEXT("One step back undoes the whole pinch"), static_cast<float>(Maker->GetWorking().Pieces[2].Scale.Y), 1.5f, 0.01f);
				}
				Maker->SetTab(8);
				Maker->Press(M::IdChoice + 2);
				NextAt = Now + 2.5;
				break;
			case 13:
				Shot(TEXT("05_wrist"));
				NextAt = Now + 0.6;
				break;
			case 14:
				Maker->SetTab(6);
				Maker->Press(M::IdChoice + 4);
				NextAt = Now + 2.5;
				break;
			case 15:
				Shot(TEXT("06_beard"));
				// ペイント: the whole body in the view, then closer (2026-11-23: it stood far off, and the zoom went nowhere).
				Maker->Press(M::IdPaint);
				NextAt = Now + 2.5;
				break;
			case 151:
			{
				UChaosImpactPaintStudio* PaintStudio = Maker->GetStudio();
				Test->TestTrue(TEXT("ペイント opened"), PaintStudio && PaintStudio->IsOpen());
				Shot(TEXT("08_paint"));
				if (PaintStudio)
				{
					// The model fills the view's height (in the view, its middle near the view's).
					const FBox2D View = UChaosImpactPaintStudio::GetViewRect();
					const FVector2D Centre = PaintStudio->GetModelCentreOnScreen();
					UE_LOG(LogTemp, Display, TEXT("MAKERQA paint model centre %s, view %s"), *Centre.ToString(), *View.GetCenter().ToString());
					Test->TestTrue(TEXT("The model in the middle of the view"), FVector2D::Distance(Centre, View.GetCenter()) < View.GetSize().Y * 0.2);
					PaintStudio->HandleWheel(View.GetCenter(), 6.0f, false);
				}
				NextAt = Now + 1.5;
				break;
			}
			case 152:
				Shot(TEXT("09_paint_zoom"));
				if (UChaosImpactPaintStudio* PaintStudio = Maker->GetStudio())
				{
					PaintStudio->Finish(false);
				}
				NextAt = Now + 1.5;
				break;
			case 16:
				Maker->Back();
				Test->TestTrue(TEXT("Leaving unsaved asks"), Maker->GetDialog() == M::EDialog::Leave);
				NextAt = Now + 0.8;
				break;
			case 17:
				Shot(TEXT("07_leave"));
				NextAt = Now + 0.6;
				break;
			case 18:
				Maker->Press(M::IdDialog + 1);
				Test->TestTrue(TEXT("Left without saving"), Maker->GetPage() == M::EPage::Slots);
				Test->TestEqual(TEXT("The save is as it was"), UChaosImpactMyCharaSave::Load()->Slots[9].bMade, bMadeBefore);
				Test->TestTrue(TEXT("...the look too"), ChaosImpactMyChara::Encode(UChaosImpactMyCharaSave::Load()->GetLook(9)) == SavedBefore);
				Maker->Back();
				NextAt = Now + 1.5;
				break;
			case 19:
				Test->TestEqual(TEXT("Back in マイルーム"), Menu->GetScreen(), EChaosImpactScreen::MyRoom);
				Test->TestEqual(TEXT("...on キャラクリエイト"), Menu->GetSelectedIndex(), 5);
				UE_LOG(LogTemp, Display, TEXT("MAKERQA done"));
				return true;
			default:
				return true;
			}
			Stage = Stage == 15 ? 151 : Stage == 151 ? 152 : Stage == 152 ? 16 : Stage + 1;
			return false;
		}
	private:
		FAutomationTestBase* Test = nullptr;
		int32 Stage = 0;
		double NextAt = 0.0;
		double StartedAt = 0.0;
		TArray<uint8> SavedBefore;
		bool bMadeBefore = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactMyCharaMakerTest, "ChaosImpact.Tools.MyCharaMaker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FChaosImpactMyCharaMakerTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FMyCharaMakerCommand(this));
	return true;
}
#endif

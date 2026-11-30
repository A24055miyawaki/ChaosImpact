#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactBodyPaint.h"
#include "ChaosImpactColourEdit.h"
#include "ChaosImpactCustomColour.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactPaintStudio.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactScreen.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "UnrealClient.h"

namespace
{
	/** The pixels drawn on all the layers, and how many of them are mostly red. */
	void CountPaint(const UChaosImpactColourEdit* Edit, int32& OutDrawn, int32& OutRed)
	{
		OutDrawn = OutRed = 0;
		for (const UChaosImpactPaintLayer* Layer : Edit->GetPaintLayers())
		{
			for (const FColor& Pixel : Layer ? Layer->GetPixels() : TArray<FColor>())
			{
				if (Pixel.A > 128)
				{
					++OutDrawn;
					OutRed += Pixel.R > 200 && Pixel.G < 80 && Pixel.B < 80 ? 1 : 0;
				}
			}
		}
	}

	/**
	 * ペンの形 (2026-11-23): the same dab with each tip (a square covers more than the round pen, a star less, a stretched
	 * one less again), a picture stamped (its clear half not drawn, its colours its own), and the panel shown. Saved/PaintQA.
	 * Nothing is kept (the paint is thrown away).
	 */
	class FPaintShapeCommand : public IAutomationLatentCommand
	{
	public:
		explicit FPaintShapeCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 120.0)
			{
				Test->AddError(FString::Printf(TEXT("Timed out at stage %d"), Stage));
				return true;
			}
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				World = Context.World() && Context.World()->IsGameWorld() ? Context.World() : World;
			}
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			UChaosImpactMenuWidget* Menu = PC ? PC->GetMenuWidget() : nullptr;
			UChaosImpactColourEdit* Edit = Menu ? Menu->GetColourEdit() : nullptr;
			UChaosImpactPaintStudio* Studio = Edit ? Edit->GetStudio() : nullptr;
			AChaosImpactPlayerState* State = PC ? PC->GetPlayerState<AChaosImpactPlayerState>() : nullptr;
			if (!PC || !Menu || !PC->GetPawn() || !State || Now < NextAt)
			{
				return false;
			}
			const auto Shot = [](const FString& Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PaintQA"), Name), true, false);
			};
			const auto Next = [this, Now](const double Seconds) { ++Stage; NextAt = Now + Seconds; return false; };
			// One dab of the tip at the model's middle, from nothing: how many pixels it drew.
			const auto DabWith = [&](const EChaosImpactPenShape Shape, const float Aspect, const float Angle)
			{
				Studio->ClearAll();
				Studio->GetBrush().Shape = Shape;
				Studio->GetBrush().Aspect = Aspect;
				Studio->GetBrush().Angle = Angle;
				Studio->ClickView(Studio->GetModelCentreOnScreen() + FVector2D(0.0, -60.0));
				int32 Drawn = 0, Red = 0;
				CountPaint(Edit, Drawn, Red);
				return Drawn;
			};
			switch (Stage)
			{
			case 0:
				if (Now - StartedAt < 4.0) { return false; }
				Colours = UChaosImpactColourSubsystem::Get(PC);
				if (Colours.IsValid())
				{
					RecentBefore = Colours->GetRecent();
				}
				PC->ShowMenuScreen(EChaosImpactScreen::Pause);
				PC->OpenColourEdit(EChaosImpactScreen::Pause);
				return Next(2.0);
			case 1:
				if (!Edit || !Edit->IsOpen())
				{
					Test->AddError(TEXT("カラーエディット did not open"));
					return true;
				}
				Edit->SelectCharacter(State->CharacterIndex);
				return Next(2.5);
			case 2:
			{
				// A picture kept as the panel's files are (taken away again at the end).
				FChaosImpactStamp Kept;
				Kept.Width = Kept.Height = 48;
				Kept.Pixels.SetNum(48 * 48);
				for (int32 Y = 0; Y < 48; ++Y)
				{
					for (int32 X = 0; X < 48; ++X)
					{
						const float D = FVector2D(X - 23.5f, Y - 23.5f).Size();
						Kept.Pixels[Y * 48 + X] = D < 22.0f ? (D < 12.0f ? FColor(255, 220, 0) : FColor(255, 70, 120)) : FColor(0, 0, 0, 0);
					}
				}
				ChaosImpactBodyPaint::SaveStamp(Kept, QaStampFile());
			}
				for (int32 Right = 0; Right < 4 && Edit->GetArea() == UChaosImpactColourEdit::EArea::Characters; ++Right) { Edit->Move(1, 0); }
				while (Edit->GetArea() != UChaosImpactColourEdit::EArea::Buttons && Guard++ < 40)
				{
					Edit->Move(0, 1);
				}
				Edit->Move(0, 1);
				Edit->SelectCharacter(State->CharacterIndex);
				Edit->Confirm();
				return Next(1.6);
			case 3:
			{
				if (!Studio || !Studio->IsOpen() || !Studio->CanPaint())
				{
					Test->AddError(TEXT("ペイント did not open"));
					return true;
				}
				Studio->SetColour(FColor(250, 230, 20));
				Studio->GetBrush().Radius = UChaosImpactPaintStudio::SizeToRadius(0.5f);
				Studio->GetBrush().Hardness = 0.98f;
				const int32 Round = DabWith(EChaosImpactPenShape::Circle, 1.0f, 0.0f);
				const int32 Square = DabWith(EChaosImpactPenShape::Square, 1.0f, 0.0f);
				const int32 Star = DabWith(EChaosImpactPenShape::Star, 1.0f, 0.0f);
				const int32 Stretched = DabWith(EChaosImpactPenShape::Square, 3.0f, 0.0f);
				const int32 Heart = DabWith(EChaosImpactPenShape::Heart, 1.0f, 0.0f);
				const int32 Triangle = DabWith(EChaosImpactPenShape::Triangle, 1.0f, 30.0f);
				UE_LOG(LogTemp, Display, TEXT("PAINTQA tips: round %d square %d star %d stretched %d heart %d triangle %d"), Round, Square, Star, Stretched, Heart, Triangle);
				Test->TestTrue(TEXT("The round pen draws"), Round > 50);
				Test->TestTrue(TEXT("A square covers more than the round pen"), Square > Round);
				Test->TestTrue(TEXT("A star covers less than the round pen"), Star > 0 && Star < Round);
				Test->TestTrue(TEXT("Stretched three to one: less than the square"), Stretched > 0 && Stretched < Square);
				Test->TestTrue(TEXT("The heart and the triangle draw"), Heart > 0 && Triangle > 0);
				// For the picture: a few of them side by side.
				Studio->ClearAll();
				const FVector2D C = Studio->GetModelCentreOnScreen();
				const EChaosImpactPenShape Shown[] = {EChaosImpactPenShape::Star, EChaosImpactPenShape::Heart, EChaosImpactPenShape::Triangle};
				for (int32 Index = 0; Index < 3; ++Index)
				{
					Studio->GetBrush().Shape = Shown[Index];
					Studio->GetBrush().Angle = Index * 20.0f;
					Studio->SetColour(Index == 0 ? FColor(250, 230, 20) : Index == 1 ? FColor(255, 60, 140) : FColor(40, 200, 255));
					Studio->ClickView(C + FVector2D(-70.0 + Index * 70.0, -60.0));
				}
				return Next(0.8);
			}
			case 4:
				Shot(TEXT("shape_1_tips.png"));
				return Next(1.0);
			case 5:
			{
				// A picture: red on its left half, clear on its right.
				TSharedPtr<FChaosImpactStamp> Picture = MakeShared<FChaosImpactStamp>();
				Picture->Width = 64;
				Picture->Height = 64;
				Picture->Pixels.SetNum(64 * 64);
				for (int32 Y = 0; Y < 64; ++Y)
				{
					for (int32 X = 0; X < 64; ++X)
					{
						Picture->Pixels[Y * 64 + X] = X < 32 ? FColor(240, 20, 30, 255) : FColor(0, 0, 0, 0);
					}
				}
				Studio->ClearAll();
				Studio->SetColour(FColor(20, 220, 40));
				Studio->GetBrush().Angle = 0.0f;
				Studio->UseStamp(Picture);
				Studio->ClickView(Studio->GetModelCentreOnScreen() + FVector2D(0.0, -60.0));
				int32 Drawn = 0, Red = 0;
				CountPaint(Edit, Drawn, Red);
				const int32 Stamped = Drawn;
				Studio->GetBrush().Stamp.Reset();
				const int32 Square = DabWith(EChaosImpactPenShape::Square, 1.0f, 0.0f);
				UE_LOG(LogTemp, Display, TEXT("PAINTQA stamp: %d drawn (%d red), square %d"), Stamped, Red, Square);
				Test->TestTrue(TEXT("The picture is stamped in its own colours (not the pen's)"), Stamped > 30 && Red * 10 >= Stamped * 8);
				Test->TestTrue(TEXT("...its clear half left alone (about half a square's)"), Stamped < Square * 0.75);
				Studio->ClearAll();
				Studio->UseStamp(Picture);
				Studio->ClickView(Studio->GetModelCentreOnScreen() + FVector2D(0.0, -60.0));
				return Next(0.8);
			}
			case 6:
			{
				Shot(TEXT("shape_2_stamp.png"));
				// (2026-11-23, the user: the mouse did not work it.) Clicks: the card opens it, a shape is chosen, とじる closes it.
				const auto Click = [Studio](const FBox2D& Box)
				{
					Studio->HandleMouseDown(Box.GetCenter(), EKeys::LeftMouseButton, false);
					Studio->HandleMouseUp(Box.GetCenter(), EKeys::LeftMouseButton);
				};
				Click(UChaosImpactPaintStudio::BrushCardRect());
				Test->TestTrue(TEXT("A click on the brush's card opens ペンの形"), Studio->IsShapePanelOpen());
				Click(UChaosImpactPaintStudio::ShapeRect(static_cast<int32>(EChaosImpactPenShape::Star)));
				Test->TestTrue(TEXT("A click picks ほし"), Studio->GetBrush().Shape == EChaosImpactPenShape::Star);
				const FBox2D Turn = UChaosImpactPaintStudio::ShapeSliderTrack(0);
				Studio->HandleMouseDown(FVector2D(Turn.Min.X + Turn.GetSize().X * 0.25, Turn.GetCenter().Y), EKeys::LeftMouseButton, false);
				Studio->HandleMouseUp(FVector2D(Turn.Min.X + Turn.GetSize().X * 0.25, Turn.GetCenter().Y), EKeys::LeftMouseButton);
				Test->TestTrue(TEXT("A click on the turn's slider: a quarter round"), FMath::IsNearlyEqual(Studio->GetBrush().Angle, 90.0f, 2.0f));
				Click(UChaosImpactPaintStudio::ShapeCloseRect());
				Test->TestFalse(TEXT("とじる closes it"), Studio->IsShapePanelOpen());
				Test->TestTrue(TEXT("...still painting (not left)"), Studio->IsOpen());
				Studio->SetShapePanel(true);
				return Next(0.8);
			}
			case 7:
				Shot(TEXT("shape_3_panel.png"));
				return Next(1.0);
			case 8:
				Studio->SetShapePanel(false);
				Studio->Finish(false);
				return Next(1.0);
			case 9:
				PC->CloseColourEdit();
				return Next(1.0);
			default:
				IFileManager::Get().Delete(*QaStampFile());
				if (Colours.IsValid())
				{
					Colours->SetRecentForTests(RecentBefore);
				}
				PC->ShowMenuScreen(EChaosImpactScreen::Playing);
				return true;
			}
		}

	private:
		static FString QaStampFile()
		{
			return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Stamps"), TEXT("zz_qa_stamp.png"));
		}

		TWeakObjectPtr<UChaosImpactColourSubsystem> Colours;
		TArray<FColor> RecentBefore;
		FAutomationTestBase* Test = nullptr;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Stage = 0;
		int32 Guard = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPaintShapeTest, "ChaosImpact.Paint.Shapes",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPaintShapeTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPaintShapeCommand(this));
	return true;
}

#endif

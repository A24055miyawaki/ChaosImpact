#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactBodyPaint.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactColourEdit.h"
#include "ChaosImpactCustomColour.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactPaintStudio.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactScreen.h"
#include "ChaosImpactSoloStages.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/**
	 * (2026-11-23, the user: 元ドッチ・ボール大統領 in カラーエディット.) Cleared (the tests' files only), he is chosen: his
	 * parts are listed, the shirt and the hair recoloured, then painted on. Saved/PaintQA/president_*.png. Nothing saved.
	 */
	class FPresidentColourCommand : public IAutomationLatentCommand
	{
	public:
		explicit FPresidentColourCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld())
				{
					World = Context.World();
				}
			}
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			UChaosImpactColourEdit* Edit = PC && PC->GetMenuWidget() ? PC->GetMenuWidget()->GetColourEdit() : nullptr;
			if (Now - StartedAt > 120.0)
			{
				Test->AddError(FString::Printf(TEXT("Timed out at step %d"), Step));
				return true;
			}
			if (!PC || !PC->GetPawn() || Now < NextAt || Now - StartedAt < 4.0)
			{
				return false;
			}
			const auto Shot = [](const TCHAR* Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PaintQA"), Name), true, false);
			};
			const int32 President = ChaosImpactRoster::PresidentIndex;
			switch (Step)
			{
			case 0:
				ChaosImpactSolo::MarkGameCleared();
				PC->ShowMenuScreen(EChaosImpactScreen::Pause);
				PC->OpenColourEdit(EChaosImpactScreen::Pause);
				NextAt = Now + 2.5;
				break;
			case 1:
				if (!Edit || !Edit->IsOpen())
				{
					Test->AddError(TEXT("カラーエディット did not open"));
					return true;
				}
				Edit->SelectCharacter(President);
				Test->TestEqual(TEXT("He is chosen"), Edit->GetCharacter(), President);
				Test->TestEqual(TEXT("His six parts"), ChaosImpactCustomColour::GetPartCount(President), 6);
				NextAt = Now + 1.5;
				break;
			case 2:
				Shot(TEXT("president_0_plain.png"));
				// The shirt green, the hair blue.
				Edit->SetPartForTests(0, true, FColor(40, 200, 80));
				Edit->SetPartForTests(3, true, FColor(40, 110, 255));
				NextAt = Now + 1.5;
				break;
			case 3:
				Shot(TEXT("president_1_colours.png"));
				Edit->OpenPaint();
				NextAt = Now + 1.5;
				break;
			case 4:
			{
				UChaosImpactPaintStudio* Studio = Edit->GetStudio();
				Test->TestTrue(TEXT("He can be painted"), Studio && Studio->IsOpen() && Studio->CanPaint());
				if (Studio && Studio->CanPaint())
				{
					const FVector2D C = Studio->GetModelCentreOnScreen();
					Studio->GetBrush().Colour = FColor(255, 220, 0);
					Studio->GetBrush().Radius = UChaosImpactPaintStudio::SizeToRadius(0.55f);
					Studio->DrawLine(C + FVector2D(-50.0, -30.0), C + FVector2D(50.0, 10.0));
				}
				NextAt = Now + 1.0;
				break;
			}
			case 5:
				Shot(TEXT("president_2_paint.png"));
				if (UChaosImpactPaintStudio* Studio = Edit->GetStudio())
				{
					Studio->Finish(true);
				}
				NextAt = Now + 1.5;
				break;
			case 6:
				Shot(TEXT("president_3_after.png"));
				NextAt = Now + 0.8;
				break;
			default:
				PC->CloseColourEdit();
				UGameplayStatics::DeleteGameInSlot(TEXT("ChaosImpactUnlocks_Test"), 0);
				return true;
			}
			++Step;
			return false;
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Step = 0;
	};
}

namespace
{
	/** マグ・カープ's coffee painted from above (2026-11-23, the user: painting it went wrong). Saved/PaintQA/cap_*.png. */
	class FCapCoffeePaintCommand : public IAutomationLatentCommand
	{
	public:
		explicit FCapCoffeePaintCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld())
				{
					World = Context.World();
				}
			}
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			UChaosImpactColourEdit* Edit = PC && PC->GetMenuWidget() ? PC->GetMenuWidget()->GetColourEdit() : nullptr;
			if (Now - StartedAt > 120.0)
			{
				Test->AddError(FString::Printf(TEXT("Timed out at step %d"), Step));
				return true;
			}
			if (!PC || !PC->GetPawn() || Now < NextAt || Now - StartedAt < 4.0)
			{
				return false;
			}
			const auto Shot = [](const TCHAR* Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PaintQA"), Name), true, false);
			};
			UChaosImpactPaintStudio* Studio = Edit ? Edit->GetStudio() : nullptr;
			switch (Step)
			{
			case 0:
				PC->ShowMenuScreen(EChaosImpactScreen::Pause);
				PC->OpenColourEdit(EChaosImpactScreen::Pause);
				NextAt = Now + 2.5;
				break;
			case 1:
				Edit->SelectCharacter(ChaosImpactRoster::CapIndex);
				NextAt = Now + 1.5;
				break;
			case 2:
				Edit->OpenPaint();
				NextAt = Now + 1.5;
				break;
			case 3:
				if (Studio)
				{
					Studio->SetView(90.0f, 62.0f, 1.8f);
				}
				NextAt = Now + 1.0;
				break;
			case 4:
				Shot(TEXT("cap_0_above.png"));
				if (Studio)
				{
					const FBox2D View = UChaosImpactPaintStudio::GetViewRect();
					const FVector2D C = View.GetCenter();
					Studio->GetBrush().Colour = FColor(255, 30, 140);
					Studio->GetBrush().Radius = UChaosImpactPaintStudio::SizeToRadius(0.45f);
					Studio->GetBrush().bMirror = false;
					for (int32 Line = -3; Line <= 3; ++Line)
					{
						Studio->DrawLine(C + FVector2D(-160.0, Line * 40.0 - 120.0), C + FVector2D(160.0, Line * 40.0 - 120.0));
					}
				}
				NextAt = Now + 1.0;
				break;
			case 5:
				Shot(TEXT("cap_1_painted.png"));
				if (Studio)
				{
					Studio->SetView(112.0f, 20.0f, 1.0f);
				}
				NextAt = Now + 1.0;
				break;
			case 6:
				Shot(TEXT("cap_2_side.png"));
				if (Studio)
				{
					Studio->Finish(false);
				}
				NextAt = Now + 1.0;
				break;
			default:
				PC->CloseColourEdit();
				return true;
			}
			++Step;
			return false;
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactCapCoffeePaintTest, "ChaosImpact.Tools.CapCoffeePaint",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactCapCoffeePaintTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FCapCoffeePaintCommand(this));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPresidentColourTest, "ChaosImpact.Tools.PresidentColour",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPresidentColourTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPresidentColourCommand(this));
	return true;
}

#endif

#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpactBodyPaint.h"
#include "ChaosImpactColourEdit.h"
#include "ChaosImpactCustomColour.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactPaintStudio.h"
#include "ChaosImpactPhonePad.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactScreen.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "IWebSocket.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "WebSocketsModule.h"

namespace
{
	int32 PhonePaintDrawn(const UChaosImpactColourEdit* Edit)
	{
		int32 Count = 0;
		for (const UChaosImpactPaintLayer* Layer : Edit->GetPaintLayers())
		{
			for (const FColor& Pixel : Layer ? Layer->GetPixels() : TArray<FColor>())
			{
				Count += Pixel.A > 128 ? 1 : 0;
			}
		}
		return Count;
	}

	/**
	 * ペイント from a phone (2026-11-23): カラーエディット's ペイント open, a phone connected is told so (its palette, the brush,
	 * the view's picture as JPEG), its finger draws on the model, picks the eraser and a colour, turns the view, and
	 * 完了 closes it. bHold (QA): instead, held open a while for a real phone or a browser to try. Nothing is kept.
	 */
	class FPhonePaintCommand : public IAutomationLatentCommand
	{
	public:
		FPhonePaintCommand(FAutomationTestBase* InTest, const bool bInHold) : Test(InTest), bHold(bInHold) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > (bHold ? 400.0 : 120.0))
			{
				if (!bHold)
				{
					Test->AddError(FString::Printf(TEXT("Timed out at stage %d"), Stage));
				}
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
			UChaosImpactPhonePadSubsystem* Pads = UChaosImpactPhonePadSubsystem::Get(World);
			if (Socket.IsValid() && Socket->IsConnected() && Now - PingAt > 1.0)
			{
				PingAt = Now;
				Socket->Send(TEXT("p"));
			}
			if (!PC || !Menu || !PC->GetPawn() || !State || !Pads || Now < NextAt)
			{
				return false;
			}
			const auto Next = [this, Now](const double Seconds) { ++Stage; NextAt = Now + Seconds; return false; };
			const auto Heard = [this](const TCHAR* Start)
			{
				return Messages->ContainsByPredicate([Start](const FString& M) { return M.StartsWith(Start); });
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
				Pads->Start();
				UE_LOG(LogTemp, Display, TEXT("PHONEPAINT open %s"), *Pads->GetJoinUrl());
				if (bHold)
				{
					// (Held: a phone or a browser tries it; closed after a while.)
					return Next(300.0);
				}
				FString Url = Pads->GetJoinUrl();
				const int32 Port = FCString::Atoi(*Url.Mid(Url.Find(TEXT(":"), ESearchCase::IgnoreCase, ESearchDir::FromEnd) + 1));
				const FString Key = Url.Mid(Url.Find(TEXT("k=")) + 2);
				FModuleManager::LoadModuleChecked<FWebSocketsModule>(TEXT("WebSockets"));
				Messages = MakeShared<TArray<FString>>();
				Socket = FWebSocketsModule::Get().CreateWebSocket(FString::Printf(TEXT("ws://127.0.0.1:%d/ws?k=%s"), Port, *Key), TEXT(""));
				TSharedPtr<IWebSocket> Line = Socket;
				TSharedPtr<TArray<FString>> Into = Messages;
				Socket->OnConnected().AddLambda([Line]() { Line->Send(TEXT("h,qa-phone-paint")); });
				Socket->OnMessage().AddLambda([Into](const FString& M) { Into->Add(M); });
				Socket->Connect();
				return Next(3.0);
			}
			case 4:
			{
				Test->TestTrue(TEXT("The phone hears it is in ペイント"), Heard(TEXT("s,paint,")));
				Test->TestTrue(TEXT("...its palette"), Heard(TEXT("pp,13,")));
				Test->TestTrue(TEXT("...the brush"), Heard(TEXT("pq,1,")));
				Test->TestTrue(TEXT("...and pictures of the view"), Heard(TEXT("pf,")));
				// A stroke across the middle of the view, as a finger draws it.
				Before = PhonePaintDrawn(Edit);
				Socket->Send(TEXT("q,colour,ff2040"));
				Socket->Send(TEXT("q,pen,0,380,330"));
				for (int32 Step = 1; Step <= 8; ++Step)
				{
					Socket->Send(FString::Printf(TEXT("q,pen,1,%d,%d"), 380 + Step * 30, 330 + Step * 6));
				}
				Socket->Send(TEXT("q,pen,2,620,380"));
				return Next(1.0);
			}
			case 5:
			{
				const int32 After = PhonePaintDrawn(Edit);
				UE_LOG(LogTemp, Display, TEXT("PHONEPAINT drawn %d -> %d"), Before, After);
				Test->TestTrue(TEXT("The phone's finger draws on the model"), After > Before + 100);
				Test->TestTrue(TEXT("...in the colour it picked"), Studio->GetBrush().Colour == FColor(0xff, 0x20, 0x40));
				YawBefore = Studio->GetViewYaw();
				Socket->Send(TEXT("q,tool,1"));
				Socket->Send(TEXT("q,view,40,0,1000,0,0"));
				Socket->Send(TEXT("q,slider,0,800"));
				return Next(0.6);
			}
			case 6:
				Test->TestTrue(TEXT("Its eraser chosen"), Studio->GetTool() == UChaosImpactPaintStudio::ETool::Eraser);
				Test->TestTrue(TEXT("Its two fingers turn the view"), FMath::Abs(Studio->GetViewYaw() - YawBefore) > 10.0f);
				Test->TestTrue(TEXT("Its size slider"), FMath::IsNearlyEqual(Studio->GetBrushAmount(0), 0.8f, 0.02f));
				Test->TestTrue(TEXT("The brush told back (the eraser)"), Messages->ContainsByPredicate([](const FString& M) { return M.StartsWith(TEXT("pq,1,1,")); }));
				Socket->Send(TEXT("q,undo"));
				Socket->Send(TEXT("q,quit"));
				return Next(1.0);
			case 7:
				Test->TestFalse(TEXT("やめる from the phone closes ペイント"), Studio->IsOpen());
				Socket->Close();
				PC->CloseColourEdit();
				return Next(1.0);
			default:
				if (bHold && Studio && Studio->IsOpen())
				{
					Studio->Finish(false);
					PC->CloseColourEdit();
				}
				if (Colours.IsValid())
				{
					Colours->SetRecentForTests(RecentBefore);
				}
				PC->ShowMenuScreen(EChaosImpactScreen::Playing);
				return true;
			}
		}

	private:
		FAutomationTestBase* Test = nullptr;
		bool bHold = false;
		TWeakObjectPtr<UChaosImpactColourSubsystem> Colours;
		TArray<FColor> RecentBefore;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		double PingAt = 0.0;
		int32 Stage = 0;
		int32 Guard = 0;
		int32 Before = 0;
		float YawBefore = 0.0f;
		TSharedPtr<IWebSocket> Socket;
		TSharedPtr<TArray<FString>> Messages = MakeShared<TArray<FString>>();
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPhonePaintTest, "ChaosImpact.PhonePad.Paint",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPhonePaintTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPhonePaintCommand(this, false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPhonePaintHoldTest, "ChaosImpact.PhonePadQA.PaintHold",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPhonePaintHoldTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPhonePaintCommand(this, true));
	return true;
}

#endif

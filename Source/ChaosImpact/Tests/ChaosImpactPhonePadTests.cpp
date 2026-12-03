#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosImpact.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactCharacterSelect.h"
#include "ChaosImpactNameEntry.h"
#include "ChaosImpactHints.h"
#include "ChaosImpactResults.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactSettings.h"
#include "ChaosImpactPhonePad.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactScreen.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "IWebSocket.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Modules/ModuleManager.h"
#include "UnrealClient.h"
#include "WebSocketsModule.h"

namespace
{
	UWorld* PpWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.World() && Context.World()->IsGameWorld())
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	/** A phone's line, as the page opens it (on this machine: 127.0.0.1 in place of the network address). */
	TSharedPtr<IWebSocket> PpConnect(const UChaosImpactPhonePadSubsystem* Pads, const FString& ClientId, TSharedPtr<TArray<FString>> Heard)
	{
		FString Url = Pads->GetJoinUrl();
		const int32 Port = FCString::Atoi(*Url.Mid(Url.Find(TEXT(":"), ESearchCase::IgnoreCase, ESearchDir::FromEnd) + 1));
		const FString Key = Url.Mid(Url.Find(TEXT("k=")) + 2);
		FModuleManager::LoadModuleChecked<FWebSocketsModule>(TEXT("WebSockets"));
		TSharedPtr<IWebSocket> Socket = FWebSocketsModule::Get().CreateWebSocket(FString::Printf(TEXT("ws://127.0.0.1:%d/ws?k=%s"), Port, *Key), TEXT(""));
		Socket->OnConnected().AddLambda([Socket, ClientId]() { Socket->Send(TEXT("h,") + ClientId); });
		Socket->OnMessage().AddLambda([Heard](const FString& Message) { Heard->Add(Message); });
		Socket->Connect();
		return Socket;
	}

	/**
	 * スマホをつなぐ on 人数選択 (two players: the keyboard first, then a phone): the panel and its QR code (written out for
	 * a reader to check: Saved/PhoneQA/qr.png), a phone connected, its button press takes 2P, and once confirmed the phone is
	 * 2P's device.
	 */
	class FPhonePadJoinCommand : public IAutomationLatentCommand
	{
	public:
		explicit FPhonePadJoinCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = PpWorld();
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			UChaosImpactMenuWidget* Menu = PC ? PC->GetMenuWidget() : nullptr;
			UChaosImpactPhonePadSubsystem* Pads = UChaosImpactPhonePadSubsystem::Get(World);
			if (Now - StartedAt > 120.0)
			{
				Test->AddError(FString::Printf(TEXT("Timed out at step %d"), Step));
				return true;
			}
			if (Socket.IsValid() && Socket->IsConnected() && Now - PingAt > 1.0)
			{
				PingAt = Now;
				Socket->Send(TEXT("p"));
			}
			if (!PC || !Menu || !Pads || !PC->GetPawn() || Now < NextAt || Now - StartedAt < 4.0)
			{
				return false;
			}
			const auto Shot = [](const TCHAR* Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PhoneQA"), Name), true, false);
			};
			// (The test phone's place: the first connected one; an earlier test's may still be kept.)
			int32 Mine = 0;
			for (int32 Slot = UChaosImpactPhonePadSubsystem::MaxPhones - 1; Slot >= 0; --Slot)
			{
				Mine = Pads->GetPhone(Slot).bConnected ? Slot : Mine;
			}
			switch (Step)
			{
			case 0:
				// (2026-12-01, the user: on モード選択 the tiles' words showed through the panel.) The panel over モード選択
				// first: opened, pictured (phone_mode_panel.png), closed again.
				if (ModePanel == 0)
				{
					PC->ShowMenuScreen(EChaosImpactScreen::ModeSelect);
					ModePanel = 1;
					NextAt = Now + 1.0;
					return false;
				}
				if (ModePanel == 1)
				{
					Menu->SetPhonePanelForTests(true);
					ModePanel = 2;
					NextAt = Now + 1.0;
					return false;
				}
				if (ModePanel == 2)
				{
					Shot(TEXT("phone_mode_panel.png"));
					ModePanel = 3;
					NextAt = Now + 0.5;
					return false;
				}
				Menu->SetPhonePanelForTests(false);
				NextAt = Now + 1.0;
				break;
			case 1:
				PC->ShowMenuScreen(EChaosImpactScreen::TrainingSetup);
				PC->PrepareTrainingControllerAssignment(2);
				NextAt = Now + 1.5;
				break;
			case 2:
				Test->TestEqual(TEXT("人数選択"), PC->GetCurrentScreen(), EChaosImpactScreen::ControllerAssignment);
				PC->RegisterKeyboardMouseJoin();
				Shot(TEXT("phone_0_screen.png"));
				Menu->SetPhonePanelForTests(true);
				NextAt = Now + 1.0;
				break;
			case 3:
			{
				Test->TestTrue(TEXT("Serving"), Pads->IsRunning());
				UE_LOG(LogChaosImpact, Log, TEXT("PHONEQA url %s"), *Pads->GetJoinUrl());
				// The code as an image (8 pixels a module, 4 modules of white round it).
				const ChaosImpactQr::FCode& Code = Pads->GetQr();
				const int32 Cell = 8, Edge = 4, Side = (Code.Size + Edge * 2) * Cell;
				FImage Image(Side, Side, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
				TArrayView64<FColor> Pixels = Image.AsBGRA8();
				for (int32 Y = 0; Y < Side; ++Y)
				{
					for (int32 X = 0; X < Side; ++X)
					{
						Pixels[static_cast<int64>(Y) * Side + X] = Code.IsDark(X / Cell - Edge, Y / Cell - Edge) ? FColor::Black : FColor::White;
					}
				}
				FImageUtils::SaveImageByExtension(*FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PhoneQA"), TEXT("qr.png")), Image);
				Shot(TEXT("phone_1_panel.png"));
				Heard = MakeShared<TArray<FString>>();
				Socket = PpConnect(Pads, TEXT("qa-phone"), Heard);
				// (Time for the page to be fetched from outside: see the test's notes.)
				NextAt = Now + 6.0;
				break;
			}
			case 4:
			{
				const UChaosImpactPhonePadSubsystem::FPhoneStatus Phone = Pads->GetPhone(Mine);
				Test->TestTrue(TEXT("The phone is connected"), Phone.bInUse && Phone.bConnected);
				Test->TestTrue(TEXT("It hears where it stands"), Heard->ContainsByPredicate([](const FString& M) { return M.StartsWith(TEXT("s,")); }));
				// A (jump) pressed and let go: 2P taken.
				if (Socket.IsValid())
				{
					Socket->Send(TEXT("i,1,0,0,0,0"));
				}
				NextAt = Now + 0.15;
				break;
			}
			case 5:
				if (Socket.IsValid())
				{
					Socket->Send(TEXT("i,0,0,0,0,0"));
				}
				NextAt = Now + 1.2;
				break;
			case 6:
				Test->TestTrue(TEXT("Its press took 2P"), PC->IsInputAssignedToPlayer(1));
				Test->TestEqual(TEXT("...the panel says 2P"), Pads->GetPhone(Mine).PlayerIndex, 1);
				Shot(TEXT("phone_2_joined.png"));
				Menu->SetPhonePanelForTests(false);
				NextAt = Now + 0.8;
				break;
			case 7:
				PC->ConfirmControllerAssignments();
				NextAt = Now + 4.0;
				break;
			case 8:
			{
				Test->TestEqual(TEXT("Once confirmed: the phone is 2P's"), Pads->GetPhone(Mine).PlayerIndex, 1);
				Test->TestTrue(TEXT("...and it hears 2P"), Heard->ContainsByPredicate([](const FString& M) { return M.StartsWith(TEXT("s,")) && M.Contains(TEXT(",2,")); }));
				Shot(TEXT("phone_3_select.png"));
				if (Socket.IsValid())
				{
					Socket->Close();
				}
				return true;
			}
			default:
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
		int32 ModePanel = 0;
		double PingAt = 0.0;
		TSharedPtr<IWebSocket> Socket;
		TSharedPtr<TArray<FString>> Heard;
	};

	/**
	 * A phone playing: in training, a connected phone given to P1; its stick walks the character, its A jumps, the map comes
	 * (with this player marked), and a hit makes it vibrate.
	 */
	class FPhonePadDriveCommand : public IAutomationLatentCommand
	{
	public:
		explicit FPhonePadDriveCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = PpWorld();
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			AChaosImpactCharacter* Pawn = PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
			UChaosImpactPhonePadSubsystem* Pads = UChaosImpactPhonePadSubsystem::Get(World);
			if (Now - StartedAt > 90.0)
			{
				Test->AddError(FString::Printf(TEXT("Timed out at step %d"), Step));
				return true;
			}
			if (!PC || !Pawn || !Pads || Now < NextAt || Now - StartedAt < 6.0)
			{
				return false;
			}
			switch (Step)
			{
			case 0:
				Test->TestTrue(TEXT("Serving"), Pads->Start());
				Heard = MakeShared<TArray<FString>>();
				Socket = PpConnect(Pads, TEXT("qa-drive"), Heard);
				NextAt = Now + 2.0;
				break;
			case 1:
			{
				const UChaosImpactPhonePadSubsystem::FPhoneStatus Phone = Pads->GetPhone(0);
				Test->TestTrue(TEXT("Connected"), Phone.bConnected);
				// The phone is P1's (as the 人数選択 screen would make it).
				IPlatformInputDeviceMapper::Get().Internal_MapInputDeviceToUser(FInputDeviceId::CreateFromInternalId(Phone.InputDeviceId),
					PC->GetPlatformUserId(), EInputDeviceConnectionState::Connected);
				From = Pawn->GetActorLocation();
				Socket->Send(TEXT("i,0,0,1000,0,0"));
				NextAt = Now + 1.5;
				break;
			}
			case 2:
			{
				const float Walked = static_cast<float>(FVector::Dist2D(Pawn->GetActorLocation(), From));
				UE_LOG(LogChaosImpact, Log, TEXT("PHONEQA walked %.0f"), Walked);
				Test->TestTrue(TEXT("The phone's stick walks"), Walked > 200.0f);
				Straight = Walked;
				// (2026-11-23, the user: diagonals were slow.) Pushed all the way on a slant: as fast as straight.
				From = Pawn->GetActorLocation();
				Socket->Send(TEXT("i,0,707,707,0,0"));
				NextAt = Now + 1.5;
				Step = 99;
				break;
			}
			case 100:
			{
				const float Slanted = static_cast<float>(FVector::Dist2D(Pawn->GetActorLocation(), From));
				UE_LOG(LogChaosImpact, Log, TEXT("PHONEQA straight %.0f, slanted %.0f"), Straight, Slanted);
				Test->TestTrue(TEXT("A slanted stick is as fast as a straight one"), Slanted > Straight * 0.92f);
				// Half way: about half the speed (no dead zone eating it).
				From = Pawn->GetActorLocation();
				Socket->Send(TEXT("i,0,0,500,0,0"));
				NextAt = Now + 1.5;
				break;
			}
			case 101:
			{
				const float Half = static_cast<float>(FVector::Dist2D(Pawn->GetActorLocation(), From));
				UE_LOG(LogChaosImpact, Log, TEXT("PHONEQA half push %.0f"), Half);
				Test->TestTrue(TEXT("Half a push: a slower walk, not a stop"), Half > Straight * 0.2f && Half < Straight * 0.9f);
				Socket->Send(TEXT("i,0,0,0,0,0"));
				NextAt = Now + 0.6;
				Step = 2;
				break;
			}
			case 3:
				GroundZ = Pawn->GetActorLocation().Z;
				Socket->Send(TEXT("i,1,0,0,0,0"));
				NextAt = Now + 0.12;
				break;
			case 4:
				Socket->Send(TEXT("i,0,0,0,0,0"));
				NextAt = Now + 0.18;
				break;
			case 5:
			{
				const float Rose = static_cast<float>(Pawn->GetActorLocation().Z - GroundZ);
				UE_LOG(LogChaosImpact, Log, TEXT("PHONEQA jumped %.0f"), Rose);
				Test->TestTrue(TEXT("Its A jumps"), Rose > 30.0f);
				Test->TestTrue(TEXT("The map comes, this player marked"), Heard->ContainsByPredicate([](const FString& M)
				{
					return M.StartsWith(TEXT("m,")) && M.Contains(TEXT(";P,"));
				}));
				Test->TestTrue(TEXT("It hears play"), Heard->ContainsByPredicate([](const FString& M) { return M.StartsWith(TEXT("s,play")); }));
				// The 全体マップ's picture: filmed, its number in the map messages.
				Test->TestTrue(TEXT("The map's picture is numbered"), Heard->ContainsByPredicate([](const FString& M)
				{
					TArray<FString> Head;
					M.Left(M.Find(TEXT(";")) == INDEX_NONE ? M.Len() : M.Find(TEXT(";"))).ParseIntoArray(Head, TEXT(","));
					return Head.Num() >= 3 && Head[0] == TEXT("m") && FCString::Atoi(*Head[2]) > 0;
				}));
				// A name to write: the phone is told, writes it on its own keyboard.
				Entry = MakeUnique<FChaosImpactNameEntry>();
				Entry->Open(TEXT("ab"), TEXT("ニックネーム"), 0);
				NextAt = Now + 0.8;
				break;
			}
			case 6:
				Test->TestTrue(TEXT("The phone hears the name entry"), Heard->ContainsByPredicate([](const FString& M) { return M.StartsWith(TEXT("k,1,")) && M.EndsWith(TEXT(",ab,8")); }));
				// あいう
				Socket->Send(TEXT("t,%E3%81%82%E3%81%84%E3%81%86"));
				NextAt = Now + 0.6;
				break;
			case 7:
			{
				FString Written;
				Test->TestTrue(TEXT("Its name is taken and finished"), Entry->ConsumeResult(Written) == FChaosImpactNameEntry::EResult::Done);
				Test->TestEqual(TEXT("...as written on the phone"), Written, FString(TEXT("あいう")));
				Entry.Reset();
				Socket->Close();
				NextAt = Now + 1.0;
				break;
			}
			default:
				Test->TestFalse(TEXT("Gone: no longer connected"), Pads->GetPhone(0).bConnected);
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
		FVector From = FVector::ZeroVector;
		float Straight = 0.0f;
		double GroundZ = 0.0;
		TSharedPtr<IWebSocket> Socket;
		TSharedPtr<TArray<FString>> Heard;
		TUniquePtr<FChaosImpactNameEntry> Entry;
	};

	/** モード選択's スマホをつなぐ (PC版): reached with the arrows (訓練場 then up), its panel opened and shot, closed with もどる. */
	class FPhonePadModeMenuCommand : public IAutomationLatentCommand
	{
	public:
		explicit FPhonePadModeMenuCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StartedAt > 60.0)
			{
				Test->AddError(TEXT("Timed out."));
				return true;
			}
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				World = Context.World() && Context.World()->IsGameWorld() ? Context.World() : World;
			}
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			UChaosImpactMenuWidget* Menu = PC ? PC->GetMenuWidget() : nullptr;
			if (!PC || !Menu || !PC->GetPawn() || Now < NextAt)
			{
				return false;
			}
			const auto Shot = [](const FString& Name)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PhonePadQA"), Name), true, false);
			};
			switch (Stage++)
			{
			case 0:
				PC->ShowMenuScreen(EChaosImpactScreen::ModeSelect);
				NextAt = Now + 1.6;
				return false;
			case 1:
				// (The 訓練場 invitation, if it came: あとで.)
				Menu->HandleAnyUserKeyDown(FKeyEvent(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0));
				NextAt = Now + 0.8;
				return false;
			case 2:
				// A phone, alone with P1: its D-pad works the menu, as a controller plugged in does; the hints then name its buttons.
				if (UChaosImpactPhonePadSubsystem* Pads = UChaosImpactPhonePadSubsystem::Get(PC))
				{
					Pads->Start();
					Heard = MakeShared<TArray<FString>>();
					Socket = PpConnect(Pads, TEXT("qa-menu"), Heard);
				}
				NextAt = Now + 2.5;
				return false;
			case 3:
				Menu->SelectEntry(0);
				Socket->Send(TEXT("i,32768,0,0,0,0"));
				NextAt = Now + 0.15;
				return false;
			case 4:
				Socket->Send(TEXT("i,0,0,0,0,0"));
				NextAt = Now + 0.5;
				return false;
			case 5:
				Test->TestEqual(TEXT("The phone's D-pad → moves the mode menu (P1's, one player here)"), Menu->GetSelectedIndex(), 1);
				Test->TestEqual(TEXT("...and the hints name its buttons"), ChaosImpactHints::Confirm(EChaosImpactDevice::Xbox), FString(TEXT("［決定］")));
				Socket->Close();
				Menu->SelectEntry(0);
				Menu->Navigate(EKeys::Right);
				Menu->Navigate(EKeys::Right);
				Menu->Navigate(EKeys::Up);
				Test->TestEqual(TEXT("Up from 訓練場 lands on スマホをつなぐ"), Menu->GetSelectedIndex(), 9);
				NextAt = Now + 0.6;
				return false;
			case 6:
				Shot(TEXT("mode_phone_button.png"));
				Menu->ConfirmSelection();
				Test->TestTrue(TEXT("Its panel opens"), Menu->IsPhonePanelOpen());
				NextAt = Now + 1.0;
				return false;
			case 7:
				Shot(TEXT("mode_phone_panel.png"));
				Menu->Navigate(EKeys::Down);
				Test->TestEqual(TEXT("Nothing moves under it"), Menu->GetSelectedIndex(), 9);
				NextAt = Now + 0.6;
				return false;
			case 8:
				Menu->GoBack();
				Test->TestFalse(TEXT("もどる closes it"), Menu->IsPhonePanelOpen());
				Test->TestTrue(TEXT("...and stays on the mode menu"), PC->GetCurrentScreen() == EChaosImpactScreen::ModeSelect);
				Test->TestEqual(TEXT("...on its button"), Menu->GetSelectedIndex(), 9);
				Menu->Navigate(EKeys::Down);
				Test->TestEqual(TEXT("Down from it to 訓練場"), Menu->GetSelectedIndex(), 6);
				if (UChaosImpactPhonePadSubsystem* Pads = UChaosImpactPhonePadSubsystem::Get(PC))
				{
					const FString Code = Pads->GetConnectCode();
					Test->TestTrue(FString::Printf(TEXT("A connect code (%s)"), *Code), Code.Len() >= 10 && Code.Contains(TEXT("-")));
				}
				PC->ShowMenuScreen(EChaosImpactScreen::Playing);
				return true;
			default:
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Stage = 0;
		TSharedPtr<IWebSocket> Socket;
		TSharedPtr<TArray<FString>> Heard;
	};
	/**
	 * A phone as 1P, alone (2026-11-23, the user: "1P にしたら操作不能"): 人数選択 for one, the phone's press takes 1P, its
	 * own presses go through the character select into play, and there its stick walks.
	 */
	class FPhonePadSoloCommand : public IAutomationLatentCommand
	{
	public:
		explicit FPhonePadSoloCommand(FAutomationTestBase* InTest, const int32 InPlayers) : Test(InTest), Players(InPlayers) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = PpWorld();
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			UChaosImpactPhonePadSubsystem* Pads = UChaosImpactPhonePadSubsystem::Get(World);
			if (Now - StartedAt > 150.0)
			{
				Test->AddError(FString::Printf(TEXT("Timed out at step %d (screen %d)"), Step, PC ? static_cast<int32>(PC->GetCurrentScreen()) : -1));
				return true;
			}
			if (Socket.IsValid() && Socket->IsConnected() && Now - PingAt > 1.0)
			{
				PingAt = Now;
				Socket->Send(TEXT("p"));
			}
			if (!PC || !Pads || Now < NextAt || Now - StartedAt < 4.0)
			{
				return false;
			}
			const auto Press = [this](const uint32 Bits)
			{
				Socket->Send(FString::Printf(TEXT("i,%u,0,0,0,0"), Bits));
			};
			switch (Step)
			{
			case 0:
				Pads->Start();
				Heard = MakeShared<TArray<FString>>();
				Socket = PpConnect(Pads, TEXT("qa-solo"), Heard);
				PC->ShowMenuScreen(EChaosImpactScreen::ModeSelect);
				NextAt = Now + 2.0;
				break;
			case 1:
				PC->ShowMenuScreen(EChaosImpactScreen::TrainingSetup);
				PC->PrepareTrainingControllerAssignment(Players);
				NextAt = Now + 1.5;
				break;
			case 2:
				Test->TestEqual(TEXT("人数選択"), PC->GetCurrentScreen(), EChaosImpactScreen::ControllerAssignment);
				Press(1);
				NextAt = Now + 0.15;
				break;
			case 3:
				Press(0);
				NextAt = Now + 1.0;
				break;
			case 4:
				Test->TestTrue(TEXT("The phone's press took 1P"), PC->IsInputAssignedToPlayer(0) && PC->FindJoinedPlayerForDevice(Pads->GetPhone(Mine(Pads)).InputDeviceId) == 0);
				if (Players > 1)
				{
					PC->RegisterKeyboardMouseJoin();
				}
				NextAt = Now + 0.6;
				break;
			case 5:
				PC->ConfirmControllerAssignments();
				NextAt = Now + 2.0;
				break;
			case 6:
				// Through whatever comes (character select, the stage...) with the phone's A (and the keyboard's Enter for 2P), until play.
				if (PC->GetCurrentScreen() == EChaosImpactScreen::Playing && PC->GetPawn())
				{
					NextAt = Now + 2.5;
					break;
				}
				Press(Toggle ? 0 : 1);
				if (Players > 1 && !Toggle && PC->GetMenuWidget())
				{
					PC->GetMenuWidget()->HandleAnyUserKeyDown(FKeyEvent(EKeys::Enter, FModifierKeysState(), 0, false, 0, 0));
				}
				Toggle = !Toggle;
				NextAt = Now + 0.35;
				return false;
			case 7:
			{
				Press(0);
				ULocalPlayer* First = World->GetFirstLocalPlayerFromController();
				(void)First;
				Pawn = Cast<AChaosImpactCharacter>(PC->GetPawn());
				From = Pawn.IsValid() ? Pawn->GetActorLocation() : FVector::ZeroVector;
				Socket->Send(TEXT("i,0,0,1000,0,0"));
				NextAt = Now + 1.5;
				break;
			}
			case 8:
			{
				const float Walked = Pawn.IsValid() ? static_cast<float>(FVector::Dist2D(Pawn->GetActorLocation(), From)) : 0.0f;
				UE_LOG(LogChaosImpact, Log, TEXT("PHONEQA solo(%d) walked %.0f"), Players, Walked);
				Test->TestTrue(TEXT("1P's phone walks 1P"), Walked > 200.0f);
				Test->TestTrue(TEXT("...and it hears it plays 1P"), Heard->ContainsByPredicate([](const FString& M) { return M.StartsWith(TEXT("s,play,1,")); }));
				Socket->Send(TEXT("i,0,0,0,0,0"));
				if (Players > 1)
				{
					Socket->Close();
					return true;
				}
				if (!Pawn.IsValid())
				{
					Socket->Close();
					return true;
				}
				// (2026-11-24) 片手モード on the page: the thumb on the field walks only; 投げる (RT) held charges, its drag aims
				// (the right stick), let go throws.
				Socket->Send(TEXT("oh,1"));
				Pawn->GiveBallsForTests(EChaosImpactBallType::Normal, EChaosImpactBallType::Normal);
				{
					FActorSpawnParameters Params;
					Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
					UClass* Other = LoadClass<AChaosImpactCharacter>(nullptr, TEXT("/Game/ChaosImpact/solo/BP_SoloEnemy.BP_SoloEnemy_C"));
					Target = Other ? World->SpawnActor<AChaosImpactCharacter>(Other, Pawn->GetActorLocation() + Pawn->GetActorForwardVector() * 900.0f,
						FRotator::ZeroRotator, Params) : nullptr;
				}
				Socket->Send(TEXT("od,1"));
				Socket->Send(TEXT("i,0,0,600,0,0"));
				NextAt = Now + 0.7;
				Step = 90;
				return false;
			}
			case 90:
				Test->TestFalse(TEXT("Phone 片手モード: walking does not charge"), Pawn.IsValid() && Pawn->IsChargingThrow());
				Socket->Send(TEXT("od,0"));
				Socket->Send(TEXT("i,128,0,0,0,0"));
				NextAt = Now + 0.6;
				Step = 9;
				return false;
			case 9:
				Test->TestTrue(TEXT("Phone 片手モード: 投げる held charges"), Pawn.IsValid() && Pawn->IsChargingThrow());
				Socket->Send(TEXT("i,128,0,0,0,1000"));
				Socket->Send(TEXT("i,0,0,0,0,0"));
				NextAt = Now + 0.6;
				Step = 10;
				return false;
			case 10:
				Test->TestEqual(TEXT("Phone 片手モード: let go, thrown"), Pawn.IsValid() ? Pawn->GetCarriedBallCount() : -1, 1);
				// A tap on 投げる: the other.
				Socket->Send(TEXT("i,128,0,0,0,0"));
				NextAt = Now + 0.08;
				Step = 100;
				return false;
			case 100:
				Socket->Send(TEXT("i,0,0,0,0,0"));
				NextAt = Now + 0.6;
				Step = 11;
				return false;
			case 11:
				Test->TestEqual(TEXT("Phone 片手モード: a tap on 投げる throws the other"), Pawn.IsValid() ? Pawn->GetCarriedBallCount() : -1, 0);
				Socket->Send(TEXT("oh,0"));
				if (Target.IsValid())
				{
					Target->Destroy();
				}
				Socket->Close();
				return true;
			default:
				return true;
			}
			++Step;
			return false;
		}

	private:
		static int32 Mine(const UChaosImpactPhonePadSubsystem* Pads)
		{
			int32 Slot = 0;
			for (int32 Index = UChaosImpactPhonePadSubsystem::MaxPhones - 1; Index >= 0; --Index)
			{
				Slot = Pads->GetPhone(Index).bConnected ? Index : Slot;
			}
			return Slot;
		}

		FAutomationTestBase* Test;
		int32 Players = 1;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		double PingAt = 0.0;
		int32 Step = 0;
		bool Toggle = false;
		FVector From = FVector::ZeroVector;
		TWeakObjectPtr<AChaosImpactCharacter> Pawn;
		TWeakObjectPtr<AChaosImpactCharacter> Target;
		TSharedPtr<IWebSocket> Socket;
		TSharedPtr<TArray<FString>> Heard;
	};
	/** QA: the PC's 全体マップ opened and shot (Saved/PhonePadQA/pc_map.png), then held open a while for a phone to be compared. */
	class FPhonePadMapCompareCommand : public IAutomationLatentCommand
	{
	public:
		explicit FPhonePadMapCompareCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = PpWorld();
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			if (!PC || !PC->GetPawn() || Now < NextAt || Now - StartedAt < 6.0)
			{
				return Now - StartedAt > 200.0;
			}
			switch (Step++)
			{
			case 0:
				PC->SetOverviewMapOpen(true);
				NextAt = Now + 2.0;
				return false;
			case 1:
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PhonePadQA"), TEXT("pc_map.png")), true, false);
				NextAt = Now + 90.0;
				return false;
			default:
				PC->SetOverviewMapOpen(false);
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Step = 0;
	};
	/** QA (2026-11-23, the user: ソロで突然処理落ち): a phone walking a ソロ stage, the frames timed (none long, the map picture made). */
	class FPhonePadSoloPerfCommand : public IAutomationLatentCommand
	{
	public:
		explicit FPhonePadSoloPerfCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = PpWorld();
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			UChaosImpactPhonePadSubsystem* Pads = UChaosImpactPhonePadSubsystem::Get(World);
			if (Now - StartedAt > 120.0)
			{
				Test->AddError(FString::Printf(TEXT("Timed out at step %d"), Step));
				return true;
			}
			if (Step == 2)
			{
				// Timing every frame while walking round in circles.
				const double Frame = Now - LastFrameAt;
				LastFrameAt = Now;
				if (Frame < 1.0)
				{
					Worst = FMath::Max(Worst, Frame);
					Total += Frame;
					++Frames;
					Slow += Frame > 0.05 ? 1 : 0;
				}
				const float Angle = static_cast<float>(Now - WalkFrom) * 1.5f;
				if (Now - SentAt > 0.08)
				{
					SentAt = Now;
					Socket->Send(FString::Printf(TEXT("i,0,%d,%d,0,0"), FMath::RoundToInt(FMath::Cos(Angle) * 1000.0f), FMath::RoundToInt(FMath::Sin(Angle) * 1000.0f)));
				}
				if (Now - WalkFrom < 12.0)
				{
					return false;
				}
				Socket->Send(TEXT("i,0,0,0,0,0"));
				const double Average = Frames > 0 ? Total / Frames : 0.0;
				UE_LOG(LogChaosImpact, Log, TEXT("PHONEQA solo perf: %d frames, average %.1f ms, worst %.1f ms, over 50 ms %d"), Frames, Average * 1000.0, Worst * 1000.0, Slow);
				{
					int32 Maps = 0;
					FString LastStatus, LastMap;
					for (const FString& M : *Heard)
					{
						Maps += M.StartsWith(TEXT("m,")) ? 1 : 0;
						LastStatus = M.StartsWith(TEXT("s,")) ? M : LastStatus;
						LastMap = M.StartsWith(TEXT("m,")) ? M.Left(80) : LastMap;
					}
					UE_LOG(LogChaosImpact, Log, TEXT("PHONEQA solo perf: %d map messages, last status '%s', last map '%s'"), Maps, *LastStatus, *LastMap);
					const AChaosImpactGameState* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
					UE_LOG(LogChaosImpact, Log, TEXT("PHONEQA solo screen %d active %d results %d phase %d match %d"), PC ? static_cast<int32>(PC->GetCurrentScreen()) : -1,
						PC && PC->IsGameplayActive(), PC && PC->GetResultsView() && PC->GetResultsView()->IsActive(), Match ? static_cast<int32>(Match->Phase) : -1, Match != nullptr);
				}
				Test->TestTrue(TEXT("No long stalls (none over 50 ms but the odd one)"), Slow <= 3);
				{
					// While walking about, the map mostly drawn over its picture (not waiting for a new one each step).
					int32 Maps = 0, Pictured = 0;
					for (const FString& M : *Heard)
					{
						TArray<FString> Head;
						M.Left(M.Find(TEXT(";")) == INDEX_NONE ? M.Len() : M.Find(TEXT(";"))).ParseIntoArray(Head, TEXT(","));
						if (Head.Num() >= 3 && Head[0] == TEXT("m"))
						{
							++Maps;
							Pictured += FCString::Atoi(*Head[2]) > 0 ? 1 : 0;
						}
					}
					UE_LOG(LogChaosImpact, Log, TEXT("PHONEQA solo perf: %d of %d map messages over a picture"), Pictured, Maps);
					Test->TestTrue(TEXT("The map stays over its picture"), Maps > 0 && Pictured * 10 >= Maps * 8);
				}
				Test->TestTrue(TEXT("The map picture comes"), Heard->ContainsByPredicate([](const FString& M)
				{
					TArray<FString> Head;
					M.Left(M.Find(TEXT(";")) == INDEX_NONE ? M.Len() : M.Find(TEXT(";"))).ParseIntoArray(Head, TEXT(","));
					return Head.Num() >= 3 && Head[0] == TEXT("m") && FCString::Atoi(*Head[2]) > 0;
				}));
				Socket->Close();
				return true;
			}
			if (!PC || !Pads || !PC->GetPawn() || Now < NextAt || Now - StartedAt < 8.0)
			{
				return false;
			}
			switch (Step)
			{
			case 0:
				Pads->Start();
				Heard = MakeShared<TArray<FString>>();
				Socket = PpConnect(Pads, TEXT("qa-soloperf"), Heard);
				// (A ソロ stage opened straight lands on the title: into play, as from the world map.)
				PC->ShowMenuScreen(EChaosImpactScreen::Playing);
				NextAt = Now + 3.0;
				break;
			case 1:
				WalkFrom = Now;
				LastFrameAt = Now;
				break;
			default:
				break;
			}
			++Step;
			return false;
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		int32 Step = 0;
		double WalkFrom = 0.0, LastFrameAt = 0.0, SentAt = 0.0, Worst = 0.0, Total = 0.0;
		int32 Frames = 0, Slow = 0;
		TSharedPtr<IWebSocket> Socket;
		TSharedPtr<TArray<FString>> Heard;
	};
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPhonePadJoinTest, "ChaosImpact.PhonePad.Join",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPhonePadJoinTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPhonePadJoinCommand(this));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPhonePadDriveTest, "ChaosImpact.PhonePad.Drive",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPhonePadDriveTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPhonePadDriveCommand(this));
	return true;
}

#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPhonePadModeMenuTest, "ChaosImpact.PhonePad.ModeMenu",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FChaosImpactPhonePadModeMenuTest::RunTest(const FString&)
{
	if (UChaosImpactMenuWidget::IsPhoneBuild())
	{
		return true;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FPhonePadModeMenuCommand(this));
	return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPhonePadSoloTest, "ChaosImpact.PhonePad.Solo1P",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPhonePadSoloTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPhonePadSoloCommand(this, 1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPhonePadP1KeyboardP2Test, "ChaosImpact.PhonePad.Phone1PKeyboard2P",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPhonePadP1KeyboardP2Test::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPhonePadSoloCommand(this, 2));
	return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPhonePadMapCompareTest, "ChaosImpact.PhonePadQA.MapCompare",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPhonePadMapCompareTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPhonePadMapCompareCommand(this));
	return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPhonePadSoloPerfTest, "ChaosImpact.PhonePadQA.SoloPerf",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPhonePadSoloPerfTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPhonePadSoloPerfCommand(this));
	return true;
}

namespace
{
	/**
	 * キャラ選択 on the phone (2026-11-24): a phone that took 1P, on the select screen, is told the roster and its state; a
	 * new nickname written on it is played as; a card tapped is the pick; 決定 makes it ready. The faces it is sent are kept
	 * in Saved/PhonePadQA (run with -CIPhoneQA). Run: /Game/ChaosImpact/Versus/Levels/Lvl_VS_Stage1?CITraining=1
	 */
	class FPhonePadCharaCommand : public IAutomationLatentCommand
	{
	public:
		explicit FPhonePadCharaCommand(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* World = PpWorld();
			AChaosImpactPlayerController* PC = World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
			UChaosImpactPhonePadSubsystem* Pads = UChaosImpactPhonePadSubsystem::Get(World);
			if (Now - StartedAt > 120.0)
			{
				Test->AddError(FString::Printf(TEXT("Chara timed out at step %d (screen %d)"), Step, PC ? static_cast<int32>(PC->GetCurrentScreen()) : -1));
				return true;
			}
			if (Socket.IsValid() && Socket->IsConnected() && Now - PingAt > 1.0)
			{
				PingAt = Now;
				Socket->Send(TEXT("p"));
			}
			if (!PC || !Pads || Now < NextAt || Now - StartedAt < 4.0)
			{
				return false;
			}
			UChaosImpactCharacterSelect* Select = PC->GetMenuWidget() ? PC->GetMenuWidget()->GetCharacterSelect() : nullptr;
			switch (Step)
			{
			case 0:
				Pads->Start();
				Heard = MakeShared<TArray<FString>>();
				Socket = PpConnect(Pads, TEXT("qa-chara"), Heard);
				PC->ShowMenuScreen(EChaosImpactScreen::ModeSelect);
				NextAt = Now + 2.0;
				break;
			case 1:
				PC->ShowMenuScreen(EChaosImpactScreen::TrainingSetup);
				PC->PrepareTrainingControllerAssignment(1);
				NextAt = Now + 1.5;
				break;
			case 2:
				Socket->Send(TEXT("i,1,0,0,0,0"));
				NextAt = Now + 0.15;
				break;
			case 3:
				Socket->Send(TEXT("i,0,0,0,0,0"));
				NextAt = Now + 1.0;
				break;
			case 4:
				PC->ConfirmControllerAssignments();
				NextAt = Now + 2.0;
				break;
			case 5:
				if (PC->GetCurrentScreen() != EChaosImpactScreen::CharacterSelect || !Select || !Select->IsOpen())
				{
					NextAt = Now + 0.3;
					return false;
				}
				// Told it is on the select screen, the roster and its own state.
				Test->TestTrue(TEXT("The phone hears キャラ選択"), Heard->ContainsByPredicate([](const FString& M) { return M.StartsWith(TEXT("s,chara,1,")); }));
				Test->TestTrue(TEXT("...the roster"), Heard->ContainsByPredicate([](const FString& M) { return M.StartsWith(TEXT("cl,")); }));
				Test->TestTrue(TEXT("...its state"), Heard->ContainsByPredicate([](const FString& M) { return M.StartsWith(TEXT("c,1,0,")); }));
				// A new nickname written on it (テスト).
				Socket->Send(TEXT("cnn,%E3%83%86%E3%82%B9%E3%83%88"));
				NextAt = Now + 0.6;
				break;
			case 6:
				Test->TestEqual(TEXT("The phone's nickname played as"), ChaosImpactSettings::GetProfile(Select->GetProfile(0)).Name, FString(TEXT("テスト")));
				// A card tapped: character 3.
				Socket->Send(TEXT("cs,3"));
				NextAt = Now + 0.8;
				break;
			case 7:
				Test->TestEqual(TEXT("The card tapped is the pick"), Select->GetCharacter(0), 3);
				Test->TestTrue(TEXT("...past the icons"), Select->GetStep(0) != UChaosImpactCharacterSelect::EStep::Character);
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PhonePadQA"), TEXT("chara_pc.png")), true, false);
				// (Its colour: the next one.)
				Socket->Send(TEXT("cm,1"));
				NextAt = Now + 1.2;
				break;
			case 8:
				if (Select->GetStep(0) == UChaosImpactCharacterSelect::EStep::Colour)
				{
					Socket->Send(TEXT("cc"));
				}
				NextAt = Now + 0.8;
				break;
			case 9:
				Test->TestTrue(TEXT("決定 on the phone: ready"), Select->IsReady(0));
				// Every face sent (the president's locked one aside) a few seconds on.
				NextAt = Now + 4.0;
				break;
			case 10:
				Test->TestTrue(TEXT("Faces made for the phone"), Heard->ContainsByPredicate([](const FString& M) { return M.StartsWith(TEXT("c,1,")) && !M.Contains(TEXT(",0,0,#")); }));
				Socket->Close();
				return true;
			default:
				return true;
			}
			++Step;
			return false;
		}

	private:
		FAutomationTestBase* Test;
		double StartedAt = FPlatformTime::Seconds();
		double NextAt = 0.0;
		double PingAt = 0.0;
		int32 Step = 0;
		TSharedPtr<IWebSocket> Socket;
		TSharedPtr<TArray<FString>> Heard;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChaosImpactPhonePadCharaTest, "ChaosImpact.PhonePad.CharaSelect",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FChaosImpactPhonePadCharaTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPhonePadCharaCommand(this));
	return true;
}

#endif

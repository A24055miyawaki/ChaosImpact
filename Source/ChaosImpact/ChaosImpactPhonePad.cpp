#include "ChaosImpactPhonePad.h"
#include "Slate/WidgetRenderer.h"
#include "ChaosImpactCharacterSelect.h"
#include "GameFramework/InputSettings.h"
#include "Misc/ScopeLock.h"
#include "HAL/RunnableThread.h"
#include "HAL/Runnable.h"

#include "ChaosImpact.h"
#include "ChaosImpactBall.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactMatchTypes.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactScreen.h"
#include "ChaosImpactSuddenDeathZone.h"
#include "ChaosImpactCrashBall.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactResults.h"
#include "ChaosImpactPaintStudio.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactCustomColour.h"
#include "ImageCore.h"
#include "ChaosImpactNameEntry.h"
#include "ChaosImpactSettings.h"
#include "ChaosImpactStageBase.h"
#include "Blueprint/UserWidget.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Misc/ConfigCacheIni.h"
#include "TextureResource.h"
#include "RHIGPUReadback.h"
#include "RenderingThread.h"
#include "Async/Async.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerState.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "IPAddress.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Sockets.h"
#include "SocketSubsystem.h"

namespace
{
	/** What each bit of a phone's buttons is, as a pad's (the order the page sends them in). */
	const FGamepadKeyNames::Type& PpKey(const int32 Bit)
	{
		static const FGamepadKeyNames::Type Keys[] = {
			FGamepadKeyNames::FaceButtonBottom, FGamepadKeyNames::FaceButtonRight, FGamepadKeyNames::FaceButtonLeft,
			FGamepadKeyNames::FaceButtonTop, FGamepadKeyNames::LeftShoulder, FGamepadKeyNames::RightShoulder,
			FGamepadKeyNames::LeftTriggerThreshold, FGamepadKeyNames::RightTriggerThreshold, FGamepadKeyNames::SpecialRight,
			FGamepadKeyNames::SpecialLeft, FGamepadKeyNames::LeftThumb, FGamepadKeyNames::RightThumb, FGamepadKeyNames::DPadUp,
			FGamepadKeyNames::DPadDown, FGamepadKeyNames::DPadLeft, FGamepadKeyNames::DPadRight};
		return Keys[FMath::Clamp(Bit, 0, 15)];
	}
	constexpr int32 PpButtonCount = 16;

	/** The character's own dead zone over the move stick's whole reach (AChaosImpactCharacter::MovementStickDeadZone). */
	constexpr float PpRadialDeadZone = 0.28f;

	/** The project's dead zone on each axis of a pad's left stick (Input settings: Gamepad_LeftX). */
	float PpAxisDeadZone()
	{
		for (const FInputAxisConfigEntry& Entry : GetDefault<UInputSettings>()->AxisConfig)
		{
			if (Entry.AxisKeyName == EKeys::Gamepad_LeftX.GetFName())
			{
				return FMath::Clamp(Entry.AxisProperties.DeadZone, 0.0f, 0.9f);
			}
		}
		return 0.0f;
	}

	/**
	 * A phone's stick (its push, 0..1 in any direction) as a pad's stick must read for the character to get that very push:
	 * the reach's dead zone undone, then each axis's.
	 */
	FVector2D PpThroughDeadZones(const FVector2D& Push)
	{
		// (A finger resting near the middle: still. Past that, the push from nothing to all of it.)
		constexpr float Rest = 0.06f;
		const float Pushed = FMath::Min(static_cast<float>(Push.Size()), 1.0f);
		if (Pushed < Rest)
		{
			return FVector2D::ZeroVector;
		}
		const float Reach = (Pushed - Rest) / (1.0f - Rest);
		const FVector2D Way = Push.GetSafeNormal();
		const FVector2D Inner = Way * (PpRadialDeadZone + (1.0f - PpRadialDeadZone) * Reach);
		const float Axial = PpAxisDeadZone();
		const auto Undo = [Axial](const double Value)
		{
			return FMath::Abs(Value) < 0.0005 ? 0.0 : FMath::Sign(Value) * FMath::Min(Axial + (1.0 - Axial) * FMath::Abs(Value), 1.0);
		};
		return FVector2D(Undo(Inner.X), Undo(Inner.Y));
	}
	constexpr int32 PpFirstPort = 18080;
	constexpr int32 PpPorts = 10;
	/** A phone gone quiet this long is taken as gone (it says something every second). */
	constexpr double PpQuietSeconds = 15.0;
	/** A phone gone keeps its place this long. */
	constexpr double PpKeepSeconds = 60.0;

	/** Text through a message's commas: UTF-8, percent-encoded (the page decodes it with decodeURIComponent). */
	FString PpEncode(const FString& Text)
	{
		const FTCHARToUTF8 Utf8(*Text);
		FString Out;
		for (int32 I = 0; I < Utf8.Length(); ++I)
		{
			const uint8 C = static_cast<uint8>(Utf8.Get()[I]);
			if ((C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '-' || C == '_' || C == '.' || C == '~')
			{
				Out.AppendChar(static_cast<TCHAR>(C));
			}
			else
			{
				Out += FString::Printf(TEXT("%%%02X"), C);
			}
		}
		return Out;
	}

	FString PpDecode(const FString& Text)
	{
		TArray<uint8> Bytes;
		for (int32 I = 0; I < Text.Len(); ++I)
		{
			if (Text[I] == TEXT('%') && I + 2 < Text.Len())
			{
				Bytes.Add(static_cast<uint8>(FParse::HexDigit(Text[I + 1]) * 16 + FParse::HexDigit(Text[I + 2])));
				I += 2;
			}
			else
			{
				Bytes.Add(static_cast<uint8>(Text[I]));
			}
		}
		Bytes.Add(0);
		return FString(UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(Bytes.GetData())));
	}

	/** The phone shows its match controls only while its player can really play: not on the results (their show and menu),
	 * a pause or any menu over the match (2026-11-23, the user: リザルト画面とか are the menu's controller). */
	bool PpIsPlaying(const AChaosImpactPlayerController* Controller)
	{
		if (!Controller || !Controller->GetPawn() || !Controller->IsGameplayActive())
		{
			return false;
		}
		const UWorld* World = Controller->GetWorld();
		const AChaosImpactGameState* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
		if (Match && Match->Phase == EChaosImpactOnlinePhase::Results)
		{
			return false;
		}
		// (The results' show, over everyone's screen.)
		const UChaosImpactResultsView* Results = Controller->GetResultsView();
		return !(Results && Results->IsActive());
	}

	/** In play, what each of the phone's buttons is for (Count: a plain pad button, as it is). */
	EChaosImpactAction PpAction(const int32 Bit)
	{
		switch (Bit)
		{
		case 0: return EChaosImpactAction::Jump;
		case 1: return EChaosImpactAction::Dash;
		case 3: return EChaosImpactAction::Tackle;
		case 4: return EChaosImpactAction::SwapBall;
		case 6: return EChaosImpactAction::CancelThrow;
		case 7: return EChaosImpactAction::Throw;
		case 8: return EChaosImpactAction::Pause;
		case 9: return EChaosImpactAction::TrainingMenu;
		case 10: return EChaosImpactAction::RuleCard;
		case 11: return EChaosImpactAction::OverviewMap;
		case 15: return EChaosImpactAction::FuseBalls;
		default: return EChaosImpactAction::Count;
		}
	}

	/** The phones' devices (for whoever asks without a world: the hints), the last-pressed one's play/menu, one player alone. */
	/** The map picture's half width in thousandths of the area's half (the 全体マップ's 1080, times the square's diagonal). */
	constexpr int32 PpPictureSpan = 1530;
	TSet<int32> GPpDevices;
	bool GPpLastPlaying = false;
	bool GPpSole = true;

	FString PpHex(const FLinearColor& Colour)
	{
		const FColor C = Colour.ToFColor(true);
		return FString::Printf(TEXT("%02x%02x%02x"), C.R, C.G, C.B);
	}

	FString PpQuery(const FString& Target, const TCHAR* Name)
	{
		int32 Question = INDEX_NONE;
		if (!Target.FindChar(TEXT('?'), Question))
		{
			return FString();
		}
		TArray<FString> Pairs;
		Target.Mid(Question + 1).ParseIntoArray(Pairs, TEXT("&"));
		for (const FString& Pair : Pairs)
		{
			FString K, V;
			if (Pair.Split(TEXT("="), &K, &V) && K == Name)
			{
				return V;
			}
		}
		return FString();
	}
}

// ---------------------------------------------------------------------------------------------------- the network thread

/**
 * Accepts, reads and writes on its own thread (every millisecond or so): the pages' files and pings answered here, so a
 * loading screen or a long frame on the game thread never stalls a phone; the phones' other messages queued for the game
 * thread, its own queued back.
 */
class FChaosImpactPhonePadServer final : public FRunnable
{
public:
	struct FEvent
	{
		int32 Id = 0;
		bool bClosed = false;
		FString Text;
	};

	FChaosImpactPhonePadServer(FSocket* InListen, const FString& InKey) : Listen(InListen), Key(InKey) {}

	virtual ~FChaosImpactPhonePadServer() override
	{
		bStopping = true;
		if (Thread)
		{
			Thread->WaitForCompletion();
			delete Thread;
			Thread = nullptr;
		}
		ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		for (FConn& Conn : Conns)
		{
			if (Conn.Socket)
			{
				Conn.Socket->Close();
				Sockets->DestroySocket(Conn.Socket);
			}
		}
		if (Listen)
		{
			Listen->Close();
			Sockets->DestroySocket(Listen);
		}
	}

	void StartThread()
	{
		Thread = FRunnableThread::Create(this, TEXT("ChaosImpactPhonePad"), 0, TPri_AboveNormal);
	}

	void TakeEvents(TArray<FEvent>& Out)
	{
		FScopeLock Guard(&Lock);
		Out = MoveTemp(Inbox);
		Inbox.Reset();
	}

	void Post(TArray<TPair<int32, FString>>& Messages, TArray<int32>& Closes)
	{
		if (Messages.IsEmpty() && Closes.IsEmpty())
		{
			return;
		}
		FScopeLock Guard(&Lock);
		Outbox.Append(MoveTemp(Messages));
		CloseList.Append(MoveTemp(Closes));
		Messages.Reset();
		Closes.Reset();
	}

	void SetFile(const FString& Name, const TArray<uint8>& Bytes)
	{
		TSharedPtr<const TArray<uint8>, ESPMode::ThreadSafe> Copy = MakeShared<const TArray<uint8>, ESPMode::ThreadSafe>(Bytes);
		FScopeLock Guard(&Lock);
		Files.Add(Name, Copy);
	}

	virtual uint32 Run() override
	{
		while (!bStopping)
		{
			AcceptAll();
			TArray<TPair<int32, FString>> Messages;
			TArray<int32> Closes;
			{
				FScopeLock Guard(&Lock);
				Messages = MoveTemp(Outbox);
				Outbox.Reset();
				Closes = MoveTemp(CloseList);
				CloseList.Reset();
			}
			for (const TPair<int32, FString>& Message : Messages)
			{
				if (FConn* Conn = Find(Message.Key))
				{
					Frame(*Conn, Message.Value);
				}
			}
			for (const int32 Id : Closes)
			{
				if (FConn* Conn = Find(Id))
				{
					Conn->bCloseAfterSend = true;
				}
			}
			bool bBusy = !Messages.IsEmpty();
			for (int32 Index = Conns.Num() - 1; Index >= 0; --Index)
			{
				bool bRead = false;
				if (!Service(Conns[Index], bRead))
				{
					CloseAt(Index);
					continue;
				}
				bBusy |= bRead;
				FConn& Conn = Conns[Index];
				// Out as far as the line takes it now (the rest next time round).
				while (!Conn.Out.IsEmpty())
				{
					int32 Sent = 0;
					if (!Conn.Socket->Send(Conn.Out.GetData(), Conn.Out.Num(), Sent) || Sent <= 0)
					{
						break;
					}
					Conn.Out.RemoveAt(0, Sent, EAllowShrinking::No);
				}
				if (Conn.bCloseAfterSend && Conn.Out.IsEmpty())
				{
					CloseAt(Index);
				}
			}
			FPlatformProcess::Sleep(bBusy ? 0.0f : 0.001f);
		}
		return 0;
	}

	virtual void Stop() override
	{
		bStopping = true;
	}

private:
	struct FConn
	{
		FSocket* Socket = nullptr;
		TArray<uint8> In;
		TArray<uint8> Out;
		bool bWebSocket = false;
		bool bCloseAfterSend = false;
		double LastHeardAt = 0.0;
		int32 Id = 0;
	};

	FConn* Find(const int32 Id)
	{
		return Conns.FindByPredicate([Id](const FConn& Conn) { return Conn.Id == Id; });
	}

	TArray<uint8> SharedFile(const TCHAR* Name)
	{
		FScopeLock Guard(&Lock);
		const TSharedPtr<const TArray<uint8>, ESPMode::ThreadSafe>* Found = Files.Find(Name);
		return Found && Found->IsValid() ? **Found : TArray<uint8>();
	}

	void AcceptAll()
	{
		bool bPending = false;
		while (Listen && Listen->HasPendingConnection(bPending) && bPending)
		{
			FSocket* Socket = Listen->Accept(TEXT("ChaosImpactPhonePadClient"));
			if (!Socket)
			{
				break;
			}
			Socket->SetNonBlocking(true);
			// (Small messages out at once, never held back to be joined up.)
			Socket->SetNoDelay(true);
			FConn& Conn = Conns.AddDefaulted_GetRef();
			Conn.Socket = Socket;
			Conn.LastHeardAt = FPlatformTime::Seconds();
			Conn.Id = NextId++;
		}
	}

	void CloseAt(const int32 Index)
	{
		FConn& Conn = Conns[Index];
		if (Conn.bWebSocket)
		{
			FScopeLock Guard(&Lock);
			Inbox.Add({Conn.Id, true, FString()});
		}
		if (Conn.Socket)
		{
			Conn.Socket->Close();
			ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Conn.Socket);
		}
		Conns.RemoveAt(Index);
	}

	/** Reads what has come; false: the line is gone (broken, closed, or quiet too long). */
	bool Service(FConn& Conn, bool& bOutRead)
	{
		const double Now = FPlatformTime::Seconds();
		uint8 Buffer[8192];
		for (int32 Round = 0; Round < 32; ++Round)
		{
			int32 Read = 0;
			if (!Conn.Socket->Recv(Buffer, sizeof(Buffer), Read))
			{
				return false;
			}
			if (Read <= 0)
			{
				break;
			}
			Conn.In.Append(Buffer, Read);
			Conn.LastHeardAt = Now;
			bOutRead = true;
		}
		if (Conn.Socket->GetConnectionState() == SCS_ConnectionError || Now - Conn.LastHeardAt > PpQuietSeconds)
		{
			return false;
		}
		if (!Conn.bWebSocket)
		{
			HandleHttp(Conn);
		}
		return !Conn.bWebSocket || HandleFrames(Conn);
	}

	/** The page's frames; false: it closed. */
	bool HandleFrames(FConn& Conn)
	{
		TArray<uint8>& In = Conn.In;
		while (In.Num() >= 2)
		{
			const uint8 Opcode = In[0] & 0x0F;
			const bool bMasked = (In[1] & 0x80) != 0;
			uint64 Length = In[1] & 0x7F;
			int32 At = 2;
			if (Length == 126)
			{
				if (In.Num() < 4) { return true; }
				Length = static_cast<uint64>(In[2]) << 8 | In[3];
				At = 4;
			}
			else if (Length == 127)
			{
				if (In.Num() < 10) { return true; }
				Length = 0;
				for (int32 I = 0; I < 8; ++I) { Length = Length << 8 | In[2 + I]; }
				At = 10;
			}
			if (Length > 65536)
			{
				return false;
			}
			const int32 MaskAt = At;
			At += bMasked ? 4 : 0;
			if (In.Num() < At + static_cast<int32>(Length))
			{
				return true;
			}
			TArray<uint8> Payload;
			Payload.SetNumUninitialized(static_cast<int32>(Length));
			for (int32 I = 0; I < static_cast<int32>(Length); ++I)
			{
				Payload[I] = In[At + I] ^ (bMasked ? In[MaskAt + (I & 3)] : 0);
			}
			In.RemoveAt(0, At + static_cast<int32>(Length), EAllowShrinking::No);
			if (Opcode == 0x8)
			{
				return false;
			}
			if (Opcode == 0x9)
			{
				Conn.Out.Add(0x8A);
				Conn.Out.Add(static_cast<uint8>(FMath::Min(Payload.Num(), 125)));
				Conn.Out.Append(Payload.GetData(), FMath::Min(Payload.Num(), 125));
				continue;
			}
			if (Opcode == 0x1 || Opcode == 0x2)
			{
				Payload.Add(0);
				const FString Text(UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(Payload.GetData())));
				if (Text == TEXT("p"))
				{
					// The page's ping: answered here at once (its number is the line's own time, not the game's frames).
					Frame(Conn, TEXT("p"));
					continue;
				}
				FScopeLock Guard(&Lock);
				Inbox.Add({Conn.Id, false, Text});
			}
		}
		return true;
	}

	void Frame(FConn& Conn, const FString& Text)
	{
		if (!Conn.bWebSocket || Conn.bCloseAfterSend)
		{
			return;
		}
		const FTCHARToUTF8 Utf8(*Text);
		const int32 Length = Utf8.Length();
		Conn.Out.Add(0x81);
		if (Length < 126)
		{
			Conn.Out.Add(static_cast<uint8>(Length));
		}
		else if (Length < 65536)
		{
			Conn.Out.Add(126);
			Conn.Out.Add(static_cast<uint8>(Length >> 8));
			Conn.Out.Add(static_cast<uint8>(Length & 0xFF));
		}
		else
		{
			Conn.Out.SetNum(Conn.Out.Num() - 1);
			return;
		}
		Conn.Out.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Length);
	}

	void HandleHttp(FConn& Conn);

	FSocket* Listen = nullptr;
	FString Key;
	FRunnableThread* Thread = nullptr;
	std::atomic<bool> bStopping{false};
	TArray<FConn> Conns;
	int32 NextId = 1;
	FCriticalSection Lock;
	TArray<FEvent> Inbox;
	TArray<TPair<int32, FString>> Outbox;
	TArray<int32> CloseList;
	TMap<FString, TSharedPtr<const TArray<uint8>, ESPMode::ThreadSafe>> Files;
};

void FChaosImpactPhonePadServer::HandleHttp(FConn& Conn)
{
	// The whole request's head.
	int32 End = INDEX_NONE;
	for (int32 I = 0; I + 3 < Conn.In.Num(); ++I)
	{
		if (Conn.In[I] == '\r' && Conn.In[I + 1] == '\n' && Conn.In[I + 2] == '\r' && Conn.In[I + 3] == '\n')
		{
			End = I;
			break;
		}
	}
	if (End == INDEX_NONE || Conn.bCloseAfterSend)
	{
		if (Conn.In.Num() > 16384)
		{
			Conn.bCloseAfterSend = true;
		}
		return;
	}
	const FString Head = FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Conn.In.GetData()), End));
	Conn.In.RemoveAt(0, End + 4);
	TArray<FString> Lines;
	Head.ParseIntoArray(Lines, TEXT("\r\n"));
	TArray<FString> Request;
	if (Lines.IsEmpty() || (Lines[0].ParseIntoArrayWS(Request), Request.Num() < 2))
	{
		Conn.bCloseAfterSend = true;
		return;
	}
	const FString& Target = Request[1];
	FString SocketKey;
	bool bUpgrade = false;
	for (const FString& Line : Lines)
	{
		FString Name, Value;
		if (Line.Split(TEXT(":"), &Name, &Value))
		{
			Name.TrimStartAndEndInline();
			Value.TrimStartAndEndInline();
			SocketKey = Name.Equals(TEXT("Sec-WebSocket-Key"), ESearchCase::IgnoreCase) ? Value : SocketKey;
			bUpgrade |= Name.Equals(TEXT("Upgrade"), ESearchCase::IgnoreCase) && Value.Equals(TEXT("websocket"), ESearchCase::IgnoreCase);
		}
	}
	const bool bKeyOk = PpQuery(Target, TEXT("k")) == Key;
	// (Icons may be kept by the phone: a home-screen icon is fetched once and stored. Everything else fresh each time.)
	const bool bKeepable = Target.StartsWith(TEXT("/icon")) || Target.StartsWith(TEXT("/apple-touch-icon")) || Target.StartsWith(TEXT("/favicon"));
	const auto Respond = [&Conn, bKeepable](const FString& Status, const FString& Type, const TArray<uint8>& Body)
	{
		const FString Header = FString::Printf(TEXT("HTTP/1.1 %s\r\nContent-Type: %s\r\nCache-Control: %s\r\nContent-Length: %d\r\nConnection: close\r\n\r\n"),
			*Status, *Type, bKeepable && Status.StartsWith(TEXT("200")) ? TEXT("max-age=86400") : TEXT("no-store"), Body.Num());
		const FTCHARToUTF8 Utf8(*Header);
		Conn.Out.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		Conn.Out.Append(Body);
		Conn.bCloseAfterSend = true;
	};
	const auto Text = [](const FString& Value)
	{
		const FTCHARToUTF8 Utf8(*Value);
		return TArray<uint8>(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	};
	if (Target.StartsWith(TEXT("/ws")) && bUpgrade && !SocketKey.IsEmpty())
	{
		if (!bKeyOk)
		{
			Respond(TEXT("403 Forbidden"), TEXT("text/plain; charset=utf-8"), Text(TEXT("key")));
			return;
		}
		// The WebSocket handshake (RFC 6455): the key and the protocol's own GUID, hashed.
		const FString Joined = SocketKey + TEXT("258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
		const FTCHARToUTF8 JoinedUtf8(*Joined);
		uint8 Hash[20];
		FSHA1::HashBuffer(JoinedUtf8.Get(), JoinedUtf8.Length(), Hash);
		const FString Accepted = FBase64::Encode(Hash, 20);
		const FString Header = FString::Printf(TEXT("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n"), *Accepted);
		const FTCHARToUTF8 Utf8(*Header);
		Conn.Out.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		Conn.bWebSocket = true;
		return;
	}
	if (Target == TEXT("/") || Target.StartsWith(TEXT("/?")) || Target.StartsWith(TEXT("/index.html")))
	{
		if (!bKeyOk)
		{
			Respond(TEXT("403 Forbidden"), TEXT("text/html; charset=utf-8"),
				Text(TEXT("<meta name=viewport content='width=device-width'><p style='font:20px sans-serif'>QRコードをもう一度読み取ってください（ゲームの画面に出ている新しいQRコード）。</p>")));
			return;
		}
		// (Read each time: the page can be changed without starting again.)
		TArray<uint8> Body;
		FFileHelper::LoadFileToArray(Body, *(FPaths::ProjectContentDir() / TEXT("ChaosImpact/PhonePad/index.html")));
		Respond(TEXT("200 OK"), TEXT("text/html; charset=utf-8"), Body);
		return;
	}
	if (Target.StartsWith(TEXT("/jsQR.js")))
	{
		// 別のPCにつなげる: reading a QR code from a photo (jsQR 1.4.0, Apache-2.0: jsQR-LICENSE.txt beside it).
		TArray<uint8> Body;
		FFileHelper::LoadFileToArray(Body, *(FPaths::ProjectContentDir() / TEXT("ChaosImpact/PhonePad/jsQR.js")));
		Respond(Body.IsEmpty() ? TEXT("404 Not Found") : TEXT("200 OK"), TEXT("text/javascript; charset=utf-8"), Body);
		return;
	}
	if (Target.StartsWith(TEXT("/paint.jpg")))
	{
		const TArray<uint8> Body = SharedFile(TEXT("paint.jpg"));
		Respond(Body.IsEmpty() ? TEXT("404 Not Found") : TEXT("200 OK"), TEXT("image/jpeg"), Body);
		return;
	}
	if (Target.StartsWith(TEXT("/chara")))
	{
		// キャラ選択's pictures (chara<n>.jpg a face, charap<n>.jpg a player's own), made in memory.
		FString File = Target.Mid(1);
		File.Split(TEXT("?"), &File, nullptr);
		bool bClean = File.EndsWith(TEXT(".jpg")) && File.Len() < 24;
		for (const TCHAR Letter : File)
		{
			bClean &= FChar::IsAlnum(Letter) || Letter == TEXT('.');
		}
		const TArray<uint8> Body = bClean ? SharedFile(*File) : TArray<uint8>();
		Respond(Body.IsEmpty() ? TEXT("404 Not Found") : TEXT("200 OK"), TEXT("image/jpeg"), Body);
		return;
	}
	if (Target.StartsWith(TEXT("/map.png")))
	{
		const TArray<uint8> Body = SharedFile(TEXT("map.png"));
		Respond(Body.IsEmpty() ? TEXT("404 Not Found") : TEXT("200 OK"), TEXT("image/png"), Body);
		return;
	}
	if (Target.StartsWith(TEXT("/sfx/")))
	{
		// (Only the game's own sounds: a plain name, letters, digits and _.)
		FString Name = Target.Mid(5);
		Name.Split(TEXT("?"), &Name, nullptr);
		bool bPlain = Name.EndsWith(TEXT(".mp3")) && Name.Len() < 64;
		for (const TCHAR C : Name.LeftChop(4))
		{
			bPlain &= FChar::IsAlnum(C) || C == TEXT('_');
		}
		TArray<uint8> Body;
		if (bPlain)
		{
			FFileHelper::LoadFileToArray(Body, *(FPaths::ProjectContentDir() / TEXT("ChaosImpact/PhonePad/sfx") / Name));
		}
		Respond(Body.IsEmpty() ? TEXT("404 Not Found") : TEXT("200 OK"), TEXT("audio/mpeg"), Body);
		return;
	}
	if (Target.StartsWith(TEXT("/icon")) || Target.StartsWith(TEXT("/apple-touch-icon")) || Target.StartsWith(TEXT("/favicon")))
	{
		// The home screen's icons (iPhone asks for apple-touch-icon*.png by itself too; Android the manifest's).
		const TCHAR* File = Target.StartsWith(TEXT("/icon180")) || Target.StartsWith(TEXT("/apple-touch-icon")) ? TEXT("icon180.png")
			: Target.StartsWith(TEXT("/icon192")) || Target.StartsWith(TEXT("/favicon")) ? TEXT("icon192.png")
			: Target.StartsWith(TEXT("/icon-maskable")) ? TEXT("icon-maskable.png") : TEXT("icon.png");
		TArray<uint8> Body;
		FFileHelper::LoadFileToArray(Body, *(FPaths::ProjectContentDir() / TEXT("ChaosImpact/PhonePad") / File));
		Respond(Body.IsEmpty() ? TEXT("404 Not Found") : TEXT("200 OK"), TEXT("image/png"), Body);
		return;
	}
	if (Target.StartsWith(TEXT("/manifest.json")))
	{
		// ホーム画面に追加: full screen, sideways, the game's logo, this PC's address and key to open.
		Respond(TEXT("200 OK"), TEXT("application/manifest+json"), Text(FString::Printf(TEXT(
			"{\"name\":\"カオスインパクト コントローラー\",\"short_name\":\"カオスインパクト\",\"start_url\":\"/?k=%s\",\"display\":\"fullscreen\","
			"\"orientation\":\"landscape\",\"background_color\":\"#0d1328\",\"theme_color\":\"#0d1328\","
			"\"icons\":[{\"src\":\"icon.png\",\"sizes\":\"512x512\",\"type\":\"image/png\",\"purpose\":\"any\"},"
			"{\"src\":\"icon192.png\",\"sizes\":\"192x192\",\"type\":\"image/png\",\"purpose\":\"any\"},"
			"{\"src\":\"icon-maskable.png\",\"sizes\":\"512x512\",\"type\":\"image/png\",\"purpose\":\"maskable\"},"
			"{\"src\":\"icon180.png\",\"sizes\":\"180x180\",\"type\":\"image/png\"}]}"),
			*Key)));
		return;
	}
	if (Target.StartsWith(TEXT("/logo.png")))
	{
		// The game's own logo (Content/ChaosImpact/PhonePad/logo.png, from the title's).
		TArray<uint8> Body;
		FFileHelper::LoadFileToArray(Body, *(FPaths::ProjectContentDir() / TEXT("ChaosImpact/PhonePad/logo.png")));
		Respond(Body.IsEmpty() ? TEXT("404 Not Found") : TEXT("200 OK"), TEXT("image/png"), Body);
		return;
	}
	Respond(TEXT("404 Not Found"), TEXT("text/plain"), Text(TEXT("not found")));
}


UChaosImpactPhonePadSubsystem* UChaosImpactPhonePadSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UChaosImpactPhonePadSubsystem>() : nullptr;
}

void UChaosImpactPhonePadSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Used on this PC before (its key kept): serving from the start, so a phone's home-screen icon (or a page left open)
	// finds the game without スマホをつなぐ being opened first.
	{
		FString Kept;
		if (GConfig->GetString(TEXT("ChaosImpact.PhonePad"), TEXT("Key"), Kept, GGameUserSettingsIni) && Kept.Len() == 8)
		{
			Start();
		}
	}
#if !UE_BUILD_SHIPPING
	// Development: -CIPhonePadStart serves from the start (trying the page from a browser).
	if (FParse::Param(FCommandLine::Get(), TEXT("CIPhonePadStart")))
	{
		Start();
	}
#endif
}

void UChaosImpactPhonePadSubsystem::Deinitialize()
{
	Stop();
	Super::Deinitialize();
}

FString UChaosImpactPhonePadSubsystem::PickHostAddress() const
{
	FString Override;
	if (FParse::Value(FCommandLine::Get(), TEXT("CIPhonePadHost="), Override) && !Override.IsEmpty())
	{
		return Override;
	}
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	TArray<TSharedPtr<FInternetAddr>> Addresses;
	if (!Sockets || !Sockets->GetLocalAdapterAddresses(Addresses))
	{
		return TEXT("127.0.0.1");
	}
	// The address the PC's own traffic leaves by (the Wi-Fi or cable it is really on, not a virtual adapter's): asked of
	// the system by pointing a socket outward (nothing is sent: it is never written to).
	{
		FSocket* Probe = Sockets->CreateSocket(NAME_DGram, TEXT("ChaosImpactPhonePadRoute"), false);
		if (Probe)
		{
			bool bValid = false;
			const TSharedRef<FInternetAddr> Outward = Sockets->CreateInternetAddr();
			Outward->SetIp(TEXT("192.0.2.1"), bValid);
			Outward->SetPort(9);
			const TSharedRef<FInternetAddr> Mine = Sockets->CreateInternetAddr();
			FString Found;
			if (bValid && Probe->Connect(*Outward))
			{
				Probe->GetAddress(*Mine);
				Found = Mine->ToString(false);
			}
			Sockets->DestroySocket(Probe);
			TArray<FString> Parts;
			Found.ParseIntoArray(Parts, TEXT("."));
			const int32 A = Parts.Num() == 4 ? FCString::Atoi(*Parts[0]) : 0, B = Parts.Num() == 4 ? FCString::Atoi(*Parts[1]) : 0;
			if ((A == 192 && B == 168) || A == 10 || (A == 172 && B >= 16 && B <= 31))
			{
				return Found;
			}
		}
	}
	// A home network's address first (192.168..., then 10..., then 172.16-31...), never the machine's own loopback.
	FString Best;
	int32 BestRank = -1;
	for (const TSharedPtr<FInternetAddr>& Address : Addresses)
	{
		if (!Address.IsValid() || Address->GetProtocolType() != FNetworkProtocolTypes::IPv4)
		{
			continue;
		}
		const FString Text = Address->ToString(false);
		TArray<FString> Parts;
		Text.ParseIntoArray(Parts, TEXT("."));
		if (Parts.Num() != 4 || Parts[0] == TEXT("127") || Parts[0] == TEXT("169"))
		{
			continue;
		}
		const int32 A = FCString::Atoi(*Parts[0]), B = FCString::Atoi(*Parts[1]);
		const int32 Rank = A == 192 && B == 168 ? 3 : A == 10 ? 2 : A == 172 && B >= 16 && B <= 31 ? 1 : 0;
		if (Rank > BestRank)
		{
			BestRank = Rank;
			Best = Text;
		}
	}
	return Best.IsEmpty() ? FString(TEXT("127.0.0.1")) : Best;
}

bool UChaosImpactPhonePadSubsystem::Start()
{
	if (Server.IsValid())
	{
		return true;
	}
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!Sockets)
	{
		return false;
	}
	FSocket* ListenSocket = nullptr;
	for (int32 Try = 0; Try < PpPorts && !ListenSocket; ++Try)
	{
		FSocket* Socket = Sockets->CreateSocket(NAME_Stream, TEXT("ChaosImpactPhonePad"), false);
		if (!Socket)
		{
			continue;
		}
		const TSharedRef<FInternetAddr> Address = Sockets->CreateInternetAddr();
		Address->SetAnyAddress();
		Address->SetPort(PpFirstPort + Try);
		Socket->SetNonBlocking(true);
		Socket->SetReuseAddr(true);
		if (Socket->Bind(*Address) && Socket->Listen(16))
		{
			ListenSocket = Socket;
			Port = PpFirstPort + Try;
		}
		else
		{
			Sockets->DestroySocket(Socket);
		}
	}
	if (!ListenSocket)
	{
		UE_LOG(LogChaosImpact, Warning, TEXT("Phone pad: no port to listen on"));
		return false;
	}
	// The key kept for this PC: a phone's home-screen icon opens the same address next time too.
	if (!GConfig->GetString(TEXT("ChaosImpact.PhonePad"), TEXT("Key"), Key, GGameUserSettingsIni) || Key.Len() != 8)
	{
		Key = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8).ToLower();
		GConfig->SetString(TEXT("ChaosImpact.PhonePad"), TEXT("Key"), *Key, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
	JoinUrl = FString::Printf(TEXT("http://%s:%d/?k=%s"), *PickHostAddress(), Port, *Key);
	Server = MakeShared<FChaosImpactPhonePadServer, ESPMode::ThreadSafe>(ListenSocket, Key);
	Server->StartThread();
	if (!MapPng.IsEmpty())
	{
		PublishFile(TEXT("map.png"), MapPng);
	}
	ChaosImpactQr::Encode(JoinUrl, Qr);
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UChaosImpactPhonePadSubsystem::Tick), 0.0f);
	UE_LOG(LogChaosImpact, Log, TEXT("Phone pad: serving %s (QR %d x %d)"), *JoinUrl, Qr.Size, Qr.Size);
	return true;
}

void UChaosImpactPhonePadSubsystem::Stop()
{
	if (TickHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
		TickHandle.Reset();
	}
	// (Its thread stopped and its lines closed with it.)
	Server.Reset();
	ConnectionPhones.Reset();
	Outgoing.Reset();
	Closing.Reset();
	for (FPhone& Phone : Phones)
	{
		if (Phone.bInUse)
		{
			ReleaseInput(Phone);
			IPlatformInputDeviceMapper& Mapper = IPlatformInputDeviceMapper::Get();
			Mapper.Internal_MapInputDeviceToUser(Phone.Device, Mapper.GetUserForInputDevice(Phone.Device), EInputDeviceConnectionState::Disconnected);
			GPpDevices.Remove(Phone.Device.GetId());
		}
		Phone = FPhone();
	}
}

UChaosImpactPhonePadSubsystem::FPhoneStatus UChaosImpactPhonePadSubsystem::GetPhone(const int32 Slot) const
{
	FPhoneStatus Status;
	if (Slot < 0 || Slot >= MaxPhones || !Phones[Slot].bInUse)
	{
		return Status;
	}
	const FPhone& Phone = Phones[Slot];
	Status.bInUse = true;
	Status.bConnected = Phone.Connection != INDEX_NONE;
	Status.InputDeviceId = Phone.Device.GetId();
	if (const ULocalPlayer* Local = FindLocalPlayer(Phone))
	{
		const UGameInstance* GameInstance = GetGameInstance();
		Status.PlayerIndex = GameInstance ? GameInstance->GetLocalPlayers().IndexOfByKey(Local) : INDEX_NONE;
	}
	else if (const UGameInstance* GameInstance = GetGameInstance())
	{
		// 人数選択: the place its press took.
		const ULocalPlayer* First = GameInstance->GetFirstGamePlayer();
		const AChaosImpactPlayerController* Host = First ? Cast<AChaosImpactPlayerController>(First->GetPlayerController(First->GetWorld())) : nullptr;
		Status.PlayerIndex = Host ? Host->FindJoinedPlayerForDevice(Status.InputDeviceId) : INDEX_NONE;
	}
	return Status;
}

bool UChaosImpactPhonePadSubsystem::IsPhoneDevice(const UObject* WorldContext, const int32 InputDeviceId)
{
	const UChaosImpactPhonePadSubsystem* Pads = Get(WorldContext);
	for (int32 Slot = 0; Pads && Slot < MaxPhones; ++Slot)
	{
		if (Pads->Phones[Slot].bInUse && Pads->Phones[Slot].Device.GetId() == InputDeviceId)
		{
			return true;
		}
	}
	return false;
}

bool UChaosImpactPhonePadSubsystem::IsPhonePlayer(const UObject* WorldContext, const int32 PlayerIndex)
{
	const UChaosImpactPhonePadSubsystem* Pads = Get(WorldContext);
	for (int32 Slot = 0; Pads && Slot < MaxPhones && PlayerIndex >= 0; ++Slot)
	{
		if (Pads->Phones[Slot].bInUse && Pads->GetPhone(Slot).PlayerIndex == PlayerIndex)
		{
			return true;
		}
	}
	return false;
}

int32 UChaosImpactPhonePadSubsystem::CountConnected() const
{
	int32 Count = 0;
	for (const FPhone& Phone : Phones)
	{
		Count += Phone.bInUse && Phone.Connection != INDEX_NONE ? 1 : 0;
	}
	return Count;
}

void UChaosImpactPhonePadSubsystem::InjectForTests(const int32 Slot, const uint32 Buttons, const FVector2D& Left, const FVector2D& Right)
{
	if (Slot < 0 || Slot >= MaxPhones || !Phones[Slot].bInUse)
	{
		return;
	}
	FPhone& Phone = Phones[Slot];
	Phone.Buttons = Buttons;
	Phone.Axes[0] = static_cast<float>(Left.X);
	Phone.Axes[1] = static_cast<float>(Left.Y);
	Phone.Axes[2] = static_cast<float>(Right.X);
	Phone.Axes[3] = static_cast<float>(Right.Y);
}

// ---------------------------------------------------------------------------------------------------- the server

bool UChaosImpactPhonePadSubsystem::Tick(const float DeltaSeconds)
{
	if (!Server.IsValid())
	{
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	// What came from the phones since the last frame (their lines read on the network thread).
	{
		TArray<FChaosImpactPhonePadServer::FEvent> Events;
		Server->TakeEvents(Events);
		for (const FChaosImpactPhonePadServer::FEvent& Event : Events)
		{
			if (!Event.bClosed)
			{
				HandleMessage(Event.Id, Event.Text);
			}
			else if (const int32* Slot = ConnectionPhones.Find(Event.Id))
			{
				if (Phones[*Slot].bInUse && Phones[*Slot].Connection == Event.Id)
				{
					LosePhone(*Slot);
				}
				ConnectionPhones.Remove(Event.Id);
			}
		}
	}
	{
		// For the hints: one player alone here; the phone pressed last, playing or in a menu.
		const UGameInstance* GameInstance = GetGameInstance();
		GPpSole = !GameInstance || GameInstance->GetNumLocalPlayers() <= 1;
		double Latest = -1.0;
		for (const FPhone& Phone : Phones)
		{
			if (Phone.bInUse && Phone.LastPressAt > Latest)
			{
				Latest = Phone.LastPressAt;
				GPpLastPlaying = Phone.LastStatus.StartsWith(TEXT("s,play"));
			}
		}
	}
	UChaosImpactPaintStudio* PaintingStudio = nullptr;
	UChaosImpactCharacterSelect* CharaSelect = FindCharacterSelect();
	bool bAnyChara = false;
	for (int32 Slot = 0; Slot < MaxPhones; ++Slot)
	{
		FPhone& Phone = Phones[Slot];
		if (!Phone.bInUse)
		{
			continue;
		}
		if (Phone.Connection == INDEX_NONE)
		{
			if (Now - Phone.LostAt > PpKeepSeconds)
			{
				IPlatformInputDeviceMapper& Mapper = IPlatformInputDeviceMapper::Get();
				Mapper.Internal_MapInputDeviceToUser(Phone.Device, Mapper.GetUserForInputDevice(Phone.Device), EInputDeviceConnectionState::Disconnected);
				UE_LOG(LogChaosImpact, Log, TEXT("Phone pad: phone %d (device %d) gone for good"), Slot + 1, Phone.Device.GetId());
				GPpDevices.Remove(Phone.Device.GetId());
				Phone = FPhone();
			}
			continue;
		}
		GiveToSolePlayer(Phone);
		if (UChaosImpactPaintStudio* Studio = FindStudio(Phone))
		{
			SendPaintState(Phone, Studio, Now);
			PaintingStudio = Studio;
			if (PaintVersion != Phone.PaintToldVersion && !PaintJpg.IsEmpty())
			{
				Phone.PaintToldVersion = PaintVersion;
				SendText(Phone.Connection, FString::Printf(TEXT("pf,%d,%d,%d"), PaintVersion, PaintWidth, PaintHeight));
			}
		}
		else
		{
			Phone.bPaletteSent = false;
			Phone.LastPaintState.Reset();
		}
		PushInput(Phone, false);
		SendStatus(Phone, Now);
		if (CharaSelect && Phone.LastStatus.StartsWith(TEXT("s,chara")))
		{
			SendChara(Phone, CharaSelect, Now);
			bAnyChara = true;
		}
		else
		{
			Phone.bRosterSent = false;
			Phone.LastNames.Reset();
			Phone.LastChara.Reset();
		}
		SendEntry(Phone, Now);
		UpdateMapPicture(Phone, Now);
		if (Now >= Phone.MapAt && Phone.bMapWanted)
		{
			// (Sixty times a second, as the screen's own frames: the page still eases between them over Wi-Fi's unevenness.)
			Phone.MapAt = FMath::Max(Phone.MapAt + 1.0 / 60.0, Now - 0.01);
			SendMap(Phone);
		}
		WatchHits(Phone);
	}
	if (PaintingStudio)
	{
		UpdatePaintPicture(PaintingStudio, Now);
	}
	if (CharaSelect && bAnyChara)
	{
		UpdateCharaPictures(CharaSelect, Now);
	}
	// Everything for the phones this frame, to the network thread at once.
	Server->Post(Outgoing, Closing);
	return true;
}

void UChaosImpactPhonePadSubsystem::HandleMessage(const int32 Index, const FString& Message)
{
	TArray<FString> Parts;
	Message.ParseIntoArray(Parts, TEXT(","), false);
	if (Parts.IsEmpty())
	{
		return;
	}
	if (Parts[0] == TEXT("h"))
	{
		// Hello: the page's own id (kept in the browser), to come back to the same place.
		const int32 Phone = TakePhone(Parts.IsValidIndex(1) ? Parts[1].Left(40) : FString(), Index);
		if (Phone == INDEX_NONE)
		{
			SendText(Index, TEXT("x,full"));
			CloseConnection(Index);
			return;
		}
		ConnectionPhones.Add(Index, Phone);
		Phones[Phone].LastStatus.Reset();
		Phones[Phone].StatusAt = 0.0;
		return;
	}
	const int32* Slot = ConnectionPhones.Find(Index);
	if (!Slot || Phones[*Slot].Connection != Index)
	{
		return;
	}
	FPhone& Phone = Phones[*Slot];
	if (Parts[0] == TEXT("i") && Parts.Num() >= 6)
	{
		Phone.Buttons = static_cast<uint32>(FCString::Atoi(*Parts[1]));
		for (int32 Axis = 0; Axis < 4; ++Axis)
		{
			Phone.Axes[Axis] = FMath::Clamp(FCString::Atoi(*Parts[2 + Axis]) / 1000.0f, -1.0f, 1.0f);
		}
		// (At once, not on the next frame: a tap may come and go between two.)
		PushInput(Phone, false);
	}
	else if (Parts[0] == TEXT("p"))
	{
		SendText(Index, TEXT("p"));
	}
	else if (Parts[0] == TEXT("mv") && Parts.Num() >= 2)
	{
		Phone.bMapWanted = Parts[1] == TEXT("1");
	}
	else if (Parts[0].StartsWith(TEXT("c")) && Parts[0].Len() <= 3)
	{
		HandleChara(Phone, Parts);
	}
	else if (Parts[0] == TEXT("dr"))
	{
		// 捨てる: the ball in hand put down (as the スマホ版's long press on its holder).
		if (const ULocalPlayer* Local = FindLocalPlayer(Phone))
		{
			if (AChaosImpactCharacter* Pawn = Cast<AChaosImpactCharacter>(Local->GetPlayerController(Local->GetWorld()) ? Local->GetPlayerController(Local->GetWorld())->GetPawn() : nullptr))
			{
				Pawn->RequestDropBall();
			}
		}
		Phone.LastPressAt = FPlatformTime::Seconds();
	}
	else if (Parts[0] == TEXT("oh") && Parts.Num() >= 2)
	{
		// 片手モード on the page or off.
		Phone.bOneHand = Parts[1] == TEXT("1");
		Phone.bThumbDown = false;
		Phone.bOneHandTap = Phone.bOneHandLift = false;
	}
	else if (Parts[0] == TEXT("od") && Parts.Num() >= 2)
	{
		Phone.bThumbDown = Parts[1] == TEXT("1");
		Phone.ThumbDownAt = FPlatformTime::Seconds();
		Phone.LastPressAt = Phone.ThumbDownAt;
	}
	else if (Parts[0] == TEXT("ot"))
	{
		Phone.bOneHandTap = true;
		Phone.LastPressAt = FPlatformTime::Seconds();
	}
	else if (Parts[0] == TEXT("ol"))
	{
		Phone.bOneHandLift = true;
	}
	else if (Parts[0] == TEXT("q") && Parts.Num() >= 2)
	{
		HandlePaint(Phone, Parts);
	}
	else if (Parts[0] == TEXT("o") && Parts.Num() >= 2)
	{
		Phone.bSound = Parts[1] == TEXT("1");
	}
	else if (Parts[0] == TEXT("t") || Parts[0] == TEXT("tc"))
	{
		// A name written on the phone's own keyboard: into the open name entry, finished (or left).
		if (FChaosImpactNameEntry* Entry = FindEntry(Phone))
		{
			if (Parts[0] == TEXT("tc"))
			{
				Entry->CancelFromPhone();
			}
			else
			{
				Entry->SetTextFromPhone(PpDecode(Parts.IsValidIndex(1) ? Parts[1] : FString()));
				Entry->FinishFromPhone();
			}
		}
		Phone.LastEntry.Reset();
	}
}

void UChaosImpactPhonePadSubsystem::SendText(const int32 Connection, const FString& Text)
{
	if (Connection != INDEX_NONE)
	{
		Outgoing.Emplace(Connection, Text);
	}
}

void UChaosImpactPhonePadSubsystem::CloseConnection(const int32 Connection)
{
	if (Connection != INDEX_NONE)
	{
		Closing.Add(Connection);
	}
}

void UChaosImpactPhonePadSubsystem::PublishFile(const FString& Name, const TArray<uint8>& Bytes)
{
	if (Server.IsValid())
	{
		Server->SetFile(Name, Bytes);
	}
}

// ---------------------------------------------------------------------------------------------------- the phones

int32 UChaosImpactPhonePadSubsystem::TakePhone(const FString& ClientId, const int32 Connection)
{
	IPlatformInputDeviceMapper& Mapper = IPlatformInputDeviceMapper::Get();
	int32 Slot = INDEX_NONE;
	for (int32 Index = 0; Index < MaxPhones && Slot == INDEX_NONE; ++Index)
	{
		Slot = Phones[Index].bInUse && !ClientId.IsEmpty() && Phones[Index].ClientId == ClientId ? Index : INDEX_NONE;
	}
	if (Slot != INDEX_NONE)
	{
		// The same phone again (a reload, a dropped Wi-Fi): its old line closed, its device back.
		FPhone& Phone = Phones[Slot];
		if (Phone.Connection != INDEX_NONE && Phone.Connection != Connection)
		{
			ConnectionPhones.Remove(Phone.Connection);
			CloseConnection(Phone.Connection);
		}
		Phone.Connection = Connection;
		// (A new page: everything it was told is told again.)
		Phone.LastStatus.Reset();
		Phone.LastEntry.Reset();
		Phone.LastPaintState.Reset();
		Phone.bPaletteSent = false;
		Phone.PaintToldVersion = 0;
		Phone.StatusAt = Phone.PaintStateAt = 0.0;
		Mapper.Internal_MapInputDeviceToUser(Phone.Device, Mapper.GetUserForInputDevice(Phone.Device), EInputDeviceConnectionState::Connected);
		UE_LOG(LogChaosImpact, Log, TEXT("Phone pad: phone %d back (device %d)"), Slot + 1, Phone.Device.GetId());
		return Slot;
	}
	for (int32 Index = 0; Index < MaxPhones && Slot == INDEX_NONE; ++Index)
	{
		Slot = !Phones[Index].bInUse ? Index : INDEX_NONE;
	}
	if (Slot == INDEX_NONE)
	{
		return INDEX_NONE;
	}
	FPhone& Phone = Phones[Slot];
	Phone = FPhone();
	Phone.bInUse = true;
	Phone.ClientId = ClientId;
	Phone.Connection = Connection;
	Phone.Device = Mapper.AllocateNewInputDeviceId();
	GPpDevices.Add(Phone.Device.GetId());
	// A user of its own until a player takes it (人数選択 hears every device's buttons): never P1's meanwhile.
	const FPlatformUserId User = Mapper.AllocateNewUserId();
	Phone.OwnUser = User;
	Mapper.Internal_MapInputDeviceToUser(Phone.Device, User, EInputDeviceConnectionState::Connected);
	UE_LOG(LogChaosImpact, Log, TEXT("Phone pad: phone %d connected (device %d)"), Slot + 1, Phone.Device.GetId());
	return Slot;
}

void UChaosImpactPhonePadSubsystem::LosePhone(const int32 Slot)
{
	FPhone& Phone = Phones[Slot];
	ReleaseInput(Phone);
	Phone.bThumbDown = false;
	Phone.bOneHandTap = Phone.bOneHandLift = false;
	Phone.Connection = INDEX_NONE;
	Phone.LostAt = FPlatformTime::Seconds();
	UE_LOG(LogChaosImpact, Log, TEXT("Phone pad: phone %d lost (kept %d s)"), Slot + 1, static_cast<int32>(PpKeepSeconds));
}

TSharedPtr<FGenericApplicationMessageHandler> UChaosImpactPhonePadSubsystem::GetHandler() const
{
	if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetPlatformApplication().IsValid())
	{
		return nullptr;
	}
	return FSlateApplication::Get().GetPlatformApplication()->GetMessageHandler();
}

void UChaosImpactPhonePadSubsystem::PushInput(FPhone& Phone, const bool bForce)
{
	const TSharedPtr<FGenericApplicationMessageHandler> Handler = GetHandler();
	if (!Handler.IsValid())
	{
		return;
	}
	const FPlatformUserId User = IPlatformInputDeviceMapper::Get().GetUserForInputDevice(Phone.Device);
	// In play, each button is what it is labelled (投げる throws whatever the player has set throwing to on a pad).
	const ULocalPlayer* Local = FindLocalPlayer(Phone);
	const APlayerController* Owner = Local ? Local->GetPlayerController(Local->GetWorld()) : nullptr;
	const AChaosImpactPlayerController* Player = Cast<AChaosImpactPlayerController>(Owner);
	const bool bPlay = PpIsPlaying(Player);
	EChaosImpactDevice Device = bPlay ? ChaosImpactSettings::GetPlayerDevice(Player) : EChaosImpactDevice::Xbox;
	Device = Device == EChaosImpactDevice::KeyboardMouse ? EChaosImpactDevice::Xbox : Device;
	for (int32 Bit = 0; Bit < PpButtonCount; ++Bit)
	{
		const bool bNow = ((Phone.Buttons >> Bit) & 1u) != 0;
		const bool bWas = ((Phone.SentButtons >> Bit) & 1u) != 0;
		if (bNow == bWas && !bForce)
		{
			continue;
		}
		FName Button = PpKey(Bit);
		if (bNow)
		{
			if (const EChaosImpactAction Action = PpAction(Bit); bPlay && Action != EChaosImpactAction::Count)
			{
				const FKey Bound = ChaosImpactSettings::GetKey(ChaosImpactSettings::GetPlayerProfile(Player), Device, Action, 0);
				Button = Bound.IsGamepadKey() ? Bound.GetFName() : Button;
			}
			Phone.SentKeys[Bit] = Button;
			Phone.LastPressAt = FPlatformTime::Seconds();
			Handler->OnControllerButtonPressed(Button, User, Phone.Device, false);
		}
		else
		{
			// (Let go as it was pressed.)
			Button = Phone.SentKeys[Bit].IsNone() ? Button : Phone.SentKeys[Bit];
			Phone.SentKeys[Bit] = NAME_None;
			Handler->OnControllerButtonReleased(Button, User, Phone.Device, false);
		}
		// The triggers are analog on a pad: their pull too.
		if (Button == FGamepadKeyNames::LeftTriggerThreshold || Button == FGamepadKeyNames::RightTriggerThreshold)
		{
			Handler->OnControllerAnalog(Button == FGamepadKeyNames::LeftTriggerThreshold ? FGamepadKeyNames::LeftTriggerAnalog : FGamepadKeyNames::RightTriggerAnalog,
				User, Phone.Device, bNow ? 1.0f : 0.0f);
		}
	}
	Phone.SentButtons = Phone.Buttons;
	const double Now = FPlatformTime::Seconds();
	if (FMath::Abs(Phone.Axes[0]) + FMath::Abs(Phone.Axes[1]) + FMath::Abs(Phone.Axes[2]) + FMath::Abs(Phone.Axes[3]) > 0.5f)
	{
		Phone.LastPressAt = Now;
	}
	static const FGamepadKeyNames::Type* AxisKeys[] = {&FGamepadKeyNames::LeftAnalogX, &FGamepadKeyNames::LeftAnalogY,
		&FGamepadKeyNames::RightAnalogX, &FGamepadKeyNames::RightAnalogY};
	const bool bRefresh = bForce || Now - Phone.AxesSentAt > 0.1;
	// The move stick as it reaches the character: a pad's left stick goes through two dead zones there (each axis's own,
	// then the stick's whole reach), which slow a diagonal right down (2026-11-23, the user). A phone's stick has none of a
	// pad's wobble, so what it sends is set so that both together give back exactly how far the finger pushed.
	const FVector2D Move = PpThroughDeadZones(FVector2D(Phone.Axes[0], Phone.Axes[1]));
	const float Sent[4] = {static_cast<float>(Move.X), static_cast<float>(Move.Y), Phone.Axes[2], Phone.Axes[3]};
	for (int32 Axis = 0; Axis < 4; ++Axis)
	{
		if (bRefresh || !FMath::IsNearlyEqual(Phone.Axes[Axis], Phone.SentAxes[Axis], 0.004f))
		{
			Handler->OnControllerAnalog(*AxisKeys[Axis], User, Phone.Device, Sent[Axis]);
			Phone.SentAxes[Axis] = Phone.Axes[Axis];
		}
	}
	Phone.AxesSentAt = bRefresh ? Now : Phone.AxesSentAt;
}

void UChaosImpactPhonePadSubsystem::ReleaseInput(FPhone& Phone)
{
	Phone.Buttons = 0;
	for (float& Axis : Phone.Axes)
	{
		Axis = 0.0f;
	}
	PushInput(Phone, true);
}

ULocalPlayer* UChaosImpactPhonePadSubsystem::FindLocalPlayer(const FPhone& Phone) const
{
	const UGameInstance* GameInstance = GetGameInstance();
	if (!GameInstance || !Phone.bInUse)
	{
		return nullptr;
	}
	const FPlatformUserId User = IPlatformInputDeviceMapper::Get().GetUserForInputDevice(Phone.Device);
	for (ULocalPlayer* Local : GameInstance->GetLocalPlayers())
	{
		if (Local && Local->GetPlatformUserId() == User)
		{
			return Local;
		}
	}
	return nullptr;
}

void UChaosImpactPhonePadSubsystem::SendStatus(FPhone& Phone, const double Now)
{
	if (Now < Phone.StatusAt || Phone.Connection == INDEX_NONE)
	{
		return;
	}
	Phone.StatusAt = Now + 0.5;
	// Which player, menu or play, its colour and name.
	FString Mode = TEXT("menu");
	int32 Number = 0;
	FString Colour = TEXT("8aa4c8");
	FString Name;
	// 人数選択 and on (character select): the place its press took (the players get their devices once the match begins).
	if (const UGameInstance* GameInstance = GetGameInstance(); GameInstance && !FindLocalPlayer(Phone))
	{
		const ULocalPlayer* First = GameInstance->GetFirstGamePlayer();
		const AChaosImpactPlayerController* Host = First ? Cast<AChaosImpactPlayerController>(First->GetPlayerController(First->GetWorld())) : nullptr;
		const int32 Joined = Host ? Host->FindJoinedPlayerForDevice(Phone.Device.GetId()) : INDEX_NONE;
		Number = Joined + 1;
	}
	if (const ULocalPlayer* Local = FindLocalPlayer(Phone))
	{
		const UGameInstance* GameInstance = GetGameInstance();
		Number = GameInstance ? GameInstance->GetLocalPlayers().IndexOfByKey(Local) + 1 : 0;
		const AChaosImpactPlayerController* Controller = Cast<AChaosImpactPlayerController>(Local->GetPlayerController(Local->GetWorld()));
		const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
		Mode = FindStudio(Phone) ? TEXT("paint") : Pawn && PpIsPlaying(Controller) ? TEXT("play") : TEXT("menu");
		if (const AChaosImpactPlayerState* State = Controller ? Controller->GetPlayerState<AChaosImpactPlayerState>() : nullptr)
		{
			Name = State->GetPlayerName().Replace(TEXT(","), TEXT(" "));
			const AChaosImpactGameState* Match = Local->GetWorld() ? Local->GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
			Colour = PpHex(Match && Match->Rules.IsTeamBattle() && State->TeamIndex >= 0 ? ChaosImpactMatch::GetTeamColor(State->TeamIndex)
				: ChaosImpactRoster::GetColourSwatch(FMath::Max(State->ColourChoice, 0)));
		}
	}
	if (const UChaosImpactCharacterSelect* Select = FindCharacterSelect())
	{
		if (const int32 Player = CharaPlayerOf(Phone, Select); Player != INDEX_NONE)
		{
			Mode = TEXT("chara");
			Number = Player + 1;
		}
	}
	const FString Status = FString::Printf(TEXT("s,%s,%d,%s,%s"), *Mode, Number, *Colour, *Name);
	if (Status != Phone.LastStatus || Now - Phone.StatusSentAt > 2.0)
	{
		Phone.LastStatus = Status;
		Phone.StatusSentAt = Now;
		SendText(Phone.Connection, Status);
	}
}

void UChaosImpactPhonePadSubsystem::SendMap(FPhone& Phone)
{
	const ULocalPlayer* Local = FindLocalPlayer(Phone);
	UWorld* World = Local ? Local->GetWorld() : nullptr;
	const AChaosImpactGameState* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
	const APlayerController* Controller = Local ? Local->GetPlayerController(World) : nullptr;
	FVector Centre;
	float Half = 0.0f;
	if (!Match || !Controller || Phone.Connection == INDEX_NONE || !FindMapArea(Phone, Centre, Half))
	{
		return;
	}
	// As the 全体マップ draws it, over the picture from above (map.png, spanning ±1080): everything as thousandths of the
	// area's half width from its middle; the camera's turn so the map turns with the view; the picture's number (a new one
	// to fetch when it changes, 0: none yet).
	const auto At = [&Centre, Half](const FVector& Where)
	{
		return FIntPoint(FMath::RoundToInt((Where.X - Centre.X) / Half * 1000.0), FMath::RoundToInt((Where.Y - Centre.Y) / Half * 1000.0));
	};
	const auto Inside = [](const FIntPoint& Point) { return FMath::Abs(Point.X) <= 1080 && FMath::Abs(Point.Y) <= 1080; };
	const float CameraYaw = Controller->PlayerCameraManager ? static_cast<float>(Controller->PlayerCameraManager->GetCameraRotation().Yaw) : 0.0f;
	// An area that follows the player (ソロ): drawn round where its picture was taken while they are near it (they move over
	// it; a new picture comes once they are well away).
	if (!MapPng.IsEmpty() && FMath::IsNearlyEqual(Half, 3000.0f) && FMath::IsNearlyEqual(Half, MapPngHalf, 1.0f)
		&& FVector::Dist2D(Centre, MapPngCenter) < Half * 0.6)
	{
		Centre = MapPngCenter;
	}
	const bool bPicture = !MapPng.IsEmpty() && Centre.Equals(MapPngCenter, 50.0) && FMath::IsNearlyEqual(Half, MapPngHalf, 50.0f);
	FString Map = FString::Printf(TEXT("m,%d,%d,%d"), FMath::RoundToInt(CameraYaw), bPicture ? MapVersion : 0, PpPictureSpan);
	// バトルロイヤル: the area now (Z, red) and the one it closes to next (N, white).
	for (TActorIterator<AChaosImpactSuddenDeathZone> It(World); It; ++It)
	{
		if (!It->IsRoyale())
		{
			continue;
		}
		float Next = 0.0f, Seconds = 0.0f;
		bool bClosing = false;
		if (It->GetRoyaleStep(Next, Seconds, bClosing) && Next > 1.0f)
		{
			const FIntPoint N = At(It->GetCenterFor(Next));
			Map += FString::Printf(TEXT(";N,%d,%d,%d"), N.X, N.Y, FMath::RoundToInt(Next / Half * 1000.0f));
		}
		if (const float Radius = It->GetRadius(); Radius > 1.0f)
		{
			const FIntPoint Z = At(It->GetCenter());
			Map += FString::Printf(TEXT(";Z,%d,%d,%d"), Z.X, Z.Y, FMath::RoundToInt(Radius / Half * 1000.0f));
		}
	}
	// クラッシュボール: the goals (their team's colour) and the giant ball.
	for (TActorIterator<AChaosImpactCrashGoal> It(World); It; ++It)
	{
		if (const FIntPoint G = At(It->GetActorLocation()); Inside(G))
		{
			Map += FString::Printf(TEXT(";G,%d,%d,%s"), G.X, G.Y, *PpHex(ChaosImpactMatch::GetTeamColor(It->GetTeamIndex())));
		}
	}
	if (const AChaosImpactCrashBall* Giant = Match->GetCrashBall())
	{
		if (const FIntPoint C = At(Giant->GetActorLocation()); Inside(C))
		{
			Map += FString::Printf(TEXT(";C,%d,%d"), C.X, C.Y);
		}
	}
	// The balls lying about (their kind's colour) and those in the air (small and white).
	int32 Balls = 0;
	for (TActorIterator<AChaosImpactBall> It(World); It && Balls < 48; ++It)
	{
		const FIntPoint B = At(It->GetActorLocation());
		if (It->IsHidden() || It->GetAttachParentActor() || !Inside(B))
		{
			continue;
		}
		Map += FString::Printf(TEXT(";B,%d,%d,%s,%d"), B.X, B.Y, *PpHex(ChaosImpactBallTypes::GetColor(It->GetBallType())), It->IsPickup() ? 1 : 0);
		++Balls;
	}
	// Everyone, in the 全体マップ's colours: CPUs grey, this PC's players their own accent, the others gold, teams their team's.
	const UGameInstance* GameInstance = GetGameInstance();
	const APawn* Mine = Controller->GetPawn();
	for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
	{
		const AChaosImpactCharacter* Character = *It;
		const FIntPoint P = At(Character->GetActorLocation());
		if (!IsValid(Character) || Character->IsEliminated() || Character->IsHidden() || !Inside(P))
		{
			continue;
		}
		FLinearColor Colour = Character->GetCPUNumber() > 0 ? FLinearColor(0.74f, 0.78f, 0.86f, 1.0f) : ChaosImpactPaint::Gold;
		if (const APlayerController* Owner = Cast<APlayerController>(Character->GetController());
			Owner && Owner->IsLocalController() && Owner->GetLocalPlayer() && GameInstance)
		{
			Colour = ChaosImpactPaint::PlayerAccents[FMath::Max(GameInstance->GetLocalPlayers().IndexOfByKey(Owner->GetLocalPlayer()), 0) % 4];
		}
		if (const AChaosImpactPlayerState* State = Character->GetPlayerState<AChaosImpactPlayerState>();
			Match->IsTeamBattle() && State && State->TeamIndex >= 0)
		{
			Colour = ChaosImpactMatch::GetTeamColor(State->TeamIndex);
		}
		const int32 Flags = (Character == Mine ? 1 : 0) | (Mine && Character != Mine && AChaosImpactGameState::AreTeammates(World, Character, Mine) ? 2 : 0)
			| (Character->GetCarriedBallCount() > 0 ? 8 : 0);
		Map += FString::Printf(TEXT(";P,%d,%d,%d,%s,%d,%s"), P.X, P.Y, FMath::RoundToInt(Character->GetActorRotation().Yaw), *PpHex(Colour), Flags,
			Character == Mine ? TEXT("") : *PpEncode(Character->GetOverheadDisplayName()));
	}
	SendText(Phone.Connection, Map);
}

void UChaosImpactPhonePadSubsystem::WatchHits(FPhone& Phone)
{
	const ULocalPlayer* Local = FindLocalPlayer(Phone);
	const APlayerController* Controller = Local ? Local->GetPlayerController(Local->GetWorld()) : nullptr;
	const AChaosImpactCharacter* Character = Controller ? Cast<AChaosImpactCharacter>(Controller->GetPawn()) : nullptr;
	if (!Character || Phone.Connection == INDEX_NONE)
	{
		Phone.LastHealth = -1.0f;
		return;
	}
	const float Health = Character->GetHealth();
	const bool bOut = Character->IsEliminated();
	if (Phone.LastHealth >= 0.0f && Health < Phone.LastHealth - 0.01f)
	{
		SendText(Phone.Connection, bOut || Health <= 0.0f ? TEXT("v,420,ko") : TEXT("v,140,hit"));

	}
	else if (bOut && !Phone.bWasEliminated)
	{
		SendText(Phone.Connection, TEXT("v,420,ko"));
	}
	Phone.LastHealth = Health;
	Phone.bWasEliminated = bOut;
}

// ---------------------------------------------------------------------------------------------------- sounds, hints, codes

void UChaosImpactPhonePadSubsystem::ForwardSound(const UObject* WorldContext, const FString& AssetName, const float Volume, const FVector* Where,
	const float Falloff)
{
	UChaosImpactPhonePadSubsystem* Pads = WorldContext ? Get(WorldContext) : nullptr;
	if (!Pads || !Pads->IsRunning() || Volume <= 0.01f)
	{
		return;
	}
	// A sound with no place that belongs to one player (their menu's, one played for them): only that player's phone. With
	// several here; one player alone has every phone.
	const APlayerController* Owner = Cast<APlayerController>(WorldContext);
	if (const UUserWidget* Widget = Cast<UUserWidget>(WorldContext); !Owner && Widget)
	{
		Owner = Widget->GetOwningPlayer();
	}
	if (const APawn* OwnerPawn = Cast<APawn>(WorldContext); !Owner && OwnerPawn)
	{
		Owner = Cast<APlayerController>(OwnerPawn->GetController());
	}
	const UGameInstance* GameInstance = Pads->GetGameInstance();
	const int32 OwnerIndex = !Where && Owner && Owner->GetLocalPlayer() && GameInstance && GameInstance->GetNumLocalPlayers() > 1
		? GameInstance->GetLocalPlayers().IndexOfByKey(Owner->GetLocalPlayer()) : INDEX_NONE;
	const double Now = FPlatformTime::Seconds();
	for (int32 Slot = 0; Slot < MaxPhones; ++Slot)
	{
		FPhone& Phone = Pads->Phones[Slot];
		if (!Phone.bInUse || !Phone.bSound || Phone.Connection == INDEX_NONE
			|| (OwnerIndex != INDEX_NONE && Pads->GetPhone(Slot).PlayerIndex != OwnerIndex))
		{
			continue;
		}
		// (A burst of the same sound in one moment: once. Not more than a few dozen a second.)
		if (AssetName == Phone.LastSound && Now - Phone.SoundAt < 0.05)
		{
			continue;
		}
		Phone.SoundBudget = FMath::Min(30.0, Phone.SoundBudget + (Now - Phone.SoundAt) * 30.0);
		if (Phone.SoundBudget < 1.0)
		{
			continue;
		}
		// Only what is near: heard from where this phone's player's view is (as the PC hears from its camera), quieter further
		// off and gone beyond the game's own falloff.
		float Loud = Volume;
		if (Where && Falloff > 0.0f)
		{
			const ULocalPlayer* Local = Pads->FindLocalPlayer(Phone);
			const APlayerController* Listener = Local ? Local->GetPlayerController(Local->GetWorld()) : nullptr;
			if (!Listener)
			{
				continue;
			}
			const FVector Ear = Listener->PlayerCameraManager ? Listener->PlayerCameraManager->GetCameraLocation()
				: Listener->GetPawn() ? Listener->GetPawn()->GetActorLocation() : *Where;
			const float Inner = Falloff * 0.22f;
			const float Distance = static_cast<float>(FVector::Dist(Ear, *Where));
			Loud *= Distance <= Inner ? 1.0f : FMath::Max(0.0f, 1.0f - (Distance - Inner) / Falloff);
		}
		if (Loud <= 0.03f)
		{
			continue;
		}
		Phone.SoundBudget -= 1.0;
		Phone.SoundAt = Now;
		Phone.LastSound = AssetName;
		Pads->SendText(Phone.Connection, FString::Printf(TEXT("a,%s,%d"), *AssetName, FMath::Clamp(FMath::RoundToInt(Loud * 100.0f), 1, 200)));
	}
}

bool UChaosImpactPhonePadSubsystem::IsPhoneController(const APlayerController* Controller)
{
	const UChaosImpactPhonePadSubsystem* Pads = Controller ? Get(Controller) : nullptr;
	const ULocalPlayer* Local = Controller ? Controller->GetLocalPlayer() : nullptr;
	const UGameInstance* GameInstance = Pads ? Pads->GetGameInstance() : nullptr;
	if (!Pads || !Local || !GameInstance)
	{
		return false;
	}
	const int32 Index = GameInstance->GetLocalPlayers().IndexOfByKey(Local);
	const bool bSole = GameInstance->GetNumLocalPlayers() <= 1;
	const double Now = FPlatformTime::Seconds();
	for (int32 Slot = 0; Slot < MaxPhones; ++Slot)
	{
		const FPhone& Phone = Pads->Phones[Slot];
		if (!Phone.bInUse || Pads->GetPhone(Slot).PlayerIndex != Index)
		{
			continue;
		}
		// Playing alone, every pad (and the keyboard) is P1's: a phone's only while it is the thing pressed last.
		if (!bSole || (Now - Phone.LastPressAt < 20.0 && ChaosImpactSettings::GetPlayerDevice(Controller) != EChaosImpactDevice::KeyboardMouse))
		{
			return true;
		}
	}
	return false;
}

bool UChaosImpactPhonePadSubsystem::TakeOneHand(const APlayerController* Controller, FOneHand& Out)
{
	UChaosImpactPhonePadSubsystem* Pads = Controller ? Get(Controller) : nullptr;
	const ULocalPlayer* Local = Controller ? Controller->GetLocalPlayer() : nullptr;
	if (!Pads || !Local)
	{
		return false;
	}
	for (int32 Slot = 0; Slot < MaxPhones; ++Slot)
	{
		FPhone& Phone = Pads->Phones[Slot];
		if (!Phone.bInUse || !Phone.bOneHand || Phone.Connection == INDEX_NONE || Pads->FindLocalPlayer(Phone) != Local)
		{
			continue;
		}
		Out.bThumbDown = Phone.bThumbDown;
		Out.HeldSeconds = Phone.bThumbDown ? FPlatformTime::Seconds() - Phone.ThumbDownAt : 0.0;
		Out.bTap = Phone.bOneHandTap;
		Out.bLift = Phone.bOneHandLift;
		Phone.bOneHandTap = Phone.bOneHandLift = false;
		return true;
	}
	return false;
}

FString UChaosImpactPhonePadSubsystem::GetConnectCode() const
{
	// http://192.168.1.205:18080/?k=key -> 205-key (the phone keeps its own first three parts).
	FString Host;
	if (!JoinUrl.Split(TEXT("//"), nullptr, &Host))
	{
		return FString();
	}
	Host.Split(TEXT(":"), &Host, nullptr);
	FString Octet = Host;
	Host.Split(TEXT("."), nullptr, &Octet, ESearchCase::IgnoreCase, ESearchDir::FromEnd);
	return Port == PpFirstPort ? FString::Printf(TEXT("%s-%s"), *Octet, *Key) : FString::Printf(TEXT("%s:%d-%s"), *Octet, Port, *Key);
}

// ---------------------------------------------------------------------------------------------------- names written on the phone

FChaosImpactNameEntry* UChaosImpactPhonePadSubsystem::FindEntry(const FPhone& Phone) const
{
	const TArray<FChaosImpactNameEntry*>& Open = FChaosImpactNameEntry::GetOpenEntries();
	if (Open.IsEmpty() || !Phone.bInUse)
	{
		return nullptr;
	}
	int32 Slot = INDEX_NONE;
	for (int32 Index = 0; Index < MaxPhones; ++Index)
	{
		Slot = &Phones[Index] == &Phone ? Index : Slot;
	}
	const int32 Player = Slot != INDEX_NONE ? GetPhone(Slot).PlayerIndex : INDEX_NONE;
	const UGameInstance* GameInstance = GetGameInstance();
	const bool bSole = !GameInstance || GameInstance->GetNumLocalPlayers() <= 1;
	for (int32 Index = Open.Num() - 1; Index >= 0; --Index)
	{
		FChaosImpactNameEntry* Entry = Open[Index];
		if (Entry && Entry->IsOpen() && (Entry->GetOwner() == Player || (bSole && Player <= 0)))
		{
			return Entry;
		}
	}
	return nullptr;
}

void UChaosImpactPhonePadSubsystem::SendEntry(FPhone& Phone, const double Now)
{
	if (Phone.Connection == INDEX_NONE)
	{
		return;
	}
	// A name being written for this phone's player: the phone opens its own keyboard on it (k,1,title,text,max; k,0 when done).
	const FChaosImpactNameEntry* Entry = FindEntry(Phone);
	const FString State = Entry ? FString::Printf(TEXT("k,1,%s,%s,%d"), *PpEncode(Entry->GetTitle()), *PpEncode(Entry->GetText()),
		ChaosImpactSettings::MaxNameLength) : FString(TEXT("k,0"));
	// (Sent on opening and closing only: the phone's own typing is not overwritten as it goes.)
	const bool bWasOpen = Phone.LastEntry.StartsWith(TEXT("k,1"));
	if (Phone.LastEntry.IsEmpty() || bWasOpen != (Entry != nullptr))
	{
		Phone.LastEntry = State;
		Phone.EntrySentAt = Now;
		SendText(Phone.Connection, State);
	}
}

// ---------------------------------------------------------------------------------------------------- the map's picture

bool UChaosImpactPhonePadSubsystem::FindMapArea(const FPhone& Phone, FVector& OutCenter, float& OutHalf) const
{
	const ULocalPlayer* Local = FindLocalPlayer(Phone);
	UWorld* World = Local ? Local->GetWorld() : nullptr;
	const AChaosImpactGameState* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
	const APlayerController* Controller = Local ? Local->GetPlayerController(World) : nullptr;
	if (!Match || !Controller)
	{
		return false;
	}
	// As the 全体マップ's: a tournament's own arena, the match's stage, else the stage standing in the level.
	const APlayerState* Mine = Controller->PlayerState;
	for (const FChaosImpactTournamentArena& Arena : Match->TournamentArenas)
	{
		if (Mine && Arena.Duel.SideOf(Mine) != INDEX_NONE)
		{
			OutCenter = Arena.Center;
			OutHalf = Arena.HalfExtent;
			return OutHalf > 100.0f;
		}
	}
	if (Match->bVersusMatch)
	{
		OutCenter = Match->StageCenter;
		OutHalf = Match->StageHalfExtent;
		return OutHalf > 100.0f;
	}
	for (TActorIterator<AChaosImpactStageBase> It(World); It; ++It)
	{
		OutCenter = It->GetCenter();
		OutHalf = It->GetHalfExtent();
		return OutHalf > 100.0f;
	}
	if (const APawn* Pawn = Controller->GetPawn())
	{
		OutCenter = Pawn->GetActorLocation();
		OutHalf = 3000.0f;
		return true;
	}
	return false;
}

void UChaosImpactPhonePadSubsystem::UpdateMapPicture(const FPhone& Phone, const double Now)
{
	// One picture for every phone (in play), never holding the game up: filmed now and then, read back from the graphics
	// card a few frames later and made a PNG on a worker thread; a new one (its number up) only when it changed.
	constexpr int32 Pixels = 768;
	if (!MapStage)
	{
		MapStage = MakeShared<std::atomic<int32>, ESPMode::ThreadSafe>(0);
		MapBlueFirst = MakeShared<std::atomic<int32>, ESPMode::ThreadSafe>(1);
		MapMadeHash = MakeShared<std::atomic<uint32>, ESPMode::ThreadSafe>(0);
	}
	const int32 Stage = MapStage->load();
	if (Stage == 1)
	{
		// The copy done on the card: its pixels taken on the render thread (no waiting here).
		if (MapReadback && (MapReadback->IsReady() || Now - MapCopyAt > 2.0))
		{
			MapStage->store(4);
			MapPixels = MakeShared<TArray<FColor>, ESPMode::ThreadSafe>();
			ENQUEUE_RENDER_COMMAND(CIPhoneMapTake)([Readback = MapReadback, Out = MapPixels, StageFlag = MapStage, BlueFirst = MapBlueFirst](FRHICommandListImmediate&)
			{
				int32 RowPixels = 0;
				const uint8* Data = Readback->IsReady() ? static_cast<const uint8*>(Readback->Lock(RowPixels)) : nullptr;
				const bool bBlueFirst = BlueFirst->load() != 0;
				if (Data && RowPixels >= Pixels)
				{
					// (RGBA8 on the card: as FColor's own order.)
					Out->SetNumUninitialized(Pixels * Pixels);
					for (int32 Y = 0; Y < Pixels; ++Y)
					{
						const uint8* Row = Data + static_cast<int64>(Y) * RowPixels * 4;
						for (int32 X = 0; X < Pixels; ++X)
						{
							// (Blue first in the card's memory, as FColor keeps it; or red first.)
							(*Out)[Y * Pixels + X] = bBlueFirst ? FColor(Row[X * 4 + 2], Row[X * 4 + 1], Row[X * 4 + 0], 255)
								: FColor(Row[X * 4 + 0], Row[X * 4 + 1], Row[X * 4 + 2], 255);
						}
					}
				}
				if (Data)
				{
					Readback->Unlock();
				}
				StageFlag->store(Out->Num() == Pixels * Pixels ? 2 : 0);
			});
		}
		return;
	}
	if (Stage == 2)
	{
		// Brightness as the PC shows it (sRGB), then a PNG: on a worker.
		MapStage->store(3);
		MapMade = MakeShared<TArray<uint8>, ESPMode::ThreadSafe>();
		Async(EAsyncExecution::ThreadPool, [In = MapPixels, Out = MapMade, StageFlag = MapStage, HashOut = MapMadeHash]()
		{
			uint8 ToSrgb[256];
			for (int32 Level = 0; Level < 256; ++Level)
			{
				ToSrgb[Level] = FLinearColor(Level / 255.0f, 0.0f, 0.0f).ToFColor(true).R;
			}
			for (FColor& Colour : *In)
			{
				Colour = FColor(ToSrgb[Colour.R], ToSrgb[Colour.G], ToSrgb[Colour.B], 255);
			}
			HashOut->store(FCrc::MemCrc32(In->GetData(), In->Num() * sizeof(FColor)));
			TArray64<uint8> Png;
			FImageUtils::PNGCompressImageArray(Pixels, Pixels, TArrayView64<const FColor>(In->GetData(), In->Num()), Png);
			*Out = TArray<uint8>(Png.GetData(), static_cast<int32>(Png.Num()));
			StageFlag->store(5);
		});
		return;
	}
	if (Stage == 5)
	{
		if (const uint32 Hash = MapMadeHash->load(); MapMade && !MapMade->IsEmpty() && (Hash != MapHash || MapPng.IsEmpty()))
		{
			MapHash = Hash;
			MapPng = MoveTemp(*MapMade);
			++MapVersion;
			PublishFile(TEXT("map.png"), MapPng);
		}
		MapPngCenter = MapShotCenter;
		MapPngHalf = MapShotHalf;
		MapStage->store(0);
		return;
	}
	if (Stage != 0)
	{
		return;
	}
	FVector Center;
	float Half = 0.0f;
	const ULocalPlayer* Local = FindLocalPlayer(Phone);
	UWorld* World = Local ? Local->GetWorld() : nullptr;
	if (!World || !Phone.LastStatus.StartsWith(TEXT("s,play")) || !FindMapArea(Phone, Center, Half))
	{
		return;
	}
	// An area that follows the player (no stage of its own, as in ソロ): a new picture only once they are well away from the
	// last one's middle, not at every step.
	const bool bFollows = FMath::IsNearlyEqual(Half, 3000.0f);
	const double Away = FVector::Dist2D(Center, MapCenter);
	const bool bMoved = !MapCamera.IsValid() || MapCamera->GetWorld() != World || !FMath::IsNearlyEqual(Half, MapHalf, 50.0f)
		|| Away > (bFollows ? Half * 0.35 : 50.0);
	// (Not more often than twice a second however it moves; the same place again only every few seconds.)
	if (Now - MapShotAt < (bMoved ? 0.5 : 4.0))
	{
		return;
	}
	MapShotAt = Now;
	if (!MapTarget)
	{
		MapTarget = NewObject<UTextureRenderTarget2D>(this);
		MapTarget->RenderTargetFormat = RTF_RGBA8;
		MapTarget->ClearColor = FLinearColor(0.02f, 0.03f, 0.06f, 1.0f);
		MapTarget->InitAutoFormat(Pixels, Pixels);
		MapTarget->UpdateResourceImmediate(true);
	}
	if (!MapCamera.IsValid() || MapCamera->GetWorld() != World)
	{
		FActorSpawnParameters Parameters;
		Parameters.ObjectFlags |= RF_Transient;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASceneCapture2D* Camera = World->SpawnActor<ASceneCapture2D>(Center, FRotator(-90.0f, 0.0f, 0.0f), Parameters);
		if (!Camera)
		{
			return;
		}
		USceneCaptureComponent2D* Setup = Camera->GetCaptureComponent2D();
		Setup->ProjectionType = ECameraProjectionMode::Orthographic;
		Setup->TextureTarget = MapTarget;
		// The stage's own colours, flat and clear (the 全体マップ's own look).
		Setup->CaptureSource = ESceneCaptureSource::SCS_BaseColor;
		Setup->bCaptureEveryFrame = false;
		Setup->bCaptureOnMovement = false;
		// (Everything the PC's picture shows, the floor's markings included: the same picture.)
		MapCamera = Camera;
	}
	USceneCaptureComponent2D* Capture = MapCamera->GetCaptureComponent2D();
	// Straight down, the picture's up the field's +X and its right +Y (the phone turns it with the player's view).
	MapCamera->SetActorLocationAndRotation(Center + FVector(0.0f, 0.0f, Half * 2.0f + 4000.0f), FRotator(-90.0f, 0.0f, 0.0f));
	// (Wider than the 全体マップ's square by its diagonal: turned with the view, its corners are never empty.)
	Capture->OrthoWidth = Half * 2.0f * PpPictureSpan / 1000.0f;
	Capture->HiddenActors.Reset();
	for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
	{
		Capture->HiddenActors.Add(*It);
	}
	for (TActorIterator<AChaosImpactBall> It(World); It; ++It)
	{
		Capture->HiddenActors.Add(*It);
	}
	Capture->CaptureScene();
	MapCenter = Center;
	MapHalf = Half;
	MapShotCenter = Center;
	MapShotHalf = Half;
	// The copy back asked for after the filming (the render thread does both in order); taken when it is ready.
	if (!MapReadback)
	{
		MapReadback = MakeShared<FRHIGPUTextureReadback>(TEXT("CIPhoneMap"));
	}
	if (FTextureRenderTargetResource* Resource = MapTarget->GameThread_GetRenderTargetResource())
	{
		MapStage->store(1);
		MapCopyAt = Now;
		ENQUEUE_RENDER_COMMAND(CIPhoneMapCopy)([Readback = MapReadback, Resource, BlueFirst = MapBlueFirst](FRHICommandListImmediate& RHICmdList)
		{
			FRHITexture* Texture = Resource->GetRenderTargetTexture();
			BlueFirst->store(Texture && Texture->GetFormat() == PF_B8G8R8A8 ? 1 : 0);
			Readback->EnqueueCopy(RHICmdList, Texture);
		});
	}
}

// ---------------------------------------------------------------------------------------------------- one player alone

bool UChaosImpactPhonePadSubsystem::IsPhoneInputDevice(const int32 InputDeviceId)
{
	return GPpDevices.Contains(InputDeviceId);
}

bool UChaosImpactPhonePadSubsystem::IsLastPhonePlaying()
{
	return GPpLastPlaying;
}

bool UChaosImpactPhonePadSubsystem::IsSoleLocalPlayer()
{
	return GPpSole;
}

void UChaosImpactPhonePadSubsystem::GiveToSolePlayer(FPhone& Phone)
{
	const UGameInstance* GameInstance = GetGameInstance();
	const ULocalPlayer* First = GameInstance && GameInstance->GetNumLocalPlayers() == 1 ? GameInstance->GetFirstGamePlayer() : nullptr;
	if (!First || !Phone.bInUse)
	{
		return;
	}
	IPlatformInputDeviceMapper& Mapper = IPlatformInputDeviceMapper::Get();
	const FPlatformUserId Mine = First->GetPlatformUserId();
	// (Not one that took another place on 人数選択: that one is its own again, and waits for its player.)
	const AChaosImpactPlayerController* Host = Cast<AChaosImpactPlayerController>(First->GetPlayerController(First->GetWorld()));
	if (Host && Host->FindJoinedPlayerForDevice(Phone.Device.GetId()) > 0)
	{
		if (Phone.OwnUser.IsValid() && Mapper.GetUserForInputDevice(Phone.Device) == Mine)
		{
			ReleaseInput(Phone);
			Mapper.Internal_MapInputDeviceToUser(Phone.Device, Phone.OwnUser, EInputDeviceConnectionState::Connected);
		}
		return;
	}
	if (!Mine.IsValid() || Mapper.GetUserForInputDevice(Phone.Device) == Mine)
	{
		return;
	}
	// Whatever it held let go where it was, then P1's: the menus and the match take it as theirs.
	ReleaseInput(Phone);
	Mapper.Internal_MapInputDeviceToUser(Phone.Device, Mine, EInputDeviceConnectionState::Connected);
	UE_LOG(LogChaosImpact, Log, TEXT("Phone pad: device %d is P1's (one player here)"), Phone.Device.GetId());
}

// ---------------------------------------------------------------------------------------------------- ペイント on the phone

UChaosImpactPaintStudio* UChaosImpactPhonePadSubsystem::FindStudio(const FPhone& Phone) const
{
	const ULocalPlayer* Local = FindLocalPlayer(Phone);
	const AChaosImpactPlayerController* Controller = Local ? Cast<AChaosImpactPlayerController>(Local->GetPlayerController(Local->GetWorld())) : nullptr;
	const UChaosImpactMenuWidget* Menu = Controller && Controller->IsLocalController() ? Controller->GetMenuWidget() : nullptr;
	UChaosImpactPaintStudio* Studio = Menu ? Menu->GetActiveStudio() : nullptr;
	return Studio && Studio->IsOpen() ? Studio : nullptr;
}

void UChaosImpactPhonePadSubsystem::SendPaintState(FPhone& Phone, UChaosImpactPaintStudio* Studio, const double Now)
{
	const int32 Conn = Phone.Connection;
	if (!Phone.bPaletteSent)
	{
		// The palette, once (the same as the PC's).
		TArray<FString> Swatches;
		for (int32 Row = 0; Row < ChaosImpactCustomColour::PaletteRows; ++Row)
		{
			for (int32 Column = 0; Column < ChaosImpactCustomColour::PaletteColumns; ++Column)
			{
				Swatches.Add(ChaosImpactCustomColour::GetPaletteSwatch(Column, Row).ToHex().Left(6));
			}
		}
		SendText(Conn, FString::Printf(TEXT("pp,%d,%s"), ChaosImpactCustomColour::PaletteColumns, *FString::Join(Swatches, TEXT("|"))));
		Phone.bPaletteSent = true;
		Phone.PaintToldVersion = 0;
	}
	if (Now < Phone.PaintStateAt)
	{
		return;
	}
	Phone.PaintStateAt = Now + 0.1;
	// The brush and the tool as they are now (whatever drew last, the phone or the PC), the colours used lately.
	const FChaosImpactBrush& Brush = Studio->GetBrush();
	TArray<FString> Recent;
	if (const UChaosImpactColourSubsystem* Colours = UChaosImpactColourSubsystem::Get(Studio))
	{
		for (const FColor& Colour : Colours->GetRecent())
		{
			Recent.Add(Colour.ToHex().Left(6));
		}
	}
	const FString State = FString::Printf(TEXT("pq,1,%d,%s,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%s"), static_cast<int32>(Studio->GetTool()), *Brush.Colour.ToHex().Left(6),
		FMath::RoundToInt(Studio->GetBrushAmount(0) * 1000.0f), FMath::RoundToInt(Studio->GetBrushAmount(1) * 1000.0f), FMath::RoundToInt(Studio->GetBrushAmount(2) * 1000.0f),
		Brush.bMirror ? 1 : 0, static_cast<int32>(Brush.Shape), FMath::RoundToInt(Brush.Angle), FMath::RoundToInt(Brush.Aspect * 1000.0f),
		Studio->CanUndo() ? 1 : 0, Studio->CanRedo() ? 1 : 0, Brush.Stamp.IsValid() ? 1 : 0, *FString::Join(Recent, TEXT("|")));
	if (State != Phone.LastPaintState)
	{
		Phone.LastPaintState = State;
		SendText(Conn, State);
	}
}

void UChaosImpactPhonePadSubsystem::HandlePaint(FPhone& Phone, const TArray<FString>& Parts)
{
	UChaosImpactPaintStudio* Studio = FindStudio(Phone);
	if (!Studio)
	{
		return;
	}
	const FString& Command = Parts[1];
	const auto Number = [&Parts](const int32 Index) { return Parts.IsValidIndex(Index) ? FCString::Atof(*Parts[Index]) : 0.0f; };
	if (Command == TEXT("pen") && Parts.Num() >= 5)
	{
		// q,pen,<phase>,<x>,<y> (thousandths of the view across and down).
		Studio->RemotePen(FCString::Atoi(*Parts[2]), FVector2D(Number(3) / 1000.0f, Number(4) / 1000.0f));
	}
	else if (Command == TEXT("view") && Parts.Num() >= 7)
	{
		// q,view,<turn yaw>,<turn pitch>,<zoom by, thousandths>,<slide x>,<slide y> (thousandths of the view).
		Studio->RemoteView(Number(2), Number(3), Number(4) / 1000.0f, FVector2D(Number(5) / 1000.0f, Number(6) / 1000.0f));
	}
	else if (Command == TEXT("tool"))
	{
		Studio->SetTool(static_cast<UChaosImpactPaintStudio::ETool>(FMath::Clamp(FCString::Atoi(*Parts[2]), 0, UChaosImpactPaintStudio::ToolCount - 1)));
	}
	else if (Command == TEXT("colour") && Parts.Num() >= 3)
	{
		Studio->SetColour(FColor::FromHex(Parts[2]), true);
		if (Studio->GetTool() == UChaosImpactPaintStudio::ETool::Eraser || Studio->GetTool() == UChaosImpactPaintStudio::ETool::Picker)
		{
			Studio->SetTool(UChaosImpactPaintStudio::ETool::Pen);
		}
	}
	else if (Command == TEXT("slider") && Parts.Num() >= 4)
	{
		Studio->SetBrushAmount(FMath::Clamp(FCString::Atoi(*Parts[2]), 0, 2), Number(3) / 1000.0f);
	}
	else if (Command == TEXT("mirror"))
	{
		Studio->GetBrush().bMirror = !Studio->GetBrush().bMirror;
	}
	else if (Command == TEXT("shape") && Parts.Num() >= 3)
	{
		const EChaosImpactPenShape Shape = static_cast<EChaosImpactPenShape>(FMath::Clamp(FCString::Atoi(*Parts[2]), 0, static_cast<int32>(EChaosImpactPenShape::Count) - 1));
		if (Shape != EChaosImpactPenShape::Stamp || Studio->GetBrush().Stamp.IsValid())
		{
			Studio->SetShape(Shape);
		}
	}
	else if (Command == TEXT("angle"))
	{
		Studio->GetBrush().Angle = FMath::Fmod(FMath::Fmod(Number(2), 360.0f) + 360.0f, 360.0f);
	}
	else if (Command == TEXT("aspect"))
	{
		Studio->GetBrush().Aspect = FMath::Clamp(Number(2) / 1000.0f, 0.25f, 4.0f);
	}
	else if (Command == TEXT("undo")) { Studio->Undo(); }
	else if (Command == TEXT("redo")) { Studio->Redo(); }
	else if (Command == TEXT("reset")) { Studio->ResetView(); }
	else if (Command == TEXT("clear")) { Studio->ClearAll(); }
	else if (Command == TEXT("done")) { Studio->Finish(true); }
	else if (Command == TEXT("quit")) { Studio->Finish(false); }
	Phone.PaintStateAt = 0.0;
}

void UChaosImpactPhonePadSubsystem::UpdatePaintPicture(UChaosImpactPaintStudio* Studio, const double Now)
{
	// As the map's picture: the copy back from the graphics card a few frames on, the JPEG made on a worker.
	if (!PaintStage)
	{
		PaintStage = MakeShared<std::atomic<int32>, ESPMode::ThreadSafe>(0);
		PaintBlueFirst = MakeShared<std::atomic<int32>, ESPMode::ThreadSafe>(1);
	}
	const int32 Stage = PaintStage->load();
	if (Stage == 1)
	{
		if (PaintReadback && (PaintReadback->IsReady() || Now - PaintCopyAt > 1.0))
		{
			PaintStage->store(4);
			PaintPixels = MakeShared<TArray<FColor>, ESPMode::ThreadSafe>();
			ENQUEUE_RENDER_COMMAND(CIPhonePaintTake)([Readback = PaintReadback, Out = PaintPixels, StageFlag = PaintStage, W = PaintWidth, H = PaintHeight,
				BlueFirst = PaintBlueFirst](FRHICommandListImmediate&)
			{
				int32 RowPixels = 0;
				const uint8* Data = Readback->IsReady() ? static_cast<const uint8*>(Readback->Lock(RowPixels)) : nullptr;
				const bool bBlueFirst = BlueFirst->load() != 0;
				if (Data && RowPixels >= W)
				{
					Out->SetNumUninitialized(W * H);
					for (int32 Y = 0; Y < H; ++Y)
					{
						const uint8* Row = Data + static_cast<int64>(Y) * RowPixels * 4;
						for (int32 X = 0; X < W; ++X)
						{
							(*Out)[Y * W + X] = bBlueFirst ? FColor(Row[X * 4 + 2], Row[X * 4 + 1], Row[X * 4 + 0], 255)
								: FColor(Row[X * 4 + 0], Row[X * 4 + 1], Row[X * 4 + 2], 255);
						}
					}
				}
				if (Data)
				{
					Readback->Unlock();
				}
				StageFlag->store(Out->Num() == W * H && W > 0 ? 2 : 0);
			});
		}
		return;
	}
	if (Stage == 2)
	{
		PaintStage->store(3);
		PaintMade = MakeShared<TArray<uint8>, ESPMode::ThreadSafe>();
		Async(EAsyncExecution::ThreadPool, [In = PaintPixels, Out = PaintMade, StageFlag = PaintStage, W = PaintWidth, H = PaintHeight]()
		{
			// (At most 720 across: a phone's screen, light to send.)
			FImageView View(In->GetData(), W, H, EGammaSpace::sRGB);
			FImage Small;
			const float Shrink = FMath::Min(1.0f, 720.0f / W);
			const int32 SW = FMath::Max(1, FMath::RoundToInt(W * Shrink)), SH = FMath::Max(1, FMath::RoundToInt(H * Shrink));
			FImageCore::ResizeTo(View, Small, SW, SH, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			TArray64<uint8> Jpeg;
			FImageUtils::CompressImage(Jpeg, TEXT("jpg"), Small, 82);
			*Out = TArray<uint8>(Jpeg.GetData(), static_cast<int32>(Jpeg.Num()));
			StageFlag->store(5);
		});
		return;
	}
	if (Stage == 5)
	{
		if (PaintMade && !PaintMade->IsEmpty())
		{
			PaintJpg = MoveTemp(*PaintMade);
			++PaintVersion;
			PublishFile(TEXT("paint.jpg"), PaintJpg);
		}
		PaintStage->store(0);
		return;
	}
	if (Stage != 0 || Now - PaintShotAt < 1.0 / 15.0)
	{
		return;
	}
	UTextureRenderTarget2D* Picture = Cast<UTextureRenderTarget2D>(Studio->GetViewPicture());
	FTextureRenderTargetResource* Resource = Picture ? Picture->GameThread_GetRenderTargetResource() : nullptr;
	if (!Resource || Picture->SizeX <= 0 || Picture->SizeY <= 0)
	{
		return;
	}
	PaintShotAt = Now;
	PaintWidth = Picture->SizeX;
	PaintHeight = Picture->SizeY;
	if (!PaintReadback)
	{
		PaintReadback = MakeShared<FRHIGPUTextureReadback>(TEXT("CIPhonePaint"));
	}
	PaintStage->store(1);
	PaintCopyAt = Now;
	ENQUEUE_RENDER_COMMAND(CIPhonePaintCopy)([Readback = PaintReadback, Resource, BlueFirst = PaintBlueFirst](FRHICommandListImmediate& RHICmdList)
	{
		FRHITexture* Texture = Resource->GetRenderTargetTexture();
		BlueFirst->store(Texture && Texture->GetFormat() == PF_B8G8R8A8 ? 1 : 0);
		Readback->EnqueueCopy(RHICmdList, Texture);
	});
}

// ---------------------------------------------------------------------------------------------------- キャラ選択 on the phones

UChaosImpactCharacterSelect* UChaosImpactPhonePadSubsystem::FindCharacterSelect() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const ULocalPlayer* First = GameInstance ? GameInstance->GetFirstGamePlayer() : nullptr;
	const AChaosImpactPlayerController* Host = First ? Cast<AChaosImpactPlayerController>(First->GetPlayerController(First->GetWorld())) : nullptr;
	UChaosImpactMenuWidget* Menu = Host ? Host->GetMenuWidget() : nullptr;
	UChaosImpactCharacterSelect* Select = Menu && Menu->GetScreen() == EChaosImpactScreen::CharacterSelect ? Menu->GetCharacterSelect() : nullptr;
	return Select && Select->IsOpen() ? Select : nullptr;
}

int32 UChaosImpactPhonePadSubsystem::CharaPlayerOf(const FPhone& Phone, const UChaosImpactCharacterSelect* Select) const
{
	if (!Select || Phone.Connection == INDEX_NONE)
	{
		return INDEX_NONE;
	}
	int32 Player = INDEX_NONE;
	const UGameInstance* GameInstance = GetGameInstance();
	if (const ULocalPlayer* Local = FindLocalPlayer(Phone); Local && GameInstance)
	{
		Player = GameInstance->GetLocalPlayers().IndexOfByKey(Local);
	}
	if (Player == INDEX_NONE && GameInstance)
	{
		// (Before the match hands the devices out: the place its press took in 人数選択.)
		const ULocalPlayer* First = GameInstance->GetFirstGamePlayer();
		const AChaosImpactPlayerController* Host = First ? Cast<AChaosImpactPlayerController>(First->GetPlayerController(First->GetWorld())) : nullptr;
		Player = Host ? Host->FindJoinedPlayerForDevice(Phone.Device.GetId()) : INDEX_NONE;
	}
	if (Player == INDEX_NONE && Select->GetPlayerCount() == 1)
	{
		Player = 0;
	}
	return Player >= 0 && Player < Select->GetPlayerCount() ? Player : INDEX_NONE;
}

void UChaosImpactPhonePadSubsystem::SendChara(FPhone& Phone, UChaosImpactCharacterSelect* Select, const double Now)
{
	const int32 Player = CharaPlayerOf(Phone, Select);
	if (Player == INDEX_NONE)
	{
		return;
	}
	if (!Phone.bRosterSent)
	{
		// The roster: each name (locked ones as ？？？) and whether it is locked.
		TArray<FString> Items;
		for (int32 Index = 0; Index < ChaosImpactRoster::Num(); ++Index)
		{
			const bool bOpen = UChaosImpactCharacterSelect::IsTileUnlocked(Index);
			Items.Add(PpEncode(bOpen ? FString(ChaosImpactRoster::Get(Index).Name) : FString(TEXT("？？？"))) + (bOpen ? TEXT("~0") : TEXT("~1")));
		}
		SendText(Phone.Connection, FString::Printf(TEXT("cl,%d,%s"), Items.Num(), *FString::Join(Items, TEXT("|"))));
		Phone.bRosterSent = true;
	}
	// The nicknames there are (0: the guest).
	TArray<FString> Names;
	for (int32 Index = 0; Index < ChaosImpactSettings::GetProfileCount(); ++Index)
	{
		Names.Add(PpEncode(Index == 0 ? FString(TEXT("ゲスト")) : ChaosImpactSettings::GetProfile(Index).Name));
	}
	const FString NameList = FString::Printf(TEXT("cn,%d,%s"), ChaosImpactSettings::MaxProfiles, *FString::Join(Names, TEXT("|")));
	if (NameList != Phone.LastNames)
	{
		Phone.LastNames = NameList;
		SendText(Phone.Connection, NameList);
	}
	const int32 Character = Select->GetCharacter(Player);
	const int32 Colour = Select->GetColour(Player);
	const FString State = FString::Printf(TEXT("c,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%s"), Player + 1, static_cast<int32>(Select->GetStep(Player)),
		Select->GetCursorTile(Player), Character, Colour, Select->GetPreset(Player), Select->IsReady(Player) ? 1 : 0, Select->AreAllReady() ? 1 : 0,
		Select->IsStarting() ? 1 : 0, Select->GetProfile(Player), CharaPortraitVersion,
		CharaPictureVersion[FMath::Clamp(Player, 0, 3)], *PpHex(ChaosImpactRoster::GetColourSwatch(FMath::Max(Colour, 0))));
	if (State != Phone.LastChara || Now - Phone.CharaAt > 1.5)
	{
		Phone.LastChara = State;
		Phone.CharaAt = Now;
		SendText(Phone.Connection, State);
	}
}

void UChaosImpactPhonePadSubsystem::HandleChara(FPhone& Phone, const TArray<FString>& Parts)
{
	UChaosImpactCharacterSelect* Select = FindCharacterSelect();
	const int32 Player = CharaPlayerOf(Phone, Select);
	if (!Select || Player == INDEX_NONE)
	{
		return;
	}
	Phone.LastPressAt = FPlatformTime::Seconds();
	Phone.CharaAt = 0.0;
	const FString& Command = Parts[0];
	if (Command == TEXT("cs") && Parts.Num() >= 2)
	{
		// A card: that character picked (from wherever they were: back to the icons first).
		const int32 Tile = FCString::Atoi(*Parts[1]);
		if (Tile < 0 || Tile >= ChaosImpactRoster::Num() || !UChaosImpactCharacterSelect::IsTileUnlocked(Tile))
		{
			return;
		}
		for (int32 Guard = 0; Guard < 3 && Select->GetStep(Player) != UChaosImpactCharacterSelect::EStep::Character; ++Guard)
		{
			Select->PressBack(Player);
		}
		Select->PointAt(Player, Tile);
		Select->PressConfirm(Player);
	}
	else if (Command == TEXT("cc"))
	{
		Select->PressConfirm(Player);
	}
	else if (Command == TEXT("cb"))
	{
		// (On the icons, もどる would take everyone off the screen: only P1's does, as on the PC.)
		if (Select->GetStep(Player) != UChaosImpactCharacterSelect::EStep::Character || Player == 0)
		{
			Select->PressBack(Player);
		}
	}
	else if (Command == TEXT("cm") && Parts.Num() >= 2)
	{
		Select->MoveCursor(Player, FCString::Atoi(*Parts[1]) < 0 ? -1 : 1, 0);
	}
	else if (Command == TEXT("cnp") && Parts.Num() >= 2)
	{
		Select->SetProfileFromPhone(Player, FCString::Atoi(*Parts[1]));
	}
	else if (Command == TEXT("cnn") && Parts.Num() >= 2)
	{
		Select->SetNewNameFromPhone(Player, PpDecode(Parts[1]));
	}
}

void UChaosImpactPhonePadSubsystem::PublishPicture(UTextureRenderTarget2D* Picture, const FString& Name, const FBox2f& Crop, const int32 Width,
	TFunction<void()> OnPublished)
{
	FTextureRenderTargetResource* Resource = Picture ? Picture->GameThread_GetRenderTargetResource() : nullptr;
	TArray<FColor> Pixels;
	if (!Resource || !Resource->ReadPixels(Pixels) || Pixels.Num() != Picture->SizeX * Picture->SizeY)
	{
		return;
	}
	++CharaEncoding;
	const int32 W = Picture->SizeX, H = Picture->SizeY;
	TWeakObjectPtr<UChaosImpactPhonePadSubsystem> Weak(this);
	Async(EAsyncExecution::ThreadPool, [Weak, Name, Crop, Width, W, H, Pixels = MoveTemp(Pixels), OnPublished = MoveTemp(OnPublished)]() mutable
	{
		// The part shown, shrunk; every pixel solid (the card's own colours are behind it on the phone).
		const int32 X0 = FMath::Clamp(FMath::RoundToInt(Crop.Min.X * W), 0, W - 1), Y0 = FMath::Clamp(FMath::RoundToInt(Crop.Min.Y * H), 0, H - 1);
		const int32 X1 = FMath::Clamp(FMath::RoundToInt(Crop.Max.X * W), X0 + 1, W), Y1 = FMath::Clamp(FMath::RoundToInt(Crop.Max.Y * H), Y0 + 1, H);
		TArray<FColor> Part;
		Part.SetNumUninitialized((X1 - X0) * (Y1 - Y0));
		for (int32 Y = Y0; Y < Y1; ++Y)
		{
			for (int32 X = X0; X < X1; ++X)
			{
				FColor C = Pixels[Y * W + X];
				C.A = 255;
				Part[(Y - Y0) * (X1 - X0) + (X - X0)] = C;
			}
		}
		FImageView View(Part.GetData(), X1 - X0, Y1 - Y0, EGammaSpace::sRGB);
		FImage Small;
		const int32 SW = FMath::Max(1, FMath::Min(Width, X1 - X0)), SH = FMath::Max(1, FMath::RoundToInt(static_cast<float>(Y1 - Y0) * SW / (X1 - X0)));
		FImageCore::ResizeTo(View, Small, SW, SH, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		TArray64<uint8> Jpeg;
		FImageUtils::CompressImage(Jpeg, TEXT("jpg"), Small, 84);
		TArray<uint8> Bytes(Jpeg.GetData(), static_cast<int32>(Jpeg.Num()));
		AsyncTask(ENamedThreads::GameThread, [Weak, Name, Bytes = MoveTemp(Bytes), OnPublished = MoveTemp(OnPublished)]()
		{
			if (UChaosImpactPhonePadSubsystem* Pads = Weak.Get())
			{
				--Pads->CharaEncoding;
				if (!Bytes.IsEmpty())
				{
#if !UE_BUILD_SHIPPING
					// (QA: -CIPhoneQA keeps each picture in Saved/PhonePadQA to look at.)
					if (FParse::Param(FCommandLine::Get(), TEXT("CIPhoneQA")))
					{
						FFileHelper::SaveArrayToFile(Bytes, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PhonePadQA"), Name));
					}
#endif
					Pads->PublishFile(Name, Bytes);
					if (OnPublished)
					{
						OnPublished();
					}
				}
			}
		});
	});
}

void UChaosImpactPhonePadSubsystem::UpdateCharaPictures(UChaosImpactCharacterSelect* Select, const double Now)
{
	if (CharaEncoding > 0 || Now - CharaShotAt < 0.06)
	{
		return;
	}
	// A player's own picture (the character in its colour): a moment after it changes.
	for (const FPhone& Phone : Phones)
	{
		const int32 Player = Phone.bInUse ? CharaPlayerOf(Phone, Select) : INDEX_NONE;
		if (Player < 0 || Player > 3)
		{
			continue;
		}
		const uint32 PictureKey = HashCombine(HashCombine(GetTypeHash(Select->GetCharacter(Player)), GetTypeHash(Select->GetColour(Player))),
			HashCombine(GetTypeHash(Select->GetPreset(Player)), static_cast<uint32>(Select->GetStep(Player)) + 1u));
		if (PictureKey != CharaPictureKey[Player])
		{
			CharaPictureKey[Player] = PictureKey;
			CharaPictureChangedAt[Player] = Now;
		}
		if (PictureKey != CharaPictureMade[Player] && Now - CharaPictureChangedAt[Player] > 0.45)
		{
			if (UTextureRenderTarget2D* Own = Select->GetPlayerPicture(Player))
			{
				CharaPictureMade[Player] = PictureKey;
				CharaShotAt = Now;
				PublishPicture(Own, FString::Printf(TEXT("charap%d.jpg"), Player), FBox2f(FVector2f(0.12f, 0.0f), FVector2f(0.88f, 1.0f)), 420,
					[this, Player]() { ++CharaPictureVersion[Player]; });
				return;
			}
		}
	}
	// The faces, one at a time, each once its textures have arrived (its first second or so).
	CharaPortraitDone.SetNum(ChaosImpactRoster::Num());
	for (int32 Index = 0; Index < CharaPortraitDone.Num(); ++Index)
	{
		double BornAt = -1.0;
		UTextureRenderTarget2D* Face = CharaPortraitDone[Index] || !UChaosImpactCharacterSelect::IsTileUnlocked(Index) ? nullptr
			: Select->GetPortraitPicture(Index, BornAt);
		if (!Face || BornAt < 0.0 || Now - BornAt < 1.3)
		{
			continue;
		}
		// The upper body, as the スマホ版's cards (whole for those whose faces are low), three wide to four tall.
		const auto Kind = ChaosImpactRoster::Get(Index).Kind;
		const bool bWholeBody = Kind == EChaosImpactModelKind::Authored || Kind == EChaosImpactModelKind::Handstand;
		const bool bMugCarp = Index == ChaosImpactRoster::CapIndex;
		FBox2f Crop = bWholeBody ? FBox2f(FVector2f(0.03f, 0.2f), FVector2f(0.97f, 0.8f))
			: bMugCarp ? FBox2f(FVector2f(0.14f, 0.06f), FVector2f(0.86f, 0.62f)) : FBox2f(FVector2f(0.2f, 0.04f), FVector2f(0.8f, 0.5f));
		const float Tall = (Crop.Max.X - Crop.Min.X) * (static_cast<float>(Face->SizeX) / FMath::Max(Face->SizeY, 1)) * (4.0f / 3.0f);
		Crop.Max.Y = FMath::Min(1.0f, Crop.Min.Y + Tall);
		Crop.Min.Y = FMath::Max(0.0f, Crop.Max.Y - Tall);
		CharaPortraitDone[Index] = true;
		CharaShotAt = Now;
		PublishPicture(Face, FString::Printf(TEXT("chara%d.jpg"), Index), Crop, 270, [this]() { ++CharaPortraitVersion; });
		return;
	}
}

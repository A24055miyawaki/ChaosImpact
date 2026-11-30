#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include <atomic>
#include "GenericPlatform/GenericApplicationMessageHandler.h"
#include "ChaosImpactQr.h"
#include "ChaosImpactPhonePad.generated.h"

class FSocket;
class FChaosImpactPhonePadServer;

/**
 * スマホコントローラー (2026-11-23, the user): up to three phones on the same Wi-Fi play as controllers, with nothing to
 * install. The 人数選択 screen's スマホをつなぐ shows a QR code; a phone reads it and its browser opens this machine's
 * page (Content/ChaosImpact/PhonePad/index.html): the touch controls of the スマホ版's 通常 style, a map of the field, its
 * own placing of the controls and vibration.
 *
 * - This machine serves the page and a WebSocket on one port (plain HTTP on the local network; a key made at random each
 *   time the server starts is in the QR code's address, so nobody else on the Wi-Fi can come in).
 * - Each phone is an input device of the engine's own (IPlatformInputDeviceMapper), sending what a game pad would: so the
 *   人数選択 screen takes it with a button press like any controller, and every menu and the match take its buttons as a
 *   pad's (A jump, B dash, Y tackle, RT throw, LT cancel, LB swap, D-pad and the sticks...).
 * - Back to the phone: which player it is, whether it is in a menu or playing, the map (eight times a second) and
 *   vibrations (hit, knocked out).
 * A phone that drops out keeps its place for a minute (its buttons let go at once); coming back with the same page
 * (its own id, kept in the browser) takes it up again.
 */
UCLASS()
class CHAOSIMPACT_API UChaosImpactPhonePadSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UChaosImpactPhonePadSubsystem* Get(const UObject* WorldContext);
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Starts serving (on the first free port from 18080). False: no network to serve on. */
	bool Start();
	void Stop();
	bool IsRunning() const { return Server.IsValid(); }
	/** The address a phone opens (the QR code's text), and the code itself. */
	const FString& GetJoinUrl() const { return JoinUrl; }
	const ChaosImpactQr::FCode& GetQr() const { return Qr; }

	static constexpr int32 MaxPhones = 3;
	struct FPhoneStatus
	{
		bool bInUse = false;
		bool bConnected = false;
		int32 InputDeviceId = INDEX_NONE;
		/** The local player it plays as (0-based; INDEX_NONE: not one yet). */
		int32 PlayerIndex = INDEX_NONE;
	};
	FPhoneStatus GetPhone(int32 Slot) const;
	/** Whether a device (an input device id) is one of the phones; and whether a local player (0-based) plays with one. */
	static bool IsPhoneDevice(const UObject* WorldContext, int32 InputDeviceId);
	static bool IsPhonePlayer(const UObject* WorldContext, int32 PlayerIndex);
	int32 CountConnected() const;
	/**
	 * Every sound effect the game plays: each phone sounds it too, if it is set to (2026-11-23, the user: all of them).
	 * Where (null: heard everywhere alike, as the menus' and the screen's own): quieter the further that phone's player is,
	 * as the game's own falloff (Falloff: its distance; 0: none).
	 */
	static void ForwardSound(const UObject* WorldContext, const FString& AssetName, float Volume = 1.0f, const FVector* Where = nullptr,
		float Falloff = 0.0f);
	/** This player is playing with a phone (their hints in its own button names). */
	static bool IsPhoneController(const class APlayerController* Controller);
	/** Whether an input device (any world) is one of the phones; whether the phone pressed last is playing (not in a menu);
	 * whether one player alone is on this machine (the hints follow the device pressed last). */
	static bool IsPhoneInputDevice(int32 InputDeviceId);
	static bool IsLastPhonePlaying();
	static bool IsSoleLocalPlayer();
	/** What a phone already connected to another PC types to come here: this machine's address's last part and the key
	 * (":port" too when not the usual one), e.g. 205-ab12cd34. */
	FString GetConnectCode() const;

	/**
	 * 片手モード on the phone (2026-11-24, the user): the thumb's state for this player's phone, if it is in that mode: down
	 * (and for how long), and (taken once) a tap and a let-go after a while. False: no phone of theirs in 片手モード.
	 */
	struct FOneHand
	{
		bool bThumbDown = false;
		double HeldSeconds = 0.0;
		bool bTap = false;
		bool bLift = false;
	};
	static bool TakeOneHand(const class APlayerController* Controller, FOneHand& Out);

	/** Tests: a phone's buttons and sticks as if it had sent them (Slot's phone must be connected). */
	void InjectForTests(int32 Slot, uint32 Buttons, const FVector2D& Left, const FVector2D& Right);

private:
	struct FPhone
	{
		bool bInUse = false;
		FString ClientId;
		FInputDeviceId Device;
		/** Its own user (none of the players'): where it goes back to when it takes a place other than 1P. */
		FPlatformUserId OwnUser;
		int32 Connection = INDEX_NONE;
		double LostAt = 0.0;
		uint32 Buttons = 0;
		uint32 SentButtons = 0;
		float Axes[4] = {0.0f, 0.0f, 0.0f, 0.0f};
		float SentAxes[4] = {0.0f, 0.0f, 0.0f, 0.0f};
		double AxesSentAt = 0.0;
		double StatusAt = 0.0;
		double StatusSentAt = 0.0;
		double MapAt = 0.0;
		FString LastStatus;
		float LastHealth = -1.0f;
		bool bWasEliminated = false;
		/** The key each button was sent as (a player's own setting turns 投げる into whatever they throw with). */
		FName SentKeys[16];
		/** Its sounds wanted (the page's setting), its last press, what it was last told of a name being written. */
		bool bSound = true;
		double LastPressAt = 0.0;
		double SoundAt = 0.0;
		double SoundBudget = 30.0;
		FString LastSound;
		FString LastEntry;
		double EntrySentAt = 0.0;
		/** ペイント on the phone: what it was last told of the brush, the picture it was last told of, the palette sent. */
		FString LastPaintState;
		double PaintStateAt = 0.0;
		int32 PaintToldVersion = 0;
		bool bPaletteSent = false;
		/** Its map shown (the page says): no map sent while it is hidden. */
		bool bMapWanted = true;
		/** 片手モード (the page says): the thumb down and since when (FPlatformTime), a tap and a let-go not yet taken. */
		bool bOneHand = false;
		bool bThumbDown = false;
		double ThumbDownAt = 0.0;
		bool bOneHandTap = false;
		bool bOneHandLift = false;
		/** キャラ選択 on the phone (2026-11-24): the roster sent, the nicknames and the state it was last told. */
		bool bRosterSent = false;
		FString LastNames;
		FString LastChara;
		double CharaAt = 0.0;
	};

	bool Tick(float DeltaSeconds);
	void HandleMessage(int32 Index, const FString& Text);
	/** Out to a page (by its line's number, the network thread's), and a line closed. */
	void SendText(int32 Connection, const FString& Text);
	void CloseConnection(int32 Connection);
	/** A picture the pages fetch (map.png, paint.jpg) handed to the network thread. */
	void PublishFile(const FString& Name, const TArray<uint8>& Bytes);
	int32 TakePhone(const FString& ClientId, int32 Connection);
	void LosePhone(int32 Phone);
	void PushInput(FPhone& Phone, bool bForce);
	void ReleaseInput(FPhone& Phone);
	void SendStatus(FPhone& Phone, double Now);
	void SendMap(FPhone& Phone);
	void WatchHits(FPhone& Phone);
	class ULocalPlayer* FindLocalPlayer(const FPhone& Phone) const;
	/** The name entry a phone writes into (its own player's, or the only player's), if one is open. */
	class FChaosImpactNameEntry* FindEntry(const FPhone& Phone) const;
	void SendEntry(FPhone& Phone, double Now);
	/** The picture of the field from above (as the 全体マップ's), filmed now and then; its area for this phone. */
	bool FindMapArea(const FPhone& Phone, FVector& OutCenter, float& OutHalf) const;
	void UpdateMapPicture(const FPhone& Phone, double Now);
	/** One player alone here: a phone is theirs, as a controller plugged in is (menus included), unless it took another place. */
	void GiveToSolePlayer(FPhone& Phone);
	/** The ペイント open for this phone's player (カラーエディット's or キャラクリエイト's), if one is. */
	class UChaosImpactPaintStudio* FindStudio(const FPhone& Phone) const;
	void SendPaintState(FPhone& Phone, class UChaosImpactPaintStudio* Studio, double Now);
	void HandlePaint(FPhone& Phone, const TArray<FString>& Parts);
	/** The view as the PC shows it, filmed for the phones (fifteen times a second, off the game's own time). */
	void UpdatePaintPicture(class UChaosImpactPaintStudio* Studio, double Now);
	/**
	 * キャラ選択 on the phones (2026-11-24, the user: each phone's player picks their character and nickname on it, the
	 * list as the スマホ版's scrolling cards): the select screen open now, the player a phone picks for, what it is told
	 * ("cl" the roster, "cn" the nicknames, "c" its state), what it asks ("cs" a card, "cc" 決定, "cb" もどる, "cm" a colour,
	 * "cnp" / "cnn" a nickname), and the pictures it shows (each character's face, and its player's own in its colour).
	 */
	class UChaosImpactCharacterSelect* FindCharacterSelect() const;
	int32 CharaPlayerOf(const FPhone& Phone, const class UChaosImpactCharacterSelect* Select) const;
	void SendChara(FPhone& Phone, class UChaosImpactCharacterSelect* Select, double Now);
	void HandleChara(FPhone& Phone, const TArray<FString>& Parts);
	void UpdateCharaPictures(class UChaosImpactCharacterSelect* Select, double Now);
	/** A picture read back now, its Crop (0-1) shrunk to Width across and made a JPEG on a worker, then published as Name. */
	void PublishPicture(class UTextureRenderTarget2D* Picture, const FString& Name, const FBox2f& Crop, int32 Width, TFunction<void()> OnPublished);
	TArray<bool> CharaPortraitDone;
	int32 CharaPortraitVersion = 0;
	double CharaShotAt = 0.0;
	uint32 CharaPictureKey[4] = {};
	uint32 CharaPictureMade[4] = {};
	double CharaPictureChangedAt[4] = {};
	int32 CharaPictureVersion[4] = {};
	int32 CharaEncoding = 0;
	TSharedPtr<FGenericApplicationMessageHandler> GetHandler() const;
	FString PickHostAddress() const;

	/**
	 * The network (2026-11-23, the user: lag, and hard to connect): its own thread accepts, reads, answers the pages' files
	 * and pings and writes, so a loading screen or a slow frame never holds a phone up; the game thread only takes the
	 * phones' messages and gives its own, once a frame.
	 */
	TSharedPtr<FChaosImpactPhonePadServer, ESPMode::ThreadSafe> Server;
	TMap<int32, int32> ConnectionPhones;
	TArray<TPair<int32, FString>> Outgoing;
	TArray<int32> Closing;
	int32 Port = 0;
	FString Key;
	FString JoinUrl;
	ChaosImpactQr::FCode Qr;
	FPhone Phones[MaxPhones];
	TArray<uint8> Page;
	FTSTicker::FDelegateHandle TickHandle;
	UPROPERTY(Transient)
	TObjectPtr<class UTextureRenderTarget2D> MapTarget;
	TWeakObjectPtr<class ASceneCapture2D> MapCamera;
	TArray<uint8> MapPng;
	/** The picture's way back from the graphics card and its making into a PNG, off the game's own time (2026-11-23: a
	 * waiting read every frame in ソロ made the game crawl): 0 idle, 1 copy asked, 2 its pixels here, 3 being made a PNG. */
	TSharedPtr<class FRHIGPUTextureReadback> MapReadback;
	TSharedPtr<TArray<FColor>, ESPMode::ThreadSafe> MapPixels;
	TSharedPtr<TArray<uint8>, ESPMode::ThreadSafe> MapMade;
	TSharedPtr<std::atomic<int32>, ESPMode::ThreadSafe> MapStage;
	TSharedPtr<std::atomic<uint32>, ESPMode::ThreadSafe> MapMadeHash;
	double MapCopyAt = 0.0;
	/** ペイント's view on its way to the phones (as the map's picture: 0 idle, 1 copy asked, 2 here, 3 made into a JPEG, 5 done). */
	TSharedPtr<class FRHIGPUTextureReadback> PaintReadback;
	TSharedPtr<TArray<FColor>, ESPMode::ThreadSafe> PaintPixels;
	TSharedPtr<TArray<uint8>, ESPMode::ThreadSafe> PaintMade;
	TSharedPtr<std::atomic<int32>, ESPMode::ThreadSafe> PaintStage;
	/** The pictures' targets keep blue first (BGRA) or red first: read as they really are. */
	TSharedPtr<std::atomic<int32>, ESPMode::ThreadSafe> MapBlueFirst;
	TSharedPtr<std::atomic<int32>, ESPMode::ThreadSafe> PaintBlueFirst;
	TArray<uint8> PaintJpg;
	int32 PaintVersion = 0;
	int32 PaintWidth = 0;
	int32 PaintHeight = 0;
	double PaintShotAt = 0.0;
	double PaintCopyAt = 0.0;
	/** Where the picture being made was filmed, and where the one the phones have was (its middle and half width). */
	FVector MapShotCenter = FVector::ZeroVector;
	float MapShotHalf = 0.0f;
	FVector MapPngCenter = FVector::ZeroVector;
	float MapPngHalf = 0.0f;
	int32 MapVersion = 0;
	uint32 MapHash = 0;
	double MapShotAt = 0.0;
	FVector MapCenter = FVector::ZeroVector;
	float MapHalf = 0.0f;
};

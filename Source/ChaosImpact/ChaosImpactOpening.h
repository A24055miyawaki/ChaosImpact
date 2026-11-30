#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "Blueprint/UserWidget.h"
#include "ChaosImpactOpening.generated.h"

class UAnimSequence;
class UAudioComponent;
class UChaosImpactPuppetComponent;
class USkeletalMeshComponent;
class UChaosImpactOpeningWords;
class UCameraComponent;
class UDirectionalLightComponent;
class UMaterialInstanceDynamic;
class URectLightComponent;
class USceneComponent;
class USkyLightComponent;
class UStaticMeshComponent;

/**
 * ソロモードのオープニングムービー (2026-11-21): the script (Downloads/オープニング.txt) and then the title, the way a
 * Conan film's opening ends (緋色の弾丸's: a red light tunnel, slicing glitches, thick gold-sided letters slammed in one by
 * one with the camera right on them, the subtitle out of red streaks, smoke and the hero object beside the logo).
 *
 * Everything is a function of the music's time (Pose): the music is BGM_Opening (Tenseness cut to 36.8 s,
 * _audio/bgm/make_opening_edit.py) and every change of picture is on a hit of it (ChaosImpactOpeningCues.h, from
 * Scripts/Opening/opening_cues.py). Playing, the time is read from the music itself; capturing (-CIOpeningCapture), it
 * steps 1/60 s a frame and each frame is saved (Saved/Opening/frames) to be put together with the music.
 *
 * The logos are real 3D (Scripts/Opening/make_logo_meshes.py): every letter a slab cut from the logo art, its face the
 * art, its bevel and sides gold.
 *
 * Command line: -CIOpeningCapture -CIOpeningFrom=26 -CIOpeningTo=38.3 (frames), -CIOpeningStill=34.5 (one picture).
 */
UCLASS(meta=(DisplayName="Chaos Impact Opening Movie"))
class AChaosImpactOpening : public AActor
{
	GENERATED_BODY()

public:
	AChaosImpactOpening();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** The movie's length (s): the solo title takes over after. */
	static constexpr float Length = 59.65f;

private:
	struct FPiece
	{
		/** Animated (its place in the logo is Home); the mesh under it sits the right way round. */
		USceneComponent* Pivot = nullptr;
		UStaticMeshComponent* Mesh = nullptr;
		UMaterialInstanceDynamic* Face = nullptr;
		UMaterialInstanceDynamic* Bevel = nullptr;
		/** Every slot's (the sweep hides all of them as it is drawn). */
		TArray<UMaterialInstanceDynamic*> All;
		FVector Home = FVector::ZeroVector;
		FName Name;
		bool bTop = false;
	};

	void Build();
	/** The hall behind the title shown or put away (its lights too). */
	void ShowHall(bool bShow);
	FPiece* Find(const TCHAR* Set, const TCHAR* Name);
	UStaticMeshComponent* AddPlane(UMaterialInterface* Material, UMaterialInstanceDynamic*& OutMID, const FName& Name);

	/** Everything at music time T. */
	void Pose(float T);
	void PoseLogo(float T);
	/** The script part (the President, the narration, the hero's throw) and the dash (the ball through the light). */
	void BuildStory();
	void PoseStory(float T);
	void PoseDash(float T);
	/** Puts the hall where the story's shots expect it (its own frame = the world), or behind the title (turned, lower). */
	void PlaceHall(bool bForTitle);
	/** A point in the hall (its frame) in the movie's. */
	FVector InHall(const FVector& Local) const;
	void SetCameraAt(const FVector& From, const FVector& LookAt, float Fov, float Roll = 0.0f);

public:
	/** The words over the picture (the President's line, the narration, 許せない！). */
	void PaintWords(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer) const;
	/** Skips the movie at once (as a press would): on to where it goes. */
	void Skip() { Finish(); }
	/** Skipped by the player (counts toward the hidden 実績 ドパガキ). */
	void SkipByPlayer();
	/** Still holding its first moment while the loading screen is up (it starts from the top once that has gone). */
	bool IsWaitingForScreen() const { return bWaitingForScreen; }

private:

	/** A piece flying in to its place, landing at Land (over Dur s, from Offset and turned by Turn). */
	void FlyIn(FPiece& Piece, float T, float Land, float Dur, const FVector& Offset, const FRotator& Turn, float FromScale = 1.0f);
	void SetCamera(const FVector& Target, float Yaw, float Pitch, float Roll, float Distance, float Fov);
	void Billboard(UStaticMeshComponent* Plane);

	/** Over or skipped: on to the new file's world map (solo mode's title when opened on its own). */
	void Finish();
	/** A press that skips the movie (after its first moment). */
	bool WantsSkip() const;

	void OnMusicPercent(const UAudioComponent* Component, const class USoundWave* Wave, float Percent);

	// ---- The promotional poster's layers (-CIPoster; ChaosImpactOpeningPoster.cpp): not part of the game.
	void BeginPoster();
	void TickPoster();
	void SetUpPosterShot(int32 Index);
	void FramePosterShot(int32 Index);
	/** The flat ground behind a layer: -1 none, 0 black, 1 white. */
	void SetPosterMatte(int32 Shade);
	bool bPoster = false;
	int32 PosterShot = 0;
	int32 PosterStep = 0;
	int32 PosterWait = 0;
	UStaticMeshComponent* Matte = nullptr;
	UMaterialInstanceDynamic* MatteMID = nullptr;
	UPROPERTY()
	TArray<TObjectPtr<AActor>> PosterFigures;
	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> PosterSkel;

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;
	UPROPERTY()
	TObjectPtr<UCameraComponent> Camera;
	UPROPERTY()
	TObjectPtr<UDirectionalLightComponent> Key;
	UPROPERTY()
	TObjectPtr<USkyLightComponent> Sky;
	UPROPERTY()
	TArray<TObjectPtr<URectLightComponent>> Rims;
	UPROPERTY()
	TObjectPtr<UAudioComponent> Music;
	/** The movie's sound effects, one track timed to it (_audio/sfx/build_sfx_opening.py). */
	UPROPERTY()
	TObjectPtr<UAudioComponent> Effects;
	bool bFinished = false;
	UPROPERTY()
	TArray<TObjectPtr<UObject>> Kept;

	TArray<FPiece> Pieces;

	// ---- The script part and the dash.
	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Pres;
	UPROPERTY()
	TObjectPtr<UAnimSequence> PresAgura;
	UPROPERTY()
	TObjectPtr<UAnimSequence> PresThrow;
	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> HeroSource;
	UPROPERTY()
	TObjectPtr<UChaosImpactPuppetComponent> Hero;
	UPROPERTY()
	TObjectPtr<UAnimSequence> HeroIdle;
	UPROPERTY()
	TObjectPtr<UAnimSequence> HeroThrow;
	UPROPERTY()
	TObjectPtr<UAnimSequence> HeroWalkClip;
	UPROPERTY()
	TObjectPtr<UChaosImpactOpeningWords> Words;
	UStaticMeshComponent* Globe = nullptr;
	UMaterialInstanceDynamic* GlobeMID = nullptr;
	UStaticMeshComponent* Flag = nullptr;
	UMaterialInstanceDynamic* FlagMID = nullptr;
	UStaticMeshComponent* FlagPole = nullptr;
	TArray<UStaticMeshComponent*> Bars;
	TArray<UStaticMeshComponent*> Glass;
	TArray<UMaterialInstanceDynamic*> GlassMIDs;
	TArray<UStaticMeshComponent*> Bokeh;
	TArray<UStaticMeshComponent*> Rays;
	UPROPERTY()
	TObjectPtr<class UPointLightComponent> RimLamp;
	UStaticMeshComponent* Word = nullptr;
	TArray<UMaterialInstanceDynamic*> WordMIDs;
	UStaticMeshComponent* Spot = nullptr;
	FName PresHand;
	FName PresHead;
	/** Its neck (its face is the elephant head above it: the model has no head bone) and its right upper palm (in the hand
	 * bone's frame), found from the model. */
	FName PresNeck;
	FVector PresPalm = FVector::ZeroVector;
	bool bPresPalm = false;
	/** Where the hero's hand let the ball go (its last held place before the throw): the flight starts there. */
	FVector ThrowFrom = FVector::ZeroVector;
	bool bThrowFrom = false;
	float PresScale = 1.0f;
	float StoryTime = -1.0f;
	bool bHallForTitle = true;
	/** The letters of カオスインパクト in order. */
	TArray<int32> TopOrder;

	UStaticMeshComponent* Backdrop = nullptr;
	UMaterialInstanceDynamic* BackdropMID = nullptr;
	UMaterialInstanceDynamic* PostMID = nullptr;
	UStaticMeshComponent* Ball = nullptr;
	UMaterialInstanceDynamic* BallMID = nullptr;
	UStaticMeshComponent* BigBall = nullptr;
	UStaticMeshComponent* Ring = nullptr;
	UStaticMeshComponent* Trail = nullptr;
	UMaterialInstanceDynamic* TrailMID = nullptr;
	UMaterialInstanceDynamic* RingMID = nullptr;
	TArray<UStaticMeshComponent*> Twinkles;
	TArray<UMaterialInstanceDynamic*> TwinkleMIDs;
	TArray<UStaticMeshComponent*> Streaks;
	TArray<UMaterialInstanceDynamic*> StreakMIDs;
	UPROPERTY()
	TObjectPtr<class AChaosImpactWhiteHall> Hall;
	bool bHallShown = false;
	bool bHallSet = false;
	TArray<UStaticMeshComponent*> Shards;
	TArray<UMaterialInstanceDynamic*> ShardMIDs;
	UStaticMeshComponent* RedFlare = nullptr;
	UMaterialInstanceDynamic* RedFlareMID = nullptr;
	UStaticMeshComponent* RedStreak = nullptr;
	UMaterialInstanceDynamic* RedStreakMID = nullptr;
	UStaticMeshComponent* BlueStar = nullptr;
	UMaterialInstanceDynamic* BlueStarMID = nullptr;
	UStaticMeshComponent* BlueStreak = nullptr;
	UMaterialInstanceDynamic* BlueStreakMID = nullptr;
	TArray<UStaticMeshComponent*> Smoke;
	TArray<UMaterialInstanceDynamic*> SmokeMIDs;

	/** Where the logos stand (their middles). */
	FVector TopCenter = FVector::ZeroVector;
	FVector SubCenter = FVector::ZeroVector;

	// Time: from the music (playing) or the frame count (capturing).
	float MusicTime = 0.0f;
	double MusicStamp = 0.0;
	bool bMusicHeard = false;
	double StartedAt = 0.0;
	/** (2026-11-23) Played only once the loading screen has gone (its first moment held till then): it starts from its
	 *  very beginning on the screen, not part way through behind the loading screen. */
	bool bWaitingForScreen = true;
	double ScreenClearAt = -1.0;
	bool bCapture = false;
	float CaptureFrom = 0.0f;
	float CaptureTo = Length;
	/** A capture's frames a second (-CIOpeningFps=, 60 by default; 24 for a film's look). */
	float CaptureFps = 60.0f;
	float Still = -1.0f;
	TArray<float> Stills;
	int32 StillIndex = 0;
	int32 Frame = 0;
	int32 Warmup = 0;
	bool bWarm = false;
	int32 WarmFrame = 0;
	int32 QuietFrames = 0;
	FString FrameDir;
};

/** The words over the opening (drawn by the movie). */
UCLASS()
class UChaosImpactOpeningWords : public UUserWidget
{
	GENERATED_BODY()

public:
	TWeakObjectPtr<AChaosImpactOpening> Movie;

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
};

/** The opening's level: no pawn, no HUD; the movie's camera is the view. */
UCLASS()
class AChaosImpactOpeningGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AChaosImpactOpeningGameMode();
};

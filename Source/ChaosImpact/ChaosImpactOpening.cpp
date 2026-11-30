#include "ChaosImpactOpening.h"
#include "ChaosImpactRecords.h"
#include "GameMapsSettings.h"
#include "ChaosImpactMovies.h"

#include "Camera/CameraComponent.h"
#include "ChaosImpactOpeningCues.h"
#include "ChaosImpactOpeningLogo.h"
#include "ChaosImpactPuppetComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/AudioComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "ChaosImpactWhiteHall.h"
#include "Components/LightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Sound/SoundWave.h"
#include "UnrealClient.h"
#include "ChaosImpactLoadingScreen.h"
#include "ChaosImpactSoloStages.h"
#include "ChaosImpactSettings.h"
#include "InputCoreTypes.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
namespace Cue = ChaosImpactOpeningCues;

const TCHAR* Folder = TEXT("/Game/ChaosImpact/Opening");
/** The imported pieces come in lying right = +X, up = -Y, face towards +Z; turned by this they stand in the logo's frame:
 *  right = +Y, up = +Z, face towards -X (the camera's side). */
FRotator MeshFix()
{
	return FMatrix(FVector(0.0f, 1.0f, 0.0f), FVector(0.0f, 0.0f, -1.0f), FVector(-1.0f, 0.0f, 0.0f), FVector::ZeroVector).Rotator();
}
/** Where the logos stand: their middles (the game logo above, the subtitle close under it, as the title screen has them). */
constexpr float TopZ = 36.0f;
constexpr float SubZ = -36.0f;

float Clamp01(const float X) { return FMath::Clamp(X, 0.0f, 1.0f); }
float EaseOut(const float X) { const float Y = 1.0f - Clamp01(X); return 1.0f - Y * Y * Y; }
float EaseInOut(const float X) { const float Y = Clamp01(X); return Y * Y * (3.0f - 2.0f * Y); }
/** Overshoots a little and settles (a slam that bites). */
float EaseOutBack(const float X)
{
	const float Y = Clamp01(X) - 1.0f;
	constexpr float S = 1.9f;
	return 1.0f + Y * Y * ((S + 1.0f) * Y + S);
}
/** 1 at T0, falling to 0 over Decay seconds (0 before T0). */
float Pulse(const float T, const float T0, const float Decay)
{
	return T < T0 ? 0.0f : FMath::Exp(-(T - T0) / FMath::Max(Decay, 0.001f) * 3.0f);
}
/** 0 → 1 between A and B. */
float Ramp(const float T, const float A, const float B) { return Clamp01((T - A) / FMath::Max(B - A, 0.0001f)); }

template <typename TAsset>
TAsset* LoadAsset(const FString& Name)
{
	return LoadObject<TAsset>(nullptr, *Name);
}

/** The camera shots of the letters' slams (緋色の弾丸: a new angle for every letter, the camera right on it). */
struct FShot
{
	float Yaw, Pitch, Roll, Distance, Fov;
};
const FShot LetterShots[8] = {
	{38.0f, -14.0f, -8.0f, 105.0f, 50.0f},
	{-36.0f, 15.0f, 9.0f, 95.0f, 48.0f},
	{52.0f, 6.0f, -12.0f, 88.0f, 52.0f},
	{-48.0f, -17.0f, 7.0f, 92.0f, 48.0f},
	{26.0f, 20.0f, -6.0f, 80.0f, 54.0f},
	{-58.0f, -6.0f, 12.0f, 96.0f, 46.0f},
	{46.0f, -19.0f, -9.0f, 90.0f, 50.0f},
	{-32.0f, 11.0f, 7.0f, 110.0f, 48.0f},
};
/** How each letter flies in (from where, relative to its place, and turned how). */
const FVector LetterFrom[8] = {
	{-320.0f, -160.0f, 120.0f}, {-300.0f, 180.0f, -140.0f}, {-340.0f, -200.0f, -90.0f}, {-280.0f, 150.0f, 160.0f},
	{-260.0f, -120.0f, -170.0f}, {-330.0f, 210.0f, 100.0f}, {-300.0f, -180.0f, 150.0f}, {-320.0f, 160.0f, -120.0f},
};
const FRotator LetterTurn[8] = {
	{70.0f, -60.0f, 30.0f}, {-80.0f, 50.0f, -25.0f}, {60.0f, 75.0f, 40.0f}, {-65.0f, -70.0f, -35.0f},
	{85.0f, 40.0f, 20.0f}, {-70.0f, -55.0f, 45.0f}, {75.0f, 65.0f, -30.0f}, {-60.0f, -45.0f, 25.0f},
};
const float LetterLand[8] = {Cue::Ka, Cue::O, Cue::Su, Cue::I, Cue::N, Cue::Pa, Cue::Ku, Cue::To};
/** A cut to a letter's shot comes this much before its slam, so it is seen flying in and landing on the beat. */
constexpr float Lead = 0.12f;
}

AChaosImpactOpeningGameMode::AChaosImpactOpeningGameMode()
{
	DefaultPawnClass = nullptr;
}

AChaosImpactOpening::AChaosImpactOpening()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Root);
	Camera->SetConstraintAspectRatio(false);
}

UStaticMeshComponent* AChaosImpactOpening::AddPlane(UMaterialInterface* Material, UMaterialInstanceDynamic*& OutMID, const FName& Name)
{
	static UStaticMesh* PlaneMesh = LoadAsset<UStaticMesh>(TEXT("/Engine/BasicShapes/Plane.Plane"));
	UStaticMeshComponent* Plane = NewObject<UStaticMeshComponent>(this, Name);
	Plane->SetStaticMesh(PlaneMesh);
	Plane->SetupAttachment(Root);
	Plane->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Plane->SetCastShadow(false);
	Plane->RegisterComponent();
	OutMID = Material ? UMaterialInstanceDynamic::Create(Material, this) : nullptr;
	if (OutMID)
	{
		Plane->SetMaterial(0, OutMID);
	}
	return Plane;
}

void AChaosImpactOpening::Build()
{
	TopCenter = FVector(0.0f, 0.0f, TopZ);
	SubCenter = FVector(0.0f, 0.0f, SubZ);
	UMaterialInterface* Letter = LoadAsset<UMaterialInterface>(FString(Folder) + TEXT("/M_CI_OpLetter.M_CI_OpLetter"));
	for (const ChaosImpactOpeningLogo::FPiece& Info : ChaosImpactOpeningLogo::Pieces)
	{
		const FString Name = FString::Printf(TEXT("SM_Op_%s_%s"), Info.Set, Info.Name);
		UStaticMesh* Mesh = LoadAsset<UStaticMesh>(FString::Printf(TEXT("%s/Logo/%s.%s"), Folder, *Name, *Name));
		if (!Mesh)
		{
			UE_LOG(LogTemp, Warning, TEXT("Opening: no mesh %s"), *Name);
			continue;
		}
		FPiece Piece;
		Piece.bTop = FCString::Strcmp(Info.Set, TEXT("top")) == 0;
		Piece.Name = Info.Name;
		Piece.Home = (Piece.bTop ? TopCenter : SubCenter) + FVector(0.0f, Info.Right, Info.Up);
		Piece.Pivot = NewObject<USceneComponent>(this, *(Name + TEXT("_Pivot")));
		Piece.Pivot->SetupAttachment(Root);
		Piece.Pivot->RegisterComponent();
		Piece.Mesh = NewObject<UStaticMeshComponent>(this, *Name);
		Piece.Mesh->SetStaticMesh(Mesh);
		Piece.Mesh->SetupAttachment(Piece.Pivot);
		Piece.Mesh->SetRelativeRotation(MeshFix());
		Piece.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece.Mesh->RegisterComponent();
		// Each piece's face and bevel its own: they flash when it lands; the glint runs over every one.
		const TArray<FName> Slots = Piece.Mesh->GetMaterialSlotNames();
		for (int32 I = 0; I < Slots.Num(); ++I)
		{
			const FString Slot = Slots[I].ToString();
			UMaterialInstanceDynamic* MID = Piece.Mesh->CreateDynamicMaterialInstance(I);
			Piece.All.Add(MID);
			if (Slot.StartsWith(TEXT("Face")))
			{
				Piece.Face = MID;
			}
			else if (Slot.StartsWith(TEXT("Bevel")))
			{
				Piece.Bevel = MID;
			}
		}
		Pieces.Add(Piece);
	}
	for (const TCHAR* Name : {TEXT("ka"), TEXT("o"), TEXT("su"), TEXT("i"), TEXT("n"), TEXT("pa"), TEXT("ku"), TEXT("to")})
	{
		const int32 Index = Pieces.IndexOfByPredicate([Name](const FPiece& P) { return P.bTop && P.Name == Name; });
		TopOrder.Add(Index);
	}

	// The far wall: a colour field with rays (緋色's magenta, the tunnel's red, the final smoke's grey violet).
	Backdrop = AddPlane(LoadAsset<UMaterialInterface>(FString(Folder) + TEXT("/M_CI_OpBackdrop.M_CI_OpBackdrop")), BackdropMID, TEXT("Backdrop"));
	// (On the camera, far behind everything: it fills every shot, however steep.)
	Backdrop->AttachToComponent(Camera, FAttachmentTransformRules::KeepRelativeTransform);
	Backdrop->SetRelativeLocation(FVector(14000.0f, 0.0f, 0.0f));
	Backdrop->SetRelativeRotation(FRotator(90.0f, 0.0f, 0.0f));
	Backdrop->SetRelativeScale3D(FVector(245.0f, 434.0f, 1.0f));

	// The white dodgeball (the hero's throw, the light that draws 避's sweep, the の), and the big one of the final picture.
	UStaticMesh* Sphere = LoadAsset<UStaticMesh>(FString(Folder) + TEXT("/Logo/SM_Op_Sphere.SM_Op_Sphere"));
	if (!Sphere)
	{
		Sphere = LoadAsset<UStaticMesh>(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	}
	UMaterialInterface* BallMat = LoadAsset<UMaterialInterface>(FString(Folder) + TEXT("/M_CI_OpBall.M_CI_OpBall"));
	Ball = NewObject<UStaticMeshComponent>(this, TEXT("Ball"));
	Ball->SetStaticMesh(Sphere);
	Ball->SetupAttachment(Root);
	Ball->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Ball->RegisterComponent();
	BallMID = BallMat ? UMaterialInstanceDynamic::Create(BallMat, this) : nullptr;
	Ball->SetMaterial(0, BallMID);
	BigBall = NewObject<UStaticMeshComponent>(this, TEXT("BigBall"));
	BigBall->SetStaticMesh(Sphere);
	BigBall->SetupAttachment(Root);
	BigBall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BigBall->RegisterComponent();
	BigBall->SetMaterial(0, BallMID);

	UMaterialInterface* Glow = LoadAsset<UMaterialInterface>(FString(Folder) + TEXT("/M_CI_OpGlow.M_CI_OpGlow"));
	Trail = AddPlane(Glow, TrailMID, TEXT("Trail"));
	if (TrailMID)
	{
		TrailMID->SetScalarParameterValue(TEXT("Kind"), 1.0f);
		TrailMID->SetScalarParameterValue(TEXT("Width"), 6.0f);
		TrailMID->SetVectorParameterValue(TEXT("Col"), FLinearColor(1.0f, 0.85f, 0.55f));
	}
	Ring = AddPlane(Glow, RingMID, TEXT("Ring"));
	if (RingMID)
	{
		RingMID->SetScalarParameterValue(TEXT("Kind"), 2.0f);
	}
	for (int32 I = 0; I < 3; ++I)
	{
		UMaterialInstanceDynamic* MID = nullptr;
		Twinkles.Add(AddPlane(Glow, MID, *FString::Printf(TEXT("Twinkle%d"), I)));
		TwinkleMIDs.Add(MID);
	}
	for (int32 I = 0; I < 16; ++I)
	{
		UMaterialInstanceDynamic* MID = nullptr;
		Shards.Add(AddPlane(Glow, MID, *FString::Printf(TEXT("Shard%d"), I)));
		if (MID)
		{
			MID->SetScalarParameterValue(TEXT("Kind"), 1.0f);
			MID->SetScalarParameterValue(TEXT("Width"), 4.0f);
			const FLinearColor Cols[3] = {FLinearColor(1.0f, 0.2f, 0.12f), FLinearColor(1.0f, 0.55f, 0.15f), FLinearColor(1.0f, 0.9f, 0.8f)};
			MID->SetVectorParameterValue(TEXT("Col"), Cols[I % 3]);
		}
		ShardMIDs.Add(MID);
	}
	const auto Light = [&](UStaticMeshComponent*& Out, UMaterialInstanceDynamic*& OutMID, const TCHAR* Name, const float Kind, const FLinearColor& Col, const float Width)
	{
		Out = AddPlane(Glow, OutMID, Name);
		if (OutMID)
		{
			OutMID->SetScalarParameterValue(TEXT("Kind"), Kind);
			OutMID->SetScalarParameterValue(TEXT("Width"), Width);
			OutMID->SetVectorParameterValue(TEXT("Col"), Col);
		}
	};
	Light(RedFlare, RedFlareMID, TEXT("RedFlare"), 0.0f, FLinearColor(1.0f, 0.5f, 0.25f), 30.0f);
	Light(RedStreak, RedStreakMID, TEXT("RedStreak"), 1.0f, FLinearColor(1.0f, 0.3f, 0.12f), 8.0f);
	Light(BlueStar, BlueStarMID, TEXT("BlueStar"), 0.0f, FLinearColor(0.7f, 0.85f, 1.0f), 30.0f);
	Light(BlueStreak, BlueStreakMID, TEXT("BlueStreak"), 1.0f, FLinearColor(0.6f, 0.8f, 1.0f), 10.0f);
	for (int32 I = 0; I < 14; ++I)
	{
		UMaterialInstanceDynamic* MID = nullptr;
		Streaks.Add(AddPlane(Glow, MID, *FString::Printf(TEXT("Streak%d"), I)));
		if (MID)
		{
			MID->SetScalarParameterValue(TEXT("Kind"), 1.0f);
			MID->SetVectorParameterValue(TEXT("Col"), FLinearColor(1.0f, 0.25f, 0.35f));
		}
		StreakMIDs.Add(MID);
	}
	UMaterialInterface* SmokeMat = LoadAsset<UMaterialInterface>(FString(Folder) + TEXT("/M_CI_OpSmoke.M_CI_OpSmoke"));
	for (int32 I = 0; I < 7; ++I)
	{
		UMaterialInstanceDynamic* MID = nullptr;
		UStaticMeshComponent* Card = AddPlane(SmokeMat, MID, *FString::Printf(TEXT("Smoke%d"), I));
		if (MID)
		{
			MID->SetScalarParameterValue(TEXT("Seed"), I * 3.7f);
		}
		Smoke.Add(Card);
		SmokeMIDs.Add(MID);
	}

	// ホワイトボールハウスの大広間 (the final stage's hall: marble, gold, the colonnade with the President's soldiers lined
	// behind it, chandeliers, red velvet, the throne under the rose window) behind the title, the camera inside it looking
	// across the hall at the throne (the hall turned 30 degrees: seen at a slant), its floor well below. Hidden (lights and all)
	// until the subtitle comes.
	FActorSpawnParameters HallSpawn;
	HallSpawn.Owner = this;
	Hall = GetWorld()->SpawnActor<AChaosImpactWhiteHall>(AChaosImpactWhiteHall::StaticClass(),
		GetActorTransform().TransformPosition(FVector(-1760.0f, -1830.0f, -900.0f)), GetActorRotation() + FRotator(0.0f, 30.0f, 0.0f), HallSpawn);
	if (Hall)
	{
		Hall->SetCinematic(true);
		ShowHall(false);
	}

	// Light: a warm key from the upper left front, cool rims behind for the gold edges, and the sky captured from the scene
	// (bright studio panels out of sight above and to the sides: what the metal reflects).
	Key = NewObject<UDirectionalLightComponent>(this, TEXT("Key"));
	Key->SetupAttachment(Root);
	Key->SetRelativeRotation(FRotator(-38.0f, 35.0f, 0.0f));
	Key->SetIntensity(4.0f);
	Key->SetLightColor(FLinearColor(1.0f, 0.93f, 0.85f));
	// (The title's own light: the hall around it must not shadow it.)
	Key->SetCastShadows(false);
	Key->RegisterComponent();
	for (int32 I = 0; I < 2; ++I)
	{
		URectLightComponent* Rim = NewObject<URectLightComponent>(this, *FString::Printf(TEXT("Rim%d"), I));
		Rim->SetupAttachment(Root);
		Rim->SetRelativeLocation(FVector(180.0f, I == 0 ? -380.0f : 380.0f, 160.0f));
		Rim->SetRelativeRotation((FVector(-60.0f, I == 0 ? 380.0f : -380.0f, -120.0f)).Rotation());
		Rim->SetIntensity(60.0f);
		Rim->SetIntensityUnits(ELightUnits::Candelas);
		Rim->SetLightColor(I == 0 ? FLinearColor(1.0f, 0.55f, 0.75f) : FLinearColor(0.6f, 0.75f, 1.0f));
		Rim->SetSourceWidth(200.0f);
		Rim->SetSourceHeight(60.0f);
		Rim->SetAttenuationRadius(2000.0f);
		Rim->SetCastShadows(false);
		Rim->RegisterComponent();
		Rims.Add(Rim);
	}
	UMaterialInterface* LightMat = LoadAsset<UMaterialInterface>(FString(Folder) + TEXT("/M_CI_OpLight.M_CI_OpLight"));
	const FVector PanelAt[4] = {{-200.0f, 0.0f, 900.0f}, {-500.0f, -900.0f, 300.0f}, {-500.0f, 900.0f, 300.0f}, {-1400.0f, 0.0f, 500.0f}};
	for (int32 I = 0; I < 4; ++I)
	{
		UMaterialInstanceDynamic* MID = nullptr;
		UStaticMeshComponent* Panel = AddPlane(LightMat, MID, *FString::Printf(TEXT("Panel%d"), I));
		Panel->SetRelativeLocation(PanelAt[I]);
		Panel->SetRelativeRotation((-PanelAt[I]).Rotation() + FRotator(90.0f, 0.0f, 0.0f));
		Panel->SetRelativeScale3D(FVector(3.0f, 14.0f, 1.0f));
		Panel->SetVisibleInSceneCaptureOnly(true);
		if (MID)
		{
			MID->SetVectorParameterValue(TEXT("Col"), I == 0 ? FLinearColor(1.0f, 0.95f, 0.9f) : FLinearColor(1.0f, 0.8f, 0.9f));
			MID->SetScalarParameterValue(TEXT("Intensity"), 14.0f);
		}
	}
	Sky = NewObject<USkyLightComponent>(this, TEXT("Sky"));
	Sky->SetupAttachment(Root);
	Sky->SourceType = ESkyLightSourceType::SLS_CapturedScene;
	Sky->SetIntensity(1.0f);
	Sky->RegisterComponent();

	// The camera's picture: fixed exposure, bloom, lens flares, motion blur, depth of field, and the glitch / flash pass.
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	PP.bOverride_AutoExposureMethod = true;
	PP.AutoExposureMethod = AEM_Manual;
	PP.bOverride_AutoExposureBias = true;
	PP.AutoExposureBias = 0.0f;
	PP.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	PP.AutoExposureApplyPhysicalCameraExposure = false;
	PP.bOverride_BloomIntensity = true;
	PP.BloomIntensity = 0.9f;
	PP.bOverride_BloomThreshold = true;
	PP.BloomThreshold = 1.2f;
	PP.bOverride_LensFlareIntensity = true;
	PP.LensFlareIntensity = 0.35f;
	PP.bOverride_MotionBlurAmount = true;
	PP.MotionBlurAmount = 0.6f;
	PP.bOverride_MotionBlurMax = true;
	PP.MotionBlurMax = 6.0f;
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.55f;
	PP.bOverride_FilmGrainIntensity = true;
	PP.FilmGrainIntensity = 0.08f;
	PP.bOverride_DepthOfFieldFstop = true;
	PP.DepthOfFieldFstop = 2.8f;
	PP.bOverride_DepthOfFieldSensorWidth = true;
	PP.DepthOfFieldSensorWidth = 24.89f;
	PP.bOverride_DepthOfFieldFocalDistance = true;
	PP.bOverride_SceneFringeIntensity = true;
	PP.bOverride_ColorSaturation = true;
	PP.bOverride_ColorGain = true;
	PP.bOverride_ScreenSpaceReflectionIntensity = true;
	PP.ScreenSpaceReflectionIntensity = 100.0f;
	PP.bOverride_ScreenSpaceReflectionQuality = true;
	PP.ScreenSpaceReflectionQuality = 100.0f;
	if (UMaterialInterface* Post = LoadAsset<UMaterialInterface>(FString(Folder) + TEXT("/M_CI_OpPost.M_CI_OpPost")))
	{
		PostMID = UMaterialInstanceDynamic::Create(Post, this);
		PP.WeightedBlendables.Array.Add(FWeightedBlendable(1.0f, PostMID));
	}

	// The music (playing, not capturing): the movie's clock.
	if (!bCapture && Still < 0.0f && !bPoster)
	{
		if (USoundWave* Wave = LoadAsset<USoundWave>(TEXT("/Game/ChaosImpact/Audio/BGM/BGM_Opening.BGM_Opening")))
		{
			Music = NewObject<UAudioComponent>(this, TEXT("Music"));
			Music->SetupAttachment(Root);
			Music->bAutoActivate = false;
			Music->bIsUISound = true;
			Music->SetSound(Wave);
			Music->RegisterComponent();
			Music->OnAudioPlaybackPercentNative.AddUObject(this, &AChaosImpactOpening::OnMusicPercent);
			// (As the game's songs sit: half level, times the BGM volume setting. The effects only under the overall volume.)
			Music->SetVolumeMultiplier(0.5f * FMath::Clamp(ChaosImpactSettings::GetMusicVolume() / 100.0f, 0.0f, 1.0f));
		}
		if (USoundWave* Wave = LoadAsset<USoundWave>(TEXT("/Game/ChaosImpact/Audio/SFX/SFX_Opening_Mix.SFX_Opening_Mix")))
		{
			Effects = NewObject<UAudioComponent>(this, TEXT("Effects"));
			Effects->SetupAttachment(Root);
			Effects->bAutoActivate = false;
			Effects->bIsUISound = true;
			Effects->SetSound(Wave);
			Effects->RegisterComponent();
		}
	}
	BuildStory();
}

void AChaosImpactOpening::ShowHall(const bool bShow)
{
	if (!Hall || (bHallShown == bShow && bHallSet))
	{
		return;
	}
	bHallSet = true;
	bHallShown = bShow;
	Hall->SetActorHiddenInGame(!bShow);
	TArray<ULightComponent*> Lights;
	Hall->GetComponents<ULightComponent>(Lights);
	for (ULightComponent* Light : Lights)
	{
		Light->SetVisibility(bShow);
	}
	// The metal's reflections: the hall's, once it is there.
	if (bShow && Sky && bHallForTitle)
	{
		Sky->RecaptureSky();
	}
}

AChaosImpactOpening::FPiece* AChaosImpactOpening::Find(const TCHAR* Set, const TCHAR* Name)
{
	const bool bTop = FCString::Strcmp(Set, TEXT("top")) == 0;
	return Pieces.FindByPredicate([bTop, Name](const FPiece& P) { return P.bTop == bTop && P.Name == Name; });
}

void AChaosImpactOpening::BeginPlay()
{
	Super::BeginPlay();
	const TCHAR* Cmd = FCommandLine::Get();
	bCapture = FParse::Param(Cmd, TEXT("CIOpeningCapture"));
	const bool bPosterRun = FParse::Param(Cmd, TEXT("CIPoster"));
	FParse::Value(Cmd, TEXT("CIOpeningFrom="), CaptureFrom);
	FParse::Value(Cmd, TEXT("CIOpeningTo="), CaptureTo);
	FParse::Value(Cmd, TEXT("CIOpeningFps="), CaptureFps);
	CaptureFps = FMath::Clamp(CaptureFps, 12.0f, 120.0f);
	FString StillList;
	if (FParse::Value(Cmd, TEXT("CIOpeningStill="), StillList, false))
	{
		// One or more moments, comma separated: a picture of each.
		TArray<FString> Parts;
		StillList.ParseIntoArray(Parts, TEXT(","));
		for (const FString& Part : Parts)
		{
			Stills.Add(FCString::Atof(*Part));
		}
		Still = Stills.Num() > 0 ? Stills[0] : -1.0f;
	}
	FrameDir = FPaths::ProjectSavedDir() / TEXT("Opening/frames");
	if (bCapture || Still >= 0.0f)
	{
		IFileManager::Get().MakeDirectory(*FrameDir, true);
	}
	bPoster = bPosterRun;
	Build();
	if (bPosterRun)
	{
		BeginPoster();
	}
	if (bCapture && Camera)
	{
		// (Filmed at a film's rate: the blur is a film camera's half-turn shutter at that rate.)
		Camera->PostProcessSettings.bOverride_MotionBlurTargetFPS = true;
		Camera->PostProcessSettings.MotionBlurTargetFPS = FMath::RoundToInt(CaptureFps);
	}
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		PC->SetViewTarget(this);
	}
	Pose(bCapture ? CaptureFrom : (Still >= 0.0f ? Still : 0.0f));
	if (Sky)
	{
		Sky->RecaptureSky();
	}
	// (The music, the effects and the clock start once the loading screen has gone: Tick.)
	StartedAt = FPlatformTime::Seconds();
	bWaitingForScreen = !bCapture && Still < 0.0f && !bPoster;
}

void AChaosImpactOpening::Finish()
{
	// Over (or skipped): the sound away, and on to the new file's world map.
	if (bFinished)
	{
		return;
	}
	bFinished = true;
	for (UAudioComponent* Sound : {Music.Get(), Effects.Get()})
	{
		if (Sound)
		{
			Sound->FadeOut(0.25f, 0.0f);
		}
	}
	// Where the new file goes (the world map the menu sent with us), with the players' setup the menu sent; without it
	// (the movie opened on its own), solo mode's title.
	int32 Map = 0;
	int32 At = 1;
	FString Setup;
	if (const UWorld* World = GetWorld())
	{
		for (const FString& Op : World->URL.Op)
		{
			FString OptKey, OptValue;
			if (!Op.Split(TEXT("="), &OptKey, &OptValue))
			{
				OptKey = Op;
			}
			if (OptKey == TEXT("CIOpeningMap"))
			{
				Map = FCString::Atoi(*OptValue);
			}
			else if (OptKey == TEXT("CIOpeningAt"))
			{
				At = FCString::Atoi(*OptValue);
			}
			else if (OptKey != TEXT("Game"))
			{
				Setup += TEXT("?") + Op;
			}
		}
	}
	UChaosImpactLoadingSubsystem* Loading = UChaosImpactLoadingSubsystem::Get(this);
	if (ChaosImpactMovies::IsMovieWorld(GetWorld()))
	{
		// ムービーモード: back to the movie list (the game's own first world, opened on it).
		if (Loading)
		{
			Loading->BeginTravel(EChaosImpactLoadingKind::Title);
		}
		UGameplayStatics::OpenLevel(this, FName(*UGameMapsSettings::GetGameDefaultMap()), true, TEXT("CIMovieRoom=1"));
		return;
	}
	ChaosImpactMovies::NoteSeen(ChaosImpactMovies::EMovie::Opening);
	if (Map > 0)
	{
		if (Loading)
		{
			Loading->BeginTravel(EChaosImpactLoadingKind::SoloMap);
		}
		UGameplayStatics::OpenLevel(this, FName(*ChaosImpactSolo::GetMapPackage(Map)), true,
			FString::Printf(TEXT("CIWorldMap=1?CIMapAt=%d?CITargets=0?CICPUCount=0%s"), At, *Setup));
		return;
	}
	if (Loading)
	{
		Loading->BeginTravel(EChaosImpactLoadingKind::SoloTitle);
	}
	UGameplayStatics::OpenLevel(this, FName(TEXT("/Game/ChaosImpact/solo/Title/Lvl_SoloTitle")), true,
		TEXT("CISoloTitle=1?CITargets=0?CICPUCount=0") + Setup);
}

bool AChaosImpactOpening::WantsSkip() const
{
	const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (!PC || FPlatformTime::Seconds() - StartedAt < 0.6)
	{
		return false;
	}
	// Tests: -CIOpeningSkipAt=seconds presses skip by itself then.
	float SkipAt = -1.0f;
	if (FParse::Value(FCommandLine::Get(), TEXT("CIOpeningSkipAt="), SkipAt) && FPlatformTime::Seconds() - StartedAt >= SkipAt)
	{
		return true;
	}
	const FKey Keys[] = {EKeys::Enter, EKeys::SpaceBar, EKeys::Escape, EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right,
		EKeys::Gamepad_Special_Right, EKeys::LeftMouseButton, EKeys::TouchKeys[0]};
	for (const FKey& Press : Keys)
	{
		if (PC->WasInputKeyJustPressed(Press))
		{
			return true;
		}
	}
	return false;
}

void AChaosImpactOpening::OnMusicPercent(const UAudioComponent* Component, const USoundWave* Wave, const float Percent)
{
	if (Wave)
	{
		MusicTime = Percent * Wave->Duration;
		MusicStamp = FPlatformTime::Seconds();
		bMusicHeard = true;
	}
}

void AChaosImpactOpening::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bPoster)
	{
		TickPoster();
		return;
	}
	float T;
	if ((Still >= 0.0f || bCapture) && !bWarm)
	{
		// Before any picture is saved: every scene drawn once (so every material is in use) and the shaders' compiling waited
		// out (a picture taken meanwhile would show stand-in materials).
		// (Just after every cue: each shot and each step of the title.)
		static const float Samples[] = {Cue::LightsOn, Cue::Line2, Cue::Grin, Cue::Narr1, Cue::Narr2, Cue::Narr3, Cue::Globe, Cue::Army,
			Cue::Flag, Cue::Narr4, Cue::Narr5, Cue::HeroBack, Cue::HeroWalk, Cue::Turn, Cue::PresGlare, Cue::Fist, Cue::HeroEyes,
			Cue::Yurusenai, Cue::Throw, Cue::BallMacro, Cue::SeamPass, Cue::Tunnel, Cue::WordThe, Cue::WordWhiteBall, Cue::WordRevolution,
			Cue::House1, Cue::House2, Cue::House3, Cue::Shatter, Cue::Shard2, Cue::Shard3, Cue::Collapse, Cue::Silence, Cue::Ka, Cue::Su,
			Cue::Pa, Cue::To, Cue::Whole, Cue::Kaku, Cue::Mei, Cue::BallIn, Cue::Hikyu, Cue::No, Cue::Ruby, Cue::Kime, Cue::Twinkle2,
			Cue::ToTitle};
		Pose(Samples[WarmFrame % UE_ARRAY_COUNT(Samples)] + 0.12f);
		++WarmFrame;
#if WITH_EDITOR
		const int32 Pending = GShaderCompilingManager ? GShaderCompilingManager->GetNumRemainingJobs() : 0;
#else
		const int32 Pending = 0;
#endif
		QuietFrames = Pending > 0 ? 0 : QuietFrames + 1;
		if (WarmFrame > 2 * UE_ARRAY_COUNT(Samples) && QuietFrames > 60)
		{
			bWarm = true;
			UE_LOG(LogTemp, Log, TEXT("Opening: shaders ready after %d frames"), WarmFrame);
		}
		return;
	}
	if (Still >= 0.0f)
	{
		// Pictures: each moment held while the picture settles (anti-aliasing history, the captured sky), then saved.
		T = Stills[StillIndex];
		Pose(T);
		++Warmup;
		if (Warmup == 40)
		{
			FScreenshotRequest::RequestScreenshot(FrameDir / FString::Printf(TEXT("still_%05d.png"), FMath::RoundToInt(T * 1000.0f)), true, false);
		}
		if (Warmup > 44)
		{
			Warmup = 0;
			if (++StillIndex >= Stills.Num())
			{
				FPlatformMisc::RequestExit(false);
			}
		}
		return;
	}
	if (bCapture)
	{
		// The frames: 1/CaptureFps s each (the engine run at that fixed rate, so motion blur matches); a few frames held first
		// so the first saved one has settled.
		if (Warmup < 30)
		{
			++Warmup;
			Pose(CaptureFrom);
			return;
		}
		T = CaptureFrom + Frame / CaptureFps;
		Pose(T);
		FScreenshotRequest::RequestScreenshot(FrameDir / FString::Printf(TEXT("frame_%05d.png"), Frame), true, false);
		++Frame;
		if (T > CaptureTo)
		{
			FPlatformMisc::RequestExit(false);
		}
		return;
	}
	if (bWaitingForScreen)
	{
		// Its first moment held while the loading screen is still up; a breath after it has gone, from the very start.
		Pose(0.0f);
		const UChaosImpactLoadingSubsystem* Loading = UChaosImpactLoadingSubsystem::Get(this);
		const double Clock = FPlatformTime::Seconds();
		if (Loading && Loading->IsShowing())
		{
			ScreenClearAt = -1.0;
			return;
		}
		if (ScreenClearAt < 0.0)
		{
			ScreenClearAt = Clock;
		}
		if (Clock - ScreenClearAt < 0.35)
		{
			return;
		}
		bWaitingForScreen = false;
		StartedAt = Clock;
		if (Music)
		{
			Music->Play();
		}
		if (Effects)
		{
			Effects->Play();
		}
		UE_LOG(LogTemp, Log, TEXT("Opening: the loading screen gone, playing from the start"));
		return;
	}
	// Playing: the music's own position (its callbacks come a buffer at a time: run on from the last one).
	T = bMusicHeard ? MusicTime + float(FPlatformTime::Seconds() - MusicStamp) : float(FPlatformTime::Seconds() - StartedAt);
	Pose(FMath::Min(T, Length));
	if (!bFinished && T >= Length)
	{
		Finish();
	}
	else if (!bFinished && WantsSkip())
	{
		SkipByPlayer();
	}
}

void AChaosImpactOpening::SkipByPlayer()
{
	if (!bFinished)
	{
		ChaosImpactRecords::NoteMovieSkipped(this);
		Finish();
	}
}

void AChaosImpactOpening::SetCamera(const FVector& Target, const float Yaw, const float Pitch, const float Roll, const float Distance, const float Fov)
{
	const FRotator Around(Pitch, Yaw, 0.0f);
	const FVector At = Target + Around.RotateVector(FVector(-Distance, 0.0f, 0.0f));
	FRotator Look = (Target - At).Rotation();
	Look.Roll = Roll;
	Camera->SetWorldLocationAndRotation(GetActorTransform().TransformPosition(At), GetActorTransform().TransformRotation(Look.Quaternion()));
	Camera->SetFieldOfView(Fov);
	Camera->PostProcessSettings.DepthOfFieldFocalDistance = Distance;
}

void AChaosImpactOpening::Billboard(UStaticMeshComponent* Plane)
{
	// The plane's face (+Z) towards the camera.
	const FVector ToCam = Camera->GetComponentLocation() - Plane->GetComponentLocation();
	Plane->SetWorldRotation(FRotationMatrix::MakeFromZX(ToCam, Camera->GetForwardVector()).Rotator());
}

void AChaosImpactOpening::FlyIn(FPiece& Piece, const float T, const float Land, const float Dur, const FVector& Offset, const FRotator& Turn,
	const float FromScale)
{
	const bool bShown = T >= Land - Dur;
	Piece.Pivot->SetVisibility(bShown, true);
	if (!bShown)
	{
		return;
	}
	const float K = Ramp(T, Land - Dur, Land);
	const float Move = EaseOut(K);
	const float Spin = EaseOutBack(K);
	Piece.Pivot->SetRelativeLocation(Piece.Home + Offset * (1.0f - Move));
	Piece.Pivot->SetRelativeRotation(FRotator(Turn.Pitch * (1.0f - Spin), Turn.Yaw * (1.0f - Spin), Turn.Roll * (1.0f - Spin)));
	Piece.Pivot->SetRelativeScale3D(FVector(FMath::Lerp(FromScale, 1.0f, Move)));
	const float Hot = Pulse(T, Land, 0.3f);
	if (Piece.Face)
	{
		Piece.Face->SetScalarParameterValue(TEXT("Flash"), Hot * 0.9f);
	}
	if (Piece.Bevel)
	{
		Piece.Bevel->SetScalarParameterValue(TEXT("Flash"), Hot * 1.5f);
	}
}

void AChaosImpactOpening::Pose(const float T)
{
	PoseLogo(T);
	if (T < Cue::BallMacro)
	{
		PoseStory(T);
	}
	else if (T < Cue::Ka - Lead)
	{
		PoseDash(T);
	}
	else
	{
		// The title: the story's people and things away, the light as the title has it, the hall behind it.
		const auto Hide = [](USceneComponent* C)
		{
			if (C)
			{
				C->SetVisibility(false, true);
			}
		};
		Hide(Pres.Get());
		Hide(Hero.Get());
		Hide(Globe);
		Hide(Flag);
		Hide(FlagPole);
		Hide(Word);
		for (UStaticMeshComponent* C : Bars)
		{
			C->SetVisibility(false);
		}
		for (UStaticMeshComponent* C : Glass)
		{
			C->SetVisibility(false);
		}
		Key->SetIntensity(4.0f);
		Key->SetLightColor(FLinearColor(1.0f, 0.93f, 0.85f));
		Key->SetRelativeRotation(FRotator(-38.0f, 35.0f, 0.0f));
		Sky->SetIntensity(1.0f);
		if (Hall)
		{
			Hall->SetMasterLight(1.0f);
			Hall->SetAlarm(0.0f);
			Hall->SetRoseGlow(1.0f);
			Hall->SetDoors(0.0f);
		}
	}
	StoryTime = T;
}

void AChaosImpactOpening::PoseLogo(const float T)
{
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	float Flash = 0.0f;
	float Glitch = 0.0f;
	float Split = 0.0f;
	float Fade = T < Cue::Ka - Lead ? 1.0f : 0.0f;
	float Shake = 0.0f;

	// ---- カオスインパクト: each letter flies in on its own shot (a new angle every letter, the camera right on it, its gold
	// side and bevel showing) and slams on its beat, カ to ト; on the big hit the camera swings round to the whole logo.
	for (int32 K = 0; K < TopOrder.Num(); ++K)
	{
		if (TopOrder[K] == INDEX_NONE)
		{
			continue;
		}
		FlyIn(Pieces[TopOrder[K]], T, LetterLand[K], 0.13f, LetterFrom[K], LetterTurn[K], 1.3f);
		// (2026-11-30, the user: more force in the title.)
		Flash = FMath::Max(Flash, Pulse(T, LetterLand[K], 0.1f) * 0.75f);
		Shake = FMath::Max(Shake, Pulse(T, LetterLand[K], 0.25f) * 1.6f);
		Split = FMath::Max(Split, Pulse(T, LetterLand[K], 0.18f) * 1.2f);
	}
	if (T < Cue::Whole)
	{
		int32 Shot = 0;
		for (int32 K = 0; K < 8; ++K)
		{
			if (T >= LetterLand[K] - Lead)
			{
				Shot = K;
			}
		}
		const float Since = T - (LetterLand[Shot] - Lead);
		const FShot& S = LetterShots[Shot];
		const FVector Target = TopOrder[Shot] != INDEX_NONE ? Pieces[TopOrder[Shot]].Home : TopCenter;
		SetCamera(Target, S.Yaw + Since * 9.0f * FMath::Sign(S.Yaw), S.Pitch, S.Roll, S.Distance - Since * 30.0f, S.Fov);
	}
	else
	{
		// From a steep three-quarter right by the letters, swung round to the front, then easing back to leave room for the
		// subtitle under it; a slow push at the end.
		const float Swing = EaseOut(Ramp(T, Cue::Whole, Cue::Whole + 0.55f));
		const float Settle = EaseInOut(Ramp(T, Cue::Whole + 0.45f, Cue::Kaku + 0.2f));
		const FVector Target = FMath::Lerp(TopCenter, FMath::Lerp(TopCenter, SubCenter, 0.45f), Settle);
		const float Push = Ramp(T, Cue::Kime, Length) * 40.0f - Pulse(T, Cue::Kime, 0.25f) * 25.0f;
		// (It ends low and a little to the right, looking up at the title and across the hall: not straight on.)
		SetCamera(Target, FMath::Lerp(62.0f, -14.0f, Swing), FMath::Lerp(-12.0f, 11.0f, Swing), FMath::Lerp(-10.0f, 0.0f, Swing),
			FMath::Lerp(260.0f, FMath::Lerp(430.0f, 500.0f, Settle), Swing) - Push, 40.0f);
		Flash = FMath::Max(Flash, Pulse(T, Cue::Whole, 0.28f) * 1.0f);
		Split = FMath::Max(Split, Pulse(T, Cue::Whole, 0.4f) * 2.0f);
		Shake = FMath::Max(Shake, Pulse(T, Cue::Whole, 0.4f) * 2.2f);
	}
	// The landing's burst: shards of red, orange and white light flung out from behind the logo.
	for (int32 I = 0; I < Shards.Num(); ++I)
	{
		const float Delay = (I % 4) * 0.035f;
		const float Age = T - Cue::Whole - Delay;
		const float Life = 0.75f;
		const bool bOn = Age >= 0.0f && Age < Life;
		Shards[I]->SetVisibility(bOn);
		if (!bOn)
		{
			continue;
		}
		const float Ang = I * 2.39996f;
		const FVector Dir(0.0f, FMath::Cos(Ang), FMath::Sin(Ang) * 0.75f);
		const float Dist = 40.0f + (220.0f + (I % 5) * 50.0f) * EaseOut(Age / Life);
		Shards[I]->SetRelativeLocation(TopCenter + FVector(15.0f + (I % 3) * 20.0f, 0.0f, 0.0f) + Dir * Dist);
		Shards[I]->SetRelativeRotation(FRotationMatrix::MakeFromXZ(Dir, FVector(-1.0f, 0.0f, 0.0f)).Rotator());
		Shards[I]->SetRelativeScale3D(FVector(1.2f + (I % 4) * 0.5f, 0.35f, 1.0f));
		if (ShardMIDs[I])
		{
			ShardMIDs[I]->SetScalarParameterValue(TEXT("Intensity"), 10.0f * (1.0f - Age / Life));
		}
	}
	if (Ring)
	{
		const float R = Ramp(T, Cue::Whole, Cue::Whole + 0.5f);
		Ring->SetVisibility(T >= Cue::Whole && R < 1.0f);
		Ring->SetRelativeLocation(TopCenter + FVector(-20.0f, 0.0f, 0.0f));
		Ring->SetRelativeScale3D(FVector(8.0f));
		Billboard(Ring);
		if (RingMID)
		{
			RingMID->SetScalarParameterValue(TEXT("Ring"), FMath::Lerp(0.05f, 0.48f, EaseOut(R)));
			RingMID->SetScalarParameterValue(TEXT("Intensity"), 6.0f * (1.0f - R));
		}
	}

	if (Ring && T >= Cue::Ka && T < Cue::Ka + 0.35f)
	{
		// The silence's point of light bursting as カ lands: a ring thrown out from the middle of the picture.
		const float R = Ramp(T, Cue::Ka, Cue::Ka + 0.35f);
		Ring->SetVisibility(true);
		Ring->SetRelativeLocation(GetActorTransform().InverseTransformPosition(Camera->GetComponentLocation() + Camera->GetForwardVector() * 160.0f));
		Ring->SetRelativeScale3D(FVector(5.0f));
		Billboard(Ring);
		if (RingMID)
		{
			RingMID->SetScalarParameterValue(TEXT("Ring"), FMath::Lerp(0.03f, 0.5f, EaseOut(R)));
			RingMID->SetScalarParameterValue(TEXT("Intensity"), 9.0f * (1.0f - R));
		}
	}
	// ---- The subtitle (緋色の弾丸's): each piece comes out of red light streaking in sideways, its slices sliding together.
	int32 NextStreak = 0;
	const auto Emerge = [&](FPiece* P, const float Land, const float Dur, const int32 StreakCount)
	{
		if (!P)
		{
			return;
		}
		const bool bShown = T >= Land - Dur;
		P->Pivot->SetVisibility(bShown, true);
		P->Pivot->SetRelativeLocation(P->Home);
		P->Pivot->SetRelativeRotation(FRotator::ZeroRotator);
		const float K = Ramp(T, Land - Dur, Land);
		P->Pivot->SetRelativeScale3D(FVector(FMath::Lerp(1.12f, 1.0f, EaseOut(K))));
		const float Slice = 1.0f - EaseOut(K);
		const float Glow = 2.6f * (1.0f - Ramp(T, Land - Dur, Land + 0.25f));
		for (UMaterialInstanceDynamic* MID : {P->Face, P->Bevel})
		{
			if (MID)
			{
				MID->SetScalarParameterValue(TEXT("Slice"), Slice);
				MID->SetScalarParameterValue(TEXT("SliceSeed"), FMath::FloorToFloat(T * 30.0f));
				MID->SetScalarParameterValue(TEXT("Emissive"), Glow);
				MID->SetScalarParameterValue(TEXT("Flash"), Pulse(T, Land, 0.2f) * 0.8f);
			}
		}
		// The streaks: thin red lights flying in from the sides across the piece, a white core with them.
		for (int32 S = 0; S < StreakCount && NextStreak < Streaks.Num(); ++S, ++NextStreak)
		{
			UStaticMeshComponent* Line = Streaks[NextStreak];
			const float A = Ramp(T, Land - Dur - 0.05f, Land + 0.15f);
			const bool bOn = A > 0.0f && A < 1.0f;
			Line->SetVisibility(bOn);
			if (!bOn)
			{
				continue;
			}
			const float Side = S % 2 == 0 ? -1.0f : 1.0f;
			const float Height = (S - (StreakCount - 1) * 0.5f) * 7.0f;
			Line->SetRelativeLocation(P->Home + FVector(-25.0f, Side * 260.0f * (1.0f - EaseOut(A)), Height));
			Line->SetRelativeRotation(FRotationMatrix::MakeFromXZ(FVector(0.0f, 1.0f, 0.0f), FVector(-1.0f, 0.0f, 0.0f)).Rotator());
			Line->SetRelativeScale3D(FVector(6.0f + S, 0.25f, 1.0f));
			if (StreakMIDs[NextStreak])
			{
				StreakMIDs[NextStreak]->SetVectorParameterValue(TEXT("Col"), S == 0 ? FLinearColor(1.0f, 0.85f, 0.85f) : FLinearColor(1.0f, 0.12f, 0.18f));
				StreakMIDs[NextStreak]->SetScalarParameterValue(TEXT("Intensity"), 12.0f * FMath::Sin(A * PI));
			}
		}
		Flash = FMath::Max(Flash, Pulse(T, Land, 0.08f) * 0.3f);
		Shake = FMath::Max(Shake, Pulse(T, Land, 0.15f) * 0.6f);
	};
	Emerge(Find(TEXT("sub"), TEXT("kaku")), Cue::Kaku, 0.22f, 3);
	Emerge(Find(TEXT("sub"), TEXT("mei")), Cue::Mei, 0.22f, 3);
	Emerge(Find(TEXT("sub"), TEXT("english")), Cue::Mei + 0.33f, 0.25f, 2);

	// ---- The ball: in from the right with a trail that stays as 避's sweep; 避球 comes out of it; it hops into の.
	FPiece* Sweep = Find(TEXT("sub"), TEXT("sweep"));
	FPiece* BallPiece = Find(TEXT("sub"), TEXT("ball"));
	FPiece* RingPiece = Find(TEXT("sub"), TEXT("ring"));
	const FVector SweepHome = Sweep ? Sweep->Home : SubCenter;
	const FVector Tip = SweepHome + FVector(-8.0f, 62.0f, 14.0f);
	const FVector Foot = SweepHome + FVector(-8.0f, -62.0f, -4.0f);
	const FVector NoAt = BallPiece ? BallPiece->Home + FVector(-14.0f, 0.0f, 0.0f) : SubCenter;
	Ball->SetVisibility(T >= Cue::BallIn && T < Cue::No);
	Ball->SetRelativeScale3D(FVector(0.13f));
	if (BallMID)
	{
		BallMID->SetScalarParameterValue(TEXT("Glow"), 0.9f);
	}
	// (2026-11-30, the user: like the game's title screen, the ball comes from the front.) It starts right before the lens,
	// big, and sweeps in, hooking onto 避's sweep: a curve from beside the camera to the tip.
	const FVector Lens = GetActorTransform().InverseTransformPosition(Camera->GetComponentLocation());
	const FVector LensFwd = GetActorTransform().InverseTransformVector(Camera->GetForwardVector()).GetSafeNormal();
	const FVector LensRight = GetActorTransform().InverseTransformVector(Camera->GetRightVector()).GetSafeNormal();
	const FVector LensUp = GetActorTransform().InverseTransformVector(Camera->GetUpVector()).GetSafeNormal();
	// (From right before the lens, a little low and left of the middle, so it is seen big; it curves away into the picture
	// to 避's sweep at its right end and runs back along it.)
	const FVector EntryFrom = Lens + LensFwd * 45.0f - LensRight * 8.0f - LensUp * 12.0f;
	const FVector EntryBend = FMath::Lerp(Lens, Tip, 0.45f) - LensRight * 25.0f + LensUp * 35.0f;
	const auto Entry = [&](const float U)
	{
		const float V = Clamp01(U);
		return EntryFrom * FMath::Square(1.0f - V) + EntryBend * (2.0f * V * (1.0f - V)) + Tip * FMath::Square(V);
	};
	if (T >= Cue::BallIn && T < Cue::Hikyu)
	{
		const float In = Ramp(T, Cue::BallIn, Cue::BallIn + 0.35f);
		const FVector P = In < 1.0f ? Entry(EaseOut(In)) : FMath::Lerp(Tip, Foot, EaseInOut(Ramp(T, Cue::BallIn + 0.35f, Cue::Hikyu)));
		Ball->SetRelativeLocation(P);
		Ball->SetRelativeRotation(FRotator(0.0f, 0.0f, T * 900.0f));
	}
	else if (T >= Cue::Hikyu && T < Cue::No)
	{
		// (2026-11-30, the user: the ball into の floated.) It waits at 避's foot, sinking a little as if gathering itself, then
		// shoots into の in a fast, flat arc, still speeding up as it lands.
		constexpr float ShootTime = 0.2f;
		const float Shoot = Ramp(T, Cue::No - ShootTime, Cue::No);
		const float Gather = EaseOut(Ramp(T, Cue::Hikyu, Cue::No - ShootTime));
		const FVector Wait = Foot + FVector(0.0f, 0.0f, -6.0f * Gather);
		const float S = Shoot * Shoot * Shoot;
		const FVector P = FMath::Lerp(Wait, NoAt, S) + FVector(-10.0f * FMath::Sin(S * PI), 0.0f, 18.0f * FMath::Sin(S * PI));
		Ball->SetRelativeLocation(P);
		Ball->SetRelativeRotation(FRotator(T * (Shoot > 0.0f ? 2200.0f : 500.0f), 0.0f, 0.0f));
		Ball->SetRelativeScale3D(FVector(0.13f) * FVector(1.0f + 0.12f * Gather * (1.0f - Shoot), 1.0f + 0.12f * Gather * (1.0f - Shoot), 1.0f - 0.12f * Gather * (1.0f - Shoot)));
	}
	if (Trail)
	{
		const bool bShot = T >= Cue::No - 0.2f && T < Cue::No;
		const bool bRun = (T >= Cue::BallIn && T < Cue::Hikyu) || bShot;
		Trail->SetVisibility(bRun);
		if (bRun)
		{
			const FVector Head = Ball->GetRelativeLocation();
			const FVector From = bShot ? Foot : (T < Cue::BallIn + 0.35f ? Entry(EaseOut(Ramp(T, Cue::BallIn, Cue::BallIn + 0.35f)) - 0.3f) : Tip);
			const float Len = FMath::Max(FVector::Dist(Head, From), 1.0f);
			Trail->SetRelativeLocation((Head + From) * 0.5f + FVector(-6.0f, 0.0f, 0.0f));
			Trail->SetRelativeRotation(FRotationMatrix::MakeFromXZ(From - Head, FVector(-1.0f, 0.0f, 0.0f)).Rotator());
			Trail->SetRelativeScale3D(FVector(Len / 100.0f * 1.15f, 0.22f, 1.0f));
			if (TrailMID)
			{
				TrailMID->SetScalarParameterValue(TEXT("Intensity"), 10.0f);
			}
		}
	}
	if (Sweep)
	{
		const float BallY = Ball->GetRelativeLocation().Y;
		const float U = (BallY - SubCenter.Y) / ChaosImpactOpeningLogo::SubWidth + 0.5f;
		const float Reveal = T < Cue::BallIn + 0.35f ? 2.0f : (T < Cue::Hikyu ? U : -1.0f);
		Sweep->Pivot->SetVisibility(T >= Cue::BallIn + 0.35f, true);
		Sweep->Pivot->SetRelativeLocation(Sweep->Home);
		for (UMaterialInstanceDynamic* MID : Sweep->All)
		{
			if (MID)
			{
				MID->SetScalarParameterValue(TEXT("RevealMin"), Reveal);
				MID->SetScalarParameterValue(TEXT("Emissive"), T < Cue::Hikyu ? 7.0f : 7.0f * Pulse(T, Cue::Hikyu, 0.5f));
			}
		}
	}
	Emerge(Find(TEXT("sub"), TEXT("hi")), Cue::Hikyu, 0.12f, 3);
	Emerge(Find(TEXT("sub"), TEXT("kyu")), Cue::Hikyu, 0.12f, 1);
	Flash = FMath::Max(Flash, Pulse(T, Cue::Hikyu, 0.2f) * 0.7f);
	Split = FMath::Max(Split, Pulse(T, Cue::Hikyu, 0.3f) * 1.2f);
	for (FPiece* P : {BallPiece, RingPiece})
	{
		if (P)
		{
			FlyIn(*P, T, Cue::No, 0.05f, FVector(-40.0f, 0.0f, 0.0f), FRotator::ZeroRotator, 1.25f);
		}
	}
	Flash = FMath::Max(Flash, Pulse(T, Cue::No, 0.12f) * 0.85f);
	Shake = FMath::Max(Shake, Pulse(T, Cue::No, 0.25f) * 1.8f);
	Split = FMath::Max(Split, Pulse(T, Cue::No, 0.2f) * 1.4f);
	for (int32 K = 0; K < 13; ++K)
	{
		if (FPiece* Star = Find(TEXT("sub"), *FString::Printf(TEXT("star%02d"), K)))
		{
			FlyIn(*Star, T, Cue::Stars + K * 0.04f, 0.05f, FVector(-30.0f, 0.0f, 0.0f), FRotator(0.0f, 0.0f, 90.0f), 0.0f);
		}
	}
	Emerge(Find(TEXT("sub"), TEXT("reading")), Cue::Ruby, 0.12f, 2);

	// ---- The hero object behind (緋色's bullet): the big white ball comes down behind the subtitle's left as it forms.
	const float Drop = EaseOut(Ramp(T, Cue::Kaku - 0.1f, Cue::Mei + 0.25f));
	// (Not shown: ホワイトボールハウス is the title's background.)
	BigBall->SetVisibility(false);
	BigBall->SetRelativeLocation(FMath::Lerp(FVector(140.0f, -235.0f, 300.0f), FVector(140.0f, -240.0f, -40.0f), Drop));
	BigBall->SetRelativeScale3D(FVector(0.95f));
	BigBall->SetRelativeRotation(FRotator(20.0f + (1.0f - Drop) * 200.0f, T * 6.0f, -15.0f));

	// ---- The light over the logo (all of it on ルビ's next beat), the 決め, then 緋色's last lights: a sheen along the
	// subtitle, a red-orange flare blooming on the logo, a blue-white star at the sweep's tip twinkling to the end.
	const float GlintRun = Ramp(T, Cue::Glint, Cue::Glint + 0.32f);
	const float TopGlint = T >= Cue::Glint && GlintRun < 1.0f ? FMath::Lerp(-3.2f, 3.2f, GlintRun) : -20.0f;
	const float Sheen = Ramp(T, Cue::Twinkle1, Cue::Twinkle1 + 0.75f);
	const float SubGlint = Sheen > 0.0f && Sheen < 1.0f ? FMath::Lerp(-3.4f, 2.8f, EaseInOut(Sheen)) : TopGlint;
	for (FPiece& P : Pieces)
	{
		for (UMaterialInstanceDynamic* MID : {P.Face, P.Bevel})
		{
			if (MID)
			{
				MID->SetScalarParameterValue(TEXT("GlintPos"), P.bTop ? TopGlint : SubGlint);
				MID->SetVectorParameterValue(TEXT("GlintColor"), P.bTop || Sheen <= 0.0f ? FLinearColor(1.0f, 0.92f, 0.75f) : FLinearColor(1.0f, 0.8f, 0.92f));
			}
		}
	}
	Flash = FMath::Max(Flash, Pulse(T, Cue::Kime, 0.4f));
	Shake = FMath::Max(Shake, Pulse(T, Cue::Kime, 0.3f) * 1.4f);
	Split = FMath::Max(Split, Pulse(T, Cue::Kime, 0.3f) * 1.4f);
	if (RedFlare && RedFlareMID && RedStreak && RedStreakMID)
	{
		const FPiece* Pa = Find(TEXT("top"), TEXT("pa"));
		const FVector At = (Pa ? Pa->Home : TopCenter) + FVector(-18.0f, 15.0f, 16.0f);
		const float A = T - Cue::Twinkle2;
		const float V = A < 0.0f ? 0.0f : FMath::Sin(Clamp01(A / 0.7f) * PI);
		for (UStaticMeshComponent* C : {RedFlare, RedStreak})
		{
			C->SetVisibility(V > 0.001f);
			C->SetRelativeLocation(At);
		}
		RedFlare->SetRelativeScale3D(FVector(0.9f + V * 0.6f));
		Billboard(RedFlare);
		RedStreak->SetRelativeScale3D(FVector(1.0f, 1.0f, 1.0f));
		RedStreak->SetRelativeRotation(FRotationMatrix::MakeFromXZ(FVector(0.0f, 1.0f, 0.0f), FVector(-1.0f, 0.0f, 0.0f)).Rotator());
		RedStreak->SetRelativeScale3D(FVector(9.0f * (0.6f + V * 0.4f), 0.5f, 1.0f));
		RedFlareMID->SetScalarParameterValue(TEXT("Intensity"), 9.0f * V);
		RedStreakMID->SetScalarParameterValue(TEXT("Intensity"), 7.0f * V);
	}
	// (The only ピカーン is the red flare on ク: the slams' twinkles and the blue star are off.)
	for (UStaticMeshComponent* C : {BlueStar, BlueStreak})
	{
		if (C)
		{
			C->SetVisibility(false);
		}
	}
	for (UStaticMeshComponent* C : Twinkles)
	{
		C->SetVisibility(false);
	}

	// ---- Smoke rolling in from the upper right as the subtitle forms (緋色's grey smoke), drifting left.
	const float SmokeIn = EaseOut(Ramp(T, Cue::Kaku, Cue::Hikyu));
	for (int32 I = 0; I < Smoke.Num(); ++I)
	{
		UStaticMeshComponent* Card = Smoke[I];
		Card->SetVisibility(SmokeIn > 0.0f);
		const float Drift = (T - Cue::Kaku) * (10.0f + I * 2.5f);
		const bool bLow = I % 2 == 0;
		Card->SetRelativeLocation(FVector(60.0f + I * 45.0f, -520.0f + I * 170.0f - Drift, (bLow ? -175.0f : -135.0f) + (I % 3) * 12.0f));
		Card->SetRelativeScale3D(FVector(5.5f + (I % 3) * 1.2f, 5.5f + (I % 3) * 1.2f, 1.0f));
		Billboard(Card);
		if (SmokeMIDs[I])
		{
			SmokeMIDs[I]->SetScalarParameterValue(TEXT("Time"), T);
			SmokeMIDs[I]->SetScalarParameterValue(TEXT("Density"), 0.7f * SmokeIn);
			SmokeMIDs[I]->SetVectorParameterValue(TEXT("Col"), FLinearColor(0.32f, 0.36f, 0.5f));
		}
	}

	// ---- The far wall: magenta while it tumbles, the burst's red-orange, then the smoke's grey as the subtitle forms.
	if (BackdropMID)
	{
		// (The letters' magenta stays until the subtitle's smoke comes: no red-orange burst.)
		const float Burst = 0.0f;
		const float Grey = EaseInOut(Ramp(T, Cue::Kaku - 0.2f, Cue::Mei + 0.3f));
		const auto Mix = [&](const FLinearColor& Magenta, const FLinearColor& Red, const FLinearColor& Smoky)
		{
			return FMath::Lerp(FMath::Lerp(Magenta, Red, Burst), Smoky, Grey);
		};
		BackdropMID->SetVectorParameterValue(TEXT("ColA"), Mix(FLinearColor(0.95f, 0.08f, 0.4f), FLinearColor(1.0f, 0.28f, 0.1f), FLinearColor(0.16f, 0.2f, 0.42f)));
		BackdropMID->SetVectorParameterValue(TEXT("ColB"), Mix(FLinearColor(0.16f, 0.0f, 0.07f), FLinearColor(0.32f, 0.02f, 0.03f), FLinearColor(0.006f, 0.008f, 0.025f)));
		BackdropMID->SetVectorParameterValue(TEXT("ColC"), Mix(FLinearColor(1.0f, 0.45f, 0.65f), FLinearColor(1.0f, 0.8f, 0.5f), FLinearColor(0.25f, 0.3f, 0.55f)));
		BackdropMID->SetScalarParameterValue(TEXT("Rays"), FMath::Lerp(FMath::Lerp(0.9f, 1.4f, Burst), 0.08f, Grey));
		BackdropMID->SetScalarParameterValue(TEXT("Spin"), T * 0.6f);
		BackdropMID->SetScalarParameterValue(TEXT("Glow"), FMath::Lerp(0.6f, 0.3f, Grey) + Flash);
		BackdropMID->SetScalarParameterValue(TEXT("CenterY"), FMath::Lerp(0.5f, 0.6f, Grey));
		BackdropMID->SetScalarParameterValue(TEXT("Aspect"), 124.0f / 70.0f);
	}
	// ---- The hall behind the title from 革's arrival (out of focus: the title sharp before it).
	const bool bHouse = T >= Cue::Kaku - 0.05f;
	if (T >= Cue::Ka - Lead)
	{
		PlaceHall(true);
		ShowHall(bHouse);
	}
	// The one big glitch: the picture breaks up as the hall comes in (and only then).
	{
		const float Away = FMath::Abs(T - (Cue::Kaku - 0.05f));
		const float Break = Clamp01(1.0f - Away / 0.2f);
		Glitch = FMath::Max(Glitch, Break);
		Split = FMath::Max(Split, Break * 2.5f);
		Shake = FMath::Max(Shake, Break * 1.2f);
	}
	PP.DepthOfFieldFstop = bHouse ? 2.0f : 2.8f;
	// (A wider sensor for the same view: a longer lens, the hall softly out of focus behind the sharp title.)
	PP.DepthOfFieldSensorWidth = bHouse ? 48.0f : 24.89f;
	PP.ColorSaturation = FVector4(1.0f, 1.0f, 1.0f, T >= Cue::Kaku ? 1.0f : 1.15f);
	PP.ColorGain = FVector4(1.0f, 1.0f, 1.0f, 1.0f);
	PP.SceneFringeIntensity = Split;

	if (Shake > 0.001f)
	{
		const float N1 = FMath::PerlinNoise1D(T * 31.0f) * Shake;
		const float N2 = FMath::PerlinNoise1D(T * 29.0f + 7.3f) * Shake;
		Camera->AddLocalOffset(FVector(0.0f, N1 * 4.0f, N2 * 4.0f));
		Camera->AddLocalRotation(FRotator(N2 * 1.2f, N1 * 1.2f, N1 * 2.0f));
	}
	Fade = FMath::Max(Fade, Ramp(T, Cue::ToTitle, Cue::End));
	if (PostMID)
	{
		PostMID->SetScalarParameterValue(TEXT("Flash"), Clamp01(Flash));
		PostMID->SetScalarParameterValue(TEXT("Amount"), Clamp01(Glitch));
		PostMID->SetScalarParameterValue(TEXT("Seed"), FMath::FloorToFloat(T * 24.0f));
		PostMID->SetScalarParameterValue(TEXT("Split"), Split);
		PostMID->SetScalarParameterValue(TEXT("Fade"), Fade);
		PostMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.0f, 0.15f, 0.25f));
	}
}

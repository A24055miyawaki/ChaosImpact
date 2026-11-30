// The promotional poster's layers (not part of the game): run the opening's level with -CIPoster and every layer is filmed
// at print size into Saved/Poster — the hall behind, the title logo, and each character on a flat black and a flat white
// ground (the two give each picture its own see-through edges; Scripts/Poster/make_poster.py lays them out).
//   UnrealEditor.exe ChaosImpact.uproject /Game/ChaosImpact/Opening/L_Opening -game -windowed -ResX=1280 -ResY=720 -CIPoster
//     [-CIPosterOnly=name,name] -nosound -unattended

#include "ChaosImpactOpening.h"

#include "Camera/CameraComponent.h"
#include "ChaosImpactCharacterPreview.h"
#include "ChaosImpactOpeningCues.h"
#include "ChaosImpactPuppetComponent.h"
#include "ChaosImpactWhiteHall.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ContentStreaming.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HighResScreenshot.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimInstance.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
namespace Cue = ChaosImpactOpeningCues;
using Hall30 = AChaosImpactWhiteHall;

/** The President's and the hero's models' own turn (as in ChaosImpactOpeningStory.cpp). */
constexpr float ModelYaw = -90.0f;
constexpr float HeroYaw = -90.0f;

/** Where the characters are filmed: far from the hall and everything else. */
const FVector PosterAt(0.0f, -30000.0f, 20000.0f);

enum class EPosterKind : uint8 { Hall, Logo, President, Hero, Figure, Skeletal };

struct FPosterShot
{
	const TCHAR* Name;
	EPosterKind Kind;
	int32 Character;
	int32 Width;
	int32 Height;
	/** The subject turned from facing the camera (degrees, + = its left side to us). */
	float Yaw;
	/** The camera's height: below (-) looking up, above (+) looking down. */
	float Pitch;
	/** The part of the subject's height framed, from its top (0) down (1). */
	float From;
	float To;
	FLinearColor RimA;
	FLinearColor RimB;
	/** Its pose: a clip held at a share of its length (none: as it stands). */
	const TCHAR* Anim = nullptr;
	float Hold = 0.5f;
	/** A white ball in its right hand. */
	bool bBall = false;
	/** (Skeletal: the model.) */
	const TCHAR* Mesh = nullptr;
};

const FLinearColor Red(1.0f, 0.18f, 0.12f);
const FLinearColor Gold(1.0f, 0.72f, 0.3f);
const FLinearColor Cyan(0.45f, 0.75f, 1.0f);
const FLinearColor Pink(1.0f, 0.45f, 0.75f);

#define CI_MM(Path) TEXT("/Game/Characters/Mannequins/Anims/Unarmed/" Path)
#define CI_HIT(Path) TEXT("/Game/Characters/Mannequins/Anims/Rifle/HitReact/" Path)
const FPosterShot PosterShots[] = {
	{TEXT("hall"), EPosterKind::Hall, -1, 3000, 4243, 0.0f, 0.0f, 0.0f, 1.0f, Gold, Gold},
	{TEXT("logo"), EPosterKind::Logo, -1, 3000, 1500, 0.0f, 0.0f, 0.0f, 1.0f, Pink, Cyan},
	{TEXT("president"), EPosterKind::President, -1, 2800, 2800, 24.0f, -12.0f, 0.0f, 0.7f, Red, Gold,
		TEXT("/Game/ChaosImpact/President/Boss/A_RastBoss_Throw_RightUpper.A_RastBoss_Throw_RightUpper"), 0.32f},
	{TEXT("fullpower"), EPosterKind::Skeletal, -1, 2600, 2600, -26.0f, -10.0f, 0.0f, 1.0f, Red, Cyan,
		TEXT("/Game/ChaosImpact/Prototypes/SimaeBossMotions/A_Simae_PowerUp.A_Simae_PowerUp"), 0.62f, false,
		TEXT("/Game/ChaosImpact/Prototypes/SimaeBossMotions/SK_Boss_FullPower.SK_Boss_FullPower")},
	{TEXT("hero"), EPosterKind::Hero, -1, 2600, 3000, -22.0f, -6.0f, 0.0f, 0.66f, Gold, Cyan, nullptr, 0.5f, true},
	{TEXT("robo"), EPosterKind::Figure, 7, 1800, 2200, 24.0f, -8.0f, 0.0f, 1.0f, Red, Red, CI_MM("Attack/MM_Attack_01.MM_Attack_01"), 0.35f},
	{TEXT("nicola"), EPosterKind::Figure, 9, 1800, 2200, -20.0f, -6.0f, 0.0f, 1.0f, Red, Gold},
	{TEXT("thinking"), EPosterKind::Figure, 8, 1800, 1800, 18.0f, -4.0f, 0.0f, 1.0f, Cyan, Gold},
	{TEXT("cell"), EPosterKind::Figure, 11, 1800, 2200, -22.0f, -6.0f, 0.0f, 1.0f, Cyan, Pink, CI_MM("Attack/MM_ChargedAttack.MM_ChargedAttack"), 0.42f, true},
	{TEXT("cat"), EPosterKind::Figure, 12, 1800, 2200, 20.0f, -6.0f, 0.0f, 1.0f, Pink, Cyan, CI_MM("Jump/MM_WallJump.MM_WallJump"), 0.4f},
	{TEXT("smiley"), EPosterKind::Figure, 0, 1800, 2200, 22.0f, -6.0f, 0.0f, 1.0f, Gold, Cyan, CI_MM("Attack/MM_ChargedAttack.MM_ChargedAttack"), 0.42f, true},
	{TEXT("simae"), EPosterKind::Figure, 1, 1800, 1800, -18.0f, -6.0f, 0.0f, 1.0f, Cyan, Gold, CI_HIT("MM_HitReact_Front_Hvy_01.MM_HitReact_Front_Hvy_01"), 0.3f},
	{TEXT("fairy"), EPosterKind::Figure, 2, 1800, 2200, 20.0f, -6.0f, 0.0f, 1.0f, Pink, Gold, CI_MM("Jump/MM_Jump.MM_Jump"), 0.45f},
	{TEXT("wood"), EPosterKind::Figure, 3, 1800, 2200, -22.0f, -6.0f, 0.0f, 1.0f, Gold, Cyan, CI_MM("Attack/MM_Attack_02.MM_Attack_02"), 0.4f},
	{TEXT("ant"), EPosterKind::Figure, 4, 1800, 2200, 24.0f, -6.0f, 0.0f, 1.0f, Gold, Cyan, CI_HIT("MM_HitReact_Front_Lgt_02.MM_HitReact_Front_Lgt_02"), 0.35f},
	{TEXT("tuna"), EPosterKind::Figure, 5, 1800, 1800, -30.0f, -4.0f, 0.0f, 1.0f, Cyan, Gold, TEXT("/Game/ChaosImpact/Fish/A_Fish_Appeal.A_Fish_Appeal"), 0.5f},
	{TEXT("cap"), EPosterKind::Figure, 10, 1800, 2200, 20.0f, -6.0f, 0.0f, 1.0f, Red, Cyan, CI_MM("Jump/MM_Dash.MM_Dash"), 0.4f},
	{TEXT("bird"), EPosterKind::Figure, 13, 1800, 2200, -20.0f, -6.0f, 0.0f, 1.0f, Gold, Pink, TEXT("/Game/ChaosImpact/Kawaii/A_Kawaii_Appeal.A_Kawaii_Appeal"), 0.5f},
};
#undef CI_MM
#undef CI_HIT

/** The box round what is drawn under Root (a model built of several pieces: their bounds together). */
FBox VisibleBounds(USceneComponent* Top)
{
	FBox Box(ForceInit);
	if (!Top)
	{
		return Box;
	}
	TArray<USceneComponent*> Parts;
	Top->GetChildrenComponents(true, Parts);
	Parts.Add(Top);
	for (USceneComponent* Part : Parts)
	{
		if (const UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Part); Prim && Prim->IsVisible() && Prim->IsRegistered())
		{
			Box += Prim->Bounds.GetBox();
		}
	}
	return Box;
}

bool WantsShot(const TCHAR* Name)
{
	FString Only;
	if (!FParse::Value(FCommandLine::Get(), TEXT("CIPosterOnly="), Only, false))
	{
		return true;
	}
	TArray<FString> Names;
	Only.ParseIntoArray(Names, TEXT(","));
	return Names.Contains(Name);
}
}

void AChaosImpactOpening::BeginPoster()
{
	bPoster = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	SetTickableWhenPaused(true);
	// (Lumen's screen traces would carry the black or white ground onto the subject: off, so the two pictures agree.)
	for (const TCHAR* Var : {TEXT("r.Lumen.ScreenProbeGather.ScreenTraces"), TEXT("r.Lumen.Reflections.ScreenTraces")})
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Var))
		{
			CVar->Set(0, ECVF_SetByCode);
		}
	}
	if (IConsoleVariable* Delay = IConsoleManager::Get().FindConsoleVariable(TEXT("r.HighResScreenshotDelay")))
	{
		Delay->Set(12, ECVF_SetByCode);
	}
	UMaterialInterface* LightMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/ChaosImpact/Opening/M_CI_OpLight.M_CI_OpLight"));
	Matte = AddPlane(LightMat, MatteMID, TEXT("PosterMatte"));
	Matte->SetVisibility(false);
	Matte->bAffectDistanceFieldLighting = false;
	Matte->bAffectDynamicIndirectLighting = false;
	Matte->bVisibleInReflectionCaptures = false;
	Matte->bVisibleInRealTimeSkyCaptures = false;
	Matte->bVisibleInRayTracing = false;
	Matte->SetCastShadow(false);
	IFileManager::Get().MakeDirectory(*(FPaths::ProjectSavedDir() / TEXT("Poster")), true);
}

void AChaosImpactOpening::TickPoster()
{
	while (PosterShot < UE_ARRAY_COUNT(PosterShots) && !WantsShot(PosterShots[PosterShot].Name))
	{
		++PosterShot;
	}
	if (PosterShot >= UE_ARRAY_COUNT(PosterShots))
	{
		if (++PosterWait > 40)
		{
			FPlatformMisc::RequestExit(false);
		}
		return;
	}
	const FPosterShot& S = PosterShots[PosterShot];
	const bool bMatte = S.Kind != EPosterKind::Hall;
	const auto Shoot = [this, &S](const TCHAR* Suffix)
	{
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Poster") / FString(S.Name) + Suffix + TEXT(".png"));
		GetHighResScreenshotConfig().SetResolution(S.Width, S.Height);
		GetHighResScreenshotConfig().SetFilename(Path);
		GetHighResScreenshotConfig().SetMaskEnabled(false);
		if (UGameViewportClient* View = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		{
			View->Viewport->TakeHighResScreenShot();
		}
		UE_LOG(LogTemp, Display, TEXT("POSTER shot %s"), *Path);
	};
	++PosterWait;
	switch (PosterStep)
	{
	case 0:
		SetUpPosterShot(PosterShot);
		PosterWait = 0;
		PosterStep = 1;
		return;
	case 1:
	{
		// Settling: the models' poses, the textures at full size, the shaders made; the picture framed on what is drawn.
		FramePosterShot(PosterShot);
		bool bBusy = PosterWait < 90;
#if WITH_EDITOR
		bBusy |= GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0;
#endif
		if (PosterWait == 20)
		{
			IStreamingManager::Get().StreamAllResources(4.0f);
		}
		if (bBusy && PosterWait < 2400)
		{
			return;
		}
		// Still from here on (the models stop where they are).
		UGameplayStatics::SetGamePaused(this, true);
		SetPosterMatte(bMatte ? 0 : -1);
		PosterWait = 0;
		PosterStep = 2;
		return;
	}
	case 2:
		if (PosterWait < 30)
		{
			return;
		}
		Shoot(bMatte ? TEXT("_B") : TEXT(""));
		PosterWait = 0;
		PosterStep = bMatte ? 3 : 5;
		return;
	case 3:
		if (PosterWait < 30)
		{
			return;
		}
		SetPosterMatte(1);
		PosterWait = 0;
		PosterStep = 4;
		return;
	case 4:
		if (PosterWait < 30)
		{
			return;
		}
		Shoot(TEXT("_W"));
		PosterWait = 0;
		PosterStep = 5;
		return;
	default:
		if (PosterWait < 30)
		{
			return;
		}
		UGameplayStatics::SetGamePaused(this, false);
		++PosterShot;
		PosterStep = 0;
		PosterWait = 0;
		return;
	}
}

void AChaosImpactOpening::SetPosterMatte(const int32 Shade)
{
	Matte->SetVisibility(Shade >= 0);
	if (MatteMID && Shade >= 0)
	{
		MatteMID->SetVectorParameterValue(TEXT("Col"), Shade > 0 ? FLinearColor::White : FLinearColor::Black);
		MatteMID->SetScalarParameterValue(TEXT("Intensity"), Shade > 0 ? 1.0f : 0.0f);
	}
}

void AChaosImpactOpening::SetUpPosterShot(const int32 Index)
{
	const FPosterShot& S = PosterShots[Index];
	for (AActor* Figure : PosterFigures)
	{
		if (AChaosImpactCharacterPreview* Preview = Cast<AChaosImpactCharacterPreview>(Figure); Preview && Preview->GetModel())
		{
			// (The ball handed back first: it is ours.)
			Preview->GetModel()->SetHeldBalls(nullptr, nullptr);
		}
		if (Figure)
		{
			Figure->Destroy();
		}
	}
	PosterFigures.Reset();

	// The movie's own picture as it stands at the logo's hold (everything built, materials in use), then all of it put away
	// but what this layer shows.
	if (S.Kind == EPosterKind::Logo)
	{
		Pose(Cue::Twinkle1 - 0.3f);
	}
	else if (S.Kind == EPosterKind::Hall)
	{
		Pose(Cue::Narr1 + 0.5f);
	}
	TArray<UPrimitiveComponent*> Mine;
	GetComponents<UPrimitiveComponent>(Mine);
	for (UPrimitiveComponent* Prim : Mine)
	{
		Prim->SetVisibility(false);
	}
	Hero->SetHeldBalls(nullptr, nullptr);
	ShowHall(S.Kind == EPosterKind::Hall);

	// The picture: clean for a layer to be cut out (no bloom, flares, vignette, grain, blur, depth of field); the hall's with
	// its glow.
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	const bool bHall = S.Kind == EPosterKind::Hall;
	PP.BloomIntensity = bHall ? 0.9f : 0.0f;
	PP.LensFlareIntensity = 0.0f;
	PP.VignetteIntensity = 0.0f;
	PP.FilmGrainIntensity = 0.0f;
	PP.MotionBlurAmount = 0.0f;
	PP.DepthOfFieldFstop = 32.0f;
	PP.SceneFringeIntensity = 0.0f;
	PP.ScreenSpaceReflectionIntensity = bHall ? 100.0f : 0.0f;
	PP.ColorSaturation = FVector4(1.0f, 1.0f, 1.0f, 1.0f);
	PP.ColorGain = FVector4(1.0f, 1.0f, 1.0f, 1.0f);
	if (PostMID)
	{
		for (const TCHAR* Param : {TEXT("Flash"), TEXT("Amount"), TEXT("Split"), TEXT("Fade")})
		{
			PostMID->SetScalarParameterValue(Param, 0.0f);
		}
	}
	Key->SetLightColor(FLinearColor(1.0f, 0.93f, 0.85f));
	Sky->SetIntensity(1.0f);
	if (RimLamp)
	{
		RimLamp->SetIntensity(0.0f);
	}

	switch (S.Kind)
	{
	case EPosterKind::Hall:
		// Low on the carpet, looking up the hall at its rose window: the light the poster is built round.
		PlaceHall(false);
		if (Hall)
		{
			Hall->SetMasterLight(1.0f);
			Hall->SetAlarm(0.3f);
			Hall->SetRoseGlow(2.4f);
			Hall->SetThroneLight(1.0f);
			Hall->SetChandelier(-1, 1.0f);
			Hall->ShowSoldiers(true);
			Hall->ResetSoldiers();
		}
		Key->SetIntensity(1.2f);
		break;
	case EPosterKind::Logo:
		for (FPiece& Piece : Pieces)
		{
			if (Piece.Mesh)
			{
				Piece.Mesh->SetVisibility(true);
			}
		}
		Key->SetIntensity(4.0f);
		break;
	case EPosterKind::President:
		Pres->SetVisibility(true);
		if (UAnimSequence* Clip = S.Anim ? LoadObject<UAnimSequence>(nullptr, S.Anim) : PresAgura.Get())
		{
			Pres->PlayAnimation(Clip, false);
			Pres->SetPlayRate(0.0f);
			Pres->SetPosition(Clip->GetPlayLength() * S.Hold, false);
		}
		Pres->SetRelativeLocationAndRotation(GetActorTransform().InverseTransformPosition(PosterAt), FRotator(0.0f, ModelYaw + 180.0f + S.Yaw, 0.0f));
		Key->SetIntensity(3.5f);
		break;
	case EPosterKind::Hero:
		HeroSource->SetRelativeLocationAndRotation(GetActorTransform().InverseTransformPosition(PosterAt), FRotator(0.0f, HeroYaw + 180.0f + S.Yaw, 0.0f));
		if (UAnimSequence* Clip = S.Anim ? LoadObject<UAnimSequence>(nullptr, S.Anim) : HeroIdle.Get())
		{
			HeroSource->PlayAnimation(Clip, false);
			HeroSource->SetPlayRate(0.0f);
			if (UAnimInstance* Instance = HeroSource->GetAnimInstance())
			{
				Instance->SetRootMotionMode(ERootMotionMode::RootMotionFromEverything);
			}
			HeroSource->SetPosition(Clip->GetPlayLength() * S.Hold, false);
		}
		Hero->SetVisibility(true, true);
		Ball->SetVisibility(true);
		Ball->SetRelativeScale3D(FVector(0.24f));
		if (BallMID)
		{
			BallMID->SetScalarParameterValue(TEXT("Glow"), 1.2f);
		}
		Hero->SetHeldBalls(Ball, nullptr);
		Key->SetIntensity(3.5f);
		break;
	case EPosterKind::Figure:
		if (UWorld* World = GetWorld())
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			// (A figure faces along its +Y: turned to face the camera, down -X, then by the shot's turn.)
			AChaosImpactCharacterPreview* Figure = World->SpawnActor<AChaosImpactCharacterPreview>(PosterAt, FRotator(0.0f, 90.0f + S.Yaw, 0.0f), Params);
			if (Figure)
			{
				Figure->ShowLoadout(S.Character, 0, FLinearColor(1.0f, 0.2f, 0.2f));
				Figure->UseAsFigure();
				Figure->SetFacing(0.0f, 0.0f);
				TArray<USkeletalMeshComponent*> Skins;
				Figure->GetComponents<USkeletalMeshComponent>(Skins);
				for (USkeletalMeshComponent* Skin : Skins)
				{
					Skin->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
				}
				if (UAnimSequence* Clip = S.Anim ? LoadObject<UAnimSequence>(nullptr, S.Anim) : nullptr)
				{
					Figure->PlayFigureAnimation(Clip, false, Clip->GetPlayLength() * S.Hold);
				}
				if (S.bBall && Figure->GetModel())
				{
					Ball->SetVisibility(true);
					Ball->SetRelativeScale3D(FVector(0.24f));
					if (BallMID)
					{
						BallMID->SetScalarParameterValue(TEXT("Glow"), 1.2f);
					}
					Figure->GetModel()->SetHeldBalls(Ball, nullptr);
				}
				PosterFigures.Add(Figure);
			}
		}
		Key->SetIntensity(3.5f);
		break;
	case EPosterKind::Skeletal:
		if (!PosterSkel)
		{
			PosterSkel = NewObject<USkeletalMeshComponent>(this, TEXT("PosterSkel"));
			PosterSkel->SetupAttachment(Root);
			PosterSkel->RegisterComponent();
		}
		PosterSkel->SetSkeletalMesh(S.Mesh ? LoadObject<USkeletalMesh>(nullptr, S.Mesh) : nullptr);
		PosterSkel->SetVisibility(true);
		PosterSkel->SetWorldLocationAndRotation(PosterAt, FRotator(0.0f, 90.0f + S.Yaw, 0.0f));
		PosterSkel->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		if (UAnimSequence* Clip = S.Anim ? LoadObject<UAnimSequence>(nullptr, S.Anim) : nullptr)
		{
			PosterSkel->PlayAnimation(Clip, false);
			PosterSkel->SetPlayRate(0.0f);
			PosterSkel->SetPosition(Clip->GetPlayLength() * S.Hold, false);
		}
		Key->SetIntensity(3.5f);
		break;
	}
	FramePosterShot(Index);
}

void AChaosImpactOpening::FramePosterShot(const int32 Index)
{
	const FPosterShot& S = PosterShots[Index];
	const float Aspect = float(S.Width) / float(S.Height);
	if (S.Kind == EPosterKind::Hall)
	{
		SetCameraAt(InHall(FVector(2350.0f, 240.0f, 60.0f)), InHall(FVector(Hall30::FarWallX - 30.0f, 0.0f, Hall30::RoseZ - 260.0f)), 64.0f, 0.0f);
		return;
	}
	if (S.Kind == EPosterKind::Logo)
	{
		const FVector Mid = FMath::Lerp(TopCenter, SubCenter, 0.45f);
		SetCamera(Mid, -7.0f, 4.0f, 0.0f, 470.0f, 40.0f);
		Camera->SetFieldOfView(40.0f);
		const FVector CamAt = Camera->GetComponentLocation();
		const FVector Across = GetActorTransform().TransformPosition(Mid) - CamAt;
		const FVector MatteAt = CamAt + Across.GetSafeNormal() * (Across.Size() + 3000.0f);
		Matte->SetWorldLocation(MatteAt);
		Matte->SetWorldRotation((MatteAt - CamAt).Rotation() + FRotator(90.0f, 0.0f, 0.0f));
		Matte->SetWorldScale3D(FVector(600.0f));
		return;
	}
	// (A figure is moved on by whoever shows it: here, every frame until the picture is taken.)
	if (S.Kind == EPosterKind::Figure && PosterFigures.Num() > 0)
	{
		if (AChaosImpactCharacterPreview* Figure = Cast<AChaosImpactCharacterPreview>(PosterFigures[0]))
		{
			Figure->Animate(GetWorld() ? GetWorld()->GetDeltaSeconds() : 1.0f / 60.0f);
		}
	}
	// What is drawn: its box; the framed part of its height (and its width, for whole figures).
	FBox Box(ForceInit);
	// (Everything drawn of this actor or the figure: the models are built of several pieces.)
	TArray<UPrimitiveComponent*> Prims;
	if (S.Kind == EPosterKind::Figure)
	{
		if (PosterFigures.Num() > 0 && PosterFigures[0])
		{
			PosterFigures[0]->GetComponents<UPrimitiveComponent>(Prims);
		}
	}
	else
	{
		GetComponents<UPrimitiveComponent>(Prims);
	}
	for (const UPrimitiveComponent* Prim : Prims)
	{
		if (Prim && Prim->IsVisible() && Prim->IsRegistered() && Prim != Matte)
		{
			Box += Prim->Bounds.GetBox();
		}
	}
	if (S.Kind == EPosterKind::President && !PresHead.IsNone() && Box.IsValid)
	{
		// (Its bounds reach past its arms: the bust from just over its head.)
		const FVector Head = Pres->GetSocketLocation(PresHead);
		Box.Max.Z = FMath::Min(Box.Max.Z, Head.Z + (Box.Max.Z - Box.Min.Z) * 0.14f);
	}
	if (PosterWait == 60)
	{
		UE_LOG(LogTemp, Display, TEXT("POSTER frame %s box %s"), S.Name, *Box.ToString());
	}
	if (!Box.IsValid)
	{
		return;
	}
	const float Tall = Box.Max.Z - Box.Min.Z;
	const float Top = Box.Max.Z - Tall * S.From;
	const float Bottom = Box.Max.Z - Tall * S.To;
	const FVector Center(Box.GetCenter().X, Box.GetCenter().Y, (Top + Bottom) * 0.5f);
	const float HalfH = (Top - Bottom) * 0.5f;
	const float HalfW = FMath::Max(Box.Max.X - Box.Min.X, Box.Max.Y - Box.Min.Y) * 0.5f;
	constexpr float Fov = 28.0f;
	// (The project keeps a 16:9 picture's height of view whatever the picture's shape (for phones held upright).)
	const float TanV = FMath::Tan(FMath::DegreesToRadians(Fov * 0.5f)) / (16.0f / 9.0f);
	const float TanH = TanV * Aspect;
	float Distance = HalfH / TanV * 1.12f;
	if (S.Kind == EPosterKind::Figure || S.Kind == EPosterKind::Skeletal)
	{
		Distance = FMath::Max(Distance, HalfW / TanH * 1.12f);
	}
	// (Seen from down -X, low or high by the shot's pitch.)
	const FVector Back = FRotator(S.Pitch, 180.0f, 0.0f).Vector();
	const FVector CamAt = Center + Back * Distance;
	Camera->SetWorldLocationAndRotation(CamAt, (Center - CamAt).Rotation());
	Camera->SetFieldOfView(Fov);

	// The light: a warm key from the front, high, to the camera's right; two coloured rims behind; the flat ground far
	// behind (for the cut-out).
	const FVector Right = FRotationMatrix((Center - CamAt).Rotation()).GetScaledAxis(EAxis::Y);
	const FVector Up(0.0f, 0.0f, 1.0f);
	Key->SetWorldRotation((-(Back * 0.8f + Right * 0.75f + Up * 0.9f)).Rotation());
	const float Reach = FMath::Max(HalfH, HalfW) * 2.2f + 150.0f;
	for (int32 I = 0; I < Rims.Num(); ++I)
	{
		const float Side = I == 0 ? -1.0f : 1.0f;
		const FVector From = Center - Back * Reach + Right * Side * Reach * 0.9f + Up * Reach * (I == 0 ? 0.7f : 0.3f);
		Rims[I]->SetWorldLocation(From);
		Rims[I]->SetWorldRotation((Center - From).Rotation());
		Rims[I]->SetIntensity(140.0f * FMath::Square(Reach / 400.0f));
		Rims[I]->SetLightColor(I == 0 ? S.RimA : S.RimB);
		Rims[I]->SetAttenuationRadius(Reach * 4.0f);
		Rims[I]->SetSourceWidth(Reach * 0.6f);
		Rims[I]->SetSourceHeight(Reach * 0.6f);
	}
	const FVector MatteAt = Center - Back * (Distance + 3000.0f);
	Matte->SetWorldLocation(MatteAt);
	Matte->SetWorldRotation((MatteAt - CamAt).Rotation() + FRotator(90.0f, 0.0f, 0.0f));
	Matte->SetWorldScale3D(FVector(600.0f));
	Matte->SetCastShadow(false);
}

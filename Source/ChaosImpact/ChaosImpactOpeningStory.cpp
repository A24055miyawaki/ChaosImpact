// ソロのオープニング (2026-11-21): the script part and the dash, before the title (ChaosImpactOpening.cpp has the title).
//
// The script (Downloads/オープニング.txt), every shot on a hit of the music (ChaosImpactOpeningCues.h):
//   the President in its hall, back to us, a white ball spinning over a raised hand, the lights banging on; its line; it turns
//   round, its glasses glinting; 西暦300X年 over the hall; its face from below in the press's flashes; 世界征服を宣言した as it
//   throws up its arms, the hall going red and the soldiers stamping; the globe going red; the soldiers marching at us; the flag
//   rising; one white ball in a spotlight (世界の平和とボールを守るため); the hero standing (今、君が立ち上がる！); its back, the
//   hall ahead; its eyes; 許せない！ and the wind-up; the throw.
// The dash: the ball close up, its seam past the lens, a tunnel of red and white light with THE / WHITE BALL / REVOLUTION in it,
// the hall's rose window (the seal) three times closer, the window shattering, the President in the shards, all of it sucked
// into a point, and silence.
#include "ChaosImpactOpening.h"

#include "Camera/CameraComponent.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactOpeningCues.h"
#include "ChaosImpactOpeningLogo.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactHints.h"
#include "ChaosImpactMenuWidget.h"
#include "ChaosImpactPuppetComponent.h"
#include "ChaosImpactWhiteHall.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "AnimationRuntime.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
namespace Cue = ChaosImpactOpeningCues;
using Hall30 = AChaosImpactWhiteHall;

float Clamp01(const float X) { return FMath::Clamp(X, 0.0f, 1.0f); }
float EaseOut(const float X) { const float Y = 1.0f - Clamp01(X); return 1.0f - Y * Y * Y; }
float EaseInOut(const float X) { const float Y = Clamp01(X); return Y * Y * (3.0f - 2.0f * Y); }
float Pulse(const float T, const float T0, const float Decay) { return T < T0 ? 0.0f : FMath::Exp(-(T - T0) / FMath::Max(Decay, 0.001f) * 3.0f); }
/** Easy ease (After Effects' 33% in and out): every move starts from rest and settles to rest. */
float EasyEase(const float X) { const float Y = Clamp01(X); return Y * Y * Y * (Y * (Y * 6.0f - 15.0f) + 10.0f); }
float Ramp(const float T, const float A, const float B) { return Clamp01((T - A) / FMath::Max(B - A, 0.0001f)); }
float Hash(const float X) { return FMath::Frac(FMath::Sin(X * 12.9898f) * 43758.5453f); }

const TCHAR* Folder = TEXT("/Game/ChaosImpact/Opening");
template <typename TAsset>
TAsset* LoadAsset(const FString& Name) { return LoadObject<TAsset>(nullptr, *Name); }

/** Where the President floats in its hall (above the dais, before the throne) and how high it is. */
const FVector PresAt(5850.0f, 0.0f, Hall30::DaisTop + 110.0f);
constexpr float PresHeight = 430.0f;
/** The President's model faces +Y in its own frame (turned by this to face +X); the mannequin the hero follows, -Y. */
constexpr float ModelYaw = -90.0f;
constexpr float HeroYaw = -90.0f;
/** Where the hero stands, on the carpet, facing the throne. */
const FVector HeroAt(2500.0f, 0.0f, 0.0f);
/** Out of the hall (above its roof): the globe, the ball's close-ups, the tunnel. */
const FVector Void(0.0f, 0.0f, 20000.0f);
const FVector GlobeAt(0.0f, 20000.0f, 20000.0f);
const FVector TunnelAt(0.0f, -20000.0f, 20000.0f);
constexpr float TunnelSpeed = 2600.0f;
/** The English title's words on the subtitle's art (its U across the picture): THE, WHITE BALL, REVOLUTION. */
const FVector2D WordU[3] = {{0.0f, 0.0766f}, {0.0766f, 0.259f}, {0.259f, 0.45f}};
/** Where the English piece's middle is on the art. */
constexpr float EnglishU = 0.2277f;
}

void AChaosImpactOpening::BuildStory()
{
	// The President (its final, six-armed self), floating cross-legged; a throw's raised arm for the line and the declaration.
	Pres = NewObject<USkeletalMeshComponent>(this, TEXT("President"));
	Pres->SetupAttachment(Root);
	Pres->RegisterComponent();
	if (USkeletalMesh* Mesh = LoadAsset<USkeletalMesh>(TEXT("/Game/ChaosImpact/President/Boss/SK_RastBoss.SK_RastBoss")))
	{
		Pres->SetSkeletalMeshAsset(Mesh);
		const float Tall = FMath::Max(Mesh->GetBounds().BoxExtent.Z * 2.0f, 1.0f);
		PresScale = PresHeight / Tall;
		Pres->SetRelativeScale3D(FVector(PresScale));
		// Its right upper hand and its head (bone names as the model has them).
		const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
		float BestHand = -1e9f;
		for (int32 I = 0; I < Ref.GetNum(); ++I)
		{
			const FString Name = Ref.GetBoneName(I).ToString();
			UE_LOG(LogTemp, Log, TEXT("Opening: President bone %d %s"), I, *Name);
			if (PresHead.IsNone() && Name.Contains(TEXT("Head"), ESearchCase::IgnoreCase))
			{
				PresHead = Ref.GetBoneName(I);
			}
			if (PresNeck.IsNone() && Name.EndsWith(TEXT("Neck")))
			{
				PresNeck = Ref.GetBoneName(I);
			}
			if (Name == TEXT("Character1_RightHand"))
			{
				PresHand = Ref.GetBoneName(I);
			}
		}
		(void)BestHand;
		// (2026-11-30, the user: the ball floated off its hand.) The right upper palm: the middle of the vertices that follow
		// that hand and its fingers, in the hand bone's own frame (so it goes wherever the hand goes).
		const int32 HandIndex = PresHand.IsNone() ? INDEX_NONE : Ref.FindBoneIndex(PresHand);
		FSkeletalMeshRenderData* Render = Mesh->GetResourceForRendering();
		if (HandIndex != INDEX_NONE && Render && !Render->LODRenderData.IsEmpty())
		{
			const FSkeletalMeshLODRenderData& Lod = Render->LODRenderData[0];
			const uint32 Vertices = Lod.StaticVertexBuffers.PositionVertexBuffer.GetNumVertices();
			if (Vertices > 0 && Lod.SkinWeightVertexBuffer.GetNumVertices() == Vertices && Lod.StaticVertexBuffers.PositionVertexBuffer.GetVertexData()
				&& Lod.SkinWeightVertexBuffer.GetDataVertexBuffer() && Lod.SkinWeightVertexBuffer.GetDataVertexBuffer()->GetWeightData())
			{
				TArray<FTransform> Space;
				FAnimationRuntime::FillUpComponentSpaceTransforms(Ref, Ref.GetRefBonePose(), Space);
				const int32 Influences = Lod.SkinWeightVertexBuffer.GetMaxBoneInfluences();
				FVector Sum = FVector::ZeroVector;
				int32 Count = 0;
				for (const FSkelMeshRenderSection& Section : Lod.RenderSections)
				{
					for (uint32 V = Section.BaseVertexIndex; V < Section.BaseVertexIndex + Section.NumVertices && V < Vertices; ++V)
					{
						int32 Best = INDEX_NONE;
						uint32 BestWeight = 0;
						for (int32 Inf = 0; Inf < Influences; ++Inf)
						{
							const uint32 Weight = Lod.SkinWeightVertexBuffer.GetBoneWeight(V, Inf);
							if (Weight > BestWeight)
							{
								BestWeight = Weight;
								Best = static_cast<int32>(Lod.SkinWeightVertexBuffer.GetBoneIndex(V, Inf));
							}
						}
						const int32 Bone = Section.BoneMap.IsValidIndex(Best) ? Section.BoneMap[Best] : INDEX_NONE;
						if (Bone != INDEX_NONE && (Bone == HandIndex || Ref.BoneIsChildOf(Bone, HandIndex)))
						{
							Sum += FVector(Lod.StaticVertexBuffers.PositionVertexBuffer.VertexPosition(V));
							++Count;
						}
					}
				}
				if (Count > 0)
				{
					PresPalm = Space[HandIndex].InverseTransformPosition(Sum / Count);
					bPresPalm = true;
				}
			}
		}
	}
	Pres->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Pres->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	PresAgura = LoadAsset<UAnimSequence>(TEXT("/Game/ChaosImpact/President/Boss/A_RastBoss_Agura.A_RastBoss_Agura"));
	PresThrow = LoadAsset<UAnimSequence>(TEXT("/Game/ChaosImpact/President/Boss/A_RastBoss_Throw_RightUpper.A_RastBoss_Throw_RightUpper"));
	Pres->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	if (PresAgura)
	{
		Pres->PlayAnimation(PresAgura, true);
		Pres->SetPlayRate(0.0f);
	}

	// The hero: the solo mode's foot soldier mannequin animates (hidden); the hero's model follows it.
	HeroSource = NewObject<USkeletalMeshComponent>(this, TEXT("HeroSource"));
	HeroSource->SetupAttachment(Root);
	HeroSource->RegisterComponent();
	if (UClass* Minion = LoadClass<ACharacter>(nullptr, TEXT("/Game/ChaosImpact/solo/BP_SoloEnemy.BP_SoloEnemy_C")))
	{
		if (const ACharacter* Default = Minion->GetDefaultObject<ACharacter>(); Default && Default->GetMesh())
		{
			HeroSource->SetSkeletalMeshAsset(Default->GetMesh()->GetSkeletalMeshAsset());
		}
	}
	HeroSource->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HeroSource->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	HeroIdle = LoadAsset<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle.MM_Idle"));
	HeroThrow = LoadAsset<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_ChargedAttack.MM_ChargedAttack"));
	HeroWalkClip = LoadAsset<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Walk/MF_Unarmed_Walk_Fwd.MF_Unarmed_Walk_Fwd"));
	HeroSource->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	if (HeroIdle)
	{
		HeroSource->PlayAnimation(HeroIdle, true);
		HeroSource->SetPlayRate(0.0f);
	}
	Hero = NewObject<UChaosImpactPuppetComponent>(this, TEXT("Hero"));
	Hero->SetupAttachment(HeroSource);
	Hero->SetRelativeScale3D(FVector(1.2f));
	Hero->RegisterComponent();
	if (Hero->Initialize(HeroSource, ChaosImpactRoster::HeroIndex))
	{
		HeroSource->SetHiddenInGame(true);
	}

	// The globe, the flag and its pole, the tunnel's light bars, the rose window's glass, the English words, a spotlight.
	UStaticMesh* Sphere = LoadAsset<UStaticMesh>(FString(Folder) + TEXT("/Logo/SM_Op_Sphere.SM_Op_Sphere"));
	UStaticMesh* Cube = LoadAsset<UStaticMesh>(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cylinder = LoadAsset<UStaticMesh>(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	const auto Mesh = [&](UStaticMesh* StaticMesh, const TCHAR* Name, UMaterialInterface* Mat, UMaterialInstanceDynamic** OutMID)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, Name);
		C->SetStaticMesh(StaticMesh);
		C->SetupAttachment(Root);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->RegisterComponent();
		if (Mat)
		{
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Mat, this);
			C->SetMaterial(0, MID);
			if (OutMID)
			{
				*OutMID = MID;
			}
		}
		C->SetVisibility(false);
		return C;
	};
	Globe = Mesh(Sphere, TEXT("Globe"), LoadAsset<UMaterialInterface>(FString(Folder) + TEXT("/M_CI_OpGlobe.M_CI_OpGlobe")), &GlobeMID);
	UMaterialInstanceDynamic* FlagLook = nullptr;
	Flag = AddPlane(LoadAsset<UMaterialInterface>(FString(Folder) + TEXT("/M_CI_OpFlag.M_CI_OpFlag")), FlagLook, TEXT("Flag"));
	FlagMID = FlagLook;
	Flag->SetVisibility(false);
	FlagPole = Mesh(Cylinder, TEXT("FlagPole"), LoadAsset<UMaterialInterface>(FString(Folder) + TEXT("/MI_Op_Gold.MI_Op_Gold")), nullptr);
	UMaterialInterface* LightMat = LoadAsset<UMaterialInterface>(FString(Folder) + TEXT("/M_CI_OpLight.M_CI_OpLight"));
	for (int32 I = 0; I < 84; ++I)
	{
		UMaterialInstanceDynamic* MID = nullptr;
		UStaticMeshComponent* Bar = Mesh(Cube, *FString::Printf(TEXT("Bar%d"), I), LightMat, &MID);
		if (MID)
		{
			MID->SetVectorParameterValue(TEXT("Col"), I % 3 == 0 ? FLinearColor(1.0f, 0.9f, 0.85f) : FLinearColor(1.0f, 0.06f, 0.12f));
			MID->SetScalarParameterValue(TEXT("Intensity"), I % 3 == 0 ? 9.0f : 7.0f);
		}
		Bars.Add(Bar);
	}
	const FLinearColor GlassCols[6] = {FLinearColor(1.0f, 0.12f, 0.18f), FLinearColor(0.15f, 0.35f, 1.0f), FLinearColor(1.0f, 0.7f, 0.15f),
		FLinearColor(0.2f, 0.9f, 0.45f), FLinearColor(0.75f, 0.25f, 1.0f), FLinearColor(0.9f, 0.95f, 1.0f)};
	UStaticMesh* ShardMesh = LoadAsset<UStaticMesh>(FString(Folder) + TEXT("/Logo/SM_Op_Shard.SM_Op_Shard"));
	UMaterialInterface* GlassMat = LoadAsset<UMaterialInterface>(FString(Folder) + TEXT("/M_CI_OpGlass.M_CI_OpGlass"));
	for (int32 I = 0; I < 110; ++I)
	{
		UMaterialInstanceDynamic* MID = nullptr;
		UStaticMeshComponent* Piece = Mesh(ShardMesh ? ShardMesh : Cube, *FString::Printf(TEXT("Glass%d"), I), GlassMat ? GlassMat : LightMat, &MID);
		Piece->SetCastShadow(false);
		if (MID)
		{
			MID->SetVectorParameterValue(TEXT("Tint"), GlassCols[I % 6]);
			MID->SetVectorParameterValue(TEXT("Col"), GlassCols[I % 6]);
			MID->SetScalarParameterValue(TEXT("Intensity"), 1.4f);
		}
		Glass.Add(Piece);
		GlassMIDs.Add(MID);
	}
	UMaterialInterface* GlowMat = LoadAsset<UMaterialInterface>(FString(Folder) + TEXT("/M_CI_OpGlow.M_CI_OpGlow"));
	const FLinearColor BokehCols[3] = {FLinearColor(1.0f, 0.75f, 0.35f), FLinearColor(0.45f, 0.65f, 1.0f), FLinearColor(1.0f, 0.95f, 0.9f)};
	for (int32 I = 0; I < 24; ++I)
	{
		UMaterialInstanceDynamic* MID = nullptr;
		UStaticMeshComponent* Disc = AddPlane(GlowMat, MID, *FString::Printf(TEXT("Bokeh%d"), I));
		if (MID)
		{
			MID->SetScalarParameterValue(TEXT("Kind"), 3.0f);
			MID->SetVectorParameterValue(TEXT("Col"), BokehCols[I % 3]);
		}
		Disc->SetVisibility(false);
		Bokeh.Add(Disc);
	}
	for (int32 I = 0; I < 24; ++I)
	{
		UMaterialInstanceDynamic* MID = nullptr;
		UStaticMeshComponent* Ray = AddPlane(GlowMat, MID, *FString::Printf(TEXT("Ray%d"), I));
		if (MID)
		{
			MID->SetScalarParameterValue(TEXT("Kind"), 1.0f);
			MID->SetScalarParameterValue(TEXT("Width"), 3.0f);
			MID->SetVectorParameterValue(TEXT("Col"), I % 3 == 0 ? FLinearColor(1.0f, 0.55f, 0.45f) : FLinearColor(1.0f, 0.92f, 0.8f));
		}
		Ray->SetVisibility(false);
		Rays.Add(Ray);
	}
	RimLamp = NewObject<UPointLightComponent>(this, TEXT("RimLamp"));
	RimLamp->SetupAttachment(Root);
	RimLamp->SetIntensityUnits(ELightUnits::Candelas);
	RimLamp->SetIntensity(0.0f);
	RimLamp->SetAttenuationRadius(900.0f);
	RimLamp->SetLightColor(FLinearColor(0.85f, 0.9f, 1.0f));
	RimLamp->SetCastShadows(false);
	RimLamp->RegisterComponent();
	if (UStaticMesh* English = LoadAsset<UStaticMesh>(FString(Folder) + TEXT("/Logo/SM_Op_sub_english.SM_Op_sub_english")))
	{
		Word = Mesh(English, TEXT("Word"), nullptr, nullptr);
		for (int32 Slot = 0; Slot < Word->GetNumMaterials(); ++Slot)
		{
			WordMIDs.Add(Word->CreateDynamicMaterialInstance(Slot));
		}
	}
	USpotLightComponent* Lamp = NewObject<USpotLightComponent>(this, TEXT("StorySpot"));
	Lamp->SetupAttachment(Root);
	Lamp->SetIntensityUnits(ELightUnits::Candelas);
	Lamp->SetIntensity(0.0f);
	Lamp->SetOuterConeAngle(16.0f);
	Lamp->SetInnerConeAngle(8.0f);
	Lamp->SetAttenuationRadius(3000.0f);
	Lamp->SetLightColor(FLinearColor(1.0f, 0.9f, 0.75f));
	Lamp->SetCastShadows(false);
	Lamp->RegisterComponent();
	Kept.Add(Lamp);

	// The words over the picture.
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		Words = CreateWidget<UChaosImpactOpeningWords>(PC, UChaosImpactOpeningWords::StaticClass());
		if (Words)
		{
			Words->Movie = this;
			Words->AddToViewport(20);
		}
	}
}

void AChaosImpactOpening::PlaceHall(const bool bForTitle)
{
	if (!Hall || bHallForTitle == bForTitle)
	{
		return;
	}
	bHallForTitle = bForTitle;
	if (bForTitle)
	{
		Hall->ResetSoldiers();
		Hall->SetActorLocationAndRotation(GetActorTransform().TransformPosition(FVector(-1760.0f, -1830.0f, -900.0f)), GetActorRotation() + FRotator(0.0f, 30.0f, 0.0f));
	}
	else
	{
		Hall->ResetSoldiers();
		Hall->SetActorLocationAndRotation(GetActorLocation(), GetActorRotation());
	}
}

FVector AChaosImpactOpening::InHall(const FVector& Local) const
{
	return Hall ? GetActorTransform().InverseTransformPosition(Hall->GetActorTransform().TransformPosition(Local)) : Local;
}

void AChaosImpactOpening::SetCameraAt(const FVector& From, const FVector& LookAt, const float Fov, const float Roll)
{
	FRotator Look = (LookAt - From).Rotation();
	Look.Roll = Roll;
	Camera->SetWorldLocationAndRotation(GetActorTransform().TransformPosition(From), GetActorTransform().TransformRotation(Look.Quaternion()));
	Camera->SetFieldOfView(Fov);
	Camera->PostProcessSettings.DepthOfFieldFocalDistance = FVector::Dist(From, LookAt);
}

void AChaosImpactOpening::PoseStory(const float T)
{
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	PlaceHall(false);
	ShowHall(true);
	float Flash = 0.0f;
	float Shake = 0.0f;
	float ThrowSplit = 0.0f;
	float Fade = T < Cue::LightsOn ? 1.0f : 0.0f;
	PP.DepthOfFieldFstop = 4.0f;
	PP.DepthOfFieldSensorWidth = 24.89f;
	PP.ColorSaturation = FVector4(1.0f, 1.0f, 1.0f, 1.0f);
	PP.ColorGain = FVector4(1.0f, 1.0f, 1.0f, 1.0f);
	PP.SceneFringeIntensity = 0.0f;
	Key->SetIntensity(1.2f);
	Sky->SetIntensity(1.0f);
	// (For the hero's shots the key comes from in front of it, the throne's side; otherwise from the doors' side.)
	const bool bHeroLit = T >= Cue::Narr5 && T < Cue::HeroBack || T >= Cue::HeroEyes;
	Key->SetRelativeRotation(bHeroLit ? FRotator(-28.0f, -150.0f, 0.0f) : FRotator(-38.0f, 35.0f, 0.0f));
	if (bHeroLit)
	{
		Key->SetIntensity(3.0f);
	}

	// The hall: the lights bang on; red from the declaration on; dark for the lone ball; its soldiers.
	const bool bLone = T >= Cue::Narr4 && T < Cue::Narr5;
	const float Red = T >= Cue::Narr3 && T < Cue::Narr4 ? EaseOut(Ramp(T, Cue::Narr3, Cue::Narr3 + 0.3f)) : (T >= Cue::Narr5 ? 0.45f : 0.0f);
	if (Hall)
	{
		Hall->SetMasterLight(T < Cue::LightsOn ? 0.0f : (bLone ? 0.12f : 1.0f));
		Hall->SetAlarm(Red);
		Hall->SetRoseGlow(1.0f);
		Hall->SetThroneLight(1.0f);
		Hall->ShowSoldiers(true);
	}
	Flash = FMath::Max(Flash, Pulse(T, Cue::LightsOn, 0.2f) * 0.6f);

	// The President: cross-legged in the air before its throne, back to us at first; turning round on its 振り向く.
	const bool bPresShot = T < Cue::Globe || (T >= Cue::HeroBack && T < Cue::Fist);
	Pres->SetVisibility(bPresShot);
	const float Turn = EasyEase(Ramp(T, Cue::Grin, Cue::Grin + 0.6f));
	const float Facing = FMath::Lerp(0.0f, 180.0f, Turn);
	Pres->SetRelativeLocationAndRotation(InHall(PresAt + FVector(0.0f, 0.0f, 12.0f * FMath::Sin(T * 2.2f))),
		FRotator(0.0f, Facing + ModelYaw + (Hall ? Hall->GetActorRotation().Yaw - GetActorRotation().Yaw : 0.0f), 0.0f));
	const bool bDeclare = T >= Cue::Narr3 && T < Cue::Globe;
	UAnimSequence* PresClip = bDeclare && PresThrow ? PresThrow : PresAgura;
	if (PresClip)
	{
		if (Pres->GetSingleNodeInstance() && Pres->GetSingleNodeInstance()->GetAnimationAsset() != PresClip)
		{
			Pres->PlayAnimation(PresClip, !bDeclare);
			Pres->SetPlayRate(0.0f);
		}
		const float Len = PresClip->GetPlayLength();
		// (2026-11-30, the user: always sitting cross-legged, not its sitting-down motion over and over: the clip's last frame.)
		Pres->SetPosition(bDeclare ? FMath::Min((T - Cue::Narr3) * 0.85f, Len * 0.98f) : FMath::Max(Len - 0.01f, 0.0f), false);
	}
	// Its face (2026-11-30, the user: its elephant face was out of the picture): the head's middle, 12 cm (in the model's own
	// size) over its neck; the model has no head bone.
	const FVector Head = !PresNeck.IsNone() ? GetActorTransform().InverseTransformPosition(Pres->GetSocketLocation(PresNeck)) + FVector(0.0f, 0.0f, 12.0f * PresScale)
		: (PresHead.IsNone() ? InHall(PresAt + FVector(0.0f, 0.0f, PresHeight * 0.75f)) : GetActorTransform().InverseTransformPosition(Pres->GetSocketLocation(PresHead)));

	// The white ball: spinning over the President's raised right hand at first; in the lone spotlight; in the hero's hand.
	Ball->SetVisibility(false);
	if (T >= Cue::LightsOn && T < Cue::Narr1)
	{
		const FVector Side = FRotator(0.0f, Facing, 0.0f).RotateVector(FVector(0.0f, 1.0f, 0.0f));
		Ball->SetVisibility(true);
		// (On its right upper palm, spinning just over it.)
		const FVector OnPalm = bPresPalm ? GetActorTransform().InverseTransformPosition(Pres->GetSocketTransform(PresHand, RTS_World).TransformPosition(PresPalm))
			+ FVector(0.0f, 0.0f, 22.0f + 3.0f * FMath::Sin(T * 5.0f))
			: InHall(PresAt) + Side * 120.0f + FVector(0.0f, 0.0f, PresHeight * 0.78f + 10.0f * FMath::Sin(T * 5.0f));
		Ball->SetRelativeLocation(OnPalm);
		Ball->SetRelativeRotation(FRotator(15.0f, T * 720.0f, 0.0f));
		Ball->SetRelativeScale3D(FVector(0.3f));
	}

	// The hero: standing further back, then walking down the carpet to its mark (from its walk to its fist); the ball in its
	// palm from its fist to the throw (held there by its model, so hand and ball always agree).
	const bool bHeroShot = T >= Cue::Narr5;
	HeroSource->SetVisibility(false);
	Hero->SetVisibility(bHeroShot, true);
	constexpr float WalkLength = 700.0f;
	const FVector HeroStart = HeroAt - FVector(WalkLength, 0.0f, 0.0f);
	const float Walked = EasyEase(Ramp(T, Cue::HeroWalk, Cue::Fist - 0.25f));
	const FVector Pos = InHall(FMath::Lerp(HeroStart, HeroAt, Walked));
	HeroSource->SetRelativeLocationAndRotation(Pos, FRotator(0.0f, HeroYaw, 0.0f));
	const bool bWindUp = T >= Cue::Yurusenai;
	const bool bWalking = T >= Cue::HeroWalk && Walked < 1.0f;
	UAnimSequence* HeroClip = bWindUp && HeroThrow ? HeroThrow : (bWalking && HeroWalkClip ? HeroWalkClip : HeroIdle);
	if (HeroClip)
	{
		if (HeroSource->GetSingleNodeInstance() && HeroSource->GetSingleNodeInstance()->GetAnimationAsset() != HeroClip)
		{
			HeroSource->PlayAnimation(HeroClip, !bWindUp);
			HeroSource->SetPlayRate(0.0f);
			if (UAnimInstance* Instance = HeroSource->GetAnimInstance())
			{
				// (The clips carry root motion: kept, the model would stride off its spot and snap back every cycle.)
				Instance->SetRootMotionMode(ERootMotionMode::RootMotionFromEverything);
			}
		}
		const float Len = HeroClip->GetPlayLength();
		// (The throw lands its release on the music's throw: its clip is stretched over the wind-up.)
		// (Walking: the clip's time is the ground covered at its own 3 m a second.)
		const float Clock = bWalking && HeroClip == HeroWalkClip ? Walked * WalkLength / 300.0f : T;
		HeroSource->SetPosition(bWindUp ? FMath::Min(EaseInOut(Ramp(T, Cue::Yurusenai, Cue::Throw)) * Len * 0.55f + Ramp(T, Cue::Throw, Cue::Throw + 0.2f) * Len * 0.25f, Len * 0.98f)
			: FMath::Fmod(Clock, FMath::Max(Len, 0.01f)), false);
	}
	// Its head: near the top of its model as drawn (the model is built from several pieces: their bounds together).
	FVector HeroHead = Pos + FVector(0.0f, 0.0f, 190.0f);
	{
		FBox Box(ForceInit);
		TArray<USceneComponent*> Parts;
		Hero->GetChildrenComponents(true, Parts);
		for (USceneComponent* Part : Parts)
		{
			if (const UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Part); Prim && Prim->IsVisible())
			{
				Box += Prim->Bounds.GetBox();
			}
		}
		if (Box.IsValid)
		{
			const FBox Local = Box.TransformBy(GetActorTransform().Inverse());
			HeroHead = FVector(Pos.X, Pos.Y, Local.Max.Z - (Local.Max.Z - Pos.Z) * 0.08f);
		}
	}
	FVector HeroHand = Pos + FVector(0.0f, 40.0f, 110.0f);
	FVector Palm;
	if (Hero->GetPalmLocation(true, Palm))
	{
		HeroHand = GetActorTransform().InverseTransformPosition(Palm);
	}
	const bool bHeld = T >= Cue::Fist && T < Cue::Throw;
	// (2026-11-30, the user: the ball sat through its hand.) Held out of the palm, away from its body, the fingers round it.
	Hero->SetHeldBalls(nullptr, nullptr);
	if (bHeld)
	{
		Ball->SetVisibility(true);
		Ball->SetRelativeScale3D(FVector(0.24f));
		const FVector Out = (HeroHand - (Pos + FVector(0.0f, 0.0f, 135.0f))).GetSafeNormal();
		Ball->SetRelativeLocation(HeroHand + Out * 15.0f);
		ThrowFrom = Ball->GetRelativeLocation();
		bThrowFrom = true;
		Ball->SetRelativeRotation(FRotator(10.0f, T * 30.0f, 0.0f));
		if (BallMID)
		{
			BallMID->SetScalarParameterValue(TEXT("Glow"), 0.4f + 2.0f * Pulse(T, Cue::Fist, 0.5f));
		}
	}
	else if (T >= Cue::Throw)
	{
		// Thrown: at the camera.
		Ball->SetVisibility(true);
		Ball->SetRelativeScale3D(FVector(0.24f));
	}
	// The soldiers turning their heads to the hero, as one, and keeping them there.
	if (Hall)
	{
		Hall->TurnSoldiers(Hall->GetActorTransform().InverseTransformPosition(GetActorTransform().TransformPosition(Pos)) + FVector(0.0f, 0.0f, 150.0f),
			T >= Cue::Turn ? EasyEase(Ramp(T, Cue::Turn + 0.1f, Cue::Turn + 0.5f)) : 0.0f);
	}

	// ---- The shots.
	if (T < Cue::Grin)
	{
		// Behind the President, low, looking past it at the rose window: a slow push.
		const float K = EasyEase(Ramp(T, Cue::LightsOn, Cue::Grin));
		SetCameraAt(InHall(FMath::Lerp(FVector(4950.0f, -300.0f, 380.0f), FVector(5150.0f, -250.0f, 420.0f), K)), InHall(FVector(6300.0f, 40.0f, 760.0f)), 48.0f, -3.0f);
	}
	else if (T < Cue::Narr1)
	{
		// It turns round; its glasses glint; the camera closes in.
		const float K = EasyEase(Ramp(T, Cue::Grin + 0.15f, Cue::Narr1 - 0.2f));
		// (2026-11-30: the aim slides from the rose window down to its face, no jump on the cut.)
		const FVector Aim = FMath::Lerp(InHall(FVector(6300.0f, 40.0f, 760.0f)), Head, EasyEase(Ramp(T, Cue::Grin, Cue::Grin + 0.55f)));
		SetCameraAt(InHall(FMath::Lerp(FVector(5150.0f, -250.0f, 420.0f), FVector(5300.0f, -120.0f, 520.0f), K)), Aim, FMath::Lerp(48.0f, 34.0f, K));
	}
	else if (T < Cue::Narr2)
	{
		// 西暦300X年: the hall from its doors, rising slowly.
		const float K = EasyEase(Ramp(T, Cue::Narr1, Cue::Narr2));
		SetCameraAt(InHall(FVector(1400.0f, 0.0f, FMath::Lerp(520.0f, 860.0f, K))), InHall(FVector(6200.0f, 0.0f, 1000.0f)), 55.0f);
	}
	else if (T < Cue::Narr3)
	{
		// Its face from below in the flashes.
		const float K = EasyEase(Ramp(T, Cue::Narr2, Cue::Narr3));
		SetCameraAt(Head + FVector(-560.0f, -260.0f, -230.0f) + FVector(60.0f, 30.0f, 0.0f) * K, Head + FVector(0.0f, 0.0f, -25.0f), 40.0f, 4.0f);
		for (const float At : {Cue::Narr2 + Cue::Beat * 1.0f, Cue::Narr2 + Cue::Beat * 2.5f, Cue::Narr2 + Cue::Beat * 4.0f, Cue::Narr2 + Cue::Beat * 5.5f})
		{
			Flash = FMath::Max(Flash, Pulse(T, At, 0.08f) * 0.45f);
		}
	}
	else if (T < Cue::Globe)
	{
		// 世界征服を宣言した: arms up, the hall red, the soldiers stamping.
		const float K = EasyEase(Ramp(T, Cue::Narr3, Cue::Globe));
		SetCameraAt(InHall(FMath::Lerp(FVector(3500.0f, 1100.0f, 360.0f), FVector(3800.0f, 950.0f, 380.0f), K)), Head + FVector(0.0f, 0.0f, -100.0f), 48.0f, -5.0f);
		const float Stamp2 = Cue::Narr3 + 4.0f * Cue::Beat;
		Shake = FMath::Max(Pulse(T, Cue::Narr3, 0.3f), Pulse(T, Stamp2, 0.3f)) * 1.2f;
		if (Hall)
		{
			for (const float At : {Cue::Narr3, Stamp2})
			{
				if (StoryTime >= 0.0f && StoryTime < At && T >= At)
				{
					Hall->StampSoldiers(45.0f);
				}
			}
		}
	}
	else if (T < Cue::Army)
	{
		// The globe going red.
		ShowHall(false);
		Globe->SetVisibility(true);
		Globe->SetRelativeLocation(GlobeAt);
		Globe->SetRelativeScale3D(FVector(3.0f));
		Globe->SetRelativeRotation(FRotator(-18.0f, T * 25.0f, 0.0f));
		if (GlobeMID)
		{
			GlobeMID->SetScalarParameterValue(TEXT("Spread"), EaseInOut(Ramp(T, Cue::Globe, Cue::Army)) * 0.95f);
		}
		const float K = EasyEase(Ramp(T, Cue::Globe, Cue::Army));
		SetCameraAt(GlobeAt + FVector(-560.0f + K * 60.0f, -60.0f, 60.0f), GlobeAt, 42.0f, -6.0f);
		Key->SetIntensity(3.5f);
	}
	else if (T < Cue::Flag)
	{
		// The soldiers marching at us down the carpet.
		const float K = T - Cue::Army;
		if (Hall)
		{
			const int32 N = FMath::Min(Hall->GetSoldierCount(), 16);
			for (int32 I = 0; I < N; ++I)
			{
				const int32 Row = I / 4;
				const int32 Col = I % 4;
				Hall->DriveSoldier(I, FVector(4300.0f - K * 380.0f + Row * 280.0f, (Col - 1.5f) * 230.0f, 0.0f), 180.0f, true);
			}
		}
		SetCameraAt(InHall(FVector(2700.0f - 420.0f * EasyEase(Ramp(T, Cue::Army, Cue::Flag)), 60.0f, 110.0f)), InHall(FVector(4200.0f, 0.0f, 260.0f)), 46.0f);
	}
	else if (T < Cue::Narr4)
	{
		// The flag going up before the rose window.
		if (Hall)
		{
			Hall->ResetSoldiers();
		}
		const float K = EasyEase(Ramp(T, Cue::Flag + 0.15f, Cue::Narr4 - 0.35f));
		const FVector Pole = InHall(FVector(6000.0f, 0.0f, Hall30::DaisTop));
		FlagPole->SetVisibility(true);
		FlagPole->SetRelativeLocation(Pole + FVector(0.0f, 0.0f, 650.0f));
		FlagPole->SetRelativeScale3D(FVector(0.14f, 0.14f, 13.0f));
		Flag->SetVisibility(true);
		Flag->SetRelativeLocation(Pole + FVector(-12.0f, 165.0f, FMath::Lerp(250.0f, 1170.0f, K)));
		Flag->SetRelativeRotation(FRotationMatrix::MakeFromXZ(FVector(0.0f, 1.0f, 0.0f), FVector(-1.0f, 0.0f, 0.0f)).Rotator());
		Flag->SetRelativeScale3D(FVector(3.2f, 2.0f, 1.0f));
		if (FlagMID)
		{
			FlagMID->SetScalarParameterValue(TEXT("Time"), T);
		}
		SetCameraAt(InHall(FVector(4700.0f, -380.0f, 230.0f)), Pole + FVector(0.0f, 150.0f, FMath::Lerp(700.0f, 1150.0f, K)), 44.0f, 4.0f);
	}
	else if (T < Cue::Narr5)
	{
		// One white ball in a spotlight, the hall dark round it.
		const FVector At = InHall(FVector(2600.0f, 0.0f, 12.0f));
		Ball->SetVisibility(true);
		Ball->SetRelativeLocation(At);
		Ball->SetRelativeRotation(FRotator(10.0f, T * 8.0f, 0.0f));
		Ball->SetRelativeScale3D(FVector(0.24f));
		const float K = EasyEase(Ramp(T, Cue::Narr4, Cue::Narr5));
		SetCameraAt(At + FVector(-190.0f + K * 50.0f, -90.0f, 26.0f), At + FVector(0.0f, 0.0f, 4.0f), 38.0f);
		if (USpotLightComponent* Lamp = Cast<USpotLightComponent>(Kept.Num() > 0 ? Kept.Last() : nullptr))
		{
			Lamp->SetRelativeLocation(At + FVector(0.0f, 0.0f, 900.0f));
			Lamp->SetRelativeRotation(FRotator(-90.0f, 0.0f, 0.0f));
			Lamp->SetIntensity(3000.0f);
		}
		Key->SetIntensity(0.2f);
	}
	else if (T < Cue::HeroBack)
	{
		// 今、君が立ち上がる！: the hero from the floor up to its face, the doors' light behind it.
		const float K = EasyEase(Ramp(T, Cue::Narr5, Cue::HeroBack));
		SetCameraAt(Pos + FVector(260.0f, 70.0f, FMath::Lerp(30.0f, 150.0f, K)), FMath::Lerp(Pos + FVector(0.0f, 0.0f, 60.0f), HeroHead, K), 42.0f);
		if (Hall)
		{
			Hall->SetDoors(1.0f);
		}
	}
	else if (T < Cue::HeroWalk)
	{
		// Its back, the hall ahead, the President far off on its dais.
		const float K = EasyEase(Ramp(T, Cue::HeroBack, Cue::HeroWalk));
		// (2026-11-30: it was cut by the picture's edge; further back and nearer the middle.)
		SetCameraAt(Pos + FVector(-560.0f + K * 120.0f, -55.0f, 165.0f), InHall(FVector(6200.0f, 0.0f, 380.0f)), 46.0f);
	}
	else if (T < Cue::Turn)
	{
		// Walking down the carpet: low, beside it, keeping pace.
		const float K = EasyEase(Ramp(T, Cue::HeroWalk, Cue::Turn));
		SetCameraAt(Pos + FVector(140.0f - K * 40.0f, -330.0f, 45.0f), Pos + FVector(90.0f, 0.0f, 115.0f), 44.0f, 3.0f);
	}
	else if (T < Cue::PresGlare)
	{
		// The soldiers' heads turning to it as one: along their line behind the columns.
		const float K = EasyEase(Ramp(T, Cue::Turn, Cue::PresGlare));
		// (2026-11-30: one soldier behind a column read as nothing; now down their row, from its far end inside the columns.)
		SetCameraAt(InHall(FVector(5300.0f - K * 120.0f, Hall30::GalleryY - 230.0f, 300.0f)), InHall(FVector(3200.0f, Hall30::GalleryY - 20.0f, 290.0f)), 38.0f, -4.0f);
		Shake = FMath::Max(Shake, Pulse(T, Cue::Turn, 0.2f) * 0.6f);
	}
	else if (T < Cue::Fist)
	{
		// The President from below, on its throne: its glasses glowing red.
		Pres->SetVisibility(true);
		const float K = EasyEase(Ramp(T, Cue::PresGlare, Cue::Fist));
		SetCameraAt(Head + FVector(-340.0f + K * 60.0f, 90.0f, -110.0f), Head, 38.0f, 5.0f);
		const float Glow = EasyEase(Ramp(T, Cue::PresGlare + 0.25f, Cue::PresGlare + 0.75f)) * (0.85f + 0.15f * FMath::Sin(T * 20.0f));
		const FVector Eyes = Head + FVector(-38.0f, 0.0f, -20.0f);
		RedFlare->SetVisibility(true);
		RedFlare->SetRelativeLocation(Eyes);
		RedFlare->SetRelativeScale3D(FVector(0.5f + Glow * 0.3f));
		Billboard(RedFlare);
		RedFlareMID->SetScalarParameterValue(TEXT("Intensity"), 7.0f * Glow);
		RedStreak->SetVisibility(true);
		RedStreak->SetRelativeLocation(Eyes);
		RedStreak->SetRelativeRotation(FRotationMatrix::MakeFromXZ(FVector(0.0f, 1.0f, 0.0f), FVector(-1.0f, 0.0f, 0.0f)).Rotator());
		RedStreak->SetRelativeScale3D(FVector(4.0f * Glow + 0.01f, 0.35f, 1.0f));
		RedStreakMID->SetScalarParameterValue(TEXT("Intensity"), 5.0f * Glow);
		if (Hall)
		{
			Hall->SetAlarm(0.6f * Glow);
		}
	}
	else if (T < Cue::HeroEyes)
	{
		// Its hand closing on the ball: close, the ball lighting up.
		const float K = EasyEase(Ramp(T, Cue::Fist, Cue::HeroEyes));
		// (The ball in the middle, the fingers closing over it.)
		const FVector Grip = Ball->GetRelativeLocation() * 0.7f + HeroHand * 0.3f;
		SetCameraAt(Grip + FVector(80.0f - K * 15.0f, 55.0f, 30.0f), Grip, 30.0f, -8.0f);
		PP.DepthOfFieldFstop = 2.0f;
		Flash = FMath::Max(Flash, Pulse(T, Cue::Fist, 0.12f) * 0.35f);
		Shake = FMath::Max(Shake, Pulse(T, Cue::Fist, 0.2f) * 0.7f);
	}
	else if (T < Cue::Yurusenai)
	{
		// Its eyes.
		const float K = EasyEase(Ramp(T, Cue::HeroEyes, Cue::Yurusenai));
		SetCameraAt(HeroHead + FVector(105.0f - K * 15.0f, 12.0f, -4.0f), HeroHead + FVector(0.0f, 0.0f, -6.0f), 30.0f);
		Flash = FMath::Max(Flash, Pulse(T, Cue::HeroEyes + 0.15f, 0.15f) * 0.25f);
	}
	else
	{
		// 許せない！ and the wind-up: the camera swinging round it, low; the throw at us.
		const float K = EasyEase(Ramp(T, Cue::Yurusenai, Cue::Throw - 0.12f));
		const float Ang = FMath::DegreesToRadians(FMath::Lerp(40.0f, 160.0f, K));
		// (2026-11-30, the user: more force in the throw.) Closing in as it winds up; a punch of the lens as the ball leaves.
		const float Close = EaseInOut(Ramp(T, Cue::Throw - 0.6f, Cue::Throw));
		const float Radius = FMath::Lerp(280.0f, 210.0f, Close);
		const FVector Around(FMath::Cos(Ang) * Radius, FMath::Sin(Ang) * Radius, FMath::Lerp(60.0f, 40.0f, Close));
		const float Punch = Pulse(T, Cue::Throw, 0.18f);
		const float ThrowFov = FMath::Lerp(46.0f, 38.0f, Close) - 10.0f * Punch;
		const float ThrowRoll = -6.0f - 6.0f * Punch;
		SetCameraAt(Pos + Around, Pos + FVector(0.0f, 0.0f, 130.0f), ThrowFov, ThrowRoll);
		Shake = FMath::Max(Shake, Pulse(T, Cue::Yurusenai, 0.4f) * 1.4f);
		Shake = FMath::Max(Shake, Punch * 2.4f);
		ThrowSplit = Pulse(T, Cue::Throw, 0.2f) * 1.6f;
		if (T >= Cue::Throw)
		{
			const FVector CamAt = Pos + Around;
			// (2026-11-30, the user: the flight felt odd and weak.) The camera stays put on the hero; the ball leaves the hand at
			// full speed (no slow start) and comes straight at the middle of the lens: it closes in exponentially, so it swells
			// at a steady, fast rate and is right on the glass by the cut (the next picture opens on it filling the frame).
			const FVector Lens = CamAt + (Pos + FVector(0.0f, 0.0f, 130.0f) - CamAt).GetSafeNormal() * 22.0f;
			const float Fly = Ramp(T, Cue::Throw, Cue::BallMacro);
			constexpr float Rate = 1.3f;
			const float Closing = (1.0f - FMath::Exp(-Rate * Fly)) / (1.0f - FMath::Exp(-Rate));
			// (From where the hand let it go: not dragged down with the hand's follow-through.)
			const FVector BallAt = FMath::Lerp(bThrowFrom ? ThrowFrom : HeroHand, Lens, Closing);
			Ball->SetRelativeLocation(BallAt);
			Ball->SetRelativeRotation(FRotator(T * 2400.0f, 0.0f, 0.0f));
			if (BallMID)
			{
				BallMID->SetScalarParameterValue(TEXT("Glow"), 2.0f);
			}
			// Its trail back to the hand, and a ring of air where it left it.
			Trail->SetVisibility(true);
			Trail->SetRelativeLocation((BallAt + HeroHand) * 0.5f);
			Trail->SetRelativeRotation(FRotationMatrix::MakeFromXZ(HeroHand - BallAt, CamAt - BallAt).Rotator());
			Trail->SetRelativeScale3D(FVector(FMath::Max(FVector::Dist(BallAt, HeroHand), 1.0f) / 100.0f * 1.2f, 0.45f, 1.0f));
			if (TrailMID)
			{
				TrailMID->SetScalarParameterValue(TEXT("Intensity"), 13.0f);
			}
			const float R = Ramp(T, Cue::Throw, Cue::Throw + 0.25f);
			Ring->SetVisibility(R < 1.0f);
			Ring->SetRelativeLocation(HeroHand);
			Ring->SetRelativeScale3D(FVector(4.0f));
			Billboard(Ring);
			if (RingMID)
			{
				RingMID->SetScalarParameterValue(TEXT("Ring"), FMath::Lerp(0.05f, 0.45f, EaseOut(R)));
				RingMID->SetScalarParameterValue(TEXT("Intensity"), 8.0f * (1.0f - R));
			}
		}
		Flash = FMath::Max(Flash, Pulse(T, Cue::Throw, 0.15f));
		Flash = FMath::Max(Flash, Ramp(T, Cue::BallMacro - 0.06f, Cue::BallMacro) * 0.9f);
	}
	if (!(T >= Cue::Flag && T < Cue::Narr4))
	{
		Flag->SetVisibility(false);
		FlagPole->SetVisibility(false);
	}
	if (!(T >= Cue::Globe && T < Cue::Army))
	{
		Globe->SetVisibility(false);
	}
	if (!(T >= Cue::Narr4 && T < Cue::Narr5))
	{
		if (USpotLightComponent* Lamp = Cast<USpotLightComponent>(Kept.Num() > 0 ? Kept.Last() : nullptr))
		{
			Lamp->SetIntensity(0.0f);
		}
	}
	if (T < Cue::Army || T >= Cue::Flag)
	{
		if (Hall && T >= Cue::Flag && T < Cue::Narr4)
		{
			Hall->ResetSoldiers();
		}
	}

	// The far wall (seen only past the globe): deep space.
	if (BackdropMID)
	{
		BackdropMID->SetVectorParameterValue(TEXT("ColA"), FLinearColor(0.02f, 0.03f, 0.08f));
		BackdropMID->SetVectorParameterValue(TEXT("ColB"), FLinearColor(0.0f, 0.0f, 0.005f));
		BackdropMID->SetScalarParameterValue(TEXT("Rays"), 0.0f);
		BackdropMID->SetScalarParameterValue(TEXT("Glow"), 0.2f);
	}
	if (Shake > 0.001f)
	{
		const float N1 = FMath::PerlinNoise1D(T * 31.0f) * Shake;
		const float N2 = FMath::PerlinNoise1D(T * 29.0f + 7.3f) * Shake;
		Camera->AddLocalOffset(FVector(0.0f, N1 * 4.0f, N2 * 4.0f));
		Camera->AddLocalRotation(FRotator(N2 * 1.2f, N1 * 1.2f, N1 * 2.0f));
	}
	if (PostMID)
	{
		PostMID->SetScalarParameterValue(TEXT("Flash"), Clamp01(Flash));
		PostMID->SetScalarParameterValue(TEXT("Amount"), 0.0f);
		PostMID->SetScalarParameterValue(TEXT("Split"), ThrowSplit);
		PostMID->SetScalarParameterValue(TEXT("Fade"), Fade);
	}
}

void AChaosImpactOpening::PoseDash(const float T)
{
	// One flight, following the ball from the hero's hand to the title: close on it in the dark, through a tunnel of light,
	// into the hall at its rose window (the seal), through the window as it bursts, on into the dark, everything drawn into
	// its light; a point of light in the silence; on the music's return that light is the title's first flash.
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	float Flash = 0.0f;
	float Split = 0.0f;
	float Shake = 0.0f;
	PP.DepthOfFieldFstop = 2.8f;
	PP.DepthOfFieldSensorWidth = 24.89f;
	PP.ColorSaturation = FVector4(1.0f, 1.0f, 1.0f, 1.0f);
	PP.ColorGain = FVector4(1.0f, 1.0f, 1.0f, 1.0f);
	Pres->SetVisibility(false);
	Hero->SetVisibility(false, true);
	Globe->SetVisibility(false);
	Flag->SetVisibility(false);
	FlagPole->SetVisibility(false);
	for (UStaticMeshComponent* C : Bars)
	{
		C->SetVisibility(false);
	}
	for (UStaticMeshComponent* C : Glass)
	{
		C->SetVisibility(false);
	}
	for (UStaticMeshComponent* C : Bokeh)
	{
		C->SetVisibility(false);
	}
	for (UStaticMeshComponent* C : Rays)
	{
		C->SetVisibility(false);
	}
	if (Word)
	{
		Word->SetVisibility(false);
	}
	if (RimLamp)
	{
		RimLamp->SetIntensity(0.0f);
	}
	Ball->SetVisibility(false);
	Trail->SetVisibility(false);
	Key->SetIntensity(3.0f);
	Key->SetLightColor(FLinearColor(1.0f, 0.93f, 0.85f));
	// (The sky light holds the hall's brightness: in the dark close-ups of the ball it is all but off.)
	Sky->SetIntensity(T < Cue::Tunnel ? 0.03f : 1.0f);
	FLinearColor ColA(0.02f, 0.04f, 0.14f), ColB(0.0f, 0.0f, 0.02f);
	float BallGlow = 0.9f;

	const FVector Rose = InHall(FVector(Hall30::FarWallX - 30.0f, 0.0f, Hall30::RoseZ));
	const FVector Approach = InHall(FVector(6250.0f, 0.0f, 2050.0f));
	// The flight through the window: the camera from close before it, through the hole, on into the dark beyond.
	const float Through = Cue::Shatter + 1.3f;
	const FVector Beyond = Rose + FVector(900.0f, 0.0f, 0.0f);
	PlaceHall(false);
	const bool bInHall = T >= Cue::House1 && T < Cue::Shatter + 0.65f;
	ShowHall(bInHall);
	if (Hall)
	{
		Hall->SetMasterLight(0.6f);
		Hall->SetAlarm(1.0f);
		Hall->SetRoseGlow(T < Cue::Shatter ? 1.6f : 0.0f);
	}

	// A sprite (glow material) set: where, how big, how bright, facing the camera.
	const auto Sprite = [this](UStaticMeshComponent* C, const FVector& At, const float Size, const float Bright)
	{
		C->SetVisibility(Bright > 0.001f);
		C->SetRelativeLocation(At);
		C->SetRelativeScale3D(FVector(Size));
		Billboard(C);
		if (UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(C->GetMaterial(0)))
		{
			MID->SetScalarParameterValue(TEXT("Intensity"), Bright);
		}
	};
	// A streak sprite lying along a direction, its face to the camera's side.
	const auto Streak = [this](UStaticMeshComponent* C, const FVector& From, const FVector& To, const float Width, const float Bright)
	{
		C->SetVisibility(Bright > 0.001f);
		const FVector Mid = (From + To) * 0.5f;
		C->SetRelativeLocation(Mid);
		const FVector ToCam = GetActorTransform().InverseTransformPosition(Camera->GetComponentLocation()) - Mid;
		C->SetRelativeRotation(FRotationMatrix::MakeFromXZ(To - From, ToCam).Rotator());
		C->SetRelativeScale3D(FVector(FVector::Dist(From, To) / 100.0f * 1.2f, Width, 1.0f));
		if (UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(C->GetMaterial(0)))
		{
			MID->SetScalarParameterValue(TEXT("Intensity"), Bright);
		}
	};
	const auto Bokehs = [&](const FVector& Center, const FVector& Ahead, const float Bright)
	{
		for (int32 I = 0; I < Bokeh.Num(); ++I)
		{
			const bool bNear = I >= 16;
			const FVector At = bNear
				? Center + Ahead * (-120.0f + Hash(I * 2.1f) * 220.0f) + FVector(0.0f, (Hash(I * 3.3f) - 0.5f) * 260.0f, (Hash(I * 4.7f) - 0.5f) * 150.0f)
					+ FVector(0.0f, FMath::Sin(T * 0.9f + I) * 12.0f, T * 6.0f * (Hash(I) - 0.3f))
				: Center + Ahead * (900.0f + Hash(I * 2.1f) * 900.0f) + FVector(0.0f, (Hash(I * 3.3f) - 0.5f) * 1700.0f, (Hash(I * 4.7f) - 0.5f) * 900.0f)
					+ FVector(0.0f, FMath::Sin(T * 0.6f + I) * 25.0f, FMath::Cos(T * 0.5f + I) * 20.0f);
			Sprite(Bokeh[I], At, bNear ? 0.06f + Hash(I * 5.9f) * 0.08f : 0.6f + Hash(I * 5.9f) * 1.4f, Bright * (bNear ? 0.8f : 0.6f + Hash(I * 6.1f) * 0.8f));
		}
	};

	if (T < Cue::SeamPass)
	{
		// The ball right up close in the dark: lit from behind (its rim and gold seam blazing), lights out of focus beyond.
		const float K = EasyEase(Ramp(T, Cue::BallMacro, Cue::SeamPass));
		Ball->SetVisibility(true);
		Ball->SetRelativeLocation(Void);
		Ball->SetRelativeScale3D(FVector(1.0f));
		Ball->SetRelativeRotation(FRotator(22.0f, 30.0f + T * 40.0f, T * 140.0f));
		const float Ang = FMath::DegreesToRadians(FMath::Lerp(-38.0f, -18.0f, K));
		// (2026-11-30, the user: the cut from the throw jumped.) From right on it, as the thrown ball reached the lens, back out.
		const float Away = FMath::Lerp(62.0f, 240.0f, EaseOut(Ramp(T, Cue::BallMacro, Cue::BallMacro + 0.45f)));
		const FVector Cam = Void + FVector(-FMath::Cos(Ang) * Away, FMath::Sin(Ang) * Away, (40.0f - K * 12.0f) * Away / 240.0f);
		SetCameraAt(Cam, Void + FVector(0.0f, 0.0f, 6.0f), 34.0f, -9.0f + K * 4.0f);
		PP.DepthOfFieldFstop = 1.4f;
		PP.DepthOfFieldSensorWidth = 36.0f;
		if (RimLamp)
		{
			const float Orbit = 0.6f + K * 1.4f;
			RimLamp->SetRelativeLocation(Void + FVector(FMath::Cos(Orbit) * 160.0f, FMath::Sin(Orbit) * 160.0f, 110.0f));
			RimLamp->SetIntensity(70.0f);
		}
		Key->SetIntensity(0.1f);
		Key->SetLightColor(FLinearColor(0.5f, 0.65f, 1.0f));
		BallGlow = 0.0f;
		Bokehs(Void, (Void - Cam).GetSafeNormal(), 2.5f);
		Flash = Pulse(T, Cue::BallMacro, 0.22f) * 0.9f;
		Shake = FMath::Max(Shake, Pulse(T, Cue::BallMacro, 0.3f) * 1.2f);
		// (2026-11-30, the user: more speed in the throw.) For its first moments, lines of light rushing past it, out from
		// behind it toward us, as if still flying at full speed.
		const float Rush = 1.0f - Ramp(T, Cue::BallMacro, Cue::BallMacro + 0.45f);
		if (Rush > 0.0f)
		{
			const FVector Toward = (Cam - Void).GetSafeNormal();
			const FVector Side = FVector::CrossProduct(Toward, FVector::UpVector).GetSafeNormal();
			const FVector Up = FVector::CrossProduct(Side, Toward);
			for (int32 I = 0; I < Rays.Num() && I < 10; ++I)
			{
				const float A = I * (UE_TWO_PI / 10.0f) + Hash(I * 3.7f) * 0.4f;
				const FVector Out = Side * FMath::Cos(A) + Up * FMath::Sin(A);
				const float Run = FMath::Frac((T - Cue::BallMacro) * 3.2f + Hash(I * 1.9f));
				const FVector From = Void - Toward * 80.0f + Out * (70.0f + 40.0f * Hash(I)) + Toward * (Run * 260.0f);
				Streak(Rays[I], From, From + Toward * 140.0f + Out * 30.0f, 0.05f + 0.04f * Hash(I * 2.3f), 4.0f * Rush * FMath::Sin(Run * PI));
			}
		}
	}
	else if (T < Cue::Tunnel)
	{
		// Its seam across the lens, a flare along it.
		const float K = EaseInOut(Ramp(T, Cue::SeamPass, Cue::Tunnel));
		Ball->SetVisibility(true);
		Ball->SetRelativeLocation(Void);
		Ball->SetRelativeScale3D(FVector(1.0f));
		Ball->SetRelativeRotation(FRotator(5.0f, 90.0f, 40.0f + K * 420.0f));
		// (Closer than before and lower, the ball turning fast: its gold seam sweeping across the picture.)
		const FVector Cam = Void + FVector(-170.0f, -40.0f + K * 80.0f, -20.0f);
		SetCameraAt(Cam, Void + FVector(0.0f, 10.0f - K * 20.0f, 4.0f), 36.0f, 6.0f);
		PP.DepthOfFieldFocalDistance = FVector::Dist(Cam, Void) - 45.0f;
		PP.DepthOfFieldFstop = 2.8f;
		if (RimLamp)
		{
			RimLamp->SetRelativeLocation(Void + FVector(120.0f, -120.0f, 90.0f));
			RimLamp->SetIntensity(70.0f);
		}
		Key->SetIntensity(0.1f);
		Key->SetLightColor(FLinearColor(0.5f, 0.65f, 1.0f));
		BallGlow = 0.0f;
		Bokehs(Void, (Void - Cam).GetSafeNormal(), 2.0f);
		const float Glint = FMath::Sin(Ramp(T, Cue::SeamPass + 0.1f, Cue::SeamPass + 0.4f) * PI);
		if (Rays.Num() > 0)
		{
			// (On the ball's near surface, where the seam is: a thin flare along it.)
			const FVector Mid = Cam + (Void - Cam).GetSafeNormal() * (FVector::Dist(Cam, Void) - 55.0f);
			Streak(Rays[0], Mid + FVector(0.0f, -260.0f, 10.0f), Mid + FVector(0.0f, 260.0f, -10.0f), 0.08f, 2.5f * Glint);
		}
	}
	else if (T < Cue::House1)
	{
		// The tunnel: red light slats on its walls, white and red rods streaming by; the ball ahead with its trail; the words.
		const float Run = (T - Cue::Tunnel) * TunnelSpeed;
		const FVector Cam = TunnelAt + FVector(Run, 0.0f, 0.0f);
		const float Punch = FMath::Max3(Pulse(T, Cue::WordThe, 0.18f), Pulse(T, Cue::WordWhiteBall, 0.18f), Pulse(T, Cue::WordRevolution, 0.18f));
		SetCameraAt(Cam, Cam + FVector(1000.0f, 0.0f, 0.0f), 72.0f - 12.0f * Punch, FMath::Sin(T * 2.6f) * 8.0f);
		constexpr float Span = 2400.0f;
		for (int32 I = 0; I < Bars.Num(); ++I)
		{
			const float Depth = FMath::Fmod(Hash(I + 3.0f) * Span - Run * (I % 2 == 0 ? 1.0f : 1.15f) + Span * 8.0f, Span) - 200.0f;
			Bars[I]->SetVisibility(true);
			if (I < Bars.Num() / 2)
			{
				// Rods.
				const float Ang = (I % 14) * (UE_TWO_PI / 14.0f) + Hash(I * 1.7f) * 0.2f;
				Bars[I]->SetRelativeLocation(Cam + FVector(Depth, FMath::Cos(Ang) * 300.0f, FMath::Sin(Ang) * 190.0f));
				Bars[I]->SetRelativeRotation(FRotator::ZeroRotator);
				Bars[I]->SetRelativeScale3D(FVector(3.6f + Hash(I * 2.3f) * 3.0f, 0.045f, 0.045f));
			}
			else
			{
				// Slats on the walls, floor and ceiling.
				const int32 Wall = I % 4;
				const float Along = (Hash(I * 4.1f) - 0.5f) * (Wall < 2 ? 300.0f : 520.0f);
				const FVector Off = Wall == 0 ? FVector(0.0f, -420.0f, Along) : Wall == 1 ? FVector(0.0f, 420.0f, Along)
					: Wall == 2 ? FVector(0.0f, Along, -260.0f) : FVector(0.0f, Along, 260.0f);
				Bars[I]->SetRelativeLocation(Cam + FVector(Depth, 0.0f, 0.0f) + Off);
				Bars[I]->SetRelativeRotation(FRotator::ZeroRotator);
				Bars[I]->SetRelativeScale3D(Wall < 2 ? FVector(5.0f, 0.02f, 0.55f) : FVector(5.0f, 0.55f, 0.02f));
			}
		}
		Ball->SetVisibility(true);
		const FVector BallAt = Cam + FVector(650.0f, 40.0f * FMath::Sin(T * 6.0f), 28.0f * FMath::Cos(T * 4.5f));
		Ball->SetRelativeLocation(BallAt);
		Ball->SetRelativeScale3D(FVector(0.45f));
		Ball->SetRelativeRotation(FRotator(0.0f, 0.0f, T * 800.0f));
		BallGlow = 1.6f;
		Streak(Trail, BallAt, BallAt + FVector(-520.0f, -40.0f * FMath::Sin(T * 6.0f - 1.0f), 0.0f), 0.35f, 7.0f);
		const float WordT[3] = {Cue::WordThe, Cue::WordWhiteBall, Cue::WordRevolution};
		for (int32 W = 2; W >= 0; --W)
		{
			if (Word && T >= WordT[W] - 0.04f)
			{
				const float At = (WordT[W] - Cue::Tunnel) * TunnelSpeed + 620.0f;
				if (Run < At + 20.0f)
				{
					const float Mid = (WordU[W].X + WordU[W].Y) * 0.5f;
					const float Scale = 3.6f * (1.0f + 0.12f * (1.0f - EaseOut(Ramp(T, WordT[W], WordT[W] + 0.12f))));
					const float Shift = (Mid - EnglishU) * ChaosImpactOpeningLogo::SubWidth * Scale;
					Word->SetVisibility(true);
					Word->SetRelativeScale3D(FVector(Scale));
					Word->SetRelativeRotation(FMatrix(FVector(0.0f, 1.0f, 0.0f), FVector(0.0f, 0.0f, -1.0f), FVector(-1.0f, 0.0f, 0.0f), FVector::ZeroVector).Rotator());
					Word->SetRelativeLocation(TunnelAt + FVector(At, -Shift, 0.0f));
					for (UMaterialInstanceDynamic* MID : WordMIDs)
					{
						if (MID)
						{
							MID->SetScalarParameterValue(TEXT("RevealMin"), WordU[W].X);
							MID->SetScalarParameterValue(TEXT("RevealMax"), WordU[W].Y);
							MID->SetScalarParameterValue(TEXT("Emissive"), 1.6f + 3.0f * Pulse(T, WordT[W], 0.15f));
							const FVector WordWorld = GetActorTransform().TransformPosition(TunnelAt);
							const float Base = (WordWorld.Y + WordWorld.Z * 0.55f) / 100.0f;
							MID->SetScalarParameterValue(TEXT("GlintPos"), Base + FMath::Lerp(-4.0f, 4.0f, Ramp(T, WordT[W], WordT[W] + 0.25f)));
							MID->SetScalarParameterValue(TEXT("GlintWidth"), 0.5f);
							MID->SetScalarParameterValue(TEXT("GlintGain"), 2.0f);
						}
					}
					Flash = FMath::Max(Flash, Pulse(T, WordT[W], 0.08f) * 0.35f);
					Shake = FMath::Max(Shake, Pulse(T, WordT[W], 0.12f) * 0.6f);
					break;
				}
			}
		}
		ColA = FLinearColor(0.55f, 0.01f, 0.07f);
		ColB = FLinearColor(0.03f, 0.0f, 0.005f);
		Split = 0.7f;
		Flash = FMath::Max(Flash, Pulse(T, Cue::Tunnel, 0.12f) * 0.55f);
	}
	else if (T < Cue::Shatter)
	{
		// The hall, red, three steps closer to its rose window (its seal), the ball streaking in at it.
		const float Step = T < Cue::House2 ? Cue::House1 : (T < Cue::House3 ? Cue::House2 : Cue::House3);
		const FVector From = T < Cue::House2 ? InHall(FVector(1700.0f, 0.0f, 950.0f)) : (T < Cue::House3 ? InHall(FVector(3900.0f, 0.0f, 1500.0f)) : Approach + FVector(-500.0f, 0.0f, -60.0f));
		const float StepEnd = T < Cue::House2 ? Cue::House2 : (T < Cue::House3 ? Cue::House3 : Cue::Shatter);
		const FVector Cam = From + (Rose - From).GetSafeNormal() * (260.0f * EaseOut(Ramp(T, Step, StepEnd)) + 40.0f * (T - Step));
		SetCameraAt(Cam, Rose, (T < Cue::House3 ? 54.0f : 44.0f) - 8.0f * Pulse(T, Step, 0.15f), 0.0f);
		Flash = FMath::Max(Flash, Pulse(T, Step, 0.08f) * 0.4f);
		Shake = FMath::Max(Shake, Pulse(T, Step, 0.15f) * 0.9f);
		Split = Pulse(T, Step, 0.15f) * 1.5f;
		// Dust in the light, the chandeliers wavering.
		Bokehs(Cam, (Rose - Cam).GetSafeNormal(), 1.2f);
		for (int32 I = 0; I < 16; ++I)
		{
			Bokeh[I]->SetVisibility(false);
		}
		if (Hall)
		{
			Hall->SetChandelier(-1, 0.75f + 0.25f * FMath::PerlinNoise1D(T * 9.0f));
		}
		// Light through the window.
		for (int32 I = 0; I < 6 && I < Rays.Num(); ++I)
		{
			const float A = (I - 2.5f) * 0.22f;
			Streak(Rays[I], Rose, Rose + FVector(-2600.0f, FMath::Sin(A) * 1600.0f, -900.0f - FMath::Cos(A) * 200.0f), 2.5f, 0.35f);
		}
		if (T >= Cue::House3)
		{
			const float K = EaseInOut(Ramp(T, Cue::House3, Cue::Shatter));
			const FVector BallAt = FMath::Lerp(Cam + FVector(120.0f, -60.0f, -70.0f), Rose, K);
			Ball->SetVisibility(true);
			Ball->SetRelativeLocation(BallAt);
			Ball->SetRelativeScale3D(FVector(0.35f));
			BallGlow = 2.0f;
			Streak(Trail, BallAt, FMath::Lerp(BallAt, Cam, 0.55f), 0.3f, 6.0f);
		}
	}
	else if (T < Cue::Silence)
	{
		// The window bursts: its glass flying at us in slow motion, light pouring through; the camera on through the hole
		// after the ball, into the dark; then everything spinning into the ball's light.
		const float Age = T - Cue::Shatter;
		const float Slow = Age < 0.45f ? Age * 0.25f : 0.1125f + (Age - 0.45f) * 0.6f;
		const float Go = Ramp(T, Cue::Shatter, Through);
		const FVector Cam = FMath::Lerp(Approach, Beyond, Go * Go * (3.0f - 2.0f * Go) * 0.85f + Go * Go * Go * 0.15f);
		const float Swirl = EaseInOut(Ramp(T, Cue::Collapse, Cue::Silence - 0.1f));
		const FVector Light = Beyond + FVector(700.0f, 0.0f, 0.0f) + FVector(Swirl * -250.0f, 0.0f, 0.0f);
		SetCameraAt(Cam, T < Through ? Rose + FVector(400.0f, 0.0f, 0.0f) : Light, 58.0f - Swirl * 10.0f, Swirl * 35.0f + FMath::Sin(Age * 3.0f) * 4.0f);
		for (int32 I = 0; I < Glass.Num(); ++I)
		{
			const float A = Hash(I * 3.1f) * UE_TWO_PI;
			const float R = FMath::Sqrt(Hash(I * 5.7f));
			const FVector Start = Rose + FVector(0.0f, FMath::Cos(A) * R * 700.0f, FMath::Sin(A) * R * 700.0f);
			const FVector Dir = FVector(-1.0f, FMath::Cos(A) * (0.15f + R * 0.6f), FMath::Sin(A) * (0.15f + R * 0.6f)).GetSafeNormal();
			FVector At = Start + Dir * Slow * (1400.0f + Hash(I) * 1600.0f);
			// Drawn in: round and round, ever closer to the light.
			const float Ang = A + Swirl * (5.0f + Hash(I * 8.3f) * 3.0f);
			const float Rad = (150.0f + R * 650.0f) * (1.0f - Swirl);
			const FVector Round = Light + FVector(-Hash(I * 9.1f) * 300.0f * (1.0f - Swirl), FMath::Cos(Ang) * Rad, FMath::Sin(Ang) * Rad * 0.7f);
			At = FMath::Lerp(At, Round, EaseInOut(Ramp(T, Cue::Shard3, Cue::Collapse + 0.4f)));
			Glass[I]->SetVisibility(Swirl < 0.97f);
			Glass[I]->SetRelativeLocation(At);
			Glass[I]->SetRelativeRotation(FRotator(Slow * 900.0f * Hash(I + 1.0f) + Swirl * 400.0f, Slow * 600.0f + A * 57.0f, Slow * 1200.0f * Hash(I + 2.0f)));
			Glass[I]->SetRelativeScale3D(FVector(0.12f + Hash(I * 7.0f) * 0.38f) * (1.0f - Swirl * 0.7f));
			if (GlassMIDs[I])
			{
				GlassMIDs[I]->SetScalarParameterValue(TEXT("Intensity"), (1.4f + Pulse(T, Cue::Shatter, 0.4f) * 2.5f) * (1.0f - Swirl * 0.5f));
			}
		}
		// Light pouring through the hole, then rays drawn into the ball's light.
		for (int32 I = 0; I < Rays.Num(); ++I)
		{
			const float A = I * (UE_TWO_PI / Rays.Num()) + Hash(I * 2.7f) * 0.3f;
			if (T < Through)
			{
				const float V = Pulse(T, Cue::Shatter, 0.7f);
				Streak(Rays[I], Rose, Rose + FVector(-300.0f, FMath::Cos(A) * 1400.0f, FMath::Sin(A) * 1400.0f), 1.5f, 5.0f * V);
			}
			else
			{
				const float L = 1500.0f * (1.0f - Swirl) + 60.0f;
				const FVector Out = Light + FVector(0.0f, FMath::Cos(A + Swirl * 2.0f) * L, FMath::Sin(A + Swirl * 2.0f) * L * 0.7f);
				Streak(Rays[I], Out, FMath::Lerp(Out, Light, 0.6f), 0.08f + 0.08f * Hash(I * 1.3f), 3.5f * Ramp(T, Cue::Collapse - 0.2f, Cue::Collapse + 0.3f));
			}
		}
		// The ball: through the hole ahead of us, then the light everything goes into.
		Ball->SetVisibility(true);
		const FVector BallAt = T < Through ? FMath::Lerp(Rose, Light, EaseOut(Ramp(T, Cue::Shatter, Through))) : Light;
		Ball->SetRelativeLocation(BallAt);
		Ball->SetRelativeScale3D(FVector(FMath::Lerp(0.35f, 0.06f, Swirl)));
		BallGlow = FMath::Lerp(2.5f, 9.0f, Swirl);
		if (Twinkles.Num() > 0)
		{
			const float Beat = FMath::Pow(FMath::Abs(FMath::Sin((T - Cue::Collapse) * PI / ChaosImpactOpeningCues::Beat)), 8.0f);
			Sprite(Twinkles[0], BallAt + FVector(-30.0f, 0.0f, 0.0f), FMath::Lerp(2.5f, 1.2f, Swirl) * (1.0f + 0.25f * Beat * Swirl), (T < Through ? 2.0f : 4.0f) * (0.6f + Swirl));
		}
		if (T >= Cue::Collapse - 0.2f)
		{
			// Sparks spiralling in.
			for (int32 I = 0; I < Bokeh.Num(); ++I)
			{
				const float A = Hash(I * 4.4f) * UE_TWO_PI + Swirl * (6.0f + Hash(I) * 4.0f);
				const float Rad = (90.0f + Hash(I * 6.6f) * 520.0f) * (1.0f - Swirl);
				Sprite(Bokeh[I], Light + FVector(-60.0f * Hash(I * 7.7f), FMath::Cos(A) * Rad, FMath::Sin(A) * Rad * 0.7f), 0.05f + 0.06f * Hash(I * 8.8f),
					4.0f * Ramp(T, Cue::Collapse - 0.2f, Cue::Collapse + 0.2f) * (1.0f - Swirl * 0.6f));
			}
		}
		Flash = FMath::Max(Flash, Pulse(T, Cue::Shatter, 0.3f) * 0.95f);
		Flash = FMath::Max(Flash, Pulse(T, Through - 0.05f, 0.15f) * 0.5f);
		Shake = FMath::Max(Shake, Pulse(T, Cue::Shatter, 0.45f) * 1.6f);
		Split = Pulse(T, Cue::Shatter, 0.4f) * 2.0f;
		// (2026-11-30: the red to blue was a jump at the hole; now one slow change through it.)
		ColA = FMath::Lerp(FLinearColor(0.08f, 0.0f, 0.02f), FLinearColor(0.015f, 0.02f, 0.06f), EaseInOut(Ramp(T, Cue::Shatter + 0.55f, Through + 0.3f)));
		// (The hall goes from under us in a burst of white, not a blink.)
		Flash = FMath::Max(Flash, FMath::Max(0.0f, 1.0f - FMath::Abs(T - (Cue::Shatter + 0.65f)) / 0.14f) * 0.85f);
		ColB = FLinearColor(0.0f, 0.0f, 0.0f);
		// The dark at the end, as the music dies.
		const float Dim = Ramp(T, Cue::Collapse + 0.5f, Cue::Silence);
		ColA = ColA * (1.0f - Dim);
	}
	else
	{
		// The silence: black, one point of light.
		const FVector Cam = Void;
		SetCameraAt(Cam, Cam + FVector(600.0f, 0.0f, 0.0f), 50.0f);
		Ball->SetVisibility(true);
		Ball->SetRelativeLocation(Cam + FVector(600.0f, 0.0f, 0.0f));
		Ball->SetRelativeScale3D(FVector(0.03f));
		BallGlow = 12.0f;
		if (Twinkles.Num() > 0)
		{
			Sprite(Twinkles[0], Cam + FVector(580.0f, 0.0f, 0.0f), 0.9f + 0.2f * FMath::Sin(T * 30.0f), 3.0f);
		}
		ColA = FLinearColor(0.0f, 0.0f, 0.0f);
		ColB = FLinearColor(0.0f, 0.0f, 0.0f);
	}

	if (BallMID)
	{
		BallMID->SetScalarParameterValue(TEXT("Glow"), BallGlow);
	}
	if (BackdropMID)
	{
		BackdropMID->SetVectorParameterValue(TEXT("ColA"), ColA);
		BackdropMID->SetVectorParameterValue(TEXT("ColB"), ColB);
		BackdropMID->SetScalarParameterValue(TEXT("Rays"), 0.0f);
		BackdropMID->SetScalarParameterValue(TEXT("Glow"), 0.3f);
	}
	PP.SceneFringeIntensity = Split;
	if (Shake > 0.001f)
	{
		const float N1 = FMath::PerlinNoise1D(T * 31.0f) * Shake;
		const float N2 = FMath::PerlinNoise1D(T * 29.0f + 7.3f) * Shake;
		Camera->AddLocalOffset(FVector(0.0f, N1 * 4.0f, N2 * 4.0f));
		Camera->AddLocalRotation(FRotator(N2 * 1.2f, N1 * 1.2f, N1 * 2.0f));
	}
	if (PostMID)
	{
		PostMID->SetScalarParameterValue(TEXT("Flash"), Clamp01(Flash));
		PostMID->SetScalarParameterValue(TEXT("Amount"), 0.0f);
		PostMID->SetScalarParameterValue(TEXT("Seed"), FMath::FloorToFloat(T * 24.0f));
		PostMID->SetScalarParameterValue(TEXT("Split"), Split);
		PostMID->SetScalarParameterValue(TEXT("Fade"), 0.0f);
	}
}

void AChaosImpactOpening::PaintWords(const FGeometry& Geometry, FSlateWindowElementList& Elements, const int32 Layer) const
{
	using ChaosImpactPaint::FPainter;
	using ChaosImpactPaint::HudFit;
	using ChaosImpactPaint::ETextAlign;
	const FLinearColor Edge = ChaosImpactPaint::Navy;
	const float T = StoryTime;
	if (!bCapture && Still < 0.0f && !bPoster && T >= 0.6f && !bFinished)
	{
		// How to skip: small, at the foot's right, in the words of what is being used.
		const FVector2D Full = Geometry.GetLocalSize();
		const float K = FMath::Min(Full.X / 1600.0f, Full.Y / 900.0f);
		const FGeometry Corner = Geometry.MakeChild(FVector2f(1600.0f, 900.0f),
			FSlateLayoutTransform(K, FVector2f((Full.X - 1600.0f * K) * 0.5f, (Full.Y - 900.0f * K) * 0.5f)));
		const FString Hint = UChaosImpactMenuWidget::IsPhoneBuild() ? FString(TEXT("タップでスキップ"))
			: ChaosImpactHints::Text(UGameplayStatics::GetPlayerController(this, 0), TEXT("{Confirm}：スキップ"));
		ChaosImpactPaint::FPainter{Corner, Elements, Layer + 3, 0.75f * Clamp01((T - 0.6f) / 0.4f)}.Text(Hint, 1568.0f, 852.0f,
			ChaosImpactPaint::HudFit(Hint, 20.0f, 360.0f, TEXT("Bold")), FLinearColor(1.0f, 1.0f, 1.0f), ChaosImpactPaint::ETextAlign::Right,
			TEXT("Bold"), 3.0f, ChaosImpactPaint::Navy);
	}
	if (T < 0.0f || T >= Cue::BallMacro)
	{
		return;
	}
	// A 1600 x 900 picture, fitted.
	const FVector2D Size = Geometry.GetLocalSize();
	const float Scale = FMath::Min(Size.X / 1600.0f, Size.Y / 900.0f);
	const FGeometry Plan = Geometry.MakeChild(FVector2f(1600.0f, 900.0f),
		FSlateLayoutTransform(Scale, FVector2f((Size.X - 1600.0f * Scale) * 0.5f, (Size.Y - 900.0f * Scale) * 0.5f)));
	const auto Shown = [T](const float From, const float To)
	{
		return Clamp01((T - From) / 0.12f) * Clamp01((To - T) / 0.12f);
	};
	const auto Pop = [T](const float From) { return 1.0f + 0.22f * (1.0f - EaseOut((T - From) / 0.2f)); };
	const FLinearColor White(1.0f, 1.0f, 1.0f);
	const FLinearColor GoldText(1.0f, 0.82f, 0.42f);

	// Everything at the foot of the picture, as subtitles: the speaker's name small above its line; the narration a size up.
	constexpr float Base = 780.0f;
	if (const float A = Shown(Cue::Line1, Cue::Narr1 - 0.1f); A > 0.0f)
	{
		const FPainter P{Plan, Elements, Layer, A};
		P.Text(TEXT("ドッチ・ボール大統領"), 800.0f, Base - 44.0f, 22.0f, GoldText, ETextAlign::Center, TEXT("Bold"), 3.0f, Edge);
		const FString Line = T < Cue::Line2 ? TEXT("「「避球」と書いて") : TEXT("「「避球」と書いて「カオスインパクト」と読ませたい…」");
		P.Text(Line, 800.0f, Base - 10.0f, HudFit(Line, 42.0f, 1400.0f, TEXT("Bold")), White, ETextAlign::Center, TEXT("Bold"), 4.0f, Edge);
	}
	struct FLine
	{
		float From, To, Size;
		const TCHAR* Text;
		FLinearColor Color;
	};
	const FLine Lines[] = {
		{Cue::Narr1, Cue::Narr2 - 0.05f, 56.0f, TEXT("西暦300X年"), White},
		{Cue::Narr2, Cue::Narr3 - 0.05f, 56.0f, TEXT("デットボール合衆国大統領 ドッチ・ボールが"), White},
		{Cue::Narr3, Cue::Globe + 0.6f, 60.0f, TEXT("世界征服を宣言した"), FLinearColor(1.0f, 0.3f, 0.26f)},
		{Cue::Narr4, Cue::Narr5 - 0.05f, 56.0f, TEXT("世界の平和とボールを守るため"), White},
		{Cue::Narr5, Cue::HeroBack + 0.3f, 60.0f, TEXT("今、君が立ち上がる！"), GoldText},
	};
	for (const FLine& L : Lines)
	{
		if (const float A = Shown(L.From, L.To); A > 0.0f)
		{
			const FPainter P{Plan, Elements, Layer, A};
			const float S = HudFit(L.Text, L.Size * (1.0f + 0.08f * (Pop(L.From) - 1.0f) / 0.22f), 1440.0f);
			P.Text(L.Text, 800.0f, Base - S * 0.55f, S, L.Color, ETextAlign::Center, TEXT("Black"), FMath::Max(4.0f, S * 0.07f), Edge);
		}
	}
	// 許せない！: the hero's line, larger, jolting, red-edged, still at the foot.
	if (const float A = Shown(Cue::Yurusenai, Cue::Throw); A > 0.0f)
	{
		const float Jolt = Pulse(T, Cue::Yurusenai, 0.35f);
		const float JX = FMath::PerlinNoise1D(T * 40.0f) * 10.0f * Jolt;
		const float JY = FMath::PerlinNoise1D(T * 37.0f + 3.0f) * 6.0f * Jolt;
		const float S = 92.0f * (1.0f + 0.25f * (1.0f - EaseOut((T - Cue::Yurusenai) / 0.15f)));
		const FPainter P{Plan, Elements, Layer, A};
		P.Text(TEXT("ヒーロー"), 800.0f, Base - S * 0.55f - 34.0f, 22.0f, GoldText, ETextAlign::Center, TEXT("Bold"), 3.0f, Edge);
		P.Text(TEXT("許せない！"), 800.0f + JX + 5.0f, Base - S * 0.55f + JY + 6.0f, S, FLinearColor(0.45f, 0.0f, 0.02f), ETextAlign::Center, TEXT("BlackItalic"), 7.0f, FLinearColor(0.3f, 0.0f, 0.0f));
		FPainter{Plan, Elements, Layer + 1, A}.Text(TEXT("許せない！"), 800.0f + JX, Base - S * 0.55f + JY, S, White, ETextAlign::Center, TEXT("BlackItalic"), 7.0f, FLinearColor(0.9f, 0.08f, 0.1f));
	}
}

int32 UChaosImpactOpeningWords::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, const int32 LayerId, const FWidgetStyle& InWidgetStyle, const bool bParentEnabled) const
{
	const int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	if (const AChaosImpactOpening* M = Movie.Get())
	{
		M->PaintWords(AllottedGeometry, OutDrawElements, Layer + 1);
	}
	return Layer + 4;
}

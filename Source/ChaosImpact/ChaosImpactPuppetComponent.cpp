#include "ChaosImpactPuppetComponent.h"
#include "ChaosImpactMyChara.h"
#include "Animation/AnimSequenceBase.h"

#include "ChaosImpact.h"
#include "ChaosImpactCharacterRoster.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "AnimationRuntime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/Material.h"

namespace
{
	// The source skeleton is the template mannequin; the model's own joints come from its Maya rig.
	const TCHAR* const SourceArmJoints[2][3] = {{TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l")},
		{TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r")}};
	const TCHAR* const SourceLegJoints[2][3] = {{TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l")},
		{TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r")}};
	const TCHAR* const ModelArmJoints[3] = {TEXT("Arm"), TEXT("ForeArm"), TEXT("Hand")};
	const TCHAR* const ModelLegJoints[3] = {TEXT("UpLeg"), TEXT("Leg"), TEXT("Foot")};
	/** From the hand joint to the middle of the palm, along the forearm, in model units. */
	constexpr float PalmDistance = 9.0f;

	/** Skinned models: the HumanIK joints that follow the template mannequin's, parents first. */
	struct FBoneMatch
	{
		const TCHAR* Model;
		const TCHAR* Source;
	};
	const FBoneMatch SkinnedBodyBones[] = {
		{TEXT("Character1_Hips"), TEXT("pelvis")},
		{TEXT("Character1_Spine"), TEXT("spine_01")},
		{TEXT("Character1_Spine1"), TEXT("spine_03")},
		{TEXT("Character1_Spine2"), TEXT("spine_05")},
		{TEXT("Character1_Neck"), TEXT("neck_01")},
		{TEXT("Character1_Head"), TEXT("head")},
		{TEXT("Character1_LeftShoulder"), TEXT("clavicle_l")},
		{TEXT("Character1_RightShoulder"), TEXT("clavicle_r")},
	};

	/** Kind is SM, SK, M or T; Part completes the name after the character's prefix. */
	FString AssetPath(const int32 CharacterIndex, const TCHAR* Kind, const TCHAR* Part)
	{
		const FChaosImpactCharacterInfo& Info = ChaosImpactRoster::Get(CharacterIndex);
		const FString Name = FCString::Strcmp(Kind, TEXT("M")) == 0 ? FString::Printf(TEXT("M_CI_%s"), Info.AssetPrefix)
			: *Part == 0 ? FString::Printf(TEXT("%s_%s"), Kind, Info.AssetPrefix)
			: FString::Printf(TEXT("%s_%s_%s"), Kind, Info.AssetPrefix, Part);
		return FString::Printf(TEXT("%s/%s.%s"), Info.AssetFolder, *Name, *Name);
	}
}

UChaosImpactPuppetComponent::UChaosImpactPuppetComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// After the source skeleton has finished animating this frame.
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	bAutoActivate = true;
}

UPoseableMeshComponent* UChaosImpactPuppetComponent::CreateLimb(const TCHAR* AssetName)
{
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *AssetPath(CharacterIndex, TEXT("SK"), AssetName));
	if (!Mesh || !GetOwner())
	{
		UE_LOG(LogChaosImpact, Warning, TEXT("Character model: missing limb %s"), AssetName);
		return nullptr;
	}
	UPoseableMeshComponent* Limb = CreatePoseable(Mesh);
	for (int32 Slot = 0; Slot < Limb->GetNumMaterials(); ++Slot)
	{
		Limb->SetMaterial(Slot, Material);
	}
	return Limb;
}

UPoseableMeshComponent* UChaosImpactPuppetComponent::CreatePoseable(USkeletalMesh* Mesh)
{
	UPoseableMeshComponent* Limb = NewObject<UPoseableMeshComponent>(GetOwner());
	Limb->SetupAttachment(this);
	Limb->SetSkinnedAssetAndUpdate(Mesh);
	Limb->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Limb->SetGenerateOverlapEvents(false);
	Limb->RegisterComponent();
	return Limb;
}

FVector UChaosImpactPuppetComponent::SourceLocation(const int32 BoneIndex) const
{
	const TArray<FTransform>& Pose = Source->GetComponentSpaceTransforms();
	if (!Pose.IsValidIndex(BoneIndex))
	{
		return FVector::ZeroVector;
	}
	return GetComponentTransform().InverseTransformPosition(
		Source->GetComponentTransform().TransformPosition(Pose[BoneIndex].GetLocation()));
}

FVector UChaosImpactPuppetComponent::SourceReferenceLocation(const int32 BoneIndex) const
{
	const USkinnedAsset* Asset = Source ? Source->GetSkinnedAsset() : nullptr;
	if (!Asset || BoneIndex == INDEX_NONE)
	{
		return FVector::ZeroVector;
	}
	const FTransform Reference = FAnimationRuntime::GetComponentSpaceTransformRefPose(Asset->GetRefSkeleton(), BoneIndex);
	return GetComponentTransform().InverseTransformPosition(
		Source->GetComponentTransform().TransformPosition(Reference.GetLocation()));
}

FQuat UChaosImpactPuppetComponent::SourceRotation(const int32 BoneIndex) const
{
	const TArray<FTransform>& Pose = Source->GetComponentSpaceTransforms();
	if (!Pose.IsValidIndex(BoneIndex))
	{
		return FQuat::Identity;
	}
	return GetComponentQuat().Inverse() * Source->GetComponentQuat() * Pose[BoneIndex].GetRotation();
}

FQuat UChaosImpactPuppetComponent::SourceReferenceRotation(const int32 BoneIndex) const
{
	const USkinnedAsset* Asset = Source ? Source->GetSkinnedAsset() : nullptr;
	if (!Asset || BoneIndex == INDEX_NONE)
	{
		return FQuat::Identity;
	}
	return GetComponentQuat().Inverse() * Source->GetComponentQuat()
		* FAnimationRuntime::GetComponentSpaceTransformRefPose(Asset->GetRefSkeleton(), BoneIndex).GetRotation();
}

bool UChaosImpactPuppetComponent::SetUpChain(FLimbChain& Chain, UPoseableMeshComponent* Limb, const TCHAR* JointPrefix,
	const bool bArm, const bool bLeft)
{
	if (!Limb)
	{
		return false;
	}
	for (int32 Joint = 0; Joint < 3; ++Joint)
	{
		Chain.Joints[Joint] = FName(FString::Printf(TEXT("Character1_%s%s"), JointPrefix,
			bArm ? ModelArmJoints[Joint] : ModelLegJoints[Joint]));
		if (Limb->GetBoneIndex(Chain.Joints[Joint]) == INDEX_NONE)
		{
			UE_LOG(LogChaosImpact, Warning, TEXT("Character model: joint %s not found"), *Chain.Joints[Joint].ToString());
			return false;
		}
		Chain.Reference[Joint] = Limb->GetBoneTransformByName(Chain.Joints[Joint], EBoneSpaces::ComponentSpace);
		const FName SourceName = bArm ? SourceArmJoints[bLeft ? 0 : 1][Joint] : SourceLegJoints[bLeft ? 0 : 1][Joint];
		Chain.SourceJoints[Joint] = Source->GetBoneIndex(SourceName);
		if (Chain.SourceJoints[Joint] == INDEX_NONE)
		{
			UE_LOG(LogChaosImpact, Warning, TEXT("Character model: source bone %s not found"), *SourceName.ToString());
			return false;
		}
	}
	Chain.UpperLength = FVector::Dist(Chain.Reference[0].GetLocation(), Chain.Reference[1].GetLocation());
	Chain.LowerLength = FVector::Dist(Chain.Reference[1].GetLocation(), Chain.Reference[2].GetLocation());
	const float SourceLength = FVector::Dist(SourceReferenceLocation(Chain.SourceJoints[0]), SourceReferenceLocation(Chain.SourceJoints[1]))
		+ FVector::Dist(SourceReferenceLocation(Chain.SourceJoints[1]), SourceReferenceLocation(Chain.SourceJoints[2]));
	Chain.LengthRatio = SourceLength > 1.0f ? (Chain.UpperLength + Chain.LowerLength) / SourceLength : 1.0f;
	return Chain.UpperLength > 1.0f && Chain.LowerLength > 1.0f;
}

bool UChaosImpactPuppetComponent::Initialize(USkeletalMeshComponent* InSource, const int32 InCharacterIndex)
{
	bReady = false;
	Source = InSource;
	CharacterIndex = ChaosImpactRoster::ClampIndex(InCharacterIndex);
	AuthoredMaterials.Reset();
	bCustomColoursDirty = true;
#if !UE_BUILD_SHIPPING
	// Development (-CIColourTest): every part of every model in its own strong colour, to see the parts.
	if (FParse::Param(FCommandLine::Get(), TEXT("CIColourTest")))
	{
		CustomColours = {FLinearColor(1.0f, 0.02f, 0.02f, 1.0f), FLinearColor(0.02f, 0.25f, 1.0f, 1.0f), FLinearColor(1.0f, 0.85f, 0.0f, 1.0f),
			FLinearColor(0.0f, 0.9f, 0.1f, 1.0f), FLinearColor(0.7f, 0.0f, 1.0f, 1.0f), FLinearColor(1.0f, 0.4f, 0.0f, 1.0f)};
	}
#endif
	UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, *AssetPath(CharacterIndex, TEXT("M"), TEXT("")));
	const EChaosImpactModelKind Kind = ChaosImpactRoster::Get(CharacterIndex).Kind;
	bFloating = Kind == EChaosImpactModelKind::Floating;
	bRigid = Kind == EChaosImpactModelKind::Rigid || bFloating;
	bHandstand = Kind == EChaosImpactModelKind::Handstand;
	bSkinned = Kind == EChaosImpactModelKind::Skinned || bHandstand;
	ColourIndex = INDEX_NONE;
	LookIndex = INDEX_NONE;
	if (Kind == EChaosImpactModelKind::Authored)
	{
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *AssetPath(CharacterIndex, TEXT("SK"), TEXT("")));
		return Source && Source->GetSkinnedAsset() && Parent && Mesh && GetOwner() && InitializeAuthored(Mesh);
	}
	if (bSkinned)
	{
		USkeletalMesh* SkinnedMesh = LoadObject<USkeletalMesh>(nullptr, *AssetPath(CharacterIndex, TEXT("SK"), TEXT("")));
		if (!Source || !Source->GetSkinnedAsset() || !Parent || !SkinnedMesh || !GetOwner())
		{
			UE_LOG(LogChaosImpact, Warning, TEXT("Character model: assets missing, keeping the template character"));
			return false;
		}
		Material = UMaterialInstanceDynamic::Create(Parent, this);
		ColourTextures.Reset();
		// (Its own select-screen pose, if it has one.)
		SkinnedAppealClip = LoadObject<UAnimSequenceBase>(nullptr, *AssetPath(CharacterIndex, TEXT("A"), TEXT("Select")), nullptr, LOAD_NoWarn | LOAD_Quiet);
		return InitializeSkinned(SkinnedMesh);
	}
	UStaticMesh* BodyMesh = LoadObject<UStaticMesh>(nullptr, *AssetPath(CharacterIndex, TEXT("SM"), TEXT("Body")));
	if (!Source || !Source->GetSkinnedAsset() || !Parent || !BodyMesh || !GetOwner())
	{
		UE_LOG(LogChaosImpact, Warning, TEXT("Character model: assets missing, keeping the template character"));
		return false;
	}
	Material = UMaterialInstanceDynamic::Create(Parent, this);
	ColourTextures.Reset();
	for (const TCHAR* Suffix : ChaosImpactRoster::ColourTextureSuffixes)
	{
		if (!bRigid)
		{
			ColourTextures.Add(LoadObject<UTexture>(nullptr, *AssetPath(CharacterIndex, TEXT("T"), Suffix)));
		}
	}

	Body = NewObject<UStaticMeshComponent>(GetOwner());
	Body->SetupAttachment(this);
	Body->SetStaticMesh(BodyMesh);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetGenerateOverlapEvents(false);
	Body->RegisterComponent();
	SlotMaterials.Reset();
	for (int32 Slot = 0; Slot < Body->GetNumMaterials(); ++Slot)
	{
		UMaterialInterface* Own = bRigid ? BodyMesh->GetMaterial(Slot) : nullptr;
		if (Own)
		{
			SlotMaterials.Add(Body->CreateDynamicMaterialInstance(Slot, Own));
		}
		else
		{
			Body->SetMaterial(Slot, Material);
		}
	}
	SourcePelvis = Source->GetBoneIndex(TEXT("pelvis"));
	SourceNeck = Source->GetBoneIndex(TEXT("neck_01"));
	if (bRigid)
	{
		if (SourcePelvis == INDEX_NONE || SourceNeck == INDEX_NONE)
		{
			UE_LOG(LogChaosImpact, Warning, TEXT("Character model: skeleton mismatch, keeping the template character"));
			OnComponentDestroyed(false);
			return false;
		}
		// Leans about its feet; nothing else to set up.
		BodyPivot = FVector::ZeroVector;
		AddTickPrerequisiteComponent(Source);
		SetColourIndex(0);
		bReady = true;
		UE_LOG(LogChaosImpact, Log, TEXT("Character model ready: rigid body %s"), *GetNameSafe(BodyMesh));
		return true;
	}
	ArmL = CreateLimb(TEXT("ArmL"));
	ArmR = CreateLimb(TEXT("ArmR"));
	LegL = CreateLimb(TEXT("LegL"));
	LegR = CreateLimb(TEXT("LegR"));

	const bool bChains = SetUpChain(ChainArmL, ArmL, TEXT("Left"), true, true)
		&& SetUpChain(ChainArmR, ArmR, TEXT("Right"), true, false)
		&& SetUpChain(ChainLegL, LegL, TEXT("Left"), false, true)
		&& SetUpChain(ChainLegR, LegR, TEXT("Right"), false, false);
	if (!bChains || SourcePelvis == INDEX_NONE || SourceNeck == INDEX_NONE)
	{
		UE_LOG(LogChaosImpact, Warning, TEXT("Character model: skeleton mismatch, keeping the template character"));
		OnComponentDestroyed(false);
		return false;
	}
	BodyPivot = (ChainLegL.Reference[0].GetLocation() + ChainLegR.Reference[0].GetLocation()) * 0.5f;
	const FBoxSphereBounds BodyBounds = BodyMesh->GetBounds();
	BodyRadius = FMath::Max(BodyBounds.BoxExtent.X, BodyBounds.BoxExtent.Y) + 4.0f;
	AddTickPrerequisiteComponent(Source);
	SetColourIndex(0);
	bReady = true;
	UE_LOG(LogChaosImpact, Log, TEXT("Character model ready: arm ratio %.2f, leg ratio %.2f, body radius %.0f"),
		ChainArmR.LengthRatio, ChainLegR.LengthRatio, BodyRadius);
	return true;
}

bool UChaosImpactPuppetComponent::InitializeSkinned(USkeletalMesh* Mesh)
{
	Skin = CreatePoseable(Mesh);
	SlotMaterials.Reset();
	for (int32 Slot = 0; Slot < Skin->GetNumMaterials(); ++Slot)
	{
		if (UMaterialInterface* Own = Skin->GetMaterial(Slot))
		{
			SlotMaterials.Add(Skin->CreateDynamicMaterialInstance(Slot, Own));
		}
	}
	const auto Fail = [this](const FString& Missing)
	{
		UE_LOG(LogChaosImpact, Warning, TEXT("Character model: %s not found, keeping the template character"), *Missing);
		OnComponentDestroyed(false);
		return false;
	};
	DrivenBody.Reset();
	for (const FBoneMatch& Match : SkinnedBodyBones)
	{
		FDrivenBone Bone;
		Bone.Name = Match.Model;
		Bone.Source = Source->GetBoneIndex(Match.Source);
		if (Skin->GetBoneIndex(Bone.Name) == INDEX_NONE || Bone.Source == INDEX_NONE)
		{
			return Fail(FString::Printf(TEXT("joint %s / %s"), Match.Model, Match.Source));
		}
		Bone.Reference = Skin->GetBoneTransformByName(Bone.Name, EBoneSpaces::ComponentSpace).GetRotation();
		Bone.SourceReference = SourceReferenceRotation(Bone.Source);
		DrivenBody.Add(Bone);
	}
	// The legs are one joint each (no knee or ankle): they swing toward where the source foot is.
	const FName LegNames[2] = {TEXT("Character1_LeftUpLeg"), TEXT("Character1_RightUpLeg")};
	for (int32 Side = 0; Side < 2; ++Side)
	{
		FDrivenBone& Leg = DrivenLegs[Side];
		Leg.Name = LegNames[Side];
		if (Skin->GetBoneIndex(Leg.Name) == INDEX_NONE)
		{
			return Fail(Leg.Name.ToString());
		}
		const FTransform LegReference = Skin->GetBoneTransformByName(Leg.Name, EBoneSpaces::ComponentSpace);
		Leg.Reference = LegReference.GetRotation();
		LegLengths[Side] = FMath::Max(10.0f, static_cast<float>(LegReference.GetLocation().Z));
	}
	ChainLegL.SourceJoints[0] = Source->GetBoneIndex(TEXT("thigh_l"));
	ChainLegL.SourceJoints[2] = Source->GetBoneIndex(TEXT("foot_l"));
	ChainLegR.SourceJoints[0] = Source->GetBoneIndex(TEXT("thigh_r"));
	ChainLegR.SourceJoints[2] = Source->GetBoneIndex(TEXT("foot_r"));
	if (ChainLegL.SourceJoints[0] == INDEX_NONE || ChainLegL.SourceJoints[2] == INDEX_NONE
		|| ChainLegR.SourceJoints[0] == INDEX_NONE || ChainLegR.SourceJoints[2] == INDEX_NONE)
	{
		return Fail(TEXT("source leg joints"));
	}
	if (!SetUpChain(ChainArmL, Skin, TEXT("Left"), true, true) || !SetUpChain(ChainArmR, Skin, TEXT("Right"), true, false))
	{
		return Fail(TEXT("arm joints"));
	}
	bSkinnedLegChains = true;
	for (const TCHAR* Joint : {TEXT("Character1_LeftLeg"), TEXT("Character1_LeftFoot"), TEXT("Character1_RightLeg"), TEXT("Character1_RightFoot")})
	{
		bSkinnedLegChains &= Skin->GetBoneIndex(Joint) != INDEX_NONE;
	}
	bSkinnedLegChains = bSkinnedLegChains && SetUpChain(ChainLegL, Skin, TEXT("Left"), false, true)
		&& SetUpChain(ChainLegR, Skin, TEXT("Right"), false, false);
	SourcePelvis = DrivenBody[0].Source;
	HipsReference = Skin->GetBoneTransformByName(DrivenBody[0].Name, EBoneSpaces::ComponentSpace).GetLocation();
	const float PelvisHeight = static_cast<float>(SourceReferenceLocation(SourcePelvis).Z);
	HeightRatio = PelvisHeight > 1.0f ? static_cast<float>(HipsReference.Z) / PelvisHeight : 1.0f;
	const FName Finger(TEXT("Character1_RightHandMiddle1"));
	PalmOffset = Skin->GetBoneIndex(Finger) != INDEX_NONE
		? 0.6f * static_cast<float>(FVector::Dist(Skin->GetBoneTransformByName(Finger, EBoneSpaces::ComponentSpace).GetLocation(),
			ChainArmR.Reference[2].GetLocation()))
		: PalmDistance;
	AddTickPrerequisiteComponent(Source);
	SetColourIndex(0);
	bReady = true;
	// どんぐりす: a belly 25 cm out each side (the model's own, at its scale), the paws resting beside it.
	SkinnedHandKeepOut = CharacterIndex == ChaosImpactRoster::RisuIndex ? 27.0f : 0.0f;
	if (ChaosImpactRoster::IsMyChara(CharacterIndex))
	{
		// (A マイキャラ: its parts on, its own look or, till one comes, the first made here.)
		if (MyCharaShown.IsEmpty())
		{
			const UChaosImpactMyCharaSave* Made = UChaosImpactMyCharaSave::Load();
			MyCharaShown = ChaosImpactMyChara::Encode(Made->GetLook(Made->LastSlot));
		}
		ApplyMyChara();
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Character model ready: skinned %s, arm ratio %.2f, height ratio %.2f"),
		*GetNameSafe(Mesh), ChainArmR.LengthRatio, HeightRatio);
	return true;
}

void UChaosImpactPuppetComponent::OnComponentDestroyed(const bool bDestroyingHierarchy)
{
	// The parts belong to the owning actor, so they would outlive this component unless removed with it.
	bReady = false;
	for (USceneComponent* Part : TArray<USceneComponent*>{Body, ArmL, ArmR, LegL, LegR, Skin, AuthoredMesh, SkinnedAppealMesh})
	{
		if (IsValid(Part) && !Part->IsBeingDestroyed())
		{
			Part->DestroyComponent();
		}
	}
	if (IsValid(MyCharaParts) && !MyCharaParts->IsBeingDestroyed())
	{
		MyCharaParts->DestroyComponent();
	}
	MyCharaParts = nullptr;
	Skin = nullptr;
	SkinnedAppealMesh = nullptr;
	SkinnedAppealRemaining = 0.0f;
	AuthoredMesh = nullptr;
	AuthoredClips.Reset();
	Body = nullptr;
	ArmL = nullptr;
	ArmR = nullptr;
	LegL = nullptr;
	LegR = nullptr;
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}

void UChaosImpactPuppetComponent::SetColourIndex(const int32 Index)
{
	const int32 Clamped = FMath::Clamp(Index, 0, ChaosImpactRoster::ColourCount - 1);
	// The team's HUD colour is independent of how the model looks unless it comes in the colours.
	ColourIndex = Clamped;
	const bool bVariants = ChaosImpactRoster::Get(CharacterIndex).bColourVariants;
	if (!bVariants && !ChaosImpactRoster::WearsFirstColour(CharacterIndex))
	{
		// Its original, fixed texture.
		return;
	}
	const int32 Look = bVariants ? Clamped : 0;
	if (bRigid || bSkinned)
	{
		if (Look != LookIndex && Material)
		{
			LookIndex = Look;
			const FLinearColor Swatch = ChaosImpactRoster::GetColourSwatch(Look);
			Material->SetVectorParameterValue(TEXT("BodyColor"), Swatch);
			for (UMaterialInstanceDynamic* SlotMaterial : SlotMaterials)
			{
				if (SlotMaterial)
				{
					SlotMaterial->SetVectorParameterValue(TEXT("BodyColor"), Swatch);
				}
			}
		}
		return;
	}
	if (Look == LookIndex || !Material || !ColourTextures.IsValidIndex(Look) || !ColourTextures[Look])
	{
		return;
	}
	LookIndex = Look;
	if (HasCustomColours())
	{
		return;
	}
	Material->SetTextureParameterValue(TEXT("BodyTexture"), ColourTextures[Look]);
	UE_LOG(LogChaosImpact, Verbose, TEXT("Character model colour %d (%s) on %s"), Look,
		*GetNameSafe(ColourTextures[Look]), *GetNameSafe(GetOwner()));
}

void UChaosImpactPuppetComponent::SetMyCharaLook(const FChaosImpactMyCharaLook& Look)
{
	const TArray<uint8> Wanted = ChaosImpactMyChara::Encode(Look);
	if (Wanted == MyCharaShown && !bMyCharaPending && MyCharaParts)
	{
		return;
	}
	MyCharaShown = Wanted;
	if (bReady && ChaosImpactRoster::IsMyChara(CharacterIndex))
	{
		ApplyMyChara();
	}
	else
	{
		bMyCharaPending = true;
	}
}

void UChaosImpactPuppetComponent::ApplyMyChara()
{
	bMyCharaPending = false;
	FChaosImpactMyCharaLook Look;
	if (!Skin || !ChaosImpactMyChara::Decode(MyCharaShown, Look))
	{
		return;
	}
	if (!MyCharaParts)
	{
		MyCharaParts = NewObject<UChaosImpactMyCharaParts>(GetOwner());
		MyCharaParts->SetupAttachment(this);
		MyCharaParts->RegisterComponent();
	}
	MyCharaParts->Apply(Skin, Look);
	SetCustomColours(ChaosImpactMyChara::GetPartColours(Look));
}

void UChaosImpactPuppetComponent::SetPartsVisible(const bool bShow)
{
	if (MyCharaParts)
	{
		MyCharaParts->SetPartsVisible(bShow);
	}
	// (A select-screen pose in progress ends with it: the model shown again is the one that follows the game.)
	if (SkinnedAppealRemaining > 0.0f)
	{
		EndSkinnedAppeal();
	}
	SetVisibility(bShow, false);
	for (USceneComponent* Part : TArray<USceneComponent*>{Body, ArmL, ArmR, LegL, LegR, Skin, AuthoredMesh})
	{
		if (Part)
		{
			Part->SetVisibility(bShow, false);
		}
	}
}

void UChaosImpactPuppetComponent::SetPartsOverlayMaterial(UMaterialInterface* Overlay)
{
	for (UMeshComponent* Part : TArray<UMeshComponent*>{Body, ArmL, ArmR, LegL, LegR, Skin, AuthoredMesh})
	{
		if (Part)
		{
			Part->SetOverlayMaterial(Overlay);
		}
	}
}

bool UChaosImpactPuppetComponent::GetPalmLocation(const bool bRightHand, FVector& OutLocation) const
{
	if (bFloating && bReady && Body)
	{
		const FName Socket=bRightHand ? TEXT("BallRight") : TEXT("BallLeft");
		if (!Body->DoesSocketExist(Socket)) { return false; }
		OutLocation=Body->GetSocketLocation(Socket);
		return true;
	}
	if (AuthoredMesh && bReady)
	{
		if (bBirdAuthored)
		{
			const FName BoneName = bRightHand ? TEXT("CarryR") : TEXT("CarryL");
			if (AuthoredMesh->GetBoneIndex(BoneName) == INDEX_NONE) { return false; }
			OutLocation = AuthoredMesh->GetSocketLocation(BoneName);
			return true;
		}
		// There are no fin joints in Fish.fbx. Carry at the side-fin tips,
		// skinned to joint4 with the same reference-to-current transform as the body.
		const int32 Bone = AuthoredMesh->GetBoneIndex(TEXT("joint4"));
		if (Bone == INDEX_NONE) { return false; }
		const FTransform Reference = FAnimationRuntime::GetComponentSpaceTransformRefPose(
			AuthoredMesh->GetSkeletalMeshAsset()->GetRefSkeleton(), Bone);
		const FVector FinInBindPose(bRightHand ? 28.0f : -28.0f, -2.3f, 55.5f);
		OutLocation = AuthoredMesh->GetSocketTransform(TEXT("joint4"), RTS_World).TransformPosition(
			Reference.InverseTransformPosition(FinInBindPose));
		return true;
	}
	const FLimbChain& Chain = bRightHand ? ChainArmR : ChainArmL;
	if (!bReady || !Chain.bSolved)
	{
		return false;
	}
	const FVector Along = (Chain.SolvedEnd - Chain.SolvedMid).GetSafeNormal();
	OutLocation = GetComponentTransform().TransformPosition(Chain.SolvedEnd + Along * (bSkinned ? PalmOffset : PalmDistance));
	return true;
}

void UChaosImpactPuppetComponent::SetHeldBalls(USceneComponent* RightBall, USceneComponent* LeftBall)
{
	RightHeldBall = RightBall;
	LeftHeldBall = LeftBall;
}

USceneComponent* UChaosImpactPuppetComponent::GetFixedCarryComponent() const
{
	return bFloating ? Body.Get() : nullptr;
}

bool UChaosImpactPuppetComponent::GetModelCarryAttachment(USceneComponent*& OutParent,FName& OutSocket,FVector& OutOffset) const
{
	OutParent=nullptr; OutSocket=NAME_None; OutOffset=FVector::ZeroVector;
	if (!bReady) { return false; }
	if (bFloating && Body)
	{
		OutParent=Body; OutSocket=TEXT("BallRight"); return true;
	}
	if (bHandstand && Skin && ChainArmR.bSolved)
	{
		// The source calls this bone a hand, but Reverse's authored geometry here is a foot.
		OutParent=Skin; OutSocket=ChainArmR.Joints[2];
		FVector Toe; if (!GetPalmLocation(true,Toe)) { return false; }
		OutOffset=Skin->GetSocketTransform(OutSocket,RTS_World).InverseTransformPosition(Toe);
		return true;
	}
	return false;
}

void UChaosImpactPuppetComponent::SolveTwoBone(const FVector& Root, const FVector& Target, const FVector& Pole,
	const float UpperLength, const float LowerLength, FVector& OutMid, FVector& OutEnd)
{
	const FVector ToTarget = Target - Root;
	const float Distance = ToTarget.Size();
	const FVector Direction = Distance > KINDA_SMALL_NUMBER ? ToTarget / Distance : FVector(0.0f, 0.0f, -1.0f);
	const float Reach = FMath::Clamp(Distance, FMath::Abs(UpperLength - LowerLength) + 0.5f,
		UpperLength + LowerLength - 0.01f);
	FVector Bend = Pole - Direction * FVector::DotProduct(Pole, Direction);
	if (Bend.SizeSquared() < KINDA_SMALL_NUMBER)
	{
		Bend = FVector::CrossProduct(Direction, FVector::UpVector);
		if (Bend.SizeSquared() < KINDA_SMALL_NUMBER)
		{
			Bend = FVector::ForwardVector;
		}
	}
	Bend.Normalize();
	const float CosAngle = FMath::Clamp((UpperLength * UpperLength + Reach * Reach - LowerLength * LowerLength)
		/ (2.0f * UpperLength * Reach), -1.0f, 1.0f);
	const float SinAngle = FMath::Sqrt(FMath::Max(0.0f, 1.0f - CosAngle * CosAngle));
	OutMid = Root + Direction * (UpperLength * CosAngle) + Bend * (UpperLength * SinAngle);
	OutEnd = Root + Direction * Reach;
}

void UChaosImpactPuppetComponent::PoseChain(FLimbChain& Chain, UPoseableMeshComponent* Limb, const FQuat& BaseRotation,
	const FVector& Root, const FVector& Mid, const FVector& End, const bool bKeepEndFlat)
{
	// Turn each segment from its reference direction onto the solved one; joints below follow their parent.
	const FVector ReferenceUpper = BaseRotation.RotateVector(Chain.Reference[1].GetLocation() - Chain.Reference[0].GetLocation());
	const FQuat Upper = FQuat::FindBetweenVectors(ReferenceUpper, Mid - Root) * BaseRotation;
	const FVector ReferenceLower = Upper.RotateVector(Chain.Reference[2].GetLocation() - Chain.Reference[1].GetLocation());
	const FQuat Lower = FQuat::FindBetweenVectors(ReferenceLower, End - Mid) * Upper;
	Limb->SetBoneTransformByName(Chain.Joints[0], FTransform(Upper * Chain.Reference[0].GetRotation(), Root,
		Chain.Reference[0].GetScale3D()), EBoneSpaces::ComponentSpace);
	Limb->SetBoneTransformByName(Chain.Joints[1], FTransform(Lower * Chain.Reference[1].GetRotation(), Mid,
		Chain.Reference[1].GetScale3D()), EBoneSpaces::ComponentSpace);
	const FQuat EndRotation = (bKeepEndFlat ? BaseRotation : Lower) * Chain.Reference[2].GetRotation();
	Limb->SetBoneTransformByName(Chain.Joints[2], FTransform(EndRotation, End, Chain.Reference[2].GetScale3D()),
		EBoneSpaces::ComponentSpace);
	Chain.SolvedMid = Mid;
	Chain.SolvedEnd = End;
	Chain.bSolved = true;
}

void UChaosImpactPuppetComponent::TickComponent(const float DeltaTime, const ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (bCustomColoursDirty && bReady)
	{
		ApplyCustomColours();
	}
	if (SkinnedAppealRemaining > 0.0f)
	{
		SkinnedAppealRemaining -= DeltaTime;
		if (SkinnedAppealRemaining <= 0.0f)
		{
			EndSkinnedAppeal();
		}
	}
	UpdatePose(false, DeltaTime);
}

void UChaosImpactPuppetComponent::GetPaintPieces(TArray<FPaintPiece>& Out) const
{
	Out.Reset();
	const auto Whole = [&Out](const UMeshComponent* Mesh, const bool bOneLayer)
	{
		if (!Mesh)
		{
			return;
		}
		FPaintPiece& Piece = Out.AddDefaulted_GetRef();
		Piece.Mesh = Mesh;
		for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
		{
			Piece.SlotLayers.Add(bOneLayer ? 0 : Slot);
			// (2026-11-23, the user: painting マグ・カープ's coffee went wrong: its UVs run from -0.5 to 1.5.)
			const UMaterialInterface* Material = Mesh->GetMaterial(Slot);
			const UMaterial* BaseMaterial = Material ? Material->GetMaterial() : nullptr;
			Piece.SlotUVTransforms.Add(BaseMaterial && BaseMaterial->GetName() == TEXT("M_CI_Cap_Coffee") ? FVector4f(0.5f, 0.5f, 0.25f, 0.25f)
				: FVector4f(1.0f, 1.0f, 0.0f, 0.0f));
		}
	};
	if (AuthoredMesh)
	{
		Whole(AuthoredMesh, false);
	}
	else if (Skin)
	{
		Whole(Skin, false);
	}
	else if (bRigid)
	{
		Whole(Body, false);
	}
	else
	{
		// The limbs' model: the body and the four limbs share one material, one picture.
		for (const UMeshComponent* Piece : {static_cast<const UMeshComponent*>(Body.Get()), static_cast<const UMeshComponent*>(ArmL.Get()),
			static_cast<const UMeshComponent*>(ArmR.Get()), static_cast<const UMeshComponent*>(LegL.Get()), static_cast<const UMeshComponent*>(LegR.Get())})
		{
			Whole(Piece, true);
		}
	}
}

int32 UChaosImpactPuppetComponent::GetPaintLayerCount() const
{
	const UMeshComponent* Mesh = AuthoredMesh ? static_cast<const UMeshComponent*>(AuthoredMesh.Get())
		: Skin ? static_cast<const UMeshComponent*>(Skin.Get()) : bRigid ? static_cast<const UMeshComponent*>(Body.Get()) : nullptr;
	return Mesh ? FMath::Max(Mesh->GetNumMaterials(), 1) : 1;
}

TArray<UMaterialInstanceDynamic*> UChaosImpactPuppetComponent::PaintLooks()
{
	TArray<UMaterialInstanceDynamic*> Looks;
	if (AuthoredMesh)
	{
		if (AuthoredMaterials.IsEmpty())
		{
			for (int32 Slot = 0; Slot < AuthoredMesh->GetNumMaterials(); ++Slot)
			{
				if (UMaterialInterface* Own = AuthoredMesh->GetMaterial(Slot))
				{
					AuthoredMaterials.Add(AuthoredMesh->CreateDynamicMaterialInstance(Slot, Own));
				}
			}
		}
		for (UMaterialInstanceDynamic* Look : AuthoredMaterials)
		{
			Looks.Add(Look);
		}
	}
	else if (Skin || bRigid)
	{
		for (UMaterialInstanceDynamic* Look : SlotMaterials)
		{
			Looks.Add(Look);
		}
	}
	else
	{
		Looks.Add(Material);
	}
	return Looks;
}

void UChaosImpactPuppetComponent::SetPaintLayers(const TArray<UTexture*>& Layers)
{
	PaintTextures.Reset();
	for (UTexture* Layer : Layers)
	{
		PaintTextures.Add(Layer);
	}
	if (bReady)
	{
		ApplyPaint();
	}
	else
	{
		bCustomColoursDirty = true;
	}
}

void UChaosImpactPuppetComponent::ApplyPaint()
{
	static UTexture* Blank = nullptr;
	if (!Blank)
	{
		Blank = LoadObject<UTexture>(nullptr, TEXT("/Game/ChaosImpact/Paint/T_CI_PaintNone.T_CI_PaintNone"));
		if (Blank)
		{
			Blank->AddToRoot();
		}
	}
	const TArray<UMaterialInstanceDynamic*> Looks = PaintLooks();
	for (int32 Layer = 0; Layer < Looks.Num(); ++Layer)
	{
		if (UMaterialInstanceDynamic* Look = Looks[Layer])
		{
			UTexture* Picture = PaintTextures.IsValidIndex(Layer) && PaintTextures[Layer] ? PaintTextures[Layer].Get() : Blank;
			if (Picture)
			{
				Look->SetTextureParameterValue(TEXT("PaintLayer"), Picture);
			}
		}
	}
}

void UChaosImpactPuppetComponent::SetCustomColours(const TArray<FLinearColor>& InPartColours)
{
	CustomColours = InPartColours;
	bCustomColoursDirty = true;
	if (bReady)
	{
		ApplyCustomColours();
	}
}

bool UChaosImpactPuppetComponent::HasCustomColours() const
{
	return CustomColours.ContainsByPredicate([](const FLinearColor& Colour) { return Colour.A > 0.0f; });
}

void UChaosImpactPuppetComponent::ApplyCustomColours()
{
	bCustomColoursDirty = false;
	TArray<UMaterialInstanceDynamic*> Looks;
	if (Material)
	{
		Looks.Add(Material);
	}
	for (UMaterialInstanceDynamic* SlotMaterial : SlotMaterials)
	{
		if (SlotMaterial)
		{
			Looks.Add(SlotMaterial);
		}
	}
	if (AuthoredMesh)
	{
		// An authored model draws with its asset's own materials: adjustable copies of them, once.
		if (AuthoredMaterials.IsEmpty())
		{
			for (int32 Slot = 0; Slot < AuthoredMesh->GetNumMaterials(); ++Slot)
			{
				if (UMaterialInterface* Own = AuthoredMesh->GetMaterial(Slot))
				{
					AuthoredMaterials.Add(AuthoredMesh->CreateDynamicMaterialInstance(Slot, Own));
				}
			}
		}
		for (UMaterialInstanceDynamic* Look : AuthoredMaterials)
		{
			if (Look)
			{
				Looks.Add(Look);
			}
		}
	}
	for (UMaterialInstanceDynamic* Look : Looks)
	{
		for (int32 Part = 0; Part < 6; ++Part)
		{
			static const FName Names[6] = {TEXT("PartColour0"), TEXT("PartColour1"), TEXT("PartColour2"), TEXT("PartColour3"),
				TEXT("PartColour4"), TEXT("PartColour5")};
			Look->SetVectorParameterValue(Names[Part], CustomColours.IsValidIndex(Part) ? CustomColours[Part] : FLinearColor(1.0f, 1.0f, 1.0f, 0.0f));
		}
	}
	// A model coloured by texture (スマイリー) is recoloured from its first texture, the one its parts were measured on.
	if (HasCustomColours() && !bRigid && !bSkinned && Material && ColourTextures.IsValidIndex(0) && ColourTextures[0])
	{
		Material->SetTextureParameterValue(TEXT("BodyTexture"), ColourTextures[0]);
	}
	else if (!HasCustomColours() && Material && ColourTextures.IsValidIndex(LookIndex) && ColourTextures[LookIndex])
	{
		Material->SetTextureParameterValue(TEXT("BodyTexture"), ColourTextures[LookIndex]);
	}
	ApplyPaint();
}

void UChaosImpactPuppetComponent::UpdatePose(const bool bPushNow, const float AnimationDeltaSeconds)
{
	if (!bReady || !IsValid(Source) || !Source->GetSkinnedAsset() || !IsVisible())
	{
		return;
	}
	if (bFloating)
	{
		// The model deliberately has no walk, throw, recoil, tackle or ball-form deformation.
		// Its owner still moves, turns and jumps normally; only the visible mesh hovers above the floor.
		Body->SetRelativeLocationAndRotation(FVector(0,0,22),FQuat::Identity);
		PlaceHeldBalls();
		return;
	}
	PrepareDrivePose();
	PrepareHookPose();
	if (AuthoredMesh)
	{
		// Ball form may also ask for a pose in this frame. Never advance the clip twice.
		const bool bAdvance = AuthoredAdvancedFrame != GFrameCounter;
		const float Delta = AnimationDeltaSeconds >= 0.0f ? AnimationDeltaSeconds : GetWorld()->GetDeltaSeconds();
		UpdateAuthoredPose(bAdvance ? Delta : 0.0f);
		if (bAdvance) { AuthoredAdvancedFrame = GFrameCounter; }
		PlaceHeldBalls();
		return;
	}
	if (bSkinned)
	{
		if (bBallPose)
		{
			// The folded component-space body locations must never feed back into the next frame's retarget.
			for (int32 I = 0; I < Skin->GetNumBones(); ++I) { Skin->ResetBoneTransformByName(Skin->GetBoneName(I)); }
		}
		UpdateSkinnedPose();
		if (bBallPose) { ApplyBallPose(); }
		if (bPushNow)
		{
			Skin->RefreshBoneTransforms();
			if (MyCharaParts)
			{
				MyCharaParts->Follow();
			}
		}
		PlaceHeldBalls();
		return;
	}

	// The body bobs with the hips and leans with the spine, scaled down to this model's shorter legs.
	const float LegRatio = bRigid ? 0.7f : (ChainLegL.LengthRatio + ChainLegR.LengthRatio) * 0.5f;
	const FVector Pelvis = SourceLocation(SourcePelvis);
	const FVector PelvisReference = SourceReferenceLocation(SourcePelvis);
	const FVector BodyOffset = (Pelvis - PelvisReference) * LegRatio;
	// Only part of the spine's lean: the round body tips over far more visibly than a slim torso does.
	const FQuat Lean = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenVectors(
		SourceReferenceLocation(SourceNeck) - PelvisReference, SourceLocation(SourceNeck) - Pelvis), 0.45f);
	const auto BodyPoint = [this, &Lean, &BodyOffset](const FVector& Point)
	{
		return BodyPivot + Lean.RotateVector(Point - BodyPivot) + BodyOffset;
	};
	Body->SetRelativeLocationAndRotation(BodyPivot - Lean.RotateVector(BodyPivot) + BodyOffset, Lean);
	if (bRigid)
	{
		// No hands: held balls stay in the template skeleton's hands.
		return;
	}

	// Arms: the hand goes where the source hand is relative to its shoulder, stretched to these arms.
	const FVector BodyCentre = BodyPoint(FVector(BodyPivot.X, BodyPivot.Y, BodyPivot.Z + 30.0f));
	const auto PoseArm = [&](FLimbChain& Chain, UPoseableMeshComponent* Limb, const bool bRight)
	{
		const FVector Shoulder = BodyPoint(Chain.Reference[0].GetLocation());
		const FVector SourceShoulder = SourceLocation(Chain.SourceJoints[0]);
		const FVector SourceElbow = SourceLocation(Chain.SourceJoints[1]);
		const FVector SourceHand = SourceLocation(Chain.SourceJoints[2]);
		const float Exact = bRight ? RightHandExactWeight : 0.0f;
		FVector Target = FMath::Lerp(Shoulder + (SourceHand - SourceShoulder) * Chain.LengthRatio, SourceHand, Exact);
		// A hanging hand stays outside the round body instead of sinking into it.
		const float KeepOut = BodyRadius * (1.0f - Exact);
		FVector Flat(Target.X - BodyCentre.X, Target.Y - BodyCentre.Y, 0.0f);
		if (KeepOut > 0.0f && Flat.Size() < KeepOut && Target.Z < Shoulder.Z)
		{
			const FVector Outward = Flat.IsNearlyZero(1.0f)
				? FVector(Shoulder.X - BodyCentre.X, Shoulder.Y - BodyCentre.Y, 0.0f).GetSafeNormal() : Flat.GetSafeNormal();
			Target.X = BodyCentre.X + Outward.X * KeepOut;
			Target.Y = BodyCentre.Y + Outward.Y * KeepOut;
		}
		FVector Pole = SourceElbow - (SourceShoulder + SourceHand) * 0.5f;
		if (Pole.SizeSquared() < 1.0f)
		{
			Pole = FVector(0.0f, -1.0f, -0.4f);
		}
		const FVector Outward = FVector(Shoulder.X - BodyCentre.X, Shoulder.Y - BodyCentre.Y, 0.0f).GetSafeNormal();
		RaiseArm(Shoulder, Outward, Chain.UpperLength + Chain.LowerLength, Target, Pole);
		DriveArm(bRight, Shoulder, Outward, Chain.UpperLength + Chain.LowerLength, Target, Pole);
		// Guard the chest, elbows out, while leading with the shoulder. Model forward is +Y.
		if(TackleWeight>0)
		{
			const float Reach=Chain.UpperLength+Chain.LowerLength;
			Target=FMath::Lerp(Target,Shoulder+FVector(bRight?-.12f:.12f,.36f,-.18f)*Reach,TackleWeight);
			Pole=FMath::Lerp(Pole,FVector(bRight?-1.f:1.f,-.4f,-.3f),TackleWeight);
		}
		FVector Mid;
		FVector End;
		SolveTwoBone(Shoulder, Target, Pole.GetSafeNormal(), Chain.UpperLength, Chain.LowerLength, Mid, End);
		PoseChain(Chain, Limb, Lean, Shoulder, Mid, End, false);
	};
	PoseArm(ChainArmL, ArmL, false);
	PoseArm(ChainArmR, ArmR, true);

	// Legs: the foot keeps its step relative to the hip, and a planted foot stays on the floor.
	const auto PoseLeg = [&](FLimbChain& Chain, UPoseableMeshComponent* Limb)
	{
		const FVector Hip = Chain.Reference[0].GetLocation() + BodyOffset;
		const FVector SourceHip = SourceLocation(Chain.SourceJoints[0]);
		const FVector SourceKnee = SourceLocation(Chain.SourceJoints[1]);
		const FVector SourceFoot = SourceLocation(Chain.SourceJoints[2]);
		FVector Target = Hip + (SourceFoot - SourceHip) * Chain.LengthRatio;
		// A runner's feet land near the centre line; on these short, wide-set legs that crosses them, so each
		// foot keeps to its own side (model +X is the character's left).
		const float MinSide = FMath::Abs(Chain.Reference[2].GetLocation().X - BodyPivot.X) * 0.7f;
		const float Side = Target.X - BodyPivot.X;
		const float Sign = Chain.Reference[2].GetLocation().X >= BodyPivot.X ? 1.0f : -1.0f;
		if (Side * Sign < MinSide)
		{
			Target.X = BodyPivot.X + Sign * MinSide;
		}
		const float Lift = FMath::Max(0.0f, SourceFoot.Z - SourceReferenceLocation(Chain.SourceJoints[2]).Z);
		Target.Z = Chain.Reference[2].GetLocation().Z + Lift * Chain.LengthRatio;
		FVector Pole = SourceKnee - (SourceHip + SourceFoot) * 0.5f;
		if (Pole.SizeSquared() < 1.0f)
		{
			Pole = FVector(0.0f, 1.0f, 0.0f);
		}
		FVector Mid;
		FVector End;
		SolveTwoBone(Hip, Target, Pole.GetSafeNormal(), Chain.UpperLength, Chain.LowerLength, Mid, End);
		PoseChain(Chain, Limb, FQuat::Identity, Hip, Mid, End, true);
	};
	PoseLeg(ChainLegL, LegL);
	PoseLeg(ChainLegR, LegR);
	if (bBallPose) { ApplyBallPose(); }
	if (bPushNow)
	{
		for (UPoseableMeshComponent* Limb : {ArmL.Get(), ArmR.Get(), LegL.Get(), LegR.Get()})
		{
			Limb->RefreshBoneTransforms();
		}
	}

	PlaceHeldBalls();
}

void UChaosImpactPuppetComponent::SetBallPose(const bool bActive)
{
	if (bBallPose == bActive) { return; }
	bBallPose = bActive;
	if (Skin)
	{
		for (int32 I = 0; I < Skin->GetNumBones(); ++I) { Skin->ResetBoneTransformByName(Skin->GetBoneName(I)); }
	}
}

void UChaosImpactPuppetComponent::ApplyBallPose()
{
	// Model space faces +Y. Hands hug the shins; feet tuck toward the belly, elbows/knees out.
	// Solve the actual model's chains instead of forcing the mannequin's long proportions onto it.
	const FQuat BodyCurl(FVector::ForwardVector,FMath::DegreesToRadians(-52.0f));
	if (bSkinned && Skin && DrivenBody.Num()>1)
	{
		const FVector Hips = Skin->GetBoneLocationByName(DrivenBody[0].Name,EBoneSpaces::ComponentSpace);
		TArray<FTransform> Before;
		for (const auto& Bone : DrivenBody) { Before.Add(Skin->GetBoneTransformByName(Bone.Name,EBoneSpaces::ComponentSpace)); }
		for (int32 I = 1; I < DrivenBody.Num(); ++I)
		{
			FTransform Fold = Before[I];
			Fold.SetLocation(Hips+BodyCurl.RotateVector(Fold.GetLocation()-Hips));
			Fold.SetRotation(BodyCurl*Fold.GetRotation());
			Skin->SetBoneTransformByName(DrivenBody[I].Name,Fold,EBoneSpaces::ComponentSpace);
		}
	}
	else if (Body)
	{
		Body->SetRelativeLocationAndRotation(BodyPivot-BodyCurl.RotateVector(BodyPivot),BodyCurl);
	}
	const auto Curl = [&](FLimbChain& Chain, UPoseableMeshComponent* Mesh, const bool bArm, const float Side)
	{
		if (!Mesh || Mesh->GetBoneIndex(Chain.Joints[0]) == INDEX_NONE) { return; }
		const FVector Root = Mesh->GetBoneTransformByName(Chain.Joints[0], EBoneSpaces::ComponentSpace).GetLocation();
		const float Reach = Chain.UpperLength+Chain.LowerLength;
		const FVector Target = Root + (bArm ? FVector(-Side*.22f, .3f, -.28f) : FVector(-Side*.03f, .1f, -.12f))*Reach;
		const FVector Pole = (bArm ? FVector(Side*.7f,.5f,0) : FVector(Side*.1f,.8f,1.0f)).GetSafeNormal();
		FVector Mid, End;
		SolveTwoBone(Root, Target, Pole, Chain.UpperLength, Chain.LowerLength, Mid, End);
		PoseChain(Chain, Mesh, FQuat::Identity, Root, Mid, End, false);
	};
	Curl(ChainArmL, bSkinned ? Skin.Get() : ArmL.Get(), true, 1);
	Curl(ChainArmR, bSkinned ? Skin.Get() : ArmR.Get(), true, -1);
	if (!bSkinned || bSkinnedLegChains)
	{
		Curl(ChainLegL, bSkinned ? Skin.Get() : LegL.Get(), false, 1);
		Curl(ChainLegR, bSkinned ? Skin.Get() : LegR.Get(), false, -1);
	}
}

void UChaosImpactPuppetComponent::UpdateSkinnedPose()
{
	// Legs first. They are one straight joint each (no knee), so copying the source's bent-knee steps swings them up
	// stiffly. Instead each leg only swings forward and back with the source stride, pulled in under the hips (the
	// model stands with its feet wide apart), and the hips sit as low as the planted leg allows.
	// This model faces +Y; +X is its left.
	constexpr float StrideScale = 0.75f;
	constexpr float MaxSwingDegrees = 38.0f;
	/** The bind pose spreads each leg about 15 degrees out from its hip; this stands the legs straight down. */
	constexpr float InwardDegrees = 15.0f;
	FVector LegDirections[2];
	float PlantedDrop = TNumericLimits<float>::Max();
	for (int32 Side = 0; Side < (bSkinnedLegChains ? 0 : 2); ++Side)
	{
		const FLimbChain& SourceLeg = Side == 0 ? ChainLegL : ChainLegR;
		const FVector Step = SourceLocation(SourceLeg.SourceJoints[2]) - SourceLocation(SourceLeg.SourceJoints[0]);
		const float SourceLength = FMath::Max(1.0f, static_cast<float>(FVector::Dist(
			SourceReferenceLocation(SourceLeg.SourceJoints[0]), SourceReferenceLocation(SourceLeg.SourceJoints[2]))));
		const float Swing = FMath::Clamp(FMath::Asin(FMath::Clamp(static_cast<float>(Step.Y) / SourceLength, -1.0f, 1.0f))
			* StrideScale, FMath::DegreesToRadians(-MaxSwingDegrees), FMath::DegreesToRadians(MaxSwingDegrees));
		const float Inward = FMath::DegreesToRadians(InwardDegrees) * (Side == 0 ? -1.0f : 1.0f);
		LegDirections[Side] = FVector(FMath::Sin(Inward), FMath::Sin(Swing) * FMath::Cos(Inward),
			-FMath::Cos(Swing) * FMath::Cos(Inward)).GetSafeNormal();
		PlantedDrop = FMath::Min(PlantedDrop, LegLengths[Side] * (1.0f - static_cast<float>(-LegDirections[Side].Z)));
	}
	const FVector PelvisMove = (SourceLocation(SourcePelvis) - SourceReferenceLocation(SourcePelvis)) * HeightRatio;
	// Only rises above the standing height come from the source (jumps); crouching knees have no match here.
	// With knees the hips simply follow the source pelvis. Without, only rises above the standing height come from the
	// source (jumps); crouching knees have no match there.
	const FVector HipsLocation = bSkinnedLegChains ? HipsReference + PelvisMove
		: FVector(HipsReference.X + PelvisMove.X, HipsReference.Y + PelvisMove.Y,
			HipsReference.Z - PlantedDrop + FMath::Max(0.0f, static_cast<float>(PelvisMove.Z)));

	// Hips, spine, neck, head and shoulders turn exactly as the source's do, measured from each skeleton's own
	// reference pose.
	FQuat HipsTurn = FQuat::Identity;
	FQuat ShoulderTurns[2] = {FQuat::Identity, FQuat::Identity};
	for (int32 Index = 0; Index < DrivenBody.Num(); ++Index)
	{
		const FDrivenBone& Bone = DrivenBody[Index];
		FQuat Turn = SourceRotation(Bone.Source) * Bone.SourceReference.Inverse();
		FTransform Transform = Skin->GetBoneTransformByName(Bone.Name, EBoneSpaces::ComponentSpace);
		if (Index == 0)
		{
			HipsTurn = Turn;
			Transform.SetLocation(HipsLocation);
		}
		Transform.SetRotation(Turn * Bone.Reference);
		Skin->SetBoneTransformByName(Bone.Name, Transform, EBoneSpaces::ComponentSpace);
		// The last two are the left and right shoulders.
		if (Index >= DrivenBody.Num() - 2)
		{
			ShoulderTurns[Index - (DrivenBody.Num() - 2)] = Turn;
		}
	}

	// Legs with knees: each foot goes where the source foot is relative to its hip, stretched to these legs, the knee
	// bending the way the source knee does; the foot stays level with the hips.
	for (int32 Side = 0; Side < (bSkinnedLegChains ? 2 : 0); ++Side)
	{
		FLimbChain& Chain = Side == 0 ? ChainLegL : ChainLegR;
		const FVector Hip = Skin->GetBoneTransformByName(Chain.Joints[0], EBoneSpaces::ComponentSpace).GetLocation();
		const FVector SourceHip = SourceLocation(Chain.SourceJoints[0]);
		const FVector SourceKnee = SourceLocation(Chain.SourceJoints[1]);
		const FVector SourceFoot = SourceLocation(Chain.SourceJoints[2]);
		FVector Pole = SourceKnee - (SourceHip + SourceFoot) * 0.5f;
		if (Pole.SizeSquared() < 1.0f)
		{
			Pole = FVector(0.0f, 1.0f, 0.0f);
		}
		FVector Mid;
		FVector End;
		SolveTwoBone(Hip, Hip + (SourceFoot - SourceHip) * Chain.LengthRatio, Pole.GetSafeNormal(), Chain.UpperLength,
			Chain.LowerLength, Mid, End);
		PoseChain(Chain, Skin, HipsTurn, Hip, Mid, End, true);
	}

	const FVector Down = HipsTurn.RotateVector(FVector(0.0f, 0.0f, -1.0f));
	for (int32 Side = 0; Side < (bSkinnedLegChains ? 0 : 2); ++Side)
	{
		const FDrivenBone& Leg = DrivenLegs[Side];
		const FQuat Swing = FQuat::FindBetweenNormals(Down, LegDirections[Side]);
		FTransform Transform = Skin->GetBoneTransformByName(Leg.Name, EBoneSpaces::ComponentSpace);
		Transform.SetRotation(Swing * HipsTurn * Leg.Reference);
		Skin->SetBoneTransformByName(Leg.Name, Transform, EBoneSpaces::ComponentSpace);
	}

	// Arms: the hand goes where the source hand is relative to its shoulder, stretched to these arms, and exactly
	// into the source hand while a throw is released.
	const auto PoseArm = [&](FLimbChain& Chain, const bool bRight)
	{
		const FVector Shoulder = Skin->GetBoneTransformByName(Chain.Joints[0], EBoneSpaces::ComponentSpace).GetLocation();
		const FVector SourceShoulder = SourceLocation(Chain.SourceJoints[0]);
		const FVector SourceElbow = SourceLocation(Chain.SourceJoints[1]);
		const FVector SourceHand = SourceLocation(Chain.SourceJoints[2]);
		const float Exact = bRight ? RightHandExactWeight : 0.0f;
		FVector Target = FMath::Lerp(Shoulder + (SourceHand - SourceShoulder) * Chain.LengthRatio, SourceHand, Exact);
		FVector Pole = SourceElbow - (SourceShoulder + SourceHand) * 0.5f;
		if (Pole.SizeSquared() < 1.0f)
		{
			Pole = FVector(0.0f, -1.0f, -0.4f);
		}
		const FLimbChain& Other = bRight ? ChainArmL : ChainArmR;
		const FVector OtherShoulder = Skin->GetBoneTransformByName(Other.Joints[0], EBoneSpaces::ComponentSpace).GetLocation();
		const FVector Outward = FVector(Shoulder.X - OtherShoulder.X, Shoulder.Y - OtherShoulder.Y, 0.0f).GetSafeNormal();
		if (SkinnedHandKeepOut > 0.0f && Exact < 1.0f)
		{
			// (2026-12-01, the user: どんぐりす's hands sank into its belly, hanging too limp.) A hand below its shoulder is
			// kept out beside the belly; still swinging as the source has it, raised only as much as its reach needs.
			const float Reach = (Chain.UpperLength + Chain.LowerLength) * 0.98f;
			const FVector Middle = (Shoulder + OtherShoulder) * 0.5f;
			const float ShoulderOut = static_cast<float>(FVector::DotProduct(Shoulder - Middle, Outward));
			const float Need = (SkinnedHandKeepOut - ShoulderOut) * (1.0f - Exact);
			FVector Local = Target - Shoulder;
			const float Out = static_cast<float>(FVector::DotProduct(Local, Outward));
			if (Need > 0.0f && Out < Need && Local.Z < 0.0f)
			{
				Local += Outward * (Need - Out);
				const double FlatSq = FMath::Square(Local.X) + FMath::Square(Local.Y);
				if (Local.Size() > Reach)
				{
					Local.Z = -FMath::Sqrt(FMath::Max(FMath::Square(static_cast<double>(Reach)) - FlatSq, 0.0));
				}
				Target = Shoulder + Local;
			}
		}
		if (bHandstand)
		{
			// Reverse's real hands are the lower leg chains, so they keep the normal planted walking cycle.
			// Its real feet (these upper chains) stay raised and kick forward at the normal throw release.
			const float Reach=Chain.UpperLength+Chain.LowerLength;
			const FVector Raised=Shoulder+(FVector::UpVector*.78f+Outward*.32f+FVector(0,.08f,0))*Reach;
			Target=FMath::Lerp(Raised,Target,Exact);
			Pole=FMath::Lerp((Outward-FVector(0,.7f,.1f)).GetSafeNormal(),Pole.GetSafeNormal(),Exact);
		}
		RaiseArm(Shoulder, Outward, Chain.UpperLength + Chain.LowerLength, Target, Pole);
		DriveArm(bRight, Shoulder, Outward, Chain.UpperLength + Chain.LowerLength, Target, Pole);
		HookArm(bRight, Shoulder, Outward, Chain.UpperLength + Chain.LowerLength, Target, Pole);
		if(TackleWeight>0)
		{
			const float Reach=Chain.UpperLength+Chain.LowerLength;
			Target=FMath::Lerp(Target,Shoulder+FVector(bRight?-.12f:.12f,.36f,-.18f)*Reach,TackleWeight);
			Pole=FMath::Lerp(Pole,FVector(bRight?-1.f:1.f,-.4f,-.3f),TackleWeight);
		}
		FVector Mid;
		FVector End;
		SolveTwoBone(Shoulder, Target, Pole.GetSafeNormal(), Chain.UpperLength, Chain.LowerLength, Mid, End);
		PoseChain(Chain, Skin, ShoulderTurns[bRight ? 1 : 0], Shoulder, Mid, End, false);
	};
	PoseArm(ChainArmL, false);
	PoseArm(ChainArmR, true);
}

void UChaosImpactPuppetComponent::RaiseArm(const FVector& Shoulder, const FVector& Outward, const float Reach,
	FVector& InOutTarget, FVector& InOutPole) const
{
	if (ArmsRaisedWeight <= 0.0f)
	{
		return;
	}
	// Nearly straight up, a little out to the side, elbows bowed outward.
	const FVector Raised = Shoulder + (FVector::UpVector + Outward * 0.3f).GetSafeNormal() * Reach * 0.96f;
	InOutTarget = FMath::Lerp(InOutTarget, Raised, ArmsRaisedWeight);
	InOutPole = FMath::Lerp(InOutPole.GetSafeNormal(), (Outward - FVector::UpVector * 0.2f).GetSafeNormal(), ArmsRaisedWeight);
	if (InOutPole.SizeSquared() < 0.01f)
	{
		InOutPole = Outward;
	}
}

void UChaosImpactPuppetComponent::SetDrivePose(const float HoldWeight, const FVector& HoldPoint, const float PointWeight,
	const FVector& PointAt)
{
	DriveHoldWeight = FMath::Clamp(HoldWeight, 0.0f, 1.0f);
	DrivePointWeight = FMath::Clamp(PointWeight, 0.0f, 1.0f);
	DriveHoldPoint = HoldPoint;
	DrivePointAt = PointAt;
}

void UChaosImpactPuppetComponent::SetHookPose(const float SpinWeight, const float SpinAngle, const float ChainWeight,
	const FVector& AimAt, const float ReelWeight, const float ReelTime)
{
	HookSpinWeight = FMath::Clamp(SpinWeight, 0.0f, 1.0f);
	HookSpinAngle = SpinAngle;
	HookChainWeight = FMath::Clamp(ChainWeight, 0.0f, 1.0f);
	HookAimAt = AimAt;
	HookReelWeight = FMath::Clamp(ReelWeight, 0.0f, 1.0f);
	HookReelTime = ReelTime;
}

void UChaosImpactPuppetComponent::PrepareHookPose()
{
	const AActor* Owner = GetOwner();
	if ((HookSpinWeight <= 0.0f && HookChainWeight <= 0.0f) || !Owner)
	{
		return;
	}
	const FTransform& ToWorld = GetComponentTransform();
	HookAimLocal = ToWorld.InverseTransformPosition(HookAimAt);
	HookForward = ToWorld.InverseTransformVectorNoScale(Owner->GetActorForwardVector()).GetSafeNormal();
	HookUp = ToWorld.InverseTransformVectorNoScale(FVector::UpVector).GetSafeNormal();
}

void UChaosImpactPuppetComponent::HookArm(const bool bRight, const FVector& Shoulder, const FVector& Outward,
	const float Reach, FVector& InOutTarget, FVector& InOutPole) const
{
	const FVector& Forward = HookForward;
	const FVector& Up = HookUp;
	if (HookSpinWeight > 0.0f && bRight)
	{
		// The hand up over the head, circling: the hook on its short chain swings round above.
		const FVector Center = Shoulder + Up * Reach * 0.78f - Outward * Reach * 0.12f;
		const FVector Side = (Outward - Up * FVector::DotProduct(Outward, Up)).GetSafeNormal();
		const FVector Circle = Center + (Forward * FMath::Cos(HookSpinAngle) + Side * FMath::Sin(HookSpinAngle)) * Reach * 0.3f;
		InOutTarget = FMath::Lerp(InOutTarget, Circle, HookSpinWeight);
		InOutPole = FMath::Lerp(InOutPole.GetSafeNormal(), (Outward - Up * 0.4f).GetSafeNormal(), HookSpinWeight);
	}
	if (HookChainWeight > 0.0f)
	{
		// Along the chain: toward the hook, never far down or up; the right hand in front, the left behind it.
		FVector Toward = HookAimLocal - Shoulder;
		const float Rise = FMath::Clamp(static_cast<float>(FVector::DotProduct(Toward.GetSafeNormal(), Up)), -0.3f, 0.4f);
		FVector Flat = Toward - Up * FVector::DotProduct(Toward, Up);
		Flat = Flat.IsNearlyZero(0.01f) ? Forward : Flat.GetSafeNormal();
		Toward = Flat * FMath::Sqrt(1.0f - Rise * Rise) + Up * Rise;
		float Out = bRight ? 0.97f : 0.84f;
		FVector Inward = -Outward * Reach * (bRight ? 0.08f : 0.18f) - Up * Reach * (bRight ? 0.0f : 0.1f);
		if (HookReelWeight > 0.0f)
		{
			// Hand over hand: each hand reaches out and hauls back to the chest in turn.
			const float Stroke = 0.5f + 0.5f * FMath::Sin(HookReelTime * 15.0f + (bRight ? 0.0f : UE_PI));
			Out = FMath::Lerp(Out, FMath::Lerp(0.38f, 0.98f, Stroke), HookReelWeight);
			Inward -= Up * Reach * 0.12f * (1.0f - Stroke) * HookReelWeight;
		}
		const FVector Target = Shoulder + Toward * Reach * Out + Inward;
		const FVector Pole = (Outward * 0.4f - Up).GetSafeNormal();
		InOutTarget = FMath::Lerp(InOutTarget, Target, HookChainWeight);
		InOutPole = FMath::Lerp(InOutPole.GetSafeNormal(), Pole, HookChainWeight);
	}
	if (InOutPole.SizeSquared() < 0.01f)
	{
		InOutPole = Outward;
	}
}

void UChaosImpactPuppetComponent::PrepareDrivePose()
{
	const AActor* Owner = GetOwner();
	if ((DriveHoldWeight <= 0.0f && DrivePointWeight <= 0.0f) || !Owner)
	{
		return;
	}
	const FTransform& ToWorld = GetComponentTransform();
	DriveHoldLocal = ToWorld.InverseTransformPosition(DriveHoldPoint);
	DrivePointLocal = ToWorld.InverseTransformPosition(DrivePointAt);
	DriveForward = ToWorld.InverseTransformVectorNoScale(Owner->GetActorForwardVector()).GetSafeNormal();
	DriveUp = ToWorld.InverseTransformVectorNoScale(FVector::UpVector).GetSafeNormal();
	DriveBallRadius = 24.0f / FMath::Max(static_cast<float>(ToWorld.GetScale3D().X), 0.01f);
}

void UChaosImpactPuppetComponent::DriveArm(const bool bRight, const FVector& Shoulder, const FVector& Outward,
	const float Reach, FVector& InOutTarget, FVector& InOutPole) const
{
	const FVector& Forward = DriveForward;
	const FVector& Up = DriveUp;
	if (DriveHoldWeight > 0.0f)
	{
		// Cupped round the ball from either side, a little under and behind it, elbows out and down.
		const FVector Hold = DriveHoldLocal + Outward * DriveBallRadius * 1.05f - Up * DriveBallRadius * 0.45f
			- Forward * DriveBallRadius * 0.25f;
		InOutTarget = FMath::Lerp(InOutTarget, Hold, DriveHoldWeight);
		InOutPole = FMath::Lerp(InOutPole.GetSafeNormal(), (Outward * 0.7f - Up * 0.7f).GetSafeNormal(), DriveHoldWeight);
	}
	if (DrivePointWeight > 0.0f)
	{
		FVector Target;
		FVector Pole;
		if (bRight)
		{
			// Reaching out after the ball, never down past the waist or straight up.
			FVector Toward = DrivePointLocal - Shoulder;
			const float Rise = FMath::Clamp(static_cast<float>(FVector::DotProduct(Toward.GetSafeNormal(), Up)), -0.2f, 0.6f);
			FVector Flat = Toward - Up * FVector::DotProduct(Toward, Up);
			Flat = Flat.IsNearlyZero(0.01f) ? Forward : Flat.GetSafeNormal();
			Toward = Flat * FMath::Sqrt(1.0f - Rise * Rise) + Up * Rise;
			Target = Shoulder + Toward * Reach * 0.98f;
			Pole = (Outward * 0.5f - Up * 0.8f).GetSafeNormal();
		}
		else
		{
			// The other fist drawn back to the hip, bracing.
			Target = Shoulder + (Outward * 0.35f - Up * 0.8f - Forward * 0.4f).GetSafeNormal() * Reach * 0.8f;
			Pole = (Outward * 0.6f - Forward * 0.6f).GetSafeNormal();
		}
		InOutTarget = FMath::Lerp(InOutTarget, Target, DrivePointWeight);
		InOutPole = FMath::Lerp(InOutPole.GetSafeNormal(), Pole, DrivePointWeight);
	}
	if (InOutPole.SizeSquared() < 0.01f)
	{
		InOutPole = Outward;
	}
}

void UChaosImpactPuppetComponent::PlaceHeldBalls()
{
	// Held balls sit in these palms; they are attached to the source hands, so they are moved here every frame.
	for (const bool bRight : {true, false})
	{
		USceneComponent* Ball = (bRight ? RightHeldBall : LeftHeldBall).Get();
		FVector Palm;
		if (Ball && Ball->IsVisible() && GetPalmLocation(bRight, Palm))
		{
			if (bRight && DriveHoldWeight > 0.0f && GetWorld() && !AuthoredMesh && !bFloating)
			{
				// A drive ball floats between the cupped hands, bobbing.
				const float Bob = FMath::Sin(static_cast<float>(GetWorld()->GetTimeSeconds()) * 5.0f) * 2.5f;
				Palm = FMath::Lerp(Palm, DriveHoldPoint + FVector::UpVector * Bob, DriveHoldWeight);
			}
			Ball->SetWorldLocation(Palm);
		}
	}
}

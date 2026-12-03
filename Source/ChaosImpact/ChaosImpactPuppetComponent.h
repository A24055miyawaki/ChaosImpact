#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "ChaosImpactPuppetComponent.generated.h"

class UMaterialInstanceDynamic;
class UMeshComponent;
class UMaterialInterface;
class UPoseableMeshComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class UTexture;
class UAnimSequenceBase;

/**
 * The player's visible body: the character model from Content/ChaosImpact/Character, built from a static body and
 * four separately skinned limbs (the source file has no hips or spine joining them).
 *
 * It copies the pose of the character's own (hidden) skeletal mesh every frame. That mesh keeps running the usual
 * locomotion and throw animations, so walking, running, jumping and throwing keep exactly the timing gameplay
 * relies on; this component only reaches each hand and foot toward where that skeleton puts it, scaled to these
 * limbs, and bobs and leans the body with its hips and spine. Presentation only, on every machine.
 */
UCLASS(ClassGroup=(ChaosImpact))
class UChaosImpactPuppetComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UChaosImpactPuppetComponent();

	/**
	 * Builds the parts of roster character CharacterIndex under this component. False when an asset or a bone is
	 * missing (nothing is shown then).
	 */
	bool Initialize(USkeletalMeshComponent* InSource, int32 CharacterIndex = 0);
	int32 GetCharacterIndex() const { return CharacterIndex; }
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;
	bool IsReady() const { return bReady; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	/**
	 * Copies the source skeleton's current pose; TickComponent does this every frame. bPushNow sends the limbs' bones
	 * to the renderer at once, for a caller posing it in a paused world where the limbs do not tick.
	 */
	void UpdatePose(bool bPushNow = false, float AnimationDeltaSeconds = -1.0f);
	/** Non-humanoid characters play their supplied clips rather than copying HumanIK joints. */
	bool HasAuthoredAnimations() const { return AuthoredMesh != nullptr; }
	/** Static floating characters keep both balls on fixed fingertip sockets, including during a throw cue. */
	bool HasFixedCarrySockets() const { return bFloating; }
	bool HasFootCarry() const { return bHandstand; }
	/** A visible fingertip or foot attachment; false for characters using the standard animated source hand. */
	bool GetModelCarryAttachment(USceneComponent*& OutParent, FName& OutSocket, FVector& OutOffset) const;
	USceneComponent* GetFixedCarryComponent() const;
	USkeletalMeshComponent* GetAuthoredMesh() const { return AuthoredMesh; }
	void PlaySelectionAppeal();
	/** A pose of its own when chosen on the select screen: an authored model's appeal, or a skinned one's clip (A_<Prefix>_Select). */
	bool HasSelectionAppeal() const { return AuthoredMesh != nullptr || SkinnedAppealClip != nullptr; }
	void PlayAuthoredThrow(bool bNova, float ReleaseDelaySeconds);
	FName GetAuthoredState() const { return AuthoredState; }
	bool GetAuthoredMouthLocation(FVector& OutLocation) const;

	/** 0 red, 1 blue, 2 yellow, 3 green: the team colours used everywhere else. */
	void SetColourIndex(int32 Index);
	/**
	 * カスタムカラー: one colour per part of this character (ChaosImpactCustomColour), alpha 0 = that part as it is.
	 * The light and shade of the model stay; the parts' materials do the recolouring (PartColour0-5).
	 */
	void SetCustomColours(const TArray<FLinearColor>& PartColours);
	bool HasCustomColours() const;
	/** ペイント: the model's meshes drawn on, each with its material slots' layers (-1: not drawn on). */
	struct FPaintPiece
	{
		const UMeshComponent* Mesh = nullptr;
		TArray<int32> SlotLayers;
		/** Per slot (when set): its UVs as the picture is laid on them, UV * (X, Y) + (Z, W). マグ・カープ's coffee has UVs
		 * twice the picture's size (its own waves use them); its picture is taken at half (see M_CI_Cap_Coffee's paint). */
		TArray<FVector4f> SlotUVTransforms;
	};
	void GetPaintPieces(TArray<FPaintPiece>& Out) const;
	/** How many pictures the model has (one per material it is drawn with; the limbs' model, one for all). */
	int32 GetPaintLayerCount() const;
	/** The pictures over the model's colours, one per layer (null: nothing drawn there). */
	void SetPaintLayers(const TArray<UTexture*>& Layers);
	int32 GetColourIndex() const { return ColourIndex; }
	/** How strictly the right hand goes to the source skeleton's own hand (1 while a thrown ball is still held). */
	void SetRightHandExactWeight(float Weight) { RightHandExactWeight = FMath::Clamp(Weight, 0.0f, 1.0f); }
	/** 0-1: both arms raised straight up over the head (holding something big up there), over whatever the pose is. */
	void SetArmsRaised(float Weight) { ArmsRaisedWeight = FMath::Clamp(Weight, 0.0f, 1.0f); }
	/**
	 * Drive ball poses (weights 0-1, over whatever the pose is; points in world space). Hold: both hands cupped round
	 * HoldPoint in front of the chest, the ball in the right hand floating there between them. Point: the right arm
	 * reaches out toward PointAt, guiding the ball, and the left fist is pulled back to the hip.
	 */
	void SetDrivePose(float HoldWeight, const FVector& HoldPoint, float PointWeight, const FVector& PointAt);
	/**
	 * Hook ball poses (weights 0-1, over whatever the pose is). Spin: the right hand swings the hook round over the head
	 * (SpinAngle, radians). Chain: both arms reach along the chain toward AimAt (world space), the right one in front.
	 * Reel: on the chain, the hands pull it in hand over hand (ReelTime drives the rhythm).
	 */
	void SetHookPose(float SpinWeight, float SpinAngle, float ChainWeight, const FVector& AimAt, float ReelWeight, float ReelTime);
	/** Shows or hides the five parts only; balls attached elsewhere keep their own visibility. */
	void SetPartsVisible(bool bShow);
	/** マイキャラ: its parts on the body and its body's colours (kept till the model is ready). */
	void SetMyCharaLook(const struct FChaosImpactMyCharaLook& Look);
	/** マイキャラ: its parts (null until they are on). */
	class UChaosImpactMyCharaParts* GetMyCharaParts() const { return MyCharaParts; }
	void SetPartsOverlayMaterial(UMaterialInterface* Material);
	/** Where a held ball sits in this hand, in world space. False before the first pose. */
	bool GetPalmLocation(bool bRightHand, FVector& OutLocation) const;
	/** The balls shown in the hands; each frame they are moved into these palms after the pose is solved. */
	void SetHeldBalls(USceneComponent* RightBall, USceneComponent* LeftBall);
	/** Tuck the hands and feet toward the belly, retaining the character's face and silhouette. */
	void SetBallPose(bool bActive);
	void SetTacklePose(float Weight) { TackleWeight=FMath::Clamp(Weight,0.f,1.f); }

private:
	bool InitializeAuthored(USkeletalMesh* Mesh);
	void UpdateAuthoredPose(float DeltaSeconds);
	void SetAuthoredState(FName State, bool bRestart = false);
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> AuthoredMesh;
	/** Swim, Appeal, Ball, Nova, Swing. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> AuthoredClips;
	FName AuthoredState = NAME_None;
	float AuthoredTime = 0.0f;
	float AuthoredThrowRemaining = 0.0f;
	float AuthoredAppealRemaining = 0.0f;
	float AuthoredThrowRate = 1.0f;
	float AuthoredThrowAge = 0.0f;
	float AuthoredReleaseDelay = 0.18f;
	bool bAuthoredNovaThrow = false;
	bool bBirdAuthored = false;
	uint64 AuthoredAdvancedFrame = MAX_uint64;
	bool bBallPose = false;
	float TackleWeight = 0;
	void ApplyBallPose();
	struct FLimbChain
	{
		/** Joint names in the limb's own skeleton, from its root: shoulder/hip, elbow/knee, hand/ankle. */
		FName Joints[3];
		FTransform Reference[3];
		float UpperLength = 1.0f;
		float LowerLength = 1.0f;
		/** Source skeleton bones for the same joints. */
		int32 SourceJoints[3] = {INDEX_NONE, INDEX_NONE, INDEX_NONE};
		/** Limb length here over the source skeleton's, so a pose keeps its angles on longer or shorter limbs. */
		float LengthRatio = 1.0f;
		FVector SolvedEnd = FVector::ZeroVector;
		FVector SolvedMid = FVector::ZeroVector;
		bool bSolved = false;
	};

	/** A bone of a skinned model that turns with one of the source skeleton's bones. */
	struct FDrivenBone
	{
		FName Name;
		int32 Source = INDEX_NONE;
		/** Component-space rotations in the reference pose (the source's in this component's space). */
		FQuat Reference = FQuat::Identity;
		FQuat SourceReference = FQuat::Identity;
	};

	UPoseableMeshComponent* CreateLimb(const TCHAR* AssetName);
	UPoseableMeshComponent* CreatePoseable(USkeletalMesh* Mesh);
	bool InitializeSkinned(USkeletalMesh* Mesh);
	void UpdateSkinnedPose();
	void PlaceHeldBalls();
	FQuat SourceRotation(int32 BoneIndex) const;
	FQuat SourceReferenceRotation(int32 BoneIndex) const;
	bool SetUpChain(FLimbChain& Chain, UPoseableMeshComponent* Limb, const TCHAR* JointPrefix, bool bArm, bool bLeft);
	/** Two-bone reach from Root toward Target, the middle joint bending toward Pole. */
	static void SolveTwoBone(const FVector& Root, const FVector& Target, const FVector& Pole, float UpperLength,
		float LowerLength, FVector& OutMid, FVector& OutEnd);
	void PoseChain(FLimbChain& Chain, UPoseableMeshComponent* Limb, const FQuat& BaseRotation, const FVector& Root,
		const FVector& Mid, const FVector& End, bool bKeepEndFlat);
	FVector SourceLocation(int32 BoneIndex) const;
	FVector SourceReferenceLocation(int32 BoneIndex) const;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Source;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(Transient)
	TObjectPtr<UPoseableMeshComponent> ArmL;

	UPROPERTY(Transient)
	TObjectPtr<UPoseableMeshComponent> ArmR;

	UPROPERTY(Transient)
	TObjectPtr<UPoseableMeshComponent> LegL;

	UPROPERTY(Transient)
	TObjectPtr<UPoseableMeshComponent> LegR;

	/** The whole model, for a skinned character. */
	UPROPERTY(Transient)
	TObjectPtr<UPoseableMeshComponent> Skin;

	/** A skinned character's own select-screen clip, played on a copy of the model shown in its place while it lasts. */
	UPROPERTY(Transient)
	TObjectPtr<class UAnimSequenceBase> SkinnedAppealClip;
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> SkinnedAppealMesh;
	float SkinnedAppealRemaining = 0.0f;
	void EndSkinnedAppeal();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Material;

	/** A rigid model keeps each slot's own material (a head can have its own texture); each gets the colour. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> SlotMaterials;

	TWeakObjectPtr<USceneComponent> RightHeldBall;
	TWeakObjectPtr<USceneComponent> LeftHeldBall;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTexture>> ColourTextures;

	/** カスタムカラー (SetCustomColours): put into every material of the model once it is built. */
	TArray<FLinearColor> CustomColours;
	/** ペイント (SetPaintLayers), and the materials that show each layer. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTexture>> PaintTextures;
	TArray<UMaterialInstanceDynamic*> PaintLooks();
	void ApplyPaint();
	bool bCustomColoursDirty = false;
	/** An authored model's own slot materials, made adjustable for the custom colours. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> AuthoredMaterials;
	void ApplyCustomColours();

	FLimbChain ChainArmL;
	FLimbChain ChainArmR;
	FLimbChain ChainLegL;
	FLimbChain ChainLegR;
	int32 SourcePelvis = INDEX_NONE;
	int32 SourceNeck = INDEX_NONE;
	/** Where the body turns when it leans: between the hips. */
	FVector BodyPivot = FVector::ZeroVector;
	/** Distance from the body's centre line a hanging hand keeps, so arms do not sink into the round body. */
	float BodyRadius = 24.0f;
	/**
	 * (2026-12-01) A skinned character whose belly is wider than its shoulders (どんぐりす): how far out from its middle
	 * (cm) a hanging hand is kept, so it rests beside the belly instead of in it. 0: as the source pose has it.
	 */
	float SkinnedHandKeepOut = 0.0f;
	float RightHandExactWeight = 0.0f;
	float ArmsRaisedWeight = 0.0f;
	/** Where a raised arm's hand goes, reaching up and a little out from its shoulder, and which way its elbow points. */
	void RaiseArm(const FVector& Shoulder, const FVector& Outward, float Reach, FVector& InOutTarget, FVector& InOutPole) const;
	float DriveHoldWeight = 0.0f;
	float DrivePointWeight = 0.0f;
	FVector DriveHoldPoint = FVector::ZeroVector;
	FVector DrivePointAt = FVector::ZeroVector;
	/** The drive pose's points and the owner's facing, in this component's space, worked out once per pose. */
	FVector DriveHoldLocal = FVector::ZeroVector;
	FVector DrivePointLocal = FVector::ZeroVector;
	FVector DriveForward = FVector::ForwardVector;
	FVector DriveUp = FVector::UpVector;
	/** A held ball's radius in this component's units (to cup the hands round it). */
	float DriveBallRadius = 18.0f;
	void PrepareDrivePose();
	float HookSpinWeight = 0.0f;
	float HookSpinAngle = 0.0f;
	float HookChainWeight = 0.0f;
	float HookReelWeight = 0.0f;
	float HookReelTime = 0.0f;
	FVector HookAimAt = FVector::ZeroVector;
	/** The hook poses' aim and the owner's facing, in this component's space, worked out once per pose. */
	FVector HookAimLocal = FVector::ZeroVector;
	FVector HookForward = FVector::ForwardVector;
	FVector HookUp = FVector::UpVector;
	void PrepareHookPose();
	void HookArm(bool bRight, const FVector& Shoulder, const FVector& Outward, float Reach, FVector& InOutTarget,
		FVector& InOutPole) const;
	/** Where an arm goes in the drive poses (bRight: the guiding arm). */
	void DriveArm(bool bRight, const FVector& Shoulder, const FVector& Outward, float Reach, FVector& InOutTarget,
		FVector& InOutPole) const;
	/** The colour that stands for this model (its team's on the HUD). */
	int32 ColourIndex = INDEX_NONE;
	/** The colour the model is drawn in (the same, unless it always wears its first: ChaosImpactRoster::WearsFirstColour). */
	int32 LookIndex = INDEX_NONE;
	int32 CharacterIndex = 0;
	UPROPERTY() TObjectPtr<class UChaosImpactMyCharaParts> MyCharaParts;
	TArray<uint8> MyCharaShown;
	bool bMyCharaPending = false;
	void ApplyMyChara();
	/** A single rigid mesh with no limbs (see EChaosImpactModelKind). */
	bool bRigid = false;
	bool bFloating = false;
	bool bSkinned = false;
	bool bHandstand = false;
	/** Skinned model: hips, spine, neck, head and shoulders, parents first. */
	TArray<FDrivenBone> DrivenBody;
	FDrivenBone DrivenLegs[2];
	FVector HipsReference = FVector::ZeroVector;
	/** Hips height here over the source pelvis height. */
	float HeightRatio = 1.0f;
	/** Skinned model with knee and ankle joints (Character1_*Leg, *Foot): legs follow the source's steps like arms. */
	bool bSkinnedLegChains = false;
	/** Skinned model: from each thigh joint to the floor, in the reference pose. */
	float LegLengths[2] = {1.0f, 1.0f};
	/** From the hand joint toward the fingers, in model units, where a held ball sits. */
	float PalmOffset = 9.0f;
	bool bReady = false;
};

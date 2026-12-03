#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ChaosImpactRoyaleField.generated.h"

class AChaosImpactStageBase;
class UMaterialInterface;
class UMeshComponent;
class UPrimitiveComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * バトルロイヤル's field (2026-11-23): the chosen VS stage stays as it is in the middle, its outer walls opened, and round it
 * open ground out to a square six times a stage's area (FieldHalfExtent), with its own cover, ball pads and start points,
 * walled at its edge. The closing area (AChaosImpactSuddenDeathZone::BeginRoyale) ends on the stage itself.
 *
 * The server spawns it at the stage's middle (on the floor) and it replicates; every machine builds the same ground from
 * the stage's number and opens the stage itself (the walls and what stood outside them are put out of sight and out of the
 * way, and put back when the field goes).
 */
UCLASS(NotPlaceable)
class AChaosImpactRoyaleField : public AActor
{
	GENERATED_BODY()

public:
	AChaosImpactRoyaleField();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Tick(float DeltaSeconds) override;

	/** Half the width of a square field six times a standard stage's area (3000 half): sqrt(6) times as wide. */
	static constexpr float FieldHalfExtent = 7350.0f;

	/**
	 * Each stage's field has its own outline: a square, cut corners, rounded corners or notched corners (its half width
	 * grows to keep the area six times a stage's).
	 */
	enum class EOutline : uint8 { Square, Bevel, Round, Notch };
	static EOutline GetOutline(int32 Stage);
	/** How far the corner is cut (Bevel), its radius (Round) or the notch's side (Notch). */
	static float GetCornerSize(int32 Stage);
	/** The field's half width round this stage. */
	static float GetHalfExtentFor(int32 Stage);
	float GetHalfExtent() const { return GetHalfExtentFor(StageIndex); }

	/** Before it is spawned (deferred): which stage stands in the middle, and its half width. */
	void Setup(int32 InStageIndex, float InInnerHalf);
	int32 GetStageIndex() const { return StageIndex; }

	/** The field standing in this world (null when there is none). */
	static AChaosImpactRoyaleField* Get(const UWorld* World);

	/** Start points on the floor: twelve round the edge of the field, every 30 degrees, first straight east. */
	TArray<FVector> GetSpawnPoints() const;
	/** Ball pads out on the new ground (the stage keeps its own). */
	TArray<FVector> GetBallPoints() const;
	/** (Host) Where the area's last circle (of this radius) will stand: a random spot on open ground, mostly on the field. */
	FVector PickZoneFinal(float Radius, const TArray<FVector>& BallPoints = TArray<FVector>()) const;
	/** Past the field's walls, or fallen through the stage's own floor. */
	bool IsOutside(const FVector& Location) const;

	/** Whether the stage in the middle has been opened on this machine yet. */
	bool IsStageOpened() const { return bOpened; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UPROPERTY(ReplicatedUsing=OnRep_Layout)
	int32 StageIndex = 0;

	UPROPERTY(ReplicatedUsing=OnRep_Layout)
	float InnerHalf = 0.0f;

	UFUNCTION()
	void OnRep_Layout();

	/** A look for the new ground: a mesh and its materials, taken from the stage's own parts (or a flat colour). */
	struct FLook
	{
		UStaticMesh* Mesh = nullptr;
		TArray<UMaterialInterface*> Materials;
		FLinearColor Color = FLinearColor::Gray;
		bool bCylinder = false;
	};

	void Build();
	bool OpenStage();
	void RestoreStage();
	/** The stage's own looks: what its floor, walls and cover are made of (the same textures and colours out here). */
	void TakeLooks(AChaosImpactStageBase* From, UPrimitiveComponent* FloorPart, UPrimitiveComponent* AltFloorPart);
	/** A tree in the stage's own look: a trunk and three tiers of foliage (the foliage lets balls through). */
	void AddTree(const FString& Name, const FVector& Foot, float Scale);
	/** More ball pads, on every patch of open ground on a grid across the new ground (after everything stands). */
	void AddOpenPads();
	/** ステージ1: (host) warp pads out on the new ground too, linked to the stage's own. */
	void AddWarpPads(AActor* StageActor);
	TArray<TWeakObjectPtr<AActor>> WarpPads;
	/** The ground's walls and cover, in the stage's looks: each stage its own layout. */
	void BuildLayout();
	void BuildOutline();
	void LayoutArena();
	void LayoutHarbour();
	void LayoutRuins();
	void LayoutCity();
	void LayoutSnowfield();
	void LayoutFoundry();
	void LayoutCastle();
	void LayoutBeach();
	void LayoutHall();
	UStaticMeshComponent* AddPiece(const FString& Name, const FVector& Location, const FVector& Size, const FRotator& Rotation, const FLook& Look,
		bool bCollision = true);

	UStaticMeshComponent* AddBlock(const FString& Name, const FVector& Location, const FVector& Size, float Yaw, const FLook& Look,
		bool bCollision = true);
	/** The same block in each of the four quarters (rotated about the middle). */
	void AddQuartered(const FString& Name, const FVector& Location, const FVector& Size, float Yaw, const FLook& Look, bool bCollision = true);
	/** A stretch of the outer wall from one corner to the next (in the field's frame, on the floor). */
	void AddWall(const FString& Name, const FVector2D& From, const FVector2D& To);

	/** Points in the east quarter (rotated into the other three). */
	static TArray<FVector> Quartered(const TArray<FVector>& East);

	FLook FloorLook;
	FLook WallLook;
	FLook DeckLook;
	/** Cover in the stage's looks, most used first (at least four: repeated, or flat colours when it has too few). */
	TArray<FLook> CoverLooks;
	FLook PillarLook;
	/** The stage's second floor (the snow stage's ice, a plaza's paving), when the traces met one. */
	FLook AltFloorLook;
	bool bHasAltFloor = false;
	/** Its trees, when it has any (a trunk and the foliage over it). */
	FLook TrunkLook;
	FLook FoliageLook;
	bool bHasTrees = false;
	/** Something flat laid on the stage's floor (a pond, a path, a marking), when it has one. */
	FLook FlatLook;
	bool bHasFlatLook = false;
	/** Ball pads (in the field's frame), set by the layout. */
	TArray<FVector> BallPads;
	const FLook& Cover(int32 Index) const { return CoverLooks[Index % CoverLooks.Num()]; }

	bool bBuilt = false;
	bool bOpened = false;

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Blocks;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CubeMesh;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CylinderMesh;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> FlatMaterial;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> WallFadeMaterial;

	/** The stage this field opened, and what it put away there (to put back). */
	TWeakObjectPtr<AChaosImpactStageBase> Stage;
	struct FPutAway
	{
		TWeakObjectPtr<UMeshComponent> Part;
		bool bWasVisible = true;
		TEnumAsByte<ECollisionEnabled::Type> Collision = ECollisionEnabled::NoCollision;
	};
	TArray<FPutAway> PutAway;
};

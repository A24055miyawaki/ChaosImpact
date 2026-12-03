#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactStageBase.h"
#include "ChaosImpactVersusStage.generated.h"

class USceneComponent;
class UStaticMeshComponent;

/**
 * The standard VS stage (ステージ1): a square arena with symmetric cover, a low centre deck and corner shelters.
 * The server spawns it once and it replicates, so every online member stands on the same geometry.
 *
 * Editing: make a Blueprint of this class and set it as Versus Stage Class on the game mode, or place the
 * stage (or that Blueprint) in the level, which is then used as-is. Every block is an editable component,
 * extra meshes can be added in the Blueprint, and the spawn / ball points are draggable handles.
 */
UCLASS(Blueprintable, meta=(DisplayName="Chaos Impact Versus Stage"))
class AChaosImpactVersusStage : public AChaosImpactStageBase
{
	GENERATED_BODY()

public:
	AChaosImpactVersusStage();
	virtual void OnConstruction(const FTransform& Transform) override;

	virtual TArray<FVector> GetSpawnPoints() const override;
	virtual TArray<FVector> GetBallPoints() const override;

	/**
	 * Where players appear, relative to the stage, on the floor surface. With the stage (or a Blueprint of it)
	 * selected, each point has its own handle in the level viewport and can be dragged into place.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Chaos Impact|Versus Stage", meta=(MakeEditWidget))
	TArray<FVector> SpawnPointOffsets;

	/** Ball pad positions, relative to the stage, on the floor surface. Also draggable in the viewport. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Chaos Impact|Versus Stage", meta=(MakeEditWidget))
	TArray<FVector> BallPointOffsets;

	/** Off: the blocks keep the materials set in the editor instead of being tinted with the built-in colours. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Chaos Impact|Versus Stage")
	bool bApplyDefaultColors = true;

protected:
	virtual void BeginPlay() override;

private:
	UStaticMeshComponent* CreateBlock(const FName& Name, const FVector& Location, const FVector& Size,
		const FRotator& Rotation = FRotator::ZeroRotator, bool bCollision = true);
	void ApplyStageColors();
	/** The four boundary walls (see-through near the camera). */
	static const TArray<FString> BoundaryWallNames;

	UPROPERTY(VisibleAnywhere, Category="Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category="Chaos Impact|Versus Stage")
	TObjectPtr<UStaticMeshComponent> FloorBlock;

	UPROPERTY(VisibleAnywhere, Category="Chaos Impact|Versus Stage")
	TArray<TObjectPtr<UStaticMeshComponent>> MarkingBlocks;

	UPROPERTY(VisibleAnywhere, Category="Chaos Impact|Versus Stage")
	TArray<TObjectPtr<UStaticMeshComponent>> BoundaryBlocks;

	UPROPERTY(VisibleAnywhere, Category="Chaos Impact|Versus Stage")
	TArray<TObjectPtr<UStaticMeshComponent>> DeckBlocks;

	UPROPERTY(VisibleAnywhere, Category="Chaos Impact|Versus Stage")
	TArray<TObjectPtr<UStaticMeshComponent>> BankWallBlocks;

	UPROPERTY(VisibleAnywhere, Category="Chaos Impact|Versus Stage")
	TArray<TObjectPtr<UStaticMeshComponent>> PillarBlocks;

	UPROPERTY(VisibleAnywhere, Category="Chaos Impact|Versus Stage")
	TArray<TObjectPtr<UStaticMeshComponent>> ShelterBlocks;

	UPROPERTY(VisibleAnywhere, Category="Chaos Impact|Versus Stage")
	TArray<TObjectPtr<UStaticMeshComponent>> LowCoverBlocks;

public:
	virtual FStageGrade GetStageGrade() const override;

protected:
	/** (2026-12-02) Every older stage raised to the new ones' level: the existing pieces' looks, and the added detail. */
	void ApplyLookUpgrade();
	/** A stage saved in a level before the look upgrade still carries its old flat material: give it the class's. */
	void ReassertLookUpgrade();
	void BuildDetailPass();
};

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ChaosImpactSoloScatter.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;

/**
 * ソロ (2026-11-22): many copies of one mesh in one material, drawn together (a forest round a glade, the rocks, the
 * stage's blocks). The worlds' stage scripts (_editor/solo/worldkit.py) gather their scenery into these instead of an actor
 * for each part, so a stage of thousands of parts stays light (the phone version too).
 */
UCLASS(meta=(DisplayName="Chaos Impact Solo Scatter"))
class AChaosImpactSoloScatter : public AActor
{
	GENERATED_BODY()

public:
	AChaosImpactSoloScatter();
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, Category="Chaos Impact|Scatter")
	TObjectPtr<UStaticMesh> Mesh;
	UPROPERTY(EditAnywhere, Category="Chaos Impact|Scatter")
	TObjectPtr<UMaterialInterface> Material;
	/** Each copy, in the actor's frame. */
	UPROPERTY(EditAnywhere, Category="Chaos Impact|Scatter")
	TArray<FTransform> Instances;
	/** Solid (blocks characters and balls). */
	UPROPERTY(EditAnywhere, Category="Chaos Impact|Scatter")
	bool bCollide = false;
	UPROPERTY(EditAnywhere, Category="Chaos Impact|Scatter")
	bool bShadow = true;
	UPROPERTY(EditAnywhere, Category="Chaos Impact|Scatter")
	bool bVisible = true;
	/** Tags for the copies' component (CI.Mirror: balls bounce off at full speed). */
	UPROPERTY(EditAnywhere, Category="Chaos Impact|Scatter")
	TArray<FName> PartTags;

private:
	void Rebuild();

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> Copies;
};

#include "ChaosImpactSoloScatter.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

AChaosImpactSoloScatter::AChaosImpactSoloScatter()
{
	PrimaryActorTick.bCanEverTick = false;
	Copies = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Copies"));
	SetRootComponent(Copies);
	Copies->SetMobility(EComponentMobility::Static);
}

void AChaosImpactSoloScatter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Rebuild();
}

void AChaosImpactSoloScatter::BeginPlay()
{
	Super::BeginPlay();
	if (Copies && Copies->GetInstanceCount() != Instances.Num())
	{
		// (Not built in the editor: built now, movable so it may be.)
		Copies->SetMobility(EComponentMobility::Movable);
		Rebuild();
	}
}

void AChaosImpactSoloScatter::Rebuild()
{
	if (!Copies)
	{
		return;
	}
	Copies->ClearInstances();
	Copies->SetStaticMesh(Mesh);
	// No material: the mesh's own (a pack's car, a building). Not drawn only when it is an invisible wall (bVisible off).
	if (Material)
	{
		Copies->SetMaterial(0, Material);
	}
	Copies->ComponentTags = PartTags;
	Copies->SetCastShadow(bShadow && bVisible);
	Copies->SetVisibility(bVisible);
	Copies->SetHiddenInGame(!bVisible);
	if (bCollide)
	{
		Copies->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Copies->SetCollisionObjectType(ECC_WorldStatic);
	}
	else
	{
		Copies->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Copies->bAffectDistanceFieldLighting = false;
	}
	Copies->SetCanEverAffectNavigation(false);
	Copies->AddInstances(Instances, false, false);
}

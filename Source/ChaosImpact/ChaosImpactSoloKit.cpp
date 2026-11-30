#include "ChaosImpactSoloKit.h"

#include "ChaosImpactCharacter.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	UStaticMesh* Shape(const TCHAR* Path)
	{
		return LoadObject<UStaticMesh>(nullptr, Path);
	}
}

UStaticMesh* ChaosImpactSoloKit::Cube() { static TWeakObjectPtr<UStaticMesh> M; if (!M.IsValid()) { M = Shape(TEXT("/Engine/BasicShapes/Cube.Cube")); } return M.Get(); }
UStaticMesh* ChaosImpactSoloKit::Cylinder() { static TWeakObjectPtr<UStaticMesh> M; if (!M.IsValid()) { M = Shape(TEXT("/Engine/BasicShapes/Cylinder.Cylinder")); } return M.Get(); }
UStaticMesh* ChaosImpactSoloKit::Sphere() { static TWeakObjectPtr<UStaticMesh> M; if (!M.IsValid()) { M = Shape(TEXT("/Engine/BasicShapes/Sphere.Sphere")); } return M.Get(); }
UStaticMesh* ChaosImpactSoloKit::Cone() { static TWeakObjectPtr<UStaticMesh> M; if (!M.IsValid()) { M = Shape(TEXT("/Engine/BasicShapes/Cone.Cone")); } return M.Get(); }
UStaticMesh* ChaosImpactSoloKit::Plane() { static TWeakObjectPtr<UStaticMesh> M; if (!M.IsValid()) { M = Shape(TEXT("/Engine/BasicShapes/Plane.Plane")); } return M.Get(); }

UMaterialInstanceDynamic* ChaosImpactSoloKit::Paint(UObject* Outer, const TCHAR* Master, const FLinearColor& Color)
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, Master);
	UMaterialInstanceDynamic* Made = Base ? UMaterialInstanceDynamic::Create(Base, Outer) : nullptr;
	if (Made)
	{
		Made->SetVectorParameterValue(TEXT("Color"), Color);
	}
	return Made;
}

UMaterialInstanceDynamic* ChaosImpactSoloKit::Glow(UObject* Outer, const FLinearColor& Color, const float Intensity)
{
	UMaterialInstanceDynamic* Made = Paint(Outer, MatNeon, Color);
	if (Made)
	{
		Made->SetScalarParameterValue(TEXT("Intensity"), Intensity);
	}
	return Made;
}

UMaterialInstanceDynamic* ChaosImpactSoloKit::Warn(UObject* Outer, const bool bLane, const FLinearColor& Color, const float Aspect)
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, MatWarnArea);
	UMaterialInstanceDynamic* Made = Base ? UMaterialInstanceDynamic::Create(Base, Outer) : nullptr;
	if (Made)
	{
		Made->SetScalarParameterValue(TEXT("Lane"), bLane ? 1.0f : 0.0f);
		Made->SetScalarParameterValue(TEXT("Progress"), 0.0f);
		Made->SetScalarParameterValue(TEXT("Opacity"), 0.0f);
		if (bLane)
		{
			Made->SetScalarParameterValue(TEXT("Aspect"), Aspect);
			Made->SetVectorParameterValue(TEXT("Color"), Color);
		}
	}
	return Made;
}

UMaterialInstanceDynamic* ChaosImpactSoloKit::SnowPaint(UObject* Outer, const FLinearColor& Shade, const FLinearColor& Light)
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, MatSnow);
	UMaterialInstanceDynamic* Made = Base ? UMaterialInstanceDynamic::Create(Base, Outer) : nullptr;
	if (Made)
	{
		Made->SetVectorParameterValue(TEXT("Shade"), Shade);
		Made->SetVectorParameterValue(TEXT("Light"), Light);
	}
	return Made;
}

UMaterialInstanceDynamic* ChaosImpactSoloKit::MistPaint(UObject* Outer, const FLinearColor& Color, const float Opacity, const FVector& Drift)
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, MatMist);
	UMaterialInstanceDynamic* Made = Base ? UMaterialInstanceDynamic::Create(Base, Outer) : nullptr;
	if (Made)
	{
		Made->SetVectorParameterValue(TEXT("Color"), Color);
		Made->SetScalarParameterValue(TEXT("Opacity"), Opacity);
		Made->SetVectorParameterValue(TEXT("Drift"), FLinearColor(Drift.X, Drift.Y, Drift.Z, 0.0f));
	}
	return Made;
}

UStaticMeshComponent* ChaosImpactSoloKit::Part(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh, UMaterialInterface* Material,
	const FVector& Where, const FVector& Scale, const FRotator& Turn, const bool bCollide)
{
	if (!Owner || !Mesh)
	{
		return nullptr;
	}
	UStaticMeshComponent* Made = NewObject<UStaticMeshComponent>(Owner);
	Made->SetMobility(EComponentMobility::Movable);
	Made->SetupAttachment(Parent ? Parent : Owner->GetRootComponent());
	Made->SetStaticMesh(Mesh);
	Made->SetRelativeLocationAndRotation(Where, Turn);
	Made->SetRelativeScale3D(Scale);
	if (Material)
	{
		for (int32 Slot = 0; Slot < FMath::Max(Made->GetNumMaterials(), 1); ++Slot)
		{
			Made->SetMaterial(Slot, Material);
		}
	}
	if (bCollide)
	{
		Made->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Made->SetCollisionObjectType(ECC_WorldStatic);
	}
	else
	{
		Made->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Made->SetGenerateOverlapEvents(false);
	}
	Made->SetCanEverAffectNavigation(false);
	Made->RegisterComponent();
	Owner->AddInstanceComponent(Made);
	return Made;
}

UStaticMeshComponent* ChaosImpactSoloKit::Block(AActor* Owner, USceneComponent* Parent, UMaterialInterface* Material, const FVector& Centre,
	const FVector& Size, const float Yaw, const bool bCollide)
{
	return Part(Owner, Parent, Cube(), Material, Centre, Size / 100.0f, FRotator(0.0f, Yaw, 0.0f), bCollide);
}

UStaticMeshComponent* ChaosImpactSoloKit::Column(AActor* Owner, USceneComponent* Parent, UMaterialInterface* Material, const FVector& Foot,
	const float Radius, const float Height, const bool bCollide)
{
	return Part(Owner, Parent, Cylinder(), Material, Foot + FVector(0.0f, 0.0f, Height * 0.5f),
		FVector(Radius / 50.0f, Radius / 50.0f, Height / 100.0f), FRotator::ZeroRotator, bCollide);
}

UStaticMeshComponent* ChaosImpactSoloKit::Decal(AActor* Owner, USceneComponent* Parent, UMaterialInterface* Material, const FVector& Centre,
	const FVector2D& Size, const float Yaw)
{
	UStaticMeshComponent* Made = Part(Owner, Parent, Plane(), Material, Centre, FVector(Size.X / 100.0f, Size.Y / 100.0f, 1.0f),
		FRotator(0.0f, Yaw, 0.0f), false);
	if (Made)
	{
		Made->SetCastShadow(false);
	}
	return Made;
}

UPointLightComponent* ChaosImpactSoloKit::Lamp(AActor* Owner, USceneComponent* Parent, const FVector& Where, const FLinearColor& Color,
	const float Intensity, const float Radius)
{
	if (!Owner)
	{
		return nullptr;
	}
	UPointLightComponent* Made = NewObject<UPointLightComponent>(Owner);
	Made->SetMobility(EComponentMobility::Movable);
	Made->SetupAttachment(Parent ? Parent : Owner->GetRootComponent());
	Made->SetRelativeLocation(Where);
	Made->SetLightColor(Color);
	Made->SetIntensity(Intensity);
	Made->SetAttenuationRadius(Radius);
	Made->SetCastShadows(false);
	Made->RegisterComponent();
	Owner->AddInstanceComponent(Made);
	return Made;
}

void ChaosImpactSoloKit::ShowWarning(UStaticMeshComponent* Area, UMaterialInstanceDynamic* Look, const float Progress, const float Strike,
	const float Clock, const float Intensity)
{
	if (!Area)
	{
		return;
	}
	const bool bComing = Progress > 0.0f && Progress < 1.0f;
	const bool bStruck = Strike >= 0.0f && Strike < 1.0f;
	Area->SetVisibility(bComing || bStruck);
	if (!Look || !(bComing || bStruck))
	{
		return;
	}
	// As the VS stages' hazards: fades in, fills from the middle to the edge blinking faster, flashes white as it strikes.
	const float Warn = bComing ? Progress : 0.0f;
	const float Blink = 0.5f + 0.5f * FMath::Sin(Clock * FMath::Lerp(6.0f, 22.0f, Warn * Warn));
	Look->SetScalarParameterValue(TEXT("Progress"), bStruck ? 1.0f : Warn);
	Look->SetScalarParameterValue(TEXT("Flash"), bStruck ? 1.0f - Strike : 0.12f * Blink * Warn);
	Look->SetScalarParameterValue(TEXT("Opacity"), bStruck ? 1.0f - Strike : FMath::Clamp(Warn * 8.0f, 0.0f, 1.0f));
	Look->SetScalarParameterValue(TEXT("Intensity"), Intensity + 1.0f * Blink * Warn);
}

TArray<AChaosImpactCharacter*> ChaosImpactSoloKit::GetCharacters(const UWorld* World)
{
	TArray<AChaosImpactCharacter*> Out;
	if (World)
	{
		for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
		{
			if (!It->IsEliminated())
			{
				Out.Add(*It);
			}
		}
	}
	return Out;
}

bool ChaosImpactSoloKit::HitCharacter(AChaosImpactCharacter* Character, AActor* Source, const FVector& Launch, const float Damage)
{
	if (!Character || Character->IsEliminated() || Character->IsDashing())
	{
		return false;
	}
	const float Applied = Damage > 0.0f ? Character->TakeDamage(Damage, FDamageEvent(), nullptr, Source) : 1.0f;
	if (Applied > 0.0f && !Character->IsEliminated() && !Launch.IsNearlyZero())
	{
		Character->LaunchCharacter(Launch, true, true);
	}
	return Applied > 0.0f;
}

float ChaosImpactSoloKit::Hash(const int32 A, const int32 B, const int32 C)
{
	uint32 H = static_cast<uint32>(A) * 73856093u ^ static_cast<uint32>(B) * 19349663u ^ static_cast<uint32>(C) * 83492791u;
	H ^= H >> 13;
	H *= 0x5bd1e995u;
	H ^= H >> 15;
	return static_cast<float>(H & 0xFFFFu) / 65535.0f;
}

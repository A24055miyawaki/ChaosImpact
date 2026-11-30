#pragma once

#include "CoreMinimal.h"

class AActor;
class AChaosImpactCharacter;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UWorld;

/**
 * ソロ (2026-11-22): what the solo stages' gimmicks (AChaosImpactSoloGimmick) and minigames (AChaosImpactSoloMinigame)
 * are built from when play begins: the engine's basic shapes painted with the project's own materials, glowing parts,
 * lamps, the pale red danger area every hazard warns with, and how a hazard hits someone.
 */
namespace ChaosImpactSoloKit
{
	// The masters the parts are painted with (each takes a "Color").
	inline const TCHAR* const MatGloss = TEXT("/Game/ChaosImpact/Versus/Splash/M_CI_GlossPaint.M_CI_GlossPaint");
	inline const TCHAR* const MatCorrugated = TEXT("/Game/ChaosImpact/Versus/Splash/M_CI_Corrugated.M_CI_Corrugated");
	inline const TCHAR* const MatConcrete = TEXT("/Game/ChaosImpact/Versus/Splash/M_CI_Concrete.M_CI_Concrete");
	inline const TCHAR* const MatPlanks = TEXT("/Game/ChaosImpact/Versus/Splash/M_CI_Planks.M_CI_Planks");
	inline const TCHAR* const MatSteel = TEXT("/Game/ChaosImpact/solo/Stage1/Materials/M_CI_StageWall.M_CI_StageWall");
	inline const TCHAR* const MatFloor = TEXT("/Game/ChaosImpact/solo/Stage1/Materials/M_CI_StageFloor.M_CI_StageFloor");
	inline const TCHAR* const MatNeon = TEXT("/Game/ChaosImpact/solo/Stage1/Materials/M_CI_Neon.M_CI_Neon");
	inline const TCHAR* const MatLit = TEXT("/Game/ChaosImpact/solo/WorldMap/Materials/M_CI_MapLit.M_CI_MapLit");
	inline const TCHAR* const MatMapGlow = TEXT("/Game/ChaosImpact/solo/WorldMap/Materials/M_CI_MapGlow.M_CI_MapGlow");
	inline const TCHAR* const MatSnow = TEXT("/Game/ChaosImpact/solo/Kit/Materials/M_CI_Snow.M_CI_Snow");
	inline const TCHAR* const MatMist = TEXT("/Game/ChaosImpact/solo/Kit/Materials/M_CI_MistCard.M_CI_MistCard");
	/** The danger area (Progress, Flash, Opacity, Intensity; Lane 1 with Aspect, Speed and Color: arrows). */
	inline const TCHAR* const MatWarnArea = TEXT("/Game/ChaosImpact/FX/Kit/M_CIFX_Warn.M_CIFX_Warn");

	CHAOSIMPACT_API UStaticMesh* Cube();
	CHAOSIMPACT_API UStaticMesh* Cylinder();
	CHAOSIMPACT_API UStaticMesh* Sphere();
	CHAOSIMPACT_API UStaticMesh* Cone();
	CHAOSIMPACT_API UStaticMesh* Plane();

	/** A dynamic instance of Master with its Color (and, for the steel, a roughness). */
	CHAOSIMPACT_API UMaterialInstanceDynamic* Paint(UObject* Outer, const TCHAR* Master, const FLinearColor& Color);
	/** Something lit from inside (the neon master). */
	CHAOSIMPACT_API UMaterialInstanceDynamic* Glow(UObject* Outer, const FLinearColor& Color, float Intensity);
	/** A danger area of its own (hidden until shown); bLane: the arrows of a wind lane instead, in Color. */
	CHAOSIMPACT_API UMaterialInstanceDynamic* Warn(UObject* Outer, bool bLane = false, const FLinearColor& Color = FLinearColor(0.6f, 0.85f, 1.0f),
		float Aspect = 4.0f);
	/** Snow that sparkles (the snow master). */
	CHAOSIMPACT_API UMaterialInstanceDynamic* SnowPaint(UObject* Outer, const FLinearColor& Shade, const FLinearColor& Light);
	/** Drifting mist, steam (the mist card master). */
	CHAOSIMPACT_API UMaterialInstanceDynamic* MistPaint(UObject* Outer, const FLinearColor& Color, float Opacity, const FVector& Drift);

	/** A part: Mesh at Where (relative to Parent) at Scale, turned. Collide: blocks everything (characters, balls). */
	CHAOSIMPACT_API UStaticMeshComponent* Part(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh, UMaterialInterface* Material,
		const FVector& Where, const FVector& Scale, const FRotator& Turn = FRotator::ZeroRotator, bool bCollide = false);
	/** A block Size (cm) across, its middle at Centre. */
	CHAOSIMPACT_API UStaticMeshComponent* Block(AActor* Owner, USceneComponent* Parent, UMaterialInterface* Material, const FVector& Centre,
		const FVector& Size, float Yaw = 0.0f, bool bCollide = false);
	/** An upright cylinder standing on Foot. */
	CHAOSIMPACT_API UStaticMeshComponent* Column(AActor* Owner, USceneComponent* Parent, UMaterialInterface* Material, const FVector& Foot,
		float Radius, float Height, bool bCollide = false);
	/** A flat area lying on the floor (the plane), Size across, a little over Centre. */
	CHAOSIMPACT_API UStaticMeshComponent* Decal(AActor* Owner, USceneComponent* Parent, UMaterialInterface* Material, const FVector& Centre,
		const FVector2D& Size, float Yaw = 0.0f);
	CHAOSIMPACT_API UPointLightComponent* Lamp(AActor* Owner, USceneComponent* Parent, const FVector& Where, const FLinearColor& Color,
		float Intensity, float Radius);

	/**
	 * A danger area's look at Progress (0..1 coming, filling to its edge and blinking faster), then struck (Strike 0..1
	 * after: a white flash fading), as every hazard of the VS stages shows it. Hidden when neither.
	 */
	CHAOSIMPACT_API void ShowWarning(UStaticMeshComponent* Area, UMaterialInstanceDynamic* Look, float Progress, float Strike, float Clock,
		float Intensity = 2.6f);

	/** Everyone standing (or in the air) in the world, the eliminated left out. */
	CHAOSIMPACT_API TArray<AChaosImpactCharacter*> GetCharacters(const UWorld* World);
	/**
	 * A hazard's hit: one damage (once; Source is the hazard) and a push (Launch, cm/s), unless dashing (a dash goes
	 * through hazards, as in the VS stages). True if it hit.
	 */
	CHAOSIMPACT_API bool HitCharacter(AChaosImpactCharacter* Character, AActor* Source, const FVector& Launch, float Damage = 1.0f);
	/** A stable little random number 0..1 from integers (the same every time the stage is built). */
	CHAOSIMPACT_API float Hash(int32 A, int32 B = 0, int32 C = 0);
}

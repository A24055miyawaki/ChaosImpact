#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ChaosImpactSuddenDeathZone.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;
class UProceduralMeshComponent;

/**
 * A duel's (or a tournament arena's) sudden death: the floor still in play, a circle round the arena's middle that
 * closes in. It starts out past the corners, sweeps in to the square's sides in its first seconds, then shrinks to
 * nothing by the bell. Its edge is a thin glowing line on the floor, everything outside it washed red
 * (the field stays in view). The host judges who is outside (ChaosImpactGameModeSuddenDeath.cpp); every machine draws
 * it from the replicated start, on the room's shared clock.
 */
UCLASS(NotPlaceable)
class AChaosImpactSuddenDeathZone : public AActor
{
	GENERATED_BODY()

public:
	AChaosImpactSuddenDeathZone();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Tick(float DeltaSeconds) override;

	/** The arena's half width; the circle starts past its corners, reaches its sides after SweepSeconds, nothing at the end. */
	void Begin(float InHalfExtent, double InStartAt, float InTotalSeconds);
	/**
	 * バトルロイヤル's area instead (2026-11-23): round the field's middle, past its corners at first, then closing in by steps
	 * (a wait, a shrink, a wait...) to a small circle by the bell, and on to nothing through sudden death.
	 */
	void BeginRoyale(float InHalfExtent, double InStartAt);
	/**
	 * (2026-11-24) Where the last small circle stands, from the field's middle (drawn at random each match by the host).
	 * Every circle on the way is centred between the middle and there, in step with how far it has shrunk, so each one
	 * still lies inside the one before.
	 */
	void SetRoyaleFinal(const FVector2D& InFinalOffset);
	FVector2D GetRoyaleFinal() const { return FinalOffset; }
	/** The circle's centre now, and the centre of a circle of this radius on the way in. */
	FVector GetCenter() const { return GetCenterFor(GetRadius()); }
	FVector GetCenterFor(float Radius) const;
	bool IsRoyale() const { return bRoyale; }
	/** バトルロイヤル: the next circle it is closing to (or will next close to), how long until it starts / finishes, and
	 * whether it is closing right now. False once there is no further step. */
	bool GetRoyaleStep(float& OutNextRadius, float& OutStepSeconds, bool& bOutClosing) const;
	/** The circle's radius now (on the room's clock). */
	float GetRadius() const;
	bool IsInside(const FVector& Location) const;

	/** Before it starts closing in, and how long its first sweep (corners to sides) takes. */
	static constexpr float DelaySeconds = 1.5f;
	static constexpr float SweepSeconds = 5.0f;
	static constexpr float CornerReach = 1.42f;
	/** Seconds outside the circle before it counts (the HUD's gauge fills in this time). */
	static constexpr float OutSeconds = 1.0f;

	/** The バトルロイヤル steps: until when it waits, until when it then closes, and to what share of the field's half width. */
	struct FRoyaleStep { float WaitUntil; float CloseUntil; float Share; };
	static constexpr float RoyaleStartShare = 1.45f;
	static const FRoyaleStep RoyaleSteps[];
	static const int32 RoyaleStepCount;

private:
	UPROPERTY(Replicated)
	bool bRoyale = false;

	UPROPERTY(Replicated)
	float HalfExtent = 1000.0f;

	UPROPERTY(Replicated)
	FVector2D FinalOffset = FVector2D::ZeroVector;

	UPROPERTY(Replicated)
	double StartAt = 0.0;

	UPROPERTY(Replicated)
	float TotalSeconds = 30.0f;

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> Edge;

	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> Outside;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> EdgeMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> OutsideMaterial;

	/** (2026-11-24) The red cast down onto everything outside the circle, steps and platforms too (M_CI_ZoneDecal); the
	 *  flat wash on the floor stays only when the decal's material cannot be had. Players and balls do not take it. */
	UPROPERTY(Transient)
	TObjectPtr<UDecalComponent> Decal;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DecalMaterial;

	bool bDecalTried = false;
	double NextDecalSweep = 0.0;

	double ServerNow() const;
};

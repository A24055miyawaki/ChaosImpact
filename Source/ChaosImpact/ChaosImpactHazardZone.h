#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/NetSerialization.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactNovaRig.h"
#include "ChaosImpactReplayNet.h"
#include "ChaosImpactHazardZone.generated.h"

class AChaosImpactCharacter;
struct FChaosImpactDuelThrowDamage;
class APawn;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class UAudioComponent;
class UPointLightComponent;
class UProceduralMeshComponent;
class USceneComponent;
class UStaticMeshComponent;

/** One runtime effect shape (engine sphere or cylinder) with its glow material, and spare values for animating it. */
struct FChaosImpactZoneMesh
{
	TWeakObjectPtr<UStaticMeshComponent> Mesh;
	TWeakObjectPtr<UMaterialInstanceDynamic> Material;
	float Angle = 0.0f;
	float Radius = 0.0f;
	float Height = 0.0f;
	float Seed = 1.0f;
};

/**
 * What a special ball leaves behind. The server spawns it, applies the blast or freeze once and runs the
 * burn damage; every machine builds the same effect locally from the replicated type and seed.
 */
UCLASS(NotBlueprintable)
class AChaosImpactHazardZone : public AActor
{
	GENERATED_BODY()

public:
	// (Its multicasts go into a standalone battle's replay recording too.)
	CHAOSIMPACT_RECORD_MULTICASTS()

private:

public:
	AChaosImpactHazardZone();
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/**
	 * Server: detonates a special ball at Location. DirectVictim already took the ball's own hit. Scale sizes the
	 * burst's look (a snowball's size); gameplay reach does not change with it.
	 */
	static AChaosImpactHazardZone* Detonate(UWorld* World, EChaosImpactBallType Type, const FVector& Location,
		APawn* SourcePawn, AActor* DirectVictim, float Scale = 1.0f,
		TSharedPtr<FChaosImpactDuelThrowDamage> ThrowDamage = nullptr,
		EChaosImpactBallType FusionTint = EChaosImpactBallType::Normal, float FusionTintAmount = 0.0f, float ReachScale = 1.0f);
	/**
	 * Server: a small fire on the ground under a flying fire ball (its trail). No blast; it burns like the fire
	 * zone. Leader is the first fire of the same trail, which keeps one burn clock for all of them so standing
	 * where two touch does not burn twice. Returns nullptr over a drop with no ground near.
	 */
	static AChaosImpactHazardZone* SpawnFireTrail(UWorld* World, const FVector& BallLocation, APawn* SourcePawn,
		AChaosImpactHazardZone* Leader, TSharedPtr<FChaosImpactDuelThrowDamage> ThrowDamage = nullptr);
	/** Any machine: true on active frozen ground. Each machine applies the slide to the characters it moves. */
	static bool IsSlipperyAt(const UWorld* World, const FVector& FeetLocation);
	/**
	 * Any machine: how far open black holes draw this character this frame. The thrower and their teammates
	 * are never pulled. Applied where the character is moved, like the slide on ice.
	 */
	static FVector GetBlackHolePullOffset(const UWorld* World, AActor* Character, float DeltaSeconds);
	/** Server: a remote player's screen saw the ball hit them just before it detonated elsewhere here. */
	bool TryApplyLateHit(AChaosImpactCharacter* Victim);
	/**
	 * Online, a burst catches each player by their own screen (as balls and tornadoes do): the host leaves its remote
	 * players out of the burst, and each remote player's machine reports being caught (ServerReportBlastHit). The host
	 * only checks the report could be true, so neither side is judged at where the other's copy of them happened to be.
	 */
	bool ReportsOwnBlast() const;
	bool TryApplyReportedBlast(AChaosImpactCharacter* Victim);
	/**
	 * Any machine, look only (the RPG mode's own balls): the same burst and field as a VS zone of Type, drawn Radius
	 * across and lasting Seconds (<= 0: the type's own time). It hurts, freezes, pulls, slides and blinds nobody,
	 * and is not replicated. Scale is the snowball's size, as in Detonate.
	 */
	static AChaosImpactHazardZone* SpawnVisual(UWorld* World, EChaosImpactBallType Type, const FVector& Location,
		float Radius, float Seconds = -1.0f, APawn* Source = nullptr, float Scale = 1.0f);
	/** Look only: its time is up now (it fades out as a zone does at the end of its time). */
	void EndVisual();
	bool IsVisualOnly() const { return bVisualOnly; }
	/** Drawn size against the VS zone of the same type (1 for every VS zone). */
	float GetVisualScale() const;
	/** A VS zone's own reach. */
	static float GetTypeRadius(EChaosImpactBallType Type, bool bTrail, float Scale);

	EChaosImpactBallType GetZoneType() const { return ZoneType; }
	/** One small fire of a fire ball's trail (SpawnFireTrail). */
	bool IsFireTrail() const { return bFireTrail; }
	APawn* GetSourcePawn() const { return SourcePawn; }
	float GetRadius() const;
	TSharedPtr<FChaosImpactDuelThrowDamage> GetDuelThrowDamage() const { return DuelThrowDamage; }
	float GetActiveSeconds() const;
	/** Nova: how far its ball of fire reaches now (0 before it goes off and once it is gone). */
	float GetNovaFireRadius() const;
	/** Seconds since it burst. */
	float GetAge() const;

	static constexpr float FireRadius = 240.0f;
	static constexpr float FireBurnSeconds = 4.0f;
	static constexpr float FireBurnInterval = 1.0f;
	/** One fire of a fire ball's trail. */
	static constexpr float FireTrailRadius = 95.0f;
	static constexpr float FireTrailSeconds = 3.0f;
	static constexpr float IceRadius = 380.0f;
	static constexpr float IceFloorSeconds = 5.0f;
	static constexpr float IceFreezeSeconds = 2.0f;
	static constexpr float ThunderRadius = 320.0f;
	/** The lightning itself; the damage lands once, at the moment of the burst. */
	static constexpr float ThunderActiveSeconds = 0.6f;
	/** Reach of a black hole's pull. */
	static constexpr float BlackHoleRadius = 760.0f;
	static constexpr float BlackHoleSeconds = 4.0f;
	/**
	 * Pull speed at the edge of the reach and near the centre. Both outrun a walking player, so only dashing
	 * gets out: no pull during a dash and for BlackHoleDashGraceSeconds after, a few dashes' worth of stamina.
	 */
	static constexpr float BlackHolePullSpeed = 800.0f;
	static constexpr float BlackHoleCoreSpeed = 700.0f;
	static constexpr float BlackHoleDashGraceSeconds = 0.3f;
	static constexpr float BlackHoleCoreHeight = 120.0f;
	/** The very centre of a black hole burns like fire (FireBurnInterval) whoever it has drawn in. */
	static constexpr float BlackHoleBurnRadius = 140.0f;
	/** A beam fading out at the end of its range, and a snowball bursting: only a moment to show. */
	static constexpr float BeamFadeSeconds = 0.35f;
	static constexpr float SnowBurstSeconds = 1.1f;
	/**
	 * Nova: from landing to lying in pieces (its model's own animation: spinning, the ball of fire growing, holding,
	 * shrinking, a shudder and falling apart). It hurts only while the ball of fire is out (see GetNovaFireRadius).
	 */
	static constexpr float NovaBlastSeconds = ChaosImpactNova::GetFireAge(ChaosImpactNova::FireEnd);
	/** Nova: seconds after landing that its ball of fire starts to grow / is gone again. */
	static constexpr float NovaExplodeAfter = ChaosImpactNova::GetFireAge(ChaosImpactNova::FireExplodeAt);
	static constexpr float NovaFireGoneAfter = ChaosImpactNova::GetFireAge(ChaosImpactNova::FireGoneAt);
	static constexpr float FadeSeconds = 0.6f;
	/** Flames and mist are allowed to die out after the zone stops. */
	static constexpr float EffectTailSeconds = 2.0f;
	/** How long the nova's pieces take to fade to nothing once it has fallen apart (inside the tail above). */
	static constexpr float NovaPieceFadeSeconds = 1.6f;
	/** The landed nova's size (its radius), as any ball's however much it was charged: only its blast grows with that. */
	static constexpr float NovaModelRadius = 24.0f;
	static constexpr float ZoneDamage = 1.0f;

protected:
	TSharedPtr<FChaosImpactDuelThrowDamage> DuelThrowDamage;
	virtual void BeginPlay() override;

	void ApplyDetonationEffects();
	/** Server: burns whoever stands within Radius, once every FireBurnInterval each. */
	void TickBurning(float Radius);
	/** Radius below zero means the zone's own (GetRadius). */
	bool IsInside(const AActor* Actor, float Padding, float MaxHeight, float Radius = -1.0f, float MinHeight = -80.0f) const;
	AController* GetSourceController() const;

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastBurnHit(FVector_NetQuantize Location);

	/** Electricity crawling over someone the lightning struck, on every machine. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastShock(AActor* Victim);

	UPROPERTY(Replicated)
	EChaosImpactBallType ZoneType = EChaosImpactBallType::Fire;

	/** Height of the impact above the ground the zone sits on, where the blast is drawn. */
	UPROPERTY(Replicated)
	float BurstHeight = 40.0f;

	/** The thrower is never hurt or frozen by their own ball. */
	UPROPERTY(Replicated)
	TObjectPtr<APawn> SourcePawn;

	UPROPERTY(Replicated)
	int32 VisualSeed = 0;

	/** One small fire of a fire ball's trail rather than where a ball burst. */
	UPROPERTY(Replicated)
	bool bFireTrail = false;

	/** How big the burst looks (Detonate's Scale). */
	UPROPERTY(Replicated)
	float BurstScale = 1.0f;

	/** 合体ボール: its look turned toward the other kind's colour (percent), so the burst is one of the two. */
	UPROPERTY(Replicated)
	EChaosImpactBallType FusionTint = EChaosImpactBallType::Normal;
	UPROPERTY(Replicated)
	uint8 FusionTintPercent = 0;
	/** 合体 with snow: its reach (and look) this many times as far (the snow's size, at most 1.8). */
	UPROPERTY(Replicated)
	float ReachScale = 1.0f;

	/** SpawnVisual: no gameplay at all, and its own size and time. */
	bool bVisualOnly = false;
	float VisualRadius = -1.0f;
	float VisualSeconds = -1.0f;

	/** Server, smoke: blinds opponents inside the cloud while it hangs. */
	void TickSmoke();

	// Smoke: a thick cloud of plumes; beam: a flash of pink light; snow: chunks of snow flying apart.
	void BuildSmokePresentation(FRandomStream& Stream);
	void BuildBeamPresentation();
	void BuildSnowPresentation(FRandomStream& Stream);
	void UpdateSnowChunks(float Age);
	/**
	 * Nova: a blinding flash, a dome of light racing out to the blast's edge, a pillar of light, shock waves along the
	 * ground and explosions going off all over inside; the camera shakes for players nearby.
	 */
	void BuildNovaPresentation(FRandomStream& Stream);
	/** Server: blows someone caught in a nova outward, off their feet. */
	void ApplyNovaKnockback(AChaosImpactCharacter* Victim) const;
	void UpdateNovaPresentation(float Age);
	/** The soft (FX kit) part of the nova going off: flash, pillar, lit ground, shock waves, sparks. */
	void PlayNovaKit(const FVector& Center);
	/** Server, nova: whoever its growing ball of fire reaches (once each). */
	void TickNova(float Age);
	/** Nova: the model landing, spinning, exploding and falling apart; its ball of fire. */
	FChaosImpactNovaRig NovaRig;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> NovaFireMaterial;
	bool bNovaExploded = false;
	bool bNovaBroken = false;
	struct FNovaBurst
	{
		FVector Location = FVector::ZeroVector;
		float At = 0.0f;
		float Scale = 1.0f;
		bool bPlayed = false;
	};
	TArray<FNovaBurst> NovaBursts;
	struct FSnowChunk
	{
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		FVector Start = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FRotator Spin = FRotator::ZeroRotator;
		float Size = 1.0f;
	};
	TArray<FSnowChunk> SnowChunks;

	/** Server: the trail's first fire, whose NextBurnAt the whole trail shares. */
	TWeakObjectPtr<AChaosImpactHazardZone> TrailLeader;

	UPROPERTY(VisibleAnywhere, Category="Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category="Components")
	TObjectPtr<UPointLightComponent> ZoneLight;

	TWeakObjectPtr<AActor> DirectVictim;
	TSet<TWeakObjectPtr<AActor>> Affected;
	TMap<TWeakObjectPtr<AActor>, double> NextBurnAt;
	double SpawnedAt = 0.0;

	// Presentation: Niagara Examples Pack systems plus runtime ice geometry.
	struct FCrystal
	{
		TWeakObjectPtr<USceneComponent> Component;
		float Delay = 0.0f;
	};
	TArray<FCrystal> Crystals;
	/** Frozen-ground layers that spread out from the impact. */
	TArray<TWeakObjectPtr<USceneComponent>> IceSheets;
	/** Materials faded out with the zone, each with its full opacity. */
	TArray<TPair<TWeakObjectPtr<UMaterialInstanceDynamic>, float>> FadingMaterials;
	TArray<TWeakObjectPtr<UNiagaraComponent>> LoopingEffects;
	TWeakObjectPtr<UNiagaraComponent> ImpactMist;
	bool bPresentationBuilt = false;
	bool bLoopingStopped = false;
	bool bMistStopped = false;
	bool bThawPlayed = false;
	/** The burst's sound on every screen; a burning area keeps crackling until it dies down. */
	void PlayZoneSound();
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> ZoneLoopSound;
	bool bZoneEndSoundPlayed = false;

	void BuildPresentation();
	void BuildFirePresentation(FRandomStream& Stream);
	void BuildFireTrailPresentation(FRandomStream& Stream);
	void BuildIcePresentation(FRandomStream& Stream);
	UNiagaraComponent* AddLoopingEffect(const TCHAR* SystemPath, const FVector& RelativeLocation);
	void UpdatePresentation(float Age);

	// Thunder: a strike from the sky, arcs racing over the ground, a flash and a shock ring.
	void BuildThunderPresentation();
	void RebuildThunderBolts(int32 Flicker);
	void UpdateThunderPresentation(float Age);
	// Black hole: a lightless core, spinning rings, rings and motes drawn inward, tethers to whoever is pulled.
	void BuildBlackHolePresentation(FRandomStream& Stream);
	void UpdateBlackHolePresentation(float Age);
	void UpdateBlackHoleTethers(const FVector& Core, float Strength);
	UStaticMeshComponent* AddZoneMesh(FChaosImpactZoneMesh& Out, bool bSphere, UMaterialInstanceDynamic* Material);

	FChaosImpactZoneMesh FlashSphere;
	/** Thin rings (shock wave, black hole reach and inflow), rebuilt each frame. */
	TWeakObjectPtr<UProceduralMeshComponent> RingMesh;
	TWeakObjectPtr<UMaterialInstanceDynamic> RingMaterial;
	FChaosImpactZoneMesh GroundGlow;
	FChaosImpactZoneMesh CoreSphere;
	FChaosImpactZoneMesh HorizonSphere;
	FChaosImpactZoneMesh HaloSphere;
	TArray<FChaosImpactZoneMesh> DiskRings;
	TArray<FChaosImpactZoneMesh> Motes;
	TMap<TWeakObjectPtr<AActor>, FChaosImpactZoneMesh> Tethers;
	TWeakObjectPtr<UProceduralMeshComponent> StrikeMesh;
	TWeakObjectPtr<UProceduralMeshComponent> ArcMesh;
	TWeakObjectPtr<UMaterialInstanceDynamic> StrikeMaterial;
	TWeakObjectPtr<UMaterialInstanceDynamic> ArcMaterial;
	int32 FlickerIndex = 0;
	float NextFlickerAge = 0.0f;
	float LastPresentationAge = 0.0f;
	bool bCollapseBurstPlayed = false;
};

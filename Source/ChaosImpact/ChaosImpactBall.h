// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactDriveBall.h"
#include "ChaosImpactFusion.h"
#include "ChaosImpactFusionEffects.h"
#include "ChaosImpactReplayNet.h"
#include "ChaosImpactBall.generated.h"

class AChaosImpactHazardZone;
struct FChaosImpactDuelThrowDamage;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class UProceduralMeshComponent;
class UPointLightComponent;
class UProjectileMovementComponent;
class UAudioComponent;
class USphereComponent;
class UStaticMeshComponent;
class USceneComponent;
class AChaosImpactCharacter;
class APawn;

UENUM(BlueprintType)
enum class EChaosImpactBallFlightMode : uint8
{
	Straight UMETA(DisplayName="Straight"),
	Arc UMETA(DisplayName="Arc")
};

/** Compact ball motion sent to clients, which predict and smooth locally between updates. */
USTRUCT()
struct FChaosImpactBallNetState
{
	GENERATED_BODY()

	UPROPERTY()
	FVector_NetQuantize10 Location;

	UPROPERTY()
	FVector_NetQuantize10 Velocity;

	/** Server world time at which Location/Velocity were sampled. */
	UPROPERTY()
	double ServerTime = 0.0;

	/** EChaosImpactBallNetMode. */
	UPROPERTY()
	uint8 Mode = 0;
};

/** A damage-dealing dodgeball that rebounds from blocking geometry. */
UCLASS(Blueprintable)
class AChaosImpactBall : public AActor
{
	GENERATED_BODY()

public:
	// (Its multicasts go into a standalone battle's replay recording too.)
	CHAOSIMPACT_RECORD_MULTICASTS()

private:

public:
	AChaosImpactBall();
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Launches with either the original level flight or a gravity-driven arc. */
	virtual void Launch(const FVector& Direction, float Speed,
		EChaosImpactBallFlightMode FlightMode = EChaosImpactBallFlightMode::Arc,
		float ArcUpwardSpeed = 650.0f);
	/**
	 * Server: where a barrier ball's wall goes (the floor its thrower's preview showed, standing across Heading). It
	 * is put there when the ball comes down near it; else where the ball came down, still across the throw.
	 */
	void SetGadgetPlan(const FVector& Floor, const FVector& Heading)
	{
		GadgetPlanFloor = Floor;
		GadgetPlanHeading = Heading.GetSafeNormal2D();
		bGadgetPlan = !GadgetPlanHeading.IsNearlyZero();
	}
	bool HasGadgetPlan() const { return bGadgetPlan; }
	/** Online catch-up: as if launched Seconds ago (its own movement in small steps, so it still meets what is in the way). */
	void AdvanceFlight(float Seconds);
	/**
	 * Online, a drive ball being steered flies on its driver's own machine (so steering answers at once, not a round
	 * trip later) and that machine tells the host where it is; the host moves its ball there, a one-way trip on (never
	 * more than the limit), if the ball could have got there.
	 */
	void ApplyOwnerDriveState(const FVector& Location, const FVector& Heading, float OneWaySeconds);
	FVector GetDriveHeading() const { return DriveHeading; }

	/** Holds the real projectile on a hand socket until the animation release cue. */
	void PrepareForAnimatedThrow(USceneComponent* HandParent, FName HandSocket,
		const FVector& RelativeLocation, const FRotator& RelativeRotation);

	/** Turns this actor into a stationary ball that players can collect. */
	void MakePickup();
	void MakeRollingPickup(const FVector& ImpactVelocity);

	UFUNCTION(BlueprintPure, Category="Chaos Impact|Ball")
	bool IsPickup() const { return bIsPickup; }

	UFUNCTION(BlueprintPure, Category="Chaos Impact|Ball")
	virtual bool IsPickupAvailable() const;
	/** 図鑑's 3D view (2026-11-26): lying as a pickup looks, but touching nothing and never to be picked up; runs while paused. */
	void MakeShowcase();
#if WITH_EDITOR
	/** The editor (FBX export, 2026-11-26): this kind's look built on a ball in an editor world (no play), as a lying ball's. */
	void BuildLookForExport(EChaosImpactBallType Type);
#endif
	bool IsShowcase() const { return bShowcase; }

	UFUNCTION(BlueprintPure, Category="Chaos Impact|Ball")
	bool HasReflected() const { return bHasReflected; }

	UFUNCTION(BlueprintPure, Category="Chaos Impact|Ball")
	int32 GetReflectionCount() const { return ReflectionCount; }

	bool WasThrownBy(const APawn* Pawn) const;
	APawn* GetThrowingPawn() const { return ThrowingPawn.Get(); }
	/** Who threw it, on any machine (a client knows it from the replicated thrower). */
	APawn* GetShownThrower() const { return ThrowingPawn.IsValid() ? ThrowingPawn.Get() : ReplicatedThrower.Get(); }
	/** How it is flying now (for predicting it): falling in an arc, or straight. */
	bool IsArcFlight() const { return ActiveFlightMode == EChaosImpactBallFlightMode::Arc; }
	/** How much of normal gravity pulls it down in an arc. */
	float GetFlightGravityScale() const { return GetArcGravityScale(); }
	/** Its collision radius (a grown snowball or a nova is far bigger than a ball). */
	float GetHitRadius() const;
	/** Server, in flight: a dash is untouchable, so it flies on through anyone dashing instead of stopping on them. */
	void UpdateDashPassThrough();
	/**
	 * Host, online: a remote player's ball also meets a CPU where their screen showed it a moment ago
	 * (AChaosImpactCharacter::GetPastLocation), not only where it is now: their throw lands as they saw it.
	 */
	void CheckRewoundCpuHits();
	FVector RewindFrom = FVector::ZeroVector;
	bool bHasRewindFrom = false;
	FVector GetBallVelocity() const;
	/** Server: a remote player's client saw this ball hit them. Returns true if it was plausible and applied. */
	bool AcceptReportedHit(AChaosImpactCharacter* Victim, const FVector& HitLocation);
	/** Server: gives this pickup to a player (overlap here, or a claim from their own screen). */
	virtual bool ConsumePickup(AChaosImpactCharacter* Collector);
	/**
	 * Server, online: who touched it first is decided by when each touched it on their own screen (TouchTime, server
	 * clock), not by whose word arrives first. A taken ball stays a moment, out of sight, for an earlier touch from a
	 * screen further away; that touch wins it back (TakeOverPickup).
	 */
	bool ConsumePickupAt(AChaosImpactCharacter* Collector, double TouchTime);
	/** Server: taken moments ago by someone else, who touched it later than TouchTime (and still has it untouched). */
	bool CanTakeOverPickup(const AChaosImpactCharacter* Claimant, double TouchTime) const;
	bool TakeOverPickup(AChaosImpactCharacter* Claimant, double TouchTime);
	bool IsPickupTaken() const { return bPickupConsumed; }
	/** How long a touch from a screen further away may reach back (and so how long a taken ball is kept). */
	static constexpr double FairTouchReachSeconds = 0.1;
	/**
	 * Server, online: how much later than this machine the farthest player sees things (half their round trip, up to
	 * FairTouchReachSeconds). The host and CPUs, who see a new pickup at once, may take it only after that long.
	 */
	static double GetFairSightDelay(const UWorld* World);
	/** Client: the server refused this screen's pickup claim; show the ball again. */
	void CancelLocalPickupClaim();
	/** Set before BeginPlay on a client-only throw preview: no damage, pickups or replication. */
	void SetCosmeticPrediction(bool bCosmetic) { bCosmeticPrediction = bCosmetic; }
	float GetDamage() const { return Damage; }
	TSharedPtr<FChaosImpactDuelThrowDamage> GetDuelThrowDamage();
	/** A tornado's redirected and released balls count toward that wind throw's damage limit. */
	void SetDuelThrowDamage(TSharedPtr<FChaosImpactDuelThrowDamage> ThrowDamage) { DuelThrowDamage = ThrowDamage; }
	/** Set before FinishSpawning: what this ball does when it lands. */
	void SetBallType(EChaosImpactBallType Type);
	EChaosImpactBallType GetBallType() const { return BallType; }
	bool IsSpecialBall() const { return BallType != EChaosImpactBallType::Normal; }
	/**
	 * 合体ボール: the second ball's kind riding along (Normal: not fused). Set before FinishSpawning. Its effect comes
	 * where this ball bursts (ChaosImpactFusion::ApplySecondary); a black hole's pull and a fire's trail come along the way.
	 */
	void SetFusedType(EChaosImpactBallType Type);
	EChaosImpactBallType GetFusedType() const { return FusedType; }
	bool IsFused() const { return FusedType != EChaosImpactBallType::Normal; }
	/** Any machine: a fused ball with a black hole riding along, in flight (it draws opponents near it). */
	bool IsFusedPullActive() const;
	APawn* GetFusionSource() const;
	static constexpr float FusedPullRadius = 380.0f;
	/**
	 * 吸引ドライブ (ドライブ×ブラック) while it is steered: it bursts on nobody (each it meets takes its hit once), draws
	 * everyone near in and along with it, and opens its black hole where the steering ends.
	 */
	bool IsDragDrive() const;
	/** ドライブ×ビーム while it is steered: it passes through walls and through everyone on its way (each hit once). */
	bool IsWallDrive() const;
	/** A steered drive that bursts on nobody (吸引ドライブ, ドライブ×ビーム). */
	bool IsPiercingDrive() const { return IsDragDrive() || IsWallDrive() || IsRamDrive(); }
	/** 操縦ノヴァ (ドライブ×ノヴァ) and ターボドライブ (超ドライブ) while steered: they plough on through those they meet. */
	bool IsRamDrive() const;
	/** What one of its hits does: a nova's, with a ノヴァ riding along (never weaker than a nova: 2026-11-19). */
	float GetHitDamage() const;
	/** 合体 with a ノヴァ riding along: how big it was charged (ノヴァ砲's width, the blast where it ends). */
	void SetFusionPower(const float Power) { FusionPower = Power; }
	float GetFusionPower() const { return FusionPower; }
	/** Server: a 電撃バリア turns it back; it is its owner's ball now. */
	void TurnBackFor(APawn* NewThrower);
	/** Server: its flight bent a little (a 吸引バリア drawing it in). */
	void NudgeVelocity(const FVector& Change);
	/** ビーム×スノー (極太光線): its shaft and its reach across as wide as the snow's size. */
	float GetBeamWidthScale() const;
	static constexpr float DragPullRadius = 450.0f;
	/** How far its pull reaches, and how fast it flies (those it draws in are carried along at about its speed). */
	float GetFusedPullRadius() const { return IsDragDrive() ? DragPullRadius : FusedPullRadius; }
	float GetFusedPullSpeed() const;
	/** 合体 with snow: how much further its effects reach (its snow's size, at most 1.8). */
	float GetFusionReach() const;
	static constexpr float FusionSnowCap = 1.8f;
	/** 極太光線 (ビーム×スノー): how thick its beam is (hit and drawn), the snow not rolled and rolled as big as it goes. */
	static constexpr float FusionBeamMinWidth = 2.0f;
	static constexpr float FusionBeamMaxWidth = 3.0f;
	/** Set before FinishSpawning on a thrown snowball: its size (to a normal ball's), hit area included. */
	void SetSnowScale(float Scale);
	float GetSnowScale() const { return SnowScale; }
	bool HasDetonated() const { return bDetonated; }
	/** Nova: let go straight up, out of sight, then down onto a spot (on the ground) from high over it. */
	void LaunchNovaDrop(const FVector& GroundTarget);

	/** Drive: steered until this shared server time (its thrower's control time). */
	void BeginDrive(double DeadlineServerTime);
	/** Drive: which way the thrower is steering it (flat; zero: straight on). */
	void SetDriveSteer(const FVector& Direction);
	/** Drive: the share (0-1) of its steering time left, or negative when nobody steers it. */
	float GetDriveControlLeft() const;
	/**
	 * Drive: let go of early (its thrower stopped it, dashed or was hit): it ends where it is without hurting anyone,
	 * just as it does against a wall.
	 */
	void FizzleDrive();
	/** Server: met by a drive ball in flight: knocked away (a special ball bursts as on any contact). */
	void KnockAwayByDrive(const AChaosImpactBall* Drive);

	/** Server: a real ball in flight (not held, landed, burst or a throw preview). */
	bool IsFlyingOnServer() const;
	/**
	 * Server: a tornado turned this flying ball; it keeps flying along NewVelocity. With NewThrower (the tornado's
	 * owner) it becomes their throw, whoever threw it: it can now hit its first thrower. False when not flying.
	 */
	bool DeflectByWind(const FVector& NewVelocity, APawn* NewThrower = nullptr);
	/** Server: a lying ball is swept up by a tornado; it cannot be collected until released. False if not lying. */
	bool CatchInWind();
	bool IsCarriedByWind() const { return bCarriedByWind; }
	/** Server: where a swept-up ball is carried to this frame. */
	void CarryInWind(const FVector& Location);
	/** Server: a lying ball moved along (a belt in solo 6-4 carries it): where it rests is there now. */
	void MovePickupTo(const FVector& Location) { PickupBaseLocation = Location; SetActorLocation(Location); }
	/**
	 * Server: lets a swept-up ball go at Ground. With NewThrower (the tornado's owner) it is flung out along
	 * FlingVelocity's direction as their throw, a short arc that hurts whoever it meets before it lands like any
	 * throw. Without one, or for a wind ball (which would start a tornado of its own), it just rolls away.
	 */
	void ReleaseFromWind(const FVector& Ground, const FVector& FlingVelocity, APawn* NewThrower = nullptr);
	/** How hard a ball swept up by a tornado is flung out when it lets go. */
	static constexpr float WindFlingSpeed = 1150.0f;
	static constexpr float WindFlingUpSpeed = 420.0f;
	/** A ball placed by a spawner that has since been carried off (its spawner puts out another). */
	bool HasLeftSpawnPoint() const { return bLeftSpawnPoint; }
	/** Tuning and tests: how long a landed ball lies around, and how much of that time it spends blinking. */
	void SetLandedPickupLifetime(const float Seconds, const float BlinkSeconds)
	{
		LandedPickupLifetimeSeconds = FMath::Max(Seconds, 0.1f);
		LandedPickupBlinkSeconds = FMath::Max(BlinkSeconds, 0.0f);
	}

protected:
	TSharedPtr<FChaosImpactDuelThrowDamage> DuelThrowDamage;
	virtual void BeginPlay() override;

	UFUNCTION()
	void HandleImpact(UPrimitiveComponent* HitComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit);

	UFUNCTION()
	void HandleBounce(const FHitResult& ImpactResult, const FVector& ImpactVelocity);

	UFUNCTION()
	void HandlePickupOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep,
		const FHitResult& SweepResult);
	void DropToGroundAsPickup();
	/** Damage, contact flash and drop, shared by server collisions and client-reported hits. */
	void ResolveDamagingHit(AActor* OtherActor, const FVector& ImpactPoint, const FVector& ImpactNormal);
	/** Client: checks the displayed ball path against this machine's own player. */
	void TryReportLocalHit(const FVector& From, const FVector& To);
	/** Client: grabs a pickup the local player touches on this screen. */
	void TryClaimLocalPickup();
	/** Client: the thrower's own screen continues from its cosmetic preview instead of a second ball. */
	void TryAdoptPredictedThrow(const FVector& Desired);
	void EndCosmeticFlight();
	/** Server: a special ball bursts into its hazard zone instead of becoming a pickup. */
	void Detonate(const FVector& Location, AActor* DirectVictim);
	UFUNCTION()
	void OnRep_BallType();
	UFUNCTION()
	void OnRep_Detonated();
	UFUNCTION()
	void OnRep_FusedType();
	/** The fused look over the ball's own (this machine). */
	void ApplyFusionPresentation();
	UPROPERTY(ReplicatedUsing=OnRep_FusedType)
	EChaosImpactBallType FusedType = EChaosImpactBallType::Normal;
	ChaosImpactFusion::FFusionLook FusionLook;
	float FusionPuffAt = 0.0f;
	bool bFusionApplied = false;
	UPROPERTY(Replicated)
	float FusionPower = 0.0f;
	/** 迅雷 (超サンダー): how many more times it splits as it rebounds. */
	int32 SuperSplitsLeft = 3;
	/** 吸引ドライブ: who has taken its hit already. */
	TSet<TWeakObjectPtr<AActor>> DragHit;
	/**
	 * (2026-11-19) Outside the one-hit rule (1v1): a steered piercer hits again those it still drags or passes through,
	 * at most this often each (when it last did).
	 */
	TMap<TWeakObjectPtr<AActor>, double> DragHitAt;
	static constexpr double DragRepeatSeconds = 0.6;
	void TickPiercingRepeats();
	/** Server: what rides along, carried on the way (ChaosImpactFusion::TickCarry / OnStrike / OnBounce). */
	ChaosImpactFusion::FFusionCarry FusionCarry;
	/** ビーム×サンダー (レールガン): it has rebounded off its one wall; where it was last frame. */
	bool bRailReflected = false;
	FVector FusionLastAt = FVector::ZeroVector;
	bool bFusionLastAtSet = false;
	/** Server, each frame in flight: what rides along on the way; a railgun's one rebound. */
	void TickFusionFlight();
	/** Fire/ice look: glowing core, aura, crystals, light and a trail while flying. */
	void ApplyBallTypePresentation();
	void UpdateBallTypePresentation(float DeltaSeconds);

	/**
	 * Online, visual only (moves BallMesh, never the actor): a ball reaching another player's drawn body
	 * waits there for the hit to be confirmed, and an unconfirmed ball grazes past instead of through them.
	 */
	void UpdateContactPresentation(float DeltaSeconds);
	bool IsFlyingForPresentation() const;
	bool ShouldHoldForCharacter(const AChaosImpactCharacter* Character) const;
	/** Client: carries an in-progress hold over from this screen's throw preview. */
	void InheritContactPresentation(const AChaosImpactBall& Preview);
	void ResetContactPresentation();
	/** Development (-CIBallTrace): logs where this screen draws its own player's thrown balls each frame. */
	void TraceLocalThrow() const;

	/** Contact flash on every machine; gameplay resolution itself stays on the server. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastContactBurst(FVector_NetQuantize Location, FRotator Rotation);

	/** A beam striking someone on its way through: a burst of its light where it hit, on every machine. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastBeamStrike(FVector_NetQuantize Location);

	/** A drive ball's end on every machine: an explosion where it hit someone, or a fizzle of sparks. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastDriveBurst(FVector_NetQuantize Location, bool bHit);

	/** Snowball size (1 = a normal ball); sizes its mesh and collision on every machine. */
	UPROPERTY(ReplicatedUsing=OnRep_SnowScale)
	float SnowScale = 1.0f;

	UFUNCTION()
	void OnRep_SnowScale();
	void ApplySnowScale();

	/** Nova: on its way down onto NovaDropTarget once it has gone up long enough (LaunchNovaDrop). */
	void UpdateNovaDrop();
	/** Nova: not shown while high up (gone up out of sight, or not yet come down), on every screen. */
	void UpdateNovaHeightVisibility();
	bool bNovaDrop = false;
	bool bNovaDropping = false;
	FVector NovaDropTarget = FVector::ZeroVector;
	/** The height it was let go from (followed while held), here. */
	float NovaLaunchZ = 0.0f;
	bool bNovaLaunchZKnown = false;
	bool bNovaHiddenHigh = false;

	/**
	 * Beam in flight: whoever its line passes this frame is struck, each once (the server's own copies of players
	 * and CPUs; remote players judge their own screens). It never stops for them or for walls.
	 */
	void UpdateBeamHits();
	/** A character (or target) of this height and reach touches the beam's path From-To. */
	static bool BeamTouches(const FVector& From, const FVector& To, const FVector& Center, float Radius, float HalfHeight,
		FVector& OutPoint, float Width = 1.0f);
	FVector BeamLastLocation = FVector::ZeroVector;
	TSet<TWeakObjectPtr<AActor>> BeamStruck;
	/** Beam look: where the shaft of light starts, and the shaft itself (a bright core in a wider glow). */
	FVector BeamShaftStart = FVector::ZeroVector;
	FVector BeamShaftHead = FVector::ZeroVector;
	bool bBeamShaftStarted = false;
	float BeamShaftFade = 0.0f;
	void UpdateBeamShaft(float DeltaSeconds, bool bFlying);

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> BeamCore;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> BeamGlow;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BeamCoreMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BeamGlowMaterial;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
	TObjectPtr<USphereComponent> CollisionSphere;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
	TObjectPtr<UStaticMeshComponent> BallMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovement;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Chaos Impact|Ball", meta=(ClampMin="0.0"))
	float Damage = 1.0f;

	/** Scale of the short contact burst. This plays on every damaging hit, not only a KO. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Chaos Impact|Ball|Effects", meta=(ClampMin="0.1"))
	float ContactEffectScale = 0.85f;

	/** Flight timeout. The ball becomes a pickup instead of being destroyed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Chaos Impact|Ball", meta=(ClampMin="0.1"))
	float LifeSeconds = 8.0f;

	/**
	 * A thrown ball that has landed and rolls away disappears after this many seconds unless someone picks
	 * it up. Balls placed by spawners or summoned in training hover instead and never expire.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Chaos Impact|Ball", meta=(ClampMin="0.1"))
	float LandedPickupLifetimeSeconds = 10.0f;

	/** The final part of that time, shown by blinking faster and faster before the ball shrinks away. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Chaos Impact|Ball", meta=(ClampMin="0.0"))
	float LandedPickupBlinkSeconds = 3.0f;

	/** Server time at which this landed ball is removed; 0 while flying, held, or a spawner pickup. */
	UPROPERTY(Replicated)
	double LandedPickupExpiresAt = 0.0;

	/**
	 * Sounds, on every screen from what it shows: a bounce (a sharp turn at speed) and, while a fire, thunder or drive
	 * ball flies, its hum.
	 */
	void UpdateSoundPresentation(float DeltaSeconds);
	void StopFlightSound();
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> FlightSound;
	FVector SoundLastLocation = FVector::ZeroVector;
	FVector SoundLastVelocity = FVector::ZeroVector;
	bool bSoundHasLast = false;
	/** The contact smack, once (a predicted burst and the server's are the same hit). */
	bool bContactSoundPlayed = false;
	/** A new ball popping up on its pad: heard once, the first frame it shows. */
	bool bSoundSpawnChecked = false;

	/** Every machine blinks and shrinks the ball from the replicated expiry time. */
	void UpdateExpiryPresentation(float DeltaSeconds);
	/**
	 * Speed shown as shape: a ball flying fast is drawn a little longer along its flight and thinner across it (its
	 * collision never changes). Plain-looking balls only; the ones with a face or a build of their own keep theirs.
	 */
	void UpdateSpeedStretch(float DeltaSeconds);
	FVector StretchLastLocation = FVector::ZeroVector;
	/** A fast throw tears the air: soft white streaks left along its path (FX kit, this machine only). */
	TWeakObjectPtr<class AChaosImpactFxKit> WindFx;
	float WindOwed = 0.0f;
	float StretchAmount = 0.0f;
	bool bStretched = false;
	FVector BallMeshBaseScale = FVector(0.48f);
	float ExpiryBlinkPhase = 0.0f;
	float ExpiryScale = 1.0f;
	bool bExpiryShown = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Chaos Impact|Ball", meta=(ClampMin="0.0", ClampMax="1.0"))
	float Bounciness = 1.0f;

	/** Prevents the pawn that was just hit from instantly collecting the ball. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Chaos Impact|Ball", meta=(ClampMin="0.0"))
	float HitPickupLockoutSeconds = 0.55f;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Chaos Impact|Ball")
	bool bHasReflected = false;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Chaos Impact|Ball")
	int32 ReflectionCount = 0;

	/** The thrower's own ball never hits them or their teammates; remote players judge their own hits (server). */
	void ApplyThrowerIgnores();
	/** Server: this ball is NewThrower's throw from now on (a tornado took it over). */
	void AdoptThrower(APawn* NewThrower);

	/** Normal ball in flight: turns a little toward the nearest opponent ahead of it (ChaosImpactBallTypes::NormalHoming*). */
	void UpdateHoming(float DeltaSeconds);
	/** Server, fire ball in flight: drops a small fire on the ground every FireTrailSpacing of its path. */
	void UpdateFireTrail();
	FVector LastFireTrailLocation = FVector::ZeroVector;
	int32 FireTrailCount = 0;
	TWeakObjectPtr<class AChaosImpactHazardZone> FireTrailLeader;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Chaos Impact|Ball")
	EChaosImpactBallFlightMode ActiveFlightMode = EChaosImpactBallFlightMode::Arc;

	UPROPERTY(VisibleInstanceOnly, Replicated, BlueprintReadOnly, Category="Chaos Impact|Ball")
	bool bIsPickup = false;

	UPROPERTY(VisibleInstanceOnly, Replicated, BlueprintReadOnly, Category="Chaos Impact|Ball")
	bool bIsRolling = false;

	UPROPERTY(ReplicatedUsing=OnRep_NetState)
	FChaosImpactBallNetState NetState;

	UFUNCTION()
	void OnRep_NetState();
	/** Server: publishes the current motion for clients (no-op offline). */
	void UpdateNetState();
	/** Client: where the ball should be now, extrapolated from the last server state. */
	/** bOutBurst: the flight has reached where this (special) ball bursts on the stage. */
	FVector PredictNetLocation(double ServerNow, bool* bOutBurst = nullptr) const;
	/** Client: a special ball shown bursting where its flight meets the stage, before the server's news arrives. */
	bool bPredictedBurstShown = false;
	void TickClientPresentation(float DeltaSeconds);
	double GetServerNow() const;
	/**
	 * Client: a steady estimate of the server time whose state is just arriving. Built from the ball
	 * states themselves (lowest observed delay), so it advances smoothly instead of in 0.1 s steps.
	 */
	double GetPresentationServerTime() const;
	void ObserveServerTime(double ServerTime);

	/** Client: display offset that decays to zero so corrections never snap. */
	FVector ClientErrorOffset = FVector::ZeroVector;
	bool bClientHasPresentation = false;
	float ClientHoverTime = 0.0f;

	/** Lets clients skip their own throws when judging hits. */
	UPROPERTY(Replicated)
	TObjectPtr<APawn> ReplicatedThrower;

	/** Client: this ball already hit the local player; hold it at the contact point until the server resolves. */
	bool bClientHitReported = false;
	double ClientHitFrozenUntil = 0.0;

	bool bCosmeticPrediction = false;
	/** Client: a pickup claim is waiting for the server (the ball is hidden meanwhile). */
	bool bClientPickupClaimed = false;
	double ClientPickupRetryAt = 0.0;
	double ClientRollingSince = 0.0;
	/** Client: this ball's throw may still take over the thrower's preview (set for new balls and on each new hold). */
	bool bAwaitingLaunchAdoption = true;
	/** Client: the server time the displayed position was last computed for. */
	double ClientLastPresentationTime = 0.0;
	/** Development trace: the previous frame was drawn in flight too (the first frame of a flight is not compared). */
	bool bAdoptionTraced = false;
	int32 AdoptionWaitFrames = 0;
	/** Client: correction speed; slower while continuing from this screen's own throw preview. */
	float ActiveErrorDecayRate = 14.0f;
	/**
	 * Client, the thrower's own ball only: how far ahead of the arriving server state it is shown, kept from
	 * the throw preview so the ball does not appear to slow down when the server's copy takes over.
	 */
	float ClientTimeLead = 0.0f;
	/** Enough for a ~600 ms round trip: the thrower's own ball never visibly slows down when the server's copy arrives. */
	static constexpr float MaxOwnThrowTimeLeadSeconds = 0.9f;
	/** How far on a driver's report may be moved (their one-way trip, up to this). */
	static constexpr float MaxDriveCatchUpSeconds = 0.3f;
	/** Server: when this ball last stopped flying, so hits reported a moment later still count. */
	double FlightEndedAt = 0.0;

	/** Mesh offset from the actor used by UpdateContactPresentation. */
	FVector VisualOffset = FVector::ZeroVector;
	FVector LastContactCheckLocation = FVector::ZeroVector;
	bool bHasContactCheckLocation = false;
	bool bContactHolding = false;
	bool bContactHoldUsed = false;
	FVector ContactHoldPoint = FVector::ZeroVector;
	double ContactHoldUntil = 0.0;
	TWeakObjectPtr<AChaosImpactCharacter> ContactTarget;
	double ContactHoldStartedAt = 0.0;
	/** After a short still moment, an unconfirmed contact is drawn as the likely hit: dropped and rolling. */
	bool bContactDropping = false;
	FVector ContactDropStart = FVector::ZeroVector;
	FVector ContactDropVelocity = FVector::ZeroVector;
	double ContactDropStartedAt = 0.0;

	UPROPERTY(ReplicatedUsing=OnRep_BallType)
	EChaosImpactBallType BallType = EChaosImpactBallType::Normal;

	UPROPERTY(ReplicatedUsing=OnRep_Detonated)
	bool bDetonated = false;
	/** The way it was thrown (flat), and a barrier's planned wall (SetGadgetPlan). */
	FVector LaunchHeading = FVector::ZeroVector;
	FVector GadgetPlanFloor = FVector::ZeroVector;
	FVector GadgetPlanHeading = FVector::ZeroVector;
	bool bGadgetPlan = false;
	/** A drive ball may be flown on its driver's own screen (TickOwnDriveFlight); not one with its own steering. */
	bool bOwnDriveFlight = true;

	/** Server: the burst is kept briefly so a hit reported from a remote screen just before still counts. */
	double DetonatedAt = 0.0;
	TWeakObjectPtr<AChaosImpactHazardZone> DetonationZone;

	/** Ice: faceted crystal lump around the frosted core. */
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> TypeVisual;

	/** Fire: flames that stay on the ball. */
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> TypeAuraEffect;

	/** Trail shown only while the ball flies, for every ball type. */
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> FlightTrailEffect;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> TypeLight;

	/** Thunder: crackling shell; black: violet event horizon. Ignores the ball's own scale and spin. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> TypeGlow;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> TypeGlowMaterial;

	/** Nova: its layers of light, sized with the ball. */
	ChaosImpactBallTypes::FNovaLook NovaLook;
	ChaosImpactBallTypes::FSimaeBallLook SimaeLook;
	FChaosImpactDriveLook DriveLook;
	/** Drive: steered until then (shared server time; 0: not steered). Replicated for its look on every screen. */
	UPROPERTY(Replicated)
	double DriveDeadline = 0.0;
	FVector DriveSteer = FVector::ZeroVector;
	/** Who dashed through this ball (each counted once as a dodge). */
	TSet<TWeakObjectPtr<AActor>> DodgedBy;
	/**
	 * Where this machine's own drive ball is going and how fast: only its steering changes them, so nothing it brushes
	 * against (another ball) turns or slows it. 0 speed: not yet taken from its flight.
	 */
	FVector DriveHeading = FVector::ZeroVector;
	/** The driver's own screen: flies this copy itself (see ApplyOwnerDriveState). True when it did this frame. */
	bool TickOwnDriveFlight(float DeltaSeconds);
	/** Where a drive ball heading Current at Speed turns in DeltaSeconds, steered toward DriveSteer. */
	FVector TurnDriveHeading(const FVector& Current, float Speed, float DeltaSeconds) const;
	float DriveSpeed = 0.0f;
	void UpdateDriveFlight(float DeltaSeconds);
	/**
	 * (2026-11-22) A snowball, thrown, rolls along the floor (every mode, big or small): down onto the floor as it leaves
	 * the hand, on along it at the throw's speed, up and down slopes, until it meets a wall (or someone); off an edge it
	 * falls. Its own turning shown as it goes.
	 */
	bool bSnowRolling = false;
	FVector SnowRollHeading = FVector::ForwardVector;
	float SnowRollSpeed = 0.0f;
	void StartSnowRoll();
	void UpdateSnowRoll(float DeltaSeconds);
	/** Nova: falls this much slower than other balls thrown in an arc. */
	float GetArcGravityScale() const
	{
		return BallType == EChaosImpactBallType::Nova ? ChaosImpactBallTypes::NovaGravityScale : 1.0f;
	}

	/** Thunder: arcs of lightning jumping off the ball, rebuilt every few frames. */
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> TypeArcs;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> TypeArcMaterial;

	/** Black: tilted rings spinning around the ball. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> TypeRings;
	/** A hook or anchor ball's shape built round it (a grappling claw, an anchor), turning slowly so it reads. */
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> TypeEmblem;

	float NextArcFlickerTime = 0.0f;

	bool bFlightTrailOn = false;
	bool bTypePresentationBuilt = false;
	float TypeFxTime = 0.0f;

	FVector PickupBaseLocation = FVector::ZeroVector;
	float PickupAnimationTime = 0.0f;
	float FlightSeconds = 0.0f;
	/** Server time from which this ball may be picked up (replicated, so no screen claims it earlier). */
	UPROPERTY(Replicated)
	float PickupAvailableAtSeconds = 0.0f;
	bool bPickupConsumed = false;
	bool bShowcase = false;
	/** Server: who took it and when they touched it (ConsumePickupAt), and their hands right after, for a take-over. */
	TWeakObjectPtr<AChaosImpactCharacter> TakenBy;
	double TakenTouchTime = 0.0;
	double TakenAt = 0.0;
	int32 TakenCountAfter = 0;
	uint16 TakenTypesAfter = 0;
	/** Server: from when the host's and CPUs' characters may take it (see GetFairSightDelay). */
	double LocalPickupFrom = 0.0;
	/** Server: one of them is on it but was early (or it was locked out): looked at again each frame. */
	bool bRetryLocalOverlap = false;
	void ArmFairSight();
	void RetryLocalOverlaps();
	/** Server: swept up by a tornado (see CatchInWind). */
	bool bCarriedByWind = false;
	bool bLeftSpawnPoint = false;
	TWeakObjectPtr<APawn> ThrowingPawn;
};

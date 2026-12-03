#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/NetSerialization.h"
#include "ChaosImpactReplayNet.h"
#include "ChaosImpactPartyTag.generated.h"

class AChaosImpactBall;
class AChaosImpactCharacter;
class UProceduralMeshComponent;
class APawn;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class USceneComponent;
class UStaticMeshComponent;
namespace ChaosImpactPaint { struct FPainter; }

/**
 * (2026-11-24) Two more パーティルール, everyone for themselves, local and 合言葉 rooms alike (the host keeps everything):
 *
 * ゾンビドッジ (humans against zombies, 2026-11-24 the user's rules): one zombie at the start (two with six or more). A zombie's
 * hit (ball, tackle...) turns a human into a zombie at once; a human's hit stuns a zombie for a moment. Zombies walk a little
 * slower, pick nothing up and always have a ball to hand. Nobody is hurt. A human still standing at the bell: the humans win
 * (those still human); all turned: the zombies win (and the match ends there).
 *
 * 爆弾ドッジ (2026-11-24, the user's rules): no ball but the bomb. Its holder throws the bomb itself as a ball (aimed and drawn in as
 * one); a hit hands it over. A miss lands, and until it comes back to its thrower a circle round it hands it to anyone who
 * steps in. Its fuse burns down all the while (the clock shows it). The holder's hit (or
 * tackle) passes it on; anyone else's hit on the holder burns the fuse shorter. When it goes off its holder is out (2026-11-24,
 * the user: one blast and out) and a new bomb comes to someone after a moment. No bell: it goes on to the last one standing.
 * Ordinary hits hurt nobody.
 */
/** What a character's MulticastPartyTagEvent shows and sounds on every machine. */
enum class EChaosImpactPartyTagEvent : uint8
{
	/** One of the first zombies, at GO. */
	ZombieRises,
	/** Turned by a zombie. */
	Infected,
	/** A zombie stopped by a human's hit. */
	Stunned,
	/** The last human left (heard everywhere). */
	LastHuman,
	/** The bomb this character holds burnt shorter by a hit. */
	BombBurnt,
};

namespace ChaosImpactPartyTag
{
	// ---- ゾンビドッジ
	inline constexpr float ZombieSpeedScale = 0.95f;
	/** A human's hit stops a zombie this long; then it cannot be stopped again for StunImmuneSeconds. */
	inline constexpr float StunSeconds = 2.4f;
	inline constexpr float StunImmuneSeconds = 1.6f;
	/** A zombie keeps up to ZombieBalls in hand: the next comes this long after one is thrown. */
	inline constexpr float RefillSeconds = 0.7f;
	inline constexpr int32 ZombieBalls = 2;
	inline constexpr int32 InfectPoints = 5;
	inline constexpr int32 SurvivorBonus = 20;
	inline int32 GetStartZombies(const int32 Competitors) { return Competitors >= 6 ? 2 : 1; }

	// ---- 爆弾ドッジ
	/** A new bomb's fuse; each one after the first few is a little shorter (to BombFuseMin). */
	inline constexpr float BombFuseSeconds = 20.0f;
	inline constexpr float BombFuseMin = 12.0f;
	inline constexpr float BombFuseStep = 1.0f;
	/** Someone else's hit on the holder burns this much off the fuse (never below BombBurnFloor left). */
	inline constexpr float BombHitBurnSeconds = 2.0f;
	inline constexpr float BombBurnFloor = 1.2f;
	/** Passed on, it cannot come straight back to the one who passed it for this long. */
	inline constexpr float BombPassBackBlockSeconds = 1.0f;
	/** A missed bomb lying where it landed: anyone stepping within this hand-over circle is handed it, until it flies back to
	 *  its thrower after BombLandSeconds. */
	inline constexpr float BombLandRadius = 280.0f;
	inline constexpr float BombLandSeconds = 2.6f;
	/** The bomb's flight from the old holder to the new one. */
	inline constexpr float BombPassFlightSeconds = 0.32f;
	/** After a blast, the next bomb comes to someone this long later. */
	inline constexpr float BombNextDelaySeconds = 2.4f;
	inline constexpr float BombHolderSpeedScale = 1.2f;
	/** The blast pushes those near it away (nobody else is hurt). */
	inline constexpr float BombBlastRadius = 420.0f;
	/** (2026-11-24, the user: the clock shows the bomb's time) One bomb at a time, whatever the numbers. */
	inline int32 GetBombCount(const int32 Alive) { return Alive >= 2 ? 1 : 0; }
	/** The bomb back in its holder's hand: ready to throw again after this long. */
	inline constexpr float BombHolderRefillSeconds = 0.35f;
	/** 爆弾ドッジ has no bell: it goes on to the last one standing (this long at most, a safety). */
	inline constexpr float BombMatchSafetySeconds = 1800.0f;

	inline const FLinearColor ZombieColor(0.42f, 0.95f, 0.3f, 1.0f);
	inline const FLinearColor BombColor(1.0f, 0.46f, 0.1f, 1.0f);

	/** A zombie now (ゾンビドッジ). */
	CHAOSIMPACT_API bool IsZombie(const APawn* Pawn);
	/** Stopped by a human's hit (ゾンビドッジ), on this machine's clock. */
	CHAOSIMPACT_API bool IsStunned(const APawn* Pawn);
	/** How fast this character walks under these rules (1 when neither applies; 0 while stunned). */
	CHAOSIMPACT_API float GetSpeedScale(const AChaosImpactCharacter* Character);
	/** The bomb this character holds (爆弾ドッジ), or null. */
	CHAOSIMPACT_API class AChaosImpactPartyBomb* FindBombOf(const APawn* Pawn);
	/** Humans and zombies left (ゾンビドッジ). */
	CHAOSIMPACT_API void CountSides(const UWorld* World, int32& OutHumans, int32& OutZombies);

	/** HUD and menu pictures: a zombie's face, and a bomb with its fuse lit (Fuse: the share of the fuse left, 1 when new). */
	CHAOSIMPACT_API void PaintZombie(const ChaosImpactPaint::FPainter& P, const FVector2D& Center, float Size, float Time, float Shine = 1.0f);
	CHAOSIMPACT_API void PaintBomb(const ChaosImpactPaint::FPainter& P, const FVector2D& Center, float Size, float Time, float Fuse = 1.0f);
}

/** Where 爆弾ドッジ's bomb is: in its holder's hand, thrown (riding its ball), or lying where it landed. */
UENUM()
enum class EChaosImpactBombState : uint8
{
	Held,
	Flying,
	Landed,
};

/**
 * 爆弾ドッジ's bomb: in its holder's hand (or flying to them), thrown on its ball, or lying in its hand-over circle. The host
 * decides everything (who holds it, when it goes off); every machine draws it from the replicated state and the fuse's end.
 * Its holder is the one it goes off on, wherever it is.
 */
UCLASS(NotPlaceable)
class CHAOSIMPACT_API AChaosImpactPartyBomb : public AActor
{
	GENERATED_BODY()

public:
	// (Its multicasts go into a standalone battle's replay recording too.)
	CHAOSIMPACT_RECORD_MULTICASTS()

private:

public:
	AChaosImpactPartyBomb();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Tick(float DeltaSeconds) override;

	// ---- Server
	/** To NewHolder (from From when it is passed on; a new bomb when Fuse > 0: its fuse starts again). */
	void GiveTo(APawn* NewHolder, APawn* From, double Now, float Fuse);
	/** Someone hit its holder: the fuse burns shorter. */
	void Burn(float Seconds, double Now);
	/** Whether it may go to Target now (not straight back to the one who just passed it). */
	bool CanPassTo(const APawn* Target, double Now) const;
	/** Gone off: the blast everywhere; the bomb is spent (the game mode removes it). */
	void Explode();
	/** Thrown: it rides this ball until the ball hits someone or comes to rest. */
	void Launch(AChaosImpactBall* Ball, double Now);
	/** Missed: lying at At, handing itself to anyone who steps in until it flies back. */
	void Land(const FVector& At, double Now);
	/** Server: where its ball was last seen (it lands there if the ball is gone). */
	FVector GetLastFlightLocation() const { return LastFlightLocation; }

	// ---- Every machine
	APawn* GetHolder() const { return Holder; }
	double GetFuseEndsAt() const { return FuseEndsAt; }
	float GetFuseTotal() const { return FuseTotal; }
	/** Seconds left on the fuse (this machine's clock of the room), 0 when spent. */
	float GetFuseLeft() const;
	bool IsSpent() const { return bSpent; }
	/** Where it is drawn now (over its holder's head, or on its way to them). */
	FVector GetShownLocation() const;
	double GetGivenAt() const { return GivenAt; }
	bool IsNewBomb() const { return bNewBomb; }
	EChaosImpactBombState GetState() const { return State; }
	AChaosImpactBall* GetFlightBall() const { return FlightBall; }
	FVector GetLandedAt() const { return LandedAt; }
	/** Seconds before a landed bomb flies back to its thrower (0 unless landed). */
	float GetLandedLeft() const;

protected:
	virtual void BeginPlay() override;

	UFUNCTION()
	void OnRep_Holder();

	UFUNCTION(NetMulticast, Reliable)
	void MulticastBlast(FVector_NetQuantize At);
	/** Every machine: the bomb thudding down where a throw missed. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastBlast_Landed(FVector_NetQuantize At);

private:
	UPROPERTY(ReplicatedUsing=OnRep_Holder)
	TObjectPtr<APawn> Holder;
	/** Who passed it last (it cannot go straight back to them for a moment). */
	UPROPERTY(Replicated)
	TObjectPtr<APawn> PassedFrom;
	UPROPERTY(Replicated)
	double FuseEndsAt = 0.0;
	UPROPERTY(Replicated)
	float FuseTotal = ChaosImpactPartyTag::BombFuseSeconds;
	/** When it came to its holder (server time), and from where (its flight in). */
	UPROPERTY(Replicated)
	double GivenAt = 0.0;
	UPROPERTY(Replicated)
	FVector_NetQuantize10 GivenFrom = FVector::ZeroVector;
	/** A fresh bomb (it drops in from above) rather than one passed on. */
	UPROPERTY(Replicated)
	bool bNewBomb = true;
	UPROPERTY(Replicated)
	bool bSpent = false;
	UPROPERTY(Replicated)
	EChaosImpactBombState State = EChaosImpactBombState::Held;
	UPROPERTY(Replicated)
	TObjectPtr<AChaosImpactBall> FlightBall;
	UPROPERTY(Replicated)
	FVector_NetQuantize10 LandedAt = FVector::ZeroVector;
	UPROPERTY(Replicated)
	double LandedUntil = 0.0;
	FVector LastFlightLocation = FVector::ZeroVector;
	/** The hand-over circle round a landed bomb. */
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> LandRing;
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> LandFill;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LandRingMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LandFillMaterial;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Shell;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Cap;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Fuse;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Spark;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Halo;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> Light;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ShellMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SparkMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HaloMaterial;

	double GetNow() const;
	/** This machine: the tick of the fuse (faster and higher near the end) and the hiss. */
	double NextTickAt = 0.0;
	TWeakObjectPtr<APawn> ShownHolder;
};

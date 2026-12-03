#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactCPUController.generated.h"

class AChaosImpactBall;
class AChaosImpactCharacter;

/**
 * CPU opponent that plays the same character under the same rules as a human.
 * It simulates ball flight (arc gravity, floor pickup, wall reflections and the release delay),
 * dodges by testing walk/dash/jump escapes against every incoming ball, leads moving targets,
 * searches bank shots, times throws against committed opponents and manages balls and stamina.
 */
UCLASS()
class AChaosImpactCPUController : public AAIController
{
	GENERATED_BODY()

public:
	/** The stage changed in this world (a new one in the old one's place): its route grid is worked out again. */
	static void ForgetStageGrid(const UWorld* World);
	/** Development: seconds spent thinking by every CPU so far (to measure how heavy they are). */
	static double DevThinkSeconds;
	/** Development: the same split up (perception, learning, target, dodging, offence, positioning). */
	static double DevSectionSeconds[6];
	/** Development: time in the heavier parts (PlanSureShot, CollectExactThreats, EvaluateEscape, UpdateEvasion,
	 * ChooseSafeDirection, GetHazardAt, FindVantagePoint, RouteToward, SelectPickup, UpdateLearning). */
	static double DevPartSeconds[10];
	AChaosImpactCPUController();
	virtual void Tick(float DeltaSeconds) override;
	bool UsesArcFlightMode() const;

	/** 0 = relaxed sparring partner, 1 = full strength. Scales reaction time, aim error and tactics. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|CPU", meta=(ClampMin="0.0", ClampMax="1.0"))
	float Skill = 1.0f;

	/**
	 * The VS rules' CPU strength (ChaosImpactMatch::CPULevel*): よわい for beginners, ふつう, つよい (the full CPU), or
	 * さいきょう, which plays the game out exactly (see the "さいきょう" section of the .cpp).
	 * Sets Skill and the handicaps below; つよい and さいきょう have none.
	 */
	void SetDifficulty(int32 Level);
	int32 GetDifficulty() const { return Difficulty; }
	/** ソロ (2026-11-22, 星降る舞踏会's dodge fairies): notices every ball and dodges at once, whatever its strength. */
	void SetNimble() { DodgeChance = 1.0f; ExtraReactionSeconds = 0.0f; MoveSpeedScale = FMath::Max(MoveSpeedScale, 1.0f); }

	/**
	 * Spawned by the game mode for a VS match or training (call before possessing). Otherwise it took over a character
	 * placed in a level (a solo mode enemy) and plays as that character's own settings say (CPULevel, SoloTeam).
	 */
	void MarkAsMatchCPU() { bMatchCPU = true; }
	bool IsMatchCPU() const { return bMatchCPU; }
	/** The duel's boss (さいきょう in a duel), whether it plays as one. Tests: set either way (unset: as in play). */
	bool IsDuelBoss() const { return bDuelBoss; }
	void SetDuelBossForTests(const TOptional<bool> bBoss) { DuelBossForTests = bBoss; }
	/**
	 * Tests: さいきょう as it played before its 2026-12-02 upgrade (the user: "今の最強を余裕で圧倒するくらいの強さ"): the
	 * opponent the new play is measured against. Never set in a match.
	 */
	void SetLegacyTacticsForTests(const bool bLegacy) { bLegacyTactics = bLegacy; }
	bool UsesMasterTactics() const { return bPerfect && !bLegacyTactics; }
	/** Tests: the kind of ball it let go last (what a hit that follows was). */
	uint8 GetLastThrownTypeForTests() const { return LastThrownType; }
	/** Tests: whether this CPU sees a wall it jumps ahead (Origin: a character's middle), and how far it can walk. */
	bool HasLowObstacleAheadForTests(const FVector& Origin, const FVector& Direction) const { return HasLowObstacleAhead(Origin, Direction); }
	float GetFreeTravelForTests(const FVector& Origin, const FVector& Direction, float MaxDistance) const { return GetFreeTravel(Origin, Direction, MaxDistance); }

protected:
	virtual void OnPossess(APawn* InPawn) override;

private:
	bool UpdateCrashObjective(AChaosImpactCharacter* Self, AChaosImpactCharacter* Enemy, float Now, bool bEvading);
	/** パーティルール: where to go (rubies to collect; the crown to take, or opponents to run from while wearing it). */
	void UpdatePartyObjective(AChaosImpactCharacter* Self, float Now, bool bEvading);
	/** バトルロイヤル: into the area (the next one once it is about to close), before anything else but a dodge. */
	void UpdateRoyaleZone(AChaosImpactCharacter* Self, float Now, bool bEvading);
	/**
	 * (2026-11-25, the user: CPUs use the heart too, staying alive is hard.) バトルロイヤル: hurt, a heal ball is fetched,
	 * set down at its feet once nobody is pressing (at once when one hit from going down), and stood on until it heals;
	 * the heal ball is never thrown at anyone. True while it walks to (or stands on) its own heal spot.
	 */
	bool UpdateRoyaleHealing(AChaosImpactCharacter* Self, float Now, bool bEvading);
	/** The heal ball counts in this match for this CPU (バトルロイヤル only; solo CPUs leave it to the player). */
	bool UsesHealBalls() const;
	/** Balls in hand that can be thrown at someone (a heal ball is not one). */
	int32 CountThrowableBalls(const AChaosImpactCharacter* Self) const;
	bool HoldsHealBall(const AChaosImpactCharacter* Self) const;
	/** A heal ball would be fetched now: バトルロイヤル, hurt, none in hand, no own spot waiting. */
	bool WantsHealBall(const AChaosImpactCharacter* Self) const;
	TWeakObjectPtr<class AChaosImpactGadget> OwnHealSpot;
	float HealPlacedAt = -10.0f;
	/** Setting its heal ball down: the throw begun (let go a moment later, a short lob that lands at its feet). */
	bool bPlacingHeal = false;
	float HealChargeAt = 0.0f;
public:
	/** Its own heal spot it is making for (tests). */
	const class AChaosImpactGadget* GetOwnHealSpotForTests() const { return OwnHealSpot.Get(); }
private:
	/**
	 * (2026-11-23, the user: CPUs were weak against burning ground, black holes and the like.) After every plan of where to
	 * go: never walk into what an opponent left on the floor, and out of it at once (by a dash from a black hole's pull or
	 * the middle of a fire). Every strength; the weaker ones notice a little later and only once they stand in it.
	 */
	void ApplyHazardGuard(AChaosImpactCharacter* Self, float Now, bool bEvading);
	float HazardSince = -1.0f;
	float NextHazardDashAt = 0.0f;
	/** チーム戦: a teammate going for the same opponent (the nearest one near it), for coming at them from another side. */
	const AChaosImpactCharacter* FindFlankMate(const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target) const;
	/** チーム戦 is being played (teammates to work with). */
	bool IsTeamPlay() const;
public:
	/** The opponent it is after (tests). */
	const AChaosImpactCharacter* GetCurrentTarget() const { return CurrentTarget.Get(); }
private:
	/**
	 * (2026-11-24) Holding an opponent caught in a prison ball: thrown out past the area's edge when it is close
	 * (バトルロイヤル), else left to the usual throw at a nearby opponent in sight, else smashed into the nearest wall.
	 * True while it does so.
	 */
	bool TryThrowCaptive(AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target, float Now);
	/** This tick it stands to throw a captive (it does not walk meanwhile). */
	bool bThrowingCaptive = false;
	float PartyTraceAt = 0.0f;
	struct FShotPlan
	{
		bool bValid = false;
		bool bBankShot = false;
		FVector Direction = FVector::ForwardVector;
		/** Seconds from the throw input until the ball reaches the target, including release delay. */
		float ArrivalSeconds = 0.0f;
		float Quality = 0.0f;
	};

	/** スマホ版: the plan re-solved while charging, kept for a frame (its target and when). */
	FShotPlan ChargingPlan;
	TWeakObjectPtr<const AChaosImpactCharacter> ChargingPlanTarget;
	float ChargingPlanAt = -10.0f;

	struct FBallThreat
	{
		TArray<FVector> Path;
		float StepSeconds = 0.0f;
		/** The ball's own size (a grown snowball or a nova is far bigger than a ball). */
		float HitRadius = 24.0f;
		/** Height either side that still counts (a beam is a tall shaft of light); 0: the ball's own. */
		float HitHeight = 0.0f;
		/** It bursts where its path ends, hitting everyone within this far (0: no blast). */
		float BurstRadius = 0.0f;
		bool bBursts = false;
		/** A fire ball: the ground under its whole path burns once it has passed. */
		bool bTrail = false;
	};

	/** さいきょう: a throw worked out with the real flight of the ball in hand, and whether it can be escaped at all. */
	struct FSureShot
	{
		bool bValid = false;
		/** Neither walking nor a dash in time gets the target out of it. */
		bool bSure = false;
		/** Walking cannot get the target out of it: only a dash can. */
		bool bWalkProof = false;
		FVector Direction = FVector::ForwardVector;
		/** Seconds from releasing the throw until it hits. */
		float ArrivalSeconds = 0.0f;
	};

	// Perception
	void UpdatePerception(const AChaosImpactCharacter* Self, float DeltaSeconds, double Now);
	FVector GetObservedVelocity(const AChaosImpactCharacter* Observed) const;
	float GetReactionSeconds() const;

	// Ball flight prediction
	void SimulateBallPath(const FVector& Start, FVector Velocity, bool bArc, float HorizonSeconds,
		float StepSeconds, const AActor* IgnoredA, const AActor* IgnoredB, TArray<FVector>& OutPath) const;
	float GetArcFlightLimitSeconds() const;

	// Defence
	void CollectThreats(const AChaosImpactCharacter* Self, double Now, TArray<FBallThreat>& OutThreats) const;
	float EvaluateEscape(const AChaosImpactCharacter* Self, const TArray<FBallThreat>& Threats,
		const FVector& Direction, float TravelLimit, bool bDash, bool bJump) const;
	float EarliestContactSeconds(const AChaosImpactCharacter* Self, const TArray<FBallThreat>& Threats) const;
	bool UpdateEvasion(AChaosImpactCharacter* Self, float Now);
	/** Steps off the line of an opponent's tornado heading this way, dashing out when it is already close. */
	bool UpdateTornadoEvasion(AChaosImpactCharacter* Self, float Now);

	// Offence
	AChaosImpactCharacter* SelectTarget(const AChaosImpactCharacter* Self) const;
	FShotPlan PlanShot(const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target,
		float ChargeAlpha, bool bAllowBank) const;
	float FindShotArrival(const TArray<FVector>& Path, float StepSeconds, const AChaosImpactCharacter* Target,
		const FVector& TargetVelocity, float LaunchDelay) const;
	float ChooseDesiredCharge(const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target) const;
	void UpdateOffense(AChaosImpactCharacter* Self, AChaosImpactCharacter* Target, float Now);
	/** 合体ボール (rules あり): holding a pair that joins, a moment later it joins them (the weaker, the later and the less often). */
	void UpdateFusion(AChaosImpactCharacter* Self, float Now);
	float FusionPairSeenAt = -1.0f;
	float FusionDelay = 0.0f;
	bool bFusionWanted = false;
	/** Opportunistic close-range disarm, with a visible reaction delay and the human tackle's rules. */
	bool TryTackle(AChaosImpactCharacter* Self, float Now);
	TWeakObjectPtr<AChaosImpactCharacter> TackleTarget;
	float TackleOpportunityAt = 0.0f;
	float NextTackleAt = 0.0f;
	/** A support role near a teammate; never curls up with nobody left to throw it. */
	bool UpdateTeamBallForm(AChaosImpactCharacter* Self, float Now, bool bAllowStart);
	TWeakObjectPtr<AChaosImpactCharacter> BallFormMate;
	float NextBallFormAt = 0.f;
	float BallFormReadyAt = 0.f;
	float BallFormStartedAt = -1.f;

	// Positioning and ball economy
	AChaosImpactBall* SelectPickup(const AChaosImpactCharacter* Self) const;
	bool TryCollectNearbyBall(AChaosImpactCharacter* Self, float Now);
	void UpdatePositioning(AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target, float Now);

	// Navigation
	FVector AvoidNearbyObstacle(const FVector& Origin, const FVector& DesiredDirection) const;
	/** Steering with a short commitment, so the CPU cannot dither between two ways around the same wall. */
	FVector SteerAroundObstacles(const FVector& Origin, const FVector& DesiredDirection, float Now);
	/** Walls are hit; balls and other characters are not. Returns how far it got and the wall it met. */
	float SweepWalls(const FVector& Origin, const FVector& Direction, float MaxDistance,
		FVector& OutWallNormal, const AActor* IgnoredActor = nullptr) const;
	/** Keeps characters from piling into each other while they share a lane. */
	FVector GetSeparationDirection(const AChaosImpactCharacter* Self) const;
	bool IsPathClear(const FVector& Origin, const FVector& Direction, float Distance) const;
	float GetFreeTravel(const FVector& Origin, const FVector& Direction, float MaxDistance,
		const AActor* IgnoredActor = nullptr) const;
	bool HasLowObstacleAhead(const FVector& Origin, const FVector& DesiredDirection) const;
	void TryTraverseObstacle(AChaosImpactCharacter* ControlledCharacter,
		const FVector& Direction, float Now);
	void UpdateStuckRecovery(AChaosImpactCharacter* ControlledCharacter, float Now);

	TMap<TWeakObjectPtr<AChaosImpactCharacter>, FVector> LastObservedLocations;
	TMap<TWeakObjectPtr<AChaosImpactCharacter>, FVector> ObservedVelocities;
	/** How the target's speed is changing, so a shot leads a player who is still turning. */
	TMap<TWeakObjectPtr<AChaosImpactCharacter>, FVector> ObservedAccelerations;
	FVector GetObservedAcceleration(const AChaosImpactCharacter* Observed) const;
	TMap<TWeakObjectPtr<AChaosImpactBall>, double> BallFirstSeenAt;
	TWeakObjectPtr<AChaosImpactCharacter> CurrentTarget;

	/** Height of the ball above this character's feet at release; refined from observed throws. */
	float LearnedReleaseHeight = 130.0f;
	float DesiredChargeAlpha = 0.5f;
	float ChargeStartedAt = 0.0f;
	float LastValidShotAt = 0.0f;
	float ShotAimErrorDegrees = 0.0f;

	float NextDecisionAt = 0.0f;
	float NextThrowAt = 0.0f;
	float NextBankSearchAt = 0.0f;
	float NextStrafeChangeAt = 0.0f;
	float NextJumpAt = 0.0f;
	float StopJumpAt = 0.0f;
	FVector DesiredMoveDirection = FVector::ZeroVector;
	FVector EscapeMoveDirection = FVector::ZeroVector;
	FVector EvadeDirection = FVector::ZeroVector;
	FVector LastProgressLocation = FVector::ZeroVector;
	/** The way around an obstacle that is being followed, and how long it is kept before rethinking. */
	FVector AvoidCommitDirection = FVector::ZeroVector;
	float AvoidCommitUntil = 0.0f;
	/** Consecutive checks that made no progress; each one tries a stronger way out. */
	int32 StuckStreak = 0;
	FVector HomeLocation = FVector::ZeroVector;
	float DesiredMoveScale = 0.0f;
	float LastProgressCheckAt = 0.0f;
	float EscapeUntil = 0.0f;
	float EvadeUntil = 0.0f;
	/** The current dodge is out of a tornado's way (kept while it lasts, over ball dodges). */
	float TornadoEvadeUntil = 0.0f;
	float StrafeSign = 1.0f;
	bool bHoldingJump = false;

	// ---- さいきょう
	bool bPerfect = false;
	bool bLegacyTactics = false;
	uint8 LastThrownType = 0;
	/**
	 * さいきょう in a duel (one opponent, nobody else to watch): its duel play (see the duel parts of the .cpp). No
	 * advantage of any kind but the way it plays.
	 */
	bool bDuelBoss = false;
	TOptional<bool> DuelBossForTests;
	/** In a duel, hunting dashes only while this much stamina is left (the rest is kept for getting out of the way). */
	static constexpr float DuelHuntDashStamina = 4.0f;
	/** In a duel, an unarmed opponent's nearest ball within this far is guarded (stood over, between it and them). */
	static constexpr float DuelGuardBallRange = 1800.0f;
	/**
	 * Hunting: behind on points, the match nearly over without a lead, or the target simply running. Then it cuts the
	 * runner off from open floor (herding them to the walls), closes in with dashes (always keeping one for a dodge)
	 * and keeps throwing to wear their dashes down, instead of waiting for a certain shot that never comes.
	 */
	bool UpdateHunting(const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target, float Now);
	bool bHunting = false;
	/**
	 * Around walls: the stage as a grid of metre squares (built once per stage), and from the goal how many squares
	 * away every square is. When a wall stands between it and where it is going, さいきょう walks the shortest way
	 * round instead of pressing into the wall.
	 */
	FVector RouteToward(const AChaosImpactCharacter* Self, const FVector& Goal, float Now);
	TArray<int32> RouteDistances;
	FIntPoint RouteGoalCell = FIntPoint(-1, -1);
	float RouteBuiltAt = -100.0f;
	FVector RouteDirection = FVector::ZeroVector;
	float RouteDirectionAt = -100.0f;
	FVector RouteDirectionGoal = FVector::ZeroVector;
	float DevTraceAt = 0.0f;
	static constexpr float PerfectDecisionSeconds = 0.025f;
	static constexpr float PerfectShotPlanSeconds = 0.03f;
	/** At most this many CPUs plan a throw in one frame (all CPUs together). */
	static constexpr int32 MaxShotPlansPerFrame = 2;
	/** Stamina a hunting dash needs: one dash's worth always stays back for getting out of a ball's way. */
	static constexpr float HuntDashStaminaReserve = 2.2f;
	/** Hunting throws (not certain ones) only from this near: from further a dodger always gets out of the way. */
	static constexpr float HuntThrowRange = 1500.0f;
	float HuntUntil = 0.0f;
	float NextHuntDashAt = 0.0f;
	static int32 GetPoints(const AChaosImpactCharacter* Character);
	/** Holding a snowball: waggling the movement in place rolls it up far faster than walking (and keeps it here). */
	bool bSnowMashing = false;
	FVector SnowMashAxis = FVector::ZeroVector;
	float SnowMashSign = 1.0f;
	float NextSnowMashFlipAt = 0.0f;
	/** The shot planned last: planned a few times a second while charging, not every frame (it is costly). */
	FSureShot CachedShot;
	float CachedShotAt = -1.0f;
	TWeakObjectPtr<const AChaosImpactCharacter> CachedShotTarget;
	/** Burning ground right now (fire, fire trails, a black hole's centre): x, y, z and reach. A dodge never runs through it. */
	TArray<FVector4> ActiveBurns;
	void CollectActiveBurns(const AChaosImpactCharacter* Self);
	/** A ball's whole flight as it really goes: its own size, gravity, homing, rebounds and speed-ups, and its blast. */
	void SimulateTypedFlight(const FVector& Start, FVector Velocity, EChaosImpactBallType Type, float Radius, bool bArc,
		float GravityScale, float HorizonSeconds, float StepSeconds, const AActor* IgnoredA, const AActor* IgnoredB,
		const AChaosImpactCharacter* HomingTarget, FBallThreat& Out,
		const TFunction<bool(int32 Index, const FVector& From, const FVector& To)>& StopWhen = nullptr) const;
	static float GetBurstRadius(EChaosImpactBallType Type, float Scale);
	/** Every ball that could still reach this CPU, seen at once, flown exactly. */
	void CollectExactThreats(const AChaosImpactCharacter* Self, TArray<FBallThreat>& OutThreats) const;
	/** Where the target will be after Seconds: it keeps its way (not through walls), a dash stops at its end, a black hole draws it in. */
	FVector PredictTargetAt(const AChaosImpactCharacter* Target, float Seconds) const;
	FSureShot PlanSureShot(const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target, float ChargeAlpha) const;
	void UpdateOffensePerfect(AChaosImpactCharacter* Self, AChaosImpactCharacter* Target, float Now);
	void UpdateNovaPerfect(AChaosImpactCharacter* Self, AChaosImpactCharacter* Target, float Now);
	/** Nobody armed is near enough to punish standing still for a nova's charge. */
	bool IsNovaSafe(const AChaosImpactCharacter* Self) const;
	/** How bad it is to stand there: burning ground, a black hole, smoke, a tornado, a nova coming down, the stage's edge. */
	float GetHazardAt(const AChaosImpactCharacter* Self, const FVector& Point) const;
	/** What GetHazardAt goes by, gathered once a frame (zones, tornadoes, novas coming down), and the floor under each
	 * square once found (the stage does not move: the edge is where it was). */
	struct FHazardSnapshot
	{
		float At = -1.0f;
		struct FZone
		{
			FVector2D Center = FVector2D::ZeroVector;
			float Radius = 0.0f;
			float Age = 0.0f;
			EChaosImpactBallType Type = EChaosImpactBallType::Normal;
		};
		TArray<FZone> Zones;
		TArray<FVector2D> Tornadoes;
		/** x, y and reach. */
		TArray<FVector> NovaLandings;
		/** A closing area (バトルロイヤル's, a sudden death's) and how far it reaches now. */
		TWeakObjectPtr<const class AChaosImpactSuddenDeathZone> Area;
		float AreaRadius = 0.0f;
	};
	mutable FHazardSnapshot HazardSnapshot;
	void RefreshHazardSnapshot(const AChaosImpactCharacter* Self) const;
	/** How exposed a spot is: armed opponents with a clear line to it, the nearer the worse. */
	float GetExposureAt(const AChaosImpactCharacter* Self, const FVector& Point) const;
	/** Armed opponents near enough, with a clear line, to throw at this CPU now. */
	int32 CountArmedThreats(const AChaosImpactCharacter* Self) const;
	/** The way closest to Desired that keeps out of hazards and corners. */
	FVector ChooseSafeDirection(const AChaosImpactCharacter* Self, const FVector& Desired) const;
	static float GetPickupValue(EChaosImpactBallType Type);
	/** The same while hunting a runner (fast balls and wide ones first). */
	static float GetHuntPickupValue(EChaosImpactBallType Type);

	/**
	 * さいきょう keeps learning through the match. Each opponent's habits: how quickly they start to dodge a throw,
	 * how far off a look-ahead at their movement turns out, and how often they answer a throw with a dash. And every
	 * hit that gets through to it: dodges keep a wider berth, dashes come earlier, blasts are given more room.
	 */
	struct FOpponentModel
	{
		float ReactionSeconds = 0.15f;
		float PredictionError = 0.0f;
		float DashAnswerRate = 0.5f;
		int32 ThrowsSeen = 0;
		double WatchSince = -1.0;
		FVector WatchVelocity = FVector::ZeroVector;
		/** Across the throw watched: stepping this way is getting out of its way. */
		FVector WatchSide = FVector::ZeroVector;
		TArray<TPair<double, FVector>, TInlineAllocator<8>> Predictions;
		double NextPredictionAt = 0.0;
	};
	TMap<TWeakObjectPtr<AChaosImpactCharacter>, FOpponentModel> Models;
	void UpdateLearning(const AChaosImpactCharacter* Self, float Now);
	/** A throw just went at Target along Direction: watch how it answers. */
	void NoteThrowAt(const AChaosImpactCharacter* Target, const FVector& Direction, float Now);
	const FOpponentModel* FindModel(const AChaosImpactCharacter* Target) const;
	float LastSelfHealth = -1.0f;
	double LastLearnedHitAt = -100.0;
	int32 HitsTaken = 0;
	float LearnedDodgeMargin = 0.0f;
	float LearnedDashLead = 0.0f;
	float LearnedBurstMargin = 0.0f;
	float LearnedHorizonBonus = 0.0f;
	/** How far a dodge must keep from a ball beyond touching (wider once hits have got through). */
	float GetSafeMargin() const;

	/** Somewhere near to walk straight to with a clear shot at the target, when a wall is in the way. */
	bool FindVantagePoint(const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target, float Ideal, FVector& OutPoint) const;
	bool HasClearShotFrom(const FVector& Point, const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target) const;
	FVector VantagePoint = FVector::ZeroVector;
	float VantageUntil = 0.0f;

	// ---- さいきょう since 2026-12-02 (ChaosImpactCPUMaster.cpp; the user: "今の最強を余裕で圧倒するくらいの強さ", "常に最適解で
	// 行動して圧倒してほしい"). What the old play did not know: each kind of ball used as it is best used (a snowball rolled
	// up as fast as the rules allow and run into them, mines and barriers set where they count, birds let go at once, a
	// drive ball only while nobody can punish it), throws only when they cost a dash at least, the moments an opponent
	// cannot move at all (stunned, stumbling after a missed tackle), hooks seen coming, and tackles stepped out of.
	/** True when it dealt with the ball in hand its own way (the certain-shot play does the rest). */
	bool UpdateMasterOffense(AChaosImpactCharacter* Self, AChaosImpactCharacter* Target, float Now);
	bool UpdateMasterSnow(AChaosImpactCharacter* Self, AChaosImpactCharacter* Target, float Now);
	bool UpdateMasterGadget(AChaosImpactCharacter* Self, AChaosImpactCharacter* Target, float Now);
	bool UpdateMasterSimae(AChaosImpactCharacter* Self, AChaosImpactCharacter* Target, float Now);
	bool UpdateMasterDrive(AChaosImpactCharacter* Self, AChaosImpactCharacter* Target, float Now);
	/** Which of two balls goes first: what costs them a dash for nothing, then the plain one; the surest while their dash is down. */
	void UpdateMasterBallOrder(AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target, float Now);
	/** An opponent's tackle coming its way: out of the rush's lane (a dash; it then stumbles past). True while it does. */
	bool UpdateMasterGuard(AChaosImpactCharacter* Self, float Now);
	/** Lets the ball in hand go (noting what it was and how the target answers). */
	void MasterRelease(AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target, const FVector& Direction, float Now, const TCHAR* Why);
	/** How long Target can neither walk nor dash from now (stunned by a tackle, rushing, stumbling after a miss). */
	float GetHelplessSeconds(const AChaosImpactCharacter* Target) const;
	/**
	 * Several about (2026-12-02, the user: 「複数人戦、チーム戦でも最強の頭脳にして常に最適解を、チームなら連携もしっかり」).
	 * Seconds until something not this CPU's own reaches Target (a ball flying at them, a throw let go at them and still
	 * in the hand); below 0: nothing. A throw of its own that lands just after is the second of a volley: the first took
	 * their dash, or their eyes.
	 */
	float GetUnderFireSeconds(const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target) const;
	/** チーム戦: with two balls and a teammate beside it with none, one is put down for them. */
	void UpdateMasterTeamShare(AChaosImpactCharacter* Self, float Now);
	float NextTeamShareAt = 0.0f;
	/** Hooks flying out at this CPU, as balls are (the old play never saw them). */
	void CollectHookThreats(const AChaosImpactCharacter* Self, TArray<FBallThreat>& OutThreats) const;
	/** The blast of a ball as this match's rules have it (a duel's black hole and smoke are smaller). */
	float GetMasterBurstRadius(EChaosImpactBallType Type, float Fallback) const;
	float NextBallOrderAt = 0.0f;
	/** A snowball being rolled up (waggling as fast as counts, zigzagging on its way), or rolled at the target. */
	bool bMasterSnowGrow = false;
	bool bMasterSnowRush = false;
	FVector MasterSnowHeading = FVector::ZeroVector;
	float MasterSnowRushSince = -1.0f;
	float MasterSnowThrowUntil = 0.0f;
	float MasterSnowDashAt = -10.0f;
	/** Turning round and round with the snowball rolled in front: it sweeps all about its carrier (the user: 「転がしながらずっと
	 *  回転してた方が効果ある」). */
	bool bMasterSnowSpin = false;
	/** When it began rolling this snowball up, and how big it was then (how fast it grows is logged). */
	float MasterSnowGrowSince = -1.0f;
	float MasterSnowGrowFrom = 0.0f;
	/** Where the gadget in hand is to land, and until when that stands. */
	FVector MasterGadgetSpot = FVector::ZeroVector;
	float MasterGadgetSpotUntil = 0.0f;
	float MasterGadgetSince = -1.0f;
	float MasterGuardUntil = 0.0f;
	/** A ball in hand it cannot use just now (a drive ball while they are armed, a barrier with nothing to stop): another is fetched. */
	bool bMasterIdleBall = false;
	/** バトルロイヤル: hurt, a heal ball in hand, and someone could throw at it: room is made first (out of their sight or reach). */
	bool bMasterWantsSpace = false;
	/**
	 * バトルロイヤル with two or more opponents still standing: who is left at the bell wins (alive first, then HP), so it
	 * keeps out of exchanges (nobody's crossfire), goes in only for someone who cannot answer, and heals. With one
	 * opponent left it is a duel again.
	 */
	bool bMasterCareful = false;
	/**
	 * バトルロイヤル with teams (2026-12-02, the user: 「味方が体力すくない時とかにヒールボール近くに投げてあげるとかそういう協力
	 * プレイもしてほしい」): a teammate worse off than itself gets its heal ball, lobbed to land at their feet (any spot
	 * heals anyone who stands on it). The lob begun for that, and for whom.
	 */
	bool bGivingHeal = false;
	TWeakObjectPtr<const AChaosImpactCharacter> HealFor;
	/** A teammate of this CPU who is hurt (and how hurt the worst one is), for fetching a heal ball on their account. */
	const AChaosImpactCharacter* FindHurtTeammate(const AChaosImpactCharacter* Self, float MaxDistance) const;
	/**
	 * (2026-12-02, the user: CPUs near the area's edge left a ball lying and shuffled to and fro on the spot.) The ball it
	 * is walking to this look, so keeping inside the area does not pull it back from a ball that lies inside it. And the
	 * closing area there is (バトルロイヤル's, or a sudden death's: the CPUs knew nothing of the latter).
	 */
	bool bPickupGoal = false;
	FVector PickupGoal = FVector::ZeroVector;
	/** (The one this CPU is in: a tournament plays several duels in one world, each with its own.) */
	const class AChaosImpactSuddenDeathZone* FindArea(const FVector& Near) const;

	bool bMatchCPU = false;

	// Handicaps for the weaker CPUs (SetDifficulty); at つよい they change nothing.
	int32 Difficulty = 2;
	/** The share of incoming balls noticed at all; the rest are not dodged. */
	float DodgeChance = 1.0f;
	/** Balls this CPU did not notice. */
	TSet<TWeakObjectPtr<AChaosImpactBall>> UnnoticedBalls;
	/** Added to the reaction time from Skill. */
	float ExtraReactionSeconds = 0.0f;
	/**
	 * A shaky hand: each throw leaves up to this many degrees off the planned line. The planner corrects its
	 * own aim error, so this is added only to the direction actually thrown.
	 */
	float ReleaseShakeDegrees = 0.0f;
	float ReleaseShakeThisThrow = 0.0f;
	/** How much of a moving target's motion the shot leads (1 = all of it). */
	float LeadScale = 1.0f;
	/** Walking speed out of the full speed, dodges included. */
	float MoveSpeedScale = 1.0f;
	/** Longer waits between throws. */
	float ThrowDelayScale = 1.0f;
	/** Now and then stands around for a moment: the chance per second, and until when. */
	float IdleChancePerSecond = 0.0f;
	float IdleUntil = 0.0f;
	/** A perched shima-enaga flock is noticed once, then shaken off after a difficulty-dependent reaction. */
	double SimaePerchedSince = -1.0;
	double SimaeDashAt = -1.0;
	/** The planned direction with this throw's shake. */
	FVector ShakeAim(const FVector& Direction) const;
};

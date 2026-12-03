#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactDuelStage.h"
#include "ChaosImpactDuelStages.generated.h"

class UPointLightComponent;
class URotatingMovementComponent;

/**
 * The 1v1 stages beside カオスアリーナ (2026-11-16). Each the same square (DuelHalfExtent) with the starts in the same
 * places (red -X, blue +X), mirrored across the middle line so neither side has anything the other lacks, and lit from
 * almost overhead so both ends see the same light. Their shapes differ:
 *  - 天空神殿 (1): the solo temple's stone over the sea of clouds: ruins round the altar; an unseen wall along its
 *    balustrade stops players and balls (2026-12-01, the user: balls flew off its edge).
 *  - 夕焼けコート (2): a street court at sunset, now the town's skate spot (2026-12-01): a funbox across the middle line,
 *    graffiti walls down the north lane, bleachers down the south, a ledge and two dumpsters before each start; the
 *    city and palms beyond the fence.
 *  - 夜の屋上 (3): a factory roof at night. Two zigzag ducts run the length of the roof and split it into three lanes,
 *    crossing where they peak; air units either side of the helipad in the middle; the city's lights all round.
 * Added 2026-12-01 (ChaosImpactDuelStagesMore.cpp), each in a solo world's own looks. These three are the same turned
 * half round about the middle (not mirrored: the user, "どっちから始まるかによって戦況変わる"): what a player has on
 * their right, the other has on their right too.
 *  - 紅葉の湯 (4): a hot-spring inn's yard on a clear autumn afternoon (the bright one). The spring's basin sunk a
 *    step into the middle with a rock in it, boulders where the straight line meets it, stone lanterns at its
 *    corners; a deck one step up down each long side with paper screens; maples, the inn, a gate behind each end.
 *  - クリスタル洞窟 (5): a frozen lake in a cave of glowing crystals. The great crystal in the middle, stalagmites
 *    of ice on the diagonals; to each player's right a frozen terrace (two steps up), to their left a stand of
 *    slim crystals.
 *  - 地下鉄ホーム (6): a subway station. Each player's own platform, the track bed between them a short jump down;
 *    a crossing in the middle down at the rails (each platform ramps down to it); pillars on each platform, a
 *    kiosk to the player's right, drink machines to their left. (No ticket gates: those are upstairs.) The one
 *    1v1 stage with a gimmick (the user, 2026-12-01: "地下鉄だけ電車来るギミック"): now and then a train comes
 *    through; the crossing's alarm rings and flashes for three seconds first, then it runs the track's length: a
 *    solid train (players and balls cannot pass through it), and whoever is down on the track when it reaches them
 *    takes one and is thrown up onto the nearer platform.
 */
UCLASS(meta=(DisplayName="Chaos Impact Duel Stage: Temple"))
class AChaosImpactDuelTempleStage : public AChaosImpactDuelStage
{
	GENERATED_BODY()

public:
	AChaosImpactDuelTempleStage();
	virtual int32 GetDuelStageIndex() const override { return 1; }
	/** The middle: the altar's radius, where the halves begin, and where the side walkways begin. */
	static constexpr float AltarRadius = 460.0f;
	static constexpr float HalfStart = 900.0f;
	static constexpr float WalkwayStart = 1250.0f;
	/** Half the width of the bridges along the middle line (to each half) and across it (to the walkways). */
	static constexpr float BridgeHalfWidth = 160.0f;
	static constexpr float CrossHalfWidth = 150.0f;

protected:
	virtual FDuelLook GetArenaLook() const override;
	virtual FDuelSky GetSky() const override;

	UPROPERTY(VisibleAnywhere, Category="Chaos Impact|Duel Stage")
	TObjectPtr<USceneComponent> RingRoot;
	UPROPERTY(VisibleAnywhere, Category="Chaos Impact|Duel Stage")
	TObjectPtr<URotatingMovementComponent> RingTurn;

public:
	virtual FStageGrade GetStageGrade() const override;

protected:
	/** (2026-12-02) The detail the stage gained when every older stage was raised to the new ones' level: looks only. */
	void BuildDetailPass();
	virtual void BuildRuntimePieces() override;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> DetailLooks;
};

UCLASS(meta=(DisplayName="Chaos Impact Duel Stage: Court"))
class AChaosImpactDuelCourtStage : public AChaosImpactDuelStage
{
	GENERATED_BODY()

public:
	AChaosImpactDuelCourtStage();
	virtual int32 GetDuelStageIndex() const override { return 2; }
	/** The funbox in the middle: half its size across the line between the starts (X) and along the middle line (Y). */
	static constexpr float FunboxHalfX = 210.0f;
	static constexpr float FunboxHalfY = 430.0f;
	static constexpr float FunboxHeight = 70.0f;
	/** The north lane's graffiti walls (one each side of the middle line). */
	static constexpr float GraffitiX = 560.0f;
	static constexpr float GraffitiY = 1150.0f;
	static constexpr float GraffitiLength = 300.0f;
	static constexpr float GraffitiHeight = 230.0f;
	/** The south lane's bleachers: their front, each step's depth and rise (one stride), half their length. */
	static constexpr float BleacherFront = -1080.0f;
	static constexpr float BleacherDepth = 150.0f;
	static constexpr float BleacherRise = 44.0f;
	static constexpr float BleacherHalfX = 470.0f;
	/** Before each start: the ledge on the line to the middle and the dumpsters either side of the way out. */
	static constexpr float LedgeX = 720.0f;
	static constexpr float LedgeHeight = 55.0f;
	static constexpr float DumpsterX = 1150.0f;
	static constexpr float DumpsterY = 640.0f;

protected:
	virtual FDuelLook GetArenaLook() const override;
	virtual FDuelSky GetSky() const override;

public:
	virtual FStageGrade GetStageGrade() const override;

protected:
	/** (2026-12-02) The detail the stage gained when every older stage was raised to the new ones' level: looks only. */
	void BuildDetailPass();
	virtual void BuildRuntimePieces() override;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> DetailLooks;
};

UCLASS(meta=(DisplayName="Chaos Impact Duel Stage: Rooftop"))
class AChaosImpactDuelRooftopStage : public AChaosImpactDuelStage
{
	GENERATED_BODY()

public:
	AChaosImpactDuelRooftopStage();
	virtual int32 GetDuelStageIndex() const override { return 3; }

protected:
	virtual FDuelLook GetArenaLook() const override;
	virtual FDuelSky GetSky() const override;

public:
	virtual FStageGrade GetStageGrade() const override;

protected:
	/** (2026-12-02) The detail the stage gained when every older stage was raised to the new ones' level: looks only. */
	void BuildDetailPass();
	virtual void BuildRuntimePieces() override;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> DetailLooks;
};

UCLASS(meta=(DisplayName="Chaos Impact Duel Stage: Hot Spring"))
class AChaosImpactDuelOnsenStage : public AChaosImpactDuelStage
{
	GENERATED_BODY()

public:
	AChaosImpactDuelOnsenStage();
	virtual int32 GetDuelStageIndex() const override { return 4; }
	/** The spring's basin in the middle: half its size across the line between the starts (X) and along the middle line
	 *  (Y), and how far it is sunk (a step: walked in and out of). */
	static constexpr float PoolHalfX = 430.0f;
	static constexpr float PoolHalfY = 620.0f;
	static constexpr float PoolDepth = 40.0f;
	/** The stone lanterns at the basin's corners, and the low bamboo screen before each start. */
	static constexpr float ToroX = 640.0f;
	static constexpr float ToroY = 830.0f;
	static constexpr float ScreenX = 1020.0f;
	/** The decks down both long sides: their front, half their length, their height (one stride), their paper screens. */
	static constexpr float DeckFront = 1280.0f;
	static constexpr float DeckHalfX = 1000.0f;
	static constexpr float DeckHeight = 44.0f;
	static constexpr float ShojiX = 520.0f;
	/** Beyond the fence (clear of the camera behind a player at the edge): the inn's front, the gates. */
	static constexpr float InnFront = 2780.0f;
	static constexpr float GateX = 2820.0f;

protected:
	virtual FDuelLook GetArenaLook() const override;
	virtual FDuelSky GetSky() const override;

public:
	virtual FStageGrade GetStageGrade() const override;
};

UCLASS(meta=(DisplayName="Chaos Impact Duel Stage: Crystal Cave"))
class AChaosImpactDuelCrystalStage : public AChaosImpactDuelStage
{
	GENERATED_BODY()

public:
	AChaosImpactDuelCrystalStage();
	virtual int32 GetDuelStageIndex() const override { return 5; }
	/** The low ridge of ice before each start, and the stalagmites on the diagonals round the great crystal. */
	static constexpr float RidgeX = 1050.0f;
	static constexpr float SpireX = 640.0f;
	static constexpr float SpireY = 540.0f;
	/** The frozen terraces (round; one north-east, one south-west): the upper one's radius, its height (two strides). */
	static constexpr float TerraceX = 640.0f;
	static constexpr float TerraceY = 1540.0f;
	static constexpr float TerraceRadius = 500.0f;
	static constexpr float TerraceHeight = 88.0f;
	/** The stands of slim crystals (one north-west, one south-east): their middle. */
	static constexpr float ForestX = 720.0f;
	static constexpr float ForestY = 1260.0f;

protected:
	virtual FDuelLook GetArenaLook() const override;
	virtual FDuelSky GetSky() const override;
	/** The crystals themselves: six-sided, pointed, built by the mesh kit (one mesh for each colour). */
	virtual void BuildRuntimePieces() override;
	struct FShard
	{
		FVector Base;
		FVector Axis;
		float Radius;
		float Height;
		float Twist;
		/** 0 cyan crystal, 1 violet crystal, 2 blue ice, 3 pale ice. */
		uint8 Kind;
	};
	TArray<FShard> Shards;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> ShardLooks;

public:
	virtual FStageGrade GetStageGrade() const override;
};

UCLASS(meta=(DisplayName="Chaos Impact Duel Stage: Subway"))
class AChaosImpactDuelSubwayStage : public AChaosImpactDuelStage
{
	GENERATED_BODY()

public:
	AChaosImpactDuelSubwayStage();
	virtual int32 GetDuelStageIndex() const override { return 6; }
	/** The track bed between the platforms: half its width, how far down it is (a jump; the steps at StepY are walked). */
	static constexpr float TrackHalf = 260.0f;
	static constexpr float TrackDepth = 60.0f;
	static constexpr float StepY = 900.0f;
	/** The crossing in the middle: half its width along the track, how far each platform's ramp runs down to it, and how
	 *  far below the platforms its planks lie (the rails' own height). */
	static constexpr float CrossHalf = 220.0f;
	static constexpr float RampRun = 240.0f;
	static constexpr float CrossDrop = 48.0f;
	/** Where the track ends inside each tunnel (the train is seen between the two). */
	static constexpr float TrackEnd = 3240.0f;

	// ---- The train: when the first comes in a round, how long between them, the alarm before it, its run.
	static constexpr float TrainFirstAfter = 11.0f;
	static constexpr float TrainEveryMin = 15.0f;
	static constexpr float TrainEveryMax = 23.0f;
	static constexpr float TrainWarnSeconds = 3.0f;
	static constexpr float TrainRunSeconds = 2.4f;
	static constexpr float TrainDamage = 1.0f;
	/** Its cars, how long each is, the gap between; half the width it sweeps. */
	static constexpr int32 TrainCars = 3;
	static constexpr float CarLength = 1500.0f;
	static constexpr float CarGap = 60.0f;
	static constexpr float TrainLength = TrainCars * CarLength + (TrainCars - 1) * CarGap;
	static constexpr float TrainHalfWidth = 190.0f;

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual float GetGimmickDanger(const FVector& Point) const override;
	/** A train sent now (the server's; the tests'): Direction +1 northward, -1 southward. */
	void StartTrain(int32 Direction);
	/** 0: no train. Otherwise which way the one coming (or running) goes. */
	int32 GetTrainDirection() const { return TrainDirection; }
	/** Seconds since its alarm began (< 0: none). */
	float GetTrainAge() const;
	/** On each platform: the pillars, the kiosk (to the player's right) and the drink machines (to their left). */
	static constexpr float PillarX = 760.0f;
	static constexpr float PillarY = 640.0f;
	static constexpr float KioskX = 1180.0f;
	static constexpr float KioskY = 1250.0f;
	/** Behind each end: half the width of the stairs up to the ticket hall. */
	static constexpr float StairHalf = 700.0f;

protected:
	virtual FDuelLook GetArenaLook() const override;
	virtual FDuelSky GetSky() const override;

	/** When the train now coming began its alarm (the server's clock), and which way it goes (0: none). */
	UPROPERTY(Replicated)
	float TrainStartedAt = -1000.0f;
	UPROPERTY(Replicated)
	int8 TrainDirection = 0;
	UPROPERTY(VisibleAnywhere, Category="Chaos Impact|Duel Stage")
	TObjectPtr<USceneComponent> TrainRoot;
	UPROPERTY()
	TArray<TObjectPtr<USceneComponent>> CarRoots;
	/** Each car's own body: it stops players and balls while the car is out on the track (the user, 2026-12-01:
	 *  "来る電車ちゃんと当たり判定あるように"). */
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> CarBlocks;
	UPROPERTY()
	TObjectPtr<UPointLightComponent> TrainHeadLight;
	/** The alarm's lamps at the crossing (flashing by turns), the red strips along both platforms' lips, the tunnels'
	 *  signals (red and green by pairs). */
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> AlarmLamps;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> WarnStrips;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> SignalReds;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> SignalGreens;
	double GetServerNow() const;
	void TickTrainServer(double Now);
	void UpdateTrainLook(double Now);
	double NextTrainAt = -1.0;
	int32 LastTrainDirection = -1;
	TSet<TWeakObjectPtr<AActor>> TrainVictims;
	/** The sounds: which train's bell and pass this machine has played. */
	float BellFor = -2000.0f;
	float SecondBellFor = -2000.0f;
	float PassFor = -2000.0f;
	/** (Tests and pictures: -CISubwayTrain=<0-1> holds a train at that share of its run; -CISubwayTrainTest runs them
	 *  one after another without a match.) */
	float TrainHold = -1.0f;
	bool bTrainTest = false;

public:
	virtual FStageGrade GetStageGrade() const override;
};

/**
 * ホワイトボールハウス (7, 2026-12-01: the user asked for the solo mode's last stage arranged for 1v1 and for VS): the
 * President's audience hall. A round dais in the middle on the red runner, a low balustrade before each start, balls
 * on plinths on the diagonals; to each player's right a long table, to their left two more plinths. Round it the hall
 * itself: the throne under the rose window to the north, the colonnades, the great doors behind each end. Turned half
 * round for the other player, as the other stages of 2026-12-01.
 */
UCLASS(meta=(DisplayName="Chaos Impact Duel Stage: White Ball House"))
class AChaosImpactDuelHallStage : public AChaosImpactDuelStage
{
	GENERATED_BODY()

public:
	AChaosImpactDuelHallStage();
	virtual int32 GetDuelStageIndex() const override { return 7; }
	/** The hall's walls (from the middle), their height; the colonnades between the play square and the long walls. */
	static constexpr float HallReach = 2900.0f;
	static constexpr float WallHeight = 2000.0f;
	static constexpr float ColumnY = 2380.0f;
	static constexpr float ColumnHeight = 1100.0f;
	/** The dais in the middle: its top's radius, each of its two steps' height (one stride). */
	static constexpr float DaisRadius = 300.0f;
	static constexpr float DaisRise = 44.0f;
	/** The low balustrade before each start; the balls on plinths either side of the dais; the long table. */
	static constexpr float RailX = 1050.0f;
	static constexpr float OrbX = 560.0f;
	static constexpr float OrbY = 560.0f;
	static constexpr float TableX = 820.0f;
	static constexpr float TableY = 1250.0f;
	static constexpr float TableLength = 520.0f;

protected:
	virtual FDuelLook GetArenaLook() const override;
	virtual FDuelSky GetSky() const override;
	virtual void BuildRuntimePieces() override;

public:
	virtual FStageGrade GetStageGrade() const override;
};

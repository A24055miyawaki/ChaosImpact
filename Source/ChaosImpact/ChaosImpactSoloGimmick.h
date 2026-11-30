#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ChaosImpactSoloGimmick.generated.h"

class AChaosImpactCharacter;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class USceneComponent;
class UStaticMeshComponent;

/** What a solo stage's gimmick does (2026-11-22, the worlds' own stages). */
UENUM(BlueprintType)
enum class EChaosImpactSoloGimmickKind : uint8
{
	/** Deep snow over the area: everyone in it walks slower (雪原の駅). */
	DeepSnow UMETA(DisplayName="深雪（足が遅くなる）"),
	/** Ice over the area: everyone on it slides (氷晶の洞窟). */
	Ice UMETA(DisplayName="氷の床（滑る）"),
	/** A belt carrying whoever stands on it along the actor's forward (溶岩の鋳造所). */
	Conveyor UMETA(DisplayName="ベルトコンベア"),
	/** A round floor turning, carrying whoever stands on it round (星降る舞踏会). */
	Turntable UMETA(DisplayName="回る床"),
	/** Gusts now and then across the area (the actor's right, either way): balls curve, everyone is pushed (風の吊り橋). */
	CrossWind UMETA(DisplayName="横風"),
	/** Geysers at the points: now and then two of them warn, then erupt (湯けむり温泉街). */
	Geysers UMETA(DisplayName="間欠泉"),
	/** A lighthouse's lamp: now and then it turns to a line, warns, and flashes a beam along it (雲間の灯台). */
	Lighthouse UMETA(DisplayName="灯台の光線"),
	/** Tracks along the actor's forward at the points' Y: now and then a train races down one after its signal (地下鉄). */
	Trains UMETA(DisplayName="電車の線路")
};

/**
 * ソロ (2026-11-22): one gimmick of a solo stage, placed in its level by the stage's script (_editor/solo/make_stage*.py):
 * an area (Extent, in the actor's frame) or points, and the kind. The ones that move or warn build their own look when
 * play begins (the belt's slats, the turning floor, the geysers' pools and plumes, the lamp and its beams, the trains);
 * the stage's script builds what stands round them. Hazards warn as the VS stages' do (a pale red area filling to its
 * edge), hit for one and push, and a dash goes through them; CPUs keep off a warned area (GetDangerCircles).
 * The solo mode is played alone, so nothing here is replicated.
 */
UCLASS(meta=(DisplayName="Chaos Impact Solo Gimmick"))
class AChaosImpactSoloGimmick : public AActor
{
	GENERATED_BODY()

public:
	AChaosImpactSoloGimmick();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|Solo Gimmick")
	EChaosImpactSoloGimmickKind Kind = EChaosImpactSoloGimmickKind::DeepSnow;

	/** The area's half size, in the actor's frame (its middle on the floor at the actor). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|Solo Gimmick")
	FVector Extent = FVector(1000.0f, 1000.0f, 300.0f);

	/** Deep snow: how fast one walks in it, out of full speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|Solo Gimmick", meta=(ClampMin="0.1", ClampMax="1.0"))
	float SpeedScale = 0.55f;

	/** A belt (cm/s), a turning floor (degrees/s), the wind's push on characters (cm/s), a train (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|Solo Gimmick")
	float Speed = 260.0f;

	/** A turning floor's radius; a geyser's; a lighthouse beam's half width. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|Solo Gimmick")
	float Radius = 600.0f;

	/** Geysers: where they are; trains: each track's Y (X ignored); ice: firm ground in it (x, y, radius); in the actor's frame. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|Solo Gimmick")
	TArray<FVector> Points;

	/** Between one gust / eruption / beam / train and the next (seconds, at random between). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|Solo Gimmick")
	float IntervalMin = 7.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|Solo Gimmick")
	float IntervalMax = 10.0f;
	/** How long its warning shows before it comes, and how long it lasts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|Solo Gimmick")
	float WarnSeconds = 2.4f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|Solo Gimmick")
	float ActiveSeconds = 3.5f;
	/** The first one comes this long after play begins. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|Solo Gimmick")
	float FirstAfter = 5.0f;
	/** The lighthouse lamp's height over the floor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|Solo Gimmick")
	float LampHeight = 1100.0f;
	/** A look's main colour (a belt's frame, a train's livery, the beam's light). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Chaos Impact|Solo Gimmick")
	FLinearColor Color = FLinearColor(1.0f, 0.8f, 0.4f);

	// ---- Asked by the characters as they move (each frame), and by the CPUs.

	/** Out of full speed, how fast this character walks where it stands (1 almost everywhere). */
	static float GetSpeedScale(const AChaosImpactCharacter* Character);
	static bool IsSlipperyAt(const UWorld* World, const FVector& Feet);
	/** How far the floor under it (a belt, a turning floor) and the wind carry this character this frame. */
	static FVector GetPushOffset(const UWorld* World, const AChaosImpactCharacter* Character, float DeltaSeconds);
	/** Where it is dangerous to stand now (warned, or striking): x, y and a radius each. */
	static void GetDangerCircles(const UWorld* World, TArray<FVector>& Out);

	bool IsInArea(const FVector& Point, float Margin = 0.0f) const;
	/** 0 none; coming 0..1 (warned); 1..2 active. Tests and the HUD-free look go by this. */
	float GetCycle() const;
	/** Tests: the next one now (its warning begins). */
	void TriggerNow();
	/** Tests: none from now on. */
	void SetQuiet(const bool bNewQuiet) { bQuiet = bNewQuiet; }
	/** The chosen geysers / track / beam angle of the one coming or active (INDEX_NONE none). */
	int32 GetChosen() const { return Chosen; }
	float GetBeamYaw() const { return BeamYaw; }
	int32 GetHits() const { return Hits; }

private:
	void BuildConveyor();
	void BuildTurntable();
	void BuildWind();
	void BuildGeysers();
	void BuildLighthouse();
	void BuildTrains();
	void TickCycle(float DeltaSeconds);
	void Begin();
	void Strike(float DeltaSeconds, float Age);
	void UpdateLook(float DeltaSeconds);
	FVector WindDirection() const;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Moving;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Areas;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> AreaLooks;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Plumes;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> PlumeLooks;
	UPROPERTY(Transient) TArray<TObjectPtr<USceneComponent>> Carriers;
	UPROPERTY(Transient) TArray<TObjectPtr<UPointLightComponent>> Lights;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Signals;
	UPROPERTY(Transient) TArray<TObjectPtr<USceneComponent>> CarRoots;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> SignalRed;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> SignalGreen;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> LampHead;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> BeamLook;

	double Clock = 0.0;
	double NextAt = -1.0;
	double StartedAt = -1.0;
	int32 Chosen = INDEX_NONE;
	int32 SecondChosen = INDEX_NONE;
	int32 LastChosen = INDEX_NONE;
	float BeamYaw = 0.0f;
	float LampYaw = 0.0f;
	float WindSign = 1.0f;
	bool bStruck = false;
	bool bQuiet = false;
	int32 Hits = 0;
	TSet<TWeakObjectPtr<AChaosImpactCharacter>> Victims;
	TSet<TWeakObjectPtr<AActor>> Thrown;
	float SlatPitch = 120.0f;
	float WindEnvelope = 0.0f;
	float TurnAngle = 0.0f;
	float SlatSlide = 0.0f;
};

#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactSoloMinigame.h"
#include "ChaosImpactSoloRings.generated.h"

class AChaosImpactBall;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UStaticMeshComponent;

/**
 * ソロ 3-4 雲のリングくぐり (2026-11-22): the drive ball's minigame. The player stands on a little sky shrine with a drive
 * ball always in hand; thrown, it is steered (the camera rides with it) through the rings of light hanging round the
 * shrine in the clouds, in their order (the next one gold, a marker over it), and last at the great bell on its own
 * island: ringing it wins. Rings passed stay passed from throw to throw; stone pillars and clouds stand in the way (a
 * drive ball that meets one is spent). All within the clock, or the rings start over.
 * Stage frame: the shrine at the middle, the rings round it at the height a drive ball flies.
 */
UCLASS(meta=(DisplayName="Chaos Impact Solo Rings"))
class AChaosImpactSoloRings : public AChaosImpactSoloMinigame
{
	GENERATED_BODY()

public:
	AChaosImpactSoloRings();
	virtual void Tick(float DeltaSeconds) override;

	virtual FString GetGoalLine() const override;
	virtual FString GetCountWord() const override { return TEXT("リング"); }
	virtual FString GetSubLine() const override;
	virtual bool GetNextMarker(FVector& Out) const override;

	struct FRing
	{
		FVector Centre;
		float Yaw;
	};
	static const TArray<FRing>& GetRings();
	static FVector GetBellCentre();
	static constexpr float RingRadius = 200.0f;
	/** The height a drive ball flies at over the shrine's floor (its centre). */
	static constexpr float FlyHeight = 135.0f;

	/** Tests: a drive ball's flight from A to B (as if it had flown that line this frame). */
	void FlyForTests(const FVector& From, const FVector& To);
	int32 GetNextRing() const { return Done; }
	/** (2026-11-22) Drive balls left this try (the user: a count of balls rather than a clock). */
	int32 GetBallsLeft() const { return BallsLeft; }

protected:
	virtual void Build() override;
	virtual void ResetTry() override;
	virtual void TickGame(float DeltaSeconds) override;

private:
	void BuildShrine();
	void BuildRings();
	void BuildBell();
	void BuildObstacles();
	void Passed(const FVector& From, const FVector& To);
	void UpdateLook(float DeltaSeconds);

	struct FRingLook
	{
		TObjectPtr<USceneComponent> Hoop;
		TObjectPtr<UMaterialInstanceDynamic> Look;
		TObjectPtr<UPointLightComponent> Light;
		float PassedAt = -1.0f;
	};
	TArray<FRingLook> RingLooks;
	UPROPERTY(Transient) TArray<TObjectPtr<UObject>> Keep;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> Bell;
	TMap<TWeakObjectPtr<AChaosImpactBall>, FVector> LastAt;
	float Clock = 0.0f;
	double RungAt = -1.0;
	int32 BallsLeft = 6;
	int32 BallsPerTry = 6;
	/** A ball of this try still flying (no new one until it is spent). */
	bool bBallOut = false;
	double OutOfBallsAt = -1.0;
	virtual bool MayHoldGameBall() const override { return BallsLeft > 0 && !bBallOut; }
};

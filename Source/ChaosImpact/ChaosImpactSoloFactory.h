#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactSoloMinigame.h"
#include "ChaosImpactSoloFactory.generated.h"

class AChaosImpactBall;
class UStaticMeshComponent;

/**
 * ソロ 6-4 ボール没収工場 (2026-11-22): the hook's minigame. In the United States' factory the confiscated balls ride three
 * conveyor belts (opposite ways) past the catwalk to the furnace at their ends. The player stands on the catwalk behind its
 * rail (no stepping down onto the belts) with a hook always in hand: thrown at a ball lying on a belt, it reels the ball in,
 * and every ball taken back counts. Enough of them before the clock runs out wins; a ball that reaches a furnace is gone.
 * Stage frame: the catwalk along Y at X 0, the belts beyond it at +X.
 */
UCLASS(meta=(DisplayName="Chaos Impact Solo Factory"))
class AChaosImpactSoloFactory : public AChaosImpactSoloMinigame
{
	GENERATED_BODY()

public:
	AChaosImpactSoloFactory();

	virtual FString GetGoalLine() const override { return TEXT("フックで 没収されたボールを取り返せ"); }
	virtual FString GetCountWord() const override { return TEXT("ボール"); }
	virtual FString GetSubLine() const override;

	static constexpr int32 Goal = 15;
	static constexpr float BeltHalfLength = 1750.0f;
	static constexpr float BeltSpeed = 240.0f;
	/** Each belt's X (stage frame) and which way it runs along Y. */
	static const TArray<FVector2D>& GetBelts();

	/** Tests: a ball on a belt now, and a ball taken back as the hook would. */
	int32 GetBallsOnBelts() const { return Riding.Num(); }
	int32 GetLost() const { return Lost; }
	void ReclaimForTests();

protected:
	virtual void Build() override;
	virtual void ResetTry() override;
	virtual void TickGame(float DeltaSeconds) override;

private:
	struct FRider
	{
		TWeakObjectPtr<AChaosImpactBall> Ball;
		int32 Belt = 0;
		float Along = 0.0f;
		FVector LastSet = FVector::ZeroVector;
	};
	void BuildFloor();
	void SpawnBall();
	void Reclaimed();

	TArray<FRider> Riding;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Furnaces;
	double NextSpawnAt = 0.0;
	int32 Lost = 0;
	int32 SpawnCount = 0;
};

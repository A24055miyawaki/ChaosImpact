#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactSoloMinigame.h"
#include "ChaosImpactSoloBilliards.generated.h"

class AChaosImpactBall;
class UStaticMeshComponent;

/**
 * ソロ 4-4 氷像ビリヤード (2026-11-22): the thunder ball's minigame. From a dais at the end of an ice rink the player
 * throws thunder balls (only so many) across it: a thunder ball flies dead straight and rebounds off every wall faster each
 * time, and it goes straight through the ice statues standing about the rink, shattering every one it passes (its
 * lightning at the end shatters those round it too). Bumpers of ice turned this way and that hide some statues: bank the
 * ball off the walls to reach them. Every statue shattered wins; out of balls with statues left, the rink is set again.
 * Stage frame: the rink's middle at the origin, the dais at -X, the rink along X.
 */
UCLASS(meta=(DisplayName="Chaos Impact Solo Billiards"))
class AChaosImpactSoloBilliards : public AChaosImpactSoloMinigame
{
	GENERATED_BODY()

public:
	AChaosImpactSoloBilliards();

	virtual FString GetGoalLine() const override { return TEXT("跳ね返して 氷像を全部割れ"); }
	virtual FString GetCountWord() const override { return TEXT("氷像"); }
	virtual FString GetSubLine() const override;

	static constexpr int32 BallsPerTry = 6;
	static constexpr float RinkHalfX = 1500.0f;
	static constexpr float RinkHalfY = 1050.0f;
	static const TArray<FVector2D>& GetStatues();
	struct FBumper
	{
		FVector2D Centre;
		float Length;
		float Yaw;
	};
	static const TArray<FBumper>& GetBumpers();

	int32 GetBallsLeft() const { return BallsLeft; }
	bool IsStatueStanding(int32 Index) const { return Standing.IsValidIndex(Index) && Standing[Index]; }
	/** Tests: a thunder ball's flight along these points (world), as if flown. */
	void FlyForTests(const TArray<FVector>& Path);

protected:
	virtual void Build() override;
	virtual void ResetTry() override;
	virtual void TickGame(float DeltaSeconds) override;
	virtual bool MayHoldGameBall() const override;
	virtual bool GetView(FVector& OutEye, FVector& OutLook, float& OutFov) const override;

private:
	void BuildRink();
	void BuildStatues();
	void Sweep(const FVector& From, const FVector& To, float Reach);
	void Shatter(int32 Index);

	UPROPERTY(Transient) TArray<TObjectPtr<USceneComponent>> StatueBodies;
	TArray<bool> Standing;
	TMap<TWeakObjectPtr<AChaosImpactBall>, FVector> LastAt;
	int32 BallsLeft = BallsPerTry;
	int32 BallsThisTry = BallsPerTry;
	int32 ShatteredThisThrow = 0;
	double OutOfBallsAt = -1.0;
};

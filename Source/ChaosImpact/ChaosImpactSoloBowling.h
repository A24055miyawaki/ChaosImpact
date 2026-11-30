#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactSoloMinigame.h"
#include "ChaosImpactSoloBowling.generated.h"

class UMaterialInstanceDynamic;
class UStaticMeshComponent;

/**
 * ソロ 2-4 雪だるまボウリング (2026-11-22): the snowball's minigame. A snowball is always in hand; walking it round the
 * snowy plaza rolls it bigger. Thrown, it rolls off down the ice lane (it does not fly: the game takes it over as it
 * leaves the hand) at the ten snowman pins at the end: the bigger it is, the wider it sweeps; a pin it hits flies off and
 * knocks the ones it meets. Three frames of two throws (a strike: the next frame at once); the goal is enough pins in all
 * (Total). Short of it after the three frames: again from the first. The lane's foul line stops the player, not the ball;
 * a ball off the lane's edge drops into the gutter and goes by the pins.
 * Stage frame: X down the lane (the foul line at 0, the pins about 2800 on), Y across; the plaza behind the line.
 */
UCLASS(meta=(DisplayName="Chaos Impact Solo Bowling"))
class AChaosImpactSoloBowling : public AChaosImpactSoloMinigame
{
	GENERATED_BODY()

public:
	AChaosImpactSoloBowling();

	virtual FString GetGoalLine() const override;
	virtual FString GetCountWord() const override { return TEXT("ピン"); }
	virtual FString GetSubLine() const override;
	virtual bool GetNextMarker(FVector& Out) const override;

	static constexpr float LaneHalf = 460.0f;
	static constexpr float LaneLength = 3300.0f;
	static constexpr float PinRadius = 34.0f;
	static constexpr int32 Frames = 3;
	static constexpr int32 PinGoal = 24;

	/** Tests: the pins standing now, and a throw made from From along Direction with a ball of Radius. */
	int32 GetPinsStanding() const;
	int32 GetFrame() const { return Frame; }
	int32 GetThrowInFrame() const { return ThrowInFrame; }
	bool IsRolling() const { return bRolling; }
	bool MayRollForTests() const { return !bRolling && SettleAt < 0.0; }
	void RollForTests(const FVector& From, const FVector& Direction, float Radius, float Speed = 1300.0f);
	FVector GetPinLocation(int32 Index) const;

protected:
	virtual void Build() override;
	virtual void ResetTry() override;
	virtual void TickGame(float DeltaSeconds) override;
	virtual bool MayHoldGameBall() const override { return !bRolling && SettleAt < 0.0; }
	virtual bool GetView(FVector& OutEye, FVector& OutLook, float& OutFov) const override;

private:
	struct FPin
	{
		TObjectPtr<USceneComponent> Body;
		FVector Home = FVector::ZeroVector;
		bool bDown = false;
		bool bFlying = false;
		FVector Velocity = FVector::ZeroVector;
		FVector Spin = FVector::ZeroVector;
		float Age = 0.0f;
	};
	void BuildLane();
	void BuildPins();
	void RackPins();
	void StartRoll(const FVector& From, const FVector& Direction, float Radius, float Speed);
	void TickRoll(float DeltaSeconds);
	void TickPins(float DeltaSeconds);
	void KnockPin(int32 Index, const FVector& From, const FVector& Push);
	void EndThrow();

	TArray<FPin> Pins;
	UPROPERTY(Transient) TArray<TObjectPtr<USceneComponent>> PinBodies;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> Ball;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> SnowLook;
	bool bRolling = false;
	bool bGutter = false;
	FVector RollAt = FVector::ZeroVector;
	FVector RollDir = FVector::ForwardVector;
	float RollRadius = 30.0f;
	float RollSpeed = 1200.0f;
	float RollAge = 0.0f;
	FQuat RollTurn = FQuat::Identity;
	int32 Frame = 0;
	int32 ThrowInFrame = 0;
	int32 DownBeforeThrow = 0;
	double SettleAt = -1.0;
	double LastFallSound = 0.0;
};

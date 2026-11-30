#pragma once

#include "CoreMinimal.h"
#include "ChaosImpactSoloMinigame.h"
#include "ChaosImpactSoloLavaCrossing.generated.h"

class AChaosImpactHazardZone;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UStaticMeshComponent;

/**
 * ソロ 5-4 溶岩わたり (2026-11-22): the ice ball's minigame. Islands of rock in a lake of lava, far too far apart to walk;
 * an ice ball is always in hand, and where one lands on the lava it freezes a disc of crust over it that can be walked on
 * (slippery: it is ice) for a few seconds; then it cracks (its edge glows and blinks) and melts. Into the lava: one health
 * less and back on the last island reached (none left: from the start). Reach the far island with the flag.
 * Stage frame: X across the lake, the start island at the origin.
 */
UCLASS(meta=(DisplayName="Chaos Impact Solo Lava Crossing"))
class AChaosImpactSoloLavaCrossing : public AChaosImpactSoloMinigame
{
	GENERATED_BODY()

public:
	AChaosImpactSoloLavaCrossing();
	virtual void Tick(float DeltaSeconds) override;

	virtual FString GetGoalLine() const override;
	virtual FString GetCountWord() const override { return TEXT("島"); }
	virtual FString GetSubLine() const override;
	virtual bool GetNextMarker(FVector& Out) const override;

	/** An island: its middle (stage frame, its top at 0) and radius. */
	static const TArray<FVector>& GetIslands();
	/** (2026-11-22: harder, the user found it too easy) A crust's size and how long it holds (at 普通; the difficulty
	 *  sets them as play begins: CrustSize, CrustLife), its cracking at the end, and how many can stand at once. */
	static constexpr float CrustRadius = 290.0f;
	static constexpr float CrustSeconds = 5.0f;
	static constexpr float CrackSeconds = 1.5f;
	static constexpr int32 CrustPool = 4;

	/** Tests: a crust frozen at this point (world), as an ice ball landing there would. */
	void FreezeForTests(const FVector& At);
	int32 GetCrustCount() const;
	int32 GetReached() const { return Reached; }

protected:
	virtual void Build() override;
	virtual void ResetTry() override;
	virtual void TickGame(float DeltaSeconds) override;

private:
	struct FCrust
	{
		TObjectPtr<UStaticMeshComponent> Floor;
		TObjectPtr<UStaticMeshComponent> Rim;
		TObjectPtr<UMaterialInstanceDynamic> RimLook;
		double FrozenAt = -1.0;
		bool bCrackSounded = false;
	};
	void BuildLake();
	void BuildIslands();
	void Freeze(const FVector2D& At);
	int32 IslandUnder(const FVector& LocalFeet, float Margin = 0.0f) const;
	void UpdateCrusts();

	TArray<FCrust> Crusts;
	UPROPERTY(Transient) TArray<TObjectPtr<UObject>> Keep;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Flag;
	TSet<TWeakObjectPtr<AChaosImpactHazardZone>> SeenZones;
	/** The furthest island stood on (0: the start). */
	int32 Reached = 0;
	float Clock = 0.0f;
	float CrustLife = CrustSeconds;
	float CrustSize = CrustRadius;
};

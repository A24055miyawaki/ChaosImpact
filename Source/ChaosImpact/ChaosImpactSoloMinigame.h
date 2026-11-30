#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactSoloMinigame.generated.h"

class AChaosImpactCharacter;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USceneComponent;
class UStaticMeshComponent;

/**
 * ソロ (2026-11-22): every world's fourth stage is a minigame built round one special ball (the user's rule, after the
 * crane yard's anchor). This is what they share: the course built when play begins (the level holds this actor, its
 * lighting and the player start), the player put at its start with the ball of the game always in hand, the goal and its
 * count for the HUD (目標 across the top, as in the rooms: ChaosImpactSoloHud.cpp), a clock when there is one, a word in
 * gold for a moment (STRIKE!, TIME UP...), a marker over where to go next, and a try that fails put back to the start
 * (health full) to go again. Winning clears the stage.
 */
UCLASS(Abstract, NotBlueprintable)
class AChaosImpactSoloMinigame : public AActor
{
	GENERATED_BODY()

public:
	AChaosImpactSoloMinigame();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// ---- What the HUD shows.
	/** What to do (one short line). */
	virtual FString GetGoalLine() const { return FString(); }
	/** The counted thing (ピン, リング...): the HUD writes it with Done / Total. */
	virtual FString GetCountWord() const { return FString(); }
	/** A line under the count (残り2投...), or empty. */
	virtual FString GetSubLine() const { return FString(); }
	int32 GetDone() const { return Done; }
	int32 GetTotal() const { return FMath::Max(Total, 1); }
	/** The try's seconds left (< 0: no clock). */
	float GetTimeLeft() const;
	/** Where to go / aim next (world), false for none. */
	virtual bool GetNextMarker(FVector& Out) const { return false; }
	/** A word shown large for a moment, a line under it, and when (FPlatformTime; < 0 never). */
	const FString& GetToast() const { return Toast; }
	const FString& GetToastLine() const { return ToastLine; }
	double GetToastAt() const { return ToastAt; }
	bool IsToastGood() const { return bToastGood; }
	bool IsFinished() const { return bFinished; }
	int32 GetTries() const { return Tries; }

	// ---- Tests
	AChaosImpactCharacter* GetPlayer() const;
	FVector GetStartPoint() const;
	/** The try lost now (its toast, back to the start). */
	void LoseForTests() { Lose(TEXT("TEST"), TEXT("")); }
	void ForceWinForTests() { Win(); }

protected:
	/** Builds the course (once). */
	virtual void Build() {}
	/** Everything as at the start of a try. */
	virtual void ResetTry() {}
	/** Each frame while a try is on (not while it is lost and being put back, nor once won). */
	virtual void TickGame(float DeltaSeconds) {}
	/** The player has lost health to a fall (Lose takes it on from here when none is left). */
	virtual void OnPlayerPutBack() {}
	/**
	 * (2026-11-22) A view of the game's own (where the usual camera over the player cannot see the targets): where the
	 * camera is and what it looks at (world). False: the usual camera. It glides from one to the next.
	 */
	virtual bool GetView(FVector& OutEye, FVector& OutLook, float& OutFov) const { return false; }

	/** The try is won: the stage is cleared. */
	void Win();
	/** The try is lost: a word for a moment, then back to the start for another. */
	void Lose(const FString& Word, const FString& Line);
	void ShowToast(const FString& Word, const FString& Line, bool bGood = true);
	/** The player (feet on the floor) to Where, facing Yaw, at rest. */
	void PutPlayer(const FVector& Where, float Yaw);
	/** A fall off the course: one health less and back to Where (no health left: the try is lost). */
	void Fall(const FVector& Where, float Yaw);
	double GetNow() const;
	/** The player's feet (world). */
	FVector GetFeet() const;
	/** Its course frame: positions given in the actor's frame to the world. */
	FVector World(const FVector& Local) const { return GetActorTransform().TransformPosition(Local); }
	FVector Local(const FVector& WorldPoint) const { return GetActorTransform().InverseTransformPosition(WorldPoint); }

	/** A material kept by name (made once with Keep). */
	UMaterialInterface* M(const TCHAR* Name) const { return Materials.FindRef(Name); }
	void Keep(const TCHAR* Name, UMaterialInterface* Material) { Materials.Add(Name, Material); }

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UMaterialInterface>> Materials;

	/** The ball of this game, always in hand while it is played (Normal: none given). */
	EChaosImpactBallType GameBall = EChaosImpactBallType::Normal;
	/** Only give a new one while this is true (e.g. balls left to throw). */
	virtual bool MayHoldGameBall() const { return true; }
	/** The start (actor frame, on the floor) and the way the player faces there. */
	FVector Start = FVector::ZeroVector;
	float StartYaw = 0.0f;
	/** A clock for each try (<= 0: none). */
	float TrySeconds = 0.0f;
	/** The camera's distance, out of the usual (a wide course wants a wider view). */
	float CameraScale = 1.3f;
	int32 Done = 0;
	int32 Total = 1;

private:
	void BeginTry();
	void UpdateView(float DeltaSeconds);
	UPROPERTY(Transient)
	TObjectPtr<class ACameraActor> ViewCamera;
	bool bViewOn = false;
	FVector ViewEye = FVector::ZeroVector;
	FVector ViewLook = FVector::ZeroVector;
	bool bBuilt = false;
	bool bFinished = false;
	bool bPlaced = false;
	double TryStartedAt = 0.0;
	double LostAt = -1.0;
	int32 Tries = 0;
	FString Toast;
	FString ToastLine;
	double ToastAt = -1.0;
	bool bToastGood = true;
};

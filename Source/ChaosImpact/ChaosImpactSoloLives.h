#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ChaosImpactSoloLives.generated.h"

class AChaosImpactBallSpawner;
class UPointLightComponent;
class USphereComponent;
class UStaticMeshComponent;
class UTextRenderComponent;

/**
 * ソロの残機 (2026-11-24): the 1UPボール. A green and gold ball floating over a ball pad in a solo stage (rarely, in a
 * ball's place: at most one a visit), "1UP" over it; touched, it is gone and the file has a life more (at most 99).
 * The lives themselves are kept by AChaosImpactPlayerController (ChaosImpactSoloLives.cpp).
 */
UCLASS(NotPlaceable)
class CHAOSIMPACT_API AChaosImpactSoloOneUp : public AActor
{
	GENERATED_BODY()

public:
	AChaosImpactSoloOneUp();
	virtual void Tick(float DeltaSeconds) override;

	/** A pad about to put out a ball: now and then (solo stages only, once a visit) a 1UP instead. Null: a ball as usual. */
	static AChaosImpactSoloOneUp* TryPlaceAt(AChaosImpactBallSpawner* Pad);
	/** The chance a pad's next ball is a 1UP (the first one of the visit; -CIOneUpChance= for tests). */
	static float GetChance();
	static constexpr float DefaultChance = 0.02f;

protected:
	virtual void BeginPlay() override;

private:
	UFUNCTION()
	void HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);
	void Collect(class AChaosImpactCharacter* By);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USphereComponent> Trigger;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Float;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Ball;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Band;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Halo;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UTextRenderComponent> Label;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> Lamp;

	float Age = 0.0f;
	bool bTaken = false;
};

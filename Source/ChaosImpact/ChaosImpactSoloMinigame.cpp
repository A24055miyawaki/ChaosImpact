#include "ChaosImpactSoloMinigame.h"

#include "ChaosImpact.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSfx.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"

AChaosImpactSoloMinigame::AChaosImpactSoloMinigame()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AChaosImpactSoloMinigame::BeginPlay()
{
	Super::BeginPlay();
	Build();
	bBuilt = true;
}

double AChaosImpactSoloMinigame::GetNow() const
{
	return GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
}

AChaosImpactCharacter* AChaosImpactSoloMinigame::GetPlayer() const
{
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	return PC ? Cast<AChaosImpactCharacter>(PC->GetPawn()) : nullptr;
}

FVector AChaosImpactSoloMinigame::GetStartPoint() const
{
	return GetActorTransform().TransformPosition(Start);
}

FVector AChaosImpactSoloMinigame::GetFeet() const
{
	const AChaosImpactCharacter* Player = GetPlayer();
	return Player ? Player->GetActorLocation() - FVector(0.0f, 0.0f, Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight())
		: FVector::ZeroVector;
}

float AChaosImpactSoloMinigame::GetTimeLeft() const
{
	if (TrySeconds <= 0.0f)
	{
		return -1.0f;
	}
	if (bFinished || LostAt >= 0.0)
	{
		return FMath::Max(TrySeconds - static_cast<float>((LostAt >= 0.0 ? LostAt : GetNow()) - TryStartedAt), 0.0f);
	}
	return FMath::Max(TrySeconds - static_cast<float>(GetNow() - TryStartedAt), 0.0f);
}

void AChaosImpactSoloMinigame::PutPlayer(const FVector& Where, const float Yaw)
{
	AChaosImpactCharacter* Player = GetPlayer();
	if (!Player)
	{
		return;
	}
	const float Half = Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	Player->SetActorLocation(Where + FVector(0.0f, 0.0f, Half + 4.0f), false, nullptr, ETeleportType::TeleportPhysics);
	if (AController* Controller = Player->GetController())
	{
		Controller->SetControlRotation(FRotator(0.0f, Yaw, 0.0f));
	}
	Player->SetActorRotation(FRotator(0.0f, Yaw, 0.0f));
	if (UCharacterMovementComponent* Movement = Player->GetCharacterMovement())
	{
		Movement->StopMovementImmediately();
	}
	Player->SetRespawnPoint(Where + FVector(0.0f, 0.0f, Half + 4.0f), FRotator(0.0f, Yaw, 0.0f));
}

void AChaosImpactSoloMinigame::BeginTry()
{
	++Tries;
	Done = 0;
	LostAt = -1.0;
	TryStartedAt = GetNow();
	ResetTry();
	if (AChaosImpactCharacter* Player = GetPlayer())
	{
		Player->RefillHealth();
		Player->ClearHeldBallsForStage();
	}
	PutPlayer(GetStartPoint(), GetActorRotation().Yaw + StartYaw);
	UE_LOG(LogChaosImpact, Log, TEXT("Solo minigame %s: try %d"), *GetClass()->GetName(), Tries);
}

void AChaosImpactSoloMinigame::Win()
{
	if (bFinished)
	{
		return;
	}
	bFinished = true;
	UE_LOG(LogChaosImpact, Log, TEXT("Solo minigame %s: won on try %d"), *GetClass()->GetName(), Tries);
	if (AChaosImpactCharacter* Player = GetPlayer())
	{
		if (AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(Player->GetController()))
		{
			PC->NotifySoloStageCleared();
		}
	}
}

void AChaosImpactSoloMinigame::Lose(const FString& Word, const FString& Line)
{
	if (bFinished || LostAt >= 0.0)
	{
		return;
	}
	LostAt = GetNow();
	ShowToast(Word, Line, false);
	// 残機: a miss costs a life (2026-11-24, the user: a minigame's too); the last one: GAME OVER, no next try.
	if (AChaosImpactCharacter* Player = GetPlayer())
	{
		if (AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(Player->GetController());
			PC && PC->NotifySoloLifeLost(TEXT("minigame miss")))
		{
			bFinished = true;
		}
	}
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchFinish, 0.8f);
	UE_LOG(LogChaosImpact, Log, TEXT("Solo minigame %s: try %d lost (%s)"), *GetClass()->GetName(), Tries, *Word);
}

void AChaosImpactSoloMinigame::ShowToast(const FString& Word, const FString& Line, const bool bGood)
{
	Toast = Word;
	ToastLine = Line;
	ToastAt = FPlatformTime::Seconds();
	bToastGood = bGood;
}

void AChaosImpactSoloMinigame::Fall(const FVector& Where, const float Yaw)
{
	AChaosImpactCharacter* Player = GetPlayer();
	if (!Player || bFinished || LostAt >= 0.0)
	{
		return;
	}
	if (Player->GetHealth() <= 1.0f)
	{
		Lose(TEXT("MISS"), TEXT("体力がなくなった　最初から"));
		return;
	}
	Player->LoseHealthToStage(1.0f);
	PutPlayer(Where, Yaw);
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::CharHit, 0.9f);
	OnPlayerPutBack();
}

void AChaosImpactSoloMinigame::UpdateView(const float DeltaSeconds)
{
	AChaosImpactCharacter* Player = GetPlayer();
	APlayerController* PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
	if (!PC)
	{
		return;
	}
	FVector Eye, Look;
	float Fov = 60.0f;
	const bool bWant = !bFinished && GetView(Eye, Look, Fov);
	if (bWant)
	{
		if (!ViewCamera)
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags |= RF_Transient;
			ViewCamera = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), Eye, (Look - Eye).Rotation(), Params);
			if (ViewCamera)
			{
				ViewCamera->GetCameraComponent()->bConstrainAspectRatio = false;
			}
			ViewEye = Eye;
			ViewLook = Look;
		}
		if (!ViewCamera)
		{
			return;
		}
		// (Glides after where it should be: a follow is smooth, a change of view a short sweep.)
		ViewEye = FMath::VInterpTo(ViewEye, Eye, DeltaSeconds, 5.0f);
		ViewLook = FMath::VInterpTo(ViewLook, Look, DeltaSeconds, 6.0f);
		ViewCamera->SetActorLocationAndRotation(ViewEye, (ViewLook - ViewEye).Rotation());
		ViewCamera->GetCameraComponent()->SetFieldOfView(FMath::FInterpTo(ViewCamera->GetCameraComponent()->FieldOfView, Fov, DeltaSeconds, 4.0f));
		if (PC->GetViewTarget() != ViewCamera)
		{
			PC->SetViewTargetWithBlend(ViewCamera, bViewOn ? 0.0f : 0.6f, VTBlend_EaseInOut, 2.0f);
		}
		bViewOn = true;
	}
	else if (bViewOn)
	{
		bViewOn = false;
		PC->SetViewTargetWithBlend(Player, 0.6f, VTBlend_EaseInOut, 2.0f);
	}
}

void AChaosImpactSoloMinigame::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AChaosImpactCharacter* Player = GetPlayer();
	if (!bBuilt || !Player || !HasAuthority())
	{
		return;
	}
	if (!bPlaced)
	{
		// The first try begins as the level does (the player starts at the course's start).
		bPlaced = true;
		BeginTry();
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchGo, 0.8f);
	}
	Player->SetStageCameraScale(CameraScale);
	if (USpringArmComponent* Boom = Player->GetCameraBoom())
	{
		Boom->bDoCollisionTest = false;
	}
	UpdateView(DeltaSeconds);
	if (bFinished)
	{
		return;
	}
	if (LostAt >= 0.0)
	{
		// A moment to read the word, then the next try.
		if (GetNow() - LostAt > 1.9)
		{
			BeginTry();
		}
		return;
	}
	// The game's ball, always in hand (a new one the moment one is thrown).
	if (GameBall != EChaosImpactBallType::Normal && !Player->IsEliminated() && Player->GetCarriedBallCount() == 0 && MayHoldGameBall())
	{
		Player->GiveContestedPickup(GameBall);
	}
	if (TrySeconds > 0.0f && GetTimeLeft() <= 0.0f)
	{
		Lose(TEXT("TIME UP"), TEXT("時間切れ　もう一度"));
		return;
	}
	TickGame(DeltaSeconds);
}

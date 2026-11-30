// ソロの残機 (2026-11-24, the user's spec): ×5 to begin a file, at most 99. A knockout, a minigame's miss (out of balls, out
// of time, a fall with no health left) or the crane yard's last health costs one; with none left, GAME OVER comes up and the
// player is put off the stage onto the world map, the file back at ×5. Lives come from the 1UPボール (a rare ball pad's
// prize), a clear without losing one (ノーミスクリア) and every eighth kill in a row without being hit (the count shown).
#include "ChaosImpactSoloLives.h"
#include "ChaosImpactRecords.h"
#include "ChaosImpact.h"
#include "ChaosImpactBallSpawner.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactFxKit.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSfx.h"
#include "ChaosImpactSoloStages.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PointLightComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "TimerManager.h"

namespace
{
	const FLinearColor OneUpGreen(0.18f, 1.0f, 0.32f);
	const FLinearColor OneUpGold(1.0f, 0.78f, 0.2f);
	const TCHAR* const OneUpNeon = TEXT("/Game/ChaosImpact/solo/Stage1/Materials/M_CI_Neon.M_CI_Neon");

	/** The world a 1UP has already come out in (one a visit). */
	TWeakObjectPtr<UWorld> GOneUpWorld;

	UMaterialInterface* OneUpGlow(UObject* Outer, const FLinearColor& Color, const float Intensity)
	{
		UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, OneUpNeon);
		UMaterialInstanceDynamic* Made = Parent ? UMaterialInstanceDynamic::Create(Parent, Outer) : nullptr;
		if (Made)
		{
			Made->SetVectorParameterValue(TEXT("Color"), Color);
			Made->SetScalarParameterValue(TEXT("Intensity"), Intensity);
		}
		return Made;
	}
}

// ---------------------------------------------------------------------------------------------------- The 1UPボール

AChaosImpactSoloOneUp::AChaosImpactSoloOneUp()
{
	PrimaryActorTick.bCanEverTick = true;
	Trigger = CreateDefaultSubobject<USphereComponent>(TEXT("Trigger"));
	Trigger->InitSphereRadius(115.0f);
	Trigger->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	Trigger->SetGenerateOverlapEvents(true);
	SetRootComponent(Trigger);
	Float = CreateDefaultSubobject<USceneComponent>(TEXT("Float"));
	Float->SetupAttachment(Trigger);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	const auto Part = [this](const TCHAR* Name, UStaticMesh* Mesh, USceneComponent* Parent)
	{
		UStaticMeshComponent* Made = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Made->SetupAttachment(Parent);
		Made->SetStaticMesh(Mesh);
		Made->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Made->SetCastShadow(false);
		return Made;
	};
	// A ball the size of a dodgeball, a gold band round it, a soft ring of light on the floor under it.
	Ball = Part(TEXT("Ball"), Sphere.Object, Float);
	Ball->SetRelativeScale3D(FVector(0.52f));
	Band = Part(TEXT("Band"), Cylinder.Object, Float);
	Band->SetRelativeScale3D(FVector(0.55f, 0.55f, 0.07f));
	Halo = Part(TEXT("Halo"), Cylinder.Object, Trigger);
	Halo->SetRelativeLocation(FVector(0.0f, 0.0f, -60.0f));
	Halo->SetRelativeScale3D(FVector(1.5f, 1.5f, 0.01f));
	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(Float);
	Label->SetRelativeLocation(FVector(0.0f, 0.0f, 58.0f));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextBottom);
	Label->SetWorldSize(46.0f);
	Label->SetText(FText::FromString(TEXT("1UP")));
	Label->SetTextRenderColor(FColor(255, 214, 80));
	Lamp = CreateDefaultSubobject<UPointLightComponent>(TEXT("Lamp"));
	Lamp->SetupAttachment(Float);
	Lamp->SetLightColor(OneUpGreen);
	Lamp->SetIntensity(3500.0f);
	Lamp->SetAttenuationRadius(420.0f);
	Lamp->SetCastShadows(false);
}

void AChaosImpactSoloOneUp::BeginPlay()
{
	Super::BeginPlay();
	Ball->SetMaterial(0, OneUpGlow(this, OneUpGreen, 2.2f));
	Band->SetMaterial(0, OneUpGlow(this, OneUpGold, 3.0f));
	Halo->SetMaterial(0, OneUpGlow(this, OneUpGreen, 0.8f));
	Trigger->OnComponentBeginOverlap.AddDynamic(this, &AChaosImpactSoloOneUp::HandleOverlap);
	UE_LOG(LogChaosImpact, Log, TEXT("Solo: a 1UP ball at %s"), *GetActorLocation().ToCompactString());
}

float AChaosImpactSoloOneUp::GetChance()
{
	float Chance = DefaultChance;
	FParse::Value(FCommandLine::Get(), TEXT("CIOneUpChance="), Chance);
	return FMath::Clamp(Chance, 0.0f, 1.0f);
}

AChaosImpactSoloOneUp* AChaosImpactSoloOneUp::TryPlaceAt(AChaosImpactBallSpawner* Pad)
{
	UWorld* World = Pad ? Pad->GetWorld() : nullptr;
	if (!World || !World->URL.HasOption(TEXT("CISolo=1")) || GOneUpWorld.Get() == World || FMath::FRand() >= GetChance())
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AChaosImpactSoloOneUp* Made = World->SpawnActor<AChaosImpactSoloOneUp>(AChaosImpactSoloOneUp::StaticClass(),
		Pad->GetActorLocation() + FVector(0.0f, 0.0f, 110.0f), FRotator::ZeroRotator, Params);
	if (Made)
	{
		GOneUpWorld = World;
	}
	return Made;
}

void AChaosImpactSoloOneUp::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	// Bobbing and turning; the band tilted a little so it reads as a ball turning.
	Float->SetRelativeLocation(FVector(0.0f, 0.0f, 12.0f * FMath::Sin(Age * 2.4f)));
	Float->SetRelativeRotation(FRotator(18.0f, Age * 90.0f, 0.0f));
	Lamp->SetIntensity(3000.0f + 900.0f * FMath::Sin(Age * 5.0f));
	// The word turned to the camera (upright).
	if (const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		const FVector Toward = Camera->GetCameraLocation() - Label->GetComponentLocation();
		Label->SetWorldRotation(FRotator(0.0f, Toward.Rotation().Yaw, 0.0f));
	}
}

void AChaosImpactSoloOneUp::HandleOverlap(UPrimitiveComponent*, AActor* OtherActor, UPrimitiveComponent*, int32, bool, const FHitResult&)
{
	AChaosImpactCharacter* Character = Cast<AChaosImpactCharacter>(OtherActor);
	const AChaosImpactPlayerController* PC = Character ? Cast<AChaosImpactPlayerController>(Character->GetController()) : nullptr;
	if (!bTaken && Character && PC && PC->IsSoloMode() && !PC->IsSoloWorldMap() && !Character->IsEliminated())
	{
		Collect(Character);
	}
}

void AChaosImpactSoloOneUp::Collect(AChaosImpactCharacter* By)
{
	bTaken = true;
	if (AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(By->GetController()))
	{
		PC->AddSoloLives(1, TEXT("1UPボール"));
	}
	// A burst of green and gold where it was.
	if (AChaosImpactFxKit* Kit = AChaosImpactFxKit::Spawn(this, GetActorLocation()))
	{
		FChaosImpactFxPiece Flash;
		Flash.Look = EChaosImpactFxLook::Glow;
		Flash.Life = 0.35f;
		Flash.SizeFrom = 120.0f;
		Flash.SizeTo = 360.0f;
		Flash.Color = OneUpGreen;
		Flash.Intensity = 2.5f;
		Kit->Add(Flash);
		FChaosImpactFxPiece Ring;
		Ring.Look = EChaosImpactFxLook::AirRing;
		Ring.Life = 0.45f;
		Ring.SizeFrom = 60.0f;
		Ring.SizeTo = 300.0f;
		Ring.Color = OneUpGold;
		Ring.Intensity = 1.6f;
		Kit->Add(Ring);
	}
	Destroy();
}

// ---------------------------------------------------------------------------------------------------- The lives (the controller)

void AChaosImpactPlayerController::BeginSoloLives()
{
	if (!bSoloMode && !bSoloWorldMap)
	{
		return;
	}
	const UChaosImpactSoloProgress* Progress = UChaosImpactSoloProgress::Load();
	SoloLives = Progress ? Progress->Lives : ChaosImpactSolo::StartLives;
	if (SoloLives <= 0 || SoloLives > ChaosImpactSolo::MaxLives)
	{
		SoloLives = FMath::Clamp(SoloLives <= 0 ? ChaosImpactSolo::StartLives : SoloLives, 1, ChaosImpactSolo::MaxLives);
	}
	if (bSoloMode && IsLocalController())
	{
		SoloDamageHandle = AChaosImpactCharacter::OnAnyDamaged.AddUObject(this, &AChaosImpactPlayerController::HandleSoloDamage);
	}
}

void AChaosImpactPlayerController::EndSoloLives()
{
	if (SoloDamageHandle.IsValid())
	{
		AChaosImpactCharacter::OnAnyDamaged.Remove(SoloDamageHandle);
		SoloDamageHandle.Reset();
	}
}

void AChaosImpactPlayerController::SetSoloLivesSaved(const int32 Lives)
{
	if (UChaosImpactSoloProgress* Progress = UChaosImpactSoloProgress::Load())
	{
		Progress->Lives = FMath::Clamp(Lives, 0, ChaosImpactSolo::MaxLives);
		Progress->Save();
	}
}

bool AChaosImpactPlayerController::NotifySoloLifeLost(const TCHAR* Why)
{
	if (!bSoloMode || IsSoloGameOver() || !GetWorld())
	{
		return false;
	}
	++SoloMissesHere;
	SoloCombo = 0;
	SoloLives = FMath::Max(SoloLives - 1, 0);
	SoloLivesChange = -1;
	SoloLivesChangedAt = FPlatformTime::Seconds();
	UE_LOG(LogChaosImpact, Log, TEXT("Solo: a life lost (%s): %d left"), Why, SoloLives);
	if (SoloLives > 0)
	{
		SetSoloLivesSaved(SoloLives);
		return false;
	}
	// GAME OVER: the file is back at ×5 at once (leaving now keeps that), the player held, then off to the world map.
	SetSoloLivesSaved(ChaosImpactSolo::StartLives);
	SoloGameOverAt = FPlatformTime::Seconds();
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::SoloGameOver);
	if (APawn* Me = GetPawn())
	{
		Me->DisableInput(this);
		if (UCharacterMovementComponent* Movement = Cast<AChaosImpactCharacter>(Me) ? Cast<AChaosImpactCharacter>(Me)->GetCharacterMovement() : nullptr)
		{
			Movement->StopMovementImmediately();
		}
	}
	GetWorldTimerManager().ClearTimer(SoloReturnTimer);
	GetWorldTimerManager().SetTimer(SoloGameOverTimer, this, &AChaosImpactPlayerController::FinishSoloGameOver,
		SoloGameOverSeconds * FMath::Max(UGameplayStatics::GetGlobalTimeDilation(this), 0.05f), false);
	UE_LOG(LogChaosImpact, Log, TEXT("Solo: GAME OVER on stage %d"), CurrentSoloStage);
	return true;
}

void AChaosImpactPlayerController::FinishSoloGameOver()
{
	if (bTravelPending)
	{
		return;
	}
	const FChaosImpactSoloStageInfo* Info = ChaosImpactSolo::FindStage(CurrentSoloStage);
	if (!Info || !GetWorld() || !GetWorld()->URL.HasOption(TEXT("CIStage")))
	{
		// A room played on its own (not a stage of the map): from its start again.
		RetrySoloLevel();
		return;
	}
	// Off the stage: back on the map, standing at this stage's place.
	OpenSoloWorldMap(Info->Map, CurrentSoloStage);
}

void AChaosImpactPlayerController::AddSoloLives(const int32 Count, const FString& Reason)
{
	if (!bSoloMode || IsSoloGameOver() || Count <= 0)
	{
		return;
	}
	const int32 Before = SoloLives;
	SoloLives = FMath::Min(SoloLives + Count, ChaosImpactSolo::MaxLives);
	SoloLivesChange = SoloLives - Before;
	SoloLivesChangedAt = FPlatformTime::Seconds();
	SoloOneUpReason = Reason;
	SoloOneUpAt = SoloLivesChangedAt;
	SetSoloLivesSaved(SoloLives);
	ChaosImpactRecords::NoteAdventureLives(SoloLives);
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::SoloOneUp);
	UE_LOG(LogChaosImpact, Log, TEXT("Solo: 1UP (%s): %d lives"), *Reason, SoloLives);
}

void AChaosImpactPlayerController::HandleSoloDamage(AChaosImpactCharacter* Victim, const float Amount, AActor* Causer, APawn* Source)
{
	if (!bSoloMode || IsSoloGameOver() || Amount <= 0.0f || !Victim)
	{
		return;
	}
	APawn* Me = GetPawn();
	if (Victim == Me)
	{
		// Hit: the combo is over.
		if (SoloCombo > 0)
		{
			UE_LOG(LogChaosImpact, Log, TEXT("Solo: combo ended at %d"), SoloCombo);
		}
		SoloCombo = 0;
		return;
	}
	// コレクション: a hit, or a knockout, by this player.
	if (Me && Source == Me && !Victim->IsPlayerControlled())
	{
		if (Victim->GetHealth() <= 0.0f)
		{
			const AChaosImpactCharacter* Own = Cast<AChaosImpactCharacter>(Me);
			ChaosImpactRecords::NoteAdventureKnockout(this, Own ? Own->GetShownCharacter() : 0);
		}
		else
		{
			ChaosImpactRecords::NoteAdventureHit(this);
		}
	}
	// One of ours knocked out by this player: one more on the combo; every eighth a life.
	if (Me && Source == Me && Victim->GetHealth() <= 0.0f && !Victim->IsPlayerControlled())
	{
		++SoloCombo;
		SoloComboAt = FPlatformTime::Seconds();
		const int32 Step = (SoloCombo - 1) % SoloComboForLife;
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::SoloCombo, 1.0f, 1.0f + 0.06f * Step);
		if (SoloCombo % SoloComboForLife == 0)
		{
			AddSoloLives(1, FString::Printf(TEXT("%dコンボ"), SoloCombo));
		}
	}
}

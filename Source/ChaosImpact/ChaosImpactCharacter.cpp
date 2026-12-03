// Copyright Epic Games, Inc. All Rights Reserved.

#include "ChaosImpactCharacter.h"
#include "ChaosImpactRecords.h"
#include "ChaosImpactSoloGimmick.h"
#include "ChaosImpactMyChara.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "ChaosImpactParty.h"
#include "ChaosImpactPartyTag.h"
#include "ChaosImpactPaintCache.h"
#include "ChaosImpactHook.h"
#include "ChaosImpactGadget.h"
#include "ChaosImpactEase.h"
#include "ChaosImpactFxKit.h"
#include "Components/PoseableMeshComponent.h"
#include "ChaosImpactGameFeel.h"
#include "ChaosImpactBallFormComponent.h"
#include "ChaosImpactBuddyBall.h"
#include "ChaosImpactPrisonBall.h"
#include "ChaosImpactTackleComponent.h"
#include "ChaosImpactShoulderCameraComponent.h"
#include "ChaosImpactClickNavigation.h"
#include "Framework/Application/SlateApplication.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SViewport.h"
#include "ChaosImpactBall.h"
#include "ChaosImpactChargeWidget.h"
#include "ChaosImpactCPUController.h"
#include "ChaosImpactGameMode.h"
#include "ChaosImpactNovaParts.h"
#include "ChaosImpactSfx.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactSuddenDeathZone.h"
#include "ChaosImpactHazardZone.h"
#include "ChaosImpactDuelBallBalance.h"
#include "ChaosImpactSimaeBird.h"
#include "ChaosImpactSessionSubsystem.h"
#include "ChaosImpactIceMeshes.h"
#include "ChaosImpactLightning.h"
#include "ChaosImpactPuppetComponent.h"
#include "ChaosImpactCustomColour.h"
#include "ChaosImpactTornado.h"
#include "ChaosImpactCharacterRoster.h"
#include "ChaosImpactWarpPad.h"
#include "NiagaraComponent.h"
#include "ProceduralMeshComponent.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactPhonePad.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "ChaosImpactTrainingTarget.h"
#include "ChaosImpactTrainingArena.h"
#include "Engine/DamageEvents.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Engine.h"
#include "ChaosImpactMenuWidget.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Blueprint/UserWidget.h"

#if !UE_BUILD_SHIPPING
// 1: the characters keep their meshes' collision bodies (as before 2026-11-18), to compare.
static TAutoConsoleVariable<int32> GChaosImpactKeepMeshBodies(TEXT("ci.KeepMeshBodies"), 0,
	TEXT("1: the characters keep their meshes' collision bodies (as before 2026-11-18), to compare."));
#endif
#include "Camera/CameraComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "EnhancedInputComponent.h"
#include "InputAction.h"
#include "EnhancedInputSubsystems.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "ChaosImpactSettings.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "ChaosImpact.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

FChaosImpactAnyCharacterDamaged AChaosImpactCharacter::OnAnyDamaged;

namespace
{
	FVector2D ApplyRadialStickDeadZone(const FVector2D Input, const float DeadZone)
	{
		const float Magnitude = Input.Size();
		if (!FMath::IsFinite(Magnitude) || Magnitude <= DeadZone)
		{
			return FVector2D::ZeroVector;
		}
		const float RemappedMagnitude = FMath::Clamp(
			(Magnitude - DeadZone) / FMath::Max(1.0f - DeadZone, UE_SMALL_NUMBER), 0.0f, 1.0f);
		return Input.GetSafeNormal() * RemappedMagnitude;
	}

	/** The roster character a player's model shows. */
	int32 ShownCharacterIndex(const AChaosImpactCharacter* Character, const AChaosImpactPlayerState* State)
	{
		if (Character && Character->LookOverride >= 0) { return ChaosImpactRoster::ClampIndex(Character->LookOverride); }
		const UWorld* World=Character ? Character->GetWorld() : nullptr;
		const auto* SoloPC=World ? Cast<AChaosImpactPlayerController>(World->GetFirstPlayerController()) : nullptr;
		const bool bSolo=World && !World->URL.HasOption(TEXT("CIRPGPrototype=1"))
			&& (World->URL.HasOption(TEXT("CISolo=1")) || (SoloPC && (SoloPC->IsSoloMode() || SoloPC->IsSoloWorldMap())));
		if (bSolo)
		{
			if (Character->IsPlayerControlled()) { return ChaosImpactRoster::HeroIndex; }
			// Rooms mark bosses before BeginPlay; preserve existing placed BP/native bosses too.
			if (!Character->ActorHasTag(TEXT("CI.SoloBoss")) && !Character->GetClass()->GetName().Contains(TEXT("Boss")))
			{ return ChaosImpactRoster::RoboIndex; }
		}
#if !UE_BUILD_SHIPPING
		// Development (-CIDevCharacter=<index>): every character, CPUs included, shows that model (performance checks).
		static const int32 DevCharacter = []()
		{
			int32 Value = INDEX_NONE;
			FParse::Value(FCommandLine::Get(), TEXT("CIDevCharacter="), Value);
			return Value;
		}();
		if (DevCharacter >= 0)
		{
			return ChaosImpactRoster::ClampIndex(DevCharacter);
		}
#endif
		return ChaosImpactRoster::ClampIndex(State ? State->CharacterIndex : 0);
	}
}

AChaosImpactCharacter::AChaosImpactCharacter()
{
	BallForm = CreateDefaultSubobject<UChaosImpactBallFormComponent>(TEXT("BallForm"));
	Tackle = CreateDefaultSubobject<UChaosImpactTackleComponent>(TEXT("Tackle"));
	PrimaryActorTick.bCanEverTick = true;
	// Online: each character to each guest with every packet (60 a second at most, 30 while a line is held back: the
	// line guard), so others are never shown later than the line makes them; never slower than 20.
	SetNetUpdateFrequency(60.0f);
	SetMinNetUpdateFrequency(20.0f);
	// Placed in a level, a character plays as the VS mode's CPU by itself (AutoPossessAI stays PlacedInWorld: characters
	// the game spawns, players and VS/training CPUs, are not taken over).
	AIControllerClass = AChaosImpactCPUController::StaticClass();

	// Set size for collision capsule
	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.0f);
		
	// Rotation follows the current aim direction, independently from movement.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	// Configure character movement
	GetCharacterMovement()->bOrientRotationToMovement = false;
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 500.0f, 0.0f);

	// Note: For faster iteration times these variables, and many more, can be tweaked in the Character Blueprint
	// instead of recompiling to adjust them
	GetCharacterMovement()->JumpZVelocity = 500.f;
	GetCharacterMovement()->AirControl = 0.35f;
	GetCharacterMovement()->MaxWalkSpeed = 560.f;
	GetCharacterMovement()->MinAnalogWalkSpeed = 20.f;
	// Starting and stopping take a moment (about 0.15 s) instead of jumping straight to full speed and dead still:
	// a run eases in and out. The high ground friction keeps turns sharp; braking uses its own, softer friction.
	GetCharacterMovement()->MaxAcceleration = 3800.0f;
	GetCharacterMovement()->BrakingDecelerationWalking = 3000.0f;
	GetCharacterMovement()->GroundFriction = 100.0f;
	GetCharacterMovement()->bUseSeparateBrakingFriction = true;
	GetCharacterMovement()->BrakingFriction = 4.0f;
	GetCharacterMovement()->BrakingDecelerationFalling = 1500.0f;
	// Online: draw other players closer to their latest replicated position.
	GetCharacterMovement()->NetworkSimulatedSmoothLocationTime = 0.06f;
	GetCharacterMovement()->NetworkSimulatedSmoothRotationTime = 0.04f;
	SetCanBeDamaged(true);

	// Fixed-angle top-down camera that follows the player.
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->SetUsingAbsoluteRotation(true);
	CameraBoom->TargetArmLength = 800.0f;
	CameraBoom->SetRelativeRotation(FRotator(-60.0f, 0.0f, 0.0f));
	CameraBoom->bUsePawnControlRotation = false;
	CameraBoom->bInheritPitch = false;
	CameraBoom->bInheritYaw = false;
	CameraBoom->bInheritRoll = false;
	CameraBoom->bDoCollisionTest = false;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 8.0f;

	// Create a follow camera
	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;
	ShoulderCamera = CreateDefaultSubobject<UChaosImpactShoulderCameraComponent>(TEXT("TrainingShoulderCamera"));

	HeldBallMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeldBallMesh"));
	HeldBallMesh->SetupAttachment(GetMesh(), TEXT("hand_r"));
	HeldBallMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HeldBallMesh->SetGenerateOverlapEvents(false);
	HeldBallMesh->SetRelativeScale3D(FVector(0.34f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> HeldSphereMesh(
		TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (HeldSphereMesh.Succeeded())
	{
		HeldBallMesh->SetStaticMesh(HeldSphereMesh.Object);
	}

	LeftHeldBallMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LeftHeldBallMesh"));
	LeftHeldBallMesh->SetupAttachment(GetMesh(), TEXT("hand_l"));
	LeftHeldBallMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	LeftHeldBallMesh->SetGenerateOverlapEvents(false);
	LeftHeldBallMesh->SetRelativeScale3D(FVector(0.34f));
	if (HeldSphereMesh.Succeeded())
	{
		LeftHeldBallMesh->SetStaticMesh(HeldSphereMesh.Object);
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> EliminationCubeMesh(
		TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> EliminationMaterial(
		TEXT("/Game/LevelPrototyping/Materials/M_FlatCol.M_FlatCol"));
	for (int32 PieceIndex = 0; PieceIndex < 3; ++PieceIndex)
	{
		UStaticMeshComponent* GuidePiece = CreateDefaultSubobject<UStaticMeshComponent>(
			*FString::Printf(TEXT("AimGuidePiece_%02d"), PieceIndex));
		GuidePiece->SetupAttachment(GetCapsuleComponent());
		GuidePiece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		GuidePiece->SetCastShadow(false);
		GuidePiece->SetOnlyOwnerSee(true);
		GuidePiece->SetOwnerNoSee(false);
		GuidePiece->SetHiddenInGame(true);
		if (EliminationCubeMesh.Succeeded())
		{
			GuidePiece->SetStaticMesh(EliminationCubeMesh.Object);
		}
		if (EliminationMaterial.Succeeded())
		{
			GuidePiece->SetMaterial(0, EliminationMaterial.Object);
		}
		AimGuidePieces.Add(GuidePiece);
	}
	for (int32 PieceIndex = 0; PieceIndex < 5; ++PieceIndex)
	{
		UStaticMeshComponent* TrailPiece = CreateDefaultSubobject<UStaticMeshComponent>(
			*FString::Printf(TEXT("DashTrailPiece_%02d"), PieceIndex));
		TrailPiece->SetupAttachment(GetCapsuleComponent());
		TrailPiece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		TrailPiece->SetCastShadow(false);
		TrailPiece->SetHiddenInGame(true);
		if (EliminationCubeMesh.Succeeded())
		{
			TrailPiece->SetStaticMesh(EliminationCubeMesh.Object);
		}
		if (EliminationMaterial.Succeeded())
		{
			TrailPiece->SetMaterial(0, EliminationMaterial.Object);
		}
		DashTrailPieces.Add(TrailPiece);
	}
	for (int32 PieceIndex = 0; PieceIndex < 30; ++PieceIndex)
	{
		UStaticMeshComponent* Piece = CreateDefaultSubobject<UStaticMeshComponent>(
			*FString::Printf(TEXT("PlayerEliminationPiece_%02d"), PieceIndex));
		Piece->SetupAttachment(GetCapsuleComponent());
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece->SetHiddenInGame(true);
		if (EliminationCubeMesh.Succeeded())
		{
			Piece->SetStaticMesh(EliminationCubeMesh.Object);
		}
		if (EliminationMaterial.Succeeded())
		{
			Piece->SetMaterial(0, EliminationMaterial.Object);
		}
		EliminationPieces.Add(Piece);
	}

	EliminationFlash = CreateDefaultSubobject<UPointLightComponent>(TEXT("PlayerEliminationFlash"));
	EliminationFlash->SetupAttachment(GetCapsuleComponent());
	EliminationFlash->SetRelativeLocation(FVector(0.0f, 0.0f, 70.0f));
	EliminationFlash->SetLightColor(FLinearColor(0.0f, 0.65f, 1.0f));
	EliminationFlash->SetAttenuationRadius(620.0f);
	EliminationFlash->SetCastShadows(false);
	EliminationFlash->SetIntensity(0.0f);

	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> ThrowAnimationAsset(
		TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_01.MM_Attack_01"));
	if (ThrowAnimationAsset.Succeeded())
	{
		ThrowAnimation = ThrowAnimationAsset.Object;
	}

	BallClass = AChaosImpactBall::StaticClass();

	// Note: The skeletal mesh and anim blueprint references on the Mesh component (inherited from Character) 
	// are set in the derived blueprint asset named ThirdPersonCharacter (to avoid direct content references in C++)
}

void AChaosImpactCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// A player who switches to watching leaves no HP or ball stock on their screen.
	if (ChargeWidget)
	{
		ChargeWidget->RemoveFromParent();
		ChargeWidget = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void AChaosImpactCharacter::BeginPlay()
{
	Super::BeginPlay();
	// Blueprint movement defaults are loaded by now. Apply once per spawned character,
	// not per jump/respawn, so existing BP values cannot silently restore the floaty arc.
	// v -> v*t, g -> g*t*t preserves v*v/(2*g), while airtime becomes 1/t.
	AppliedJumpTempo = FMath::IsFinite(JumpTempo) ? FMath::Clamp(JumpTempo, 1.0f, 2.5f) : 1.7f;
	GetCharacterMovement()->JumpZVelocity *= AppliedJumpTempo;
	GetCharacterMovement()->GravityScale *= FMath::Square(AppliedJumpTempo);
	JumpMaxHoldTime = 0.0f;
	if (CameraBoom)
	{
		// Preserve Blueprint/editor camera tuning as the state restored after the menu.
		SavedCameraArmLength = CameraBoom->TargetArmLength;
		SavedCameraSocketOffset = CameraBoom->SocketOffset;
		SavedCameraBoomRotation = CameraBoom->GetComponentRotation();
	}

	Health = MaxHealth;
	Stamina = MaxStamina;
	ClearCarriedBalls();
	NovaParts = 0;
	NextDashAvailableAtSeconds = 0.0f;
	DashChain = 0;
	bDashQueued = false;
	// Restored when leaving frozen ground.
	DefaultGroundFriction = GetCharacterMovement()->GroundFriction;
	DefaultBrakingFriction = GetCharacterMovement()->BrakingFriction;
	DefaultBrakingDecelerationWalking = GetCharacterMovement()->BrakingDecelerationWalking;
	DefaultMaxAcceleration = GetCharacterMovement()->MaxAcceleration;
	BaseMaxWalkSpeed = GetCharacterMovement()->MaxWalkSpeed;
	InitialSpawnLocation = GetActorLocation();
	InitialSpawnRotation = GetActorRotation();
	LocomotionAnimInstanceClass = GetMesh() ? GetMesh()->GetAnimClass() : nullptr;
	AimDirection = GetActorForwardVector().GetSafeNormal2D();
	InitialMeshRelativeScale = GetMesh()->GetRelativeScale3D();
	// Hits and pickups are judged by the capsule alone, on every machine (2026-11-18): online it always was (each
	// player's own screen checks the capsule), and offline the mesh's own bodies (arms, hands) no longer count either.
	// The bodies cost the most of anything on a phone's game thread with 8 players (moved with every pose).
#if !UE_BUILD_SHIPPING
	if (GChaosImpactKeepMeshBodies.GetValueOnGameThread() == 0)
#endif
	{
		GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		GetMesh()->SetGenerateOverlapEvents(false);
	}
	CreateToonCharacter();
	for (UStaticMeshComponent* GuidePiece : AimGuidePieces)
	{
		if (UMaterialInstanceDynamic* Material = GuidePiece->CreateDynamicMaterialInstance(0))
		{
			const FLinearColor Color(0.0f, 0.82f, 1.0f, 1.0f);
			Material->SetVectorParameterValue(TEXT("Base Color"), Color);
			Material->SetVectorParameterValue(TEXT("BaseColor"), Color);
			Material->SetVectorParameterValue(TEXT("Color"), Color);
		}
	}
	for (UStaticMeshComponent* TrailPiece : DashTrailPieces)
	{
		if (UMaterialInstanceDynamic* Material = TrailPiece->CreateDynamicMaterialInstance(0))
		{
			const FLinearColor Color(0.04f, 0.62f, 1.0f, 1.0f);
			Material->SetVectorParameterValue(TEXT("Base Color"), Color);
			Material->SetVectorParameterValue(TEXT("BaseColor"), Color);
			Material->SetVectorParameterValue(TEXT("Color"), Color);
		}
	}
	// The 38 hidden pieces (aim guide, old dash trail, knockout shards) stay put in the world while hidden: a moving
	// character no longer carries each of them along every frame (8 players: some 300 transform updates a frame, a
	// phone's game thread felt it). The knockout shards follow the character again while they fly (SetEliminationPiecesFollow).
	for (UStaticMeshComponent* Still : AimGuidePieces) { if (Still) { Still->SetUsingAbsoluteLocation(true); Still->SetUsingAbsoluteRotation(true); Still->SetUsingAbsoluteScale(true); } }
	for (UStaticMeshComponent* Still : DashTrailPieces) { if (Still) { Still->SetUsingAbsoluteLocation(true); Still->SetUsingAbsoluteRotation(true); Still->SetUsingAbsoluteScale(true); } }
	SetEliminationPiecesFollow(false);
	for (int32 PieceIndex = 0; PieceIndex < EliminationPieces.Num(); ++PieceIndex)
	{
		const float GoldenAngle = PieceIndex * 2.39996323f;
		const float Height = FMath::Lerp(-0.35f, 0.95f,
			static_cast<float>(PieceIndex % 11) / 10.0f);
		const float Radius = FMath::Sqrt(FMath::Max(0.0f, 1.0f - Height * Height));
		EliminationPieceDirections.Add(FVector(FMath::Cos(GoldenAngle) * Radius,
			FMath::Sin(GoldenAngle) * Radius, Height));
		if (UMaterialInstanceDynamic* Material = EliminationPieces[PieceIndex]
			->CreateDynamicMaterialInstance(0))
		{
			const FLinearColor Color = PieceIndex % 2 == 0
				? FLinearColor(0.0f, 0.72f, 1.0f) : FLinearColor(1.0f, 0.035f, 0.13f);
			Material->SetVectorParameterValue(TEXT("Base Color"), Color);
			Material->SetVectorParameterValue(TEXT("BaseColor"), Color);
			Material->SetVectorParameterValue(TEXT("Color"), Color);
		}
	}
	UpdateBallPresentation();

	TryCreateChargeWidget();
	CachedBaseTranslationOffset = BaseTranslationOffset;
#if !UE_BUILD_SHIPPING
	bDevAutoInput = FParse::Param(FCommandLine::Get(), TEXT("CIAutoInput"));
	bDevAutoInputHost = FParse::Param(FCommandLine::Get(), TEXT("CIAutoInputHost"));
#endif
}

FRotator AChaosImpactCharacter::GetTopDownCameraRotation() const
{
	FRotator View = SavedCameraBoomRotation;
	const auto* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	const FChaosImpactDuelState* Duel = Match ? Match->FindDuelFor(GetPlayerState()) : nullptr;
	if (Duel && Duel->SideOf(GetPlayerState()) == 1)
	{
		View.Yaw = FRotator::NormalizeAxis(View.Yaw + 180.f);
	}
	return View;
}

bool AChaosImpactCharacter::IsSoloPlayer() const
{
	const AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(GetController());
	return PC && IsPlayerControlled() && PC->IsSoloMode() && !PC->IsSoloWorldMap() && !PC->IsSoloTitle();
}

void AChaosImpactCharacter::UpdateSoloHitBlink()
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const bool bSoloGuard = SoloHitGuardUntil > 0.0 && Now < SoloHitGuardUntil;
	const bool bRespawnGuard = RespawnGuardUntil > 0.0 && Now < RespawnGuardUntil;
	const bool bGuarded = (bSoloGuard || bRespawnGuard) && !bEliminated && !IsInBallForm();
	const double GuardStarted = bRespawnGuard ? RespawnGuardUntil - RespawnGuardSeconds : SoloHitGuardUntil - SoloHitGuardSeconds;
	// Blinking fast while it lasts (shown a little longer than hidden, so the player is never lost).
	const bool bHide = bGuarded && FMath::Frac(static_cast<float>(Now - GuardStarted) * 14.0f) > 0.62f;
	if (bHide == bSoloBlinkHidden)
	{
		return;
	}
	bSoloBlinkHidden = bHide;
	if (ToonCharacter)
	{
		ToonCharacter->SetPartsVisible(!bHide);
	}
	else
	{
		GetMesh()->SetVisibility(!bHide, false);
	}
}

void AChaosImpactCharacter::Tick(const float DeltaSeconds)
{
	CSV_SCOPED_TIMING_STAT_EXCLUSIVE(CICharacterTick);
	Super::Tick(DeltaSeconds);
	if (SoloHitGuardUntil > 0.0 || RespawnGuardUntil > 0.0 || bSoloBlinkHidden)
	{
		UpdateSoloHitBlink();
	}
	UpdatePartyTagLook();
	// 爆弾ドッジ: the bomb sits in its holder's hand in place of the ball they throw it with.
	if (HeldBallMesh && HeldBallMesh->IsVisible())
	{
		if (const AChaosImpactPartyBomb* Bomb = ChaosImpactPartyTag::FindBombOf(this); Bomb && Bomb->GetState() == EChaosImpactBombState::Held)
		{
			HeldBallMesh->SetVisibility(false, true);
		}
	}
	LogLagProbe();
	if (HasAuthority() && !IsPlayerControlled() && GetNetMode() != NM_Standalone && GetWorld())
	{
		// Online: a CPU's recent path, for the guests' throws (GetPastLocation).
		const double Now = GetWorld()->GetTimeSeconds();
		PastLocations.Add({Now, GetActorLocation()});
		int32 Old = 0;
		while (Old < PastLocations.Num() && Now - PastLocations[Old].Key > 1.0) { ++Old; }
		if (Old > 0) { PastLocations.RemoveAt(0, Old, EAllowShrinking::No); }
	}
	if (HasAuthority())
	{
		UpdateMovementAuthority();
		CheckLeftStage();
	}
	if (HasAuthority() && GetWorld())
	{
		// Other machines learn of a charge (to show a nova swelling, a snowball lifted) from when it began.
		const bool bWasCharging = ChargeStartServerTime >= 0.0f;
		if (bIsChargingThrow != bWasCharging)
		{
			ChargeStartServerTime = bIsChargingThrow
				? static_cast<float>(GetSharedServerTime() - (GetWorld()->GetTimeSeconds() - ThrowChargeStartedAt)) : -1.0f;
		}
	}
	UpdateSnowball();
	UpdateSnowRunOver();
	UpdateAnchorRam(DeltaSeconds);
	// 合体ボール: parted as soon as the two can no longer be joined (one gone, knocked out, a match begun).
	if (bBallsFused && (HasAuthority() || IsLocallyControlled()) && !CanFuseBalls())
	{
		SetBallsFused(false, CarriedBallCount == 0);
	}
	UpdateFusionPresentation();
	// A fused ノヴァ held up and charged: what the other does meanwhile (特異点ノヴァ draws in, 守護ノヴァ's walls).
	if (HasAuthority())
	{
		const bool bNovaCharging = bBallsFused && IsFusionPairHeld() && IsChargingNova();
		if (bNovaCharging)
		{
			ChaosImpactFusion::TickNovaCharge(this, GetCarriedBallType(1), DeltaSeconds, !bFusedNovaCharging);
		}
		bFusedNovaCharging = bNovaCharging;
	}
	// A fused snowball rolled along: what rides along goes with it (fires, smoke, frozen floor… a fresh supply now and then).
	if (HasAuthority() && bBallsFused && CarriedBallCount >= 2 && GetCarriedBallType(0) == EChaosImpactBallType::Snow && GetWorld())
	{
		FVector Rolled;
		float Radius = 0.0f;
		const double CarryNow = GetWorld()->GetTimeSeconds();
		if (CarryNow - RollCarryFrom > 6.0)
		{
			RollCarry = ChaosImpactFusion::FFusionCarry();
			RollCarryFrom = CarryNow;
		}
		if (GetVelocity().Size2D() > 80.0f && GetRolledSnowball(false, Rolled, Radius))
		{
			ChaosImpactFusion::TickCarry(GetWorld(), EChaosImpactBallType::Snow, GetCarriedBallType(1), Rolled, this, nullptr, RollCarry,
				FMath::Clamp(Radius / 24.0f, 1.0f, 1.8f));
		}
	}
	UpdateDriving(DeltaSeconds);
	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateSoundPresentation();
		UpdateFeelPresentation(DeltaSeconds);
		UpdateSnowRollPresentation();
		UpdateNovaChargePresentation(DeltaSeconds);
		UpdateLandingPreview(DeltaSeconds);
		UpdateBarrierPreview();
		UpdateCameraShake();
		if (ChargeWidget && IsLocallyControlled())
		{
			ChargeWidget->SetBlindAmount(GetBlindAmount());
			ChargeWidget->SetSnowGrowth(GetCarriedBallType(0) == EChaosImpactBallType::Snow ? GetSnowGrowth(0) : 0.0f,
				GetCarriedBallType(1) == EChaosImpactBallType::Snow ? GetSnowGrowth(1) : 0.0f);
		}
	}
	UpdatePresentationLead(DeltaSeconds);
	UpdateToonCharacter();
	TraceNetPresentation(DeltaSeconds);
	UpdateIceStatus(DeltaSeconds);
	UpdateBlackHolePull(DeltaSeconds);
	UpdateWindKnockback(DeltaSeconds);
	UpdateWindCarry(DeltaSeconds);
	UpdateHookPull(DeltaSeconds);
	UpdateAnchorZip(DeltaSeconds);
	if (CameraSnapFrames > 0 && CameraBoom && --CameraSnapFrames == 0)
	{
		CameraBoom->bEnableCameraLag = bCameraLagBeforeSnap;
	}
	if (ShoulderCamera) { ShoulderCamera->UpdateCamera(DeltaSeconds); }
	if (CameraBoom)
	{
		const FRotator TopDownRotation = GetTopDownCameraRotation();
		const float DuelYawOffset = FMath::FindDeltaAngleDegrees(SavedCameraBoomRotation.Yaw, TopDownRotation.Yaw);
		if (!FMath::IsNearlyEqual(DuelYawOffset, AppliedDuelCameraYawOffset))
		{
			// Switch sides before movement/aim polling, behind the opening transition. A long 180-degree orbit
			// would rotate the controls during play. The lobby restores the original angle in the same way.
			AppliedDuelCameraYawOffset = DuelYawOffset;
			CameraTurnVelocity = FVector::ZeroVector;
			CameraBoom->SetWorldRotation(TopDownRotation);
		}
		// (Down, out or knocked to nothing: the stage's overhead view ends for good; whatever asked for it is over for this one.)
		if (bStageOverhead && (bEliminated || GetHealth() <= 0.0f))
		{
			bStageOverhead = false;
		}
		const bool bStageView = IsLocallyControlled() && bStageOverhead && !bTrainingMenuCameraActive;
		const bool bNovaOverview = (IsLocallyControlled() && IsChargingNova() && !bTrainingMenuCameraActive) || bStageView;
		const bool bShoulder = IsShoulderViewActive();
		// (Over the shoulder, charging a throw: the boom closes in a little to aim.)
		const bool bShoulderAiming = bShoulder && bIsChargingThrow;
		FVector NovaStageCenter = GetActorLocation();
		FVector2D NovaStageHalfExtent(3000.0f, 3000.0f);
		if (bStageView)
		{
			NovaStageCenter = StageOverheadCenter;
			NovaStageHalfExtent = FVector2D(StageOverheadHalf, StageOverheadHalf);
		}
		else if (bNovaOverview)
		{
			GetNovaStageView(NovaStageCenter, NovaStageHalfExtent);
		}
		const float NovaOverviewArm = FMath::Max(NovaStageHalfExtent.X, NovaStageHalfExtent.Y)
			* NovaOverviewHeightScale + NovaOverviewPadding;
		// (The top-down view at this player's own カメラの距離.)
		const float TopDownArm = SavedCameraArmLength * StageCameraScale * (IsLocallyControlled()
			? ChaosImpactSettings::GetCameraDistanceScale(Cast<APlayerController>(GetController())) : 1.0f)
			* FMath::Lerp(1.0f, UprightArmScale, GetUprightViewBlend());
		const float DesiredArmLength = bTrainingMenuCameraActive
			? TrainingMenuCameraArmLength : bNovaOverview ? NovaOverviewArm : bShoulder ? ShoulderCamera->GetDesiredArmLength(bShoulderAiming) : TopDownArm + NovaCameraExtra;
		const FVector DesiredSocketOffset = bTrainingMenuCameraActive
			? TrainingMenuCameraSocketOffset : bShoulder ? ShoulderCamera->GetDesiredSocketOffset(bShoulderAiming) : SavedCameraSocketOffset * StageCameraScale;
		const FRotator DesiredBoomRotation = bNovaOverview
			? FRotator(-90.0f, TopDownRotation.Yaw, 0.0f) : bShoulder ? ShoulderCamera->GetViewRotation() : TopDownRotation;
		// Steering a drive ball, the camera follows the ball (and sits a little further out to see round it).
		const AChaosImpactBall* Driven = IsLocallyControlled() && !bTrainingMenuCameraActive && IsDriving() ? DrivenBall.Get() : nullptr;
		FVector DriveOffset = Driven ? Driven->GetActorLocation() - GetActorLocation() : FVector::ZeroVector;
		DriveOffset.Z = 0.0f;
		const FVector DesiredTargetOffset = bTrainingMenuCameraActive
			? FVector::ZeroVector : bNovaOverview ? NovaStageCenter - GetActorLocation() : Driven ? DriveOffset : bShoulder ? ShoulderCamera->TargetOffset : NovaCameraLead + CameraMoveLead + DojoCameraLead + BarrierCameraLead;
		const float DriveBlendSpeed = 6.0f;
		// Springs rather than a chase at a fixed rate: each change of view sets off gently and settles (イージーイーズ).
		const auto SmoothTime = [](const float Speed) { return 1.2f / FMath::Max(Speed, 0.01f); };
		const float ViewSpeed = bNovaOverview ? NovaOverviewBlendSpeed : Driven ? DriveBlendSpeed : TrainingMenuCameraBlendSpeed;
		CameraBoom->TargetArmLength = ChaosImpactEase::SpringTo(CameraBoom->TargetArmLength,
			DesiredArmLength + (Driven ? ChaosImpactBallTypes::DriveCameraExtra : 0.0f), CameraArmVelocity, DeltaSeconds, SmoothTime(ViewSpeed));
		CameraBoom->SocketOffset = ChaosImpactEase::SpringTo(CameraBoom->SocketOffset,
			DesiredSocketOffset, CameraSocketVelocity, DeltaSeconds, SmoothTime(TrainingMenuCameraBlendSpeed));
		CameraBoom->TargetOffset = ChaosImpactEase::SpringTo(CameraBoom->TargetOffset, DesiredTargetOffset, CameraTargetVelocity, DeltaSeconds,
			SmoothTime(ViewSpeed));
		// Over the shoulder the view is the look itself (no lag on a mouse); only switching to it eases round.
		const bool bShoulderDirect = bShoulder && (!ShoulderCamera->IsBlendingIn()
			|| CameraBoom->GetComponentRotation().Equals(DesiredBoomRotation, 1.5f));
		if (bShoulderDirect)
		{
			ShoulderCamera->FinishBlendIn();
			CameraTurnVelocity = FVector::ZeroVector;
		}
		CameraBoom->SetWorldRotation(bShoulderDirect ? DesiredBoomRotation : ChaosImpactEase::SpringToRotator(CameraBoom->GetComponentRotation(),
			DesiredBoomRotation, CameraTurnVelocity, DeltaSeconds,
			SmoothTime(bNovaOverview ? NovaOverviewBlendSpeed : TrainingMenuCameraBlendSpeed)));
	}
	if (bEliminationEffectActive)
	{
		UpdateEliminationEffect(DeltaSeconds);
	}
	if (bRespawnEffectActive)
	{
		UpdateRespawnEffect(DeltaSeconds);
	}
	TryCreateChargeWidget();
	UpdateBoundControls();
	if (bDevAutoInput && IsLocallyControlled() && (!HasAuthority() || bDevAutoInputHost))
	{
		TickDevAutoInput();
	}

	if (!bEliminated)
	{
		if (!bTrainingMenuFrozen)
		{
			UpdateAim(DeltaSeconds);
			UpdateNovaTargeting(DeltaSeconds);
		}

		if (bIsDashing && !bTrainingMenuFrozen)
		{
			UpdateDash(DeltaSeconds);
		}
		else
		{
			Stamina = FMath::Min(MaxStamina, Stamina + StaminaRegenPerSecond * DeltaSeconds);
		}
		if (GetLocalRole() == ROLE_SimulatedProxy)
		{
			DashDirection = ReplicatedDashDirection;
			UpdateDashTrailPresentation(bReplicatedDashing);
		}
	}

	if (HasAuthority() && NovaParts == ChaosImpactNovaParts::All)
	{
		TryFinishNova();
	}
	if (ChargeWidget)
	{
		ChargeWidget->SetNovaParts(NovaParts);
		ChargeWidget->SetHealth(Health, MaxHealth);
		ChargeWidget->SetStamina(Stamina, MaxStamina);
		if (bEliminated && RespawnAtWorldSeconds > 0.0f && GetWorld())
		{
			ChargeWidget->UpdateRespawn(
				FMath::Max(0.0f, RespawnAtWorldSeconds - GetWorld()->GetTimeSeconds()),
				EliminationResetDelay);
		}
	}

	if (bIsChargingThrow)
	{
		const float ChargeAlpha = GetThrowChargeAlpha();
		OnThrowChargeChanged(ChargeAlpha);
		if (ChargeWidget)
		{
			ChargeWidget->SetChargeAlpha(ChargeAlpha);
		}

	}
	UpdateAimGuidePresentation(bIsChargingThrow && !bEliminated && !bTrainingMenuFrozen);
}

void AChaosImpactCharacter::TryCreateChargeWidget()
{
	if (ChargeWidget)
	{
		return;
	}

	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	// CreatePlayer can possess the pawn one tick before its ULocalPlayer is
	// attached. Wait for that attachment so CreateWidget always has a valid
	// per-player viewport owner in split-screen play.
	if (!PlayerController || !PlayerController->IsLocalController()
		|| !PlayerController->GetLocalPlayer())
	{
		return;
	}

	ChargeWidget = CreateWidget<UChaosImpactChargeWidget>(
		PlayerController, UChaosImpactChargeWidget::StaticClass());
	if (ChargeWidget)
	{
		ChargeWidget->AddToPlayerScreen(20);
		ChargeWidget->SetCharging(false);
		ChargeWidget->SetHealth(Health, MaxHealth);
		ChargeWidget->SetStamina(Stamina, MaxStamina);
		ChargeWidget->SetBallInventory(CarriedBallCount, MaximumCarriedBalls, CarriedBallTypes);
		const AChaosImpactPlayerController* MenuController = Cast<AChaosImpactPlayerController>(PlayerController);
		ChargeWidget->SetVisibility((!MenuController || MenuController->IsGameplayActive()) && !bMapWalker
			? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		UE_LOG(LogChaosImpact, Log, TEXT("Charge gauge created for %s"), *GetName());
	}
}

void AChaosImpactCharacter::UpdateBoundControls()
{
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!PlayerController || !PlayerController->IsLocalController() || bDevAutoInput)
	{
		return;
	}
	using namespace ChaosImpactSettings;
	const AChaosImpactPlayerController* MenuController = Cast<AChaosImpactPlayerController>(PlayerController);
	const bool bGameplay = !MenuController || MenuController->IsGameplayActive();
	const EChaosImpactControlScheme Scheme = GetPlayerControlScheme(PlayerController);
	if (LastControlScheme != static_cast<uint8>(Scheme))
	{
		if (LastControlScheme != 255) { RequestCancelThrow(); ResetEasyControls(); }
		LastControlScheme = static_cast<uint8>(Scheme);
	}
	if (!bGameplay || bEliminated || bTrainingMenuFrozen || IsEliminationPredicted() || IsMatchInputLocked())
	{
#if !UE_BUILD_SHIPPING
		// (スマホ版の試作: why the fingers do nothing now, now and then in the log.)
		static double TouchLockLoggedAt = -10.0;
		if (IsTouchControlled() && FPlatformTime::Seconds() - TouchLockLoggedAt > 2.0)
		{
			TouchLockLoggedAt = FPlatformTime::Seconds();
			UE_LOG(LogChaosImpact, Log, TEXT("Touch: controls off now (gameplay %d, out %d, frozen %d, locked %d)"), bGameplay ? 1 : 0,
				bEliminated ? 1 : 0, bTrainingMenuFrozen ? 1 : 0, IsMatchInputLocked() ? 1 : 0);
		}
#endif
		ResetEasyControls();
		return;
	}
	if (bMapWalker)
	{
		// The world map: walking only (keys or stick); the map itself takes clicks and the confirm button.
		bool bStick = false;
		FVector2D Movement = GetMoveInput(PlayerController, bStick);
		if (bStick)
		{
			Movement = ApplyRadialStickDeadZone(Movement, MovementStickDeadZone);
		}
		if (IsTouchControlled())
		{
			// スマホ版: a finger set down on the left of the screen and dragged is a stick there (as in battle); let go, it
			// stops. (A short touch stays a tap: the map walks to where it was.)
			float X = 0.0f;
			float Y = 0.0f;
			bool bFinger = false;
			PlayerController->GetInputTouchState(ETouchIndex::Touch1, X, Y, bFinger);
			if (!bFinger && PlayerController->IsInputKeyDown(EKeys::LeftMouseButton))
			{
				bFinger = PlayerController->GetMousePosition(X, Y);
			}
			int32 SizeX = 0;
			int32 SizeY = 0;
			PlayerController->GetViewportSize(SizeX, SizeY);
			const FVector2D Finger(X, Y);
			if (bFinger && !bMapDragDown && SizeX > 0 && X < SizeX * 0.55f)
			{
				bMapDragDown = true;
				MapDragOrigin = Finger;
			}
			else if (!bFinger)
			{
				bMapDragDown = false;
			}
			if (bMapDragDown)
			{
				// (Full speed a thumb's width away: about a tenth of the screen's height.)
				const float Reach = FMath::Max(SizeY * 0.09f, 30.0f);
				const FVector2D Off = (Finger - MapDragOrigin) / Reach;
				if (Off.Size() > 0.2f)
				{
					Movement = FVector2D(Off.X, -Off.Y).GetClampedToMaxSize(1.0f);
				}
			}
		}
		MapMoveInput = Movement;
		if (!Movement.IsNearlyZero() && !bMapNodeTravel)
		{
			DoMove(static_cast<float>(Movement.X), static_cast<float>(Movement.Y));
		}
		return;
	}
	const bool bPhysicalThrow = IsActionDown(PlayerController, EChaosImpactAction::Throw);
	if (!bPhysicalThrow) { bWaitForThrowRelease = false; }
	const bool bPointerBlocked = bSuppressPointerThrow || bWaitForThrowRelease
		|| (IsPointerOverGameplayUI() && !bMouseChargeActive);
	if (!bPhysicalThrow) { bSuppressPointerThrow = false; }
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	// スマホ版: the fingers first (left half the body, right half the ball); keys and pads still work beside them.
	UpdateTouchControls(PlayerController, Now);
	UpdatePhoneOneHand(PlayerController, Now);
	if (Tackle->HandleInput()) { return; }
	if (BallForm->HandleInput()) { return; }
	if (bPointerDropActive)
	{
		const bool bDown = FSlateApplication::IsInitialized()
			&& FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::RightMouseButton);
		if (PointerDropGesture.Update(bDown, Now) == ChaosImpactEasyControls::EManageResult::Drop) { RequestDropBall(); }
		if (!bDown) { bPointerDropActive = false; }
	}

	// Throw: held to charge, let go to throw (a tap within one frame still throws). A charge this started ends
	// when the button is let go or the controls are taken away (a menu).
	const bool bThrowDown = bGameplay && !bPointerBlocked && bPhysicalThrow;
	const bool bThrowTapped = bGameplay && !bPointerBlocked && !bThrowDown && !bWasMouseDownLastTick
		&& WasActionJustPressed(PlayerController, EChaosImpactAction::Throw);
	if ((bThrowDown && !bWasMouseDownLastTick) || bThrowTapped)
	{
		StartChargingThrow();
		bMouseChargeActive = bIsChargingThrow;
	}
	if (!bThrowDown && bMouseChargeActive)
	{
		if (bIsChargingThrow)
		{
			ReleaseChargedThrow();
		}
		bMouseChargeActive = false;
	}
	bWasMouseDownLastTick = bThrowDown;

	// The other buttons act when pressed (a jump also when let go).
	const auto Pressed = [this, PlayerController, bGameplay](const EChaosImpactAction Action, bool* bOutReleased = nullptr)
	{
		// (One entry for each control: it ran past its end once 合体's control came, spoiling what lay after it.)
		static_assert(static_cast<int32>(EChaosImpactAction::Count) <= UE_ARRAY_COUNT(BoundActionHeld), "BoundActionHeld too small");
		bool& bHeld = BoundActionHeld[static_cast<int32>(Action)];
		const bool bDown = bGameplay && IsActionDown(PlayerController, Action);
		const bool bEdge = !bHeld && (bDown || (bGameplay && WasActionJustPressed(PlayerController, Action)));
		if (bOutReleased)
		{
			*bOutReleased = (bHeld || bEdge) && !bDown;
		}
		bHeld = bDown;
		return bEdge;
	};
	if (Pressed(EChaosImpactAction::Dash) && !bPointerDropActive && !IsPointerOverGameplayUI())
	{
		if (Scheme==EChaosImpactControlScheme::Simple) { Tackle->QueueSimpleDash(); }
		else if (IsMouseOnlyScheme(Scheme))
		{
			FVector Toward;
			if (FindMouseAimDirection(Toward)) { RequestDirectionalDash(Toward); }
		}
		else { StartDash(); }
	}
	bool bJumpReleased = false;
	if (Pressed(EChaosImpactAction::Jump, &bJumpReleased))
	{
		Jump();
	}
	if (bJumpReleased)
	{
		StopJumping();
	}
	if (Scheme == EChaosImpactControlScheme::Simple)
	{
		const auto Result = BallManageGesture.Update(IsActionDown(PlayerController, EChaosImpactAction::SwapBall), Now);
		if (Result == ChaosImpactEasyControls::EManageResult::Swap) { RequestBallSwap(); }
		else if (Result == ChaosImpactEasyControls::EManageResult::Drop) { RequestDropBall(); }
	}
	else if (Pressed(EChaosImpactAction::SwapBall))
	{
		RequestBallSwap();
	}
	else if (bGameplay && !IsMouseOnlyScheme(Scheme) && PlayerController
		&& (PlayerController->WasInputKeyJustPressed(EKeys::MouseScrollUp) || PlayerController->WasInputKeyJustPressed(EKeys::MouseScrollDown))
		&& ChaosImpactSettings::GetProfile(ChaosImpactSettings::GetPlayerProfile(PlayerController)).bWheelSwap)
	{
		// ホイールでボール切り替え (the nickname's option): either way swaps the two held.
		RequestBallSwap();
	}
	if (Pressed(EChaosImpactAction::FuseBalls))
	{
		RequestBallFusion();
	}
	if (Pressed(EChaosImpactAction::CancelThrow))
	{
		RequestCancelThrow();
	}
	if (Pressed(EChaosImpactAction::Tackle)) { Tackle->Request(); }
	if (!BallForm->IsAvailable() && Pressed(EChaosImpactAction::DropBall))
	{
		RequestDropBall();
	}

	// Moving: the set keys, or the movement stick (with its dead zone) and any buttons set for moving.
	if (bGameplay && Scheme == EChaosImpactControlScheme::MouseHold)
	{
		UpdateHeldMouseMovement();
	}
	else if (bGameplay && Scheme == EChaosImpactControlScheme::MouseOnly)
	{
		UpdateClickMovement();
	}
	else if (bGameplay)
	{
		bool bStick = false;
		FVector2D Movement = GetMoveInput(PlayerController, bStick);
		if (bStick)
		{
			Movement = ApplyRadialStickDeadZone(Movement, MovementStickDeadZone);
		}
		if (!Movement.IsNearlyZero())
		{
			DoMove(static_cast<float>(Movement.X), static_cast<float>(Movement.Y));
		}
	}
}


bool AChaosImpactCharacter::IsTouchControlled() const
{
	const AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(GetController());
	return PC && PC->IsLocalController() && (PC->ShouldUseTouchControls() || bTouchForTests);
}

float AChaosImpactCharacter::GetUprightViewBlend() const
{
	if (!UChaosImpactMenuWidget::IsPhoneBuild())
	{
		return 0.0f;
	}
	const UWorld* World = GetWorld();
	const APlayerController* Viewer = World ? World->GetFirstPlayerController() : nullptr;
	int32 SizeX = 0;
	int32 SizeY = 0;
	if (Viewer)
	{
		Viewer->GetViewportSize(SizeX, SizeY);
	}
	if (SizeX <= 0 || SizeY <= 0 || SizeX >= SizeY)
	{
		return 0.0f;
	}
	const float Aspect = static_cast<float>(SizeX) / static_cast<float>(SizeY);
	return FMath::GetMappedRangeValueClamped(FVector2f(1.0f, 9.0f / 16.0f), FVector2f(0.0f, 1.0f), Aspect);
}

bool AChaosImpactCharacter::GetTouchStick(FVector2D& OutAnchor, FVector2D& OutThumb) const
{
	OutAnchor = LastTouchFrame.StickAnchor;
	OutThumb = LastTouchFrame.StickThumb;
	return LastTouchFrame.bStickShown;
}

FVector AChaosImpactCharacter::GetTouchAutoAim() const
{
	// (タップで自動ねらい off: the way it faces. 片手モード always aims, and a little ahead of where they run.)
	if (const APlayerController* AimOwner = Cast<APlayerController>(GetController());
		AimOwner && !IsTouchOneHand() && !ChaosImpactSettings::GetProfile(ChaosImpactSettings::GetPlayerProfile(AimOwner)).bTouchAutoAim)
	{
		return GetActorForwardVector().GetSafeNormal2D();
	}
	// The nearest opponent standing (within a wide reach), else the way it faces.
	FVector Way = AimDirection.GetSafeNormal2D();
	FindTouchTarget(Way, 3200.0f, IsTouchOneHand());
	return Way.IsNearlyZero() ? GetActorForwardVector().GetSafeNormal2D() : Way;
}

bool AChaosImpactCharacter::FindTouchTarget(FVector& OutWay, const float Reach, const bool bLead) const
{
	const FVector Here = GetActorLocation();
	float Best = Reach;
	const AChaosImpactCharacter* Target = nullptr;
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		const AChaosImpactCharacter* Other = *It;
		if (Other == this || Other->IsEliminated() || AChaosImpactGameState::AreTeammates(GetWorld(), this, Other))
		{
			continue;
		}
		const float Distance = static_cast<float>(FVector::Dist2D(Other->GetActorLocation(), Here));
		if (Distance < Best)
		{
			Best = Distance;
			Target = Other;
		}
	}
	if (!Target)
	{
		return false;
	}
	FVector There = Target->GetActorLocation();
	if (bLead)
	{
		// (Where they will be when a middling throw gets there.)
		const float Flight = Best / FMath::Max((MinimumThrowSpeed + MaximumThrowSpeed) * 0.5f, 1.0f);
		There += FVector(Target->GetVelocity().X, Target->GetVelocity().Y, 0.0f) * FMath::Min(Flight, 0.9f) * 0.8f;
	}
	const FVector Way = (There - Here).GetSafeNormal2D();
	if (Way.IsNearlyZero())
	{
		return false;
	}
	OutWay = Way;
	return true;
}

void AChaosImpactCharacter::UpdateOneHandThrow(const FChaosImpactTouchFrame& Frame, const double Now)
{
	FVector Way = FVector::ZeroVector;
	const bool bTarget = FindTouchTarget(Way, OneHandReach, true);
	if (Frame.bThumbDown)
	{
		// The thumb on: moving. A charge it started by itself goes now (enough of it), else it is put away.
		if (!bOneHandThumbWasDown && bOneHandCharging && bIsChargingThrow)
		{
			if (bTarget && GetThrowChargeAlpha() >= 0.25f)
			{
				TouchAimWorld = Way;
				AimDirection = Way;
				SetActorRotation(Way.Rotation());
				ReleaseChargedThrow();
			}
			else
			{
				RequestCancelThrow();
			}
			// (That touch, if a tap, throws nothing more.)
			bOneHandSkipTap = true;
		}
		bOneHandCharging = false;
		bOneHandThumbWasDown = true;
		OneHandStillSince = Now;
		return;
	}
	if (bOneHandThumbWasDown)
	{
		// (Just let go: the wait to charge starts now.)
		bOneHandThumbWasDown = false;
		bOneHandSkipTap = false;
		OneHandStillSince = Now;
	}
	if (bOneHandCharging && !bIsChargingThrow)
	{
		// (Thrown, or stopped some other way: wait again before the next ball.)
		bOneHandCharging = false;
		OneHandStillSince = Now;
	}
	if (!bIsChargingThrow)
	{
		if (CarriedBallCount > 0 && bTarget && !bTouchQuickRelease && Now - OneHandStillSince > OneHandChargeDelay && !TouchGestures.IsAnyFingerDown())
		{
			TouchAimWorld = Way;
			AimDirection = Way;
			bTouchAimActive = true;
			bTouchAimDragged = false;
			StartChargingThrow();
			bOneHandCharging = bIsChargingThrow;
			OneHandFullAt = -1.0;
			if (!bOneHandCharging)
			{
				// (It cannot throw now: try again in a moment.)
				OneHandStillSince = Now;
			}
		}
		return;
	}
	if (!bOneHandCharging)
	{
		return;
	}
	if (!bTarget)
	{
		// Nobody near any more: put away.
		RequestCancelThrow();
		bOneHandCharging = false;
		OneHandStillSince = Now;
		return;
	}
	// Facing whoever is near as it charges; full, a beat more, then it goes.
	TouchAimWorld = Way;
	AimDirection = Way;
	bTouchAimActive = true;
	if (GetThrowChargeAlpha() >= 0.999f)
	{
		if (OneHandFullAt < 0.0)
		{
			OneHandFullAt = Now;
		}
		else if (Now - OneHandFullAt > 0.18)
		{
			SetActorRotation(Way.Rotation());
			ReleaseChargedThrow();
			bOneHandCharging = false;
			OneHandStillSince = Now;
		}
	}
}

bool AChaosImpactCharacter::UpdateTouchControls(const APlayerController* PlayerController, const double Now)
{
	if (!PlayerController || !IsTouchControlled())
	{
		bTouchAimActive = false;
		LastTouchFrame = FChaosImpactTouchFrame();
		return false;
	}
	// A quick tap: its throw goes the frame after it began (as a click does).
	if (bTouchQuickRelease)
	{
		bTouchQuickRelease = false;
		if (bIsChargingThrow)
		{
			AimDirection = TouchAimWorld;
			ReleaseChargedThrow();
		}
	}
	if (TouchJumpUntil > 0.0 && Now >= TouchJumpUntil)
	{
		TouchJumpUntil = -1.0;
		StopJumping();
	}
	bool bDown[FChaosImpactTouchGestures::MaxFingers] = {};
	FVector2D At[FChaosImpactTouchGestures::MaxFingers];
	for (int32 Index = 0; Index < FChaosImpactTouchGestures::MaxFingers; ++Index)
	{
		At[Index] = FVector2D::ZeroVector;
		if (bTouchForTests)
		{
			if (TouchForTests.IsValidIndex(Index) && TouchForTests[Index].X >= 0.0)
			{
				bDown[Index] = true;
				At[Index] = TouchForTests[Index];
			}
			continue;
		}
		float X = 0.0f;
		float Y = 0.0f;
		bool bPressed = false;
		PlayerController->GetInputTouchState(static_cast<ETouchIndex::Type>(ETouchIndex::Touch1 + Index), X, Y, bPressed);
		bDown[Index] = bPressed;
		At[Index] = FVector2D(X, Y);
	}
	int32 ViewX = 0;
	int32 ViewY = 0;
	PlayerController->GetViewportSize(ViewX, ViewY);
	const FVector2D View(FMath::Max(ViewX, 1), FMath::Max(ViewY, 1));
	// This player's own touch settings (左利き, はじきやすさ).
	const FChaosImpactProfile& TouchProfile = ChaosImpactSettings::GetProfile(ChaosImpactSettings::GetPlayerProfile(PlayerController));
	TouchGestures.bLeftHanded = TouchProfile.bTouchLeftHanded;
	TouchGestures.bButtons = TouchProfile.TouchStyle == 0;
	TouchGestures.bOneHand = TouchProfile.TouchStyle == 2;
	TouchGestures.Custom = ChaosImpactSettings::GetTouchLayout(ChaosImpactSettings::GetPlayerProfile(PlayerController),
		ChaosImpactSettings::GetTouchModeKey(PlayerController));
	TouchGestures.bSwapShown = CarriedBallCount >= 2 && !bBallsFused;
	TouchGestures.bFuseShown = bBallsFused || CanFuseBalls();
	TouchGestures.bAimStickShown = !TouchGestures.Custom.IsHidden(FChaosImpactTouchCustom::Aim) && !IsTouchOneHand();
	TouchGestures.bCancelShown = bIsChargingThrow && !IsTouchOneHand();
	TouchGestures.FlickScale = TouchProfile.TouchFlick <= 0 ? 1.3f : TouchProfile.TouchFlick >= 2 ? 0.75f : 1.0f;
	FChaosImpactTouchFrame Frame;
	TouchGestures.Update(bDown, At, Now, View, [this, View](const FVector2D& Point)
	{
		return ChargeWidget ? ChargeWidget->GetTouchHudHit(Point / View) : 0;
	}, Frame);
	if (IsTouchOneHand() && Frame.bQuickThrow && bOneHandSkipTap)
	{
		// 片手モード: that tap threw the ball charged by itself already.
		Frame.bQuickThrow = false;
		bOneHandSkipTap = false;
	}
	LastTouchFrame = Frame;
#if !UE_BUILD_SHIPPING
	if (Frame.bChargeStart || Frame.bQuickThrow || Frame.bJump || Frame.bDash || Frame.bTackle || Frame.bRelease || Frame.HudTap || Frame.HudHold)
	{
		UE_LOG(LogChaosImpact, Log, TEXT("Touch: charge %d quick %d release %d jump %d dash %d tackle %d hud %d/%d (view %dx%d)"),
			Frame.bChargeStart ? 1 : 0, Frame.bQuickThrow ? 1 : 0, Frame.bRelease ? 1 : 0, Frame.bJump ? 1 : 0, Frame.bDash ? 1 : 0,
			Frame.bTackle ? 1 : 0, Frame.HudTap, Frame.HudHold, ViewX, ViewY);
	}
#endif
	// The screen's ways in the world (the camera's).
	const FRotator Yaw(0.0f, CameraBoom->GetComponentRotation().Yaw, 0.0f);
	const FVector Forward = FRotationMatrix(Yaw).GetUnitAxis(EAxis::X);
	const FVector Right = FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y);
	const auto ToWorld = [&Forward, &Right](const FVector2D& Way) { return (Forward * Way.Y + Right * Way.X).GetSafeNormal2D(); };

	// 片手モード (2026-11-24, every mode): empty-handed, a ball lying ahead pulls the walk a little; a ball about to hit
	// is dodged by itself now and then.
	if (IsTouchOneHand())
	{
		Frame.Move = BendTouchMoveToBall(Frame.Move, Forward, Right);
		if (!Frame.bDash)
		{
			TryTouchAutoDodge(Now);
		}
		// (And a step in the way that a jump gets up: jumped by itself.)
		if (!Frame.bJump && Frame.Move.Size() > 0.5)
		{
			TryTouchAutoJump(ToWorld(Frame.Move), Now);
		}
	}
	if (!Frame.Move.IsNearlyZero())
	{
		DoMove(static_cast<float>(Frame.Move.X), static_cast<float>(Frame.Move.Y));
	}
	if (Frame.bDash)
	{
		// (The ダッシュ button: the way the stick points, else the way it faces.)
		const FVector DashToward = ToWorld(Frame.DashWay);
		RequestDirectionalDash(DashToward.IsNearlyZero() ? GetActorForwardVector().GetSafeNormal2D() : DashToward);
	}
	if (Frame.bJump)
	{
		Jump();
		TouchJumpUntil = Now + 0.15;
	}
	if (Frame.bTackle)
	{
		const FVector Way = ToWorld(Frame.TackleWay);
		if (!Way.IsNearlyZero())
		{
			AimDirection = Way;
			SetActorRotation(Way.Rotation());
		}
		Tackle->Request();
	}
	// やめる: the charge put away, nothing thrown.
	if (Frame.bCancel && bIsChargingThrow)
	{
		bTouchQuickRelease = false;
		RequestCancelThrow();
	}
	// The 向き stick: faced that way while it is pushed (and kept after); a throw goes that way too.
	const bool bStickAim = Frame.bAimStick;
	if (bStickAim)
	{
		bTouchAimActive = true;
		bTouchAimDragged = true;
		TouchAimWorld = ToWorld(Frame.AimStickWay);
		if (!TouchAimWorld.IsNearlyZero())
		{
			bTouchFacingHeld = true;
			TouchHeldFacing = TouchAimWorld;
		}
	}
	// The ball: a tap throws at once at whoever is near; a hold charges, aimed along the drag (else along the 向き stick,
	// else at whoever is near).
	if (Frame.bChargeStart || Frame.bCharging || Frame.bRelease)
	{
		bTouchAimActive = true;
		bTouchAimDragged = Frame.bAimByDrag || bStickAim;
		TouchAimWorld = Frame.bAimByDrag ? ToWorld(Frame.AimWay) : bStickAim ? ToWorld(Frame.AimStickWay) : GetTouchAutoAim();
	}
	if (Frame.bChargeStart && CarriedBallCount > 0 && !bIsChargingThrow)
	{
		StartChargingThrow();
	}
	if (Frame.bRelease && bIsChargingThrow)
	{
		// (A nova goes where its mark is, moved by the touch controls while it charged.)
		if (!IsChargingNova())
		{
			AimDirection = TouchAimWorld;
			if (bTouchFacingHeld && !TouchAimWorld.IsNearlyZero())
			{
				// (Facing kept: now the way it was thrown.)
				TouchHeldFacing = TouchAimWorld;
			}
		}
		ReleaseChargedThrow();
	}
	if (Frame.bQuickThrow && CarriedBallCount > 0 && !bIsChargingThrow)
	{
		TouchAimWorld = bStickAim ? ToWorld(Frame.AimStickWay) : GetTouchAutoAim();
		bTouchAimActive = true;
		AimDirection = TouchAimWorld;
		SetActorRotation(TouchAimWorld.Rotation());
		if (bTouchFacingHeld && !TouchAimWorld.IsNearlyZero())
		{
			TouchHeldFacing = TouchAimWorld;
		}
		StartChargingThrow();
		bTouchQuickRelease = bIsChargingThrow;
	}
	if (!Frame.bCharging && !Frame.bChargeStart && !bTouchQuickRelease && !bIsChargingThrow && !bStickAim)
	{
		bTouchAimActive = false;
	}
	if (Frame.bSwap)
	{
		RequestBallSwap();
	}
	if (Frame.bFuse)
	{
		RequestBallFusion();
	}
	// The HUD: the corner buttons, the ball holders (tap: swap, hold: put one down), 合体 / 解除.
	if (AChaosImpactPlayerController* Buttons = Cast<AChaosImpactPlayerController>(GetController()))
	{
		switch (Frame.HudTap)
		{
		case 1: Buttons->TogglePauseMenu(); break;
		case 2: Buttons->ToggleTrainingOverlay(); break;
		case 4: Buttons->ToggleReadyForMatch(); break;
		case 5: Buttons->ToggleSpectating(); break;
		case 6: BallForm->Toggle(); break;
		case 7:
			// 全体マップ (the key's own sound with it).
			Buttons->SetOverviewMapOpen(!Buttons->IsOverviewMapOpen());
			ChaosImpactSfx::Play2D(this, Buttons->IsOverviewMapOpen() ? EChaosImpactSfx::UiSelect : EChaosImpactSfx::UiBack);
			break;
		case 8:
			if (Buttons->CanOpenRuleCard())
			{
				Buttons->SetRuleCardOpen(!Buttons->IsRuleCardOpen());
				ChaosImpactSfx::Play2D(this, Buttons->IsRuleCardOpen() ? EChaosImpactSfx::UiOpen : EChaosImpactSfx::UiBack);
			}
			break;
		default: break;
		}
	}
	if (Frame.HudTap == 10 || Frame.HudTap == 11)
	{
		RequestBallSwap();
	}
	else if (Frame.HudTap == 13)
	{
		RequestBallFusion();
	}
	if ((Frame.HudHold == 10 || Frame.HudHold == 11) && CanDropBall())
	{
		RequestDropBall();
	}
	// (片手モード, 2026-11-24 later: throws are the 投げる button's alone, as the ボタン方式's: nothing charges by walking.)
	UpdateTouchBuzz();
	return true;
}

void AChaosImpactCharacter::UpdatePhoneOneHand(const APlayerController* PlayerController, const double Now)
{
	UChaosImpactPhonePadSubsystem::FOneHand Hand;
	if (!PlayerController || IsTouchControlled() || !UChaosImpactPhonePadSubsystem::TakeOneHand(PlayerController, Hand))
	{
		bPhoneOneHand = false;
		return;
	}
	bPhoneOneHand = true;
	// A tap's throw goes the frame after it began (as the touch one does).
	if (bPhoneQuickRelease)
	{
		bPhoneQuickRelease = false;
		if (bIsChargingThrow)
		{
			AimDirection = PhoneQuickAim;
			SetActorRotation(PhoneQuickAim.Rotation());
			ReleaseChargedThrow();
		}
	}
	// (Throws are its 投げる button's, as a pad's; a tap on 投げる the page sends as "ot": at whoever is near at once.)
	if (Hand.bTap && CarriedBallCount > 0 && !bIsChargingThrow)
	{
		// A tap: at whoever is near at once (a little ahead of where they run).
		FVector Way = AimDirection.GetSafeNormal2D();
		FindTouchTarget(Way, 3200.0f, true);
		if (Way.IsNearlyZero())
		{
			Way = GetActorForwardVector().GetSafeNormal2D();
		}
		AimDirection = Way;
		SetActorRotation(Way.Rotation());
		PhoneQuickAim = Way;
		StartChargingThrow();
		bPhoneQuickRelease = bIsChargingThrow;
	}
	TryTouchAutoDodge(Now);
	if (Hand.bThumbDown && GetCharacterMovement() && GetCharacterMovement()->GetCurrentAcceleration().Size2D() > 1.0)
	{
		TryTouchAutoJump(LastMoveDirection, Now);
	}
}

void AChaosImpactCharacter::UpdateOneHandCharge(const FChaosImpactTouchFrame& Frame, const double Now)
{
	FVector Way = FVector::ZeroVector;
	const bool bTarget = FindTouchTarget(Way, OneHandReach, true);
	if (bOneHandCharging && !bIsChargingThrow)
	{
		// (Thrown or stopped some other way.)
		bOneHandCharging = false;
	}
	// A flick (a dash) puts the charge away; so does a tap (that throws at once instead).
	if (bOneHandCharging && (Frame.bDash || Frame.bQuickThrow))
	{
		RequestCancelThrow();
		bOneHandCharging = false;
	}
	if (Frame.bOneHandLift && bOneHandCharging)
	{
		// Let go: at whoever is near (put away when nobody is).
		if (bTarget)
		{
			TouchAimWorld = Way;
			AimDirection = Way;
			bTouchAimActive = true;
			SetActorRotation(Way.Rotation());
			ReleaseChargedThrow();
		}
		else
		{
			RequestCancelThrow();
		}
		bOneHandCharging = false;
		return;
	}
	if (!Frame.bThumbDown)
	{
		if (bOneHandCharging)
		{
			// (The thumb went some other way, a lift too short to throw: put away.)
			RequestCancelThrow();
			bOneHandCharging = false;
		}
		return;
	}
	if (!bOneHandCharging && !bIsChargingThrow && !bTouchQuickRelease && CarriedBallCount > 0 && bTarget
		&& Frame.ThumbHeldSeconds >= 0.18)
	{
		TouchAimWorld = Way;
		AimDirection = Way;
		bTouchAimActive = true;
		bTouchAimDragged = false;
		StartChargingThrow();
		bOneHandCharging = bIsChargingThrow;
	}
	if (bOneHandCharging && bTarget)
	{
		// Kept on whoever is near as it charges (they turn to them while walking).
		TouchAimWorld = Way;
		AimDirection = Way;
		bTouchAimActive = true;
	}
}

bool AChaosImpactCharacter::TryTouchAutoJump(const FVector& Walk, const double Now)
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	UWorld* World = GetWorld();
	if (!World || !Movement || !Movement->IsMovingOnGround() || Walk.IsNearlyZero() || Now - TouchAutoJumpAt < 0.6 || bIsDashing
		|| Tackle->IsBusy() || bEliminated || IsMatchInputLocked())
	{
		return false;
	}
	const float Radius = GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float Half = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Feet = GetActorLocation() - FVector(0.0f, 0.0f, Half);
	// How high a jump gets them (a little under, to land on it): v^2 / 2g.
	const float Gravity = FMath::Max(FMath::Abs(World->GetGravityZ() * Movement->GravityScale), 1.0f);
	const float Reachable = FMath::Square(Movement->JumpZVelocity) / (2.0f * Gravity) * 0.85f;
	const float Step = Movement->MaxStepHeight;
	if (Reachable <= Step + 10.0f)
	{
		return false;
	}
	FCollisionQueryParams Query(SCENE_QUERY_STAT(ChaosImpactAutoJump), false, this);
	// Something in the way just ahead, over what a step walks up...
	const FVector Low = Feet + FVector(0.0f, 0.0f, Step + 8.0f);
	FHitResult Wall;
	if (!World->SweepSingleByChannel(Wall, Low, Low + Walk * (Radius + 45.0f), FQuat::Identity, ECC_Visibility,
		FCollisionShape::MakeSphere(12.0f), Query) || Wall.bStartPenetrating || Wall.ImpactNormal.Z > 0.6f
		|| FVector::DotProduct(Wall.ImpactNormal.GetSafeNormal2D(), Walk) > -0.5f)
	{
		return false;
	}
	// ...with a top within a jump, and room for them on it.
	const FVector Over = Wall.ImpactPoint + Walk * (Radius + 10.0f);
	FHitResult Top;
	if (!World->LineTraceSingleByChannel(Top, FVector(Over.X, Over.Y, Feet.Z + Reachable + 20.0f), FVector(Over.X, Over.Y, Feet.Z + Step),
		ECC_Visibility, Query) || Top.bStartPenetrating || Top.ImpactNormal.Z < 0.7f)
	{
		return false;
	}
	const float Rise = static_cast<float>(Top.ImpactPoint.Z - Feet.Z);
	if (Rise <= Step || Rise > Reachable)
	{
		return false;
	}
	if (World->OverlapAnyTestByChannel(Top.ImpactPoint + FVector(0.0f, 0.0f, Half + 6.0f), FQuat::Identity, ECC_Pawn,
		FCollisionShape::MakeCapsule(Radius * 0.9f, Half), Query))
	{
		return false;
	}
	TouchAutoJumpAt = Now;
	Jump();
	TouchJumpUntil = Now + 0.15;
	UE_LOG(LogChaosImpact, Verbose, TEXT("Touch auto jump: a step of %.0f"), Rise);
	return true;
}

bool AChaosImpactCharacter::TryTouchAutoDodge(const double Now)
{
	if (Now - TouchAutoDodgeAt < TouchAutoDodgeEvery || !CanDashNow() || !GetWorld())
	{
		return false;
	}
	const FVector Me = GetActorLocation();
	const float Radius = GetCapsuleComponent()->GetScaledCapsuleRadius();
	for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
	{
		AChaosImpactBall* Ball = *It;
		if (!Ball || Ball->IsPickup() || Ball->GetAttachParentActor() || !Ball->GetThrowingPawn() || Ball->WasThrownBy(this))
		{
			continue;
		}
		if (AChaosImpactGameState::AreTeammates(GetWorld(), Ball->GetThrowingPawn(), this))
		{
			continue;
		}
		const FVector Velocity = Ball->GetVelocity();
		const float Speed = static_cast<float>(Velocity.Size2D());
		if (Speed < 400.0f)
		{
			continue;
		}
		// Where it passes nearest, and when: in the next moment, close enough to hit.
		const FVector Rel = Me - Ball->GetActorLocation();
		const FVector Flat(Velocity.X, Velocity.Y, 0.0f);
		const float Along = static_cast<float>(FVector::DotProduct(FVector(Rel.X, Rel.Y, 0.0f), Flat) / (Speed * Speed));
		if (Along < 0.0f || Along > 0.32f || FMath::Abs(Rel.Z) > 260.0f)
		{
			continue;
		}
		const FVector Closest = FVector(Rel.X, Rel.Y, 0.0f) - Flat * Along;
		if (Closest.Size2D() > Radius + 70.0f)
		{
			continue;
		}
		// Out to the side it is already leaning to (straight on: to the right of its path).
		FVector Side = FVector::CrossProduct(FVector::UpVector, Flat.GetSafeNormal());
		if (FVector::DotProduct(Closest, Side) < 0.0f)
		{
			Side = -Side;
		}
		TouchAutoDodgeAt = Now;
		RequestDirectionalDash(Side.GetSafeNormal2D());
		UE_LOG(LogChaosImpact, Log, TEXT("Touch auto dodge: out of the way of %s"), *Ball->GetName());
		return true;
	}
	return false;
}

FVector2D AChaosImpactCharacter::BendTouchMoveToBall(const FVector2D& Move, const FVector& Forward, const FVector& Right) const
{
	if (CarriedBallCount > 0 || Move.IsNearlyZero() || !GetWorld())
	{
		return Move;
	}
	const FVector Walk = (Forward * Move.Y + Right * Move.X).GetSafeNormal2D();
	const FVector Me = GetActorLocation();
	const AChaosImpactBall* Best = nullptr;
	float BestDistance = 750.0f;
	for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
	{
		const AChaosImpactBall* Ball = *It;
		if (!Ball || !Ball->IsPickup() || Ball->IsPickupTaken() || !Ball->IsPickupAvailable())
		{
			continue;
		}
		const FVector To = Ball->GetActorLocation() - Me;
		const float Distance = static_cast<float>(To.Size2D());
		// (Ahead: within about 60 degrees of the way they walk.)
		if (Distance < BestDistance && Distance > 30.0f && FVector::DotProduct(To.GetSafeNormal2D(), Walk) > 0.5f && FMath::Abs(To.Z) < 250.0f)
		{
			Best = Ball;
			BestDistance = Distance;
		}
	}
	if (!Best)
	{
		return Move;
	}
	const FVector Toward = (Best->GetActorLocation() - Me).GetSafeNormal2D();
	const FVector Bent = FMath::Lerp(Walk, Toward, 0.45f).GetSafeNormal2D();
	const float Length = static_cast<float>(Move.Size());
	return FVector2D(FVector::DotProduct(Bent, Right), FVector::DotProduct(Bent, Forward)) * Length;
}

void AChaosImpactCharacter::TouchBuzz(const int32 Intensity, const int32 Milliseconds) const
{
#if PLATFORM_ANDROID && USE_ANDROID_JNI
	extern void AndroidThunkCpp_Vibrate(int32 Intensity, int32 Duration);
	AndroidThunkCpp_Vibrate(FMath::Clamp(Intensity, 1, 255), FMath::Max(Milliseconds, 1));
#else
	(void)Intensity;
	(void)Milliseconds;
#endif
}

void AChaosImpactCharacter::UpdateTouchBuzz()
{
	if (!IsLocallyControlled())
	{
		return;
	}
	// A hit taken: a firm buzz; a ball picked up: a light tick; the charge full: a short one.
	if (TouchBuzzHealth >= 0.0f && Health < TouchBuzzHealth - KINDA_SMALL_NUMBER)
	{
		TouchBuzz(230, 70);
	}
	else if (TouchBuzzBalls >= 0 && CarriedBallCount > TouchBuzzBalls)
	{
		TouchBuzz(120, 18);
	}
	const bool bFull = bIsChargingThrow && GetThrowChargeAlpha() >= 0.999f;
	if (bFull && !bTouchBuzzFull)
	{
		TouchBuzz(170, 28);
	}
	bTouchBuzzFull = bFull;
	TouchBuzzHealth = Health;
	TouchBuzzBalls = CarriedBallCount;
}

void AChaosImpactCharacter::ResetEasyControls()
{
	Tackle->ResetInput();
	BallForm->ResetGesture();
	BallManageGesture.Reset(); PointerDropGesture.Reset(); MoveClickGesture.Reset();
	bPointerDropActive = false; bClickMoveActive = false; bClickMoveRejected = false;
	bPointerMoveHeld = false;
	bSuppressPointerThrow = false;
	ClickMovePath.Reset(); ClickMoveWaypoint = 0;
	bWaitForThrowRelease = true;
	bMouseChargeActive = false;
	bWasMouseDownLastTick = false;
	FMemory::Memzero(BoundActionHeld);
	StopJumping();
}

bool AChaosImpactCharacter::IsShoulderViewActive() const
{
	return ShoulderCamera && ShoulderCamera->IsShoulderViewActive();
}

bool AChaosImpactCharacter::IsPointerOverGameplayUI() const
{
	return ChargeWidget && ChargeWidget->GetGameplayPointerHit() != 0;
}

bool AChaosImpactCharacter::HandleEasyPointerKey(const FKey& Key, const EInputEvent Event)
{
	AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(GetController());
	if (!PC || PC->IsUsingGamepad() || !PC->IsGameplayActive() || bMapWalker) { return false; }
	const auto Scheme = ChaosImpactSettings::GetPlayerControlScheme(PC);
	if (Scheme == EChaosImpactControlScheme::Normal) { return false; }
	const int32 Hit = ChargeWidget ? ChargeWidget->GetGameplayPointerHit() : 0;
	const bool bPress = Event == IE_Pressed || Event == IE_DoubleClick;
	if (Key == EKeys::RightMouseButton && Event == IE_Released) { bPointerMoveHeld = false; }
	if (Key == EKeys::LeftMouseButton && (Hit || bSuppressPointerThrow))
	{
		if (bPress)
		{
			bSuppressPointerThrow = true;
			if (Hit == 1) { PC->TogglePauseMenu(); }
			else if (Hit == 2) { PC->ToggleTrainingOverlay(); }
			else if (Hit == 3) { StartDash(); }
			else if (Hit == 4) { PC->ToggleReadyForMatch(); }
			else if (Hit == 5) { PC->ToggleSpectating(); }
			else if (Hit == 6) { BallForm->Toggle(); }
			else if (Hit == 11) { RequestBallSwap(); }
		}
		return true;
	}
	if (Key == EKeys::RightMouseButton && Hit)
	{
		if (bPress) { bPointerMoveHeld = false; }
		MoveClickGesture.Reset();
		if (bPress && (Hit == 10 || Hit == 11) && Hit - 10 < CarriedBallCount && CanDropBall())
		{
			if (Hit == 11) { RequestBallSwap(); }
			PointerDropGesture.Reset();
			PointerDropGesture.Update(true, GetWorld()->GetTimeSeconds());
			bPointerDropActive = true;
		}
		return true;
	}
	if (Key == EKeys::RightMouseButton && bPointerDropActive) { return true; }
	if (!ChaosImpactSettings::IsMouseOnlyScheme(Scheme)) { return false; }
	if (Key == EKeys::MouseScrollUp || Key == EKeys::MouseScrollDown)
	{
		if (bPress) { RequestBallSwap(); }
		return true;
	}
	if (Key != EKeys::RightMouseButton) { return false; }
	if (!bPress || bEliminated || bTrainingMenuFrozen || IsMatchInputLocked()) { return true; }
	FVector Point;
	if (!FindMouseAimPoint(Point)) { bClickMoveRejected = true; return true; }
	if (IsChargingNova()) { SetNovaTargetPoint(Point); return true; }
	if (IsDriving()) { return true; } // During driving the cursor steers continuously, not a movement destination.
	if (Scheme == EChaosImpactControlScheme::MouseHold)
	{
		bPointerMoveHeld = true;
		bClickMoveRejected = false;
		return true;
	}
	float MouseX = 0.0f, MouseY = 0.0f;
	PC->GetMousePosition(MouseX, MouseY);
	const FVector2D Position = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetCursorPos() : FVector2D(MouseX, MouseY);
	const bool bDouble = MoveClickGesture.Press(Position, GetWorld()->GetTimeSeconds());
	TArray<FVector> Route;
	if (!ChaosImpactClickNavigation::FindPath(this, Point, Route))
	{
		bClickMoveRejected = true; bClickMoveActive = false; ClickMovePath.Reset();
		return true;
	}
	bClickMoveRejected = false; bClickMoveActive = true;
	ClickMovePath = MoveTemp(Route); ClickMoveWaypoint = 0;
	ClickMoveGoal = ClickMovePath.Last(); ClickLastProgress = GetActorLocation(); ClickProgressAt = GetWorld()->GetTimeSeconds();
	if (bDouble && ChaosImpactSettings::GetProfile(ChaosImpactSettings::GetPlayerProfile(PC)).bMouseDoubleClickDash)
	{
		RequestDirectionalDash(Point - GetActorLocation());
	}
	return true;
}

void AChaosImpactCharacter::RequestDirectionalDash(const FVector& Direction)
{
	if (!CanDashNow() || IsChargingNova() || IsMatchInputLocked()) { return; }
	if (IsDriving()) { EndDriving(true); }
	const FVector Unit = Direction.GetSafeNormal2D();
	if (Unit.IsNearlyZero()) { return; }
	LastMoveDirection = Unit;
	if (!HasAuthority()) { ServerStartDash(Unit); }
	PerformDash(Unit);
}

void AChaosImpactCharacter::UpdateHeldMouseMovement()
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	// The controller records the consumed RMB too, so releasing outside the viewport or losing focus cancels it.
	if (!PC || !PC->IsInputKeyDown(EKeys::RightMouseButton)) { bPointerMoveHeld = false; return; }
	if (!bPointerMoveHeld || bPointerDropActive || IsPointerOverGameplayUI()
		|| IsChargingNova() || IsDriving() || IsIceFrozen()) { return; }
	FVector Point;
	if (!FindMouseAimPoint(Point)) { return; }
	const FVector Delta = Point - GetActorLocation();
	// Do not circle or jitter when the pointer is directly over the player.
	if (Delta.SizeSquared2D() <= FMath::Square(55.0f)) { return; }
	const FVector Toward = Delta.GetSafeNormal2D();
	const FRotator Yaw(0, CameraBoom->GetComponentRotation().Yaw, 0);
	const FVector Forward = FRotationMatrix(Yaw).GetUnitAxis(EAxis::X), Right = FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y);
	DoMove(FVector::DotProduct(Toward, Right), FVector::DotProduct(Toward, Forward)); // Includes the reduced-mode auto-jump.
}

void AChaosImpactCharacter::UpdateClickMovement()
{
	if (!bClickMoveActive || !ClickMovePath.IsValidIndex(ClickMoveWaypoint) || IsChargingNova() || IsDriving() || IsIceFrozen()) { return; }
	const FVector Here = GetActorLocation();
	while (ClickMovePath.IsValidIndex(ClickMoveWaypoint)
		&& FVector::Dist2D(Here, ClickMovePath[ClickMoveWaypoint]) < 48.0f) { ++ClickMoveWaypoint; }
	if (!ClickMovePath.IsValidIndex(ClickMoveWaypoint)) { bClickMoveActive = false; return; }
	const double Now = GetWorld()->GetTimeSeconds();
	if (FVector::Dist2D(Here, ClickLastProgress) > 25.0f) { ClickProgressAt = Now; ClickLastProgress = Here; }
	else if (Now - ClickProgressAt > 1.2)
	{
		// Dynamic obstruction or a changed stage: stop safely instead of endlessly pushing into a wall.
		bClickMoveActive = false; bClickMoveRejected = true; return;
	}
	const FVector Toward = (ClickMovePath[ClickMoveWaypoint] - Here).GetSafeNormal2D();
	const FRotator Yaw(0, CameraBoom->GetComponentRotation().Yaw, 0);
	const FVector Forward = FRotationMatrix(Yaw).GetUnitAxis(EAxis::X), Right = FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y);
	DoMove(FVector::DotProduct(Toward, Right), FVector::DotProduct(Toward, Forward));
	if (ClickMovePath[ClickMoveWaypoint].Z > Here.Z + 45 && GetCharacterMovement()->IsMovingOnGround()) { Jump(); }
}

void AChaosImpactCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	// Set up action bindings
	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent)) {
		// Blueprint assignments can be cleared by reparenting or recompiling. Resolve
		// the template assets here as runtime fallbacks so controls always remain usable.
		// Moving and jumping are the player's own controls now (UpdateBoundControls); only the aiming stick is here.
		UInputAction* ResolvedLookAction = LookAction;
		if (!ResolvedLookAction)
		{
			ResolvedLookAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Look.IA_Look"));
		}
		
		// Mouse aim is calculated from the cursor against the world.

		// Right-stick aiming
		if (ResolvedLookAction)
		{
			EnhancedInputComponent->BindAction(ResolvedLookAction, ETriggerEvent::Triggered, this, &AChaosImpactCharacter::AimWithStick);
			EnhancedInputComponent->BindAction(ResolvedLookAction, ETriggerEvent::Completed, this, &AChaosImpactCharacter::StopAimingWithStick);
		}
	}
	else
	{
		UE_LOG(LogChaosImpact, Error, TEXT("'%s' Failed to find an Enhanced Input component! This template is built to use the Enhanced Input system. If you intend to use the legacy system, then you will need to update this C++ file."), *GetNameSafe(this));
	}

	// Throwing, dashing, jumping, swapping, cancelling and dropping are the player's own controls (see the settings
	// screen), read every frame in UpdateBoundControls.
}

void AChaosImpactCharacter::AimWithStick(const FInputActionValue& Value)
{
	FVector2D RawAim = Value.Get<FVector2D>();
	if (const APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		if (const AChaosImpactPlayerController* InputController =
			Cast<AChaosImpactPlayerController>(PlayerController);
			InputController && !InputController->IsUsingGamepad())
		{
			StickAimInput = FVector2D::ZeroVector;
			return;
		}
		RawAim = ChaosImpactSettings::GetAimStick(PlayerController);
	}
	StickAimInput = ApplyRadialStickDeadZone(
		ConvertRawControllerAimAxes(RawAim), StickAimDeadZone);
}

FVector2D AChaosImpactCharacter::ConvertRawControllerAimAxes(const FVector2D& RawAxes)
{
	// Engine-facing controller axes use right-positive X and down-positive Y.
	// The top-down aim basis uses right-positive X and up-positive Y, so only the
	// vertical axis is inverted. Inverting X instead preserves circular handedness
	// but rotates every cardinal direction by 180 degrees (right aims left, down up).
	return FVector2D(RawAxes.X, -RawAxes.Y);
}

void AChaosImpactCharacter::StopAimingWithStick(const FInputActionValue& Value)
{
	StickAimInput = FVector2D::ZeroVector;
}

void AChaosImpactCharacter::DoMove(float Right, float Forward)
{
	const AChaosImpactPlayerController* MenuController = Cast<AChaosImpactPlayerController>(GetController());
	if (Tackle->IsBusy() || IsInBallForm() || bEliminated || bTrainingMenuFrozen || IsIceFrozen() || IsMatchInputLocked() || IsChargingNova()
		|| IsAnchorZipping() || (MenuController && !MenuController->IsGameplayActive()))
	{
		return;
	}
	if (GetController() != nullptr)
	{
		const FRotator CameraYaw(0.0f, CameraBoom->GetComponentRotation().Yaw, 0.0f);
		const FVector ForwardDirection = FRotationMatrix(CameraYaw).GetUnitAxis(EAxis::X);
		const FVector RightDirection = FRotationMatrix(CameraYaw).GetUnitAxis(EAxis::Y);

		// (スマホコントローラーの片手モード: empty-handed, bent a little toward a ball lying ahead.)
		if (bPhoneOneHand && !IsTouchControlled())
		{
			const FVector2D Bent = BendTouchMoveToBall(FVector2D(Right, Forward), ForwardDirection, RightDirection);
			Right = static_cast<float>(Bent.X);
			Forward = static_cast<float>(Bent.Y);
		}
		const FVector DesiredMoveDirection =
			(ForwardDirection * Forward + RightDirection * Right).GetClampedToMaxSize(1.0f);
		if (IsDriving())
		{
			// Steering a drive ball: the controls turn the ball, not the (rooted) thrower.
			DriveSteer = DesiredMoveDirection.Size2D() > 0.2f ? DesiredMoveDirection.GetSafeNormal2D() : FVector::ZeroVector;
			DriveSteerAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
			return;
		}
		if (!DesiredMoveDirection.IsNearlyZero())
		{
			LastMoveDirection = DesiredMoveDirection.GetSafeNormal2D();
		}

		if (!bIsDashing)
		{
			AddMovementInput(DesiredMoveDirection, 1.0f);
			if (MenuController && ChaosImpactSettings::GetPlayerControlScheme(MenuController) != EChaosImpactControlScheme::Normal
				&& GetCharacterMovement()->IsMovingOnGround() && !DesiredMoveDirection.IsNearlyZero())
			{
				// Low cover should not force a fourth action in the reduced presets.
				FCollisionObjectQueryParams Walls; Walls.AddObjectTypesToQuery(ECC_WorldStatic);
				FCollisionQueryParams Query(SCENE_QUERY_STAT(ChaosImpactEasyStep), false, this);
				const FVector Foot = GetActorLocation() - FVector::UpVector * GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
				FHitResult Low, High;
				const FVector Ahead = DesiredMoveDirection.GetSafeNormal2D() * 90.0f;
				if (GetWorld()->LineTraceSingleByObjectType(Low, Foot + FVector::UpVector * 35.0f,
					Foot + Ahead + FVector::UpVector * 35.0f, Walls, Query)
					&& FMath::Abs(Low.ImpactNormal.Z) < 0.4f
					&& !GetWorld()->LineTraceSingleByObjectType(High, Foot + FVector::UpVector * 145.0f,
						Foot + Ahead + FVector::UpVector * 145.0f, Walls, Query))
				{ Jump(); }
			}
		}
	}
}

void AChaosImpactCharacter::DoLook(float Yaw, float Pitch)
{
	if (IsShoulderViewActive()) { ShoulderCamera->AddLookDegrees(Yaw, Pitch); return; }
	StickAimInput = FVector2D(Yaw, Pitch);
}

void AChaosImpactCharacter::DoJumpStart()
{
	// signal the character to jump
	Jump();
}

void AChaosImpactCharacter::DoJumpEnd()
{
	// signal the character to stop jumping
	StopJumping();
}

float AChaosImpactCharacter::GetThrowChargeAlpha() const
{
	if (!bIsChargingThrow || !GetWorld())
	{
		return 0.0f;
	}

	return FMath::Clamp((GetWorld()->GetTimeSeconds() - ThrowChargeStartedAt) /
		FMath::Max(GetChargeSecondsFor(GetCarriedBallType(0)), UE_SMALL_NUMBER), 0.0f, 1.0f);
}

void AChaosImpactCharacter::StartChargingThrow()
{
	const AChaosImpactPlayerController* MenuController = Cast<AChaosImpactPlayerController>(GetController());
	if (MenuController && !MenuController->IsGameplayActive())
	{
		return;
	}
	// Steering a drive ball, the throw button ends it where it is (as a wall would).
	if (IsDriving())
	{
		StopDrivenBall();
		return;
	}
	if (Tackle->IsBusy() || IsInBallForm() || bEliminated || bTrainingMenuFrozen || bIsDashing || bIsChargingThrow || bThrowReleasePending
		|| CarriedBallCount <= 0 || !GetWorld() || IsEliminationPredicted() || IsIceFrozen() || IsMatchInputLocked() || IsDriving())
	{
		return;
	}

	bIsChargingThrow = true;
	ThrowChargeStartedAt = GetWorld()->GetTimeSeconds();
	if (!HasAuthority())
	{
		ServerStartCharge();
	}
	if (GetCarriedBallType(0) == EChaosImpactBallType::Nova && IsLocallyControlled())
	{
		bNovaTargetValid = false;
		NextNovaTargetSendAt = 0.0;
		UpdateNovaTargeting(0.0f);
	}
	OnThrowChargeChanged(0.0f);
	if (ChargeWidget)
	{
		ChargeWidget->SetChargeAlpha(0.0f);
		ChargeWidget->SetCharging(true);
	}
}

void AChaosImpactCharacter::StartDash()
{
	const AChaosImpactPlayerController* MenuController = Cast<AChaosImpactPlayerController>(GetController());
	if (MenuController && !MenuController->IsGameplayActive())
	{
		return;
	}
	// A dash lets go of a drive ball (it fizzles out): the way out of standing rooted.
	if (IsDriving())
	{
		EndDriving(true);
	}
	const bool bChain = CanChainDash();
	if (Tackle->IsBusy() || IsInBallForm() || !GetWorld() || bEliminated || bTrainingMenuFrozen || bDojoRooted || Stamina + UE_SMALL_NUMBER < DashCost
		|| (!bChain && (bIsDashing || GetWorld()->GetTimeSeconds() < NextDashAvailableAtSeconds)) || IsIceFrozen() || IsMatchInputLocked()
		|| IsChargingNova())
	{
		return;
	}
	// The second of a run asked for while the first still goes: it goes the moment the first ends (FinishDash).
	if (bIsDashing)
	{
		bDashQueued = true;
		return;
	}

	DashDirection = LastMoveDirection.GetSafeNormal2D();
	if (const APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		bool bStick = false;
		FVector2D Input = ChaosImpactSettings::GetMoveInput(PlayerController, bStick);
		if (bStick)
		{
			Input = ApplyRadialStickDeadZone(Input, MovementStickDeadZone);
		}
		const float ForwardInput = static_cast<float>(Input.Y);
		const float RightInput = static_cast<float>(Input.X);

		if (!FVector2D(RightInput, ForwardInput).IsNearlyZero())
		{
			const FRotator CameraYaw(0.0f, CameraBoom->GetComponentRotation().Yaw, 0.0f);
			const FVector CameraForward = FRotationMatrix(CameraYaw).GetUnitAxis(EAxis::X);
			const FVector CameraRight = FRotationMatrix(CameraYaw).GetUnitAxis(EAxis::Y);
			DashDirection = (CameraForward * ForwardInput + CameraRight * RightInput).GetSafeNormal2D();
		}
	}
	if (DashDirection.IsNearlyZero())
	{
		DashDirection = AimDirection.GetSafeNormal2D();
	}
	if (DashDirection.IsNearlyZero())
	{
		DashDirection = GetActorForwardVector().GetSafeNormal2D();
	}
	if (!HasAuthority())
	{
		ServerStartDash(DashDirection);
	}
	PerformDash(DashDirection);
}

bool AChaosImpactCharacter::CanChainDash() const
{
	return DashChain == 1 && GetWorld() && GetWorld()->GetTimeSeconds() <= DashChainUntil;
}

void AChaosImpactCharacter::PerformDash(const FVector& Direction)
{
	const bool bChain = CanChainDash();
	if (!GetWorld() || bEliminated || bTrainingMenuFrozen
		|| Stamina + UE_SMALL_NUMBER < DashCost || (!bChain && (bIsDashing || GetWorld()->GetTimeSeconds() < NextDashAvailableAtSeconds)))
	{
		return;
	}
	if (bIsDashing)
	{
		// (The second of a run reaching here while the first still goes, as a host's copy can: the first ends now.)
		FinishDash();
	}
	// Which of the run this is: the second leaves the cooldown to after it; the first opens the second for as long as a
	// cooldown would have lasted after it.
	DashChain = bChain ? 2 : 1;
	DashChainUntil = GetWorld()->GetTimeSeconds() + DashDuration + DashCooldownSeconds;
	DashDirection = Direction.GetSafeNormal2D();
	if (DashDirection.IsNearlyZero())
	{
		DashDirection = GetActorForwardVector().GetSafeNormal2D();
	}
	if (HasAuthority())
	{
		bReplicatedDashing = true;
		ReplicatedDashDirection = DashDirection;
	}

	Stamina = FMath::Clamp(Stamina - DashCost, 0.0f, MaxStamina);
	bIsDashing = true;
	DashStartLocation = GetActorLocation();
	DashElapsedSeconds = 0.0f;
	DashDistanceApplied = 0.0f;
	bWasFallingBeforeDash = GetCharacterMovement()->IsFalling();
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();

	if (bIsChargingThrow)
	{
		bIsChargingThrow = false;
		bNovaTargetValid = false;
		OnThrowChargeChanged(0.0f);
		if (ChargeWidget)
		{
			ChargeWidget->SetCharging(false);
			ChargeWidget->SetChargeAlpha(0.0f);
		}
	}

	OnDashStarted(DashDirection);
}

void AChaosImpactCharacter::PreventClientMoveCombining()
{
	// A client folds similar moves into one before sending them, and rewinds to the first move's start to do it.
	// That rewind erased every move made directly on the actor since then: a joiner in a black hole was never
	// drawn in, and a joiner's dash came up short. The host's own character never takes that path.
	if (HasAuthority() || !IsLocallyControlled())
	{
		return;
	}
	if (FNetworkPredictionData_Client_Character* ClientData = GetCharacterMovement()->GetPredictionData_Client_Character();
		ClientData && ClientData->PendingMove.IsValid())
	{
		ClientData->PendingMove->bForceNoCombine = true;
	}
}

void AChaosImpactCharacter::UpdateDash(const float DeltaSeconds)
{
	const float SafeDuration = FMath::Max(DashDuration, UE_SMALL_NUMBER);
	DashElapsedSeconds = FMath::Min(DashElapsedSeconds + DeltaSeconds, SafeDuration);
	const float DashAlpha = DashElapsedSeconds / SafeDuration;
	const float EasedAlpha = 1.0f - FMath::Pow(1.0f - DashAlpha, 3.0f);
	const float TargetDistance = DashDistance * EasedAlpha;
	const float StepDistance = FMath::Max(0.0f, TargetDistance - DashDistanceApplied);

	FHitResult DashHit;
	// A trusted remote client moves itself; the server copy only keeps the dash state and timing.
	if (!IsRemotePlayerOnServer() || !GetCharacterMovement()->bServerAcceptClientAuthoritativePosition)
	{
		AddActorWorldOffset(DashDirection * StepDistance, true, &DashHit);
		PreventClientMoveCombining();
	}
	DashDistanceApplied = TargetDistance;

	UpdateDashTrailPresentation(true);

	if (DashHit.bBlockingHit || DashElapsedSeconds >= SafeDuration)
	{
		FinishDash();
	}
}

void AChaosImpactCharacter::FinishDash()
{
	if (!bIsDashing)
	{
		return;
	}

	bIsDashing = false;
	DashEndedAtSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
#if !UE_BUILD_SHIPPING
	static const bool bDashLog = FParse::Param(FCommandLine::Get(), TEXT("CIDashLog"));
	if (bDashLog && GetPlayerState())
	{
		UE_LOG(LogChaosImpact, Log, TEXT("DashLog who=%s local=%d authority=%d distance=%.0f"),
			*GetPlayerState()->GetPlayerName(), IsLocallyControlled(), HasAuthority(),
			FVector::Dist2D(DashStartLocation, GetActorLocation()));
	}
#endif
	if (HasAuthority())
	{
		bReplicatedDashing = false;
	}
	UpdateDashTrailPresentation(false);
	DashElapsedSeconds = 0.0f;
	DashDistanceApplied = 0.0f;
	if (GetWorld())
	{
		NextDashAvailableAtSeconds = GetWorld()->GetTimeSeconds() + DashCooldownSeconds;
	}
	if (DashChain >= 2)
	{
		DashChain = 0;
	}
	GetCharacterMovement()->SetMovementMode(bWasFallingBeforeDash ? MOVE_Falling : MOVE_Walking);
	// The second of the run, asked for during the first: away now.
	if (bDashQueued)
	{
		bDashQueued = false;
		if (IsLocallyControlled())
		{
			StartDash();
		}
	}
}

UUserWidget* AChaosImpactCharacter::GetChargeWidgetForTests() const
{
	return ChargeWidget;
}

void AChaosImpactCharacter::SetEliminationPiecesFollow(const bool bFollow)
{
	for (UStaticMeshComponent* Piece : EliminationPieces)
	{
		if (!Piece)
		{
			continue;
		}
		// (Relative while they fly from the character; else left where they are, out of the moving character's updates.)
		Piece->SetUsingAbsoluteLocation(!bFollow);
		Piece->SetUsingAbsoluteRotation(!bFollow);
		Piece->SetUsingAbsoluteScale(!bFollow);
	}
}

void AChaosImpactCharacter::UpdateAimGuidePresentation(const bool bVisible)
{
	(void)bVisible;
	// Each local player's UMG layer draws only their own guide. World primitives
	// would leak into opponent and spectator cameras, so they remain disabled.
	for (UStaticMeshComponent* Piece : AimGuidePieces)
	{
		if (Piece)
		{
			Piece->SetHiddenInGame(true);
		}
	}
}

void AChaosImpactCharacter::UpdateDashTrailPresentation(const bool bVisible)
{
	// A dash shows afterimages only (UpdateDashGhosts): the old trail of thin lines stays hidden.
	for (UStaticMeshComponent* Piece : DashTrailPieces)
	{
		if (Piece)
		{
			Piece->SetHiddenInGame(true);
		}
	}
	(void)bVisible;
}

void AChaosImpactCharacter::ReleaseChargedThrow()
{
	if (!bIsChargingThrow || bEliminated)
	{
		return;
	}

	const float ChargeAlpha = GetThrowChargeAlpha();
	FeelThrowCharge = ChargeAlpha;
	// コレクション: this player's throw counted (each kind; 合体: both).
	if (CarriedBallCount > 0 && IsLocallyControlled() && IsPlayerControlled())
	{
		ChaosImpactRecords::NoteThrow(this, GetCarriedBallType(0));
		if (bBallsFused && IsFusionPairHeld())
		{
			ChaosImpactRecords::NoteThrow(this, GetCarriedBallType(1));
			ChaosImpactRecords::NoteFusionThrow(this, GetCarriedBallType(0), GetCarriedBallType(1));
		}
	}
	bIsChargingThrow = false;
	OnThrowChargeChanged(0.0f);
	if (ChargeWidget)
	{
		ChargeWidget->SetCharging(false);
		ChargeWidget->SetChargeAlpha(0.0f);
	}
	if (HasAuthority())
	{
		SpawnBall(ChargeAlpha);
	}
	else if (IsEliminationPredicted())
	{
		// This screen already reported the lethal hit; the server would refuse the throw.
	}
	else if (GetPendingPickupCount() > 0 && CarriedBallCount - GetPendingPickupCount() <= 0
		&& PendingPickupContested.Contains(true))
	{
		// The only ball in hand was snatched right by someone else: it may be theirs, so throw once it is confirmed
		// (a throw that is then taken back looks worse than one a moment late).
		bThrowAwaitingPickup = true;
		AwaitingThrowChargeAlpha = ChargeAlpha;
	}
	else
	{
		// Thrown at once, even with a pickup the server has not confirmed yet: the claim and the throw reach it
		// in order (both reliable), and waiting held every quick pickup-and-throw back by a whole round trip.
		// If the claim is refused after all, the throw is too and its preview is taken back.
		ReleaseThrowNow(ChargeAlpha);
	}
}

void AChaosImpactCharacter::ReleaseThrowNow(const float ChargeAlpha)
{
	const bool bThrowingTargetedNova = CarriedBallCount > 0
		&& GetCarriedBallType(0) == EChaosImpactBallType::Nova && bNovaTargetValid;
	// Twice: on the quick way (lost now and then) and the reliable one (resent, late, when lost). The host takes the first.
	ThrowSequenceSent = ThrowSequenceSent == 255 ? 1 : ThrowSequenceSent + 1;
	// A barrier goes where this screen's preview showed it: its floor rides along in the nova target's place.
	FVector_NetQuantize SentTarget = NovaTargetLocation;
	bool bSentTarget = bThrowingTargetedNova;
	if (!bThrowingTargetedNova && CarriedBallCount > 0 && GetCarriedBallType(0) == EChaosImpactBallType::Barrier)
	{
		FVector Floor = FVector::ZeroVector, Heading = FVector::ForwardVector;
		if (PredictBarrierPlacement(ChargeAlpha, Floor, Heading))
		{
			SentTarget = Floor;
			bSentTarget = true;
		}
	}
	// 合体: both balls go as one (and both leave the hands: -5 in the queue takes two).
	const bool bFusedThrow = bBallsFused && IsFusionPairHeld();
	ServerReleaseThrowEarly(ChargeAlpha, AimDirection, GetActorLocation(), SentTarget, bSentTarget, ThrowSequenceSent,
		static_cast<uint8>(FMath::Clamp(CarriedBallCount, 0, 255)), static_cast<uint8>(GetCarriedBallType(0)), bFusedThrow);
	ServerReleaseThrow(ChargeAlpha, AimDirection, GetActorLocation(), SentTarget, bSentTarget, ThrowSequenceSent, bFusedThrow);
	LogLagProbe(TEXT("press"));
	PendingBallActions.Add(bFusedThrow ? -5 : -1);
	if (BallForm->GetHeldBall(0) || BallForm->GetHeldBall(1))
	{
		// A teammate is a replicated actor, never a disposable client-side throw preview.
		// Leave its attachment, inventory slot and release cue under server authority.
		RefreshPredictedBallCount();
		return;
	}
	// Throw on this screen immediately with a cosmetic ball. The server trims its release delay
	// by this player's ping, and its ball takes over from the cosmetic one when it arrives.
	SpawnBall(ChargeAlpha);
	RefreshPredictedBallCount();
}

void AChaosImpactCharacter::UpdateAim(float DeltaSeconds)
{
	// Other players' characters take their rotation from replicated movement.
	if (GetLocalRole() == ROLE_SimulatedProxy)
	{
		return;
	}
	FVector DesiredDirection = AimDirection;
	bool bMouseAimed = false;
	const APlayerController* LocalPlayer = Cast<APlayerController>(GetController());
	// The way this player moves is where they aim and throw: the pads' simple style, and 移動方向に投げる (any device).
	const bool bSimplePad = LocalPlayer && IsLocallyControlled()
		&& ((ChaosImpactSettings::GetPlayerDevice(LocalPlayer) != EChaosImpactDevice::KeyboardMouse
			&& ChaosImpactSettings::GetPlayerControlScheme(LocalPlayer) == EChaosImpactControlScheme::Simple)
			|| ChaosImpactSettings::IsThrowToMoveOn(LocalPlayer));
	if (IsLocallyControlled() && !bDevAutoInput && !IsChargingNova())
	{
		// Read the right stick itself every frame. The look action's trigger state can report the stick as
		// released in parts of its range, and one round dead zone here treats every direction the same.
		if (const AChaosImpactPlayerController* PadController = Cast<AChaosImpactPlayerController>(GetController());
			PadController && PadController->IsUsingGamepad())
		{
			StickAimInput = ApplyRadialStickDeadZone(ConvertRawControllerAimAxes(
				ChaosImpactSettings::GetAimStick(PadController)), StickAimDeadZone);
		}
	}
	if (!IsLocallyControlled())
	{
		// Server copy of a remote player: aim arrives through ServerUpdateAim.
	}
	else if (bDevAutoInput)
	{
		// Development auto-play sets AimDirection itself.
	}
	else if (IsChargingNova() && bNovaTargetValid)
	{
		// Nova targeting belongs to movement input; mouse/right-stick aim must not pull it away.
		DesiredDirection = (FVector(NovaTargetLocation) - GetActorLocation()).GetSafeNormal2D();
	}
	else if (IsShoulderViewActive())
	{
		// Flat, toward what the crosshair is on (the pitch is visual only: flight is the same as every view). The
		// camera's own assist already brought the crosshair there, so the charge magnet keeps out of it.
		DesiredDirection = ShoulderCamera->GetThrowAimDirection(GetActorLocation());
		bMouseAimed = true;
	}
	else if (bTouchAimActive && IsTouchControlled())
	{
		// スマホ版: along the right thumb's drag, else at whoever is near.
		DesiredDirection = TouchAimWorld;
	}
	else if (IsTouchControlled() && !bSimplePad)
	{
		// スマホ版, nothing aimed: the way the 向き stick left them (kept after it is let go), else the way they walk.
		// (Never the pointer: on a phone that is only wherever a finger last touched.)
		if (bTouchFacingHeld)
		{
			DesiredDirection = TouchHeldFacing;
		}
		else if (GetVelocity().Size2D() > 30.0f && !LastMoveDirection.IsNearlyZero())
		{
			DesiredDirection = LastMoveDirection.GetSafeNormal2D();
		}
	}
	else if (bSimplePad)
	{
		bool bStick = false;
		const FVector2D Move = ApplyRadialStickDeadZone(ChaosImpactSettings::GetMoveInput(LocalPlayer, bStick), MovementStickDeadZone);
		const FRotator Yaw(0.0f, CameraBoom->GetComponentRotation().Yaw, 0.0f);
		const FVector Raw = Move.IsNearlyZero() ? LastMoveDirection.GetSafeNormal2D()
			: (FRotationMatrix(Yaw).GetUnitAxis(EAxis::X) * Move.Y + FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y) * Move.X).GetSafeNormal2D();
		DesiredDirection = ChaosImpactSettings::IsAimAssistOn(LocalPlayer) ? ApplyControllerAimAssist(Raw) : Raw;
	}
	else if (!StickAimInput.IsNearlyZero())
	{
		const FRotator CameraYaw(0.0f, CameraBoom->GetComponentRotation().Yaw, 0.0f);
		const FVector CameraForward = FRotationMatrix(CameraYaw).GetUnitAxis(EAxis::X);
		const FVector CameraRight = FRotationMatrix(CameraYaw).GetUnitAxis(EAxis::Y);
		const FVector RawStickDirection =
			(CameraForward * StickAimInput.Y + CameraRight * StickAimInput.X).GetSafeNormal2D();
		// While charging, the charge magnet below takes the place of the stick's own assist.
		DesiredDirection = bIsChargingThrow || !ChaosImpactSettings::IsAimAssistOn(Cast<APlayerController>(GetController()))
			? RawStickDirection : ApplyControllerAimAssist(RawStickDirection);
	}
	else
	{
		FVector MouseAimDirection;
		if (FindMouseAimDirection(MouseAimDirection))
		{
			DesiredDirection = MouseAimDirection;
			bMouseAimed = true;
		}
	}
	// The charge magnet helps a stick find its target; a mouse points exactly, and the arrow must stay on the cursor.
	if (bTouchAimActive && bTouchAimDragged && IsTouchControlled())
	{
		bMouseAimed = true;
	}
	if (bIsChargingThrow && !bMouseAimed && !IsChargingNova() && IsLocallyControlled() && !bDevAutoInput
		&& Cast<APlayerController>(GetController())
		&& ChaosImpactSettings::IsAimAssistOn(Cast<APlayerController>(GetController())))
	{
		DesiredDirection = ApplyChargeAimMagnet(DesiredDirection);
	}

	if (IsDriving())
	{
		// Steering a drive ball, the thrower turns to watch it, guiding it with an outstretched arm.
		if (const AChaosImpactBall* Guided = DrivenBall.Get())
		{
			const FVector Toward = (Guided->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
			if (!Toward.IsNearlyZero())
			{
				DesiredDirection = Toward;
			}
		}
	}
	if (!DesiredDirection.IsNearlyZero())
	{
		AimDirection = DesiredDirection;
		const FRotator TargetRotation = AimDirection.Rotation();
		// Turning to aim slows into the new facing instead of swinging round at a fixed rate.
		const FRotator SmoothRotation = FMath::RInterpTo(
			GetActorRotation(), TargetRotation, DeltaSeconds, 18.0f);
		SetActorRotation(FRotator(0.0f, SmoothRotation.Yaw, 0.0f));
	}

	if (!HasAuthority() && IsLocallyControlled() && GetWorld())
	{
		const double Now = FPlatformTime::Seconds();
		if (Now >= NextAimSendAt && FVector::DotProduct(LastSentAim, AimDirection) < 0.9995f)
		{
			ServerUpdateAim(AimDirection);
			LastSentAim = AimDirection;
			NextAimSendAt = Now + 1.0 / 30.0;
		}
	}
}

bool AChaosImpactCharacter::FindAimAssistTarget(const FVector& Direction, const float AngleDegrees, FVector& OutToward,
	float& OutDot) const
{
	if (!GetWorld() || Direction.IsNearlyZero())
	{
		return false;
	}
	const FVector Origin = GetActorLocation();
	const float MinimumDot = FMath::Cos(FMath::DegreesToRadians(AngleDegrees));
	// How long a throw now takes to get there, to meet a runner where they will be.
	const AChaosImpactPlayerController* PlayerController = Cast<AChaosImpactPlayerController>(GetController());
	const bool bArc = !PlayerController || PlayerController->GetBallFlightMode() == EChaosImpactBallFlightMode::Arc;
	const float ThrowSpeed = FMath::Max(GetThrowSpeedForCharge(bIsChargingThrow ? GetThrowChargeAlpha() : 1.0f, bArc), 1.0f);
	float BestScore = -TNumericLimits<float>::Max();
	bool bFound = false;
	auto Consider = [&](const AActor* Candidate, const FVector& Velocity)
	{
		const FVector Offset = Candidate->GetActorLocation() - Origin;
		const float Distance = static_cast<float>(Offset.Size2D());
		if (Distance <= UE_SMALL_NUMBER || Distance > ControllerAimAssistDistance)
		{
			return;
		}
		const float Dot = static_cast<float>(FVector::DotProduct(Direction, Offset.GetSafeNormal2D()));
		if (Dot < MinimumDot)
		{
			return;
		}
		// Nearest the aim wins; nearness only breaks near ties, so someone far off in the aim is still chosen.
		const float Score = Dot + (1.0f - Distance / ControllerAimAssistDistance) * 0.02f;
		if (Score <= BestScore)
		{
			return;
		}
		const float Flight = FMath::Min(ThrowReleaseDelaySeconds + Distance / ThrowSpeed, 1.2f);
		const FVector Lead = FVector(Velocity.X, Velocity.Y, 0.0f).GetClampedToMaxSize(1200.0f) * Flight;
		const FVector Toward = (Offset + Lead).GetSafeNormal2D();
		if (Toward.IsNearlyZero())
		{
			return;
		}
		BestScore = Score;
		OutToward = Toward;
		OutDot = Dot;
		bFound = true;
	};
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		if (*It != this && !It->IsEliminated() && !It->IsHidden() && !AChaosImpactGameState::AreTeammates(GetWorld(), this, *It))
		{
			Consider(*It, It->GetVelocity());
		}
	}
	for (TActorIterator<AChaosImpactTrainingTarget> It(GetWorld()); It; ++It)
	{
		if (!It->IsDefeated() && !It->IsHidden())
		{
			Consider(*It, FVector::ZeroVector);
		}
	}
	return bFound;
}

FVector AChaosImpactCharacter::ApplyControllerAimAssist(const FVector& RawDirection) const
{
	FVector Toward;
	float Dot = 1.0f;
	if (ControllerAimAssistStrength <= 0.0f || !FindAimAssistTarget(RawDirection, ControllerAimAssistAngleDegrees, Toward, Dot))
	{
		return RawDirection;
	}
	return FMath::Lerp(RawDirection, Toward, FMath::Clamp(ControllerAimAssistStrength, 0.0f, 1.0f)).GetSafeNormal2D();
}

FVector AChaosImpactCharacter::ApplyChargeAimMagnet(const FVector& Direction) const
{
	if (!GetWorld() || Direction.IsNearlyZero())
	{
		return Direction;
	}
	const float Charged = GetWorld()->GetTimeSeconds() - ThrowChargeStartedAt;
	const float Strength = FMath::Lerp(ChargeAimMagnetStartStrength, ChargeAimMagnetHoldStrength,
		FMath::Clamp(Charged / ChargeAimMagnetEaseSeconds, 0.0f, 1.0f));
	FVector Toward;
	float Dot = 1.0f;
	if (Strength <= 0.0f || !FindAimAssistTarget(Direction, ChargeAimMagnetAngleDegrees, Toward, Dot))
	{
		return Direction;
	}
	// Fades out toward the edge of the angle, so aiming away lets go smoothly instead of snapping free.
	const float MinimumDot = FMath::Cos(FMath::DegreesToRadians(ChargeAimMagnetAngleDegrees));
	const float EdgeFade = FMath::Clamp((Dot - MinimumDot) / FMath::Max(1.0f - MinimumDot, UE_SMALL_NUMBER) * 3.0f, 0.0f, 1.0f);
	return FMath::Lerp(Direction, Toward, Strength * EdgeFade).GetSafeNormal2D();
}

bool AChaosImpactCharacter::DeprojectMouseRay(FVector& OutOrigin, FVector& OutDirection) const
{
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		return false;
	}
	if (const AChaosImpactPlayerController* MenuController =
		Cast<AChaosImpactPlayerController>(PlayerController);
		MenuController && MenuController->IsUsingGamepad())
	{
		return false;
	}
	const UGameViewportClient* ViewportClient = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	const TSharedPtr<SViewport> ViewportWidget = ViewportClient ? ViewportClient->GetGameViewportWidget() : nullptr;
	if (!FSlateApplication::IsInitialized() || !ViewportWidget.IsValid())
	{
		return PlayerController->DeprojectMousePositionToWorld(OutOrigin, OutDirection);
	}
	// The absolute pointer the painted reticle is drawn at, mapped onto the viewport's own pixels by the viewport
	// widget's place on the desktop: right in a window, at any DPI and render size. (The viewport's cached mouse
	// position stops following the mouse while a HUD widget takes the moves, and lags a frame after capture.)
	const FGeometry& Geometry = ViewportWidget->GetTickSpaceGeometry();
	const FVector2D AbsoluteSize = Geometry.GetAbsoluteSize();
	FVector2D ViewportSize;
	ViewportClient->GetViewportSize(ViewportSize);
	if (AbsoluteSize.X < 1.0 || AbsoluteSize.Y < 1.0 || ViewportSize.X < 1.0 || ViewportSize.Y < 1.0) { return false; }
	const FVector2D Pixels = (FSlateApplication::Get().GetCursorPos() - Geometry.GetAbsolutePosition()) / AbsoluteSize * ViewportSize;
	if (Pixels.X < 0.0 || Pixels.Y < 0.0 || Pixels.X > ViewportSize.X || Pixels.Y > ViewportSize.Y) { return false; }
	return PlayerController->DeprojectScreenPositionToWorld(Pixels.X, Pixels.Y, OutOrigin, OutDirection);
}

bool AChaosImpactCharacter::FindMouseAimDirection(FVector& OutDirection) const
{
	FVector RayOrigin;
	FVector RayDirection;
	if (!DeprojectMouseRay(RayOrigin, RayDirection)) { return false; }
	// The arrow lies flat at AimGuideHeight over the character, so the cursor's point in that same plane is the one
	// it has to point at. Whatever the cursor happens to be over (a step, a wall, an enemy's head) lies nearer or
	// farther along the ray, and aiming there turned the arrow and the throw away from the cursor.
	const float PlaneZ = GetActorLocation().Z + AimGuideHeight;
	const float Distance = FMath::IsNearlyZero(RayDirection.Z) ? -1.0f : (PlaneZ - RayOrigin.Z) / RayDirection.Z;
	if (Distance <= 0.0f)
	{
		// A view from below the plane (never in play): the point under the cursor instead.
		FVector Point;
		if (!FindMouseAimPoint(Point)) { return false; }
		OutDirection = (Point - GetActorLocation()).GetSafeNormal2D();
		return !OutDirection.IsNearlyZero();
	}
	OutDirection = (RayOrigin + RayDirection * Distance - GetActorLocation()).GetSafeNormal2D();
	return !OutDirection.IsNearlyZero();
}

bool AChaosImpactCharacter::FindMouseAimPoint(FVector& OutAimPoint) const
{
	FVector RayOrigin;
	FVector RayDirection;
	if (!DeprojectMouseRay(RayOrigin, RayDirection)) { return false; }
	FHitResult CursorHit;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(ChaosImpactMouseAim), false, this);
	if (GetWorld()->LineTraceSingleByChannel(CursorHit, RayOrigin, RayOrigin + RayDirection * 100000.0f,
		ECC_Visibility, Query))
	{
		OutAimPoint = CursorHit.ImpactPoint;
		return true;
	}

	const float Denominator = RayDirection.Z;
	if (FMath::IsNearlyZero(Denominator))
	{
		return false;
	}

	const float Distance = (GetActorLocation().Z - RayOrigin.Z) / Denominator;
	if (Distance <= 0.0f)
	{
		return false;
	}

	OutAimPoint = RayOrigin + RayDirection * Distance;
	return true;
}

void AChaosImpactCharacter::GetNovaStageView(FVector& OutCenter, FVector2D& OutHalfExtent) const
{
	OutCenter = FVector(0.0f, 0.0f, GetActorLocation().Z);
	OutHalfExtent = FVector2D(3800.0f, 2600.0f);
	if (!GetWorld())
	{
		return;
	}

	if (const AChaosImpactGameState* Match = GetWorld()->GetGameState<AChaosImpactGameState>();
		Match && Match->bVersusMatch)
	{
		OutCenter = FVector(Match->StageCenter);
		float HalfExtent = FMath::Max(Match->StageHalfExtent, 500.0f);
		// バトルロイヤル: the field is too wide to take in at once; the view keeps to the area still in play (a stage's
		// size at least).
		if (Match->IsBattleRoyale() && HalfExtent > 4000.0f)
		{
			for (TActorIterator<AChaosImpactSuddenDeathZone> It(GetWorld()); It; ++It)
			{
				if (It->IsRoyale())
				{
					HalfExtent = FMath::Clamp(It->GetRadius(), 3600.0f, HalfExtent);
					OutCenter = It->GetCenter();
					break;
				}
			}
		}
		OutHalfExtent = FVector2D(HalfExtent, HalfExtent);
		return;
	}

	for (TActorIterator<AChaosImpactTrainingArena> It(GetWorld()); It; ++It)
	{
		if (!It->IsHidden())
		{
			OutCenter = It->GetCenter();
			OutHalfExtent = It->GetPlayableHalfExtent();
			return;
		}
	}
}

bool AChaosImpactCharacter::ResolveNovaTargetPoint(const FVector& Candidate, FVector& OutTarget) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	FVector StageCenter;
	FVector2D HalfExtent;
	GetNovaStageView(StageCenter, HalfExtent);
	constexpr float EdgeInset = 90.0f;
	const float LimitX = FMath::Max(HalfExtent.X - EdgeInset, 10.0f);
	const float LimitY = FMath::Max(HalfExtent.Y - EdgeInset, 10.0f);
	const FVector Clamped(
		FMath::Clamp(Candidate.X, StageCenter.X - LimitX, StageCenter.X + LimitX),
		FMath::Clamp(Candidate.Y, StageCenter.Y - LimitY, StageCenter.Y + LimitY), StageCenter.Z);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(ChaosImpactNovaTarget), false, this);
	FHitResult Ground;
	if (!World->LineTraceSingleByObjectType(Ground, Clamped + FVector(0.0f, 0.0f, 6000.0f),
		Clamped - FVector(0.0f, 0.0f, 6000.0f), FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return false;
	}
	OutTarget = Ground.ImpactPoint;
	return true;
}

bool AChaosImpactCharacter::SetNovaTargetPoint(const FVector& WorldPoint)
{
	FVector Resolved;
	if (!ResolveNovaTargetPoint(WorldPoint, Resolved))
	{
		return false;
	}
	NovaTargetLocation = Resolved;
	bNovaTargetValid = true;
	const FVector Toward = (Resolved - GetActorLocation()).GetSafeNormal2D();
	if (!Toward.IsNearlyZero())
	{
		AimDirection = Toward;
	}
	return true;
}

void AChaosImpactCharacter::UpdateNovaTargeting(const float DeltaSeconds)
{
	if (!IsLocallyControlled() || bDevAutoInput || !IsChargingNova() || !GetWorld())
	{
		return;
	}

	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!bNovaTargetValid)
	{
		FVector StageCenter;
		FVector2D HalfExtent;
		GetNovaStageView(StageCenter, HalfExtent);
		const float InitialDistance = FMath::Min(FMath::Max(HalfExtent.X, HalfExtent.Y) * 0.55f, 2400.0f);
		SetNovaTargetPoint(GetActorLocation() + AimDirection.GetSafeNormal2D() * InitialDistance);
		// Simple controller: begin at the closest opponent in front; the left stick can still adjust it.
		if (PlayerController && ChaosImpactSettings::GetPlayerControlScheme(PlayerController) == EChaosImpactControlScheme::Simple
			&& ChaosImpactSettings::GetPlayerDevice(PlayerController) != EChaosImpactDevice::KeyboardMouse)
		{
			float Best = ControllerAimAssistDistance;
			for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
			{
				const FVector Offset = It->GetActorLocation() - GetActorLocation();
				const float Distance = Offset.Size2D();
				if (*It != this && !It->IsEliminated() && !AChaosImpactGameState::AreTeammates(GetWorld(), this, *It)
					&& Distance < Best && FVector::DotProduct(Offset.GetSafeNormal2D(), AimDirection) > 0.8f)
				{ Best = Distance; SetNovaTargetPoint(It->GetActorLocation()); }
			}
		}
	}

	FVector2D CursorInput = FVector2D::ZeroVector;
	if (PlayerController)
	{
		if (ChaosImpactSettings::GetPlayerDevice(PlayerController) == EChaosImpactDevice::KeyboardMouse
			&& ChaosImpactSettings::GetPlayerControlScheme(PlayerController) != EChaosImpactControlScheme::Normal)
		{
			FVector Point;
			if (FindMouseAimPoint(Point) && !IsPointerOverGameplayUI()) { SetNovaTargetPoint(Point); }
		}
		// The movement controls the player has set (keys, or the movement stick and any set buttons).
		bool bStick = false;
		CursorInput = ChaosImpactSettings::GetPlayerDevice(PlayerController) == EChaosImpactDevice::KeyboardMouse
			&& ChaosImpactSettings::GetPlayerControlScheme(PlayerController) != EChaosImpactControlScheme::Normal
			? FVector2D::ZeroVector : ChaosImpactSettings::GetMoveInput(PlayerController, bStick);
		CursorInput = bStick ? ApplyRadialStickDeadZone(CursorInput, MovementStickDeadZone)
			: CursorInput.GetClampedToMaxSize(1.0f);
	}
	if (IsTouchControlled())
	{
		// スマホ版: the touch controls move the mark: the 向き stick, else a drag from 投げる, else the movement stick.
		const FChaosImpactTouchFrame& Touch = LastTouchFrame;
		CursorInput = Touch.bAimStick ? Touch.AimStickWay : Touch.bAimByDrag ? Touch.AimWay : Touch.Move;
		CursorInput = CursorInput.GetClampedToMaxSize(1.0f);
	}
	if (bNovaTargetValid && !CursorInput.IsNearlyZero() && DeltaSeconds > 0.0f)
	{
		const FRotator CameraYaw(0.0f, GetTopDownCameraRotation().Yaw, 0.0f);
		const FVector CameraForward = FRotationMatrix(CameraYaw).GetUnitAxis(EAxis::X);
		const FVector CameraRight = FRotationMatrix(CameraYaw).GetUnitAxis(EAxis::Y);
		const FVector CursorVelocity = CameraForward * CursorInput.Y + CameraRight * CursorInput.X;
		SetNovaTargetPoint(FVector(NovaTargetLocation) + CursorVelocity * NovaTargetCursorSpeed * DeltaSeconds);
	}

	if (bNovaTargetValid)
	{
		const FVector Toward = (FVector(NovaTargetLocation) - GetActorLocation()).GetSafeNormal2D();
		if (!Toward.IsNearlyZero())
		{
			AimDirection = Toward;
			const FRotator Smooth = FMath::RInterpTo(GetActorRotation(), Toward.Rotation(), DeltaSeconds, 18.0f);
			SetActorRotation(FRotator(0.0f, Smooth.Yaw, 0.0f));
		}
	}

	const double Now = FPlatformTime::Seconds();
	if (bNovaTargetValid && Now >= NextNovaTargetSendAt)
	{
		if (HasAuthority())
		{
			ForceNetUpdate();
		}
		else
		{
			ServerUpdateNovaTarget(NovaTargetLocation);
		}
		// Keep a stationary cursor alive too: the first unreliable packet may race the reliable charge start.
		NextNovaTargetSendAt = Now + 1.0 / 15.0;
	}
}

bool AChaosImpactCharacter::SpawnBall(const float ChargeAlpha)
{
	if (!GetWorld() || !BallClass || AimDirection.IsNearlyZero() || CarriedBallCount <= 0
		|| bThrowReleasePending)
	{
		return false;
	}

	const FVector SpawnLocation = GetActorLocation()
		+ AimDirection * ThrowSocketOffset.X
		+ GetActorRightVector() * ThrowSocketOffset.Y
		+ FVector::UpVector * ThrowSocketOffset.Z;
	const FTransform SpawnTransform(AimDirection.Rotation(), SpawnLocation);
	// An online client spawns a purely cosmetic local ball; only the server's ball has gameplay effect.
	const bool bCosmeticPrediction = !HasAuthority();
	AChaosImpactBall* Ball = BallForm->GetHeldBall(0);
	const bool bBuddy = Ball != nullptr;
	// 合体ボール: slot 0 flies (put in front as they were joined), slot 1 rides along; both leave the hands.
	const bool bFusedThrow = bBallsFused && !bBuddy && IsFusionPairHeld();
	if (!Ball) { Ball = GetWorld()->SpawnActorDeferred<AChaosImpactBall>(BallClass, SpawnTransform,
		this, this, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn); }
	if (Ball && !bBuddy)
	{
		Ball->SetCosmeticPrediction(bCosmeticPrediction);
		// Slot 0 (the right hand) is thrown first, at whatever size a snowball has grown to. 合体: the one of the two that
		// flies best flies, the other rides along (a snowball, rolled in front however it flies, gives it its size).
		const EChaosImpactBallType Thrown = bFusedThrow
			? ChaosImpactFusion::PickPrimary(GetCarriedBallType(0), GetCarriedBallType(1)) : GetCarriedBallType(0);
		Ball->SetBallType(Thrown);
		if (bFusedThrow)
		{
			const EChaosImpactBallType Along = ChaosImpactFusion::PickSecondary(GetCarriedBallType(0), GetCarriedBallType(1));
			Ball->SetFusedType(Along);
			// A ノヴァ riding along: as big as the throw was charged (its hits and its blast are a nova's).
			FusedNovaScale = Along == EChaosImpactBallType::Nova && Thrown != EChaosImpactBallType::Nova
				? ChaosImpactBallTypes::GetNovaScale(ChargeAlpha) : 0.0f;
			Ball->SetFusionPower(FusedNovaScale);
			UE_LOG(LogChaosImpact, Log, TEXT("%s threw a fused ball: %s with %s (%s)"), *GetName(),
				ChaosImpactBallTypes::GetInternalName(Thrown), ChaosImpactBallTypes::GetInternalName(Along),
				*ChaosImpactFusion::GetFusionName(Thrown, Along));
		}
		if (GetCarriedBallType(0) == EChaosImpactBallType::Snow)
		{
			const float Size = ChaosImpactBallTypes::GetSnowScale(GetSnowGrowth(0));
			// (大雪玉, 超スノー: big from the start, and bigger still as it grows.)
			const bool bSuperSnow = bFusedThrow && GetCarriedBallType(1) == EChaosImpactBallType::Snow;
			Ball->SetSnowScale(bSuperSnow ? FMath::Clamp(Size * 1.35f, 1.6f, 2.6f)
				: bFusedThrow ? FMath::Clamp(Size, 1.0f, AChaosImpactBall::FusionSnowCap) : Size);
		}
		else if (GetCarriedBallType(0) == EChaosImpactBallType::Nova)
		{
			// Its blast as far-reaching as it was charged (the ball itself stays small).
			// (超新星, 超ノヴァ: half as big again.)
			const bool bSuperNova = bFusedThrow && GetCarriedBallType(1) == EChaosImpactBallType::Nova;
			Ball->SetSnowScale(ChaosImpactBallTypes::GetNovaScale(ChargeAlpha) * (bSuperNova ? 1.5f : 1.0f));
			// The thrower's camera stays out while it flies and bursts.
			NovaCameraHoldUntil = GetWorld()->GetTimeSeconds() + 2.8;
		}
		Ball->FinishSpawning(SpawnTransform);
	}
	if (IsValid(Ball))
	{
		float HorizontalThrowSpeed = 0.0f;
		float ArcUpwardSpeed = 0.0f;
		EChaosImpactBallFlightMode UsedFlightMode = EChaosImpactBallFlightMode::Arc;
		bool bOverhead = false;
		GetThrowFlight(ChargeAlpha, Ball->GetBallType(), Ball->GetSnowScale(), HorizontalThrowSpeed, ArcUpwardSpeed,
			UsedFlightMode, bOverhead);
		PendingThrowDirection = AimDirection.GetSafeNormal2D();
		PendingThrowSpeed = HorizontalThrowSpeed;
		PendingThrowFlightMode = UsedFlightMode;
		PendingThrowArcUpwardSpeed = ArcUpwardSpeed;
		bPendingNovaTarget = Ball->GetBallType() == EChaosImpactBallType::Nova && bNovaTargetValid;
		PendingNovaTarget = bPendingNovaTarget ? FVector(NovaTargetLocation) : FVector::ZeroVector;
		if (Ball->GetBallType() == EChaosImpactBallType::Nova && !bPendingNovaTarget)
		{
			// No spot picked (a CPU's): it comes down where its landing was shown.
			float Unused = 0.0f;
			bPendingNovaTarget = PredictThrowLanding(ChargeAlpha, PendingNovaTarget, Unused);
		}
		if (Ball->GetBallType() == EChaosImpactBallType::Barrier)
		{
			// Its wall goes where the preview showed: this copy's own (a CPU, the host's players), or a guest's from its
			// own screen (unless that is nowhere this copy could throw it).
			FVector Floor = FVector::ZeroVector, Heading = FVector::ForwardVector;
			const bool bOwn = PredictBarrierPlacement(ChargeAlpha, Floor, Heading);
			const bool bClient = bPendingBarrierClientFloor && (bOwn ? FVector::Dist(PendingBarrierClientFloor, Floor) < 450.0f
				: FVector::Dist2D(PendingBarrierClientFloor, GetActorLocation()) < 2600.0f);
			if (bClient)
			{
				Floor = PendingBarrierClientFloor;
			}
			if (bOwn || bClient)
			{
				Ball->SetGadgetPlan(Floor, PendingThrowDirection);
			}
		}
		bPendingBarrierClientFloor = false;
		PendingThrowBall = Ball;
		bThrowReleasePending = true;
		USceneComponent* ModelCarryParent=nullptr; FName ModelCarrySocket; FVector ModelCarryOffset;
		if (ToonCharacter && ToonCharacter->GetModelCarryAttachment(ModelCarryParent,ModelCarrySocket,ModelCarryOffset))
		{
			// Floating fingertips and Nicola's feet retain their own visible attachment until release.
			Ball->PrepareForAnimatedThrow(ModelCarryParent,ModelCarrySocket,ModelCarryOffset,FRotator::ZeroRotator);
		}
		else if (ToonCharacter && ToonCharacter->HasAuthoredAnimations())
		{
			Ball->PrepareForAnimatedThrow(ToonCharacter->GetAuthoredMesh(), NAME_None,
				FVector::ZeroVector, FRotator::ZeroRotator);
			FVector Fin;
			if (ToonCharacter->GetPalmLocation(true, Fin)) { Ball->SetActorLocation(Fin); }
		}
		else if (bOverhead)
		{
			Ball->PrepareForAnimatedThrow(GetRootComponent(), NAME_None,
				GetOverheadHoldOffset(Ball->GetBallType(), Ball->GetSnowScale()), FRotator::ZeroRotator);
		}
		else if (Ball->GetBallType() == EChaosImpactBallType::Drive)
		{
			// Pushed straight out from between the cupped hands, where it was held.
			Ball->PrepareForAnimatedThrow(GetRootComponent(), NAME_None, DriveHoldOffset, FRotator::ZeroRotator);
		}
		else
		{
			Ball->PrepareForAnimatedThrow(GetMesh(), TEXT("hand_r"),
				HeldBallRelativeLocation, HeldBallRelativeRotation);
		}
		PopCarriedBall();
		if (bFusedThrow)
		{
			PopCarriedBall();
			SetBallsFused(false, true);
		}
		bNovaTargetValid = false;
		UpdateBallPresentation();
		// The spawned projectile itself replaces the cosmetic hand ball until the cue.
		HeldBallMesh->SetVisibility(false, true);
		LeftHeldBallMesh->SetVisibility(false, true);
		if (bCosmeticPrediction)
		{
			PlayThrowAnimation();
			bPredictedThrowAnimation = true;
			PredictedThrowBall = Ball;
			PredictedThrowSpawnedAt = GetWorld()->GetTimeSeconds();
		}
		else if (GetNetMode() == NM_Standalone)
		{
			PlayThrowAnimation();
		}
		else
		{
			MulticastPlayThrowAnimation();
		}
		// A remote thrower started the motion a one-way trip ago on their own screen (their press took that long here).
		float ReleaseDelay = ThrowReleaseDelaySeconds;
		PendingThrowCatchUp = 0.0f;
		if (IsRemotePlayerOnServer())
		{
			if (const APlayerState* ThrowerState = GetPlayerState())
			{
				const float OneWay = ThrowerState->GetPingInMilliseconds() / 2000.0f;
				ReleaseDelay = FMath::Max(0.0f, ReleaseDelay - OneWay);
				// Later than the whole motion: the ball leaves already that far along its flight (as it is on the
				// thrower's screen), up to a limit, rather than a slow line making every throw of theirs late. Not
				// further: that would take the time to see it coming from whoever it flies at here.
				PendingThrowCatchUp = FMath::Clamp(OneWay - ThrowReleaseDelaySeconds, 0.0f, MaxThrowCatchUpSeconds);
			}
		}
		if (ReleaseDelay <= UE_SMALL_NUMBER)
		{
			CompleteAnimatedThrow();
		}
		else
		{
			GetWorldTimerManager().SetTimer(ThrowReleaseTimer, this,
				&AChaosImpactCharacter::CompleteAnimatedThrow, ReleaseDelay, false);
		}
		return true;
	}
	return false;
}

void AChaosImpactCharacter::LogLagProbe(const TCHAR* Event)
{
#if !UE_BUILD_SHIPPING
	static const bool bProbe = FParse::Param(FCommandLine::Get(), TEXT("CILagProbe"));
	const AGameStateBase* State = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	if (!bProbe || !State || GetNetMode() == NM_Standalone || !IsPlayerControlled())
	{
		return;
	}
	const double ServerNow = State->GetServerWorldTimeSeconds();
	if (!Event && ServerNow < NextLagProbeAt)
	{
		return;
	}
	if (!Event)
	{
		NextLagProbeAt = ServerNow + 0.1;
	}
	// "own": this machine's own player; "host": the host's copy of a guest; "view": a guest's copy of someone else.
	const TCHAR* Copy = IsLocallyControlled() ? TEXT("own") : HasAuthority() ? TEXT("host") : TEXT("view");
	const APlayerState* PlayerInfo = GetPlayerState();
	// Also where it is drawn (its body: smoothing and the lead ahead included).
	const FVector Drawn = GetMesh() ? GetActorTransform().TransformPosition(GetMesh()->GetRelativeLocation() - CachedBaseTranslationOffset)
		: GetActorLocation();
	UE_LOG(LogChaosImpact, Log, TEXT("LAGPROBE %s %s %s t=%.3f x=%.1f y=%.1f dx=%.1f dy=%.1f"), Event ? Event : TEXT("pos"), Copy,
		PlayerInfo ? *PlayerInfo->GetPlayerName() : TEXT("?"), ServerNow, GetActorLocation().X, GetActorLocation().Y, Drawn.X, Drawn.Y);
#endif
}

void AChaosImpactCharacter::CompleteAnimatedThrow()
{
	if (HasAuthority()) { LogLagProbe(TEXT("launch")); }
	AChaosImpactBall* Ball = PendingThrowBall.Get();
	bThrowReleasePending = false;
	PendingThrowBall.Reset();
	if (IsValid(Ball))
	{
		FVector Mouth;
		if (ToonCharacter && (ToonCharacter->HasFixedCarrySockets() || ToonCharacter->HasFootCarry()) && ToonCharacter->GetPalmLocation(true,Mouth))
		{
			Ball->SetActorLocation(Mouth);
		}
		else if (ToonCharacter && ToonCharacter->GetAuthoredMouthLocation(Mouth))
		{
			Ball->SetActorLocation(Mouth);
		}
		if (HasAuthority() && !ThrowOriginOffset.IsNearlyZero())
		{
			// Start from where the thrower's own screen had them, not from this slightly older copy.
			Ball->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
			Ball->SetActorLocation(Ball->GetActorLocation() + ThrowOriginOffset, false, nullptr,
				ETeleportType::TeleportPhysics);
		}
		ThrowOriginOffset = FVector::ZeroVector;
		if (bPendingNovaTarget && Ball->GetBallType() == EChaosImpactBallType::Nova)
		{
			// Straight up out of sight, then down onto the spot.
			Ball->LaunchNovaDrop(PendingNovaTarget);
		}
		else
		{
			Ball->Launch(PendingThrowDirection, PendingThrowSpeed,
				PendingThrowFlightMode, PendingThrowArcUpwardSpeed);
			if (HasAuthority() && PendingThrowCatchUp > 0.0f)
			{
				Ball->AdvanceFlight(PendingThrowCatchUp);
			}
		}
		PendingThrowCatchUp = 0.0f;
		if (HasAuthority())
		{
			if (AChaosImpactGameMode* Mode = GetWorld()->GetAuthGameMode<AChaosImpactGameMode>())
			{
				Mode->RecordThrow(this, Ball->IsSpecialBall());
			}
		}
		if (Ball->GetBallType() == EChaosImpactBallType::Drive)
		{
			BeginDriving(Ball);
		}
	}
	bPendingNovaTarget = false;
	PendingNovaTarget = FVector::ZeroVector;
	UpdateBallPresentation();
}

void AChaosImpactCharacter::PlayThrowAnimation()
{
	if (!ThrowAnimation || !GetMesh())
	{
		return;
	}
	if (!LocomotionAnimInstanceClass)
	{
		LocomotionAnimInstanceClass = GetMesh()->GetAnimClass();
	}
	GetWorldTimerManager().ClearTimer(ThrowAnimationResetTimer);
	ThrowAnimationStartedAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	// A drive ball is pushed out with both hands instead (the thrower knows the ball; others, what was charged).
	const AChaosImpactBall* Thrown = PendingThrowBall.Get();
	if (ToonCharacter && ToonCharacter->HasAuthoredAnimations())
	{
		ToonCharacter->PlayAuthoredThrow((Thrown ? Thrown->GetBallType() : LastChargedType) == EChaosImpactBallType::Nova,
			ThrowReleaseDelaySeconds);
	}
	bDriveThrowAnimation = (Thrown ? Thrown->GetBallType() : LastChargedType) == EChaosImpactBallType::Drive;
	GetMesh()->PlayAnimation(ThrowAnimation, false);
	if (UAnimSingleNodeInstance* SingleNode = GetMesh()->GetSingleNodeInstance())
	{
		SingleNode->SetPlayRate(ThrowAnimationPlayRate);
	}
	bThrowAnimationActive = true;
	const float AnimationSeconds = FMath::Max(ThrowReleaseDelaySeconds + 0.12f,
		ThrowAnimation->GetPlayLength() / FMath::Max(ThrowAnimationPlayRate, 0.1f));
	GetWorldTimerManager().SetTimer(ThrowAnimationResetTimer, this,
		&AChaosImpactCharacter::RestoreLocomotionAnimation, AnimationSeconds, false);
}

void AChaosImpactCharacter::RestoreLocomotionAnimation()
{
	bThrowAnimationActive = false;
	if (GetMesh() && LocomotionAnimInstanceClass)
	{
		GetMesh()->SetAnimInstanceClass(LocomotionAnimInstanceClass);
	}
}

float AChaosImpactCharacter::TakeDamage(const float DamageAmount, const FDamageEvent& DamageEvent,
	AController* EventInstigator, AActor* DamageCauser)
{
	const auto* Prison = Cast<AChaosImpactBuddyBall>(DamageCauser);
	const bool bPrisonImpact = Prison && BallForm->GetFormBall()==Prison && Prison->IsResolvingPrisonImpact();
	// 爆弾ドッジ: the bomb going off on its holder lands whatever they are doing (in a cage, mid-dash).
	const bool bBombBlast = Cast<AChaosImpactPartyBomb>(DamageCauser) != nullptr;
	if (bBombBlast && BallForm->IsCaptured()) { BallForm->Restore(); }
	if (!bApplyingRoyaleElimination && !bPrisonImpact && !bBombBlast && (BallForm->IsReleaseProtected() || BallForm->IsCaptured())) { return 0.f; }
	if (const AChaosImpactBall* Ball = Cast<AChaosImpactBall>(DamageCauser);
		Ball && Ball->WasThrownBy(this))
	{
		return 0.0f;
	}
	if (!HasAuthority() || bEliminated || DamageAmount <= 0.0f)
	{
		return 0.0f;
	}
	// Back from a knockout, still blinking: nothing lands (every mode).
	if (IsRespawnGuarded())
	{
		return 0.0f;
	}
	// ソロ: just hit, still blinking: nothing more lands for a moment.
	if (SoloHitGuardUntil > 0.0 && GetWorld() && GetWorld()->GetTimeSeconds() < SoloHitGuardUntil && IsSoloPlayer())
	{
		return 0.0f;
	}
	// Who the damage is credited to: the instigating player, else the ball's thrower or the zone's source.
	const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	APawn* SourcePawn = EventInstigator ? EventInstigator->GetPawn() : nullptr;
	const AChaosImpactHazardZone* SourceZone = Cast<AChaosImpactHazardZone>(DamageCauser);
	if (const AChaosImpactBall* SourceBall = Cast<AChaosImpactBall>(DamageCauser); !SourcePawn && SourceBall)
	{
		SourcePawn = SourceBall->GetThrowingPawn();
	}
	if (!SourcePawn && SourceZone)
	{
		SourcePawn = SourceZone->GetSourcePawn();
	}
	if (const AChaosImpactGadget* SourceGadget = Cast<AChaosImpactGadget>(DamageCauser); !SourcePawn && SourceGadget)
	{
		SourcePawn = SourceGadget->GetSourcePawn();
	}
	// VS: nobody is hurt outside the match itself (in a duel, outside a round being fought), and teammates never
	// hurt each other.
	if (AChaosImpactGameState::AreTeammates(GetWorld(), SourcePawn, this)
		|| (Match && Match->bVersusMatch && Match->Phase != EChaosImpactOnlinePhase::Match)
		|| (Match && Match->IsDuelAt(GetActorLocation()) && !Match->IsDuelLiveAt(GetActorLocation())))
	{
		return 0.0f;
	}
	const bool bNovaHit = SourceZone && SourceZone->GetZoneType() == EChaosImpactBallType::Nova;
	if (bIsDashing && !bApplyingReportedHit && !bNovaHit && !bBombBlast)
	{
		return 0.0f;
	}
	// ゾンビドッジ / 爆弾ドッジ: a hit turns, stuns or passes the bomb on; nobody is hurt but by the bomb's own blast.
	if (Match && Match->bVersusMatch && (Match->Rules.IsZombieDodge() || Match->Rules.IsBombDodge()) && !bApplyingRoyaleElimination)
	{
		if (AChaosImpactGameMode* TagMode = GetWorld()->GetAuthGameMode<AChaosImpactGameMode>();
			TagMode && TagMode->HandlePartyTagHit(this, SourcePawn, DamageCauser, bKnockedOutLeavingStage))
		{
			return 0.0f;
		}
	}

	float AllowedDamage = DamageAmount;
	const auto* DirectBall = Cast<AChaosImpactBall>(DamageCauser);
	const bool bUncappedRoyaleNova = bNovaHit || (DirectBall && DirectBall->GetBallType() == EChaosImpactBallType::Nova);
	if (Match && (Match->IsDuel() || Match->IsTournament() || (Match->IsBattleRoyale() && !bUncappedRoyaleNova)))
	{
		TSharedPtr<FChaosImpactDuelThrowDamage> ThrowDamage;
		if (auto* Ball = Cast<AChaosImpactBall>(DamageCauser)) { ThrowDamage = Ball->GetDuelThrowDamage(); }
		else if (SourceZone) { ThrowDamage = SourceZone->GetDuelThrowDamage(); }
		else if (const auto* Bird = Cast<AChaosImpactSimaeBird>(DamageCauser)) { ThrowDamage = Bird->GetDuelThrowDamage(); }
		else if (const auto* Wind = Cast<AChaosImpactTornado>(DamageCauser)) { ThrowDamage = Wind->GetDuelThrowDamage(); }
		else if (const auto* Hook = Cast<AChaosImpactHook>(DamageCauser)) { ThrowDamage = Hook->GetDuelThrowDamage(); }
		if (ThrowDamage) { AllowedDamage = ThrowDamage->Consume(this, FMath::Min(Health, DamageAmount)); }
	}
	if (AllowedDamage <= 0.f) { return 0.f; }
	const float AppliedDamage = FMath::Min(Health, AllowedDamage);
	if (AppliedDamage > 0.0f && IsInBallForm()) { BallForm->Restore(); }
	Health = FMath::Clamp(Health - AppliedDamage, 0.0f, MaxHealth);
	// (ボールヒストリー: a zone's or a wind's damage counts once in a row, not each burn.)
	const bool bFreshCause = LastDamageCauser.Get() != DamageCauser;
	LastDamageCauser = DamageCauser;
	LastHitSourcePawn = SourcePawn;
	LastDamagedAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (AppliedDamage > 0.0f && Health > 0.0f && IsSoloPlayer())
	{
		SoloHitGuardUntil = LastDamagedAt + SoloHitGuardSeconds;
	}
	OnPlayerHit(Health, AppliedDamage);
	OnAnyDamaged.Broadcast(this, AppliedDamage, DamageCauser, SourcePawn);
	// ボールヒストリー (2026-11-26): which ball landed this, on the thrower's own records.
	if (AChaosImpactCharacter* Landed = Cast<AChaosImpactCharacter>(SourcePawn);
		Landed && Landed != this && AppliedDamage > 0.0f && Landed->IsPlayerControlled())
	{
		int32 Kind = INDEX_NONE;
		// (A 合体ボール (2026-11-26, the user): counted for both the balls it was made of.)
		int32 Fused = INDEX_NONE;
		if (DirectBall)
		{
			Kind = static_cast<int32>(DirectBall->GetBallType());
			Fused = DirectBall->IsFused() ? static_cast<int32>(DirectBall->GetFusedType()) : INDEX_NONE;
		}
		else if (SourceZone) { Kind = bFreshCause ? static_cast<int32>(SourceZone->GetZoneType()) : INDEX_NONE; }
		else if (const AChaosImpactHook* HookCauser = Cast<AChaosImpactHook>(DamageCauser))
		{
			Kind = static_cast<int32>(EChaosImpactBallType::Hook);
			Fused = HookCauser->GetFusedType() != EChaosImpactBallType::Normal ? static_cast<int32>(HookCauser->GetFusedType()) : INDEX_NONE;
		}
		else if (Cast<AChaosImpactTornado>(DamageCauser)) { Kind = bFreshCause ? static_cast<int32>(EChaosImpactBallType::Wind) : INDEX_NONE; }
		else if (Cast<AChaosImpactSimaeBird>(DamageCauser)) { Kind = static_cast<int32>(EChaosImpactBallType::Simae); }
		else if (const AChaosImpactGadget* Gadget = Cast<AChaosImpactGadget>(DamageCauser)) { Kind = static_cast<int32>(Gadget->GetVariant()); }
		if (Kind != INDEX_NONE)
		{
			Landed->NoteBallHitForRecords(static_cast<EChaosImpactBallType>(Kind), Health <= 0.0f);
		}
		if (Kind != INDEX_NONE && Fused != INDEX_NONE)
		{
			Landed->NoteBallHitForRecords(static_cast<EChaosImpactBallType>(Fused), Health <= 0.0f);
		}
	}
	if (Match && Match->bVersusMatch && SourcePawn && SourcePawn != this)
	{
		if (AChaosImpactGameMode* ScoringMode = GetWorld()->GetAuthGameMode<AChaosImpactGameMode>())
		{
			// Every hit scores, each burn of the fire zone included, and a knockout adds its bonus.
			const bool bKnockout = Health <= 0.0f;
			const int32 Points = ChaosImpactMatch::HitPoints + (bKnockout ? ChaosImpactMatch::KnockoutBonusPoints : 0);
			if (Points > 0)
			{
				ScoringMode->AwardMatchPoints(SourcePawn->GetPlayerState(), Points, bKnockout);
			}
			ScoringMode->RecordHit(SourcePawn, this, DamageCauser);
		}
	}
	if (Match && Match->IsDuelAt(GetActorLocation()) && AppliedDamage > 0.0f)
	{
		if (AChaosImpactGameMode* DuelMode = GetWorld()->GetAuthGameMode<AChaosImpactGameMode>())
		{
			DuelMode->NotifyDuelHit(this);
		}
	}
	// A hit that leaves them standing: HIT! and who was hit on the thrower's screen, and who did it on theirs (a
	// knockout has its own KO banner and respawn card; a duel calls its hits in the middle, as its knockouts).
	if (AChaosImpactCharacter* Hitter = Cast<AChaosImpactCharacter>(SourcePawn);
		Hitter && Hitter != this && AppliedDamage > 0.0f && Health > 0.0f && !(Match && Match->IsDuelAt(GetActorLocation())))
	{
		Hitter->NotifyHitFeed(true, Hitter->GetEliminatorDisplayName(GetController()));
		NotifyHitFeed(false, GetEliminatorDisplayName(Hitter->GetController()));
	}
	// パーティルール: a hit shakes rubies loose, or knocks the crown off.
	if (Match && Match->bVersusMatch && Match->Rules.IsParty() && AppliedDamage > 0.0f)
	{
		if (AChaosImpactGameMode* PartyMode = GetWorld()->GetAuthGameMode<AChaosImpactGameMode>())
		{
			PartyMode->NotifyPartyHit(this, DamageCauser, Health <= 0.0f, bKnockedOutLeavingStage);
		}
	}
	// ゾンビドッジ (2026-11-24): a zombie's hits hurt as usual; a human brought all the way to 0 is not knocked out but
	// gets up a zombie where they stand (health back, though a zombie is never hurt again).
	if (Health <= 0.0f && Match && Match->bVersusMatch && Match->Rules.IsZombieDodge() && !bApplyingRoyaleElimination
		&& !bKnockedOutLeavingStage && !ChaosImpactPartyTag::IsZombie(this))
	{
		if (AChaosImpactGameMode* ZombieMode = GetWorld()->GetAuthGameMode<AChaosImpactGameMode>())
		{
			ZombieMode->TurnZombie(this, Cast<AChaosImpactCharacter>(SourcePawn));
		}
		Health = MaxHealth;
		ForceNetUpdate();
		return AppliedDamage;
	}

	if (Health <= 0.0f)
	{
		bEliminated = true;
		RespawnAtWorldSeconds = 0.0f;
		EliminationInstigator = EventInstigator;
		bIsChargingThrow = false;
		bNovaTargetValid = false;
		bPendingNovaTarget = false;
		bMouseChargeActive = false;
		bWasMouseDownLastTick = false;
		bIsDashing = false;
		GetWorldTimerManager().ClearTimer(ThrowReleaseTimer);
		if (AChaosImpactBall* PendingBall = PendingThrowBall.Get())
		{
			PendingBall->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
			PendingBall->MakeRollingPickup(FVector::ZeroVector);
		}
		PendingThrowBall.Reset();
		bThrowReleasePending = false;
		// What they carried falls where they went down (nothing to pick up off the stage, though).
		if (!bKnockedOutLeavingStage)
		{
			DropCarriedBalls();
		}
		// The nova is never lost: its parts drop here, and off the stage they (and a finished one) come back over a pad.
		const FVector DownAt = GetActorLocation();
		ChaosImpactNovaParts::Drop(GetWorld(), NovaParts, bKnockedOutLeavingStage ? nullptr : &DownAt);
		NovaParts = 0;
		if (bKnockedOutLeavingStage)
		{
			for (int32 Slot = 0; Slot < FMath::Min(CarriedBallCount, 2); ++Slot)
			{
				if (GetCarriedBallType(Slot) == EChaosImpactBallType::Nova)
				{
					ChaosImpactNovaParts::DropNovaBall(GetWorld(), nullptr);
				}
			}
		}
		ClearCarriedBalls();
		IceFrozenUntilServerTime = 0.0;
		BlindedUntilServerTime = 0.0;
		if (IsRemotePlayerOnServer())
		{
			ClientBallCountReset(0, 0);
		}
		UpdateBallPresentation();
		RestoreLocomotionAnimation();
		UpdateAimGuidePresentation(false);
		UpdateDashTrailPresentation(false);
		if (ChargeWidget)
		{
			ChargeWidget->SetCharging(false);
			ChargeWidget->HideRespawn();
		}
		GetCharacterMovement()->DisableMovement();
		SetActorEnableCollision(false);
		StartEliminationEffect();
		OnPlayerEliminated();
		OnEliminated.Broadcast(this);
		if (Match && Match->IsDuelAt(GetActorLocation()))
		{
			if (AChaosImpactGameMode* DuelMode = GetWorld()->GetAuthGameMode<AChaosImpactGameMode>())
			{
				DuelMode->NotifyDuelKnockout(this);
			}
		}

		AChaosImpactCharacter* Eliminator = EventInstigator
			? Cast<AChaosImpactCharacter>(EventInstigator->GetPawn()) : nullptr;
		if (!Eliminator)
		{
			if (const AChaosImpactBall* EliminatingBall = Cast<AChaosImpactBall>(DamageCauser))
			{
				Eliminator = Cast<AChaosImpactCharacter>(EliminatingBall->GetThrowingPawn());
			}
		}
		if (Eliminator && Eliminator != this)
		{
			Eliminator->NotifyOpponentEliminated(Eliminator->GetEliminatorDisplayName(GetController()));
		}

		GetWorldTimerManager().ClearTimer(EliminationCameraHoldTimer);
		GetWorldTimerManager().ClearTimer(RespawnTimer);
		if (EliminationCameraHoldSeconds <= UE_SMALL_NUMBER)
		{
			BeginRespawnCountdown();
		}
		else
		{
			GetWorldTimerManager().SetTimer(EliminationCameraHoldTimer, this,
				&AChaosImpactCharacter::BeginRespawnCountdown,
				EliminationCameraHoldSeconds, false);
		}
	}

	return AppliedDamage;
}

void AChaosImpactCharacter::BeginRespawnCountdown()
{
	if (!bEliminated || !GetWorld())
	{
		return;
	}
	// A duel: whoever goes down stays down; the next round puts both back (AChaosImpactGameMode::PlaceDuelists).
	// (A tournament's practice area is not a duel: there everyone comes back as in training.)
	if (const AChaosImpactGameState* Match = GetWorld()->GetGameState<AChaosImpactGameState>();
		Match && (Match->IsDuelAt(GetActorLocation()) || Match->UsesSurvival()))
	{
		return;
	}
	// ソロの残機: a knockout costs a life; with the last one gone (GAME OVER) they stay down and are taken off the stage.
	if (IsSoloPlayer())
	{
		if (AChaosImpactPlayerController* SoloPC = Cast<AChaosImpactPlayerController>(GetController());
			SoloPC && SoloPC->NotifySoloLifeLost(TEXT("knockout")))
		{
			return;
		}
	}
	if (!bRespawnAfterElimination && !IsPlayerControlled())
	{
		// Beaten for good: gone once its pieces have scattered.
		GetWorldTimerManager().SetTimer(RespawnTimer, this, &AChaosImpactCharacter::RemoveAfterElimination,
			FMath::Max(EliminationEffectDuration, 0.2f), false);
		return;
	}
	// クラッシュボール: down a little longer, so knocking an opponent out opens a real chance to push.
	const AChaosImpactGameState* RespawnMatch = GetWorld()->GetGameState<AChaosImpactGameState>();
	const float RespawnDelay = RespawnMatch && RespawnMatch->Rules.IsCrashBall() ? FMath::Max(EliminationResetDelay, 5.0f) : EliminationResetDelay;
	RespawnAtWorldSeconds = GetWorld()->GetTimeSeconds() + RespawnDelay;
	// No name for leaving the stage: the respawn panel then says ステージの外に出た.
	const FString DefeatedBy = bKnockedOutLeavingStage ? FString() : GetEliminatorDisplayName(EliminationInstigator.Get());
	APawn* KillerPawn = EliminationInstigator.IsValid() ? EliminationInstigator->GetPawn() : nullptr;
	if (IsLocallyControlled())
	{
		ShowRespawnLocally(DefeatedBy, RespawnDelay, KillerPawn);
	}
	else if (IsPlayerControlled())
	{
		ClientShowRespawn(DefeatedBy, RespawnDelay, KillerPawn);
	}
	GetWorldTimerManager().SetTimer(RespawnTimer, this,
		&AChaosImpactCharacter::ResetAfterElimination, RespawnDelay, false);
}

void AChaosImpactCharacter::RemoveAfterElimination()
{
	StopEliminationEffect();
	if (AController* OwnController = GetController(); OwnController && !OwnController->IsPlayerController())
	{
		OwnController->UnPossess();
		OwnController->Destroy();
	}
	Destroy();
}

void AChaosImpactCharacter::PrepareBattleSuddenDeath()
{
	if (!HasAuthority() || bEliminated) { return; }
	Health = 1.f;
	Stamina = MaxStamina;
	ForceNetUpdate();
}

bool AChaosImpactCharacter::ReassertMatchStart()
{
	if (!HasAuthority() || !IsRemotePlayerOnServer() || bEliminated || FVector::Dist2D(GetActorLocation(), InitialSpawnLocation) < 300.0f)
	{
		return false;
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Match start: %s was at %s, sent to its start %s again"), *GetOverheadDisplayName(),
		*GetActorLocation().ToCompactString(), *InitialSpawnLocation.ToCompactString());
	TeleportTo(InitialSpawnLocation, InitialSpawnRotation);
	NotifyServerTeleport();
	return true;
}

void AChaosImpactCharacter::TakeRoyaleZoneDamage(const float Amount)
{
	if (!HasAuthority() || bEliminated || Amount <= 0.f) { return; }
	TGuardValue<bool> Forced(bApplyingRoyaleElimination, true);
	TGuardValue<bool> NoDodge(bApplyingReportedHit, true);
	FDamageEvent Damage;
	TakeDamage(Amount, Damage, nullptr, nullptr);
	ForceNetUpdate();
}

void AChaosImpactCharacter::EliminateFromBattleRoyale()
{
	if (!HasAuthority() || bEliminated) { return; }
	TGuardValue<bool> ForcedElimination(bApplyingRoyaleElimination, true);
	bIsDashing = false;
	FDamageEvent Damage;
	TakeDamage(Health, Damage, nullptr, nullptr);
	ForceNetUpdate();
}

void AChaosImpactCharacter::SetCPULevel(const EChaosImpactCPULevel Level)
{
	CPULevel = Level;
	if (AChaosImpactCPUController* CPU = Cast<AChaosImpactCPUController>(GetController()))
	{
		CPU->SetDifficulty(static_cast<int32>(Level));
	}
}

void AChaosImpactCharacter::ResetAfterElimination()
{
	GetWorldTimerManager().ClearTimer(EliminationCameraHoldTimer);
	GetWorldTimerManager().ClearTimer(RespawnTimer);
	RespawnAtWorldSeconds = 0.0f;
	StopEliminationEffect();
	if (IsLocallyControlled())
	{
		EndEliminationSpectate();
	}
	else if (IsPlayerControlled())
	{
		ClientRespawned();
	}
	if (const AChaosImpactGameMode* MatchMode = GetWorld() ? GetWorld()->GetAuthGameMode<AChaosImpactGameMode>() : nullptr)
	{
		// During a VS match, come back somewhere away from opponents instead of the last start point.
		FVector RespawnLocation;
		FRotator RespawnRotation;
		if (MatchMode->ChooseMatchRespawn(this, RespawnLocation, RespawnRotation))
		{
			InitialSpawnLocation = RespawnLocation;
			InitialSpawnRotation = RespawnRotation;
		}
	}
	SetActorLocationAndRotation(InitialSpawnLocation, InitialSpawnRotation, false, nullptr,
		ETeleportType::TeleportPhysics);
	NotifyServerTeleport();
	Health = MaxHealth;
	Stamina = MaxStamina;
	ClearCarriedBalls();
	NovaParts = 0;
	IceFrozenUntilServerTime = 0.0;
	BlindedUntilServerTime = 0.0;
	if (IsRemotePlayerOnServer())
	{
		ClientBallCountReset(0, 0);
	}
	bIsDashing = false;
	DashElapsedSeconds = 0.0f;
	DashDistanceApplied = 0.0f;
	NextDashAvailableAtSeconds = 0.0f;
	DashChain = 0;
	bDashQueued = false;
	bEliminated = false;
	bKnockedOutLeavingStage = false;
	EliminationInstigator.Reset();
	SetActorEnableCollision(true);
	GetCharacterMovement()->SetMovementMode(bTrainingMenuFrozen ? MOVE_None : MOVE_Walking);
	UpdateBallPresentation();
	if (ChargeWidget)
	{
		ChargeWidget->HideRespawn();
	}
	StartRespawnEffect();
}

void AChaosImpactCharacter::CheckLeftStage()
{
	UWorld* World = GetWorld();
	if (!World || bEliminated || bExploration || World->GetTimeSeconds() < NextLeftStageCheckAt)
	{
		return;
	}
	NextLeftStageCheckAt = World->GetTimeSeconds() + 0.25;
	const AChaosImpactGameState* Match = World->GetGameState<AChaosImpactGameState>();
	const AChaosImpactGameMode* Mode = World->GetAuthGameMode<AChaosImpactGameMode>();
	const FVector At = GetActorLocation();
	bool bLeft = false;
	if (Match && Match->bVersusMatch)
	{
		// Only after GO: until then the opening itself moves everyone onto the stage.
		bLeft = Match->Phase == EChaosImpactOnlinePhase::Match && !Match->IsMatchInputLocked()
			&& Mode && Mode->IsOutsideStage(At);
	}
	else
	{
		// Training and the online lobby have no stage bounds; only a long fall counts.
		bLeft = At.Z < InitialSpawnLocation.Z - TrainingFallKnockoutDepth;
	}
	if (!bLeft)
	{
		return;
	}
	if (BallForm->IsCaptured()) { BallForm->Restore(); return; }
	UE_LOG(LogChaosImpact, Warning, TEXT("%s left the stage at %s and is knocked out"), *GetName(), *At.ToString());
	// The usual knockout (the effect, the respawn countdown, back on a free spot), with nobody credited.
	bKnockedOutLeavingStage = true;
	bIsDashing = false;
	const float HealthBefore = Health;
	TakeDamage(FMath::Max(Health, 1.0f), FDamageEvent(), nullptr, this);
	if (!bEliminated)
	{
		// Refused (ゾンビドッジ / 爆弾ドッジ refuse it: nobody is knocked out over the edge): straight back.
		bKnockedOutLeavingStage = false;
		ResetAfterElimination();
		// (爆弾ドッジ: with the health they had; the bomb's blasts are what count.)
		if (Match && Match->Rules.IsBombDodge())
		{
			Health = HealthBefore;
		}
		// (ゾンビドッジ: a human loses 1 for the fall, and at 0 comes back a zombie; a zombie just comes back.)
		else if (Match && Match->Rules.IsZombieDodge())
		{
			Health = ChaosImpactPartyTag::IsZombie(this) ? MaxHealth : FMath::Max(HealthBefore - 1.0f, 0.0f);
			if (Health <= 0.0f)
			{
				if (AChaosImpactGameMode* ZombieMode = World->GetAuthGameMode<AChaosImpactGameMode>())
				{
					ZombieMode->TurnZombie(this, nullptr);
				}
				Health = MaxHealth;
			}
			ForceNetUpdate();
		}
	}
}

void AChaosImpactCharacter::StartEliminationEffect()
{
	bRespawnEffectActive = false;
	GetMesh()->SetRelativeScale3D(InitialMeshRelativeScale);
		bEliminationEffectActive = true;
	EliminationEffectTime = 0.0f;
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::CharKO, GetActorLocation());
	PlayHitFeel(true);
	GetMesh()->SetVisibility(false, true);
	HeldBallMesh->SetVisibility(false, true);
	LeftHeldBallMesh->SetVisibility(false, true);
	SetEliminationPiecesFollow(true);
	for (UStaticMeshComponent* Piece : EliminationPieces)
	{
		Piece->SetHiddenInGame(false);
	}
	if (EliminationFlash)
	{
		EliminationFlash->SetIntensity(26000.0f);
	}
	if (UNiagaraSystem* Burst = ChaosImpactBallTypes::LoadEffect(ChaosImpactBallTypes::Effects::Damage))
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Burst,
			GetActorLocation() + FVector::UpVector * 70.0f, GetActorRotation(), FVector(2.7f));
	}
}

void AChaosImpactCharacter::UpdateEliminationEffect(const float DeltaSeconds)
{
	EliminationEffectTime += DeltaSeconds;
	const float Alpha = FMath::Clamp(EliminationEffectTime /
		FMath::Max(EliminationEffectDuration, UE_SMALL_NUMBER), 0.0f, 1.0f);
	for (int32 PieceIndex = 0; PieceIndex < EliminationPieces.Num(); ++PieceIndex)
	{
		UStaticMeshComponent* Piece = EliminationPieces[PieceIndex];
		const FVector Direction = EliminationPieceDirections.IsValidIndex(PieceIndex)
			? EliminationPieceDirections[PieceIndex] : FVector::UpVector;
		const float Distance = 230.0f + (PieceIndex % 7) * 34.0f;
		FVector Position = FVector(0.0f, 0.0f, 70.0f) + Direction * Distance * Alpha;
		Position.Z -= 180.0f * Alpha * Alpha;
		Piece->SetRelativeLocation(Position);
		Piece->SetRelativeRotation(Direction.Rotation()
			+ FRotator(Alpha * 780.0f, Alpha * 620.0f, Alpha * 410.0f));
		const float Size = (0.035f + 0.009f * (PieceIndex % 4))
			* FMath::Square(1.0f - Alpha);
		Piece->SetRelativeScale3D(FVector(Size));
		Piece->SetHiddenInGame(Alpha >= 0.98f);
	}
	if (EliminationFlash)
	{
		EliminationFlash->SetIntensity(FMath::Lerp(26000.0f, 0.0f,
			FMath::Clamp(Alpha * 2.8f, 0.0f, 1.0f)));
	}
	if (Alpha >= 1.0f)
	{
		bEliminationEffectActive = false;
	}
}

void AChaosImpactCharacter::StopEliminationEffect()
{
	bEliminationEffectActive = false;
	EliminationEffectTime = 0.0f;
	for (UStaticMeshComponent* Piece : EliminationPieces)
	{
		Piece->SetHiddenInGame(true);
	}
	SetEliminationPiecesFollow(false);
	if (EliminationFlash)
	{
		EliminationFlash->SetIntensity(0.0f);
	}
	// Do not recursively reveal the two hand-ball components. Their visibility is
	// inventory-driven and must remain hidden after a zero-ball respawn.
	GetMesh()->SetVisibility(true, false);
	if (ToonCharacter)
	{
		ToonCharacter->SetPartsVisible(true);
	}
	UpdateBallPresentation();
}

bool AChaosImpactCharacter::IsRespawnGuarded() const
{
	return RespawnGuardUntil > 0.0 && GetWorld() && GetWorld()->GetTimeSeconds() < RespawnGuardUntil && !bEliminated;
}

void AChaosImpactCharacter::StartRespawnEffect()
{
	bRespawnEffectActive = true;
	RespawnGuardUntil = GetWorld() ? GetWorld()->GetTimeSeconds() + RespawnGuardSeconds : -1.0;
	RespawnEffectTime = 0.0f;
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::CharRespawn, GetActorLocation());
	GetMesh()->SetVisibility(true, false);
	if (ToonCharacter)
	{
		ToonCharacter->SetPartsVisible(true);
	}
	GetMesh()->SetRelativeScale3D(InitialMeshRelativeScale * 0.08f);
	UpdateBallPresentation();
	if (EliminationFlash)
	{
		EliminationFlash->SetLightColor(FLinearColor(0.0f, 0.8f, 1.0f));
		EliminationFlash->SetIntensity(22000.0f);
	}
	if (UNiagaraSystem* Burst = ChaosImpactBallTypes::LoadEffect(ChaosImpactBallTypes::Effects::Damage))
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Burst,
			GetActorLocation() + FVector::UpVector * 70.0f, GetActorRotation(), FVector(1.8f));
	}
}

void AChaosImpactCharacter::UpdateRespawnEffect(const float DeltaSeconds)
{
	RespawnEffectTime += DeltaSeconds;
	const float Alpha = FMath::Clamp(RespawnEffectTime /
		FMath::Max(RespawnEffectDuration, UE_SMALL_NUMBER), 0.0f, 1.0f);
	const float Ease = 1.0f - FMath::Pow(1.0f - Alpha, 3.0f);
	const float Overshoot = FMath::Sin(Alpha * UE_PI) * 0.2f;
	GetMesh()->SetRelativeScale3D(InitialMeshRelativeScale * (0.08f + Ease * 0.92f + Overshoot));
	if (EliminationFlash)
	{
		EliminationFlash->SetIntensity(FMath::Lerp(22000.0f, 0.0f, Alpha));
	}
	if (Alpha >= 1.0f)
	{
		bRespawnEffectActive = false;
		GetMesh()->SetRelativeScale3D(InitialMeshRelativeScale);
		if (EliminationFlash)
		{
			EliminationFlash->SetIntensity(0.0f);
		}
	}
}

FString AChaosImpactCharacter::GetEliminatorDisplayName(AController* EventInstigator) const
{
	if (!EventInstigator)
	{
		return TEXT("相手");
	}
	// The same name that floats above that character (CPU1, P2, a room name...).
	if (const AChaosImpactCharacter* InstigatorCharacter = Cast<AChaosImpactCharacter>(EventInstigator->GetPawn()))
	{
		const FString OverheadName = InstigatorCharacter->GetOverheadDisplayName();
		if (!OverheadName.IsEmpty())
		{
			return OverheadName;
		}
	}
	if (GetNetMode() != NM_Standalone && EventInstigator->GetPlayerState<APlayerState>()
		&& Cast<APlayerController>(EventInstigator))
	{
		return EventInstigator->GetPlayerState<APlayerState>()->GetPlayerName();
	}
	if (const UGameInstance* GameInstance = GetGameInstance())
	{
		const TArray<ULocalPlayer*>& LocalPlayers = GameInstance->GetLocalPlayers();
		for (int32 PlayerIndex = 0; PlayerIndex < LocalPlayers.Num(); ++PlayerIndex)
		{
			if (LocalPlayers[PlayerIndex]
				&& LocalPlayers[PlayerIndex]->GetPlayerController(GetWorld()) == EventInstigator)
			{
				return FString::Printf(TEXT("PLAYER %d"), PlayerIndex + 1);
			}
		}
	}
	if (Cast<AChaosImpactCPUController>(EventInstigator))
	{
		return TEXT("CPU PLAYER");
	}
	return TEXT("相手プレイヤー");
}

void AChaosImpactCharacter::BeginEliminationSpectate(APawn* KillerPawn)
{
	APlayerController* VictimController = Cast<APlayerController>(GetController());
	if (!VictimController || !VictimController->IsLocalController()
		|| !KillerPawn || KillerPawn == this)
	{
		return;
	}
	EliminationViewTarget = KillerPawn;
	VictimController->bAutoManageActiveCameraTarget = false;
	VictimController->SetViewTargetWithBlend(KillerPawn, 0.28f,
		EViewTargetBlendFunction::VTBlend_Cubic);
}

void AChaosImpactCharacter::EndEliminationSpectate()
{
	if (APlayerController* VictimController = Cast<APlayerController>(GetController());
		VictimController && VictimController->IsLocalController())
	{
		VictimController->SetViewTargetWithBlend(this, 0.24f,
			EViewTargetBlendFunction::VTBlend_Cubic);
		VictimController->bAutoManageActiveCameraTarget = true;
	}
	EliminationViewTarget.Reset();
	// Back in play at the normal view, even if knocked out while charging a nova.
	NovaCameraExtra = 0.0f;
	NovaCameraLead = FVector::ZeroVector;
	NovaCameraHoldUntil = 0.0;
	if (CameraBoom)
	{
		CameraBoom->TargetArmLength = SavedCameraArmLength * (IsLocallyControlled()
			? ChaosImpactSettings::GetCameraDistanceScale(Cast<APlayerController>(GetController())) : 1.0f)
			* FMath::Lerp(1.0f, UprightArmScale, GetUprightViewBlend());
		CameraBoom->TargetOffset = FVector::ZeroVector;
		CameraArmVelocity = 0.0f;
		CameraTargetVelocity = FVector::ZeroVector;
	}
}

bool AChaosImpactCharacter::IsPersonalAimGuideVisible() const
{
	return ChargeWidget && ChargeWidget->IsAimGuideVisible();
}

FVector AChaosImpactCharacter::GetAimGuideStartWorldLocation() const
{
	// Keep the HUD arrow anchored to the collision body rather than hand_r.
	// Skeletal locomotion moves the hand and held ball every frame, which made
	// the projected arrow shake while walking even though the actual aim was stable.
	return GetActorLocation() + FVector::UpVector * AimGuideHeight
		+ AimDirection.GetSafeNormal2D() * 46.0f;
}

void AChaosImpactCharacter::NotifyOpponentEliminated(const FString& VictimName)
{
	if (!IsLocallyControlled())
	{
		if (IsPlayerControlled())
		{
			ClientShowKnockout(VictimName);
		}
		return;
	}
	TryCreateChargeWidget();
	if (ChargeWidget)
	{
		ChargeWidget->ShowKnockout(VictimName);
	}
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchKO);
	// A knockout: two light taps.
	PlayControllerRumble(0.25f, 0.6f, 0.09f);
	PlayControllerRumble(0.25f, 0.6f, 0.09f, 0.17f);
}

void AChaosImpactCharacter::PlayControllerRumble(const float Small, const float Big, const float Seconds,
	const float DelaySeconds) const
{
	if (AChaosImpactPlayerController* RumbleController = Cast<AChaosImpactPlayerController>(GetController());
		RumbleController && IsLocallyControlled())
	{
		RumbleController->PlayRumble(Small, Big, Seconds, DelaySeconds);
	}
}

void AChaosImpactCharacter::UpdateControllerRumble()
{
	AChaosImpactPlayerController* RumbleController = Cast<AChaosImpactPlayerController>(GetController());
	if (!RumbleController || !IsLocallyControlled())
	{
		bRumbleBlackHolePull = false;
		return;
	}

	// Knocked out: a long heavy shake. Hit: a short hard knock, or a crackling buzz from a thunder burst.
	if (bEliminated && !bRumbleWasEliminated)
	{
		PlayControllerRumble(0.6f, 1.0f, 0.55f);
	}
	else if (!bEliminated && RumbleLastHealth >= 0.0f && Health < RumbleLastHealth)
	{
		bool bThunder = false;
		for (TActorIterator<AChaosImpactHazardZone> It(GetWorld()); It; ++It)
		{
			bThunder |= It->GetZoneType() == EChaosImpactBallType::Thunder
				&& FVector::Dist2D(It->GetActorLocation(), GetActorLocation()) < AChaosImpactHazardZone::ThunderRadius + 120.0f;
		}
		if (bThunder)
		{
			PlayControllerRumble(0.9f, 0.25f, 0.38f);
		}
		else
		{
			PlayControllerRumble(0.35f, 0.85f, 0.2f);
		}
	}
	bRumbleWasEliminated = bEliminated;
	RumbleLastHealth = Health;

	// The throw is fully charged: one short fine tick.
	const bool bChargeFull = bIsChargingThrow && GetThrowChargeAlpha() >= 0.999f;
	if (bChargeFull && !bRumbleChargeFull)
	{
		PlayControllerRumble(0.45f, 0.0f, 0.07f);
	}
	bRumbleChargeFull = bChargeFull;

	// A ball picked up: the faintest tick.
	if (RumbleLastBallCount >= 0 && CarriedBallCount > RumbleLastBallCount && !bEliminated)
	{
		PlayControllerRumble(0.25f, 0.0f, 0.05f);
	}
	RumbleLastBallCount = CarriedBallCount;

	// Held: a black hole's pull, and a warp pad charging up under the player.
	float HeldSmall = 0.0f;
	float HeldBig = 0.0f;
	if (bRumbleBlackHolePull && !bEliminated)
	{
		HeldSmall = 0.12f;
		HeldBig = 0.22f;
	}
	const float WarpCharge = AChaosImpactWarpPad::FindChargeProgress(this);
	if (WarpCharge > 0.0f && !bEliminated)
	{
		HeldSmall = FMath::Max(HeldSmall, 0.08f + 0.25f * WarpCharge);
	}
	RumbleController->SetSustainedRumble(HeldSmall, HeldBig);
	bRumbleBlackHolePull = false;
}

void AChaosImpactCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	// The owner predicts its own count and reconciles through ordered answers (PendingBallActions);
	// a replicated value would overwrite predictions the server has not processed yet.
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, CarriedBallCount, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, CarriedBallTypes, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, bBallsFused, COND_SkipOwner);
	// (The flyer's own machine knows it first.)
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, bAnchorZipShown, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, NetPathServerTime, COND_SimulatedOnly);
	DOREPLIFETIME(AChaosImpactCharacter, IceFrozenUntilServerTime);
	DOREPLIFETIME(AChaosImpactCharacter, BlindedUntilServerTime);
	DOREPLIFETIME(AChaosImpactCharacter, SnowGrowthRight);
	DOREPLIFETIME(AChaosImpactCharacter, SnowGrowthLeft);
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, ChargeStartServerTime, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, NovaTargetLocation, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, bNovaTargetValid, COND_SkipOwner);
	// The owner starts its own carry the moment its screen sees the catch.
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, WindCarrier, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, WindCarryStartServerTime, COND_SkipOwner);
	DOREPLIFETIME(AChaosImpactCharacter, Health);
	DOREPLIFETIME(AChaosImpactCharacter, MaxHealth);
	DOREPLIFETIME(AChaosImpactCharacter, NovaParts);
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, bReplicatedDashing, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, ReplicatedDashDirection, COND_SkipOwner);
	DOREPLIFETIME(AChaosImpactCharacter, bEliminated);
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, CPUNumber, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AChaosImpactCharacter, DriveEndsAtServerTime, COND_SkipOwner);
}

void AChaosImpactCharacter::ServerStartCharge_Implementation()
{
	if (!Tackle->IsBusy() && !IsInBallForm() && !bEliminated && !bIsDashing && CarriedBallCount > 0 && GetWorld())
	{
		bIsChargingThrow = true;
		ThrowChargeStartedAt = GetWorld()->GetTimeSeconds();
		if (GetCarriedBallType(0) == EChaosImpactBallType::Nova)
		{
			bNovaTargetValid = false;
		}
	}
}

void AChaosImpactCharacter::ServerReleaseThrow_Implementation(const float ChargeAlpha,
	FVector_NetQuantizeNormal Aim, FVector_NetQuantize ClientLocation,
	FVector_NetQuantize ClientNovaTarget, const bool bHasClientNovaTarget, const uint8 Sequence, const bool bFused)
{
	// (Carried out already from the quick copy.)
	if (Sequence != 0 && Sequence == ThrowSequenceDone)
	{
		return;
	}
	ThrowSequenceDone = Sequence;
	HandleReleaseThrow(ChargeAlpha, FVector(Aim), FVector(ClientLocation), FVector(ClientNovaTarget), bHasClientNovaTarget, bFused);
}

void AChaosImpactCharacter::ServerReleaseThrowEarly_Implementation(const float ChargeAlpha,
	FVector_NetQuantizeNormal Aim, FVector_NetQuantize ClientLocation,
	FVector_NetQuantize ClientNovaTarget, const bool bHasClientNovaTarget, const uint8 Sequence, const uint8 ExpectedCount, const uint8 ExpectedType,
	const bool bFused)
{
	// Only the next throw in order, and only when the hand here is as the thrower's screen had it (every pickup, swap and
	// throw before it has arrived): otherwise the reliable copy, which comes in order, is the one.
	const uint8 Next = ThrowSequenceDone == 255 ? 1 : ThrowSequenceDone + 1;
	if (Sequence != Next || CarriedBallCount <= 0 || CarriedBallCount != ExpectedCount
		|| static_cast<uint8>(GetCarriedBallType(0)) != ExpectedType || bEliminated)
	{
		return;
	}
	ThrowSequenceDone = Sequence;
	UE_LOG(LogChaosImpact, Verbose, TEXT("Throw %d of %s carried out from its quick copy"), Sequence, *GetName());
	HandleReleaseThrow(ChargeAlpha, FVector(Aim), FVector(ClientLocation), FVector(ClientNovaTarget), bHasClientNovaTarget, bFused);
}

void AChaosImpactCharacter::HandleReleaseThrow(const float ChargeAlpha, const FVector& Aim, const FVector& ClientLocation,
	const FVector& ClientNovaTarget, const bool bHasClientNovaTarget, const bool bFused)
{
	// 合体: as the thrower's screen had it (when the two here can still be joined).
	SetBallsFused(bFused && CanFuseBalls(), false);
	bIsChargingThrow = false;
	const bool bRemote = IsRemotePlayerOnServer();
	bool bThrown = false;
	// A remote owner's dash may still be finishing here only because of latency.
	if (!Tackle->IsBusy() && !bEliminated && !IsInBallForm() && !(bIsDashing && !bRemote) && !bTrainingMenuFrozen)
	{
		const FVector Direction = Aim.GetSafeNormal2D();
		if (!Direction.IsNearlyZero())
		{
			AimDirection = Direction;
		}
		bNovaTargetValid = false;
		if (CarriedBallCount > 0 && GetCarriedBallType(0) == EChaosImpactBallType::Nova && bHasClientNovaTarget)
		{
			SetNovaTargetPoint(FVector(ClientNovaTarget));
		}
		bPendingBarrierClientFloor = CarriedBallCount > 0 && GetCarriedBallType(0) == EChaosImpactBallType::Barrier && bHasClientNovaTarget;
		PendingBarrierClientFloor = FVector(ClientNovaTarget);
		if (bRemote && bThrowReleasePending)
		{
			// The previous release is still waiting here only because of latency; let it go now.
			GetWorldTimerManager().ClearTimer(ThrowReleaseTimer);
			CompleteAnimatedThrow();
		}
		ThrowOriginOffset = bRemote
			? (FVector(ClientLocation) - GetActorLocation()).GetClampedToMaxSize(250.0f) : FVector::ZeroVector;
		bThrown = SpawnBall(FMath::Clamp(ChargeAlpha, 0.0f, 1.0f));
	}
	if (bRemote)
	{
		if (!bThrown)
		{
			UE_LOG(LogChaosImpact, Log, TEXT("Throw rejected for %s (balls=%d)"), *GetName(), CarriedBallCount);
		}
		ClientThrowResolved(bThrown, CarriedBallCount, CarriedBallTypes);
	}
}

void AChaosImpactCharacter::ServerStartDash_Implementation(FVector_NetQuantizeNormal Direction)
{
	if (Tackle->IsBusy() || IsInBallForm()) { return; }
	bIsChargingThrow = false;
	bNovaTargetValid = false;
	if (IsRemotePlayerOnServer() && GetWorld())
	{
		// The owner already dashed; a previous dash or cooldown may still be running here only because of latency.
		if (bIsDashing)
		{
			FinishDash();
		}
		NextDashAvailableAtSeconds = FMath::Min(NextDashAvailableAtSeconds, GetWorld()->GetTimeSeconds());
		// Stamina belongs to the owner's machine, which already paid for this dash.
		Stamina = FMath::Max(Stamina, DashCost);
	}
	PerformDash(Direction);
}

void AChaosImpactCharacter::ServerUpdateAim_Implementation(FVector_NetQuantizeNormal Direction)
{
	const FVector Horizontal = FVector(Direction).GetSafeNormal2D();
	if (!Horizontal.IsNearlyZero())
	{
		AimDirection = Horizontal;
	}
}

void AChaosImpactCharacter::ServerUpdateNovaTarget_Implementation(FVector_NetQuantize Target)
{
	if (!bEliminated && bIsChargingThrow && CarriedBallCount > 0
		&& GetCarriedBallType(0) == EChaosImpactBallType::Nova && SetNovaTargetPoint(FVector(Target)))
	{
		ForceNetUpdate();
	}
}

void AChaosImpactCharacter::AddNovaPart(const EChaosImpactNovaPart Part)
{
	if (!HasAuthority() || bEliminated)
	{
		return;
	}
	NovaParts |= ChaosImpactNovaParts::Bit(Part);
	UE_LOG(LogChaosImpact, Log, TEXT("%s picked up the nova's %s (parts %d)"), *GetName(), ChaosImpactNovaParts::GetName(Part), NovaParts);
	MulticastNovaPart(false);
	TryFinishNova();
}

void AChaosImpactCharacter::TryFinishNova()
{
	if (!HasAuthority() || bEliminated || NovaParts != ChaosImpactNovaParts::All || CarriedBallCount >= MaximumCarriedBalls)
	{
		return;
	}
	NovaParts = 0;
	PushCarriedBall(EChaosImpactBallType::Nova);
	if (IsRemotePlayerOnServer())
	{
		ClientBallCountReset(CarriedBallCount, CarriedBallTypes);
	}
	UpdateBallPresentation();
	UE_LOG(LogChaosImpact, Log, TEXT("%s put the nova together"), *GetName());
	MulticastNovaPart(true);
}

void AChaosImpactCharacter::MulticastNovaPart_Implementation(const bool bFinished)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const FVector Chest = GetActorLocation() + FVector(0.0f, 0.0f, 50.0f);
	ChaosImpactSfx::PlayAt(this, bFinished ? EChaosImpactSfx::CharRevive : EChaosImpactSfx::CharPickup, Chest, 1.0f, bFinished ? 1.0f : 0.8f);
	// A slight tick for a part picked up, a firmer one for the nova put together.
	PlayControllerRumble(bFinished ? 0.45f : 0.2f, bFinished ? 0.35f : 0.08f, bFinished ? 0.22f : 0.06f);
	if (bFinished && IsLocallyControlled())
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchKO);
	}
	if (UNiagaraSystem* Sparks = ChaosImpactBallTypes::LoadEffect(ChaosImpactBallTypes::Effects::SparkBurst))
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Sparks, Chest, FRotator::ZeroRotator, FVector(bFinished ? 2.2f : 0.9f));
	}
}

void AChaosImpactCharacter::MulticastPlayThrowAnimation_Implementation()
{
	if (bPredictedThrowAnimation && IsLocallyControlled() && !HasAuthority())
	{
		bPredictedThrowAnimation = false;
		return;
	}
	PlayThrowAnimation();
}

bool AChaosImpactCharacter::IsRemotePlayerOnServer() const
{
	return HasAuthority() && GetNetMode() != NM_Standalone && IsPlayerControlled() && !IsLocallyControlled();
}

void AChaosImpactCharacter::ReportBallHitFromClient(AChaosImpactBall* Ball, const FVector& HitLocation)
{
	if (!HasAuthority() && IsLocallyControlled() && !bEliminated && IsValid(Ball) && GetWorld())
	{
		// (Twice: the quick way and the reliable one; the host counts the first.)
		ServerReportBallHitEarly(Ball, HitLocation);
		ServerReportBallHit(Ball, HitLocation);
		// Remember the expected health until the server's value has had a round trip to catch up,
		// so a lethal hit stops throws and pickups right away instead of being refused later.
		const double Now = GetWorld()->GetTimeSeconds();
		const float BaseHealth = Now < PredictedHealthUntil ? FMath::Min(PredictedHealth, Health) : Health;
		PredictedHealth = BaseHealth - Ball->GetDamage();
		PredictedHealthUntil = Now + GetNetworkRoundTripSeconds() + 0.35;
		if (IsEliminationPredicted())
		{
			UE_LOG(LogChaosImpact, Log, TEXT("Predicted own elimination from a reported hit"));
			bThrowAwaitingPickup = false;
			if (bIsChargingThrow)
			{
				CancelChargingThrow();
			}
		}
	}
}

void AChaosImpactCharacter::ServerReportBallHit_Implementation(AChaosImpactBall* Ball,
	FVector_NetQuantize HitLocation)
{
	HandleReportedBallHit(Ball, FVector(HitLocation));
}

void AChaosImpactCharacter::ServerReportBallHitEarly_Implementation(AChaosImpactBall* Ball,
	FVector_NetQuantize HitLocation)
{
	HandleReportedBallHit(Ball, FVector(HitLocation));
}

void AChaosImpactCharacter::HandleReportedBallHit(AChaosImpactBall* Ball, const FVector& HitLocation)
{
	// The same report comes twice (the quick way and the reliable one): each ball once.
	const double ReportedNow = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	for (auto It = HandledBallReports.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || ReportedNow - It.Value() > 10.0) { It.RemoveCurrent(); }
	}
	if (IsValid(Ball))
	{
		if (HandledBallReports.Contains(Ball))
		{
			return;
		}
		HandledBallReports.Add(Ball, ReportedNow);
	}
	if (!IsValid(Ball) || bEliminated)
	{
		UE_LOG(LogChaosImpact, Log, TEXT("Reported ball hit rejected: victim=%s reason=%s"), *GetName(),
			bEliminated ? TEXT("eliminated") : TEXT("ball gone"));
		return;
	}
	TGuardValue<bool> ReportGuard(bApplyingReportedHit, true);
	Ball->AcceptReportedHit(this, HitLocation);
}

void AChaosImpactCharacter::ServerReportTackleHit_Implementation(AChaosImpactCharacter* Attacker, const double Started)
{
	if (!IsValid(Attacker) || Attacker == this || bEliminated || !Attacker->GetTackle())
	{
		return;
	}
	TGuardValue<bool> ReportGuard(bApplyingReportedHit, true);
	Attacker->GetTackle()->TryApplyReportedContact(this, Started);
}

void AChaosImpactCharacter::ServerReportSnowRunOver_Implementation(AChaosImpactCharacter* Attacker)
{
	if (!IsValid(Attacker) || Attacker == this || bEliminated || Attacker->CarriedBallCount <= 0
		|| Attacker->GetCarriedBallType(0) != EChaosImpactBallType::Snow
		|| !ChaosImpactBallTypes::IsSnowOverhead(ChaosImpactBallTypes::GetSnowScale(Attacker->GetSnowGrowth(0))))
	{
		return;
	}
	// Reaches here a round trip after that screen saw it; the host's copy of this player trails them too.
	const float RoundTrip = GetNetworkRoundTripSeconds();
	const float Slack = FMath::Min(150.0f + 650.0f * RoundTrip, 750.0f);
	const float Radius = 24.0f * ChaosImpactBallTypes::GetSnowScale(Attacker->GetSnowGrowth(0));
	const float Reach = Attacker->GetCapsuleComponent()->GetScaledCapsuleRadius() + Radius * 2.0f + 28.0f
		+ GetCapsuleComponent()->GetScaledCapsuleRadius() + Slack;
	if (FVector::Dist2D(Attacker->GetActorLocation(), GetActorLocation()) > Reach)
	{
		UE_LOG(LogChaosImpact, Log, TEXT("Reported snowball run-over rejected: %s on %s (too far)"), *Attacker->GetName(), *GetName());
		return;
	}
	TGuardValue<bool> ReportGuard(bApplyingReportedHit, true);
	Attacker->TryRunOverWithSnowball(this, true);
}

void AChaosImpactCharacter::ServerReportBlastHit_Implementation(AChaosImpactHazardZone* Zone)
{
	if (!IsValid(Zone) || bEliminated)
	{
		return;
	}
	// Judged by the reporter's screen, where they were not dashing.
	TGuardValue<bool> ReportGuard(bApplyingReportedHit, true);
	Zone->TryApplyReportedBlast(this);
}

void AChaosImpactCharacter::ServerReportGadgetBlast_Implementation(AChaosImpactGadget* Gadget)
{
	if (!IsValid(Gadget) || bEliminated)
	{
		return;
	}
	// Judged by the reporter's screen, where they were not dashing.
	TGuardValue<bool> ReportGuard(bApplyingReportedHit, true);
	Gadget->TryApplyReportedBlast(this);
}

bool AChaosImpactCharacter::SwapPlacesWith(AChaosImpactCharacter* Other)
{
	if (!HasAuthority() || !IsValid(Other) || Other == this || bEliminated || Other->bEliminated || !Other->CanBeDamaged()
		|| IsMoveProof() || Other->IsMoveProof()
		|| IsInBallForm() || Other->IsInBallForm() || Other->IsTrainingMenuFrozen()
		|| AChaosImpactGameState::AreTeammates(GetWorld(), this, Other))
	{
		return false;
	}
	// Outside the match itself (or a duel's round) nobody is moved about, as nobody is hurt.
	if (const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
		Match && ((Match->bVersusMatch && Match->Phase != EChaosImpactOnlinePhase::Match)
			|| (Match->IsDuelAt(Other->GetActorLocation()) && !Match->IsDuelLiveAt(Other->GetActorLocation()))
			|| Match->IsDuelAt(Other->GetActorLocation()) != Match->IsDuelAt(GetActorLocation())))
	{
		return false;
	}
	const FVector Mine = GetActorLocation();
	const FVector Theirs = Other->GetActorLocation();
	// (Bodies differ in height: each stands with its feet where the other's were.)
	const float Lift = GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - Other->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	WarpTo(Theirs + FVector(0.0f, 0.0f, Lift));
	Other->WarpTo(Mine - FVector(0.0f, 0.0f, Lift));
	++SwapPlacesCount;
	MulticastSwapShown(Mine, Theirs);
	UE_LOG(LogChaosImpact, Log, TEXT("Swap: %s and %s changed places (%.0f cm apart)"), *GetName(), *Other->GetName(), FVector::Dist(Mine, Theirs));
	return true;
}

void AChaosImpactCharacter::MulticastSwapShown_Implementation(const FVector_NetQuantize From, const FVector_NetQuantize To)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const FLinearColor Color = ChaosImpactBallTypes::GetColor(EChaosImpactBallType::Swap);
	for (const FVector At : {FVector(From), FVector(To)})
	{
		// (One sound for the pair: heard from where this screen's own player is, if it is one of the two.)
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::SwapWarp, At);
		AChaosImpactFxKit* Fx = AChaosImpactFxKit::Spawn(this, At);
		if (!Fx)
		{
			continue;
		}
		// A ring closing in at the feet, a short column of light, and sparks drawn up it (small and brief).
		FChaosImpactFxPiece Ring;
		Ring.Look = EChaosImpactFxLook::Ring;
		Ring.Location = FVector(0.0f, 0.0f, -80.0f);
		Ring.Life = 0.3f;
		Ring.SizeFrom = 260.0f;
		Ring.SizeTo = 70.0f;
		Ring.Color = Color;
		Ring.CoreColor = FLinearColor(0.95f, 0.96f, 1.0f);
		Ring.Intensity = 2.8f;
		Fx->Add(Ring);
		FChaosImpactFxPiece Column;
		Column.Location = FVector(0.0f, 0.0f, 10.0f);
		Column.Life = 0.26f;
		Column.SizeFrom = 110.0f;
		Column.SizeTo = 50.0f;
		Column.Width = 2.6f;
		Column.Color = Color;
		Column.CoreColor = FLinearColor(0.95f, 0.96f, 1.0f);
		Column.Intensity = 1.8f;
		Column.NoiseAmount = 0.2f;
		Fx->Add(Column);
		for (int32 Index = 0; Index < 8; ++Index)
		{
			const float Angle = FMath::FRandRange(0.0f, UE_TWO_PI);
			FChaosImpactFxPiece Spark;
			Spark.Look = EChaosImpactFxLook::Streak;
			Spark.Location = FVector(FMath::Cos(Angle) * 45.0f, FMath::Sin(Angle) * 45.0f, FMath::FRandRange(-70.0f, 20.0f));
			Spark.Velocity = FVector(0.0f, 0.0f, FMath::FRandRange(380.0f, 700.0f));
			Spark.Drag = 3.0f;
			Spark.Life = FMath::FRandRange(0.2f, 0.34f);
			Spark.SizeFrom = 80.0f;
			Spark.SizeTo = 24.0f;
			Spark.Width = 4.0f;
			Spark.Color = Color;
			Spark.CoreColor = FLinearColor(0.95f, 0.96f, 1.0f);
			Spark.Intensity = 3.0f;
			Fx->Add(Spark);
		}
	}
}

void AChaosImpactCharacter::ServerReportHookHit_Implementation(AChaosImpactHook* Hook)
{
	if (!IsValid(Hook) || bEliminated)
	{
		return;
	}
	TGuardValue<bool> ReportGuard(bApplyingReportedHit, true);
	Hook->TryApplyReportedHit(this);
}

void AChaosImpactCharacter::BeginHookPull(AChaosImpactHook* Hook)
{
	if (!IsValid(Hook) || bEliminated || HookPuller == Hook || IsMoveProof())
	{
		return;
	}
	HookPuller = Hook;
	HookPullSeconds = 0.0f;
	if (IsLocallyControlled())
	{
		if (bIsChargingThrow)
		{
			CancelChargingThrow();
		}
		GetCharacterMovement()->StopMovementImmediately();
		PlayControllerRumble(0.6f, 0.9f, 0.35f);
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Hook pull on %s (authority=%d local=%d)"), *GetNameSafe(GetPlayerState()), HasAuthority(),
		IsLocallyControlled());
}

void AChaosImpactCharacter::UpdateHookPull(const float DeltaSeconds)
{
	AChaosImpactHook* Hook = HookPuller.Get();
	if (!Hook || IsMoveProof())
	{
		HookPuller = nullptr;
		return;
	}
	HookPullSeconds += FMath::Clamp(DeltaSeconds, 0.0f, 0.1f);
	// Let go: the hook gone or (a moment after the catch) gone back without this player, down, broken free, or too long.
	const bool bLetGo = !IsValid(Hook) || bEliminated || bIsDashing || HookPullSeconds >= AChaosImpactHook::PullMaxSeconds
		|| (HookPullSeconds > 0.35f && Hook->GetPhase() == EChaosImpactHookPhase::Back);
	if (bLetGo || !IsLocallyControlled() || !GetWorld())
	{
		if (bLetGo)
		{
			HookPuller = nullptr;
		}
		return;
	}
	const FVector Target = Hook->GetPullTarget(GetActorLocation());
	const FVector Move(Target.X - GetActorLocation().X, Target.Y - GetActorLocation().Y, 0.0f);
	const float Step = AChaosImpactHook::PullSpeed * FMath::Clamp(DeltaSeconds, 0.0f, 0.1f);
	// Dragged along the floor: over a small step (lifted onto it, as walking steps up), else along a wall it meets.
	const bool bThrough = Hook->PassesWalls();
	const auto Drag = [this, bThrough](const FVector& Delta)
	{
		FHitResult Hit;
		// (貫通フック: through the walls it went through.)
		AddActorWorldOffset(Delta, !bThrough, &Hit);
		if (!Hit.bBlockingHit)
		{
			return;
		}
		const FVector Rest = Delta * (1.0f - Hit.Time);
		const FVector Before = GetActorLocation();
		const float Climb = FMath::Max(GetCharacterMovement()->MaxStepHeight, 45.0f) + 25.0f;
		FHitResult Up;
		AddActorWorldOffset(FVector(0.0f, 0.0f, Climb), true, &Up);
		const float Raised = static_cast<float>(GetActorLocation().Z - Before.Z);
		FHitResult Across;
		AddActorWorldOffset(Rest, true, &Across);
		if (FVector::Dist2D(GetActorLocation(), Before) > Rest.Size2D() * 0.5f)
		{
			// Over it: set down on top.
			FHitResult Down;
			AddActorWorldOffset(FVector(0.0f, 0.0f, -(Raised + 4.0f)), true, &Down);
			return;
		}
		// Too high to step: back down, and slid along the wall instead.
		SetActorLocation(Before, false);
		const FVector Wall = FVector(Hit.ImpactNormal.X, Hit.ImpactNormal.Y, 0.0f).GetSafeNormal();
		const FVector Slide = FVector::VectorPlaneProject(Rest, Wall);
		if (!Slide.IsNearlyZero())
		{
			AddActorWorldOffset(Slide, true);
		}
	};
	if (Move.Size2D() <= FMath::Max(Step, 12.0f))
	{
		Drag(Move);
		HookPuller = nullptr;
	}
	else
	{
		Drag(Move.GetSafeNormal2D() * Step);
	}
	bRumbleBlackHolePull = true;
	PreventClientMoveCombining();
}

void AChaosImpactCharacter::ServerReportTornadoHit_Implementation(AChaosImpactTornado* Tornado)
{
	if (!IsValid(Tornado) || bEliminated)
	{
		return;
	}
	TGuardValue<bool> ReportGuard(bApplyingReportedHit, true);
	Tornado->TryApplyReportedHit(this);
}

void AChaosImpactCharacter::StartWindKnockback(const FVector& Velocity, const float Seconds, const bool bLift)
{
	if (!IsLocallyControlled() || bEliminated || !GetWorld() || IsMoveProof())
	{
		return;
	}
	WindKnockbackVelocity = FVector(Velocity.X, Velocity.Y, 0.0f);
	WindKnockbackSeconds = FMath::Max(Seconds, 0.05f);
	WindKnockbackStartedAt = GetWorld()->GetTimeSeconds();
	UE_LOG(LogChaosImpact, Log, TEXT("Wind knockback on %s (authority=%d) from %s"), *GetNameSafe(GetPlayerState()), HasAuthority(),
		*GetActorLocation().ToCompactString());
	// Blown off the ground a little too.
	if (bLift && GetCharacterMovement() && GetCharacterMovement()->IsMovingOnGround())
	{
		LaunchCharacter(FVector(0.0f, 0.0f, 420.0f * AppliedJumpTempo), false, false);
	}
	PlayControllerRumble(0.6f, 0.9f, 0.25f);
}

void AChaosImpactCharacter::BeginWindCarry(AChaosImpactTornado* Tornado)
{
	if (!IsValid(Tornado) || bEliminated || !GetWorld() || WindCarrier == Tornado || IsMoveProof())
	{
		return;
	}
	WindCarrier = Tornado;
	WindCarryStartServerTime = GetSharedServerTime();
	const FVector Offset = GetActorLocation() - Tornado->GetCenter();
	WindCarryAngle = FMath::Atan2(static_cast<float>(Offset.Y), static_cast<float>(Offset.X));
	WindCarryRadius = FMath::Max(static_cast<float>(Offset.Size2D()), 40.0f);
	if (IsLocallyControlled())
	{
		if (bIsChargingThrow)
		{
			CancelChargingThrow();
		}
		GetCharacterMovement()->StopMovementImmediately();
		PlayControllerRumble(0.5f, 0.8f, WindCarrySeconds);
	}
	if (HasAuthority())
	{
		ForceNetUpdate();
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Wind carry on %s (authority=%d local=%d)"), *GetNameSafe(GetPlayerState()), HasAuthority(),
		IsLocallyControlled());
}

bool AChaosImpactCharacter::IsMoveInputIgnored() const
{
	return Super::IsMoveInputIgnored() || WindCarrier != nullptr || (Tackle && Tackle->IsBusy());
}

void AChaosImpactCharacter::UpdateWindCarry(const float DeltaSeconds)
{
	const auto RestMesh = [this]()
	{
		if (bWindCarryPosed && GetMesh())
		{
			GetMesh()->SetRelativeLocationAndRotation(MeshRestLocation, MeshRestRotation);
		}
		bWindCarryPosed = false;
	};
	AChaosImpactTornado* Tornado = WindCarrier.Get();
	if (!Tornado || IsMoveProof())
	{
		WindCarrier = nullptr;
		RestMesh();
		return;
	}
	const float Elapsed = FMath::Max(0.0f, static_cast<float>(GetSharedServerTime() - WindCarryStartServerTime));
	if (bEliminated || !IsValid(Tornado) || Elapsed >= WindCarrySeconds || !GetWorld())
	{
		if (IsLocallyControlled() && IsValid(Tornado) && !bEliminated)
		{
			// Thrown out of the funnel, along its whirl.
			FVector Outward = (GetActorLocation() - Tornado->GetCenter()).GetSafeNormal2D();
			if (Outward.IsNearlyZero())
			{
				Outward = GetActorForwardVector().GetSafeNormal2D();
			}
			StartWindKnockback((Outward + FVector::CrossProduct(FVector::UpVector, Outward) * 0.5f).GetSafeNormal2D() * 1200.0f, 0.4f);
		}
		WindCarrier = nullptr;
		RestMesh();
		return;
	}
	const float Progress = Elapsed / WindCarrySeconds;
	if (IsLocallyControlled())
	{
		// Drawn in toward the funnel and whirled round it, faster as it goes on.
		const float Delta = FMath::Clamp(DeltaSeconds, 0.0f, 0.1f);
		WindCarryAngle += (7.0f + 6.0f * Progress) * Delta;
		WindCarryRadius = FMath::FInterpTo(WindCarryRadius, 55.0f, Delta, 6.0f);
		const FVector Target = Tornado->GetCenter()
			+ FVector(FMath::Cos(WindCarryAngle) * WindCarryRadius, FMath::Sin(WindCarryAngle) * WindCarryRadius, 0.0f);
		const FVector Move(Target.X - GetActorLocation().X, Target.Y - GetActorLocation().Y, 0.0f);
		AddActorWorldOffset(Move, true);
		bRumbleBlackHolePull = true;
		PreventClientMoveCombining();
	}
	// Everyone sees the body lifted and spinning in the wind.
	if (USkeletalMeshComponent* Body = GetMesh())
	{
		if (!bWindCarryPosed)
		{
			MeshRestLocation = Body->GetRelativeLocation();
			MeshRestRotation = Body->GetRelativeRotation();
			bWindCarryPosed = true;
		}
		const float Lift = 160.0f * FMath::Sin(FMath::Min(Progress * 1.15f, 1.0f) * UE_PI * 0.5f)
			* (Progress > 0.8f ? 1.0f - (Progress - 0.8f) / 0.2f * 0.6f : 1.0f);
		Body->SetRelativeLocationAndRotation(MeshRestLocation + FVector(0.0f, 0.0f, Lift),
			MeshRestRotation + FRotator(0.0f, Elapsed * 1300.0f, 0.0f));
	}
}

void AChaosImpactCharacter::UpdateWindKnockback(const float DeltaSeconds)
{
	if (!IsLocallyControlled() || DeltaSeconds <= 0.0f || !GetWorld() || WindKnockbackSeconds <= 0.0f)
	{
		return;
	}
	if (IsMoveProof())
	{
		WindKnockbackSeconds = 0.0f;
		return;
	}
	const float Elapsed = static_cast<float>(GetWorld()->GetTimeSeconds() - WindKnockbackStartedAt);
	if (bEliminated || Elapsed >= WindKnockbackSeconds)
	{
		WindKnockbackSeconds = 0.0f;
		return;
	}
	// Strongest at once, easing out.
	const float Remaining = 1.0f - Elapsed / WindKnockbackSeconds;
	AddActorWorldOffset(WindKnockbackVelocity * (Remaining * Remaining * 1.6f) * DeltaSeconds, true);
	bRumbleBlackHolePull = true;
	PreventClientMoveCombining();
}

void AChaosImpactCharacter::ClientTeleportTo_Implementation(FVector_NetQuantize Location, FRotator Rotation)
{
	// (Flying on its anchor on this machine: the flight would carry it straight back.)
	if (bAnchorZipping)
	{
		EndAnchorZip(false);
	}
	SetActorLocationAndRotation(Location, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
	GetCharacterMovement()->StopMovementImmediately();
	SnapCameraToCharacter();
}

void AChaosImpactCharacter::NotifyServerTeleport()
{
	if (!IsRemotePlayerOnServer() || !GetWorld())
	{
		return;
	}
	// Moves already in flight still carry the old position; ignore them briefly so the teleport sticks: one round
	// trip (the teleport going out, the last moves sent before it arrived there coming back) and a little more.
	// Two round trips held a guest on a slow line still, their own moves pushed back, for over two seconds.
	ServerAuthoritativeUntil = GetWorld()->GetTimeSeconds()
		+ FMath::Max(ServerTeleportAuthoritySeconds, GetNetworkRoundTripSeconds() + 0.25f);
	UpdateMovementAuthority();
	ClientTeleportTo(GetActorLocation(), GetActorRotation());
}

void AChaosImpactCharacter::UpdateMovementAuthority()
{
	if (!IsRemotePlayerOnServer() || !GetWorld())
	{
		return;
	}
	const bool bTrustClient = !bEliminated && !IsInBallForm() && GetWorld()->GetTimeSeconds() >= ServerAuthoritativeUntil;
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bIgnoreClientMovementErrorChecksAndCorrection = bTrustClient;
	Movement->bServerAcceptClientAuthoritativePosition = bTrustClient;
}

AChaosImpactBall* AChaosImpactCharacter::TakePredictedThrowBall()
{
	AChaosImpactBall* Predicted = PredictedThrowBall.Get();
	PredictedThrowBall.Reset();
	if (!IsValid(Predicted))
	{
		return nullptr;
	}
	// Only a recent prediction can belong to the server ball that has just started flying.
	if (!GetWorld() || GetWorld()->GetTimeSeconds() - PredictedThrowSpawnedAt > 1.5)
	{
		Predicted->Destroy();
		return nullptr;
	}
	return Predicted;
}

void AChaosImpactCharacter::ClaimPickupFromClient(AChaosImpactBall* Ball, const bool bContested)
{
	if (HasAuthority() || !IsLocallyControlled() || bEliminated || !IsValid(Ball)
		|| CarriedBallCount >= MaximumCarriedBalls || IsEliminationPredicted())
	{
		return;
	}
	// Predicted: the ball is in hand the moment it is touched on this screen.
	PendingBallActions.Add(static_cast<int8>(1 + static_cast<int32>(Ball->GetBallType())));
	PendingPickupContested.Add(bContested);
	PendingPickupTypes.Add(static_cast<uint8>(Ball->GetBallType()));
	RefreshPredictedBallCount();
	ServerClaimPickup(Ball);
}

void AChaosImpactCharacter::ServerClaimPickup_Implementation(AChaosImpactBall* Ball)
{
	// Generous reach: this copy of the player can trail the owner's own screen by a round trip, and a rolling ball
	// has rolled on meanwhile.
	// (The copy here trails the player's own screen by half their round trip, more when their moves are lost on the way:
	// a run's worth of that is allowed too, or a slow or lossy line had its pickups refused as too far.)
	const float OwnTrail = GetCharacterMovement()->MaxWalkSpeed * (GetNetworkRoundTripSeconds() * 0.5f + 0.2f);
	const float MaxClaimDistance = IsValid(Ball) ? FMath::Min(320.0f + static_cast<float>(Ball->GetVelocity().Size2D())
		* (GetNetworkRoundTripSeconds() + 0.1f) + OwnTrail, 1400.0f) : 320.0f;
	// When this player touched it on their own screen: the claim left at once, half a round trip ago (reaching back
	// no further than AChaosImpactBall::FairTouchReachSeconds).
	const double TouchTime = GetSharedServerTime()
		- FMath::Min(static_cast<double>(GetNetworkRoundTripSeconds()) * 0.5, AChaosImpactBall::FairTouchReachSeconds);
	const bool bTakeOver = IsValid(Ball) && Ball->CanTakeOverPickup(this, TouchTime);
	const TCHAR* RejectReason = !IsValid(Ball) ? TEXT("ball gone")
		: bEliminated ? TEXT("eliminated")
		: CarriedBallCount >= MaximumCarriedBalls ? TEXT("hands full")
		: !bTakeOver && Ball->IsPickupTaken() ? TEXT("someone touched it first")
		: !bTakeOver && !Ball->IsPickupAvailable() ? TEXT("not available yet")
		: FVector::Dist2D(Ball->GetActorLocation(), GetActorLocation()) > MaxClaimDistance ? TEXT("too far")
		: nullptr;
	const bool bAccepted = !RejectReason && (bTakeOver ? Ball->TakeOverPickup(this, TouchTime) : Ball->ConsumePickupAt(this, TouchTime));
	UE_LOG(LogChaosImpact, Log, TEXT("Pickup claim %s for %s (balls=%d%s%s)"),
		bAccepted ? TEXT("accepted") : TEXT("rejected"), *GetName(), CarriedBallCount,
		RejectReason ? TEXT(", ") : TEXT(""), RejectReason ? RejectReason : TEXT(""));
	// (A ball someone else has taken is not shown again on this screen: it is going.)
	ClientPickupResolved(bAccepted, CarriedBallCount, CarriedBallTypes, bAccepted || !IsValid(Ball) || Ball->IsPickupTaken() ? nullptr : Ball);
}

void AChaosImpactCharacter::ClientPickupResolved_Implementation(const bool bAccepted,
	const int32 ServerBallCount, const uint16 ServerBallTypes, AChaosImpactBall* Ball)
{
	ResolveOldestBallAction(ServerBallCount, ServerBallTypes);
	if (!PendingPickupContested.IsEmpty())
	{
		PendingPickupContested.RemoveAt(0);
	}
	if (!PendingPickupTypes.IsEmpty())
	{
		const uint8 Kind = PendingPickupTypes[0];
		PendingPickupTypes.RemoveAt(0);
		if (bAccepted)
		{
			ChaosImpactRecords::NotePickup(this, static_cast<EChaosImpactBallType>(Kind));
		}
	}
	if (!bAccepted && IsValid(Ball))
	{
		Ball->CancelLocalPickupClaim();
	}
	if (bThrowAwaitingPickup && GetPendingPickupCount() == 0)
	{
		bThrowAwaitingPickup = false;
		if (CarriedBallCount > 0 && !bEliminated && !IsEliminationPredicted() && !IsIceFrozen())
		{
			UE_LOG(LogChaosImpact, Log, TEXT("Throw released after pickup confirmation"));
			ReleaseThrowNow(AwaitingThrowChargeAlpha);
		}
		else
		{
			UE_LOG(LogChaosImpact, Log, TEXT("Throw cancelled: the ball was taken by someone else first"));
		}
	}
}

void AChaosImpactCharacter::ClientThrowResolved_Implementation(const bool bAccepted, const int32 ServerBallCount,
	const uint16 ServerBallTypes)
{
	if (!bAccepted)
	{
		GetWorldTimerManager().ClearTimer(ThrowReleaseTimer);
		bThrowReleasePending = false;
		if (AChaosImpactBall* Cosmetic = PendingThrowBall.Get())
		{
			Cosmetic->Destroy();
		}
		PendingThrowBall.Reset();
		if (AChaosImpactBall* Predicted = PredictedThrowBall.Get())
		{
			Predicted->Destroy();
		}
		PredictedThrowBall.Reset();
	}
	ResolveOldestBallAction(ServerBallCount, ServerBallTypes);
}

void AChaosImpactCharacter::ClientBallCountReset_Implementation(const int32 ServerBallCount,
	const uint16 ServerBallTypes)
{
	// Arrives in the same ordered stream as the answers, so pending changes still apply on top.
	ServerAnsweredBallCount = ServerBallCount;
	ServerAnsweredBallTypes = ServerBallTypes;
	RefreshPredictedBallCount();
}

void AChaosImpactCharacter::ServerSwapBalls_Implementation()
{
	if (!bEliminated && CarriedBallCount >= 2)
	{
		SwapCarriedBalls();
		UpdateBallPresentation();
	}
	// Always answered, even when nothing changed, so the client's queued swap is resolved in order.
	ClientSwapResolved(CarriedBallCount, CarriedBallTypes);
}

void AChaosImpactCharacter::ServerDropBall_Implementation()
{
	if (CanDropBall())
	{
		DropFrontBall();
	}
	// Always answered, like a swap, so the client's queued drop is resolved in order.
	ClientSwapResolved(CarriedBallCount, CarriedBallTypes);
}

void AChaosImpactCharacter::ClientSwapResolved_Implementation(const int32 ServerBallCount,
	const uint16 ServerBallTypes)
{
	ResolveOldestBallAction(ServerBallCount, ServerBallTypes);
}

int32 AChaosImpactCharacter::GetPendingPickupCount() const
{
	int32 Pickups = 0;
	for (const int8 Action : PendingBallActions)
	{
		Pickups += Action > 0 ? 1 : 0;
	}
	return Pickups;
}

void AChaosImpactCharacter::RefreshPredictedBallCount()
{
	// Replay the waiting pickups (append their type) and throws (take slot 0) over the last answer.
	TArray<EChaosImpactBallType, TInlineAllocator<4>> Types;
	const int32 Answered = FMath::Clamp(ServerAnsweredBallCount, 0, MaximumCarriedBalls);
	for (int32 Slot = 0; Slot < Answered; ++Slot)
	{
		Types.Add(ChaosImpactBallTypes::GetPackedSlot(ServerAnsweredBallTypes, Slot));
	}
	for (const int8 Action : PendingBallActions)
	{
		if (Action > 0)
		{
			if (Types.Num() < MaximumCarriedBalls)
			{
				Types.Add(ChaosImpactBallTypes::FromIndex(Action - 1));
			}
		}
		else if (Action == -2)
		{
			if (Types.Num() >= 2)
			{
				Types.Swap(0, 1);
			}
		}
		else if (Action < 0 && !Types.IsEmpty())
		{
			Types.RemoveAt(0);
			if (Action == -5 && !Types.IsEmpty())
			{
				// A fused throw: both balls.
				Types.RemoveAt(0);
			}
		}
	}
	const uint16 PackedTypes = ChaosImpactBallTypes::Pack(Types);
	if (Types.Num() != CarriedBallCount || PackedTypes != CarriedBallTypes)
	{
		CarriedBallCount = Types.Num();
		CarriedBallTypes = PackedTypes;
		UpdateBallPresentation();
	}
}

void AChaosImpactCharacter::ResolveOldestBallAction(const int32 ServerBallCount, const uint16 ServerBallTypes)
{
	if (!PendingBallActions.IsEmpty())
	{
		PendingBallActions.RemoveAt(0);
	}
	ServerAnsweredBallCount = ServerBallCount;
	ServerAnsweredBallTypes = ServerBallTypes;
	RefreshPredictedBallCount();
}

void AChaosImpactCharacter::ClientAddStamina_Implementation(const float Amount)
{
	Stamina = FMath::Clamp(Stamina + Amount, 0.0f, MaxStamina);
}

void AChaosImpactCharacter::TickDevAutoInput()
{
	// Held by the VS opening and results like real input, or the test player walks through them.
	if (bEliminated || !GetWorld() || IsMatchInputLocked())
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	// Walk to the nearest free ball while there is room in hand, otherwise toward the nearest opponent.
	AActor* Goal = nullptr;
	float GoalDistance = TNumericLimits<float>::Max();
	if (CarriedBallCount < MaximumCarriedBalls)
	{
		for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
		{
			const float Distance = FVector::Dist2D(It->GetActorLocation(), GetActorLocation());
			if (It->IsPickup() && !It->IsHidden() && Distance < GoalDistance)
			{
				GoalDistance = Distance;
				Goal = *It;
			}
		}
	}
	AChaosImpactCharacter* Opponent = nullptr;
	float OpponentDistance = TNumericLimits<float>::Max();
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		const float Distance = FVector::Dist2D(It->GetActorLocation(), GetActorLocation());
		if (*It != this && !It->IsEliminated() && Distance < OpponentDistance)
		{
			OpponentDistance = Distance;
			Opponent = *It;
		}
	}
	// With a ball in hand, close in to throwing range first (a fight, not two players throwing from afar).
	if (Opponent && ((CarriedBallCount > 0 && OpponentDistance > 1100.0f) || (!Goal && OpponentDistance > 700.0f)))
	{
		Goal = Opponent;
	}
	if (Now < DevDetourUntil)
	{
		AddMovementInput(DevDetourDirection, 1.0f);
		LastMoveDirection = DevDetourDirection;
	}
	else if (Goal)
	{
		const FVector Direction = (Goal->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		AddMovementInput(Direction, 1.0f);
		LastMoveDirection = Direction;
		// Hardly moving while trying to: a wall or a ledge is in the way; go round it sideways for a moment.
		if (GetVelocity().Size2D() < 120.0f)
		{
			if (DevSlowSince < 0.0)
			{
				DevSlowSince = Now;
			}
			else if (Now - DevSlowSince > 0.4)
			{
				DevDetourDirection = (FVector::CrossProduct(FVector::UpVector, Direction) * (FMath::RandBool() ? 1.0f : -1.0f)
					- Direction * 0.4f).GetSafeNormal2D();
				DevDetourUntil = Now + FMath::FRandRange(0.6, 1.2);
				DevSlowSince = -1.0;
			}
		}
		else
		{
			DevSlowSince = -1.0;
		}
	}
	else if (Opponent)
	{
		// In range: sidestep back and forth, as a player keeps moving to be hard to hit.
		const FVector Toward = (Opponent->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Toward) * (FMath::Sin(Now * 1.7) > 0.0 ? 1.0f : -1.0f);
		AddMovementInput(Side, 1.0f);
		LastMoveDirection = Side;
	}
	if (Opponent)
	{
		// Aim where they will be when the ball gets there.
		const float Speed = FMath::Max(GetThrowSpeedForCharge(0.6f, false), 1.0f);
		FVector Velocity = Opponent->GetVelocity();
		Velocity.Z = 0.0f;
		SetAIAimDirection(Opponent->GetActorLocation() + Velocity * (OpponentDistance / Speed) - GetActorLocation());
	}
	if (bIsChargingThrow && Now >= DevReleaseAt)
	{
		ReleaseChargedThrow();
	}
	else if (!bIsChargingThrow && Opponent && CarriedBallCount > 0 && Now >= DevNextThrowAt && OpponentDistance < 1800.0f)
	{
		StartChargingThrow();
		DevReleaseAt = Now + 0.45;
		DevNextThrowAt = Now + 1.4;
	}
	else if (!bIsChargingThrow && Opponent && OpponentDistance < 330.0f && Now >= DevNextThrowAt)
	{
		// Close: a tackle.
		Tackle->Request();
		DevNextThrowAt = Now + 1.2;
	}
	if (Now >= DevNextDashAt && CanDashNow())
	{
		LastMoveDirection = FVector(FMath::FRandRange(-1.0f, 1.0f), FMath::FRandRange(-1.0f, 1.0f), 0.0f)
			.GetSafeNormal2D();
		StartDash();
		DevNextDashAt = Now + 2.5;
	}
}

FVector AChaosImpactCharacter::GetPastLocation(const float SecondsAgo) const
{
	if (SecondsAgo <= 0.0f || PastLocations.IsEmpty() || !GetWorld())
	{
		return GetActorLocation();
	}
	const double When = GetWorld()->GetTimeSeconds() - SecondsAgo;
	for (int32 Index = PastLocations.Num() - 1; Index > 0; --Index)
	{
		const TPair<double, FVector>& Later = PastLocations[Index];
		const TPair<double, FVector>& Earlier = PastLocations[Index - 1];
		if (Earlier.Key <= When)
		{
			const double Span = Later.Key - Earlier.Key;
			return Span > 0.0 ? FMath::Lerp(Earlier.Value, Later.Value, static_cast<float>((When - Earlier.Key) / Span)) : Later.Value;
		}
	}
	return PastLocations[0].Value;
}

float AChaosImpactCharacter::GetRemoteViewDelay(const AChaosImpactCharacter* Thrower)
{
	// Late by the trip here plus the smoothing, less the lead (UpdatePresentationLead, about 0.3 of the round trip):
	// about a fifth of the round trip and a tenth of a second. Never more than this, so a throw at a CPU long gone
	// from there is not counted.
	if (!Thrower || !Thrower->IsRemotePlayerOnServer())
	{
		return 0.0f;
	}
	return FMath::Clamp(Thrower->GetNetworkRoundTripSeconds() * 0.2f + 0.1f, 0.0f, 0.45f);
}

float AChaosImpactCharacter::GetNetworkRoundTripSeconds() const
{
	const APlayerState* State = GetPlayerState();
	return State ? FMath::Clamp(State->GetPingInMilliseconds() / 1000.0f, 0.0f, 1.0f) : 0.0f;
}

bool AChaosImpactCharacter::IsEliminationPredicted() const
{
	// Expires by itself if the server refused the reported hit.
	return !HasAuthority() && !bEliminated && GetWorld()
		&& GetWorld()->GetTimeSeconds() < PredictedHealthUntil
		&& FMath::Min(PredictedHealth, Health) <= 0.0f;
}

FVector AChaosImpactCharacter::GetPresentationLocation() const
{
	const USkeletalMeshComponent* CharacterMesh = GetMesh();
	return CharacterMesh
		? CharacterMesh->GetComponentLocation() - GetActorQuat().RotateVector(CachedBaseTranslationOffset)
		: GetActorLocation();
}

void AChaosImpactCharacter::TraceNetPresentation(const float DeltaSeconds)
{
#if !UE_BUILD_SHIPPING
	// Development (-CINetTrace): every machine logs where it draws each character against the shared server
	// clock. A player's own machine (and the host, for CPUs) gives the true position, so comparing the logs
	// shows how far behind or off each remote player looks on every other screen.
	static const bool bTraceEnabled = FParse::Param(FCommandLine::Get(), TEXT("CINetTrace"));
	if (!bTraceEnabled || GetNetMode() == NM_Standalone || !GetWorld())
	{
		return;
	}
	NetTraceSeconds += DeltaSeconds;
	if (NetTraceSeconds < 0.05f)
	{
		return;
	}
	NetTraceSeconds = 0.0f;
	const APlayerState* State = GetPlayerState();
	if (!State || bEliminated)
	{
		return;
	}
	const bool bOwnTruth = IsLocallyControlled();
	const FVector Drawn = bOwnTruth ? GetActorLocation() : GetPresentationLocation();
	// wall: the machine's clock, shared by every game on one PC (the test runs them side by side), so what each
	// screen draws can be compared at the same real moment.
	UE_LOG(LogChaosImpact, Log, TEXT("NetTrace t=%.3f who=%s own=%d x=%.1f y=%.1f rtt=%.0f wall=%.3f"), GetSharedServerTime(),
		*State->GetPlayerName(), bOwnTruth ? 1 : 0, Drawn.X, Drawn.Y, GetNetworkRoundTripSeconds() * 1000.0f,
		FPlatformTime::Seconds());
#endif
}

void AChaosImpactCharacter::UpdatePresentationLead(const float DeltaSeconds)
{
	USkeletalMeshComponent* CharacterMesh = GetMesh();
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (!CharacterMesh || !Movement || CharacterMesh->IsSimulatingPhysics())
	{
		return;
	}
	FVector TargetLead = FVector::ZeroVector;
	const bool bDrawnFromNetwork = GetNetMode() != NM_Standalone && !IsLocallyControlled()
		&& (GetLocalRole() == ROLE_SimulatedProxy || IsRemotePlayerOnServer());
	// How late this copy is: the way from its owner to the host (half their round trip) and, on a client's screen,
	// on from the host to here (half this screen's own round trip). The host's own player has no round trip, so on
	// a client the host was not led at all before.
	float ViewerRoundTrip = 0.0f;
	if (!HasAuthority() && GetWorld())
	{
		const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
		const APlayerState* ViewerState = Viewer ? Viewer->PlayerState.Get() : nullptr;
		ViewerRoundTrip = ViewerState ? FMath::Clamp(ViewerState->GetPingInMilliseconds() / 1000.0f, 0.0f, 1.0f) : 0.0f;
	}
	const float PathRoundTrip = GetNetworkRoundTripSeconds() + ViewerRoundTrip;
	if (bDrawnFromNetwork)
	{
		// The slower the connection, the more its updates bunch up and spread out: smooth over longer so they never
		// show as little jumps (the lead below makes up for the extra delay).
		const float Smoothing = FMath::Lerp(0.06f, 0.15f, FMath::Clamp((PathRoundTrip - 0.08f) / 0.35f, 0.0f, 1.0f));
		UCharacterMovementComponent* SmoothedMovement = GetCharacterMovement();
		SmoothedMovement->NetworkSimulatedSmoothLocationTime = Smoothing;
		SmoothedMovement->ListenServerNetworkSimulatedSmoothLocationTime = Smoothing;
		// A slow or lossy line brings its news in bunches: a step that big is still glided over, not shown as a warp
		// (the engine's own limits, 2.5 m and 3.8 m, are for a good line).
		const float Slow = FMath::Clamp((PathRoundTrip - 0.15f) / 0.6f, 0.0f, 1.0f);
		SmoothedMovement->NetworkMaxSmoothUpdateDistance = FMath::Lerp(256.0f, 700.0f, Slow);
		SmoothedMovement->NetworkNoSmoothUpdateDistance = FMath::Lerp(384.0f, 1500.0f, Slow);
	}
	if (bDrawnFromNetwork && !bEliminated)
	{
		// This copy trails the player's own screen by their round trip plus smoothing; draw it that far ahead.
		const float SmoothingLag = HasAuthority()
			? Movement->ListenServerNetworkSimulatedSmoothLocationTime
			: Movement->NetworkSimulatedSmoothLocationTime;
		// Measured at ~250 ms ping (NetTrace): leading by the whole delay overshoots every turn and stop, and
		// leading by the smoothing time only pushes host-moved characters (the host, CPUs) ahead of where they
		// are. About half the player's round trip gave the smallest error.
		float LeadScale = PresentationLeadShareOfPing;
		float SmoothingShare = 0.0f;
#if !UE_BUILD_SHIPPING
		// Development (-CILeadScale=, -CISmoothLead=): tries other shares when measuring online lag.
		static const float DevLeadScale = []()
		{
			float Value = PresentationLeadShareOfPing;
			FParse::Value(FCommandLine::Get(), TEXT("CILeadScale="), Value);
			return Value;
		}();
		static const float DevSmoothingShare = []()
		{
			float Value = 0.0f;
			FParse::Value(FCommandLine::Get(), TEXT("CISmoothLead="), Value);
			return Value;
		}();
		LeadScale = DevLeadScale;
		SmoothingShare = DevSmoothingShare;
#endif
		// (A slow line may be led further: at a second's round trip the copy is over half a second behind.)
		const float SlowLine = FMath::Clamp((PathRoundTrip - 0.3f) / 0.7f, 0.0f, 1.0f);
		float MaxLeadSeconds = FMath::Lerp(MaxPresentationLeadSeconds, SlowLinePresentationLeadSeconds, SlowLine);
		float MaxLeadDistance = FMath::Lerp(MaxPresentationLeadDistance, SlowLinePresentationLeadDistance, SlowLine);
#if !UE_BUILD_SHIPPING
		// Development (-CILeadMaxSeconds=, -CILeadMaxDistance=): other limits when measuring online lag.
		static const float DevMaxSeconds = []() { float Value = 0.0f; FParse::Value(FCommandLine::Get(), TEXT("CILeadMaxSeconds="), Value); return Value; }();
		static const float DevMaxDistance = []() { float Value = 0.0f; FParse::Value(FCommandLine::Get(), TEXT("CILeadMaxDistance="), Value); return Value; }();
		MaxLeadSeconds = DevMaxSeconds > 0.0f ? DevMaxSeconds : MaxLeadSeconds;
		MaxLeadDistance = DevMaxDistance > 0.0f ? DevMaxDistance : MaxLeadDistance;
#endif
		// (What a rough line's buffer holds the body back by is led for as well, most of it.)
		const float BufferLead = NetPathDelay * 0.7f;
		const float LeadSeconds = FMath::Clamp(PathRoundTrip * LeadScale + SmoothingLag * SmoothingShare + BufferLead,
			0.0f, MaxLeadSeconds + BufferLead);
		FVector HorizontalVelocity = GetVelocity();
		HorizontalVelocity.Z = 0.0f;
		if (!IsDashingForPresentation())
		{
			HorizontalVelocity = HorizontalVelocity.GetClampedToMaxSize(Movement->MaxWalkSpeed * 1.1f);
		}
		TargetLead = (HorizontalVelocity * LeadSeconds).GetClampedToMaxSize(MaxLeadDistance + 600.0f * BufferLead);
	}
	// A turn or a stop swings the lead the other way: never faster than a walk, so it never shows as a jump.
	const FVector BlendedLead = FMath::VInterpTo(PresentationLeadWorld, TargetLead, DeltaSeconds, PresentationLeadBlendSpeed);
	PresentationLeadWorld = bEliminated ? FVector::ZeroVector
		: PresentationLeadWorld + (BlendedLead - PresentationLeadWorld).GetClampedToMaxSize(MaxPresentationLeadChangeSpeed * DeltaSeconds);
	// Uneven steps: whatever the copy moved beyond (or short of) its own speed this frame is taken up by the glide
	// and let out over about a tenth of a second. A big jump (respawn, teleport) is shown at once. Only on the host:
	// a client's copies of others are already smoothed by their movement (the host's copy of a remote player is
	// simply put where that player says it is, update by update).
	const FVector ActorLocation = GetActorLocation();
	bool bGlide = IsRemotePlayerOnServer();
#if !UE_BUILD_SHIPPING
	// Development (-CIGlideAll): clients' copies of others glide too (to compare when measuring online lag).
	static const bool bDevGlideAll = FParse::Param(FCommandLine::Get(), TEXT("CIGlideAll"));
	bGlide = bGlide || (bDevGlideAll && bDrawnFromNetwork);
#endif
	if (bGlide && !bEliminated && bPresentationHasLast && DeltaSeconds > 0.0f)
	{
		FVector Step = ActorLocation - PresentationLastActorLocation;
		FVector Expected = GetVelocity() * DeltaSeconds;
		Step.Z = 0.0f;
		Expected.Z = 0.0f;
		const FVector Surprise = Step - Expected;
		// (A slow line's steps come bigger: glided over up to further, and only a far bigger jump is a real teleport.)
		const float SlowSteps = FMath::Clamp((GetNetworkRoundTripSeconds() - 0.15f) / 0.6f, 0.0f, 1.0f);
		PresentationGlideWorld = Surprise.SizeSquared() < FMath::Square(FMath::Lerp(400.0f, 1200.0f, SlowSteps))
			? (PresentationGlideWorld - Surprise).GetClampedToMaxSize(FMath::Lerp(160.0f, 600.0f, SlowSteps)) : FVector::ZeroVector;
		PresentationGlideWorld *= FMath::Exp(-PresentationGlideRate * DeltaSeconds);
	}
	else
	{
		PresentationGlideWorld = FVector::ZeroVector;
	}
	PresentationLastActorLocation = ActorLocation;
	bPresentationHasLast = true;
	UpdateNetPathBuffer(DeltaSeconds, bDrawnFromNetwork && !bEliminated);
	// (Drawn from the buffer, the uneven steps are evened out there: the glide is not added on top.)
	const float Buffered = FMath::Clamp((NetPathDelay - 0.02f) / 0.04f, 0.0f, 1.0f);
	const FVector NewBase = CachedBaseTranslationOffset
		+ GetActorQuat().UnrotateVector(PresentationLeadWorld + PresentationGlideWorld * (1.0f - Buffered) + PresentationBufferWorld);
	if (!NewBase.Equals(BaseTranslationOffset, 0.01f))
	{
		// Keep movement smoothing's current offset and only swap the lead underneath it.
		CharacterMesh->SetRelativeLocation(CharacterMesh->GetRelativeLocation() - BaseTranslationOffset + NewBase);
		BaseTranslationOffset = NewBase;
	}
}

void AChaosImpactCharacter::UpdateNetPathBuffer(const float DeltaSeconds, const bool bDrawnFromNetwork)
{
	UWorld* World = GetWorld();
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	// Host: the time sent with every position (it changes whenever the character does).
	// (Not for a replay's recording: its playback smooths the characters itself, without a guest's wait for late packets.)
	if (HasAuthority() && World && GetNetMode() != NM_Standalone && !GetVelocity().IsNearlyZero(1.0f))
	{
		NetPathServerTime = static_cast<float>(World->GetTimeSeconds());
	}
#if !UE_BUILD_SHIPPING
	// Development (-CINoJitterBuffer): as before, to compare when measuring.
	static const bool bDevOff = FParse::Param(FCommandLine::Get(), TEXT("CINoJitterBuffer"));
#else
	constexpr bool bDevOff = false;
#endif
	if (!bDrawnFromNetwork || !World || !Movement || bDevOff)
	{
		NetPath.Reset();
		NetPathLastSource = -1.0;
		bNetPathClockValid = false;
		NetPathLateness = NetPathDelay = 0.0f;
		PresentationBufferWorld = FVector::ZeroVector;
		return;
	}
	// When the position now here was true at its sender.
	double Source = 0.0;
	if (HasAuthority())
	{
		const FNetworkPredictionData_Server_Character* ServerData = Movement->HasPredictionData_Server()
			? static_cast<const FNetworkPredictionData_Server_Character*>(Movement->GetPredictionData_Server()) : nullptr;
		Source = ServerData ? ServerData->CurrentClientTimeStamp : 0.0;
	}
	else
	{
		Source = NetPathServerTime;
	}
	const double Now = World->GetTimeSeconds();
	const FVector Here = GetActorLocation();
	if (Source > 0.0 && Source != NetPathLastSource)
	{
		// (The sender's clock started again, or a real teleport: nothing before it is of use.)
		const bool bRestart = Source < NetPathLastSource - 1.0 || (!NetPath.IsEmpty() && FVector::DistSquared2D(NetPath.Last().Location, Here) > FMath::Square(900.0f));
		if (bRestart)
		{
			NetPath.Reset();
			bNetPathClockValid = false;
			NetPathLateness = 0.0f;
		}
		NetPathLastSource = Source;
		const double Sample = Now - Source;
		if (!bNetPathClockValid || Sample < NetPathClockOffset)
		{
			NetPathClockOffset = Sample;
			bNetPathClockValid = true;
		}
		else
		{
			// (Followed upward slowly: a line that has become slower for good is not taken for lateness for ever.)
			NetPathClockOffset += (Sample - NetPathClockOffset) * 0.004;
		}
		NetPathLateness = FMath::Max(NetPathLateness, static_cast<float>(Sample - NetPathClockOffset));
		if (NetPath.IsEmpty() || Source > NetPath.Last().SourceTime)
		{
			NetPath.Add({Source, Here});
		}
		while (NetPath.Num() > 2 && NetPath[1].SourceTime < Source - 1.5)
		{
			NetPath.RemoveAt(0);
		}
	}
	// The lateness lately: held, then let fall slowly (a tenth of a second in five), so one late bunch does not have the
	// body hurrying back at once. Under a frame or two of it, nothing is held back.
	NetPathLateness = FMath::Max(0.0f, NetPathLateness - 0.02f * DeltaSeconds);
	const float WantedDelay = NetPathLateness < 0.035f ? 0.0f : FMath::Min(NetPathLateness + 0.02f, MaxNetPathDelay);
	// (Its change is slow too: it shows only as the body running a tenth slower or faster for a moment.)
	NetPathDelay = FMath::FInterpConstantTo(NetPathDelay, WantedDelay, DeltaSeconds, 0.12f);
	if (NetPathDelay <= 0.0f || NetPath.Num() < 2 || !bNetPathClockValid)
	{
		PresentationBufferWorld = FVector::ZeroVector;
		return;
	}
	// Where it was, at its sender, that long ago (between two positions kept; past the newest, carried on its way for
	// up to a fifth of a second).
	const double Play = Now - NetPathClockOffset - NetPathDelay;
	FVector Drawn = Here;
	if (Play >= NetPath.Last().SourceTime)
	{
		FVector Velocity = GetVelocity();
		Velocity.Z = 0.0f;
		Drawn = NetPath.Last().Location + Velocity * static_cast<float>(FMath::Min(Play - NetPath.Last().SourceTime, 0.2));
	}
	else
	{
		for (int32 Index = NetPath.Num() - 1; Index > 0; --Index)
		{
			if (NetPath[Index - 1].SourceTime <= Play)
			{
				const double Span = NetPath[Index].SourceTime - NetPath[Index - 1].SourceTime;
				Drawn = Span > 0.0 ? FMath::Lerp(NetPath[Index - 1].Location, NetPath[Index].Location, static_cast<float>((Play - NetPath[Index - 1].SourceTime) / Span))
					: NetPath[Index].Location;
				break;
			}
			Drawn = NetPath[0].Location;
		}
	}
	// The engine's own smoothing has the mesh off the capsule already by this much: only the rest is added.
	const FNetworkPredictionData_Client_Character* Smoothing = Movement->HasPredictionData_Client() ? Movement->GetPredictionData_Client_Character() : nullptr;
	FVector Offset = Drawn - Here - (Smoothing ? Smoothing->MeshTranslationOffset : FVector::ZeroVector);
	Offset.Z = 0.0f;
	// (Never further than a run could be behind in that time, and eased in so the switch does not show.)
	const FVector Target = Offset.GetClampedToMaxSize(900.0f * MaxNetPathDelay);
	PresentationBufferWorld = FMath::VInterpTo(PresentationBufferWorld, Target, DeltaSeconds, 30.0f);
}

void AChaosImpactCharacter::ClientShowRespawn_Implementation(const FString& DefeatedBy, const float Seconds,
	APawn* KillerPawn)
{
	ShowRespawnLocally(DefeatedBy, Seconds, KillerPawn);
}

void AChaosImpactCharacter::ShowRespawnLocally(const FString& DefeatedBy, const float Seconds, APawn* KillerPawn)
{
	if (GetWorld())
	{
		RespawnAtWorldSeconds = GetWorld()->GetTimeSeconds() + Seconds;
	}
	BeginEliminationSpectate(KillerPawn);
	TryCreateChargeWidget();
	if (ChargeWidget)
	{
		ChargeWidget->ShowRespawn(DefeatedBy, Seconds);
	}
}

void AChaosImpactCharacter::ClientRespawned_Implementation()
{
	RespawnAtWorldSeconds = 0.0f;
	Stamina = MaxStamina;
	EndEliminationSpectate();
	if (ChargeWidget)
	{
		ChargeWidget->HideRespawn();
	}
}

void AChaosImpactCharacter::NotifyHitFeed(const bool bDealt, const FString& Name)
{
	if (!IsPlayerControlled())
	{
		return;
	}
	if (!IsLocallyControlled())
	{
		ClientHitFeed(bDealt, Name);
		return;
	}
	TryCreateChargeWidget();
	if (ChargeWidget)
	{
		ChargeWidget->ShowHitFeed(bDealt, Name);
	}
}

void AChaosImpactCharacter::ClientHitFeed_Implementation(const bool bDealt, const FString& Name)
{
	TryCreateChargeWidget();
	if (ChargeWidget)
	{
		ChargeWidget->ShowHitFeed(bDealt, Name);
	}
}

void AChaosImpactCharacter::NoteBallHitForRecords(const EChaosImpactBallType Type, const bool bKnockout)
{
	if (IsLocallyControlled())
	{
		ChaosImpactRecords::NoteBallHit(this, Type, bKnockout);
	}
	else if (IsPlayerControlled())
	{
		ClientNoteBallHit(static_cast<uint8>(Type), bKnockout);
	}
}

void AChaosImpactCharacter::ClientNoteBallHit_Implementation(const uint8 Type, const bool bKnockout)
{
	ChaosImpactRecords::NoteBallHit(this, static_cast<EChaosImpactBallType>(Type), bKnockout);
}

void AChaosImpactCharacter::ClientShowKnockout_Implementation(const FString& VictimName)
{
	TryCreateChargeWidget();
	if (ChargeWidget)
	{
		ChargeWidget->ShowKnockout(VictimName);
	}
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchKO);
	PlayControllerRumble(0.25f, 0.6f, 0.09f);
	PlayControllerRumble(0.25f, 0.6f, 0.09f, 0.17f);
}

void AChaosImpactCharacter::OnRep_CarriedBallCount()
{
	UpdateBallPresentation();
}

void AChaosImpactCharacter::OnRep_ReplicatedDashing()
{
	DashDirection = ReplicatedDashDirection;
	UpdateDashTrailPresentation(bReplicatedDashing);
}

void AChaosImpactCharacter::OnRep_Eliminated()
{
	ApplyEliminatedPresentation(bEliminated);
}

void AChaosImpactCharacter::ApplyEliminatedPresentation(const bool bNowEliminated)
{
	if (bNowEliminated)
	{
		bIsChargingThrow = false;
		bNovaTargetValid = false;
		bPendingNovaTarget = false;
		bIsDashing = false;
		if (!HasAuthority())
		{
			// Drop any throw this screen predicted; the server resolves the real ball.
			GetWorldTimerManager().ClearTimer(ThrowReleaseTimer);
			bThrowReleasePending = false;
			if (AChaosImpactBall* Cosmetic = PendingThrowBall.Get())
			{
				Cosmetic->Destroy();
			}
			PendingThrowBall.Reset();
			if (AChaosImpactBall* Predicted = PredictedThrowBall.Get())
			{
				Predicted->Destroy();
			}
			PredictedThrowBall.Reset();
			bThrowAwaitingPickup = false;
		}
		UpdateDashTrailPresentation(false);
		if (ChargeWidget)
		{
			ChargeWidget->SetCharging(false);
		}
		SetActorEnableCollision(false);
		StartEliminationEffect();
		return;
	}
	StopEliminationEffect();
	SetActorEnableCollision(true);
	StartRespawnEffect();
}

void AChaosImpactCharacter::ResetForOnlineMatch(const FVector& Location, const FRotator& Rotation)
{
	if (!HasAuthority())
	{
		return;
	}
	Tackle->ResetAction();
	if (bEliminated)
	{
		ResetAfterElimination();
	}
	if (bIsDashing)
	{
		FinishDash();
	}
	CancelChargingThrow();
	GetWorldTimerManager().ClearTimer(ThrowReleaseTimer);
	if (AChaosImpactBall* PendingBall = PendingThrowBall.Get())
	{
		PendingBall->Destroy();
	}
	PendingThrowBall.Reset();
	bThrowReleasePending = false;
	TeleportTo(Location, Rotation);
	NotifyServerTeleport();
	InitialSpawnLocation = GetActorLocation();
	InitialSpawnRotation = Rotation;
	// バトルロイヤル: everyone on ChaosImpactMatch::RoyaleHealth for the match; any other match (or the lobby) puts it back.
	{
		const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
		const bool bRoyale = Match && Match->IsBattleRoyale();
		if (bRoyale && NormalMaxHealth < 0.0f)
		{
			NormalMaxHealth = MaxHealth;
			MaxHealth = ChaosImpactMatch::RoyaleHealth;
		}
		else if (!bRoyale && NormalMaxHealth > 0.0f)
		{
			MaxHealth = NormalMaxHealth;
			NormalMaxHealth = -1.0f;
		}
	}
	Health = MaxHealth;
	Stamina = MaxStamina;
	ClearCarriedBalls();
	NovaParts = 0;
	IceFrozenUntilServerTime = 0.0;
	BlindedUntilServerTime = 0.0;
	NextDashAvailableAtSeconds = 0.0f;
	DashChain = 0;
	bDashQueued = false;
	UpdateBallPresentation();
	if (IsRemotePlayerOnServer())
	{
		ClientAddStamina(MaxStamina);
		ClientBallCountReset(0, 0);
	}
}

void AChaosImpactCharacter::SetGameplayUIVisible(const bool bVisible)
{
	if (!bVisible) { ResetEasyControls(); }
	TryCreateChargeWidget();
	if (ChargeWidget)
	{
		ChargeWidget->SetVisibility(bVisible && !bMapWalker ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void AChaosImpactCharacter::SetMapWalker(const bool bWalker)
{
	bMapWalker = bWalker;
	ResetEasyControls();
	if (bWalker)
	{
		CancelChargingThrow();
	}
	if (ChargeWidget)
	{
		ChargeWidget->SetVisibility(bWalker ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void AChaosImpactCharacter::SetTrainingMenuFrozen(const bool bFrozen)
{
	if (bTrainingMenuFrozen == bFrozen)
	{
		return;
	}

	if (bFrozen)
	{
		// End transient character motion before preserving the movement state.
		// Ball actors are independent and deliberately remain simulated.
		if (bIsDashing)
		{
			FinishDash();
		}
		CancelChargingThrow();
		StopJumping();
		SavedTrainingMenuMovementMode = static_cast<uint8>(GetCharacterMovement()->MovementMode);
		SavedTrainingMenuCustomMovementMode = GetCharacterMovement()->CustomMovementMode;
		GetCharacterMovement()->StopMovementImmediately();
		GetCharacterMovement()->DisableMovement();
	}
	else
	{
		if (!bEliminated && !bIceFreezeActive)
		{
			EMovementMode RestoredMode = static_cast<EMovementMode>(SavedTrainingMenuMovementMode);
			if (RestoredMode == MOVE_None)
			{
				RestoredMode = MOVE_Walking;
			}
			GetCharacterMovement()->SetMovementMode(
				RestoredMode, SavedTrainingMenuCustomMovementMode);
		}
	}
	bTrainingMenuFrozen = bFrozen;
}

void AChaosImpactCharacter::SetTrainingMenuCameraActive(const bool bActive)
{
	if (!CameraBoom || bTrainingMenuCameraActive == bActive)
	{
		return;
	}
	// The normal view to come back to is the one saved at BeginPlay: taking it from the camera now would keep a
	// nova's zoom (or a half-finished blend) for good.
	bTrainingMenuCameraActive = bActive;
}

void AChaosImpactCharacter::CancelChargingThrow()
{
	bIsChargingThrow = false;
	bNovaTargetValid = false;
	bMouseChargeActive = false;
	OnThrowChargeChanged(0.0f);
	if (ChargeWidget)
	{
		ChargeWidget->SetCharging(false);
		ChargeWidget->SetChargeAlpha(0.0f);
	}
}

void AChaosImpactCharacter::BeginThrowInput()
{
	StartChargingThrow();
}

void AChaosImpactCharacter::BeginBoundThrowInput()
{
	if (Cast<APlayerController>(GetController()))
	{
		if (bWaitForThrowRelease || bSuppressPointerThrow || IsPointerOverGameplayUI()) { return; }
		if (ChaosImpactSettings::GetPlayerControlScheme(Cast<APlayerController>(GetController())) != EChaosImpactControlScheme::Normal)
		{ UpdateAim(0.0f); }
	}
	StartChargingThrow();
	if (Cast<APlayerController>(GetController()))
	{
		bMouseChargeActive = bIsChargingThrow;
		bWasMouseDownLastTick = true;
	}
}

void AChaosImpactCharacter::EndThrowInput()
{
	ReleaseChargedThrow();
	bMouseChargeActive = false;
}

void AChaosImpactCharacter::RecoverStaminaFromBallHit()
{
	if (bEliminated || StaminaRecoveredPerBallHit <= 0.0f)
	{
		return;
	}

	Stamina = FMath::Min(MaxStamina, Stamina + StaminaRecoveredPerBallHit);
	if (ChargeWidget)
	{
		ChargeWidget->SetStamina(Stamina, MaxStamina);
	}
	if (IsRemotePlayerOnServer())
	{
		ClientAddStamina(StaminaRecoveredPerBallHit);
	}
}

void AChaosImpactCharacter::SetRespawnPoint(const FVector Location, const FRotator Rotation)
{
	InitialSpawnLocation = Location;
	InitialSpawnRotation = FRotator(0.0f, Rotation.Yaw, 0.0f);
}

void AChaosImpactCharacter::SetTrainingStartTransform(
	const FVector& Location, const FRotator& Rotation)
{
	SetActorLocationAndRotation(Location, Rotation, false, nullptr,
		ETeleportType::TeleportPhysics);
	NotifyServerTeleport();
	InitialSpawnLocation = Location;
	InitialSpawnRotation = Rotation;
}

void AChaosImpactCharacter::SetAIAimDirection(const FVector& Direction)
{
	const FVector HorizontalDirection = Direction.GetSafeNormal2D();
	if (!HorizontalDirection.IsNearlyZero())
	{
		AimDirection = HorizontalDirection;
	}
}

bool AChaosImpactCharacter::CanDashNow() const
{
	return GetWorld() && !Tackle->IsBusy() && !IsInBallForm() && !bEliminated && !bTrainingMenuFrozen && !bIsDashing && !IsIceFrozen()
		&& Stamina + UE_SMALL_NUMBER >= DashCost
		&& GetWorld()->GetTimeSeconds() >= NextDashAvailableAtSeconds;
}

void AChaosImpactCharacter::RequestAIDash(const FVector& Direction)
{
	const FVector HorizontalDirection = Direction.GetSafeNormal2D();
	if (!HorizontalDirection.IsNearlyZero())
	{
		LastMoveDirection = HorizontalDirection;
	}
	StartDash();
}

bool AChaosImpactCharacter::TryPickupBall(AChaosImpactBall* Ball)
{
	if (!bCanCollectBalls || !HasAuthority() || Tackle->IsBusy() || IsInBallForm() || !IsValid(Ball) || !Ball->IsPickupAvailable()
		|| bEliminated || CarriedBallCount >= MaximumCarriedBalls)
	{
		return false;
	}

	AChaosImpactBuddyBall* Buddy = Cast<AChaosImpactBuddyBall>(Ball);
	if (Buddy && !Buddy->CanBeCollectedBy(this)) { return false; }
	// ゾンビドッジ: zombies pick nothing up (a ball comes to their hand by itself).
	if (ChaosImpactPartyTag::IsZombie(this)) { return false; }
	// The heal ball is for players: the solo CPUs (their enemies) leave it lying. In a バトルロイヤル (2026-11-25, the
	// user) the CPUs use it too.
	if (Ball->GetBallType() == EChaosImpactBallType::Heal && !IsPlayerControlled())
	{
		const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
		if (!Match || !Match->IsBattleRoyale()) { return false; }
	}
	if (IsLocallyControlled())
	{
		ChaosImpactRecords::NotePickup(this, Ball->GetBallType());
	}
	PushCarriedBall(Ball->GetBallType());
	BallForm->Push(Buddy, CarriedBallCount - 1);
	UpdateBallPresentation();
	return true;
}

bool AChaosImpactCharacter::GiveContestedPickup(const EChaosImpactBallType Type)
{
	if (!bCanCollectBalls || !HasAuthority() || Tackle->IsBusy() || IsInBallForm() || bEliminated
		|| CarriedBallCount >= MaximumCarriedBalls)
	{
		return false;
	}
	if (IsLocallyControlled())
	{
		ChaosImpactRecords::NotePickup(this, Type);
	}
	PushCarriedBall(Type);
	UpdateBallPresentation();
	ForceNetUpdate();
	return true;
}

void AChaosImpactCharacter::TakeBackLastPickup()
{
	if (!HasAuthority() || CarriedBallCount <= 0)
	{
		return;
	}
	const int32 Slot = CarriedBallCount - 1;
	CarriedBallTypes = ChaosImpactBallTypes::SetPackedSlot(CarriedBallTypes, Slot, static_cast<EChaosImpactBallType>(0));
	SetSlotSnowGrowth(Slot, 0.0f);
	SnowRunOverHits[FMath::Clamp(Slot, 0, 1)] = 0;
	--CarriedBallCount;
	UpdateBallPresentation();
	ForceNetUpdate();
	// A player on another machine: their screen had it in hand already.
	if (IsRemotePlayerOnServer())
	{
		ClientBallCountReset(CarriedBallCount, CarriedBallTypes);
	}
}

bool AChaosImpactCharacter::HasVisibleHeldBall() const
{
	return (HeldBallMesh && HeldBallMesh->IsVisible())
		|| (LeftHeldBallMesh && LeftHeldBallMesh->IsVisible()) || BallForm->GetHeldBall(0) || BallForm->GetHeldBall(1);
}

bool AChaosImpactCharacter::IsInBallForm() const { return BallForm && BallForm->IsInBallForm(); }
FVector AChaosImpactCharacter::GetBuddyHoldLocation(const int32 Slot) const
{
	FVector Palm;
	if (ToonCharacter && ToonCharacter->GetPalmLocation(Slot == 0, Palm)) { return Palm; }
	return (Slot == 0 ? HeldBallMesh : LeftHeldBallMesh)->GetComponentLocation();
}

void AChaosImpactCharacter::UpdateBallPresentation()
{
	if (HeldBallMesh)
	{
		HeldBallMesh->SetRelativeLocation(HeldBallRelativeLocation);
		HeldBallMesh->SetRelativeRotation(HeldBallRelativeRotation);
		HeldBallMesh->SetVisibility(CarriedBallCount > 0 && !BallForm->GetHeldBall(0), true);
		ApplyHeldBallAppearance(HeldBallMesh, GetCarriedBallType(0));
	}
	if (LeftHeldBallMesh)
	{
		LeftHeldBallMesh->SetRelativeLocation(LeftHeldBallRelativeLocation);
		LeftHeldBallMesh->SetRelativeRotation(LeftHeldBallRelativeRotation);
		LeftHeldBallMesh->SetVisibility(CarriedBallCount > 1 && !BallForm->GetHeldBall(1) && !(bBallsFused && bFusionFlashed), true);
		ApplyHeldBallAppearance(LeftHeldBallMesh, GetCarriedBallType(1));
		// A snowball in the left hand is carried at (up to a hand's worth of) its size; the right one is rolled.
		const bool bLeftSnow = GetCarriedBallType(1) == EChaosImpactBallType::Snow;
		LeftHeldBallMesh->SetRelativeScale3D(FVector(0.34f * (bLeftSnow
			? FMath::Min(ChaosImpactBallTypes::GetSnowScale(GetSnowGrowth(1)), 1.5f) : 1.0f)));
	}
	// The right hand's size follows the ball there: a snowball at its size (hidden once it goes over the head).
	if (HeldBallMesh)
	{
		const bool bRightSnow = CarriedBallCount > 0 && GetCarriedBallType(0) == EChaosImpactBallType::Snow;
		const float RightScale = bRightSnow ? ChaosImpactBallTypes::GetSnowScale(GetSnowGrowth(0)) : 1.0f;
		HeldBallMesh->SetRelativeScale3D(FVector(0.34f * RightScale));
		if (bRightSnow)
		{
			HeldBallMesh->SetVisibility(false, true);
		}
	}
	SyncHeldPrisonCages();
	if (bBallsFused && HeldFusionLook.IsBuilt())
	{
		// (Its own look was just put back on the ball in the hand: the swirl goes on again.)
		ChaosImpactFusion::Redress(HeldFusionLook);
	}
	if (ChargeWidget)
	{
		ChargeWidget->SetBallInventory(CarriedBallCount, MaximumCarriedBalls, CarriedBallTypes);
	}
}

void AChaosImpactCharacter::SyncHeldPrisonCages()
{
	UPrimitiveComponent* const Hands[2] = {HeldBallMesh, LeftHeldBallMesh};
	for (int32 Hand = 0; Hand < 2; ++Hand)
	{
		if (HeldPrisonCages[Hand])
		{
			HeldPrisonCages[Hand]->SetVisibility(Hands[Hand] && Hands[Hand]->IsVisible() && CarriedBallCount > Hand
				&& GetCarriedBallType(Hand) == EChaosImpactBallType::Prison);
		}
	}
}

void AChaosImpactCharacter::PushCarriedBall(const EChaosImpactBallType Type)
{
	if (CarriedBallCount >= MaximumCarriedBalls)
	{
		return;
	}
	CarriedBallTypes = ChaosImpactBallTypes::SetPackedSlot(CarriedBallTypes, FMath::Max(CarriedBallCount, 0), Type);
	// A snowball starts small whoever last carried it.
	SetSlotSnowGrowth(FMath::Max(CarriedBallCount, 0), 0.0f);
	SnowRunOverHits[FMath::Clamp(CarriedBallCount, 0, 1)] = 0;
	++CarriedBallCount;
}

EChaosImpactBallType AChaosImpactCharacter::PopCarriedBall()
{
	BallForm->Pop();
	const EChaosImpactBallType Type = GetCarriedBallType(0);
	CarriedBallTypes = static_cast<uint16>(CarriedBallTypes >> ChaosImpactBallTypes::PackedBitsPerSlot);
	CarriedBallCount = FMath::Max(0, CarriedBallCount - 1);
	SetSlotSnowGrowth(0, GetSnowGrowth(1));
	SetSlotSnowGrowth(1, 0.0f);
	SnowRunOverHits[0] = SnowRunOverHits[1];
	SnowRunOverHits[1] = 0;
	return Type;
}

void AChaosImpactCharacter::ClearCarriedBalls()
{
	BallForm->Clear();
	CarriedBallCount = 0;
	CarriedBallTypes = 0;
	SetSlotSnowGrowth(0, 0.0f);
	SetSlotSnowGrowth(1, 0.0f);
	SnowRunOverHits[0] = SnowRunOverHits[1] = 0;
}

void AChaosImpactCharacter::SwapCarriedBalls()
{
	if (CarriedBallCount < 2)
	{
		return;
	}
	const EChaosImpactBallType Swapped[] = {GetCarriedBallType(1), GetCarriedBallType(0)};
	BallForm->SwapSlots();
	CarriedBallTypes = ChaosImpactBallTypes::Pack(Swapped);
	const float Growth[] = {GetSnowGrowth(1), GetSnowGrowth(0)};
	SetSlotSnowGrowth(0, Growth[0]);
	SetSlotSnowGrowth(1, Growth[1]);
	Swap(SnowRunOverHits[0], SnowRunOverHits[1]);
}

void AChaosImpactCharacter::RequestBallSwap()
{
	const AChaosImpactPlayerController* MenuController = Cast<AChaosImpactPlayerController>(GetController());
	if ((MenuController && !MenuController->IsGameplayActive()) || bEliminated || bTrainingMenuFrozen
		|| CarriedBallCount < 2 || !GetWorld() || IsEliminationPredicted() || IsMatchInputLocked() || bBallsFused)
	{
		return;
	}
	if (HasAuthority())
	{
		SwapCarriedBalls();
		UpdateBallPresentation();
	}
	else
	{
		// Predicted like pickups and throws: it waits in the same ordered queue for the server's answer,
		// so a throw released right after the swap uses the swapped ball on both machines.
		PendingBallActions.Add(-2);
		ServerSwapBalls();
		RefreshPredictedBallCount();
	}
	if (ChargeWidget)
	{
		ChargeWidget->PlayBallSwap();
	}
}

bool AChaosImpactCharacter::GetFusedRollPull(FVector& OutCenter, float& OutRadius) const
{
	if (!bBallsFused || CarriedBallCount < 2 || GetCarriedBallType(0) != EChaosImpactBallType::Snow
		|| GetCarriedBallType(1) != EChaosImpactBallType::Black)
	{
		return false;
	}
	float Rolled = 0.0f;
	if (!GetRolledSnowball(true, OutCenter, Rolled))
	{
		return false;
	}
	OutRadius = 300.0f + Rolled * 2.0f;
	return true;
}

bool AChaosImpactCharacter::IsFusionPairHeld() const
{
	return CarriedBallCount >= 2 && BallForm && !BallForm->GetHeldBall(0) && !BallForm->GetHeldBall(1)
		&& ChaosImpactFusion::CanFuseTypes(GetCarriedBallType(0), GetCarriedBallType(1));
}

bool AChaosImpactCharacter::CanFuseBalls() const
{
	return !bEliminated && IsFusionPairHeld() && ChaosImpactFusion::IsAllowedIn(GetWorld(), this);
}

void AChaosImpactCharacter::RequestBallFusion()
{
	const AChaosImpactPlayerController* MenuController = Cast<AChaosImpactPlayerController>(GetController());
	if ((MenuController && !MenuController->IsGameplayActive()) || bEliminated || bTrainingMenuFrozen || bIsChargingThrow
		|| !GetWorld() || IsEliminationPredicted() || IsMatchInputLocked())
	{
		return;
	}
	if (bBallsFused)
	{
		// Pressed again: parted, back as they were.
		SetBallsFused(false, false);
		return;
	}
	if (!CanFuseBalls())
	{
		// Two in hand that do not join (a nova, a prison ball, a hook with an anchor): a short no.
		if (CarriedBallCount >= 2 && GetNetMode() == NM_Standalone && ChaosImpactFusion::IsAllowedIn(GetWorld(), this))
		{
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::UiDeny);
		}
		return;
	}
	const EChaosImpactBallType Front = GetCarriedBallType(0);
	const EChaosImpactBallType Back = GetCarriedBallType(1);
	const EChaosImpactBallType Primary = ChaosImpactFusion::PickPrimary(Front, Back);
	// In front: a snowball (rolled along in front and growing as ever, whatever the two fly as), else the one that flies.
	const EChaosImpactBallType WantFront = Front == EChaosImpactBallType::Snow || Back == EChaosImpactBallType::Snow
		? EChaosImpactBallType::Snow : Primary;
	if (WantFront != Front)
	{
		// The one that goes in front goes there quietly: the joining is what shows.
		if (HasAuthority())
		{
			SwapCarriedBalls();
			UpdateBallPresentation();
		}
		else
		{
			PendingBallActions.Add(-2);
			ServerSwapBalls();
			RefreshPredictedBallCount();
		}
	}
	if (ChargeWidget)
	{
		// Named as the one that flies × the one riding along (ドライブ×ファイア).
		ChargeWidget->PlayBallFuse(Front, Back, Primary, ChaosImpactFusion::PickSecondary(Front, Back),
			ChaosImpactFusion::GetFusionLabel(Primary, ChaosImpactFusion::PickSecondary(Front, Back)));
	}
	SetBallsFused(true, false);
}

void AChaosImpactCharacter::SetBallsFused(const bool bFused, const bool bThrown)
{
	if (bBallsFused == bFused)
	{
		return;
	}
	bBallsFused = bFused;
	if (!HasAuthority() && IsLocallyControlled())
	{
		ServerSetBallsFused(bFused);
	}
	else if (HasAuthority())
	{
		ForceNetUpdate();
	}
	OnBallsFusedChanged(bThrown);
}

void AChaosImpactCharacter::ServerSetBallsFused_Implementation(const bool bFused)
{
	SetBallsFused(bFused && CanFuseBalls(), false);
}

void AChaosImpactCharacter::OnRep_BallsFused()
{
	OnBallsFusedChanged(CarriedBallCount < 2);
}

void AChaosImpactCharacter::OnBallsFusedChanged(const bool bThrown)
{
	if (!GetWorld())
	{
		return;
	}
	const FVector Chest = GetActorLocation() + FVector(0.0f, 0.0f, 50.0f);
	if (bBallsFused)
	{
		// The left ball sets off for the right (UpdateFusionPresentation); the sound runs with it to the flash.
		FusionJoinedAt = GetWorld()->GetTimeSeconds();
		bFusionFlashed = false;
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::FusionJoin, Chest);
		return;
	}
	ChaosImpactFusion::DestroyLook(HeldFusionLook);
	FusionJoinedAt = -100.0;
	bFusionFlashed = false;
	if (ChargeWidget)
	{
		ChargeWidget->PlayBallSplit(bThrown);
	}
	if (!bThrown)
	{
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::FusionSplit, Chest);
	}
	UpdateBallPresentation();
}

void AChaosImpactCharacter::UpdateFusionPresentation()
{
	if (!bBallsFused || GetNetMode() == NM_DedicatedServer || !HeldBallMesh || !LeftHeldBallMesh || !GetWorld())
	{
		return;
	}
	constexpr float PullSeconds = 0.42f;
	const float Age = static_cast<float>(GetWorld()->GetTimeSeconds() - FusionJoinedAt);
	// A snowball in front is rolled along the floor (the fused ball is that snowball); else it is the ball in the hand.
	const bool bRolled = SnowRollMesh && SnowRollMesh->IsVisible();
	USceneComponent* Anchor = bRolled ? static_cast<USceneComponent*>(SnowRollMesh) : static_cast<USceneComponent*>(HeldBallMesh);
	const EChaosImpactBallType Flier = ChaosImpactFusion::PickPrimary(GetCarriedBallType(0), GetCarriedBallType(1));
	const EChaosImpactBallType Rider = ChaosImpactFusion::PickSecondary(GetCarriedBallType(0), GetCarriedBallType(1));
	const bool bSnow = Flier == EChaosImpactBallType::Snow || Rider == EChaosImpactBallType::Snow;
	if (Age < PullSeconds && !bFusionFlashed)
	{
		// Drawn together: a little back first, then faster and faster into the other hand's ball.
		LeftHeldBallMesh->SetRelativeLocation(LeftHeldBallRelativeLocation);
		const FVector From = LeftHeldBallMesh->GetComponentLocation();
		const FVector To = Anchor->GetComponentLocation();
		const float U = FMath::Clamp(Age / PullSeconds, 0.0f, 1.0f);
		const float Travel = U < 0.18f ? -0.08f * FMath::Sin(U / 0.18f * UE_PI) : FMath::Pow((U - 0.18f) / 0.82f, 3.0f);
		LeftHeldBallMesh->SetWorldLocation(FMath::Lerp(From, To, Travel));
		return;
	}
	if (!bFusionFlashed)
	{
		// They meet: a flash (ピカッ), and the two are one.
		bFusionFlashed = true;
		LeftHeldBallMesh->SetRelativeLocation(LeftHeldBallRelativeLocation);
		LeftHeldBallMesh->SetVisibility(false, true);
		// One ball of the two: the swirl of both colours, both kinds' marks round it.
		ChaosImpactFusion::FFusionLookOptions Options;
		Options.Scale = 0.5f;
		Options.bPrimarySign = true;
		Options.bSecondarySign = true;
		Options.SnowCover = bSnow ? 0.35f : 0.0f;
		ChaosImpactFusion::BuildLook(this, HeldBallMesh, Flier, Rider, HeldFusionLook, Options);
		if (bSnow && SnowRollMesh)
		{
			ChaosImpactFusion::DressMesh(HeldFusionLook, SnowRollMesh);
		}
		ChaosImpactFusion::PlayJoinFlash(this, Anchor->GetComponentLocation(), Flier, Rider);
		if (IsLocallyControlled())
		{
			PlayControllerRumble(0.3f, 0.55f, 0.1f);
		}
	}
	const float Pop = FMath::Clamp(1.0f - (Age - PullSeconds) / 0.35f, 0.0f, 1.0f);
	// Rolled along the floor: round the snowball, at its size; in the hand: round the ball there.
	if (USceneComponent* LookRoot = HeldFusionLook.Root.Get())
	{
		if (bRolled)
		{
			LookRoot->SetWorldLocation(SnowRollMesh->GetComponentLocation());
			HeldFusionLook.Radius = SnowRollMesh->Bounds.SphereRadius;
		}
		else
		{
			LookRoot->SetRelativeLocation(FVector::ZeroVector);
			HeldFusionLook.Radius = 12.0f;
		}
		HeldFusionLook.Scale = HeldFusionLook.Radius / 24.0f;
	}
	ChaosImpactFusion::Redress(HeldFusionLook);
	ChaosImpactFusion::UpdateLook(HeldFusionLook, Age, GetWorld()->GetDeltaSeconds(), (HeldBallMesh->IsVisible() || bRolled) && !bEliminated, Pop);
}

bool AChaosImpactCharacter::ThrowForTests(const FVector& Aim, const float ChargeAlpha)
{
	AimDirection = Aim.GetSafeNormal2D();
	if (HasAuthority())
	{
		return SpawnBall(ChargeAlpha);
	}
	ServerUpdateAim(AimDirection);
	ReleaseThrowNow(ChargeAlpha);
	return true;
}

void AChaosImpactCharacter::ServerGiveBallsForTests_Implementation(const EChaosImpactBallType Front, const EChaosImpactBallType Back)
{
#if !UE_BUILD_SHIPPING
	GiveBallsForTests(Front, Back);
	ClientBallCountReset(CarriedBallCount, CarriedBallTypes);
#endif
}

bool AChaosImpactCharacter::GivePartyBall(const EChaosImpactBallType Type)
{
	if (!HasAuthority() || bEliminated || CarriedBallCount >= MaximumCarriedBalls)
	{
		return false;
	}
	PushCarriedBall(Type);
	ServerAnsweredBallCount = CarriedBallCount;
	ServerAnsweredBallTypes = CarriedBallTypes;
	UpdateBallPresentation();
	if (IsRemotePlayerOnServer())
	{
		ClientBallCountReset(CarriedBallCount, CarriedBallTypes);
	}
	ForceNetUpdate();
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::CharPickup, GetActorLocation(), 0.7f);
	return true;
}

void AChaosImpactCharacter::TakePartyBalls()
{
	if (!HasAuthority() || CarriedBallCount == 0)
	{
		return;
	}
	RequestCancelThrow();
	ClearCarriedBalls();
	ServerAnsweredBallCount = CarriedBallCount;
	ServerAnsweredBallTypes = CarriedBallTypes;
	UpdateBallPresentation();
	if (IsRemotePlayerOnServer())
	{
		ClientBallCountReset(CarriedBallCount, CarriedBallTypes);
	}
	ForceNetUpdate();
}

void AChaosImpactCharacter::DropBallsForParty()
{
	if (!HasAuthority())
	{
		return;
	}
	RequestCancelThrow();
	DropCarriedBalls();
	ClearCarriedBalls();
	ServerAnsweredBallCount = CarriedBallCount;
	ServerAnsweredBallTypes = CarriedBallTypes;
	UpdateBallPresentation();
	if (IsRemotePlayerOnServer())
	{
		ClientBallCountReset(0, 0);
	}
	ForceNetUpdate();
}

void AChaosImpactCharacter::MulticastPartyTagEvent_Implementation(const uint8 Kind)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const FVector At = GetActorLocation();
	const EChaosImpactPartyTagEvent Event = static_cast<EChaosImpactPartyTagEvent>(Kind);
	const bool bInfect = Event == EChaosImpactPartyTagEvent::Infected || Event == EChaosImpactPartyTagEvent::ZombieRises;
	if (Event == EChaosImpactPartyTagEvent::ZombieRises)
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::PartyZombieStart);
	}
	else if (Event == EChaosImpactPartyTagEvent::Infected)
	{
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::PartyZombieInfect, At);
	}
	else if (Event == EChaosImpactPartyTagEvent::Stunned)
	{
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::PartyZombieStun, At);
	}
	else if (Event == EChaosImpactPartyTagEvent::LastHuman)
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::PartyLastHuman);
	}
	else if (Event == EChaosImpactPartyTagEvent::BombBurnt)
	{
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::PartyBombBurn, At);
	}
	if (AChaosImpactFxKit* Kit = (bInfect || Event == EChaosImpactPartyTagEvent::Stunned || Event == EChaosImpactPartyTagEvent::BombBurnt)
		? AChaosImpactFxKit::Spawn(this, At) : nullptr)
	{
		const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const FVector Local = At - Kit->GetActorLocation();
		if (bInfect)
		{
			// A sickly green puff round them and a ring along the floor.
			FChaosImpactFxPiece Puff;
			Puff.Look = EChaosImpactFxLook::Flame;
			Puff.Location = Local;
			Puff.Life = 0.6f;
			Puff.SizeFrom = 90.0f;
			Puff.SizeTo = 260.0f;
			Puff.Width = 1.6f;
			Puff.Color = ChaosImpactPartyTag::ZombieColor;
			Puff.CoreColor = FLinearColor(0.75f, 1.0f, 0.5f);
			Puff.Intensity = 1.6f;
			Puff.ErodeTo = 1.0f;
			Kit->Add(Puff);
			FChaosImpactFxPiece Ring;
			Ring.Look = EChaosImpactFxLook::SolidRing;
			Ring.Location = Local - FVector(0.0f, 0.0f, HalfHeight - 6.0f);
			Ring.Life = 0.5f;
			Ring.SizeFrom = 60.0f;
			Ring.SizeTo = 320.0f;
			Ring.Color = ChaosImpactPartyTag::ZombieColor;
			Ring.Intensity = 1.2f;
			Kit->Add(Ring);
		}
		else
		{
			// A quick burst of light over the head (stun: pale gold; a fuse burnt: orange sparks).
			const bool bBurn = Event == EChaosImpactPartyTagEvent::BombBurnt;
			FChaosImpactFxPiece Burst;
			Burst.Look = EChaosImpactFxLook::AirRing;
			Burst.Location = Local + FVector(0.0f, 0.0f, HalfHeight + (bBurn ? 70.0f : 30.0f));
			Burst.Life = 0.3f;
			Burst.SizeFrom = 40.0f;
			Burst.SizeTo = 180.0f;
			Burst.Color = bBurn ? ChaosImpactPartyTag::BombColor : FLinearColor(1.0f, 0.9f, 0.45f);
			Burst.Intensity = 3.0f;
			Kit->Add(Burst);
			for (int32 Index = 0; Index < 6; ++Index)
			{
				FChaosImpactFxPiece Spark;
				Spark.Look = EChaosImpactFxLook::Streak;
				Spark.Location = Burst.Location;
				const float Angle = Index * UE_TWO_PI / 6.0f;
				Spark.Velocity = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.6f) * 520.0f;
				Spark.Gravity = 900.0f;
				Spark.Life = 0.3f;
				Spark.SizeFrom = 34.0f;
				Spark.SizeTo = 10.0f;
				Spark.Width = 5.0f;
				Spark.Color = Burst.Color;
				Spark.Intensity = 4.0f;
				Kit->Add(Spark);
			}
		}
	}
}

void AChaosImpactCharacter::UpdatePartyTagLook()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// ゾンビドッジ: a zombie wears a sickly green sheen (the ice's own look wins while frozen).
	const bool bWant = ChaosImpactPartyTag::IsZombie(this) && !bEliminated && IceFrozenUntilServerTime <= 0.0;
	USkeletalMeshComponent* Body = GetMesh();
	if (bWant && !ZombieOverlayMaterial)
	{
		if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/ChaosImpact/Party/M_CI_ZombieOverlay.M_CI_ZombieOverlay")))
		{
			ZombieOverlayMaterial = UMaterialInstanceDynamic::Create(Base, this);
		}
	}
	UMaterialInterface* Wanted = bWant ? ZombieOverlayMaterial.Get() : nullptr;
	if (bWant == bZombieLookShown && (!Body || !bWant || Body->GetOverlayMaterial() == Wanted))
	{
		if (bWant && ZombieOverlayMaterial)
		{
			// (Breathing slowly; brighter for a moment just after the turn.)
			const AChaosImpactPlayerState* Member = GetPlayerState<AChaosImpactPlayerState>();
			const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
			const float Age = Member && Match && Member->PartyZombieSince > 0.0 ? static_cast<float>(Match->GetServerWorldTimeSeconds() - Member->PartyZombieSince) : 10.0f;
			const float Breath = 0.5f + 0.5f * FMath::Sin(static_cast<float>(GetWorld()->GetTimeSeconds()) * 2.2f);
			ZombieOverlayMaterial->SetScalarParameterValue(TEXT("Strength"), 1.6f + 0.3f * Breath + 1.2f * FMath::Clamp(1.0f - Age / 0.6f, 0.0f, 1.0f));
		}
		return;
	}
	bZombieLookShown = bWant;
	if (Body)
	{
		Body->SetOverlayMaterial(Wanted);
	}
	if (ToonCharacter)
	{
		ToonCharacter->SetPartsOverlayMaterial(Wanted);
	}
}

void AChaosImpactCharacter::GiveBallsForTests(const EChaosImpactBallType Front, const EChaosImpactBallType Back)
{
	SetBallsFused(false, false);
	ClearCarriedBalls();
	PushCarriedBall(Front);
	PushCarriedBall(Back);
	ServerAnsweredBallCount = CarriedBallCount;
	ServerAnsweredBallTypes = CarriedBallTypes;
	UpdateBallPresentation();
}

int32 AChaosImpactCharacter::GetShownCharacter() const
{
	if (ToonCharacter)
	{
		return ToonCharacter->GetCharacterIndex();
	}
	return ShownCharacterIndex(this,GetPlayerState<AChaosImpactPlayerState>());
}

int32 AChaosImpactCharacter::GetShownColour() const
{
	if (ToonCharacter && ToonCharacter->GetColourIndex() >= 0)
	{
		return ToonCharacter->GetColourIndex();
	}
	const AChaosImpactPlayerState* State = GetPlayerState<AChaosImpactPlayerState>();
	return State && State->ColourChoice >= 0 ? State->ColourChoice : 0;
}

FString AChaosImpactCharacter::GetOverheadDisplayName() const
{
	if (CPUNumber > 0)
	{
		return FString::Printf(TEXT("CPU%d"), CPUNumber);
	}
	const APlayerState* State = GetPlayerState();
	const AChaosImpactGameState* Room = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	if (Room && (Room->bOnlineRoom || Room->bLocalTournament))
	{
		// (ローカルトーナメント: the registered person's name.)
		return State ? State->GetPlayerName() : FString();
	}
	// Offline: split-screen players are P1-P4; a player alone on the machine uses the title-screen name.
	const APlayerController* OwningController = Cast<APlayerController>(GetController());
	const UGameInstance* GameInstance = GetGameInstance();
	if (OwningController && OwningController->GetLocalPlayer() && GameInstance)
	{
		if (const int32 Profile = ChaosImpactSettings::GetPlayerProfile(OwningController); Profile > 0)
		{
			return ChaosImpactSettings::GetProfile(Profile).Name;
		}
		const TArray<ULocalPlayer*>& LocalPlayers = GameInstance->GetLocalPlayers();
		if (LocalPlayers.Num() <= 1)
		{
			if (const UChaosImpactSessionSubsystem* Sessions = UChaosImpactSessionSubsystem::Get(this);
				Sessions && !Sessions->GetPlayerName().IsEmpty())
			{
				return Sessions->GetPlayerName();
			}
		}
		return FString::Printf(TEXT("P%d"), FMath::Max(LocalPlayers.IndexOfByKey(OwningController->GetLocalPlayer()), 0) + 1);
	}
	if (Cast<AChaosImpactCPUController>(GetController()))
	{
		return TEXT("CPU");
	}
	return State ? State->GetPlayerName() : FString();
}

void AChaosImpactCharacter::ApplyHeldBallAppearance(UStaticMeshComponent* HandBall, const EChaosImpactBallType Type)
{
	if (!HandBall)
	{
		return;
	}
	using namespace ChaosImpactBallTypes;
	TObjectPtr<UStaticMesh>& BaseMesh = HandBall == LeftHeldBallMesh ? LeftHandBaseMesh : RightHandBaseMesh;
	if (!BaseMesh)
	{
		BaseMesh = HandBall->GetStaticMesh();
	}
	UStaticMesh* WantedMesh = Type == EChaosImpactBallType::Simae
		? LoadObject<UStaticMesh>(nullptr, SimaeAssets::BallMesh) : BaseMesh.Get();
	if (WantedMesh && HandBall->GetStaticMesh() != WantedMesh)
	{
		HandBall->SetStaticMesh(WantedMesh);
	}
	UMaterialInterface* Material = nullptr;
	switch (Type)
	{
	case EChaosImpactBallType::Fire:
		if (!HeldFireMaterial)
		{
			HeldFireMaterial = MakeEmissive(this, FLinearColor(1.0f, 0.24f, 0.01f), 1.1f);
		}
		Material = HeldFireMaterial;
		break;
	case EChaosImpactBallType::Ice:
		if (!HeldIceMaterial)
		{
			HeldIceMaterial = MakeIceCrystal(this, 0.85f, 0.4f, FLinearColor(0.68f, 0.86f, 1.0f));
		}
		Material = HeldIceMaterial;
		break;
	case EChaosImpactBallType::Thunder:
		if (!HeldThunderMaterial)
		{
			HeldThunderMaterial = MakeEmissive(this, FLinearColor(1.0f, 0.9f, 0.4f), 2.4f);
		}
		Material = HeldThunderMaterial;
		break;
	case EChaosImpactBallType::Black:
		if (!HeldBlackMaterial)
		{
			HeldBlackMaterial = MakeEmissive(this, FLinearColor(0.012f, 0.0f, 0.025f), 1.0f);
		}
		Material = HeldBlackMaterial;
		break;
	case EChaosImpactBallType::Wind:
		if (!HeldWindMaterial)
		{
			HeldWindMaterial = MakeEmissive(this, FLinearColor(0.2f, 0.9f, 0.35f), 1.4f);
		}
		Material = HeldWindMaterial;
		break;
	case EChaosImpactBallType::Smoke:
		if (!HeldSmokeMaterial)
		{
			HeldSmokeMaterial = MakeEmissive(this, FLinearColor(0.2f, 0.19f, 0.26f), 1.0f);
		}
		Material = HeldSmokeMaterial;
		break;
	case EChaosImpactBallType::Beam:
		if (!HeldBeamMaterial)
		{
			HeldBeamMaterial = MakeEmissive(this, FLinearColor(1.0f, 0.3f, 0.82f), 3.0f);
		}
		Material = HeldBeamMaterial;
		break;
	case EChaosImpactBallType::Snow:
		if (!HeldSnowMaterial)
		{
			HeldSnowMaterial = MakeSnow(this);
		}
		Material = HeldSnowMaterial;
		break;
	case EChaosImpactBallType::Nova:
		if (!HeldNovaMaterial)
		{
			HeldNovaMaterial = MakeEmissive(this, FLinearColor(0.55f, 0.88f, 1.0f), 4.0f);
		}
		Material = HeldNovaMaterial;
		break;
	case EChaosImpactBallType::Simae:
		if (!HeldSimaeMaterial)
		{
			UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, SimaeAssets::TexturedMaterial);
			HeldSimaeMaterial = Base ? UMaterialInstanceDynamic::Create(Base, this) : nullptr;
			if (HeldSimaeMaterial)
			{
				HeldSimaeMaterial->SetTextureParameterValue(TEXT("BodyTexture"),
					LoadObject<UTexture>(nullptr, SimaeAssets::BallTexture));
				HeldSimaeMaterial->SetVectorParameterValue(TEXT("BodyTint"), FLinearColor::White);
			}
		}
		Material = HeldSimaeMaterial;
		break;
	case EChaosImpactBallType::Drive:
		if (!HeldDriveMaterial)
		{
			HeldDriveMaterial = MakeEmissive(this, FLinearColor(1.0f, 0.6f, 0.12f), 3.0f);
		}
		Material = HeldDriveMaterial;
		break;
	case EChaosImpactBallType::Prison:
		if (!HeldPrisonMaterial) { HeldPrisonMaterial=MakeEmissive(this,FLinearColor(.065f,.012f,.007f),1.f); }
		Material = HeldPrisonMaterial;
		break;
	case EChaosImpactBallType::Hook:
		if (!HeldHookMaterial)
		{
			HeldHookMaterial = MakeEmissive(this, FLinearColor(0.32f, 0.85f, 0.74f), 1.6f);
		}
		Material = HeldHookMaterial;
		break;
	case EChaosImpactBallType::Anchor:
		if (!HeldAnchorMaterial)
		{
			HeldAnchorMaterial = MakeEmissive(this, FLinearColor(0.7f, 0.9f, 0.25f), 1.6f);
		}
		Material = HeldAnchorMaterial;
		break;
	case EChaosImpactBallType::Swap:
	case EChaosImpactBallType::Barrier:
	case EChaosImpactBallType::Mine:
	case EChaosImpactBallType::Heal:
	{
		TObjectPtr<UMaterialInstanceDynamic>& Kind = HeldKindMaterials.FindOrAdd(Type);
		if (!Kind)
		{
			// (The same deep colours as the balls lying about: the kinds' bright ones wash out pale in the hand.)
			Kind = Type == EChaosImpactBallType::Heal ? MakeEmissive(this, FLinearColor(1.0f, 0.36f, 0.62f), 1.1f)
				: MakeEmissive(this, Type == EChaosImpactBallType::Mine ? FLinearColor(0.8f, 0.01f, 0.03f)
				: Type == EChaosImpactBallType::Swap ? FLinearColor(0.34f, 0.28f, 0.85f) : FLinearColor(0.1f, 0.38f, 0.8f),
				Type == EChaosImpactBallType::Mine ? 0.85f : 1.2f);
		}
		Material = Kind;
		break;
	}
	default:
		// A normal ball: the same look as on the floor and in flight (glossy black, bands of light-blue light; its
		// bands glow, so it never looks black on a hand's shadowed side).
		if (Type == EChaosImpactBallType::Normal)
		{
			if (UMaterialInterface* Look = ChaosImpactBallTypes::GetNormalBallMaterial())
			{
				Material = Look;
			}
			else
			{
				if (!HeldNormalMaterial)
				{
					HeldNormalMaterial = MakeEmissive(this, FLinearColor(0.8f, 0.84f, 0.9f), 0.62f);
				}
				Material = HeldNormalMaterial;
			}
		}
		break;
	}
	HandBall->SetMaterial(0, Material);
	HandBall->SetMaterial(1, Type == EChaosImpactBallType::Simae ? Material : nullptr);
	const int32 PrisonHand = HandBall == LeftHeldBallMesh ? 1 : 0;
	if (Type==EChaosImpactBallType::Prison && !HeldPrisonCages[PrisonHand])
	{
		HeldPrisonCages[PrisonHand]=ChaosImpactPrison::CreateCage(this,HandBall);
		ChaosImpactPrison::UpdateCage(HeldPrisonCages[PrisonHand],60.f,5.f,0.f,false);
	}
	if (HeldPrisonCages[PrisonHand]) { HeldPrisonCages[PrisonHand]->SetVisibility(Type==EChaosImpactBallType::Prison && HandBall->IsVisible()); }

	// A carried fire ball keeps burning in the hand, a thunder ball crackles, a black ball smoulders, a smoke ball
	// leaks wisps of smoke and a beam ball throws off sparks.
	TObjectPtr<UNiagaraComponent>& HandEffect = HandBall == LeftHeldBallMesh ? LeftHeldFire : RightHeldFire;
	EChaosImpactBallType& HandEffectType = HandBall == LeftHeldBallMesh ? LeftHeldEffectType : RightHeldEffectType;
	const TCHAR* WantedSystem = Type == EChaosImpactBallType::Fire ? Effects::Fire
		: Type == EChaosImpactBallType::Thunder ? Effects::Electricity
		: Type == EChaosImpactBallType::Black ? Effects::DarkAura
		: Type == EChaosImpactBallType::Smoke ? Effects::LastHitSmoke
		: Type == EChaosImpactBallType::Beam || Type == EChaosImpactBallType::Nova || Type == EChaosImpactBallType::Drive
			? Effects::WindSparks : nullptr;
	const bool bWantEffect = WantedSystem && HandBall->IsVisible() && GetNetMode() != NM_DedicatedServer;
	if (HandEffect && WantedSystem && HandEffectType != Type)
	{
		HandEffect->DestroyComponent();
		HandEffect = nullptr;
	}
	if (bWantEffect && !HandEffect)
	{
		if (UNiagaraSystem* System = LoadEffect(WantedSystem))
		{
			HandEffect = UNiagaraFunctionLibrary::SpawnSystemAttached(System, HandBall, NAME_None,
				FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, false);
			if (HandEffect)
			{
				HandEffectType = Type;
				HandEffect->SetUsingAbsoluteScale(true);
				HandEffect->SetWorldScale3D(FVector(Type == EChaosImpactBallType::Fire ? 1.0f
					: Type == EChaosImpactBallType::Smoke ? 0.5f : 0.4f));
				if (Type == EChaosImpactBallType::Smoke)
				{
					SetEffectColor(HandEffect, TEXT("Smoke Color"), FLinearColor(0.42f, 0.4f, 0.5f));
					SetEffectSize(HandEffect, TEXT("Sprite Size"), 40.0f);
				}
				else if (Type == EChaosImpactBallType::Beam)
				{
					SetEffectFloat(HandEffect, TEXT("Spark Spawn Rate"), 30.0f);
				}
				if (Type == EChaosImpactBallType::Fire)
				{
					SetEffectFloat(HandEffect, TEXT("Flame Scale"), 0.7f);
					SetEffectFloat(HandEffect, TEXT("Smoke Spawn Scale"), 0.1f);
					SetEffectFloat(HandEffect, TEXT("Base Light Intentsity"), 0.0f);
				}
			}
		}
	}
	else if (HandEffect && bWantEffect != HandEffect->IsActive())
	{
		if (bWantEffect)
		{
			HandEffect->Activate(true);
		}
		else
		{
			HandEffect->Deactivate();
		}
	}
}

void AChaosImpactCharacter::UpdateBlackHolePull(const float DeltaSeconds)
{
	if (IsMoveProof())
	{
		return;
	}
#if !UE_BUILD_SHIPPING
	// Development (-CIZoneLog): says on every machine whether this character is being drawn in, and why not.
	static const bool bZoneLog = FParse::Param(FCommandLine::Get(), TEXT("CIZoneLog"));
	if (bZoneLog && GetWorld() && GetPlayerState())
	{
		const double LogNow = FPlatformTime::Seconds();
		const FVector Probe = AChaosImpactHazardZone::GetBlackHolePullOffset(GetWorld(), this, DeltaSeconds);
		float Nearest = -1.0f;
		FString Source;
		for (TActorIterator<AChaosImpactHazardZone> It(GetWorld()); It; ++It)
		{
			const float Distance = static_cast<float>(FVector::Dist2D(It->GetActorLocation(), GetActorLocation()));
			if (It->GetZoneType() == EChaosImpactBallType::Black && (Nearest < 0.0f || Distance < Nearest))
			{
				Nearest = Distance;
				Source = GetNameSafe(It->GetSourcePawn());
			}
		}
		// One line per character per half second while a black hole is near.
		static TMap<FString, double> NextLogByName;
		double& NextAt = NextLogByName.FindOrAdd(GetPlayerState()->GetPlayerName());
		if (Nearest >= 0.0f && Nearest < AChaosImpactHazardZone::BlackHoleRadius + 200.0f && LogNow >= NextAt)
		{
			NextAt = LogNow + 0.5;
			UE_LOG(LogChaosImpact, Log,
				TEXT("ZoneLog black who=%s local=%d authority=%d dist=%.0f source=%s pull=%.1f eliminated=%d"),
				*GetPlayerState()->GetPlayerName(), IsLocallyControlled(), HasAuthority(), Nearest, *Source,
				Probe.Size2D(), bEliminated);
		}
	}
#endif
	// Moved only where this character is moved (its owner, the host, a CPU); online the new position follows.
	if (!IsLocallyControlled() || bEliminated || DeltaSeconds <= 0.0f || !GetWorld())
	{
		return;
	}
	// A short dash breaks free for its length and a moment after, so enough stamina gets a player out.
	if (bIsDashing || GetWorld()->GetTimeSeconds() - DashEndedAtSeconds < AChaosImpactHazardZone::BlackHoleDashGraceSeconds)
	{
		return;
	}
	const FVector Pull = AChaosImpactHazardZone::GetBlackHolePullOffset(GetWorld(), this, DeltaSeconds);
	if (!Pull.IsNearlyZero())
	{
		AddActorWorldOffset(Pull, true);
		bRumbleBlackHolePull = true;
		PreventClientMoveCombining();
	}
	// ソロ: a belt, a turning floor or the wind carries whoever is on it.
	const FVector Push = AChaosImpactSoloGimmick::GetPushOffset(GetWorld(), this, DeltaSeconds);
	if (!Push.IsNearlyZero())
	{
		AddActorWorldOffset(Push, true);
	}
}

bool AChaosImpactCharacter::IsMatchInputLocked() const
{
	const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	if (Match && Match->IsTournament())
	{
		// A tournament: in an arena only while its round is fought; nowhere while its player has the tournament's
		// panel (bracket, choices) open.
		if (const AChaosImpactPlayerController* PanelOwner = Cast<AChaosImpactPlayerController>(GetController());
			PanelOwner && PanelOwner->IsTournamentPanelOpen())
		{
			return true;
		}
		const FChaosImpactDuelState* Duel = Match->FindDuelAt(GetActorLocation());
		return Duel && !AChaosImpactGameState::IsDuelStepLive(*Duel);
	}
	// ゾンビドッジ: a zombie stopped by a human's hit can do nothing for a moment.
	return (Match && Match->IsMatchInputLocked()) || ChaosImpactPartyTag::IsStunned(this);
}

void AChaosImpactCharacter::WarpTo(const FVector& Location)
{
	if (!HasAuthority())
	{
		return;
	}
	if (bIsDashing)
	{
		FinishDash();
	}
	if (bAnchorZipping)
	{
		EndAnchorZip(false);
	}
	SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
	GetCharacterMovement()->StopMovementImmediately();
	// A remote player's own client moves them; this also sends them the new position.
	NotifyServerTeleport();
	SnapCameraToCharacter();
}

void AChaosImpactCharacter::SnapCameraToCharacter()
{
	if (!CameraBoom || !IsLocallyControlled())
	{
		return;
	}
	if (CameraSnapFrames == 0)
	{
		bCameraLagBeforeSnap = CameraBoom->bEnableCameraLag;
	}
	// Lag off for a couple of frames lets the spring arm land on the new spot, then it smooths again.
	CameraBoom->bEnableCameraLag = false;
	CameraSnapFrames = 2;
}

bool AChaosImpactCharacter::CanJumpInternal_Implementation() const
{
	return !Tackle->IsBusy() && !IsInBallForm() && !IsMatchInputLocked() && !IsChargingNova() && !IsDriving() && Super::CanJumpInternal_Implementation();
}

double AChaosImpactCharacter::GetSharedServerTime() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}
	const AGameStateBase* GameState = World->GetGameState();
	return GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

bool AChaosImpactCharacter::IsIceFrozen() const
{
	return IceFrozenUntilServerTime > 0.0 && GetSharedServerTime() < IceFrozenUntilServerTime;
}

void AChaosImpactCharacter::ShakeOffMoveEffects()
{
	WindCarrier = nullptr;
	WindKnockbackSeconds = 0.0f;
	HookPuller = nullptr;
	if (bWindCarryPosed && GetMesh())
	{
		GetMesh()->SetRelativeLocationAndRotation(MeshRestLocation, MeshRestRotation);
	}
	bWindCarryPosed = false;
	// The ice let go of too (its thaw handled as any other).
	if (HasAuthority() && IceFrozenUntilServerTime > GetSharedServerTime())
	{
		IceFrozenUntilServerTime = GetSharedServerTime();
		UpdateIceStatus(0.0f);
		ForceNetUpdate();
	}
}

void AChaosImpactCharacter::ApplyIceFreeze(const float Seconds)
{
	// A dodge in progress escapes the ice, like it escapes a hit.
	if (!HasAuthority() || bEliminated || Seconds <= 0.0f || (bIsDashing && !bApplyingReportedHit) || IsMoveProof())
	{
		return;
	}
	const double Now = GetSharedServerTime();
	const bool bDuel = ChaosImpactDuelBallBalance::IsDuel(GetWorld());
	// A second ice ball may still hurt, but cannot keep the opponent permanently unable to move.
	if (bDuel && IceFrozenUntilServerTime > 0.0
		&& Now < IceFrozenUntilServerTime + ChaosImpactDuelBallBalance::IceSlowSeconds
			+ ChaosImpactDuelBallBalance::IceRepeatGraceSeconds) { return; }
	const float Duration = bDuel ? FMath::Min(Seconds, ChaosImpactDuelBallBalance::IceFreezeSeconds) : Seconds;
	IceFrozenUntilServerTime = FMath::Max(IceFrozenUntilServerTime, Now + Duration);
	UE_LOG(LogChaosImpact, Log, TEXT("%s frozen for %.1fs"), *GetName(), Duration);
	UpdateIceStatus(0.0f);
	ForceNetUpdate();
}

void AChaosImpactCharacter::UpdateIceStatus(const float DeltaSeconds)
{
	const bool bFrozen = !bEliminated && IsIceFrozen();
	if (bFrozen != bIceFreezeActive)
	{
		bIceFreezeActive = bFrozen;
		// Movement is changed only where this character is actually moved (its owner, the host, a CPU).
		if (IsLocallyControlled())
		{
			if (bFrozen)
			{
				if (bIsDashing)
				{
					FinishDash();
				}
				if (bIsChargingThrow)
				{
					CancelChargingThrow();
				}
				bThrowAwaitingPickup = false;
				GetCharacterMovement()->StopMovementImmediately();
				GetCharacterMovement()->DisableMovement();
			}
			else if (!bEliminated && !bTrainingMenuFrozen && !bIsDashing)
			{
				GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			}
		}
		SetIceFreezePresentation(bFrozen);
	}
	UpdateIceFreezePresentation(DeltaSeconds);
	UpdateLastHitPresentation();
	UpdateControllerRumble();

	if (IsLocallyControlled())
	{
		const FVector Feet = GetActorLocation()
			- FVector::UpVector * GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const bool bOnIce = !bEliminated && (AChaosImpactHazardZone::IsSlipperyAt(GetWorld(), Feet)
			|| AChaosImpactSoloGimmick::IsSlipperyAt(GetWorld(), Feet));
		if (bOnIce != bOnSlipperyIce)
		{
			// Low friction and weak acceleration: turning and stopping take a long slide.
			bOnSlipperyIce = bOnIce;
			UCharacterMovementComponent* Movement = GetCharacterMovement();
			Movement->GroundFriction = bOnIce ? 0.45f : DefaultGroundFriction;
			Movement->BrakingDecelerationWalking = bOnIce ? 170.0f : DefaultBrakingDecelerationWalking;
			Movement->MaxAcceleration = bOnIce ? 1100.0f : DefaultMaxAcceleration;
			Movement->BrakingFriction = bOnIce ? 0.45f : DefaultBrakingFriction;
		}
	}
}

void AChaosImpactCharacter::SetIceFreezePresentation(const bool bFrozen)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	USkeletalMeshComponent* Body = GetMesh();
	if (!bFrozen)
	{
		if (Body)
		{
			Body->SetOverlayMaterial(nullptr);
			Body->bPauseAnims = false;
		}
		if (ToonCharacter)
		{
			ToonCharacter->SetPartsOverlayMaterial(nullptr);
		}
		// Shatter outward, unless the elimination burst is taking over.
		IceFreezeVisualSeconds = 0.0f;
		bIceThawing = IceBlockMesh && !bEliminated;
		if (bIceThawing)
		{
			ChaosImpactBallTypes::PlayIceShatter(this, GetActorLocation(), 1.1f, 2.0f);
			ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::CharIceShatter, GetActorLocation());
		}
		else if (IceBlockMesh)
		{
			IceBlockMesh->SetHiddenInGame(true);
			for (UProceduralMeshComponent* Shard : IceShardMeshes)
			{
				Shard->SetHiddenInGame(true);
			}
		}
		return;
	}
	if (!IceBlockMesh)
	{
		using namespace ChaosImpactIceMeshes;
		FRandomStream Stream(static_cast<int32>(GetUniqueID()));
		const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		FMeshBuffers Block;
		AppendChunk(Block, FTransform::Identity, 54.0f, HalfHeight + 10.0f, Stream);
		IceBlockMesh = CreateComponent(this, GetCapsuleComponent(), Block,
			ChaosImpactBallTypes::MakeIceCrystal(this, 0.3f, 0.14f));
		UMaterialInstanceDynamic* ShardMaterial = ChaosImpactBallTypes::MakeIceCrystal(this, 0.6f, 0.18f);
		for (int32 Index = 0; Index < 9; ++Index)
		{
			// Seven crystals jut from the sides of the block and two from its top.
			const bool bTop = Index >= 7;
			const float Angle = Index * UE_TWO_PI / 7.0f + 0.4f * FMath::Sin(Index * 3.1f);
			const FVector Outward(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f);
			const float Tilt = FMath::DegreesToRadians(bTop ? 22.0f : 38.0f + 12.0f * FMath::Sin(Index * 1.7f));
			const FVector Axis = (FVector::UpVector * FMath::Cos(Tilt) + Outward * FMath::Sin(Tilt)).GetSafeNormal();
			const FVector Base = bTop
				? FVector(Outward.X * 16.0f, Outward.Y * 16.0f, HalfHeight - 6.0f)
				: FVector(Outward.X * 42.0f, Outward.Y * 42.0f, -HalfHeight + 8.0f + (Index % 3) * 26.0f);
			FMeshBuffers Shard;
			AppendCrystal(Shard, FTransform::Identity, Stream.FRandRange(8.0f, 12.0f),
				bTop ? 50.0f : Stream.FRandRange(52.0f, 80.0f), Stream);
			if (UProceduralMeshComponent* ShardMesh = CreateComponent(this, GetCapsuleComponent(), Shard, ShardMaterial))
			{
				IceShardTransforms.Add(FTransform(FRotationMatrix::MakeFromZ(Axis).Rotator(), Base));
				IceShardMeshes.Add(ShardMesh);
			}
		}
		IceOverlayMaterial = ChaosImpactBallTypes::MakeIceCrystal(this, 0.35f, 0.14f);
	}
	if (!IceBlockMesh)
	{
		return;
	}
	bIceThawing = false;
	IceFreezeVisualSeconds = 0.0f;
	if (UMaterialInstanceDynamic* BlockMaterial = Cast<UMaterialInstanceDynamic>(IceBlockMesh->GetMaterial(0)))
	{
		BlockMaterial->SetScalarParameterValue(TEXT("Opacity"), 0.3f);
	}
	if (Body)
	{
		// Tinted and stopped mid-pose inside the block.
		Body->SetOverlayMaterial(IceOverlayMaterial);
		Body->bPauseAnims = true;
		if (ToonCharacter)
		{
			ToonCharacter->SetPartsOverlayMaterial(IceOverlayMaterial);
		}
	}
	ChaosImpactBallTypes::PlayIceShatter(this, GetActorLocation(), 0.7f, 1.0f);
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::CharFreeze, GetActorLocation());
	UpdateIceFreezePresentation(0.0f);
}

void AChaosImpactCharacter::UpdateSoundPresentation()
{
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (!Movement || !GetWorld())
	{
		return;
	}
	const FVector Feet = GetActorLocation() - FVector(0.0f, 0.0f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const bool bAlive = !bEliminated && !bEliminationEffectActive;

	// A dash (this screen's own, or another's as it arrives).
	const bool bDashing = bIsDashing || bReplicatedDashing;
	if (bDashing && !bSoundWasDashing && bAlive)
	{
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::CharDash, GetActorLocation());
	}
	bSoundWasDashing = bDashing;

	// Off the ground going up: a jump. Down again after a real fall: a landing (louder the harder).
	const bool bFalling = Movement->IsFalling();
	if (bFalling && !bSoundWasFalling && GetVelocity().Z > 200.0f && bAlive && !bDashing)
	{
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::CharJump, Feet);
	}
	if (bFalling)
	{
		SoundFallSpeed = FMath::Max(SoundFallSpeed, static_cast<float>(-GetVelocity().Z));
	}
	else
	{
		if (bSoundWasFalling && Movement->IsMovingOnGround() && SoundFallSpeed > 250.0f && bAlive)
		{
			ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::CharLand, Feet, FMath::GetMappedRangeValueClamped(
				FVector2f(250.0f, 1200.0f), FVector2f(0.55f, 1.0f), SoundFallSpeed));
		}
		SoundFallSpeed = 0.0f;
	}
	bSoundWasFalling = bFalling;

	// A ball picked up; the two swapped round.
	if (SoundBallCount >= 0 && bAlive)
	{
		if (CarriedBallCount > SoundBallCount)
		{
			ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::CharPickup, GetActorLocation());
		}
		else if (CarriedBallCount == SoundBallCount && CarriedBallCount >= 2 && CarriedBallTypes != SoundBallTypes)
		{
			ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::CharSwap, GetActorLocation());
		}
	}
	SoundBallCount = CarriedBallCount;
	SoundBallTypes = CarriedBallTypes;

	// The throw: the swing (heavier for a big snowball or a nova), and what some balls do as they leave the hand.
	if (bThrowAnimationActive && !bSoundWasThrowing)
	{
		const AChaosImpactBall* Thrown = PendingThrowBall.Get();
		const EChaosImpactBallType Type = Thrown ? Thrown->GetBallType() : LastChargedType;
		const bool bHeavy = Type == EChaosImpactBallType::Nova || (Type == EChaosImpactBallType::Snow && SnowLift > 0.5f);
		const FVector Hand = GetActorLocation() + GetActorForwardVector() * 50.0f + FVector(0.0f, 0.0f, 40.0f);
		ChaosImpactSfx::PlayAt(this, bHeavy ? EChaosImpactSfx::CharThrowHeavy : EChaosImpactSfx::CharThrow, Hand);
		switch (Type)
		{
		case EChaosImpactBallType::Fire: ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::FireThrow, Hand); break;
		case EChaosImpactBallType::Beam: ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::BeamFire, Hand); break;
		case EChaosImpactBallType::Nova: ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::NovaThrow, Hand); break;
		case EChaosImpactBallType::Thunder: ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::ThunderBounce, Hand, 0.8f); break;
		default: break;
		}
	}
	bSoundWasThrowing = bThrowAnimationActive;

	// Hit (health down, on every screen as it arrives).
	if (SoundHealth >= 0.0f && Health < SoundHealth - KINDA_SMALL_NUMBER && Health > 0.0f)
	{
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::CharHit, GetActorLocation() + FVector(0.0f, 0.0f, 40.0f));
		PlayHitFeel(false);
	}
	SoundHealth = Health;

	// The player's own charge reaching full: a small ping, on its own screen only.
	const bool bChargeFull = bIsChargingThrow && GetThrowChargeAlpha() >= 1.0f;
	if (bChargeFull && !bSoundChargeFull && IsLocallyControlled() && IsPlayerControlled()
		&& GetCarriedBallType(0) != EChaosImpactBallType::Nova)
	{
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::CharChargeReady);
	}
	bSoundChargeFull = bChargeFull;

	// A nova swelling over the head hums, rising, until it is thrown (or the charge is let go).
	const bool bNova = IsChargingNova() && bAlive;
	if (bNova && !NovaChargeSound)
	{
		NovaChargeSound = ChaosImpactSfx::PlayAttached(EChaosImpactSfx::NovaCharge, GetRootComponent());
	}
	else if (!bNova && NovaChargeSound)
	{
		ChaosImpactSfx::Stop(NovaChargeSound, 0.15f);
		NovaChargeSound = nullptr;
	}
}

void AChaosImpactCharacter::UpdateLastHitPresentation()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const UWorld* World = GetWorld();
	const AChaosImpactGameState* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
	// Everywhere HP can run low: training, the room lobby, and a VS match while it is being played.
	const bool bMatchNotInPlay = Match && Match->bVersusMatch && Match->Phase != EChaosImpactOnlinePhase::Match;
	bLastHitSmokeOn = World && !bMatchNotInPlay && !bEliminated && !bEliminationEffectActive
		&& Health > 0.0f && Health <= 1.0f;
	if (!bLastHitSmokeOn)
	{
		// Let a puff already in the air drift away instead of vanishing.
		if (LastHitSmoke && LastHitSmoke->IsActive())
		{
			LastHitSmoke->Deactivate();
		}
		NextLastHitPuffAt = 0.0;
		return;
	}
	if (!LastHitSmoke)
	{
		UNiagaraSystem* Smoke = ChaosImpactBallTypes::LoadEffect(ChaosImpactBallTypes::Effects::LastHitSmoke);
		LastHitSmoke = Smoke ? UNiagaraFunctionLibrary::SpawnSystemAttached(Smoke, GetMesh(), NAME_None,
			FVector(0.0f, 0.0f, 125.0f), FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, false,
			false) : nullptr;
		if (LastHitSmoke)
		{
			LastHitSmoke->SetUsingAbsoluteScale(true);
			LastHitSmoke->SetWorldScale3D(FVector(0.13f));
		}
	}
	if (!LastHitSmoke)
	{
		return;
	}
	// Like a fighter on high damage: a small puff every second or so, not a steady column.
	const double Now = World->GetTimeSeconds();
	if (Now >= NextLastHitPuffAt)
	{
		LastHitSmoke->Activate(true);
		LastHitPuffEndsAt = Now + 0.1;
		NextLastHitPuffAt = Now + FMath::FRandRange(1.0f, 1.5f);
	}
	else if (LastHitSmoke->IsActive() && Now >= LastHitPuffEndsAt)
	{
		LastHitSmoke->Deactivate();
	}
}

void AChaosImpactCharacter::CreateToonCharacter()
{
	if (!bUseToonCharacter || ToonCharacter || GetNetMode() == NM_DedicatedServer || !GetMesh())
	{
		return;
	}
	const AChaosImpactPlayerState* PickState = GetPlayerState<AChaosImpactPlayerState>();
	ToonCharacter = NewObject<UChaosImpactPuppetComponent>(this);
	ToonCharacter->SetupAttachment(GetMesh());
	ToonCharacter->SetRelativeScale3D(FVector(ToonCharacterScale));
	ToonCharacter->RegisterComponent();
	if (!ToonCharacter->Initialize(GetMesh(), ShownCharacterIndex(this,PickState)))
	{
		ToonCharacter->DestroyComponent();
		ToonCharacter = nullptr;
		return;
	}
	ToonCharacter->SetHeldBalls(HeldBallMesh, LeftHeldBallMesh);
	// The mannequin is still what animates and what the balls attach to; it just is not drawn.
	GetMesh()->SetHiddenInGame(true);
	GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	UpdateToonCharacter();
}

void AChaosImpactCharacter::UpdateToonCharacter()
{
	if (!bUseToonCharacter || GetNetMode() == NM_DedicatedServer || !GetWorld())
	{
		return;
	}
	const AChaosImpactPlayerState* State = GetPlayerState<AChaosImpactPlayerState>();
	// The picked character can arrive after the pawn (a remote player's choice replicates in a moment later).
	if (ToonCharacter && ToonCharacter->GetCharacterIndex() != ShownCharacterIndex(this,State))
	{
		ToonCharacter->DestroyComponent();
		ToonCharacter = nullptr;
		GetMesh()->SetHiddenInGame(false);
		CreateToonCharacter();
	}
	if (!ToonCharacter)
	{
		return;
	}
	// A team battle shows the team's colour, so the sides read at a glance. Otherwise players wear the colour they
	// picked; CPUs take the colours nobody picked, and a player with no pick yet falls back to their slot.
	int32 Colour = 0;
	const AChaosImpactGameState* Match = GetWorld()->GetGameState<AChaosImpactGameState>();
	const auto* TrainingPC = Cast<AChaosImpactPlayerController>(GetWorld()->GetFirstPlayerController());
	if (TrainingPC && TrainingPC->ShowsTrainingPauseEntries() && TrainingPC->AreTrainingTeamsEnabled() && SoloTeam >= 0)
	{
		Colour = SoloTeam % 4;
	}
	else if (State && Match && Match->IsTeamBattle() && State->TeamIndex >= 0)
	{
		Colour = State->TeamIndex;
	}
	else if (CPUNumber > 0)
	{
		TArray<int32, TInlineAllocator<4>> Free{0, 1, 2, 3};
		if (Match)
		{
			for (const APlayerState* Member : Match->PlayerArray)
			{
				const AChaosImpactPlayerState* Human = Cast<AChaosImpactPlayerState>(Member);
				if (Human && !Human->IsABot() && Human->ColourChoice >= 0)
				{
					Free.Remove(Human->ColourChoice);
				}
			}
		}
		Colour = Free.IsEmpty() ? CPUNumber % 4 : Free[(CPUNumber - 1) % Free.Num()];
	}
	else if (State && State->ColourChoice >= 0)
	{
		Colour = State->ColourChoice;
	}
	else if (State && Match && Match->bOnlineRoom)
	{
		Colour = FMath::Abs(State->JoinOrder) % 4;
	}
	else if (const APlayerController* OwningController = Cast<APlayerController>(GetController());
		OwningController && OwningController->GetLocalPlayer() && GetGameInstance())
	{
		Colour = FMath::Max(GetGameInstance()->GetLocalPlayers().IndexOfByKey(OwningController->GetLocalPlayer()), 0) % 4;
	}
	ToonCharacter->SetColourIndex(Colour);
	{
		// マイキャラ: the look its player sent (or, its own here before that comes, the one picked on this machine).
		if (ChaosImpactRoster::IsMyChara(ToonCharacter->GetCharacterIndex()))
		{
			FChaosImpactMyCharaLook Look;
			if (State && ChaosImpactMyChara::Decode(State->MyCharaData, Look))
			{
				ToonCharacter->SetMyCharaLook(Look);
			}
		}
		// カスタムカラー in every match, team battles too (the side shows on the name over the head).
		const TArray<uint8> Wanted = State && !State->IsABot() ? State->CustomColours : TArray<uint8>();
		if (Wanted != ShownCustomColours && !ChaosImpactRoster::IsMyChara(ToonCharacter->GetCharacterIndex()))
		{
			ShownCustomColours = Wanted;
			ToonCharacter->SetCustomColours(ChaosImpactCustomColour::ToPartColours(ToonCharacter->GetCharacterIndex(), Wanted));
		}
		// ペイント: the pictures they drew on it (for the character they drew them on; others' hidden if the settings say so).
		int32 PaintKey = State && !State->IsABot() && State->CharacterIndex == ToonCharacter->GetCharacterIndex() ? State->PaintKey : 0;
		if (PaintKey != 0 && !IsLocallyControlled() && !ChaosImpactSettings::IsOthersPaintShown())
		{
			PaintKey = 0;
		}
		if (PaintKey != ShownPaintKey || ShownPaintOn.Get() != ToonCharacter)
		{
			UChaosImpactPaintCache* Cache = UChaosImpactPaintCache::Get(this);
			TArray<UTexture*> Pictures;
			if (Cache && Cache->GetTextures(PaintKey, Pictures))
			{
				ToonCharacter->SetPaintLayers(Pictures);
				ShownPaintKey = PaintKey;
				ShownPaintOn = ToonCharacter;
			}
			else if (Cache)
			{
				Cache->Want(PaintKey);
			}
		}
	}
	// From the throw until just after release the thrown ball is in the mannequin's hand, so the model's hand is
	// put exactly there; the rest of the time the arm keeps its own proportions.
	const float SinceThrow = static_cast<float>(GetWorld()->GetTimeSeconds() - ThrowAnimationStartedAt);
	const float Release = ThrowReleaseDelaySeconds + 0.05f;
	const float Weight = bThrowAnimationActive && !bDriveThrowAnimation
		? FMath::Clamp(SinceThrow / 0.08f, 0.0f, 1.0f) * (1.0f - FMath::Clamp((SinceThrow - Release) / 0.15f, 0.0f, 1.0f))
		: 0.0f;
	ToonCharacter->SetRightHandExactWeight(Weight);
	// Both arms go up over the head to hold a nova being charged, or a big snowball being lifted to throw.
	float ChargeSeconds = 0.0f;
	const bool bCharging = !bThrowReleasePending && CarriedBallCount > 0 && GetPresentedCharge(ChargeSeconds);
	const EChaosImpactBallType Held = CarriedBallCount > 0 ? GetCarriedBallType(0) : EChaosImpactBallType::Normal;
	const bool bRaise = bCharging && !bEliminated && (Held == EChaosImpactBallType::Nova
		|| (Held == EChaosImpactBallType::Snow && ChaosImpactBallTypes::IsSnowOverhead(ChaosImpactBallTypes::GetSnowScale(GetSnowGrowth(0)))));
	ArmsRaisedWeight = FMath::FInterpTo(ArmsRaisedWeight, bRaise ? 1.0f : 0.0f, GetWorld()->GetDeltaSeconds(), 10.0f);
	ToonCharacter->SetArmsRaised(ArmsRaisedWeight * (1.0f - Weight));
	// A drive ball: charged, it floats cupped between both hands in front of the chest; thrown, both hands push it out;
	// steered, the right arm reaches after it, guiding it, the left fist drawn back.
	const float PoseDelta = GetWorld()->GetDeltaSeconds();
	if (bCharging)
	{
		LastChargedType = Held;
	}
	const bool bDriveCharge = bCharging && !bEliminated && Held == EChaosImpactBallType::Drive;
	const bool bDrivePush = bThrowAnimationActive && bDriveThrowAnimation && !bEliminated
		&& SinceThrow < ThrowReleaseDelaySeconds + 0.25f;
	const AChaosImpactBall* Guided = IsDriving() && !bEliminated ? FindShownDriveBall() : nullptr;
	const FVector HoldPoint = GetActorTransform().TransformPosition(DriveHoldOffset);
	DriveHoldWeight = FMath::FInterpTo(DriveHoldWeight, bDriveCharge ? 1.0f : 0.0f, PoseDelta, bDrivePush ? 9.0f : 14.0f);
	DrivePointWeight = FMath::FInterpTo(DrivePointWeight, bDrivePush || Guided ? 1.0f : 0.0f, PoseDelta,
		bDrivePush ? 24.0f : 8.0f);
	const FVector PointAt = Guided ? Guided->GetActorLocation() : HoldPoint + GetActorForwardVector() * 60.0f;
	DrivePointShown = DrivePointWeight < 0.02f ? PointAt : FMath::VInterpTo(DrivePointShown, PointAt, PoseDelta, 12.0f);
	ToonCharacter->SetDrivePose(DriveHoldWeight * (1.0f - Weight), HoldPoint, DrivePointWeight, DrivePointShown);
	// A hook ball: charged, it is swung round over the head on its chain, faster the longer it is charged; thrown, the
	// arms follow the chain out to the hook; once it has caught something, they reel it in hand over hand.
	const bool bHookSpin = bCharging && !bEliminated && (Held == EChaosImpactBallType::Hook || Held == EChaosImpactBallType::Anchor);
	const AChaosImpactHook* OwnHook = ShownHook.Get();
	if (OwnHook && (OwnHook->GetSourcePawn() != this || OwnHook->IsActorBeingDestroyed()))
	{
		OwnHook = nullptr;
		ShownHook.Reset();
	}
	const bool bOnChain = OwnHook && !bEliminated;
	const bool bReel = bOnChain && OwnHook->IsReeling();
	HookSpinAngle = FMath::Fmod(HookSpinAngle + PoseDelta * (9.0f + 9.0f * FMath::Clamp(ChargeSeconds, 0.0f, 1.0f)), UE_TWO_PI);
	HookSpinWeight = FMath::FInterpTo(HookSpinWeight, bHookSpin ? 1.0f : 0.0f, PoseDelta, bHookSpin ? 10.0f : 20.0f);
	HookChainWeight = FMath::FInterpTo(HookChainWeight, bOnChain ? 1.0f : 0.0f, PoseDelta, bOnChain ? 22.0f : 7.0f);
	HookReelWeight = FMath::FInterpTo(HookReelWeight, bReel ? 1.0f : 0.0f, PoseDelta, 12.0f);
	HookReelTime = bReel ? HookReelTime + PoseDelta : 0.0f;
	if (bOnChain)
	{
		HookAimShown = OwnHook->GetHeadLocation();
	}
	ToonCharacter->SetHookPose(HookSpinWeight * (1.0f - Weight), HookSpinAngle, HookChainWeight * (1.0f - Weight),
		HookAimShown, HookReelWeight, HookReelTime);
}

void AChaosImpactCharacter::ShowOwnHook(AChaosImpactHook* Hook)
{
	ShownHook = Hook;
}

void AChaosImpactCharacter::UpdateAnchorZip(const float DeltaSeconds)
{
	if (!IsLocallyControlled() || !GetWorld())
	{
		return;
	}
	if (!bAnchorZipping)
	{
		// Its own anchor has bitten in: off it goes (once per anchor).
		AChaosImpactHook* Own = ShownHook.Get();
		if (!Own || !IsValid(Own) || !Own->IsAnchor() || Own->GetSourcePawn() != this || Own == ZipDoneHook.Get() || bEliminated
			|| bIsDashing || !Own->ShouldZipNow())
		{
			return;
		}
		ZipHook = Own;
		ZipDoneHook = Own;
		bAnchorZipping = true;
		bZipToWall = Own->IsWallAnchor();
		AChaosImpactHook* Hook = Own;
		const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		ZipFrom = GetActorLocation();
		ZipTo = Hook->GetZipTarget() + FVector(0.0f, 0.0f, HalfHeight + 4.0f);
		ZipSeconds = 0.0f;
		ZipDuration = FMath::Max(static_cast<float>(FVector::Dist(ZipFrom, ZipTo)) / Hook->GetZipSpeed(), 0.18f);
		bZipThrough = Hook->IsPhaseAnchor();
		if (bIsChargingThrow)
		{
			CancelChargingThrow();
		}
		GetCharacterMovement()->SetMovementMode(MOVE_Flying);
		GetCharacterMovement()->Velocity = FVector::ZeroVector;
		ZipPawnResponse = GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn);
		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
		PlayControllerRumble(0.35f, 0.55f, 0.25f);
		SetAnchorZipShown(true);
		UE_LOG(LogChaosImpact, Log, TEXT("Anchor zip: %s from %s to %s (%.2fs)"), *GetNameSafe(GetPlayerState()), *ZipFrom.ToCompactString(),
			*ZipTo.ToCompactString(), ZipDuration);
	}
	if (bEliminated || bIsDashing)
	{
		EndAnchorZip(false);
		return;
	}
	const float Delta = FMath::Clamp(DeltaSeconds, 0.0f, 0.1f);
	ZipSeconds += Delta;
	// Away fast and easing in at the end, straight across (level: the anchor pulls it along, not up).
	const float T = FMath::Clamp(ZipSeconds / ZipDuration, 0.0f, 1.0f);
	const float Eased = 1.0f - (1.0f - T) * (1.0f - T);
	const FVector Want = FMath::Lerp(ZipFrom, ZipTo, Eased);
	const FVector Move = Want - GetActorLocation();
	FHitResult Blocked;
	// 光の跳躍: through the thin wall its anchor went through (to floor it found room on beyond).
	AddActorWorldOffset(Move, !bZipThrough, &Blocked);
	// Caught by a low edge (the lip of a floor a little higher than the one left): over it, as a step would be.
	const float Feet = static_cast<float>(GetActorLocation().Z) - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (!bZipThrough && Blocked.bBlockingHit && Blocked.ImpactNormal.Z < 0.5f && Blocked.ImpactPoint.Z < Feet + 70.0f)
	{
		const FVector Rest = Want - GetActorLocation();
		AddActorWorldOffset(FVector(0.0f, 0.0f, 72.0f), true);
		FHitResult Again;
		AddActorWorldOffset(FVector(Rest.X, Rest.Y, FMath::Max(Rest.Z - 72.0f, 0.0f)), true, &Again);
		Blocked = Again;
	}
	GetCharacterMovement()->Velocity = Delta > 0.0f ? Move / Delta : FVector::ZeroVector;
	const FVector Flat = (ZipTo - ZipFrom).GetSafeNormal2D();
	if (!Flat.IsNearlyZero())
	{
		SetActorRotation(Flat.Rotation());
	}
	PreventClientMoveCombining();
	if (T >= 1.0f || ZipSeconds >= AChaosImpactHook::ZipMaxSeconds || (Blocked.bBlockingHit && T > 0.15f && Blocked.ImpactNormal.Z < 0.5f))
	{
		EndAnchorZip(T >= 1.0f);
	}
}

void AChaosImpactCharacter::EndAnchorZip(const bool bArrived)
{
	const bool bWall = bZipToWall;
	bZipThrough = false;
	if (bAnchorZipping)
	{
		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ZipPawnResponse);
		SetAnchorZipShown(false);
	}
	bAnchorZipping = false;
	ZipHook.Reset();
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (Movement->MovementMode == MOVE_Flying)
	{
		Movement->SetMovementMode(MOVE_Falling);
	}
	if (!bIsDashing)
	{
		// Landing with a little of the flight's swing still in it (on the floor; at a wall it just drops in front of it).
		const FVector Flat = (ZipTo - ZipFrom).GetSafeNormal2D();
		Movement->Velocity = bArrived && !bWall ? Flat * 420.0f : FVector(0.0f, 0.0f, -100.0f);
	}
	PreventClientMoveCombining();
}

void AChaosImpactCharacter::SetAnchorZipShown(const bool bOn)
{
	if (bAnchorZipShown == bOn)
	{
		return;
	}
	bAnchorZipShown = bOn;
	if (!HasAuthority())
	{
		ServerSetAnchorZipShown(bOn);
		return;
	}
	if (bOn)
	{
		// A new flight: nobody rammed yet.
		AnchorRamHit.Reset();
		bAnchorRamTracked = false;
	}
	else
	{
		AnchorZipEndedAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	}
	ForceNetUpdate();
}

void AChaosImpactCharacter::ServerSetAnchorZipShown_Implementation(const bool bOn)
{
	SetAnchorZipShown(bOn);
}

bool AChaosImpactCharacter::TryAnchorRam(AChaosImpactCharacter* Victim, const bool bReported)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World || !IsValid(Victim) || Victim == this || Victim->IsEliminated() || Victim->IsTrainingMenuFrozen()
		|| AnchorRamHit.Contains(Victim) || (Victim->GetBallForm() && Victim->GetBallForm()->IsCaptured())
		|| AChaosImpactGameState::AreTeammates(World, this, Victim))
	{
		return false;
	}
	// Knocked along the way it flies (and away from it).
	FVector Along = GetVelocity().GetSafeNormal2D();
	if (Along.IsNearlyZero())
	{
		Along = GetActorForwardVector().GetSafeNormal2D();
	}
	const FVector Away = ((Victim->GetActorLocation() - GetActorLocation()).GetSafeNormal2D() * 0.6f + Along).GetSafeNormal2D();
	// (流星ノヴァ: a nova riding along on the anchor makes the ram a nova's.)
	const AChaosImpactHook* RamAnchor = ZipHook.Get();
	const bool bNovaRam = RamAnchor && RamAnchor->GetFusedType() == EChaosImpactBallType::Nova;
	const float Applied = UGameplayStatics::ApplyDamage(Victim, bNovaRam ? ChaosImpactBallTypes::GetNovaDamage(1.0f) : 1.0f, GetController(),
		this, nullptr);
	if (Applied <= 0.0f)
	{
		return false;
	}
	AnchorRamHit.Add(Victim);
	MulticastAnchorRam(Victim->GetActorLocation());
	if (!Victim->IsEliminated())
	{
		Victim->ApplyBlastKnockback(Away * 1150.0f + FVector(0.0f, 0.0f, 420.0f));
	}
	if (AChaosImpactHook* Anchor = ZipHook.Get(); Anchor && Anchor->GetFusedType() != EChaosImpactBallType::Normal)
	{
		// 合体: what rode along on the anchor, on whoever its thrower rams (炎の突進 burns, 体当たり入れ替え swaps…).
		ChaosImpactFusion::OnStrike(World, EChaosImpactBallType::Anchor, Anchor->GetFusedType(), Victim, Along, this,
			Anchor->GetDuelThrowDamage());
	}
	UE_LOG(LogChaosImpact, Log, TEXT("Anchor ram%s: %s on %s"), bReported ? TEXT(" (reported)") : TEXT(""), *GetName(), *Victim->GetName());
	return true;
}

void AChaosImpactCharacter::MulticastAnchorRam_Implementation(const FVector_NetQuantize At)
{
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::AnchorRam, At);
}

void AChaosImpactCharacter::ServerReportAnchorRam_Implementation(AChaosImpactCharacter* Attacker)
{
	UWorld* World = GetWorld();
	if (!World || !IsValid(Attacker) || Attacker == this || bEliminated)
	{
		return;
	}
	// Reaches here a round trip after that screen saw it: the flight may just have ended, and both copies trail.
	const float RoundTrip = GetNetworkRoundTripSeconds();
	const bool bRecent = Attacker->bAnchorZipShown || World->GetTimeSeconds() - Attacker->AnchorZipEndedAt < 0.4 + RoundTrip;
	const float Slack = FMath::Min(200.0f + 900.0f * RoundTrip, 900.0f);
	if (!bRecent || FVector::Dist2D(Attacker->GetActorLocation(), GetActorLocation()) > Slack)
	{
		UE_LOG(LogChaosImpact, Log, TEXT("Reported anchor ram rejected: %s on %s"), *Attacker->GetName(), *GetName());
		return;
	}
	TGuardValue<bool> ReportGuard(bApplyingReportedHit, true);
	Attacker->TryAnchorRam(this, true);
}

float AChaosImpactCharacter::GetAnchorRamReach() const
{
	// 雪玉アンカー: as wide as the snow riding with it was big.
	const AChaosImpactHook* Hook = ShownHook.Get();
	return AnchorRamReach + (Hook && Hook->IsAnchor() ? (Hook->GetFusionReach() - 1.0f) * AChaosImpactHook::SnowCatchPerReach : 0.0f);
}

void AChaosImpactCharacter::UpdateAnchorRam(const float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const float Radius = Capsule ? Capsule->GetScaledCapsuleRadius() : 40.0f;
	const float HalfHeight = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 90.0f;
	const FVector Here = GetActorLocation();
	if (HasAuthority())
	{
		// The host: along the stretch flown since the last frame, its own players and the CPUs (a guest says on its own).
		if (bAnchorZipShown && !bEliminated)
		{
			const FVector From = bAnchorRamTracked ? AnchorRamLast : Here;
			AnchorRamLast = Here;
			bAnchorRamTracked = true;
			for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
			{
				AChaosImpactCharacter* Victim = *It;
				if (Victim == this || Victim->IsRemotePlayerOnServer() || Victim->IsEliminated() || AnchorRamHit.Contains(Victim))
				{
					continue;
				}
				const UCapsuleComponent* Theirs = Victim->GetCapsuleComponent();
				const FVector Body = Victim->GetActorLocation();
				const FVector Near = FMath::ClosestPointOnSegment(Body, From, Here);
				if (FVector::Dist2D(Near, Body) <= Radius + GetAnchorRamReach() + (Theirs ? Theirs->GetScaledCapsuleRadius() : 40.0f)
					&& FMath::Abs(Near.Z - Body.Z) <= HalfHeight + (Theirs ? Theirs->GetScaledCapsuleHalfHeight() : 90.0f))
				{
					TryAnchorRam(Victim, false);
				}
			}
		}
		else
		{
			bAnchorRamTracked = false;
		}
	}
	else if (IsLocallyControlled() && IsPlayerControlled() && !bEliminated && !IsDashing())
	{
		// A guest's own player: someone flying on an anchor met it on this screen.
		for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
		{
			AChaosImpactCharacter* Flyer = *It;
			if (Flyer == this)
			{
				continue;
			}
			if (!Flyer->bAnchorZipShown)
			{
				AnchorRamReported.Remove(Flyer);
				continue;
			}
			if (AnchorRamReported.Contains(Flyer) || AChaosImpactGameState::AreTeammates(World, Flyer, this))
			{
				continue;
			}
			const UCapsuleComponent* Theirs = Flyer->GetCapsuleComponent();
			const FVector At = Flyer->GetPresentationLocation();
			if (FVector::Dist2D(At, Here) <= Radius + Flyer->GetAnchorRamReach() + (Theirs ? Theirs->GetScaledCapsuleRadius() : 40.0f)
				&& FMath::Abs(At.Z - Here.Z) <= HalfHeight + (Theirs ? Theirs->GetScaledCapsuleHalfHeight() : 90.0f))
			{
				AnchorRamReported.Add(Flyer);
				ServerReportAnchorRam(Flyer);
			}
		}
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateAnchorZipPresentation();
	}
}

void AChaosImpactCharacter::UpdateAnchorZipPresentation()
{
	const bool bOn = bAnchorZipShown && !bEliminated && !IsHidden();
	const double Now = FPlatformTime::Seconds();
	const FLinearColor Line(0.25f, 0.8f, 1.0f, 1.0f);
	const FLinearColor White(0.95f, 0.99f, 1.0f, 1.0f);
	const auto Effect = [this]() -> AChaosImpactFxKit*
	{
		AChaosImpactFxKit* Fx = ZipFx.Get();
		if (!IsValid(Fx))
		{
			Fx = AChaosImpactFxKit::Spawn(this, GetActorLocation());
			ZipFx = Fx;
		}
		return Fx;
	};
	const FVector Body = (IsLocallyControlled() || HasAuthority() ? GetActorLocation() : GetPresentationLocation()) + FVector(0.0f, 0.0f, 10.0f);
	FVector Along = GetVelocity().GetSafeNormal();
	if (Along.IsNearlyZero())
	{
		Along = GetActorForwardVector();
	}
	// Off and on: a ring of air where the flight begins, a smaller one where it lands.
	if (bOn != bZipFxWasOn)
	{
		bZipFxWasOn = bOn;
		if (bOn)
		{
			ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::AnchorZip, Body);
		}
		if (AChaosImpactFxKit* Fx = Effect())
		{
			FChaosImpactFxPiece Ring;
			Ring.Look = bOn ? EChaosImpactFxLook::AirRing : EChaosImpactFxLook::Ring;
			Ring.Location = Body - Fx->GetActorLocation() - (bOn ? FVector::ZeroVector : FVector(0.0f, 0.0f, 90.0f));
			Ring.Life = bOn ? 0.26f : 0.3f;
			Ring.SizeFrom = bOn ? 90.0f : 80.0f;
			Ring.SizeTo = bOn ? 300.0f : 220.0f;
			Ring.Color = Line;
			Ring.CoreColor = White;
			Ring.Intensity = 2.6f;
			Ring.Attack = 0.05f;
			Fx->Add(Ring);
		}
	}
	if (!bOn || Now < ZipFxNextAt)
	{
		return;
	}
	ZipFxNextAt = Now + 0.025;
	AChaosImpactFxKit* Fx = Effect();
	if (!Fx)
	{
		return;
	}
	const FVector At = Body - Fx->GetActorLocation();
	// A soft light about the body (small: the field stays in view).
	FChaosImpactFxPiece Glow;
	Glow.Location = At;
	Glow.Life = 0.09f;
	Glow.SizeFrom = 125.0f;
	Glow.SizeTo = 70.0f;
	Glow.Color = Line;
	Glow.CoreColor = White;
	Glow.Intensity = 1.25f;
	Glow.Attack = 0.1f;
	Glow.NoiseAmount = 0.2f;
	Fx->Add(Glow);
	// Speed lines streaming back off it.
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FVector Side = FVector::CrossProduct(Along, FVector::UpVector).GetSafeNormal();
		FChaosImpactFxPiece Streak;
		Streak.Look = EChaosImpactFxLook::Streak;
		Streak.Location = At + Side * FMath::FRandRange(-38.0f, 38.0f) + FVector(0.0f, 0.0f, FMath::FRandRange(-55.0f, 45.0f)) - Along * 30.0f;
		Streak.Velocity = -Along * FMath::FRandRange(500.0f, 800.0f);
		Streak.Drag = 4.0f;
		Streak.Life = FMath::FRandRange(0.14f, 0.22f);
		Streak.SizeFrom = 170.0f;
		Streak.SizeTo = 30.0f;
		Streak.Width = 7.0f;
		Streak.Color = Line;
		Streak.CoreColor = White;
		Streak.Intensity = 2.8f;
		Streak.Attack = 0.05f;
		Streak.ErodeTo = 0.0f;
		Fx->Add(Streak);
	}
}

bool AChaosImpactCharacter::GetHookHandLocation(FVector& OutLocation) const
{
	return ToonCharacter && GetNetMode() != NM_DedicatedServer && ToonCharacter->GetPalmLocation(true, OutLocation);
}

bool AChaosImpactCharacter::IsShowingLastHitSmoke() const
{
	return bLastHitSmokeOn && LastHitSmoke != nullptr;
}

void AChaosImpactCharacter::UpdateIceFreezePresentation(const float DeltaSeconds)
{
	if (!IceBlockMesh || (!bIceFreezeActive && !bIceThawing))
	{
		return;
	}
	IceFreezeVisualSeconds += DeltaSeconds;
	if (bIceFreezeActive)
	{
		// Snap shut with a small overshoot, then tremble just before breaking free.
		const float X = FMath::Clamp(IceFreezeVisualSeconds / 0.16f, 0.0f, 1.0f) - 1.0f;
		const float Pop = 1.0f + X * X * (3.2f * X + 2.2f);
		const float Remaining = static_cast<float>(IceFrozenUntilServerTime - GetSharedServerTime());
		const FVector Tremble = Remaining < 0.45f
			? FVector(FMath::Sin(IceFreezeVisualSeconds * 90.0f) * 2.2f, FMath::Cos(IceFreezeVisualSeconds * 77.0f) * 2.2f, 0.0f)
			: FVector::ZeroVector;
		IceBlockMesh->SetHiddenInGame(false);
		IceBlockMesh->SetRelativeLocationAndRotation(Tremble, FRotator(0.0f, 15.0f, 0.0f));
		IceBlockMesh->SetRelativeScale3D(FVector(FMath::Lerp(0.55f, 1.0f, Pop)));
		for (int32 Index = 0; Index < IceShardMeshes.Num(); ++Index)
		{
			const FTransform& Shard = IceShardTransforms[Index];
			IceShardMeshes[Index]->SetHiddenInGame(false);
			IceShardMeshes[Index]->SetRelativeLocationAndRotation(Shard.GetLocation() + Tremble, Shard.Rotator());
			IceShardMeshes[Index]->SetRelativeScale3D(FVector(FMath::Max(0.01f, Pop)));
		}
		return;
	}
	const float T = IceFreezeVisualSeconds / 0.3f;
	if (T >= 1.0f)
	{
		bIceThawing = false;
		IceBlockMesh->SetHiddenInGame(true);
		for (UProceduralMeshComponent* Shard : IceShardMeshes)
		{
			Shard->SetHiddenInGame(true);
		}
		return;
	}
	IceBlockMesh->SetRelativeScale3D(FVector(1.0f + 0.25f * T));
	if (UMaterialInstanceDynamic* BlockMaterial = Cast<UMaterialInstanceDynamic>(IceBlockMesh->GetMaterial(0)))
	{
		BlockMaterial->SetScalarParameterValue(TEXT("Opacity"), 0.3f * (1.0f - T));
	}
	for (int32 Index = 0; Index < IceShardMeshes.Num(); ++Index)
	{
		const FTransform& Shard = IceShardTransforms[Index];
		const FVector Outward = FVector(Shard.GetLocation().X, Shard.GetLocation().Y, 0.0f).GetSafeNormal();
		IceShardMeshes[Index]->SetRelativeLocationAndRotation(
			Shard.GetLocation() + Outward * (T * 150.0f) + FVector::UpVector * (T * 80.0f - T * T * 120.0f),
			Shard.Rotator() + FRotator(T * 220.0f, 0.0f, T * 160.0f));
		IceShardMeshes[Index]->SetRelativeScale3D(FVector(FMath::Max(0.01f, 1.0f - T)));
	}
}

float AChaosImpactCharacter::GetSnowGrowth(const int32 Slot) const
{
	if (Slot < 0 || Slot > 1)
	{
		return 0.0f;
	}
	// Kept per slot for whatever ball is there (0 for anything but a snowball), so shifting slots keeps it right.
	return HasAuthority() ? SnowGrowthExact[Slot] : (Slot == 0 ? SnowGrowthRight : SnowGrowthLeft) / 255.0f;
}

void AChaosImpactCharacter::SetSlotSnowGrowth(const int32 Slot, const float Growth)
{
	if (Slot < 0 || Slot > 1)
	{
		return;
	}
	const float Clamped = FMath::Clamp(Growth, 0.0f, 1.0f);
	SnowGrowthExact[Slot] = Clamped;
	(Slot == 0 ? SnowGrowthRight : SnowGrowthLeft) = static_cast<uint8>(FMath::RoundToInt(Clamped * 255.0f));
}

void AChaosImpactCharacter::UpdateSnowball()
{
	const int32 Slots = FMath::Clamp(CarriedBallCount, 0, 2);
	bool bCarriesSnow = false;
	for (int32 Slot = 0; Slot < Slots; ++Slot)
	{
		bCarriesSnow |= GetCarriedBallType(Slot) == EChaosImpactBallType::Snow;
	}
	if (HasAuthority())
	{
		const FVector Here = GetActorLocation();
		const FVector Travel = bSnowWalkTracked ? FVector(Here.X - LastSnowWalkLocation.X,
			Here.Y - LastSnowWalkLocation.Y, 0.0f) : FVector::ZeroVector;
		const float Moved = Travel.Size();
		LastSnowWalkLocation = Here;
		bSnowWalkTracked = true;
		if (!bCarriesSnow)
		{
			LastSnowMashDirection = FVector::ZeroVector;
			NextSnowMashGrowthAt = 0.0;
		}
		// Walking rolls it bigger; reversing input quickly adds a lever-mash growth burst even before momentum turns.
		// A respawn or warp is deliberately excluded.
		else if (Moved < 400.0f && !bEliminated)
		{
			float AddedGrowth = Moved / ChaosImpactBallTypes::SnowGrowDistance;
			FVector MashDirection = GetCharacterMovement()
				? GetCharacterMovement()->GetCurrentAcceleration().GetSafeNormal2D() : FVector::ZeroVector;
			// Tests, CPU teleports and very short network samples may have no acceleration; actual travel is a fallback.
			if (MashDirection.IsNearlyZero() && Moved >= ChaosImpactBallTypes::SnowMashMinTravel)
			{
				MashDirection = Travel / Moved;
			}
			if (!MashDirection.IsNearlyZero())
			{
				const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
				if (!LastSnowMashDirection.IsNearlyZero()
					&& FVector::DotProduct(MashDirection, LastSnowMashDirection) <= ChaosImpactBallTypes::SnowMashTurnDot
					&& Now >= NextSnowMashGrowthAt)
				{
					AddedGrowth += ChaosImpactBallTypes::SnowMashGrowthPerTurn;
					NextSnowMashGrowthAt = Now + ChaosImpactBallTypes::SnowMashCooldownSeconds;
				}
				LastSnowMashDirection = MashDirection;
			}
			if (AddedGrowth > 0.0f)
			{
				for (int32 Slot = 0; Slot < Slots; ++Slot)
				{
					if (GetCarriedBallType(Slot) == EChaosImpactBallType::Snow)
					{
						// (One that has run people over grows less big each time.)
						SetSlotSnowGrowth(Slot, FMath::Min(GetSnowGrowth(Slot) + AddedGrowth, FMath::Max(GetSnowGrowth(Slot), GetSnowGrowthCap(SnowRunOverHits[Slot]))));
					}
				}
			}
		}
		else if (Moved >= 400.0f)
		{
			LastSnowMashDirection = FVector::ZeroVector;
		}
	}
	// A big snowball is heavy: its carrier walks a little slower (wherever this character is moved).
	float Heaviest = 0.0f;
	for (int32 Slot = 0; Slot < Slots; ++Slot)
	{
		if (GetCarriedBallType(Slot) == EChaosImpactBallType::Snow)
		{
			Heaviest = FMath::Max(Heaviest, GetSnowGrowth(Slot));
		}
	}
	if (BaseMaxWalkSpeed > 0.0f)
	{
		const double Now = GetSharedServerTime();
		const bool bDuelIceSlow = ChaosImpactDuelBallBalance::IsDuel(GetWorld()) && IceFrozenUntilServerTime > 0.0
			&& Now >= IceFrozenUntilServerTime && Now < IceFrozenUntilServerTime + ChaosImpactDuelBallBalance::IceSlowSeconds;
		const float IceSpeed = (bDuelIceSlow ? ChaosImpactDuelBallBalance::IceSlowMultiplier : 1.f)
			// クラウンキープ: the crown's holder walks a little slower.
			* ChaosImpactParty::GetSpeedScale(this)
			// ゾンビドッジ: zombies a little slower (stopped while stunned); 爆弾ドッジ: the holder a little quicker.
			* ChaosImpactPartyTag::GetSpeedScale(this)
			// ソロ: deep snow.
			* AChaosImpactSoloGimmick::GetSpeedScale(this);
		// Charging a nova roots its thrower to the spot (so does a 訓練場 lesson about aiming).
		GetCharacterMovement()->MaxWalkSpeed = IsChargingNova() || IsDriving() || bDojoRooted ? 0.0f
			: BaseMaxWalkSpeed * (1.0f - ChaosImpactBallTypes::SnowMaxSlowdown * Heaviest) * ExplorationSpeed * IceSpeed;
	}
}

void AChaosImpactCharacter::UpdateSnowRollPresentation()
{
	// A snowball carried in the left hand grows in the hand as it grows (up to a hand's worth).
	if (LeftHeldBallMesh && CarriedBallCount > 1 && GetCarriedBallType(1) == EChaosImpactBallType::Snow)
	{
		LeftHeldBallMesh->SetRelativeScale3D(FVector(0.34f * FMath::Min(ChaosImpactBallTypes::GetSnowScale(GetSnowGrowth(1)), 1.5f)));
	}
	// The right-hand snowball is rolled along the ground in front, growing as it goes. Charging a throw, a small one
	// is picked up into the hand and thrown like any ball; a big one is lifted up over the head to be hurled.
	const bool bRightSnow = CarriedBallCount > 0 && GetCarriedBallType(0) == EChaosImpactBallType::Snow;
	const float RightScale = bRightSnow ? ChaosImpactBallTypes::GetSnowScale(GetSnowGrowth(0)) : 1.0f;
	const bool bOverhead = bRightSnow && ChaosImpactBallTypes::IsSnowOverhead(RightScale);
	float ChargeSeconds = 0.0f;
	const bool bCharging = bRightSnow && GetPresentedCharge(ChargeSeconds);
	// (Everyone rolls it, マグロ and the others who carry their balls in a fin, a fingertip or a foot included.)
	const bool bInHand = bCharging && !bOverhead;
	if (HeldBallMesh && bRightSnow && !bThrowReleasePending && !bEliminated)
	{
		HeldBallMesh->SetRelativeScale3D(FVector(0.34f * RightScale));
		HeldBallMesh->SetVisibility(bInHand, true);
		SyncHeldPrisonCages();
	}
	const float DeltaSeconds = GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.0f;
	const bool bShown = !bEliminated && bRightSnow && !bInHand && !bThrowReleasePending && !IsHidden();
	if (!bShown)
	{
		if (SnowRollMesh)
		{
			SnowRollMesh->SetVisibility(false, true);
		}
		SnowLift = 0.0f;
		return;
	}
	const bool bJustShown = !SnowRollMesh || !SnowRollMesh->IsVisible();
	if (!SnowRollMesh)
	{
		UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		if (!Sphere)
		{
			return;
		}
		if (!HeldSnowMaterial)
		{
			HeldSnowMaterial = ChaosImpactBallTypes::MakeSnow(this);
		}
		SnowRollMesh = NewObject<UStaticMeshComponent>(this);
		SnowRollMesh->SetStaticMesh(Sphere);
		SnowRollMesh->SetMaterial(0, HeldSnowMaterial);
		SnowRollMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SnowRollMesh->SetGenerateOverlapEvents(false);
		SnowRollMesh->SetupAttachment(GetRootComponent());
		SnowRollMesh->SetUsingAbsoluteLocation(true);
		SnowRollMesh->SetUsingAbsoluteRotation(true);
		SnowRollMesh->SetUsingAbsoluteScale(true);
		SnowRollMesh->RegisterComponent();
		ChaosImpactBallTypes::AttachSnowLumps(this, SnowRollMesh, HeldSnowMaterial, static_cast<int32>(GetUniqueID()));
	}
	const float Radius = 24.0f * RightScale;
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const FVector Here = GetPresentationLocation();
	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	// On the ground just in front of the feet, pushed along.
	const FVector Rolled = Here + Forward * (Capsule->GetScaledCapsuleRadius() + Radius + 28.0f)
		+ FVector(0.0f, 0.0f, Radius - Capsule->GetScaledCapsuleHalfHeight());
	const FVector Held = Here + GetOverheadHoldOffset(EChaosImpactBallType::Snow, RightScale);
	// Lifted in about a third of a second, swinging up and over; set down again if the throw is called off.
	SnowLift = FMath::FInterpConstantTo(SnowLift, bCharging && bOverhead ? 1.0f : 0.0f, DeltaSeconds, 3.2f);
	const float Lift = FMath::SmoothStep(0.0f, 1.0f, SnowLift);
	const FVector Center = FMath::Lerp(Rolled, Held, Lift) + FVector(0.0f, 0.0f, FMath::Sin(Lift * UE_PI) * Radius * 0.35f);
	if (bJustShown)
	{
		LastSnowRollLocation = Center;
	}
	const FVector Moved = Center - LastSnowRollLocation;
	LastSnowRollLocation = Center;
	const float Travel = static_cast<float>(FVector(Moved.X, Moved.Y, 0.0f).Size());
	if (Lift < 0.02f && Travel > 0.05f && Travel < 300.0f)
	{
		// Rolls without slipping: turned about the axis across its way, by the distance over its radius.
		const FVector Axis = FVector::CrossProduct(FVector::UpVector, FVector(Moved.X, Moved.Y, 0.0f) / Travel);
		SnowRollSpin = FQuat(Axis, Travel / FMath::Max(Radius, 1.0f)) * SnowRollSpin;
	}
	else if (Lift > 0.5f)
	{
		// Held up, it turns slowly.
		SnowRollSpin = FQuat(FVector::UpVector, DeltaSeconds * 0.9f) * SnowRollSpin;
	}
	SnowRollSpin.Normalize();
	SnowRollMesh->SetWorldLocationAndRotation(Center, SnowRollSpin);
	SnowRollMesh->SetWorldScale3D(FVector(0.48f * RightScale));
	SnowRollMesh->SetVisibility(true, true);
}

bool AChaosImpactCharacter::GetRolledSnowball(const bool bShown, FVector& OutCenter, float& OutRadius) const
{
	if (bEliminated || IsHidden() || bThrowReleasePending || CarriedBallCount <= 0
		|| GetCarriedBallType(0) != EChaosImpactBallType::Snow)
	{
		return false;
	}
	// Charging a throw: a small one is in the hand, a big one being lifted over the head.
	float ChargeSeconds = 0.0f;
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	if (bIsChargingThrow || GetPresentedCharge(ChargeSeconds) || !Capsule)
	{
		return false;
	}
	OutRadius = 24.0f * ChaosImpactBallTypes::GetSnowScale(GetSnowGrowth(0));
	const FVector Here = bShown ? GetPresentationLocation() : GetActorLocation();
	OutCenter = Here + GetActorForwardVector().GetSafeNormal2D() * (Capsule->GetScaledCapsuleRadius() + OutRadius + 28.0f)
		+ FVector(0.0f, 0.0f, OutRadius - Capsule->GetScaledCapsuleHalfHeight());
	return true;
}

bool AChaosImpactCharacter::IsUnderRolledSnowball(const AChaosImpactCharacter* Victim, const bool bShown) const
{
	FVector Center;
	float Radius = 0.0f;
	if (!Victim || Victim == this || GetVelocity().Size2D() < SnowRunOverMinSpeed || !GetRolledSnowball(bShown, Center, Radius)
		|| !ChaosImpactBallTypes::IsSnowOverhead(Radius / 24.0f))
	{
		return false;
	}
	const UCapsuleComponent* Capsule = Victim->GetCapsuleComponent();
	const float VictimRadius = Capsule ? Capsule->GetScaledCapsuleRadius() : 40.0f;
	const float VictimHalf = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 90.0f;
	const FVector Body = Victim->GetActorLocation();
	// Touching it across, and standing on about the same floor as it rolls on.
	return FVector::Dist2D(Body, Center) <= Radius + VictimRadius * 0.85f
		&& FMath::Abs((Body.Z - VictimHalf) - (Center.Z - Radius)) <= 90.0f;
}

bool AChaosImpactCharacter::TryRunOverWithSnowball(AChaosImpactCharacter* Victim, const bool bReported)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World || !IsValid(Victim) || Victim == this || Victim->IsEliminated() || Victim->IsTrainingMenuFrozen()
		|| (Victim->GetBallForm() && Victim->GetBallForm()->IsCaptured()) || AChaosImpactGameState::AreTeammates(World, this, Victim))
	{
		return false;
	}
	const double Now = World->GetTimeSeconds();
	if (const double* Last = SnowRunOverAt.Find(Victim); Last && Now - *Last < SnowRunOverCooldownSeconds)
	{
		return false;
	}
	const float Scale = CarriedBallCount > 0 ? ChaosImpactBallTypes::GetSnowScale(GetSnowGrowth(0)) : 1.0f;
	const FVector Away = ((Victim->GetActorLocation() - GetActorLocation()).GetSafeNormal2D() + GetActorForwardVector().GetSafeNormal2D()).GetSafeNormal2D();
	const float Applied = UGameplayStatics::ApplyDamage(Victim, 1.0f, GetController(), this, nullptr);
	if (Applied <= 0.0f)
	{
		return false;
	}
	SnowRunOverAt.Add(Victim, Now);
	if (bBallsFused && CarriedBallCount >= 2 && GetCarriedBallType(0) == EChaosImpactBallType::Snow)
	{
		// 合体: what rides along in the snowball, on whoever it rolls over (氷塊 freezes them, 溶岩玉 sets them burning…).
		ChaosImpactFusion::OnStrike(World, EChaosImpactBallType::Snow, GetCarriedBallType(1), Victim, Away, this, nullptr, &RollCarry);
	}
	// Knocked away along the way it rolls (a bigger snowball, further).
	if (!Victim->IsEliminated())
	{
		Victim->ApplyBlastKnockback(Away * (950.0f + 250.0f * FMath::Clamp(Scale - 1.0f, 0.0f, 2.0f)) + FVector(0.0f, 0.0f, 380.0f));
	}
	// The snowball pays for it: broken up (SnowRunOverBreakHits; were it more, back to its smallest each time).
	FVector Center = Victim->GetActorLocation();
	float Radius = 24.0f * Scale;
	GetRolledSnowball(false, Center, Radius);
	const bool bBroke = ++SnowRunOverHits[0] >= SnowRunOverBreakHits;
	if (bBroke && CarriedBallCount > 0)
	{
		PopCarriedBall();
		UpdateBallPresentation();
		ClientBallCountReset(CarriedBallCount, CarriedBallTypes);
	}
	else
	{
		SetSlotSnowGrowth(0, 0.0f);
	}
	ForceNetUpdate();
	MulticastSnowRunOver(Center, Scale, bBroke);
	UE_LOG(LogChaosImpact, Log, TEXT("Snowball run-over%s: %s on %s"), bReported ? TEXT(" (reported)") : TEXT(""), *GetName(), *Victim->GetName());
	return true;
}

void AChaosImpactCharacter::MulticastSnowRunOver_Implementation(FVector_NetQuantize At, const float Scale, const bool bBroke)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	ChaosImpactBallTypes::PlaySnowBurst(this, At, FMath::Clamp(Scale * (bBroke ? 0.75f : 0.5f), 0.6f, 3.2f));
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::SnowCrush, At, bBroke ? 1.0f : 0.85f);
	if (bBroke)
	{
		// (The snowball itself breaks up.)
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::SnowBurst, At, 0.9f, 0.9f);
	}
}

void AChaosImpactCharacter::UpdateSnowRunOver()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	if (HasAuthority())
	{
		// The host judges its own players and the CPUs (a guest is judged on their own screen, below).
		FVector Center;
		float Radius = 0.0f;
		if (!GetRolledSnowball(false, Center, Radius) || GetVelocity().Size2D() < SnowRunOverMinSpeed)
		{
			return;
		}
		for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
		{
			AChaosImpactCharacter* Victim = *It;
			if (Victim != this && !Victim->IsRemotePlayerOnServer() && !Victim->IsDashing() && IsUnderRolledSnowball(Victim, false))
			{
				TryRunOverWithSnowball(Victim, false);
			}
		}
		return;
	}
	if (!IsLocallyControlled() || !IsPlayerControlled() || bEliminated || IsDashing())
	{
		return;
	}
	// This screen's own player under someone's snowball as drawn here: the host is told.
	const double Now = World->GetTimeSeconds();
	for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
	{
		AChaosImpactCharacter* Attacker = *It;
		if (Attacker == this || AChaosImpactGameState::AreTeammates(World, Attacker, this) || !Attacker->IsUnderRolledSnowball(this, true))
		{
			continue;
		}
		double& Last = SnowRunOverReportedAt.FindOrAdd(Attacker, -100.0);
		if (Now - Last >= SnowRunOverCooldownSeconds)
		{
			Last = Now;
			ServerReportSnowRunOver(Attacker);
		}
	}
}

bool AChaosImpactCharacter::CanDropBall() const
{
	return !bEliminated && !bTrainingMenuFrozen && CarriedBallCount > 0 && !bIsChargingThrow && !bThrowReleasePending
		&& GetWorld() && !IsEliminationPredicted() && !IsIceFrozen() && !IsMatchInputLocked();
}

void AChaosImpactCharacter::RequestDropBall()
{
	const AChaosImpactPlayerController* MenuController = Cast<AChaosImpactPlayerController>(GetController());
	if ((MenuController && !MenuController->IsGameplayActive()) || !CanDropBall())
	{
		return;
	}
	if (HasAuthority())
	{
		DropFrontBall();
	}
	else
	{
		// Taken out of the hand at once, like a throw (-1 takes slot 0); the server's answer resolves it in order.
		PendingBallActions.Add(-1);
		ServerDropBall();
		RefreshPredictedBallCount();
	}
}

void AChaosImpactCharacter::DropFrontBall()
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World || !BallClass || CarriedBallCount <= 0)
	{
		return;
	}
	const EChaosImpactBallType Type = GetCarriedBallType(0);
	FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	if (AChaosImpactBuddyBall* Buddy = BallForm->GetHeldBall(0))
	{
		if (Buddy->IsPrisonBall()) { Buddy->DropFromCarrier(); }
		else { Buddy->ReleasePassenger(); }
		return;
	}
	if (Forward.IsNearlyZero())
	{
		Forward = FVector::ForwardVector;
	}
	const FTransform SpawnTransform(FRotator::ZeroRotator, GetActorLocation() + Forward * 60.0f);
	if (AChaosImpactBall* Ball = World->SpawnActorDeferred<AChaosImpactBall>(BallClass, SpawnTransform, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
	{
		Ball->SetBallType(Type);
		Ball->FinishSpawning(SpawnTransform);
		// Rolls a little way off (out of reach for a moment), then lies there like any landed ball.
		Ball->MakeRollingPickup(Forward * 600.0f);
	}
	PopCarriedBall();
	UpdateBallPresentation();
	UE_LOG(LogChaosImpact, Log, TEXT("%s dropped a %s ball"), *GetName(), ChaosImpactBallTypes::GetInternalName(Type));
}

void AChaosImpactCharacter::LoseCarriedBalls()
{
	if (!HasAuthority() || bEliminated || CarriedBallCount <= 0)
	{
		return;
	}
	if (bIsChargingThrow)
	{
		CancelChargingThrow();
	}
	DropCarriedBalls();
	ClearCarriedBalls();
	if (IsRemotePlayerOnServer())
	{
		ClientBallCountReset(0, 0);
	}
	UpdateBallPresentation();
}

void AChaosImpactCharacter::DropCarriedBalls()
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World || !BallClass)
	{
		return;
	}
	const int32 Count = FMath::Clamp(CarriedBallCount, 0, 2);
	for (int32 Slot = 0; Slot < Count; ++Slot)
	{
		// ClearCarriedBalls restores passengers after ordinary pickups have been dropped, keeping slot order stable.
		if (BallForm->GetHeldBall(Slot)) { continue; }
		const FVector Out = FRotator(0.0f, FMath::FRandRange(0.0f, 360.0f), 0.0f).Vector();
		const FTransform SpawnTransform(FRotator::ZeroRotator, GetActorLocation() + Out * 40.0f);
		AChaosImpactBall* Ball = World->SpawnActorDeferred<AChaosImpactBall>(BallClass, SpawnTransform, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Ball)
		{
			continue;
		}
		Ball->SetBallType(GetCarriedBallType(Slot));
		Ball->FinishSpawning(SpawnTransform);
		// Tumbles a little way off, then lies there like any landed ball (and goes if nobody takes it).
		Ball->MakeRollingPickup(Out * 700.0f);
	}
	if (Count > 0)
	{
		UE_LOG(LogChaosImpact, Log, TEXT("%s dropped %d ball(s) on going down"), *GetName(), Count);
	}
}

void AChaosImpactCharacter::RequestCancelThrow()
{
	if (!bIsChargingThrow)
	{
		return;
	}
	CancelChargingThrow();
	if (!HasAuthority())
	{
		ServerCancelCharge();
	}
}

void AChaosImpactCharacter::ServerCancelCharge_Implementation()
{
	if (bIsChargingThrow)
	{
		CancelChargingThrow();
	}
}

void AChaosImpactCharacter::ApplyBlind(const float Seconds)
{
	if (!HasAuthority() || bEliminated || Seconds <= 0.0f)
	{
		return;
	}
	BlindedUntilServerTime = FMath::Max(BlindedUntilServerTime, GetSharedServerTime() + Seconds);
}

bool AChaosImpactCharacter::IsBlinded() const
{
	return BlindedUntilServerTime > 0.0 && GetSharedServerTime() < BlindedUntilServerTime;
}

float AChaosImpactCharacter::GetBlindAmount() const
{
	// Going down clears the smoke from the view at once (also the moment this screen sees its own knockout).
	if (!IsBlinded() || bEliminated || IsEliminationPredicted())
	{
		return 0.0f;
	}
	return FMath::Clamp(static_cast<float>(BlindedUntilServerTime - GetSharedServerTime()), 0.0f, 1.0f);
}

bool AChaosImpactCharacter::GetPendingThrow(AChaosImpactBall*& OutBall, FVector& OutDirection, float& OutSpeed,
	float& OutUpSpeed, bool& bOutArc, float& OutSecondsLeft) const
{
	OutBall = PendingThrowBall.Get();
	if (!bThrowReleasePending || !OutBall)
	{
		return false;
	}
	OutDirection = PendingThrowDirection;
	OutSpeed = PendingThrowSpeed;
	OutUpSpeed = PendingThrowArcUpwardSpeed;
	bOutArc = PendingThrowFlightMode == EChaosImpactBallFlightMode::Arc;
	OutSecondsLeft = GetWorldTimerManager().IsTimerActive(ThrowReleaseTimer)
		? GetWorldTimerManager().GetTimerRemaining(ThrowReleaseTimer) : 0.0f;
	return true;
}

float AChaosImpactCharacter::GetDashRemainingSeconds() const
{
	return bIsDashing ? FMath::Max(0.0f, DashDuration - DashElapsedSeconds) : 0.0f;
}

float AChaosImpactCharacter::GetDashReadyInSeconds() const
{
	if (!GetWorld() || bEliminated || IsIceFrozen() || IsChargingNova())
	{
		// Frozen or rooted: not before that is over (charging a nova can be called off, which takes a moment).
		return IsChargingNova() ? 0.35f : 10.0f;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	// (The second of a run is ready at once.)
	float Ready = CanChainDash() ? 0.0f : FMath::Max(0.0f, NextDashAvailableAtSeconds - Now);
	if (bIsDashing && !CanChainDash())
	{
		Ready = FMath::Max(Ready, GetDashRemainingSeconds() + DashCooldownSeconds);
	}
	if (Stamina + UE_SMALL_NUMBER < DashCost)
	{
		Ready = FMath::Max(Ready, StaminaRegenPerSecond > 0.0f ? (DashCost - Stamina) / StaminaRegenPerSecond : 100.0f);
	}
	return Ready;
}

float AChaosImpactCharacter::GetChargeSecondsFor(const EChaosImpactBallType Type) const
{
	return Type == EChaosImpactBallType::Nova ? ChaosImpactBallTypes::NovaChargeSeconds : MaxChargeSeconds;
}

bool AChaosImpactCharacter::GetPresentedCharge(float& OutSeconds) const
{
	OutSeconds = 0.0f;
	if (!GetWorld() || bEliminated)
	{
		return false;
	}
	if (IsLocallyControlled() || HasAuthority())
	{
		if (!bIsChargingThrow)
		{
			return false;
		}
		OutSeconds = FMath::Max(0.0f, static_cast<float>(GetWorld()->GetTimeSeconds() - ThrowChargeStartedAt));
		return true;
	}
	if (ChargeStartServerTime < 0.0f)
	{
		return false;
	}
	OutSeconds = FMath::Max(0.0f, static_cast<float>(GetSharedServerTime() - ChargeStartServerTime));
	return true;
}

bool AChaosImpactCharacter::IsChargingNova() const
{
	float Seconds = 0.0f;
	return CarriedBallCount > 0 && GetCarriedBallType(0) == EChaosImpactBallType::Nova && GetPresentedCharge(Seconds);
}

void AChaosImpactCharacter::GetThrowFlight(const float ChargeAlpha, const EChaosImpactBallType Type, const float Scale,
	float& OutHorizontalSpeed, float& OutUpSpeed, EChaosImpactBallFlightMode& OutMode, bool& bOutOverhead) const
{
	const float ThrowSpeed = FMath::Lerp(MinimumThrowSpeed, MaximumThrowSpeed, FMath::Clamp(ChargeAlpha, 0.0f, 1.0f));
	const AChaosImpactPlayerController* PlayerController = Cast<AChaosImpactPlayerController>(GetController());
	const AChaosImpactCPUController* CPUController = Cast<AChaosImpactCPUController>(GetController());
	OutMode = PlayerController
		? PlayerController->GetBallFlightMode()
		: CPUController && !CPUController->UsesArcFlightMode()
			? EChaosImpactBallFlightMode::Straight : EChaosImpactBallFlightMode::Arc;
	OutHorizontalSpeed = ThrowSpeed;
	OutUpSpeed = 0.0f;
	bOutOverhead = false;
	if (OutMode == EChaosImpactBallFlightMode::Arc)
	{
		// Top-down throw: leave the hand level and let gravity create only the downward arc.
		OutHorizontalSpeed = ThrowSpeed * ArcThrowSpeedScale;
	}
	if (Type == EChaosImpactBallType::Snow)
	{
		// (2026-11-22) A snowball, big or small, is rolled along the floor (a big one still heaved from over the head).
		OutHorizontalSpeed = FMath::Clamp(ThrowSpeed, 1000.0f, 1800.0f);
		OutUpSpeed = 0.0f;
		OutMode = EChaosImpactBallFlightMode::Straight;
		bOutOverhead = ChaosImpactBallTypes::IsSnowOverhead(Scale);
	}
	else if (Type == EChaosImpactBallType::Nova)
	{
		// A nova is heaved slowly forward from over the head, however it was charged.
		OutHorizontalSpeed = ChaosImpactBallTypes::NovaThrowSpeed;
		OutUpSpeed = ChaosImpactBallTypes::NovaThrowUpSpeed;
		OutMode = EChaosImpactBallFlightMode::Arc;
		bOutOverhead = true;
	}
	else if (ChaosImpactBallTypes::IsGadget(Type))
	{
		// Set down rather than thrown: lobbed onto the floor ahead, further the longer it was charged.
		const float Charge = FMath::Clamp(ChargeAlpha, 0.0f, 1.0f);
		OutHorizontalSpeed = FMath::Lerp(ChaosImpactBallTypes::GadgetThrowMinSpeed, ChaosImpactBallTypes::GadgetThrowMaxSpeed, Charge);
		// (A short one is thrown down: it lands just ahead at once, no floating up and down.)
		OutUpSpeed = FMath::Lerp(ChaosImpactBallTypes::GadgetThrowDownSpeed, ChaosImpactBallTypes::GadgetThrowUpSpeed, FMath::Pow(Charge, 1.4f));
		OutMode = EChaosImpactBallFlightMode::Arc;
	}
	else if (Type == EChaosImpactBallType::Drive)
	{
		// Flies level, at a speed set by the charge (a fast one turns wider), however it is steered after.
		OutHorizontalSpeed = FMath::Lerp(ChaosImpactBallTypes::DriveMinSpeed, ChaosImpactBallTypes::DriveMaxSpeed,
			FMath::Clamp(ChargeAlpha, 0.0f, 1.0f));
		OutUpSpeed = 0.0f;
		OutMode = EChaosImpactBallFlightMode::Straight;
		bOutOverhead = false;
	}
}

float AChaosImpactCharacter::GetOverheadSnowSpeed(const float Scale, const float FullSpeed, float* OutUpSpeed) const
{
	const float Up = ChaosImpactBallTypes::SnowThrowUpSpeed;
	if (OutUpSpeed)
	{
		*OutUpSpeed = Up;
	}
	UWorld* World = GetWorld();
	const FVector Direction = AimDirection.GetSafeNormal2D();
	const float Gravity = World ? -World->GetGravityZ() : 0.0f;
	if (!World || Direction.IsNearlyZero() || Gravity <= 0.0f)
	{
		return FullSpeed;
	}
	const float Width = 24.0f * Scale + 50.0f;
	const FVector Origin = GetActorLocation();
	const float ReleaseZ = static_cast<float>(Origin.Z + GetOverheadHoldOffset(EChaosImpactBallType::Snow, Scale).Z);
	float Nearest = TNumericLimits<float>::Max();
	float BestUp = Up;
	auto Consider = [&](const AActor* Candidate, const FVector& Velocity)
	{
		// At full speed it reaches them in Along / FullSpeed (where they will be by then, worked out twice over); it
		// leaves the hand at the slope that brings it down to their middle at that moment.
		const FVector Run = FVector(Velocity.X, Velocity.Y, 0.0f).GetClampedToMaxSize(1200.0f);
		float Flight = 0.3f;
		float Along = 0.0f;
		FVector At = Candidate->GetActorLocation();
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			At = Candidate->GetActorLocation() + Run * (ThrowReleaseDelaySeconds + Flight);
			const FVector Offset = At - Origin;
			Along = static_cast<float>(Offset.X * Direction.X + Offset.Y * Direction.Y);
			Flight = FMath::Max(Along, 1.0f) / FullSpeed;
		}
		const FVector Offset = At - Origin;
		const float Across = static_cast<float>(FMath::Abs(Offset.X * Direction.Y - Offset.Y * Direction.X));
		if (Along <= 0.0f || Across > Width || Along >= Nearest)
		{
			return;
		}
		const float Rise = static_cast<float>(At.Z) - ReleaseZ;
		const float NeededUp = (Rise + 0.5f * Gravity * Flight * Flight) / Flight;
		// Further than a full-speed lob comes down: thrown as usual (it carries on past them).
		if (NeededUp > Up)
		{
			return;
		}
		Nearest = Along;
		BestUp = FMath::Max(NeededUp, -1500.0f);
	};
	for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
	{
		if (*It != this && !It->IsEliminated() && !It->IsHidden() && !AChaosImpactGameState::AreTeammates(World, this, *It))
		{
			Consider(*It, It->GetVelocity());
		}
	}
	for (TActorIterator<AChaosImpactTrainingTarget> It(World); It; ++It)
	{
		if (!It->IsDefeated() && !It->IsHidden())
		{
			Consider(*It, FVector::ZeroVector);
		}
	}
	if (OutUpSpeed)
	{
		*OutUpSpeed = BestUp;
	}
	return FullSpeed;
}

FVector AChaosImpactCharacter::GetOverheadHoldOffset(const EChaosImpactBallType Type, const float Scale) const
{
	FVector Fin;
	if (ToonCharacter && (ToonCharacter->HasAuthoredAnimations() || ToonCharacter->HasFixedCarrySockets() || ToonCharacter->HasFootCarry()) && ToonCharacter->GetPalmLocation(true, Fin))
	{
		return Fin - GetPresentationLocation();
	}
	const float HalfHeight = GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 96.0f;
	const float Radius = 24.0f * (Type == EChaosImpactBallType::Nova ? ChaosImpactBallTypes::NovaShownScale : Scale);
	return FVector(0.0f, 0.0f, Type == EChaosImpactBallType::Nova
		? HalfHeight + ChaosImpactBallTypes::NovaHoldGap + Radius : HalfHeight + Radius * 0.85f);
}

bool AChaosImpactCharacter::PredictThrowLanding(const float ChargeAlpha, FVector& OutGround, float& OutRadius) const
{
	UWorld* World = GetWorld();
	if (!World || CarriedBallCount <= 0)
	{
		return false;
	}
	const EChaosImpactBallType Type = GetCarriedBallType(0);
	const float Scale = Type == EChaosImpactBallType::Nova ? ChaosImpactBallTypes::GetNovaScale(ChargeAlpha)
		: Type == EChaosImpactBallType::Snow ? ChaosImpactBallTypes::GetSnowScale(GetSnowGrowth(0)) : 1.0f;
	if (Type == EChaosImpactBallType::Nova && bNovaTargetValid)
	{
		FVector ResolvedTarget;
		if (ResolveNovaTargetPoint(FVector(NovaTargetLocation), ResolvedTarget))
		{
			OutGround = ResolvedTarget;
			OutRadius = ChaosImpactBallTypes::GetNovaBlastRadius(Scale);
			return true;
		}
	}
	FVector Landing;
	if (!PredictThrowContact(ChargeAlpha, Landing))
	{
		return false;
	}
	const float Radius = 24.0f * (Type == EChaosImpactBallType::Nova ? ChaosImpactBallTypes::NovaShownScale : Scale);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ChaosImpactThrowPreview), false, this);
	const FCollisionObjectQueryParams Stage(ECC_WorldStatic);
	FHitResult Ground;
	if (!World->LineTraceSingleByObjectType(Ground, Landing + FVector(0.0f, 0.0f, 10.0f),
		Landing - FVector(0.0f, 0.0f, 3000.0f), Stage, Params))
	{
		return false;
	}
	OutGround = Ground.ImpactPoint;
	OutRadius = Type == EChaosImpactBallType::Nova ? ChaosImpactBallTypes::GetNovaBlastRadius(Scale) : FMath::Max(Radius, 45.0f);
	return true;
}

bool AChaosImpactCharacter::PredictThrowContact(const float ChargeAlpha, FVector& OutContact, TArray<FVector>* OutArc) const
{
	UWorld* World = GetWorld();
	if (!World || CarriedBallCount <= 0)
	{
		return false;
	}
	const EChaosImpactBallType Type = GetCarriedBallType(0);
	const float Scale = Type == EChaosImpactBallType::Nova ? ChaosImpactBallTypes::GetNovaScale(ChargeAlpha)
		: Type == EChaosImpactBallType::Snow ? ChaosImpactBallTypes::GetSnowScale(GetSnowGrowth(0)) : 1.0f;
	float Horizontal = 0.0f;
	float Upward = 0.0f;
	EChaosImpactBallFlightMode Mode = EChaosImpactBallFlightMode::Arc;
	bool bOverhead = false;
	GetThrowFlight(ChargeAlpha, Type, Scale, Horizontal, Upward, Mode, bOverhead);
	// The thrower aims with its own direction; everyone else sees it turned that way.
	const FVector Direction = (IsLocallyControlled() || HasAuthority() ? AimDirection : GetActorForwardVector()).GetSafeNormal2D();
	if (Direction.IsNearlyZero())
	{
		return false;
	}
	const FVector Here = GetPresentationLocation();
	FVector Position = bOverhead ? Here + GetOverheadHoldOffset(Type, Scale)
		: Here + Direction * ThrowSocketOffset.X + GetActorRightVector() * ThrowSocketOffset.Y + FVector::UpVector * ThrowSocketOffset.Z;
	const bool bArc = Mode == EChaosImpactBallFlightMode::Arc;
	FVector Velocity = Direction * Horizontal + FVector(0.0f, 0.0f, bArc ? Upward : 0.0f);
	const float Gravity = bArc ? World->GetGravityZ() * (Type == EChaosImpactBallType::Nova ? ChaosImpactBallTypes::NovaGravityScale : 1.0f) : 0.0f;
	const float Radius = 24.0f * (Type == EChaosImpactBallType::Nova ? ChaosImpactBallTypes::NovaShownScale : Scale);
	// The same flight the ball will make, stepped until it first touches the stage itself (a nova meets nothing else).
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ChaosImpactThrowPreview), false, this);
	const FCollisionObjectQueryParams Stage(ECC_WorldStatic);
	const FCollisionShape Shape = FCollisionShape::MakeSphere(Radius);
	constexpr float Step = 1.0f / 30.0f;
	FVector Landing = FVector::ZeroVector;
	bool bLands = false;
	for (float Time = 0.0f; Time < 4.0f; Time += Step)
	{
		if (OutArc)
		{
			OutArc->Add(Position);
		}
		const FVector Next = Position + Velocity * Step + FVector(0.0f, 0.0f, 0.5f * Gravity * Step * Step);
		Velocity.Z += Gravity * Step;
		FHitResult Hit;
		if (World->SweepSingleByObjectType(Hit, Position, Next, FQuat::Identity, Stage, Shape, Params))
		{
			Landing = Hit.bStartPenetrating ? Position : Hit.Location;
			bLands = true;
			break;
		}
		Position = Next;
	}
	if (!bLands)
	{
		return false;
	}
	if (OutArc)
	{
		OutArc->Add(Landing);
	}
	OutContact = Landing;
	return true;
}

bool AChaosImpactCharacter::PredictBarrierPlacement(const float ChargeAlpha, FVector& OutFloor, FVector& OutHeading, TArray<FVector>* OutArc) const
{
	if (CarriedBallCount <= 0 || GetCarriedBallType(0) != EChaosImpactBallType::Barrier)
	{
		return false;
	}
	FVector Contact;
	if (!PredictThrowContact(ChargeAlpha, Contact, OutArc) || !AChaosImpactGadget::FindFloor(GetWorld(), Contact, OutFloor))
	{
		return false;
	}
	OutHeading = (IsLocallyControlled() || HasAuthority() ? AimDirection : GetActorForwardVector()).GetSafeNormal2D();
	return !OutHeading.IsNearlyZero();
}

bool AChaosImpactCharacter::IsBarrierPreviewShown() const
{
	return BarrierPreviewLines && BarrierPreviewLines->IsVisible();
}

namespace
{
	/** A flat quad (seen from both sides) for the barrier preview. */
	void AppendPreviewQuad(ChaosImpactIceMeshes::FMeshBuffers& Mesh, const FVector& A, const FVector& B, const FVector& C, const FVector& D)
	{
		const int32 Base = Mesh.Vertices.Num();
		const FVector Normal = FVector::CrossProduct(B - A, D - A).GetSafeNormal();
		Mesh.Vertices.Append({A, B, C, D});
		Mesh.Normals.Append({Normal, Normal, Normal, Normal});
		Mesh.UVs.Append({FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1), FVector2D(0, 1)});
		Mesh.Triangles.Append({Base, Base + 1, Base + 2, Base, Base + 2, Base + 3, Base, Base + 2, Base + 1, Base, Base + 3, Base + 2});
	}

	/** A strip From-To, Width wide, its flat side turned toward Facing. */
	void AppendPreviewStrip(ChaosImpactIceMeshes::FMeshBuffers& Mesh, const FVector& From, const FVector& To, const float Width, const FVector& Facing)
	{
		FVector Side = FVector::CrossProduct(To - From, Facing).GetSafeNormal();
		if (Side.IsNearlyZero())
		{
			Side = FVector::CrossProduct(To - From, FVector::UpVector).GetSafeNormal();
		}
		Side *= Width * 0.5f;
		AppendPreviewQuad(Mesh, From - Side, From + Side, To + Side, To - Side);
	}
}

void AChaosImpactCharacter::UpdateBarrierPreview()
{
	UWorld* World = GetWorld();
	FVector Floor = FVector::ZeroVector, Heading = FVector::ForwardVector;
	TArray<FVector> Arc;
	const bool bShow = World && IsLocallyControlled() && !bDevAutoInput && bIsChargingThrow && !bThrowReleasePending && !bTrainingMenuFrozen
		&& !bEliminated && !IsHidden() && CarriedBallCount > 0 && GetCarriedBallType(0) == EChaosImpactBallType::Barrier
		&& PredictBarrierPlacement(GetThrowChargeAlpha(), Floor, Heading, &Arc);
	if (World)
	{
		FVector Lead = bShow ? (Floor - GetActorLocation()) * 0.45f : FVector::ZeroVector;
		Lead.Z = 0.0f;
		BarrierCameraLead = FMath::VInterpTo(BarrierCameraLead, Lead.GetClampedToMaxSize(700.0f), World->GetDeltaSeconds(), bShow ? 2.5f : 3.0f);
	}
	if (!bShow)
	{
		for (UProceduralMeshComponent* Part : {BarrierPreviewLines.Get(), BarrierPreviewPane.Get()})
		{
			if (Part && Part->IsVisible())
			{
				Part->SetVisibility(false);
			}
		}
		return;
	}
	using namespace ChaosImpactBallTypes;
	if (!BarrierPreviewLines)
	{
		const FLinearColor Color = GetColor(EChaosImpactBallType::Barrier);
		BarrierPreviewLineMaterial = MakeAdditive(this, Color, 1.1f);
		BarrierPreviewPaneMaterial = MakeAdditive(this, Color, 0.22f);
		// (Not attached to the character: they stand where the wall will, in the world.)
		BarrierPreviewLines = ChaosImpactLightning::CreateComponent(this, nullptr, BarrierPreviewLineMaterial);
		BarrierPreviewPane = ChaosImpactLightning::CreateComponent(this, nullptr, BarrierPreviewPaneMaterial);
		for (UProceduralMeshComponent* Part : {BarrierPreviewLines.Get(), BarrierPreviewPane.Get()})
		{
			if (Part)
			{
				// (Only this player's own view: a plan, not a warning to anyone else.)
				Part->SetOnlyOwnerSee(true);
			}
		}
	}
	if (!BarrierPreviewLines || !BarrierPreviewPane)
	{
		return;
	}
	ChaosImpactIceMeshes::FMeshBuffers Lines, Pane;
	const FVector Facing = ChaosImpactLightning::GetViewDirection(World);
	// The flight: a dashed line from the hand (its first steps left out: they are inside the hand) to where it comes down.
	for (int32 Index = 2; Index + 1 < Arc.Num(); Index += 2)
	{
		AppendPreviewStrip(Lines, Arc[Index], Arc[Index + 1], 10.0f, Facing);
	}
	// The wall as it will stand: a faint pane, its outline bright, a line along the floor.
	const FVector Right(-Heading.Y, Heading.X, 0.0f);
	const float Half = AChaosImpactGadget::BarrierWidth * 0.5f;
	const float Height = AChaosImpactGadget::BarrierHeight;
	const FVector Lift(0.0f, 0.0f, 3.0f);
	const FVector BottomLeft = Floor - Right * Half + Lift, BottomRight = Floor + Right * Half + Lift;
	const FVector Up(0.0f, 0.0f, Height);
	AppendPreviewQuad(Pane, BottomLeft, BottomRight, BottomRight + Up, BottomLeft + Up);
	AppendPreviewStrip(Lines, BottomLeft, BottomLeft + Up, 9.0f, Heading);
	AppendPreviewStrip(Lines, BottomRight, BottomRight + Up, 9.0f, Heading);
	AppendPreviewStrip(Lines, BottomLeft + Up, BottomRight + Up, 7.0f, Heading);
	AppendPreviewStrip(Lines, BottomLeft, BottomRight, 10.0f, FVector::UpVector);
	// Its footprint on the floor, so it reads from straight above as well (where the pane is only a line).
	const FVector Depth = Heading * 28.0f;
	AppendPreviewQuad(Pane, BottomLeft - Depth, BottomRight - Depth, BottomRight + Depth, BottomLeft + Depth);
	AppendPreviewStrip(Lines, BottomLeft - Depth, BottomRight - Depth, 6.0f, FVector::UpVector);
	AppendPreviewStrip(Lines, BottomLeft + Depth, BottomRight + Depth, 6.0f, FVector::UpVector);
	AppendPreviewStrip(Lines, BottomLeft - Depth, BottomLeft + Depth, 6.0f, FVector::UpVector);
	AppendPreviewStrip(Lines, BottomRight - Depth, BottomRight + Depth, 6.0f, FVector::UpVector);
	// (Built round the wall's floor, and the parts put there: like the nova's ring, never at the character's place.)
	for (ChaosImpactIceMeshes::FMeshBuffers* Buffers : {&Lines, &Pane})
	{
		for (FVector& Vertex : Buffers->Vertices)
		{
			Vertex -= Floor;
		}
	}
	for (UProceduralMeshComponent* Part : {BarrierPreviewLines.Get(), BarrierPreviewPane.Get()})
	{
		Part->SetWorldLocationAndRotation(Floor, FRotator::ZeroRotator);
		Part->SetWorldScale3D(FVector::OneVector);
	}
	ChaosImpactLightning::SetMesh(BarrierPreviewLines, Lines);
	ChaosImpactLightning::SetMesh(BarrierPreviewPane, Pane);
	const float Time = static_cast<float>(World->GetTimeSeconds());
	BarrierPreviewLineMaterial->SetScalarParameterValue(TEXT("Intensity"), 1.0f + 0.25f * FMath::Sin(Time * 6.0f));
	for (UProceduralMeshComponent* Part : {BarrierPreviewLines.Get(), BarrierPreviewPane.Get()})
	{
		if (!Part->IsVisible())
		{
			Part->SetVisibility(true);
		}
	}
}

void AChaosImpactCharacter::UpdateLandingPreview(const float DeltaSeconds)
{
	float Seconds = 0.0f;
	const bool bCharging = CarriedBallCount > 0 && !bThrowReleasePending && !bTrainingMenuFrozen && !IsHidden()
		&& GetPresentedCharge(Seconds);
	const EChaosImpactBallType Type = CarriedBallCount > 0 ? GetCarriedBallType(0) : EChaosImpactBallType::Normal;
	// Drawn on the ground for everyone to see: a warning of what is coming.
	const bool bNova = bCharging && Type == EChaosImpactBallType::Nova;
	FVector Ground = FVector::ZeroVector;
	float Radius = 0.0f;
	const float Alpha = FMath::Clamp(Seconds / FMath::Max(GetChargeSecondsFor(Type), 0.01f), 0.0f, 1.0f);
	if (!bNova || !PredictThrowLanding(Alpha, Ground, Radius))
	{
		if (LandingRing)
		{
			LandingRing->SetVisibility(false);
		}
		if (LandingFill)
		{
			LandingFill->SetVisibility(false);
		}
		LandingPreviewRadius = 0.0f;
		return;
	}
	using namespace ChaosImpactBallTypes;
	if (!LandingRing)
	{
		LandingRingMaterial = MakeAdditive(this, FLinearColor::White, 0.0f);
		LandingRing = ChaosImpactLightning::CreateComponent(this, GetRootComponent(), LandingRingMaterial);
		LandingFillMaterial = MakeAdditive(this, FLinearColor::White, 0.0f);
		LandingFill = NewObject<UStaticMeshComponent>(this);
		LandingFill->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
		LandingFill->SetMaterial(0, LandingFillMaterial);
		LandingFill->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		LandingFill->SetGenerateOverlapEvents(false);
		LandingFill->SetCastShadow(false);
		LandingFill->SetupAttachment(GetRootComponent());
		LandingFill->RegisterComponent();
		for (USceneComponent* Part : {static_cast<USceneComponent*>(LandingRing), static_cast<USceneComponent*>(LandingFill)})
		{
			if (Part)
			{
				Part->SetUsingAbsoluteLocation(true);
				Part->SetUsingAbsoluteRotation(true);
				Part->SetUsingAbsoluteScale(true);
			}
		}
		LandingPreviewType = EChaosImpactBallType::Normal;
	}
	if (!LandingRing || !LandingFill)
	{
		return;
	}
	if (LandingPreviewType != Type)
	{
		// A warning in hot orange.
		LandingPreviewType = Type;
		const FLinearColor Edge(1.0f, 0.42f, 0.1f);
		const FLinearColor Fill(1.0f, 0.3f, 0.06f);
		LandingRingMaterial->SetVectorParameterValue(TEXT("Color"), Edge);
		LandingRingMaterial->SetVectorParameterValue(TEXT("Base Color"), Edge);
		LandingFillMaterial->SetVectorParameterValue(TEXT("Color"), Fill);
		LandingFillMaterial->SetVectorParameterValue(TEXT("Base Color"), Fill);
		LandingPreviewRadius = 0.0f;
	}
	LandingPreviewRadius = LandingPreviewRadius <= 0.0f ? Radius : FMath::FInterpTo(LandingPreviewRadius, Radius, DeltaSeconds, 14.0f);
	LandingPreviewGround = Ground;
	if (IsLocallyControlled())
	{
		// This player's camera moves over toward where it will land, so the area is in view.
		FVector Lead = Ground - GetPresentationLocation();
		Lead.Z = 0.0f;
		NovaCameraLead = FMath::VInterpTo(NovaCameraLead, (Lead * 0.3f).GetClampedToMaxSize(900.0f), DeltaSeconds, 2.5f);
	}
	const float Area = LandingPreviewRadius;
	const float Time = static_cast<float>(GetWorld()->GetTimeSeconds());
	// An outer edge, rings closing in on the spot over and over, and a small ring at its centre.
	ChaosImpactIceMeshes::FMeshBuffers Rings;
	const float Width = FMath::Clamp(Area * 0.03f, 5.0f, 30.0f);
	ChaosImpactLightning::AppendRing(Rings, FVector::ZeroVector, Area, Width, 96);
	for (int32 Pulse = 0; Pulse < 2; ++Pulse)
	{
		const float Phase = FMath::Frac(Time * 0.9f + Pulse * 0.5f);
		ChaosImpactLightning::AppendRing(Rings, FVector::ZeroVector, Area * (1.0f - 0.85f * Phase), Width * 0.55f, 72);
	}
	ChaosImpactLightning::AppendRing(Rings, FVector::ZeroVector, FMath::Max(Area * 0.07f, 12.0f), Width * 0.8f, 24);
	ChaosImpactLightning::SetMesh(LandingRing, Rings);
	LandingRing->SetWorldLocationAndRotation(Ground + FVector(0.0f, 0.0f, 5.0f), FRotator::ZeroRotator);
	LandingRing->SetWorldScale3D(FVector::OneVector);
	LandingRing->SetVisibility(true);
	LandingRingMaterial->SetScalarParameterValue(TEXT("Intensity"), 3.0f * (0.8f + 0.2f * FMath::Sin(Time * 9.0f)));
	LandingFill->SetWorldLocationAndRotation(Ground + FVector(0.0f, 0.0f, 3.0f), FRotator::ZeroRotator);
	LandingFill->SetWorldScale3D(FVector(Area * 2.0f / 100.0f, Area * 2.0f / 100.0f, 0.02f));
	LandingFill->SetVisibility(true);
	// A full nova's area throbs brighter.
	LandingFillMaterial->SetScalarParameterValue(TEXT("Intensity"), (0.08f + 0.08f * Alpha)
		* (0.8f + 0.2f * FMath::Sin(Time * (Alpha >= 1.0f ? 14.0f : 6.0f))));
}

void AChaosImpactCharacter::UpdateNovaChargePresentation(const float DeltaSeconds)
{
	float Seconds = 0.0f;
	const bool bCharging = !bEliminated && !IsHidden() && !bThrowReleasePending && CarriedBallCount > 0
		&& GetCarriedBallType(0) == EChaosImpactBallType::Nova && GetPresentedCharge(Seconds);
	if (!bCharging)
	{
		if (bNovaChargeShown)
		{
			bNovaChargeShown = false;
			ChaosImpactBallTypes::SetNovaLookVisible(HeldNovaLook, false);
			for (FNovaMote& Mote : NovaMotes)
			{
				if (UStaticMeshComponent* MoteMesh = Mote.Mesh.Get())
				{
					MoteMesh->SetVisibility(false);
				}
				Mote.bFlying = false;
			}
			if (NovaAura)
			{
				NovaAura->Deactivate();
			}
			// Called off with the nova still in hand: back into the hand (a throw shows its own ball instead).
			if (!bThrowReleasePending)
			{
				UpdateBallPresentation();
			}
		}
		// After a throw the camera stays out while the nova flies and bursts; otherwise (called off, knocked out) it
		// comes straight back in.
		if (!GetWorld() || GetWorld()->GetTimeSeconds() >= NovaCameraHoldUntil)
		{
			NovaCameraExtra = FMath::FInterpTo(NovaCameraExtra, 0.0f, DeltaSeconds, 3.0f);
			NovaCameraLead = FMath::VInterpTo(NovaCameraLead, FVector::ZeroVector, DeltaSeconds, 3.0f);
			if (NovaCameraExtra < 1.0f && NovaCameraLead.SizeSquared() < 1.0f)
			{
				NovaCameraExtra = 0.0f;
				NovaCameraLead = FVector::ZeroVector;
			}
		}
		return;
	}
	using namespace ChaosImpactBallTypes;
	const float Alpha = FMath::Clamp(Seconds / NovaChargeSeconds, 0.0f, 1.0f);
	const float Scale = GetNovaScale(Alpha);
	// Held up small however long it is charged: the charge shows in its glow, the energy streaming in, and the area.
	const float Radius = 24.0f * NovaShownScale;
	const double Now = GetWorld()->GetTimeSeconds();
	if (!NovaAnchor)
	{
		NovaAnchor = NewObject<USceneComponent>(this);
		NovaAnchor->SetupAttachment(GetRootComponent());
		NovaAnchor->SetUsingAbsoluteLocation(true);
		NovaAnchor->RegisterComponent();
		BuildNovaLook(this, NovaAnchor, HeldNovaLook);
		UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		NovaMoteMaterial = MakeAdditive(this, FLinearColor(0.4f, 0.78f, 1.0f), 1.5f);
		constexpr int32 MoteCount = 56;
		for (int32 Index = 0; Index < MoteCount && Sphere; ++Index)
		{
			UStaticMeshComponent* MoteMesh = NewObject<UStaticMeshComponent>(this);
			MoteMesh->SetStaticMesh(Sphere);
			MoteMesh->SetMaterial(0, NovaMoteMaterial);
			MoteMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			MoteMesh->SetGenerateOverlapEvents(false);
			MoteMesh->SetCastShadow(false);
			MoteMesh->SetupAttachment(GetRootComponent());
			MoteMesh->SetUsingAbsoluteLocation(true);
			MoteMesh->SetUsingAbsoluteRotation(true);
			MoteMesh->SetUsingAbsoluteScale(true);
			MoteMesh->SetVisibility(false);
			MoteMesh->RegisterComponent();
			NovaMotes.AddDefaulted_GetRef().Mesh = MoteMesh;
		}
		if (UNiagaraSystem* Aura = LoadEffect(Effects::WarpAura))
		{
			NovaAura = UNiagaraFunctionLibrary::SpawnSystemAttached(Aura, GetRootComponent(), NAME_None,
				FVector(0.0f, 0.0f, -GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), FRotator::ZeroRotator,
				EAttachLocation::KeepRelativeOffset, false);
			if (NovaAura)
			{
				NovaAura->SetAllowScalability(false);
				NovaAura->SetRelativeScale3D(FVector(1.6f));
			}
		}
	}
	if (!bNovaChargeShown)
	{
		bNovaChargeShown = true;
		if (HeldBallMesh)
		{
			HeldBallMesh->SetVisibility(false, true);
		}
		if (NovaAura)
		{
			NovaAura->Activate(true);
		}
	}
	const FVector Here = GetPresentationLocation();
	const FVector Center = Here + GetOverheadHoldOffset(EChaosImpactBallType::Nova, Scale)
		+ FVector(0.0f, 0.0f, 6.0f * FMath::Sin(static_cast<float>(Now) * 2.2f));
	NovaAnchor->SetWorldLocation(Center);
	SetNovaLookVisible(HeldNovaLook, true);
	// Brighter as it fills; fully charged it throbs.
	const float Throb = Alpha >= 1.0f ? 0.25f * FMath::Sin(static_cast<float>(Now) * 12.0f) : 0.0f;
	UpdateNovaLook(HeldNovaLook, Radius, static_cast<float>(Now), 0.75f + 0.45f * Alpha + Throb);

	// Energy streams in from all around (the ground, the air), faster and thicker the longer it is charged.
	const float Ground = Here.Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const int32 ActiveMotes = Alpha >= 1.0f ? NovaMotes.Num() : FMath::RoundToInt(14.0f + (NovaMotes.Num() - 14.0f) * Alpha);
	for (int32 Index = 0; Index < NovaMotes.Num(); ++Index)
	{
		FNovaMote& Mote = NovaMotes[Index];
		UStaticMeshComponent* MoteMesh = Mote.Mesh.Get();
		if (!MoteMesh)
		{
			continue;
		}
		float T = Mote.bFlying ? static_cast<float>((Now - Mote.StartedAt) / Mote.Seconds) : 1.0f;
		if (T >= 1.0f)
		{
			if (Index >= ActiveMotes)
			{
				Mote.bFlying = false;
				MoteMesh->SetVisibility(false);
				continue;
			}
			// A new stream from somewhere around: mostly level and low, some from above.
			const float Angle = FMath::FRandRange(0.0f, UE_TWO_PI);
			const float Rise = FMath::FRandRange(-0.25f, 0.7f);
			const FVector Out = FVector(FMath::Cos(Angle), FMath::Sin(Angle), Rise).GetSafeNormal();
			Mote.Start = Center + Out * (Radius * 1.3f + FMath::FRandRange(700.0f, 2100.0f));
			Mote.Start.Z = FMath::Max(Mote.Start.Z, Ground + 20.0f);
			Mote.Seconds = FMath::FRandRange(0.55f, 1.0f) * (1.15f - 0.45f * Alpha);
			// The first ones set off already on their way, so the flow is there from the start.
			Mote.StartedAt = Mote.bFlying ? Now : Now - FMath::FRandRange(0.0f, Mote.Seconds);
			Mote.bFlying = true;
			T = static_cast<float>((Now - Mote.StartedAt) / Mote.Seconds);
		}
		// Accelerating inward, stretching into a streak as it goes.
		const FVector Toward = Center - Mote.Start;
		const float Along = T * T;
		const FVector Direction = Toward.GetSafeNormal();
		const float Length = 40.0f + 320.0f * T;
		const float Thick = 9.0f + 7.0f * Alpha;
		MoteMesh->SetWorldLocationAndRotation(Mote.Start + Toward * Along - Direction * Length * 0.5f, Direction.Rotation());
		MoteMesh->SetWorldScale3D(FVector(Length / 100.0f, Thick / 100.0f, Thick / 100.0f));
		MoteMesh->SetVisibility(Along < 0.97f);
	}
	if (NovaMoteMaterial)
	{
		NovaMoteMaterial->SetScalarParameterValue(TEXT("Intensity"), 1.2f + 1.3f * Alpha);
	}
	// This player's own camera draws back as its reach grows, and over toward where it will land.
	if (IsLocallyControlled())
	{
		NovaCameraExtra = FMath::FInterpTo(NovaCameraExtra, GetNovaBlastRadius(Scale) * 1.3f + 200.0f, DeltaSeconds, 3.0f);
	}
}

void AChaosImpactCharacter::ApplyBlastKnockback(const FVector& Velocity)
{
	if (bEliminated || IsMoveProof())
	{
		return;
	}
	if (IsLocallyControlled())
	{
		FVector Impulse = Velocity;
		Impulse.Z *= AppliedJumpTempo;
		LaunchCharacter(Impulse, true, true);
		PlayControllerRumble(0.8f, 1.0f, 0.4f);
	}
	else if (HasAuthority())
	{
		// A remote player moves themselves.
		ClientBlastKnockback(Velocity);
	}
}

void AChaosImpactCharacter::ClientBlastKnockback_Implementation(FVector_NetQuantize Velocity)
{
	if (!bEliminated)
	{
		FVector Impulse = Velocity;
		Impulse.Z *= AppliedJumpTempo;
		LaunchCharacter(Impulse, true, true);
		PlayControllerRumble(0.8f, 1.0f, 0.4f);
	}
}

void AChaosImpactCharacter::AddCameraShake(const float Strength, const float Seconds)
{
	if (!IsLocallyControlled() || !GetWorld() || Strength <= 0.01f)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const float Remaining = CameraShakeStrength * FMath::Clamp(1.0f - static_cast<float>(Now - CameraShakeStartedAt) / CameraShakeSeconds, 0.0f, 1.0f);
	const float Shake = Strength * ChaosImpactSettings::GetCameraShakeScale();
	if (Shake > 0.01f && Shake >= Remaining)
	{
		CameraShakeStrength = Shake;
		CameraShakeSeconds = FMath::Max(Seconds, 0.1f);
		CameraShakeStartedAt = Now;
	}
	PlayControllerRumble(0.6f * Strength, Strength, 0.5f);
}

void AChaosImpactCharacter::PlayHitFeel(const bool bKnockout)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	// The hold. The whole world stops only for a hit a player here took part in (hit or hitting; never CPU on CPU),
	// and with two or more players sharing the screen only for a knockout, so nobody else's dodge is cut into.
	// Otherwise (and online, where the clock is the server's) only the one who was hit freezes for its moment.
	const float Hold = bKnockout ? 0.08f : 0.04f;
	const auto IsHereHuman = [](const APawn* Pawn) { return Pawn && Pawn->IsPlayerControlled() && Pawn->IsLocallyControlled(); };
	const UGameInstance* Game = GetGameInstance();
	const bool bShared = Game && Game->GetNumLocalPlayers() > 1;
	const bool bInvolved = IsHereHuman(this) || IsHereHuman(LastHitSourcePawn.Get());
	if (!(bInvolved && (bKnockout || !bShared) && ChaosImpactFeel::HitStop(this, Hold)))
	{
		AnimHeldUntil = FPlatformTime::Seconds() + Hold;
	}
	// The players on this machine feel it in their camera: hard if it was them, lighter the further off they are.
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Viewer = It->Get();
		AChaosImpactCharacter* Seen = Viewer && Viewer->IsLocalController() ? Cast<AChaosImpactCharacter>(Viewer->GetPawn()) : nullptr;
		if (!Seen)
		{
			continue;
		}
		const float Near = Seen == this ? 1.0f
			: 0.45f * FMath::Clamp(1.0f - static_cast<float>(FVector::Dist2D(Seen->GetActorLocation(), GetActorLocation())) / 1800.0f, 0.0f, 1.0f);
		if (Near > 0.02f)
		{
			Seen->AddCameraShake((bKnockout ? 0.42f : 0.26f) * Near, bKnockout ? 0.32f : 0.2f);
		}
	}
	// The impact, drawn like a comic's: a white flash and lines bursting out round the one hit (a knockout bigger,
	// with a ring of it).
	if (GetNetMode() != NM_DedicatedServer)
	{
		if (AChaosImpactFxKit* Fx = GetFeelFx())
		{
			const FVector Chest = GetActorLocation() + FVector(0.0f, 0.0f, 30.0f) - Fx->GetActorLocation();
			const float Big = bKnockout ? 1.5f : 1.0f;
			const FLinearColor Gold(1.0f, 0.75f, 0.2f);
			const FLinearColor White(1.0f, 0.97f, 0.9f);
			FChaosImpactFxPiece Flash;
			Flash.Location = Chest;
			Flash.Life = 0.14f;
			Flash.SizeFrom = 160.0f * Big;
			Flash.SizeTo = 380.0f * Big;
			Flash.Color = Gold;
			Flash.CoreColor = White;
			Flash.Intensity = 5.0f;
			Flash.Attack = 0.03f;
			Flash.NoiseAmount = 0.15f;
			Fx->Add(Flash);
			const int32 Lines = bKnockout ? 16 : 10;
			const float Turn = FMath::FRandRange(0.0f, UE_TWO_PI);
			for (int32 Index = 0; Index < Lines; ++Index)
			{
				const float Angle = Turn + (Index + FMath::FRandRange(-0.3f, 0.3f)) * UE_TWO_PI / Lines;
				const FVector Out = FVector(FMath::Cos(Angle), FMath::Sin(Angle), FMath::FRandRange(-0.25f, 0.6f)).GetSafeNormal();
				FChaosImpactFxPiece Line;
				Line.Look = EChaosImpactFxLook::Streak;
				Line.Location = Chest + Out * 40.0f;
				Line.Velocity = Out * FMath::FRandRange(1300.0f, 2000.0f) * Big;
				Line.Drag = 6.0f;
				Line.Life = FMath::FRandRange(0.12f, 0.2f);
				Line.SizeFrom = 240.0f * Big;
				Line.SizeTo = 60.0f;
				Line.Width = 18.0f * Big;
				Line.Color = Gold;
				Line.CoreColor = White;
				Line.Intensity = 4.0f;
				Line.Attack = 0.03f;
				Line.ErodeTo = 0.0f;
				Fx->Add(Line);
			}
			if (bKnockout)
			{
				FChaosImpactFxPiece Ring;
				Ring.Look = EChaosImpactFxLook::Ring;
				Ring.Location = Chest - FVector(0.0f, 0.0f, 100.0f);
				Ring.Life = 0.4f;
				Ring.SizeFrom = Ring.SizeTo = 700.0f;
				Ring.RingFrom = 0.1f;
				Ring.RingTo = 0.9f;
				Ring.RingWidth = 0.05f;
				Ring.Color = Gold;
				Ring.CoreColor = White;
				Ring.Intensity = 2.5f;
				Ring.Attack = 0.04f;
				Ring.ErodeTo = 0.7f;
				Fx->Add(Ring);
			}
		}
	}
	// A low thud under the hit's own sound.
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::CharThud, GetActorLocation() + FVector(0.0f, 0.0f, 40.0f),
		bKnockout ? 1.0f : 0.7f, bKnockout ? 0.85f : 1.0f);
}

void AChaosImpactCharacter::SpawnDashGhost()
{
	USkeletalMeshComponent* Body = GetMesh();
	static TWeakObjectPtr<UMaterialInterface> GhostLook;
	if (!GhostLook.IsValid())
	{
		GhostLook = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/ChaosImpact/FX/Kit/M_CIFX_AuraShell.M_CIFX_AuraShell"));
	}
	if (!Body || !GhostLook.IsValid())
	{
		return;
	}
	// A see-through copy of the body in this very pose, pale blue and brightest at its outline, left where it is.
	UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(GhostLook.Get(), this);
	Look->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.15f, 0.55f, 1.0f));
	Look->SetVectorParameterValue(TEXT("CoreColor"), FLinearColor(0.8f, 0.95f, 1.0f));
	Look->SetScalarParameterValue(TEXT("Inflate"), 0.0f);
	Look->SetScalarParameterValue(TEXT("Speed"), 0.0f);
	Look->SetScalarParameterValue(TEXT("Intensity"), 2.2f);
	FDashGhost& Ghost = DashGhosts.AddDefaulted_GetRef();
	Ghost.Look = Look;
	TArray<USceneComponent*> Parts;
	Body->GetChildrenComponents(true, Parts);
	Parts.Insert(Body, 0);
	const auto Solid = [](const UPrimitiveComponent* Part)
	{
		// The body's own solid parts (not glows, shells or other effects riding on it).
		const UMaterialInterface* Material = Part->GetMaterial(0);
		const EBlendMode Blend = Material ? Material->GetBlendMode() : BLEND_Opaque;
		return Part->IsVisible() && !Part->bHiddenInGame && (Blend == BLEND_Opaque || Blend == BLEND_Masked);
	};
	const auto Finish = [this, Look, &Ghost](UMeshComponent* Copy, const FTransform& Where)
	{
		Copy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Copy->SetGenerateOverlapEvents(false);
		Copy->SetCastShadow(false);
		Copy->bReceivesDecals = false;
		Copy->SetUsingAbsoluteLocation(true);
		Copy->SetUsingAbsoluteRotation(true);
		Copy->SetUsingAbsoluteScale(true);
		Copy->RegisterComponent();
		Copy->SetWorldTransform(Where);
		for (int32 Slot = 0; Slot < Copy->GetNumMaterials(); ++Slot)
		{
			Copy->SetMaterial(Slot, Look);
		}
		Ghost.Parts.Add(Copy);
	};
	for (USceneComponent* Scene : Parts)
	{
		if (DashTrailPieces.Contains(Scene))
		{
			continue;
		}
		if (USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(Scene); Skin && Skin->GetSkeletalMeshAsset() && Solid(Skin))
		{
			UPoseableMeshComponent* Copy = NewObject<UPoseableMeshComponent>(this);
			Copy->SetSkinnedAssetAndUpdate(Skin->GetSkeletalMeshAsset());
			Finish(Copy, Skin->GetComponentTransform());
			Copy->CopyPoseFromSkeletalComponent(Skin);
		}
		else if (UPoseableMeshComponent* Pose = Cast<UPoseableMeshComponent>(Scene); Pose && Pose->GetSkinnedAsset() && Solid(Pose))
		{
			UPoseableMeshComponent* Copy = NewObject<UPoseableMeshComponent>(this);
			Copy->SetSkinnedAssetAndUpdate(Pose->GetSkinnedAsset());
			Finish(Copy, Pose->GetComponentTransform());
			for (int32 Bone = 0; Bone < Pose->GetNumBones(); ++Bone)
			{
				Copy->SetBoneTransformByName(Pose->GetBoneName(Bone), Pose->GetBoneTransform(Bone), EBoneSpaces::WorldSpace);
			}
		}
		else if (UStaticMeshComponent* Rigid = Cast<UStaticMeshComponent>(Scene); Rigid && Rigid->GetStaticMesh() && Solid(Rigid))
		{
			UStaticMeshComponent* Copy = NewObject<UStaticMeshComponent>(this);
			Copy->SetStaticMesh(Rigid->GetStaticMesh());
			Finish(Copy, Rigid->GetComponentTransform());
		}
	}
}

void AChaosImpactCharacter::UpdateDashGhosts(const float DeltaSeconds, const bool bDashing)
{
	// Through a dash an afterimage is left every few hundredths of a second; each fades out with イージーイーズ.
	constexpr float GhostSeconds = 0.3f;
	if (bDashing)
	{
		GhostOwed += DeltaSeconds;
		if (GhostOwed >= 0.045f || !bGhostDashing)
		{
			GhostOwed = 0.0f;
			SpawnDashGhost();
		}
	}
	bGhostDashing = bDashing;
	for (int32 Index = DashGhosts.Num() - 1; Index >= 0; --Index)
	{
		FDashGhost& Ghost = DashGhosts[Index];
		Ghost.Age += DeltaSeconds;
		const float Left = 1.0f - ChaosImpactEase::InOut(Ghost.Age / GhostSeconds);
		if (UMaterialInstanceDynamic* Look = Ghost.Look.Get())
		{
			Look->SetScalarParameterValue(TEXT("Opacity"), 1.3f * Left);
		}
		if (Ghost.Age >= GhostSeconds)
		{
			for (const TWeakObjectPtr<UMeshComponent>& Part : Ghost.Parts)
			{
				if (UMeshComponent* Copy = Part.Get())
				{
					Copy->DestroyComponent();
				}
			}
			DashGhosts.RemoveAtSwap(Index);
		}
	}
}

AChaosImpactFxKit* AChaosImpactCharacter::GetFeelFx()
{
	AChaosImpactFxKit* Fx = FeelFx.Get();
	if (!Fx)
	{
		// One per character, standing where it was made (pieces are placed in the world relative to it).
		Fx = AChaosImpactFxKit::Spawn(this, GetActorLocation());
		FeelFx = Fx;
	}
	return Fx;
}

void AChaosImpactCharacter::UpdateFeelPresentation(const float DeltaSeconds)
{
	UWorld* World = GetWorld();
	USkeletalMeshComponent* Body = GetMesh();
	if (!World || !Body || DeltaSeconds <= 0.0f)
	{
		return;
	}
	const bool bAlive = !bEliminated && !bEliminationEffectActive;
	const bool bLocalView = IsLocallyControlled() && IsPlayerControlled();
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const bool bGround = Movement && Movement->IsMovingOnGround();

	// How it moves as drawn (from where it is each frame, so other players' characters count too).
	const FVector Location = GetActorLocation();
	FVector Seen = FeelLastLocation.IsZero() ? FVector::ZeroVector : (Location - FeelLastLocation) / DeltaSeconds;
	Seen.Z = 0.0f;
	FeelLastLocation = Location;
	if (Seen.SizeSquared() > FMath::Square(3200.0f))
	{
		// A respawn or a warp, not a run.
		Seen = FeelVelocity;
	}
	FeelAcceleration = FMath::VInterpTo(FeelAcceleration, (Seen - FeelVelocity) / DeltaSeconds, DeltaSeconds, 14.0f);
	FeelVelocity = Seen;

	const bool bDashing = bIsDashing || bReplicatedDashing;
	const bool bDashStart = bDashing && !bFeelWasDashing;

	// The camera widens for a moment at a dash or a hard throw, and runs a little ahead of the way it is going.
	const bool bThrowing = bThrowAnimationActive;
	if (bLocalView && FollowCamera)
	{
		if (BaseFieldOfView < 0.0f)
		{
			BaseFieldOfView = FollowCamera->FieldOfView;
		}
		if (bDashStart)
		{
			FovKickVelocity += 150.0f;
		}
		if (bThrowing && !bFeelWasThrowing)
		{
			FovKickVelocity += 40.0f + 90.0f * FeelThrowCharge;
		}
		FovKick = ChaosImpactEase::SpringTo(FovKick, 0.0f, FovKickVelocity, DeltaSeconds, 0.18f);
		const float ShoulderFov = ShoulderCamera && IsShoulderViewActive() && bIsChargingThrow ? -ShoulderCamera->ChargeFovDrop : 0.0f;
		ShoulderFovOffset = ChaosImpactEase::SpringTo(ShoulderFovOffset, ShoulderFov, ShoulderFovVelocity, DeltaSeconds, 0.16f);
		FollowCamera->SetFieldOfView(BaseFieldOfView + FovKick + ShoulderFovOffset);
		CameraMoveLead = bAlive && !bDashing ? (Seen * 0.12f).GetClampedToMaxSize(110.0f) : FVector::ZeroVector;
	}
	if (FollowCamera)
	{
		// スマホ版を縦に: the width kept (the engine keeps the height, which leaves a slit across a tall screen), at a
		// narrower angle so the edges do not stretch; the boom further back (above). Any character seen (観戦 too).
		if (BaseFieldOfView < 0.0f)
		{
			BaseFieldOfView = FollowCamera->FieldOfView;
		}
		const float Upright = GetUprightViewBlend();
		FollowCamera->bOverrideAspectRatioAxisConstraint = Upright > 0.0f;
		FollowCamera->AspectRatioAxisConstraint = EAspectRatioAxisConstraint::AspectRatio_MaintainXFOV;
		const float Kick = bLocalView ? FovKick + ShoulderFovOffset : 0.0f;
		if (Upright > 0.0f)
		{
			// (At a square screen both ways give the same width: from there to the upright angle.)
			const float Square = FMath::RadiansToDegrees(2.0f * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(BaseFieldOfView * 0.5f)) * 9.0f / 16.0f));
			FollowCamera->SetFieldOfView(FMath::Lerp(Square, UprightFieldOfView, Upright) + Kick * 0.8f);
		}
		else if (!bLocalView)
		{
			FollowCamera->SetFieldOfView(BaseFieldOfView);
		}
	}
	// A throw's whoosh, sharper the harder it was thrown.
	if (bThrowing && !bFeelWasThrowing && bAlive)
	{
		const float Charge = bLocalView ? FeelThrowCharge : 0.4f;
		ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::CharWhoosh, Location + GetActorForwardVector() * 60.0f,
			0.55f + 0.45f * Charge, 0.9f + 0.3f * Charge);
	}
	UpdateDashGhosts(DeltaSeconds, bDashing && bAlive);
	bFeelWasDashing = bDashing;
	bFeelWasThrowing = bThrowing;

	// Online, the one who was hit holds still for its moment.
	const bool bHeld = FPlatformTime::Seconds() < AnimHeldUntil;
	if (bHeld != bAnimHeld)
	{
		bAnimHeld = bHeld;
		Body->GlobalAnimRateScale = bHeld ? 0.0f : 1.0f;
	}

	// The body leans into a start, a stop and a turn (and hard forward through a dash), from the feet.
	if (!bMeshLeanBaseSet)
	{
		MeshLeanBase = Body->GetRelativeRotation().Quaternion();
		bMeshLeanBaseSet = true;
	}
	const bool bLean = bAlive && !bWindCarryPosed && !Body->bPauseAnims && (bGround || bDashing);
	FVector2D Target = FVector2D::ZeroVector;
	if (bLean)
	{
		const FVector Local = GetActorTransform().InverseTransformVectorNoScale(FeelAcceleration);
		Target.X = bDashing ? 11.0f : FMath::Clamp(static_cast<float>(Local.X) / 3800.0f, -1.0f, 1.0f) * 7.0f;
		Target.Y = bDashing ? 0.0f : FMath::Clamp(static_cast<float>(Local.Y) / 3800.0f, -1.0f, 1.0f) * 6.0f;
	}
	MeshLean = ChaosImpactEase::SpringTo(MeshLean, Target, MeshLeanVelocity, DeltaSeconds, 0.09f);
	if (bLean && (MeshLean.SizeSquared() > 0.01f || bMeshLeaning))
	{
		bMeshLeaning = MeshLean.SizeSquared() > 0.0025f;
		Body->SetRelativeRotation(FQuat(FRotator(static_cast<float>(-MeshLean.X), 0.0f, static_cast<float>(MeshLean.Y))) * MeshLeanBase);
	}
	else if (bMeshLeaning && !bLean)
	{
		bMeshLeaning = false;
		MeshLean = FVector2D::ZeroVector;
		MeshLeanVelocity = FVector2D::ZeroVector;
		if (!bWindCarryPosed)
		{
			Body->SetRelativeRotation(MeshLeanBase);
		}
	}
}

void AChaosImpactCharacter::UpdateCameraShake()
{
	if (!FollowCamera || !GetWorld())
	{
		return;
	}
	const float Left = 1.0f - static_cast<float>(GetWorld()->GetTimeSeconds() - CameraShakeStartedAt) / CameraShakeSeconds;
	if (Left <= 0.0f)
	{
		if (bCameraShaking)
		{
			bCameraShaking = false;
			FollowCamera->SetRelativeLocation(CameraRestLocation);
		}
		return;
	}
	if (!bCameraShaking)
	{
		bCameraShaking = true;
		CameraRestLocation = FollowCamera->GetRelativeLocation();
	}
	const float Amount = 55.0f * CameraShakeStrength * Left * Left;
	FollowCamera->SetRelativeLocation(CameraRestLocation
		+ FVector(0.0f, FMath::FRandRange(-1.0f, 1.0f) * Amount, FMath::FRandRange(-1.0f, 1.0f) * Amount));
}

bool AChaosImpactCharacter::IsDriving() const
{
	const double Now = GetSharedServerTime();
	if (DriveEndsAt > 0.0)
	{
		return Now < DriveEndsAt;
	}
	// Another screen's player: from the replicated end time.
	return !IsLocallyControlled() && !HasAuthority() && DriveEndsAtServerTime > 0.0f && Now < DriveEndsAtServerTime;
}

const AChaosImpactBall* AChaosImpactCharacter::FindShownDriveBall()
{
	if (const AChaosImpactBall* Ball = DrivenBall.Get())
	{
		return Ball;
	}
	if (ShownDriveBall.IsValid() && !ShownDriveBall->HasDetonated())
	{
		return ShownDriveBall.Get();
	}
	UWorld* World = GetWorld();
	if (!World || World->GetTimeSeconds() < NextDriveBallSearchAt)
	{
		return nullptr;
	}
	NextDriveBallSearchAt = World->GetTimeSeconds() + 0.2;
	for (TActorIterator<AChaosImpactBall> It(World); It; ++It)
	{
		if (It->GetBallType() == EChaosImpactBallType::Drive && !It->HasDetonated() && It->GetDriveControlLeft() >= 0.0f
			&& It->WasThrownBy(this))
		{
			ShownDriveBall = *It;
			return *It;
		}
	}
	return nullptr;
}

void AChaosImpactCharacter::SetAIDriveSteer(const FVector& Direction)
{
	DriveSteer = FVector(Direction.X, Direction.Y, 0.0f).GetSafeNormal();
	DriveSteerAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
}

void AChaosImpactCharacter::OnDriveBallAdopted(AChaosImpactBall* Predicted, AChaosImpactBall* Adopted)
{
	if (Adopted && Adopted->GetBallType() == EChaosImpactBallType::Drive && Adopted->GetDriveControlLeft() > 0.f
		&& (!DrivenBall.IsValid() || DrivenBall.Get() == Predicted || DrivenBall.Get() == Adopted))
	{
		// Use the actual server lifetime, including when the preview expired during a network delay.
		DriveEndsAt = GetSharedServerTime() + Adopted->GetDriveControlLeft() * ChaosImpactBallTypes::DriveControlSeconds;
		DrivenBall = Adopted;
		Adopted->SetDriveSteer(DriveSteer);
	}
}

void AChaosImpactCharacter::BeginDriving(AChaosImpactBall* Ball)
{
	if (!Ball || !GetWorld())
	{
		return;
	}
	DriveEndsAt = GetSharedServerTime() + ChaosImpactBallTypes::DriveControlSeconds;
	DrivenBall = Ball;
	DriveSteer = FVector::ZeroVector;
	LastSentDriveSteer = FVector::ZeroVector;
	Ball->BeginDrive(DriveEndsAt);
	if (HasAuthority())
	{
		DriveEndsAtServerTime = static_cast<float>(DriveEndsAt);
		ForceNetUpdate();
	}
	UE_LOG(LogChaosImpact, Log, TEXT("%s steers a drive ball for %.1f s"), *GetName(), ChaosImpactBallTypes::DriveControlSeconds);
}

void AChaosImpactCharacter::UpdateDriving(const float DeltaSeconds)
{
	if (DriveEndsAt <= 0.0 || !GetWorld())
	{
		return;
	}
	const double Now = GetSharedServerTime();
	AChaosImpactBall* Ball = DrivenBall.Get();
	if ((!Ball || Ball->HasDetonated()) && !HasAuthority() && IsLocallyControlled() && Now < DriveEndsAt)
	{
		// The preview went before the server's ball was matched to it: find that ball.
		for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
		{
			if (It->GetBallType() == EChaosImpactBallType::Drive && !It->HasDetonated() && It->GetDriveControlLeft() >= 0.0f
				&& It->WasThrownBy(this))
			{
				Ball = *It;
				DrivenBall = Ball;
				break;
			}
		}
	}
	if ((!Ball && HasAuthority()) || (Ball && Ball->HasDetonated()) || bEliminated || Now >= DriveEndsAt + 0.1)
	{
		EndDriving(false);
		return;
	}
	if (IsLocallyControlled())
	{
		if (const AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(GetController());
			PC && Ball && PC->IsGameplayActive() && !bTrainingMenuFrozen
			&& ChaosImpactSettings::IsMouseOnlyScheme(ChaosImpactSettings::GetPlayerControlScheme(PC)))
		{
			FVector Point;
			if (FindMouseAimPoint(Point) && !IsPointerOverGameplayUI())
			{
				DriveSteer = (Point - Ball->GetActorLocation()).GetSafeNormal2D();
				DriveSteerAt = GetWorld()->GetTimeSeconds();
			}
		}
		// A player's controls arrive only while held: a moment without them is straight on.
		if (GetWorld()->GetTimeSeconds() - DriveSteerAt > 0.08)
		{
			DriveSteer = FVector::ZeroVector;
		}
		// Keep forwarding input even in the short gap between an expired preview and the server actor.
		if (Ball) { Ball->SetDriveSteer(DriveSteer); }
		if (!HasAuthority() && (FVector::DistSquared(DriveSteer, LastSentDriveSteer) > 0.0004 || Now >= NextDriveSendAt))
		{
			ServerDriveSteer(DriveSteer);
			LastSentDriveSteer = DriveSteer;
			NextDriveSendAt = Now + 0.1;
		}
	}
}

void AChaosImpactCharacter::EndDriving(const bool bLetGo)
{
	AChaosImpactBall* Ball = DrivenBall.Get();
	if (bLetGo)
	{
		if (Ball && !Ball->HasDetonated())
		{
			Ball->FizzleDrive();
		}
		if (!HasAuthority() && IsLocallyControlled())
		{
			ServerCancelDrive();
		}
	}
	DrivenBall.Reset();
	DriveEndsAt = -1.0;
	DriveSteer = FVector::ZeroVector;
	if (HasAuthority())
	{
		DriveEndsAtServerTime = -1.0f;
		ForceNetUpdate();
	}
}

void AChaosImpactCharacter::SendOwnDriveState(AChaosImpactBall* Ball)
{
	if (!Ball || HasAuthority() || !IsLocallyControlled() || !GetWorld())
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now < NextDriveStateAt)
	{
		return;
	}
	NextDriveStateAt = Now + 1.0 / 30.0;
	ServerDriveState(Ball, Ball->GetActorLocation(), Ball->GetDriveHeading());
}

void AChaosImpactCharacter::ServerDriveState_Implementation(AChaosImpactBall* Ball, const FVector_NetQuantize Location,
	const FVector_NetQuantizeNormal Heading)
{
	if (IsValid(Ball) && Ball == DrivenBall.Get() && Ball->WasThrownBy(this))
	{
		Ball->ApplyOwnerDriveState(FVector(Location), FVector(Heading), GetNetworkRoundTripSeconds() * 0.5f);
	}
}

void AChaosImpactCharacter::ServerDriveSteer_Implementation(const FVector_NetQuantizeNormal Direction)
{
	DriveSteer = FVector(Direction.X, Direction.Y, 0.0f).GetSafeNormal();
	if (AChaosImpactBall* Ball = DrivenBall.Get())
	{
		Ball->SetDriveSteer(DriveSteer);
	}
}

void AChaosImpactCharacter::ServerCancelDrive_Implementation()
{
	if (IsDriving())
	{
		EndDriving(true);
	}
}

void AChaosImpactCharacter::StopDrivenBall()
{
	if (IsDriving())
	{
		EndDriving(true);
	}
}

#if !UE_BUILD_SHIPPING
// Measuring on a phone (2026-11-18): what the game thread pays for, switched off one at a time.
//   CI.MeshCollision 0|1: the characters' own meshes' collision bodies (moved with every pose).
//   CI.HudPaint 0|1: the in-play HUD drawn or not.
//   CI.AnimRate 0|1: the other characters' animation at a lower rate when small on screen (update rate optimisations).
static FAutoConsoleCommandWithWorldAndArgs GChaosImpactMeshCollisionCommand(TEXT("CI.MeshCollision"), TEXT("0|1"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const bool bOn = Args.Num() == 0 || Args[0] != TEXT("0");
		for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
		{
			It->GetMesh()->SetCollisionEnabled(bOn ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
		}
	}));
static FAutoConsoleCommandWithWorldAndArgs GChaosImpactHudPaintCommand(TEXT("CI.HudPaint"), TEXT("0|1"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const bool bOn = Args.Num() == 0 || Args[0] != TEXT("0");
		for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
		{
			if (UUserWidget* Hud = It->GetChargeWidgetForTests())
			{
				Hud->SetVisibility(bOn ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			}
		}
	}));
static FAutoConsoleCommandWithWorldAndArgs GChaosImpactAnimRateCommand(TEXT("CI.AnimRate"), TEXT("0|1"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const bool bOn = Args.Num() > 0 && Args[0] != TEXT("0");
		for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
		{
			if (!It->IsLocallyControlled() || !It->IsPlayerControlled())
			{
				It->GetMesh()->bEnableUpdateRateOptimizations = bOn;
			}
		}
	}));
#endif

void AChaosImpactCharacter::SetSceneHudShown(const float Shown)
{
	if (ChargeWidget)
	{
		ChargeWidget->SetSceneShown(Shown);
	}
}

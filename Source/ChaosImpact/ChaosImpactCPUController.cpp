#include "ChaosImpactCPUController.h"
#include "ChaosImpactStageBase.h"
#include "ChaosImpactSuddenDeathZone.h"
#include "ChaosImpactRoyaleField.h"
#include "ChaosImpactPartyTag.h"
#include "ChaosImpact.h"
#include "ChaosImpactSoloGimmick.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "ChaosImpactParty.h"
#include "ChaosImpactCrashBall.h"
#include "ChaosImpactGameMode.h"

#include "ChaosImpactBall.h"
#include "ChaosImpactBallFormComponent.h"
#include "ChaosImpactBuddyBall.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactHazardZone.h"
#include "ChaosImpactGadget.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSimaeBird.h"
#include "ChaosImpactTornado.h"
#include "ChaosImpactTackleComponent.h"
#include "ChaosImpactHook.h"
#include "CollisionShape.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/ScopeExit.h"

namespace
{
	/** Matches AChaosImpactBall's collision sphere. */
	constexpr float BallRadius = 24.0f;
	constexpr float ThreatStepSeconds = 0.025f;
	constexpr float ThreatHorizonSeconds = 1.1f;
	// (A throw's trial flight is checked along each step, not only at its ends: a longer step misses nothing.)
	constexpr float ShotStepSeconds = 0.03f;
	/** Extra distance a dodge must keep from a ball beyond touching. */
	constexpr float EvasionSafeMargin = 26.0f;
	/** Human reaction time assumed when judging how hard a shot is to dodge. */
	constexpr float OpponentReactionSeconds = 0.24f;
	constexpr float PickupReach = 108.0f;
}

AChaosImpactCPUController::AChaosImpactCPUController()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.0f;
	// VS matches rank CPUs and put them in teams like everyone else.
	bWantsPlayerState = true;
}

void AChaosImpactCPUController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	if (AChaosImpactCharacter* Placed = Cast<AChaosImpactCharacter>(InPawn); Placed && !bMatchCPU)
	{
		// A character placed in a level: its own settings say how strong, and placed enemies stand together.
		SetDifficulty(static_cast<int32>(Placed->CPULevel));
		if (Placed->SoloTeam < 0)
		{
			Placed->SoloTeam = AChaosImpactCharacter::SoloEnemyTeam;
		}
	}
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	// (Each CPU thinks at its own moments: not all of them in the same frame.)
	NextDecisionAt = Now + 0.2f + FMath::FRandRange(0.0f, 0.05f);
	NextThrowAt = Now + 0.9f * ThrowDelayScale;
	NextBankSearchAt = Now;
	IdleUntil = 0.0f;
	UnnoticedBalls.Reset();
	NextStrafeChangeAt = Now + 1.0f;
	NextJumpAt = Now + 0.5f;
	StrafeSign = FMath::FRand() < 0.5f ? -1.0f : 1.0f;
	HomeLocation = InPawn ? InPawn->GetActorLocation() : FVector::ZeroVector;
	LastProgressLocation = HomeLocation;
	LastProgressCheckAt = Now;
	EscapeUntil = 0.0f;
	EvadeUntil = 0.0f;
	LastObservedLocations.Reset();
	ObservedVelocities.Reset();
	BallFirstSeenAt.Reset();
	CurrentTarget.Reset();
	TackleTarget.Reset();
	NextTackleAt = Now + 0.8f;
	BallFormMate.Reset();
	NextBallFormAt = Now + 2.f;
	BallFormStartedAt = -1.f;
	SimaePerchedSince = -1.0;
	SimaeDashAt = -1.0;
}

double AChaosImpactCPUController::DevThinkSeconds = 0.0;
double AChaosImpactCPUController::DevSectionSeconds[6] = {};
double AChaosImpactCPUController::DevPartSeconds[10] = {};

namespace
{
	/** Development: adds the time spent in a scope to one of DevPartSeconds. */
#if !UE_BUILD_SHIPPING
	struct FCpuPartTimer
	{
		explicit FCpuPartTimer(const int32 InPart) : Part(InPart), At(FPlatformTime::Seconds()) {}
		~FCpuPartTimer() { AChaosImpactCPUController::DevPartSeconds[Part] += FPlatformTime::Seconds() - At; }
		int32 Part;
		double At;
	};
#else
	/** (Not measured in a shipped game.) */
	struct FCpuPartTimer
	{
		explicit FCpuPartTimer(int32) {}
	};
#endif
}

namespace
{
	/** The stage's floor as metre squares a body can stand in (no wall there at body height). */
	struct FChaosImpactCPUNavGrid
	{
		FVector Origin = FVector::ZeroVector;
		float Cell = 100.0f;
		int32 NX = 0;
		int32 NY = 0;
		TArray<uint8> Blocked;
		FVector BuiltCenter = FVector::ZeroVector;
		float BuiltHalf = 0.0f;

		bool IsInside(const FIntPoint& C) const { return C.X >= 0 && C.Y >= 0 && C.X < NX && C.Y < NY; }
		int32 Index(const FIntPoint& C) const { return C.Y * NX + C.X; }
		FIntPoint CellOf(const FVector& P) const
		{
			return FIntPoint(FMath::FloorToInt((P.X - Origin.X) / Cell), FMath::FloorToInt((P.Y - Origin.Y) / Cell));
		}
		FVector CenterOf(const FIntPoint& C) const
		{
			return FVector(Origin.X + (C.X + 0.5f) * Cell, Origin.Y + (C.Y + 0.5f) * Cell, Origin.Z);
		}
		bool IsFree(const FIntPoint& C) const { return IsInside(C) && Blocked[Index(C)] == 0; }
	};

	TMap<TWeakObjectPtr<UWorld>, TSharedPtr<FChaosImpactCPUNavGrid>>& GetCPUNavGrids()
	{
		static TMap<TWeakObjectPtr<UWorld>, TSharedPtr<FChaosImpactCPUNavGrid>> Grids;
		return Grids;
	}

	/** Whether there is floor under each half-metre square of a world (the stage's edge), shared by its CPUs. */
	TMap<FIntVector, bool>& GetCPUFloorCells(UWorld* World)
	{
		static TMap<TWeakObjectPtr<UWorld>, TMap<FIntVector, bool>> Cells;
		if (Cells.Num() > 4)
		{
			for (auto It = Cells.CreateIterator(); It; ++It)
			{
				if (!It->Key.IsValid())
				{
					It.RemoveCurrent();
				}
			}
		}
		return Cells.FindOrAdd(World);
	}

	/**
	 * Heights for the CPUs' wall checks, from a character's feet (2026-11-16: they were taken from its middle, so a wall
	 * a jump clears was never seen: the CPU walked into it, could not get on, and rocked left and right in front of it).
	 * What a jump clears is jumped; anything taller is a wall to go round.
	 */
	float CpuHalfHeight(const ACharacter* Character)
	{
		return Character && Character->GetCapsuleComponent() ? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 96.0f;
	}
	float CpuJumpClearance(const ACharacter* Character)
	{
		const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
		if (!Movement)
		{
			return 105.0f;
		}
		const float Gravity = FMath::Max(1.0f, FMath::Abs(Movement->GetGravityZ()));
		// The top of the arc, less a margin to clear the wall's top while still moving on.
		return FMath::Clamp(FMath::Square(Movement->JumpZVelocity) / (2.0f * Gravity) - 14.0f, 50.0f, 140.0f);
	}
	/** The wall check's body: as wide as a character and a little more, standing just above what a jump clears. */
	constexpr float CpuWallRadius = 46.0f;
	constexpr float CpuWallHalf = 62.0f;
	float CpuWallLift(const ACharacter* Character)
	{
		return CpuJumpClearance(Character) + CpuWallHalf - CpuHalfHeight(Character);
	}

	/** The VS stage's grid, built the first time any CPU needs it (a few thousand overlap tests, once). */
	const FChaosImpactCPUNavGrid* FindCPUNavGrid(UWorld* World, const FVector& BodyLocation, const AActor* Ignored)
	{
		const AChaosImpactGameState* Match = World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
		if (!Match || !Match->bVersusMatch)
		{
			return nullptr;
		}
		const FVector Center = Match->StageCenter;
		const float Half = Match->StageHalfExtent + 100.0f;
		TSharedPtr<FChaosImpactCPUNavGrid>& Grid = GetCPUNavGrids().FindOrAdd(World);
		if (Grid.IsValid() && Grid->BuiltCenter.Equals(Center, 1.0f) && FMath::IsNearlyEqual(Grid->BuiltHalf, Half, 1.0f))
		{
			return Grid.Get();
		}
		// Forget grids of worlds that are gone.
		for (auto It = GetCPUNavGrids().CreateIterator(); It; ++It)
		{
			if (!It->Key.IsValid())
			{
				It.RemoveCurrent();
			}
		}
		TSharedPtr<FChaosImpactCPUNavGrid>& Fresh = GetCPUNavGrids().FindOrAdd(World);
		Fresh = MakeShared<FChaosImpactCPUNavGrid>();
		Fresh->BuiltCenter = Center;
		Fresh->BuiltHalf = Half;
		Fresh->Origin = FVector(Center.X - Half, Center.Y - Half, BodyLocation.Z);
		Fresh->NX = Fresh->NY = FMath::CeilToInt(Half * 2.0f / Fresh->Cell);
		Fresh->Blocked.SetNumZeroed(Fresh->NX * Fresh->NY);
		FCollisionObjectQueryParams WallObjects;
		WallObjects.AddObjectTypesToQuery(ECC_WorldStatic);
		// (And the fences that stop characters only: a gap's or a stage's edge.)
		WallObjects.AddObjectTypesToQuery(ECC_Destructible);
		FCollisionQueryParams Parameters(SCENE_QUERY_STAT(ChaosImpactCPUNavGrid), false, Ignored);
		// The same body as the CPU's own wall checks (SweepWalls), a little wider so a route keeps off the corners.
		const FCollisionShape Body = FCollisionShape::MakeCapsule(CpuWallRadius + 4.0f, CpuWallHalf);
		const float Lift = CpuWallLift(Cast<ACharacter>(Ignored));
		for (int32 Y = 0; Y < Fresh->NY; ++Y)
		{
			for (int32 X = 0; X < Fresh->NX; ++X)
			{
				const FVector At = Fresh->CenterOf(FIntPoint(X, Y)) + FVector::UpVector * Lift;
				Fresh->Blocked[Y * Fresh->NX + X] = World->OverlapAnyTestByObjectType(At, FQuat::Identity, WallObjects, Body, Parameters) ? 1 : 0;
			}
		}
		return Fresh.Get();
	}
}

void AChaosImpactCPUController::ForgetStageGrid(const UWorld* World)
{
	for (auto It = GetCPUNavGrids().CreateIterator(); It; ++It)
	{
		if (!It->Key.IsValid() || It->Key.Get() == World)
		{
			It.RemoveCurrent();
		}
	}
}

void AChaosImpactCPUController::Tick(const float DeltaSeconds)
{
	CSV_SCOPED_TIMING_STAT_EXCLUSIVE(CICPUTick);
	Super::Tick(DeltaSeconds);
	const double ThinkStartedAt = FPlatformTime::Seconds();
	ON_SCOPE_EXIT { DevThinkSeconds += FPlatformTime::Seconds() - ThinkStartedAt; };
	AChaosImpactCharacter* Self = Cast<AChaosImpactCharacter>(GetPawn());
	if (!Self || !GetWorld())
	{
		return;
	}

	const float Now = GetWorld()->GetTimeSeconds();
	double SectionAt = FPlatformTime::Seconds();
	const auto Section = [&SectionAt](const int32 Index)
	{
		const double Now2 = FPlatformTime::Seconds();
		DevSectionSeconds[Index] += Now2 - SectionAt;
		SectionAt = Now2;
	};
	UpdatePerception(Self, DeltaSeconds, Now);
	Section(0);
	if (bPerfect)
	{
		UpdateLearning(Self, Now);
	}
	{
		const AChaosImpactGameState* Match = GetWorld()->GetGameState<AChaosImpactGameState>();
		bDuelBoss = DuelBossForTests.IsSet() ? DuelBossForTests.GetValue() : bPerfect && Match && Match->IsDuel();
	}
	Section(1);
	if (Self->IsEliminated())
	{
		EvadeUntil = 0.0f;
		return;
	}
	if (Self->IsTrainingMenuFrozen() || Self->IsMatchInputLocked())
	{
		if (Self->IsInBallForm()) { Self->GetBallForm()->Steer(FVector::ZeroVector); }
		// World time and physics keep running, but the CPU itself must stand still.
		if (Self->IsChargingThrow())
		{
			Self->CancelChargingThrow();
			NextThrowAt = Now + 0.6f;
		}
		if (bHoldingJump)
		{
			Self->StopJumping();
			bHoldingJump = false;
		}
		DesiredMoveDirection = FVector::ZeroVector;
		DesiredMoveScale = 0.0f;
		EvadeUntil = 0.0f;
		return;
	}
	if (bHoldingJump && Now >= StopJumpAt)
	{
		Self->StopJumping();
		bHoldingJump = false;
	}
	if (Self->GetTackle()->IsBusy())
	{
		// Do not start a shot, dodge or stuck-recovery while rushing or being knocked back.
		DesiredMoveDirection = FVector::ZeroVector;
		DesiredMoveScale = 0.0f;
		EvadeUntil = 0.0f;
		NextThrowAt = FMath::Max(NextThrowAt, Now + 0.15f);
		return;
	}
	if (Self->IsInBallForm())
	{
		UpdateTeamBallForm(Self, Now, false);
		return;
	}
	if (BallFormStartedAt >= 0.f)
	{
		BallFormStartedAt = -1.f;
		BallFormMate.Reset();
		NextBallFormAt = FMath::Max(NextBallFormAt, Now + 8.f);
	}
	if (Self->IsDriving())
	{
		// Steering its drive ball: at whoever it is after, where they will be when the ball gets there. The thrower
		// stands rooted meanwhile.
		if (AChaosImpactBall* Driven = Self->GetDrivenBall())
		{
			AChaosImpactCharacter* Target = CurrentTarget.IsValid() && !CurrentTarget->IsEliminated()
				? CurrentTarget.Get() : SelectTarget(Self);
			if (Target)
			{
				const FVector BallAt = Driven->GetActorLocation();
				const float Speed = FMath::Max(static_cast<float>(Driven->GetVelocity().Size2D()), 1.0f);
				const float Arrival = FMath::Min(static_cast<float>(FVector::Dist2D(BallAt, Target->GetActorLocation())) / Speed, 1.0f);
				const FVector Aim = Target->GetActorLocation() + GetObservedVelocity(Target) * Arrival * LeadScale;
				Self->SetAIDriveSteer((Aim - BallAt).GetSafeNormal2D());
			}
		}
		DesiredMoveDirection = FVector::ZeroVector;
		DesiredMoveScale = 0.0f;
		if (UsesMasterTactics() && Now >= NextDecisionAt)
		{
			// Rooted, not blind: a ball or a tackle coming is still got out of (a dash lets the drive ball go).
			NextDecisionAt = Now + PerfectDecisionSeconds;
			if (!UpdateMasterGuard(Self, Now))
			{
				UpdateEvasion(Self, Now);
			}
		}
		return;
	}
	if (Self->IsCarriedByWind())
	{
		// Whirled round a tornado: nothing to do until it lets go.
		if (Self->IsChargingThrow())
		{
			Self->CancelChargingThrow();
		}
		EvadeUntil = 0.0f;
		TornadoEvadeUntil = 0.0f;
		return;
	}

	if (AChaosImpactSimaeBird::HasPerchedBird(Self))
	{
		if (SimaePerchedSince < 0.0)
		{
			SimaePerchedSince = Now;
			const float Reaction = bPerfect ? FMath::FRandRange(0.03f, 0.1f)
				: Difficulty == ChaosImpactMatch::CPULevelWeak ? FMath::FRandRange(2.15f, 2.7f)
				: Difficulty == ChaosImpactMatch::CPULevelNormal ? FMath::FRandRange(0.8f, 1.35f)
				: FMath::FRandRange(0.35f, 0.7f);
			SimaeDashAt = Now + Reaction;
		}
		if (Now >= SimaeDashAt && Self->CanDashNow())
		{
			const FVector ShakeDirection = DesiredMoveDirection.IsNearlyZero()
				? Self->GetActorForwardVector() : DesiredMoveDirection;
			Self->RequestAIDash(ShakeDirection);
			SimaeDashAt = Now + 0.25;
		}
	}
	else
	{
		SimaePerchedSince = -1.0;
		SimaeDashAt = -1.0;
	}

	if (Now >= NextDecisionAt)
	{
		// さいきょう decides 40 times a second (a reaction well inside a frame or two; every frame was needlessly heavy).
		const float DecisionSeconds = bPerfect ? PerfectDecisionSeconds : FMath::Lerp(0.12f, 0.045f, Skill);
		NextDecisionAt = Now + DecisionSeconds;
		// (Never standing about in burning ground or a black hole: an idle moment there ends at once.)
		if (Now < IdleUntil && GetHazardAt(Self, Self->GetActorLocation()) >= 1.0f)
		{
			IdleUntil = Now;
		}
		if (Now >= IdleUntil && IdleChancePerSecond > 0.0f && FMath::FRand() < IdleChancePerSecond * DecisionSeconds
			&& GetHazardAt(Self, Self->GetActorLocation()) < 1.0f)
		{
			// A weaker CPU stands around for a moment, as a beginner would: no plans, no dodging.
			IdleUntil = Now + FMath::FRandRange(0.7f, 1.6f);
			if (Self->IsChargingThrow())
			{
				Self->CancelChargingThrow();
			}
			DesiredMoveDirection = FVector::ZeroVector;
			DesiredMoveScale = 0.0f;
			EvadeUntil = 0.0f;
		}
		if (Now >= IdleUntil)
		{
			SectionAt = FPlatformTime::Seconds();
			AChaosImpactCharacter* Target = SelectTarget(Self);
			CurrentTarget = Target;
			TryCollectNearbyBall(Self, Now);
			Section(2);
			const bool bEvading = (UsesMasterTactics() && UpdateMasterGuard(Self, Now)) || UpdateTornadoEvasion(Self, Now) || UpdateEvasion(Self, Now);
			Section(3);
			if (!UpdateCrashObjective(Self, Target, Now, bEvading))
			{
			if (!bEvading && Now >= EvadeUntil && UpdateTeamBallForm(Self, Now, true))
			{
				Section(4);
				return;
			}
			if (!bEvading && Now >= EvadeUntil && TryTackle(Self, Now))
			{
				Section(4);
				return;
			}
			UpdateOffense(Self, Target, Now);
			Section(4);
			if (!bEvading)
			{
				UpdatePositioning(Self, Target, Now);
			}
			UpdatePartyObjective(Self, Now, bEvading);
			UpdateRoyaleHealing(Self, Now, bEvading);
			UpdateRoyaleZone(Self, Now, bEvading);
			if (bThrowingCaptive && !bEvading)
			{
				DesiredMoveDirection = FVector::ZeroVector;
				DesiredMoveScale = 0.0f;
			}
			ApplyHazardGuard(Self, Now, bEvading);
			Section(5);
			}
		}
	}
	if (Now >= IdleUntil)
	{
		UpdateStuckRecovery(Self, Now);
	}
#if !UE_BUILD_SHIPPING
	static const bool bDevTrace = FParse::Param(FCommandLine::Get(), TEXT("CICPUTrace"));
	if (bDevTrace && bPerfect && Now >= DevTraceAt)
	{
		DevTraceAt = Now + 1.0f;
		const AChaosImpactCharacter* Target = CurrentTarget.Get();
		UE_LOG(LogTemp, Log, TEXT("CPUTRACE balls=%d charging=%d hunting=%d evading=%d mash=%d dist=%.0f stamina=%.1f pickupsOnFloor=%d move=%s"),
			Self->GetCarriedBallCount(), Self->IsChargingThrow(), bHunting, Now < EvadeUntil, bSnowMashing,
			Target ? FVector::Dist2D(Target->GetActorLocation(), Self->GetActorLocation()) : -1.0f, Self->GetStamina(),
			[this]() { int32 N = 0; for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It) { N += It->IsPickupAvailable() ? 1 : 0; } return N; }(),
			*DesiredMoveDirection.ToCompactString());
		UE_LOG(LogTemp, Log, TEXT("CPUTRACE at %s target %s vantage %s pickup %s"), *Self->GetActorLocation().ToCompactString(),
			Target ? *Target->GetActorLocation().ToCompactString() : TEXT("-"), *VantagePoint.ToCompactString(),
			[this, Self]() { const AChaosImpactBall* P = SelectPickup(Self); return P ? P->GetActorLocation().ToCompactString() : FString(TEXT("-")); }().GetCharArray().GetData());
	}
#endif

	// Decisions are throttled, but movement input must be supplied every frame.
	// Otherwise CharacterMovement consumes it and the CPU visibly stutters.
	const bool bEvading = Now < EvadeUntil && !EvadeDirection.IsNearlyZero();
	if (bMasterSnowSpin && UsesMasterTactics() && !Self->IsDashing() && !Self->IsChargingThrow() && Self->GetCarriedBallCount() > 0
		&& Self->GetCarriedBallType(0) == EChaosImpactBallType::Snow)
	{
		// Round and round with the snowball rolled in front (a character faces where it aims): it sweeps the whole
		// circle about its carrier three times a second, whichever way they come or go.
		Self->SetAIAimDirection(FRotator(0.0f, FMath::Fmod(Now * 1100.0f, 360.0f), 0.0f).Vector());
	}
	if (bSnowMashing && !bEvading && Now >= EscapeUntil && !Self->IsDashing() && !SnowMashAxis.IsNearlyZero())
	{
		if (UsesMasterTactics())
		{
			// A reversal the moment the last one has counted (ChaosImpactBallTypes::SnowMashCooldownSeconds: no faster
			// counts), as a zigzag about the way on: each leg far enough round from the last to count, and both carry
			// it forward.
			if (Now >= NextSnowMashFlipAt)
			{
				SnowMashSign = -SnowMashSign;
				NextSnowMashFlipAt = Now + ChaosImpactBallTypes::SnowMashCooldownSeconds - 0.001f;
			}
			Self->AddMovementInput(MasterSnowHeading.RotateAngleAxis(51.0f * SnowMashSign, FVector::UpVector), 1.0f);
			return;
		}
		// Waggling: the way flips faster than the snowball's own limit on how often a flip counts.
		if (Now >= NextSnowMashFlipAt)
		{
			SnowMashSign = -SnowMashSign;
			NextSnowMashFlipAt = Now + 0.085f;
		}
		Self->AddMovementInput(SnowMashAxis * SnowMashSign, 1.0f);
		return;
	}
	const FVector ActiveMoveDirection = bEvading ? EvadeDirection
		: Now < EscapeUntil ? EscapeMoveDirection : DesiredMoveDirection;
	if (!Self->IsDashing() && !ActiveMoveDirection.IsNearlyZero())
	{
		Self->AddMovementInput(ActiveMoveDirection, (bEvading ? 1.0f : DesiredMoveScale) * MoveSpeedScale);
	}
}

bool AChaosImpactCPUController::UpdateCrashObjective(AChaosImpactCharacter* Self, AChaosImpactCharacter* Enemy,
	const float Now, const bool bEvading)
{
	const auto* Match = GetWorld()->GetGameState<AChaosImpactGameState>();
	auto* GM = GetWorld()->GetAuthGameMode<AChaosImpactGameMode>();
	auto* Ball = Match ? Match->GetCrashBall() : nullptr;
	const auto* Member = Self->GetPlayerState<AChaosImpactPlayerState>();
	if (!Match || !Match->Rules.bCrashBall || !Ball || !GM || !Member || Member->TeamIndex < 0) { return false; }
	// One member in each team protects the carrier from nearby opponents; everyone else pushes or supplies balls.
	const bool bSupport = Member->JoinOrder % 3 == 1;
	if (bSupport && Enemy && FVector::Dist2D(Self->GetActorLocation(), Enemy->GetActorLocation()) < 950.f) { return false; }
	if (bEvading || Now < EvadeUntil) { return true; }
	bSnowMashing = false;
	const FVector At = Self->GetActorLocation();
	if (Self->GetCarriedBallCount() == 0)
	{
		if (const auto* Pickup = SelectPickup(Self))
		{
			DesiredMoveDirection = SteerAroundObstacles(At, RouteToward(Self, Pickup->GetActorLocation(), Now), Now);
			DesiredMoveScale = 1.f;
			TryTraverseObstacle(Self, DesiredMoveDirection, Now);
		}
		else { DesiredMoveScale = 0.f; }
		return true;
	}
	const FVector Push = GM->GetCrashPushDirection(Member->TeamIndex, Ball->GetActorLocation());
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Push);
	const float Lane = ((Member->GetPlayerId() % 3) - 1) * 130.f;
	const FVector Position = Ball->GetActorLocation() - Push * 540.f + Side * Lane;
	const FVector ToBall = Ball->GetActorLocation() - At;
	const bool bBehind = FVector::DotProduct((At - Ball->GetActorLocation()).GetSafeNormal2D(), -Push) > .8f;
	if (!bBehind || FVector::Dist2D(At, Position) > 180.f)
	{
		if (Self->IsChargingThrow()) { Self->CancelChargingThrow(); }
		// Approach from the flank rather than trying to walk through the giant sphere.
		const FVector Goal = bBehind ? Position : Ball->GetActorLocation() - Push * 440.f
			+ Side * (FVector::DotProduct(At - Ball->GetActorLocation(), Side) >= 0 ? 440.f : -440.f);
		DesiredMoveDirection = SteerAroundObstacles(At, RouteToward(Self, Goal, Now), Now);
		DesiredMoveScale = .95f;
		TryTraverseObstacle(Self, DesiredMoveDirection, Now);
		return true;
	}
	DesiredMoveScale = 0.f;
	Self->SetAIAimDirection(ToBall.GetSafeNormal2D());
	float CrashChargeSeconds = .7f;
	if (UsesMasterTactics())
	{
		// The new play (2026-12-02, each mode by its own rules): a throw pushes as hard as it was charged, and balls are
		// what runs short, so the full charge; unless a teammate's hit has just opened a combo (each hit in it pushes a
		// fifth harder): then at once, from half a charge. Frozen, nothing moves it: kept until it thaws.
		const double SinceTeamHit = Match->GetServerWorldTimeSeconds() - Ball->GetLastTeamHitServerTime(Member->TeamIndex);
		const bool bCombo = SinceTeamHit >= 0.0 && SinceTeamHit < Ball->ComboWindowSeconds - 0.4;
		CrashChargeSeconds = Ball->IsFrozen() ? 1000.f : bCombo ? .5f : Self->GetMaxChargeSeconds() + .03f;
		// An ice ball stops it dead for two seconds: thrown the moment it is rolling toward this team's own goal.
		if (Self->GetCarriedBallType(0) == EChaosImpactBallType::Ice && !Ball->IsFrozen())
		{
			CrashChargeSeconds = FVector::DotProduct(Ball->GetBallVelocity(), Push) < -250.f ? .12f : 1000.f;
		}
	}
	if (!Self->IsChargingThrow() && !Self->IsThrowReleasePending() && Now >= NextThrowAt)
	{
		Self->BeginThrowInput();
		ChargeStartedAt = Now;
	}
	else if (Self->IsChargingThrow() && Now - ChargeStartedAt >= CrashChargeSeconds && ToBall.Size2D() < 1000.f)
	{
		Self->EndThrowInput();
		NextThrowAt = Now + .45f;
	}
	return true;
}

const AChaosImpactSuddenDeathZone* AChaosImpactCPUController::FindArea(const FVector& Near) const
{
	const AChaosImpactSuddenDeathZone* Best = nullptr;
	float BestDistance = TNumericLimits<float>::Max();
	for (TActorIterator<AChaosImpactSuddenDeathZone> It(GetWorld()); It; ++It)
	{
		// (A sudden death's circle belongs to its own arena: one far off is another duel's.)
		const float Distance = static_cast<float>(FVector::Dist2D(It->GetActorLocation(), Near));
		if (Distance < BestDistance && (It->IsRoyale() || Distance < 4500.0f))
		{
			BestDistance = Distance;
			Best = *It;
		}
	}
	return Best;
}

void AChaosImpactCPUController::UpdateRoyaleZone(AChaosImpactCharacter* Self, const float Now, const bool bEvading)
{
	const AChaosImpactGameState* Match = GetWorld()->GetGameState<AChaosImpactGameState>();
	if (!Match || Match->Phase != EChaosImpactOnlinePhase::Match)
	{
		return;
	}
	// バトルロイヤル's area, or a sudden death's closing circle (2026-12-02: the CPUs knew nothing of the latter).
	const FVector At = Self->GetActorLocation();
	const AChaosImpactSuddenDeathZone* Zone = FindArea(At);
	if (!Zone)
	{
		return;
	}
	const float Radius = Zone->GetRadius();
	FVector Middle = Zone->GetCenterFor(Radius);
	// About to close (or closing): already make for the next circle (round its own centre). (2026-11-25, the user: staying
	// alive should be hard: they think further ahead the stronger they are, and keep further in from the edge.)
	float Safe = Radius, Next = 0.0f, Seconds = 0.0f;
	bool bClosing = false;
	const float LookAhead = bPerfect ? 24.0f : FMath::Lerp(12.0f, 20.0f, Skill);
	if (Zone->IsRoyale() && Zone->GetRoyaleStep(Next, Seconds, bClosing) && (bClosing || Seconds < LookAhead) && Next < Safe)
	{
		Safe = Next;
		Middle = Zone->GetCenterFor(Next);
	}
	else if (!Zone->IsRoyale())
	{
		// A sudden death's circle closes steadily to nothing: where it will be in a couple of seconds.
		Safe = FMath::Max(Radius - 260.0f, Radius * 0.5f);
	}
	const float Distance = static_cast<float>(FVector::Dist2D(At, Middle));
	const float Margin = Zone->IsRoyale() ? FMath::Min(Safe * FMath::Lerp(0.15f, 0.22f, Skill), FMath::Lerp(600.0f, 850.0f, Skill))
		: FMath::Min(Safe * 0.2f, 220.0f);
	// (Dodging still comes first while it is inside the area now.)
	if (Distance <= Safe - Margin || (bEvading && Distance < Radius - 100.0f))
	{
		return;
	}
	// A ball it is walking to that lies inside the area now (and inside the next circle, once that is closing): fetched
	// first, as long as it is inside itself. Without this the pull back in and the walk to the ball took turns, and it
	// shuffled to and fro on the spot with the ball lying there.
	const float NowDistance = static_cast<float>(FVector::Dist2D(At, Zone->GetCenterFor(Radius)));
	if (bPickupGoal && NowDistance < Radius - 90.0f
		&& FVector::Dist2D(PickupGoal, Zone->GetCenterFor(Radius)) < Radius - 70.0f
		&& (!bClosing || FVector::Dist2D(PickupGoal, Middle) < Safe - 40.0f))
	{
		return;
	}
	const FVector Goal = Middle + (At - Middle).GetSafeNormal2D() * FMath::Max(Safe * 0.5f, 0.0f);
	DesiredMoveDirection = SteerAroundObstacles(At, RouteToward(Self, Goal, Now), Now);
	DesiredMoveScale = 1.0f;
	TryTraverseObstacle(Self, DesiredMoveDirection, Now);
}

bool AChaosImpactCPUController::UsesHealBalls() const
{
	const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	return Match && Match->IsBattleRoyale();
}

int32 AChaosImpactCPUController::CountThrowableBalls(const AChaosImpactCharacter* Self) const
{
	int32 Count = 0;
	for (int32 Slot = 0; Slot < Self->GetCarriedBallCount(); ++Slot)
	{
		Count += Self->GetCarriedBallType(Slot) != EChaosImpactBallType::Heal ? 1 : 0;
	}
	return Count;
}

bool AChaosImpactCPUController::HoldsHealBall(const AChaosImpactCharacter* Self) const
{
	return CountThrowableBalls(Self) < Self->GetCarriedBallCount();
}

bool AChaosImpactCPUController::WantsHealBall(const AChaosImpactCharacter* Self) const
{
	if (UsesMasterTactics())
	{
		// バトルロイヤル, the new play (2026-12-02, the user: 「ヒールボールも増えるからそれも考えて強くして」): one life, so a
		// heal ball is worth carrying before it is needed (and is one fewer for the others): wanted hurt, or whenever
		// there is already a ball to throw in the other hand.
		const bool bHurt = Self->GetHealth() < Self->GetMaxHealth() - KINDA_SMALL_NUMBER;
		return UsesHealBalls() && !HoldsHealBall(Self)
			&& ((bHurt && !OwnHealSpot.IsValid()) || CountThrowableBalls(Self) >= 1 || FindHurtTeammate(Self, 3000.0f) != nullptr);
	}
	return UsesHealBalls() && Self->GetHealth() < Self->GetMaxHealth() - KINDA_SMALL_NUMBER && !HoldsHealBall(Self)
		&& !OwnHealSpot.IsValid();
}

const AChaosImpactCharacter* AChaosImpactCPUController::FindHurtTeammate(const AChaosImpactCharacter* Self, const float MaxDistance) const
{
	const AChaosImpactGameState* Match = GetWorld()->GetGameState<AChaosImpactGameState>();
	const AChaosImpactCharacter* Worst = nullptr;
	float WorstHealth = TNumericLimits<float>::Max();
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		const AChaosImpactCharacter* Mate = *It;
		if (Mate == Self || Mate->IsEliminated() || (Match && Match->IsRoyaleEliminated(Mate->GetPlayerState()))
			|| !AChaosImpactGameState::AreTeammates(GetWorld(), Mate, Self) || Mate->GetHealth() >= Mate->GetMaxHealth() - KINDA_SMALL_NUMBER
			|| FVector::Dist2D(Mate->GetActorLocation(), Self->GetActorLocation()) > MaxDistance)
		{
			continue;
		}
		if (Mate->GetHealth() < WorstHealth)
		{
			WorstHealth = Mate->GetHealth();
			Worst = Mate;
		}
	}
	return Worst;
}

bool AChaosImpactCPUController::UpdateRoyaleHealing(AChaosImpactCharacter* Self, const float Now, const bool bEvading)
{
	const AChaosImpactGameState* Match = GetWorld()->GetGameState<AChaosImpactGameState>();
	bMasterWantsSpace = false;
	if (!UsesHealBalls() || Match->Phase != EChaosImpactOnlinePhase::Match || Self->IsEliminated())
	{
		bPlacingHeal = false;
		bGivingHeal = false;
		return false;
	}
	const FVector At = Self->GetActorLocation();
	const AChaosImpactSuddenDeathZone* Zone = nullptr;
	for (TActorIterator<AChaosImpactSuddenDeathZone> It(GetWorld()); It && !Zone; ++It)
	{
		Zone = It->IsRoyale() ? *It : nullptr;
	}
	const auto InArea = [Zone](const FVector& Point) { return !Zone || Zone->IsInside(Point); };

	// Setting it down: the throw begun last time is let go now (a short lob: it lands at its feet).
	if (bPlacingHeal)
	{
		if (Self->IsChargingThrow() && Self->GetCarriedBallType(0) == EChaosImpactBallType::Heal)
		{
			if (Now - HealChargeAt < 0.05f)
			{
				DesiredMoveScale = 0.0f;
				return true;
			}
			Self->EndThrowInput();
			HealPlacedAt = Now;
			NextThrowAt = FMath::Max(NextThrowAt, Now + 0.35f);
			UE_LOG(LogTemp, Log, TEXT("CPUHEAL %s set its heal ball down (HP %.0f/%.0f)"), *Self->GetName(), Self->GetHealth(), Self->GetMaxHealth());
		}
		bPlacingHeal = false;
		DesiredMoveScale = 0.0f;
		return true;
	}

	const bool bHurt = Self->GetHealth() < Self->GetMaxHealth() - KINDA_SMALL_NUMBER;
	// Its own heal spot (or a teammate's) inside the area and near enough: stood on until it heals.
	const AChaosImpactGadget* Spot = nullptr;
	float SpotDistance = 2200.0f;
	for (TActorIterator<AChaosImpactGadget> It(GetWorld()); It; ++It)
	{
		const AChaosImpactGadget* Gadget = *It;
		if (!Gadget->IsHeal() || Gadget->HasEnded() || !Gadget->CanHeal(Self) || !InArea(Gadget->GetActorLocation()))
		{
			continue;
		}
		const float Distance = static_cast<float>(FVector::Dist2D(At, Gadget->GetActorLocation()));
		if (Distance < SpotDistance)
		{
			SpotDistance = Distance;
			Spot = Gadget;
		}
	}
	OwnHealSpot = const_cast<AChaosImpactGadget*>(Spot);
	bool bSpotWatched = false;
	if (UsesMasterTactics() && Spot && Self->GetHealth() > 1.0f + KINDA_SMALL_NUMBER)
	{
		// The new play: standing on it is standing still. Not while someone armed is right there, or winding a throw up
		// from where they see it (it comes back when they have gone or thrown).
		for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It && !bSpotWatched; ++It)
		{
			const AChaosImpactCharacter* Other = *It;
			if (Other == Self || Other->IsEliminated() || Other->GetCarriedBallCount() <= 0 || AChaosImpactGameState::AreTeammates(GetWorld(), Other, Self))
			{
				continue;
			}
			const float Distance = static_cast<float>(FVector::Dist2D(Other->GetActorLocation(), Spot->GetActorLocation()));
			// (Only someone right on top of it: measured 2026-12-02, leaving whenever a throw was being wound up anywhere in
			// sight meant it hardly healed at all in a team fight, and the team that healed more won. A ball coming is
			// still got out of the way of on the spot.)
			bSpotWatched = Distance < 380.0f;
		}
	}
	if (bHurt && Spot && !bEvading && !bSpotWatched)
	{
		if (SpotDistance > AChaosImpactGadget::HealRadius * 0.45f)
		{
			DesiredMoveDirection = SteerAroundObstacles(At, RouteToward(Self, Spot->GetActorLocation(), Now), Now);
			DesiredMoveScale = 1.0f;
			TryTraverseObstacle(Self, DesiredMoveDirection, Now);
		}
		else
		{
			// On it: standing still (it still throws from there).
			DesiredMoveDirection = FVector::ZeroVector;
			DesiredMoveScale = 0.0f;
			bSnowMashing = false;
		}
		return true;
	}

	const int32 Balls = Self->GetCarriedBallCount();
	const int32 HealSlot = Balls > 0 && Self->GetCarriedBallType(0) == EChaosImpactBallType::Heal ? 0
		: Balls > 1 && Self->GetCarriedBallType(1) == EChaosImpactBallType::Heal ? 1 : INDEX_NONE;
	if (HealSlot == INDEX_NONE)
	{
		return false;
	}
	const bool bBusy = Self->IsChargingThrow() || Self->IsThrowReleasePending() || Self->IsDashing();
	if (UsesMasterTactics())
	{
		// The new play, with a team: a teammate worse off than itself gets the heal ball, lobbed to land at their feet
		// (walking nearer first when they are out of a lob's reach). Its own need comes first only when it is no better
		// off than they are.
		const AChaosImpactCharacter* Needy = FindHurtTeammate(Self, 2600.0f);
		bool bSpotByThem = false;
		for (TActorIterator<AChaosImpactGadget> It(GetWorld()); Needy && It && !bSpotByThem; ++It)
		{
			bSpotByThem = It->IsHeal() && !It->HasEnded() && FVector::Dist2D(It->GetActorLocation(), Needy->GetActorLocation()) < 320.0f;
		}
		if (Needy && !bSpotByThem && !bEvading && Needy->GetHealth() < Self->GetHealth() - 0.5f && InArea(Needy->GetActorLocation())
			&& Now - HealPlacedAt > 1.0f)
		{
			if (HealSlot == 1)
			{
				if (!bBusy)
				{
					Self->RequestBallSwap();
				}
				return false;
			}
			FVector NeedyVelocity = GetObservedVelocity(Needy);
			NeedyVelocity.Z = 0.0f;
			FVector ToThem = Needy->GetActorLocation() + NeedyVelocity * 0.5f - At;
			ToThem.Z = 0.0f;
			const float Reach = static_cast<float>(ToThem.Size2D());
			if (Reach > 980.0f && !Self->IsChargingThrow())
			{
				DesiredMoveDirection = SteerAroundObstacles(At, RouteToward(Self, Needy->GetActorLocation(), Now), Now);
				DesiredMoveScale = 1.0f;
				TryTraverseObstacle(Self, DesiredMoveDirection, Now);
				bGivingHeal = false;
				return true;
			}
			const FVector Aim = Reach > 1.0f ? ToThem / Reach : Self->GetActorForwardVector();
			Self->SetAIAimDirection(Aim);
			if (!Self->IsChargingThrow())
			{
				if (!Self->IsThrowReleasePending() && !Self->IsDashing())
				{
					bGivingHeal = true;
					HealFor = Needy;
					Self->BeginThrowInput();
					ChargeStartedAt = Now;
				}
			}
			else if (bGivingHeal)
			{
				// Let go the moment the lob reaches them (the longer charged, the further it lands).
				FVector Landing;
				float LandingRadius = 0.0f;
				const float Alpha = Self->GetThrowChargeAlpha();
				const bool bKnown = Self->PredictThrowLanding(Alpha, Landing, LandingRadius);
				if ((bKnown && FVector::Dist2D(Landing, At) >= Reach - 30.0f) || Alpha >= 0.999f || Now - ChargeStartedAt > 2.2f)
				{
					Self->EndThrowInput();
					HealPlacedAt = Now;
					NextThrowAt = FMath::Max(NextThrowAt, Now + 0.35f);
					bGivingHeal = false;
					UE_LOG(LogTemp, Log, TEXT("CPUHEAL %s gives its heal ball to its teammate %s (their HP %.0f, its own %.0f; %.0f away)"), *Self->GetName(),
						*Needy->GetName(), Needy->GetHealth(), Self->GetHealth(), Reach);
				}
			}
			DesiredMoveDirection = FVector::ZeroVector;
			DesiredMoveScale = 0.0f;
			return true;
		}
		if (bGivingHeal)
		{
			// (Nobody to give it to after all: the lob begun is called off.)
			bGivingHeal = false;
			if (Self->IsChargingThrow() && Self->GetCarriedBallType(0) == EChaosImpactBallType::Heal)
			{
				Self->CancelChargingThrow();
			}
		}
	}
	// Pressed: an armed opponent close by (one hit from going down, it heals all the same).
	bool bPressed = false;
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It && !bPressed; ++It)
	{
		const AChaosImpactCharacter* Other = *It;
		bPressed = Other != Self && !Other->IsEliminated() && Other->GetCarriedBallCount() > 0
			&& !AChaosImpactGameState::AreTeammates(GetWorld(), Other, Self)
			&& FVector::Dist2D(Other->GetActorLocation(), At) < FMath::Lerp(500.0f, 750.0f, Skill);
	}
	if (UsesMasterTactics())
	{
		// The new play: pressed by whoever could throw at it now (armed and near with a clear line, or right on top of
		// it); behind a wall or far off it heals. Pressed, it makes room first (see UpdatePositioning).
		bPressed = false;
		for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It && !bPressed; ++It)
		{
			const AChaosImpactCharacter* Other = *It;
			if (Other == Self || Other->IsEliminated() || Other->GetCarriedBallCount() <= 0 || AChaosImpactGameState::AreTeammates(GetWorld(), Other, Self))
			{
				continue;
			}
			const float Distance = static_cast<float>(FVector::Dist2D(Other->GetActorLocation(), At));
			// (Near enough that a throw could not be walked out of, or winding one up from further with a clear line.
			// A ball coming is still got out of the way of on the spot.)
			bPressed = Distance < 560.0f;
		}
		bMasterWantsSpace = bHurt && bPressed && !Spot;
	}
	const bool bWantHeal = bHurt && !bEvading && !Spot && InArea(At) && Now - HealPlacedAt > 1.2f
		&& (!bPressed || Self->GetHealth() <= 1.0f + KINDA_SMALL_NUMBER);
	if (bWantHeal)
	{
		if (HealSlot == 1)
		{
			// Brought to the front first.
			if (!bBusy)
			{
				Self->RequestBallSwap();
			}
			return false;
		}
		if (Self->IsChargingThrow() && !bPlacingHeal)
		{
			Self->CancelChargingThrow();
		}
		if (!Self->IsThrowReleasePending() && !Self->IsDashing())
		{
			// Set down just ahead, toward the middle of the area (the spot then stays inside it longest).
			const FVector Middle = Zone ? Zone->GetCenterFor(Zone->GetRadius()) : At + Self->GetActorForwardVector();
			const FVector Toward = (Middle - At).Size2D() > 50.0f ? (Middle - At).GetSafeNormal2D() : Self->GetActorForwardVector();
			Self->SetAIAimDirection(Toward);
			Self->BeginThrowInput();
			if (Self->IsChargingThrow())
			{
				bPlacingHeal = true;
				HealChargeAt = Now;
			}
		}
		DesiredMoveDirection = FVector::ZeroVector;
		DesiredMoveScale = 0.0f;
		return true;
	}
	// Not needed now: kept behind the ball it throws.
	if (HealSlot == 0 && Balls > 1 && !bBusy)
	{
		Self->RequestBallSwap();
	}
	return false;
}

bool AChaosImpactCPUController::TryThrowCaptive(AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target, const float Now)
{
	// (2026-11-24, the user's order.) Holding an opponent caught in a prison ball: out into the red when the area's edge
	// is close (バトルロイヤル); else at a nearby opponent (the usual throw); else smashed into a wall (a point off the
	// captive).
	bThrowingCaptive = false;
	const AChaosImpactGameState* Match = GetWorld()->GetGameState<AChaosImpactGameState>();
	if (!Match || Match->Phase != EChaosImpactOnlinePhase::Match || !Self->GetBallForm())
	{
		return false;
	}
	const auto IsCaptive = [](const AChaosImpactBuddyBall* Ball)
	{
		return Ball && Ball->IsPrisonBall() && Ball->GetPassenger() && !Ball->GetPassenger()->IsEliminated();
	};
	const AChaosImpactBuddyBall* Captive = Self->GetBallForm()->GetHeldBall(0);
	if (!IsCaptive(Captive))
	{
		// (Held in the other hand: brought to the front first.)
		if (IsCaptive(Self->GetBallForm()->GetHeldBall(1)) && !Self->IsChargingThrow() && !Self->IsThrowReleasePending())
		{
			Self->RequestBallSwap();
		}
		Captive = Self->GetBallForm()->GetHeldBall(0);
		if (!IsCaptive(Captive))
		{
			return false;
		}
	}
	const FVector At = Self->GetActorLocation();
	FVector Aim = FVector::ZeroVector;
	float Charge = 1.0f;
	const TCHAR* Why = TEXT("");

	// 1. Out of the area, when its edge is within a throw along a clear lane.
	const AChaosImpactSuddenDeathZone* Zone = nullptr;
	for (TActorIterator<AChaosImpactSuddenDeathZone> It(GetWorld()); It && !Zone && Match->IsBattleRoyale(); ++It)
	{
		Zone = It->IsRoyale() ? *It : nullptr;
	}
	const AChaosImpactRoyaleField* Field = AChaosImpactRoyaleField::Get(GetWorld());
	if (Zone && Field)
	{
		constexpr float Reach = 1300.0f;
		constexpr float PastEdge = 350.0f;
		const float Radius = Zone->GetRadius();
		const FVector2D Middle(Zone->GetCenterFor(Radius));
		const FVector2D From(At);
		float BestLength = TNumericLimits<float>::Max();
		for (int32 Way = 0; Way < 16; ++Way)
		{
			const FVector2D Dir(FMath::Cos(UE_TWO_PI * Way / 16.0f), FMath::Sin(UE_TWO_PI * Way / 16.0f));
			// Where this way crosses the circle (from inside: the far root; from outside: already out).
			const FVector2D Rel = From - Middle;
			const float B = static_cast<float>(FVector2D::DotProduct(Rel, Dir));
			const float C = static_cast<float>(Rel.SizeSquared()) - Radius * Radius;
			const float Cross = C > 0.0f ? 0.0f : -B + FMath::Sqrt(FMath::Max(B * B - C, 0.0f));
			const float Length = Cross + PastEdge;
			const FVector Way3(Dir.X, Dir.Y, 0.0f);
			const FVector Landing = At + Way3 * Length;
			// (Nothing in the way: a wall on the stage would only bounce them back in.)
			if (Length > Reach || Length >= BestLength || Field->IsOutside(Landing) || Zone->IsInside(Landing) || !IsPathClear(At, Way3, Length))
			{
				continue;
			}
			BestLength = Length;
			Aim = Way3;
			Why = TEXT("out of the area");
		}
	}

	// 2. At a nearby opponent in plain sight: the usual throw does that.
	if (Aim.IsZero() && Target && !Target->IsEliminated() && FVector::Dist2D(At, Target->GetActorLocation()) < 2200.0f)
	{
		FHitResult Block;
		FCollisionQueryParams Sight(SCENE_QUERY_STAT(CaptiveSight), false, Self);
		Sight.AddIgnoredActor(Target);
		if (!GetWorld()->LineTraceSingleByObjectType(Block, At + FVector(0.0f, 0.0f, 40.0f), Target->GetActorLocation() + FVector(0.0f, 0.0f, 40.0f),
			FCollisionObjectQueryParams(ECC_WorldStatic), Sight))
		{
			return false;
		}
	}

	// 3. Smashed into the nearest wall (it must be met fast: a good charge).
	if (Aim.IsZero())
	{
		float Nearest = TNumericLimits<float>::Max();
		for (int32 Way = 0; Way < 16; ++Way)
		{
			const FVector Way3(FMath::Cos(UE_TWO_PI * Way / 16.0f), FMath::Sin(UE_TWO_PI * Way / 16.0f), 0.0f);
			FVector Normal = FVector::ZeroVector;
			const float Distance = SweepWalls(At, Way3, 1100.0f, Normal, Captive);
			if (Distance > 150.0f && Distance < 1050.0f && !Normal.IsNearlyZero() && Normal.Z < 0.6f && Distance < Nearest)
			{
				Nearest = Distance;
				Aim = Way3;
				Why = TEXT("into a wall");
			}
		}
		Charge = 0.75f;
	}
	// 4. Nothing near: at the opponent anyway, however far (the cage does not wait).
	if (Aim.IsZero() && Target && !Target->IsEliminated())
	{
		Aim = (Target->GetActorLocation() - At).GetSafeNormal2D();
		Charge = 1.0f;
		Why = TEXT("at a far opponent");
	}
	if (Aim.IsZero())
	{
		return false;
	}
	// (Standing to throw: walking on toward the middle would only carry the edge out of reach.)
	bThrowingCaptive = true;
	if (!Self->IsChargingThrow())
	{
		if (Now >= NextThrowAt && !Self->IsDashing() && !Self->IsThrowReleasePending())
		{
			Self->BeginThrowInput();
			Self->SetAIAimDirection(Aim);
		}
		return true;
	}
	Self->SetAIAimDirection(Aim);
	// (The charge never quite reads 1: "full" is near enough.)
	if (Self->GetThrowChargeAlpha() >= FMath::Min(Charge, 0.92f))
	{
		Self->EndThrowInput();
		NextThrowAt = Now + FMath::Lerp(0.9f, 0.4f, Skill) * ThrowDelayScale;
		UE_LOG(LogChaosImpact, Log, TEXT("CPU %s throws its captive %s %s"), *Self->GetName(), *Captive->GetPassenger()->GetName(), Why);
	}
	return true;
}

void AChaosImpactCPUController::UpdatePartyObjective(AChaosImpactCharacter* Self, const float Now, const bool bEvading)
{
	const AChaosImpactGameState* Match = GetWorld()->GetGameState<AChaosImpactGameState>();
	if (!Match || !Match->bVersusMatch || !Match->Rules.IsParty() || bEvading || Now < EvadeUntil)
	{
		return;
	}
	const FVector At = Self->GetActorLocation();
#if !UE_BUILD_SHIPPING
	static const bool bTrace = FParse::Param(FCommandLine::Get(), TEXT("CIPartyTrace"));
	if (bTrace && Now >= PartyTraceAt)
	{
		PartyTraceAt = Now + 2.0f;
		const AChaosImpactRubyField* TraceField = AChaosImpactRubyField::Get(GetWorld());
		const FChaosImpactRubyGem* Near = TraceField ? TraceField->FindNearestAvailable(At, 99999.0f, Self) : nullptr;
		UE_LOG(LogTemp, Display, TEXT("PARTYTRACE %s at %s gem %s (%.0f) move %s scale %.2f charging %d stuck? vel %.0f"), *GetNameSafe(Self->GetPlayerState()),
			*At.ToCompactString(), Near ? *FVector(Near->To).ToCompactString() : TEXT("-"), Near ? FVector::Dist(At, Near->To) : -1.0,
			*DesiredMoveDirection.ToCompactString(), DesiredMoveScale, Self->IsChargingThrow() ? 1 : 0, Self->GetVelocity().Size2D());
	}
#endif
	const auto GoTo = [this, Self, &At, Now](const FVector& Goal, const float Scale)
	{
		DesiredMoveDirection = SteerAroundObstacles(At, RouteToward(Self, Goal, Now), Now);
		DesiredMoveScale = Scale;
		TryTraverseObstacle(Self, DesiredMoveDirection, Now);
	};
	if (Match->Rules.IsZombieDodge() || Match->Rules.IsBombDodge())
	{
		// Who to run from (the zombies; the bombs' holders) and who to run at (the humans; someone to pass the bomb to).
		const bool bZombieRules = Match->Rules.IsZombieDodge();
		const bool bSelfZombie = bZombieRules && ChaosImpactPartyTag::IsZombie(Self);
		const AChaosImpactPartyBomb* Mine = bZombieRules ? nullptr : ChaosImpactPartyTag::FindBombOf(Self);
		if (bSelfZombie && ChaosImpactPartyTag::IsStunned(Self))
		{
			return;
		}
		const double ServerNow = Match->GetServerWorldTimeSeconds();
		const AChaosImpactCharacter* Prey = nullptr;
		float PreyDistance = TNumericLimits<float>::Max();
		FVector Away = FVector::ZeroVector;
		float NearestThreat = TNumericLimits<float>::Max();
		// (Weaker CPUs see trouble later and keep less far off.)
		const float FleeRange = Difficulty == ChaosImpactMatch::CPULevelWeak ? 800.0f : Difficulty == ChaosImpactMatch::CPULevelNormal ? 1000.0f : 1250.0f;
		for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
		{
			const AChaosImpactCharacter* Other = *It;
			if (Other == Self || Other->IsEliminated() || (Match->UsesSurvival() && Match->IsRoyaleEliminated(Other->GetPlayerState())))
			{
				continue;
			}
			const FVector From = At - Other->GetActorLocation();
			const float Distance = FMath::Max(static_cast<float>(From.Size2D()), 100.0f);
			bool bPrey = false;
			bool bThreat = false;
			if (bZombieRules)
			{
				bPrey = bSelfZombie && !ChaosImpactPartyTag::IsZombie(Other);
				bThreat = !bSelfZombie && ChaosImpactPartyTag::IsZombie(Other) && !ChaosImpactPartyTag::IsStunned(Other);
			}
			else
			{
				const AChaosImpactPartyBomb* Theirs = ChaosImpactPartyTag::FindBombOf(Other);
				bPrey = Mine && !Theirs && Mine->CanPassTo(Other, ServerNow);
				// (A holder whose fuse is nearly out is worth more room: its blast throws those near it.)
				bThreat = !Mine && Theirs;
				if (bThreat && Theirs->GetFuseLeft() < 2.0f)
				{
					NearestThreat = FMath::Min(NearestThreat, Distance * 0.7f);
				}
			}
			if (bPrey && Distance < PreyDistance)
			{
				PreyDistance = Distance;
				Prey = Other;
			}
			if (bThreat)
			{
				NearestThreat = FMath::Min(NearestThreat, Distance);
				if (Distance < FleeRange * 1.6f)
				{
					Away += From.GetSafeNormal2D() * FMath::Square(FleeRange * 1.6f / Distance);
				}
			}
		}
		// 爆弾ドッジ: a bomb lying in its circle (or flying) is something to keep well clear of, unless it is this one's own.
		if (!bZombieRules && !Mine)
		{
			for (const AChaosImpactPartyBomb* Bomb : Match->PartyBombs)
			{
				if (IsValid(Bomb) && Bomb->GetState() != EChaosImpactBombState::Held)
				{
					const FVector From = At - Bomb->GetShownLocation();
					const float Distance = FMath::Max(static_cast<float>(From.Size2D()), 100.0f);
					const float Keep = ChaosImpactPartyTag::BombLandRadius + 260.0f;
					if (Distance < Keep * 1.6f)
					{
						NearestThreat = FMath::Min(NearestThreat, Distance - ChaosImpactPartyTag::BombLandRadius);
						Away += From.GetSafeNormal2D() * FMath::Square(Keep * 1.6f / Distance) * 2.0f;
					}
				}
			}
		}
		// (A holder whose bomb is away waits for the next one in hand: no chasing with empty hands. It comes at once now.)
		if (Prey && Mine && Mine->GetState() != EChaosImpactBombState::Held && Self->GetCarriedBallCount() == 0)
		{
			Prey = nullptr;
		}
		if (Prey)
		{
			// After them, right up close (a short throw, or a tackle).
			GoTo(Prey->GetActorLocation(), 1.0f);
			return;
		}
		if (NearestThreat < FleeRange && !Away.IsNearlyZero())
		{
			// Away from them, and back from the edges.
			const FVector ToMiddle = Match->StageCenter - At;
			const float Edge = FMath::Clamp((static_cast<float>(ToMiddle.Size2D()) - Match->StageHalfExtent * 0.55f) / (Match->StageHalfExtent * 0.35f), 0.0f, 1.0f);
			const FVector Flee = Away.GetSafeNormal2D() + ToMiddle.GetSafeNormal2D() * Edge * 1.4f;
			if (!Flee.IsNearlyZero())
			{
				GoTo(At + Flee.GetSafeNormal2D() * 600.0f, 1.0f);
			}
		}
		return;
	}
	if (Match->Rules.IsRubyRush())
	{
		// The nearest ruby worth going for (a weaker CPU looks less far round it).
		const float Range = Difficulty == ChaosImpactMatch::CPULevelWeak ? 900.0f : Difficulty == ChaosImpactMatch::CPULevelNormal ? 1400.0f : 2000.0f;
		const AChaosImpactRubyField* Field = AChaosImpactRubyField::Get(GetWorld());
		if (const FChaosImpactRubyGem* Gem = Field ? Field->FindNearestAvailable(At, Range, Self) : nullptr)
		{
			GoTo(Gem->To, 1.0f);
		}
		return;
	}
	const AChaosImpactCrown* Crown = AChaosImpactCrown::Get(GetWorld());
	if (!Crown)
	{
		return;
	}
	const AChaosImpactCharacter* Holder = Crown->GetHolder();
	if (!Holder)
	{
		// Lying on the floor: everyone runs for it.
		GoTo(Crown->GetState().To, 1.0f);
		return;
	}
	if (Holder == Self)
	{
		// Wearing it: keep away from the opponents (the nearer, the more), and away from the edges.
		FVector Away = FVector::ZeroVector;
		for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
		{
			if (*It == Self || It->IsEliminated())
			{
				continue;
			}
			const FVector From = At - It->GetActorLocation();
			const float Distance = FMath::Max(static_cast<float>(From.Size2D()), 100.0f);
			if (Distance < 1800.0f)
			{
				Away += From.GetSafeNormal2D() * FMath::Square(1800.0f / Distance);
			}
		}
		const FVector ToMiddle = Match->StageCenter - At;
		const float Edge = FMath::Clamp((static_cast<float>(ToMiddle.Size2D()) - Match->StageHalfExtent * 0.55f) / (Match->StageHalfExtent * 0.35f), 0.0f, 1.0f);
		Away = Away.GetSafeNormal2D() + ToMiddle.GetSafeNormal2D() * Edge * 1.5f;
		if (!Away.IsNearlyZero())
		{
			GoTo(At + Away.GetSafeNormal2D() * 600.0f, 1.0f);
		}
		return;
	}
	// Somebody else wears it: close in on them (to within a good throw).
	if (FVector::Dist2D(At, Holder->GetActorLocation()) > 750.0f)
	{
		GoTo(Holder->GetActorLocation(), 1.0f);
	}
}

bool AChaosImpactCPUController::UpdateTeamBallForm(AChaosImpactCharacter* Self, const float Now, const bool bAllowStart)
{
	auto* Form = Self->GetBallForm();
	if (!HasAuthority()) { return false; }
	if (Self->IsInBallForm())
	{
		if (Form->IsCaptured()) { Form->Steer(FVector::ZeroVector); return true; }
		if (BallFormStartedAt < 0) { BallFormStartedAt = Now; }
		auto* Ball = Form->GetFormBall();
		if (!Ball) { return true; }
		DesiredMoveDirection = FVector::ZeroVector; DesiredMoveScale = 0;
		const float Age = Now - BallFormStartedAt;
		if (!Form->IsAvailable() || Age > 12.f)
		{
			Form->Restore(); return true;
		}
		if (Ball->IsLaunched())
		{
			// Same limited steering as a human passenger; the ball itself uncurls on landing or after 4s.
			auto* Enemy = SelectTarget(Self);
			Form->Steer(Enemy ? (Enemy->GetActorLocation() + GetObservedVelocity(Enemy)*.1f - Ball->GetActorLocation()).GetSafeNormal2D()
				: FVector::ZeroVector);
			return true;
		}
		Form->Steer(FVector::ZeroVector);
		if (Ball->GetCarrier()) { return true; }
		// A teammate walked away, filled both hands, died, or never picked us up: resume fighting.
		const auto* Mate = BallFormMate.Get();
		if (Age > 3.f || !Mate || !Mate->GetBallForm()->CanCollect(Self)
			|| FVector::DistSquared2D(Mate->GetActorLocation(), Ball->GetActorLocation()) > FMath::Square(650.f))
		{
			Form->Restore();
		}
		return true;
	}
	BallFormStartedAt = -1.f;
	if (!bAllowStart || Now < NextBallFormAt || !Form->IsAvailable() || Self->GetCarriedBallCount() != 0
		|| Self->IsChargingThrow() || Self->IsDashing() || Self->IsIceFrozen() || Self->IsDriving()
		|| Self->IsCarriedByWind() || Self->GetTackle()->IsBusy() || Self->IsThrowReleasePending()
		|| !Self->GetCharacterMovement()->IsMovingOnGround())
	{
		BallFormMate.Reset(); return false;
	}
	const FVector Here = Self->GetActorLocation();
	const auto* Enemy = SelectTarget(Self);
	if (Enemy && FVector::DistSquared2D(Here, Enemy->GetActorLocation()) < FMath::Square(350.f))
	{
		BallFormMate.Reset(); return false; // Do not curl up in melee instead of defending ourselves.
	}
	AChaosImpactCharacter* Best = nullptr;
	float BestScore = -FLT_MAX;
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		auto* Mate = *It;
		if (Mate == Self || !Mate->GetBallForm()->CanCollect(Self) || Mate->IsDriving() || Mate->IsDashing()
			|| Mate->GetTackle()->IsBusy() || !Mate->GetCharacterMovement()->IsMovingOnGround()
			|| Mate->GetBallForm()->GetHeldBall(0) || Mate->GetBallForm()->GetHeldBall(1)) { continue; }
		const float Distance = FVector::Dist2D(Here, Mate->GetActorLocation());
		if (Distance > 550.f || FMath::Abs(Here.Z - Mate->GetActorLocation().Z) > 45.f
			|| !IsPathClear(Here, (Mate->GetActorLocation()-Here).GetSafeNormal2D(), Distance)) { continue; }
		const bool bOtherCPU = Cast<AChaosImpactCPUController>(Mate->GetController()) != nullptr;
		// Of two empty-handed CPUs, leave the lower-ID one upright to be the thrower.
		if (bOtherCPU && Mate->GetCarriedBallCount() == 0 && Self->GetUniqueID() < Mate->GetUniqueID()) { continue; }
		const float Score = (bOtherCPU ? 0.f : 1000.f) - Distance;
		if (Score > BestScore) { BestScore = Score; Best = Mate; }
	}
	if (!Best) { BallFormMate.Reset(); return false; }
	if (Best != BallFormMate.Get())
	{
		BallFormMate = Best;
		BallFormReadyAt = Now + FMath::Lerp(.6f, .25f, Skill);
	}
	// Wait until close enough for the existing teammate pickup, rather than becoming an immobile ball far away.
	if (Now < BallFormReadyAt || FVector::DistSquared2D(Here, Best->GetActorLocation()) > FMath::Square(110.f)) { return false; }
	if (!Form->Toggle()) { return false; }
	BallFormStartedAt = Now;
	NextBallFormAt = Now + FMath::Lerp(18.f, 12.f, Skill);
	DesiredMoveDirection = FVector::ZeroVector; DesiredMoveScale = 0;
	bSnowMashing = false;
	TackleTarget.Reset();
	return true;
}

bool AChaosImpactCPUController::TryTackle(AChaosImpactCharacter* Self, const float Now)
{
	auto* Tackle = Self->GetTackle();
	if (!HasAuthority() || Now < NextTackleAt || !Tackle->CanStart() || (UsesMasterTactics() && bMasterCareful)
		|| Self->IsChargingNova() || Self->GetStamina() < Tackle->StaminaCost + 0.65f)
	{
		TackleTarget.Reset();
		return false;
	}
	AChaosImpactCharacter* Best = nullptr;
	float BestScore = -FLT_MAX;
	const FVector Here = Self->GetActorLocation();
	const float Reach = FMath::Min(280.f, Tackle->RushSpeed * Tackle->ActiveSeconds + 65.f);
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		auto* Enemy = *It;
		if (Enemy == Self || Enemy->IsEliminated() || Enemy->IsDashing() || Enemy->IsInBallForm()
			|| Enemy->IsTrainingMenuFrozen() || Enemy->GetTackle()->IsBusy() || Enemy->IsRespawnGuarded()
			|| AChaosImpactGameState::AreTeammates(GetWorld(), Self, Enemy)) { continue; }
		const FVector Offset = Enemy->GetActorLocation() - Here;
		const float Distance = Offset.Size2D();
		if (Distance > Reach || FMath::Abs(Offset.Z) > 65.f) { continue; }
		// (The new play: a tackle costs a dash's worth and leaves it open for a moment, so only to knock a ball out of
		// a hand; never with a big snowball to run them over with instead.)
		// (And only from where the rush is sure to get there: near, or with them coming this way. A miss leaves it
		// stumbling.)
		if (UsesMasterTactics() && Distance > 205.f
			&& (!bDuelBoss || FVector::DotProduct(GetObservedVelocity(Enemy), -Offset.GetSafeNormal2D()) < 150.f)) { continue; }
		// (Several about: a dash is worth more than a tackle. Only with two to spare.)
		if (UsesMasterTactics() && !bDuelBoss && Self->GetStamina() < Tackle->StaminaCost + 2.65f) { continue; }
		if (UsesMasterTactics() && ((Enemy->GetCarriedBallCount() <= 0 && !Enemy->IsDriving())
			|| (Self->GetCarriedBallCount() > 0 && Self->GetCarriedBallType(0) == EChaosImpactBallType::Snow && bMasterSnowRush))) { continue; }
		FHitResult Wall;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(CPUTackle), false, Self);
		if (GetWorld()->LineTraceSingleByObjectType(Wall, Here, Enemy->GetActorLocation(),
			FCollisionObjectQueryParams(ECC_WorldStatic), Query)) { continue; }
		const float Score = (Enemy->IsChargingThrow() ? 4.f : 0.f)
			+ (Enemy->GetCarriedBallCount() > 0 ? 2.f : 0.f) - Distance / Reach;
		if (Score > BestScore) { Best = Enemy; BestScore = Score; }
	}
	if (!Best) { TackleTarget.Reset(); return false; }
	if (Best != TackleTarget.Get())
	{
		TackleTarget = Best;
		TackleOpportunityAt = Now + (UsesMasterTactics() ? 0.0f : bPerfect ? 0.08f : FMath::Lerp(0.45f, 0.16f, Skill));
		return false;
	}
	if (Now < TackleOpportunityAt) { return false; }
	const FVector Lead = (GetObservedVelocity(Best) * .10f).GetClampedToMaxSize2D(45.f);
	const FVector Direction = (Best->GetActorLocation() + Lead - Here).GetSafeNormal2D();
	if (Direction.IsNearlyZero()) { return false; }
	const float Travel = Tackle->RushSpeed * Tackle->ActiveSeconds;
	if (!IsPathClear(Here, Direction, Travel)) { return false; }
	// Do not deliberately rush off a ledge; the tackle itself has no invulnerability.
	FHitResult Floor;
	const FVector End = Here + Direction * Travel;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CPUTackleFloor), false, Self);
	if (!GetWorld()->LineTraceSingleByObjectType(Floor, End + FVector(0,0,30), End - FVector(0,0,210),
		FCollisionObjectQueryParams(ECC_WorldStatic), Query) || Floor.ImpactNormal.Z < .6f) { return false; }
	Self->SetAIAimDirection(Direction);
	if (!Tackle->Request()) { return false; }
	if (UsesMasterTactics())
	{
		UE_LOG(LogTemp, Log, TEXT("MASTERCPU %s tackles %s (their balls %d, dist=%.0f)"), *GetName(), *Best->GetName(), Best->GetCarriedBallCount(),
			FVector::Dist2D(Here, Best->GetActorLocation()));
	}
	NextTackleAt = Now + (UsesMasterTactics() ? 1.15f : bPerfect ? 1.65f : FMath::Lerp(5.f, 2.4f, Skill));
	NextThrowAt = FMath::Max(NextThrowAt, Now + Tackle->ActiveSeconds + Tackle->RecoverySeconds + .12f);
	DesiredMoveDirection = FVector::ZeroVector;
	DesiredMoveScale = 0;
	bSnowMashing = false;
	TackleTarget.Reset();
	return true;
}

void AChaosImpactCPUController::SetDifficulty(const int32 Level)
{
	Difficulty = ChaosImpactMatch::SanitizeCPULevel(Level);
	bPerfect = Difficulty == ChaosImpactMatch::CPULevelStrongest;
	switch (Difficulty)
	{
	case ChaosImpactMatch::CPULevelWeak:
		// For beginners: slow to react, misses a lot, rarely dodges, never dashes, walks slowly, throws rarely.
		Skill = 0.0f;
		DodgeChance = 0.2f;
		ExtraReactionSeconds = 0.3f;
		ReleaseShakeDegrees = 22.0f;
		LeadScale = 0.25f;
		MoveSpeedScale = 0.6f;
		ThrowDelayScale = 3.2f;
		IdleChancePerSecond = 0.22f;
		break;
	case ChaosImpactMatch::CPULevelNormal:
		// A fair opponent: dodges most balls and aims decently, but can be outplayed.
		Skill = 0.45f;
		DodgeChance = 0.7f;
		ExtraReactionSeconds = 0.08f;
		ReleaseShakeDegrees = 5.0f;
		LeadScale = 0.75f;
		MoveSpeedScale = 0.9f;
		ThrowDelayScale = 1.3f;
		IdleChancePerSecond = 0.05f;
		break;
	default:
		// The full CPU, unchanged (さいきょう: the same, and plays exactly; see bPerfect).
		Skill = 1.0f;
		DodgeChance = 1.0f;
		ExtraReactionSeconds = 0.0f;
		ReleaseShakeDegrees = 0.0f;
		LeadScale = 1.0f;
		MoveSpeedScale = 1.0f;
		ThrowDelayScale = 1.0f;
		IdleChancePerSecond = 0.0f;
		break;
	}
	IdleUntil = 0.0f;
	UE_LOG(LogTemp, Log, TEXT("%s plays at CPU level %s"), *GetName(), ChaosImpactMatch::GetCPULevelName(Difficulty));
}

FVector AChaosImpactCPUController::ShakeAim(const FVector& Direction) const
{
	return ReleaseShakeThisThrow == 0.0f ? Direction : Direction.RotateAngleAxis(ReleaseShakeThisThrow, FVector::UpVector);
}

// ---------------------------------------------------------------------------------------------
// Perception

void AChaosImpactCPUController::UpdatePerception(
	const AChaosImpactCharacter* Self, const float DeltaSeconds, const double Now)
{
	const float SafeDelta = FMath::Max(DeltaSeconds, 0.001f);
	const float Blend = 1.0f - FMath::Exp(-SafeDelta * 18.0f);
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		AChaosImpactCharacter* Observed = *It;
		const FVector Location = Observed->GetActorLocation();
		FVector Measured = Observed->GetVelocity();
		if (const FVector* LastLocation = LastObservedLocations.Find(Observed))
		{
			const FVector Displacement = (Location - *LastLocation) / SafeDelta;
			if (Displacement.Size2D() > 4000.0f)
			{
				// Respawn teleport, not motion.
				Measured = FVector::ZeroVector;
			}
			else if (Observed->IsDashing())
			{
				// Dashes move the actor directly, so the movement component reports zero velocity.
				Measured = Displacement;
			}
		}
		FVector& Smoothed = ObservedVelocities.FindOrAdd(Observed);
		const FVector Previous = Smoothed;
		Smoothed = FMath::Lerp(Smoothed, Measured, Blend);
		// A player who is turning or starting to run keeps changing speed; leading with it lands the shot.
		FVector& Acceleration = ObservedAccelerations.FindOrAdd(Observed);
		Acceleration = FMath::Lerp(Acceleration, (Smoothed - Previous) / SafeDelta, Blend)
			.GetClampedToMaxSize(4000.0f);
		Acceleration.Z = 0.0f;
		LastObservedLocations.Add(Observed, Location);
	}

	for (auto It = BallFirstSeenAt.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || It.Key()->IsPickup())
		{
			UnnoticedBalls.Remove(It.Key());
			It.RemoveCurrent();
		}
	}
	const float SelfFeet = Self->GetActorLocation().Z
		- Self->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
	{
		AChaosImpactBall* Ball = *It;
		if (Ball->IsPickup() || Ball->GetBallVelocity().SizeSquared() < FMath::Square(200.0f)
			|| BallFirstSeenAt.Contains(Ball))
		{
			continue;
		}
		BallFirstSeenAt.Add(Ball, Now);
		if (!Ball->WasThrownBy(Self) && (Self->IsBlinded() || (DodgeChance < 1.0f && FMath::FRand() >= DodgeChance)))
		{
			// A weaker CPU simply does not see this one coming; nobody sees through smoke.
			UnnoticedBalls.Add(Ball);
		}
		if (Ball->WasThrownBy(Self))
		{
			// The release point comes from the throw animation, so learn it from our own balls.
			const float Height = Ball->GetActorLocation().Z - SelfFeet;
			if (Height > 40.0f && Height < 260.0f)
			{
				LearnedReleaseHeight = FMath::Lerp(LearnedReleaseHeight, Height, 0.6f);
			}
		}
	}
}

FVector AChaosImpactCPUController::GetObservedVelocity(const AChaosImpactCharacter* Observed) const
{
	if (const FVector* Velocity = ObservedVelocities.Find(Observed))
	{
		return *Velocity;
	}
	return Observed ? Observed->GetVelocity() : FVector::ZeroVector;
}

FVector AChaosImpactCPUController::GetObservedAcceleration(const AChaosImpactCharacter* Observed) const
{
	const FVector* Acceleration = ObservedAccelerations.Find(Observed);
	return Acceleration ? *Acceleration : FVector::ZeroVector;
}

float AChaosImpactCPUController::GetReactionSeconds() const
{
	// さいきょう sees a throw the moment it leaves the hand.
	return bPerfect ? 0.0f : FMath::Lerp(0.34f, 0.07f, Skill) + ExtraReactionSeconds;
}

// ---------------------------------------------------------------------------------------------
// Ball flight prediction

void AChaosImpactCPUController::SimulateBallPath(const FVector& Start, FVector Velocity, const bool bArc,
	const float HorizonSeconds, const float StepSeconds, const AActor* IgnoredA, const AActor* IgnoredB,
	TArray<FVector>& OutPath) const
{
	OutPath.Reset();
	OutPath.Add(Start);
	if (!GetWorld())
	{
		return;
	}
	FCollisionQueryParams Parameters(SCENE_QUERY_STAT(ChaosImpactCPUBallPath), false, GetPawn());
	Parameters.AddIgnoredActor(IgnoredA);
	Parameters.AddIgnoredActor(IgnoredB);
	const FCollisionShape Sphere = FCollisionShape::MakeSphere(BallRadius);
	const float GravityZ = GetWorld()->GetGravityZ();
	FVector Position = Start;
	const int32 Steps = FMath::CeilToInt(HorizonSeconds / StepSeconds);
	for (int32 Step = 0; Step < Steps; ++Step)
	{
		FVector NextVelocity = Velocity;
		if (bArc)
		{
			NextVelocity.Z += GravityZ * StepSeconds;
		}
		const FVector Next = Position + (Velocity + NextVelocity) * 0.5f * StepSeconds;
		FHitResult Hit;
		if (GetWorld()->SweepSingleByChannel(Hit, Position, Next, FQuat::Identity,
			ECC_Visibility, Sphere, Parameters) && !Hit.bStartPenetrating)
		{
			// Arc balls turn into harmless pickups on their first floor contact.
			if (bArc && Hit.ImpactNormal.Z > 0.65f)
			{
				OutPath.Add(Hit.Location);
				return;
			}
			FVector Normal = Hit.ImpactNormal;
			if (!bArc)
			{
				Normal.Z = 0.0f;
			}
			Normal = Normal.GetSafeNormal();
			Position = Hit.Location;
			NextVelocity = (NextVelocity - 2.0f * FVector::DotProduct(NextVelocity, Normal) * Normal)
				* (bArc ? 0.72f : 1.0f);
			if (!bArc)
			{
				NextVelocity.Z = 0.0f;
			}
		}
		else
		{
			Position = Next;
		}
		Velocity = NextVelocity;
		OutPath.Add(Position);
	}
}

float AChaosImpactCPUController::GetArcFlightLimitSeconds() const
{
	const float Gravity = GetWorld() ? FMath::Abs(GetWorld()->GetGravityZ()) : 980.0f;
	return FMath::Sqrt(FMath::Max(10.0f, LearnedReleaseHeight - BallRadius) / (0.5f * FMath::Max(Gravity, 1.0f)));
}

// ---------------------------------------------------------------------------------------------
// Defence

void AChaosImpactCPUController::CollectThreats(
	const AChaosImpactCharacter* Self, const double Now, TArray<FBallThreat>& OutThreats) const
{
	if (bPerfect)
	{
		CollectExactThreats(Self, OutThreats);
		return;
	}
	const bool bArc = UsesArcFlightMode();
	const float Reaction = GetReactionSeconds();
	const FVector Location = Self->GetActorLocation();
	for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
	{
		AChaosImpactBall* Ball = *It;
		if (Ball->IsPickup() || Ball->WasThrownBy(Self))
		{
			continue;
		}
		const FVector Velocity = Ball->GetBallVelocity();
		if (Velocity.SizeSquared() < FMath::Square(200.0f))
		{
			continue;
		}
		const double* SeenAt = BallFirstSeenAt.Find(Ball);
		if (!SeenAt || Now - *SeenAt < Reaction || UnnoticedBalls.Contains(Ball))
		{
			continue;
		}
		const float Distance = FVector::Dist2D(Location, Ball->GetActorLocation());
		if (Distance > Velocity.Size2D() * ThreatHorizonSeconds + 300.0f)
		{
			continue;
		}

		FBallThreat Threat;
		Threat.StepSeconds = ThreatStepSeconds;
		SimulateBallPath(Ball->GetActorLocation(), Velocity, bArc, ThreatHorizonSeconds,
			ThreatStepSeconds, Ball, nullptr, Threat.Path);
		float Closest = TNumericLimits<float>::Max();
		for (const FVector& Point : Threat.Path)
		{
			Closest = FMath::Min(Closest, FVector::Dist2D(Point, Location));
		}
		// A stationary character can be reached by any path passing within one dodge radius.
		if (Closest < 420.0f)
		{
			OutThreats.Add(MoveTemp(Threat));
		}
	}
}

float AChaosImpactCPUController::EvaluateEscape(const AChaosImpactCharacter* Self,
	const TArray<FBallThreat>& Threats, const FVector& Direction, const float TravelLimit,
	const bool bDash, const bool bJump) const
{
	FCpuPartTimer PartTimer(2);
	const UCapsuleComponent* Capsule = Self->GetCapsuleComponent();
	const UCharacterMovementComponent* Movement = Self->GetCharacterMovement();
	const FVector Start = Self->GetActorLocation();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const float CapsuleRadius = Capsule->GetScaledCapsuleRadius();
	const float WalkSpeed = Movement->MaxWalkSpeed;
	const float DashSeconds = FMath::Max(Self->GetDashDuration(), 0.01f);
	const float GravityZ = GetWorld()->GetGravityZ() * Movement->GravityScale;
	float Worst = TNumericLimits<float>::Max();
	if (bPerfect)
	{
		// Every moment of the way, clear of ground that is burning, or will be once a fire ball has passed over it.
		for (float T = 0.0f; T <= 0.8f; T += 0.1f)
		{
			float Travel = bDash ? (T < DashSeconds ? Self->GetDashDistance() * T / DashSeconds
				: Self->GetDashDistance() + WalkSpeed * (T - DashSeconds)) : WalkSpeed * T * (bJump ? 0.5f : 1.0f);
			const FVector Body = Start + Direction * FMath::Min(Travel, TravelLimit);
			for (const FVector4& Burn : ActiveBurns)
			{
				Worst = FMath::Min(Worst, static_cast<float>(FVector::Dist2D(FVector(Burn.X, Burn.Y, Burn.Z), Body))
					- static_cast<float>(Burn.W) - CapsuleRadius + GetSafeMargin());
			}
			for (const FBallThreat& Threat : Threats)
			{
				if (!Threat.bTrail)
				{
					continue;
				}
				for (int32 Index = 0; Index < Threat.Path.Num() && Index * Threat.StepSeconds <= T; Index += 4)
				{
					Worst = FMath::Min(Worst, static_cast<float>(FVector::Dist2D(Threat.Path[Index], Body))
						- (AChaosImpactHazardZone::FireTrailRadius + CapsuleRadius) + GetSafeMargin());
				}
			}
		}
	}
	for (const FBallThreat& Threat : Threats)
	{
		const float HitRadius = CapsuleRadius + Threat.HitRadius;
		const float HeightReach = Threat.HitHeight > 0.0f ? Threat.HitHeight : HalfHeight + Threat.HitRadius;
		for (int32 Index = 0; Index < Threat.Path.Num(); ++Index)
		{
			const float T = Index * Threat.StepSeconds;
			float Travel = 0.0f;
			float Lift = 0.0f;
			if (bDash)
			{
				if (T < DashSeconds)
				{
					// Dashing characters take no damage.
					continue;
				}
				Travel = Self->GetDashDistance() + WalkSpeed * (T - DashSeconds);
			}
			else if (bJump)
			{
				Lift = FMath::Max(0.0f, Movement->JumpZVelocity * T + 0.5f * GravityZ * T * T);
				Travel = WalkSpeed * T * 0.5f;
			}
			else
			{
				Travel = WalkSpeed * T;
			}
			const FVector Body = Start + Direction * FMath::Min(Travel, TravelLimit) + FVector::UpVector * Lift;
			const FVector& Ball = Threat.Path[Index];
			// Where it bursts, everyone within its blast is hit, however it was dodged.
			if (Threat.bBursts && Threat.BurstRadius > 0.0f && Index == Threat.Path.Num() - 1)
			{
				Worst = FMath::Min(Worst, static_cast<float>(FVector::Dist2D(Ball, Body)) - (Threat.BurstRadius + CapsuleRadius));
			}
			if (FMath::Abs(Ball.Z - Body.Z) > HeightReach)
			{
				continue;
			}
			Worst = FMath::Min(Worst, FVector::Dist2D(Ball, Body) - HitRadius);
		}
	}
	return Worst;
}

float AChaosImpactCPUController::EarliestContactSeconds(
	const AChaosImpactCharacter* Self, const TArray<FBallThreat>& Threats) const
{
	const UCapsuleComponent* Capsule = Self->GetCapsuleComponent();
	const FVector Location = Self->GetActorLocation();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	float Earliest = TNumericLimits<float>::Max();
	for (const FBallThreat& Threat : Threats)
	{
		const float DangerRadius = Capsule->GetScaledCapsuleRadius() + Threat.HitRadius + GetSafeMargin();
		const float HeightReach = Threat.HitHeight > 0.0f ? Threat.HitHeight : HalfHeight + Threat.HitRadius;
		if (Threat.bBursts && Threat.BurstRadius > 0.0f && Threat.Path.Num() > 0
			&& FVector::Dist2D(Threat.Path.Last(), Location) < Threat.BurstRadius + Capsule->GetScaledCapsuleRadius() + GetSafeMargin())
		{
			Earliest = FMath::Min(Earliest, (Threat.Path.Num() - 1) * Threat.StepSeconds);
		}
		for (int32 Index = 0; Index < Threat.Path.Num(); ++Index)
		{
			const FVector& Ball = Threat.Path[Index];
			if (FMath::Abs(Ball.Z - Location.Z) <= HeightReach
				&& FVector::Dist2D(Ball, Location) < DangerRadius)
			{
				Earliest = FMath::Min(Earliest, Index * Threat.StepSeconds);
				break;
			}
		}
	}
	return Earliest;
}

bool AChaosImpactCPUController::UpdateTornadoEvasion(AChaosImpactCharacter* Self, const float Now)
{
	const FVector Location = Self->GetActorLocation();
	const float CapsuleRadius = Self->GetCapsuleComponent()->GetScaledCapsuleRadius();
	// Better CPUs look further ahead along its way.
	const float LookAhead = bPerfect ? 1.3f : FMath::Lerp(0.3f, 0.9f, Skill);
	const AChaosImpactTornado* Threat = nullptr;
	float ThreatMiss = TNumericLimits<float>::Max();
	float ThreatDistance = 0.0f;
	for (TActorIterator<AChaosImpactTornado> It(GetWorld()); It; ++It)
	{
		const AChaosImpactTornado* Tornado = *It;
		if (!Tornado->IsActive() || Tornado->GetSourcePawn() == Self
			|| AChaosImpactGameState::AreTeammates(GetWorld(), Tornado->GetSourcePawn(), Self))
		{
			continue;
		}
		const FVector Heading = Tornado->GetTravelDirection();
		const FVector Offset = Location - Tornado->GetCenter();
		const float Ahead = FMath::Clamp(static_cast<float>(FVector::DotProduct(FVector(Offset.X, Offset.Y, 0.0f), Heading))
			/ Tornado->GetTravelSpeed(), 0.0f, LookAhead);
		const FVector Future = Tornado->GetCenter() + Heading * Tornado->GetTravelSpeed() * Ahead;
		// Its weave swings it about a funnel's width either side of its line.
		const float Reach = AChaosImpactTornado::CatchRadius + CapsuleRadius + 110.0f;
		const float Miss = static_cast<float>(FVector::Dist2D(Location, Future));
		if (Miss < Reach && Miss < ThreatMiss)
		{
			Threat = Tornado;
			ThreatMiss = Miss;
			ThreatDistance = static_cast<float>(FVector::Dist2D(Location, Tornado->GetCenter()));
		}
	}
	if (!Threat)
	{
		return Now < TornadoEvadeUntil && Now < EvadeUntil;
	}

	// Off its line to the side already nearer, into open floor, never back into its way.
	const FVector Heading = Threat->GetTravelDirection();
	const FVector Across = FVector::CrossProduct(FVector::UpVector, Heading);
	const float Sign = FVector::DotProduct(Location - Threat->GetCenter(), Across) >= 0.0 ? 1.0f : -1.0f;
	FVector Best = Across * Sign;
	float BestScore = -TNumericLimits<float>::Max();
	for (int32 Candidate = 0; Candidate < 16; ++Candidate)
	{
		const FVector Direction = FVector::ForwardVector.RotateAngleAxis(Candidate * 22.5f, FVector::UpVector);
		const float Free = GetFreeTravel(Location, Direction, 500.0f);
		const float Score = Free + 260.0f * FVector::DotProduct(Direction, Across * Sign)
			- 320.0f * FMath::Max(0.0f, static_cast<float>(FVector::DotProduct(Direction, Heading)))
			- (Free < 150.0f ? 400.0f : 0.0f);
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = Direction;
		}
	}
	EvadeDirection = Best;
	EvadeUntil = Now + 0.4f;
	TornadoEvadeUntil = EvadeUntil;
	// Too close to walk clear: dash out.
	if (Skill > 0.25f && ThreatDistance < AChaosImpactTornado::CatchRadius + CapsuleRadius + 90.0f && Self->CanDashNow()
		&& GetFreeTravel(Location, Best, 600.0f) > Self->GetDashDistance() * 0.6f)
	{
		Self->RequestAIDash(Best);
	}
	return true;
}

bool AChaosImpactCPUController::UpdateEvasion(AChaosImpactCharacter* Self, const float Now)
{
	FCpuPartTimer PartTimer(3);
	if (Self->IsDashing())
	{
		return Now < EvadeUntil;
	}
	TArray<FBallThreat> Threats;
	CollectThreats(Self, Now, Threats);
	if (bPerfect)
	{
		CollectActiveBurns(Self);
	}
	if (Threats.IsEmpty()
		|| EvaluateEscape(Self, Threats, FVector::ZeroVector, 0.0f, false, false) >= GetSafeMargin())
	{
		return Now < EvadeUntil;
	}
	if (Self->IsChargingNova())
	{
		// Rooted by a nova's charge with something coming: call it off to get out of the way.
		Self->CancelChargingThrow();
	}
	const int32 WalkCandidates = bPerfect ? 32 : 16;
	const int32 DashCandidates = bPerfect ? 24 : 12;

	const FVector Location = Self->GetActorLocation();
	// Keep a committed dodge while it still works, so the CPU does not dither between sides.
	if (Now < EvadeUntil && !EvadeDirection.IsNearlyZero()
		&& EvaluateEscape(Self, Threats, EvadeDirection,
			GetFreeTravel(Location, EvadeDirection, 700.0f), false, false) >= GetSafeMargin())
	{
		return true;
	}

	const float Contact = EarliestContactSeconds(Self, Threats);
	FVector BestWalk = FVector::ZeroVector;
	float BestWalkClearance = -TNumericLimits<float>::Max();
	float BestWalkScore = -TNumericLimits<float>::Max();
	for (int32 Candidate = 0; Candidate < WalkCandidates; ++Candidate)
	{
		const FVector Direction = FVector::ForwardVector.RotateAngleAxis(Candidate * 360.0f / WalkCandidates, FVector::UpVector);
		const float Free = GetFreeTravel(Location, Direction, 700.0f);
		const float Clearance = EvaluateEscape(Self, Threats, Direction, Free, false, false);
		// Among safe escapes, prefer ones that keep the current plan and head into open space.
		const float Score = FMath::Min(Clearance, 90.0f)
			+ FVector::DotProduct(Direction, DesiredMoveDirection) * 8.0f + Free * 0.01f;
		if (Score > BestWalkScore)
		{
			BestWalkScore = Score;
			BestWalk = Direction;
			BestWalkClearance = Clearance;
		}
	}
	const float CommitSeconds = FMath::Clamp(Contact + 0.12f, 0.15f, 0.6f);
	if (BestWalkClearance >= GetSafeMargin() * 0.5f)
	{
		EvadeDirection = BestWalk;
		EvadeUntil = Now + CommitSeconds;
		return true;
	}

	// Walking is too slow. A dash is invulnerable while it lasts, but stamina barely
	// regenerates, so it is only spent once the ball is about to arrive.
	if (Skill > 0.25f && Self->CanDashNow())
	{
		FVector BestDash = FVector::ZeroVector;
		float BestDashClearance = -TNumericLimits<float>::Max();
		for (int32 Candidate = 0; Candidate < DashCandidates; ++Candidate)
		{
			const FVector Direction = FVector::ForwardVector.RotateAngleAxis(Candidate * 360.0f / DashCandidates, FVector::UpVector);
			const float Free = GetFreeTravel(Location, Direction, 600.0f);
			if (Free < Self->GetDashDistance() * 0.6f)
			{
				continue;
			}
			const float Clearance = EvaluateEscape(Self, Threats, Direction, Free, true, false);
			if (Clearance > BestDashClearance)
			{
				BestDashClearance = Clearance;
				BestDash = Direction;
			}
		}
		// さいきょう dashes at the last moment, so the dash's untouchable instant is spent on the hit itself and the
		// stamina only where nothing else would do.
		const float DashAt = bPerfect ? Self->GetDashDuration() + 0.06f + LearnedDashLead : FMath::Lerp(0.2f, 0.3f, Skill);
		if (!BestDash.IsNearlyZero() && BestDashClearance > BestWalkClearance && Contact <= DashAt)
		{
			Self->RequestAIDash(BestDash);
			EvadeDirection = BestDash;
			EvadeUntil = Now + Self->GetDashDuration() + 0.25f;
			return true;
		}
	}

	if (!Self->GetCharacterMovement()->IsFalling() && Contact < 0.35f)
	{
		const float JumpClearance = EvaluateEscape(Self, Threats, BestWalk,
			GetFreeTravel(Location, BestWalk, 700.0f), false, true);
		if (JumpClearance > BestWalkClearance + 10.0f)
		{
			Self->Jump();
			bHoldingJump = true;
			StopJumpAt = Now + 0.2f;
		}
	}
	EvadeDirection = BestWalk;
	EvadeUntil = Now + CommitSeconds;
	return true;
}

// ---------------------------------------------------------------------------------------------
// Offence

AChaosImpactCharacter* AChaosImpactCPUController::SelectTarget(const AChaosImpactCharacter* Self) const
{
	AChaosImpactCharacter* Best = nullptr;
	float BestScore = -TNumericLimits<float>::Max();
	const FVector Location = Self->GetActorLocation();
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		AChaosImpactCharacter* Candidate = *It;
		if (Candidate!=Self && !Candidate->IsEliminated() && Candidate->GetBallForm()->IsCaptured()
			&& AChaosImpactGameState::AreTeammates(GetWorld(),Candidate,Self) && Self->GetCarriedBallCount()>0
			&& !Self->GetBallForm()->GetHeldBall(0)
			&& Self->GetCarriedBallType(0)!=EChaosImpactBallType::Nova && Self->GetCarriedBallType(0)!=EChaosImpactBallType::Wind
			&& Self->GetCarriedBallType(0)!=EChaosImpactBallType::Beam
			&& FVector::DistSquared2D(Location,Candidate->GetActorLocation())<FMath::Square(1200.f))
		{
			// A short rescue shot is more useful than attacking another opponent while our teammate is captive.
			FHitResult Cover;
			if (!GetWorld()->LineTraceSingleByObjectType(Cover,Location,Candidate->GetActorLocation(),FCollisionObjectQueryParams(ECC_WorldStatic),
				FCollisionQueryParams(SCENE_QUERY_STAT(PrisonRescueSight),false,Self))) { return Candidate; }
		}
		if (Candidate == Self || Candidate->GetBallForm()->IsCaptured() || Candidate->IsEliminated() || AChaosImpactGameState::AreTeammates(GetWorld(), Candidate, Self))
		{
			continue;
		}
		if (const AChaosImpactGameState* TagMatch = GetWorld()->GetGameState<AChaosImpactGameState>(); TagMatch && TagMatch->IsZombieDodge())
		{
			// ゾンビドッジ: zombies hunt humans; humans stop zombies (not one already stopped).
			const bool bSelfZombie = ChaosImpactPartyTag::IsZombie(Self);
			if (ChaosImpactPartyTag::IsZombie(Candidate) == bSelfZombie || (!bSelfZombie && ChaosImpactPartyTag::IsStunned(Candidate)))
			{
				continue;
			}
		}
		else if (TagMatch && TagMatch->IsBombDodge())
		{
			// 爆弾ドッジ: holding it, anyone it can go to; otherwise only a holder is worth a hit (it burns their fuse).
			if (const AChaosImpactPartyBomb* Mine = ChaosImpactPartyTag::FindBombOf(Self))
			{
				if (!Mine->CanPassTo(Candidate, TagMatch->GetServerWorldTimeSeconds()) || ChaosImpactPartyTag::FindBombOf(Candidate))
				{
					continue;
				}
			}
			else if (!ChaosImpactPartyTag::FindBombOf(Candidate))
			{
				continue;
			}
		}
		float Score = -FVector::Dist2D(Location, Candidate->GetActorLocation()) / 900.0f;
		Score += (Candidate->GetMaxHealth() - Candidate->GetHealth()) * 0.35f;
		if (IsTeamPlay())
		{
			// チーム戦 (2026-11-23, the user: work together): the one a teammate is already after (two at once leave no way
			// to dodge both), and the one pressing a teammate who cannot answer (no ball, or one hit from going down).
			const float Teamwork = FMath::Lerp(0.6f, 1.0f, Skill);
			int32 Hunters = 0;
			for (TActorIterator<AChaosImpactCharacter> MateIt(GetWorld()); MateIt; ++MateIt)
			{
				const AChaosImpactCharacter* Mate = *MateIt;
				if (Mate == Self || Mate->IsEliminated() || !AChaosImpactGameState::AreTeammates(GetWorld(), Mate, Self))
				{
					continue;
				}
				const AChaosImpactCPUController* MateBrain = Cast<AChaosImpactCPUController>(Mate->GetController());
				Hunters += MateBrain && MateBrain->CurrentTarget.Get() == Candidate ? 1 : 0;
				if (Candidate->GetCarriedBallCount() > 0 && (Mate->GetCarriedBallCount() == 0 || Mate->GetHealth() <= 1.0f)
					&& FVector::Dist2D(Candidate->GetActorLocation(), Mate->GetActorLocation()) < 1000.0f)
				{
					Score += 0.55f * Teamwork;
				}
			}
			Score += FMath::Min(Hunters, 2) * 0.5f * Teamwork;
		}
		Score += Candidate->GetStamina() < 1.0f ? 0.45f : 0.0f;
		Score += Candidate->IsChargingThrow() ? 0.2f : 0.0f;
		Score += LineOfSightTo(Candidate) ? 0.5f : 0.0f;
		// Stick with the current target unless another is clearly better, and focus human players.
		Score += Candidate == CurrentTarget.Get() ? 0.6f : 0.0f;
		Score -= Cast<AChaosImpactCPUController>(Candidate->GetController()) ? 0.3f : 0.0f;
		// パーティルール: whoever wears the crown is the one to bring down; a player carrying many rubies is worth a hit.
		if (const AChaosImpactGameState* PartyMatch = GetWorld()->GetGameState<AChaosImpactGameState>(); PartyMatch && PartyMatch->Rules.IsParty())
		{
			const AChaosImpactCrown* Crown = PartyMatch->Rules.IsCrownKeep() ? AChaosImpactCrown::Get(GetWorld()) : nullptr;
			Score += Crown && Crown->GetHolder() == Candidate ? 3.0f : 0.0f;
			const AChaosImpactPlayerState* Carrier = PartyMatch->Rules.IsRubyRush() ? Candidate->GetPlayerState<AChaosImpactPlayerState>() : nullptr;
			Score += Carrier ? FMath::Min(Carrier->Points, 25) * 0.06f : 0.0f;
		}
		if (bPerfect)
		{
			// Whoever cannot dash away right now (or cannot move at all) is the one to hit.
			Score += Candidate->GetDashReadyInSeconds() > 0.5f ? 0.9f : 0.0f;
			Score += Candidate->IsIceFrozen() || Candidate->IsChargingNova() ? 1.5f : 0.0f;
			if (UsesMasterTactics())
			{
				// (The new play: stunned or stumbling after a tackle, or rooted steering a drive ball.)
				Score += GetHelplessSeconds(Candidate) > 0.2f || Candidate->IsDriving() ? 1.5f : 0.0f;
				// One hit from going down: the hit is a knockout too (its bonus point in a points match, one fewer left
				// standing in a survival one).
				Score += Candidate->GetHealth() <= 1.0f + KINDA_SMALL_NUMBER ? 0.8f : 0.0f;
				if (!bDuelBoss)
				{
					// Several about (複数人戦 / チーム戦): someone already under fire (their dash or their eyes are on that
					// ball: a throw landing just after is the one that gets through), and with a ball that covers ground
					// in hand, someone with others standing close.
					Score += GetUnderFireSeconds(Self, Candidate) >= 0.0f ? 1.1f : 0.0f;
					const EChaosImpactBallType Held = Self->GetCarriedBallCount() > 0 ? Self->GetCarriedBallType(0) : EChaosImpactBallType::Normal;
					if (Held == EChaosImpactBallType::Fire || Held == EChaosImpactBallType::Ice || Held == EChaosImpactBallType::Black
						|| Held == EChaosImpactBallType::Nova || Held == EChaosImpactBallType::Smoke || Held == EChaosImpactBallType::Snow)
					{
						int32 Beside = 0;
						for (TActorIterator<AChaosImpactCharacter> NearIt(GetWorld()); NearIt; ++NearIt)
						{
							Beside += *NearIt != Candidate && *NearIt != Self && !NearIt->IsEliminated()
								&& !AChaosImpactGameState::AreTeammates(GetWorld(), *NearIt, Self)
								&& FVector::Dist2D(NearIt->GetActorLocation(), Candidate->GetActorLocation()) < 380.0f ? 1 : 0;
						}
						Score += FMath::Min(Beside, 2) * 0.45f;
					}
				}
				if (IsTeamPlay())
				{
					// チーム戦, the new play: the whole team on one opponent (three throws inside a second leave no dash for
					// the third, and one fewer of them stands for a while). Whom: beside a player of its own team, whoever
					// that player is fighting; among CPUs, whoever the team's first CPU (its caller) is after, for everyone
					// near enough to join in.
					int32 Hunters = 0;
					bool bPlayersFight = false;
					const AChaosImpactCPUController* Caller = this;
					for (TActorIterator<AChaosImpactCharacter> MateIt(GetWorld()); MateIt; ++MateIt)
					{
						const AChaosImpactCharacter* Mate = *MateIt;
						if (Mate == Self || Mate->IsEliminated() || !AChaosImpactGameState::AreTeammates(GetWorld(), Mate, Self))
						{
							continue;
						}
						const AChaosImpactCPUController* MateBrain = Cast<AChaosImpactCPUController>(Mate->GetController());
						Hunters += MateBrain && MateBrain->CurrentTarget.Get() == Candidate ? 1 : 0;
						if (MateBrain && MateBrain->UsesMasterTactics() && MateBrain->GetUniqueID() < Caller->GetUniqueID())
						{
							Caller = MateBrain;
						}
						if (!MateBrain && FVector::Dist2D(Mate->GetActorLocation(), Candidate->GetActorLocation()) < 1000.0f)
						{
							// (A player of the team: the opponent nearest to them, roughly where they are aiming.)
							const FVector MateAim = Mate->GetActorForwardVector().GetSafeNormal2D();
							const FVector ToCandidate = (Candidate->GetActorLocation() - Mate->GetActorLocation()).GetSafeNormal2D();
							bPlayersFight |= FVector::DotProduct(MateAim, ToCandidate) > 0.5f;
						}
					}
					Score += FMath::Min(Hunters, 2) * 0.35f + (bPlayersFight ? 1.6f : 0.0f);
					if (Caller != this && Caller->CurrentTarget.Get() == Candidate
						&& FVector::Dist2D(Location, Candidate->GetActorLocation()) < 1700.0f)
					{
						Score += 2.0f;
					}
				}
				if (UsesHealBalls() && Candidate->GetHealth() < Candidate->GetMaxHealth() - KINDA_SMALL_NUMBER)
				{
					// バトルロイヤル: standing on a heal spot, they stand still for it (and are about to get a hit back).
					for (TActorIterator<AChaosImpactGadget> SpotIt(GetWorld()); SpotIt; ++SpotIt)
					{
						if (SpotIt->IsHeal() && !SpotIt->HasEnded()
							&& FVector::Dist2D(SpotIt->GetActorLocation(), Candidate->GetActorLocation()) < AChaosImpactGadget::HealRadius)
						{
							Score += 1.2f;
							break;
						}
					}
				}
			}
			// Whoever is ahead on points is the one to bring down (a lead is what lets a player hide).
			Score += FMath::Clamp(GetPoints(Candidate) - GetPoints(Self), 0, 4) * 0.9f;
		}
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = Candidate;
		}
	}
	return Best;
}

float AChaosImpactCPUController::FindShotArrival(const TArray<FVector>& Path, const float StepSeconds,
	const AChaosImpactCharacter* Target, const FVector& TargetVelocity, const float LaunchDelay) const
{
	const UCapsuleComponent* Capsule = Target->GetCapsuleComponent();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	// Slightly tighter than the real contact radius so near misses are not counted as hits.
	const float HitRadius = Capsule->GetScaledCapsuleRadius() + BallRadius * 0.6f;
	const FVector TargetLocation = Target->GetActorLocation();
	for (int32 Index = 0; Index < Path.Num(); ++Index)
	{
		const float T = Index * StepSeconds;
		const FVector Body = TargetLocation + TargetVelocity * (LaunchDelay + T);
		const FVector& Ball = Path[Index];
		if (FMath::Abs(Ball.Z - Body.Z) <= HalfHeight + 18.0f && FVector::Dist2D(Ball, Body) < HitRadius)
		{
			return T;
		}
	}
	return -1.0f;
}

AChaosImpactCPUController::FShotPlan AChaosImpactCPUController::PlanShot(
	const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target,
	const float ChargeAlpha, const bool bAllowBank) const
{
	FShotPlan Plan;
	if (!Self || !Target || !GetWorld())
	{
		return Plan;
	}
	const bool bArc = UsesArcFlightMode();
	const float Speed = Self->GetThrowSpeedForCharge(ChargeAlpha, bArc);
	const float Delay = Self->GetThrowReleaseDelay();
	const float SelfFeet = Self->GetActorLocation().Z
		- Self->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	FVector Origin = Self->GetActorLocation() + GetObservedVelocity(Self).GetSafeNormal2D()
		* FMath::Min(GetObservedVelocity(Self).Size2D(), 600.0f) * Delay;
	Origin.Z = SelfFeet + LearnedReleaseHeight;

	// Weaker CPUs lead a moving target only partly (LeadScale), so a runner often gets away.
	FVector TargetVelocity = GetObservedVelocity(Target) * LeadScale;
	TargetVelocity.Z = 0.0f;
	TargetVelocity = TargetVelocity.GetClampedToMaxSize(1200.0f);
	const FVector TargetLocation = Target->GetActorLocation();

	// Solve for the interception point: the target keeps moving during release and flight, and a player who
	// is turning or picking up speed is still changing that motion while the ball is in the air.
	// Only a target that is already running gets the acceleration term: on a standing player the smoothed
	// value is just noise, and leading by it throws the shot wide of someone who never moved.
	const FVector TargetAcceleration = TargetVelocity.Size2D() > 150.0f
		? (GetObservedAcceleration(Target) * LeadScale).GetClampedToMaxSize(2000.0f) : FVector::ZeroVector;
	FVector Predicted = TargetLocation;
	float Flight = FVector::Dist2D(Origin, Predicted) / Speed;
	for (int32 Iteration = 0; Iteration < 5; ++Iteration)
	{
		const float Ahead = Delay + Flight;
		const FVector Curve = (TargetAcceleration * (0.5f * Ahead * Ahead)).GetClampedToMaxSize(140.0f);
		Predicted = TargetLocation + TargetVelocity * Ahead + Curve;
		Flight = FVector::Dist2D(Origin, Predicted) / Speed;
	}
	const FVector Direction = (Predicted - Origin).GetSafeNormal2D()
		.RotateAngleAxis(ShotAimErrorDegrees, FVector::UpVector);

	TArray<FVector> Path;
	const float Horizon = FMath::Min(Flight + 0.4f, 1.6f);
	SimulateBallPath(Origin, Direction * Speed, bArc, Horizon, ShotStepSeconds, Self, Target, Path);
	float Arrival = FindShotArrival(Path, ShotStepSeconds, Target, TargetVelocity, Delay);
	if (Arrival >= 0.0f)
	{
		Plan.bValid = true;
		Plan.Direction = Direction;
	}
	else
	{
		// The straight-line solution can miss by a hair once the simulated flight bends or clips a corner.
		// Sweep a narrow fan around it rather than giving up and walking closer.
		static constexpr float TrimDegrees[] = {1.5f, -1.5f, 3.0f, -3.0f, 5.0f, -5.0f, 8.0f, -8.0f};
		for (const float Trim : TrimDegrees)
		{
			const FVector Trimmed = Direction.RotateAngleAxis(Trim, FVector::UpVector);
			SimulateBallPath(Origin, Trimmed * Speed, bArc, Horizon, ShotStepSeconds, Self, Target, Path);
			const float TrimmedArrival = FindShotArrival(Path, ShotStepSeconds, Target, TargetVelocity, Delay);
			if (TrimmedArrival >= 0.0f)
			{
				Arrival = TrimmedArrival;
				Plan.bValid = true;
				Plan.Direction = Trimmed;
				break;
			}
		}
	}
	if (!Plan.bValid && bAllowBank)
	{
		// Search reflections off nearby walls when the direct line is blocked or out of reach.
		float BestArrival = TNumericLimits<float>::Max();
		for (int32 Candidate = -11; Candidate <= 11; ++Candidate)
		{
			if (Candidate == 0)
			{
				continue;
			}
			const FVector BankDirection = Direction.RotateAngleAxis(Candidate * 7.5f, FVector::UpVector);
			SimulateBallPath(Origin, BankDirection * Speed, bArc, 1.4f, ShotStepSeconds * 1.5f,
				Self, Target, Path);
			const float BankArrival = FindShotArrival(Path, ShotStepSeconds * 1.5f, Target, TargetVelocity, Delay);
			if (BankArrival >= 0.0f && BankArrival < BestArrival)
			{
				BestArrival = BankArrival;
				Plan.bValid = true;
				Plan.bBankShot = true;
				Plan.Direction = BankDirection;
			}
		}
		Arrival = BestArrival;
	}
	if (!Plan.bValid)
	{
		return Plan;
	}
	// Never throw through a teammate: the ball would stop on them and the shot is wasted.
	SimulateBallPath(Origin, Plan.Direction * Speed, bArc, FMath::Min(Arrival + 0.05f, 1.6f),
		ShotStepSeconds, Self, Target, Path);
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		const AChaosImpactCharacter* Mate = *It;
		if (Mate == Self || Mate == Target || Mate->IsEliminated()
			|| !AChaosImpactGameState::AreTeammates(GetWorld(), Mate, Self))
		{
			continue;
		}
		const float BlockRadius = Mate->GetCapsuleComponent()->GetScaledCapsuleRadius() + BallRadius;
		for (const FVector& Point : Path)
		{
			if (FVector::Dist2D(Point, Mate->GetActorLocation()) < BlockRadius
				&& FMath::Abs(Point.Z - Mate->GetActorLocation().Z)
					<= Mate->GetCapsuleComponent()->GetScaledCapsuleHalfHeight())
			{
				Plan.bValid = false;
				return Plan;
			}
		}
	}
	Plan.ArrivalSeconds = Delay + Arrival;

	// Shot quality: how little time the target has compared with a human reaction and sidestep.
	const UCapsuleComponent* TargetCapsule = Target->GetCapsuleComponent();
	const float TargetWalk = FMath::Max(Target->GetCharacterMovement()->MaxWalkSpeed, 1.0f);
	const float SidestepSeconds = (TargetCapsule->GetScaledCapsuleRadius() + BallRadius + 12.0f) / TargetWalk;
	float Quality = FMath::Clamp(
		(OpponentReactionSeconds + SidestepSeconds + 0.08f - Plan.ArrivalSeconds) / 0.35f, 0.0f, 1.0f);
	Quality += Target->GetStamina() < 1.0f ? 0.25f : 0.0f;
	Quality += Target->GetCharacterMovement()->IsFalling() ? 0.35f : 0.0f;
	Quality += Target->IsDashing() ? 0.2f : 0.0f;
	Quality += Plan.bBankShot ? 0.15f : 0.0f;
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Plan.Direction);
	if (GetFreeTravel(TargetLocation, Side, 160.0f, Target) < 110.0f
		&& GetFreeTravel(TargetLocation, -Side, 160.0f, Target) < 110.0f)
	{
		// Cornered or in a corridor: sidestepping is not an option.
		Quality += 0.3f;
	}
	Plan.Quality = Quality;
	return Plan;
}

float AChaosImpactCPUController::ChooseDesiredCharge(
	const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target) const
{
	const bool bArc = UsesArcFlightMode();
	const float MinSpeed = Self->GetThrowSpeedForCharge(0.0f, bArc);
	const float MaxSpeed = Self->GetThrowSpeedForCharge(1.0f, bArc);
	const auto AlphaForSpeed = [MinSpeed, MaxSpeed](const float Speed)
	{
		return (Speed - MinSpeed) / FMath::Max(MaxSpeed - MinSpeed, 1.0f);
	};
	const float Distance = FVector::Dist2D(Self->GetActorLocation(), Target->GetActorLocation());
	// Aim for a flight short enough that a reacting human cannot sidestep in time.
	float Desired = AlphaForSpeed(Distance / 0.3f);
	if (bArc)
	{
		Desired = FMath::Max(Desired, AlphaForSpeed((Distance - 40.0f) / GetArcFlightLimitSeconds()) + 0.08f);
	}
	if (Target->GetStamina() < 1.0f || Target->GetCharacterMovement()->IsFalling())
	{
		// They cannot dash away, so a quicker release matters more than ball speed.
		Desired *= 0.8f;
	}
	return FMath::Clamp(Desired, 0.12f, 1.0f);
}

void AChaosImpactCPUController::UpdateOffense(
	AChaosImpactCharacter* Self, AChaosImpactCharacter* Target, const float Now)
{
	const int32 Balls = Self->GetCarriedBallCount();
	bMasterSnowGrow = false;
	bMasterSnowRush = false;
	bMasterSnowSpin = false;
	bMasterCareful = false;
	if (UsesMasterTactics() && UsesHealBalls())
	{
		// (Keeping out of it only pays while others are fighting each other: two or more opposing sides still standing.
		// Measured 2026-12-02: against ONE other team it only handed them the first move, and the team was wiped out. Then
		// it is a team battle, played together.)
		const AChaosImpactGameState* Royale = GetWorld()->GetGameState<AChaosImpactGameState>();
		const bool bTeams = Royale && Royale->Rules.IsTeamBattle();
		TSet<int32> Sides;
		int32 Standing = 0;
		for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
		{
			if (*It == Self || It->IsEliminated() || (Royale && Royale->IsRoyaleEliminated(It->GetPlayerState()))
				|| AChaosImpactGameState::AreTeammates(GetWorld(), *It, Self))
			{
				continue;
			}
			const AChaosImpactPlayerState* Member = It->GetPlayerState<AChaosImpactPlayerState>();
			Sides.Add(bTeams && Member ? Member->TeamIndex : 1000 + Standing);
			++Standing;
		}
		bMasterCareful = Sides.Num() >= 2;
	}
	bMasterIdleBall = false;
	UpdateFusion(Self, Now);
	if (Balls > 0 && TryThrowCaptive(Self, Target, Now))
	{
		return;
	}
	if (Balls > 0 && Self->GetCarriedBallType(0) == EChaosImpactBallType::Heal)
	{
		// The heal ball is never thrown at anyone: UpdateRoyaleHealing sets it down (or puts it behind the other ball).
		if (Self->IsChargingThrow() && !bPlacingHeal && !bGivingHeal)
		{
			Self->CancelChargingThrow();
		}
		return;
	}
	if (!Target || Balls <= 0)
	{
		if (Self->IsChargingThrow())
		{
			Self->CancelChargingThrow();
		}
		return;
	}
	if (bPerfect)
	{
		UpdateOffensePerfect(Self, Target, Now);
		return;
	}
	const bool bBankSearch = Skill >= 0.45f && Now >= NextBankSearchAt;
	// 爆弾ドッジ: holding the bomb, a throw is the only way to be rid of it: thrown from further off and with less care,
	// the more so as its fuse burns down (a miss only lands it in its circle).
	const AChaosImpactGameState* BombMatch = GetWorld()->GetGameState<AChaosImpactGameState>();
	const AChaosImpactPartyBomb* HeldBomb = BombMatch && BombMatch->IsBombDodge() ? ChaosImpactPartyTag::FindBombOf(Self) : nullptr;
	const float BombThrowRange = !HeldBomb ? 900.0f : HeldBomb->GetFuseLeft() < 6.0f ? 2600.0f : 1600.0f;

	if (Self->GetCarriedBallType(0) == EChaosImpactBallType::Nova)
	{
		// A nova: charged rooted to the spot (a weak CPU lets go early), aimed straight at the target (its blast is
		// wide), and let go.
		const FVector ToTarget = Target->GetActorLocation() - Self->GetActorLocation();
		if (!Self->IsChargingThrow())
		{
			if (Now >= NextThrowAt && !Self->IsDashing() && !Self->IsThrowReleasePending() && ToTarget.Size2D() < 3200.0f)
			{
				Self->BeginThrowInput();
			}
			return;
		}
		Self->SetAIAimDirection(ShakeAim(ToTarget.GetSafeNormal2D()));
		if (Self->GetThrowChargeAlpha() >= (Skill < 0.3f ? 0.6f : 1.0f))
		{
			Self->EndThrowInput();
			NextThrowAt = Now + FMath::Lerp(1.2f, 0.6f, Skill) * ThrowDelayScale;
		}
		return;
	}

	if (!Self->IsChargingThrow())
	{
		if (Now < NextThrowAt || Self->IsDashing() || Self->IsThrowReleasePending())
		{
			return;
		}
		DesiredChargeAlpha = ChooseDesiredCharge(Self, Target);
		ShotAimErrorDegrees = FMath::FRandRange(-1.0f, 1.0f) * FMath::Lerp(7.0f, 0.15f, Skill);
		ReleaseShakeThisThrow = FMath::FRandRange(-1.0f, 1.0f) * ReleaseShakeDegrees
			// Throwing blind into the smoke.
			+ (Self->IsBlinded() ? FMath::FRandRange(-25.0f, 25.0f) : 0.0f);
		const FShotPlan Preview = PlanShot(Self, Target, DesiredChargeAlpha, bBankSearch);
		if (bBankSearch)
		{
			NextBankSearchAt = Now + 0.3f;
		}
		const float Distance = FVector::Dist2D(Self->GetActorLocation(), Target->GetActorLocation());
		if (Preview.bValid || Distance < BombThrowRange)
		{
			Self->BeginThrowInput();
			if (Self->IsChargingThrow())
			{
				ChargeStartedAt = Now;
				LastValidShotAt = Now;
				if (Preview.bValid)
				{
					Self->SetAIAimDirection(ShakeAim(Preview.Direction));
				}
			}
		}
		return;
	}

	// While charging, keep re-solving for the speed the ball would have if released now, so the
	// aim stays correct as the target moves and as the charge (and therefore flight time) grows.
	const float Alpha = Self->GetThrowChargeAlpha();
#if PLATFORM_ANDROID || PLATFORM_IOS
	// スマホ版: re-solved every other frame (each solve flies the ball's path through the stage: seven CPUs doing so
	// every frame cost a phone's game thread more than anything else of theirs). A bank search is always solved.
	if (bBankSearch || ChargingPlanTarget.Get() != Target || Now - ChargingPlanAt >= 0.03f || Now < ChargingPlanAt)
	{
		ChargingPlan = PlanShot(Self, Target, Alpha, bBankSearch);
		ChargingPlanTarget = Target;
		ChargingPlanAt = Now;
	}
	const FShotPlan Plan = ChargingPlan;
#else
	const FShotPlan Plan = PlanShot(Self, Target, Alpha, bBankSearch);
#endif
	if (bBankSearch)
	{
		NextBankSearchAt = Now + 0.2f;
	}
	if (Plan.bValid)
	{
		LastValidShotAt = Now;
		Self->SetAIAimDirection(ShakeAim(Plan.Direction));
	}

	const float Held = Now - ChargeStartedAt;
	const float Patience = FMath::Clamp(
		(Held - Self->GetMaxChargeSeconds() * DesiredChargeAlpha) / 1.2f, 0.0f, 1.0f);
	const float RequiredQuality = FMath::Lerp(0.55f, 0.05f, Patience) * (HeldBomb ? 0.35f : 1.0f);
	const bool bChargeReady = Alpha + 0.001f >= DesiredChargeAlpha || Alpha >= 0.999f;
	// A dashing or airborne target is committed to its path; punish it immediately.
	const bool bPunish = (Target->IsDashing() || Target->GetCharacterMovement()->IsFalling()) && Alpha >= 0.2f;
	if (Plan.bValid && ((bChargeReady && Plan.Quality >= RequiredQuality) || bPunish))
	{
		Self->EndThrowInput();
		// With a second ball, follow up quickly to catch the dodge of the first.
		NextThrowAt = Now + (Balls > 1 ? FMath::Lerp(0.6f, 0.26f, Skill) : FMath::Lerp(0.9f, 0.45f, Skill)) * ThrowDelayScale;
		return;
	}
	if (HeldBomb && bChargeReady && FVector::Dist2D(Self->GetActorLocation(), Target->GetActorLocation()) < BombThrowRange)
	{
		// No clean line: straight at them all the same (the ball homes; a miss only lands the bomb in its circle).
		Self->SetAIAimDirection(ShakeAim((Target->GetActorLocation() + Target->GetVelocity() * 0.25f - Self->GetActorLocation()).GetSafeNormal2D()));
		Self->EndThrowInput();
		NextThrowAt = Now + FMath::Lerp(0.9f, 0.45f, Skill) * ThrowDelayScale;
		return;
	}
	if (Alpha >= 0.999f && Now - LastValidShotAt > 1.1f)
	{
		Self->CancelChargingThrow();
		NextThrowAt = Now + 0.25f;
	}
}

// ---------------------------------------------------------------------------------------------
// Positioning and ball economy

AChaosImpactBall* AChaosImpactCPUController::SelectPickup(const AChaosImpactCharacter* Self) const
{
	// ゾンビドッジ: a zombie's ball comes to its hand by itself.
	if (ChaosImpactPartyTag::IsZombie(Self))
	{
		return nullptr;
	}
	FCpuPartTimer PartTimer(8);
	AChaosImpactBall* Best = nullptr;
	float BestScore = TNumericLimits<float>::Max();
	const FVector Location = Self->GetActorLocation();
	// (A closing area: a ball lying outside it is nobody's to fetch.)
	const AChaosImpactSuddenDeathZone* Area = FindArea(Location);
	const float AreaRadius = Area ? Area->GetRadius() : 0.0f;
	const FVector AreaMiddle = Area ? Area->GetCenterFor(AreaRadius) : FVector::ZeroVector;
	for (TActorIterator<AChaosImpactBall> BallIt(GetWorld()); BallIt; ++BallIt)
	{
		AChaosImpactBall* Ball = *BallIt;
		// The heal ball: only in a バトルロイヤル (solo CPUs leave it to the player), only when hurt and without one already.
		const bool bHealBall = Ball->GetBallType() == EChaosImpactBallType::Heal;
		if (!Ball->IsPickup() || (bHealBall && !WantsHealBall(Self)))
		{
			continue;
		}
		if (const AChaosImpactBuddyBall* Buddy = Cast<AChaosImpactBuddyBall>(Ball);
			Buddy && !Buddy->CanBeCollectedBy(Self))
		{
			continue;
		}
		const FVector BallLocation = Ball->GetActorLocation();
		if (Area && FVector::Dist2D(BallLocation, AreaMiddle) > AreaRadius - 70.0f)
		{
			continue;
		}
		const float MyDistance = FVector::Dist2D(Location, BallLocation);
		float Score = MyDistance + (Ball->IsPickupAvailable() ? 0.0f : 150.0f);
		// (Not into burning ground or a black hole for it, at any strength.)
		Score += bPerfect ? 0.0f : GetHazardAt(Self, BallLocation) * 500.0f;
		if (bPerfect)
		{
			// The better the ball, the further it is worth going; never into burning ground or a black hole. Hunting,
			// any ball near at hand and on the way to the runner beats a better one across the stage.
			Score -= (bHunting ? GetHuntPickupValue(Ball->GetBallType()) * 220.0f : GetPickupValue(Ball->GetBallType()) * 320.0f);
			Score += GetHazardAt(Self, BallLocation) * 900.0f;
			if (bHunting && CurrentTarget.IsValid())
			{
				const FVector ToTarget = (CurrentTarget->GetActorLocation() - Location).GetSafeNormal2D();
				Score -= static_cast<float>(FVector::DotProduct((BallLocation - Location).GetSafeNormal2D(), ToTarget)) * 350.0f;
			}
		}
		if (bHealBall)
		{
			// The more hurt, the further it is worth going for (one hit from going down: across the field).
			const float Missing = Self->GetMaxHealth() - Self->GetHealth();
			Score -= 350.0f + Missing * 220.0f + (Self->GetHealth() <= 1.0f + KINDA_SMALL_NUMBER ? 600.0f : 0.0f);
			if (UsesMasterTactics() && Missing > 0.5f)
			{
				// The new play, hurt: a hit back is worth more than any ball to throw (one life).
				Score -= 700.0f + Missing * 250.0f;
			}
		}
		for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
		{
			if (*It == Self || It->IsEliminated())
			{
				continue;
			}
			const float TheirDistance = FVector::Dist2D(It->GetActorLocation(), BallLocation);
			if (AChaosImpactGameState::AreTeammates(GetWorld(), *It, Self))
			{
				// チーム戦: a teammate nearer to it who still has room takes it (unless this one has none at all and they do).
				if (TheirDistance + 60.0f < MyDistance && It->GetCarriedBallCount() < It->GetMaximumCarriedBalls()
					&& !(Self->GetCarriedBallCount() == 0 && It->GetCarriedBallCount() > 0))
				{
					Score += 500.0f;
				}
				continue;
			}
			// Skip races we will lose, and balls guarded by an armed opponent.
			if (TheirDistance < MyDistance)
			{
				Score += (MyDistance - TheirDistance) * 0.8f;
			}
			if (It->GetCarriedBallCount() > 0 && TheirDistance < 900.0f)
			{
				// (The new play: armed itself, a ball someone armed stands near is still a ball; with nothing in hand it
				// minds them less than it did: it must have one, and their throw can be got out of.)
				Score += (900.0f - TheirDistance) / 900.0f * (!UsesMasterTactics() ? 600.0f : CountThrowableBalls(Self) > 0 ? 0.0f : 260.0f);
			}
		}
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Ball;
		}
	}
	return Best;
}

bool AChaosImpactCPUController::TryCollectNearbyBall(AChaosImpactCharacter* Self, const float Now)
{
	if (Self->GetCarriedBallCount() >= Self->GetMaximumCarriedBalls())
	{
		return false;
	}
	const FVector Location = Self->GetActorLocation();
	for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
	{
		AChaosImpactBall* Ball = *It;
		if (AChaosImpactBuddyBall* Buddy = Cast<AChaosImpactBuddyBall>(Ball))
		{
			if (FVector::Dist2D(Ball->GetActorLocation(), Location) <= PickupReach && Buddy->ConsumePickup(Self))
			{
				NextThrowAt = FMath::Max(NextThrowAt, Now + (bPerfect ? 0.0f : FMath::Lerp(0.45f, 0.12f, Skill) * ThrowDelayScale));
				return true;
			}
			continue;
		}
		// (A heal ball: picked up only when it is wanted, or walked over while armed so no opponent gets it.)
		if (Ball->GetBallType() == EChaosImpactBallType::Heal && !WantsHealBall(Self)
			&& !(UsesHealBalls() && CountThrowableBalls(Self) > 0 && !HoldsHealBall(Self)))
		{
			continue;
		}
		if (Ball->IsPickupAvailable() && FVector::Dist2D(Ball->GetActorLocation(), Location) <= PickupReach
			&& Self->TryPickupBall(Ball))
		{
			Ball->Destroy();
			NextThrowAt = FMath::Max(NextThrowAt, Now + (bPerfect ? 0.0f : FMath::Lerp(0.45f, 0.12f, Skill) * ThrowDelayScale));
			return true;
		}
	}
	return false;
}

void AChaosImpactCPUController::UpdatePositioning(
	AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target, const float Now)
{
	const FVector Location = Self->GetActorLocation();
	const int32 Balls = Self->GetCarriedBallCount();
	FVector Desired = FVector::ZeroVector;
	float Scale = 0.95f;

	AChaosImpactBall* Pickup = Balls < Self->GetMaximumCarriedBalls() ? SelectPickup(Self) : nullptr;
	const float PickupDistance = Pickup ? FVector::Dist2D(Pickup->GetActorLocation(), Location) : 0.0f;
	const float TargetDistance = Target ? FVector::Dist2D(Target->GetActorLocation(), Location) : 0.0f;
	if (const auto* Mate = BallFormMate.Get(); Mate && Now >= NextBallFormAt)
	{
		const FVector Offset = Mate->GetActorLocation() - Location;
		DesiredMoveDirection = SteerAroundObstacles(Location, Offset.GetSafeNormal2D(), Now);
		DesiredMoveScale = FMath::Clamp((static_cast<float>(Offset.Size2D()) - 95.f) / 130.f, 0.f, .85f);
		bSnowMashing = false;
		return;
	}
	if (const auto* CloseEnemy = TackleTarget.Get(); CloseEnemy && Now >= NextTackleAt)
	{
		// During the short reaction window, do not immediately back out to throwing range.
		// Take a measured step in, giving the opponent time to escape rather than input-reading a rush.
		const FVector Offset = CloseEnemy->GetActorLocation() - Location;
		DesiredMoveDirection = SteerAroundObstacles(Location, Offset.GetSafeNormal2D(), Now);
		DesiredMoveScale = FMath::Clamp((static_cast<float>(Offset.Size2D()) - 140.f) / 140.f, 0.f, .55f);
		bSnowMashing = false;
		return;
	}
	// Always hold a ball; take a second one when it is close and nobody is pressing.
	const bool bGoForPickup = Pickup && (CountThrowableBalls(Self) == 0
		// (A heal ball is only chosen when it is wanted: fetched.)
		|| (Pickup->GetBallType() == EChaosImpactBallType::Heal && (!UsesMasterTactics() || PickupDistance < 900.0f
			|| Self->GetHealth() < Self->GetMaxHealth() - KINDA_SMALL_NUMBER))
		|| (PickupDistance < 420.0f && (!Target || TargetDistance > 700.0f) && !Self->IsChargingThrow())
		// Hunting: a second ball near at hand is fetched first (the first throw takes their dash, the second lands).
		|| (bPerfect && bHunting && Balls == 1 && PickupDistance < 900.0f && (!Target || TargetDistance > 800.0f))
		// The new play: the ball in hand is no use just now (see bMasterIdleBall): another is fetched.
		|| (UsesMasterTactics() && bMasterIdleBall && !Self->IsChargingThrow())
		// A second ball is what makes a throw pay (the first takes their dash, the second lands): fetched whenever it is
		// near and they are not right on top of it.
		|| (UsesMasterTactics() && Balls == 1 && PickupDistance < 750.0f && !bMasterSnowRush
			&& (!Target || TargetDistance > 450.0f || Target->GetCarriedBallCount() == 0)));

	if (bPerfect)
	{
		// A snowball in hand and nobody close enough to punish standing still: roll it up on the spot.
		const bool bSnowToGrow = Balls > 0 && Self->GetCarriedBallType(0) == EChaosImpactBallType::Snow && Self->GetSnowGrowth(0) < 0.95f;
		bSnowMashing = bSnowToGrow && (!Target || TargetDistance > 650.0f || Target->GetCarriedBallCount() == 0)
			&& CountArmedThreats(Self) <= 1 && GetHazardAt(Self, Location) < 1.0f;
		if (UsesMasterTactics())
		{
			// The new play rolls it up wherever it is (a ball coming is still got out of the way of), see UpdateMasterSnow.
			bSnowMashing = bMasterSnowGrow && Balls > 0 && Self->GetCarriedBallType(0) == EChaosImpactBallType::Snow
				&& GetHazardAt(Self, Location) < 1.0f && !MasterSnowHeading.IsNearlyZero();
			SnowMashAxis = MasterSnowHeading;
			if (bMasterSnowRush && Target && Balls > 0 && Self->GetCarriedBallType(0) == EChaosImpactBallType::Snow)
			{
				// Rolling it at them: straight for where they will be, nothing else.
				FVector Rush = RouteToward(Self, PredictTargetAt(Target, FMath::Clamp(TargetDistance / 900.0f, 0.05f, 0.5f)), Now);
				Rush = ChooseSafeDirection(Self, Rush.IsNearlyZero() ? MasterSnowHeading : Rush);
				DesiredMoveDirection = Rush;
				DesiredMoveScale = 1.0f;
				TryTraverseObstacle(Self, DesiredMoveDirection, Now);
				return;
			}
		}
		else if (bSnowMashing)
		{
			// Across the line to the target, so the waggle never walks it nearer or further.
			const FVector Toward = Target ? (Target->GetActorLocation() - Location).GetSafeNormal2D() : Self->GetActorForwardVector();
			SnowMashAxis = FVector::CrossProduct(FVector::UpVector, Toward).GetSafeNormal2D();
			if (!IsPathClear(Location, SnowMashAxis, 120.0f) || !IsPathClear(Location, -SnowMashAxis, 120.0f))
			{
				SnowMashAxis = Toward;
			}
		}
	}
	bPickupGoal = bGoForPickup;
	if (bGoForPickup)
	{
		PickupGoal = Pickup->GetActorLocation();
		const float LeadSeconds = FMath::Clamp(PickupDistance / 1800.0f, 0.05f, 0.28f);
		const FVector PredictedPickup = Pickup->GetActorLocation() + Pickup->GetBallVelocity() * LeadSeconds;
		Desired = bPerfect ? RouteToward(Self, PredictedPickup, Now) : (PredictedPickup - Location).GetSafeNormal2D();
		Scale = FMath::Clamp(PickupDistance / 260.0f, 0.38f, 1.0f);
	}
	else if (Target)
	{
		const FVector TowardTarget = (Target->GetActorLocation() - Location).GetSafeNormal2D();
		const bool bArc = UsesArcFlightMode();
		const bool bTargetArmed = Target->GetCarriedBallCount() > 0;
		float Ideal = bArc
			? FMath::Clamp(Self->GetThrowSpeedForCharge(1.0f, true) * GetArcFlightLimitSeconds() * 0.55f, 600.0f, 1050.0f)
			: 900.0f;
		if (Balls == 0)
		{
			// Unarmed with no reachable ball: stay out of reach.
			Ideal = bTargetArmed ? 1400.0f : 1000.0f;
		}
		else if (!bTargetArmed)
		{
			// Press an unarmed opponent: short range leaves no time to react.
			Ideal *= 0.72f;
		}
		// バトルロイヤル (2026-11-25, the user: staying alive should be hard): a hurt CPU keeps further off an armed opponent
		// (only one life: it fights from range until it has healed).
		const bool bRoyale = UsesHealBalls();
		if (Self->GetHealth() <= (bRoyale ? 2.0f : 1.0f) && bTargetArmed)
		{
			Ideal *= bRoyale ? 1.4f : 1.25f;
		}
		if (bPerfect)
		{
			// Armed: in close, where a throw arrives before anyone can walk out of it (their throws are read in the
			// hand, so near is safe enough), a little further off when several could throw at once; holding a
			// nova, far enough off that nobody can punish its charge. Unarmed with them armed: out of reach.
			const int32 Threatening = CountArmedThreats(Self);
			Ideal = Balls == 0 ? (bTargetArmed ? 1300.0f : 900.0f)
				: Self->GetCarriedBallType(0) == EChaosImpactBallType::Nova ? 1900.0f
				: Threatening >= 3 ? 950.0f : Threatening >= 2 ? 700.0f : 360.0f;
			if (UsesMasterTactics() && Balls > 0 && Threatening < 2 && Self->GetCarriedBallType(0) != EChaosImpactBallType::Nova)
			{
				// The new play, armed: inside a tackle's reach only when its own tackle is ready to take their ball first
				// (or they have none to lose and a tackle of theirs would only leave them stumbling); else just outside it.
				const UChaosImpactTackleComponent* Mine = Self->GetTackle();
				const bool bCanTackle = Mine && Mine->CanStart() && Now >= NextTackleAt && Self->GetStamina() >= Mine->StaminaCost + 1.65f;
				// (Walking in for a tackle is a duel's play: with several about it only stands nearer everyone's throws.)
				Ideal = bDuelBoss ? (bTargetArmed ? (bCanTackle ? 250.0f : 400.0f) : 330.0f) : 360.0f;
			}
			if (UsesMasterTactics() && UsesHealBalls())
			{
				// バトルロイヤル (one life): with a heal ball to set down, room first; two hits from going down, from where
				// a throw can still be walked out of.
				// (Several still standing: who is hit least is who is left at the end. Out of reach of anyone armed, unless
				// they cannot answer right now: no dash, cannot move, or one hit from going down.)
				if (bMasterCareful && Balls > 0 && bTargetArmed && Target->GetDashReadyInSeconds() < 0.3f && GetHelplessSeconds(Target) < 0.15f
					&& Target->GetHealth() > 1.0f + KINDA_SMALL_NUMBER)
				{
					Ideal = FMath::Max(Ideal, 850.0f);
				}
				if (bMasterWantsSpace)
				{
					Ideal = 1500.0f;
				}
				else if (Self->GetHealth() <= 2.0f && bTargetArmed)
				{
					Ideal = FMath::Max(Ideal, 750.0f);
				}
			}
			if (UsesMasterTactics() && bTargetArmed && (Self->GetDashReadyInSeconds() > 0.15f || Self->GetStamina() < 1.0f))
			{
				// No dash to get out of the way with just now: not beside someone with a ball in hand.
				Ideal = FMath::Max(Ideal, 750.0f);
			}
		}
		float Radial = FMath::Clamp((TargetDistance - Ideal) / 320.0f, -1.0f, 1.0f);
		const bool bHasSight = LineOfSightTo(Target);
		if (!bHasSight && Balls > 0)
		{
			// Walk around cover to open an angle.
			Radial = FMath::Max(Radial, 0.35f);
		}

		// Irregular strafing makes the CPU hard to lead.
		if (Now >= NextStrafeChangeAt)
		{
			StrafeSign *= -1.0f;
			NextStrafeChangeAt = Now + FMath::FRandRange(0.7f, 1.9f);
		}
		FVector Strafe = FVector::CrossProduct(FVector::UpVector, TowardTarget) * StrafeSign;
		if (!IsPathClear(Location, Strafe, 260.0f))
		{
			StrafeSign *= -1.0f;
			Strafe *= -1.0f;
			NextStrafeChangeAt = Now + 0.8f;
		}
		// チーム戦: a teammate already on the same side of them: round to another side (throws from two ways at once
		// cannot both be stepped out of), the way away from the teammate.
		if (const AChaosImpactCharacter* Mate = Balls > 0 ? FindFlankMate(Self, Target) : nullptr)
		{
			const FVector TargetAt = Target->GetActorLocation();
			const FVector FromTarget = (Location - TargetAt).GetSafeNormal2D();
			const FVector MateFromTarget = (Mate->GetActorLocation() - TargetAt).GetSafeNormal2D();
			if (FVector::DotProduct(FromTarget, MateFromTarget) > 0.08f)
			{
				FVector Round = FVector::CrossProduct(FVector::UpVector, FromTarget);
				Round *= FVector::DotProduct(Round, MateFromTarget) > 0.0f ? -1.0f : 1.0f;
				if (IsPathClear(Location, Round, 220.0f))
				{
					Strafe = Round * 1.5f;
					StrafeSign = FVector::DotProduct(FVector::CrossProduct(FVector::UpVector, TowardTarget), Round) >= 0.0f ? 1.0f : -1.0f;
					NextStrafeChangeAt = Now + 0.7f;
				}
			}
		}
		Desired = (TowardTarget * Radial + Strafe * (bHasSight ? 0.9f : 1.2f)).GetSafeNormal2D();
		if (bPerfect && !(UsesMasterTactics() && (bMasterWantsSpace || bMasterCareful)) && UpdateHunting(Self, Target, Now))
		{
			// Hunting: to where they would run, on the open side of them, so every way out leads to a wall. Close
			// in at full speed (no strafing), and with a dash when far (one dash always kept back for dodging).
			const FVector TargetAt = Target->GetActorLocation();
			FVector TargetVelocity = GetObservedVelocity(Target);
			TargetVelocity.Z = 0.0f;
			const FVector Escape = TargetVelocity.Size2D() > 150.0f ? TargetVelocity.GetSafeNormal2D() : (TargetAt - Location).GetSafeNormal2D();
			const AChaosImpactGameState* Match = GetWorld()->GetGameState<AChaosImpactGameState>();
			const FVector Center = Match && Match->bVersusMatch ? FVector(Match->StageCenter) : HomeLocation;
			const FVector ToCenter = (Center - TargetAt).GetSafeNormal2D();
			const float Lead = FMath::Clamp(TargetDistance * 0.5f, 150.0f, 700.0f);
			const FVector CutOff = TargetAt + Escape * Lead
				+ ToCenter * FMath::Min(350.0f, static_cast<float>(FVector::Dist2D(Center, TargetAt)));
			if (TargetDistance > 550.0f)
			{
				Desired = RouteToward(Self, CutOff, Now);
				Scale = 1.0f;
				if (TargetDistance > 1200.0f && Now >= NextHuntDashAt && Self->CanDashNow() && !Self->IsChargingNova()
					&& Self->GetStamina() >= (bDuelBoss ? DuelHuntDashStamina : HuntDashStaminaReserve) && CountArmedThreats(Self) == 0
					&& GetFreeTravel(Location, Desired, 700.0f) > Self->GetDashDistance() * 0.9f
					&& GetHazardAt(Self, Location + Desired * Self->GetDashDistance()) < 1.0f)
				{
					Self->RequestAIDash(Desired);
					NextHuntDashAt = Now + 1.4f;
				}
			}
		}
		if (bDuelBoss && Balls > 0 && !bTargetArmed)
		{
			// A duel, and they have nothing to throw: stand over the ball they would go for, between it and them. To
			// get it they must come in close, where a throw arrives before they can walk out of it.
			const FVector TargetAt = Target->GetActorLocation();
			const AChaosImpactBall* Prize = nullptr;
			float PrizeDistance = DuelGuardBallRange;
			for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
			{
				const float Distance = static_cast<float>(FVector::Dist2D(It->GetActorLocation(), TargetAt));
				if (Distance < PrizeDistance && It->IsPickup() && It->IsPickupAvailable())
				{
					Prize = *It;
					PrizeDistance = Distance;
				}
			}
			if (Prize)
			{
				const FVector Guard = Prize->GetActorLocation()
					+ (TargetAt - Prize->GetActorLocation()).GetSafeNormal2D() * FMath::Min(260.0f, PrizeDistance * 0.45f);
				if (FVector::Dist2D(Location, Guard) > 120.0f)
				{
					Desired = RouteToward(Self, Guard, Now);
					Scale = 1.0f;
				}
				else
				{
					Desired = FVector::ZeroVector;
				}
			}
		}
		if (bPerfect && Balls > 0)
		{
			// A wall between: not shuffling in front of it, but straight to somewhere with a clear shot.
			if (!HasClearShotFrom(Location, Self, Target))
			{
				const bool bReached = !VantagePoint.IsZero() && FVector::Dist2D(Location, VantagePoint) < 90.0f;
				if (VantagePoint.IsZero() || Now >= VantageUntil || bReached || !HasClearShotFrom(VantagePoint, Self, Target))
				{
					FVector Found;
					VantagePoint = FindVantagePoint(Self, Target, Ideal, Found) ? Found : FVector::ZeroVector;
					VantageUntil = Now + 1.2f;
				}
				if (!VantagePoint.IsZero())
				{
					Desired = RouteToward(Self, VantagePoint, Now);
					Scale = 1.0f;
				}
			}
			else
			{
				VantagePoint = FVector::ZeroVector;
			}
		}
	}
	else if (FVector::Dist2D(Location, HomeLocation) > 250.0f)
	{
		Desired = (HomeLocation - Location).GetSafeNormal2D();
		Scale = 0.6f;
	}

	if (UsesMasterTactics() && IsTeamPlay() && !bGoForPickup && (!Target || TargetDistance > 1000.0f))
	{
		// チーム戦, the new play: nobody to fight within reach and the team elsewhere: back to the nearest teammate (a
		// volley needs two within a throw of the same opponent; alone it is only outnumbered).
		const AChaosImpactCharacter* Nearest = nullptr;
		float NearestDistance = TNumericLimits<float>::Max();
		for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
		{
			const float Distance = static_cast<float>(FVector::Dist2D(It->GetActorLocation(), Location));
			if (*It != Self && !It->IsEliminated() && AChaosImpactGameState::AreTeammates(GetWorld(), *It, Self) && Distance < NearestDistance)
			{
				NearestDistance = Distance;
				Nearest = *It;
			}
		}
		if (Nearest && NearestDistance > 1300.0f)
		{
			Desired = RouteToward(Self, Nearest->GetActorLocation(), Now);
			Scale = 1.0f;
		}
	}
	// Step out of a crowd before anything else; two characters pushing into each other go nowhere.
	const FVector Separation = GetSeparationDirection(Self);
	if (!Separation.IsNearlyZero())
	{
		Desired = (Desired + Separation * 0.75f).GetSafeNormal2D();
		Scale = FMath::Max(Scale, 0.6f);
	}

	if (bPerfect)
	{
		// Never stand in (or walk into) burning ground, a black hole, smoke, a tornado's way, a nova's landing or
		// off the stage's edge; deep in one, dash out if a dash can be spared.
		const float Here = GetHazardAt(Self, Location);
		Desired = ChooseSafeDirection(Self, Desired);
		if (Here >= 1.0f)
		{
			Scale = 1.0f;
		}
		if (Here >= 3.0f && Self->CanDashNow() && Self->GetStamina() >= 1.0f && !Desired.IsNearlyZero()
			&& GetFreeTravel(Location, Desired, 400.0f) > Self->GetDashDistance() * 0.8f)
		{
			Self->RequestAIDash(Desired);
		}
	}
	if (Desired.IsNearlyZero())
	{
		DesiredMoveDirection = FVector::ZeroVector;
		DesiredMoveScale = 0.0f;
		return;
	}
	const FVector AvoidedDirection = SteerAroundObstacles(Location, Desired, Now);
	DesiredMoveDirection = FMath::VInterpTo(DesiredMoveDirection,
		AvoidedDirection, 0.07f, 8.5f).GetSafeNormal2D();
	DesiredMoveScale = Scale;
	TryTraverseObstacle(Self, DesiredMoveDirection, Now);
}

bool AChaosImpactCPUController::UsesArcFlightMode() const
{
	for (TActorIterator<AChaosImpactPlayerController> It(GetWorld()); It; ++It)
	{
		if (It->IsPrimaryLocalPlayerController())
		{
			return It->GetBallFlightMode() == EChaosImpactBallFlightMode::Arc;
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Navigation

FVector AChaosImpactCPUController::AvoidNearbyObstacle(
	const FVector& Origin, const FVector& DesiredDirection) const
{
	const FVector Forward = DesiredDirection.GetSafeNormal2D();
	if (!GetWorld() || Forward.IsNearlyZero())
	{
		return Forward;
	}
	// Low cover is intentionally traversed instead of avoided; TryTraverseObstacle
	// supplies the jump input. Taller geometry is evaluated with a wide steering fan.
	if (HasLowObstacleAhead(Origin, Forward))
	{
		return Forward;
	}
	constexpr float LookAhead = 430.0f;
	FVector WallNormal;
	const float ForwardFree = SweepWalls(Origin, Forward, LookAhead, WallNormal);
	if (ForwardFree >= LookAhead)
	{
		return Forward;
	}

	// Slide along the wall that is in the way: at a shallow angle this keeps the CPU moving past it
	// instead of stopping dead and picking a whole new direction every decision.
	if (!WallNormal.IsNearlyZero())
	{
		const FVector Slide = (Forward - WallNormal * FVector::DotProduct(Forward, WallNormal)).GetSafeNormal2D();
		if (!Slide.IsNearlyZero() && FVector::DotProduct(Slide, Forward) > 0.15f
			&& GetFreeTravel(Origin, Slide, 260.0f) >= 250.0f)
		{
			return Slide;
		}
	}

	static constexpr float CandidateAngles[] =
	{
		32.0f, -32.0f, 58.0f, -58.0f, 88.0f, -88.0f, 125.0f, -125.0f, 180.0f
	};
	FVector BestDirection = -Forward;
	float BestScore = -TNumericLimits<float>::Max();
	for (const float Angle : CandidateAngles)
	{
		const FVector Candidate = Forward.RotateAngleAxis(Angle, FVector::UpVector).GetSafeNormal2D();
		const float Clearance = GetFreeTravel(Origin, Candidate, LookAhead) / LookAhead;
		const float Alignment = FVector::DotProduct(Candidate, Forward);
		const float PreferredSide = FMath::Sign(Angle) == FMath::Sign(StrafeSign) ? 0.12f : 0.0f;
		// Keeping the way already taken beats a mirror-image detour that is only marginally better.
		const float Continuity = AvoidCommitDirection.IsNearlyZero()
			? 0.0f : FVector::DotProduct(Candidate, AvoidCommitDirection) * 0.35f;
		const float Score = Clearance * 3.2f + Alignment * 1.65f + PreferredSide + Continuity;
		if (Score > BestScore)
		{
			BestScore = Score;
			BestDirection = Candidate;
		}
	}
	return BestDirection;
}

bool AChaosImpactCPUController::IsPathClear(
	const FVector& Origin, const FVector& Direction, const float Distance) const
{
	return !Direction.IsNearlyZero() && GetFreeTravel(Origin, Direction, Distance) >= Distance;
}

float AChaosImpactCPUController::SweepWalls(const FVector& Origin, const FVector& Direction,
	const float MaxDistance, FVector& OutWallNormal, const AActor* IgnoredActor) const
{
	OutWallNormal = FVector::ZeroVector;
	if (!GetWorld() || Direction.IsNearlyZero())
	{
		return 0.0f;
	}
	// Only the level's own geometry counts as an obstacle. Balls are world-dynamic and other characters are
	// pawns: treating either as a wall is what used to leave the CPU shuffling against nothing.
	FCollisionObjectQueryParams WallObjects;
	WallObjects.AddObjectTypesToQuery(ECC_WorldStatic);
	// The edges of floating islands (ステージ3): walls only characters meet.
	WallObjects.AddObjectTypesToQuery(ECC_Destructible);
	FCollisionQueryParams Parameters(SCENE_QUERY_STAT(ChaosImpactCPUClearance), false, GetPawn());
	Parameters.AddIgnoredActor(IgnoredActor);
	FHitResult Hit;
	const FVector Start = Origin + FVector::UpVector * CpuWallLift(Cast<ACharacter>(GetPawn()));
	const FVector Unit = Direction.GetSafeNormal2D();
	if (!GetWorld()->SweepSingleByObjectType(Hit, Start, Start + Unit * MaxDistance, FQuat::Identity,
		WallObjects, FCollisionShape::MakeCapsule(CpuWallRadius, CpuWallHalf), Parameters))
	{
		return MaxDistance;
	}
	OutWallNormal = Hit.ImpactNormal.GetSafeNormal2D();
	return Hit.Time * MaxDistance;
}

float AChaosImpactCPUController::GetFreeTravel(const FVector& Origin, const FVector& Direction,
	const float MaxDistance, const AActor* IgnoredActor) const
{
	FVector WallNormal;
	return SweepWalls(Origin, Direction, MaxDistance, WallNormal, IgnoredActor);
}

FVector AChaosImpactCPUController::GetSeparationDirection(const AChaosImpactCharacter* Self) const
{
	if (!Self || !GetWorld())
	{
		return FVector::ZeroVector;
	}
	constexpr float PersonalSpace = 170.0f;
	const FVector Location = Self->GetActorLocation();
	FVector Away = FVector::ZeroVector;
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		const AChaosImpactCharacter* Other = *It;
		if (Other == Self || Other->IsEliminated())
		{
			continue;
		}
		const FVector Offset = Location - Other->GetActorLocation();
		const float Distance = Offset.Size2D();
		if (Distance > KINDA_SMALL_NUMBER && Distance < PersonalSpace)
		{
			Away += Offset.GetSafeNormal2D() * (1.0f - Distance / PersonalSpace);
		}
	}
	return Away.GetClampedToMaxSize(1.0f);
}

FVector AChaosImpactCPUController::SteerAroundObstacles(const FVector& Origin, const FVector& DesiredDirection,
	const float Now)
{
	const FVector Forward = DesiredDirection.GetSafeNormal2D();
	if (Forward.IsNearlyZero())
	{
		return Forward;
	}
	// The way already chosen is kept while it still leads somewhere; changing it every decision is what
	// made the CPU rock left and right in a doorway instead of going through it.
	if (Now < AvoidCommitUntil && !AvoidCommitDirection.IsNearlyZero()
		&& FVector::DotProduct(AvoidCommitDirection, Forward) > -0.75f
		&& IsPathClear(Origin, AvoidCommitDirection, 220.0f))
	{
		return AvoidCommitDirection;
	}
	const FVector Steered = AvoidNearbyObstacle(Origin, Forward);
	if (!Steered.Equals(Forward, 0.02f))
	{
		AvoidCommitDirection = Steered;
		AvoidCommitUntil = Now + 0.45f;
	}
	else
	{
		AvoidCommitUntil = 0.0f;
	}
	return Steered;
}

void AChaosImpactCPUController::TryTraverseObstacle(
	AChaosImpactCharacter* ControlledCharacter, const FVector& Direction, const float Now)
{
	if (!ControlledCharacter || ControlledCharacter->IsDashing()
		|| Now < NextJumpAt || Direction.IsNearlyZero()
		|| !HasLowObstacleAhead(ControlledCharacter->GetActorLocation(), Direction))
	{
		return;
	}
	ControlledCharacter->Jump();
	bHoldingJump = true;
	StopJumpAt = Now + 0.18f;
	NextJumpAt = Now + FMath::FRandRange(0.8f, 1.2f);
}

void AChaosImpactCPUController::UpdateStuckRecovery(
	AChaosImpactCharacter* ControlledCharacter, const float Now)
{
	if (!ControlledCharacter || Now - LastProgressCheckAt < 0.4f)
	{
		return;
	}
	const FVector Location = ControlledCharacter->GetActorLocation();
	const float Progress = FVector::Dist2D(Location, LastProgressLocation);
	const bool bWasTryingToMove = DesiredMoveScale > 0.25f && Now >= EvadeUntil
		&& !DesiredMoveDirection.IsNearlyZero() && !ControlledCharacter->IsDashing();
	// Expected travel for the time that passed; anything far below it means something is in the way.
	const float Expected = ControlledCharacter->GetCharacterMovement()->MaxWalkSpeed
		* (Now - LastProgressCheckAt) * DesiredMoveScale;
	if (bWasTryingToMove && Progress < FMath::Max(34.0f, Expected * 0.35f))
	{
		++StuckStreak;
		// A wall a jump clears straight ahead: over it, not round it (round it after all, if three jumps did not do it).
		if (StuckStreak <= 3 && HasLowObstacleAhead(Location, DesiredMoveDirection))
		{
			NextJumpAt = FMath::Min(NextJumpAt, Now);
			TryTraverseObstacle(ControlledCharacter, DesiredMoveDirection, Now);
			LastProgressLocation = Location;
			LastProgressCheckAt = Now;
			return;
		}
		// Round it: the side with more room first, kept to (flipping sides every try is what rocked the CPU left and
		// right in front of a wall); the other side only once that one has failed twice, then straight back out.
		if (StuckStreak == 1)
		{
			const FVector Left = DesiredMoveDirection.RotateAngleAxis(92.0f, FVector::UpVector).GetSafeNormal2D();
			const FVector Right = DesiredMoveDirection.RotateAngleAxis(-92.0f, FVector::UpVector).GetSafeNormal2D();
			const float LeftRoom = GetFreeTravel(Location, Left, 600.0f);
			const float RightRoom = GetFreeTravel(Location, Right, 600.0f);
			StrafeSign = LeftRoom > RightRoom + 40.0f ? 1.0f : RightRoom > LeftRoom + 40.0f ? -1.0f : StrafeSign;
		}
		else if (StuckStreak == 3)
		{
			StrafeSign *= -1.0f;
		}
		const float Angle = StuckStreak == 1 ? 92.0f : StuckStreak == 2 ? 125.0f : StuckStreak == 3 ? 100.0f : 180.0f;
		const FVector SideStep = DesiredMoveDirection.RotateAngleAxis(
			StrafeSign * Angle, FVector::UpVector).GetSafeNormal2D();
		AvoidCommitUntil = 0.0f;
		EscapeMoveDirection = AvoidNearbyObstacle(Location, SideStep);
		if (EscapeMoveDirection.IsNearlyZero())
		{
			EscapeMoveDirection = -DesiredMoveDirection;
		}
		AvoidCommitDirection = EscapeMoveDirection;
		AvoidCommitUntil = Now + 0.6f;
		EscapeUntil = Now + 0.85f;
		TryTraverseObstacle(ControlledCharacter, EscapeMoveDirection, Now);
		// Still wedged after three tries: a dash breaks free of geometry a walk cannot leave.
		if (StuckStreak >= 3 && ControlledCharacter->CanDashNow() && (!bPerfect || ControlledCharacter->GetStamina() >= 3.0f)
			&& GetFreeTravel(Location, EscapeMoveDirection, 420.0f) > ControlledCharacter->GetDashDistance())
		{
			ControlledCharacter->RequestAIDash(EscapeMoveDirection);
			StuckStreak = 0;
		}
	}
	else if (Progress > 60.0f)
	{
		StuckStreak = 0;
	}
	LastProgressLocation = Location;
	LastProgressCheckAt = Now;
}

bool AChaosImpactCPUController::HasLowObstacleAhead(
	const FVector& Origin, const FVector& DesiredDirection) const
{
	if (!GetWorld() || DesiredDirection.IsNearlyZero())
	{
		return false;
	}
	FCollisionObjectQueryParams WallObjects;
	WallObjects.AddObjectTypesToQuery(ECC_WorldStatic);
	FCollisionQueryParams Parameters(SCENE_QUERY_STAT(ChaosImpactCPUJump), false, GetPawn());
	FHitResult LowHit;
	FHitResult HighHit;
	// Low: above what a step takes; high: just above what a jump clears (as the wall checks), from the feet.
	const ACharacter* Body = Cast<ACharacter>(GetPawn());
	const float Feet = Origin.Z - CpuHalfHeight(Body);
	const float Step = Body && Body->GetCharacterMovement() ? Body->GetCharacterMovement()->MaxStepHeight : 45.0f;
	const FVector LowStart(Origin.X, Origin.Y, Feet + Step + 10.0f);
	const FVector HighStart(Origin.X, Origin.Y, Feet + CpuJumpClearance(Body) + 2.0f);
	const FVector Offset = DesiredDirection.GetSafeNormal2D() * 150.0f;
	// Only real ledges are jumped: a ball rolling past used to read as a step and set the CPU hopping.
	const bool bLowBlocked = GetWorld()->LineTraceSingleByObjectType(
		LowHit, LowStart, LowStart + Offset, WallObjects, Parameters);
	const bool bHighBlocked = GetWorld()->LineTraceSingleByObjectType(
		HighHit, HighStart, HighStart + Offset, WallObjects, Parameters);
	return bLowBlocked && !bHighBlocked;
}

// ---------------------------------------------------------------------------------------------
// さいきょう
//
// Plays the game out exactly. It sees every throw the moment it leaves the hand and flies it as it really goes (its own
// size, gravity, homing, rebounds and speed-ups, and where a special ball bursts and how far its blast reaches), so it
// dodges everything a walk, a jump or a last-instant dash can get out of, keeping its stamina for that alone. It always
// holds a fully charged throw and lets it go only once the target can neither walk out of it nor dash in time: when
// they are frozen, rooted, out of stamina or still in the cooldown of a dash - and with two balls in hand it spends the
// first to make them dash and the second in that cooldown. It keeps out of burning ground, black holes, smoke,
// tornadoes, a nova's landing and the stage's edge, takes the best balls first, and charges a nova only where nobody can
// punish it.

namespace
{
	/** A human's quickest reaction to a throw, when judging whether a shot can be escaped. */
	constexpr float SureShotReactionSeconds = 0.15f;
}

float AChaosImpactCPUController::GetBurstRadius(const EChaosImpactBallType Type, const float Scale)
{
	switch (Type)
	{
	case EChaosImpactBallType::Fire: return AChaosImpactHazardZone::FireRadius;
	case EChaosImpactBallType::Ice: return AChaosImpactHazardZone::IceRadius;
	case EChaosImpactBallType::Smoke: return ChaosImpactBallTypes::SmokeRadius;
	// Its pull is faster than walking: anywhere well inside it ends at its burning centre.
	case EChaosImpactBallType::Black: return AChaosImpactHazardZone::BlackHoleRadius * 0.8f;
	case EChaosImpactBallType::Nova: return ChaosImpactBallTypes::GetNovaBlastRadius(Scale);
	case EChaosImpactBallType::Simae: return 0.0f;
	default: return 0.0f;
	}
}

float AChaosImpactCPUController::GetHuntPickupValue(const EChaosImpactBallType Type)
{
	// Against a runner: what arrives before they can step aside (a beam, a thunder ball), what covers the ground they
	// would step to (a big snowball, a nova, a black hole, ice), and a drive ball that follows them.
	switch (Type)
	{
	case EChaosImpactBallType::Beam: return 3.5f;
	case EChaosImpactBallType::Thunder: return 3.0f;
	case EChaosImpactBallType::Drive: return 2.8f;
	case EChaosImpactBallType::Hook: return 2.6f;
	case EChaosImpactBallType::Ice: return 2.4f;
	case EChaosImpactBallType::Snow: return 2.3f;
	case EChaosImpactBallType::Black: return 2.2f;
	case EChaosImpactBallType::Nova: return 2.0f;
	case EChaosImpactBallType::Fire: return 1.8f;
	default: return 1.0f;
	}
}

float AChaosImpactCPUController::GetPickupValue(const EChaosImpactBallType Type)
{
	switch (Type)
	{
	case EChaosImpactBallType::Beam: return 3.0f;
	case EChaosImpactBallType::Smoke: return 2.8f;
	case EChaosImpactBallType::Ice: return 2.6f;
	case EChaosImpactBallType::Fire: return 2.5f;
	case EChaosImpactBallType::Thunder: return 2.2f;
	case EChaosImpactBallType::Black: return 2.0f;
	case EChaosImpactBallType::Nova: return 1.8f;
	case EChaosImpactBallType::Simae: return 1.7f;
	case EChaosImpactBallType::Drive: return 1.9f;
	case EChaosImpactBallType::Prison: return 2.1f;
	case EChaosImpactBallType::Hook: return 2.0f;
	case EChaosImpactBallType::Anchor: return 0.9f;
	case EChaosImpactBallType::Swap: return 1.1f;
	case EChaosImpactBallType::Barrier: return 1.2f;
	case EChaosImpactBallType::Mine: return 1.7f;
	// (The heal ball is the player's: a CPU never wants it.)
	case EChaosImpactBallType::Heal: return 0.0f;
	case EChaosImpactBallType::Wind: return 1.6f;
	case EChaosImpactBallType::Snow: return 1.5f;
	default: return 1.0f;
	}
}

void AChaosImpactCPUController::SimulateTypedFlight(const FVector& Start, FVector Velocity, const EChaosImpactBallType Type,
	const float Radius, const bool bArc, const float GravityScale, const float HorizonSeconds, const float StepSeconds,
	const AActor* IgnoredA, const AActor* IgnoredB, const AChaosImpactCharacter* HomingTarget, FBallThreat& Out,
	const TFunction<bool(int32 Index, const FVector& From, const FVector& To)>& StopWhen) const
{
	Out.Path.Reset();
	Out.Path.Add(Start);
	Out.StepSeconds = StepSeconds;
	Out.HitRadius = Radius;
	Out.HitHeight = 0.0f;
	Out.BurstRadius = 0.0f;
	Out.bBursts = false;
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	using namespace ChaosImpactBallTypes;
	const bool bBeam = Type == EChaosImpactBallType::Beam;
	const bool bThunder = Type == EChaosImpactBallType::Thunder;
	// Special balls burst on their first contact with anything (a thunder ball rebounds; a beam goes through).
	const bool bBurstOnContact = Type != EChaosImpactBallType::Normal && !bThunder && !bBeam;
	if (bBeam)
	{
		Out.HitRadius = BeamHitRadius;
		Out.HitHeight = BeamHitHeight;
	}
	Out.bTrail = Type == EChaosImpactBallType::Fire;
	FCollisionQueryParams Parameters(SCENE_QUERY_STAT(ChaosImpactCPUTypedFlight), false, GetPawn());
	Parameters.AddIgnoredActor(IgnoredA);
	Parameters.AddIgnoredActor(IgnoredB);
	const FCollisionShape Sphere = FCollisionShape::MakeSphere(FMath::Max(Radius, 4.0f));
	const float GravityZ = World->GetGravityZ() * GravityScale;
	FVector Position = Start;
	float Travelled = 0.0f;
	const int32 Steps = FMath::CeilToInt(HorizonSeconds / StepSeconds);
	for (int32 Step = 0; Step < Steps; ++Step)
	{
		if (HomingTarget && Type == EChaosImpactBallType::Normal)
		{
			// A normal ball bends toward the one ahead of it, a little each moment.
			const FVector Flat(Velocity.X, Velocity.Y, 0.0f);
			const FVector To = HomingTarget->GetActorLocation() - Position;
			const FVector ToFlat(To.X, To.Y, 0.0f);
			if (ToFlat.Size() < NormalHomingReach && Flat.Size() > 1.0f)
			{
				const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
					static_cast<float>(FVector::DotProduct(Flat.GetSafeNormal(), ToFlat.GetSafeNormal())), -1.0f, 1.0f)));
				if (Angle < NormalHomingConeDegrees && Angle > 0.01f)
				{
					const float Turn = FMath::Min(Angle, NormalHomingDegreesPerSecond * StepSeconds);
					const float Sign = FVector::CrossProduct(Flat, ToFlat).Z >= 0.0 ? 1.0f : -1.0f;
					const FVector Bent = Flat.RotateAngleAxis(Turn * Sign, FVector::UpVector);
					Velocity.X = Bent.X;
					Velocity.Y = Bent.Y;
				}
			}
		}
		FVector NextVelocity = Velocity;
		if (bArc)
		{
			NextVelocity.Z += GravityZ * StepSeconds;
		}
		const FVector Next = Position + (Velocity + NextVelocity) * 0.5f * StepSeconds;
		if (bBeam)
		{
			// Light passes through everything, to the end of its range.
			Travelled += static_cast<float>(FVector::Dist(Position, Next));
			const FVector Was = Position;
			Position = Next;
			Out.Path.Add(Position);
			if (Travelled >= BeamRange || (StopWhen && StopWhen(Out.Path.Num() - 1, Was, Position)))
			{
				return;
			}
			continue;
		}
		FHitResult Hit;
		const FVector Was = Position;
		if (World->SweepSingleByChannel(Hit, Position, Next, FQuat::Identity, ECC_Visibility, Sphere, Parameters)
			&& !Hit.bStartPenetrating)
		{
			if (bBurstOnContact)
			{
				Out.Path.Add(Hit.Location);
				Out.bBursts = true;
				Out.BurstRadius = GetBurstRadius(Type, Radius / 24.0f);
				if (UsesMasterTactics())
				{
					Out.BurstRadius = GetMasterBurstRadius(Type, Out.BurstRadius);
				}
				return;
			}
			if (bArc && Hit.ImpactNormal.Z > 0.65f)
			{
				// Lands and lies there, harmless.
				Out.Path.Add(Hit.Location);
				return;
			}
			FVector Normal = Hit.ImpactNormal;
			if (!bArc)
			{
				Normal.Z = 0.0f;
			}
			Normal = Normal.GetSafeNormal();
			Position = Hit.Location;
			NextVelocity = (NextVelocity - 2.0f * FVector::DotProduct(NextVelocity, Normal) * Normal) * (bArc ? 0.72f : 1.0f);
			if (!bArc)
			{
				NextVelocity.Z = 0.0f;
			}
			if (bThunder)
			{
				// Faster off every wall.
				NextVelocity = NextVelocity.GetSafeNormal() * FMath::Min(static_cast<float>(NextVelocity.Size()) * ThunderBounceSpeedUp, ThunderMaxSpeed);
			}
		}
		else
		{
			Position = Next;
		}
		Velocity = NextVelocity;
		Out.Path.Add(Position);
		// (Whoever asked has seen what it wanted: a trial throw that has met its target.)
		if (StopWhen && StopWhen(Out.Path.Num() - 1, Was, Position))
		{
			return;
		}
	}
}

void AChaosImpactCPUController::CollectExactThreats(const AChaosImpactCharacter* Self, TArray<FBallThreat>& OutThreats) const
{
	FCpuPartTimer PartTimer(1);
	UWorld* World = GetWorld();
	const FVector Location = Self->GetActorLocation();
	for (TActorIterator<AChaosImpactBall> It(World); It; ++It)
	{
		const AChaosImpactBall* Ball = *It;
		if (Ball->IsPickup() || Ball->WasThrownBy(Self) || Ball->HasDetonated() || Ball->GetAttachParentActor()
			|| AChaosImpactGameState::AreTeammates(World, Ball->GetThrowingPawn(), Self)
			|| UnnoticedBalls.Contains(Ball))
		{
			continue;
		}
		const FVector Velocity = Ball->GetBallVelocity();
		if (Velocity.SizeSquared() < FMath::Square(50.0f))
		{
			continue;
		}
		FBallThreat Threat;
		SimulateTypedFlight(Ball->GetActorLocation(), Velocity, Ball->GetBallType(), Ball->GetHitRadius(), Ball->IsArcFlight(),
			Ball->GetFlightGravityScale(), 1.6f + LearnedHorizonBonus, ThreatStepSeconds, Ball, nullptr, Self, Threat);
		if (Threat.bBursts && Threat.BurstRadius > 0.0f)
		{
			Threat.BurstRadius += LearnedBurstMargin;
		}
		if (UsesMasterTactics() && Ball->GetBallType() == EChaosImpactBallType::Drive)
		{
			// A drive ball being steered turns after whoever steps aside (the old play walked out of its line and was
			// followed): no walking out of it, only a dash through it at the last moment.
			const AChaosImpactCharacter* Driver = Cast<AChaosImpactCharacter>(Ball->GetThrowingPawn());
			if (Driver && Driver->IsDriving() && Driver->GetDrivenBall() == Ball)
			{
				Threat.HitRadius += 120.0f;
			}
		}
		float Closest = TNumericLimits<float>::Max();
		for (const FVector& Point : Threat.Path)
		{
			Closest = FMath::Min(Closest, static_cast<float>(FVector::Dist2D(Point, Location)) - Threat.HitRadius);
		}
		if (Threat.bBursts && Threat.Path.Num() > 0)
		{
			Closest = FMath::Min(Closest, static_cast<float>(FVector::Dist2D(Threat.Path.Last(), Location)) - Threat.BurstRadius);
		}
		if (Closest < 420.0f)
		{
			OutThreats.Add(MoveTemp(Threat));
		}
	}
	// A throw already let go of but still in the hand: which way it goes and how fast is settled, so its flight is
	// known a moment before it leaves the hand.
	for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
	{
		const AChaosImpactCharacter* Other = *It;
		AChaosImpactBall* Ball = nullptr;
		FVector Direction;
		float Speed = 0.0f;
		float Upward = 0.0f;
		bool bArc = true;
		float SecondsLeft = 0.0f;
		if (Other == Self || Other->IsEliminated() || AChaosImpactGameState::AreTeammates(World, Other, Self)
			|| !Other->GetPendingThrow(Ball, Direction, Speed, Upward, bArc, SecondsLeft) || !Ball)
		{
			continue;
		}
		const EChaosImpactBallType Type = Ball->GetBallType();
		if (Type == EChaosImpactBallType::Wind)
		{
			// A tornado, not a flight: seen to by the tornado dodge once it is out.
			continue;
		}
		if (Type == EChaosImpactBallType::Thunder || Type == EChaosImpactBallType::Beam)
		{
			Speed = Type == EChaosImpactBallType::Thunder ? ChaosImpactBallTypes::ThunderSpeed : ChaosImpactBallTypes::BeamSpeed;
			bArc = false;
			Upward = 0.0f;
		}
		const FVector Start = Ball->GetActorLocation();
		FBallThreat Threat;
		const bool bHookComing = UsesMasterTactics() && Type == EChaosImpactBallType::Hook;
		if (bHookComing)
		{
			// (A hook, not a ball: straight out at its own speed, to the end of its chain.)
			Speed = AChaosImpactHook::OutSpeed;
			bArc = false;
			Upward = 0.0f;
		}
		SimulateTypedFlight(Start, Direction.GetSafeNormal2D() * Speed + FVector(0.0f, 0.0f, bArc ? Upward : 0.0f), Type,
			bHookComing ? AChaosImpactHook::CatchRadius : Ball->GetHitRadius(), bArc, Type == EChaosImpactBallType::Nova ? ChaosImpactBallTypes::NovaGravityScale : 1.0f,
			bHookComing ? AChaosImpactHook::Length / AChaosImpactHook::OutSpeed : 1.6f + LearnedHorizonBonus, ThreatStepSeconds, Ball, Other, Self, Threat);
		if (bHookComing)
		{
			Threat.HitHeight = Self->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 2.0f;
		}
		if (Threat.bBursts && Threat.BurstRadius > 0.0f)
		{
			Threat.BurstRadius += LearnedBurstMargin;
		}
		// Held in the hand until it goes.
		const int32 Hold = FMath::Clamp(FMath::RoundToInt(SecondsLeft / ThreatStepSeconds), 0, 20);
		for (int32 Step = 0; Step < Hold; ++Step)
		{
			Threat.Path.Insert(Start, 0);
		}
		float Closest = TNumericLimits<float>::Max();
		for (const FVector& Point : Threat.Path)
		{
			Closest = FMath::Min(Closest, static_cast<float>(FVector::Dist2D(Point, Location)) - Threat.HitRadius);
		}
		if (Threat.bBursts && Threat.Path.Num() > 0)
		{
			Closest = FMath::Min(Closest, static_cast<float>(FVector::Dist2D(Threat.Path.Last(), Location)) - Threat.BurstRadius);
		}
		if (Closest < 420.0f)
		{
			OutThreats.Add(MoveTemp(Threat));
		}
	}
	if (UsesMasterTactics())
	{
		CollectHookThreats(Self, OutThreats);
	}
	// Someone flying on an anchor rams whoever is in the way, and a big snowball rolled at a run runs them over: where
	// either is going is as dangerous as a ball's way.
	for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
	{
		const AChaosImpactCharacter* Other = *It;
		if (Other == Self || Other->IsEliminated() || AChaosImpactGameState::AreTeammates(World, Other, Self))
		{
			continue;
		}
		FVector Center = FVector::ZeroVector;
		float Rolled = 0.0f;
		const bool bFlying = Other->IsAnchorZipShown();
		const bool bRolling = !bFlying && Other->GetRolledSnowball(false, Center, Rolled) && ChaosImpactBallTypes::IsSnowOverhead(Rolled / 24.0f)
			&& Other->GetVelocity().Size2D() >= AChaosImpactCharacter::SnowRunOverMinSpeed;
		FVector Velocity = Other->GetVelocity();
		Velocity.Z = 0.0f;
		if ((!bFlying && !bRolling) || Velocity.Size2D() < 100.0f)
		{
			continue;
		}
		FBallThreat Threat;
		Threat.StepSeconds = ThreatStepSeconds;
		Threat.HitRadius = bFlying ? Other->GetCapsuleComponent()->GetScaledCapsuleRadius() + Other->GetAnchorRamReach() : Rolled;
		Threat.HitHeight = Other->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 2.0f;
		const FVector Start = bFlying ? Other->GetActorLocation() : FVector(Center.X, Center.Y, Location.Z);
		float Closest = TNumericLimits<float>::Max();
		for (float Seconds = 0.0f; Seconds <= 0.6f; Seconds += ThreatStepSeconds)
		{
			const FVector At = Start + Velocity * Seconds;
			Threat.Path.Add(At);
			Closest = FMath::Min(Closest, static_cast<float>(FVector::Dist2D(At, Location)) - Threat.HitRadius);
		}
		if (Closest < 420.0f)
		{
			OutThreats.Add(MoveTemp(Threat));
		}
	}
}

FVector AChaosImpactCPUController::PredictTargetAt(const AChaosImpactCharacter* Target, const float Seconds) const
{
	FVector Where = Target->GetActorLocation();
	if (Target->IsIceFrozen() || Target->IsChargingNova() || Seconds <= 0.0f)
	{
		return Where;
	}
	FVector Velocity = Target->IsDashing() ? GetObservedVelocity(Target) : Target->GetVelocity();
	Velocity.Z = 0.0f;
	float Moving = Seconds;
	if (Target->IsDashing())
	{
		// A dash carries it to its end and no further.
		Moving = FMath::Min(Seconds, Target->GetDashRemainingSeconds());
	}
	if (UsesMasterTactics() && !Target->IsDashing())
	{
		// (The new play.) Someone in a tackle goes only as far as the rush carries them, then stands stumbling or
		// recovering; someone knocked flying by one comes down within a moment. Led by their speed now for the whole
		// flight, a throw went well past where they stop.
		if (const UChaosImpactTackleComponent* Rush = Target->GetTackle(); Rush && Rush->GetBusySeconds() > 0.0f)
		{
			Moving = FMath::Min(Seconds, Rush->GetRushSecondsLeft() > 0.0f ? Rush->GetRushSecondsLeft() + 0.04f : 0.22f);
		}
	}
	FVector Motion = Velocity * Moving;
	if (bPerfect && !Target->IsDashing())
	{
		// A runner turning or speeding up keeps doing so for a moment: where its velocity is going counts (partly: a
		// juke can always change it again).
		FVector Acceleration = GetObservedAcceleration(Target);
		Acceleration.Z = 0.0f;
		Acceleration = Acceleration.GetClampedToMaxSize2D(2500.0f);
		const float Turning = FMath::Min(Moving, 0.35f);
		const float MaxSpeed = FMath::Max(Target->GetCharacterMovement()->MaxWalkSpeed, 1.0f);
		const FVector Later = (Velocity + Acceleration * Turning).GetClampedToMaxSize2D(FMath::Max(MaxSpeed, static_cast<float>(Velocity.Size2D())));
		const FVector Curved = (Velocity + Later) * 0.5f * Turning + Later * (Moving - Turning);
		Motion = FMath::Lerp(Motion, Curved, 0.6f);
	}
	// A black hole draws it toward its centre.
	for (TActorIterator<AChaosImpactHazardZone> It(GetWorld()); It; ++It)
	{
		const AChaosImpactHazardZone* Zone = *It;
		if (Zone->GetZoneType() != EChaosImpactBallType::Black || Zone->GetAge() > Zone->GetActiveSeconds()
			|| Zone->GetSourcePawn() == Target)
		{
			continue;
		}
		const FVector ToCentre = Zone->GetActorLocation() - Where;
		const float Distance = static_cast<float>(ToCentre.Size2D());
		if (Distance < Zone->GetRadius() && Distance > 40.0f)
		{
			Motion += ToCentre.GetSafeNormal2D() * FMath::Min(Distance - 40.0f, AChaosImpactHazardZone::BlackHolePullSpeed * Seconds);
		}
	}
	// Not through walls.
	const float Length = static_cast<float>(Motion.Size2D());
	if (Length > 1.0f)
	{
		Motion = Motion.GetSafeNormal2D() * FMath::Min(Length, GetFreeTravel(Where, Motion, Length, Target));
	}
	return Where + Motion;
}

AChaosImpactCPUController::FSureShot AChaosImpactCPUController::PlanSureShot(
	const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target, const float ChargeAlpha) const
{
	FCpuPartTimer PartTimer(0);
	FSureShot Best;
	UWorld* World = GetWorld();
	if (!Self || !Target || !World || Target->IsCarriedByWind())
	{
		return Best;
	}
	using namespace ChaosImpactBallTypes;
	const EChaosImpactBallType Type = Self->GetCarriedBallType(0);
	const float Scale = Type == EChaosImpactBallType::Snow ? GetSnowScale(Self->GetSnowGrowth(0)) : 1.0f;
	float Horizontal = 0.0f;
	float Upward = 0.0f;
	EChaosImpactBallFlightMode Mode = EChaosImpactBallFlightMode::Arc;
	bool bOverhead = false;
	Self->GetThrowFlight(ChargeAlpha, Type, Scale, Horizontal, Upward, Mode, bOverhead);
	bool bArc = Mode == EChaosImpactBallFlightMode::Arc;
	float Speed = Horizontal;
	if (Type == EChaosImpactBallType::Thunder || Type == EChaosImpactBallType::Beam)
	{
		// These fly straight at their own speed, however the throw was charged.
		Speed = Type == EChaosImpactBallType::Thunder ? ThunderSpeed : BeamSpeed;
		bArc = false;
		Upward = 0.0f;
	}
	const bool bMaster = UsesMasterTactics();
	const bool bHookFlight = bMaster && (Type == EChaosImpactBallType::Hook || Type == EChaosImpactBallType::Anchor);
	if (bHookFlight)
	{
		// The hook goes out straight at its own speed and no further than its chain; an anchor's thrower flies after
		// it along the same line (taken together, about this fast from the throw to the ram).
		Speed = Type == EChaosImpactBallType::Hook ? AChaosImpactHook::OutSpeed : 1400.0f;
		bArc = false;
		Upward = 0.0f;
	}
	const float Delay = Self->GetThrowReleaseDelay();
	const float Radius = bHookFlight ? (Type == EChaosImpactBallType::Hook ? AChaosImpactHook::CatchRadius : 60.0f) : 24.0f * Scale;
	const FVector SelfLocation = Self->GetActorLocation();
	const float SelfFeet = SelfLocation.Z - Self->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const auto OriginFor = [&](const FVector& Aim)
	{
		return bOverhead ? SelfLocation + Self->GetOverheadHoldOffset(Type, Scale)
			: FVector(SelfLocation.X + Aim.X * 90.0f, SelfLocation.Y + Aim.Y * 90.0f, SelfFeet + LearnedReleaseHeight);
	};

	// Where to throw so the ball and the target meet.
	FVector Aim = (Target->GetActorLocation() - SelfLocation).GetSafeNormal2D();
	float Flight = static_cast<float>(FVector::Dist2D(SelfLocation, Target->GetActorLocation())) / FMath::Max(Speed, 1.0f);
	for (int32 Iteration = 0; Iteration < 6; ++Iteration)
	{
		const FVector Predicted = PredictTargetAt(Target, Delay + Flight);
		const FVector Origin = OriginFor(Aim);
		const FVector Toward = (Predicted - Origin).GetSafeNormal2D();
		if (!Toward.IsNearlyZero())
		{
			Aim = Toward;
		}
		Flight = static_cast<float>(FVector::Dist2D(Origin, Predicted)) / FMath::Max(Speed, 1.0f);
	}

	const UCapsuleComponent* TargetCapsule = Target->GetCapsuleComponent();
	const float TargetRadius = TargetCapsule->GetScaledCapsuleRadius();
	const float TargetHalfHeight = TargetCapsule->GetScaledCapsuleHalfHeight();
	const float Horizon = bHookFlight ? FMath::Min(Flight + 0.3f, (AChaosImpactHook::Length - 60.0f) / Speed) : FMath::Min(Flight + 0.5f, 1.8f);
	// (The new play: for this long they can neither walk nor dash: stunned, rushing, stumbling after a tackle that met nobody.)
	const float Helpless = bMaster ? GetHelplessSeconds(Target) : 0.0f;
	// Can the target still get away? Walking at its speed after a reaction, or with a dash that is ready in time.
	const bool bRooted = Target->IsIceFrozen() || Target->IsChargingNova();
	const float TargetWalk = bRooted ? 0.0f : Target->GetCharacterMovement()->MaxWalkSpeed
		* (Target->GetCharacterMovement()->IsFalling() ? 0.35f : 1.0f);
	const float DashReady = Target->GetDashReadyInSeconds();
	// What this target has shown: how quickly it reacts, and how far off reading its movement tends to be.
	const FOpponentModel* Model = FindModel(Target);
	const float Reaction = Model ? FMath::Clamp(Model->ReactionSeconds * 0.9f, 0.09f, 0.3f) : SureShotReactionSeconds;
	const float Unpredictable = Model ? FMath::Min(Model->PredictionError, 160.0f) : 0.0f;

	// Where the target will be at every step of a flight: the same for every throw tried, so worked out once.
	const int32 MaxSteps = FMath::CeilToInt(Horizon / ShotStepSeconds) + 1;
	TArray<FVector, TInlineAllocator<96>> TargetAt;
	TargetAt.SetNumUninitialized(MaxSteps + 1);
	for (int32 Index = 0; Index <= MaxSteps; ++Index)
	{
		TargetAt[Index] = PredictTargetAt(Target, Delay + Index * ShotStepSeconds);
	}
	// Teammates in the way (never thrown through).
	TArray<FVector, TInlineAllocator<8>> Mates;
	TArray<float, TInlineAllocator<8>> MateRadii;
	for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
	{
		const AChaosImpactCharacter* Mate = *It;
		if (Mate != Self && Mate != Target && !Mate->IsEliminated() && AChaosImpactGameState::AreTeammates(World, Mate, Self))
		{
			Mates.Add(Mate->GetActorLocation());
			MateRadii.Add(Mate->GetCapsuleComponent()->GetScaledCapsuleRadius());
		}
	}
	FBallThreat Path;
	float BestScore = -TNumericLimits<float>::Max();
	const auto TryAngle = [&](const float Angle)
	{
		const FVector Direction = Aim.RotateAngleAxis(Angle, FVector::UpVector);
		const FVector Origin = OriginFor(Direction);
		int32 HitIndex = INDEX_NONE;
		// Each step of the trial flight against where the target is then (along the step: the ball's whole way).
		const TFunction<bool(int32, const FVector&, const FVector&)> Meets = [&](const int32 Index, const FVector& From, const FVector& To)
		{
			if (!TargetAt.IsValidIndex(Index))
			{
				return false;
			}
			const FVector& Body = TargetAt[Index];
			const float HeightReach = Path.HitHeight > 0.0f ? Path.HitHeight : TargetHalfHeight + Path.HitRadius;
			if (FMath::Abs(To.Z - Body.Z) > HeightReach)
			{
				return false;
			}
			const FVector Flat(Body.X, Body.Y, 0.0f);
			const FVector Near = FMath::ClosestPointOnSegment(Flat, FVector(From.X, From.Y, 0.0f), FVector(To.X, To.Y, 0.0f));
			// An erratic mover gets a shot aimed closer to the middle of it.
			if (FVector::Dist2D(Near, Flat) < TargetRadius + Path.HitRadius * 0.85f - FMath::Min(Unpredictable * 0.25f, 30.0f))
			{
				HitIndex = Index;
				return true;
			}
			return false;
		};
		SimulateTypedFlight(Origin, Direction * Speed + FVector(0.0f, 0.0f, bArc ? Upward : 0.0f), Type, Radius, bArc, 1.0f,
			Horizon, ShotStepSeconds, Self, Target, Type == EChaosImpactBallType::Normal ? Target : nullptr, Path, Meets);
		float HitSeconds = -1.0f;
		float Need = 0.0f;
		if (HitIndex != INDEX_NONE)
		{
			HitSeconds = HitIndex * ShotStepSeconds;
			// To get out of its way it must step aside by a body and a ball.
			Need = TargetRadius + Path.HitRadius + 10.0f - Unpredictable * 0.3f;
		}
		else if (Path.bBursts && Path.BurstRadius > 0.0f && Path.Path.Num() > 1)
		{
			const int32 Last = FMath::Min(Path.Path.Num() - 1, MaxSteps);
			const FVector& Body = TargetAt[Last];
			const float FromBurst = static_cast<float>(FVector::Dist2D(Path.Path.Last(), Body));
			if (FromBurst < Path.BurstRadius + TargetRadius * 0.5f - Unpredictable * 0.3f)
			{
				HitSeconds = (Path.Path.Num() - 1) * ShotStepSeconds;
				// Out of the whole blast.
				Need = Path.BurstRadius + TargetRadius - FromBurst + 10.0f - Unpredictable * 0.3f;
			}
		}
		if (HitSeconds < 0.0f)
		{
			return;
		}
		for (int32 Mate = 0; Mate < Mates.Num(); ++Mate)
		{
			const float Block = MateRadii[Mate] + Path.HitRadius;
			for (int32 Index = 0; Index * ShotStepSeconds <= HitSeconds && Index < Path.Path.Num(); ++Index)
			{
				if (FVector::Dist2D(Path.Path[Index], Mates[Mate]) < Block)
				{
					return;
				}
			}
		}
		const float Arrival = Delay + HitSeconds;
		const bool bWalkProof = TargetWalk * FMath::Max(0.0f, Arrival - FMath::Max(Reaction, Helpless)) < Need;
		// A dash is untouchable while it lasts: one started before the hit gets through it.
		const bool bDashProof = FMath::Max3(DashReady, Reaction * 0.8f, Helpless) > Arrival - 0.02f;
		const bool bSure = bWalkProof && bDashProof;
		const float Score = (bSure ? 100.0f : 0.0f) + (bWalkProof ? 10.0f : 0.0f) - Arrival - FMath::Abs(Angle) * 0.002f;
		if (Score > BestScore)
		{
			BestScore = Score;
			Best.bValid = true;
			Best.bSure = bSure;
			Best.bWalkProof = bWalkProof;
			Best.Direction = Direction;
			Best.ArrivalSeconds = Arrival;
		}
	};
	for (const float Angle : {0.0f, 1.0f, -1.0f, 2.0f, -2.0f, 3.5f, -3.5f, 5.0f, -5.0f, 8.0f, -8.0f, 12.0f, -12.0f})
	{
		// (Already certain, and nearly straight: a wider angle could only arrive a hair sooner.)
		if (Best.bValid && Best.bSure && FMath::Abs(Angle) > 2.5f)
		{
			break;
		}
		TryAngle(Angle);
	}
	// Straight balls can be banked off walls: tried only when no straight throw is certain.
	if (!bArc && Type != EChaosImpactBallType::Beam && !(Best.bValid && Best.bSure))
	{
		for (float Bank = 18.0f; Bank <= 75.0f; Bank += 6.0f)
		{
			TryAngle(Bank);
			TryAngle(-Bank);
		}
	}
	return Best;
}

void AChaosImpactCPUController::UpdateOffensePerfect(AChaosImpactCharacter* Self, AChaosImpactCharacter* Target, const float Now)
{
	const int32 Balls = Self->GetCarriedBallCount();
	if (!Target || Balls <= 0)
	{
		if (Self->IsChargingThrow())
		{
			Self->CancelChargingThrow();
		}
		return;
	}
	ShotAimErrorDegrees = 0.0f;
	ReleaseShakeThisThrow = 0.0f;
	const EChaosImpactBallType Held = Self->GetCarriedBallType(0);
	if (Held == EChaosImpactBallType::Nova)
	{
		UpdateNovaPerfect(Self, Target, Now);
		return;
	}
	if (UsesMasterTactics() && UpdateMasterOffense(Self, Target, Now))
	{
		return;
	}
	if (!Self->IsChargingThrow())
	{
		// Always holding a throw ready.
		if (Now >= NextThrowAt && !Self->IsDashing() && !Self->IsThrowReleasePending())
		{
			Self->BeginThrowInput();
			ChargeStartedAt = Now;
		}
		return;
	}
	const float HeldSeconds = Now - ChargeStartedAt;
	if (Held == EChaosImpactBallType::Wind)
	{
		// A tornado weaves forward: let it go straight at them once they are near enough that it reaches them.
		const FVector Ahead = PredictTargetAt(Target, 0.6f) - Self->GetActorLocation();
		Self->SetAIAimDirection(Ahead.GetSafeNormal2D());
		if (Ahead.Size2D() < 1300.0f && LineOfSightTo(Target))
		{
			LastThrownType = static_cast<uint8>(Held);
			Self->EndThrowInput();
			NextThrowAt = Now + 0.05f;
		}
		return;
	}
	// Planned 20 times a second (it flies dozens of trial throws): a moment's old plan is as good as a new one.
	// A few CPUs plan in any one frame (the rest keep their plan a frame longer), so a frame is never all of them at once.
	static uint64 PlanFrame = 0;
	static int32 PlansThisFrame = 0;
	if (PlanFrame != GFrameCounter)
	{
		PlanFrame = GFrameCounter;
		PlansThisFrame = 0;
	}
	const bool bNewTarget = CachedShotTarget.Get() != Target || CachedShotAt < 0.0f;
	const bool bStale = bNewTarget || Now - CachedShotAt >= PerfectShotPlanSeconds;
	if (bStale && (PlansThisFrame < MaxShotPlansPerFrame || bNewTarget || Now - CachedShotAt >= 0.12f))
	{
		++PlansThisFrame;
		CachedShot = PlanSureShot(Self, Target, Self->GetThrowChargeAlpha());
		CachedShotAt = Now;
		CachedShotTarget = Target;
	}
	const FSureShot Shot = CachedShot;
	if (Held == EChaosImpactBallType::Snow && !UsesMasterTactics() && Self->GetSnowGrowth(0) < 0.85f && HeldSeconds < 5.0f
		&& !(Shot.bSure && Self->GetSnowGrowth(0) >= 0.45f) && CountArmedThreats(Self) < 2)
	{
		// Still rolling the snowball up (see bSnowMashing): a big one bursts over a whole stretch of floor.
		Self->SetAIAimDirection(Shot.bValid ? Shot.Direction : (Target->GetActorLocation() - Self->GetActorLocation()).GetSafeNormal2D());
		return;
	}
	if (!Shot.bValid)
	{
		Self->SetAIAimDirection((Target->GetActorLocation() - Self->GetActorLocation()).GetSafeNormal2D());
		return;
	}
	Self->SetAIAimDirection(Shot.Direction);
	const bool bTargetCanDash = Target->GetDashReadyInSeconds() <= 0.05f;
	// Certain: nothing they can do gets them out of it.
	bool bRelease = Shot.bSure;
	// With a second ball ready, one they can only dash out of costs them a dash; the next comes in its cooldown.
	if (!bRelease && Balls >= 2 && Shot.bWalkProof && bTargetCanDash)
	{
		bRelease = true;
	}
	// Outnumbered, waiting for a certain shot costs more than it gains.
	if (!bRelease && Shot.bWalkProof && CountArmedThreats(Self) >= 2)
	{
		bRelease = true;
	}
	// One who has been seen not to dash at throws will not dash at this one either.
	if (const FOpponentModel* Model = FindModel(Target); !bRelease && Shot.bWalkProof && Model
		&& Model->ThrowsSeen >= 3 && Model->DashAnswerRate < 0.15f)
	{
		bRelease = true;
	}
	// Holding on forever gains nothing: after a while, the best one they can only dash out of; after longer, the best there is.
	if (!bRelease && ((HeldSeconds > 3.0f && Shot.bWalkProof) || HeldSeconds > 6.0f))
	{
		bRelease = true;
	}
	// Hunting a runner: every ball costs them a dash or turns them, so keep them coming; at once when they are up
	// against a wall with nowhere to step to.
	if (!bRelease && bHunting && HeldSeconds > 0.35f
		&& FVector::Dist2D(Target->GetActorLocation(), Self->GetActorLocation()) < HuntThrowRange)
	{
		FVector TargetVelocity = GetObservedVelocity(Target);
		TargetVelocity.Z = 0.0f;
		const FVector Escape = TargetVelocity.Size2D() > 150.0f ? TargetVelocity.GetSafeNormal2D()
			: (Target->GetActorLocation() - Self->GetActorLocation()).GetSafeNormal2D();
		const bool bCornered = GetFreeTravel(Target->GetActorLocation(), Escape, 500.0f) < 350.0f;
		// Only a throw they cannot walk out of: it lands or costs them a dash, and dashes barely come back (one every
		// twelve seconds or so). Out of dashes, the next one of these lands. A throw they can walk out of only feeds them
		// a ball. With two in hand, now and then one anyway to keep them turning.
		bRelease = bCornered || Shot.bWalkProof || (Balls >= 2 && HeldSeconds > 1.6f);
	}
	const AChaosImpactGameState* RulesNow = GetWorld()->GetGameState<AChaosImpactGameState>();
	// (ゾンビドッジ and 爆弾ドッジ are not about landing hits: the bomb must go, a zombie's ball must be thrown. As before there.)
	const bool bTagRules = RulesNow && (RulesNow->IsZombieDodge() || RulesNow->IsBombDodge());
	if (UsesMasterTactics() && bTagRules && RulesNow->IsBombDodge())
	{
		if (const AChaosImpactPartyBomb* HeldBomb = ChaosImpactPartyTag::FindBombOf(Self))
		{
			// Holding the bomb: any throw that reaches someone is rid of it, from further off as its fuse burns down.
			const float BombRange = HeldBomb->GetFuseLeft() < 6.0f ? 2600.0f : 1600.0f;
			bRelease |= HeldSeconds > 0.3f && FVector::Dist2D(Self->GetActorLocation(), Target->GetActorLocation()) < BombRange;
		}
	}
	// (What the play before would have done with this ball: in a brawl it stands, see below.)
	const bool bOldRelease = bRelease;
	if (UsesMasterTactics() && !bTagRules)
	{
		// The new play: only what costs them a dash at least (a ball they can walk out of only hands it to them), and
		// that only when it pays: a second ball to follow, their stamina nearly gone, several about to throw at it, or
		// held a good while. Certain (their dash down, or they cannot move at all): at once.
		bRelease = Shot.bSure || (Shot.bWalkProof && (Balls >= 2 || Target->GetStamina() < 2.5f || HeldSeconds > 2.5f || CountArmedThreats(Self) >= 2))
			|| HeldSeconds > 8.0f;
		if (!bDuelBoss && Shot.bWalkProof && !bRelease)
		{
			// Several about (複数人戦 / チーム戦): the second of a volley. Something else is on its way to them, or they
			// are mid-dash from it: a throw landing just after meets them with a dash already spent (a teammate's, or
			// anyone's: third in, it lands). And a ball is not held as long: someone else will have taken their dash.
			const float UnderFire = GetUnderFireSeconds(Self, Target);
			bRelease = (UnderFire >= 0.0f && Shot.ArrivalSeconds > UnderFire - 0.05f && Shot.ArrivalSeconds < UnderFire + 0.9f)
				|| Target->IsDashing() || HeldSeconds > 1.2f;
		}
		if (!bDuelBoss && !bMasterCareful)
		{
			// Several about, hits counted (複数人戦 / チーム戦): measured 2026-12-02, the old play threw twice as often
			// and outscored the sparing one: in a brawl a ball that could be walked out of still lands (they are
			// watching someone else), balls lie everywhere, and a point is a point. So nothing the old play would have
			// thrown is held back; the new play's own moments come on top.
			bRelease |= bOldRelease;
		}
		if (Held == EChaosImpactBallType::Snow)
		{
			bRelease = Shot.bSure || Shot.bWalkProof;
		}
		// Someone steering a drive ball stands rooted: at once (they let it go to dash out, or are hit).
		if (Target->IsDriving() && Shot.bWalkProof)
		{
			bRelease = true;
		}
		// (Not changing places with someone standing in something burning.)
		if (Held == EChaosImpactBallType::Swap && GetHazardAt(Self, Target->GetActorLocation()) >= 1.0f)
		{
			bRelease = false;
		}
	}
	if (bRelease)
	{
		NoteThrowAt(Target, Shot.Direction, Now);
		LastThrownType = static_cast<uint8>(Held);
		UE_LOG(LogTemp, Log, TEXT("PERFECTCPU %s throws %s (sure=%d walkproof=%d arrival=%.2f dashready=%.2f dist=%.0f)"), *GetName(),
			ChaosImpactBallTypes::GetInternalName(Held), Shot.bSure, Shot.bWalkProof, Shot.ArrivalSeconds,
			Target->GetDashReadyInSeconds(), FVector::Dist2D(Self->GetActorLocation(), Target->GetActorLocation()));
		Self->EndThrowInput();
		NextThrowAt = Now + 0.02f;
	}
}

FVector AChaosImpactCPUController::RouteToward(const AChaosImpactCharacter* Self, const FVector& Goal, const float Now)
{
	FCpuPartTimer PartTimer(7);
	const FVector Location = Self->GetActorLocation();
	const FVector Straight = (Goal - Location).GetSafeNormal2D();
	const float Distance = static_cast<float>(FVector::Dist2D(Goal, Location));
	if (Distance < 60.0f || IsPathClear(Location, Straight, Distance))
	{
		return Straight;
	}
	// Recently worked out: it holds for a few moments.
	if (Now - RouteDirectionAt < 0.2f && !RouteDirection.IsNearlyZero() && FVector::Dist2D(Goal, RouteDirectionGoal) < 200.0f)
	{
		return RouteDirection;
	}
	const FChaosImpactCPUNavGrid* Grid = FindCPUNavGrid(GetWorld(), Location, Self);
	if (!Grid)
	{
		return Straight;
	}
	FIntPoint GoalCell = Grid->CellOf(Goal);
	GoalCell.X = FMath::Clamp(GoalCell.X, 0, Grid->NX - 1);
	GoalCell.Y = FMath::Clamp(GoalCell.Y, 0, Grid->NY - 1);
	static const FIntPoint Steps[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
	const auto CanStep = [Grid](const FIntPoint& From, const FIntPoint& Step)
	{
		const FIntPoint To = From + Step;
		// Diagonally only past two open sides (never through a wall's corner).
		return Grid->IsFree(To) && (Step.X == 0 || Step.Y == 0
			|| (Grid->IsFree(FIntPoint(From.X + Step.X, From.Y)) && Grid->IsFree(FIntPoint(From.X, From.Y + Step.Y))));
	};
	// How far every square is from the goal, worked out again when the goal moves or now and then.
	// (A runner's square changes all the time: worked out again once it has moved a few squares, or a moment later.)
	const bool bGoalMoved = FMath::Abs(GoalCell.X - RouteGoalCell.X) + FMath::Abs(GoalCell.Y - RouteGoalCell.Y) > 3;
	if ((bGoalMoved && Now - RouteBuiltAt > 0.1f) || Now - RouteBuiltAt > 0.4f || RouteDistances.Num() != Grid->NX * Grid->NY)
	{
		RouteGoalCell = GoalCell;
		RouteBuiltAt = Now;
		RouteDistances.Init(MAX_int32, Grid->NX * Grid->NY);
		TArray<FIntPoint> Queue;
		Queue.Reserve(Grid->NX * Grid->NY);
		// A goal inside a wall (a ball against it): from the open squares around it.
		for (int32 Ring = 0; Ring <= 2 && Queue.IsEmpty(); ++Ring)
		{
			for (int32 DY = -Ring; DY <= Ring; ++DY)
			{
				for (int32 DX = -Ring; DX <= Ring; ++DX)
				{
					const FIntPoint Cell(GoalCell.X + DX, GoalCell.Y + DY);
					if (Grid->IsFree(Cell) && RouteDistances[Grid->Index(Cell)] == MAX_int32)
					{
						RouteDistances[Grid->Index(Cell)] = 0;
						Queue.Add(Cell);
					}
				}
			}
		}
		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			const FIntPoint Cell = Queue[Head];
			const int32 Next = RouteDistances[Grid->Index(Cell)] + 1;
			for (const FIntPoint& Step : Steps)
			{
				const FIntPoint To = Cell + Step;
				if (CanStep(Cell, Step) && RouteDistances[Grid->Index(To)] > Next)
				{
					RouteDistances[Grid->Index(To)] = Next;
					Queue.Add(To);
				}
			}
		}
	}
	// Downhill from here, square by square; then straight at the furthest of them that can be walked to directly.
	FIntPoint Cell = Grid->CellOf(Location);
	if (!Grid->IsInside(Cell))
	{
		return Straight;
	}
	if (!Grid->IsFree(Cell) || RouteDistances[Grid->Index(Cell)] == MAX_int32)
	{
		// Pressed against a wall: start from the best open square beside it.
		int32 Best = MAX_int32;
		FIntPoint BestCell = Cell;
		for (const FIntPoint& Step : Steps)
		{
			const FIntPoint To = Cell + Step;
			if (Grid->IsFree(To) && RouteDistances[Grid->Index(To)] < Best)
			{
				Best = RouteDistances[Grid->Index(To)];
				BestCell = To;
			}
		}
		if (Best == MAX_int32)
		{
			return Straight;
		}
		Cell = BestCell;
	}
	TArray<FIntPoint, TInlineAllocator<32>> Path;
	Path.Add(Cell);
	for (int32 Walk = 0; Walk < 30; ++Walk)
	{
		const int32 Here = RouteDistances[Grid->Index(Cell)];
		if (Here <= 0)
		{
			break;
		}
		FIntPoint Down = Cell;
		for (const FIntPoint& Step : Steps)
		{
			const FIntPoint To = Cell + Step;
			if (CanStep(Cell, Step) && RouteDistances[Grid->Index(To)] < RouteDistances[Grid->Index(Down)])
			{
				Down = To;
			}
		}
		if (Down == Cell)
		{
			break;
		}
		Cell = Down;
		Path.Add(Cell);
	}
	FVector Direction = (Grid->CenterOf(Path.Num() > 1 ? Path[1] : Path[0]) - Location).GetSafeNormal2D();
	static const int32 Tries[] = {29, 22, 16, 11, 7, 4, 2};
	for (const int32 Try : Tries)
	{
		if (Try >= Path.Num())
		{
			continue;
		}
		const FVector Waypoint = Grid->CenterOf(Path[Try]);
		const FVector Toward = (Waypoint - Location).GetSafeNormal2D();
		if (IsPathClear(Location, Toward, static_cast<float>(FVector::Dist2D(Waypoint, Location))))
		{
			Direction = Toward;
			break;
		}
	}
	RouteDirection = Direction.IsNearlyZero() ? Straight : Direction;
	RouteDirectionAt = Now;
	RouteDirectionGoal = Goal;
	return RouteDirection;
}

int32 AChaosImpactCPUController::GetPoints(const AChaosImpactCharacter* Character)
{
	const AChaosImpactPlayerState* State = Character ? Character->GetPlayerState<AChaosImpactPlayerState>() : nullptr;
	return State ? State->Points : 0;
}

bool AChaosImpactCPUController::UpdateHunting(const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target, const float Now)
{
	if (!bPerfect || !Self || !Target || !GetWorld())
	{
		bHunting = false;
		return false;
	}
	// Behind: someone (not on its side) has more points.
	const int32 Mine = GetPoints(Self);
	bool bBehind = false;
	bool bLeading = true;
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		if (*It == Self || AChaosImpactGameState::AreTeammates(GetWorld(), *It, Self))
		{
			continue;
		}
		bBehind |= GetPoints(*It) > Mine;
		bLeading &= GetPoints(*It) < Mine;
	}
	// The match nearly over and not ahead.
	bool bClosing = false;
	if (const AChaosImpactGameState* Match = GetWorld()->GetGameState<AChaosImpactGameState>();
		Match && Match->bVersusMatch && Match->Phase == EChaosImpactOnlinePhase::Match && Match->PhaseEndsAt > 0.0)
	{
		bClosing = !bLeading && Match->PhaseEndsAt - Match->GetServerWorldTimeSeconds() < 45.0;
	}
	// Running from it: moving away briskly, out of close range.
	const FVector Away = (Target->GetActorLocation() - Self->GetActorLocation()).GetSafeNormal2D();
	const float Fleeing = static_cast<float>(FVector::DotProduct(GetObservedVelocity(Target), Away));
	const float Apart = static_cast<float>(FVector::Dist2D(Target->GetActorLocation(), Self->GetActorLocation()));
	const bool bRunning = Fleeing > Target->GetCharacterMovement()->MaxWalkSpeed * 0.45f && Apart > 700.0f;
	// Never lets anyone keep their distance, ahead or not.
	const bool bFar = Apart > 1300.0f;
	// The duel's boss never lets up at all.
	if (bBehind || bClosing || bRunning || bFar || bDuelBoss)
	{
		// Kept up a little while once started, so a runner pausing for a moment is not let off.
		HuntUntil = Now + 2.5f;
	}
	bHunting = Now < HuntUntil;
	return bHunting;
}

void AChaosImpactCPUController::UpdateFusion(AChaosImpactCharacter* Self, const float Now)
{
	// Only where a player could (CanFuseBalls: the rules' 合体ボール あり, a training stage…), never mid-charge.
	if (!Self || Self->AreBallsFused() || Self->IsChargingThrow() || !Self->CanFuseBalls())
	{
		FusionPairSeenAt = -1.0f;
		return;
	}
	if (FusionPairSeenAt < 0.0f)
	{
		// A new pair in its hands: whether it joins them this time, and after how long a look at them.
		FusionPairSeenAt = Now;
		bFusionWanted = bPerfect || FMath::FRand() < FMath::Lerp(0.4f, 0.85f, Skill);
		FusionDelay = bPerfect ? 0.3f : FMath::FRandRange(FMath::Lerp(1.0f, 0.4f, Skill), FMath::Lerp(2.2f, 0.9f, Skill));
		if (bFusionWanted)
		{
			// (No throw meanwhile: it looks at the two, then joins them.)
			NextThrowAt = FMath::Max(NextThrowAt, Now + FusionDelay + 0.2f);
		}
	}
	if (bFusionWanted && Now - FusionPairSeenAt >= FusionDelay)
	{
		Self->RequestBallFusion();
		UE_LOG(LogTemp, Log, TEXT("%s joined its two balls"), *GetName());
		// (Its throw a moment after, so the join is seen.)
		NextThrowAt = FMath::Max(NextThrowAt, Now + 0.45f);
		bFusionWanted = false;
	}
}

bool AChaosImpactCPUController::IsNovaSafe(const AChaosImpactCharacter* Self) const
{
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		const AChaosImpactCharacter* Other = *It;
		if (Other == Self || Other->IsEliminated() || AChaosImpactGameState::AreTeammates(GetWorld(), Other, Self))
		{
			continue;
		}
		if (Other->GetCarriedBallCount() > 0 && FVector::Dist2D(Other->GetActorLocation(), Self->GetActorLocation()) < 1700.0f
			&& LineOfSightTo(Other))
		{
			return false;
		}
	}
	return true;
}

void AChaosImpactCPUController::UpdateNovaPerfect(AChaosImpactCharacter* Self, AChaosImpactCharacter* Target, const float Now)
{
	const bool bSafe = IsNovaSafe(Self);
	if (!Self->IsChargingThrow())
	{
		if (!bSafe)
		{
			// Too dangerous to stand still for it: use the other ball meanwhile.
			if (Self->GetCarriedBallCount() >= 2 && Self->GetCarriedBallType(1) != EChaosImpactBallType::Nova)
			{
				Self->RequestBallSwap();
			}
			return;
		}
		if (Now >= NextThrowAt && !Self->IsDashing() && !Self->IsThrowReleasePending())
		{
			Self->BeginThrowInput();
			ChargeStartedAt = Now;
		}
		return;
	}
	if (!bSafe)
	{
		Self->CancelChargingThrow();
		NextThrowAt = Now + 0.3f;
		return;
	}
	const float Alpha = Self->GetThrowChargeAlpha();
	// Aimed at where they will be when it comes down.
	const FVector Toward = PredictTargetAt(Target, 1.6f) - Self->GetActorLocation();
	Self->SetAIAimDirection(Toward.GetSafeNormal2D());
	FVector Landing;
	float Radius = 0.0f;
	if (!Self->PredictThrowLanding(Alpha, Landing, Radius))
	{
		return;
	}
	const float Flight = ChaosImpactBallTypes::NovaFlightSeconds + AChaosImpactHazardZone::NovaExplodeAfter + Self->GetThrowReleaseDelay();
	const FVector There = PredictTargetAt(Target, Flight);
	const float Need = Radius + Target->GetCapsuleComponent()->GetScaledCapsuleRadius() - static_cast<float>(FVector::Dist2D(Landing, There));
	const float Reach = Target->GetCharacterMovement()->MaxWalkSpeed * FMath::Max(0.0f, Flight - SureShotReactionSeconds)
		+ (Target->GetDashReadyInSeconds() < Flight ? Target->GetDashDistance() : 0.0f);
	const float Charged = Now - ChargeStartedAt;
	// Let go once they cannot get out from under it; after a long full charge, whenever they are under it at all.
	if (Need > Reach + 20.0f || (Alpha >= 1.0f && Charged > ChaosImpactBallTypes::NovaChargeSeconds + 2.0f && Need > 0.0f))
	{
		Self->EndThrowInput();
		NextThrowAt = Now + 0.3f;
	}
	else if (Charged > ChaosImpactBallTypes::NovaChargeSeconds + 5.0f)
	{
		Self->CancelChargingThrow();
		NextThrowAt = Now + 0.5f;
	}
}

float AChaosImpactCPUController::GetHazardAt(const AChaosImpactCharacter* Self, const FVector& Point) const
{
	FCpuPartTimer PartTimer(5);
	UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0f;
	}
	const float Body = Self->GetCapsuleComponent()->GetScaledCapsuleRadius();
	float Danger = 0.0f;
	if (HazardSnapshot.At != World->GetTimeSeconds())
	{
		RefreshHazardSnapshot(Self);
	}
	const FVector2D Flat(Point.X, Point.Y);
	for (const FHazardSnapshot::FZone& Zone : HazardSnapshot.Zones)
	{
		const float Distance = static_cast<float>(FVector2D::Distance(Flat, Zone.Center));
		const float Reach = Zone.Radius + Body;
		switch (Zone.Type)
		{
		case EChaosImpactBallType::Fire:
			Danger += Distance < Reach + 50.0f ? 3.0f : 0.0f;
			break;
		case EChaosImpactBallType::Black:
			// Its pull is faster than walking: inside it at all means dashing out.
			Danger += Distance < Reach
				? 3.0f + (Distance < AChaosImpactHazardZone::BlackHoleBurnRadius + 120.0f ? 4.0f : 0.0f) : 0.0f;
			break;
		case EChaosImpactBallType::Smoke:
			Danger += Distance < Reach + 40.0f ? 2.0f : 0.0f;
			break;
		case EChaosImpactBallType::Ice:
			Danger += Distance < Reach ? 0.6f : 0.0f;
			break;
		case EChaosImpactBallType::Nova:
			// Spinning, then a ball of fire as wide as the blast: get well clear until it has shrunk away.
			Danger += Zone.Age < AChaosImpactHazardZone::NovaFireGoneAfter && Distance < Reach + 150.0f ? 8.0f : 0.0f;
			break;
		case EChaosImpactBallType::Mine:
			// An opponent's mine: not near enough to set it off; once set off, out of its blast (Age 1).
			Danger += Distance < Reach + 40.0f ? (Zone.Age > 0.0f ? 6.0f : 3.0f) : 0.0f;
			break;
		case EChaosImpactBallType::Barrier:
			// An opponent's wall of light: walking into it hurts.
			Danger += Distance < Reach ? 2.0f : 0.0f;
			break;
		default:
			break;
		}
	}
	// Tornadoes: where each is and where it is going.
	for (const FVector2D& Center : HazardSnapshot.Tornadoes)
	{
		Danger += FVector2D::Distance(Flat, Center) < AChaosImpactTornado::CatchRadius + Body + 160.0f ? 3.0f : 0.0f;
	}
	// A nova being charged: where it will come down, as big as it may yet grow.
	for (const FVector& Landing : HazardSnapshot.NovaLandings)
	{
		Danger += FVector2D::Distance(Flat, FVector2D(Landing.X, Landing.Y)) < Landing.Z + Body + 150.0f ? 5.0f : 0.0f;
	}
	// Outside a closing area (バトルロイヤル's, a sudden death's).
	if (const AChaosImpactSuddenDeathZone* Area = HazardSnapshot.Area.Get())
	{
		Danger += FVector::Dist2D(Point, Area->GetCenterFor(HazardSnapshot.AreaRadius)) > HazardSnapshot.AreaRadius - 40.0f ? 5.0f : 0.0f;
	}
	// Off the stage's edge (each square looked at once: the floor does not move).
	// The stage's own gimmick (a train coming down the 1v1 subway's track).
	if (const AChaosImpactGameMode* StageMode = World->GetAuthGameMode<AChaosImpactGameMode>())
	{
		if (const AChaosImpactStageBase* Stage = StageMode->GetVersusStage())
		{
			Danger += Stage->GetGimmickDanger(Point);
		}
	}
	const FIntVector Cell(FMath::FloorToInt(Point.X / 50.0), FMath::FloorToInt(Point.Y / 50.0), FMath::FloorToInt(Point.Z / 120.0));
	TMap<FIntVector, bool>& FloorCells = GetCPUFloorCells(World);
	bool* bKnown = FloorCells.Find(Cell);
	if (!bKnown)
	{
		FHitResult Floor;
		FCollisionQueryParams Parameters(SCENE_QUERY_STAT(ChaosImpactCPUFloor), false, Self);
		const bool bFloor = World->LineTraceSingleByObjectType(Floor, Point + FVector(0.0f, 0.0f, 60.0f), Point - FVector(0.0f, 0.0f, 500.0f),
			FCollisionObjectQueryParams(ECC_WorldStatic), Parameters);
		bKnown = &FloorCells.Add(Cell, bFloor);
	}
	if (!*bKnown)
	{
		Danger += 8.0f;
	}
	return Danger;
}

void AChaosImpactCPUController::RefreshHazardSnapshot(const AChaosImpactCharacter* Self) const
{
	UWorld* World = GetWorld();
	HazardSnapshot.At = World ? World->GetTimeSeconds() : 0.0f;
	HazardSnapshot.Zones.Reset();
	HazardSnapshot.Tornadoes.Reset();
	HazardSnapshot.NovaLandings.Reset();
	HazardSnapshot.Area = Self ? FindArea(Self->GetActorLocation()) : nullptr;
	HazardSnapshot.AreaRadius = HazardSnapshot.Area.IsValid() ? HazardSnapshot.Area->GetRadius() : 0.0f;
	if (!World || !Self)
	{
		return;
	}
	for (TActorIterator<AChaosImpactHazardZone> It(World); It; ++It)
	{
		const AChaosImpactHazardZone* Zone = *It;
		if (Zone->GetSourcePawn() == Self || AChaosImpactGameState::AreTeammates(World, Zone->GetSourcePawn(), Self)
			|| Zone->GetAge() > Zone->GetActiveSeconds())
		{
			continue;
		}
		FHazardSnapshot::FZone& Entry = HazardSnapshot.Zones.AddDefaulted_GetRef();
		Entry.Center = FVector2D(Zone->GetActorLocation().X, Zone->GetActorLocation().Y);
		Entry.Radius = Zone->GetRadius();
		Entry.Age = Zone->GetAge();
		Entry.Type = Zone->GetZoneType();
	}
	// An opponent's mine (its trigger's reach; set off, its blast's) and barrier.
	for (TActorIterator<AChaosImpactGadget> It(World); It; ++It)
	{
		const AChaosImpactGadget* Gadget = *It;
		if ((!Gadget->IsMine() && !Gadget->IsBarrier()) || Gadget->HasEnded() || Gadget->GetSourcePawn() == Self
			|| AChaosImpactGameState::AreTeammates(World, Gadget->GetSourcePawn(), Self))
		{
			continue;
		}
		FHazardSnapshot::FZone& Entry = HazardSnapshot.Zones.AddDefaulted_GetRef();
		Entry.Center = FVector2D(Gadget->GetActorLocation().X, Gadget->GetActorLocation().Y);
		const bool bLit = Gadget->IsMine() && Gadget->GetState().TriggeredAt > 0.0;
		Entry.Radius = Gadget->IsBarrier() ? AChaosImpactGadget::BarrierWidth * 0.5f
			: bLit ? AChaosImpactGadget::MineBlastRadius : AChaosImpactGadget::MineTriggerRadius;
		Entry.Age = bLit ? 1.0f : 0.0f;
		Entry.Type = Gadget->IsMine() ? EChaosImpactBallType::Mine : EChaosImpactBallType::Barrier;
	}
	// ソロ: a stage's hazard warned or striking (a geyser, the lighthouse's line, a track a train is coming down) is as bad
	// as burning ground.
	TArray<FVector> Stage;
	AChaosImpactSoloGimmick::GetDangerCircles(World, Stage);
	for (const FVector& Circle : Stage)
	{
		FHazardSnapshot::FZone& Entry = HazardSnapshot.Zones.AddDefaulted_GetRef();
		Entry.Center = FVector2D(Circle.X, Circle.Y);
		Entry.Radius = static_cast<float>(Circle.Z);
		Entry.Type = EChaosImpactBallType::Fire;
	}
	for (TActorIterator<AChaosImpactTornado> It(World); It; ++It)
	{
		const AChaosImpactTornado* Tornado = *It;
		if (!Tornado->IsActive() || Tornado->GetSourcePawn() == Self
			|| AChaosImpactGameState::AreTeammates(World, Tornado->GetSourcePawn(), Self))
		{
			continue;
		}
		for (const float Ahead : {0.0f, 0.5f, 1.0f})
		{
			const FVector Center = Tornado->GetCenter() + Tornado->GetTravelDirection() * Tornado->GetTravelSpeed() * Ahead;
			HazardSnapshot.Tornadoes.Add(FVector2D(Center.X, Center.Y));
		}
	}
	for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
	{
		const AChaosImpactCharacter* Other = *It;
		float Seconds = 0.0f;
		if (Other == Self || !Other->IsChargingNova() || AChaosImpactGameState::AreTeammates(World, Other, Self)
			|| !Other->GetPresentedCharge(Seconds))
		{
			continue;
		}
		FVector Landing;
		float Radius = 0.0f;
		if (Other->PredictThrowLanding(FMath::Min(Seconds / ChaosImpactBallTypes::NovaChargeSeconds + 0.3f, 1.0f), Landing, Radius))
		{
			HazardSnapshot.NovaLandings.Add(FVector(Landing.X, Landing.Y, Radius));
		}
	}
}

FVector AChaosImpactCPUController::ChooseSafeDirection(const AChaosImpactCharacter* Self, const FVector& Desired) const
{
	FCpuPartTimer PartTimer(4);
	const FVector Location = Self->GetActorLocation();
	const float Here = GetHazardAt(Self, Location);
	const FVector Wanted = Desired.GetSafeNormal2D();
	if (Here <= 0.0f && CountArmedThreats(Self) < 2 && (Wanted.IsNearlyZero()
		|| GetHazardAt(Self, Location + Wanted * FMath::Min(GetFreeTravel(Location, Wanted, 300.0f), 280.0f)) <= 0.0f))
	{
		return Desired;
	}
	FVector Best = Wanted;
	float BestScore = -TNumericLimits<float>::Max();
	// Outnumbered, the spot itself matters: as few armed opponents with a clear line to it as can be.
	const bool bOutnumbered = CountArmedThreats(Self) >= 2;
	for (int32 Candidate = 0; Candidate < 16; ++Candidate)
	{
		const FVector Direction = FVector::ForwardVector.RotateAngleAxis(Candidate * 22.5f, FVector::UpVector);
		const float Free = GetFreeTravel(Location, Direction, 320.0f);
		const FVector Spot = Location + Direction * FMath::Min(Free, 280.0f);
		const float Ahead = GetHazardAt(Self, Spot) + (bOutnumbered ? GetExposureAt(Self, Spot) : 0.0f);
		// Outnumbered, getting behind cover counts for more than the way it wanted to go.
		const float Score = (Wanted.IsNearlyZero() ? 0.0f : static_cast<float>(FVector::DotProduct(Direction, Wanted)) * 1.2f)
			- Ahead * (bOutnumbered ? 2.4f : 1.6f) - (Free < 120.0f ? 0.8f : 0.0f);
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = Direction;
		}
	}
	return Best;
}

const AChaosImpactCPUController::FOpponentModel* AChaosImpactCPUController::FindModel(const AChaosImpactCharacter* Target) const
{
	return Models.Find(TWeakObjectPtr<AChaosImpactCharacter>(const_cast<AChaosImpactCharacter*>(Target)));
}

void AChaosImpactCPUController::CollectActiveBurns(const AChaosImpactCharacter* Self)
{
	ActiveBurns.Reset();
	for (TActorIterator<AChaosImpactHazardZone> It(GetWorld()); It; ++It)
	{
		const AChaosImpactHazardZone* Zone = *It;
		if (Zone->GetSourcePawn() == Self || AChaosImpactGameState::AreTeammates(GetWorld(), Zone->GetSourcePawn(), Self)
			|| Zone->GetAge() > Zone->GetActiveSeconds())
		{
			continue;
		}
		const FVector Where = Zone->GetActorLocation();
		if (Zone->GetZoneType() == EChaosImpactBallType::Fire)
		{
			ActiveBurns.Add(FVector4(Where.X, Where.Y, Where.Z, Zone->GetRadius() + LearnedBurstMargin * 0.3f));
		}
		else if (Zone->GetZoneType() == EChaosImpactBallType::Black)
		{
			ActiveBurns.Add(FVector4(Where.X, Where.Y, Where.Z, AChaosImpactHazardZone::BlackHoleBurnRadius + 40.0f));
		}
		else if (Zone->GetZoneType() == EChaosImpactBallType::Nova && Zone->GetAge() < AChaosImpactHazardZone::NovaFireGoneAfter)
		{
			ActiveBurns.Add(FVector4(Where.X, Where.Y, Where.Z, Zone->GetRadius() + 120.0f));
		}
	}
}

int32 AChaosImpactCPUController::CountArmedThreats(const AChaosImpactCharacter* Self) const
{
	int32 Count = 0;
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		const AChaosImpactCharacter* Other = *It;
		if (Other != Self && !Other->IsEliminated() && Other->GetCarriedBallCount() > 0
			&& !AChaosImpactGameState::AreTeammates(GetWorld(), Other, Self)
			&& FVector::Dist2D(Other->GetActorLocation(), Self->GetActorLocation()) < 1600.0f && LineOfSightTo(Other))
		{
			++Count;
		}
	}
	return Count;
}

float AChaosImpactCPUController::GetExposureAt(const AChaosImpactCharacter* Self, const FVector& Point) const
{
	float Exposure = 0.0f;
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		const AChaosImpactCharacter* Other = *It;
		if (Other == Self || Other->IsEliminated() || Other->GetCarriedBallCount() <= 0
			|| AChaosImpactGameState::AreTeammates(GetWorld(), Other, Self))
		{
			continue;
		}
		const float Distance = static_cast<float>(FVector::Dist2D(Other->GetActorLocation(), Point));
		if (Distance > 1800.0f)
		{
			continue;
		}
		FHitResult Hit;
		FCollisionQueryParams Parameters(SCENE_QUERY_STAT(ChaosImpactCPUExposure), false, Self);
		Parameters.AddIgnoredActor(Other);
		if (GetWorld()->LineTraceSingleByObjectType(Hit, Other->GetActorLocation(), Point + FVector(0.0f, 0.0f, 20.0f),
			FCollisionObjectQueryParams(ECC_WorldStatic), Parameters))
		{
			// Behind cover from this one.
			continue;
		}
		Exposure += 1.2f * (1.0f - Distance / 1800.0f);
	}
	return Exposure;
}

float AChaosImpactCPUController::GetSafeMargin() const
{
	return EvasionSafeMargin + (bPerfect ? LearnedDodgeMargin : 0.0f);
}

void AChaosImpactCPUController::NoteThrowAt(const AChaosImpactCharacter* Target, const FVector& Direction, const float Now)
{
	if (!Target)
	{
		return;
	}
	FOpponentModel& Model = Models.FindOrAdd(const_cast<AChaosImpactCharacter*>(Target));
	Model.WatchSince = Now;
	Model.WatchVelocity = Target->GetVelocity();
	Model.WatchSide = FVector::CrossProduct(FVector::UpVector, Direction.GetSafeNormal2D());
}

void AChaosImpactCPUController::UpdateLearning(const AChaosImpactCharacter* Self, const float Now)
{
	FCpuPartTimer PartTimer(9);
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (TActorIterator<AChaosImpactCharacter> It(World); It; ++It)
	{
		AChaosImpactCharacter* Other = *It;
		if (Other == Self || AChaosImpactGameState::AreTeammates(World, Other, Self))
		{
			continue;
		}
		FOpponentModel& Model = Models.FindOrAdd(Other);
		if (Other->IsEliminated())
		{
			Model.Predictions.Reset();
			Model.WatchSince = -1.0;
			continue;
		}
		// How far off reading its movement turns out: a look-ahead now, checked when the time comes.
		for (int32 Index = Model.Predictions.Num() - 1; Index >= 0; --Index)
		{
			if (Now >= Model.Predictions[Index].Key)
			{
				const float Error = static_cast<float>(FVector::Dist2D(Model.Predictions[Index].Value, Other->GetActorLocation()));
				// A respawn is not a move.
				if (Error < 1500.0f)
				{
					Model.PredictionError = FMath::Lerp(Model.PredictionError, Error, 0.08f);
				}
				Model.Predictions.RemoveAt(Index);
			}
		}
		if (Now >= Model.NextPredictionAt && Model.Predictions.Num() < 8)
		{
			Model.Predictions.Add(TPair<double, FVector>(Now + 0.4, PredictTargetAt(Other, 0.4f)));
			Model.NextPredictionAt = Now + 0.1;
		}
		// Answering a throw: how soon it moved, and whether with a dash.
		if (Model.WatchSince >= 0.0)
		{
			const float Since = static_cast<float>(Now - Model.WatchSince);
			const FVector Velocity = Other->GetVelocity();
			const bool bDashed = Other->IsDashing();
			// Getting out of its way means moving across the throw: a sidestep that was not there before it came.
			const float Across = static_cast<float>(FMath::Abs(FVector::DotProduct(Velocity, Model.WatchSide)
				- FVector::DotProduct(Model.WatchVelocity, Model.WatchSide)));
			const bool bSidestepped = Across > 300.0f;
			if (Since >= 0.06f && (bDashed || bSidestepped))
			{
				// Quicker than thought counts at once; slower only a little at a time. (Nobody answers within a tenth
				// of a second: faster than that was a step already under way.)
				Model.ReactionSeconds = FMath::Clamp(FMath::Lerp(Model.ReactionSeconds, Since, Since < Model.ReactionSeconds ? 0.4f : 0.12f),
					0.1f, 0.4f);
				Model.DashAnswerRate = FMath::Lerp(Model.DashAnswerRate, bDashed ? 1.0f : 0.0f, 0.25f);
				++Model.ThrowsSeen;
				Model.WatchSince = -1.0;
				UE_LOG(LogTemp, Log, TEXT("PERFECTCPU %s reads %s: reacts in %.2fs, dashes %.0f%%, moves %.0fcm off a 0.4s read"),
					*GetName(), *Other->GetName(), Model.ReactionSeconds, Model.DashAnswerRate * 100.0f, Model.PredictionError);
			}
			else if (Since > 0.9f)
			{
				// It did nothing at all about it.
				Model.DashAnswerRate = FMath::Lerp(Model.DashAnswerRate, 0.0f, 0.25f);
				++Model.ThrowsSeen;
				Model.WatchSince = -1.0;
			}
		}
	}

	// Something got through: learn from what it was.
	const float Health = Self->GetHealth();
	if (!Self->IsEliminated() && LastSelfHealth > 0.0f && Health < LastSelfHealth && Now - LastLearnedHitAt > 0.2)
	{
		LastLearnedHitAt = Now;
		++HitsTaken;
		const AActor* Cause = Self->GetLastDamageCauser();
		const AChaosImpactBall* Ball = Cast<AChaosImpactBall>(Cause);
		const AChaosImpactHazardZone* Zone = Cast<AChaosImpactHazardZone>(Cause);
		if (Zone)
		{
			// Caught in a blast or on burning ground: give blasts and hazards more room from now on.
			LearnedBurstMargin = FMath::Min(LearnedBurstMargin + 30.0f, 120.0f);
		}
		else
		{
			// A ball got through: dodge wider, dash sooner, look further ahead.
			LearnedDodgeMargin = FMath::Min(LearnedDodgeMargin + 8.0f, 32.0f);
			LearnedDashLead = FMath::Min(LearnedDashLead + 0.02f, 0.06f);
			LearnedHorizonBonus = FMath::Min(LearnedHorizonBonus + 0.15f, 0.6f);
		}
		UE_LOG(LogTemp, Log, TEXT("PERFECTCPU %s learned from a hit by %s (%s): dodge +%.0f, dash lead +%.2f, blast +%.0f"),
			*GetName(), Ball ? ChaosImpactBallTypes::GetInternalName(Ball->GetBallType())
				: Zone ? ChaosImpactBallTypes::GetInternalName(Zone->GetZoneType()) : TEXT("something"),
			Zone ? TEXT("blast") : TEXT("ball"), LearnedDodgeMargin, LearnedDashLead, LearnedBurstMargin);
		// (What it was doing when it was hit: for reading a match's log.)
		UE_LOG(LogTemp, Log, TEXT("CPUHITSTATE %s %s: hp %.0f stamina %.1f dash %.2f busy %.2f balls %d charging %d onheal %d placingheal %d snowgrow %d snowrush %d threats %d evading %d"),
			*GetName(), bLegacyTactics ? TEXT("old") : TEXT("new"), Health, Self->GetStamina(), Self->GetDashReadyInSeconds(), GetHelplessSeconds(Self),
			Self->GetCarriedBallCount(), Self->IsChargingThrow() ? 1 : 0,
			OwnHealSpot.IsValid() && FVector::Dist2D(OwnHealSpot->GetActorLocation(), Self->GetActorLocation()) < 160.0f ? 1 : 0, bPlacingHeal ? 1 : 0,
			bMasterSnowGrow ? 1 : 0, bMasterSnowRush ? 1 : 0, CountArmedThreats(Self), Now < EvadeUntil ? 1 : 0);
	}
	LastSelfHealth = Self->IsEliminated() ? -1.0f : Health;
}

bool AChaosImpactCPUController::HasClearShotFrom(const FVector& Point, const AChaosImpactCharacter* Self,
	const AChaosImpactCharacter* Target) const
{
	if (!GetWorld() || !Self || !Target)
	{
		return false;
	}
	FCollisionQueryParams Parameters(SCENE_QUERY_STAT(ChaosImpactCPUClearShot), false, Self);
	Parameters.AddIgnoredActor(Target);
	const FVector From(Point.X, Point.Y, Point.Z - Self->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + LearnedReleaseHeight);
	FHitResult Hit;
	return !GetWorld()->SweepSingleByObjectType(Hit, From, Target->GetActorLocation(), FQuat::Identity,
		FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(BallRadius), Parameters);
}

bool AChaosImpactCPUController::FindVantagePoint(const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target,
	const float Ideal, FVector& OutPoint) const
{
	FCpuPartTimer PartTimer(6);
	const FVector Location = Self->GetActorLocation();
	const FVector TargetLocation = Target->GetActorLocation();
	// Points it can walk straight to (nothing in the way), on the floor, out of hazards.
	const auto Reachable = [this, Self](const FVector& From, const FVector& Direction, const float Distance, FVector& OutWhere)
	{
		if (GetFreeTravel(From, Direction, Distance) < Distance * 0.97f)
		{
			return false;
		}
		OutWhere = From + Direction * Distance;
		return GetHazardAt(Self, OutWhere) < 1.0f;
	};
	// Every place it might go, best first (scored without looking: near, and at its preferred distance from the target);
	// then looked at in that order until one will do. The first that does is the best of them.
	struct FCandidate
	{
		float Score;
		FVector Corner;
		FVector Onward;
		float Ring;
		float Leg;
	};
	TArray<FCandidate, TInlineAllocator<128>> Straight;
	static constexpr float Rings[] = {250.0f, 500.0f, 800.0f, 1100.0f};
	for (const float Ring : Rings)
	{
		for (int32 Step = 0; Step < 16; ++Step)
		{
			const FVector Direction = FVector::ForwardVector.RotateAngleAxis(Step * 22.5f, FVector::UpVector);
			const FVector Point = Location + Direction * Ring;
			Straight.Add({Ring + FMath::Abs(static_cast<float>(FVector::Dist2D(Point, TargetLocation)) - Ideal) * 0.6f, Direction, FVector::ZeroVector, Ring, 0.0f});
		}
	}
	Straight.Sort([](const FCandidate& A, const FCandidate& B) { return A.Score < B.Score; });
	int32 Looked = 0;
	for (const FCandidate& Candidate : Straight)
	{
		FVector Point;
		if (++Looked > 40)
		{
			break;
		}
		if (Reachable(Location, Candidate.Corner, Candidate.Ring, Point) && HasClearShotFrom(Point, Self, Target))
		{
			OutPoint = Point;
			return true;
		}
	}
	// Nothing straight ahead: two legs, round the corner; head for the first (corners worked out once each).
	TArray<FCandidate, TInlineAllocator<256>> Bent;
	for (const float Ring : {400.0f, 800.0f})
	{
		for (int32 Step = 0; Step < 16; ++Step)
		{
			const FVector Direction = FVector::ForwardVector.RotateAngleAxis(Step * 22.5f, FVector::UpVector);
			FVector Corner;
			if (!Reachable(Location, Direction, Ring, Corner))
			{
				continue;
			}
			for (int32 Turn = 0; Turn < 12; ++Turn)
			{
				const FVector Onward = FVector::ForwardVector.RotateAngleAxis(Turn * 30.0f, FVector::UpVector);
				for (const float Leg : {400.0f, 800.0f})
				{
					const FVector Point = Corner + Onward * Leg;
					Bent.Add({Ring + Leg + FMath::Abs(static_cast<float>(FVector::Dist2D(Point, TargetLocation)) - Ideal) * 0.6f, Corner, Onward, Ring, Leg});
				}
			}
		}
	}
	Bent.Sort([](const FCandidate& A, const FCandidate& B) { return A.Score < B.Score; });
	Looked = 0;
	for (const FCandidate& Candidate : Bent)
	{
		FVector Point;
		if (++Looked > 48)
		{
			break;
		}
		if (Reachable(Candidate.Corner, Candidate.Onward, Candidate.Leg, Point) && HasClearShotFrom(Point, Self, Target))
		{
			OutPoint = Candidate.Corner;
			return true;
		}
	}
	return false;
}

// ---------------------------------------------------------------------------------------------
// Hazards on the floor, and teamwork (2026-11-23)

bool AChaosImpactCPUController::IsTeamPlay() const
{
	const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
#if !UE_BUILD_SHIPPING
	// (Development: -CIDevNoTeamwork plays as before it, for comparison.)
	static const bool bDevOff = FParse::Param(FCommandLine::Get(), TEXT("CIDevNoTeamwork"));
	if (bDevOff)
	{
		return false;
	}
#endif
	return Match && Match->Rules.IsTeamBattle();
}

const AChaosImpactCharacter* AChaosImpactCPUController::FindFlankMate(const AChaosImpactCharacter* Self, const AChaosImpactCharacter* Target) const
{
	if (!Self || !Target || !IsTeamPlay())
	{
		return nullptr;
	}
	const AChaosImpactCharacter* Best = nullptr;
	float BestDistance = 1500.0f;
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		const AChaosImpactCharacter* Mate = *It;
		if (Mate == Self || Mate->IsEliminated() || !AChaosImpactGameState::AreTeammates(GetWorld(), Mate, Self))
		{
			continue;
		}
		// After the same one: a CPU set on them, or anyone of the team near them.
		const AChaosImpactCPUController* MateBrain = Cast<AChaosImpactCPUController>(Mate->GetController());
		const float Distance = static_cast<float>(FVector::Dist2D(Mate->GetActorLocation(), Target->GetActorLocation()));
		const bool bSame = MateBrain ? MateBrain->CurrentTarget.Get() == Target : Distance < 1100.0f;
		if (bSame && Distance < BestDistance)
		{
			BestDistance = Distance;
			Best = Mate;
		}
	}
	return Best;
}

void AChaosImpactCPUController::ApplyHazardGuard(AChaosImpactCharacter* Self, const float Now, const bool bEvading)
{
	// (A dodge under way is left alone: its own way out, and its dash.)
	if (!Self || bEvading || Self->IsDashing() || Now < EvadeUntil || Now < EscapeUntil)
	{
		return;
	}
#if !UE_BUILD_SHIPPING
	// (Development: -CIDevNoHazardGuard plays as before it, for comparison.)
	static const bool bDevOff = FParse::Param(FCommandLine::Get(), TEXT("CIDevNoHazardGuard"));
	if (bDevOff)
	{
		return;
	}
#endif
	const FVector Location = Self->GetActorLocation();
	const float Here = GetHazardAt(Self, Location);
	HazardSince = Here >= 1.0f ? (HazardSince < 0.0f ? Now : HazardSince) : -1.0f;
	// How soon it is noticed, by strength; the weakest also never looks ahead (it only walks out once it is in it).
	const bool bWeak = Difficulty == ChaosImpactMatch::CPULevelWeak;
	const float Reaction = bPerfect ? 0.0f : bWeak ? 0.45f : Difficulty == ChaosImpactMatch::CPULevelNormal ? 0.18f : 0.08f;
	const bool bInside = Here >= 1.0f && Now - HazardSince >= Reaction;
	FVector Wanted = DesiredMoveDirection.GetSafeNormal2D();
	if (!bInside)
	{
		if (bWeak || Wanted.IsNearlyZero() || DesiredMoveScale <= 0.01f)
		{
			return;
		}
		// About to walk into it: round it instead.
		const float Free = FMath::Min(GetFreeTravel(Location, Wanted, 300.0f), 260.0f);
		if (GetHazardAt(Self, Location + Wanted * Free) < 1.0f && GetHazardAt(Self, Location + Wanted * Free * 0.5f) < 1.0f)
		{
			return;
		}
	}
	FVector Safe = ChooseSafeDirection(Self, Wanted);
	if (bInside)
	{
		// In it: the shortest way out, looked for further off than a step (a fire round its feet is wider than one).
		float BestScore = -TNumericLimits<float>::Max();
		for (int32 Candidate = 0; Candidate < 16; ++Candidate)
		{
			const FVector Direction = FVector::ForwardVector.RotateAngleAxis(Candidate * 22.5f, FVector::UpVector);
			const float Free = GetFreeTravel(Location, Direction, 520.0f);
			float Score = (Wanted.IsNearlyZero() ? 0.0f : static_cast<float>(FVector::DotProduct(Direction, Wanted)) * 0.4f) - (Free < 160.0f ? 3.0f : 0.0f);
			for (const float Reach : {200.0f, 340.0f, 480.0f})
			{
				Score -= GetHazardAt(Self, Location + Direction * FMath::Min(Free, Reach)) * (Reach < 300.0f ? 0.6f : 1.0f);
			}
			if (Score > BestScore)
			{
				BestScore = Score;
				Safe = Direction;
			}
		}
	}
	if (Safe.IsNearlyZero())
	{
		return;
	}
	DesiredMoveDirection = SteerAroundObstacles(Location, Safe.GetSafeNormal2D(), Now);
	if (bInside)
	{
		DesiredMoveScale = 1.0f;
		// A black hole pulls faster than a walk, the middle of a fire burns on: dashed out of (the weakest only from deep in).
		if (Here >= (bWeak ? 6.0f : 3.0f) && Now >= NextHazardDashAt && Self->CanDashNow() && Self->GetStamina() >= 1.0f
			&& GetFreeTravel(Location, DesiredMoveDirection, 400.0f) > Self->GetDashDistance() * 0.7f)
		{
			Self->RequestAIDash(DesiredMoveDirection);
			NextHazardDashAt = Now + (bWeak ? 1.6f : 0.9f);
		}
	}
	else
	{
		DesiredMoveScale = FMath::Max(DesiredMoveScale, 0.8f);
	}
}

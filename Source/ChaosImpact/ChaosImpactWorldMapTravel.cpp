// The world map's journey (2026-11-22, the worlds of five): like the maps of the Mario games, a direction pushed on a
// stage sends the player running flat out along the open path that way to the next stage (holding it, on to the next);
// picking a stage plays its way in (a hop, a pillar of light, the camera closing in, the screen shutting on the player)
// before the level loads; going into another world shows its name across the screen, a world's boss beaten shows WORLD
// CLEAR before the next world comes out of the fog, and the gate to the other map goes through a flash of white.
#include "ChaosImpactWorldMap.h"

#include "ChaosImpactCharacter.h"
#include "ChaosImpactFxKit.h"
#include "ChaosImpactLoadingScreen.h"
#include "ChaosImpactMusic.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactSettings.h"
#include "ChaosImpactSfx.h"
#include "ChaosImpactSoloStages.h"
#include "Camera/CameraActor.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
	/** Running between stages, out of the walking speed. */
	constexpr float DashSpeedScale = 4.6f;
	/** Off at once and stopping on the spot (a sprint, not a walk): the run's acceleration and braking. */
	constexpr float DashAcceleration = 12000.0f;
	/** How long the way into a stage plays before it loads (and the shutting circle within it). */
	constexpr float EnterSeconds = 1.25f;
	constexpr float IrisFrom = 0.35f;
	/** A world's name across the screen: in, held, out. */
	constexpr float BannerSeconds = 2.6f;
}

void AChaosImpactWorldMap::BeginDash(const int32 Target)
{
	AChaosImpactCharacter* Player = GetPlayer();
	if (!Player || !HasNode(Target) || Target == FocusedNode)
	{
		return;
	}
	RouteTo(Target);
	if (AutoRoute.Num() == 0)
	{
		return;
	}
	bDashing = true;
	DashTarget = Target;
	Player->SetExplorationMode(true, DashSpeedScale);
	if (UCharacterMovementComponent* Movement = Player->GetCharacterMovement())
	{
		if (SavedAcceleration < 0.0f)
		{
			SavedAcceleration = Movement->MaxAcceleration;
			SavedBraking = Movement->BrakingDecelerationWalking;
		}
		Movement->MaxAcceleration = DashAcceleration;
		Movement->BrakingDecelerationWalking = DashAcceleration;
	}
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MapDash);
}

int32 AChaosImpactWorldMap::PickDashTarget(const FVector& Direction) const
{
	// From the stage underfoot, the open path whose way out points most nearly where the stick does.
	if (!FocusedNode || Direction.IsNearlyZero())
	{
		return 0;
	}
	const int32 Here = NodeIndex(FocusedNode);
	if (Here == INDEX_NONE)
	{
		return 0;
	}
	const FVector2D From = Nodes[Here].At;
	const FVector2D Want = FVector2D(GetActorTransform().InverseTransformVectorNoScale(Direction)).GetSafeNormal();
	int32 Best = 0;
	float BestDot = 0.35f;
	for (const FEdge& Edge : Edges)
	{
		if (!Edge.bOpen || (Edge.From != FocusedNode && Edge.To != FocusedNode) || Edge.Points.Num() < 2)
		{
			continue;
		}
		const int32 Other = Edge.From == FocusedNode ? Edge.To : Edge.From;
		const int32 OtherIndex = NodeIndex(Other);
		if (OtherIndex == INDEX_NONE || !Nodes[OtherIndex].bRevealed || Nodes[OtherIndex].Reveal < 0.99f)
		{
			continue;
		}
		// The way out: to the first point of the path well clear of the pedestal (a road bends near its ends).
		FVector2D Out = FVector2D::ZeroVector;
		const int32 Count = Edge.Points.Num();
		for (int32 Step = 1; Step < Count; ++Step)
		{
			const FVector2D P(Edge.From == FocusedNode ? Edge.Points[Step] : Edge.Points[Count - 1 - Step]);
			Out = P - From;
			if (Out.Size() > NodeRadius * 1.8f)
			{
				break;
			}
		}
		const float Dot = static_cast<float>(FVector2D::DotProduct(Out.GetSafeNormal(), Want));
		if (Dot > BestDot)
		{
			BestDot = Dot;
			Best = Other;
		}
	}
	return Best;
}

void AChaosImpactWorldMap::UpdateTravel(AChaosImpactCharacter* Player, const float DeltaSeconds)
{
	const double Now = FPlatformTime::Seconds();
	if (bDashing)
	{
		// Dust kicked up behind, a puff every few steps.
		if (Now - LastDustAt > 0.07)
		{
			LastDustAt = Now;
			const FVector Feet = Player->GetActorLocation() - FVector(0.0f, 0.0f, Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - 6.0f);
			if (AChaosImpactFxKit* Fx = AChaosImpactFxKit::Spawn(this, Feet))
			{
				FChaosImpactFxPiece Puff;
				Puff.Life = 0.45f;
				Puff.SizeFrom = 50.0f;
				Puff.SizeTo = 130.0f;
				Puff.Color = GetTheme().Dust;
				Puff.CoreColor = FLinearColor(1.0f, 0.97f, 0.9f);
				Puff.Intensity = 0.6f;
				Puff.Attack = 0.05f;
				Fx->Add(Puff);
			}
		}
		if (AutoRoute.Num() == 0)
		{
			// Arrived: a ring on the pedestal, the walking speed back.
			bDashing = false;
			DashArrivedAt = Now;
			Player->SetExplorationMode(true, 0.0f);
			if (UCharacterMovementComponent* Movement = Player->GetCharacterMovement(); Movement && SavedAcceleration >= 0.0f)
			{
				Movement->MaxAcceleration = SavedAcceleration;
				Movement->BrakingDecelerationWalking = SavedBraking;
				Movement->StopMovementImmediately();
			}
			if (AChaosImpactFxKit* Fx = AChaosImpactFxKit::Spawn(this, GetNodeLocation(DashTarget) + FVector(0.0f, 0.0f, 4.0f)))
			{
				FChaosImpactFxPiece Ring;
				Ring.Look = EChaosImpactFxLook::Ring;
				Ring.Life = 0.4f;
				Ring.SizeFrom = 260.0f;
				Ring.SizeTo = 560.0f;
				Ring.RingFrom = 0.25f;
				Ring.RingTo = 0.9f;
				Ring.RingWidth = 0.08f;
				Ring.Color = GetTheme().Ring;
				Ring.CoreColor = FLinearColor(1.0f, 0.97f, 0.85f);
				Ring.Intensity = 2.0f;
				Fx->Add(Ring);
			}
			// (2026-11-22) The road's end: straight on along it, off this map and onto the next (Mario's way).
			if (ChaosImpactSolo::IsRoadEnd(DashTarget) && Progress && Progress->IsAvailable(DashTarget))
			{
				BeginRoadLeave(DashTarget);
			}
		}
		return;
	}
	if (EnterStartedAt >= 0.0 || bLeaving || bArriving || bCourse || bDifficultyPick || IsRevealing() || bOverview || AutoRoute.Num())
	{
		return;
	}
	if (AutoDashNode && FocusedNode == ArriveNode)
	{
		const int32 Next = AutoDashNode;
		AutoDashNode = 0;
		BeginDash(Next);
		return;
	}
	AutoDashNode = 0;
	// Standing on a stage: a direction pushed (held: on again once there) sends the player off along that way.
	const FVector2D Input = Player->GetMapMoveInput();
	if (Input.Size() < 0.5f || Now - DashArrivedAt < 0.12)
	{
		return;
	}
	const float Yaw = MapCamera ? MapCamera->GetActorRotation().Yaw : 0.0f;
	const FRotator Facing(0.0f, Yaw, 0.0f);
	const FVector Direction = FRotationMatrix(Facing).GetUnitAxis(EAxis::X) * Input.Y + FRotationMatrix(Facing).GetUnitAxis(EAxis::Y) * Input.X;
	if (const int32 Target = PickDashTarget(Direction))
	{
		BeginDash(Target);
	}
}

void AChaosImpactWorldMap::BeginEnter(const int32 Node, const bool bGate)
{
	EnterStartedAt = FPlatformTime::Seconds();
	EnterNode = Node;
	bEnterGate = bGate;
	bLeaving = true;
	AutoRoute.Reset();
	ChaosImpactSfx::Play2D(this, bGate ? EChaosImpactSfx::StageWarp : EChaosImpactSfx::MapEnter);
	AChaosImpactCharacter* Player = GetPlayer();
	if (Player)
	{
		// A hop up off the pedestal.
		Player->SetExplorationMode(true, 0.0f);
		Player->LaunchCharacter(FVector(0.0f, 0.0f, 620.0f), true, true);
	}
	// The pedestal's pillar of light.
	if (AChaosImpactFxKit* Fx = AChaosImpactFxKit::Spawn(this, GetNodeLocation(Node)))
	{
		const FLinearColor Colour = bGate ? FLinearColor(0.8f, 0.6f, 1.0f) : GetTheme().Ring;
		FChaosImpactFxPiece Flash;
		Flash.Location = FVector(0.0f, 0.0f, 160.0f);
		Flash.Life = 0.7f;
		Flash.SizeFrom = 200.0f;
		Flash.SizeTo = 520.0f;
		Flash.Color = Colour;
		Flash.CoreColor = FLinearColor(1.0f, 1.0f, 0.95f);
		Flash.Intensity = 4.0f;
		Flash.Attack = 0.08f;
		Fx->Add(Flash);
		FChaosImpactFxPiece Ring;
		Ring.Look = EChaosImpactFxLook::Ring;
		Ring.Location = FVector(0.0f, 0.0f, 6.0f);
		Ring.Life = 0.8f;
		Ring.SizeFrom = 300.0f;
		Ring.SizeTo = 900.0f;
		Ring.RingFrom = 0.3f;
		Ring.RingTo = 0.95f;
		Ring.RingWidth = 0.06f;
		Ring.Color = Colour;
		Ring.CoreColor = FLinearColor(1.0f, 1.0f, 0.95f);
		Ring.Intensity = 2.5f;
		Fx->Add(Ring);
	}
}

void AChaosImpactWorldMap::UpdateEnter()
{
	if (EnterStartedAt < 0.0 || bEnterOpened)
	{
		return;
	}
	if (GetEnterTime() < EnterSeconds)
	{
		return;
	}
	bEnterOpened = true;
	AChaosImpactPlayerController* PC = Cast<AChaosImpactPlayerController>(GetWorld()->GetFirstPlayerController());
	if (!PC || !Progress)
	{
		return;
	}
	if (bEnterGate || bEnterRoad)
	{
		int32 Map = 0;
		const int32 Arrive = ChaosImpactSolo::GetPortalDestination(EnterNode, Map);
		Progress->LastNode = Arrive;
		Progress->Save();
		// Through the gate: no loading screen (the other map comes in out of the white). Along the road: the loading
		// screen, then the next map with the player running in.
		PC->OpenSoloWorldMap(Map, Arrive, bEnterRoad);
		return;
	}
	Progress->LastNode = EnterNode;
	Progress->Save();
	PC->OpenSoloLevel(EnterNode);
}

float AChaosImpactWorldMap::GetEnterTime() const
{
	return EnterStartedAt < 0.0 ? -1.0f : static_cast<float>(FPlatformTime::Seconds() - EnterStartedAt);
}

float AChaosImpactWorldMap::GetIris() const
{
	if (ArriveStartedAt >= 0.0)
	{
		// In along the road: the circle opening on the player.
		return 1.0f - FMath::Clamp(static_cast<float>(FPlatformTime::Seconds() - ArriveStartedAt) / 0.7f, 0.0f, 1.0f);
	}
	if (EnterStartedAt < 0.0 || bEnterGate)
	{
		return 0.0f;
	}
	return FMath::Clamp((GetEnterTime() - IrisFrom) / (EnterSeconds - IrisFrom - 0.05f), 0.0f, 1.0f);
}

float AChaosImpactWorldMap::GetWhite() const
{
	// Into the gate: white rising; out of it on the other map: white fading.
	if (EnterStartedAt >= 0.0 && bEnterGate)
	{
		return FMath::Clamp((GetEnterTime() - 0.3f) / (EnterSeconds - 0.35f), 0.0f, 1.0f);
	}
	if (ArriveWhiteAt >= 0.0)
	{
		return 1.0f - FMath::Clamp(static_cast<float>(FPlatformTime::Seconds() - ArriveWhiteAt) / 0.9f, 0.0f, 1.0f);
	}
	return 0.0f;
}

FVector AChaosImpactWorldMap::GetPlayerLocation() const
{
	const AChaosImpactCharacter* Player = GetPlayer();
	return Player ? Player->GetActorLocation() : GetActorLocation();
}

void AChaosImpactWorldMap::ShowWorldBanner(const int32 WorldNumber, const bool bClear, const bool bFanfare)
{
	if (WorldNumber <= 0)
	{
		return;
	}
	BannerWorld = WorldNumber;
	BannerAt = FPlatformTime::Seconds();
	bBannerClear = bClear;
	// (2026-11-22) Its fanfare (the map's music stops for it and comes back after): 少し長めのファンファーレ for WORLD CLEAR,
	// 明日へのファンファーレ into the next world.
	if (bFanfare)
	{
		UChaosImpactMusic::PlayJingle(this, bClear ? EChaosImpactJingle::WorldClear : EChaosImpactJingle::NextWorld);
	}
}

float AChaosImpactWorldMap::GetBannerAge() const
{
	if (BannerAt < 0.0)
	{
		return -1.0f;
	}
	const float Age = static_cast<float>(FPlatformTime::Seconds() - BannerAt);
	return Age < BannerSeconds ? Age : -1.0f;
}

void AChaosImpactWorldMap::NoteWorldEntered(const int32 Node)
{
	const int32 WorldNumber = ChaosImpactSolo::GetWorld(Node);
	if (WorldNumber <= 0 || WorldNumber == LastWorld)
	{
		return;
	}
	// (Not on arriving at the map: the corner already says where the player is. Stepping into another world does.)
	const bool bFirst = LastWorld == 0;
	LastWorld = WorldNumber;
	if (!bFirst)
	{
		ShowWorldBanner(WorldNumber, false);
	}
}

void AChaosImpactWorldMap::BeginRoadLeave(const int32 Node)
{
	AChaosImpactCharacter* Player = GetPlayer();
	if (!Player || bLeaving)
	{
		return;
	}
	EnterStartedAt = FPlatformTime::Seconds();
	EnterNode = Node;
	bEnterGate = false;
	bEnterRoad = true;
	bLeaving = true;
	AutoRoute.Reset();
	const FVector2D Out = GetRoadOutward(Node);
	LeaveDirection = GetActorTransform().TransformVectorNoScale(FVector(Out.X, Out.Y, 0.0f)).GetSafeNormal2D();
	// (Still at a run: on along the bridge, the screen shutting on the player.)
	Player->SetExplorationMode(true, 4.6f);
	ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MapDash);
	UE_LOG(LogTemp, Display, TEXT("World map %d: off along the road at %d"), MapIndex, Node);
}

void AChaosImpactWorldMap::UpdateArrival(AChaosImpactCharacter* Player, const float DeltaSeconds)
{
	if (bEnterRoad && bLeaving)
	{
		// Off along the road: straight on at a run.
		Player->AddMovementInput(LeaveDirection, 1.0f);
		return;
	}
	if (!bArriving)
	{
		return;
	}
	// Once the loading screen has gone: the world's name (and its fanfare, coming on into it), then in at a run.
	if (!bArrivalStarted)
	{
		const UChaosImpactLoadingSubsystem* Loading = UChaosImpactLoadingSubsystem::Get(this);
		if (Loading && Loading->IsShowing())
		{
			return;
		}
		bArrivalStarted = true;
		ArriveStartedAt = FPlatformTime::Seconds();
		const bool bForward = ArriveNode == ChaosImpactSolo::GetRoadIn(MapIndex);
		ShowWorldBanner(MapIndex, false, bForward);
		Player->SetExplorationMode(true, 4.6f);
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MapDash);
	}
	const FVector Goal = GetNodeLocation(ArriveNode);
	const FVector Here = Player->GetActorLocation();
	if (FVector::Dist2D(Here, Goal) > 90.0f && FPlatformTime::Seconds() - ArriveStartedAt < 4.0)
	{
		Player->AddMovementInput((Goal - Here).GetSafeNormal2D(), 1.0f);
		return;
	}
	// On the road's end: on to the stage beside it (once its fog has gone, if it is new).
	bArriving = false;
	ArriveStartedAt = -1.0;
	Player->SetExplorationMode(true, 0.0f);
	if (UCharacterMovementComponent* Movement = Player->GetCharacterMovement())
	{
		Movement->StopMovementImmediately();
	}
	if (RevealQueue.Num())
	{
		RevealStep = ERevealStep::Wait;
		RevealTime = 0.4f;
		RevealStartedAt = FPlatformTime::Seconds();
		SetPlayerFrozen(true);
	}
}

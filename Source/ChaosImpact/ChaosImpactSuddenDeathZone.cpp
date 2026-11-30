#include "ChaosImpactSuddenDeathZone.h"

#include "ChaosImpactBallTypes.h"
#include "ChaosImpactIceMeshes.h"
#include "ChaosImpactLightning.h"
#include "Components/DecalComponent.h"
#include "ChaosImpactBall.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "ProceduralMeshComponent.h"

AChaosImpactSuddenDeathZone::AChaosImpactSuddenDeathZone()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AChaosImpactSuddenDeathZone::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AChaosImpactSuddenDeathZone, bRoyale);
	DOREPLIFETIME(AChaosImpactSuddenDeathZone, HalfExtent);
	DOREPLIFETIME(AChaosImpactSuddenDeathZone, FinalOffset);
	DOREPLIFETIME(AChaosImpactSuddenDeathZone, StartAt);
	DOREPLIFETIME(AChaosImpactSuddenDeathZone, TotalSeconds);
}

void AChaosImpactSuddenDeathZone::Begin(const float InHalfExtent, const double InStartAt, const float InTotalSeconds)
{
	HalfExtent = FMath::Max(InHalfExtent, 100.0f);
	StartAt = InStartAt;
	TotalSeconds = FMath::Max(InTotalSeconds, DelaySeconds + SweepSeconds + 1.0f);
	ForceNetUpdate();
}

// From GO: wait, close, wait, close... to a small circle just before the bell (300 s), then to nothing in sudden death
// (30 s more). (2026-11-24, the user: it got small too soon. Each wait longer, the shrinks gentler, the last circle a
// fifth of the field's half width and only reached at 285 s.)
const AChaosImpactSuddenDeathZone::FRoyaleStep AChaosImpactSuddenDeathZone::RoyaleSteps[] = {
	{45.0f, 85.0f, 0.80f},
	{120.0f, 160.0f, 0.58f},
	{190.0f, 230.0f, 0.38f},
	{250.0f, 285.0f, 0.20f},
	{300.0f, 328.0f, 0.0f},
};
const int32 AChaosImpactSuddenDeathZone::RoyaleStepCount = UE_ARRAY_COUNT(AChaosImpactSuddenDeathZone::RoyaleSteps);

void AChaosImpactSuddenDeathZone::BeginRoyale(const float InHalfExtent, const double InStartAt)
{
	bRoyale = true;
	HalfExtent = FMath::Max(InHalfExtent, 100.0f);
	StartAt = InStartAt;
	TotalSeconds = RoyaleSteps[RoyaleStepCount - 1].CloseUntil;
	ForceNetUpdate();
}

void AChaosImpactSuddenDeathZone::SetRoyaleFinal(const FVector2D& InFinalOffset)
{
	FinalOffset = InFinalOffset;
	ForceNetUpdate();
}

FVector AChaosImpactSuddenDeathZone::GetCenterFor(const float Radius) const
{
	if (!bRoyale || FinalOffset.IsNearlyZero())
	{
		return GetActorLocation();
	}
	// Moving toward the last circle's centre as fast as the radius shrinks (never faster): each circle stays inside the last.
	const float Start = HalfExtent * RoyaleStartShare;
	const float Last = HalfExtent * RoyaleSteps[RoyaleStepCount - 2].Share;
	const float T = FMath::Clamp((Start - Radius) / FMath::Max(Start - Last, 1.0f), 0.0f, 1.0f);
	const FVector2D Offset = FinalOffset * T;
	return GetActorLocation() + FVector(Offset.X, Offset.Y, 0.0f);
}

bool AChaosImpactSuddenDeathZone::GetRoyaleStep(float& OutNextRadius, float& OutStepSeconds, bool& bOutClosing) const
{
	const float Age = static_cast<float>(ServerNow() - StartAt);
	for (int32 Index = 0; Index < RoyaleStepCount; ++Index)
	{
		const FRoyaleStep& Step = RoyaleSteps[Index];
		if (Age < Step.CloseUntil)
		{
			OutNextRadius = HalfExtent * Step.Share;
			bOutClosing = Age >= Step.WaitUntil;
			OutStepSeconds = bOutClosing ? Step.CloseUntil - Age : Step.WaitUntil - Age;
			return true;
		}
	}
	return false;
}

double AChaosImpactSuddenDeathZone::ServerNow() const
{
	const AGameStateBase* State = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	return State ? State->GetServerWorldTimeSeconds() : 0.0;
}

float AChaosImpactSuddenDeathZone::GetRadius() const
{
	const float Age = static_cast<float>(ServerNow() - StartAt);
	if (bRoyale)
	{
		float From = HalfExtent * RoyaleStartShare;
		for (int32 Index = 0; Index < RoyaleStepCount; ++Index)
		{
			const FRoyaleStep& Step = RoyaleSteps[Index];
			const float To = HalfExtent * Step.Share;
			if (Age < Step.WaitUntil)
			{
				return From;
			}
			if (Age < Step.CloseUntil)
			{
				const float T = (Age - Step.WaitUntil) / FMath::Max(Step.CloseUntil - Step.WaitUntil, 1.0f);
				return FMath::Lerp(From, To, T);
			}
			From = To;
		}
		return From;
	}
	const float Corners = HalfExtent * CornerReach;
	if (Age <= DelaySeconds)
	{
		return Corners;
	}
	if (Age <= DelaySeconds + SweepSeconds)
	{
		// From past the corners to the square's sides, quickly.
		const float T = (Age - DelaySeconds) / SweepSeconds;
		return FMath::Lerp(Corners, HalfExtent, T);
	}
	// Then steadily to nothing a moment before the bell.
	const float Rest = FMath::Max(TotalSeconds - DelaySeconds - SweepSeconds - 1.0f, 1.0f);
	const float T = FMath::Clamp((Age - DelaySeconds - SweepSeconds) / Rest, 0.0f, 1.0f);
	return HalfExtent * (1.0f - T);
}

bool AChaosImpactSuddenDeathZone::IsInside(const FVector& Location) const
{
	const float Radius = GetRadius();
	return FVector::Dist2D(Location, GetCenterFor(Radius)) <= Radius;
}

void AChaosImpactSuddenDeathZone::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (!Edge)
	{
		EdgeMaterial = ChaosImpactBallTypes::MakeAdditive(this, FLinearColor(1.0f, 0.32f, 0.12f), 3.0f);
		OutsideMaterial = ChaosImpactBallTypes::MakeAdditive(this, FLinearColor(0.9f, 0.08f, 0.06f), 0.32f);
		Edge = ChaosImpactLightning::CreateComponent(this, Root, EdgeMaterial);
		Outside = ChaosImpactLightning::CreateComponent(this, Root, OutsideMaterial);
	}
	if (!bDecalTried)
	{
		bDecalTried = true;
		if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/ChaosImpact/FX/Kit/M_CI_ZoneDecal.M_CI_ZoneDecal")))
		{
			DecalMaterial = UMaterialInstanceDynamic::Create(Base, this);
			Decal = NewObject<UDecalComponent>(this, TEXT("ZoneDecal"));
			Decal->SetupAttachment(Root);
			// Cast straight down; never faded out however small it gets on screen.
			Decal->SetRelativeRotation(FRotator(-90.0f, 0.0f, 0.0f));
			Decal->SetFadeScreenSize(0.0f);
			Decal->SetDecalMaterial(DecalMaterial);
			Decal->RegisterComponent();
		}
	}
	const float Radius = GetRadius();
	const FVector Middle = GetCenterFor(Radius) - GetActorLocation();
	const float Pulse = 0.5f + 0.5f * FMath::Sin(static_cast<float>(ServerNow()) * 6.0f);
	// The edge: a thin line on the floor that pulses, and a narrow red band just outside it (both just above the floor).
	ChaosImpactIceMeshes::FMeshBuffers Line;
	ChaosImpactLightning::AppendRing(Line, FVector(Middle.X, Middle.Y, 6.0f), FMath::Max(Radius, 1.0f), bRoyale ? 40.0f : 26.0f, bRoyale ? 256 : 128);
	ChaosImpactLightning::SetMesh(Edge, Line);
	// Everything outside the line is washed red (thin enough that the floor and the players stay in view), out past the
	// arena's corners.
	ChaosImpactIceMeshes::FMeshBuffers Wash;
	const float Inner = FMath::Max(Radius, 1.0f) + 13.0f;
	// (Round the circle's own centre, so out to the field's far corners however far that has moved.)
	const float Outer = FMath::Max(HalfExtent * (bRoyale ? RoyaleStartShare : CornerReach) + 150.0f + static_cast<float>(Middle.Size2D()), Inner + 100.0f);
	const int32 Segments = bRoyale ? 256 : 128;
	if (Decal && DecalMaterial)
	{
		// Over the whole field and from well below the floor to high over its tallest platform.
		Decal->DecalSize = FVector(3000.0f, Outer, Outer);
		Decal->SetRelativeLocation(FVector(0.0f, 0.0f, 1000.0f));
		DecalMaterial->SetVectorParameterValue(TEXT("Center"), FLinearColor(GetActorLocation() + Middle));
		DecalMaterial->SetScalarParameterValue(TEXT("Radius"), FMath::Max(Radius, 1.0f) + 13.0f);
		DecalMaterial->SetScalarParameterValue(TEXT("EdgeGlow"), 0.55f + 0.35f * Pulse);
		// (Thin: the floor's own pattern and the players stay plain to see through it.)
		DecalMaterial->SetScalarParameterValue(TEXT("Wash"), 0.18f);
		DecalMaterial->SetScalarParameterValue(TEXT("Glow"), 0.25f);
		Decal->MarkRenderStateDirty();
		// (Players and balls keep their own colours: only the ground and what stands on it go red. Now and then, for
		// what came since.)
		if (ServerNow() >= NextDecalSweep)
		{
			NextDecalSweep = ServerNow() + 0.5;
			for (TActorIterator<AActor> It(GetWorld()); It; ++It)
			{
				if (It->IsA<ACharacter>() || It->IsA<AChaosImpactBall>())
				{
					TArray<UPrimitiveComponent*> Parts;
					It->GetComponents(Parts);
					for (UPrimitiveComponent* Part : Parts)
					{
						if (Part && Part->bReceivesDecals)
						{
							Part->SetReceivesDecals(false);
						}
					}
				}
			}
		}
		if (Outside->IsVisible())
		{
			Outside->SetVisibility(false);
		}
	}
	else
	{
		ChaosImpactLightning::AppendRing(Wash, FVector(Middle.X, Middle.Y, 4.0f), (Inner + Outer) * 0.5f, Outer - Inner, Segments);
		ChaosImpactLightning::SetMesh(Outside, Wash);
	}
	if (EdgeMaterial)
	{
		EdgeMaterial->SetScalarParameterValue(TEXT("Intensity"), 2.2f + 2.0f * Pulse);
	}
}

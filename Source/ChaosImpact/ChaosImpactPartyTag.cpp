// ゾンビドッジ / 爆弾ドッジ (2026-11-24): what every machine needs to know and draw (see ChaosImpactPartyTag.h); the host's
// side of the rules is in ChaosImpactPartyTagMatch.cpp.
#include "ChaosImpactPartyTag.h"
#include "ChaosImpact.h"
#include "ChaosImpactBallTypes.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactFxKit.h"
#include "ChaosImpactBall.h"
#include "ChaosImpactIceMeshes.h"
#include "ChaosImpactLightning.h"
#include "ProceduralMeshComponent.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactParty.h"
#include "ChaosImpactSfx.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"

namespace
{
	const AChaosImpactGameState* PTMatch(const UWorld* World)
	{
		return World ? World->GetGameState<AChaosImpactGameState>() : nullptr;
	}

	const AChaosImpactPlayerState* PTState(const APawn* Pawn)
	{
		return Pawn ? Pawn->GetPlayerState<AChaosImpactPlayerState>() : nullptr;
	}

	UStaticMesh* PTMesh(const TCHAR* Path)
	{
		return LoadObject<UStaticMesh>(nullptr, Path);
	}
}

bool ChaosImpactPartyTag::IsZombie(const APawn* Pawn)
{
	const AChaosImpactGameState* Match = Pawn ? PTMatch(Pawn->GetWorld()) : nullptr;
	const AChaosImpactPlayerState* State = PTState(Pawn);
	return Match && Match->IsZombieDodge() && State && State->bPartyZombie;
}

bool ChaosImpactPartyTag::IsStunned(const APawn* Pawn)
{
	const AChaosImpactGameState* Match = Pawn ? PTMatch(Pawn->GetWorld()) : nullptr;
	const AChaosImpactPlayerState* State = PTState(Pawn);
	return Match && Match->IsZombieDodge() && State && State->bPartyZombie && State->PartyStunnedUntil > Match->GetServerWorldTimeSeconds();
}

float ChaosImpactPartyTag::GetSpeedScale(const AChaosImpactCharacter* Character)
{
	const AChaosImpactGameState* Match = Character ? PTMatch(Character->GetWorld()) : nullptr;
	if (!Match)
	{
		return 1.0f;
	}
	if (Match->IsZombieDodge() && IsZombie(Character))
	{
		return IsStunned(Character) ? 0.0f : ZombieSpeedScale;
	}
	if (Match->IsBombDodge() && FindBombOf(Character))
	{
		return BombHolderSpeedScale;
	}
	return 1.0f;
}

AChaosImpactPartyBomb* ChaosImpactPartyTag::FindBombOf(const APawn* Pawn)
{
	const AChaosImpactGameState* Match = Pawn ? PTMatch(Pawn->GetWorld()) : nullptr;
	if (!Match || !Match->IsBombDodge())
	{
		return nullptr;
	}
	for (AChaosImpactPartyBomb* Bomb : Match->PartyBombs)
	{
		if (IsValid(Bomb) && !Bomb->IsSpent() && Bomb->GetHolder() == Pawn)
		{
			return Bomb;
		}
	}
	return nullptr;
}

void ChaosImpactPartyTag::CountSides(const UWorld* World, int32& OutHumans, int32& OutZombies)
{
	OutHumans = 0;
	OutZombies = 0;
	const AChaosImpactGameState* Match = PTMatch(World);
	if (!Match)
	{
		return;
	}
	for (const AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
	{
		(Member && Member->bPartyZombie ? OutZombies : OutHumans) += Member ? 1 : 0;
	}
}

void ChaosImpactPartyTag::PaintZombie(const ChaosImpactPaint::FPainter& P, const FVector2D& Center, const float Size, const float Time, const float Shine)
{
	using namespace ChaosImpactPaint;
	// A round green face: sunken eyes (one bigger, glowing), a stitched grin, a drip.
	const float S = Size;
	const FLinearColor Skin = FMath::Lerp(ZombieColor, FLinearColor(0.2f, 0.45f, 0.18f, 1.0f), 0.35f);
	const FLinearColor Dark(0.03f, 0.08f, 0.04f, 1.0f);
	P.Disc(Center, S * 1.08f, WithAlpha(Dark, 0.85f));
	P.Disc(Center, S, Skin);
	P.Disc(Center + FVector2D(-S * 0.18f, -S * 0.22f), S * 0.62f, WithAlpha(FMath::Lerp(Skin, FLinearColor::White, 0.25f), 0.35f));
	const float Glint = 0.6f + 0.4f * FMath::Sin(Time * 3.1f) * Shine;
	P.Disc(Center + FVector2D(-S * 0.36f, -S * 0.12f), S * 0.24f, Dark);
	P.Disc(Center + FVector2D(S * 0.36f, -S * 0.16f), S * 0.18f, Dark);
	P.Disc(Center + FVector2D(-S * 0.36f, -S * 0.12f), S * 0.09f, WithAlpha(FLinearColor(0.9f, 1.0f, 0.4f, 1.0f), Glint));
	P.Disc(Center + FVector2D(S * 0.36f, -S * 0.16f), S * 0.06f, WithAlpha(FLinearColor(0.9f, 1.0f, 0.4f, 1.0f), Glint * 0.8f));
	// The grin, stitched.
	const float MouthY = Center.Y + S * 0.38f;
	P.Line(FVector2D(Center.X - S * 0.45f, MouthY - S * 0.04f), FVector2D(Center.X + S * 0.45f, MouthY + S * 0.06f), Dark, FMath::Max(2.0f, S * 0.1f));
	for (int32 Stitch = 0; Stitch < 4; ++Stitch)
	{
		const float X = Center.X - S * 0.3f + Stitch * S * 0.2f;
		const float Y = MouthY - S * 0.02f + Stitch * S * 0.025f;
		P.Line(FVector2D(X, Y - S * 0.12f), FVector2D(X, Y + S * 0.12f), Dark, FMath::Max(1.5f, S * 0.06f));
	}
	// A drip from the chin, slowly.
	const float Drip = FMath::Fmod(Time * 0.6f, 1.0f);
	P.Disc(FVector2D(Center.X + S * 0.22f, Center.Y + S * (0.85f + Drip * 0.35f)), S * 0.08f * (1.0f - Drip * 0.5f), WithAlpha(Skin, 1.0f - Drip));
}

void ChaosImpactPartyTag::PaintBomb(const ChaosImpactPaint::FPainter& P, const FVector2D& Center, const float Size, const float Time, const float Fuse)
{
	using namespace ChaosImpactPaint;
	const float S = Size;
	const float Left = FMath::Clamp(Fuse, 0.0f, 1.0f);
	const float Hot = 1.0f - Left;
	const FLinearColor Body = FMath::Lerp(FLinearColor(0.08f, 0.08f, 0.1f, 1.0f), FLinearColor(0.42f, 0.06f, 0.03f, 1.0f),
		Hot * Hot * (0.6f + 0.4f * FMath::Sin(Time * (6.0f + Hot * 18.0f))));
	const FVector2D Ball = Center + FVector2D(0.0f, S * 0.12f);
	P.Disc(Ball, S * 0.86f, FLinearColor(0.0f, 0.0f, 0.0f, 0.9f));
	P.Disc(Ball, S * 0.8f, Body);
	// Its shine, and the cap the fuse comes out of.
	P.Disc(Ball + FVector2D(-S * 0.3f, -S * 0.3f), S * 0.2f, WithAlpha(FLinearColor::White, 0.35f));
	P.Disc(Ball + FVector2D(-S * 0.36f, -S * 0.36f), S * 0.08f, WithAlpha(FLinearColor::White, 0.7f));
	const FVector2D CapAt = Ball + FVector2D(S * 0.42f, -S * 0.62f);
	P.Disc(CapAt, S * 0.2f, FLinearColor(0.55f, 0.48f, 0.3f, 1.0f));
	// The fuse: shorter as it burns, a spark at its tip.
	const FVector2D Tip = CapAt + FVector2D(S * (0.18f + 0.3f * Left), -S * (0.14f + 0.28f * Left));
	P.Line(CapAt, Tip, FLinearColor(0.75f, 0.62f, 0.4f, 1.0f), FMath::Max(2.0f, S * 0.12f));
	const float Flick = 0.7f + 0.3f * FMath::Sin(Time * 37.0f) * FMath::Sin(Time * 23.0f);
	P.Disc(Tip, S * 0.28f * Flick, WithAlpha(BombColor, 0.45f));
	P.Disc(Tip, S * 0.14f * Flick, FLinearColor(1.0f, 0.92f, 0.55f, 1.0f));
	for (int32 Ray = 0; Ray < 4; ++Ray)
	{
		const float Angle = Time * 9.0f + Ray * UE_HALF_PI;
		P.Line(Tip, Tip + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * S * 0.3f * Flick, WithAlpha(FLinearColor(1.0f, 0.8f, 0.3f, 1.0f), 0.8f),
			FMath::Max(1.0f, S * 0.05f));
	}
}

// ---------------------------------------------------------------------------------------------------- The bomb

AChaosImpactPartyBomb::AChaosImpactPartyBomb()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(30.0f);
	SetReplicatingMovement(false);
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	const auto MakePart = [this](const TCHAR* Name)
	{
		UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetupAttachment(Root);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCastShadow(true);
		Part->SetGenerateOverlapEvents(false);
		return Part;
	};
	Shell = MakePart(TEXT("Shell"));
	Cap = MakePart(TEXT("Cap"));
	Fuse = MakePart(TEXT("Fuse"));
	Spark = MakePart(TEXT("Spark"));
	Halo = MakePart(TEXT("Halo"));
	Spark->SetCastShadow(false);
	Halo->SetCastShadow(false);
	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(Root);
	Light->SetIntensity(1800.0f);
	Light->SetAttenuationRadius(260.0f);
	Light->SetLightColor(ChaosImpactPartyTag::BombColor);
	Light->SetCastShadows(false);
	Light->SetIntensityUnits(ELightUnits::Unitless);
}

void AChaosImpactPartyBomb::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AChaosImpactPartyBomb, Holder);
	DOREPLIFETIME(AChaosImpactPartyBomb, PassedFrom);
	DOREPLIFETIME(AChaosImpactPartyBomb, FuseEndsAt);
	DOREPLIFETIME(AChaosImpactPartyBomb, FuseTotal);
	DOREPLIFETIME(AChaosImpactPartyBomb, GivenAt);
	DOREPLIFETIME(AChaosImpactPartyBomb, GivenFrom);
	DOREPLIFETIME(AChaosImpactPartyBomb, bNewBomb);
	DOREPLIFETIME(AChaosImpactPartyBomb, bSpent);
	DOREPLIFETIME(AChaosImpactPartyBomb, State);
	DOREPLIFETIME(AChaosImpactPartyBomb, FlightBall);
	DOREPLIFETIME(AChaosImpactPartyBomb, LandedAt);
	DOREPLIFETIME(AChaosImpactPartyBomb, LandedUntil);
}

void AChaosImpactPartyBomb::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	UStaticMesh* Sphere = PTMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Cylinder = PTMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	Shell->SetStaticMesh(Sphere);
	Shell->SetRelativeScale3D(FVector(0.44f));
	if (UMaterialInterface* Body = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/ChaosImpact/Party/M_CI_BombBody.M_CI_BombBody")))
	{
		ShellMaterial = UMaterialInstanceDynamic::Create(Body, this);
		Shell->SetMaterial(0, ShellMaterial);
	}
	Cap->SetStaticMesh(Cylinder);
	Cap->SetRelativeLocation(FVector(0.0f, 0.0f, 22.0f));
	Cap->SetRelativeScale3D(FVector(0.15f, 0.15f, 0.08f));
	Cap->SetMaterial(0, ChaosImpactParty::MakeGoldMaterial(this, 0.15f));
	Fuse->SetStaticMesh(Cylinder);
	Fuse->SetRelativeLocation(FVector(3.0f, 0.0f, 31.0f));
	Fuse->SetRelativeRotation(FRotator(-24.0f, 0.0f, 0.0f));
	Fuse->SetRelativeScale3D(FVector(0.035f, 0.035f, 0.16f));
	Fuse->SetMaterial(0, ChaosImpactParty::MakeGoldMaterial(this, 0.0f));
	Spark->SetStaticMesh(Sphere);
	Spark->SetRelativeScale3D(FVector(0.07f));
	SparkMaterial = ChaosImpactBallTypes::MakeAdditive(this, FLinearColor(1.0f, 0.78f, 0.35f), 8.0f);
	Spark->SetMaterial(0, SparkMaterial);
	Halo->SetStaticMesh(Sphere);
	Halo->SetRelativeScale3D(FVector(0.62f));
	HaloMaterial = ChaosImpactBallTypes::MakeAdditive(this, ChaosImpactPartyTag::BombColor, 0.35f, 1.0f);
	Halo->SetMaterial(0, HaloMaterial);
	SetActorHiddenInGame(!Holder);
}

double AChaosImpactPartyBomb::GetNow() const
{
	const AChaosImpactGameState* Match = PTMatch(GetWorld());
	return Match ? Match->GetServerWorldTimeSeconds() : 0.0;
}

void AChaosImpactPartyBomb::GiveTo(APawn* NewHolder, APawn* From, const double Now, const float NewFuse)
{
	if (!HasAuthority() || !NewHolder)
	{
		return;
	}
	const FVector Was = Holder ? GetShownLocation() : NewHolder->GetActorLocation() + FVector(0.0f, 0.0f, 900.0f);
	if (IsValid(FlightBall))
	{
		FlightBall->Destroy();
	}
	FlightBall = nullptr;
	State = EChaosImpactBombState::Held;
	LandedUntil = 0.0;
	PassedFrom = From;
	Holder = NewHolder;
	GivenAt = Now;
	GivenFrom = Was;
	bNewBomb = NewFuse > 0.0f;
	if (NewFuse > 0.0f)
	{
		FuseTotal = NewFuse;
		FuseEndsAt = Now + NewFuse;
	}
	ForceNetUpdate();
	OnRep_Holder();
}

void AChaosImpactPartyBomb::Burn(const float Seconds, const double Now)
{
	if (!HasAuthority() || bSpent)
	{
		return;
	}
	const double Floor = Now + ChaosImpactPartyTag::BombBurnFloor;
	FuseEndsAt = FMath::Max(FMath::Min(FuseEndsAt, FuseEndsAt - Seconds), FMath::Min(FuseEndsAt, Floor));
	ForceNetUpdate();
}

void AChaosImpactPartyBomb::Launch(AChaosImpactBall* Ball, const double Now)
{
	if (!HasAuthority() || !Ball || bSpent)
	{
		return;
	}
	State = EChaosImpactBombState::Flying;
	FlightBall = Ball;
	LastFlightLocation = Ball->GetActorLocation();
	ForceNetUpdate();
}

void AChaosImpactPartyBomb::Land(const FVector& At, const double Now)
{
	if (!HasAuthority() || bSpent)
	{
		return;
	}
	if (IsValid(FlightBall))
	{
		FlightBall->Destroy();
	}
	FlightBall = nullptr;
	State = EChaosImpactBombState::Landed;
	LandedAt = At;
	LandedUntil = Now + ChaosImpactPartyTag::BombLandSeconds;
	ForceNetUpdate();
	MulticastBlast_Landed(At);
}

float AChaosImpactPartyBomb::GetLandedLeft() const
{
	return State == EChaosImpactBombState::Landed ? FMath::Max(static_cast<float>(LandedUntil - GetNow()), 0.0f) : 0.0f;
}

bool AChaosImpactPartyBomb::CanPassTo(const APawn* Target, const double Now) const
{
	return Target && Target != Holder && !bSpent
		&& (Target != PassedFrom || Now - GivenAt >= ChaosImpactPartyTag::BombPassBackBlockSeconds);
}

void AChaosImpactPartyBomb::Explode()
{
	if (!HasAuthority() || bSpent)
	{
		return;
	}
	bSpent = true;
	ForceNetUpdate();
	MulticastBlast(GetShownLocation());
}

float AChaosImpactPartyBomb::GetFuseLeft() const
{
	return bSpent ? 0.0f : FMath::Max(static_cast<float>(FuseEndsAt - GetNow()), 0.0f);
}

FVector AChaosImpactPartyBomb::GetShownLocation() const
{
	const APawn* Pawn = Holder;
	if (!IsValid(Pawn))
	{
		return GetActorLocation();
	}
	if (State == EChaosImpactBombState::Flying)
	{
		return IsValid(FlightBall) ? FlightBall->GetActorLocation() : LastFlightLocation;
	}
	if (State == EChaosImpactBombState::Landed)
	{
		return FVector(LandedAt) + FVector(0.0f, 0.0f, 24.0f);
	}
	// In the hand (the right one, where a ball is held).
	const AChaosImpactCharacter* Character = Cast<AChaosImpactCharacter>(Pawn);
	const FVector Over = Character ? Character->GetBuddyHoldLocation(0)
		: Pawn->GetActorLocation() + FVector(0.0f, 0.0f, Pawn->GetSimpleCollisionHalfHeight() + 40.0f);
	const float Flight = bNewBomb ? 0.6f : ChaosImpactPartyTag::BombPassFlightSeconds;
	const float T = FMath::Clamp(static_cast<float>((GetNow() - GivenAt) / Flight), 0.0f, 1.0f);
	if (T >= 1.0f)
	{
		return Over;
	}
	// On its way: an arc from where it was (a new one drops from high up, straight down).
	const FVector From = GivenFrom;
	const FVector Line = FMath::Lerp(From, Over, bNewBomb ? T * T : T);
	return Line + FVector(0.0f, 0.0f, bNewBomb ? 0.0f : FMath::Sin(T * PI) * 160.0f);
}

void AChaosImpactPartyBomb::OnRep_Holder()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	SetActorHiddenInGame(!Holder || bSpent);
	if (Holder && ShownHolder.Get() != Holder)
	{
		const bool bFirst = !ShownHolder.IsValid();
		ShownHolder = Holder;
		ChaosImpactSfx::PlayAt(this, bNewBomb || bFirst ? EChaosImpactSfx::PartyBombNew : EChaosImpactSfx::PartyBombPass, Holder->GetActorLocation());
	}
}

void AChaosImpactPartyBomb::MulticastBlast_Landed_Implementation(const FVector_NetQuantize At)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::PartyBombNew, At, 0.6f);
}

void AChaosImpactPartyBomb::MulticastBlast_Implementation(const FVector_NetQuantize At)
{
	SetActorHiddenInGame(true);
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	ChaosImpactSfx::PlayAt(this, EChaosImpactSfx::PartyBombBlast, At);
	// Shaken screens, the nearer the harder.
	for (TActorIterator<AChaosImpactCharacter> It(GetWorld()); It; ++It)
	{
		if (It->IsPlayerControlled() && It->IsLocallyControlled())
		{
			const float Near = 1.0f - static_cast<float>(FVector::Dist(It->GetActorLocation(), At)) / 3500.0f;
			if (Near > 0.0f)
			{
				It->AddCameraShake(0.75f * (0.35f + 0.65f * Near), 0.55f);
			}
		}
	}
	// A blinding white-hot flash, a great fireball with smaller ones bursting round it, rings racing along the floor and
	// through the air, a fountain of sparks and burning bits, a scorch left glowing, and smoke that is gone in a moment (all
	// over within about a second: the field stays in view).
	AChaosImpactFxKit* Kit = AChaosImpactFxKit::Spawn(this, At);
	if (!Kit)
	{
		return;
	}
	const FVector Local = At - Kit->GetActorLocation();
	FVector FloorLocal = Local - FVector(0.0f, 0.0f, 150.0f);
	{
		FHitResult Floor;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(BombBlastFloor), false);
		if (GetWorld()->LineTraceSingleByObjectType(Floor, At, At - FVector(0.0f, 0.0f, 600.0f), FCollisionObjectQueryParams(ECC_WorldStatic), Query))
		{
			FloorLocal = Floor.ImpactPoint - Kit->GetActorLocation();
		}
	}
	FRandomStream Stream(static_cast<int32>(At.X * 7.0 + At.Y * 13.0));
	const auto Add = [Kit](FChaosImpactFxPiece Piece) { Kit->Add(Piece); };
	{
		FChaosImpactFxPiece Flash;
		Flash.Look = EChaosImpactFxLook::Glow;
		Flash.Location = Local;
		Flash.Life = 0.18f;
		Flash.Attack = 0.03f;
		Flash.SizeFrom = 220.0f;
		Flash.SizeTo = 560.0f;
		Flash.Color = FLinearColor(1.0f, 0.7f, 0.3f);
		Flash.CoreColor = FLinearColor(1.0f, 0.95f, 0.8f);
		Flash.Intensity = 7.0f;
		Add(Flash);
	}
	{
		FChaosImpactFxPiece Core;
		Core.Look = EChaosImpactFxLook::Flame;
		Core.Location = Local;
		Core.Velocity = FVector(0.0f, 0.0f, 160.0f);
		Core.Life = 0.7f;
		Core.Hold = 0.08f;
		Core.SizeFrom = 160.0f;
		Core.SizeTo = 430.0f;
		Core.Color = ChaosImpactPartyTag::BombColor;
		Core.CoreColor = FLinearColor(1.0f, 0.95f, 0.7f);
		Core.Intensity = 4.0f;
		Core.ErodeTo = 1.0f;
		Add(Core);
	}
	// The smaller fireballs round it, a moment after.
	for (int32 Index = 0; Index < 6; ++Index)
	{
		const float Angle = Index * UE_TWO_PI / 6.0f + Stream.FRandRange(-0.3f, 0.3f);
		FChaosImpactFxPiece Puff;
		Puff.Look = EChaosImpactFxLook::Flame;
		Puff.Location = Local + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.2f) * 140.0f;
		Puff.Velocity = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.5f) * Stream.FRandRange(380.0f, 560.0f);
		Puff.Drag = 3.0f;
		Puff.Delay = Stream.FRandRange(0.03f, 0.12f);
		Puff.Life = Stream.FRandRange(0.5f, 0.7f);
		Puff.SizeFrom = 90.0f;
		Puff.SizeTo = 220.0f;
		Puff.Color = FLinearColor(1.0f, 0.36f, 0.06f);
		Puff.CoreColor = FLinearColor(1.0f, 0.85f, 0.4f);
		Puff.Intensity = 3.0f;
		Puff.ErodeTo = 1.0f;
		Add(Puff);
	}
	// Rings: two along the floor (the second, wider, a beat later) and one in the air.
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FChaosImpactFxPiece Ring;
		Ring.Look = EChaosImpactFxLook::Ring;
		Ring.Location = FloorLocal + FVector(0.0f, 0.0f, 6.0f);
		Ring.Delay = Index * 0.08f;
		Ring.Life = 0.45f + Index * 0.15f;
		Ring.SizeFrom = 100.0f;
		Ring.SizeTo = ChaosImpactPartyTag::BombBlastRadius * (2.2f + Index * 1.2f);
		Ring.Color = Index == 0 ? FLinearColor(1.0f, 0.75f, 0.35f) : ChaosImpactPartyTag::BombColor;
		Ring.Intensity = 5.0f - Index * 1.5f;
		Add(Ring);
	}
	{
		FChaosImpactFxPiece Air;
		Air.Look = EChaosImpactFxLook::AirRing;
		Air.Location = Local;
		Air.Life = 0.35f;
		Air.SizeFrom = 160.0f;
		Air.SizeTo = 1000.0f;
		Air.Color = FLinearColor(1.0f, 0.9f, 0.7f);
		Air.Intensity = 4.0f;
		Add(Air);
	}
	// Sparks every way, and burning bits thrown high that fall back.
	for (int32 Index = 0; Index < 28; ++Index)
	{
		FChaosImpactFxPiece SparkPiece;
		SparkPiece.Look = EChaosImpactFxLook::Streak;
		SparkPiece.Location = Local;
		SparkPiece.Velocity = Stream.VRand() * Stream.FRandRange(1100.0f, 2000.0f) + FVector(0.0f, 0.0f, 500.0f);
		SparkPiece.Gravity = 1800.0f;
		SparkPiece.Drag = 0.8f;
		SparkPiece.Life = Stream.FRandRange(0.35f, 0.7f);
		SparkPiece.SizeFrom = 90.0f;
		SparkPiece.SizeTo = 20.0f;
		SparkPiece.Width = 7.0f;
		SparkPiece.Color = Index % 3 == 0 ? FLinearColor(1.0f, 0.95f, 0.6f) : FLinearColor(1.0f, 0.55f, 0.15f);
		SparkPiece.Intensity = 6.0f;
		Add(SparkPiece);
	}
	for (int32 Index = 0; Index < 10; ++Index)
	{
		FChaosImpactFxPiece Ember;
		Ember.Look = EChaosImpactFxLook::Glow;
		Ember.Location = Local;
		Ember.Velocity = FVector(Stream.FRandRange(-1.0f, 1.0f), Stream.FRandRange(-1.0f, 1.0f), 0.0f).GetSafeNormal() * Stream.FRandRange(300.0f, 700.0f)
			+ FVector(0.0f, 0.0f, Stream.FRandRange(900.0f, 1400.0f));
		Ember.Gravity = 2200.0f;
		Ember.Life = Stream.FRandRange(0.7f, 1.0f);
		Ember.SizeFrom = 40.0f;
		Ember.SizeTo = 16.0f;
		Ember.Color = FLinearColor(1.0f, 0.45f, 0.1f);
		Ember.Intensity = 5.0f;
		Ember.Hold = 0.6f;
		Add(Ember);
	}
	// The scorch, glowing and fading.
	{
		FChaosImpactFxPiece Scorch;
		Scorch.Look = EChaosImpactFxLook::GroundGlow;
		Scorch.Location = FloorLocal + FVector(0.0f, 0.0f, 3.0f);
		Scorch.Life = 1.4f;
		Scorch.Hold = 0.2f;
		Scorch.SizeFrom = 420.0f;
		Scorch.SizeTo = 520.0f;
		Scorch.Color = FLinearColor(1.0f, 0.3f, 0.05f);
		Scorch.Intensity = 2.0f;
		Add(Scorch);
	}
	// Smoke, short and thin (it never hides the field).
	for (int32 Index = 0; Index < 3; ++Index)
	{
		FChaosImpactFxPiece Smoke;
		Smoke.Look = EChaosImpactFxLook::Smoke;
		Smoke.Location = Local + FVector(Stream.FRandRange(-60.0f, 60.0f), Stream.FRandRange(-60.0f, 60.0f), 40.0f);
		Smoke.Velocity = FVector(0.0f, 0.0f, 220.0f);
		Smoke.Delay = 0.15f + Index * 0.05f;
		Smoke.Life = 0.8f;
		Smoke.SizeFrom = 160.0f;
		Smoke.SizeTo = 340.0f;
		Smoke.Color = FLinearColor(0.18f, 0.16f, 0.15f);
		Smoke.Intensity = 0.45f;
		Add(Smoke);
	}
	// A burst of light that lights the stage round it for a moment.
	if (UPointLightComponent* Burst = NewObject<UPointLightComponent>(Kit))
	{
		Burst->SetupAttachment(Kit->GetRootComponent());
		Burst->SetRelativeLocation(Local + FVector(0.0f, 0.0f, 80.0f));
		Burst->SetIntensityUnits(ELightUnits::Unitless);
		Burst->SetIntensity(60000.0f);
		Burst->SetAttenuationRadius(1600.0f);
		Burst->SetLightColor(FLinearColor(1.0f, 0.6f, 0.25f));
		Burst->SetCastShadows(false);
		Burst->RegisterComponent();
		TWeakObjectPtr<UPointLightComponent> Weak = Burst;
		const double Start = GetWorld()->GetTimeSeconds();
		FTimerHandle Fade;
		GetWorld()->GetTimerManager().SetTimer(Fade, FTimerDelegate::CreateWeakLambda(Kit, [Weak, Start, Kit]()
		{
			if (UPointLightComponent* Light = Weak.Get())
			{
				const float Age = static_cast<float>(Kit->GetWorld()->GetTimeSeconds() - Start);
				Light->SetIntensity(60000.0f * FMath::Max(0.0f, 1.0f - Age / 0.6f));
			}
		}), 0.03f, true);
	}
}

void AChaosImpactPartyBomb::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority() && IsValid(FlightBall))
	{
		LastFlightLocation = FlightBall->GetActorLocation();
	}
	if (GetNetMode() == NM_DedicatedServer || bSpent || !Holder)
	{
		if (LandRing)
		{
			LandRing->SetVisibility(false);
			LandFill->SetVisibility(false);
		}
		return;
	}
	const double Now = GetNow();
	SetActorLocation(GetShownLocation());
	// The bomb is the ball: whatever ball its holder threw (the host's, or this screen's own early copy of it) is not seen.
	for (TActorIterator<AChaosImpactBall> It(GetWorld()); It; ++It)
	{
		if (!It->IsPickup() && It->GetThrowingPawn() == Holder && !It->IsHidden())
		{
			It->SetActorHiddenInGame(true);
		}
	}
	// A landed bomb's hand-over circle: a bright ring on the floor and a faint fill, both fading as it is about to fly back.
	if (!LandRing)
	{
		LandRingMaterial = ChaosImpactBallTypes::MakeAdditive(this, ChaosImpactPartyTag::BombColor, 2.5f);
		LandFillMaterial = ChaosImpactBallTypes::MakeAdditive(this, ChaosImpactPartyTag::BombColor, 0.25f);
		LandRing = ChaosImpactLightning::CreateComponent(this, Root, LandRingMaterial);
		LandFill = ChaosImpactLightning::CreateComponent(this, Root, LandFillMaterial);
		LandRing->SetUsingAbsoluteLocation(true);
		LandFill->SetUsingAbsoluteLocation(true);
		LandRing->SetUsingAbsoluteRotation(true);
		LandFill->SetUsingAbsoluteRotation(true);
	}
	const bool bLanded = State == EChaosImpactBombState::Landed;
	LandRing->SetVisibility(bLanded);
	LandFill->SetVisibility(bLanded);
	if (bLanded)
	{
		// (It lies there until its thrower throws again: the circle stays full.)
		const float Left = 1.0f;
		const float Pulse = 0.5f + 0.5f * FMath::Sin(static_cast<float>(Now) * 9.0f);
		LandRing->SetWorldLocationAndRotation(FVector(LandedAt), FRotator::ZeroRotator);
		LandFill->SetWorldLocationAndRotation(FVector(LandedAt), FRotator::ZeroRotator);
		ChaosImpactIceMeshes::FMeshBuffers Ring;
		ChaosImpactLightning::AppendRing(Ring, FVector(0.0f, 0.0f, 14.0f), ChaosImpactPartyTag::BombLandRadius, 16.0f, 96);
		ChaosImpactLightning::SetMesh(LandRing, Ring);
		// (The fill: one flat even sheet; a ribbon this wide would glow in stripes, one per piece.)
		ChaosImpactIceMeshes::FMeshBuffers Fill;
		{
			const int32 Segments = 72;
			const float Outer = ChaosImpactPartyTag::BombLandRadius * Left;
			for (int32 Index = 0; Index <= Segments; ++Index)
			{
				const float Angle = Index * UE_TWO_PI / Segments;
				const FVector Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f);
				Fill.Vertices.Append({FVector(0.0f, 0.0f, 11.0f) + Out * 8.0f, FVector(0.0f, 0.0f, 11.0f) + Out * FMath::Max(Outer, 10.0f)});
				Fill.Normals.Append({FVector::DownVector, FVector::DownVector});
				Fill.UVs.Append({FVector2D(0.5f, 0.5f), FVector2D(0.5f, 0.5f)});
				if (Index > 0)
				{
					const int32 A = (Index - 1) * 2;
					// Both windings, so it shows whichever way the material culls.
					Fill.Triangles.Append({A, A + 1, A + 2, A + 2, A + 1, A + 3, A, A + 2, A + 1, A + 2, A + 3, A + 1});
				}
			}
		}
		ChaosImpactLightning::SetMesh(LandFill, Fill);
		LandRingMaterial->SetScalarParameterValue(TEXT("Intensity"), 1.6f + 1.6f * Pulse);
		LandFillMaterial->SetScalarParameterValue(TEXT("Intensity"), 0.06f + 0.04f * Pulse);
	}
	const float Left = GetFuseLeft();
	const float Share = FuseTotal > 0.0f ? FMath::Clamp(Left / FuseTotal, 0.0f, 1.0f) : 0.0f;
	// Hotter as it burns down: the shell glows from its rim inward, faster and faster in the last seconds.
	const float Hurry = Left < 3.0f ? 1.0f - Left / 3.0f : 0.0f;
	const float Throb = 0.5f + 0.5f * FMath::Sin(static_cast<float>(Now) * (5.0f + 22.0f * Hurry));
	if (ShellMaterial)
	{
		ShellMaterial->SetScalarParameterValue(TEXT("Heat"), FMath::Clamp((1.0f - Share) * 0.55f + Hurry * 0.45f * Throb, 0.0f, 1.0f));
	}
	const float Flick = 0.75f + 0.25f * FMath::Sin(static_cast<float>(Now) * 41.0f) * FMath::Sin(static_cast<float>(Now) * 27.0f);
	Spark->SetRelativeLocation(FVector(3.0f + 9.0f * Share, 0.0f, 31.0f + 12.0f * Share));
	Spark->SetRelativeScale3D(FVector(0.07f * Flick));
	if (HaloMaterial)
	{
		HaloMaterial->SetScalarParameterValue(TEXT("Intensity"), 0.25f + 0.9f * Hurry * Throb);
	}
	Light->SetIntensity(900.0f + 1400.0f * Flick + 2200.0f * Hurry * Throb);
	// A slow turn while it rides; a wobble when it is about to go.
	const float Wobble = Hurry * FMath::Sin(static_cast<float>(Now) * 38.0f) * 9.0f;
	SetActorRotation(FRotator(Wobble, static_cast<float>(Now) * 40.0f, -Wobble * 0.6f));
	// The fuse ticks: once a second, then faster in the last three (a sharper tick).
	if (Now >= NextTickAt && Now - GivenAt > 0.3)
	{
		const bool bFast = Left < 3.0f;
		ChaosImpactSfx::PlayAt(this, bFast ? EChaosImpactSfx::PartyBombTickFast : EChaosImpactSfx::PartyBombTick, GetActorLocation());
		NextTickAt = Now + (Left < 1.5f ? 0.16 : bFast ? 0.32 : 1.0);
	}
}

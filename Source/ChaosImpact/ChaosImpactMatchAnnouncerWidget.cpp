#include "ChaosImpactMatchAnnouncerWidget.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "ChaosImpactMusic.h"
#include "ChaosImpactParty.h"
#include "ChaosImpactPartyTag.h"
#include "ChaosImpactPlayerController.h"
#include "ChaosImpactBallSwitch.h"
#include "ChaosImpactSettings.h"

#include "ChaosImpactBallTypes.h"
#include "ChaosImpactCharacter.h"
#include "ChaosImpactChargeWidget.h"
#include "ChaosImpactTouchControls.h"
#include "ChaosImpactGameViewportClient.h"
#include "ChaosImpactCrashBall.h"
#include "EngineUtils.h"
#include "ChaosImpactGameState.h"
#include "ChaosImpactPaint.h"
#include "ChaosImpactResults.h"
#include "ChaosImpactSfx.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "UObject/UObjectIterator.h"

namespace
{
	FString GetAnnouncerName(const APlayerState* Member)
	{
		if (!Member)
		{
			return TEXT("---");
		}
		const AChaosImpactCharacter* Character = Cast<AChaosImpactCharacter>(Member->GetPawn());
		return Character ? Character->GetOverheadDisplayName() : Member->GetPlayerName();
	}

	/** The duel's colours: side 0 red, side 1 blue (as the halves of the arena). */
	FLinearColor DuelSideColor(const int32 Side)
	{
		return ChaosImpactMatch::GetTeamColor(Side == 1 ? 1 : 0);
	}

	/** A stable 0-1 value per index, for confetti that looks random but does not flicker between frames. */
	float AnnouncerHash(const int32 Index, const float Salt)
	{
		return FMath::Frac(FMath::Sin(Index * 12.9898f + Salt * 78.233f) * 43758.5453f);
	}
}

void UChaosImpactMatchAnnouncerWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	ForceVolatile(true);
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		WidgetTree->RootWidget = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("AnnouncerRoot"));
	}
	SetVisibility(ESlateVisibility::HitTestInvisible);
	ResultsView = NewObject<UChaosImpactResultsView>(this);
}

void UChaosImpactMatchAnnouncerWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (ResultsView)
	{
		ResultsView->Tick(GetOwningPlayer(), InDeltaTime);
	}
	UpdateSounds();
	// Reuse the primary player's existing room presentation. Its pawn/HUD can change when switching
	// to spectating, so refresh the cache when that HUD leaves the player layer.
	if (!OnlineRoomOverlay || !OnlineRoomOverlay->IsInViewport())
	{
		OnlineRoomOverlay = nullptr;
		for (TObjectIterator<UChaosImpactChargeWidget> It; It; ++It)
		{
			if (It->GetOwningPlayer() == GetOwningPlayer() && It->IsInViewport())
			{
				OnlineRoomOverlay = *It;
				break;
			}
		}
	}
}

void UChaosImpactMatchAnnouncerWidget::UpdateSounds()
{
	const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	const bool bStarting = Match && Match->bOnlineRoom && !Match->bRoomMatchLevel && Match->Phase == EChaosImpactOnlinePhase::Starting;
	if (!Match || (!Match->bVersusMatch && !bStarting))
	{
		SoundPhase = -1;
		return;
	}
	// Starting (online, before the stage opens) counts as a phase of its own here.
	const int32 Phase = bStarting ? 1000 : static_cast<int32>(Match->Phase);
	if (Phase != SoundPhase)
	{
		SoundPhase = Phase;
		SoundSecond = MAX_int32;
		bSoundMinuteCalled = false;
		bSoundPodiumShown = false;
		if (bStarting)
		{
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchStarting);
		}
		else if (Match->Phase == EChaosImpactOnlinePhase::Match && !Match->Rules.bDuel)
		{
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchGo);
		}
		else if (Match->Phase == EChaosImpactOnlinePhase::Results)
		{
			// (A duel ends on its WIN, not the match's whistle.)
			ChaosImpactSfx::Play2D(this, Match->Rules.bDuel ? EChaosImpactSfx::DuelWin : EChaosImpactSfx::MatchFinish);
		}
	}
	const float Remaining = Match->GetPhaseRemainingSeconds();
	const int32 Seconds = FMath::CeilToInt(Remaining);
	if (bStarting)
	{
		// 3, 2, 1.
		if (Seconds > 0 && Seconds < SoundSecond)
		{
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchTick);
		}
		SoundSecond = Seconds;
	}
	else if (Match->Phase == EChaosImpactOnlinePhase::Intro)
	{
		if (Match->ReadyStartedAt > 0.0 && Match->ReadyStartedAt != SoundReadyAt)
		{
			SoundReadyAt = Match->ReadyStartedAt;
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchReady);
		}
	}
	else if ((Match->Phase == EChaosImpactOnlinePhase::Match && Match->Rules.bDuel && Match->bVersusMatch)
		|| (Match->IsTournament() && GetOwningPlayer() && Match->FindDuelFor(GetOwningPlayer()->PlayerState)))
	{
		// The duel: a sound for each step of a round, and the last five seconds of a round ticking (in a tournament,
		// the arena this machine's first player is in).
		const FChaosImpactDuelState& Duel = Match->IsTournament() ? *Match->FindDuelFor(GetOwningPlayer()->PlayerState) : Match->Duel;
		if (static_cast<int32>(Duel.Step) != SoundDuelStep || Duel.StepStartedAt != SoundDuelStepAt)
		{
			SoundDuelStep = static_cast<int32>(Duel.Step);
			SoundDuelStepAt = Duel.StepStartedAt;
			SoundSecond = MAX_int32;
			SoundReelsStopped = 0;
			// (The duel's own calls, not the ordinary match's.)
			switch (Duel.Step)
			{
			case EChaosImpactDuelStep::Opening: ChaosImpactSfx::Play2D(this, EChaosImpactSfx::DuelOpening); break;
			case EChaosImpactDuelStep::BallDraw: ChaosImpactSfx::Play2D(this, EChaosImpactSfx::DuelReelSpin); break;
			case EChaosImpactDuelStep::RoundIntro: ChaosImpactSfx::Play2D(this, EChaosImpactSfx::DuelRound); break;
			case EChaosImpactDuelStep::Fight: ChaosImpactSfx::Play2D(this, EChaosImpactSfx::DuelFight); break;
			case EChaosImpactDuelStep::SuddenDeath: ChaosImpactSfx::Play2D(this, EChaosImpactSfx::DuelSudden); break;
			case EChaosImpactDuelStep::RoundOver: ChaosImpactSfx::Play2D(this, EChaosImpactSfx::DuelRoundOver); break;
			case EChaosImpactDuelStep::Finished: ChaosImpactSfx::Play2D(this, EChaosImpactSfx::DuelWin); break;
			default: break;
			}
		}
		// The slot's reels: a tick as each one stops, rising, and the cheer once all three are in.
		if (Duel.Step == EChaosImpactDuelStep::BallDraw)
		{
			const float DrawAge = Match->GetDuelStepElapsed(Duel);
			while (SoundReelsStopped < ChaosImpactMatch::DuelBallPicks && DrawAge >= ChaosImpactMatch::DuelReelStopSeconds[SoundReelsStopped])
			{
				ChaosImpactSfx::Play2D(this, EChaosImpactSfx::DuelReelStop, 1.0f, 1.0f + SoundReelsStopped * 0.12f);
				if (++SoundReelsStopped == ChaosImpactMatch::DuelBallPicks)
				{
					ChaosImpactSfx::Play2D(this, EChaosImpactSfx::DuelReelDone);
				}
			}
		}
		const float RoundLeft = Match->GetDuelStepRemaining(Duel);
		const int32 RoundSeconds = FMath::CeilToInt(RoundLeft);
		if ((Duel.Step == EChaosImpactDuelStep::Fight || Duel.Step == EChaosImpactDuelStep::SuddenDeath)
			&& RoundLeft > 0.0f && RoundSeconds <= 5 && RoundSeconds < SoundSecond)
		{
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchTick, 1.0f, 1.0f + (5 - RoundSeconds) * 0.06f);
		}
		SoundSecond = RoundSeconds;
	}
	else if (Match->Phase == EChaosImpactOnlinePhase::Match)
	{
		const float Elapsed = Match->GetPhaseElapsedSeconds();
		if (!bSoundMinuteCalled && Elapsed + Remaining > 61.0f && Remaining <= 60.0f && Remaining > 58.5f)
		{
			bSoundMinuteCalled = true;
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchMinute);
		}
		// The last five seconds, each a little higher.
		if (Remaining > 0.0f && Seconds <= 5 && Seconds < SoundSecond)
		{
			ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchTick, 1.0f, 1.0f + (5 - Seconds) * 0.06f);
		}
		SoundSecond = Seconds;
	}
	else if (Match->Phase == EChaosImpactOnlinePhase::Results && ResultsView && ResultsView->IsActive()
		&& ResultsView->GetShowSeconds() >= 0.0f && !bSoundPodiumShown)
	{
		// The podium: confetti and the crowd.
		bSoundPodiumShown = true;
		UChaosImpactMusic::NotifyResultsShown(this);
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchConfetti);
		ChaosImpactSfx::Play2D(this, EChaosImpactSfx::MatchCheer);
	}
}

void UChaosImpactMatchAnnouncerWidget::PaintClockSlab(const FGeometry& TopCenter, FSlateWindowElementList& OutDrawElements, const int32 BaseLayer,
	const FString& Text, const FLinearColor& TextColor, const float BladeFill, const ChaosImpactPaint::FHudFill& BladeStyle, const bool bHurry)
{
	using namespace ChaosImpactPaint;
	// The clock: a broken-edged slab at the top with the time standing out on it and a blade under it of the time left.
	const auto At = [](const float X, const float Y) { return FVector2D(X, Y); };
	const FPainter ClockBase{TopCenter, OutDrawElements, BaseLayer + 1};
	const FPainter Slab = HudAbove(ClockBase);
	HudShard(Slab, {At(-122.0f, 4.0f), At(124.0f, 4.0f), At(142.0f, 32.0f), At(110.0f, 78.0f),
		At(-106.0f, 80.0f), At(-140.0f, 36.0f)}, bHurry ? MakeFill(FLinearColor(0.5f, 0.06f, 0.04f, 0.96f),
		FLinearColor(0.12f, 0.01f, 0.02f, 0.96f)) : NightFill, 4.0f, FVector2D(7.0, 8.0));
	const FPainter OnSlab = HudAbove(Slab);
	HudStroke(OnSlab, {At(-119.0f, 8.0f), At(122.0f, 8.0f), At(137.0f, 32.0f)}, bHurry ? FireFill.Top : IceFill.Middle, 3.0f);
	const TArray<FVector2D> Blade{At(-86.0f, 62.0f), At(80.0f, 62.0f), At(94.0f, 66.0f), At(80.0f, 70.0f),
		At(-90.0f, 70.0f)};
	HudPoly(OnSlab, HudInflate(Blade, 2.0f), SolidFill(Navy), 1);
	HudPoly(HudAbove(OnSlab, 1), HudClip(Blade, -90.0f + 184.0f * FMath::Clamp(BladeFill, 0.0f, 1.0f), false, true), BladeStyle, 2);
	const FPainter Digits{MakeSkewed(TopCenter, -120.0f, 2.0f, 240.0f, 66.0f, -0.12f), OutDrawElements, BaseLayer + 9};
	HudText3D(Digits, Text, 120.0f, -6.0f, 46.0f, TextColor, ETextAlign::Center);
}

void UChaosImpactMatchAnnouncerWidget::PaintZombiePanel(const FGeometry& TopCenter, FSlateWindowElementList& OutDrawElements,
	const int32 BaseLayer, const AChaosImpactGameState& Match, const double ServerNow, const float Time) const
{
	using namespace ChaosImpactPaint;
	int32 Humans = 0;
	int32 Zombies = 0;
	double LastTurn = -100.0;
	for (const AChaosImpactPlayerState* Member : Match.GetCompetitors(true))
	{
		(Member->bPartyZombie ? Zombies : Humans) += 1;
		LastTurn = FMath::Max(LastTurn, Member->PartyZombieSince);
	}
	const AChaosImpactPlayerState* Own = GetOwningPlayer() ? GetOwningPlayer()->GetPlayerState<AChaosImpactPlayerState>() : nullptr;
	const bool bOwnZombie = Own && Own->bPartyZombie;
	const bool bShared = GetGameInstance() && GetGameInstance()->GetLocalPlayers().Num() > 1;
	// Either side of the clock (nothing under it): the humans left on the left, the zombies on the right, each lit when it is
	// this player's own side; the zombies' plate flares when someone turns.
	const float Turned = LastTurn > 0.0 ? FMath::Clamp(1.0f - static_cast<float>(ServerNow - LastTurn) / 0.6f, 0.0f, 1.0f) : 0.0f;
	const float Breath = 0.5f + 0.5f * FMath::Sin(Time * 3.0f);
	const auto Side = [&](const bool bZombieSide)
	{
		constexpr float W = 190.0f;
		constexpr float H = 58.0f;
		constexpr float Top = 16.0f;
		const float Left = bZombieSide ? 150.0f : -150.0f - W;
		const FLinearColor Accent = bZombieSide ? ChaosImpactPartyTag::ZombieColor : Ice;
		const bool bOwnSide = Own && !bShared && bOwnZombie == bZombieSide;
		const float Flare = bZombieSide ? Turned : 0.0f;
		const FPainter Plate{TopCenter, OutDrawElements, BaseLayer + 2};
		if (Flare > 0.0f)
		{
			RoundedBox(Plate, Left - 7.0f * Flare, Top - 7.0f * Flare, W + 14.0f * Flare, H + 14.0f * Flare, H * 0.5f + 7.0f * Flare,
				WithAlpha(Accent, 0.45f * Flare));
		}
		RoundedBox(Plate, Left - 2.0f, Top - 2.0f, W + 4.0f, H + 4.0f, H * 0.5f + 2.0f, WithAlpha(Accent, bOwnSide ? 0.75f + 0.2f * Breath : 0.35f));
		const FPainter Face = HudAbove(Plate, 1);
		RoundedBox(Face, Left, Top, W, H, H * 0.5f, bZombieSide ? FLinearColor(0.02f, 0.06f, 0.03f, 0.92f) : FLinearColor(0.02f, 0.025f, 0.06f, 0.92f));
		const FPainter Front = HudAbove(Face, 1);
		const FVector2D IconAt(Left + 34.0f, Top + H * 0.5f);
		if (bZombieSide)
		{
			ChaosImpactPartyTag::PaintZombie(Front, IconAt, 17.0f * (1.0f + 0.25f * Flare), Time);
		}
		else
		{
			Front.Disc(IconAt + FVector2D(0.0, -8.0), 8.0f, Ice);
			RoundedBox(Front, static_cast<float>(IconAt.X) - 12.0f, static_cast<float>(IconAt.Y) + 1.0f, 24.0f, 15.0f, 7.0f, Ice);
		}
		HudText3D(HudAbove(Front, 2), bZombieSide ? TEXT("ゾンビ") : TEXT("人間"), Left + 62.0f, Top + 6.0f, 14.0f, WithAlpha(Accent, 0.95f),
			ETextAlign::Left, TEXT("Black"), 1.0f);
		const int32 Count = bZombieSide ? Zombies : Humans;
		HudText3D(HudAbove(Front, 2), FString::FromInt(Count), Left + W - 22.0f, Top + 6.0f, 40.0f,
			!bZombieSide && Count <= 1 ? FireFill.Top : bZombieSide ? FMath::Lerp(Paper, Accent, 0.3f + 0.5f * Flare) : Paper, ETextAlign::Right,
			TEXT("BlackItalic"), 2.0f);
		if (bOwnSide)
		{
			// (A small mark under this player's own side.)
			Front.Box(Left + 62.0f, Top + H - 12.0f, 54.0f, 3.0f, WithAlpha(Accent, 0.8f));
		}
	};
	Side(false);
	Side(true);
}

void UChaosImpactMatchAnnouncerWidget::PaintCrownPanel(const FGeometry& TopCenter, FSlateWindowElementList& OutDrawElements,
	const int32 BaseLayer, const AChaosImpactGameState& Match, const double ServerNow, const float Time) const
{
	using namespace ChaosImpactPaint;
	const AChaosImpactCrown* Crown = AChaosImpactCrown::Get(GetWorld());
	if (!Crown)
	{
		return;
	}
	const APlayerState* Holder = Crown->GetHolderState();
	const AChaosImpactPlayerState* Member = Cast<AChaosImpactPlayerState>(Holder);
	// A plate under the clock: the crown (its ring the count in progress), who wears it, and their counts left.
	constexpr float W = 330.0f;
	constexpr float H = 50.0f;
	constexpr float Top = 90.0f;
	const float Taken = Member ? FMath::Clamp(1.0f - static_cast<float>(ServerNow - Crown->GetState().TakenAt) / 0.6f, 0.0f, 1.0f) : 0.0f;
	const FPainter Plate{TopCenter, OutDrawElements, BaseLayer + 2};
	if (Taken > 0.0f)
	{
		RoundedBox(Plate, -W * 0.5f - 7.0f * Taken, Top - 7.0f * Taken, W + 14.0f * Taken, H + 14.0f * Taken, H * 0.5f + 7.0f * Taken,
			WithAlpha(ChaosImpactParty::CrownColor, 0.45f * Taken));
	}
	RoundedBox(Plate, -W * 0.5f - 2.0f, Top - 2.0f, W + 4.0f, H + 4.0f, H * 0.5f + 2.0f, WithAlpha(Member ? ChaosImpactParty::CrownColor : Muted, Member ? 0.9f : 0.35f));
	const FPainter Face = HudAbove(Plate, 1);
	RoundedBox(Face, -W * 0.5f, Top, W, H, H * 0.5f, FLinearColor(0.02f, 0.025f, 0.06f, 0.92f));
	const FPainter Front = HudAbove(Face, 1);
	const FVector2D IconAt(-W * 0.5f + 30.0f, Top + H * 0.5f + 1.0f);
	if (Member)
	{
		Front.Ring(IconAt, 19.0f, WithAlpha(ChaosImpactParty::CrownColor, 0.25f), 3.5f);
		Front.Arc(IconAt, 19.0f, -90.0f, -90.0f + 360.0f * Crown->GetCountProgress(), ChaosImpactParty::CrownColor, 3.5f);
	}
	ChaosImpactParty::PaintCrown(HudAbove(Front, 1), IconAt, 13.0f, Time, Member ? 1.0f : 0.25f);
	const FString Left = Member ? FString::FromInt(FMath::Max(0, ChaosImpactMatch::CrownGoalCounts - Member->Points)) : FString(TEXT("-"));
	const float CountW = HudMeasure(Left, 34.0f, TEXT("BlackItalic"));
	const FString Name = Member ? GetAnnouncerName(Member) : FString(TEXT("だれも持っていない"));
	const float NameX = -W * 0.5f + 58.0f;
	const float NameRoom = W - 58.0f - 26.0f - CountW - 44.0f;
	HudText3D(HudAbove(Front, 3), Name, NameX, Top + 13.0f, HudFit(Name, 19.0f, NameRoom), Member ? Paper : Muted, ETextAlign::Left, TEXT("Black"), 1.5f);
	if (Member)
	{
		HudText3D(HudAbove(Front, 3), TEXT("あと"), W * 0.5f - 22.0f - CountW - 6.0f, Top + 20.0f, 14.0f, WithAlpha(Paper, 0.8f), ETextAlign::Right,
			TEXT("Black"), 1.0f);
		const int32 Remaining = FMath::Max(0, ChaosImpactMatch::CrownGoalCounts - Member->Points);
		HudText3D(HudAbove(Front, 3), Left, W * 0.5f - 22.0f, Top + 4.0f, 34.0f, Remaining <= 5 ? FireFill.Top : Gold, ETextAlign::Right, TEXT("BlackItalic"), 2.0f);
	}
}

void UChaosImpactMatchAnnouncerWidget::PaintCrashScoreboard(const FGeometry& TopCenter, FSlateWindowElementList& OutDrawElements,
	const int32 BaseLayer, const AChaosImpactGameState& Match, const double ServerNow, const float Time) const
{
	using namespace ChaosImpactPaint;
	const auto At = [](const float X, const float Y) { return FVector2D(X, Y); };
	const auto TeamFill = [](const int32 Team)
	{
		const FLinearColor Color = ChaosImpactMatch::GetTeamColor(Team);
		return MakeFill(FMath::Lerp(Color, Paper, 0.45f), Color * FLinearColor(0.5f, 0.5f, 0.5f, 1.0f));
	};
	const auto Since = [ServerNow](const double When) { return When > 0.0 ? static_cast<float>(ServerNow - When) : 100.0f; };
	const int32 Leader = Match.GetCrashLeader();
	// Laid out the way the field is seen: when the camera has the blue goal on the left, so has the scoreboard.
	// (Every view of a match looks the same way, so the first player's camera stands for all.)
	float Flip = 1.0f;
	FVector GoalAt[2];
	int32 GoalsFound = 0;
	for (TActorIterator<AChaosImpactCrashGoal> It(GetWorld()); It; ++It)
	{
		GoalAt[FMath::Clamp(It->GetTeamIndex(), 0, 1)] = It->GetActorLocation();
		++GoalsFound;
	}
	if (const APlayerController* Viewer = GetOwningPlayer(); Viewer && GoalsFound >= 2)
	{
		FVector Camera;
		FRotator Rotation;
		Viewer->GetPlayerViewPoint(Camera, Rotation);
		const FVector Right = FRotationMatrix(Rotation).GetUnitAxis(EAxis::Y);
		Flip = FVector::DotProduct(Right, GoalAt[1] - GoalAt[0]) < 0.0 ? -1.0f : 1.0f;
	}
	// -1 for the team shown on the left, +1 for the right.
	const auto SideOf = [Flip](const int32 Team) { return (Team == 0 ? -1.0f : 1.0f) * Flip; };

	// The counts: a plate each side of the clock. A count that just went down flashes.
	for (int32 Team = 0; Team < 2; ++Team)
	{
		const float X = SideOf(Team) < 0.0f ? -374.f : 180.f;
		const FLinearColor Accent = ChaosImpactMatch::GetTeamColor(Team);
		const float Drop = Since(Match.Crash.CountDroppedAt[Team]);
		const float Punch = Drop >= 0.0f && Drop < 1.0f ? FMath::Exp(-9.0f * Drop) : 0.0f;
		const FPainter Plate{TopCenter, OutDrawElements, BaseLayer + 3};
		HudShard(Plate, {At(X, 6), At(X + 194, 6), At(X + 182, 82), At(X - 14, 82)},
			Leader == Team ? MakeFill(FMath::Lerp(NightFill.Top, Accent, 0.35f), NightFill.Bottom) : NightFill, 3.f, FVector2D(4, 5),
			FMath::Lerp(Navy, Paper, Punch * 0.8f));
		const FPainter Face = HudAbove(Plate);
		HudStroke(Face, {At(X + 3, 79), At(X + 179, 79)}, FMath::Lerp(Accent, Paper, Punch), Leader == Team ? 7.f : 5.f);
		Face.Text(ChaosImpactMatch::GetTeamName(Team), X + 12, 13, 17, Paper, ETextAlign::Left, TEXT("Bold"), 1.f, Ink);
		if (Leader == Team)
		{
			Face.Text(TEXT("リード"), X + 12, 44, 16, FMath::Lerp(Accent, Paper, 0.25f + 0.25f * FMath::Sin(Time * 5.0f)),
				ETextAlign::Left, TEXT("Black"), 1.f, Ink);
		}
		HudText3D(HudAbove(Face), FString::FromInt(Match.GetCrashCount(Team)), X + 164, 24, 43.0f,
			FMath::Lerp(Paper, Accent, Punch * 0.6f), ETextAlign::Right);
	}

	// The gauge: the red goal on the left, the blue goal on the right, as the counts sit.
	constexpr float G = 300.0f;
	constexpr float Y = 106.0f;
	const FPainter Track{TopCenter, OutDrawElements, BaseLayer + 5};
	HudShard(Track, {At(-G, Y - 9), At(G + 7, Y - 9), At(G, Y + 9), At(-G - 7, Y + 9)}, NightFill, 2.f, FVector2D(2, 3));
	const FPainter OnTrack = HudAbove(Track);
	// How far each team has got: red's bar runs right towards the blue goal, blue's left towards the red goal.
	for (int32 Team = 0; Team < 2; ++Team)
	{
		const int32 Count = Match.GetCrashCount(Team);
		const float Reach = FMath::Clamp((100 - Count) / 99.0f, 0.0f, 1.0f) * G;
		if (Reach > 1.0f)
		{
			// Each team's bar runs from the middle towards the other team's goal.
			const float Tip = -SideOf(Team) * Reach;
			const float From = FMath::Min(0.0f, Tip);
			const float To = FMath::Max(0.0f, Tip);
			HudPoly(OnTrack, {At(From, Y - 5), At(To, Y - 5), At(To, Y + 5), At(From, Y + 5)}, TeamFill(Team), 2);
			OnTrack.Box(Tip - 1.5f, Y - 9, 3, 18, WithAlpha(Paper, 0.85f));
		}
	}
	for (int32 Tick = -3; Tick <= 3; ++Tick)
	{
		const float TX = Tick * G / 4.0f;
		HudAbove(OnTrack).Box(TX - (Tick == 0 ? 1.5f : 1.0f), Y - (Tick == 0 ? 12 : 4), Tick == 0 ? 3.f : 2.f, Tick == 0 ? 24.f : 8.f,
			WithAlpha(Paper, Tick == 0 ? 0.75f : 0.3f));
	}
	// The goals at either end throb faster the closer the giant ball gets to them.
	const float Progress = FMath::Clamp(Match.Crash.Progress, -1.0f, 1.0f);
	for (int32 Team = 0; Team < 2; ++Team)
	{
		const float Side = SideOf(Team);
		const float Danger = FMath::Clamp((Progress * (Team == 0 ? -1.0f : 1.0f) - 0.55f) / 0.45f, 0.0f, 1.0f);
		const float Throb = Danger * (0.5f + 0.5f * FMath::Sin(Time * FMath::Lerp(6.0f, 16.0f, Danger)));
		const FLinearColor Color = FMath::Lerp(ChaosImpactMatch::GetTeamColor(Team), Paper, Throb * 0.6f);
		const float GX = Side * (G + 34.0f);
		const float Scale = 1.0f + 0.22f * Throb;
		const FPainter Goal{TopCenter, OutDrawElements, BaseLayer + 6};
		if (Danger > 0.0f)
		{
			Goal.Disc(At(GX, Y), 26.0f * Scale, WithAlpha(ChaosImpactMatch::GetTeamColor(Team), 0.35f * Throb));
		}
		const float W = 15.0f * Scale;
		const float H = 15.0f * Scale;
		HudPoly(HudAbove(Goal, 1), {At(GX - W, Y - H + 4), At(GX + W, Y - H + 4), At(GX + W, Y + H), At(GX - W, Y + H)},
			SolidFill(WithAlpha(Navy, 0.85f)), 1);
		// Posts and crossbar, the net in lines behind.
		const FPainter Frame = HudAbove(Goal, 2);
		for (int32 Strand = 1; Strand < 4; ++Strand)
		{
			const float SX = GX - W + 2.0f * W * Strand / 4.0f;
			HudStroke(Frame, {At(SX, Y - H + 6), At(SX, Y + H)}, WithAlpha(Color, 0.45f), 1.5f);
		}
		HudStroke(HudAbove(Frame, 1), {At(GX - W, Y + H), At(GX - W, Y - H + 2), At(GX + W, Y - H + 2), At(GX + W, Y + H)}, Color, 4.0f);
	}
	// The giant ball itself, in the colour of the team that pushed it last.
	const float BX = Progress * G * Flip;
	const int32 Pusher = Match.Crash.LastPushTeam;
	const FLinearColor BallColor = Pusher == 0 || Pusher == 1 ? ChaosImpactMatch::GetTeamColor(Pusher) : Gold;
	const float Recovered = Since(Match.Crash.LastRecoveryAt);
	const float Flash = Recovered >= 0.0f && Recovered < 0.8f ? 1.0f - Recovered / 0.8f : 0.0f;
	const FPainter Marker{TopCenter, OutDrawElements, BaseLayer + 10};
	Marker.Disc(At(BX + 2, Y + 3), 14.0f, WithAlpha(Extrude, 0.9f));
	Marker.Disc(At(BX, Y), 14.0f, Navy);
	HudAbove(Marker, 1).Disc(At(BX, Y), 11.0f, FMath::Lerp(BallColor, Paper, Flash * 0.8f));
	HudAbove(Marker, 2).Disc(At(BX - 3.5f, Y - 4), 3.5f, WithAlpha(Paper, 0.85f));
	if (Flash > 0.0f)
	{
		HudAbove(Marker, 2).Ring(At(BX, Y), 14.0f + 22.0f * (1.0f - Flash), WithAlpha(Paper, Flash), 2.0f);
	}
}

int32 UChaosImpactMatchAnnouncerWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, const int32 LayerId,
	const FWidgetStyle& InWidgetStyle, const bool bParentEnabled) const
{
	CSV_SCOPED_TIMING_STAT_EXCLUSIVE(CIAnnouncerPaint);
	using namespace ChaosImpactPaint;

	int32 BaseLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId,
		InWidgetStyle, bParentEnabled);
	if (OnlineRoomOverlay && (!ResultsView || !ResultsView->IsActive()))
	{
		OnlineRoomOverlay->PaintOnlineOverlay(AllottedGeometry, OutDrawElements, BaseLayer + 1);
		BaseLayer += 20;
	}
	// ルール確認, opened by any player on this machine: over everything while it is open.
	if (OnlineRoomOverlay && GetGameInstance())
	{
		for (ULocalPlayer* Local : GetGameInstance()->GetLocalPlayers())
		{
			const auto* Opener = Local ? Cast<AChaosImpactPlayerController>(Local->GetPlayerController(GetWorld())) : nullptr;
			if (Opener && Opener->IsRuleCardOpen())
			{
				OnlineRoomOverlay->PaintRuleDetails(AllottedGeometry, OutDrawElements, BaseLayer + 30, Opener);
				return BaseLayer + 80;
			}
		}
	}
	// The results (podium, numbers) take the whole screen once FINISH is over; online they stay into the lobby.
	if (ResultsView && ResultsView->IsActive() && ResultsView->GetShowSeconds() >= 0.0f)
	{
		return ResultsView->Paint(AllottedGeometry, OutDrawElements, BaseLayer + 1);
	}
	const AChaosImpactGameState* Match = GetWorld() ? GetWorld()->GetGameState<AChaosImpactGameState>() : nullptr;
	const FVector2f Size = AllottedGeometry.GetLocalSize();
	// (The match level's wait for everyone to arrive is no countdown.)
	const bool bStarting = Match && Match->bOnlineRoom && !Match->bRoomMatchLevel && Match->Phase == EChaosImpactOnlinePhase::Starting;
	struct FDuelView { FGeometry Area; const FChaosImpactDuelState* Duel; const APlayerController* Viewer; };
	TArray<FDuelView> DuelViews;
	if (Match && Match->IsTournament() && GetGameInstance() && Size.X >= 1.0f && Size.Y >= 1.0f)
	{
		for (ULocalPlayer* Local : GetGameInstance()->GetLocalPlayers())
		{
			const APlayerController* Viewer = Local ? Local->GetPlayerController(GetWorld()) : nullptr;
			const FChaosImpactDuelState* Arena = Viewer ? Match->FindDuelFor(Viewer->PlayerState) : nullptr;
			if (!Arena || Local->Size.X <= 0.0 || Local->Size.Y <= 0.0)
			{
				continue;
			}
			const FVector2f PaneSize(Size.X * Local->Size.X, Size.Y * Local->Size.Y);
			DuelViews.Add({AllottedGeometry.MakeChild(PaneSize, FSlateLayoutTransform(FVector2f(Size.X * Local->Origin.X, Size.Y * Local->Origin.Y))),
				Arena, Viewer});
		}
	}
	else if (Match && Match->Phase == EChaosImpactOnlinePhase::Match && Match->Rules.bDuel && Match->bVersusMatch)
	{
		DuelViews.Add({AllottedGeometry, &Match->Duel, nullptr});
	}
	const bool bDuelView = !DuelViews.IsEmpty();
	if (!Match || (!Match->bVersusMatch && !bStarting && !bDuelView) || Size.X < 1.0f || Size.Y < 1.0f)
	{
		return BaseLayer;
	}
	const float S = FMath::Clamp(FMath::Min(Size.X / 1600.0f, Size.Y / 900.0f), 0.42f, 1.4f) * ChaosImpactSettings::GetHudSizeFactor();
	const FGeometry Center = MakeAnchor(AllottedGeometry, Size.X * 0.5f, Size.Y * 0.5f, S);
	// (スマホ版: the clock and the scoreboards where the player put them, 設定 → ボタン・画面の配置.)
	const FGeometry TopCenter = MakeAnchor(UChaosImpactChargeWidget::MoveForTouch(GetOwningPlayer(), AllottedGeometry, FChaosImpactTouchCustom::Match),
		Size.X * 0.5f, 0.0f, S);
	const double ServerNow = Match->GetServerWorldTimeSeconds();
	const bool bTeams = Match->IsTeamBattle();

	// A word scaled about the screen centre: it lands slightly large and settles, standing out like the logo's letters.
	const auto PaintCallout = [&](const FString& Word, const float TextSize, const float Scale, const float Alpha,
		const FLinearColor& Color, const int32 Layer)
	{
		const FGeometry Space = MakeSkewed(Center, -800.0f, -TextSize * 0.8f, 1600.0f, TextSize * 1.6f, -0.12f, Scale);
		HudText3D(FPainter{Space, OutDrawElements, Layer + 3, Alpha}, Word, 800.0f, 0.0f, TextSize, Color, ETextAlign::Center,
			TEXT("BlackItalic"), TextSize * 0.07f);
	};

	if (bStarting)
	{
		// Everyone is ready (or the wait ran out): a band sweeps in, then 3, 2, 1 before the stage opens.
		const float Elapsed = Match->GetPhaseElapsedSeconds();
		const float Remaining = Match->GetPhaseRemainingSeconds();
		const float BandIn = EaseOut(Elapsed / 0.3f);
		const float BandOut = FMath::Clamp((0.25f - Remaining) / 0.25f, 0.0f, 1.0f);
		const FGeometry Band = MakeSkewed(Center, -1300.0f + (1.0f - BandIn) * -900.0f, -120.0f, 2600.0f, 240.0f, -0.18f);
		const FPainter BandPainter{Band, OutDrawElements, BaseLayer + 1, 1.0f - BandOut};
		BandPainter.Box(0.0f, 0.0f, 2600.0f, 240.0f, FLinearColor(0.012f, 0.016f, 0.03f, 0.82f));
		BandPainter.Box(0.0f, 0.0f, 2600.0f, 8.0f, Ice);
		BandPainter.Box(0.0f, 232.0f, 2600.0f, 8.0f, Fire);
		if (Elapsed < 0.35f)
		{
			const FPainter Flash{AllottedGeometry, OutDrawElements, BaseLayer + 1};
			Flash.Box(0.0f, 0.0f, Size.X, Size.Y, WithAlpha(Paper, 0.35f * (1.0f - Elapsed / 0.35f)));
		}
		const float WordIn = FMath::Clamp((Elapsed - 0.1f) / 0.15f, 0.0f, 1.0f);
		const FGeometry WordSpace = MakeSkewed(Center, -800.0f, -96.0f, 1600.0f, 120.0f, 0.0f,
			1.0f + 0.5f * FMath::Exp(-10.0f * FMath::Max(0.0f, Elapsed - 0.1f)));
		const FPainter Word{WordSpace, OutDrawElements, BaseLayer + 2, WordIn * (1.0f - BandOut)};
		if (Match->Matchmade == EChaosImpactMatchmade::Random)
		{
			// ランダムマッチ: the rule drawn for this game, and what wins it, before the stage opens.
			const FChaosImpactMatchRules& Rules = Match->Rules;
			const FString RuleName = Rules.IsRubyRush() ? TEXT("ルビーラッシュ") : Rules.IsCrownKeep() ? TEXT("クラウンキープ")
				: TEXT("個人戦");
			const FString RuleHow = Rules.IsRubyRush() ? TEXT("ルビーを一番多く集めた人の勝ち")
				: Rules.IsCrownKeep() ? FString::Printf(TEXT("王冠を合計%dカウント持てば勝ち"), ChaosImpactMatch::CrownGoalCounts)
				: TEXT("ポイントを一番かせいだ人の勝ち");
			const FPainter Above{Center, OutDrawElements, BaseLayer + 2, WordIn * (1.0f - BandOut)};
			Above.Text(TEXT("今回のルール"), 0.0f, -190.0f, 34.0f, Gold, ETextAlign::Center, TEXT("Black"), 3.0f, Ink);
			Word.Text(RuleName, 800.0f, 0.0f, FMath::Min(84.0f, HudFit(RuleName, 84.0f, 1500.0f, TEXT("Black"))), Paper,
				ETextAlign::Center, TEXT("Black"), 5.0f, Ink);
			Above.Text(RuleHow, 0.0f, 150.0f, FMath::Min(30.0f, HudFit(RuleHow, 30.0f, 1400.0f, TEXT("Bold"))), Paper,
				ETextAlign::Center, TEXT("Bold"), 3.0f, Ink);
		}
		else
		{
			Word.Text(TEXT("試合を開始します"), 800.0f, 0.0f, 84.0f, Paper, ETextAlign::Center, TEXT("Black"), 5.0f, Ink);
		}
		const int32 Seconds = FMath::CeilToInt(Remaining);
		if (Seconds > 0)
		{
			const float Local = static_cast<float>(Seconds) - Remaining;
			const FGeometry NumberSpace = MakeSkewed(Center, -200.0f, 20.0f, 400.0f, 100.0f, 0.0f,
				1.0f + 0.6f * FMath::Exp(-9.0f * Local));
			const FPainter Number{NumberSpace, OutDrawElements, BaseLayer + 2, WordIn * (1.0f - 0.5f * Local)};
			Number.Text(FString::FromInt(Seconds), 200.0f, 0.0f, 80.0f, Gold, ETextAlign::Center, TEXT("Black"), 5.0f, Ink);
		}
		return BaseLayer + 3;
	}

	if (Match->Phase == EChaosImpactOnlinePhase::Intro)
	{
		if (Match->Rules.bBattleRoyale && Match->ReadyStartedAt <= 0.f && Match->GetIntroElapsedSeconds() >= .2f && Match->GetIntroElapsedSeconds() < 2.8f)
		{
			const float Alpha = FMath::Min(1.f, (Match->GetIntroElapsedSeconds() - .2f) * 5.f)
				* (1.f - FMath::Clamp((Match->GetIntroElapsedSeconds() - 2.3f) * 2.f, 0.f, 1.f));
			PaintCallout(TEXT("バトルロイヤル"), 88.f, 1.f, Alpha, Paper, BaseLayer + 2);
			FPainter{Center, OutDrawElements, BaseLayer + 7, Alpha}.Text(TEXT("生き残れ！"), 0.f, 88.f, 38.f, Gold, ETextAlign::Center, TEXT("Black"), 3.f, Ink);
		}
		if (Match->ReadyStartedAt > 0.0)
		{
			const float T = static_cast<float>(ServerNow - Match->ReadyStartedAt);
			PaintCallout(TEXT("Ready?"), 96.0f, 1.0f + 0.6f * FMath::Exp(-11.0f * T), EaseOut(T / 0.12f), Paper, BaseLayer + 2);
		}
		else if (Match->bOnlineRoom
			&& Match->GetIntroElapsedSeconds() > ChaosImpactMatch::FlyoverSeconds + ChaosImpactMatch::DiveSeconds + 0.3f)
		{
			// This screen is done; someone else's opening is still playing.
			const float Pulse = 0.55f + 0.35f * FMath::Sin(static_cast<float>(FPlatformTime::Seconds()) * 4.0f);
			const FPainter Waiting{Center, OutDrawElements, BaseLayer + 1, Pulse};
			Waiting.Text(TEXT("ほかのプレイヤーを待っています"), 0.0f, 60.0f, 20.0f, Paper, ETextAlign::Center,
				TEXT("Regular"), 2.0f, Ink);
		}
		return BaseLayer + 7;
	}

	if (Match->Phase == EChaosImpactOnlinePhase::Match && Match->UsesSurvival())
	{
		PaintRoyaleHUD(AllottedGeometry, OutDrawElements, BaseLayer + 1, *Match);
		const auto& Royale = Match->Royale;
		const float Elapsed = Match->GetPhaseElapsedSeconds();
		const float Remaining = Match->GetPhaseRemainingSeconds();
		const double Now = FPlatformTime::Seconds();
		// The last two players (or teams): called once, the moment it comes down to them.
		if (RoyaleShownSides != Royale.AliveSides)
		{
			if (Royale.AliveSides == 2 && RoyaleShownSides > 2 && !Royale.bSuddenDeath)
			{
				RoyaleLastTwoAt = Now;
			}
			RoyaleShownSides = Royale.AliveSides;
		}
		if (Elapsed < 1.1f)
		{
			PaintCallout(TEXT("GO!"), 150.0f, FMath::Lerp(2.0f, 1.0f, EaseOut(Elapsed / 0.18f)),
				1.0f - FMath::Clamp((Elapsed - 0.7f) / 0.4f, 0.0f, 1.0f), Paper, BaseLayer + 12);
		}
		// 爆弾ドッジ: a new bomb dropping on someone (this player reads it as their own).
		if (Match->IsBombDodge() && Elapsed >= 1.1f)
		{
			const AChaosImpactPartyBomb* Fresh = nullptr;
			for (const AChaosImpactPartyBomb* Bomb : Match->PartyBombs)
			{
				if (IsValid(Bomb) && Bomb->IsNewBomb() && Bomb->GetHolder() && (!Fresh || Bomb->GetGivenAt() > Fresh->GetGivenAt()))
				{
					Fresh = Bomb;
				}
			}
			const float Age = Fresh ? static_cast<float>(ServerNow - Fresh->GetGivenAt()) - 0.6f : 100.0f;
			if (Age >= 0.0f && Age < 1.3f)
			{
				const bool bShared = GetGameInstance() && GetGameInstance()->GetLocalPlayers().Num() > 1;
				const APlayerState* Holder = Fresh->GetHolder()->GetPlayerState();
				const bool bMine = !bShared && GetOwningPlayer() && GetOwningPlayer()->PlayerState == Holder;
				const FString Word = bMine ? FString(TEXT("爆弾がきた！")) : FString::Printf(TEXT("%sに爆弾！"), *GetAnnouncerName(Holder));
				PaintCallout(Word, HudFit(Word, 76.0f, 1500.0f, TEXT("BlackItalic")), 1.0f + 0.3f * FMath::Exp(-11.0f * Age),
					EaseOut(Age / 0.1f) * (1.0f - FMath::Clamp((Age - 0.9f) / 0.4f, 0.0f, 1.0f)),
					FMath::Lerp(ChaosImpactPartyTag::BombColor, Paper, 0.2f), BaseLayer + 12);
			}
		}
		const float SuddenAge = static_cast<float>(ServerNow - Royale.SuddenDeathStartedAt);
		const float LastTwoAge = static_cast<float>(Now - RoyaleLastTwoAt);
		if (Royale.bSuddenDeath && SuddenAge >= 0.0f && SuddenAge < 2.2f)
		{
			// Sudden death: only the leaders are left, on one health each.
			const float Alpha = EaseOut(SuddenAge / 0.12f) * (1.0f - FMath::Clamp((SuddenAge - 1.8f) / 0.4f, 0.0f, 1.0f));
			PaintCallout(TEXT("サドンデス！"), 104.0f, 1.0f + 0.6f * FMath::Exp(-11.0f * SuddenAge), Alpha, Paper, BaseLayer + 12);
			FPainter{Center, OutDrawElements, BaseLayer + 16, Alpha}.Text(TEXT("首位だけで決着！"), 0.0f, 86.0f, 30.0f, Gold,
				ETextAlign::Center, TEXT("Black"), 3.0f, Ink);
		}
		else if (LastTwoAge >= 0.0f && LastTwoAge < 1.8f)
		{
			const float Alpha = EaseOut(LastTwoAge / 0.12f) * (1.0f - FMath::Clamp((LastTwoAge - 1.4f) / 0.4f, 0.0f, 1.0f));
			PaintCallout(Match->IsTeamBattle() ? TEXT("残り2チーム！") : TEXT("一騎打ち！"), 96.0f, 1.0f + 0.6f * FMath::Exp(-11.0f * LastTwoAge),
				Alpha, Gold, BaseLayer + 12);
		}
		else if (!Royale.bSuddenDeath && Remaining <= 60.0f && Remaining > 58.2f && Elapsed + Remaining > 61.0f)
		{
			const float Age = 60.0f - Remaining;
			PaintCallout(TEXT("あと1分！"), 96.0f, 1.0f + 0.6f * FMath::Exp(-11.0f * Age),
				EaseOut(Age / 0.12f) * (1.0f - FMath::Clamp((Age - 1.4f) / 0.4f, 0.0f, 1.0f)), Gold, BaseLayer + 12);
		}
		if (Remaining > 0.0f && Remaining <= 5.0f && !(Royale.bSuddenDeath && SuddenAge < 2.2f))
		{
			const int32 Seconds = FMath::CeilToInt(Remaining);
			const float Local = static_cast<float>(Seconds) - Remaining;
			PaintCallout(FString::FromInt(Seconds), 120.0f, 1.0f + 0.5f * FMath::Exp(-8.0f * Local), 0.7f * (1.0f - 0.6f * Local), Paper,
				BaseLayer + 12);
		}
		return BaseLayer + 20;
	}
	if (bDuelView)
	{
		// The duel's own screen: one for the room's duel, or in a tournament one for each player here in an arena (in
		// their own part of a split screen).
		for (const FDuelView& View : DuelViews)
		{
			PaintingDuel = View.Duel;
			PaintingViewer = View.Viewer;
			const FVector2f ViewSize = View.Area.GetLocalSize();
			const float ViewScale = FMath::Clamp(FMath::Min(ViewSize.X / 1600.0f, ViewSize.Y / 900.0f), 0.42f, 1.4f) * ChaosImpactSettings::GetHudSizeFactor();
			const FGeometry ViewCenter = MakeAnchor(View.Area, ViewSize.X * 0.5f, ViewSize.Y * 0.5f, ViewScale);
			const FGeometry ViewTop = MakeAnchor(View.Area, ViewSize.X * 0.5f, 0.0f, ViewScale);
			const auto ViewCallout = [&](const FString& Word, const float TextSize, const float Scale, const float Alpha,
				const FLinearColor& Color, const int32 Layer)
			{
				const FGeometry Space = MakeSkewed(ViewCenter, -800.0f, -TextSize * 0.8f, 1600.0f, TextSize * 1.6f, -0.12f, Scale);
				HudText3D(FPainter{Space, OutDrawElements, Layer + 3, Alpha}, Word, 800.0f, 0.0f, TextSize, Color, ETextAlign::Center,
					TEXT("BlackItalic"), TextSize * 0.07f);
			};
		const float Time = static_cast<float>(FMath::Fmod(FPlatformTime::Seconds(), 3600.0));
		const FChaosImpactDuelState& Duel = *PaintingDuel;
		// (A tournament match's opening has the screen to itself, as a duel's does.)
		if (Duel.Step != EChaosImpactDuelStep::Opening)
		{
			PaintDuelScoreboard(ViewTop, OutDrawElements, BaseLayer + 1, *Match, Time);
		}
		const float Age = Match->GetDuelStepElapsed(Duel);
		const auto Fade = [](const float T, const float Hold, const float Out) { return EaseOut(T / 0.12f) * (1.0f - FMath::Clamp((T - Hold) / Out, 0.0f, 1.0f)); };
		if (Duel.Step == EChaosImpactDuelStep::Opening)
		{
			// A tournament's match opening, as a match opens: bars top and bottom, the round's name in the opening's own
			// type, and how it is won under it.
			FString RoundName;
			int32 ArenaStage = Match->Rules.StageIndex;
			for (const FChaosImpactTournamentArena& Arena : Match->TournamentArenas)
			{
				ArenaStage = &Arena.Duel == View.Duel ? Arena.Stage : ArenaStage;
				if (&Arena.Duel == View.Duel && Match->Tournament.Matches.IsValidIndex(Arena.Match))
				{
					// One match at a time: which of the round's matches this is (準決勝 第1試合); all at once: the round only.
					const FChaosImpactTournamentMatch& Played = Match->Tournament.Matches[Arena.Match];
					RoundName = Match->Tournament.GetMatchName(Arena.Match);
					// (Counted among the round's matches really played: a bye is no match.)
					int32 Number = 1;
					int32 InRound = 0;
					for (const FChaosImpactTournamentMatch& Other : Match->Tournament.Matches)
					{
						if (Other.Round == Played.Round && Other.Group == Played.Group && !Other.bBye)
						{
							++InRound;
							Number += Other.Slot < Played.Slot ? 1 : 0;
						}
					}
					if (!Match->Tournament.IsSimultaneous() && InRound > 1)
					{
						RoundName += FString::Printf(TEXT(" 第%d試合"), Number);
					}
				}
			}
			const FVector2f PaneSize = View.Area.GetLocalSize();
			const float Bars = EaseOut(Age / 0.4f) * (1.0f - FMath::Clamp((Age - (ChaosImpactTournament::OpeningSeconds - 0.5f)) / 0.5f, 0.0f, 1.0f));
			const FPainter Frame{View.Area, OutDrawElements, BaseLayer + 8};
			Frame.Box(0.0f, 0.0f, PaneSize.X, PaneSize.Y * 0.09f * Bars, Ink);
			Frame.Box(0.0f, PaneSize.Y - PaneSize.Y * 0.09f * Bars, PaneSize.X, PaneSize.Y * 0.09f * Bars, Ink);
			// Over the flyover, as a match's opening is (the camera then dives into the player).
			const float In = EaseOut((Age - 0.3f) / 0.35f);
			const float Out = FMath::Clamp((Age - (ChaosImpactMatch::FlyoverSeconds - 0.35f)) / 0.3f, 0.0f, 1.0f);
			if (In > 0.0f && Out < 1.0f)
			{
				const float Alpha = In * (1.0f - Out);
				const float Rise = (1.0f - In) * 16.0f;
				const FPainter Words{ViewCenter, OutDrawElements, BaseLayer + 10, Alpha};
				// (Each line fits across this player's part of the screen.)
				const float Across = PaneSize.X / ViewScale - 80.0f;
				const FString Goal = TEXT("相手を3回当てて倒せ！");
				const FString Detail = FString::Printf(TEXT("%s ・ 1ラウンド%d秒 ・ %s"), *ChaosImpactMatch::DescribeRule(Match->Rules),
					FMath::RoundToInt(ChaosImpactMatch::DuelRoundSeconds), ChaosImpactMatch::GetDuelStageName(ArenaStage));
				Words.Text(RoundName, 0.0f, -172.0f + Rise, HudFit(RoundName, 76.0f, Across), Gold, ETextAlign::Center, TEXT("Black"), 3.0f, Ink);
				Words.Text(Goal, 0.0f, -78.0f + Rise, HudFit(Goal, 52.0f, Across), Paper, ETextAlign::Center, TEXT("Black"), 3.0f, Ink);
				Words.Box(-150.0f * In, 14.0f + Rise, 300.0f * In, 2.0f, WithAlpha(Paper, 0.6f));
				Words.Text(Detail, 0.0f, 28.0f + Rise, HudFit(Detail, 22.0f, Across, TEXT("Regular")), WithAlpha(Paper, 0.85f), ETextAlign::Center,
					TEXT("Regular"), 2.0f, Ink);
			}
		}
		else if (Duel.Step == EChaosImpactDuelStep::BallDraw)
		{
			PaintDuelBallSlot(ViewCenter, OutDrawElements, BaseLayer + 10, *Match, Time);
		}
		else if (Duel.Step == EChaosImpactDuelStep::RoundIntro && Age < 1.6f)
		{
			const bool bFinal = Duel.Round >= ChaosImpactMatch::DuelMaxRounds
				|| (Duel.Wins[0] == ChaosImpactMatch::DuelRoundsToWin - 1 && Duel.Wins[1] == ChaosImpactMatch::DuelRoundsToWin - 1);
			ViewCallout(bFinal ? FString(TEXT("FINAL ROUND")) : FString::Printf(TEXT("ROUND %d"), Duel.Round), 110.0f,
				1.0f + 0.6f * FMath::Exp(-11.0f * Age), Fade(Age, 1.2f, 0.4f), bFinal ? Gold : Paper, BaseLayer + 12);
		}
		else if (Duel.Step == EChaosImpactDuelStep::Fight && Age < 0.9f)
		{
			ViewCallout(TEXT("FIGHT!"), 150.0f, FMath::Lerp(2.0f, 1.0f, EaseOut(Age / 0.18f)),
				1.0f - FMath::Clamp((Age - 0.55f) / 0.35f, 0.0f, 1.0f), Paper, BaseLayer + 12);
		}
		else if (Duel.Step == EChaosImpactDuelStep::SuddenDeath && Age < 2.6f)
		{
			// What changes: the floor closes in (outside it loses), and the first hit takes the round.
			const float Alpha = Fade(Age, 2.2f, 0.4f);
			ViewCallout(TEXT("サドンデス！"), 104.0f, 1.0f + 0.6f * FMath::Exp(-11.0f * Age), Alpha, Paper, BaseLayer + 12);
			const FPainter Lines{ViewCenter, OutDrawElements, BaseLayer + 16, Alpha};
			Lines.Text(TEXT("エリアが狭まる！"), 0.0f, 84.0f, 36.0f, Fire, ETextAlign::Center, TEXT("Black"), 3.0f, Ink);
			Lines.Text(TEXT("外に出るか、先に当てられたら負け"), 0.0f, 132.0f, 24.0f, Gold, ETextAlign::Center, TEXT("Black"), 3.0f, Ink);
		}
		else if (Duel.Step == EChaosImpactDuelStep::RoundOver)
		{
			if (Age < 1.5f && Duel.RoundEnd != EChaosImpactDuelEnd::Forfeit)
			{
				// How it ended, slammed in...
				const TCHAR* Word = Duel.RoundEnd == EChaosImpactDuelEnd::Time ? TEXT("TIME!")
					: Duel.RoundEnd == EChaosImpactDuelEnd::DoubleKnockout ? TEXT("DOUBLE K.O.")
					: Duel.RoundEnd == EChaosImpactDuelEnd::Draw ? TEXT("TIME UP") : TEXT("K.O.!");
				ViewCallout(Word, 140.0f, FMath::Lerp(1.9f, 1.0f, EaseOut(Age / 0.18f)), Fade(Age, 1.1f, 0.4f), Paper, BaseLayer + 12);
			}
			else if (Age >= 1.5f)
			{
				// ...then who took the round, in their colour.
				const float Local = Age - 1.5f;
				const bool bDrawn = Duel.RoundWinner == INDEX_NONE;
				const FLinearColor Color = bDrawn ? Paper : FMath::Lerp(DuelSideColor(Duel.RoundWinner), Paper, 0.2f);
				ViewCallout(bDrawn ? FString(TEXT("ROUND DRAW")) : FString::Printf(TEXT("%s WIN"), *GetAnnouncerName(Duel.Sides[Duel.RoundWinner])),
					96.0f, 1.0f + 0.5f * FMath::Exp(-10.0f * Local), Fade(Local, 1.5f, 0.35f), Color, BaseLayer + 12);
			}
		}
		else if (Duel.Step == EChaosImpactDuelStep::Finished && (Duel.MatchWinner == 0 || Duel.MatchWinner == 1))
		{
			// A tournament's match decided (its arena shows it a moment before everyone goes back): who won it.
			const int32 OwnSide = PaintingViewer ? Duel.SideOf(PaintingViewer->PlayerState) : INDEX_NONE;
			const FString Word = OwnSide != INDEX_NONE ? FString(OwnSide == Duel.MatchWinner ? TEXT("YOU WIN!") : TEXT("YOU LOSE"))
				: FString::Printf(TEXT("%s WIN!"), *GetAnnouncerName(Duel.Sides[Duel.MatchWinner]));
			ViewCallout(Word, 124.0f, FMath::Lerp(1.8f, 1.0f, EaseOut(Age / 0.2f)), Fade(Age, 3.6f, 0.5f),
				FMath::Lerp(DuelSideColor(Duel.MatchWinner), Paper, 0.2f), BaseLayer + 12);
		}
		// The last five seconds of a round, large in the middle.
		const float RoundLeft = Match->GetDuelStepRemaining(Duel);
		if ((Duel.Step == EChaosImpactDuelStep::Fight || Duel.Step == EChaosImpactDuelStep::SuddenDeath) && RoundLeft > 0.0f && RoundLeft <= 5.0f
			&& Age > 1.0f)
		{
			const int32 Seconds = FMath::CeilToInt(RoundLeft);
			const float Local = static_cast<float>(Seconds) - RoundLeft;
			ViewCallout(FString::FromInt(Seconds), 120.0f, 1.0f + 0.5f * FMath::Exp(-8.0f * Local), 0.7f * (1.0f - 0.6f * Local), Paper,
				BaseLayer + 12);
		}
		}
		PaintingDuel = nullptr;
		PaintingViewer = nullptr;
		return BaseLayer + 18;
	}

	if (Match->Phase == EChaosImpactOnlinePhase::Match)
	{
		const float Elapsed = Match->GetPhaseElapsedSeconds();
		const float Remaining = Match->GetPhaseRemainingSeconds();
		const int32 Seconds = FMath::CeilToInt(Remaining);
		// The time belongs to everyone, so split screen shows it once at the top of the whole screen.
		// One minute left: a banner across the middle, and the clock turns gold for a moment.
		const float MinuteLeftAge = 60.0f - Remaining;
		const bool bMinuteCall = Elapsed + Remaining > 61.0f && MinuteLeftAge >= 0.0f && MinuteLeftAge < 1.8f;
		// The clock: a broken-edged slab at the top with the time standing out on it and a blade under it of the time
		// left. The last ten seconds it turns red-hot.
		const float Time = static_cast<float>(FMath::Fmod(FPlatformTime::Seconds(), 3600.0));
		const float Total = FMath::Max(Elapsed + Remaining, 1.0f);
		const bool bHurry = Remaining <= 10.0f && !Match->Crash.bOvertime;
		// クラッシュボール overtime: the blade is the overtime team's grace, refilled by each of its hits on the giant ball.
		const bool bOvertime = Match->Rules.bCrashBall && Match->Crash.bOvertime;
		const auto TeamFill = [](const int32 Team)
		{
			const FLinearColor Color = ChaosImpactMatch::GetTeamColor(Team);
			return MakeFill(FMath::Lerp(Color, Paper, 0.45f), Color * FLinearColor(0.5f, 0.5f, 0.5f, 1.0f));
		};
		const float BladeFill = bOvertime
			? 1.0f - static_cast<float>(ServerNow - FMath::Max(Match->Crash.OvertimeHitAt, Match->Crash.OvertimeStartedAt))
				/ ChaosImpactMatch::CrashOvertimeGraceSeconds
			: Remaining / Total;
		PaintClockSlab(TopCenter, OutDrawElements, BaseLayer, bOvertime ? FString(TEXT("延長")) : FString::Printf(TEXT("%d:%02d"), Seconds / 60, Seconds % 60),
			bOvertime ? FMath::Lerp(ChaosImpactMatch::GetTeamColor(Match->Crash.OvertimeTeam), Paper, 0.35f + 0.25f * FMath::Sin(Time * 9.0f))
				: bHurry ? FireFill.Top : bMinuteCall ? Gold : Paper,
			BladeFill, bOvertime ? TeamFill(Match->Crash.OvertimeTeam) : bHurry ? FireFill : IceFill, bHurry);
		if (Match->Rules.bCrashBall)
		{
			PaintCrashScoreboard(TopCenter, OutDrawElements, BaseLayer, *Match, ServerNow, Time);
			// Big moments only: who took the lead, and overtime starting.
			const int32 Leader = Match->GetCrashLeader();
			const double LeadAge = ServerNow - Match->Crash.LastLeadChangedAt;
			if (Leader != INDEX_NONE && LeadAge >= 0. && LeadAge < 1.5 && Elapsed > 1.1f && !bOvertime)
			{
				PaintCallout(FString::Printf(TEXT("%s リード！"), ChaosImpactMatch::GetTeamName(Leader)), 66, 1.f + .2f * FMath::Exp(-8.f * LeadAge),
					FMath::Min(1.f, static_cast<float>((1.5 - LeadAge) * 3.)), ChaosImpactMatch::GetTeamColor(Leader), BaseLayer + 12);
			}
			const double OvertimeAge = ServerNow - Match->Crash.OvertimeStartedAt;
			if (bOvertime && OvertimeAge >= 0. && OvertimeAge < 1.8)
			{
				const float Age = static_cast<float>(OvertimeAge);
				PaintCallout(TEXT("延長戦！"), 104.0f, 1.0f + 0.6f * FMath::Exp(-11.0f * Age),
					EaseOut(Age / 0.12f) * (1.0f - FMath::Clamp((Age - 1.4f) / 0.4f, 0.0f, 1.0f)),
					FMath::Lerp(ChaosImpactMatch::GetTeamColor(Match->Crash.OvertimeTeam), Paper, 0.2f), BaseLayer + 12);
			}
		}
		if (Match->Rules.IsCrownKeep())
		{
			PaintCrownPanel(TopCenter, OutDrawElements, BaseLayer, *Match, ServerNow, Time);
			// The crown changing hands, at once (a player alone at the screen reads it as their own), and the last five.
			if (const AChaosImpactCrown* Crown = AChaosImpactCrown::Get(GetWorld()))
			{
				const FChaosImpactCrownState& CrownState = Crown->GetState();
				const UGameInstance* GameInstance = GetGameInstance();
				const bool bShared = GameInstance && GameInstance->GetLocalPlayers().Num() > 1;
				const AChaosImpactPlayerState* Holder = Cast<AChaosImpactPlayerState>(CrownState.HolderState);
				const double TakenAge = ServerNow - CrownState.TakenAt;
				const double DroppedAge = ServerNow - CrownState.DroppedAt;
				if (Holder && TakenAge >= 0.0 && TakenAge < 1.6)
				{
					const float Age = static_cast<float>(TakenAge);
					const bool bMine = !bShared && GetOwningPlayer() && GetOwningPlayer()->PlayerState == Holder;
					const FString Word = bMine ? FString(TEXT("王冠をうばった！")) : FString::Printf(TEXT("%sが王冠をとった！"), *GetAnnouncerName(Holder));
					PaintCallout(Word, HudFit(Word, 80.0f, 1500.0f, TEXT("BlackItalic")), 1.0f + 0.35f * FMath::Exp(-11.0f * Age),
						EaseOut(Age / 0.1f) * (1.0f - FMath::Clamp((Age - 1.2f) / 0.4f, 0.0f, 1.0f)), FMath::Lerp(ChaosImpactParty::CrownColor, Paper, 0.25f),
						BaseLayer + 12);
				}
				else if (!Holder && DroppedAge >= 0.0 && DroppedAge < 1.2)
				{
					const float Age = static_cast<float>(DroppedAge);
					PaintCallout(TEXT("王冠が落ちた！"), 64.0f, 1.0f + 0.25f * FMath::Exp(-11.0f * Age),
						EaseOut(Age / 0.1f) * (1.0f - FMath::Clamp((Age - 0.8f) / 0.4f, 0.0f, 1.0f)), Paper, BaseLayer + 12);
				}
				else if (Holder && ChaosImpactMatch::CrownGoalCounts - Holder->Points == 5)
				{
					const float Age = static_cast<float>(ServerNow - CrownState.CountFrom);
					if (Age >= 0.0f && Age < 1.2f)
					{
						const FString Word = FString::Printf(TEXT("%s あと5カウント！"), *GetAnnouncerName(Holder));
						PaintCallout(Word, HudFit(Word, 72.0f, 1500.0f, TEXT("BlackItalic")), 1.0f + 0.3f * FMath::Exp(-11.0f * Age),
							EaseOut(Age / 0.1f) * (1.0f - FMath::Clamp((Age - 0.8f) / 0.4f, 0.0f, 1.0f)), FireFill.Top, BaseLayer + 12);
					}
				}
			}
		}
		if (Match->Rules.IsZombieDodge())
		{
			PaintZombiePanel(TopCenter, OutDrawElements, BaseLayer, *Match, ServerNow, Time);
			const UGameInstance* GameInstance = GetGameInstance();
			const bool bShared = GameInstance && GameInstance->GetLocalPlayers().Num() > 1;
			const AChaosImpactPlayerState* Own = GetOwningPlayer() ? GetOwningPlayer()->GetPlayerState<AChaosImpactPlayerState>() : nullptr;
			TArray<const AChaosImpactPlayerState*> First;
			const AChaosImpactPlayerState* Latest = nullptr;
			const AChaosImpactPlayerState* LastHuman = nullptr;
			int32 Humans = 0;
			for (const AChaosImpactPlayerState* Member : Match->GetCompetitors(true))
			{
				if (!Member->bPartyZombie)
				{
					++Humans;
					LastHuman = Member;
				}
				else if (Member->PartyZombieSince <= 0.0)
				{
					First.Add(Member);
				}
				else if (!Latest || Member->PartyZombieSince > Latest->PartyZombieSince)
				{
					Latest = Member;
				}
			}
			const float TurnAge = Latest ? static_cast<float>(ServerNow - Latest->PartyZombieSince) : 100.0f;
			if (Humans == 1 && LastHuman && TurnAge >= 0.0f && TurnAge < 2.0f)
			{
				// Down to one: who it is (they read it as their own).
				const FString Word = !bShared && Own == LastHuman ? FString(TEXT("のこりはあなただけ！"))
					: FString::Printf(TEXT("のこり1人！ %s"), *GetAnnouncerName(LastHuman));
				PaintCallout(Word, HudFit(Word, 84.0f, 1500.0f, TEXT("BlackItalic")), 1.0f + 0.35f * FMath::Exp(-11.0f * TurnAge),
					EaseOut(TurnAge / 0.1f) * (1.0f - FMath::Clamp((TurnAge - 1.6f) / 0.4f, 0.0f, 1.0f)), FireFill.Top, BaseLayer + 12);
			}
			else if (Latest && TurnAge >= 0.0f && TurnAge < 1.4f)
			{
				const FString Word = !bShared && Own == Latest ? FString(TEXT("ゾンビになった！"))
					: FString::Printf(TEXT("%sがゾンビに！"), *GetAnnouncerName(Latest));
				PaintCallout(Word, HudFit(Word, 76.0f, 1500.0f, TEXT("BlackItalic")), 1.0f + 0.3f * FMath::Exp(-11.0f * TurnAge),
					EaseOut(TurnAge / 0.1f) * (1.0f - FMath::Clamp((TurnAge - 1.0f) / 0.4f, 0.0f, 1.0f)),
					FMath::Lerp(ChaosImpactPartyTag::ZombieColor, Paper, 0.2f), BaseLayer + 12);
			}
			else if (!First.IsEmpty() && Elapsed >= 1.1f && Elapsed < 3.4f)
			{
				// Right after GO: who the first zombies are.
				const float Age = Elapsed - 1.1f;
				FString Word;
				if (!bShared && Own && First.Contains(Own))
				{
					Word = TEXT("あなたがゾンビ！");
				}
				else
				{
					for (const AChaosImpactPlayerState* Zombie : First)
					{
						Word += (Word.IsEmpty() ? TEXT("") : TEXT("・")) + GetAnnouncerName(Zombie);
					}
					Word = FString::Printf(TEXT("ゾンビは %s！"), *Word);
				}
				PaintCallout(Word, HudFit(Word, 80.0f, 1500.0f, TEXT("BlackItalic")), 1.0f + 0.3f * FMath::Exp(-11.0f * Age),
					EaseOut(Age / 0.12f) * (1.0f - FMath::Clamp((Age - 1.9f) / 0.4f, 0.0f, 1.0f)),
					FMath::Lerp(ChaosImpactPartyTag::ZombieColor, Paper, 0.15f), BaseLayer + 12);
			}
		}
		if (bMinuteCall)
		{
			// Like Ready?: the words alone, no band over the play field, and gone quickly.
			const float Alpha = EaseOut(MinuteLeftAge / 0.12f) * (1.0f - FMath::Clamp((MinuteLeftAge - 1.4f) / 0.4f, 0.0f, 1.0f));
			PaintCallout(TEXT("あと1分！"), 96.0f, 1.0f + 0.6f * FMath::Exp(-11.0f * MinuteLeftAge), Alpha, Gold, BaseLayer + 12);
		}

		if (Elapsed < 1.1f)
		{
			PaintCallout(TEXT("GO!"), 150.0f, FMath::Lerp(2.0f, 1.0f, EaseOut(Elapsed / 0.18f)),
				1.0f - FMath::Clamp((Elapsed - 0.7f) / 0.4f, 0.0f, 1.0f), Paper, BaseLayer + 12);
		}
		if (Remaining > 0.0f && Remaining <= 5.0f)
		{
			const float Local = static_cast<float>(Seconds) - Remaining;
			PaintCallout(FString::FromInt(Seconds), 120.0f, 1.0f + 0.5f * FMath::Exp(-8.0f * Local),
				0.7f * (1.0f - 0.6f * Local), Paper, BaseLayer + 12);
		}
		return BaseLayer + 18;
	}

	if (Match->Phase != EChaosImpactOnlinePhase::Results)
	{
		return BaseLayer;
	}

	// ---- Results ----------------------------------------------------------------------------------
	const float Elapsed = Match->GetPhaseElapsedSeconds();
	const FPainter Full{AllottedGeometry, OutDrawElements, BaseLayer + 1};
	if (Elapsed < 1.7f)
	{
		// The whistle moment: a flash, then FINISH slams in over the frozen field. A giant ball in the goal is a
		// KNOCKOUT, in the scoring team's colour.
		const bool bKnockout = Match->Rules.bCrashBall && Match->Crash.bKnockout && Match->Crash.Winner != INDEX_NONE;
		Full.Box(0.0f, 0.0f, Size.X, Size.Y, WithAlpha(bKnockout ? FMath::Lerp(Paper, ChaosImpactMatch::GetTeamColor(Match->Crash.Winner), 0.3f) : Paper,
			(bKnockout ? 0.6f : 0.45f) * FMath::Clamp(1.0f - Elapsed / 0.25f, 0.0f, 1.0f)));
		const FLinearColor KnockoutColor = bKnockout ? FMath::Lerp(ChaosImpactMatch::GetTeamColor(Match->Crash.Winner), Paper, 0.2f) : Paper;
		if (Match->Rules.bDuel)
		{
			// The duel: who won it (YOU WIN / YOU LOSE for a player alone at the screen), in the winner's colour.
			const FChaosImpactDuelState& Duel = Match->Duel;
			const UGameInstance* GameInstance = GetGameInstance();
			const bool bShared = GameInstance && GameInstance->GetLocalPlayers().Num() > 1;
			const int32 OwnSide = GetOwningPlayer() ? Duel.SideOf(GetOwningPlayer()->PlayerState) : INDEX_NONE;
			const bool bDrawn = Duel.MatchWinner == INDEX_NONE;
			const FString Word = bDrawn ? FString(TEXT("DRAW"))
				: OwnSide != INDEX_NONE && !bShared ? FString(OwnSide == Duel.MatchWinner ? TEXT("YOU WIN!") : TEXT("YOU LOSE"))
				: FString::Printf(TEXT("%s WIN!"), *GetAnnouncerName(Duel.Sides[Duel.MatchWinner]));
			const FLinearColor Color = bDrawn ? Paper : FMath::Lerp(DuelSideColor(Duel.MatchWinner), Paper, 0.2f);
			PaintCallout(Word, 124.0f, FMath::Lerp(1.8f, 1.0f, EaseOut(Elapsed / 0.2f)), 1.0f - FMath::Clamp((Elapsed - 1.3f) / 0.4f, 0.0f, 1.0f),
				Color, BaseLayer + 3);
			return BaseLayer + 8;
		}
		PaintCallout(bKnockout ? TEXT("KNOCKOUT!") : TEXT("FINISH"), bKnockout ? 128.0f : 120.0f, FMath::Lerp(1.8f, 1.0f, EaseOut(Elapsed / 0.2f)),
			1.0f - FMath::Clamp((Elapsed - 1.3f) / 0.4f, 0.0f, 1.0f), KnockoutColor, BaseLayer + 3);
	}
	return BaseLayer + 8;
}

int32 UChaosImpactMatchAnnouncerWidget::GetDuelLeftSide(const AChaosImpactGameState& Match) const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const ULocalPlayer* Single = UChaosImpactGameViewportClient::GetSingleDuelPlayer(GetWorld());
	// A tournament's pane is its own player's alone.
	const APlayerController* Viewer = PaintingViewer ? PaintingViewer : Single ? Single->GetPlayerController(GetWorld()) : GetOwningPlayer();
	const bool bShared = !PaintingViewer && !Single && GameInstance && GameInstance->GetLocalPlayers().Num() > 1;
	const int32 OwnSide = Viewer ? (PaintingDuel ? *PaintingDuel : Match.Duel).SideOf(Viewer->PlayerState) : INDEX_NONE;
	return !bShared && OwnSide == 1 ? 1 : 0;
}

void UChaosImpactMatchAnnouncerWidget::PaintDuelScoreboard(const FGeometry& TopCenter, FSlateWindowElementList& OutDrawElements,
	const int32 BaseLayer, const AChaosImpactGameState& Match, const float Time) const
{
	using namespace ChaosImpactPaint;
	const auto At = [](const float X, const float Y) { return FVector2D(X, Y); };
	const FChaosImpactDuelState& Duel = PaintingDuel ? *PaintingDuel : Match.Duel;
	const bool bLive = Duel.Step == EChaosImpactDuelStep::Fight || Duel.Step == EChaosImpactDuelStep::SuddenDeath;
	const float Remaining = Match.GetDuelStepRemaining(Duel);
	FDuelBoard Board;
	Board.bSudden = Duel.Step == EChaosImpactDuelStep::SuddenDeath;
	Board.bHurry = bLive && Remaining <= 10.0f;
	Board.Round = Duel.Round;
	Board.Seconds = Duel.Step == EChaosImpactDuelStep::RoundIntro || Duel.Step == EChaosImpactDuelStep::BallDraw
		|| Duel.Step == EChaosImpactDuelStep::Opening
		? FMath::RoundToInt(ChaosImpactMatch::DuelRoundSeconds)
		: bLive ? FMath::CeilToInt(Remaining) : 0;
	Board.bShowBalls = Duel.Step != EChaosImpactDuelStep::BallDraw && Duel.Step != EChaosImpactDuelStep::Opening;
	for (const int32 Pick : Duel.BallPicks)
	{
		Board.BallPicks.Add(Pick);
	}
	for (const int8 Result : Duel.RoundResults)
	{
		Board.RoundResults.Add(Result);
	}
	Board.SideColors[0] = DuelSideColor(0);
	Board.SideColors[1] = DuelSideColor(1);
	// The players either side: name, the rounds won (pips by the clock) and the health left.
	const int32 LeftSide = GetDuelLeftSide(Match);
	const UGameInstance* GameInstance = GetGameInstance();
	const ULocalPlayer* Single = UChaosImpactGameViewportClient::GetSingleDuelPlayer(GetWorld());
	const APlayerController* Viewer = PaintingViewer ? PaintingViewer : Single ? Single->GetPlayerController(GetWorld()) : GetOwningPlayer();
	const bool bShared = !PaintingViewer && !Single && GameInstance && GameInstance->GetLocalPlayers().Num() > 1;
	const int32 OwnSide = Viewer ? Duel.SideOf(Viewer->PlayerState) : INDEX_NONE;
	for (int32 PlateIndex = 0; PlateIndex < 2; ++PlateIndex)
	{
		const int32 Side = PlateIndex == 0 ? LeftSide : 1 - LeftSide;
		const APlayerState* Member = Duel.Sides[Side].Get();
		FDuelBoardSide& Plate = Board.Plates[PlateIndex];
		Plate.Name = GetAnnouncerName(Member);
		Plate.Color = DuelSideColor(Side);
		Plate.bTookRound = Duel.Step == EChaosImpactDuelStep::RoundOver && Duel.RoundWinner == Side;
		Plate.bYou = Side == OwnSide && !bShared;
		Plate.Wins = Duel.Wins[Side];
		const AChaosImpactCharacter* Character = Member ? Cast<AChaosImpactCharacter>(Member->GetPawn()) : nullptr;
		Plate.Cells = Character ? FMath::Clamp(FMath::RoundToInt(Character->GetMaxHealth()), 1, 6) : 3;
		Plate.Left = Character && !Character->IsEliminated() ? FMath::Clamp(FMath::CeilToInt(Character->GetHealth() - KINDA_SMALL_NUMBER), 0, Plate.Cells) : 0;
	}
	PaintDuelBoard(TopCenter, OutDrawElements, BaseLayer, Time, Board);
	// Online: each one's connection, small, under the plate's outer foot (four bars and the round trip; the host has none).
	for (int32 PlateIndex = 0; PlateIndex < 2; ++PlateIndex)
	{
		const int32 Side = PlateIndex == 0 ? LeftSide : 1 - LeftSide;
		const AChaosImpactPlayerState* Line = Cast<AChaosImpactPlayerState>(Duel.Sides[Side].Get());
		// (A replay has no line to show.)
		if (!Line || !Match.bOnlineRoom || Line->IsABot() || (GetWorld() && GetWorld()->IsPlayingReplay()))
		{
			continue;
		}
		constexpr float Outer = 480.0f;
		const float PingMs = Line->GetPingInMilliseconds();
		const int32 Bars = Line->bHostMachine ? 4 : PingMs <= 0.0f ? 0 : PingMs <= 80.0f ? 4 : PingMs <= 160.0f ? 3 : PingMs <= 300.0f ? 2 : 1;
		const FLinearColor LineColor = Bars >= 4 ? FLinearColor(0.2f, 0.95f, 0.45f) : Bars == 3 ? FLinearColor(0.65f, 0.95f, 0.3f)
			: Bars == 2 ? Gold : Fire;
		const float BarsX = PlateIndex == 0 ? -Outer + 6.0f : Outer - 50.0f;
		const FPainter Meter{TopCenter, OutDrawElements, BaseLayer + 4};
		for (int32 Bar = 0; Bar < 4; ++Bar)
		{
			const float BarHeight = 4.0f + Bar * 3.0f;
			Meter.Box(BarsX + Bar * 6.0f, 102.0f - BarHeight, 4.0f, BarHeight, Bar < Bars ? WithAlpha(LineColor, 0.9f) : WithAlpha(Paper, 0.18f));
		}
		const FString LineText = Line->bHostMachine ? FString(TEXT("HOST")) : PingMs > 0.0f ? FString::Printf(TEXT("%dms"), FMath::RoundToInt(PingMs))
			: FString(TEXT("--ms"));
		Meter.Text(LineText, PlateIndex == 0 ? BarsX + 28.0f : BarsX - 4.0f, 89.0f, 12.0f, WithAlpha(LineColor, 0.9f),
			PlateIndex == 0 ? ETextAlign::Left : ETextAlign::Right, TEXT("Bold"), 1.5f, Navy);
	}
	(void)At;
}

void UChaosImpactMatchAnnouncerWidget::PaintDuelBoard(const FGeometry& TopCenter, FSlateWindowElementList& OutDrawElements, const int32 BaseLayer,
	const float Time, const FDuelBoard& Board)
{
	using namespace ChaosImpactPaint;
	const auto At = [](const float X, const float Y) { return FVector2D(X, Y); };
	const bool bSudden = Board.bSudden;
	const bool bHurry = Board.bHurry;
	const int32 Seconds = Board.Seconds;

	// The round clock: a broken-edged slab, red-hot in the last seconds and in sudden death.
	const FPainter Slab{TopCenter, OutDrawElements, BaseLayer + 1};
	HudShard(Slab, {At(-112.0f, 4.0f), At(114.0f, 4.0f), At(130.0f, 34.0f), At(102.0f, 92.0f), At(-98.0f, 94.0f), At(-128.0f, 38.0f)},
		bSudden || bHurry ? MakeFill(FLinearColor(0.5f, 0.06f, 0.04f, 0.96f), FLinearColor(0.12f, 0.01f, 0.02f, 0.96f)) : NightFill, 4.0f,
		FVector2D(7.0, 8.0));
	const FPainter OnSlab = HudAbove(Slab);
	OnSlab.Text(bSudden ? FString(TEXT("サドンデス")) : FString::Printf(TEXT("ROUND %d"), FMath::Max(1, Board.Round)), 0.0f, 9.0f, 15.0f,
		bSudden ? FireFill.Top : WithAlpha(Paper, 0.85f), ETextAlign::Center, TEXT("Black"), 1.5f, Navy);
	const float Pulse = bSudden ? 0.5f + 0.5f * FMath::Sin(Time * 9.0f) : 0.0f;
	HudText3D(HudAbove(OnSlab), FString::Printf(TEXT("%d:%02d"), Seconds / 60, Seconds % 60), 0.0f, 28.0f, 44.0f,
		bSudden ? FMath::Lerp(FireFill.Top, Paper, Pulse * 0.5f) : bHurry ? FireFill.Top : Paper, ETextAlign::Center);

	for (int32 PlateIndex = 0; PlateIndex < 2; ++PlateIndex)
	{
		const FDuelBoardSide& Side = Board.Plates[PlateIndex];
		const float Dir = PlateIndex == 0 ? -1.0f : 1.0f;
		const FLinearColor Color = Side.Color;
		const bool bTookRound = Side.bTookRound;
		// The plate, leaning away from the clock.
		const float Inner = 140.0f;
		const float Outer = 480.0f;
		const TArray<FVector2D> Plate{At(Dir * Inner, 10.0f), At(Dir * Outer, 10.0f), At(Dir * (Outer - 18.0f), 82.0f), At(Dir * (Inner - 12.0f), 82.0f)};
		const FPainter Back{TopCenter, OutDrawElements, BaseLayer + 1};
		HudShard(Back, Plate, MakeFill(FMath::Lerp(NightFill.Top, Color, bTookRound ? 0.65f : 0.35f), NightFill.Bottom), 3.0f, FVector2D(4.0, 5.0),
			bTookRound ? FMath::Lerp(Navy, Paper, 0.5f + 0.5f * FMath::Sin(Time * 10.0f)) : Navy);
		const FPainter Face = HudAbove(Back);
		HudStroke(Face, {At(Dir * (Inner + 6.0f), 79.0f), At(Dir * (Outer - 20.0f), 79.0f)}, Color, 5.0f);
		// The name at the outer end, with YOU when it is this player alone at the screen.
		const float NameX = Dir * (Outer - 24.0f);
		const ETextAlign NameAlign = PlateIndex == 0 ? ETextAlign::Left : ETextAlign::Right;
		// (Up to the round pips by the clock.)
		Face.Text(Side.Name, NameX, 14.0f, HudFit(Side.Name, 22.0f, (Outer - 24.0f) - (Inner + 26.0f + (ChaosImpactMatch::DuelRoundsToWin - 1) * 34.0f + 13.0f + 12.0f)),
			Paper, NameAlign, TEXT("Black"), 2.0f, Navy);
		if (Side.bYou)
		{
			const float TagX = PlateIndex == 0 ? NameX : NameX - 54.0f;
			Face.Box(TagX, 46.0f, 54.0f, 22.0f, Ice);
			Face.Text(TEXT("YOU"), TagX + 27.0f, 47.0f, 15.0f, Ink, ETextAlign::Center, TEXT("Black"));
		}
		// Health: the cells (the last one throbs red).
		for (int32 Cell = 0; Cell < Side.Cells; ++Cell)
		{
			const float CellX = PlateIndex == 0 ? -Outer + 96.0f + Cell * 40.0f : Outer - 96.0f - (Cell + 1) * 40.0f + 6.0f;
			const bool bFull = Cell < Side.Left;
			const bool bLast = bFull && Side.Left == 1;
			const FLinearColor CellColor = bLast ? FMath::Lerp(FireFill.Top, Paper, 0.5f + 0.5f * FMath::Sin(Time * 12.0f)) : Paper;
			HudShard(Face, {At(CellX + 6.0f, 50.0f), At(CellX + 36.0f, 50.0f), At(CellX + 30.0f, 66.0f), At(CellX, 66.0f)},
				bFull ? MakeFill(CellColor, FMath::Lerp(CellColor, Color, 0.6f)) : SolidFill(WithAlpha(Navy, 0.85f)), 1.5f, FVector2D(2.0, 2.0));
		}
		// The rounds won, as pips beside the clock.
		for (int32 Pip = 0; Pip < ChaosImpactMatch::DuelRoundsToWin; ++Pip)
		{
			const FVector2D PipAt(Dir * (Inner + 26.0f + Pip * 34.0f), 44.0f);
			const bool bWon = Pip < Side.Wins;
			const FPainter Gem = HudAbove(Face);
			Gem.Disc(PipAt + FVector2D(2.0, 3.0), 13.0f, WithAlpha(Extrude, 0.9f));
			Gem.Disc(PipAt, 13.0f, Navy);
			HudAbove(Gem, 1).Disc(PipAt, 10.0f, bWon ? Color : WithAlpha(Paper, 0.12f));
			if (bWon)
			{
				HudAbove(Gem, 2).Disc(PipAt + FVector2D(-3.0, -3.5), 3.0f, WithAlpha(Paper, 0.8f));
			}
		}
	}

	// Every special ball switched off (ボールスイッチ): three empty slots, each struck through.
	if (Board.bShowBalls && Board.BallPicks.IsEmpty())
	{
		const FPainter Balls{TopCenter, OutDrawElements, BaseLayer + 4};
		for (int32 Pick = 0; Pick < ChaosImpactMatch::DuelBallPicks; ++Pick)
		{
			const FVector2D BallAt((Pick - (ChaosImpactMatch::DuelBallPicks - 1) * 0.5f) * 26.0f, 128.0f);
			Balls.Disc(BallAt, 10.0f, Navy);
			HudAbove(Balls, 1).Disc(BallAt, 7.5f, FLinearColor(0.22f, 0.24f, 0.3f, 1.0f));
			HudAbove(Balls, 2).Line(BallAt + FVector2D(-6.0, 6.0), BallAt + FVector2D(6.0, -6.0), WithAlpha(Paper, 0.85f), 2.5f);
		}
	}
	// The special balls of this match, small, under the clock (once the slot has shown them).
	if (Board.bShowBalls && !Board.BallPicks.IsEmpty())
	{
		const FPainter Balls{TopCenter, OutDrawElements, BaseLayer + 4};
		for (int32 Pick = 0; Pick < Board.BallPicks.Num(); ++Pick)
		{
			const FVector2D BallAt((Pick - (Board.BallPicks.Num() - 1) * 0.5f) * 26.0f, 128.0f);
			const FLinearColor BallColor = ChaosImpactBallTypes::GetColor(static_cast<EChaosImpactBallType>(Board.BallPicks[Pick]));
			Balls.Disc(BallAt + FVector2D(1.5, 2.0), 10.0f, WithAlpha(Extrude, 0.9f));
			Balls.Disc(BallAt, 10.0f, Navy);
			HudAbove(Balls, 1).Disc(BallAt, 7.5f, BallColor);
			HudAbove(Balls, 2).Disc(BallAt + FVector2D(-2.5, -2.5), 2.2f, WithAlpha(Paper, 0.85f));
		}
	}

	// Under the clock: how each round went (the winner's colour, grey for a drawn one).
	const int32 Rounds = Board.RoundResults.Num();
	for (int32 Round = 0; Round < ChaosImpactMatch::DuelMaxRounds; ++Round)
	{
		const float X = (Round - (ChaosImpactMatch::DuelMaxRounds - 1) * 0.5f) * 26.0f;
		const FPainter Mark{TopCenter, OutDrawElements, BaseLayer + 4};
		const bool bPlayed = Round < Rounds;
		const int32 Winner = bPlayed ? Board.RoundResults[Round] : INDEX_NONE;
		Mark.Box(X - 9.0f, 104.0f, 18.0f, 6.0f, !bPlayed ? WithAlpha(Paper, Round == Board.Round - 1 ? 0.5f : 0.15f)
			: Winner < 0 ? WithAlpha(Paper, 0.6f) : Board.SideColors[FMath::Clamp(Winner, 0, 1)]);
	}
}

FLinearColor UChaosImpactMatchAnnouncerWidget::GetDuelSideColor(const int32 Side)
{
	return DuelSideColor(Side);
}

void UChaosImpactMatchAnnouncerWidget::PaintDuelBallSlot(const FGeometry& Center, FSlateWindowElementList& OutDrawElements,
	const int32 BaseLayer, const AChaosImpactGameState& Match, const float Time) const
{
	using namespace ChaosImpactPaint;
	const auto At = [](const float X, const float Y) { return FVector2D(X, Y); };
	const FChaosImpactDuelState& Duel = PaintingDuel ? *PaintingDuel : Match.Duel;
	const float Age = Match.GetDuelStepElapsed(Duel);
	const float Alpha = EaseOut(Age / 0.3f) * FMath::Clamp(Match.GetDuelStepRemaining(Duel) / 0.35f, 0.0f, 1.0f);
	if (Alpha <= 0.0f)
	{
		return;
	}
	// The reels hold every kind that can be drawn (switched on in ボールスイッチ), in the same order as the draw itself.
	TArray<EChaosImpactBallType> Pool;
	for (int32 Type = 1; Type < ChaosImpactBallTypes::SharedCount; ++Type)
	{
		const EChaosImpactBallType Kind = static_cast<EChaosImpactBallType>(Type);
		if (Kind != EChaosImpactBallType::Nova && Kind != EChaosImpactBallType::Prison && ChaosImpactBallSwitch::IsOn(Match.Rules, Kind))
		{
			Pool.Add(Kind);
		}
	}
	// Every one switched off: the slot shows three empty windows, each struck through as it "stops".
	const bool bNone = Duel.BallPicks.IsEmpty() || Pool.IsEmpty();
	const float LastStop = ChaosImpactMatch::DuelReelStopSeconds[ChaosImpactMatch::DuelBallPicks - 1];
	const bool bAllStopped = Age >= LastStop;
	const float Rise = (1.0f - EaseOut(Age / 0.35f)) * 30.0f;

	// The machine: a dark slab with a gold rim, its title above the reels.
	const FPainter Back{Center, OutDrawElements, BaseLayer, Alpha};
	HudShard(Back, {At(-400.0f, -178.0f + Rise), At(392.0f, -186.0f + Rise), At(410.0f, 140.0f + Rise), At(-386.0f, 150.0f + Rise)}, NightFill, 4.0f,
		FVector2D(8.0, 9.0));
	const FPainter Face = HudAbove(Back);
	HudStroke(Face, {At(-394.0f, -172.0f + Rise), At(388.0f, -180.0f + Rise)}, Gold, 4.0f);
	Face.Text(TEXT("BALL SLOT"), 0.0f, -170.0f + Rise, 18.0f, Gold, ETextAlign::Center, TEXT("BlackItalic"), 1.5f, Navy);
	const float TitlePop = bAllStopped ? 1.0f + 0.25f * FMath::Exp(-9.0f * (Age - LastStop)) : 1.0f;
	const FGeometry TitleSpace = MakeSkewed(Center, -400.0f, -146.0f + Rise, 800.0f, 44.0f, 0.0f, TitlePop);
	TSet<uint8> Kinds(Duel.BallPicks);
	HudText3D(FPainter{TitleSpace, OutDrawElements, BaseLayer + 8, Alpha}, !bAllStopped ? FString(TEXT("使用ボール抽選"))
		: bNone ? FString(TEXT("特殊ボールなし")) : FString::Printf(TEXT("この%d種類で勝負！"), Kinds.Num()), 400.0f, 0.0f, 32.0f,
		bAllStopped ? Gold : Paper, ETextAlign::Center, TEXT("Black"));

	constexpr float ItemHeight = 130.0f;
	constexpr float WindowHalf = 100.0f;
	for (int32 Reel = 0; Reel < ChaosImpactMatch::DuelBallPicks && bNone; ++Reel)
	{
		// An empty window, struck through from corner to corner as its reel would have stopped.
		const float X = (Reel - 1) * 250.0f;
		const float Y = 10.0f + Rise;
		const float Stop = ChaosImpactMatch::DuelReelStopSeconds[Reel];
		Face.Box(X - 104.0f, Y - WindowHalf, 208.0f, WindowHalf * 2.0f, FLinearColor(0.008f, 0.012f, 0.028f, 0.96f));
		const float Strike = EaseOut((Age - Stop) / 0.2f);
		const FPainter Bar{Center, OutDrawElements, BaseLayer + 6, Alpha};
		if (Strike > 0.0f)
		{
			const FVector2D From(X - 70.0f, Y + 60.0f);
			const FVector2D To(X + 70.0f, Y - 60.0f);
			Bar.Line(From, FMath::Lerp(From, To, Strike), FLinearColor(0.62f, 0.66f, 0.75f, 1.0f), 12.0f);
		}
		const FPainter Frame{Center, OutDrawElements, BaseLayer + 8, Alpha};
		Frame.Outline(X - 104.0f, Y - WindowHalf, 208.0f, WindowHalf * 2.0f, WithAlpha(Paper, Strike > 0.0f ? 0.6f : 0.35f), Strike > 0.0f ? 5.0f : 3.0f);
	}
	for (int32 Reel = 0; Reel < ChaosImpactMatch::DuelBallPicks && !bNone; ++Reel)
	{
		const float X = (Reel - 1) * 250.0f;
		const float Y = 10.0f + Rise;
		const EChaosImpactBallType Picked = Duel.BallPicks.IsValidIndex(Reel)
			? static_cast<EChaosImpactBallType>(Duel.BallPicks[Reel]) : EChaosImpactBallType::Fire;
		const float Stop = ChaosImpactMatch::DuelReelStopSeconds[Reel];
		const bool bStopped = Age >= Stop;
		const FLinearColor PickedColor = ChaosImpactBallTypes::GetColor(Picked);
		// The window.
		Face.Box(X - 104.0f, Y - WindowHalf, 208.0f, WindowHalf * 2.0f, FLinearColor(0.008f, 0.012f, 0.028f, 0.96f));
		// The strip turns several times round (later reels longer) and slows to land on the drawn kind.
		const int32 Landing = FMath::Max(0, Pool.IndexOfByKey(Picked));
		const float Final = ((3 + Reel * 2) * Pool.Num() + Landing) * ItemHeight;
		const float Along = FMath::Clamp(Age / Stop, 0.0f, 1.0f);
		const float Position = Final * (1.0f - FMath::Pow(1.0f - Along, 3.0f));
		const int32 First = FMath::FloorToInt(Position / ItemHeight) - 1;
		const float Speed = bStopped ? 0.0f : 3.0f * Final * FMath::Square(1.0f - Along) / Stop;
		// Only what is inside the window shows (the strip runs on behind the slab).
		OutDrawElements.PushClip(FSlateClippingZone(Center.ToPaintGeometry(FVector2f(208.0f, WindowHalf * 2.0f),
			FSlateLayoutTransform(FVector2f(X - 104.0f, Y - WindowHalf)))));
		for (int32 Item = First; Item <= First + 3; ++Item)
		{
			const float Offset = Item * ItemHeight - Position;
			const float Seen = FMath::Clamp(1.25f - FMath::Abs(Offset) / (WindowHalf + 20.0f), 0.0f, 1.0f);
			if (Seen <= 0.0f)
			{
				continue;
			}
			const EChaosImpactBallType Kind = Pool[((Item % Pool.Num()) + Pool.Num()) % Pool.Num()];
			const FLinearColor Color = ChaosImpactBallTypes::GetColor(Kind);
			const bool bLanded = bStopped && Item == (3 + Reel * 2) * Pool.Num() + Landing;
			const float Pop = bLanded ? 1.0f + 0.3f * FMath::Exp(-10.0f * (Age - Stop)) : 1.0f;
			// Once stopped, the neighbours fade and the drawn kind stands alone in its window.
			const float Settle = bStopped && !bLanded ? FMath::Clamp(1.0f - (Age - Stop) / 0.25f, 0.0f, 1.0f) : 1.0f;
			const FPainter Ball{Center, OutDrawElements, BaseLayer + 3, Alpha * Seen * Settle};
			const FVector2D BallAt(X, Y + Offset - 14.0f);
			// Fast reels smear a little along their travel.
			if (Speed > 900.0f)
			{
				Ball.Disc(BallAt - FVector2D(0.0, 18.0), 34.0f, WithAlpha(Color, 0.25f));
			}
			Ball.Disc(BallAt + FVector2D(3.0, 4.0), 40.0f * Pop, WithAlpha(Extrude, 0.9f));
			Ball.Disc(BallAt, 40.0f * Pop, Navy);
			HudAbove(Ball, 1).Disc(BallAt, 35.0f * Pop, Color);
			HudAbove(Ball, 2).Disc(BallAt + FVector2D(-11.0, -12.0) * Pop, 9.0f * Pop, WithAlpha(Paper, 0.75f));
			HudAbove(Ball, 3).Text(ChaosImpactBallTypes::GetDisplayName(Kind), X, BallAt.Y + 44.0f, 22.0f, bLanded ? Paper : WithAlpha(Paper, 0.8f),
				ETextAlign::Center, TEXT("Black"), 2.0f, Navy);
		}
		OutDrawElements.PopClip();
		// The frame: the drawn kind's colour once the reel has stopped, with a flash as it lands.
		const float Landed = bStopped ? Age - Stop : -1.0f;
		const FPainter Frame{Center, OutDrawElements, BaseLayer + 8, Alpha};
		const FLinearColor Rim = bStopped ? FMath::Lerp(Paper, PickedColor, FMath::Clamp(Landed / 0.3f, 0.0f, 1.0f)) : WithAlpha(Paper, 0.35f);
		Frame.Outline(X - 104.0f, Y - WindowHalf, 208.0f, WindowHalf * 2.0f, Rim, bStopped ? 5.0f : 3.0f);
		if (bStopped && Landed < 0.5f)
		{
			const float Flash = 1.0f - Landed / 0.5f;
			Frame.Box(X - 104.0f, Y - WindowHalf, 208.0f, WindowHalf * 2.0f, WithAlpha(Paper, 0.35f * Flash * Flash));
			Frame.Ring(FVector2D(X, Y - 14.0f), 44.0f + 70.0f * (1.0f - Flash), WithAlpha(PickedColor, Flash), 4.0f);
		}
		else if (bStopped)
		{
			// A slow glow round the kinds drawn while the title is shown.
			Frame.Outline(X - 110.0f, Y - WindowHalf - 6.0f, 220.0f, WindowHalf * 2.0f + 12.0f,
				WithAlpha(PickedColor, 0.35f + 0.25f * FMath::Sin(Time * 6.0f + Reel)), 3.0f);
		}
	}
	if (bAllStopped)
	{
		const float In = EaseOut((Age - LastStop) / 0.3f);
		FPainter{Center, OutDrawElements, BaseLayer + 8, Alpha * In}.Text(bNone ? FString(TEXT("ノーマルボールだけで勝負"))
			: FString::Printf(TEXT("ノーマルと この%d種類がステージに出ます"), Kinds.Num()), 0.0f, 120.0f + Rise, 20.0f,
			WithAlpha(Paper, 0.85f), ETextAlign::Center, TEXT("Bold"), 2.0f, Navy);
	}
}

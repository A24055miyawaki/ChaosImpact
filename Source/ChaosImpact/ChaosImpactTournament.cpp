#include "ChaosImpactTournament.h"

#include "GameFramework/PlayerState.h"

int32 FChaosImpactTournamentState::MatchIndex(const int32 InRound, const int32 Slot) const
{
	if (InRound < 1 || InRound > Rounds || Slot < 0 || Slot >= MatchesInRound(InRound))
	{
		return INDEX_NONE;
	}
	int32 Index = 0;
	for (int32 Earlier = 1; Earlier < InRound; ++Earlier)
	{
		Index += MatchesInRound(Earlier);
	}
	return Index + Slot;
}

int32 FChaosImpactTournamentState::FindMatch(const int32 Entrant, const int32 InRound) const
{
	for (int32 Index = 0; Index < Matches.Num(); ++Index)
	{
		if (Matches[Index].Round == InRound && Matches[Index].SideOf(Entrant) != INDEX_NONE)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

int32 FChaosImpactTournamentState::FindCurrentMatch(const int32 Entrant) const
{
	if (!Entrants.IsValidIndex(Entrant) || bFinished || IsEntrantOut(Entrant))
	{
		return INDEX_NONE;
	}
	for (int32 Index = 0; Index < Matches.Num(); ++Index)
	{
		const FChaosImpactTournamentMatch& Match = Matches[Index];
		if (!Match.IsOver() && Match.SideOf(Entrant) != INDEX_NONE)
		{
			return Index;
		}
	}
	// Through to a match whose other side is not known yet.
	for (int32 InRound = 1; InRound <= Rounds; ++InRound)
	{
		const int32 Index = FindMatch(Entrant, InRound);
		if (Index != INDEX_NONE && !Matches[Index].IsOver())
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

int32 FChaosImpactTournamentState::FindEntrant(const APlayerState* Member) const
{
	if (!Member)
	{
		return INDEX_NONE;
	}
	for (int32 Index = 0; Index < Entrants.Num(); ++Index)
	{
		if (Entrants[Index].Member == Member)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

FString FChaosImpactTournamentState::GetRoundName(const int32 InRound) const
{
	if (IsLeague())
	{
		return InRound >= Rounds && Rounds > 1 ? FString(TEXT("最終節")) : FString::Printf(TEXT("第%d節"), FMath::Max(InRound, 1));
	}
	const int32 FromEnd = Rounds - InRound;
	return FromEnd == 0 ? FString(TEXT("決勝")) : FromEnd == 1 ? FString(TEXT("準決勝")) : FromEnd == 2 ? FString(TEXT("準々決勝"))
		: FString::Printf(TEXT("%d回戦"), InRound);
}

int32 FChaosImpactTournamentState::GroupMatchIndex(const int32 InGroup, const int32 InGroupRound, const int32 Slot) const
{
	if (!Groups.IsValidIndex(InGroup))
	{
		return InGroup == 0 ? MatchIndex(InGroupRound, Slot) : INDEX_NONE;
	}
	const FChaosImpactTournamentGroup& Part = Groups[InGroup];
	const int32 PartRounds = static_cast<int32>(FMath::FloorLog2(FMath::Max(Part.Size, 2)));
	if (InGroupRound < 1 || InGroupRound > PartRounds || Slot < 0 || Slot >= (Part.Size >> InGroupRound))
	{
		return INDEX_NONE;
	}
	int32 Index = Part.FirstMatch;
	for (int32 Earlier = 1; Earlier < InGroupRound; ++Earlier)
	{
		Index += Part.Size >> Earlier;
	}
	Index += Slot;
	return Matches.IsValidIndex(Index) ? Index : INDEX_NONE;
}

int32 FChaosImpactTournamentState::FindGroup(const int32 TopPlace, const int32 Size) const
{
	for (int32 Index = 0; Index < Groups.Num(); ++Index)
	{
		if (Groups[Index].TopPlace == TopPlace && Groups[Index].Size == Size)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

FString FChaosImpactTournamentState::GetMatchName(const int32 InMatch) const
{
	if (!Matches.IsValidIndex(InMatch))
	{
		return FString();
	}
	const FChaosImpactTournamentMatch& Match = Matches[InMatch];
	if (IsLeague() || Match.Group <= 0 || !Groups.IsValidIndex(Match.Group))
	{
		return GetRoundName(Match.Round);
	}
	const FChaosImpactTournamentGroup& Part = Groups[Match.Group];
	const int32 FromEnd = static_cast<int32>(FMath::FloorLog2(FMath::Max(Part.Size, 2))) - Match.GroupRound;
	if (FromEnd <= 0)
	{
		return FString::Printf(TEXT("%d位決定戦"), Part.TopPlace);
	}
	return FString::Printf(TEXT("%d〜%d位 %s"), Part.TopPlace, Part.TopPlace + Part.Size - 1,
		FromEnd == 1 ? TEXT("準決勝") : FromEnd == 2 ? TEXT("準々決勝") : *FString::Printf(TEXT("%d回戦"), Match.GroupRound));
}

bool FChaosImpactTournamentState::IsEntrantOut(const int32 Entrant) const
{
	// (リーグ戦: nobody goes out; the places come at the end.)
	return !Entrants.IsValidIndex(Entrant) || (!IsLeague() && Entrants[Entrant].Place > 1) || Entrants[Entrant].bForfeited;
}

int32 FChaosImpactTournamentState::FindLeagueMatch(const int32 A, const int32 B) const
{
	for (int32 Index = 0; Index < Matches.Num() && A != B; ++Index)
	{
		if (Matches[Index].SideOf(A) != INDEX_NONE && Matches[Index].SideOf(B) != INDEX_NONE)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

int32 ChaosImpactTournament::BracketSizeFor(const int32 Count)
{
	int32 Size = 2;
	while (Size < Count && Size < MaxEntrants)
	{
		Size *= 2;
	}
	return Size;
}

TArray<int32> ChaosImpactTournament::SeedOrder(const int32 BracketSize)
{
	TArray<int32> Order = {1, 2};
	while (Order.Num() < BracketSize)
	{
		const int32 Next = Order.Num() * 2;
		TArray<int32> Wider;
		for (const int32 Seed : Order)
		{
			Wider.Add(Seed);
			Wider.Add(Next + 1 - Seed);
		}
		Order = MoveTemp(Wider);
	}
	return Order;
}

int32 ChaosImpactTournament::PlaceForLoss(const int32 Rounds, const int32 InRound)
{
	return (1 << FMath::Max(Rounds - InRound, 0)) + 1;
}

FChaosImpactTournamentState ChaosImpactTournament::Build(TArray<FChaosImpactTournamentEntrant> Entrants,
	const FChaosImpactTournamentSettings& Settings, const FString& Title)
{
	FChaosImpactTournamentState State;
	if (Entrants.Num() > MaxEntrants)
	{
		Entrants.SetNum(MaxEntrants);
	}
	State.bActive = true;
	State.Settings = Settings;
	State.Title = Title;
	State.Entrants = MoveTemp(Entrants);
	if (Settings.bLeague)
	{
		// リーグ戦: round robin by the circle method. Everyone but the first turns one place each 節; with an odd number an
		// empty place makes the numbers even, and whoever meets it sits that 節 out. Sides change round so nobody is
		// always on the same one.
		if (State.Entrants.Num() > LeagueMaxEntrants)
		{
			State.Entrants.SetNum(LeagueMaxEntrants);
		}
		State.Settings.bPlacementMatches = false;
		const int32 Count = State.Entrants.Num();
		const int32 Even = Count + Count % 2;
		State.BracketSize = BracketSizeFor(Count);
		State.Rounds = FMath::Max(Even - 1, 1);
		TArray<int32> Circle;
		for (int32 Index = 0; Index < Even; ++Index)
		{
			Circle.Add(Index < Count ? Index : INDEX_NONE);
		}
		for (int32 InRound = 1; InRound <= State.Rounds; ++InRound)
		{
			int32 Slot = 0;
			for (int32 Pair = 0; Pair < Even / 2; ++Pair)
			{
				const int32 A = Circle[Pair];
				const int32 B = Circle[Even - 1 - Pair];
				if (A == INDEX_NONE || B == INDEX_NONE)
				{
					continue;
				}
				FChaosImpactTournamentMatch Match;
				Match.Round = InRound;
				Match.Slot = Slot++;
				Match.Group = 0;
				Match.GroupRound = InRound;
				const bool bSwap = (InRound + Pair) % 2 == 0;
				Match.Entrants[0] = bSwap ? B : A;
				Match.Entrants[1] = bSwap ? A : B;
				Match.State = EChaosImpactTournamentMatchState::Ready;
				State.Matches.Add(Match);
			}
			// Everyone but the first one place round.
			if (Even > 2)
			{
				const int32 Last = Circle.Pop();
				Circle.Insert(Last, 1);
			}
		}
		FChaosImpactTournamentGroup Main;
		Main.TopPlace = 1;
		Main.Size = Count;
		State.Groups.Add(Main);
		return State;
	}
	State.BracketSize = BracketSizeFor(State.Entrants.Num());
	State.Rounds = FMath::RoundToInt(FMath::Log2(static_cast<float>(State.BracketSize)));
	for (int32 InRound = 1; InRound <= State.Rounds; ++InRound)
	{
		for (int32 Slot = 0; Slot < State.MatchesInRound(InRound); ++Slot)
		{
			FChaosImpactTournamentMatch Match;
			Match.Round = InRound;
			Match.Slot = Slot;
			Match.Group = 0;
			Match.GroupRound = InRound;
			State.Matches.Add(Match);
		}
	}
	{
		FChaosImpactTournamentGroup Main;
		Main.TopPlace = 1;
		Main.Size = State.BracketSize;
		Main.StartRound = 1;
		Main.FirstMatch = 0;
		State.Groups.Add(Main);
	}
	// 順位決定戦: the losers of each round of each part play on for the places between, the round after, as a knockout
	// of their own (whose losers do the same). Every part ends in the tournament's last round.
	if (Settings.bPlacementMatches)
	{
		for (int32 Parent = 0; Parent < State.Groups.Num(); ++Parent)
		{
			const FChaosImpactTournamentGroup Part = State.Groups[Parent];
			const int32 PartRounds = static_cast<int32>(FMath::FloorLog2(FMath::Max(Part.Size, 2)));
			for (int32 PartRound = 1; PartRound <= PartRounds; ++PartRound)
			{
				const int32 Losers = Part.Size >> PartRound;
				if (Losers < 2)
				{
					continue;
				}
				FChaosImpactTournamentGroup Below;
				Below.TopPlace = Part.TopPlace + Losers;
				Below.Size = Losers;
				Below.StartRound = Part.StartRound + PartRound;
				Below.FirstMatch = State.Matches.Num();
				const int32 BelowIndex = State.Groups.Add(Below);
				for (int32 BelowRound = 1; BelowRound <= static_cast<int32>(FMath::FloorLog2(Losers)); ++BelowRound)
				{
					for (int32 Slot = 0; Slot < (Losers >> BelowRound); ++Slot)
					{
						FChaosImpactTournamentMatch Match;
						Match.Round = Below.StartRound + BelowRound - 1;
						Match.Slot = Slot;
						Match.Group = BelowIndex;
						Match.GroupRound = BelowRound;
						State.Matches.Add(Match);
					}
				}
			}
		}
	}
	// The first round from the seed order: seeds past the entrants are byes (each meets one of the top seeds).
	const TArray<int32> Order = SeedOrder(State.BracketSize);
	for (int32 Slot = 0; Slot < State.MatchesInRound(1); ++Slot)
	{
		FChaosImpactTournamentMatch& Match = State.Matches[Slot];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const int32 Seed = Order[Slot * 2 + Side];
			Match.Entrants[Side] = Seed <= State.Entrants.Num() ? Seed - 1 : INDEX_NONE;
		}
		Match.State = EChaosImpactTournamentMatchState::Ready;
	}
	return State;
}

bool ChaosImpactTournament::Advance(FChaosImpactTournamentState& State, const int32 MatchIndex, const double Now)
{
	if (!State.Matches.IsValidIndex(MatchIndex))
	{
		return false;
	}
	FChaosImpactTournamentMatch& Match = State.Matches[MatchIndex];
	Match.State = EChaosImpactTournamentMatchState::Done;
	Match.Arena = INDEX_NONE;
	Match.EndedAt = Now;
	if (State.IsLeague())
	{
		// リーグ戦: nobody goes anywhere; once every match is over, the standings give the places.
		for (const FChaosImpactTournamentMatch& Each : State.Matches)
		{
			if (!Each.IsOver())
			{
				return false;
			}
		}
		const TArray<FChaosImpactLeagueRow> Table = GetLeagueStandings(State);
		for (const FChaosImpactLeagueRow& Row : Table)
		{
			State.Entrants[Row.Entrant].Place = Row.Place;
		}
		State.Champion = Table.IsEmpty() ? INDEX_NONE : Table[0].Entrant;
		State.bFinished = true;
		State.FinishedAt = Now;
		return true;
	}
	const int32 Loser = Match.LoserEntrant();
	const int32 Winner = Match.WinnerEntrant();
	FChaosImpactTournamentGroup Part;
	Part.Size = State.BracketSize;
	if (State.Groups.IsValidIndex(Match.Group))
	{
		Part = State.Groups[Match.Group];
	}
	const int32 PartRounds = static_cast<int32>(FMath::FloorLog2(FMath::Max(Part.Size, 2)));
	// Its two feeders (this match and its neighbour) both decided: the match they feed can be played (or, with nobody on
	// one side, decided).
	const auto MarkReady = [&State, &Match](FChaosImpactTournamentMatch& Into)
	{
		const int32 Feeder0 = State.GroupMatchIndex(Match.Group, Match.GroupRound, (Match.Slot / 2) * 2);
		const int32 Feeder1 = State.GroupMatchIndex(Match.Group, Match.GroupRound, (Match.Slot / 2) * 2 + 1);
		if (State.Matches.IsValidIndex(Feeder0) && State.Matches[Feeder0].IsOver() && State.Matches.IsValidIndex(Feeder1)
			&& State.Matches[Feeder1].IsOver())
		{
			Into.State = EChaosImpactTournamentMatchState::Ready;
		}
	};
	// The loser: on to the matches for the places below (順位決定戦), or the place lost at.
	{
		const int32 Losers = Part.Size >> Match.GroupRound;
		const int32 Below = State.Settings.bPlacementMatches && Losers >= 2 ? State.FindGroup(Part.TopPlace + Losers, Losers) : INDEX_NONE;
		const int32 Into = Below != INDEX_NONE ? State.GroupMatchIndex(Below, 1, Match.Slot / 2) : INDEX_NONE;
		if (State.Matches.IsValidIndex(Into))
		{
			State.Matches[Into].Entrants[Match.Slot % 2] = Loser;
			MarkReady(State.Matches[Into]);
		}
		else if (State.Entrants.IsValidIndex(Loser) && State.Entrants[Loser].Place == 0)
		{
			// (Without 順位決定戦 the same as PlaceForLoss: 2nd, 3rd, 5th, 9th...)
			State.Entrants[Loser].Place = Part.TopPlace + Losers;
		}
	}
	// The winner: on to the part's next round, or, its last, the part's best place (the tournament's: the champion).
	if (Match.GroupRound >= PartRounds)
	{
		if (State.Entrants.IsValidIndex(Winner) && (State.Entrants[Winner].Place == 0 || Match.Group == 0))
		{
			State.Entrants[Winner].Place = Part.TopPlace;
		}
		if (Match.Group == 0)
		{
			State.Champion = Winner;
		}
	}
	else
	{
		const int32 NextIndex = State.GroupMatchIndex(Match.Group, Match.GroupRound + 1, Match.Slot / 2);
		if (State.Matches.IsValidIndex(NextIndex))
		{
			State.Matches[NextIndex].Entrants[Match.Slot % 2] = Winner;
			MarkReady(State.Matches[NextIndex]);
		}
	}
	// Over once every match is (the final, and every place's).
	for (const FChaosImpactTournamentMatch& Each : State.Matches)
	{
		if (!Each.IsOver())
		{
			return false;
		}
	}
	State.bFinished = true;
	State.FinishedAt = Now;
	return true;
}

void ChaosImpactTournament::DecideCPUMatch(FChaosImpactTournamentState& State, const int32 MatchIndex, FRandomStream& Random)
{
	if (!State.Matches.IsValidIndex(MatchIndex))
	{
		return;
	}
	FChaosImpactTournamentMatch& Match = State.Matches[MatchIndex];
	const auto Strength = [&State](const int32 Entrant)
	{
		return State.Entrants.IsValidIndex(Entrant) ? 1.0f + State.Entrants[Entrant].CPULevel : 0.0f;
	};
	const float A = Strength(Match.Entrants[0]);
	const float B = Strength(Match.Entrants[1]);
	// Round by round, the stronger one taking each a little more often.
	const float ChanceA = A + B > 0.0f ? 0.5f + 0.18f * (A - B) / FMath::Max(A + B, 1.0f) * 2.0f : 0.5f;
	Match.Wins[0] = Match.Wins[1] = 0;
	while (Match.Wins[0] < 2 && Match.Wins[1] < 2)
	{
		++Match.Wins[Random.FRand() < ChanceA ? 0 : 1];
	}
	Match.Winner = Match.Wins[0] > Match.Wins[1] ? 0 : 1;
	Match.bDecided = true;
}

TArray<FChaosImpactLeagueRow> ChaosImpactTournament::GetLeagueStandings(const FChaosImpactTournamentState& State)
{
	TArray<FChaosImpactLeagueRow> Table;
	for (int32 Index = 0; Index < State.Entrants.Num(); ++Index)
	{
		FChaosImpactLeagueRow Row;
		Row.Entrant = Index;
		Table.Add(Row);
	}
	for (const FChaosImpactTournamentMatch& Match : State.Matches)
	{
		if (!Match.IsOver() || (Match.Winner != 0 && Match.Winner != 1))
		{
			continue;
		}
		for (int32 Side = 0; Side < 2; ++Side)
		{
			if (!Table.IsValidIndex(Match.Entrants[Side]))
			{
				continue;
			}
			FChaosImpactLeagueRow& Row = Table[Match.Entrants[Side]];
			++Row.Played;
			Row.Wins += Match.Winner == Side ? 1 : 0;
			Row.Losses += Match.Winner == Side ? 0 : 1;
			Row.RoundsFor += Match.Wins[Side];
			Row.RoundsAgainst += Match.Wins[1 - Side];
		}
	}
	// Whoever won the match between two (1: A, -1: B, 0: not decided).
	const auto HeadToHead = [&State](const int32 A, const int32 B)
	{
		const int32 Index = State.FindLeagueMatch(A, B);
		if (Index == INDEX_NONE || !State.Matches[Index].IsOver())
		{
			return 0;
		}
		const int32 Winner = State.Matches[Index].WinnerEntrant();
		return Winner == A ? 1 : Winner == B ? -1 : 0;
	};
	// Below zero: A above; above zero: B above; zero: level on everything but the match between them.
	const auto Compare = [](const FChaosImpactLeagueRow& A, const FChaosImpactLeagueRow& B)
	{
		if (A.Wins != B.Wins) { return B.Wins - A.Wins; }
		if (A.RoundDiff() != B.RoundDiff()) { return B.RoundDiff() - A.RoundDiff(); }
		return B.RoundsFor - A.RoundsFor;
	};
	const auto CountLevel = [&Table, &Compare](const FChaosImpactLeagueRow& Row)
	{
		int32 Level = 0;
		for (const FChaosImpactLeagueRow& Other : Table)
		{
			Level += Compare(Other, Row) == 0 ? 1 : 0;
		}
		return Level;
	};
	Table.StableSort([&Compare, &HeadToHead, &CountLevel](const FChaosImpactLeagueRow& A, const FChaosImpactLeagueRow& B)
	{
		const int32 Order = Compare(A, B);
		if (Order != 0)
		{
			return Order < 0;
		}
		// (Exactly two level: the match between them; more: as drawn.)
		return CountLevel(A) == 2 && HeadToHead(A.Entrant, B.Entrant) > 0;
	});
	// Places: shared by those nothing tells apart.
	for (int32 Index = 0; Index < Table.Num(); ++Index)
	{
		Table[Index].Place = Index + 1;
		if (Index == 0)
		{
			continue;
		}
		const FChaosImpactLeagueRow& Above = Table[Index - 1];
		if (Compare(Above, Table[Index]) == 0 && (CountLevel(Table[Index]) > 2 || HeadToHead(Above.Entrant, Table[Index].Entrant) == 0))
		{
			Table[Index].Place = Above.Place;
		}
	}
	return Table;
}

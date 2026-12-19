#include "Player/IronveilRewards.h"

#define LOCTEXT_NAMESPACE "IronveilRewards"

// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilRewardsDetail
{
	constexpr int32 MatchXP = 100;
	constexpr int32 KillXP = 60;
	constexpr int32 SurvivalXPPerMinute = 10;
	constexpr int32 MaxSurvivalXP = 150;
	constexpr int32 BaseIron = 20;
	constexpr int32 KillIron = 10;
	constexpr int32 WinIron = 100;
	constexpr int32 TopFiveIron = 40;
	constexpr int32 FirstLevelXP = 1000;
	constexpr int32 LevelXPStep = 250;
	/** Bounds the level walk for a damaged save; far beyond any real profile. */
	constexpr int32 MaxLevel = 200;
	constexpr int32 PassXPPerTier = 1000;

	struct FPlacementBand
	{
		int32 Worst;
		int32 XP;
	};
	constexpr FPlacementBand PlacementBands[] = { { 1, 400 }, { 3, 200 }, { 5, 120 }, { 10, 60 } };

	int32 GetPlacementXP(int32 Placement)
	{
		for (const FPlacementBand& Band : PlacementBands)
		{
			if (Placement >= 1 && Placement <= Band.Worst)
			{
				return Band.XP;
			}
		}
		return 0;
	}
}

TConstArrayView<FIronveilDailyOperation> IronveilRewards::GetDailyOperations()
{
	static const FIronveilDailyOperation Operations[] = {
		{ LOCTEXT("DailyPlay", "Play a match"), EIronveilDailyMetric::Matches, 1, 150 },
		{ LOCTEXT("DailyEliminate", "Eliminate 5 enemies"), EIronveilDailyMetric::Kills, 5, 200 },
		// Minutes survived across the day's matches: a single 10-minute life would outlast the 8-minute time limit.
		{ LOCTEXT("DailySurvive", "Survive for 10 minutes"), EIronveilDailyMetric::SurvivedMinutes, 10, 250 },
	};
	return Operations;
}

int32 IronveilRewards::GetDailyCount(const FIronveilDailyProgress& Progress, EIronveilDailyMetric Metric)
{
	switch (Metric)
	{
	case EIronveilDailyMetric::Kills: return Progress.Kills;
	case EIronveilDailyMetric::SurvivedMinutes: return Progress.SurvivedSeconds / 60;
	case EIronveilDailyMetric::Matches:
	default: return Progress.Matches;
	}
}

FIronveilDailyProgress IronveilRewards::AddMatch(const FIronveilDailyProgress& Progress, const FIronveilMatchRecord& Match)
{
	FIronveilDailyProgress After = Progress;
	++After.Matches;
	After.Kills += FMath::Max(Match.Kills, 0);
	After.SurvivedSeconds += FMath::Max(Match.SurvivedSeconds, 0);
	return After;
}

FIronveilRewards IronveilRewards::Compute(const FIronveilMatchRecord& Match, const FIronveilDailyProgress& DayBefore)
{
	using namespace IronveilRewardsDetail;

	FIronveilRewards Rewards;
	auto AddLine = [&Rewards](const FText& Label, const FText& Detail, int32 XP)
	{
		Rewards.Lines.Add({ Label, Detail, XP });
		Rewards.TotalXP += XP;
	};
	const int32 Kills = FMath::Max(Match.Kills, 0);
	const int32 Minutes = FMath::Max(Match.SurvivedSeconds, 0) / 60;
	AddLine(LOCTEXT("LineMatch", "Match played"), FText::GetEmpty(), MatchXP);
	AddLine(LOCTEXT("LineKills", "Eliminations"), FText::Format(LOCTEXT("LineKillsDetail", "× {0}"), Kills), Kills * KillXP);
	AddLine(LOCTEXT("LinePlacement", "Placement"), Match.Placement > 0 ? FText::Format(LOCTEXT("LinePlacementDetail", "#{0}"), Match.Placement) : FText::GetEmpty(),
		GetPlacementXP(Match.Placement));
	AddLine(LOCTEXT("LineSurvival", "Survival"), FText::Format(LOCTEXT("LineSurvivalDetail", "{0} min"), Minutes), FMath::Min(Minutes * SurvivalXPPerMinute, MaxSurvivalXP));

	const FIronveilDailyProgress DayAfter = AddMatch(DayBefore, Match);
	const TConstArrayView<FIronveilDailyOperation> Operations = GetDailyOperations();
	for (int32 Index = 0; Index < Operations.Num(); ++Index)
	{
		const uint8 Bit = static_cast<uint8>(1 << Index);
		const FIronveilDailyOperation& Operation = Operations[Index];
		if ((DayBefore.Completed & Bit) == 0 && GetDailyCount(DayAfter, Operation.Metric) >= Operation.Goal)
		{
			Rewards.DailiesCompleted |= Bit;
			AddLine(FText::Format(LOCTEXT("LineDaily", "Daily: {0}"), Operation.Title), LOCTEXT("LineDailyDone", "Done"), Operation.XP);
		}
	}

	const bool bTopFive = Match.Placement >= 1 && Match.Placement <= 5;
	Rewards.Iron = BaseIron + Kills * KillIron + (Match.bVictory ? WinIron : (bTopFive ? TopFiveIron : 0));
	return Rewards;
}

int32 IronveilRewards::GetXPToNextLevel(int32 Level)
{
	using namespace IronveilRewardsDetail;
	return FirstLevelXP + LevelXPStep * (FMath::Max(Level, 1) - 1);
}

FIronveilLevel IronveilRewards::GetLevel(int32 TotalXP)
{
	using namespace IronveilRewardsDetail;
	FIronveilLevel Result;
	int32 Left = FMath::Max(TotalXP, 0);
	while (Result.Level < MaxLevel && Left >= GetXPToNextLevel(Result.Level))
	{
		Left -= GetXPToNextLevel(Result.Level);
		++Result.Level;
	}
	Result.XPInto = Left;
	Result.XPToNext = GetXPToNextLevel(Result.Level);
	return Result;
}

int32 IronveilRewards::GetPassTier(int32 TotalXP)
{
	return FMath::Clamp(1 + FMath::Max(TotalXP, 0) / IronveilRewardsDetail::PassXPPerTier, 1, PassTiers);
}

int32 IronveilRewards::GetXPToNextPassTier(int32 TotalXP)
{
	using namespace IronveilRewardsDetail;
	return GetPassTier(TotalXP) >= PassTiers ? 0 : PassXPPerTier - FMath::Max(TotalXP, 0) % PassXPPerTier;
}

#undef LOCTEXT_NAMESPACE

#pragma once

#include "CoreMinimal.h"
#include "IronveilRewards.generated.h"

/** One local day's progress on the daily operations; UIronveilProfile starts it over when the date moves on. */
USTRUCT()
struct IRONVEIL_API FIronveilDailyProgress
{
	GENERATED_BODY()

	/** The local date these count for, as yyyymmdd. */
	UPROPERTY()
	int32 Day = 0;

	UPROPERTY()
	int32 Matches = 0;

	UPROPERTY()
	int32 Kills = 0;

	UPROPERTY()
	int32 SurvivedSeconds = 0;

	/** The operations already rewarded today, one bit each in IronveilRewards::GetDailyOperations' order. */
	UPROPERTY()
	uint8 Completed = 0;
};

/** One finished match as the rewards see it. */
struct FIronveilMatchRecord
{
	/** 1 for the winner; 0 when not known (a draw), which earns no placement XP. */
	int32 Placement = 0;
	int32 Kills = 0;
	int32 SurvivedSeconds = 0;
	bool bVictory = false;
};

/** One line of the results' Experience panel: "Eliminations  × 2  +120 XP". */
struct FIronveilRewardLine
{
	FText Label;
	/** The count behind it ("× 2", "4 min", "#3", "Done"); empty for none. */
	FText Detail;
	int32 XP = 0;
};

/** What one match earned. */
struct FIronveilRewards
{
	TArray<FIronveilRewardLine> Lines;
	int32 TotalXP = 0;
	int32 Iron = 0;
	/** The daily operations this match completed, one bit each. */
	uint8 DailiesCompleted = 0;
};

enum class EIronveilDailyMetric : uint8
{
	Matches,
	Kills,
	SurvivedMinutes
};

struct FIronveilDailyOperation
{
	FText Title;
	EIronveilDailyMetric Metric = EIronveilDailyMetric::Matches;
	int32 Goal = 1;
	int32 XP = 0;
};

struct FIronveilLevel
{
	int32 Level = 1;
	int32 XPInto = 0;
	int32 XPToNext = 1000;
};

/**
 * The experience and Iron rules, as pure functions over plain data, so the results screen, the profile and the lobby
 * read the same numbers.
 * - XP: +100 a match, +60 a kill, placement +400 (#1), +200 (#2-3), +120 (#4-5), +60 (#6-10), +10 a minute survived (at
 *   most +150), and each daily operation completed its own XP.
 * - Iron: 20, +10 a kill, +100 for a win or +40 for a top-5 finish.
 * - Levels: level L needs 1000 + 250 x (L - 1) XP to the next. The Veil Pass moves a tier every 1000 XP.
 */
namespace IronveilRewards
{
	inline constexpr int32 PassTiers = 50;

	IRONVEIL_API TConstArrayView<FIronveilDailyOperation> GetDailyOperations();
	IRONVEIL_API int32 GetDailyCount(const FIronveilDailyProgress& Progress, EIronveilDailyMetric Metric);
	/** The day's progress with Match added (the profile records exactly this). */
	IRONVEIL_API FIronveilDailyProgress AddMatch(const FIronveilDailyProgress& Progress, const FIronveilMatchRecord& Match);
	/** What Match earns, given the day's progress before it. The four base lines are always there, at +0 when they earned nothing. */
	IRONVEIL_API FIronveilRewards Compute(const FIronveilMatchRecord& Match, const FIronveilDailyProgress& DayBefore);
	IRONVEIL_API int32 GetXPToNextLevel(int32 Level);
	IRONVEIL_API FIronveilLevel GetLevel(int32 TotalXP);
	IRONVEIL_API int32 GetPassTier(int32 TotalXP);
	/** XP still needed for the next pass tier; 0 at the last tier. */
	IRONVEIL_API int32 GetXPToNextPassTier(int32 TotalXP);
}

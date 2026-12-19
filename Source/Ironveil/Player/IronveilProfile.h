#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Player/IronveilRewards.h"
#include "IronveilProfile.generated.h"

/**
 * The player's progress on this device: experience, currencies, career counts and the day's operations. It is a
 * save-game slot ("Profile"), like the control settings, until there are accounts. The HUD adds each match once; the
 * lobby reads it. It is local and editable, so nothing on a server trusts it.
 */
UCLASS()
class IRONVEIL_API UIronveilProfile : public USaveGame
{
	GENERATED_BODY()

public:
	/** The saved profile, or a new recruit's (never null); the day's operations start over when the local date has moved on. */
	static UIronveilProfile* Load();
	/** False, with a warning in the log, when the device refused the write. */
	bool Save();
	/** Adds a finished match and what it earned: experience, Iron, the career counts and the day's progress. */
	void Record(const FIronveilMatchRecord& Match, const FIronveilRewards& Rewards);

	UPROPERTY()
	int32 TotalXP = 0;

	/** A new recruit's starting Iron. */
	UPROPERTY()
	int32 Iron = 1000;

	UPROPERTY()
	int32 Veil = 0;

	UPROPERTY()
	int32 Matches = 0;

	UPROPERTY()
	int32 Wins = 0;

	UPROPERTY()
	int32 Kills = 0;

	/** The best finish so far; 0 before the first placed match. */
	UPROPERTY()
	int32 BestPlacement = 0;

	UPROPERTY()
	FIronveilDailyProgress Daily;

private:
	/** Keeps an edited or damaged save in range: nothing negative. */
	void Sanitize();
};

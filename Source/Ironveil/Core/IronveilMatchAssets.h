#pragma once

#include "CoreMinimal.h"

struct FStreamableHandle;

/**
 * What a match may need from one moment to the next (a shot's sound and flash, a weapon's model, a move of the body), read in the
 * background while the players still wait, and held until the match is over. Each of them, read only when it was first needed,
 * stopped the picture for a moment in the middle of a fight; and whatever nobody held, the next collection threw out again.
 */
class FIronveilMatchAssets
{
public:
	FIronveilMatchAssets() = default;
	~FIronveilMatchAssets() { Release(); }
	UE_NONCOPYABLE(FIronveilMatchAssets);

	/** Begins to read. Not for a dedicated server: it shows and plays nothing. */
	void Hold();
	void Release();

private:
	TSharedPtr<FStreamableHandle> Held;
#if !UE_BUILD_SHIPPING
	/** Names in the log whatever is still read at once while the match is on: a stop of the picture somebody has to mend. */
	void Watch(const FString& Package) const;

	FDelegateHandle Watching;
	double HeldSince = 0.0;
#endif
};

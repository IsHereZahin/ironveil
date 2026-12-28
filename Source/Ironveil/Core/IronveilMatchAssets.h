#pragma once

#include "CoreMinimal.h"

struct FStreamableHandle;

/**
 * What a match needs besides its map, from the players' bodies to a shot's sound, read in the background while they still
 * wait and held as long as it is needed. Each of them, read only when it was first needed, stopped the picture for a moment;
 * and whatever nobody held, the next collection threw out again. Held in two parts: what only the opening shows, from the
 * bunker to the landing, goes again once everybody is down. UIronveilMapPreloader has it, from one match to the next.
 */
class FIronveilMatchAssets
{
public:
	FIronveilMatchAssets() = default;
	~FIronveilMatchAssets();
	UE_NONCOPYABLE(FIronveilMatchAssets);

	/** Begins to read whatever of it is not held yet. */
	void Hold();
	/** All that is held is there. */
	bool IsReady() const;
	/** Stops the game until it is: only while nothing is shown. */
	void WaitUntilReady();
	void ReleaseOpening();
	void Release();

	/** From here on the match is seen, or no longer: in between, the log names whatever is still read at once, a stop of the picture somebody has to mend. */
	void SetSeen(bool bSeen);

private:
	TSharedPtr<FStreamableHandle> ForMatch;
	TSharedPtr<FStreamableHandle> ForOpening;
#if !UE_BUILD_SHIPPING
	void ReportReadAtOnce(const FString& Package) const;

	FDelegateHandle Watching;
	double SeenSince = 0.0;
#endif
};

#pragma once

#include "Components/Widget.h"
#include "CoreMinimal.h"
#include "DropHeightWidget.generated.h"

/**
 * On the way down from the plane: an upright scale from the ground to the plane, the player's own height as a mark beside
 * it with the metres, and the stretch where the canopy may be opened by hand, which ends where it opens by itself.
 * One leaf that paints itself, like the compass.
 */
UCLASS()
class IRONVEIL_API UDropHeightWidget : public UWidget
{
	GENERATED_BODY()

public:
	/** All in metres over what is straight below. Top: the plane's height. OpenFrom to OpensAt is where the player may open the canopy. */
	void SetHeights(int32 Height, int32 Top, int32 OpenFrom, int32 OpensAt, bool bCanopyOpen);

	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<class SIronveilDropHeight> Scale;
};

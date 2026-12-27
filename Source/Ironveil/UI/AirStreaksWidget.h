#pragma once

#include "Components/Widget.h"
#include "CoreMinimal.h"
#include "AirStreaksWidget.generated.h"

struct FIronveilAirStreaks;

/** Draws the air rushing past a falling player (UIronveilDropAir) over the finished picture: a few thin pale lines, fading out at both ends. Fills the screen. */
UCLASS()
class IRONVEIL_API UAirStreaksWidget : public UWidget
{
	GENERATED_BODY()

public:
	void Show(const FIronveilAirStreaks& Streaks);

	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<class SIronveilAirStreaks> Lines;
};

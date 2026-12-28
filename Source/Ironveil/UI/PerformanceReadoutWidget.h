#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PerformanceReadoutWidget.generated.h"

class UTextBlock;

/**
 * What this device makes of the game, in one small line along the screen's lower edge: the frame rate with its slowest frame
 * and how long each part of the work takes, then the graphics chip, what it is asked for and the memory in use. Switched on
 * in the settings (Video and Sound), in every build, so a player whose phone struggles can send a picture of the screen
 * that says why.
 */
UCLASS()
class IRONVEIL_API UPerformanceReadoutWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildLayout();
	/** Writes the figures of the stretch that has just ended and starts the next. */
	void ShowFigures(double Now);

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> RateText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> DeviceText;

	/** The stretch being measured: its start, the last frame's time, and what has been added up since. */
	double StretchStart = 0.0;
	double LastFrame = 0.0;
	double SlowestFrame = 0.0;
	int32 Frames = 0;
	double GameTotal = 0.0;
	double RenderTotal = 0.0;
	double DriverTotal = 0.0;
	double GpuTotal = 0.0;
};

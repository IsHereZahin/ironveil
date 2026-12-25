#pragma once

#include "Components/Widget.h"
#include "CoreMinimal.h"
#include "LandingMarkWidget.generated.h"

/** The landing spot as the camera sees it now (AIronveilHUD works it out). Every place is a share of the screen, 0 to 1. */
struct FIronveilLandingView
{
	/** 0 shows nothing. */
	float Strength = 0.f;
	/** The ring's own points in order, and which of them the player's body stands in front of. Empty with a pointer. */
	TArray<FVector2f, TInlineAllocator<49>> Ring;
	TBitArray<TInlineAllocator<2>> Behind;
	/** The spot is out of the picture: a pointer stands here at its edge, pointing this way (screen directions). */
	bool bPointer = false;
	FVector2f PointerAt = FVector2f::ZeroVector;
	FVector2f PointerWay = FVector2f(0.f, 1.f);
	int32 Metres = 0;
	/** The land's edge stops them there: the mark is amber. */
	bool bAtBorder = false;
};

/** Draws FIronveilLandingView over the finished picture: the ring on the ground, or the pointer to it. Fills the screen. */
UCLASS()
class IRONVEIL_API ULandingMarkWidget : public UWidget
{
	GENERATED_BODY()

public:
	void Show(const FIronveilLandingView& View);

	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<class SIronveilLandingMark> Mark;
};

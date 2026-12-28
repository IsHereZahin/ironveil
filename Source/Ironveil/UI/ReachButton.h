#pragma once

#include "CoreMinimal.h"
#include "Components/Button.h"
#include "ReachButton.generated.h"

class UWidgetTree;

/**
 * A button that a finger finds round its face as well: rows and buttons are drawn with room between them, and what lies there
 * belongs to the nearer one instead of to none.
 */
UCLASS()
class IRONVEIL_API UReachButton : public UButton
{
	GENERATED_BODY()

public:
	/** A new one with this reach (see SetReach), or a plain button where there is none. */
	static UButton* Make(UWidgetTree* Tree, float UpAndDown, float Sideways);
	/** How far over the face and how far under it, and how far to either side of it, in layout units; before the button is first shown. Its own size grows by it. */
	void SetReach(float UpAndDown, float Sideways = 0.f) { Reach = FVector2f(Sideways, UpAndDown); }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	FVector2f Reach = FVector2f::ZeroVector;
};

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/IronveilHUDWidget.h"
#include "UI/IronveilUIMotion.h"
#include "UI/TouchHUDWidget.h"
#include "DepartureWidget.generated.h"

class UBorder;
class UCanvasPanel;
class UImage;
class UProgressBar;
class UTextBlock;
class UWidget;

/** What the airfield's screen goes by, gathered by AIronveilHUD every frame. */
struct FDepartureScreenView
{
	EIronveilDeparturePhase Phase = EIronveilDeparturePhase::None;
	/** IronveilDeparture's clock; unset until the players stand on the airfield. */
	TOptional<double> Seconds;
	/** The pre-match screen is still up, on a dark ground of its own. */
	bool bBeforeMatch = false;
	/** Nobody to look at yet: a client that still waits for its body, or for somebody to watch. */
	bool bNobodyThere = false;
	/** The menu or the whole map stands over the game. */
	bool bCovered = false;
	/** The number over the seat the player goes to, once they are sent aboard; 0 while there is none. */
	int32 SeatNumber = 0;
};

/** One of the match's own round buttons with more than a thumb's room round it, which this screen has to spare. */
UCLASS()
class IRONVEIL_API UDepartureButtonWidget : public UTouchButtonWidget
{
	GENERATED_BODY()

public:
	/** With a caption it is one to press, with a line round it; without one it stays in the background, as the menu does in the match. */
	void SetupWithRoom(TCHAR Icon, float DiscSize, const FText& Caption);

protected:
	virtual bool AcceptsTouchAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const override { return true; }
};

/**
 * The screen of a match's opening on the airfield, in the place of the HUD, the minimap and every fight control. While the
 * players wait: a board along the top with the airfield's name, what comes next, how long until then and how many players
 * are there; its last seconds large, one by one. While they go aboard: one small line with the number of their seat, until
 * the ramp is shut. After that nothing but the picture. On touch it brings the two buttons a waiting player needs: the
 * map and the menu.
 *
 * It also lifts the pre-match screen's dark from the picture, which would otherwise be cut off in one frame. A match that
 * begins in the plane has it for that alone. AIronveilHUD makes it with the pre-match screen and lets it go when IsOver.
 */
UCLASS()
class IRONVEIL_API UDepartureWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetPlace(const FText& Name);
	void SetPlayers(int32 Here, int32 Expected);
	/** For a touch screen. The map's only on a map that has one. */
	void AddButtons(bool bWithMap);
	void Refresh(const FDepartureScreenView& View, float DeltaSeconds);
	/** The flight has begun and the dark is gone. */
	bool IsOver() const;

	/** "Boarding in 0:18", for the whole map, which stands over the board; empty until the clock runs. */
	const FText& GetWaitLine() const { return WaitLine; }
	/** The call to board is seconds away. */
	bool IsLastCall() const { return bLastCall; }

	TFunction<void()> OnMapRequested;
	TFunction<void()> OnMenuRequested;

protected:
	virtual void NativeOnInitialized() override;

private:
	void BuildLayout();
	UWidget* BuildBoard();
	/** Along the board's lower edge: one stretch until the transport touches down, one until the call. */
	UWidget* BuildProgress();
	UWidget* BuildStrip();
	UWidget* BuildCount();
	/** Middle: from the safe area's upper right corner. */
	void AddButton(TCHAR Icon, float DiscSize, const FText& Caption, const FVector2D& Middle, TFunction<void()>& Request);

	void LiftCurtain(const FDepartureScreenView& View, float DeltaSeconds);
	/** The words, the clock and the progress; they change once a second. */
	void UpdateWait(double Seconds);
	void ShowSeat(int32 Number);
	void ShowParts(const FDepartureScreenView& View, float DeltaSeconds);
	void Beat(float DeltaSeconds);

	/** The pre-match screen's ground, under everything else here: the board stands on it before the picture is there. */
	UPROPERTY(Transient)
	TObjectPtr<UBorder> Curtain;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> SafeCanvas;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> Board;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlaceText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NextText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ClockText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlayersText;

	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> LandingBar;

	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> CallBar;

	/** The one line of the last seconds and of the boarding. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> Strip;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StripText;

	/** Beside it while they board: the player's own seat. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> SeatPart;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SeatText;

	/** The last seconds, large under it, and the ring each of them sends out. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> Count;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CountText;

	UPROPERTY(Transient)
	TObjectPtr<UImage> CountWave;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTouchButtonWidget>> Buttons;

	EIronveilDeparturePhase ShownPhase = EIronveilDeparturePhase::None;
	/** Whole seconds until the next thing happens, as last shown, and whether that is the call to board already. */
	int32 ShownLeft = INDEX_NONE;
	bool bShownLanded = false;
	bool bLastCall = false;
	FText WaitLine;
	int32 ShownSeat = 0;

	/** How much of each part shows. */
	float BoardShare = 0.f;
	float StripShare = 0.f;
	float CountShare = 0.f;

	FUITween CurtainLift = FUITween(0.5f);
	/** How long the curtain has waited for somebody to look at. */
	float CurtainWaited = 0.f;
	FUITween CountBeat = FUITween(0.6f);
};

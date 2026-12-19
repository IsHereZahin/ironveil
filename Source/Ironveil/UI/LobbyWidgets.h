#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Characters/LobbyHeroAnimInstance.h"
#include "UI/IronveilUIMotion.h"
#include "LobbyWidgets.generated.h"

class UBorder;
class UButton;
class UCanvasPanel;
class UImage;
class UTextBlock;
class UWidget;
class UWidgetTree;

/**
 * Builders for the lobby's look, on top of IronveilUIStyle's tokens: flat near-square panels with hairline edges,
 * corner brackets round what is chosen or primary (a sight's frame), and flat buttons holding any content.
 */
namespace IronveilLobbyStyle
{
	/** A flat panel in the theme's colours with a hairline edge. */
	UBorder* MakePanel(UWidgetTree* Tree, const FLinearColor& Fill, float EdgeLightness = 0.14f);

	/** Content framed by four L-shaped corner ticks just outside it. */
	UWidget* MakeBrackets(UWidgetTree* Tree, UWidget* Content, const FLinearColor& Color, float Arm = 14.f, float Thickness = 2.f, float Gap = 5.f);

	/** A button showing Content, flat Fill with a hairline edge (none when EdgeLightness is 0), brighter when hovered. */
	UButton* MakeFlatButton(UWidgetTree* Tree, UWidget* Content, const FLinearColor& Fill, float EdgeLightness = 0.14f, const FMargin& Padding = FMargin(0.f));

	/** A square glass button with one icon, a button's height (IronveilUIStyle::ButtonMinHeight) on each side. */
	UButton* MakeIconButton(UWidgetTree* Tree, TCHAR Icon, float Size = 72.f, float IconSize = 30.f);

	/** A rectangle of Size, for rules, bars and ticks. */
	UBorder* MakeRule(UWidgetTree* Tree, const FVector2D& Size, const FLinearColor& Color);

	/** A fixed-size box round Child (0 leaves that side free). */
	UWidget* Sized(UWidgetTree* Tree, UWidget* Child, const FVector2D& Size);
}

/**
 * Runs a native function when a button is clicked. UButton's click event only binds named UFUNCTIONs; this lets a
 * screen with dozens of buttons give each one a lambda instead. The owner keeps the relay alive (UPROPERTY).
 */
UCLASS(Transient)
class IRONVEIL_API ULobbyClickRelay : public UObject
{
	GENERATED_BODY()

public:
	static ULobbyClickRelay* Bind(UObject* Owner, UButton* Button, TFunction<void()> InAction);

	UFUNCTION()
	void Fire();

private:
	TFunction<void()> Action;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnLobbyStageDrag, float /*DeltaX*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnLobbyStageRelease, float /*VelocityX*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnLobbyStageTap, const FVector2D& /*Position*/, const FVector2D& /*Size*/);

/**
 * The open floor of the lobby screen, under the cards and buttons: one finger (or the mouse) dragged across it turns the
 * hero, a short tap on it asks what was tapped. Horizontal movement only; distances are in this widget's own units.
 */
UCLASS()
class IRONVEIL_API ULobbyStageInput : public UUserWidget
{
	GENERATED_BODY()

public:
	FOnLobbyStageDrag OnDrag;
	FOnLobbyStageRelease OnRelease;
	FOnLobbyStageTap OnTap;

	bool IsDragging() const { return bDragging; }

protected:
	virtual void NativeOnInitialized() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

private:
	void EndPress();

	TOptional<uint32> Pointer;
	FVector2D PressPosition = FVector2D::ZeroVector;
	FVector2D LastPosition = FVector2D::ZeroVector;
	double PressSeconds = 0.0;
	double LastMoveSeconds = 0.0;
	/** Smoothed horizontal speed, units per second, for the fling on release. */
	float Velocity = 0.f;
	bool bDragging = false;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnLobbyEmotePicked, ELobbyEmote);

/**
 * The emote picker: a fan of emote chips that opens beside the hero, on the side that was tapped, chips popping out of
 * the tapped point one after another. Picking one, tapping elsewhere or waiting a few seconds closes it.
 */
UCLASS()
class IRONVEIL_API ULobbyEmoteWheel : public UUserWidget
{
	GENERATED_BODY()

public:
	FOnLobbyEmotePicked OnEmotePicked;

	/**
	 * Opens from Center (in the parent canvas's units, which span ParentSize), fanning out to its right, or its left when
	 * bOnLeft, and keeping every chip on screen.
	 */
	void Open(const FVector2D& Center, const FVector2D& ParentSize, bool bOnLeft, TFunctionRef<bool(ELobbyEmote)> IsAvailable);
	void Close();
	bool IsOpen() const { return bOpen; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaSeconds) override;

private:
	UFUNCTION()
	void HandleChip0();
	UFUNCTION()
	void HandleChip1();
	UFUNCTION()
	void HandleChip2();
	UFUNCTION()
	void HandleChip3();
	void Pick(int32 Index);
	/** Places the chips and the hub for the opening animation's current time. */
	void ApplyOpening();

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Canvas;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> Hub;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> Chips;

	TArray<ELobbyEmote> ChipEmotes;
	TArray<FVector2D> ChipOffsets;
	FUITween OpenTween = FUITween(0.32f);
	float OpenSeconds = 0.f;
	float CloseFade = 0.f;
	bool bOpen = false;
	bool bClosing = false;
};

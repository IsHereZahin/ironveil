#include "UI/LobbyWidgets.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/IronveilUIStyle.h"

namespace
{
	/** A press that moves less than this (widget units) and lifts within StageMaxTapSeconds is a tap. */
	constexpr float StageDragThreshold = 12.f;
	constexpr double StageMaxTapSeconds = 0.45;
	/** A finger held still this long before lifting ends the drag without a fling. */
	constexpr double StageFlingWindowSeconds = 0.08;

	constexpr float WheelChipSize = 112.f;
	constexpr float WheelRadius = 250.f;
	/**
	 * The fan's spread beside the hero, in screen degrees (0 to the right, y down, so -90 is straight up): from above the
	 * shoulder round to the hip, clear of the body. Mirrored when it opens on the left.
	 */
	constexpr float FanStartDegrees = -60.f;
	constexpr float FanEndDegrees = 45.f;
	constexpr float WheelOpenSeconds = 5.f;
	constexpr float WheelCloseSeconds = 0.14f;
	constexpr float WheelChipStagger = 0.045f;
	constexpr float WheelScreenMargin = 24.f;
}

// ---------------------------------------------------------------------------------------------------------------------
// Style.

UBorder* IronveilLobbyStyle::MakePanel(UWidgetTree* Tree, const FLinearColor& Fill, float EdgeLightness)
{
	using namespace IronveilUIStyle;
	UBorder* Panel = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
	const bool bEdge = EdgeLightness > 0.f;
	Panel->SetBrush(MakeRoundedBrush(Fill, CornerRadius, bEdge ? Lighten(Fill, EdgeLightness) : FLinearColor::Transparent, bEdge ? 1.f : 0.f));
	Panel->SetPadding(FMargin(0.f));
	return Panel;
}

UWidget* IronveilLobbyStyle::Sized(UWidgetTree* Tree, UWidget* Child, const FVector2D& Size)
{
	USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	if (Size.X > 0.f)
	{
		Box->SetWidthOverride(Size.X);
	}
	if (Size.Y > 0.f)
	{
		Box->SetHeightOverride(Size.Y);
	}
	if (Child)
	{
		Box->SetContent(Child);
	}
	return Box;
}

UBorder* IronveilLobbyStyle::MakeRule(UWidgetTree* Tree, const FVector2D& Size, const FLinearColor& Color)
{
	UBorder* Rule = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Rule->SetBrushColor(Color);
	Rule->SetPadding(FMargin(0.f));
	Rule->SetVisibility(ESlateVisibility::HitTestInvisible);
	Rule->SetContent(Sized(Tree, nullptr, Size));
	return Rule;
}

UWidget* IronveilLobbyStyle::MakeBrackets(UWidgetTree* Tree, UWidget* Content, const FLinearColor& Color, float Arm, float Thickness, float Gap)
{
	UOverlay* Frame = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Frame->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (UOverlaySlot* ContentSlot = Frame->AddChildToOverlay(Content))
	{
		ContentSlot->SetPadding(FMargin(Gap));
		ContentSlot->SetHorizontalAlignment(HAlign_Fill);
		ContentSlot->SetVerticalAlignment(VAlign_Fill);
	}
	for (const EHorizontalAlignment Horizontal : { HAlign_Left, HAlign_Right })
	{
		for (const EVerticalAlignment Vertical : { VAlign_Top, VAlign_Bottom })
		{
			for (const bool bAcross : { true, false })
			{
				UOverlaySlot* TickSlot = Frame->AddChildToOverlay(MakeRule(Tree, bAcross ? FVector2D(Arm, Thickness) : FVector2D(Thickness, Arm), Color));
				TickSlot->SetHorizontalAlignment(Horizontal);
				TickSlot->SetVerticalAlignment(Vertical);
			}
		}
	}
	return Frame;
}

UButton* IronveilLobbyStyle::MakeFlatButton(UWidgetTree* Tree, UWidget* Content, const FLinearColor& Fill, float EdgeLightness, const FMargin& Padding)
{
	using namespace IronveilUIStyle;
	auto Brush = [EdgeLightness](const FLinearColor& Color, float ExtraEdge)
	{
		const bool bEdge = EdgeLightness > 0.f;
		// A transparent fill gets a faint white wash when hovered or pressed, so it still answers the finger.
		const FLinearColor Edge = bEdge ? Lighten(Color.A > 0.f ? Color : FLinearColor(1.f, 1.f, 1.f, 0.08f), EdgeLightness + ExtraEdge) : FLinearColor::Transparent;
		return MakeRoundedBrush(Color, SmallCornerRadius, Edge, bEdge ? 1.f : 0.f);
	};
	const FLinearColor HoverFill = Fill.A > 0.f ? Lighten(Fill, 0.05f) : FLinearColor(1.f, 1.f, 1.f, 0.05f);
	const FLinearColor PressFill = Fill.A > 0.f ? Lighten(Fill, 0.1f) : FLinearColor(1.f, 1.f, 1.f, 0.09f);

	FButtonStyle Style;
	Style.SetNormal(Brush(Fill, 0.f));
	Style.SetHovered(Brush(HoverFill, 0.08f));
	Style.SetPressed(Brush(PressFill, 0.14f));
	Style.SetDisabled(Brush(Fill.CopyWithNewOpacity(Fill.A * 0.5f), 0.f));
	Style.SetNormalPadding(Padding);
	Style.SetPressedPadding(Padding);

	UButton* Button = Tree->ConstructWidget<UButton>(UButton::StaticClass());
	Button->SetStyle(Style);
	Button->SetRenderTransformPivot(FVector2D(0.5f));
	if (UButtonSlot* ContentSlot = Cast<UButtonSlot>(Button->AddChild(Content)))
	{
		ContentSlot->SetPadding(FMargin(0.f));
		ContentSlot->SetHorizontalAlignment(HAlign_Fill);
		ContentSlot->SetVerticalAlignment(VAlign_Fill);
	}
	return Button;
}

UButton* IronveilLobbyStyle::MakeIconButton(UWidgetTree* Tree, TCHAR Icon, float Size, float IconSize)
{
	using namespace IronveilUIStyle;
	UTextBlock* Glyph = MakeIcon(Tree, Icon, IconSize, TextColor);
	Glyph->SetVisibility(ESlateVisibility::HitTestInvisible);
	UOverlay* Center = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UOverlaySlot* GlyphSlot = Center->AddChildToOverlay(Glyph);
	GlyphSlot->SetHorizontalAlignment(HAlign_Center);
	GlyphSlot->SetVerticalAlignment(VAlign_Center);
	return MakeFlatButton(Tree, Sized(Tree, Center, FVector2D(Size)), PanelColor);
}

// ---------------------------------------------------------------------------------------------------------------------
// Click relay.

ULobbyClickRelay* ULobbyClickRelay::Bind(UObject* Owner, UButton* Button, TFunction<void()> InAction)
{
	ULobbyClickRelay* Relay = NewObject<ULobbyClickRelay>(Owner);
	Relay->Action = MoveTemp(InAction);
	Button->OnClicked.AddDynamic(Relay, &ULobbyClickRelay::Fire);
	return Relay;
}

void ULobbyClickRelay::Fire()
{
	if (Action)
	{
		Action();
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// The stage.

void ULobbyStageInput::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (!WidgetTree->RootWidget)
	{
		// Invisible, but painted, so the open floor of the screen can be touched.
		UBorder* Surface = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Surface->SetBrushColor(FLinearColor::Transparent);
		WidgetTree->RootWidget = Surface;
	}
	SetVisibility(ESlateVisibility::Visible);
}

FReply ULobbyStageInput::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// One finger turns the hero; a second one, or another mouse button, is ignored.
	if (Pointer.IsSet() || (!InMouseEvent.IsTouchEvent() && InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton))
	{
		return FReply::Unhandled();
	}
	Pointer = InMouseEvent.GetPointerIndex();
	PressPosition = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
	LastPosition = PressPosition;
	PressSeconds = FPlatformTime::Seconds();
	LastMoveSeconds = PressSeconds;
	Velocity = 0.f;
	bDragging = false;
	return FReply::Handled().CaptureMouse(TakeWidget());
}

FReply ULobbyStageInput::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (!Pointer.IsSet() || InMouseEvent.GetPointerIndex() != Pointer.GetValue())
	{
		return FReply::Unhandled();
	}
	const FVector2D Position = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
	bDragging = bDragging || FMath::Abs(Position.X - PressPosition.X) > StageDragThreshold;
	if (bDragging)
	{
		const double Now = FPlatformTime::Seconds();
		const float DeltaX = static_cast<float>(Position.X - LastPosition.X);
		const float Elapsed = static_cast<float>(FMath::Max(Now - LastMoveSeconds, 0.001));
		// Smoothed over the last few moves, so one jittery sample doesn't decide the fling.
		Velocity = FMath::Lerp(Velocity, DeltaX / Elapsed, 0.35f);
		LastPosition = Position;
		LastMoveSeconds = Now;
		OnDrag.Broadcast(DeltaX);
	}
	return FReply::Handled();
}

FReply ULobbyStageInput::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (!Pointer.IsSet() || InMouseEvent.GetPointerIndex() != Pointer.GetValue())
	{
		return FReply::Unhandled();
	}
	const double Now = FPlatformTime::Seconds();
	if (bDragging)
	{
		OnRelease.Broadcast(Now - LastMoveSeconds > StageFlingWindowSeconds ? 0.f : Velocity);
	}
	else if (Now - PressSeconds <= StageMaxTapSeconds)
	{
		OnTap.Broadcast(InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()), InGeometry.GetLocalSize());
	}
	EndPress();
	return FReply::Handled().ReleaseMouseCapture();
}

void ULobbyStageInput::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
	if (Pointer.IsSet() && CaptureLostEvent.PointerIndex == Pointer.GetValue())
	{
		if (bDragging)
		{
			OnRelease.Broadcast(0.f);
		}
		EndPress();
	}
}

void ULobbyStageInput::EndPress()
{
	Pointer.Reset();
	bDragging = false;
	Velocity = 0.f;
}

// ---------------------------------------------------------------------------------------------------------------------
// The emote picker.

void ULobbyEmoteWheel::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	using namespace IronveilUIStyle;

	Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	Canvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	WidgetTree->RootWidget = Canvas;

	// The hub: a ring where the hero was tapped, the fan opening round it.
	UOverlay* HubWidget = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	HubWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
	HubWidget->AddChildToOverlay(MakeImage(WidgetTree, EIronveilUITexture::Ring, FVector2D(40.f), AccentColor.CopyWithNewOpacity(0.9f)));
	UOverlaySlot* DotSlot = HubWidget->AddChildToOverlay(MakeImage(WidgetTree, EIronveilUITexture::SoftDisc, FVector2D(10.f), AccentColor));
	DotSlot->SetHorizontalAlignment(HAlign_Center);
	DotSlot->SetVerticalAlignment(VAlign_Center);
	Hub = HubWidget;
	UCanvasPanelSlot* HubSlot = Canvas->AddChildToCanvas(HubWidget);
	HubSlot->SetAutoSize(true);
	HubSlot->SetAlignment(FVector2D(0.5f));

	static_assert(static_cast<int32>(ELobbyEmote::Count) == 4, "One chip handler per emote.");
	for (int32 Index = 0; Index < static_cast<int32>(ELobbyEmote::Count); ++Index)
	{
		const ELobbyEmote Emote = static_cast<ELobbyEmote>(Index);
		UVerticalBox* Face = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Face->SetVisibility(ESlateVisibility::HitTestInvisible);
		UVerticalBoxSlot* IconSlot = Face->AddChildToVerticalBox(MakeIcon(WidgetTree, LobbyEmotes::GetIcon(Emote), 46.f, TextColor));
		IconSlot->SetHorizontalAlignment(HAlign_Center);
		IconSlot->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f));
		UTextBlock* Name = MakeText(WidgetTree, LobbyEmotes::GetName(Emote), ETextStyle::Caption, MutedTextColor);
		UVerticalBoxSlot* NameSlot = Face->AddChildToVerticalBox(Name);
		NameSlot->SetHorizontalAlignment(HAlign_Center);
		NameSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));

		UButton* Chip = IronveilLobbyStyle::MakeFlatButton(WidgetTree, IronveilLobbyStyle::Sized(WidgetTree, Face, FVector2D(WheelChipSize)), PanelColor, 0.2f);
		// AddDynamic binds by the function's written name, so each chip names its handler.
		switch (Index)
		{
		case 0: Chip->OnClicked.AddDynamic(this, &ThisClass::HandleChip0); break;
		case 1: Chip->OnClicked.AddDynamic(this, &ThisClass::HandleChip1); break;
		case 2: Chip->OnClicked.AddDynamic(this, &ThisClass::HandleChip2); break;
		default: Chip->OnClicked.AddDynamic(this, &ThisClass::HandleChip3); break;
		}
		UCanvasPanelSlot* ChipSlot = Canvas->AddChildToCanvas(Chip);
		ChipSlot->SetAutoSize(true);
		ChipSlot->SetAlignment(FVector2D(0.5f));
		Chips.Add(Chip);
		ChipEmotes.Add(Emote);
	}
	ChipOffsets.SetNumZeroed(Chips.Num());
	SetVisibility(ESlateVisibility::Collapsed);
}

void ULobbyEmoteWheel::Open(const FVector2D& Center, const FVector2D& ParentSize, bool bOnLeft, TFunctionRef<bool(ELobbyEmote)> IsAvailable)
{
	TArray<int32> Shown;
	for (int32 Index = 0; Index < Chips.Num(); ++Index)
	{
		const bool bAvailable = IsAvailable(ChipEmotes[Index]);
		Chips[Index]->SetVisibility(bAvailable ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		if (bAvailable)
		{
			Shown.Add(Index);
		}
	}
	if (Shown.IsEmpty())
	{
		return;
	}

	// The fan, evenly spread; then the whole thing moved inside the screen.
	FBox2D Extent(ForceInit);
	for (int32 Order = 0; Order < Shown.Num(); ++Order)
	{
		const float Alpha = Shown.Num() > 1 ? static_cast<float>(Order) / (Shown.Num() - 1) : 0.5f;
		const float Degrees = FMath::Lerp(FanStartDegrees, FanEndDegrees, Alpha);
		const float Radians = FMath::DegreesToRadians(bOnLeft ? 180.f - Degrees : Degrees);
		const FVector2D Offset(FMath::Cos(Radians) * WheelRadius, FMath::Sin(Radians) * WheelRadius);
		ChipOffsets[Shown[Order]] = Offset;
		Extent += Offset - FVector2D(WheelChipSize * 0.5f);
		Extent += Offset + FVector2D(WheelChipSize * 0.5f);
	}
	const FVector2D Low = FVector2D(WheelScreenMargin) - Extent.Min;
	const FVector2D High = ParentSize - FVector2D(WheelScreenMargin) - Extent.Max;
	const FVector2D Placed(FMath::Clamp(Center.X, Low.X, FMath::Max(Low.X, High.X)), FMath::Clamp(Center.Y, Low.Y, FMath::Max(Low.Y, High.Y)));

	if (UCanvasPanelSlot* HubSlot = Cast<UCanvasPanelSlot>(Hub->Slot))
	{
		HubSlot->SetPosition(Placed);
	}
	for (int32 Index : Shown)
	{
		if (UCanvasPanelSlot* ChipSlot = Cast<UCanvasPanelSlot>(Chips[Index]->Slot))
		{
			ChipSlot->SetPosition(Placed + ChipOffsets[Index]);
		}
	}
	OpenTween.Restart();
	OpenSeconds = 0.f;
	bOpen = true;
	bClosing = false;
	CloseFade = 1.f;
	SetRenderOpacity(1.f);
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	ApplyOpening();
}

void ULobbyEmoteWheel::Close()
{
	if (bOpen && !bClosing)
	{
		bClosing = true;
	}
}

void ULobbyEmoteWheel::NativeTick(const FGeometry& MyGeometry, float InDeltaSeconds)
{
	Super::NativeTick(MyGeometry, InDeltaSeconds);
	if (!bOpen)
	{
		return;
	}
	OpenSeconds += InDeltaSeconds;
	if (!bClosing && OpenSeconds > WheelOpenSeconds)
	{
		bClosing = true;
	}
	if (bClosing)
	{
		CloseFade = FMath::Max(CloseFade - InDeltaSeconds / WheelCloseSeconds, 0.f);
		SetRenderOpacity(CloseFade);
		if (CloseFade <= 0.f)
		{
			bOpen = false;
			bClosing = false;
			SetVisibility(ESlateVisibility::Collapsed);
		}
		return;
	}

	OpenTween.Advance(InDeltaSeconds);
	ApplyOpening();
}

void ULobbyEmoteWheel::ApplyOpening()
{
	// Each chip pops out of the hub a moment after the one before.
	for (int32 Index = 0; Index < Chips.Num(); ++Index)
	{
		const float Local = FMath::Clamp((OpenTween.Elapsed - Index * WheelChipStagger) / OpenTween.Duration, 0.f, 1.f);
		const float Pop = IronveilUIMotion::EaseOutBack(Local);
		UButton* Chip = Chips[Index];
		Chip->SetRenderOpacity(IronveilUIMotion::EaseOutCubic(Local));
		Chip->SetRenderTranslation(-ChipOffsets[Index] * (1.f - Pop) * 0.55f);
		const float Press = Chip->IsPressed() ? 0.94f : 1.f;
		Chip->SetRenderScale(FVector2D(FMath::Lerp(0.55f, 1.f, Pop) * Press));
	}
	Hub->SetRenderScale(FVector2D(1.f + 0.12f * IronveilUIMotion::Pulse(OpenSeconds, 1.2f)));
}

void ULobbyEmoteWheel::Pick(int32 Index)
{
	if (bOpen && !bClosing && ChipEmotes.IsValidIndex(Index))
	{
		OnEmotePicked.Broadcast(ChipEmotes[Index]);
		Close();
	}
}

void ULobbyEmoteWheel::HandleChip0() { Pick(0); }
void ULobbyEmoteWheel::HandleChip1() { Pick(1); }
void ULobbyEmoteWheel::HandleChip2() { Pick(2); }
void ULobbyEmoteWheel::HandleChip3() { Pick(3); }

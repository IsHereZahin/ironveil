#include "UI/DepartureWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Drop/IronveilDeparture.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UI/MapWidgets.h"

#define LOCTEXT_NAMESPACE "IronveilDeparture"

namespace
{
	/** The board, in layout units. It ends well over the tail fins of the transport on its stand. */
	constexpr float DepartureTop = 22.f;
	constexpr float DepartureBoardHeight = 88.f;
	/** At its ends, and to both sides of the rule before the players. */
	constexpr float DepartureGap = 24.f;
	/** Between the words and the clock, which are one sentence. */
	constexpr float DepartureClockGap = 20.f;
	/** Room for the longest each part says, so the board stands still while the words and figures change. */
	constexpr float DepartureWordsWidth = 200.f;
	constexpr float DepartureClockWidth = 115.f;
	constexpr float DeparturePlayersWidth = 92.f;
	constexpr float DeparturePlayersIcon = 26.f;
	constexpr float DeparturePlayersIconGap = 10.f;
	constexpr float DepartureRuleWidth = 1.5f;
	constexpr float DepartureRuleHeight = 56.f;
	const FLinearColor DepartureRuleColor(1.f, 1.f, 1.f, 0.35f);
	/** Two fine lines of a phone's picture: any less is lost over cloud. */
	constexpr float DepartureProgressHeight = 6.f;
	constexpr float DepartureProgressGap = 4.f;
	const FLinearColor DepartureProgressTrack(1.f, 1.f, 1.f, 0.18f);
	/** Under all that stands here, darker than the notes of the drop: its small words and signs lie on white cloud as often as on blue. */
	constexpr float DepartureGround = 0.7f;

	/** This many seconds before the call the board makes way for the seconds alone. */
	constexpr int32 DepartureLastCall = 5;
	constexpr float DepartureStripHeight = 46.f;
	/** Room for "Boarding" and the longest seat, so it stands still while its words change. */
	constexpr float DepartureStripWidth = 296.f;
	/** Between its words and the seat's number, to both sides of a rule of its own. */
	constexpr float DepartureStripGap = 16.f;
	constexpr float DepartureStripRule = 22.f;
	/** So far down that the ring going out from it stops short of the strip. */
	constexpr float DepartureCountTop = 100.f;
	constexpr float DepartureCountSize = 176.f;
	/** The middle of a figure lies this far under the middle of its line. */
	constexpr float DepartureCountLift = 7.f;
	/** Each second comes in this much larger, and its ring goes out this far. */
	constexpr float DepartureCountPop = 1.25f;
	constexpr float DepartureWaveReach = 1.35f;
	constexpr float DepartureWaveOpacity = 0.8f;
	constexpr float DepartureFadeSeconds = 0.2f;

	/** A system button's disc is the match's. The map's is larger: planning the jump is what these seconds are for. */
	constexpr float DepartureButtonDisc = 76.f;
	constexpr float DepartureMapDisc = 112.f;
	/** A thumb's room round each, from the screen's upper edge down: 48 dp across on the smallest phones, 360 dp high. */
	const FVector2D DepartureButtonRoom(144.f, 150.f);
	/** Their middles stand on the line of the board's. */
	constexpr float DepartureButtonMiddle = DepartureTop + DepartureBoardHeight * 0.5f;

	/** As dark as the pre-match screen (UMatchOverlayWidget::UpdateBackdrop), so that nothing jumps as one takes over from the other. */
	constexpr float DepartureCurtainOpacity = 0.9f;
	/** It waits so long for somebody to look at, and no longer. */
	constexpr float DepartureCurtainWaits = 2.f;
	/** A match begins with long frames: one of them counts for no more than this, or it would swallow the whole lift. */
	constexpr float DepartureCurtainStep = 0.05f;

	USizeBox* WithDepartureWidth(UWidgetTree* Tree, UWidget* Child, float Width)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetMinDesiredWidth(Width);
		Box->SetContent(Child);
		return Box;
	}

	USizeBox* WithDepartureHeight(UWidgetTree* Tree, UWidget* Child, float Height)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetHeightOverride(Height);
		Box->SetContent(Child);
		return Box;
	}

	USizeBox* MakeDepartureRule(UWidgetTree* Tree, float Height)
	{
		USizeBox* Rule = WithDepartureHeight(Tree, IronveilUIStyle::MakeFill(Tree, DepartureRuleColor), Height);
		Rule->SetWidthOverride(DepartureRuleWidth);
		return Rule;
	}

	void AddToDepartureRow(UHorizontalBox* Row, UWidget* Part, float GapBefore)
	{
		UHorizontalBoxSlot* PartSlot = Row->AddChildToHorizontalBox(Part);
		PartSlot->SetVerticalAlignment(VAlign_Center);
		PartSlot->SetPadding(FMargin(GapBefore, 0.f, 0.f, 0.f));
	}

	/** Takes a part some way towards shown or gone; one that is gone costs nothing. */
	void FadeDeparturePart(UWidget* Part, float& Share, bool bShown, float DeltaSeconds)
	{
		Share = FMath::FInterpConstantTo(Share, bShown ? 1.f : 0.f, DeltaSeconds, 1.f / DepartureFadeSeconds);
		Part->SetVisibility(Share > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		Part->SetRenderOpacity(Share);
	}
}

void UDepartureButtonWidget::SetupWithRoom(TCHAR Icon, float DiscSize, const FText& Caption)
{
	Setup(Icon, DiscSize);
	UOverlay* Stack = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	UOverlaySlot* DiscSlot = Stack->AddChildToOverlay(WidgetTree->RootWidget);
	DiscSlot->SetHorizontalAlignment(HAlign_Center);
	DiscSlot->SetVerticalAlignment(VAlign_Center);
	// A margin moves what is centred by all of its width, not by half.
	DiscSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 0.5f * DepartureButtonRoom.Y - DepartureButtonMiddle));
	if (Caption.IsEmpty())
	{
		SetBare();
	}
	SetCaption(Caption);
	USizeBox* Room = WithDepartureHeight(WidgetTree, Stack, DepartureButtonRoom.Y);
	Room->SetWidthOverride(DepartureButtonRoom.X);
	// The widget itself takes the touches; nothing inside it does.
	Room->SetVisibility(ESlateVisibility::HitTestInvisible);
	WidgetTree->RootWidget = Room;
}

void UDepartureWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (!WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	// Only the buttons take a finger: everywhere else it still turns the view.
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

void UDepartureWidget::BuildLayout()
{
	using namespace IronveilUIStyle;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;
	Curtain = MakeFill(WidgetTree, BackdropColor);
	AddFullScreen(Root, Curtain);
	SafeCanvas = AddSafeCanvas(WidgetTree, Root);

	UCanvasPanel* Middle = AddMiddleCanvas(WidgetTree, Root);
	const auto AddUnderTop = [Middle](UWidget* Part, float Top)
	{
		AddToCanvas(Middle, Part, FAnchors(0.5f, 0.f), FVector2D(0.5f, 0.f), FVector2D(0.f, Top));
		Part->SetVisibility(ESlateVisibility::Collapsed);
		return Part;
	};
	Board = AddUnderTop(BuildBoard(), DepartureTop);
	Strip = AddUnderTop(BuildStrip(), DepartureTop);
	Count = AddUnderTop(BuildCount(), DepartureCountTop);
}

UWidget* UDepartureWidget::BuildBoard()
{
	using namespace IronveilUIStyle;

	// The place, and what comes next there: up against the clock, which ends that sentence.
	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	PlaceText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading);
	Words->AddChildToVerticalBox(PlaceText)->SetHorizontalAlignment(HAlign_Right);
	NextText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	Words->AddChildToVerticalBox(NextText)->SetHorizontalAlignment(HAlign_Right);

	ClockText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Number);

	UHorizontalBox* Players = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToDepartureRow(Players, MakeHudIcon(WidgetTree, IronveilIcons::Group, DeparturePlayersIcon), 0.f);
	PlayersText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Label);
	AddToDepartureRow(Players, WithDepartureWidth(WidgetTree, PlayersText, DeparturePlayersWidth), DeparturePlayersIconGap);

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToDepartureRow(Row, WithDepartureWidth(WidgetTree, Words, DepartureWordsWidth), DepartureGap);
	AddToDepartureRow(Row, WithDepartureWidth(WidgetTree, ClockText, DepartureClockWidth), DepartureClockGap);
	AddToDepartureRow(Row, MakeDepartureRule(WidgetTree, DepartureRuleHeight), DepartureGap);
	AddToDepartureRow(Row, Players, DepartureGap);

	UBorder* Ground = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Ground->SetBrush(MakeCutPlateBrush(DepartureGround));
	Ground->SetPadding(FMargin(0.f, 0.f, DepartureGap, DepartureProgressHeight));
	Ground->SetVerticalAlignment(VAlign_Center);
	Ground->SetContent(Row);

	UOverlay* Stack = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	const auto AddLayer = [Stack](UWidget* Layer, EVerticalAlignment Across, float FromSides)
	{
		UOverlaySlot* LayerSlot = Stack->AddChildToOverlay(Layer);
		LayerSlot->SetHorizontalAlignment(HAlign_Fill);
		LayerSlot->SetVerticalAlignment(Across);
		LayerSlot->SetPadding(FMargin(FromSides, 0.f));
	};
	AddLayer(Ground, VAlign_Fill, 0.f);
	// As long as the plate's lower edge between its cut corners.
	AddLayer(BuildProgress(), VAlign_Bottom, IronveilPlateArt::CutCorner);
	return WithDepartureHeight(WidgetTree, Stack, DepartureBoardHeight);
}

UWidget* UDepartureWidget::BuildProgress()
{
	using namespace IronveilUIStyle;

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	// As long as the time it stands for.
	const auto AddStretch = [this, Row](double Lasts, float GapBefore)
	{
		UProgressBar* Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
		StyleProgressBar(Bar, DepartureProgressTrack);
		Bar->SetFillColorAndOpacity(AccentColor);
		UHorizontalBoxSlot* BarSlot = Row->AddChildToHorizontalBox(Bar);
		FSlateChildSize Width(ESlateSizeRule::Fill);
		Width.Value = static_cast<float>(Lasts);
		BarSlot->SetSize(Width);
		BarSlot->SetPadding(FMargin(GapBefore, 0.f, 0.f, 0.f));
		return Bar;
	};
	LandingBar = AddStretch(IronveilDeparture::TouchesDown, 0.f);
	CallBar = AddStretch(IronveilDeparture::BoardingFrom - IronveilDeparture::TouchesDown, DepartureProgressGap);
	return WithDepartureHeight(WidgetTree, Row, DepartureProgressHeight);
}

UWidget* UDepartureWidget::BuildStrip()
{
	using namespace IronveilUIStyle;

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	StripText = MakeHudText(WidgetTree, LOCTEXT("BoardingIn", "Boarding in"), ETextStyle::Heading);
	AddToDepartureRow(Row, StripText, 0.f);
	UHorizontalBox* Own = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToDepartureRow(Own, MakeDepartureRule(WidgetTree, DepartureStripRule), DepartureStripGap);
	SeatText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Heading, AccentColor);
	AddToDepartureRow(Own, SeatText, DepartureStripGap);
	Own->SetVisibility(ESlateVisibility::Collapsed);
	AddToDepartureRow(Row, Own, 0.f);
	SeatPart = Own;

	UBorder* Ground = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Ground->SetBrush(MakeCutPlateBrush(DepartureGround));
	Ground->SetPadding(FMargin(DepartureGap, 0.f));
	Ground->SetHorizontalAlignment(HAlign_Center);
	Ground->SetVerticalAlignment(VAlign_Center);
	Ground->SetContent(Row);
	USizeBox* Box = WithDepartureHeight(WidgetTree, Ground, DepartureStripHeight);
	Box->SetMinDesiredWidth(DepartureStripWidth);
	return Box;
}

UWidget* UDepartureWidget::BuildCount()
{
	using namespace IronveilUIStyle;

	UOverlay* Stack = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	const auto AddCentred = [Stack](UWidget* Part)
	{
		UOverlaySlot* PartSlot = Stack->AddChildToOverlay(Part);
		PartSlot->SetHorizontalAlignment(HAlign_Center);
		PartSlot->SetVerticalAlignment(VAlign_Center);
	};
	// A round plate, as the touch buttons are round, and the ring that goes out from under it with every second: amber, as everywhere when hardly any time is left.
	const FVector2D Size(DepartureCountSize);
	CountWave = MakeImage(WidgetTree, EIronveilUITexture::RoundLine, Size, CriticalColor);
	AddCentred(CountWave);
	AddCentred(MakeImage(WidgetTree, EIronveilUITexture::SoftDisc, Size, BackdropColor.CopyWithNewOpacity(DepartureGround)));
	AddCentred(MakeImage(WidgetTree, EIronveilUITexture::RoundLine, Size, CriticalColor));
	CountText = MakeHudText(WidgetTree, FText::GetEmpty(), ETextStyle::Hero);
	CountText->SetRenderTranslation(FVector2D(0.f, -DepartureCountLift));
	AddCentred(CountText);
	USizeBox* Box = WithDepartureHeight(WidgetTree, Stack, DepartureCountSize);
	Box->SetWidthOverride(DepartureCountSize);
	return Box;
}

void UDepartureWidget::AddButtons(bool bWithMap)
{
	// The map in the corner where the minimap stands from the flight on, and the menu, which holds the settings, where it is in
	// the match: beside the minimap, or without one in the corner itself.
	const FVector2D BesideMap = IronveilTouchControls::GetSystemButtonPosition(0);
	if (bWithMap)
	{
		AddButton(IronveilIcons::Map, DepartureMapDisc, LOCTEXT("MapButton", "Map"), FVector2D(-UMapHUDWidget::MinimapOffset.X - UMapHUDWidget::MinimapSize * 0.5f, BesideMap.Y), OnMapRequested);
	}
	AddButton(IronveilIcons::Pause, DepartureButtonDisc, FText::GetEmpty(), bWithMap ? BesideMap : FVector2D(-DepartureButtonRoom.X * 0.5, BesideMap.Y), OnMenuRequested);
}

void UDepartureWidget::AddButton(TCHAR Icon, float DiscSize, const FText& Caption, const FVector2D& Middle, TFunction<void()>& Request)
{
	UDepartureButtonWidget* Button = WidgetTree->ConstructWidget<UDepartureButtonWidget>(UDepartureButtonWidget::StaticClass());
	Button->SetupWithRoom(Icon, DiscSize, Caption);
	Button->OnPressChanged = [&Request](bool bPressed)
	{
		if (bPressed && Request)
		{
			Request();
		}
	};
	Button->SetShown(false, /*bAtOnce*/ true);
	IronveilUIStyle::AddToCanvas(SafeCanvas, Button, FAnchors(1.f, 0.f), FVector2D(0.5f, 0.f), Middle - FVector2D(0.f, DepartureButtonMiddle));
	Buttons.Add(Button);
}

void UDepartureWidget::SetPlace(const FText& Name)
{
	PlaceText->SetText(Name);
}

void UDepartureWidget::SetPlayers(int32 Here, int32 Expected)
{
	IronveilUIStyle::SetTextIfNew(PlayersText, FText::Format(LOCTEXT("PlayersHere", "{0} of {1}"), Here, Expected));
}

void UDepartureWidget::Refresh(const FDepartureScreenView& View, float DeltaSeconds)
{
	if (View.Phase != ShownPhase)
	{
		ShownPhase = View.Phase;
		StripText->SetText(View.Phase == EIronveilDeparturePhase::Boarding ? LOCTEXT("Boarding", "Boarding") : LOCTEXT("BoardingIn", "Boarding in"));
	}
	if (View.Seconds.IsSet())
	{
		UpdateWait(View.Seconds.GetValue());
	}
	bLastCall = View.Phase == EIronveilDeparturePhase::Waiting && bShownLanded && ShownLeft <= DepartureLastCall;
	// Before the call only the word of the server can be here already, ahead of this machine's clock.
	ShowSeat(View.Phase == EIronveilDeparturePhase::Boarding ? View.SeatNumber : 0);
	LiftCurtain(View, DeltaSeconds);
	ShowParts(View, DeltaSeconds);
	Beat(DeltaSeconds);

	const bool bAway = View.bBeforeMatch || View.bCovered;
	if (bAway)
	{
		for (UTouchButtonWidget* Button : Buttons)
		{
			Button->Release();
		}
	}
	SetVisibility(bAway ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
}

bool UDepartureWidget::IsOver() const
{
	return ShownPhase == EIronveilDeparturePhase::None && CurtainLift.IsFinished();
}

void UDepartureWidget::LiftCurtain(const FDepartureScreenView& View, float DeltaSeconds)
{
	if (View.bBeforeMatch)
	{
		CurtainLift.Restart();
		CurtainWaited = 0.f;
	}
	else if (View.bNobodyThere && CurtainWaited < DepartureCurtainWaits)
	{
		CurtainWaited += DeltaSeconds;
	}
	else
	{
		CurtainLift.Advance(FMath::Min(DeltaSeconds, DepartureCurtainStep));
	}
	Curtain->SetVisibility(CurtainLift.IsFinished() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	Curtain->SetRenderOpacity(DepartureCurtainOpacity * (1.f - IronveilUIMotion::EaseInOutSine(CurtainLift.Alpha())));
}

void UDepartureWidget::UpdateWait(double Seconds)
{
	const bool bLanded = Seconds >= IronveilDeparture::TouchesDown;
	const int32 Left = FMath::Max(FMath::CeilToInt32((bLanded ? IronveilDeparture::BoardingFrom : IronveilDeparture::TouchesDown) - Seconds), 0);
	if (Left == ShownLeft && bLanded == bShownLanded)
	{
		return;
	}
	ShownLeft = Left;
	bShownLanded = bLanded;
	const FText Clock = IronveilUIStyle::FormatClock(Left);
	NextText->SetText(bLanded ? LOCTEXT("BoardingIn", "Boarding in") : LOCTEXT("LandsIn", "Transport lands in"));
	ClockText->SetText(Clock);
	WaitLine = FText::Format(bLanded ? LOCTEXT("BoardingInLine", "Boarding in {0}") : LOCTEXT("LandsInLine", "Transport lands in {0}"), Clock);
	LandingBar->SetPercent(static_cast<float>(Seconds / IronveilDeparture::TouchesDown));
	CallBar->SetPercent(static_cast<float>((Seconds - IronveilDeparture::TouchesDown) / (IronveilDeparture::BoardingFrom - IronveilDeparture::TouchesDown)));
	if (Left > 0)
	{
		CountText->SetText(FText::AsNumber(Left));
		CountBeat.Restart();
	}
}

void UDepartureWidget::ShowSeat(int32 Number)
{
	if (Number == ShownSeat)
	{
		return;
	}
	ShownSeat = Number;
	SeatText->SetText(FText::Format(LOCTEXT("OwnSeat", "Seat {0}"), Number));
	SeatPart->SetVisibility(Number > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UDepartureWidget::ShowParts(const FDepartureScreenView& View, float DeltaSeconds)
{
	// Coming in after the pre-match screen has gone, not from under it.
	const bool bWaiting = View.Phase == EIronveilDeparturePhase::Waiting && !View.bBeforeMatch;
	// The server's clock can come a moment after the match: without it the board would have nothing to say.
	const bool bBoard = bWaiting && View.Seconds.IsSet() && !bLastCall;
	// With the ramp shut everybody is aboard, and the pictures of the take-off need no words.
	const bool bBoarding = View.Phase == EIronveilDeparturePhase::Boarding && View.Seconds.IsSet() && View.Seconds.GetValue() < IronveilDeparture::RampShut;
	FadeDeparturePart(Board, BoardShare, bBoard, DeltaSeconds);
	FadeDeparturePart(Strip, StripShare, bLastCall || bBoarding, DeltaSeconds);
	FadeDeparturePart(Count, CountShare, bLastCall, DeltaSeconds);
	for (UTouchButtonWidget* Button : Buttons)
	{
		Button->SetShown(bWaiting);
	}
}

void UDepartureWidget::Beat(float DeltaSeconds)
{
	if (CountShare <= 0.f || CountBeat.IsFinished())
	{
		return;
	}
	CountBeat.Advance(DeltaSeconds);
	const float Alpha = CountBeat.Alpha();
	const float Settled = IronveilUIMotion::EaseOutCubic(Alpha);
	CountText->SetRenderScale(FVector2D(FMath::Lerp(DepartureCountPop, 1.f, Settled)));
	CountText->SetRenderOpacity(FMath::Min(Alpha * 4.f, 1.f));
	CountWave->SetRenderScale(FVector2D(FMath::Lerp(1.f, DepartureWaveReach, Settled)));
	CountWave->SetRenderOpacity(DepartureWaveOpacity * (1.f - Alpha));
}

#undef LOCTEXT_NAMESPACE

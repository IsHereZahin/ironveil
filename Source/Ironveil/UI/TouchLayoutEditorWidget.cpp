#include "UI/TouchLayoutEditorWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "GameFramework/PlayerController.h"
#include "UI/IronveilUIStyle.h"
#include "UI/TouchHUDWidget.h"

#define LOCTEXT_NAMESPACE "IronveilTouchLayoutEditor"

namespace IronveilLayoutEditorDetail
{
	/** Over the HUD, the menus and every dialog. */
	constexpr int32 LayerOrder = 500;
	constexpr int32 SpotCount = static_cast<int32>(EIronveilTouchSpot::Count);
	/** The title and buttons stay above the controls, so one dragged under them can never bury Done. */
	constexpr int32 WordsLayer = 10;
	/** Two controls may touch; further in than this and a finger hits the wrong one. */
	constexpr float OverlapSlack = 6.f;
	constexpr float ActionWidth = 170.f;
	/** How long Reset waits for its second tap. */
	constexpr float ResetConfirmSeconds = 3.f;
}

UTouchLayoutEditorWidget* UTouchLayoutEditorWidget::Open(APlayerController* Player, bool bWithLeftFire)
{
	UTouchLayoutEditorWidget* Editor = Player ? CreateWidget<UTouchLayoutEditorWidget>(Player) : nullptr;
	if (Editor)
	{
		Editor->Controls[static_cast<int32>(EIronveilTouchSpot::LeftFire)]->SetShown(bWithLeftFire);
		Editor->ShowOverlaps();
		Editor->AddToViewport(IronveilLayoutEditorDetail::LayerOrder);
		Editor->SetKeyboardFocus();
	}
	return Editor;
}

void UTouchLayoutEditorWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	SetIsFocusable(true);
	BuildLayout();
	ResetButton->OnClicked.AddDynamic(this, &ThisClass::HandleResetClicked);
	DoneButton->OnClicked.AddDynamic(this, &ThisClass::HandleDoneClicked);
	ShowSpots();
}

void UTouchLayoutEditorWidget::BuildLayout()
{
	using namespace IronveilUIStyle;
	using namespace IronveilLayoutEditorDetail;

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
	WidgetTree->RootWidget = Root;
	// Nothing shows through: the lobby's own words and buttons behind the controls read as part of the layout.
	UBorder* Ground = MakeFill(WidgetTree, BackdropColor.CopyWithNewOpacity(1.f));
	AddFullScreen(Root, Ground);
	Ground->SetVisibility(ESlateVisibility::Visible);
	Area = AddSafeCanvas(WidgetTree, Root);
	IronveilTouchControls::AddFixedOutlines(WidgetTree, Area);

	WantedAnchors.SetNum(SpotCount);
	ShownAnchors.SetNum(SpotCount);
	for (int32 Index = 0; Index < SpotCount; ++Index)
	{
		AddControl(static_cast<EIronveilTouchSpot>(Index));
	}

	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	const auto AddLine = [Words](UWidget* Child, float TopPadding)
	{
		UVerticalBoxSlot* LineSlot = Words->AddChildToVerticalBox(Child);
		LineSlot->SetHorizontalAlignment(HAlign_Center);
		LineSlot->SetPadding(FMargin(0.f, TopPadding, 0.f, 0.f));
	};
	AddLine(MakeText(WidgetTree, LOCTEXT("LayoutTitle", "Control Layout"), ETextStyle::Title), 0.f);
	HintText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	AddLine(HintText, 6.f);
	UHorizontalBox* Actions = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ResetButton = MakeButton(WidgetTree, LOCTEXT("LayoutReset", "Reset"), EButtonStyle::Secondary, 0, ActionWidth);
	Actions->AddChildToHorizontalBox(ResetButton)->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));
	DoneButton = MakeButton(WidgetTree, LOCTEXT("LayoutDone", "Done"), EButtonStyle::Primary, 0, ActionWidth);
	Actions->AddChildToHorizontalBox(DoneButton);
	AddLine(Actions, 26.f);
	AddToCanvas(Area, Words, FAnchors(0.5f, 0.36f), FVector2D(0.5f), FVector2D::ZeroVector)->SetZOrder(WordsLayer);
}

void UTouchLayoutEditorWidget::AddControl(EIronveilTouchSpot Spot)
{
	const IronveilTouchControls::FSpot Info = IronveilTouchControls::GetSpot(Spot);
	UTouchButtonWidget* Control = WidgetTree->ConstructWidget<UTouchButtonWidget>(UTouchButtonWidget::StaticClass());
	Control->Setup(Info.Icon, Info.Diameter);
	if (Info.Icon == 0)
	{
		Control->SetLabel(LOCTEXT("LayoutStick", "Move"));
	}
	Control->SetPrimary(Spot == EIronveilTouchSpot::Fire);
	Control->OnDragged = [this, Spot](const FVector2D& Delta) { Drag(Spot, Delta); };
	Control->OnPressChanged = [this, Spot](bool bPressed)
	{
		if (!bPressed)
		{
			Drop(Spot);
		}
	};
	IronveilUIStyle::AddToCanvas(Area, Control, FAnchors(Info.Anchor.X, Info.Anchor.Y), FVector2D(0.5f), FVector2D::ZeroVector);
	Controls.Add(Control);
}

void UTouchLayoutEditorWidget::ShowSpots()
{
	const FIronveilInterfaceChoices& Settings = UIronveilInterfaceSettings::Get();
	for (int32 Index = 0; Index < Controls.Num(); ++Index)
	{
		const EIronveilTouchSpot Spot = static_cast<EIronveilTouchSpot>(Index);
		const FVector2D Anchor = IronveilTouchControls::GetSpotAnchor(Settings, Spot);
		WantedAnchors[Index] = Anchor;
		ShownAnchors[Index] = Anchor;
		Controls[Index]->SetSizeFactor(Settings.ControlSize);
		Controls[Index]->SetRenderOpacity(Settings.ControlOpacity);
		if (UCanvasPanelSlot* ControlSlot = Cast<UCanvasPanelSlot>(Controls[Index]->Slot))
		{
			ControlSlot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
		}
	}
	ShowOverlaps();
}

void UTouchLayoutEditorWidget::Drag(EIronveilTouchSpot Spot, const FVector2D& Delta)
{
	const int32 Index = static_cast<int32>(Spot);
	const FGeometry& Geometry = Area->GetCachedGeometry();
	const FVector2D AreaSize = Geometry.GetLocalSize();
	const float Scale = Geometry.GetAccumulatedLayoutTransform().GetScale();
	if (AreaSize.X <= 0.0 || AreaSize.Y <= 0.0 || Scale <= 0.f)
	{
		return;
	}
	WantedAnchors[Index] += Delta / Scale / AreaSize;
	// The whole disc stays on the screen.
	const double Radius = 0.5 * IronveilTouchControls::GetSpot(Spot).Diameter * UIronveilInterfaceSettings::Get().ControlSize;
	const FVector2D Edge(FMath::Min(Radius / AreaSize.X, 0.5), FMath::Min(Radius / AreaSize.Y, 0.5));
	const FVector2D Anchor(FMath::Clamp(WantedAnchors[Index].X, Edge.X, 1.0 - Edge.X), FMath::Clamp(WantedAnchors[Index].Y, Edge.Y, 1.0 - Edge.Y));
	ShownAnchors[Index] = Anchor;
	if (UCanvasPanelSlot* ControlSlot = Cast<UCanvasPanelSlot>(Controls[Index]->Slot))
	{
		ControlSlot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
	}
	ShowOverlaps();
}

void UTouchLayoutEditorWidget::Drop(EIronveilTouchSpot Spot)
{
	const int32 Index = static_cast<int32>(Spot);
	WantedAnchors[Index] = ShownAnchors[Index];
	FIronveilInterfaceChoices Settings = UIronveilInterfaceSettings::Get();
	if (ShownAnchors[Index].Equals(IronveilTouchControls::GetSpotAnchor(Settings, Spot)))
	{
		return;
	}
	Settings.ControlSpots.Add(static_cast<uint8>(Spot), ShownAnchors[Index]);
	UIronveilInterfaceSettings::Set(Settings, GetWorld());
}

void UTouchLayoutEditorWidget::ShowOverlaps()
{
	using namespace IronveilLayoutEditorDetail;

	const FVector2D AreaSize = Area->GetCachedGeometry().GetLocalSize();
	TArray<bool> Marked;
	Marked.SetNumZeroed(Controls.Num());
	bool bAny = false;
	if (AreaSize.X > 0.0)
	{
		const float Size = UIronveilInterfaceSettings::Get().ControlSize;
		const auto GetRadius = [Size](int32 Index) { return 0.5f * Size * IronveilTouchControls::GetSpot(static_cast<EIronveilTouchSpot>(Index)).Diameter; };
		for (int32 A = 0; A < Controls.Num(); ++A)
		{
			for (int32 B = A + 1; B < Controls.Num(); ++B)
			{
				const double Apart = ((ShownAnchors[A] - ShownAnchors[B]) * AreaSize).Size();
				if (Controls[A]->IsVisible() && Controls[B]->IsVisible() && Apart < GetRadius(A) + GetRadius(B) - OverlapSlack)
				{
					Marked[A] = true;
					Marked[B] = true;
					bAny = true;
				}
			}
		}
	}
	for (int32 Index = 0; Index < Controls.Num(); ++Index)
	{
		Controls[Index]->SetWarning(Marked[Index]);
	}
	IronveilUIStyle::SetTextIfNew(HintText, bAny ? LOCTEXT("LayoutOverlap", "The marked controls stand on each other.")
		: LOCTEXT("LayoutHint", "Drag each control to where your thumbs rest."));
	IronveilUIStyle::SetColorIfNew(HintText, bAny ? IronveilUIStyle::CriticalColor : IronveilUIStyle::MutedTextColor);
}

void UTouchLayoutEditorWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	IronveilUIStyle::UpdatePressFeedback(ResetButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(DoneButton, InDeltaTime);
	if (ResetConfirmLeft > 0.f && (ResetConfirmLeft -= InDeltaTime) <= 0.f)
	{
		ForgetResetConfirm();
	}
	// The area's size, which the check needs, is only known once the screen has been laid out.
	ShowOverlaps();
}

FReply UTouchLayoutEditorWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape || InKeyEvent.GetKey() == EKeys::Android_Back)
	{
		Close();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

FReply UTouchLayoutEditorWidget::NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	return FReply::Handled();
}

FReply UTouchLayoutEditorWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return FReply::Handled();
}

void UTouchLayoutEditorWidget::ForgetResetConfirm()
{
	ResetConfirmLeft = 0.f;
	IronveilUIStyle::SetButtonLabel(ResetButton, LOCTEXT("LayoutReset", "Reset"));
}

void UTouchLayoutEditorWidget::HandleResetClicked()
{
	// A whole layout is gone with it, so it is asked for twice, as in the settings.
	if (ResetConfirmLeft <= 0.f)
	{
		ResetConfirmLeft = IronveilLayoutEditorDetail::ResetConfirmSeconds;
		IronveilUIStyle::SetButtonLabel(ResetButton, LOCTEXT("LayoutResetConfirm", "Confirm reset"));
		return;
	}
	ForgetResetConfirm();
	FIronveilInterfaceChoices Settings = UIronveilInterfaceSettings::Get();
	Settings.ControlSpots.Reset();
	UIronveilInterfaceSettings::Set(Settings, GetWorld());
	ShowSpots();
}

void UTouchLayoutEditorWidget::HandleDoneClicked()
{
	Close();
}

void UTouchLayoutEditorWidget::Close()
{
	UIronveilInterfaceSettings::Save();
	RemoveFromParent();
	OnClosed.ExecuteIfBound();
}

#undef LOCTEXT_NAMESPACE

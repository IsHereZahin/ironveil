#include "UI/TouchLayoutEditorWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/IronveilSettings.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "UI/IronveilUIStyle.h"
#include "World/IronveilMapInfo.h"

#define LOCTEXT_NAMESPACE "IronveilTouchLayoutEditor"

namespace IronveilLayoutEditorDetail
{
	/** Over the HUD, the menus and every dialog. */
	constexpr int32 LayerOrder = 500;
	constexpr int32 SpotCount = static_cast<int32>(EIronveilTouchSpot::Count);
	/** The title and buttons stay above the controls on a plate of their own, so one dragged under them can never bury Done or run into the words. */
	constexpr int32 WordsLayer = 10;
	constexpr float WordsPlateOpacity = 0.92f;
	const FMargin WordsPlatePadding(32.f, 18.f, 32.f, 28.f);
	/** Down the screen, of its height: over all of the thumbs' controls at their largest. */
	constexpr float WordsAnchor = 0.3f;
	/** Two controls may touch; further in than this and a finger hits the wrong one. */
	constexpr float OverlapSlack = 6.f;
	constexpr float ActionWidth = 170.f;
	/** What goes with another control, against those that can be moved. */
	constexpr float FollowerOpacity = 0.4f;

	/** The map being played, or in the lobby the first one offered: the minimap's own ground, so its box reads as the minimap. */
	UTexture2D* FindMapPicture(const UWorld* World)
	{
		if (const AIronveilMapInfo* Info = AIronveilMapInfo::Find(World))
		{
			return Info->MapTexture;
		}
		const TArray<FIronveilPlayableMap>& Maps = GetDefault<UIronveilSettings>()->PlayableMaps;
		return Maps.IsEmpty() ? nullptr : Cast<UTexture2D>(Maps[0].Picture.TryLoad());
	}
}

UTouchLayoutEditorWidget* UTouchLayoutEditorWidget::Open(APlayerController* Player, bool bWithLeftFire)
{
	UTouchLayoutEditorWidget* Editor = Player ? CreateWidget<UTouchLayoutEditorWidget>(Player) : nullptr;
	if (Editor)
	{
		Editor->Controls[static_cast<int32>(EIronveilTouchSpot::LeftFire)]->SetShown(bWithLeftFire, /*bAtOnce*/ true);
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
	Weapons = IronveilTouchControls::AddFixedOutlines(WidgetTree, Area, FindMapPicture(GetWorld()));

	WantedAnchors.SetNum(SpotCount);
	ShownAnchors.SetNum(SpotCount);
	NextThrow = WidgetTree->ConstructWidget<UTouchButtonWidget>(UTouchButtonWidget::StaticClass());
	NextThrow->Setup(IronveilIcons::Grenade, IronveilTouchControls::NextThrowDiameter);
	NextThrow->SetLayerOpacity(FollowerOpacity);
	NextThrow->SetVisibility(ESlateVisibility::HitTestInvisible);
	AddToCanvas(Area, NextThrow, FAnchors(0.5f), FVector2D(0.5f), FVector2D::ZeroVector);
	for (int32 Index = 0; Index < SpotCount; ++Index)
	{
		AddControl(static_cast<EIronveilTouchSpot>(Index));
	}

	UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	const auto AddLine = [Words](UWidget* Child, float TopPadding, float BottomPadding = 0.f)
	{
		UVerticalBoxSlot* LineSlot = Words->AddChildToVerticalBox(Child);
		LineSlot->SetHorizontalAlignment(HAlign_Center);
		LineSlot->SetPadding(FMargin(0.f, TopPadding, 0.f, BottomPadding));
	};
	AddLine(MakeText(WidgetTree, LOCTEXT("LayoutTitle", "Button Layout"), ETextStyle::Title), 0.f);
	HintText = MakeText(WidgetTree, FText::GetEmpty(), ETextStyle::Label, MutedTextColor);
	HintText->SetJustification(ETextJustify::Center);
	AddLine(HintText, 6.f);
	UHorizontalBox* Actions = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ResetButton = MakeButton(WidgetTree, LOCTEXT("LayoutReset", "Reset"), EButtonStyle::Secondary, 0, ActionWidth, StackedButtonReach);
	Actions->AddChildToHorizontalBox(ResetButton)->SetPadding(FMargin(0.f, 0.f, StackedButtonGap, 0.f));
	DoneButton = MakeButton(WidgetTree, LOCTEXT("LayoutDone", "Done"), EButtonStyle::Primary, 0, ActionWidth, StackedButtonReach);
	Actions->AddChildToHorizontalBox(DoneButton);
	SetButtonHeight(ResetButton, StackedButtonHeight);
	SetButtonHeight(DoneButton, StackedButtonHeight);
	// What a finger has of the two reaches over the words above them, and down to the plate's edge.
	AddLine(Actions, 22.f - StackedButtonReach, -StackedButtonReach);
	UWidget* Plate = MakeStrip(WidgetTree, Words, WordsPlatePadding, WordsPlateOpacity);
	AddToCanvas(Area, Plate, FAnchors(0.5f, WordsAnchor), FVector2D(0.5f), FVector2D::ZeroVector)->SetZOrder(WordsLayer);
}

void UTouchLayoutEditorWidget::AddControl(EIronveilTouchSpot Spot)
{
	const IronveilTouchControls::FSpot Info = IronveilTouchControls::GetSpot(Spot);
	UTouchButtonWidget* Control = WidgetTree->ConstructWidget<UTouchButtonWidget>(UTouchButtonWidget::StaticClass());
	// Zoom shows the magnification in a match, not a pictogram, so it does here.
	const bool bZoom = Spot == EIronveilTouchSpot::Zoom;
	Control->Setup(bZoom ? 0 : Info.Icon, Info.Diameter);
	if (bZoom)
	{
		Control->SetLabel(FText::Format(LOCTEXT("LayoutZoom", "{0}×"), 4));
	}
	else if (Info.Icon == 0)
	{
		Control->ShowAsStick();
	}
	Control->OnDragged = [this, Spot](const FVector2D& Delta) { Drag(Spot, Delta); };
	Control->OnPressChanged = [this, Spot](bool bPressed)
	{
		if (bPressed)
		{
			Choose(Spot);
		}
		else
		{
			Drop(Spot);
		}
	};
	IronveilUIStyle::AddToCanvas(Area, Control, FAnchors(Info.Anchor.X, Info.Anchor.Y), FVector2D(0.5f), FVector2D::ZeroVector);
	Control->SetCaption(IronveilTouchControls::GetSpotName(Spot));
	Controls.Add(Control);
}

bool UTouchLayoutEditorWidget::DoesPickUpCarryZoom() const
{
	return Places.GetAnchor(EIronveilTouchSpot::Zoom).Equals(Places.GetAnchor(EIronveilTouchSpot::PickUp));
}

void UTouchLayoutEditorWidget::ShowSpots()
{
	const FIronveilInterfaceChoices& Settings = UIronveilInterfaceSettings::Get();
	LaidOutSize = IronveilTouchControls::GetAreaSize(Area);
	ShownRevision = UIronveilInterfaceSettings::GetRevision();
	Places = IronveilTouchControls::FPlaces(Settings, LaidOutSize);
	for (int32 Index = 0; Index < Controls.Num(); ++Index)
	{
		const EIronveilTouchSpot Spot = static_cast<EIronveilTouchSpot>(Index);
		const FVector2D& Anchor = Places.GetAnchor(Spot);
		WantedAnchors[Index] = Anchor;
		ShownAnchors[Index] = Anchor;
		Controls[Index]->SetSizeFactor(Settings.ControlSize);
		Controls[Index]->SetTouchRadius(Places.GetTouchRadius(Spot));
		Controls[Index]->SetLayerOpacity(Settings.ControlOpacity);
		if (UCanvasPanelSlot* ControlSlot = Cast<UCanvasPanelSlot>(Controls[Index]->Slot))
		{
			ControlSlot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
		}
	}
	IronveilTouchControls::PlaceNextThrow(*NextThrow, Places, Places.GetAnchor(EIronveilTouchSpot::Grenade));
	if (UCanvasPanelSlot* WeaponsSlot = Cast<UCanvasPanelSlot>(Weapons->Slot))
	{
		WeaponsSlot->SetPosition(FVector2D(IronveilTouchControls::GetWeaponBarLeft(Places), WeaponsSlot->GetPosition().Y));
	}
	Controls[static_cast<int32>(EIronveilTouchSpot::Zoom)]->SetShown(!DoesPickUpCarryZoom(), /*bAtOnce*/ true);
	Controls[static_cast<int32>(EIronveilTouchSpot::PickUp)]->SetCaption(DoesPickUpCarryZoom()
		? LOCTEXT("LayoutPickUpAndZoom", "Take, open, zoom") : IronveilTouchControls::GetSpotName(EIronveilTouchSpot::PickUp));
	NameBoxes.Reset();
	NameBoxes.SetNum(Controls.Num());
	for (int32 Index = 0; Index < Controls.Num(); ++Index)
	{
		PlaceName(static_cast<EIronveilTouchSpot>(Index));
	}
	ShowOverlaps();
}

void UTouchLayoutEditorWidget::Choose(EIronveilTouchSpot Spot)
{
	for (int32 Index = 0; Index < Controls.Num(); ++Index)
	{
		Controls[Index]->SetToggled(Index == static_cast<int32>(Spot));
	}
}

FBox2D UTouchLayoutEditorWidget::GetNameBox(int32 Index, UTouchButtonWidget::ECaptionPlace Place) const
{
	return Controls[Index]->GetCaptionBox(Place).ShiftBy(ShownAnchors[Index] * LaidOutSize);
}

bool UTouchLayoutEditorWidget::IsFreeForName(int32 Index, const FBox2D& Name) const
{
	if (Name.Min.X < 0.0 || Name.Min.Y < 0.0 || Name.Max.X > LaidOutSize.X || Name.Max.Y > LaidOutSize.Y)
	{
		return false;
	}
	const double Size = UIronveilInterfaceSettings::Get().ControlSize;
	for (int32 Other = 0; Other < Controls.Num(); ++Other)
	{
		const double Radius = 0.5 * Size * IronveilTouchControls::GetSpot(static_cast<EIronveilTouchSpot>(Other)).Diameter;
		if (Other == Index || !Controls[Other]->IsWanted())
		{
			continue;
		}
		if (Name.ComputeSquaredDistanceToPoint(ShownAnchors[Other] * LaidOutSize) < FMath::Square(Radius) || (NameBoxes[Other].IsSet() && Name.Intersect(NameBoxes[Other].GetValue())))
		{
			return false;
		}
	}
	return true;
}

void UTouchLayoutEditorWidget::PlaceName(EIronveilTouchSpot Spot)
{
	using EPlace = UTouchButtonWidget::ECaptionPlace;
	const int32 Index = static_cast<int32>(Spot);
	if (LaidOutSize.IsZero())
	{
		// Before the first layout nothing can be told of what is in the way.
		return;
	}
	const bool bOnLeft = ShownAnchors[Index].X < 0.5;
	const EPlace Inward = bOnLeft ? EPlace::Right : EPlace::Left;
	const EPlace Outward = bOnLeft ? EPlace::Left : EPlace::Right;
	// With no place free it runs over a neighbour under its control, but never off the screen.
	EPlace Found = GetNameBox(Index, EPlace::Below).Max.Y <= LaidOutSize.Y ? EPlace::Below : Inward;
	for (const EPlace Place : { EPlace::Below, Outward, Inward })
	{
		if (IsFreeForName(Index, GetNameBox(Index, Place)))
		{
			Found = Place;
			break;
		}
	}
	Controls[Index]->SetCaptionPlace(Found);
	NameBoxes[Index] = GetNameBox(Index, Found);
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
	if (Spot == EIronveilTouchSpot::Grenade)
	{
		IronveilTouchControls::PlaceNextThrow(*NextThrow, Places, Anchor);
	}
	PlaceName(Spot);
	ShowOverlaps();
}

void UTouchLayoutEditorWidget::Drop(EIronveilTouchSpot Spot)
{
	const int32 Index = static_cast<int32>(Spot);
	WantedAnchors[Index] = ShownAnchors[Index];
	FIronveilInterfaceChoices Settings = UIronveilInterfaceSettings::Get();
	if (ShownAnchors[Index].Equals(Places.GetAnchor(Spot)))
	{
		return;
	}
	if (Spot == EIronveilTouchSpot::PickUp && DoesPickUpCarryZoom())
	{
		Settings.ControlSpots.Add(static_cast<uint8>(EIronveilTouchSpot::Zoom), ShownAnchors[Index]);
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
				if (Controls[A]->IsWanted() && Controls[B]->IsWanted() && Apart < GetRadius(A) + GetRadius(B) - OverlapSlack)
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
		: LOCTEXT("LayoutHint", "Drag each control to where your thumbs rest.\nWhat you have not moved makes room."));
	IronveilUIStyle::SetColorIfNew(HintText, bAny ? IronveilUIStyle::CriticalColor : IronveilUIStyle::MutedTextColor);
}

void UTouchLayoutEditorWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	IronveilUIStyle::UpdatePressFeedback(ResetButton, InDeltaTime);
	IronveilUIStyle::UpdatePressFeedback(DoneButton, InDeltaTime);
	ResetTap.Advance(InDeltaTime);
	// The area's size, which the places and the check need, is only known once the screen has been laid out. And a control put
	// down on one that has not been moved sends that one aside (FPlaces), here as in the match.
	const bool bDragged = Controls.ContainsByPredicate([](const UTouchButtonWidget* Control) { return Control->IsHeld(); });
	if (!bDragged && (LaidOutSize != IronveilTouchControls::GetAreaSize(Area) || ShownRevision != UIronveilInterfaceSettings::GetRevision()))
	{
		ShowSpots();
	}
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

void UTouchLayoutEditorWidget::HandleResetClicked()
{
	// A whole layout is gone with it, so it is asked for twice, as in the settings.
	if (!ResetTap.IsConfirmed(ResetButton, LOCTEXT("LayoutResetConfirm", "Confirm reset")))
	{
		return;
	}
	FIronveilInterfaceChoices Settings = UIronveilInterfaceSettings::Get();
	Settings.ControlSpots.Reset();
	UIronveilInterfaceSettings::Set(Settings, GetWorld());
	Choose(EIronveilTouchSpot::Count);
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

#include "UI/ReachButton.h"

#include "Blueprint/WidgetTree.h"
#include "Components/ButtonSlot.h"
#include "Widgets/Input/SButton.h"

// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilReachButtonDetail
{
	/** Slate's own button, which takes touches on all of its room and draws itself, words and all, in the middle of it. */
	class SReachButton : public SButton
	{
	public:
		void SetReach(const FVector2f& InReach) { Reach = InReach; }

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
			int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			const FVector2f Room(AllottedGeometry.GetLocalSize());
			const FGeometry Face = AllottedGeometry.MakeChild(FVector2f::Max(Room - 2.f * Reach, FVector2f::ZeroVector), FSlateLayoutTransform(Reach));
			return SButton::OnPaint(Args, Face, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
		}

	protected:
		virtual FVector2D ComputeDesiredSize(float LayoutScale) const override
		{
			return SButton::ComputeDesiredSize(LayoutScale) + 2.0 * FVector2D(Reach);
		}

	private:
		FVector2f Reach = FVector2f::ZeroVector;
	};
}

UButton* UReachButton::Make(UWidgetTree* Tree, float UpAndDown, float Sideways)
{
	if (UpAndDown <= 0.f && Sideways <= 0.f)
	{
		return Tree->ConstructWidget<UButton>(UButton::StaticClass());
	}
	UReachButton* Button = Tree->ConstructWidget<UReachButton>(UReachButton::StaticClass());
	Button->SetReach(UpAndDown, Sideways);
	return Button;
}

TSharedRef<SWidget> UReachButton::RebuildWidget()
{
	using namespace IronveilReachButtonDetail;
	// As UButton::RebuildWidget builds its own, without the hovering, focus and dragging that nothing on these buttons listens to.
	const TSharedRef<SReachButton> Button = SNew(SReachButton)
		.OnClicked(BIND_UOBJECT_DELEGATE(FOnClicked, SlateHandleClicked))
		.OnPressed(BIND_UOBJECT_DELEGATE(FSimpleDelegate, SlateHandlePressed))
		.OnReleased(BIND_UOBJECT_DELEGATE(FSimpleDelegate, SlateHandleReleased))
		.ButtonStyle(&GetStyle())
		.ClickMethod(GetClickMethod())
		.TouchMethod(GetTouchMethod())
		.PressMethod(GetPressMethod())
		.IsFocusable(GetIsFocusable());
	Button->SetReach(Reach);
	MyButton = Button;
	if (UButtonSlot* ContentSlot = GetChildrenCount() > 0 ? Cast<UButtonSlot>(GetContentSlot()) : nullptr)
	{
		ContentSlot->BuildSlot(Button);
	}
	return Button;
}

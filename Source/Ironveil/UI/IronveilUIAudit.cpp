#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Layout/ArrangedChildren.h"
#include "Slate/SObjectWidget.h"
#include "Types/ReflectionMetadata.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UI/TouchHUDWidget.h"
#include "Widgets/SWidget.h"
#include "Widgets/Text/STextBlock.h"

#if !UE_BUILD_SHIPPING
// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilUIAuditDetail
{
	/** Below this opacity a widget has faded out: nothing on it can be read or pressed. */
	constexpr float FadedOpacity = 0.05f;
	/** Sizes are rounded by layout; a hair under the floor is still on it. */
	constexpr float Tolerance = 0.5f;

	struct FAudit
	{
		/** One layout unit (of the 1080-tall layout) in the screen's absolute units. */
		float UnitScale = 1.f;
		FSlateRect Screen;
		/** Icons are glyphs drawn with a text block, not text, so they are left out of the text check. */
		const FCompositeFont* IconFont = nullptr;
		FString Owner;
		int32 Texts = 0;
		int32 Targets = 0;
		int32 SmallTexts = 0;
		int32 SmallTargets = 0;
	};

	const STextBlock* AsText(const SWidget& Widget)
	{
		static const FName TextType(TEXT("STextBlock"));
		return Widget.GetType() == TextType ? static_cast<const STextBlock*>(&Widget) : nullptr;
	}

	/**
	 * Whether a finger can press it: Slate's own controls (buttons, sliders) say so themselves; the touch HUD's controls
	 * take fingers directly, so they are counted too.
	 */
	bool IsControl(const SWidget& Widget)
	{
		static const FName ObjectWidgetType(TEXT("SObjectWidget"));
		if (Widget.IsInteractable())
		{
			return true;
		}
		const UUserWidget* Owner = Widget.GetType() == ObjectWidgetType ? static_cast<const SObjectWidget&>(Widget).GetWidgetObject() : nullptr;
		return Owner && Owner->IsA<UTouchControlWidget>();
	}

	/** The first words under a control (its label), so the log says which button is meant. */
	FString FindLabel(const SWidget& Widget, const FGeometry& Geometry, const FAudit& Audit)
	{
		if (const STextBlock* Text = AsText(Widget))
		{
			const FSlateFontInfo Font = Text->GetFont();
			if (Font.CompositeFont.Get() != Audit.IconFont && !Text->GetText().IsEmpty())
			{
				return Text->GetText().ToString().Left(40);
			}
		}
		FArrangedChildren Children(EVisibility::Visible);
		Widget.ArrangeChildren(Geometry, Children);
		for (int32 Index = 0; Index < Children.Num(); ++Index)
		{
			const FString Label = FindLabel(*Children[Index].Widget, Children[Index].Geometry, Audit);
			if (!Label.IsEmpty())
			{
				return Label;
			}
		}
		return FString();
	}

	void CheckText(const STextBlock& Text, float Scale, FAudit& Audit)
	{
		const FSlateFontInfo Font = Text.GetFont();
		if (Text.GetText().IsEmpty() || Font.CompositeFont.Get() == Audit.IconFont)
		{
			return;
		}
		++Audit.Texts;
		const float Points = Font.Size * Scale;
		if (Points < IronveilUIStyle::MinTextSize - 0.05f)
		{
			++Audit.SmallTexts;
			UE_LOG(LogIronveil, Display, TEXT("UI audit: small text %.1f pt \"%s\" in %s (%s)"), Points, *Text.GetText().ToString().Left(40), *Audit.Owner,
				*FReflectionMetaData::GetWidgetPath(Text));
		}
	}

	void CheckTarget(const SWidget& Widget, const FGeometry& Geometry, float Scale, FAudit& Audit)
	{
		++Audit.Targets;
		const FVector2D Size = FVector2D(Geometry.GetLocalSize()) * Scale;
		const float Floor = IronveilUIStyle::MinTouchTarget - Tolerance;
		if (Size.X < Floor || Size.Y < Floor)
		{
			++Audit.SmallTargets;
			UE_LOG(LogIronveil, Display, TEXT("UI audit: small target %.0f x %.0f \"%s\" in %s (%s)"), Size.X, Size.Y, *FindLabel(Widget, Geometry, Audit), *Audit.Owner,
				*FReflectionMetaData::GetWidgetPath(Widget));
		}
	}

	/**
	 * Walks what is painted, as Slate arranges it: only visible children, with their real geometry. bHitTestable says
	 * whether the parents still pass touches down to this widget.
	 */
	void Visit(const SWidget& Widget, const FGeometry& Geometry, bool bHitTestable, float Opacity, FAudit& Audit)
	{
		const float Shown = Opacity * Widget.GetRenderOpacity();
		bool bOnScreen = false;
		Geometry.GetLayoutBoundingRect().IntersectionWith(Audit.Screen, bOnScreen);
		if (Shown < FadedOpacity || !bOnScreen)
		{
			return;
		}

		// Layout scale only: a press or an intro animation scales the render transform for a moment, not the layout.
		const float Scale = Geometry.Scale / Audit.UnitScale;
		const EVisibility Visibility = Widget.GetVisibility();
		if (const STextBlock* Text = AsText(Widget))
		{
			CheckText(*Text, Scale, Audit);
		}
		if (bHitTestable && Visibility.IsHitTestVisible() && IsControl(Widget))
		{
			CheckTarget(Widget, Geometry, Scale, Audit);
		}

		FArrangedChildren Children(EVisibility::Visible);
		Widget.ArrangeChildren(Geometry, Children);
		const bool bChildrenHitTestable = bHitTestable && Visibility.AreChildrenHitTestVisible();
		for (int32 Index = 0; Index < Children.Num(); ++Index)
		{
			Visit(*Children[Index].Widget, Children[Index].Geometry, bChildrenHitTestable, Shown, Audit);
		}
	}

	/**
	 * 'ironveil.UIAudit [screen name]': every visible text under IronveilUIStyle::MinTextSize and every visible control
	 * a finger can press under MinTouchTarget in either axis, in the 1080-tall layout's units, on what is on screen now.
	 */
	void AuditUI(const TArray<FString>& Args, UWorld* World)
	{
		if (!World)
		{
			return;
		}
		FAudit Audit;
		Audit.IconFont = UIronveilUIResources::GetFont(EIronveilFont::Icon, IronveilUIStyle::MinTextSize).CompositeFont.Get();

		TArray<UUserWidget*> Screens;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Screens, UUserWidget::StaticClass(), /*TopLevelOnly*/ true);
		for (const UUserWidget* Screen : Screens)
		{
			const TSharedPtr<SWidget> Root = Screen ? Screen->GetCachedWidget() : nullptr;
			if (!Root.IsValid() || !Screen->IsVisible())
			{
				continue;
			}
			// A screen added to the viewport fills it at the layout's scale, so its own scale is one layout unit.
			const FGeometry& Geometry = Root->GetTickSpaceGeometry();
			Audit.UnitScale = FMath::Max(Geometry.Scale, UE_KINDA_SMALL_NUMBER);
			Audit.Screen = Geometry.GetLayoutBoundingRect();
			Audit.Owner = Screen->GetClass()->GetName();
			Visit(*Root, Geometry, /*bHitTestable*/ true, 1.f, Audit);
		}
		const FString Name = Args.IsEmpty() ? FString(TEXT("this screen")) : FString::Join(Args, TEXT(" "));
		UE_LOG(LogIronveil, Display, TEXT("UI audit: %d small texts, %d small targets on %s (%d texts and %d targets checked)."), Audit.SmallTexts, Audit.SmallTargets, *Name,
			Audit.Texts, Audit.Targets);
	}

	FAutoConsoleCommandWithWorldAndArgs CmdAuditUI(
		TEXT("ironveil.UIAudit"),
		TEXT("Development builds only. 'ironveil.UIAudit [screen name]': logs every visible text under 13 pt and every visible control under 66 units in either axis."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AuditUI));
}
#endif

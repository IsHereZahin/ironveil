#include "UI/IronveilLoadingScreen.h"

#include "Brushes/SlateColorBrush.h"
#include "Engine/Texture2D.h"
#include "MoviePlayer.h"
#include "Rendering/DrawElements.h"
#include "UI/IronveilUIMotion.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSafeZone.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "IronveilLoadingScreen"

namespace
{
	constexpr float LoadingMargin = 72.f;
	/** A band across the middle of the square map picture fills the screen's height from the right edge; its left part fades into the dark. */
	constexpr float LoadingPictureWidth = 1620.f;
	constexpr float LoadingPictureHeight = 1080.f;
	constexpr float LoadingFadeWidth = 1240.f;
	constexpr float LoadingTextWidth = 860.f;
	/** Over a view of the place only its foot is darkened, for the words that stand there: the view is what the screen shows. */
	constexpr float LoadingShadeHeight = 640.f;
	constexpr float LoadingShadeOpacity = 0.88f;
	/** And its left side, behind the place's name: a white wall there would swallow it. */
	constexpr float LoadingSideShadeWidth = 1100.f;
	constexpr float LoadingSideShadeOpacity = 0.8f;

	/**
	 * A hairline track with a bright segment sweeping along it: the load is under way, with no promise of when it ends
	 * (the engine reports no progress while a map opens). Everything here runs on the movie player's thread, so it
	 * reads only the clock and its own brush.
	 */
	class SLoadingSweep : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SLoadingSweep) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&)
		{
			// Drawn anew every frame, also where Slate keeps what has not changed (Slate.EnableGlobalInvalidation, on phones).
			ForceVolatile(true);
			StartSeconds = FPlatformTime::Seconds();
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D(64.f, 3.f);
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect, FSlateWindowElementList& OutDrawElements,
			int32 LayerId, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const override
		{
			using namespace IronveilUIStyle;
			const FVector2f Size = FVector2f(Geometry.GetLocalSize());
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Geometry.ToPaintGeometry(), &White, ESlateDrawEffect::None,
				RuleColor);

			// A segment a quarter of the track long crosses it every 1.4 s, easing in and out.
			const float Phase = static_cast<float>(FMath::Fmod((FPlatformTime::Seconds() - StartSeconds) / 1.4, 1.0));
			const float Width = Size.X * 0.25f;
			const float Left = FMath::Lerp(-Width, Size.X, IronveilUIMotion::EaseInOutSine(Phase));
			const float VisibleLeft = FMath::Max(Left, 0.f);
			const float VisibleRight = FMath::Min(Left + Width, Size.X);
			if (VisibleRight > VisibleLeft)
			{
				FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1,
					Geometry.ToPaintGeometry(FVector2f(VisibleRight - VisibleLeft, Size.Y), FSlateLayoutTransform(FVector2f(VisibleLeft, 0.f))),
					&White, ESlateDrawEffect::None, AccentColor);
			}
			return LayerId + 1;
		}

	private:
		FSlateColorBrush White = FSlateColorBrush(FLinearColor::White);
		double StartSeconds = 0.0;
	};

	/** The whole screen. Built on the game thread; painted on the movie player's. */
	class SIronveilLoadingScreen : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SIronveilLoadingScreen) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const IronveilLoadingScreen::FContent& Content)
		{
			using namespace IronveilUIStyle;

			View.Reset(Content.View);
			Picture.Reset(Content.View ? nullptr : Content.Picture);
			if (Content.View)
			{
				ViewBrush.SetResourceObject(Content.View);
				// The size it was made at: in the editor a texture still being built says 32 by 32, and would come out square.
				ViewBrush.ImageSize = FVector2D(Content.View->GetImportedSize());
				ShadeBrush.SetResourceObject(UIronveilUIResources::GetTexture(EIronveilUITexture::VerticalFade));
				ShadeBrush.ImageSize = FVector2D(4.f, LoadingShadeHeight);
				ShadeBrush.TintColor = FSlateColor(BackdropColor.CopyWithNewOpacity(LoadingShadeOpacity));
				SideShadeBrush.SetResourceObject(UIronveilUIResources::GetTexture(EIronveilUITexture::HorizontalFade));
				SideShadeBrush.ImageSize = FVector2D(LoadingSideShadeWidth, 4.f);
				SideShadeBrush.TintColor = FSlateColor(BackdropColor.CopyWithNewOpacity(LoadingSideShadeOpacity));
			}
			else if (Content.Picture)
			{
				PictureBrush.SetResourceObject(Content.Picture);
				PictureBrush.ImageSize = FVector2D(LoadingPictureWidth, LoadingPictureHeight);
				const float Cut = 0.5f - 0.5f * LoadingPictureHeight / LoadingPictureWidth;
				PictureBrush.SetUVRegion(FBox2f(FVector2f(0.f, Cut), FVector2f(1.f, 1.f - Cut)));
				// Drawn dark: it sets the place, the words over it are what is read.
				PictureBrush.TintColor = FSlateColor(FLinearColor(0.3f, 0.28f, 0.29f, 1.f));
				FadeBrush.SetResourceObject(UIronveilUIResources::GetTexture(EIronveilUITexture::HorizontalFade));
				FadeBrush.ImageSize = FVector2D(LoadingFadeWidth, 4.f);
				FadeBrush.TintColor = FSlateColor(BackdropColor);
			}
			const EVisibility ViewVisibility = View ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
			const EVisibility PictureVisibility = Picture ? EVisibility::HitTestInvisible : EVisibility::Collapsed;

			// One of the field tips, chosen once.
			const FText Tips[] = {
				LOCTEXT("TipHoldGrenade", "Hold the grenade button to aim the throw, and let go to throw it."),
				LOCTEXT("TipCardHolster", "Tap the weapon card in your hands again to put it away and run faster."),
				LOCTEXT("TipVault", "Run at a low wall or an open window to vault straight through it."),
				LOCTEXT("TipMed", "A med kit takes seven seconds to use. Get behind cover first."),
				LOCTEXT("TipCover", "Bales, boulders and walls stop bullets. Bushes only hide you."),
			};
			const FText Tip = Tips[FMath::RandHelper(UE_ARRAY_COUNT(Tips))];

			// A long place name has to fit beside the picture on a phone, whose safe zone pushes the text in from the edge.
			FSlateFontInfo NameFont = GetFont(ETextStyle::Display);
			NameFont.Size = 72.f;
			const FSlateFontInfo DetailFont = GetFont(ETextStyle::Heading);
			const FSlateFontInfo BodyFont = GetFont(ETextStyle::Body);
			const FSlateFontInfo MarkFont = UIronveilUIResources::GetFont(EIronveilFont::Icon, 34.f);
			// The mark stands on open sky, the words on whatever the view has at its foot.
			const FVector2D TextShadow(0.f, 2.f);

			ChildSlot
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SBorder)
					.BorderImage(&Backdrop)
				]
				// Covers a screen of any shape: what does not fit is cut off, never squeezed or framed in black.
				+ SOverlay::Slot()
				[
					SNew(SScaleBox)
					.Stretch(EStretch::ScaleToFill)
					.Visibility(ViewVisibility)
					[
						SNew(SImage)
						.Image(&ViewBrush)
					]
				]
				+ SOverlay::Slot()
				.VAlign(VAlign_Bottom)
				[
					SNew(SBox)
					.HeightOverride(LoadingShadeHeight)
					.Visibility(ViewVisibility)
					[
						SNew(SImage)
						.Image(&ShadeBrush)
					]
				]
				+ SOverlay::Slot()
				.HAlign(HAlign_Left)
				[
					SNew(SBox)
					.WidthOverride(LoadingSideShadeWidth)
					.Visibility(ViewVisibility)
					[
						SNew(SImage)
						.Image(&SideShadeBrush)
					]
				]
				+ SOverlay::Slot()
				.HAlign(HAlign_Right)
				[
					SNew(SBox)
					.WidthOverride(LoadingPictureWidth)
					.Visibility(PictureVisibility)
					[
						SNew(SImage)
						.Image(&PictureBrush)
					]
				]
				+ SOverlay::Slot()
				.HAlign(HAlign_Right)
				.Padding(FMargin(0.f, 0.f, LoadingPictureWidth - LoadingFadeWidth, 0.f))
				[
					SNew(SBox)
					.WidthOverride(LoadingFadeWidth)
					.Visibility(PictureVisibility)
					[
						SNew(SImage)
						.Image(&FadeBrush)
					]
				]
				+ SOverlay::Slot()
				[
					SNew(SSafeZone)
					.Padding(FMargin(LoadingMargin, LoadingMargin, LoadingMargin, 64.f))
					[
						SNew(SOverlay)
						+ SOverlay::Slot()
						.HAlign(HAlign_Left)
						.VAlign(VAlign_Top)
						[
							SNew(STextBlock)
							.Text(FText::AsCultureInvariant(FString(IronveilIcons::Wordmark)))
							.Font(MarkFont)
							.ColorAndOpacity(TextColor)
							.ShadowOffset(TextShadow)
							.ShadowColorAndOpacity(ShadowColor)
						]
						// Where to, how, and a tip; lower left.
						+ SOverlay::Slot()
						.HAlign(HAlign_Left)
						.VAlign(VAlign_Bottom)
						.Padding(FMargin(0.f, 0.f, 0.f, 36.f))
						[
							SNew(SBox)
							.MaxDesiredWidth(LoadingTextWidth)
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot()
								.AutoHeight()
								[
									SNew(STextBlock)
									.Text(Content.MapName)
									.Font(NameFont)
									.ColorAndOpacity(TextColor)
									.ShadowOffset(TextShadow)
									.ShadowColorAndOpacity(ShadowColor)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(2.f, 0.f, 0.f, 0.f))
								[
									SNew(STextBlock)
									.Text(Content.Details)
									.Font(DetailFont)
									.ColorAndOpacity(TextColor)
									.ShadowOffset(TextShadow)
									.ShadowColorAndOpacity(ShadowColor)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(2.f, 24.f, 0.f, 0.f))
								[
									SNew(STextBlock)
									.Text(Tip)
									.Font(BodyFont)
									.ColorAndOpacity(View ? TextColor : MutedTextColor)
									.ShadowOffset(TextShadow)
									.ShadowColorAndOpacity(ShadowColor)
									.AutoWrapText(true)
								]
							]
						]
						+ SOverlay::Slot()
						.VAlign(VAlign_Bottom)
						[
							SNew(SBox)
							.HeightOverride(3.f)
							[
								SNew(SLoadingSweep)
							]
						]
					]
				]
			];
		}

	private:
		TStrongObjectPtr<UTexture2D> View;
		TStrongObjectPtr<UTexture2D> Picture;
		FSlateBrush ViewBrush;
		FSlateBrush ShadeBrush;
		FSlateBrush SideShadeBrush;
		FSlateBrush PictureBrush;
		FSlateBrush FadeBrush;
		FSlateColorBrush Backdrop = FSlateColorBrush(IronveilUIStyle::BackdropColor);
	};
}

TSharedRef<SWidget> IronveilLoadingScreen::MakeWidget(const FContent& Content)
{
	return SNew(SIronveilLoadingScreen, Content);
}

void IronveilLoadingScreen::ShowDuringNextLoad(const FContent& Content)
{
	IGameMoviePlayer* MoviePlayer = IsMoviePlayerEnabled() ? GetMoviePlayer() : nullptr;
	if (!MoviePlayer)
	{
		return;
	}
	FLoadingScreenAttributes Attributes;
	Attributes.WidgetLoadingScreen = MakeWidget(Content);
	Attributes.bAutoCompleteWhenLoadingCompletes = true;
	Attributes.bMoviesAreSkippable = false;
	// Long enough to read where the drop is, even when the map was already loaded in the lobby.
	Attributes.MinimumLoadingScreenDisplayTime = 1.2f;
	MoviePlayer->SetupLoadingScreen(Attributes);
}

#undef LOCTEXT_NAMESPACE

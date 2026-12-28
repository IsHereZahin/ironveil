#include "UI/IronveilUIResources.h"

#include "Core/IronveilLog.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Fonts/CompositeFont.h"
#include "Items/ItemDefinition.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "UI/ItemPresentation.h"

namespace
{
	struct FFontFile
	{
		const TCHAR* Typeface;
		const TCHAR* File;
	};

	TSharedPtr<const FCompositeFont> MakeFamily(std::initializer_list<FFontFile> Files, bool bFallBackToEngineFont)
	{
		TSharedRef<FCompositeFont> Family = MakeShared<FCompositeFont>();
		for (const FFontFile& Font : Files)
		{
			const FString Path = FPaths::ProjectContentDir() / TEXT("UI/Fonts") / Font.File;
			if (!FPaths::FileExists(Path))
			{
				UE_LOG(LogIronveil, Warning, TEXT("UI font %s is missing; that text uses the engine font instead."), *Path);
				return nullptr;
			}
			Family->DefaultTypeface.AppendFont(Font.Typeface, Path, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		}
		if (bFallBackToEngineFont)
		{
			// Characters the family lacks (player names in other scripts, for example) come from the engine font.
			Family->FallbackTypeface.Typeface = FCoreStyle::GetDefaultFont()->DefaultTypeface;
		}
		return Family;
	}

	/** Digits and the signs that stand beside them come from Ironveil Figures; every other character from the family itself. */
	TSharedPtr<const FCompositeFont> WithFigures(const TSharedPtr<const FCompositeFont>& Words, std::initializer_list<FFontFile> Files)
	{
		if (!Words)
		{
			return Words;
		}
		TSharedRef<FCompositeFont> Family = MakeShared<FCompositeFont>(*Words);
		FCompositeSubFont& Figures = Family->SubTypefaces.AddDefaulted_GetRef();
		// '#', '%', then '+' to ':' (the signs and the digits lie together there), and the multiplication sign.
		for (const FIntPoint& Range : { FIntPoint(0x23, 0x23), FIntPoint(0x25, 0x25), FIntPoint(0x2B, 0x3A), FIntPoint(0xD7, 0xD7) })
		{
			Figures.CharacterRanges.Add(FInt32Range(FInt32Range::BoundsType::Inclusive(Range.X), FInt32Range::BoundsType::Inclusive(Range.Y)));
		}
		for (const FFontFile& Font : Files)
		{
			const FString Path = FPaths::ProjectContentDir() / TEXT("UI/Fonts") / Font.File;
			if (!FPaths::FileExists(Path))
			{
				UE_LOG(LogIronveil, Warning, TEXT("UI font %s is missing; numbers use the narrow font instead."), *Path);
				return Words;
			}
			Figures.Typeface.AppendFont(Font.Typeface, Path, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		}
		return Family;
	}

	FName GetTypefaceName(EIronveilFont Font)
	{
		switch (Font)
		{
		case EIronveilFont::FiguresBold: return TEXT("Bold");
		case EIronveilFont::BodyMedium:
		case EIronveilFont::NarrowMedium:
		case EIronveilFont::FiguresMedium: return TEXT("Medium");
		case EIronveilFont::BodySemiBold:
		case EIronveilFont::NarrowSemiBold:
		case EIronveilFont::FiguresSemiBold: return TEXT("SemiBold");
		default: return TEXT("Regular");
		}
	}

	// Texture generation. Pixels are evaluated in centred coordinates (-1..1 across the texture); colours are sRGB.
	struct FTexel
	{
		FVector3f Color = FVector3f(1.f);
		float Alpha = 0.f;
	};

	/** 1 inside, 0 outside, with a soft edge of EdgeWidth; SignedDistance is negative inside the shape. */
	float Coverage(float SignedDistance, float EdgeWidth)
	{
		return FMath::Clamp(0.5f - SignedDistance / EdgeWidth, 0.f, 1.f);
	}

	float RingCoverage(float Distance, float Radius, float HalfThickness, float EdgeWidth)
	{
		return Coverage(FMath::Abs(Distance - Radius) - HalfThickness, EdgeWidth);
	}

	/** Distance from the centre in an octagon's measure (its flat sides at 1): the plates of the team's marks have cut corners. */
	float OctagonDistance(float X, float Y)
	{
		const float AbsX = FMath::Abs(X);
		const float AbsY = FMath::Abs(Y);
		return FMath::Max3(AbsX, AbsY, (AbsX + AbsY) * UE_INV_SQRT_2);
	}

	/** Clockwise angle from straight up, 0 to 2 pi. */
	float AngleFromTop(float X, float Y)
	{
		const float Angle = FMath::Atan2(X, -Y);
		return Angle < 0.f ? Angle + 2.f * PI : Angle;
	}

	FTexel Over(const FTexel& Top, const FTexel& Bottom)
	{
		FTexel Result;
		Result.Alpha = Top.Alpha + Bottom.Alpha * (1.f - Top.Alpha);
		if (Result.Alpha > KINDA_SMALL_NUMBER)
		{
			Result.Color = (Top.Color * Top.Alpha + Bottom.Color * Bottom.Alpha * (1.f - Top.Alpha)) / Result.Alpha;
		}
		return Result;
	}

	FTexel White(float Alpha)
	{
		FTexel Texel;
		Texel.Alpha = Alpha;
		return Texel;
	}

	FTexel Tinted(const FVector3f& Color, float Alpha)
	{
		FTexel Texel;
		Texel.Color = Color;
		Texel.Alpha = Alpha;
		return Texel;
	}

	/** A nine-slice texture's side; one texel is one layout unit. */
	constexpr int32 FrameTextureSize = 64;

	/** An octagon's outline sits at this radius of its picture. */
	constexpr float OctagonEdge = 0.92f;

	/** A round touch control's line sits at this radius; the rest of its square is room for the line's dark edge. */
	constexpr float TouchRim = 0.94f;
	/** How far that dark edge reaches past the line, and how dark it is: it parts the line from a white cloud. */
	constexpr float TouchRimShade = 0.05f;
	constexpr float TouchRimShadeAlpha = 0.45f;
	/** The light falls from above: at the foot of a ring its line has this share of its strength. */
	constexpr float TouchFootLight = 0.6f;
	/** The slash through the wordmark's O, which cuts the large rings twice: across it (a unit vector) and half its width. */
	const FVector2f TouchSlashAcross(0.568f, 0.823f);
	constexpr float TouchSlashHalf = 0.1f;

	/** Where the large buttons' second line sits. */
	constexpr float TouchInnerRim = 0.84f;

	/** How one round face is drawn. */
	struct FTouchFaceArt
	{
		/** Half the line's width in centred coordinates, and its strength where the light falls on it. */
		float HalfLine = 0.016f;
		float Line = 0.72f;
		/** The glass's darkness, a little less in the middle and more at the rim. */
		float Glass = 0.42f;
		/** White in the glass of one held down, and the glow along the inside of a lit line. */
		float Press = 0.f;
		float Glow = 0.f;
		/** A large line at rest or lit is cut by the slash; one held down closes. */
		bool bCut = false;
		/** A second, faint line inside the first: what tells the large buttons from the others besides their size. */
		float Inner = 0.f;
	};

	FTexel EvaluateTouchFace(float X, float Y, const FTouchFaceArt& Art, float Edge)
	{
		const float Distance = FMath::Sqrt(X * X + Y * Y);
		const FVector3f Ink(0.04f, 0.047f, 0.047f);
		if (Distance > TouchRim + Art.HalfLine + TouchRimShade + Edge)
		{
			return Tinted(Ink, 0.f);
		}
		const float Share = Distance / TouchRim;
		const float Inside = Coverage(Distance - TouchRim, Edge);
		const FTexel Glass = Tinted(Ink, Art.Glass * (0.82f + 0.3f * Share * Share) * Inside);
		const FTexel Light = White((Art.Press + Art.Glow * FMath::SmoothStep(0.55f, 1.f, Share)) * Inside);
		const float Past = Distance - TouchRim - Art.HalfLine;
		const float Edging = Art.Line > 0.f ? TouchRimShadeAlpha : 0.f;
		const FTexel Shade = Tinted(Ink, Edging * (1.f - FMath::SmoothStep(0.f, TouchRimShade, Past)) * (1.f - Inside));
		const float FromAbove = 0.5f - 0.5f * Y / FMath::Max(Distance, KINDA_SMALL_NUMBER);
		const float Slash = Art.bCut ? Coverage(FMath::Abs(X * TouchSlashAcross.X + Y * TouchSlashAcross.Y) - TouchSlashHalf, Edge) : 0.f;
		const float Lit = FMath::Lerp(TouchFootLight, 1.f, FromAbove) * (1.f - Slash);
		const float Line = Lit * FMath::Max(Art.Line * RingCoverage(Distance, TouchRim, Art.HalfLine, Edge), Art.Inner * RingCoverage(Distance, TouchInnerRim, Art.HalfLine * 0.5f, Edge));
		return Over(White(Line), Over(Light, Over(Shade, Glass)));
	}

	/** A solid face to tint: a little darker towards its foot, with a fine dark line just inside its edge. */
	FTexel EvaluateTouchPlate(float X, float Y, float HalfLine, float Edge)
	{
		const float Distance = FMath::Sqrt(X * X + Y * Y);
		const float Tone = FMath::Lerp(1.f, 0.9f, FMath::SmoothStep(-0.3f, 1.f, Y));
		const FTexel Plate = Tinted(FVector3f(Tone), Coverage(Distance - TouchRim, Edge));
		const FTexel Shade = Tinted(FVector3f(0.f), TouchRimShadeAlpha * (1.f - FMath::SmoothStep(0.f, TouchRimShade, Distance - TouchRim)));
		return Over(Tinted(FVector3f(0.04f, 0.047f, 0.047f), 0.4f * RingCoverage(Distance, TouchRim - 0.075f, HalfLine, Edge)), Over(Plate, Shade));
	}

	/** The faces of a small button, or of a large one, named by the small one's. */
	FTexel EvaluateTouchButton(EIronveilUITexture State, bool bLarge, float X, float Y, float Edge)
	{
		// The same line on both on the screen: two units wide on a small button and three on fire.
		const float HalfLine = bLarge ? 0.013f : 0.016f;
		const float Inner = bLarge ? 0.22f : 0.f;
		switch (State)
		{
		case EIronveilUITexture::TouchFacePressed:
			return EvaluateTouchFace(X, Y, { HalfLine * 1.5f, 1.f, 0.42f, 0.22f, 0.2f, false, 0.f }, Edge);
		case EIronveilUITexture::TouchFaceLit:
			return EvaluateTouchFace(X, Y, { HalfLine * 1.5f, 1.f, 0.56f, 0.f, 0.24f, bLarge, 0.f }, Edge);
		case EIronveilUITexture::TouchFaceDimmed:
			return EvaluateTouchFace(X, Y, { HalfLine, 0.28f, 0.32f, 0.f, 0.f, bLarge, 0.f }, Edge);
		case EIronveilUITexture::TouchFaceFilled:
			return EvaluateTouchPlate(X, Y, HalfLine, Edge);
		case EIronveilUITexture::TouchFaceBare:
			// Quieter than a button of the fight, yet still a disc over leaves and fields of middle brightness.
			return EvaluateTouchFace(X, Y, { HalfLine, 0.4f, 0.42f, 0.f, 0.f, false, 0.f }, Edge);
		default:
			return EvaluateTouchFace(X, Y, { HalfLine, bLarge ? 0.95f : 0.72f, bLarge ? 0.36f : 0.42f, 0.f, 0.f, bLarge, Inner }, Edge);
		}
	}

	/** Signed distance to a box with its corners cut off at 45 degrees, the shape the whole interface is built from. */
	float CutBoxDistance(float X, float Y, float HalfWidth, float HalfHeight, float Cut)
	{
		const float AbsX = FMath::Abs(X);
		const float AbsY = FMath::Abs(Y);
		return FMath::Max3(AbsX - HalfWidth, AbsY - HalfHeight, (AbsX + AbsY - (HalfWidth + HalfHeight - Cut)) * UE_INV_SQRT_2);
	}

	/**
	 * The red-dot sight as the shooter sees it: almost clear glass in a thin hood, so the target is never covered, on a
	 * base with its screws and knob, and the weapon's rail running back to the eye. In layout units from the dot.
	 */
	FTexel EvaluateSight(float U, float V)
	{
		const float X = (U - 0.5f) * IronveilSightArt::Width;
		const float Y = V * IronveilSightArt::Height - IronveilSightArt::DotFromTop;
		// A hair cooler than grey, as dark metal is under a sky.
		const auto Metal = [](float Tone) { return FVector3f(0.95f, 1.f, 1.04f) * FMath::Max(Tone, 0.f); };
		const FVector3f Pit(0.02f, 0.022f, 0.022f);
		FTexel Out;

		// The glass: a faint tint, darker at its rim, and one soft reflection across its upper half.
		const float Glass = CutBoxDistance(X, Y + 8.f, 190.f, 182.f, 64.f);
		const float InGlass = Coverage(Glass, 2.f);
		Out = Tinted(FVector3f(0.36f, 0.5f, 0.52f), InGlass * (0.045f + 0.1f * FMath::SmoothStep(-46.f, 0.f, Glass)));
		Out = Over(Tinted(FVector3f(0.8f, 0.92f, 0.95f), 0.07f * InGlass * FMath::Exp(-FMath::Square((X * 0.62f + Y + 118.f) / 34.f))), Out);

		// The hood: thin at the sides, lit along its outer top edge, a dark lip against the glass.
		const float Hood = CutBoxDistance(X, Y + 8.f, 204.f, 196.f, 70.f);
		const float Lit = FMath::Clamp((-Y - 8.f) / 190.f, 0.f, 1.f);
		Out = Over(Tinted(Metal(0.075f + 0.05f * Lit), 0.98f * Coverage(Hood, 2.f) * (1.f - InGlass)), Out);
		Out = Over(Tinted(FVector3f(0.46f, 0.5f, 0.52f), (0.15f + 0.6f * Lit) * (1.f - InGlass) * Coverage(FMath::Abs(Hood + 1.6f) - 0.9f, 1.6f)), Out);
		Out = Over(Tinted(Pit, 0.85f * Coverage(FMath::Abs(Glass - 1.2f) - 1.2f, 1.6f)), Out);

		// The rail, wider and softer toward the eye, with its cross slots.
		constexpr float RailTop = 240.f;
		if (Y > RailTop - 6.f)
		{
			const float Near = FMath::Clamp((Y - RailTop) / 310.f, 0.f, 1.f);
			const float HalfRail = 92.f + 0.17f * FMath::Max(Y - RailTop, 0.f);
			const float Side = FMath::Abs(X) / HalfRail;
			const float Rail = FMath::Max(FMath::Abs(X) - HalfRail, RailTop - Y);
			const bool bSlot = Side < 0.74f && FMath::Frac(FMath::Loge(1.f + 1.9f * Near) * 7.2f) < 0.42f;
			const float Tone = 0.085f + 0.035f * (1.f - Side * Side) - (bSlot ? 0.045f : 0.f) - 0.04f * FMath::SmoothStep(0.8f, 0.86f, Side);
			Out = Over(Tinted(Metal(Tone), 0.985f * Coverage(Rail, 2.5f + 4.f * Near)), Out);
			// The base's shadow on it.
			Out = Over(Tinted(FVector3f(0.f), 0.55f * Coverage(Rail, 3.f) * FMath::Clamp(1.f - (Y - 244.f) / 26.f, 0.f, 1.f)), Out);
		}

		// The windage knob, then the base in front of it with two screws and one short mark in the game's green.
		const auto TopLight = [Y](float Top) { return 0.07f * FMath::Clamp(1.f - (Y - Top) / 10.f, 0.f, 1.f); };
		Out = Over(Tinted(Metal(0.095f + TopLight(193.f)), 0.985f * Coverage(CutBoxDistance(X - 166.f, Y - 212.f, 18.f, 19.f, 7.f), 2.2f)), Out);
		for (const float Groove : { -8.f, 0.f, 8.f })
		{
			Out = Over(Tinted(Pit, 0.8f * Coverage(FMath::Max(FMath::Abs(Y - 212.f - Groove) - 1.2f, FMath::Abs(X - 172.f) - 11.f), 1.5f)), Out);
		}
		Out = Over(Tinted(Metal(0.085f + TopLight(180.f)), 0.985f * Coverage(CutBoxDistance(X, Y - 214.f, 150.f - 0.1f * (Y - 214.f), 34.f, 14.f), 2.2f)), Out);
		for (const float Screw : { -96.f, 96.f })
		{
			const float FromScrew = FMath::Sqrt(FMath::Square(X - Screw) + FMath::Square(Y - 216.f));
			Out = Over(Tinted(Metal(0.18f), Coverage(FromScrew - 10.f, 2.f)), Out);
			Out = Over(Tinted(Pit, Coverage(FromScrew - 7.5f, 2.f)), Out);
			Out = Over(Tinted(Metal(0.14f), Coverage(FMath::Max(FMath::Abs((X - Screw) * 0.8f + (Y - 216.f) * 0.6f) - 1.6f, FromScrew - 7.f), 1.5f)), Out);
		}
		return Over(Tinted(FVector3f(0.3f, 0.62f, 0.52f), 0.75f * Coverage(CutBoxDistance(X, Y - 216.f, 26.f, 2.f, 1.f), 1.5f)), Out);
	}

	/** One straight line of the reticle, out from the centre along Along from Start on; Across is the way over it. */
	float ReticleLine(float Across, float Along, float Start, float HalfWidth)
	{
		return Coverage(FMath::Abs(Across) - HalfWidth, 1.6f) * Coverage(Start - FMath::Abs(Along), 1.6f);
	}

	/** A knob of a scope's from behind, its grooves across Around. */
	FTexel EvaluateScopeKnob(float X, float Y, float HalfWidth, float HalfHeight, float Around)
	{
		const float Shape = CutBoxDistance(X, Y, HalfWidth, HalfHeight, 7.f);
		const bool bGroove = Shape < -3.f && FMath::Abs(FMath::Fmod(Around + 400.f, 11.f) - 5.5f) < 1.3f;
		const float Tone = 0.085f + 0.07f * FMath::Clamp(1.f - (Y + HalfHeight) / 13.f, 0.f, 1.f) - (bGroove ? 0.035f : 0.f);
		return Tinted(FVector3f(0.95f, 1.f, 1.04f) * Tone, 0.985f * Coverage(Shape, 2.2f));
	}

	/**
	 * A telescopic sight as the shooter sees it: clear glass in a turned ring lit from above, two knobs, the base it stands on,
	 * and one short mark in the game's green. Fine lines that leave the middle open, posts toward the rim and three marks for
	 * long shots; the dot in the middle is the HUD's own, for it changes colour. In layout units from the centre.
	 */
	FTexel EvaluateScope(float U, float V)
	{
		using namespace IronveilScopeArt;
		const float X = (U - 0.5f) * Width;
		const float Y = V * Height - CentreFromTop;
		const float Distance = FMath::Sqrt(X * X + Y * Y);
		const auto Metal = [](float Tone) { return FVector3f(0.95f, 1.f, 1.04f) * Tone; };
		const FVector3f Pit(0.02f, 0.022f, 0.022f);
		const FVector3f Line(0.03f, 0.035f, 0.035f);

		// The glass: shaded only at its rim, and one soft reflection high up.
		const float InGlass = Coverage(Distance - GlassRadius, 2.f);
		FTexel Out = Tinted(Line, InGlass * (0.02f + 0.26f * FMath::SmoothStep(GlassRadius - 46.f, GlassRadius, Distance)));
		Out = Over(Tinted(FVector3f(0.8f, 0.92f, 0.95f), 0.06f * InGlass * FMath::Exp(-FMath::Square((X * 0.62f + Y + 290.f) / 46.f))), Out);

		// The reticle, on a breath of light that parts it from dark woods, and a dark bed for the dot.
		constexpr float Open = 16.f;
		constexpr float PostsFrom = 236.f;
		const float Halo = FMath::Max(ReticleLine(Y, X, Open, 2.6f), ReticleLine(X, Y, Open, 2.6f));
		float Drawn = FMath::Max(ReticleLine(Y, X, Open, 1.1f), ReticleLine(X, Y, Open, 1.1f));
		Drawn = FMath::Max(Drawn, FMath::Max(ReticleLine(Y, X, PostsFrom, 4.2f), Y > 0.f ? ReticleLine(X, Y, PostsFrom, 4.2f) : 0.f));
		for (int32 Mark = 1; Mark <= 3; ++Mark)
		{
			Drawn = FMath::Max(Drawn, Coverage(FMath::Abs(Y - 60.f * Mark) - 1.1f, 1.6f) * Coverage(FMath::Abs(X) - (18.f - 3.f * Mark), 1.6f));
		}
		Out = Over(Tinted(FVector3f(0.85f, 0.88f, 0.86f), 0.16f * Halo * InGlass), Out);
		Out = Over(Tinted(Line, 0.88f * Drawn * InGlass), Out);
		Out = Over(Tinted(Line, 0.55f * Coverage(Distance - 6.8f, 2.4f)), Out);

		// The base under it runs off the picture; the knobs stand out from behind the ring.
		if (Distance > GlassRadius)
		{
			Out = Over(Tinted(Metal(0.075f + 0.05f * FMath::Clamp(1.f - (Y - 440.f) / 30.f, 0.f, 1.f)), 0.985f * Coverage(CutBoxDistance(X, Y - 500.f, 120.f, 96.f, 16.f), 2.2f)), Out);
			Out = Over(EvaluateScopeKnob(X, Y + 466.f, 52.f, 20.f, X), Out);
			Out = Over(EvaluateScopeKnob(X - 466.f, Y, 20.f, 52.f, Y), Out);
		}

		// The ring: round in section, a dark step in it and one against the glass, a bright lip along its outer top edge.
		const float Up = FMath::Clamp(-Y / FMath::Max(Distance, 1.f), 0.f, 1.f);
		const float Round = FMath::Sin(PI * FMath::Clamp((Distance - GlassRadius) / (RingRadius - GlassRadius), 0.f, 1.f));
		Out = Over(Tinted(Metal(0.055f + (0.04f + 0.09f * Up) * Round), 0.99f * Coverage(FMath::Max(Distance - RingRadius, GlassRadius - Distance), 2.f)), Out);
		Out = Over(Tinted(FVector3f(0.46f, 0.5f, 0.52f), (0.1f + 0.6f * Up) * RingCoverage(Distance, RingRadius - 2.2f, 0.9f, 1.6f)), Out);
		Out = Over(Tinted(Pit, 0.9f * RingCoverage(Distance, GlassRadius + 18.f, 1.4f, 1.6f)), Out);
		Out = Over(Tinted(Pit, 0.9f * RingCoverage(Distance, GlassRadius + 2.2f, 2.2f, 1.6f)), Out);
		Out = Over(Tinted(FVector3f(0.4f, 0.44f, 0.46f), (0.05f + 0.28f * Up) * RingCoverage(Distance, GlassRadius + 20.6f, 0.8f, 1.6f)), Out);
		return Over(Tinted(FVector3f(0.3f, 0.62f, 0.52f), 0.8f * Coverage(CutBoxDistance(X, Y - GlassRadius - 35.f, 26.f, 2.f, 1.f), 1.5f)), Out);
	}

	FTexel EvaluateTexel(EIronveilUITexture Texture, float X, float Y, float U, float V, float Edge)
	{
		const float Distance = FMath::Sqrt(X * X + Y * Y);
		const float Octagon = OctagonDistance(X, Y);
		const FVector3f Ink(0.04f, 0.047f, 0.047f);

		switch (Texture)
		{
		case EIronveilUITexture::SoftDisc:
			return White(Coverage(Distance - 0.96f, Edge));
		case EIronveilUITexture::Ring:
			return White(RingCoverage(Octagon, OctagonEdge, 0.022f, Edge));
		case EIronveilUITexture::RoundLine:
			return White(RingCoverage(Distance, 0.95f, 0.0125f, Edge));
		case EIronveilUITexture::Glow:
			return White(FMath::Pow(FMath::Clamp(1.f - Distance, 0.f, 1.f), 2.2f));
		case EIronveilUITexture::SoftShade:
			return White(Coverage(Octagon - OctagonEdge, Edge));
		case EIronveilUITexture::RadialVignette:
			return White(FMath::Pow(FMath::SmoothStep(0.62f, 1.38f, Distance), 1.6f));
		case EIronveilUITexture::HorizontalFade:
			return White(FMath::Pow(1.f - U, 1.6f));
		case EIronveilUITexture::VerticalFade:
			return White(FMath::Pow(V, 1.6f));
		case EIronveilUITexture::SpinnerArc:
		{
			const float Sweep = 1.5f * PI;
			const float Angle = AngleFromTop(X, Y);
			return White(Angle < Sweep ? RingCoverage(Distance, 0.82f, 0.1f, Edge) * (Angle / Sweep) : 0.f);
		}
		case EIronveilUITexture::DamageArc:
		{
			// A short, thin arc at the top, brightest in the middle; the HUD rotates it to point at the attacker.
			const float Degrees = FMath::RadiansToDegrees(FMath::Abs(FMath::Atan2(X, -Y)));
			return White(RingCoverage(Distance, 0.86f, 0.03f, Edge) * (1.f - FMath::SmoothStep(6.f, 20.f, Degrees)));
		}
		case EIronveilUITexture::TouchFace:
		case EIronveilUITexture::TouchFacePressed:
		case EIronveilUITexture::TouchFaceLit:
		case EIronveilUITexture::TouchFaceDimmed:
		case EIronveilUITexture::TouchFaceFilled:
		case EIronveilUITexture::TouchFaceBare:
			return EvaluateTouchButton(Texture, /*bLarge*/ false, X, Y, Edge);
		case EIronveilUITexture::TouchFaceLarge:
			return EvaluateTouchButton(EIronveilUITexture::TouchFace, /*bLarge*/ true, X, Y, Edge);
		case EIronveilUITexture::TouchFaceLargePressed:
			return EvaluateTouchButton(EIronveilUITexture::TouchFacePressed, /*bLarge*/ true, X, Y, Edge);
		case EIronveilUITexture::TouchFaceLargeLit:
			return EvaluateTouchButton(EIronveilUITexture::TouchFaceLit, /*bLarge*/ true, X, Y, Edge);
		case EIronveilUITexture::TouchFaceLargeDimmed:
			return EvaluateTouchButton(EIronveilUITexture::TouchFaceDimmed, /*bLarge*/ true, X, Y, Edge);
		case EIronveilUITexture::TouchFaceLargeFilled:
			return EvaluateTouchButton(EIronveilUITexture::TouchFaceFilled, /*bLarge*/ true, X, Y, Edge);
		case EIronveilUITexture::TouchStickBase:
			// A frame for the thumb, not a plate: hardly any glass.
			return EvaluateTouchFace(X, Y, { 0.0075f, 0.8f, 0.14f, 0.f, 0.f, true, 0.f }, Edge);
		case EIronveilUITexture::TouchStickBaseHeld:
			return EvaluateTouchFace(X, Y, { 0.01f, 0.95f, 0.24f, 0.f, 0.f, true, 0.f }, Edge);
		case EIronveilUITexture::TouchStickArc:
		{
			// Full for 35 degrees either way of the top and gone 20 further, so its ends melt into the base's line.
			const float Degrees = FMath::RadiansToDegrees(FMath::Abs(FMath::Atan2(X, -Y)));
			return White(RingCoverage(Distance, TouchRim, 0.02f, Edge) * (1.f - FMath::SmoothStep(35.f, 55.f, Degrees)));
		}
		case EIronveilUITexture::TouchStickThumb:
			return EvaluateTouchFace(X, Y, { 0.02f, 0.95f, 0.45f, 0.18f, 0.f, false, 0.f }, Edge);
		case EIronveilUITexture::TouchStickThumbHeld:
			// A bright, solid plate, plain on any ground: the ring's line does not run through it.
			return EvaluateTouchFace(X, Y, { 0.02f, 1.f, 1.f, 0.78f, 0.f, false, 0.f }, Edge);
		case EIronveilUITexture::ScopeLens:
			return EvaluateScope(U, V);
		case EIronveilUITexture::RedDot:
		{
			// A core burnt almost white, for autumn leaves are as red and orange as the light round it; then the red itself and
			// two units of its glow, on a breath of shade that parts it from pale ground.
			const FVector3f Red(1.f, 0.12f, 0.08f);
			const FTexel Shade = Tinted(Ink, 0.4f * (1.f - FMath::SmoothStep(0.44f, 0.72f, Distance)));
			const FTexel Glow = Tinted(Red, 0.8f * (1.f - FMath::SmoothStep(0.3f, 0.48f, Distance)));
			const FTexel Dot = Tinted(Red, Coverage(Distance - 0.3f, Edge));
			const FTexel Core = Tinted(FVector3f(1.f, 0.93f, 0.86f), 1.f - FMath::SmoothStep(0.12f, 0.24f, Distance));
			return Over(Core, Over(Dot, Over(Glow, Shade)));
		}
		case EIronveilUITexture::RedDotSight:
			return EvaluateSight(U, V);
		case EIronveilUITexture::Frame:
		{
			// Distances in texels, so the line is a line and a half wide however far the middle is stretched.
			constexpr float Radius = 4.f;
			const float HalfSize = 0.5f * FrameTextureSize - 0.5f;
			const float CornerX = FMath::Abs(X) * 0.5f * FrameTextureSize - HalfSize + Radius;
			const float CornerY = FMath::Abs(Y) * 0.5f * FrameTextureSize - HalfSize + Radius;
			const float Outside = FMath::Sqrt(FMath::Square(FMath::Max(CornerX, 0.f)) + FMath::Square(FMath::Max(CornerY, 0.f)))
				+ FMath::Min(FMath::Max(CornerX, CornerY), 0.f) - Radius;
			return White(FMath::Max(Coverage(FMath::Abs(Outside + 0.9f) - 0.75f, 1.f), 0.3f * Coverage(Outside, 1.f)));
		}
		case EIronveilUITexture::CutPlate:
		{
			// In texels as well. The line, one and a half wide, lies wholly inside the plate.
			constexpr float HalfPlate = 0.5f * FrameTextureSize;
			const float Outside = CutBoxDistance(X * HalfPlate, Y * HalfPlate, HalfPlate, HalfPlate, IronveilPlateArt::CutCorner);
			const float Line = Coverage(FMath::Abs(Outside + 0.75f) - 0.75f, 1.f);
			return Over(Tinted(FVector3f(0.74f, 0.75f, 0.74f), Line), Tinted(Ink, Coverage(Outside, 1.f)));
		}
		default:
			return White(1.f);
		}
	}

	FIntPoint GetTextureSize(EIronveilUITexture Texture)
	{
		switch (Texture)
		{
		case EIronveilUITexture::HorizontalFade: return FIntPoint(256, 4);
		case EIronveilUITexture::VerticalFade: return FIntPoint(4, 256);
		// Drawn nearly the full height of the screen, so its reticle's lines need the resolution.
		case EIronveilUITexture::ScopeLens: return FIntPoint(1000, 1040);
		case EIronveilUITexture::RedDot: return FIntPoint(64, 64);
		case EIronveilUITexture::RedDotSight: return FIntPoint(384, 672);
		case EIronveilUITexture::Frame:
		case EIronveilUITexture::CutPlate: return FIntPoint(FrameTextureSize, FrameTextureSize);
		// Drawn near their own size, so a fine line is not thinned out by the filter.
		case EIronveilUITexture::Ring:
		case EIronveilUITexture::TouchFace:
		case EIronveilUITexture::TouchFacePressed:
		case EIronveilUITexture::TouchFaceLit:
		case EIronveilUITexture::TouchFaceDimmed:
		case EIronveilUITexture::TouchFaceFilled:
		case EIronveilUITexture::TouchFaceBare:
		case EIronveilUITexture::TouchStickThumb:
		case EIronveilUITexture::TouchStickThumbHeld:
			return FIntPoint(128, 128);
		default: return FIntPoint(256, 256);
		}
	}
}

bool UIronveilUIResources::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

TCHAR IronveilIcons::ForWeapon(FName HudIcon)
{
	if (HudIcon == TEXT("Pistol"))
	{
		return Pistol;
	}
	if (HudIcon == TEXT("SMG"))
	{
		return SMG;
	}
	if (HudIcon == TEXT("Shotgun"))
	{
		return Shotgun;
	}
	if (HudIcon == TEXT("DMR"))
	{
		return DMR;
	}
	if (HudIcon == TEXT("Sniper"))
	{
		return Sniper;
	}
	return Rifle;
}

UTexture2D* UIronveilUIResources::GetItemPicture(const UItemDefinition& Item)
{
	UIronveilUIResources* Resources = Get();
	if (!Resources)
	{
		return nullptr;
	}
	UClass* ItemClass = Item.GetClass();
	if (const TObjectPtr<UTexture2D>* Known = Resources->ItemPictures.Find(ItemClass))
	{
		return Known->Get();
	}
	Resources->ItemPictures.Add(ItemClass, nullptr);
	const FSoftObjectPath Path = IronveilItemPresentation::GetPicturePath(Item);
	if (!Path.IsNull() && FPackageName::DoesPackageExist(Path.GetLongPackageName()))
	{
		Path.LoadAsync(FLoadSoftObjectPathAsyncDelegate::CreateWeakLambda(Resources, [Resources, ItemClass](const FSoftObjectPath&, UObject* Loaded)
		{
			Resources->ItemPictures.Add(ItemClass, Cast<UTexture2D>(Loaded));
		}));
	}
	return nullptr;
}

void UIronveilUIResources::Deinitialize()
{
	Textures.Reset();
	ItemPictures.Reset();
	BodyFamily.Reset();
	NarrowFamily.Reset();
	FiguresFamily.Reset();
	IconFamily.Reset();
	Super::Deinitialize();
}

UIronveilUIResources* UIronveilUIResources::Get()
{
	return GEngine ? GEngine->GetEngineSubsystem<UIronveilUIResources>() : nullptr;
}

const TSharedPtr<const FCompositeFont>& UIronveilUIResources::GetFamily(EIronveilFont Font)
{
	if (!bFontsLoaded)
	{
		bFontsLoaded = true;
		BodyFamily = MakeFamily({ { TEXT("Regular"), TEXT("Barlow-Regular.ttf") }, { TEXT("Medium"), TEXT("Barlow-Medium.ttf") }, { TEXT("SemiBold"), TEXT("Barlow-SemiBold.ttf") } }, true);
		NarrowFamily = MakeFamily({ { TEXT("Medium"), TEXT("BarlowSemiCondensed-Medium.ttf") }, { TEXT("SemiBold"), TEXT("BarlowSemiCondensed-SemiBold.ttf") },
			{ TEXT("Bold"), TEXT("BarlowSemiCondensed-Bold.ttf") } }, true);
		FiguresFamily = WithFigures(NarrowFamily, { { TEXT("Medium"), TEXT("IronveilFigures-Medium.ttf") }, { TEXT("SemiBold"), TEXT("IronveilFigures-SemiBold.ttf") },
			{ TEXT("Bold"), TEXT("IronveilFigures-Bold.ttf") } });
		IconFamily = MakeFamily({ { TEXT("Regular"), TEXT("GameIcons.ttf") } }, false);
	}

	switch (Font)
	{
	case EIronveilFont::NarrowMedium:
	case EIronveilFont::NarrowSemiBold:
		return NarrowFamily;
	case EIronveilFont::FiguresMedium:
	case EIronveilFont::FiguresSemiBold:
	case EIronveilFont::FiguresBold:
		return FiguresFamily;
	case EIronveilFont::Icon:
		return IconFamily;
	default:
		return BodyFamily;
	}
}

FSlateFontInfo UIronveilUIResources::GetFont(EIronveilFont Font, float Size)
{
	UIronveilUIResources* Resources = Get();
	const TSharedPtr<const FCompositeFont>* Family = Resources ? &Resources->GetFamily(Font) : nullptr;
	if (!Family || !Family->IsValid())
	{
		const FName Typeface = GetTypefaceName(Font);
		return FCoreStyle::GetDefaultFontStyle(Typeface == TEXT("SemiBold") || Typeface == TEXT("Bold") ? TEXT("Bold") : TEXT("Regular"), Size);
	}
	return FSlateFontInfo(*Family, Size, GetTypefaceName(Font));
}

FText UIronveilUIResources::GetIconText(TCHAR Glyph)
{
	return FText::AsCultureInvariant(FString::Chr(Glyph));
}

UTexture2D* UIronveilUIResources::GetTexture(EIronveilUITexture Texture)
{
	UIronveilUIResources* Resources = Get();
	return Resources ? Resources->FindOrCreateTexture(Texture) : nullptr;
}

UTexture2D* UIronveilUIResources::FindOrCreateTexture(EIronveilUITexture Texture)
{
	const int32 Index = static_cast<int32>(Texture);
	if (Index < 0 || Index >= static_cast<int32>(EIronveilUITexture::Count))
	{
		return nullptr;
	}
	if (Textures.Num() <= Index)
	{
		Textures.SetNum(static_cast<int32>(EIronveilUITexture::Count));
	}
	if (Textures[Index])
	{
		return Textures[Index];
	}

	const FIntPoint Size = GetTextureSize(Texture);
	// About one and a half texels of soft edge, in centred coordinates.
	const float Edge = 3.f / FMath::Max(Size.X, Size.Y);

	TArray<uint8> Pixels;
	Pixels.SetNumUninitialized(Size.X * Size.Y * 4);
	for (int32 Row = 0; Row < Size.Y; ++Row)
	{
		for (int32 Column = 0; Column < Size.X; ++Column)
		{
			const float U = (Column + 0.5f) / Size.X;
			const float V = (Row + 0.5f) / Size.Y;
			const FTexel Texel = EvaluateTexel(Texture, U * 2.f - 1.f, V * 2.f - 1.f, U, V, Edge);

			// PF_B8G8R8A8 byte order.
			uint8* Pixel = &Pixels[(Row * Size.X + Column) * 4];
			Pixel[0] = static_cast<uint8>(FMath::Clamp(Texel.Color.Z, 0.f, 1.f) * 255.f + 0.5f);
			Pixel[1] = static_cast<uint8>(FMath::Clamp(Texel.Color.Y, 0.f, 1.f) * 255.f + 0.5f);
			Pixel[2] = static_cast<uint8>(FMath::Clamp(Texel.Color.X, 0.f, 1.f) * 255.f + 0.5f);
			Pixel[3] = static_cast<uint8>(FMath::Clamp(Texel.Alpha, 0.f, 1.f) * 255.f + 0.5f);
		}
	}

	UTexture2D* Created = UTexture2D::CreateTransient(Size.X, Size.Y, PF_B8G8R8A8, NAME_None, Pixels);
	if (Created)
	{
		Created->SRGB = true;
		Created->Filter = TF_Bilinear;
		Created->LODGroup = TEXTUREGROUP_UI;
		Created->AddressX = TA_Clamp;
		Created->AddressY = TA_Clamp;
		Created->UpdateResource();
	}
	Textures[Index] = Created;
	return Created;
}

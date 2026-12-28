#include "IronveilMapConifers.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "HAL/PlatformTime.h"
#include "ImageUtils.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMapPhotos.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

namespace IronveilMapConifersDetail
{
	using FPin = FIronveilMaterialPin;
	namespace Cards = IronveilMapTreeCards;

	constexpr int32 BarkSection = 0;
	constexpr int32 BoughSection = 1;
	/** Bark and boughs sway together, weighted by the vertex alpha, as the broadleaves do (IronveilMapTrees). */
	constexpr float WindAmplitude = 16.f;
	constexpr float WindSpeed = 1.1f;

	/** A brightness as the eye reads it, as the linear value a vertex colour holds. */
	float Shade(float Value) { return FMath::Pow(FMath::Clamp(Value, 0.f, 1.2f), 2.2f); }

	// -------------------------------------------------------------------------------------------------------------------
	// The bough sheets (Tools/BuildConiferBoughs.py).

	/** One view of a bough on its sheet: its box, where the bough's foot lies in it from its left and top, and pixels a metre. */
	struct FView
	{
		FIntRect Box;
		int32 Left = 8;
		int32 Down = 0;
		float Scale = 300.f;
	};

	/** The three views of a bough; End may be missing (INDEX_NONE), Side the same as Plan for a small spray. */
	struct FBoughViews
	{
		int32 Plan = INDEX_NONE;
		int32 Side = INDEX_NONE;
		int32 End = INDEX_NONE;
	};

	struct FSheet
	{
		UTexture2D* Colour = nullptr;
		UTexture2D* Normal = nullptr;
		UMaterialInterface* Material = nullptr;
		int32 Size = 2048;
		TArray<FView> Views;
		/** For each view and pixel column, the first and last row with needles in it (from the box's top), Last < First when empty. */
		TArray<TArray<FIntPoint>> Columns;

		/** The bough's length in a view (m): from its foot to its last needle. */
		float Length(int32 View) const
		{
			const TArray<FIntPoint>& Rows = Columns[View];
			int32 Last = Rows.Num() - 1;
			while (Last > 0 && Rows[Last].Y < Rows[Last].X)
			{
				--Last;
			}
			return (Last - Views[View].Left) / Views[View].Scale;
		}

		/** How far above and below the stem the needles reach (m) between two places along it (m). */
		FVector2f Extent(int32 View, float From, float To) const
		{
			const FView& Cell = Views[View];
			const TArray<FIntPoint>& Rows = Columns[View];
			const int32 First = FMath::Clamp(FMath::FloorToInt(Cell.Left + From * Cell.Scale), 0, Rows.Num() - 2);
			const int32 Last = FMath::Clamp(FMath::CeilToInt(Cell.Left + To * Cell.Scale), First + 1, Rows.Num() - 1);
			int32 Top = Cell.Down;
			int32 Bottom = Cell.Down;
			for (int32 Column = First; Column <= Last; ++Column)
			{
				if (Rows[Column].Y >= Rows[Column].X)
				{
					Top = FMath::Min(Top, Rows[Column].X);
					Bottom = FMath::Max(Bottom, Rows[Column].Y + 1);
				}
			}
			return FVector2f(Cell.Down - Top, Bottom - Cell.Down) / Cell.Scale;
		}

		/** The sheet's UV at a place along the stem and above it (m). */
		FVector2f UV(int32 View, float Along, float Above) const
		{
			const FView& Cell = Views[View];
			const float X = FMath::Clamp(Cell.Box.Min.X + Cell.Left + Along * Cell.Scale, Cell.Box.Min.X + 1.f, Cell.Box.Max.X - 1.f);
			const float Y = FMath::Clamp(Cell.Box.Min.Y + Cell.Down - Above * Cell.Scale, Cell.Box.Min.Y + 1.f, Cell.Box.Max.Y - 1.f);
			return FVector2f(X, Y) / static_cast<float>(Size);
		}
	};

	/** The fir sheet's views, in the order of the tool's FIR_CELLS. */
	namespace FirView
	{
		enum { PlanA, PlanB, SideA, SideB, PlanC, PlanD, SideC, SideD, EndA, EndB, SprayE, SprayF, DeadA, DeadB, DeadC };
	}
	/** The pine sheet's views, in the order of the tool's PINE_CELLS. */
	namespace PineView
	{
		enum { PlanA, PlanB, SideA, SideB, EndA, EndB, SprayE, PlanC, SideC, Young };
	}

	TArray<FView> FirViews()
	{
		return {
			{ { 0, 0, 1024, 440 }, 8, 220, 325.f }, { { 1024, 0, 2048, 440 }, 8, 212, 312.f }, { { 0, 440, 1024, 700 }, 8, 48, 325.f }, { { 1024, 440, 2048, 700 }, 8, 44, 312.f },
			{ { 0, 700, 1024, 1140 }, 8, 220, 325.f }, { { 1024, 700, 2048, 1140 }, 8, 220, 430.f }, { { 0, 1140, 1024, 1400 }, 8, 48, 325.f }, { { 1024, 1140, 2048, 1400 }, 8, 50, 430.f },
			{ { 0, 1400, 512, 1724 }, 256, 60, 330.f }, { { 512, 1400, 1024, 1724 }, 256, 60, 330.f }, { { 1024, 1400, 1536, 1724 }, 8, 162, 350.f }, { { 1536, 1400, 2048, 1724 }, 8, 162, 350.f },
			{ { 0, 1724, 1024, 2048 }, 8, 162, 440.f }, { { 1024, 1724, 1536, 2048 }, 8, 162, 440.f }, { { 1536, 1724, 2048, 2048 }, 8, 162, 440.f } };
	}

	TArray<FView> PineViews()
	{
		return {
			{ { 0, 0, 1024, 820 }, 8, 400, 385.f }, { { 1024, 0, 2048, 820 }, 8, 390, 385.f }, { { 0, 820, 1024, 1260 }, 8, 260, 385.f }, { { 1024, 820, 2048, 1260 }, 8, 280, 385.f },
			{ { 0, 1260, 800, 1700 }, 410, 260, 372.f }, { { 800, 1260, 1600, 1700 }, 380, 280, 372.f }, { { 1600, 1260, 2048, 1700 }, 8, 220, 400.f },
			{ { 0, 1700, 700, 2048 }, 8, 180, 400.f }, { { 700, 1700, 1400, 2048 }, 8, 174, 400.f }, { { 1400, 1700, 2048, 2048 }, 8, 174, 400.f } };
	}

	UTexture2D* SaveTexture(const FString& Name, const FImage& Image, bool bNormals)
	{
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		UTexture2D* const Texture = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Image.SizeX, Image.SizeY, 1, 1, TSF_BGRA8, Image.RawData.GetData());
		Texture->SRGB = !bNormals;
		Texture->CompressionSettings = bNormals ? TC_Normalmap : TC_Default;
		Texture->LODGroup = bNormals ? TEXTUREGROUP_WorldNormalMap : TEXTUREGROUP_World;
		if (!bNormals)
		{
			// The needles keep their cover as they shrink, and their edges stay crisp.
			Texture->bDoScaleMipsForAlphaCoverage = true;
			Texture->AlphaCoverageThresholds = FVector4(0.f, 0.f, 0.f, 0.42f);
			Texture->MipGenSettings = TMGS_Sharpen4;
		}
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	}

	/** A sheet's image from the tool's folder, saved as an asset, or from the asset saved before where that folder is not on this machine. */
	UTexture2D* LoadImage(const FString& File, const FString& Name, bool bNormals, FImage& Out)
	{
		const FString Path = FPaths::ProjectDir() / TEXT("Local/Sources/Plants") / File;
		const EGammaSpace Gamma = bNormals ? EGammaSpace::Linear : EGammaSpace::sRGB;
		FImage Source;
		if (FPaths::FileExists(Path))
		{
			if (!FImageUtils::LoadImage(*Path, Source))
			{
				return nullptr;
			}
			// The file's own bytes: a PNG says nothing of its gamma, and a normal map must not be bent by one.
			Source.GammaSpace = Gamma;
			Source.CopyTo(Out, ERawImageFormat::BGRA8, Gamma);
			return SaveTexture(Name, Out, bNormals);
		}
		UTexture2D* const Saved = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%s.%s"), *(IronveilMapArt::ArtRoot / Name), *Name));
		if (!Saved || !Saved->Source.IsValid() || !Saved->Source.GetMipImage(Source, 0))
		{
			return nullptr;
		}
		Source.CopyTo(Out, ERawImageFormat::BGRA8, Gamma);
		return Saved;
	}

	bool LoadSheet(const TCHAR* Name, TArray<FView> Views, FSheet& Out)
	{
		FImage Colour;
		FImage Normal;
		const FString Asset = FString(TEXT("T_BD_Boughs_")) + Name;
		Out.Colour = LoadImage(FString::Printf(TEXT("Bough_%s.png"), Name), Asset, false, Colour);
		Out.Normal = LoadImage(FString::Printf(TEXT("Bough_%s_N.png"), Name), Asset + TEXT("_N"), true, Normal);
		if (!Out.Colour || !Out.Normal)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("The %s boughs' sheet is missing: run Tools/BuildConiferBoughs.py."), Name);
			return false;
		}
		Out.Size = static_cast<int32>(Colour.SizeX);
		Out.Views = MoveTemp(Views);
		const FColor* const Pixels = reinterpret_cast<const FColor*>(Colour.RawData.GetData());
		for (const FView& View : Out.Views)
		{
			TArray<FIntPoint>& Columns = Out.Columns.AddDefaulted_GetRef();
			Columns.Init(FIntPoint(MAX_int32, -1), View.Box.Width());
			for (int32 Row = 0; Row < View.Box.Height(); ++Row)
			{
				for (int32 Column = 0; Column < View.Box.Width(); ++Column)
				{
					if (Pixels[static_cast<int64>(View.Box.Min.Y + Row) * Out.Size + View.Box.Min.X + Column].A > 76)
					{
						Columns[Column].X = FMath::Min(Columns[Column].X, Row);
						Columns[Column].Y = Row;
					}
				}
			}
		}
		return true;
	}

	/** A direction squeezed into 16 bits, with a share of 1 in seven more under them: whole numbers a float holds exactly. */
	float PackWay(const FVector3f& Way, float Share)
	{
		const FVector2f Flat = FIronveilMeshBuilder::PackDirection(Way);
		auto Steps = [](float Value, int32 Most) { return static_cast<float>(FMath::Clamp(FMath::RoundToInt(Value * Most), 0, Most)); };
		return (Steps(Flat.X * 0.5f + 0.5f, 255) * 256.f + Steps(Flat.Y * 0.5f + 0.5f, 255)) * 128.f + Steps(Share, 127);
	}

	/** The longest bough PackWay's share of a length can tell (cm). */
	constexpr float LongestBough = 635.f;

	/** PackWay undone, on the graphics card: the direction, and the share. */
	const TCHAR* const UnpackWay = TEXT(R"(
		float High = floor(Packed / 128.0);
		float2 Flat = float2(floor(High / 256.0), 0.0);
		Flat.y = High - Flat.x * 256.0;
		Flat = Flat / 255.0 * 2.0 - 1.0;
		float3 Way = float3(Flat, 1.0 - abs(Flat.x) - abs(Flat.y));
		if (Way.z < 0.0)
		{
			Way.xy = (1.0 - abs(Flat.yx)) * float2(Flat.x >= 0.0 ? 1.0 : -1.0, Flat.y >= 0.0 ? 1.0 : -1.0);
		}
		return float4(normalize(Way), (Packed - High * 128.0) / 127.0);
	)");

	/**
	 * How a bough stands to the eye, at each vertex: how near it comes anywhere along its length (cm), and how far its card
	 * faces the eye (0 edge-on). Taken there and drawn out between them, both run on smoothly over the joints between
	 * triangles; from each triangle's own flat facing, whole ones went and left dead-straight edges (vegetation review 2).
	 */
	const TCHAR* const BoughSeen = TEXT(R"(
		float3 Run = Along.xyz * (Length * LONGEST);
		float On = clamp(-dot(Ray, Run) / max(dot(Run, Run), 1.0), -Share, 1.0 - Share);
		return float2(length(Ray + Run * On), dot(normalize(Facing), Ray / max(length(Ray), 1.0)));
	)");

	/**
	 * How much of a bough's needles to draw (0 to 1). The shadow stays whole. A card near edge-on fades out instead of
	 * smearing its needles into a streak, far off only when all but a line is left of it, or boughs come and go as the player
	 * walks. Close to the eye a bough thins needle by needle, the dark ones first and the
	 * bright ones last with its twigs, all along its length together, so that neither chips of needles nor a bare black
	 * stick hang in the air: what comes within two metres, and what hangs between the eye and the player, who would be
	 * lost behind it. Within an arm's length from whole to gone, so that few boughs at a time are seen half thinned.
	 * Kept: what a player landing behind it leaves of it (ClearOfSight).
	 */
	const TCHAR* const BoughFade = TEXT(R"(
		if (GetShadowReplaceState())
		{
			return 1.0;
		}
		float Away = length(Ray);
		float EdgeOn = saturate((abs(Seen.y) - lerp(0.12, 0.0, saturate((Away - 1200.0) / 2800.0))) * 6.0);
		if (Away > 900.0 && Kept >= 1.0)
		{
			return EdgeOn;
		}
		float Keep = min(saturate((Seen.x - 160.0) / 90.0), saturate((Away - 135.0) / 75.0));
		float Depth = max(dot(Ray, ResolvedView.ViewForward), 1.0);
		float2 Player = float2(dot(Ray, ResolvedView.ViewRight) / Depth + 0.19, max(dot(Ray, ResolvedView.ViewUp) / Depth + 0.05, 0.0));
		Keep = min(Keep, max(saturate((length(Player) - 0.13) / 0.17), saturate((Depth - 290.0) / 70.0)));
		Keep = min(Keep, Kept);
		float Light = sqrt(max(Needle.g, 0.0));
		float Goes = Needle.r > Needle.g * 1.05 && Light < 0.27 ? 0.4 : 1.0 - 0.65 * saturate((Light - 0.17) / 0.22);
		return EdgeOn * saturate((Keep * 1.3 - 0.15 - Goes) * 4.0 + 0.5);
	)");

	/**
	 * The boughs' master (M_BD_Boughs): masked two-sided foliage, the needles' own normals, every planted tree a little
	 * warmer or cooler, lighter or darker. Leaning to olive rather than blue: real conifers under a low sun.
	 */
	UMaterial* MakeBoughMaterial(const FSheet& Sheet, UTexture2D* Macro)
	{
		UMaterial* const Material = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_Boughs"));
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		Material->BlendMode = BLEND_Masked;
		Material->TwoSided = true;
		Material->OpacityMaskClipValue = 0.42f;
		Material->SetShadingModel(MSM_TwoSidedFoliage);
		FIronveilMaterialGraph Graph(*Material);
		const FPin Boughs = Graph.TextureParameter(TEXT("Leaves"), Sheet.Colour, Graph.TexCoord(0));
		Graph.SharpenNearLeaves(Boughs);
		const FPin Vertex = Graph.VertexColor();
		const FPin Random = Graph.PerInstanceRandom();
		const FPin Hue = Graph.Lerp(Graph.Color(FLinearColor(1.05f, 0.99f, 0.9f)), Graph.Color(FLinearColor(0.94f, 1.01f, 0.98f)), Random);
		const FPin Light = Graph.Lerp(Graph.Scalar(0.86f), Graph.Scalar(1.12f), Graph.Frac(Graph.Mul(Random, Graph.Scalar(7.13f))));
		const FPin Near = Graph.Mul(Graph.Mul(Graph.Mul(Boughs, Graph.Power({ Vertex.Expression, 0 }, 2.2f)), Graph.Mul(Hue, Light)), Graph.MacroVariation(Macro, 0.12f));
		// Worked out at each vertex and handed over in the third UVs.
		const FPin Albedo = Cards::TakeLand(Graph, Near, Graph.Mask(Graph.TexCoord(2), true, false));
		Graph.Output(Albedo, MP_BaseColor);
		// Sun through the needles, warmer than their colour: a crown against the light glows at its edge.
		Graph.Output(Graph.Mul(Albedo, Graph.Color(FLinearColor(1.f, 0.98f, 0.46f))), MP_SubsurfaceColor);
		Graph.Output(Graph.Mul({ Graph.TextureParameter(TEXT("LeavesNormal"), Sheet.Normal, Graph.TexCoord(0), true).Expression, 0 }, Graph.TwoSidedSign()), MP_Normal);
		// What AddBough packed into the second UVs, turned at each vertex into how the bough stands to the eye.
		Material->NumCustomizedUVs = 3;
		const FPin FromCamera = Graph.CameraRelativePosition();
		Graph.Output(Graph.Append(Cards::FromAbove(Graph, FromCamera), Graph.Scalar(0.f)), MP_CustomizedUVs2);
		const FPin Along = Graph.Custom(UnpackWay, { { TEXT("Packed"), Graph.Mask(Graph.TexCoord(1), true, false) } }, 4);
		const FPin Facing = Graph.Custom(UnpackWay, { { TEXT("Packed"), Graph.Mask(Graph.TexCoord(1), false, true) } }, 4);
		const FString SeenCode = FString(BoughSeen).Replace(TEXT("LONGEST"), *FString::Printf(TEXT("%.1f"), LongestBough));
		Graph.Output(Graph.Custom(*SeenCode, { { TEXT("Ray"), FromCamera }, { TEXT("Along"), Graph.LocalToWorldVector(Graph.Mask(Along, true, true, true)) },
			{ TEXT("Facing"), Graph.LocalToWorldVector(Graph.Mask(Facing, true, true, true)) }, { TEXT("Share"), Graph.Mask(Along, false, false, false, true) },
			{ TEXT("Length"), Graph.Mask(Facing, false, false, false, true) } }, 2), MP_CustomizedUVs1);
		const FPin Shown = Graph.Custom(BoughFade, { { TEXT("Seen"), Graph.TexCoord(1) }, { TEXT("Ray"), FromCamera }, { TEXT("Needle"), FPin(Boughs.Expression, 0) }, { TEXT("Kept"), Graph.ClearOfSight(FromCamera) } }, 1);
		Graph.Output(Graph.Mul({ Boughs.Expression, 4 }, Shown), MP_OpacityMask);
		Graph.Output(Graph.Scalar(1.f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.f), MP_Specular);
		Graph.Output(Graph.Wind({ Vertex.Expression, 4 }, WindAmplitude, WindSpeed, 1.f), MP_WorldPositionOffset);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/**
	 * The conifers' bark (M_BD_ConiferBark): the shared barks' colours and normals under the vertex tint, without any
	 * specular. The shared material's, small as it is, mirrors the sky at a glancing angle: it drew a pale line down both
	 * edges of every trunk and turned the shaded ones navy blue (vegetation review 1).
	 */
	UMaterial* MakeBarkMaterial(UTexture2D* Bark, UTexture2D* Normal, UTexture2D* Macro)
	{
		UMaterial* const Material = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_ConiferBark"));
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		FIronveilMaterialGraph Graph(*Material);
		const FPin UV = Graph.TexCoord(0);
		const FPin Vertex = Graph.VertexColor();
		const FPin Light = Graph.Lerp(Graph.Scalar(0.9f), Graph.Scalar(1.08f), Graph.PerInstanceRandom());
		const FPin Tint = Graph.Mul(Graph.Power({ Vertex.Expression, 0 }, 2.2f), Light);
		Graph.Output(Graph.Mul(Graph.Mul({ Graph.TextureParameter(TEXT("Bark"), Bark, UV).Expression, 0 }, Tint), Graph.MacroVariation(Macro, 0.1f)), MP_BaseColor);
		Graph.Output({ Graph.TextureParameter(TEXT("BarkNormal"), Normal, UV, /*bNormalMap*/ true).Expression, 0 }, MP_Normal);
		Graph.Output(Graph.Scalar(1.f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.f), MP_Specular);
		Graph.Output(Graph.Wind({ Vertex.Expression, 4 }, WindAmplitude, WindSpeed, 1.f), MP_WorldPositionOffset);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/** An instance of a bough or bark material, reading its own two textures by the parameters' names. */
	UMaterialInterface* MakeInstance(UMaterial* Parent, const FString& Name, const TCHAR* ColourName, UTexture* Colour, const TCHAR* NormalName, UTexture* Normal)
	{
		UPackage* const Package = Parent ? IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / Name, FPackageName::GetAssetPackageExtension()) : nullptr;
		if (!Package)
		{
			return nullptr;
		}
		UMaterialInstanceConstant* const Instance = NewObject<UMaterialInstanceConstant>(Package, *Name, RF_Public | RF_Standalone);
		Instance->SetParentEditorOnly(Parent);
		Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(ColourName), Colour);
		Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(NormalName), Normal);
		Instance->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Instance) ? Instance : nullptr;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// A tree as planned, before any level of detail: its stems and its boughs. Metres; +Z up.

	struct FStem
	{
		TArray<FVector3f> Points;
		TArray<float> Radii;
		/** Over the bark's colour at each point, as the eye reads it. */
		TArray<FLinearColor> Tints;
		int32 Sides = 8;
		/** The foot's spread into roots: how much wider at the ground, fading out within a metre. */
		float Flare = 0.f;
		float FlarePhase = 0.f;
		/** Snapped off: its end is splinters, not a point. */
		bool bBroken = false;
		/** Its bark's picture this much longer up the stem than it is wide, and carried this share of its width round for every metre up. */
		float Long = 1.f;
		float Twist = 0.f;
		/** Sway at its foot and at its end. */
		FVector2f Wind = FVector2f(0.f, 0.f);
	};

	struct FBough
	{
		FBoughViews Views;
		FVector3f Foot = FVector3f::ZeroVector;
		float Azimuth = 0.f;
		float Length = 1.f;
		/** Degrees above level at the foot, the middle and the tip. */
		FVector3f Pitch = FVector3f::ZeroVector;
		float Roll = 0.f;
		/** How far the two halves of the view from above hang down from the stem (radians). */
		float Roof = 0.5f;
		/** The side view drawn this much deeper. */
		float Hang = 1.f;
		float Mirror = 1.f;
		/** Brightness at the foot, deep in the crown; 1 at the tip. */
		float Inner = 0.4f;
		FLinearColor Tint = FLinearColor::White;
		/** What its light is shaped round: the crown's middle at its height. */
		FVector3f Axis = FVector3f::ZeroVector;
		/** Where along it the end view crosses; the second only near (negative: none). */
		FVector2f Ends = FVector2f(-1.f, -1.f);
		bool bSide = true;
		/** Part of the outline: kept at LOD 2. */
		bool bMain = true;
		float WindFoot = 0.05f;
	};

	struct FPlan
	{
		TArray<FStem> Stems;
		TArray<FBough> Boughs;
		float Height = 10.f;
	};

	/** How much of a plan a level of detail draws. */
	struct FDetail
	{
		int32 FewerSides = 0;
		/** Stems thinner than this at the foot (m) are left out. */
		float ThinnestStem = 0.f;
		/** No stem is drawn slimmer than this radius (m): finer than a pixel, a dead twig broke up into dots. */
		float Slimmest = 0.007f;
		int32 PointStep = 1;
		int32 Segments = 3;
		/** Boughs shorter than this (m) are drawn with a segment less. */
		float ShortUnder = 0.95f;
		int32 Ends = 2;
		/** Of the boughs, only the outline's, and this share of those, each this much wider. */
		bool bOutlineOnly = false;
		float Share = 1.f;
		float Grow = 1.f;
		/** The view from above as one flat strip instead of a folded one. Edge-on it vanishes, so only behind a tree's pictures. */
		bool bFlat = false;
		int32 SideSegments = 3;
		/** The side views; a shadow does without them. */
		bool bSides = true;
	};

	FVector3f AnySide(const FVector3f& Direction)
	{
		return FVector3f::CrossProduct(Direction, FVector3f(0.13f, 0.97f, 0.2f)).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::ForwardVector);
	}

	FVector3f AlongPoints(const TArray<FVector3f>& Points, float T)
	{
		const float At = FMath::Clamp(T, 0.f, 1.f) * (Points.Num() - 1);
		const int32 Index = FMath::Min(static_cast<int32>(At), Points.Num() - 2);
		return FMath::Lerp(Points[Index], Points[Index + 1], At - Index);
	}

	void AddStem(FIronveilMeshBuilder& Mesh, const FStem& Stem, const FDetail& Detail, float TileCm)
	{
		if (Stem.Radii[0] < Detail.ThinnestStem)
		{
			return;
		}
		const int32 Sides = FMath::Max(Stem.Sides - Detail.FewerSides, 3);
		TArray<int32> Kept;
		for (int32 Index = 0; Index < Stem.Points.Num() - 1; Index += Detail.PointStep)
		{
			Kept.Add(Index);
		}
		Kept.Add(Stem.Points.Num() - 1);
		const float Wraps = FMath::Max(1, FMath::RoundToInt(2.f * UE_PI * Stem.Radii[0] * 100.f / TileCm));
		FVector3f Side = AnySide((Stem.Points[1] - Stem.Points[0]).GetSafeNormal());
		float Length = 0.f;
		TArray<int32> Rings;
		TArray<int32> Previous;
		for (int32 K = 0; K < Kept.Num(); ++K)
		{
			const int32 Index = Kept[K];
			const FVector3f Point = Stem.Points[Index];
			const FVector3f Direction = (Stem.Points[FMath::Min(Index + 1, Stem.Points.Num() - 1)] - Stem.Points[FMath::Max(Index - 1, 0)]).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
			Side = (Side - Direction * FVector3f::DotProduct(Side, Direction)).GetSafeNormal(UE_SMALL_NUMBER, AnySide(Direction));
			const FVector3f Other = FVector3f::CrossProduct(Direction, Side);
			Length += K > 0 ? FVector3f::Distance(Point, Stem.Points[Kept[K - 1]]) : 0.f;
			const float Along = static_cast<float>(Index) / (Stem.Points.Num() - 1);
			const float Radius = FMath::Max(Stem.Radii[Index], Detail.Slimmest);
			const float Spread = Stem.Flare * FMath::Exp(-FMath::Max(Point.Z, 0.f) / 0.32f);
			Rings.Reset();
			for (int32 Step = 0; Step <= Sides; ++Step)
			{
				const float Angle = 2.f * UE_PI * Step / Sides;
				const FVector3f Out = Side * FMath::Cos(Angle) + Other * FMath::Sin(Angle);
				const float Lobe = 1.f + Spread * (1.f + 0.45f * FMath::Cos(4.f * Angle + Stem.FlarePhase) + 0.25f * FMath::Cos(7.f * Angle - Stem.FlarePhase))
					+ 0.03f * FMath::Cos(3.f * Angle + Stem.FlarePhase + Point.Z * 1.3f);
				FLinearColor Colour = Stem.Tints[Index];
				Colour = FLinearColor(Shade(Colour.R), Shade(Colour.G), Shade(Colour.B), FMath::Lerp(Stem.Wind.X, Stem.Wind.Y, Along * Along));
				const int32 Vertex = Mesh.AddVertex((Point + Out * (Radius * Lobe)) * 100.f, (Out + FVector3f(0.f, 0.f, Spread * 0.6f)).GetSafeNormal(), Colour,
					FVector2f(Wraps * Step / Sides + Length * Stem.Twist, -Length * 100.f / (TileCm * Stem.Long)));
				// The bark's right runs round the stem, its down along it to the foot.
				const FVector3f Round = Other * FMath::Cos(Angle) - Side * FMath::Sin(Angle);
				Mesh.SetTangent(Vertex, Round, FVector3f::DotProduct(FVector3f::CrossProduct(Out, Round), Direction) < 0.f ? 1.f : -1.f);
				Rings.Add(Vertex);
			}
			if (Previous.Num())
			{
				for (int32 Step = 0; Step < Sides; ++Step)
				{
					const float Angle = 2.f * UE_PI * (Step + 0.5f) / Sides;
					Mesh.AddQuad(BarkSection, Previous[Step], Previous[Step + 1], Rings[Step + 1], Rings[Step], Side * FMath::Cos(Angle) + Other * FMath::Sin(Angle));
				}
			}
			Previous = Rings;
			if (K == Kept.Num() - 1 && Stem.bBroken)
			{
				// Splinters: every other side stands up from the break, the rest falls into the hollow middle.
				const int32 Middle = Mesh.AddVertex((Point - Direction * Radius * 0.6f) * 100.f, Direction, FLinearColor(0.02f, 0.016f, 0.012f, Stem.Wind.Y), FVector2f(0.f, 0.f));
				for (int32 Step = 0; Step < Sides; ++Step)
				{
					const float Angle = 2.f * UE_PI * (Step + 0.5f) / Sides;
					const FVector3f Out = Side * FMath::Cos(Angle) + Other * FMath::Sin(Angle);
					const float Tall = Radius * (1.f + 1.6f * FMath::Frac(Step * 0.618f + Stem.FlarePhase));
					FLinearColor Pale = Mesh.GetVertices()[Rings[Step]].Color;
					const int32 Tip = Mesh.AddVertex((Point + Out * Radius * 0.85f + Direction * Tall) * 100.f, Out, Pale,
						FVector2f(Wraps * (Step + 0.5f) / Sides + Length * Stem.Twist, -(Length + Tall) * 100.f / (TileCm * Stem.Long)));
					Mesh.AddTriangle(BarkSection, Rings[Step], Rings[Step + 1], Tip, Out);
					Mesh.AddTriangle(BarkSection, Rings[Step], Rings[Step + 1], Tip, -Out);
					Mesh.AddTriangle(BarkSection, Rings[Step], Rings[Step + 1], Middle, Direction);
				}
			}
		}
	}

	/** Sets a card vertex's tangents: the painting's right, and which way its down runs in the world. */
	void SetPaint(FIronveilMeshBuilder& Mesh, int32 Vertex, const FVector3f& Right, const FVector3f& Down)
	{
		const FVector3f Normal = Mesh.GetVertices()[Vertex].Normal;
		Mesh.SetTangent(Vertex, Right, FVector3f::DotProduct(FVector3f::CrossProduct(Normal, Right), Down) < 0.f ? -1.f : 1.f);
	}

	void AddBough(FIronveilMeshBuilder& Mesh, const FSheet& Sheet, const FBough& Bough, const FDetail& Detail)
	{
		const float Natural = Sheet.Length(Bough.Views.Plan);
		const float Scale = Bough.Length / Natural;
		const int32 Segments = Bough.Length < Detail.ShortUnder ? FMath::Max(Detail.Segments - 1, 1) : Detail.Segments;

		// The stem's curve, bent evenly from pitch to pitch.
		constexpr int32 Steps = 12;
		const FVector3f Level(FMath::Cos(Bough.Azimuth), FMath::Sin(Bough.Azimuth), 0.f);
		auto PitchAt = [&Bough](float T) { return FMath::DegreesToRadians(Bough.Pitch.X * (1.f - T) * (1.f - 2.f * T) + 4.f * Bough.Pitch.Y * T * (1.f - T) + Bough.Pitch.Z * T * (2.f * T - 1.f)); };
		TArray<FVector3f, TInlineAllocator<Steps + 1>> Points = { Bough.Foot };
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			const float Pitch = PitchAt((Step + 0.5f) / Steps);
			Points.Add(Points.Last() + (Level * FMath::Cos(Pitch) + FVector3f::UpVector * FMath::Sin(Pitch)) * (Bough.Length / Steps));
		}
		auto At = [&Points](float T)
		{
			const float Place = FMath::Clamp(T, 0.f, 1.f) * Steps;
			const int32 Index = FMath::Min(static_cast<int32>(Place), Steps - 1);
			return FMath::Lerp(Points[Index], Points[Index + 1], Place - Index);
		};
		struct FFrame
		{
			FVector3f Along;
			FVector3f Left;
			FVector3f Up;
		};
		auto FrameAt = [&](float T)
		{
			const float Pitch = PitchAt(T);
			FFrame Frame;
			Frame.Along = Level * FMath::Cos(Pitch) + FVector3f::UpVector * FMath::Sin(Pitch);
			const FVector3f Flat(-Level.Y, Level.X, 0.f);
			const FVector3f Over = FVector3f::CrossProduct(Frame.Along, Flat);
			Frame.Left = Flat * FMath::Cos(Bough.Roll) + Over * FMath::Sin(Bough.Roll);
			Frame.Up = Over * FMath::Cos(Bough.Roll) - Flat * FMath::Sin(Bough.Roll);
			return Frame;
		};
		// Lit as part of the crown: outward and up, leaning a little to each card's own side.
		auto LightAt = [&Bough](const FVector3f& Point, const FVector3f& Lean)
		{
			const FVector3f Out = FVector3f(Point.X - Bough.Axis.X, Point.Y - Bough.Axis.Y, 0.f).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::ZeroVector);
			return (Out * 0.55f + FVector3f(0.f, 0.f, 0.6f) + Lean).GetSafeNormal();
		};
		auto ColourAt = [&Bough](float T, float Lower)
		{
			const float Bright = (Bough.Inner + (1.f - Bough.Inner) * FMath::Min(T * 1.25f, 1.f)) * (1.f - Lower);
			return FLinearColor(Shade(Bough.Tint.R * Bright), Shade(Bough.Tint.G * Bright), Shade(Bough.Tint.B * Bright), Bough.WindFoot + 0.3f * T * T * FMath::Min(Bough.Length / 2.5f, 1.2f));
		};
		// Which way the whole bough runs and how far along it a point is; which way a card faces there, and the bough's length.
		const FVector3f Run = Points.Last() - Points[0];
		auto DataAt = [&Run](float T, const FVector3f& Facing) { return FVector2f(PackWay(Run.GetSafeNormal(), T), PackWay(Facing, Run.Size() * 100.f / LongestBough)); };
		auto ReachAt = [&](int32 View, int32 Index, int32 Cuts)
		{
			// As far as the needles go halfway to the next cut on either side.
			const float Half = 0.5f / Cuts;
			const float T = static_cast<float>(Index) / Cuts;
			return Sheet.Extent(View, FMath::Max(T - Half, 0.f) * Natural, FMath::Min(T + Half, 1.f) * Natural);
		};

		// The view from above, folded along the stem.
		{
			const bool bFlat = Detail.bFlat;
			const float Roof = bFlat ? 0.f : Bough.Roof;
			int32 Before[3] = {};
			for (int32 Index = 0; Index <= Segments; ++Index)
			{
				const float T = static_cast<float>(Index) / Segments;
				const FFrame Frame = FrameAt(T);
				const FVector3f Center = At(T);
				FVector2f Reach = ReachAt(Bough.Views.Plan, Index, Segments);
				const float Wide = Scale * Detail.Grow;
				if (Bough.Mirror < 0.f)
				{
					Swap(Reach.X, Reach.Y);
				}
				const FVector3f Left = Center + (Frame.Left * FMath::Cos(Roof) - Frame.Up * FMath::Sin(Roof)) * (Reach.X * Wide);
				const FVector3f Right = Center - (Frame.Left * FMath::Cos(Roof) + Frame.Up * FMath::Sin(Roof)) * (Reach.Y * Wide);
				const FLinearColor Colour = ColourAt(T, 0.f);
				const float Along = T * Natural;
				int32 Now[3];
				Now[0] = Mesh.AddVertex(Left * 100.f, LightAt(Left, Frame.Left * 0.45f), Colour, Sheet.UV(Bough.Views.Plan, Along, Bough.Mirror * Reach.X));
				Now[1] = bFlat ? INDEX_NONE : Mesh.AddVertex(Center * 100.f, LightAt(Center, Frame.Up * 0.3f), Colour, Sheet.UV(Bough.Views.Plan, Along, 0.f));
				Now[2] = Mesh.AddVertex(Right * 100.f, LightAt(Right, Frame.Left * -0.45f), Colour, Sheet.UV(Bough.Views.Plan, Along, -Bough.Mirror * Reach.Y));
				for (int32 Edge = 0; Edge < 3; ++Edge)
				{
					if (Now[Edge] != INDEX_NONE)
					{
						SetPaint(Mesh, Now[Edge], Frame.Along, Frame.Left * -Bough.Mirror);
						Mesh.SetData(Now[Edge], DataAt(T, Frame.Up * FMath::Cos(Roof) + Frame.Left * (FMath::Sin(Roof) * (1.f - Edge))));
					}
				}
				if (Index > 0)
				{
					if (bFlat)
					{
						Mesh.AddQuad(BoughSection, Before[0], Now[0], Now[2], Before[2], Frame.Up);
					}
					else
					{
						Mesh.AddQuad(BoughSection, Before[0], Now[0], Now[1], Before[1], Frame.Up);
						Mesh.AddQuad(BoughSection, Before[1], Now[1], Now[2], Before[2], Frame.Up);
					}
				}
				FMemory::Memcpy(Before, Now, sizeof(Now));
			}
		}
		// The side view, hanging through it, swung a little off upright.
		if (Bough.bSide && Detail.bSides)
		{
			const int32 SideCuts = FMath::Min(Segments, Detail.SideSegments);
			int32 Before[2] = {};
			for (int32 Index = 0; Index <= SideCuts; ++Index)
			{
				const float T = static_cast<float>(Index) / SideCuts;
				const FFrame Frame = FrameAt(T);
				const FVector3f Center = At(T);
				const FVector2f Reach = ReachAt(Bough.Views.Side, Index, SideCuts);
				const float Down = Reach.Y * Scale * Bough.Hang;
				const FVector3f Top = Center + Frame.Up * (Reach.X * Scale);
				const FVector3f Bottom = Center - Frame.Up * Down + Frame.Left * (0.12f * Down * Bough.Mirror);
				const float Along = T * Natural;
				const int32 Now[2] = { Mesh.AddVertex(Top * 100.f, LightAt(Top, FVector3f::ZeroVector), ColourAt(T, 0.f), Sheet.UV(Bough.Views.Side, Along, Reach.X)),
					Mesh.AddVertex(Bottom * 100.f, LightAt(Bottom, FVector3f(0.f, 0.f, -0.25f)), ColourAt(T, 0.3f), Sheet.UV(Bough.Views.Side, Along, -Reach.Y)) };
				for (const int32 Vertex : Now)
				{
					SetPaint(Mesh, Vertex, Frame.Along, -Frame.Up);
					Mesh.SetData(Vertex, DataAt(T, Frame.Left));
				}
				if (Index > 0)
				{
					Mesh.AddQuad(BoughSection, Before[0], Now[0], Now[1], Before[1], Frame.Left);
				}
				FMemory::Memcpy(Before, Now, sizeof(Now));
			}
		}
		// The end view across it, leaning out to face whoever looks at the tree.
		for (int32 End = 0; End < Detail.Ends && Bough.Views.End != INDEX_NONE; ++End)
		{
			const float T = Bough.Ends[End];
			if (T < 0.f)
			{
				break;
			}
			const FView& View = Sheet.Views[Bough.Views.End];
			const FFrame Frame = FrameAt(T);
			if (Frame.Along.Z > 0.62f)
			{
				// Across a bough that stands up, it would lie flat: from the ground a loose shard over the crown.
				continue;
			}
			const FVector3f Center = At(T);
			const float Size = Scale * (1.24f - 0.9f * FMath::Max(T - 0.5f, 0.f));
			const float West = -View.Left / View.Scale;
			const float East = (View.Box.Width() - View.Left) / View.Scale;
			const float Above = View.Down / View.Scale;
			const float Below = -(View.Box.Height() - View.Down) / View.Scale;
			const FVector2f Corners[4] = { FVector2f(West, Above), FVector2f(East, Above), FVector2f(East, Below), FVector2f(West, Below) };
			int32 Vertices[4];
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const bool bLow = Corner >= 2;
				const float Drop = Corners[Corner].Y * Size * (bLow ? Bough.Hang : 1.f);
				const FVector3f Point = Center + Frame.Left * (-Corners[Corner].X * Bough.Mirror * Size) + Frame.Up * Drop - Frame.Along * (0.35f * (Drop - Above * Size));
				const FVector2f UV(FMath::Clamp((View.Box.Min.X + View.Left + Corners[Corner].X * View.Scale), View.Box.Min.X + 1.f, View.Box.Max.X - 1.f) / Sheet.Size,
					FMath::Clamp((View.Box.Min.Y + View.Down - Corners[Corner].Y * View.Scale), View.Box.Min.Y + 1.f, View.Box.Max.Y - 1.f) / Sheet.Size);
				Vertices[Corner] = Mesh.AddVertex(Point * 100.f, LightAt(Center + Frame.Along * 0.4f, FVector3f(0.f, 0.f, bLow ? -0.2f : 0.2f)), ColourAt(T, bLow ? 0.25f : 0.f), UV);
				SetPaint(Mesh, Vertices[Corner], Frame.Left * -Bough.Mirror, -Frame.Up);
				Mesh.SetData(Vertices[Corner], DataAt(T, Frame.Along + Frame.Up * 0.35f));
			}
			Mesh.AddQuad(BoughSection, Vertices[0], Vertices[1], Vertices[2], Vertices[3], Frame.Along);
		}
	}

	void BuildPlan(FIronveilMeshBuilder& Mesh, const FPlan& Plan, const FSheet& Sheet, float TileCm, const FDetail& Detail)
	{
		for (const FStem& Stem : Plan.Stems)
		{
			AddStem(Mesh, Stem, Detail, TileCm);
		}
		for (int32 Index = 0; Index < Plan.Boughs.Num(); ++Index)
		{
			// An even spread of them, the same ones every time.
			if ((Detail.bOutlineOnly && !Plan.Boughs[Index].bMain) || FMath::Frac(Index * 0.618034f) >= Detail.Share)
			{
				continue;
			}
			AddBough(Mesh, Sheet, Plan.Boughs[Index], Detail);
		}
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Firs.

	struct FFirDesign
	{
		int32 Seed = 1;
		float Height = 15.5f;
		/** Where the green crown starts. */
		float CrownFrom = 0.6f;
		/** How far its longest boughs reach. */
		float Reach = 3.1f;
		/** The crown's taper: under 1 full-shouldered, over 1 slender. */
		float Slim = 0.85f;
		/** The first whorls' distance apart; the last stand at half of it. */
		float Whorl = 0.8f;
		float Droop = 1.f;
		float Lean = 0.f;
		/** Its lowest boughs' hanging needles kept this far (m) off the ground, and up to 0.9 m more, each its own; 0 leaves them to brush it. */
		float Above = 0.f;
		/** The share of boughs broken off or never grown. */
		float Gaps = 0.06f;
		/** How much longer its boughs are toward the light than away from it. */
		float Asymmetry = 0.2f;
		/** The share of its large boughs thin and half bare. */
		float Sparse = 0.2f;
		/** Bare dead boughs: this share of all of them, and every one in this share of the crown from its top. */
		float Dead = 0.f;
		float DeadTop = 0.f;
		/** How uneven its whorls are, one long and the next short: 0 a clean cone. */
		float Ragged = 0.2f;
		/** Holes in the crown, a few whorls high on one side, where a neighbour stood or a storm broke its boughs. */
		int32 Holes = 1;
		/** Dead stubs and bare boughs left on the stem under the crown. */
		int32 Stubs = 0;
		/** The stem's radius at the ground, as a share of the height. */
		float Girth = 0.0155f;
		bool bBroken = false;
	};

	/**
	 * The fir's dark grey-brown bark up the stem, green with algae at the foot. Inside the crown, from CrownFrom up, a third
	 * darker and greener: as pale there as below, it ran down the needles as a bare stripe (plant review, 2026-12-25). No
	 * darker than that, for the crown's own shadow falls on it too, and together they made a black pole of it (vegetation
	 * review 1).
	 */
	FLinearColor FirBark(float Z, float CrownFrom = MAX_flt)
	{
		const float Foot = 1.f - FMath::SmoothStep(0.1f, 1.5f, Z);
		const float Within = FMath::SmoothStep(0.5f, 2.5f, Z - CrownFrom);
		return FMath::Lerp(FLinearColor(0.67f, 0.65f, 0.61f), FLinearColor(0.53f, 0.56f, 0.46f), Foot) * FMath::Lerp(FLinearColor::White, FLinearColor(0.7f, 0.72f, 0.65f), Within);
	}

	/** A dead twig-thin branch off a stem, kinked once or twice, tapering to nothing. */
	FStem DeadBranch(FRandomStream& Random, const FVector3f& From, float Azimuth, float Pitch, float Length, float Radius, const FLinearColor& Tint)
	{
		FStem Branch;
		Branch.Sides = Radius > 0.03f ? 5 : 3;
		const int32 Pieces = Length > 0.9f ? 4 : 2;
		FVector3f At = From;
		for (int32 Piece = 0; Piece <= Pieces; ++Piece)
		{
			const float T = static_cast<float>(Piece) / Pieces;
			Branch.Points.Add(At);
			Branch.Radii.Add(FMath::Max(Radius * (1.f - 0.85f * T), 0.004f));
			Branch.Tints.Add(Tint);
			Azimuth += Random.FRandRange(-0.35f, 0.35f);
			Pitch += Random.FRandRange(-14.f, 12.f);
			const float Rise = FMath::DegreesToRadians(Pitch);
			At += FVector3f(FMath::Cos(Azimuth) * FMath::Cos(Rise), FMath::Sin(Azimuth) * FMath::Cos(Rise), FMath::Sin(Rise)) * (Length / Pieces);
		}
		Branch.Wind = FVector2f(0.03f, 0.1f);
		return Branch;
	}

	/** A trunk of this height wandering a little and leaning, thinning to its top. */
	FStem Trunk(FRandomStream& Random, float Height, float Radius, float Taper, float Lean, float Wander, int32 Sides, TFunctionRef<FLinearColor(float)> BarkAt)
	{
		FStem Stem;
		Stem.Sides = Sides;
		Stem.Flare = 0.5f;
		Stem.FlarePhase = Random.FRandRange(0.f, 2.f * UE_PI);
		const float Phase = Random.FRandRange(0.f, 2.f * UE_PI);
		const float Toward = Random.FRandRange(0.f, 2.f * UE_PI);
		constexpr int32 Pieces = 14;
		for (int32 Piece = 0; Piece <= Pieces; ++Piece)
		{
			// Closer together at the foot, where the roots flare.
			const float T = Piece == 0 ? 0.f : FMath::Pow(static_cast<float>(Piece) / Pieces, 1.35f);
			const float Off = Lean * FMath::Pow(T, 1.5f);
			const float Z = Height * T - (Piece == 0 ? 0.25f : 0.f);
			Stem.Points.Add(FVector3f(FMath::Cos(Toward) * Off + Wander * FMath::Sin(T * 5.f + Phase) * T, FMath::Sin(Toward) * Off + Wander * FMath::Cos(T * 4.3f + Phase) * T, Z));
			Stem.Radii.Add(FMath::Max(Radius * FMath::Pow(1.f - T, Taper), 0.012f));
			Stem.Tints.Add(BarkAt(FMath::Max(Z, 0.f)));
		}
		Stem.Wind = FVector2f(0.f, 0.12f);
		return Stem;
	}

	/** A point on a trunk at a height, and its radius there. */
	FVector3f OnTrunk(const FStem& Stem, float Z, float* OutRadius = nullptr)
	{
		int32 Index = 0;
		while (Index + 2 < Stem.Points.Num() && Stem.Points[Index + 1].Z < Z)
		{
			++Index;
		}
		const float Alpha = FMath::Clamp((Z - Stem.Points[Index].Z) / FMath::Max(Stem.Points[Index + 1].Z - Stem.Points[Index].Z, 0.001f), 0.f, 1.f);
		if (OutRadius)
		{
			*OutRadius = FMath::Lerp(Stem.Radii[Index], Stem.Radii[Index + 1], Alpha);
		}
		return FMath::Lerp(Stem.Points[Index], Stem.Points[Index + 1], Alpha);
	}

	/** A value read off a curve of (place, value) points. */
	float Curve(std::initializer_list<FVector2f> Points, float At)
	{
		const FVector2f* Last = nullptr;
		for (const FVector2f& Point : Points)
		{
			if (At <= Point.X)
			{
				return Last ? FMath::Lerp(Last->Y, Point.Y, (At - Last->X) / FMath::Max(Point.X - Last->X, 0.0001f)) : Point.Y;
			}
			Last = &Point;
		}
		return Last->Y;
	}

	FPlan GrowFir(const FFirDesign& Design)
	{
		FRandomStream Random(Design.Seed);
		auto Range = [&Random](float Low, float High) { return Random.FRandRange(Low, High); };
		FPlan Plan;
		Plan.Height = Design.Height;
		const float Leader = FMath::Min(0.12f + 0.06f * Design.Height, 1.f);
		const bool bSmall = Design.Height < 6.f;
		FStem Stem = Trunk(Random, Design.Height, Design.Girth * Design.Height, 0.9f, Design.Lean, 0.012f * Design.Height, Design.Height > 6.f ? 10 : 6,
			[&Design, bSmall](float Z) { return bSmall ? FirBark(Z) * 0.88f : FirBark(Z, Design.CrownFrom); });
		if (Design.bBroken)
		{
			// The top snapped off where the stem is still as thick as an arm.
			Stem.Points.SetNum(Stem.Points.Num() - 2);
			Stem.Radii.SetNum(Stem.Points.Num());
			Stem.Tints.SetNum(Stem.Points.Num());
			Stem.bBroken = true;
		}
		const float StemTop = Stem.Points.Last().Z;

		const float Light = Range(0.f, 2.f * UE_PI);
		float Turn = Range(0.f, 2.f * UE_PI);
		struct FHole
		{
			float Azimuth = 0.f;
			/** Up the crown, from its foot 0 to its top 1. */
			float From = 0.f;
			float To = 0.f;
		};
		TArray<FHole, TInlineAllocator<3>> Holes;
		for (int32 Index = 0; Index < Design.Holes; ++Index)
		{
			// Mostly on the side away from the light.
			FHole& Hole = Holes.AddDefaulted_GetRef();
			Hole.Azimuth = Light + UE_PI + Index * 2.2f + Range(-0.7f, 0.7f);
			Hole.From = Range(0.08f, 0.62f);
			Hole.To = Hole.From + Range(0.1f, 0.2f);
		}
		auto InHole = [&Holes](float Azimuth, float H)
		{
			return Holes.ContainsByPredicate([&](const FHole& Hole) { return H > Hole.From && H < Hole.To && FMath::Cos(Azimuth - Hole.Azimuth) > 0.62f; });
		};
		auto Pose = [&](FBough& Bough, float Z, float Azimuth, float Length)
		{
			float Radius = 0.f;
			const FVector3f Middle = OnTrunk(Stem, Z, &Radius);
			Bough.Foot = Middle + FVector3f(FMath::Cos(Azimuth), FMath::Sin(Azimuth), 0.f) * (Radius * 0.5f);
			Bough.Azimuth = Azimuth;
			Bough.Length = Length;
			Bough.Axis = Middle;
			Bough.Mirror = Random.FRand() < 0.5f ? -1.f : 1.f;
			Bough.WindFoot = 0.12f * FMath::Square(Z / Design.Height);
		};
		const FBoughViews Large[] = { { FirView::PlanA, FirView::SideA, FirView::EndA }, { FirView::PlanB, FirView::SideB, FirView::EndB } };
		const FBoughViews Thin{ FirView::PlanC, FirView::SideC, INDEX_NONE };
		const FBoughViews Middling{ FirView::PlanD, FirView::SideD, FirView::EndA };
		const FBoughViews Sprays[] = { { FirView::SprayE, FirView::SprayE, FirView::EndA }, { FirView::SprayF, FirView::SprayF, FirView::EndB } };
		const FBoughViews Bare[] = { { FirView::DeadA, FirView::DeadA, INDEX_NONE }, { FirView::DeadB, FirView::DeadB, INDEX_NONE }, { FirView::DeadC, FirView::DeadC, INDEX_NONE } };

		float Z = Design.CrownFrom;
		while (Z < FMath::Min(Design.Height - 0.75f * Leader, StemTop - 0.05f))
		{
			const float H = (Z - Design.CrownFrom) / (Design.Height - Design.CrownFrom);
			const float Reach = Design.Reach * FMath::Pow(1.f - H, Design.Slim) * FMath::Min(1.f, 0.8f + 1.6f * H) + 0.22f * Leader;
			const float Spacing = Design.Whorl * (1.f - 0.52f * H);
			const int32 Count = H < 0.8f && Design.Height > 6.f ? 6 : 5;
			const float Whorl = Range(1.f - Design.Ragged, 1.f + 0.6f * Design.Ragged);
			Turn += 2.4f;
			// Each whorl, then the smaller boughs between it and the next.
			for (int32 Ring = 0; Ring < 2; ++Ring)
			{
				for (int32 Index = 0; Index < Count; ++Index)
				{
					if (Random.FRand() < Design.Gaps || (Ring == 1 && Random.FRand() > 0.78f))
					{
						continue;
					}
					const float Azimuth = Turn + (Index + Ring * 0.5f) * 2.f * UE_PI / Count + Range(-0.28f, 0.28f);
					const bool bHole = InHole(Azimuth, H);
					if (bHole && Random.FRand() < 0.6f)
					{
						continue;
					}
					const float Length = Reach * Range(0.8f, 1.16f) * Whorl * (bHole ? 0.55f : 1.f) * (1.f + Design.Asymmetry * FMath::Cos(Azimuth - Light)) * (Ring == 0 ? 1.f : Range(0.6f, 0.85f));
					// How far its needles hang under its stem, for its size.
					const float Under = 0.19f * Length;
					// All clear of the ground by the same, they ended in a cut line.
					const float Above = Design.Above > 0.f ? Design.Above + Range(0.f, 0.9f) : 0.f;
					const bool bLow = Above > 0.f && Z < Above + 2.f * Under;
					const float Place = FMath::Clamp(FMath::Max(Z + Range(-0.25f, 0.25f) * Spacing + (Ring == 1 ? 0.5f * Spacing : 0.f), bLow ? Above + Under : 0.1f), 0.1f, FMath::Min(Design.Height - 0.6f * Leader, StemTop));
					FBough Bough;
					Pose(Bough, Place, Azimuth, Length);
					float Pitch = Curve({ { 0.f, -26.f }, { 0.3f, -20.f }, { 0.6f, -6.f }, { 0.85f, 18.f }, { 1.f, 48.f } }, H) * (H < 0.6f ? Design.Droop : 1.f);
					// The lowest boughs hang no lower than Above, and never into the ground; a sapling's rest just above it.
					const float Clear = bSmall ? 0.12f * Length + 0.1f : (bLow ? Above + 1.2f * Under : 0.15f * Length + 0.5f);
					Pitch = FMath::Max(Pitch, FMath::RadiansToDegrees(FMath::Atan2(Clear - Place, Length * 0.95f)) + 4.f);
					Bough.Pitch = FVector3f(Pitch + 14.f + Range(-5.f, 5.f), Pitch + Range(-5.f, 5.f), Pitch + 16.f + Range(-6.f, 6.f));
					Bough.Roll = Range(-0.25f, 0.25f);
					Bough.Roof = Range(0.4f, 0.68f);
					Bough.Hang = Range(0.95f, 1.25f) * (bLow ? 0.8f : 1.f);
					// A sapling's crown is a metre deep and lets the light through: as dark inside as an old tree's, it stood in the
					// field as a black cone (plant review, 2026-12-25).
					Bough.Inner = bSmall ? 0.66f : 0.44f;
					const float Bright = Range(0.88f, 1.1f) * (Ring == 1 ? 0.93f : 1.f);
					Bough.Tint = FLinearColor(Bright * Range(0.97f, 1.04f), Bright, Bright * Range(0.94f, 1.03f));
					Bough.bMain = Ring == 0;
					// A sapling's crown stands at eye level, where the view from above is edge-on and only this one shows.
					Bough.bSide = bSmall || Length > 0.35f;
					const bool bBare = H > 1.f - Design.DeadTop || Random.FRand() < Design.Dead;
					if (bBare)
					{
						Bough.Views = Bare[Length > 1.5f ? 0 : 1 + Random.RandRange(0, 1)];
						Bough.Tint = FLinearColor(1.05f, 1.02f, 1.f) * Range(0.9f, 1.15f);
						Bough.Inner = 0.8f;
						Bough.Length *= 0.8f;
						Bough.Roof = 0.15f;
					}
					else if (Length > 2.f)
					{
						Bough.Views = Random.FRand() < Design.Sparse ? Thin : Large[Random.RandRange(0, 1)];
						Bough.Ends = FVector2f(0.4f, 0.78f);
					}
					else if (Length > 1.15f)
					{
						Bough.Views = Random.FRand() < Design.Sparse ? Thin : (Random.FRand() < 0.5f ? Middling : Large[Random.RandRange(0, 1)]);
						Bough.Ends = FVector2f(0.6f, -1.f);
					}
					else
					{
						// A sapling's low boughs are short ones already forked, not single sprays.
						Bough.Views = Length > (bSmall ? 0.4f : 0.8f) && Random.FRand() < (bSmall ? 0.75f : 0.35f) ? Middling : Sprays[Random.RandRange(0, 1)];
						// Whoever looks at the tree sees these end-on in front of its stem.
						Bough.Ends = FVector2f(Length > 0.3f * Leader + 0.25f ? 0.55f : -1.f, -1.f);
					}
					Plan.Boughs.Add(Bough);
				}
			}
			Z += Spacing * Range(0.88f, 1.12f);
		}
		if (!Design.bBroken && Design.DeadTop <= 0.f)
		{
			// The leader: sprays standing up round the stem's tip, and a last small whorl under them.
			for (int32 Index = 0; Index < 3; ++Index)
			{
				FBough Bough;
				Pose(Bough, Design.Height - Leader * (0.85f - 0.1f * Index), Index * 2.1f, Leader);
				Bough.Views = Sprays[Index % 2];
				Bough.Tint = FLinearColor(0.86f, 0.88f, 0.86f);
				Bough.Pitch = FVector3f(82.f, 86.f, 88.f);
				Bough.Roof = 0.f;
				Bough.Inner = 0.8f;
				Bough.bSide = bSmall;
				Plan.Boughs.Add(Bough);
			}
			for (int32 Index = 0; Index < 5; ++Index)
			{
				FBough Bough;
				Pose(Bough, Design.Height - Leader * 0.62f, Index * 1.26f + 0.4f, Leader * 0.5f);
				Bough.Views = Sprays[Index % 2];
				Bough.Tint = FLinearColor(0.88f, 0.9f, 0.88f);
				Bough.Pitch = FVector3f(40.f, 48.f, 60.f);
				Bough.Roof = 0.3f;
				Bough.Inner = 0.7f;
				Bough.bSide = bSmall;
				Plan.Boughs.Add(Bough);
			}
		}
		// Under the crown: boughs the forest's shade has killed, some whole and bare, most broken to stubs.
		const FLinearColor DeadTint(0.62f, 0.59f, 0.56f);
		for (int32 Index = 0; Index < Design.Stubs; ++Index)
		{
			const float Place = FMath::Lerp(1.3f, Design.CrownFrom + 0.6f, (Index + Range(0.f, 1.f)) / Design.Stubs);
			const float Azimuth = Index * 2.4f + Range(-0.6f, 0.6f);
			const float High = Place / FMath::Max(Design.CrownFrom, 1.f);
			if (Random.FRand() < 0.35f + 0.4f * High)
			{
				FBough Bough;
				Pose(Bough, Place, Azimuth, Range(0.8f, 1.1f + 1.1f * High));
				Bough.Views = Bare[Bough.Length > 1.4f ? 0 : 1 + Random.RandRange(0, 1)];
				Bough.Pitch = FVector3f(Range(-12.f, 8.f), Range(-24.f, -8.f), Range(-26.f, -6.f));
				Bough.Roof = 0.1f;
				Bough.Inner = 0.85f;
				Bough.Tint = FLinearColor(1.08f, 1.05f, 1.04f) * Range(0.9f, 1.12f);
				Plan.Boughs.Add(Bough);
			}
			else
			{
				float Radius = 0.f;
				const FVector3f From = OnTrunk(Stem, Place, &Radius);
				Plan.Stems.Add(DeadBranch(Random, From, Azimuth, Range(-18.f, 12.f), Radius + Range(0.12f, 0.6f), Range(0.012f, 0.024f), DeadTint));
			}
		}
		// The dead top keeps its last twigs: bare, it stood over the tree like a spike.
		constexpr int32 TopTwigs = 9;
		for (int32 Index = 0; Design.DeadTop > 0.f && Index < TopTwigs; ++Index)
		{
			const float H = (Index + Range(0.f, 1.f)) / TopTwigs;
			const FVector3f From = OnTrunk(Stem, Design.Height * FMath::Lerp(0.87f, 0.99f, H));
			Plan.Stems.Add(DeadBranch(Random, From, Index * 2.4f + Range(-0.5f, 0.5f), Range(-6.f, 34.f), Range(0.3f, 0.75f) * (1.f - 0.6f * H), 0.014f, DeadTint));
		}
		Plan.Stems.Insert(MoveTemp(Stem), 0);
		return Plan;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Scots pines.

	struct FPineDesign
	{
		int32 Seed = 1;
		float Height = 16.6f;
		/** Where the crown starts, as a share of the height. */
		float CrownFrom = 0.5f;
		float Reach = 2.9f;
		float Lean = 0.5f;
		float Wander = 0.12f;
		/** How many limbs each of its tiers has, from the lowest up. */
		TArray<int32> Tiers = { 4, 4, 4, 3, 3, 2 };
		/** Pads round its top. */
		int32 Top = 5;
		FVector2f Pads = FVector2f(1.8f, 2.3f);
		/** Limbs' rise: 1 as a tall forest pine's, less for an old spreading one. */
		float Rise = 1.f;
		float Girth = 0.0155f;
		/** How much longer its limbs are toward the light than away from it. */
		float Asymmetry = 0.15f;
	};

	/** A Scots pine's bark: grey-brown plates below, thin and orange above, changing over the third of the stem under the crown. */
	FLinearColor PineBark(float H)
	{
		return FMath::Lerp(FLinearColor(0.7f, 0.69f, 0.67f), FLinearColor(1.04f, 0.84f, 0.68f), FMath::SmoothStep(0.28f, 0.66f, H));
	}

	/**
	 * A clean trunk, and over its upper half a full crown: tiers of limbs to every side, each limb short and hidden by its
	 * own pads, with a little sky between the tiers. Limbs spread one by one up the stem, bare to a clump at their ends,
	 * were sticks with too few leaves (the owner, 2026-12-25). And all of a tier at one height, its pads flat, was a stack of
	 * shelves with the sky right through between them, from as far off as one sees a crown level (plant review 7): every
	 * other limb stands half a tier over its neighbours, and each tier over the gaps of the one below.
	 */
	FPlan GrowPine(const FPineDesign& Design)
	{
		FRandomStream Random(Design.Seed);
		auto Range = [&Random](float Low, float High) { return Random.FRandRange(Low, High); };
		FPlan Plan;
		Plan.Height = Design.Height;
		const float Height = Design.Height;
		const float StemTop = Height - 1.f;
		FStem Stem = Trunk(Random, StemTop, Design.Girth * Height, 0.72f, Design.Lean, Design.Wander, 10, [Height](float Z) { return PineBark(Z / Height); });
		const float HalfCrown = 0.5f * (1.f - Design.CrownFrom) * Height;
		FVector3f Middle = OnTrunk(Stem, Height - HalfCrown);
		Middle.Z = Height - 1.15f * HalfCrown;
		const FBoughViews Large[] = { { PineView::PlanA, PineView::SideA, PineView::EndA }, { PineView::PlanB, PineView::SideB, PineView::EndB } };
		const FBoughViews Small{ PineView::PlanC, PineView::SideC, INDEX_NONE };

		auto AddPad = [&](const FVector3f& At, float Azimuth, float Length, const FVector3f& Pitch, float Bright, bool bMain)
		{
			FBough Pad;
			Pad.Foot = At;
			Pad.Azimuth = Azimuth;
			Pad.Length = Length;
			Pad.Pitch = Pitch;
			const int32 View = Random.FRand() < 0.6f ? 0 : 1;
			Pad.Views = Length > 1.4f ? Large[View] : Small;
			Pad.Roll = Range(-0.35f, 0.35f);
			// Falling to both sides: a cushion of needles, not a plate, when it is seen from the side.
			Pad.Roof = Range(0.25f, 0.55f);
			Pad.Mirror = Random.FRand() < 0.5f ? -1.f : 1.f;
			Pad.Ends = FVector2f(0.5f, 0.85f);
			Pad.Axis = Middle;
			Pad.bMain = bMain;
			// Deep inside the crown a pad stands in the others' shade.
			const FVector3f Off = At + FVector3f(FMath::Cos(Azimuth), FMath::Sin(Azimuth), 0.f) * (Length * 0.5f) - Middle;
			const float Outside = FMath::Min(FVector3f(Off.X / Design.Reach, Off.Y / Design.Reach, Off.Z / HalfCrown).Size(), 1.1f);
			const float Shaded = Bright * (0.62f + 0.38f * Outside);
			// The scan's needles are a young tree's, paler than an old crown's: in the sun they washed out to sage.
			Pad.Tint = FLinearColor(0.84f, 0.87f, 0.78f) * Shaded;
			Pad.Inner = 0.5f;
			Pad.WindFoot = 0.12f * FMath::Square(At.Z / Height);
			Plan.Boughs.Add(Pad);
		};

		TArray<FStem> Limbs;
		float Turn = Range(0.f, 2.f * UE_PI);
		const float Light = Range(0.f, 2.f * UE_PI);
		const float Apart = Height * (0.93f - Design.CrownFrom) / FMath::Max(Design.Tiers.Num() - 1, 1);
		for (int32 Tier = 0; Tier < Design.Tiers.Num(); ++Tier)
		{
			const float H = static_cast<float>(Tier) / FMath::Max(Design.Tiers.Num() - 1, 1);
			const int32 Count = Design.Tiers[Tier];
			Turn += UE_PI / Count;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const float Out = Turn + Index * 2.f * UE_PI / Count + Range(-0.3f, 0.3f);
				const float Z = Height * FMath::Lerp(Design.CrownFrom, 0.93f, H) + Apart * (Index % 2 ? 0.25f : -0.25f) + Range(-0.25f, 0.25f);
				const float Uneven = Range(0.82f, 1.14f) * (1.f + Design.Asymmetry * FMath::Cos(Out - Light));
				const float Reach = Design.Reach * Curve({ { 0.f, 0.84f }, { 0.25f, 1.f }, { 0.55f, 0.88f }, { 0.8f, 0.62f }, { 1.f, 0.36f } }, H) * Uneven;
				const float Size = Range(Design.Pads.X, Design.Pads.Y) * (1.f - 0.22f * H);
				// As far as its last pad does not cover it.
				const float Length = FMath::Max(Reach - 0.62f * Size, 0.5f);
				const float Rise = Curve({ { 0.f, 4.f }, { 0.5f, 18.f }, { 1.f, 44.f } }, H) * Design.Rise + Range(-7.f, 7.f);
				FStem Limb;
				Limb.Sides = 4;
				constexpr int32 Pieces = 4;
				float StemRadius = 0.f;
				FVector3f At = OnTrunk(Stem, FMath::Min(Z, StemTop), &StemRadius);
				const float Radius = FMath::Min3(StemRadius * 0.5f, 0.018f + 0.012f * Length, 0.044f);
				float Azimuth = Out;
				for (int32 Piece = 0; Piece <= Pieces; ++Piece)
				{
					const float T = static_cast<float>(Piece) / Pieces;
					Limb.Points.Add(At);
					Limb.Radii.Add(Radius * (1.f - 0.72f * T));
					Limb.Tints.Add(PineBark(Z / Height) * FMath::Lerp(0.92f, 0.72f, T));
					Azimuth += Range(-0.22f, 0.22f);
					const float Lift = FMath::DegreesToRadians(Rise + 18.f * FMath::Square(T));
					At += FVector3f(FMath::Cos(Azimuth) * FMath::Cos(Lift), FMath::Sin(Azimuth) * FMath::Cos(Lift), FMath::Sin(Lift)) * (Length / Pieces);
				}
				Limb.Wind = FVector2f(0.12f * FMath::Square(Z / Height), 0.12f * FMath::Square(Z / Height) + 0.05f);
				const float Bright = Range(0.9f, 1.1f);
				// Pads from near the trunk to the limb's end, to either side by turns.
				constexpr float Places[] = { 0.4f, 0.72f, 1.f };
				for (int32 Pad = 0; Pad < UE_ARRAY_COUNT(Places); ++Pad)
				{
					const float T = Places[Pad];
					if (Pad == 0 && Length < 1.15f)
					{
						continue;
					}
					const bool bLeft = (Limbs.Num() + Pad) % 2 != 0;
					const float Aside = T < 1.f ? (bLeft ? 1.f : -1.f) * Range(0.4f, 0.95f) : Range(-0.25f, 0.25f);
					const float PadLength = Size * (Pad == 0 ? 0.9f : 1.f) * Range(0.92f, 1.08f);
					const float Lift = FMath::Lerp(2.f, 24.f, H) * Design.Rise + Range(-8.f, 8.f);
					const float PadBright = Bright * Range(0.94f, 1.06f);
					AddPad(AlongPoints(Limb.Points, T), FMath::Lerp(Out, Azimuth, T) + Aside, PadLength, FVector3f(Lift, Lift + 8.f, Lift + 24.f), PadBright, Pad > 0 && !bLeft);
				}
				Limbs.Add(MoveTemp(Limb));
			}
		}
		// The top: pads fanning from level to upright, rounding the crown off.
		const FVector3f Top = Stem.Points.Last();
		for (int32 Index = 0; Index < Design.Top; ++Index)
		{
			const float Lift = (30.f + 9.f * Index) * FMath::Lerp(0.75f, 1.f, Design.Rise);
			const float Length = Range(1.42f, 1.75f);
			const float Bright = Range(0.95f, 1.1f);
			AddPad(Top - FVector3f(0.f, 0.f, 0.125f * (Design.Top - 1 - Index)), Index * 2.4f + Turn, Length, FVector3f(Lift, Lift + 6.f, FMath::Min(Lift + 20.f, 88.f)), Bright, Index % 2 == 0);
		}
		Plan.Stems.Add(MoveTemp(Stem));
		Plan.Stems.Append(MoveTemp(Limbs));
		return Plan;
	}

	/** A pine of head height: whorls of upturned tufted boughs to the ground round a straight leader. */
	FPlan GrowYoungPine(int32 Seed, float Height)
	{
		FRandomStream Random(Seed);
		auto Range = [&Random](float Low, float High) { return Random.FRandRange(Low, High); };
		FPlan Plan;
		Plan.Height = Height;
		FStem Stem = Trunk(Random, Height - 0.25f, 0.014f * Height, 0.8f, 0.1f, 0.05f, 6, [](float Z) { return FLinearColor(0.7f, 0.6f, 0.52f); });
		const FLinearColor Needles(0.72f, 0.74f, 0.66f);
		float Turn = 0.f;
		for (float Z = 0.18f; Z < Height - 0.3f; Z += Range(0.3f, 0.42f))
		{
			const float H = Z / Height;
			Turn += 2.4f;
			for (int32 Index = 0; Index < 5; ++Index)
			{
				FBough Bough;
				Bough.Azimuth = Turn + Index * 1.257f + Range(-0.3f, 0.3f);
				Bough.Length = (0.36f * Height * FMath::Pow(1.f - H, 0.8f) + 0.25f) * Range(0.8f, 1.15f);
				Bough.Axis = OnTrunk(Stem, Z);
				Bough.Foot = Bough.Axis;
				const float Lift = FMath::Lerp(12.f, 52.f, H);
				Bough.Pitch = FVector3f(Lift, Lift + 6.f, Lift + 22.f);
				Bough.Views = { PineView::Young, PineView::Young, INDEX_NONE };
				Bough.Roll = Range(-0.4f, 0.4f);
				Bough.Roof = 0.15f;
				Bough.Mirror = Random.FRand() < 0.5f ? -1.f : 1.f;
				// Seen from arm's length against its own stem: any darker at the foot, its wood is black beside that.
				Bough.Inner = 0.85f;
				Bough.Tint = Needles * Range(0.92f, 1.12f);
				Bough.bMain = Index % 2 == 0;
				Bough.WindFoot = 0.05f;
				Plan.Boughs.Add(Bough);
			}
		}
		for (int32 Index = 0; Index < 3; ++Index)
		{
			FBough Bough;
			Bough.Azimuth = Index * 2.1f;
			Bough.Length = 0.6f;
			Bough.Foot = OnTrunk(Stem, Height - 0.55f);
			Bough.Axis = Bough.Foot;
			Bough.Pitch = FVector3f(74.f, 80.f, 86.f);
			Bough.Views = { PineView::Young, PineView::Young, INDEX_NONE };
			// Its cards stand up into the sun, where the others lie along it.
			Bough.Tint = Needles * 0.88f;
			Bough.Roof = 0.f;
			Bough.bSide = false;
			Bough.Inner = 0.8f;
			Plan.Boughs.Add(Bough);
		}
		Plan.Stems.Add(MoveTemp(Stem));
		return Plan;
	}

	struct FSnagDesign
	{
		int32 Seed = 1;
		/** Where it broke off, and how tall it had grown: the further apart, the thicker its broken top. */
		float Height = 12.f;
		float Grown = 17.f;
		float Radius = 0.25f;
		float Lean = 0.6f;
		/** Its limbs snapped to stubs, this share of them (and more up the stem) still a thin hanging branch. */
		int32 Stubs = 24;
		float Branches = 0.12f;
		/** Thick limbs broken off half way, with a twig or two left on them. */
		int32 Limbs = 3;
	};

	/** A long-dead conifer: a weathered trunk snapped off at the top, its limbs broken short, no two of a length. */
	FPlan GrowSnag(const FSnagDesign& Design)
	{
		FRandomStream Random(Design.Seed);
		auto Range = [&Random](float Low, float High) { return Random.FRandRange(Low, High); };
		FPlan Plan;
		Plan.Height = Design.Height;
		FStem Stem = Trunk(Random, Design.Grown, Design.Radius, 0.9f, Design.Lean * Design.Grown / Design.Height, 0.34f, 10, [](float Z)
		{
			const float Foot = 1.f - FMath::SmoothStep(0.1f, 1.6f, Z);
			// The wood's own colour, darker and a little green where it is damp.
			return FMath::Lerp(FLinearColor(0.82f, 0.82f, 0.82f), FLinearColor(0.68f, 0.7f, 0.63f), Foot);
		});
		while (Stem.Points.Last().Z > Design.Height)
		{
			Stem.Points.Pop();
			Stem.Radii.Pop();
			Stem.Tints.Pop();
		}
		Stem.bBroken = true;
		const float Top = Stem.Points.Last().Z;
		for (int32 Index = 0; Index < Design.Stubs; ++Index)
		{
			const float H = (Index + Range(0.f, 1.f)) / Design.Stubs;
			const float Z = FMath::Lerp(1.9f, Top - 0.3f, FMath::Pow(H, 0.75f));
			float StemRadius = 0.f;
			const FVector3f From = OnTrunk(Stem, Z, &StemRadius);
			const bool bLong = Random.FRand() < Design.Branches + 0.25f * H;
			const float Length = StemRadius + (bLong ? Range(0.65f, 1.45f) * (1.15f - 0.5f * H) : Range(0.12f, 0.6f));
			const float Azimuth = Index * 2.4f + Range(-0.6f, 0.6f);
			const FLinearColor Tint = FLinearColor(0.78f, 0.78f, 0.78f) * Range(0.84f, 1.08f);
			const FStem Branch = DeadBranch(Random, From, Azimuth, Range(-26.f, 14.f), Length, FMath::Min(StemRadius * (bLong ? 0.6f : 0.42f), bLong ? 0.08f : 0.038f), Tint);
			if (bLong)
			{
				for (int32 Twig = 0; Twig < 2; ++Twig)
				{
					Plan.Stems.Add(DeadBranch(Random, AlongPoints(Branch.Points, 0.4f + 0.28f * Twig), Azimuth + (Twig % 2 ? 0.9f : -0.9f) + Range(-0.3f, 0.3f), Range(-25.f, 20.f), Length * Range(0.2f, 0.42f), 0.012f, Tint));
				}
			}
			Plan.Stems.Add(Branch);
		}
		for (int32 Index = 0; Index < Design.Limbs; ++Index)
		{
			const float Z = Top * FMath::Lerp(0.46f, 0.92f, (Index + Range(0.2f, 0.8f)) / Design.Limbs);
			float StemRadius = 0.f;
			FStem Limb;
			Limb.Sides = 6;
			Limb.bBroken = true;
			Limb.FlarePhase = Range(0.f, 5.f);
			FVector3f At = OnTrunk(Stem, Z, &StemRadius);
			const float Radius = FMath::Clamp(StemRadius * 0.52f, 0.045f, 0.085f);
			const float Length = StemRadius + Range(0.8f, 2.3f);
			const FLinearColor Tint = FLinearColor(0.81f, 0.81f, 0.81f) * Range(0.88f, 1.04f);
			float Azimuth = Index * 2.2f + Range(-0.5f, 0.5f);
			// Out and then up, as a living limb grew, with an elbow in it; never so steep that it lies along the trunk.
			float Rise = Range(-4.f, 22.f);
			constexpr int32 Pieces = 4;
			for (int32 Piece = 0; Piece <= Pieces; ++Piece)
			{
				Limb.Points.Add(At);
				Limb.Radii.Add(Radius * (1.f - 0.42f * Piece / Pieces));
				Limb.Tints.Add(Tint);
				Azimuth += Range(-0.4f, 0.4f);
				Rise = FMath::Min(Rise + Range(-6.f, 20.f), 48.f);
				const float Lift = FMath::DegreesToRadians(Rise);
				At += FVector3f(FMath::Cos(Azimuth) * FMath::Cos(Lift), FMath::Sin(Azimuth) * FMath::Cos(Lift), FMath::Sin(Lift)) * (Length / Pieces);
			}
			Limb.Wind = FVector2f(0.03f, 0.05f);
			for (int32 Twig = 0; Twig < 3; ++Twig)
			{
				Plan.Stems.Add(DeadBranch(Random, AlongPoints(Limb.Points, 0.4f + 0.25f * Twig), Azimuth + (Twig % 2 ? 1.f : -1.f) * Range(0.5f, 1.2f), Range(-20.f, 40.f), Range(0.3f, 0.9f), Range(0.014f, 0.024f), Tint));
			}
			Plan.Stems.Add(MoveTemp(Limb));
		}
		Plan.Stems.Insert(MoveTemp(Stem), 0);
		for (FStem& Wood : Plan.Stems)
		{
			// The weathered wood's picture is twice as tall as wide, and its grain winds round the trunk as a dead conifer's
			// does: its last strips of bark then never stand one over the other.
			Wood.Long = 2.f;
			Wood.Twist = 0.23f;
		}
		return Plan;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// The set.

	enum class EStock : uint8
	{
		Fir,
		Pine,
		/** Bare dead wood. */
		Snag
	};

	/** What a design becomes on the map. */
	struct FTree
	{
		EMapMesh Kind = EMapMesh::Count;
		const TCHAR* Name = TEXT("");
		EStock Stock = EStock::Fir;
		FPlan Plan;
		/** The trunk's collision (cm); 0 for a sapling, which is walked through. */
		float TrunkRadius = 0.f;
		float TrunkHeight = 0.f;
		/** What CrownRadius says of it (m); 0: as far as it reaches. */
		float Room = 0.f;
		/** A sapling: walked through, and small enough that its pictures take over nearer. */
		bool bSapling = false;
		/** Its near mesh and its two pictures. */
		FIronveilMeshBuilder Near = FIronveilMeshBuilder(2);
		Cards::FCell Front;
		Cards::FCell Side;
	};

	TArray<FTree> PlanTrees()
	{
		TArray<FTree> Trees;
		auto Add = [&Trees](EMapMesh Kind, const TCHAR* Name, EStock Stock, FPlan&& Plan, float TrunkRadius, float TrunkHeight, float Room = 0.f)
		{
			FTree& Tree = Trees.AddDefaulted_GetRef();
			Tree.Kind = Kind;
			Tree.Name = Name;
			Tree.Stock = Stock;
			Tree.Plan = MoveTemp(Plan);
			Tree.TrunkRadius = TrunkRadius;
			Tree.TrunkHeight = TrunkHeight;
			Tree.Room = Room;
			Tree.bSapling = TrunkRadius <= 0.f;
		};
		auto Fir = [](TFunctionRef<void(FFirDesign&)> Set)
		{
			FFirDesign Design;
			Set(Design);
			return GrowFir(Design);
		};
		// Every grown tree's crown stands clear over a standing player's head (the owner, 2026-12-25: firs green to the ground
		// do not suit a game), on a slope and at the smallest the slice grows it (0.7) too: hence 4 m and more here, and clean
		// stems without stubs. Its room is the crown it had before that, so the woods keep their trees, no more of them and
		// each where it was.
		// Grown in the open: the first tall and even, the second lower, wide and slender-topped.
		Add(EMapMesh::Fir, TEXT("SM_BD_FirOpenA"), EStock::Fir, Fir([](FFirDesign& D) { D.Seed = 23; D.CrownFrom = 4.5f; D.Above = 4.1f; D.Reach = 3.3f; D.Whorl = 0.72f; D.Asymmetry = 0.12f; }), 26.f, 520.f, 3.484f);
		Add(EMapMesh::Fir2, TEXT("SM_BD_FirOpenB"), EStock::Fir, Fir([](FFirDesign& D) { D.Seed = 55; D.Height = 14.2f; D.CrownFrom = 4.6f; D.Above = 4.6f; D.Reach = 3.7f; D.Slim = 1.02f; D.Whorl = 0.74f; D.Droop = 1.1f; D.Gaps = 0.1f; D.Ragged = 0.26f; D.Holes = 2; D.Lean = 0.3f; }), 24.f, 500.f, 5.379f);
		// Grown in the forest: a long bare stem, the green only where the light is.
		Add(EMapMesh::Fir3, TEXT("SM_BD_FirForestA"), EStock::Fir, Fir([](FFirDesign& D) { D.Seed = 68; D.Height = 16.6f; D.CrownFrom = 6.2f; D.Reach = 2.7f; D.Slim = 0.72f; D.Gaps = 0.08f; D.Asymmetry = 0.24f; D.Ragged = 0.28f; D.Holes = 2; D.Sparse = 0.3f; D.Girth = 0.0142f; D.Lean = 0.3f; }), 25.f, 560.f, 3.236f);
		Add(EMapMesh::FirForest2, TEXT("SM_BD_FirForestB"), EStock::Fir, Fir([](FFirDesign& D) { D.Seed = 66; D.Height = 15.2f; D.CrownFrom = 5.2f; D.Above = 4.6f; D.Reach = 2.9f; D.Slim = 0.78f; D.Droop = 1.2f; D.Gaps = 0.12f; D.Asymmetry = 0.28f; D.Ragged = 0.3f; D.Sparse = 0.35f; D.Girth = 0.0142f; D.Lean = 0.5f; }), 23.f, 560.f, 4.125f);
		// Young and thin, reaching for a gap in the canopy. Its stem a third stouter than it grew at first: under a crown lifted
		// over a player's head it stood there as a bare pole beside trunks nearly three times as thick (plant review 6).
		Add(EMapMesh::FirThin, TEXT("SM_BD_FirThinA"), EStock::Fir, Fir([](FFirDesign& D) { D.Seed = 67; D.Height = 11.4f; D.CrownFrom = 4.4f; D.Above = 4.1f; D.Reach = 1.9f; D.Slim = 0.8f; D.Whorl = 0.56f; D.Gaps = 0.1f; D.Asymmetry = 0.25f; D.Ragged = 0.3f; D.Girth = 0.0165f; D.Lean = 0.3f; }), 18.f, 420.f, 2.282f);
		Add(EMapMesh::FirThin2, TEXT("SM_BD_FirThinB"), EStock::Fir, Fir([](FFirDesign& D) { D.Seed = 4; D.Height = 9.4f; D.CrownFrom = 4.3f; D.Above = 4.2f; D.Reach = 1.95f; D.Slim = 1.05f; D.Whorl = 0.52f; D.Gaps = 0.08f; D.Asymmetry = 0.24f; D.Ragged = 0.26f; D.Girth = 0.0175f; }), 15.f, 320.f, 1.862f);
		// Half dead: the crown thinned out, bare at the top, one of them snapped.
		Add(EMapMesh::FirHalfDead, TEXT("SM_BD_FirHalfDeadA"), EStock::Fir, Fir([](FFirDesign& D) { D.Seed = 97; D.Height = 14.6f; D.Ragged = 0.35f; D.CrownFrom = 3.6f; D.Reach = 2.4f; D.Slim = 0.7f; D.Gaps = 0.38f; D.Sparse = 0.85f; D.Dead = 0.3f; D.DeadTop = 0.3f; D.Stubs = 14; D.Girth = 0.0142f; D.Lean = 0.5f; }), 22.f, 540.f);
		Add(EMapMesh::FirHalfDead2, TEXT("SM_BD_FirHalfDeadB"), EStock::Fir, Fir([](FFirDesign& D) { D.Seed = 33; D.Height = 13.4f; D.Ragged = 0.35f; D.CrownFrom = 4.6f; D.Above = 4.2f; D.Reach = 2.6f; D.Slim = 0.6f; D.Whorl = 0.74f; D.Gaps = 0.16f; D.Sparse = 0.55f; D.Dead = 0.14f; D.Girth = 0.0165f; D.bBroken = true; }), 23.f, 520.f, 2.571f);

		auto Pine = [](TFunctionRef<void(FPineDesign&)> Set)
		{
			FPineDesign Design;
			Set(Design);
			return GrowPine(Design);
		};
		// The tall forest pine, and the old spreading one with a flatter, wider crown.
		Add(EMapMesh::TallPine, TEXT("SM_BD_ScotsPineA"), EStock::Pine, Pine([](FPineDesign& D) { D.Seed = 7; D.Reach = 2.7f; }), 26.f, 640.f, 4.75f);
		Add(EMapMesh::TallPine2, TEXT("SM_BD_ScotsPineB"), EStock::Pine, Pine([](FPineDesign& D) { D.Seed = 88; D.Height = 16.2f; }), 25.f, 640.f, 5.078f);
		Add(EMapMesh::PineOld, TEXT("SM_BD_ScotsPineOldA"), EStock::Pine, Pine([](FPineDesign& D) { D.Seed = 32; D.Height = 14.2f; D.CrownFrom = 0.45f; D.Reach = 3.7f; D.Lean = 0.7f; D.Wander = 0.22f; D.Tiers = { 5, 5, 4, 4, 2 }; D.Top = 6; D.Pads = FVector2f(1.9f, 2.5f); D.Rise = 0.55f; D.Girth = 0.0205f; D.Asymmetry = 0.22f; }), 29.f, 420.f, 6.439f);
		Add(EMapMesh::PineOld2, TEXT("SM_BD_ScotsPineOldB"), EStock::Pine, Pine([](FPineDesign& D) { D.Seed = 97; D.Height = 13.f; D.CrownFrom = 0.46f; D.Reach = 3.2f; D.Wander = 0.2f; D.Tiers = { 5, 5, 4, 4, 2 }; D.Top = 6; D.Pads = FVector2f(1.8f, 2.35f); D.Rise = 0.75f; D.Girth = 0.021f; D.Asymmetry = 0.12f; }), 28.f, 400.f, 6.036f);

		// Dead: one with thick limbs still on it, one snapped half way up, one a tall leaning pole that
		// still has its thin dead branches.
		Add(EMapMesh::Snag, TEXT("SM_BD_SnagA"), EStock::Snag, GrowSnag({ .Seed = 131, .Height = 12.2f, .Grown = 16.5f, .Radius = 0.26f, .Lean = 1.5f, .Stubs = 10, .Branches = 0.3f, .Limbs = 4 }), 25.f, 640.f);
		Add(EMapMesh::Snag2, TEXT("SM_BD_SnagB"), EStock::Snag, GrowSnag({ .Seed = 149, .Height = 8.6f, .Grown = 13.f, .Radius = 0.25f, .Lean = 0.35f, .Stubs = 14, .Limbs = 1 }), 25.f, 640.f);
		Add(EMapMesh::Snag3, TEXT("SM_BD_SnagC"), EStock::Snag, GrowSnag({ .Seed = 227, .Height = 15.8f, .Grown = 18.6f, .Radius = 0.215f, .Lean = 1.9f, .Stubs = 23, .Branches = 0.5f, .Limbs = 0 }), 22.f, 900.f);

		// Saplings, 1.6 to 4.6 m.
		Add(EMapMesh::FirSapling, TEXT("SM_BD_FirSaplingA"), EStock::Fir, Fir([](FFirDesign& D) { D.Seed = 163; D.Height = 1.7f; D.CrownFrom = 0.05f; D.Reach = 0.72f; D.Whorl = 0.22f; D.Girth = 0.012f; }), 0.f, 0.f);
		Add(EMapMesh::FirSapling2, TEXT("SM_BD_FirSaplingB"), EStock::Fir, Fir([](FFirDesign& D) { D.Seed = 179; D.Height = 2.9f; D.CrownFrom = 0.08f; D.Reach = 1.05f; D.Whorl = 0.3f; D.Asymmetry = 0.3f; D.Girth = 0.0105f; }), 0.f, 0.f);
		Add(EMapMesh::FirSapling3, TEXT("SM_BD_FirSaplingC"), EStock::Fir, Fir([](FFirDesign& D) { D.Seed = 191; D.Height = 4.6f; D.CrownFrom = 0.12f; D.Reach = 1.45f; D.Whorl = 0.38f; D.Girth = 0.0105f; }), 0.f, 0.f);
		Add(EMapMesh::PineSapling, TEXT("SM_BD_PineSapling"), EStock::Pine, GrowYoungPine(211, 2.8f), 0.f, 0.f);
		return Trees;
	}

	/**
	 * Kinds the slice no longer makes, and which of the others stands wherever one is still asked for: the weakest of the
	 * set, in a place too small to need them (plant review, 2026-12-25). In a sapling's stead stands nothing (Count): green
	 * to the ground, which does not suit a game (the owner, 2026-12-25), and cut down to the knee it was a flat star. The
	 * island goes on growing them all.
	 */
	struct FRetired
	{
		EMapMesh Kind;
		EMapMesh StandIn;
	};
	constexpr FRetired RetiredInSlice[] = { { EMapMesh::FirHalfDead, EMapMesh::FirHalfDead2 }, { EMapMesh::Snag3, EMapMesh::Snag }, { EMapMesh::TallPine, EMapMesh::TallPine2 },
		{ EMapMesh::FirSapling, EMapMesh::Count }, { EMapMesh::FirSapling2, EMapMesh::Count }, { EMapMesh::FirSapling3, EMapMesh::Count }, { EMapMesh::PineSapling, EMapMesh::Count } };

	/** A sapling drawn from straight above, and how far it reached (cm). */
	struct FFromAbove
	{
		Cards::FCell Picture;
		float Reach = 100.f;
	};

	/**
	 * A sapling's crown from above, lying level among its boughs: whoever drops in or stands on a roof saw its two upright
	 * pictures end-on, a flat dark star (vegetation review 2). From the ground it is edge-on and fades.
	 */
	void AddCrown(FIronveilMeshBuilder& Mesh, const FFromAbove& Crown, float Reach, float Height)
	{
		const Cards::FCell& Cell = Crown.Picture;
		const float Scale = Reach / Crown.Reach;
		int32 Corners[4];
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			const bool bRight = Corner == 1 || Corner == 2;
			const bool bDown = Corner >= 2;
			// The tree was tipped toward the viewer: up in the picture is its -Y.
			Corners[Corner] = Mesh.AddVertex(FVector3f((bRight ? 1.f : -1.f) * Cell.HalfWidth * Scale, -(bDown ? Cell.Foot : Cell.Top) * Scale, Height), FVector3f::UpVector, FLinearColor(1.f, 1.f, 1.f, 0.f),
				FVector2f(bRight ? Cell.UV.Max.X : Cell.UV.Min.X, bDown ? Cell.UV.Max.Y : Cell.UV.Min.Y));
			Mesh.SetTangent(Corners[Corner], FVector3f::ForwardVector, 1.f);
		}
		Mesh.AddQuad(2, Corners[0], Corners[1], Corners[2], Corners[3], FVector3f::UpVector);
	}

	/** How far a mesh reaches from its middle (cm). */
	float ReachOf(const FBox3f& Bounds)
	{
		return FMath::Max(FMath::Max(-Bounds.Min.X, Bounds.Max.X), FMath::Max(-Bounds.Min.Y, Bounds.Max.Y));
	}

	/** Shown from this near (cm) to the next: a mesh's screen size at a distance, for the usual field of view. */
	float ScreenAt(const FBox3f& Bounds, float Metres)
	{
		return FMath::Min(2.1f * Bounds.GetExtent().Size() / (FMath::Max(Metres, 1.f) * 100.f), 0.99f);
	}

	/**
	 * From how far (m) a grown tree is its pictures with its largest boughs standing out of them. At 34 a fir 27 m
	 * away was seen so, its needled tiers run together into soft lumps (2026-12-25).
	 */
	constexpr float PicturesFrom = 40.f;

	/**
	 * What casts a tree's shadow in its stead (FLibrary::ShadowCasters), for the shadows of a wood cost twice what its
	 * trees did: its trunk and some of its boughs, each one folded card, then fewer and wider ones, then its two pictures.
	 * It sways and changes level with the tree it stands for.
	 */
	UStaticMesh* BuildCaster(const TCHAR* Name, FPlan Plan, const FSheet& Sheet, float TileCm, const Cards::FCell (&Pictures)[2], const TArray<UMaterialInterface*>& Materials, bool bSapling, int32& OutTriangles)
	{
		for (FBough& Bough : Plan.Boughs)
		{
			// A hand lower than the boughs it stands for, or it would shade their own upper sides in patches.
			Bough.Foot.Z -= 0.15f * FMath::Min(Bough.Length, 1.f);
		}
		TArray<FIronveilMeshBuilder> LODs;
		LODs.Reserve(3);
		auto Boughs = [&](int32 Most, int32 FewerSides, float ThinnestStem)
		{
			FDetail Detail;
			Detail.FewerSides = FewerSides;
			Detail.ThinnestStem = ThinnestStem;
			Detail.PointStep = 3;
			Detail.Segments = 1;
			Detail.Ends = 0;
			Detail.bSides = false;
			Detail.Share = FMath::Min(static_cast<float>(Most) / FMath::Max(Plan.Boughs.Num(), 1), 1.f);
			// Fewer boughs, but as much shade.
			Detail.Grow = FMath::Clamp(FMath::InvSqrt(Detail.Share), 1.f, 1.6f);
			BuildPlan(LODs.Emplace_GetRef(3), Plan, Sheet, TileCm, Detail);
		};
		Boughs(bSapling ? 45 : 95, 4, 0.045f);
		Boughs(bSapling ? 22 : 50, 6, 0.1f);
		FIronveilMeshBuilder& Flat = LODs.Emplace_GetRef(3);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			Cards::AddCard(Flat, 2, Pictures[Side], FVector3f(0.f, 0.f, -10.f), Side * UE_HALF_PI, 1.f, false, FLinearColor::White);
		}
		OutTriangles = LODs[0].NumTriangles();
		const FBox3f Bounds = LODs[0].GetBounds();
		return IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / (FString(Name) + TEXT("_Shadow")), { &LODs[0], &LODs[1], &LODs[2] },
			{ 1.f, ScreenAt(Bounds, bSapling ? 12.f : 16.f), ScreenAt(Bounds, bSapling ? 20.f + 3.f * Plan.Height : PicturesFrom) }, Materials, EIronveilMeshCollision::None, FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true);
	}

	IronveilMapConifers::FFarWoods Far;
	TMap<EMapMesh, double> Reaches;
	TMap<EMapMesh, double> Feet;

	bool Build(UTexture2D* Macro, IronveilMapArt::FLibrary& Out)
	{
		const double Start = FPlatformTime::Seconds();
		FSheet Sheets[2];
		if (!LoadSheet(TEXT("Fir"), FirViews(), Sheets[0]) || !LoadSheet(TEXT("Pine"), PineViews(), Sheets[1]))
		{
			return false;
		}
		UMaterial* const Parent = MakeBoughMaterial(Sheets[0], Macro);
		Sheets[0].Material = MakeInstance(Parent, TEXT("MI_BD_Boughs_Fir"), TEXT("Leaves"), Sheets[0].Colour, TEXT("LeavesNormal"), Sheets[0].Normal);
		Sheets[1].Material = MakeInstance(Parent, TEXT("MI_BD_Boughs_Pine"), TEXT("Leaves"), Sheets[1].Colour, TEXT("LeavesNormal"), Sheets[1].Normal);
		// The barks the whole set shares (IronveilMapPlantTextures), each with its tile (cm), and the dead trees' own weathered
		// wood: the fir's bark, bleached, read as granite.
		struct FBark
		{
			const TCHAR* Name;
			float TileCm;
			UMaterialInterface* Material = nullptr;
			Cards::FSkin Skin;
		};
		FBark Barks[] = { { TEXT("Fir"), 80.f }, { TEXT("Pine"), 75.f }, { TEXT("Snag"), 80.f } };
		UMaterial* BarkParent = nullptr;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Barks); ++Index)
		{
			FBark& Bark = Barks[Index];
			UTexture* Colour = nullptr;
			UTexture* Normal = nullptr;
			bool bRead = false;
			if (static_cast<EStock>(Index) == EStock::Snag)
			{
				const FString File = FPaths::ProjectDir() / TEXT("Local/Sources/Plants/Bark_Snag");
				Colour = IronveilMapPhotos::ImportFile(File + TEXT(".png"), TEXT("T_BD_Photo_Bark_Snag"), 1024, IronveilMapPhotos::EUse::Color);
				Normal = IronveilMapPhotos::ImportFile(File + TEXT("_N.png"), TEXT("T_BD_Photo_Bark_Snag_N"), 1024, IronveilMapPhotos::EUse::Normal);
				bRead = Colour && Normal;
			}
			else
			{
				const FString Name = FString(TEXT("MI_BD_Bark_")) + Bark.Name;
				const UMaterialInterface* const Shared = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("%s.%s"), *(IronveilMapArt::ArtRoot / Name), *Name));
				bRead = Cards::ReadSkin(Shared, Bark.Skin) && Shared->GetTextureParameterValue(FMaterialParameterInfo(TEXT("Bark")), Colour) && Shared->GetTextureParameterValue(FMaterialParameterInfo(TEXT("BarkNormal")), Normal);
			}
			if (!bRead)
			{
				UE_LOG(LogIronveilContent, Error, TEXT("Conifers: the %s bark could not be read."), Bark.Name);
				return false;
			}
			BarkParent = BarkParent ? BarkParent : MakeBarkMaterial(Cast<UTexture2D>(Colour), Cast<UTexture2D>(Normal), Macro);
			Bark.Material = MakeInstance(BarkParent, FString(TEXT("MI_BD_ConiferBark_")) + Bark.Name, TEXT("Bark"), Colour, TEXT("BarkNormal"), Normal);
			if (!Bark.Material)
			{
				return false;
			}
		}
		Cards::FSkin BoughSkins[2];
		for (int32 Index = 0; Index < 2; ++Index)
		{
			if (!Cards::ReadSkin(Sheets[Index].Material, BoughSkins[Index]))
			{
				UE_LOG(LogIronveilContent, Error, TEXT("Conifers: the boughs' material could not be made."));
				return false;
			}
		}

		// The near trees, and their pictures: 256 x 512 cells in the atlas's upper three rows, two sides of each tree; the
		// saplings' at a quarter of that in the last row's right half, under the broadleaves'. The smallest needs no more than
		// half of its own, and leaves room for a fir and a pine from above.
		TArray<FTree> Trees = PlanTrees();
		TConstArrayView<FRetired> Retired;
		if (IronveilMapArt::ArtRoot == IronveilMapArt::SliceArtRoot)
		{
			Retired = RetiredInSlice;
			Trees.RemoveAll([Retired](const FTree& Tree) { return Retired.ContainsByPredicate([&Tree](const FRetired& Gone) { return Gone.Kind == Tree.Kind; }); });
		}
		constexpr int32 AtlasSize = 2048;
		const FIntPoint CellSize(256, 512);
		Cards::FAtlas Atlas(AtlasSize);
		Far = IronveilMapConifers::FFarWoods();
		TArray<Cards::FTree> Portraits;
		FFromAbove Crowns[2];
		int32 NextCell = 0;
		int32 NextSmall = 0;
		for (FTree& Tree : Trees)
		{
			const int32 Stock = static_cast<int32>(Tree.Stock);
			BuildPlan(Tree.Near, Tree.Plan, Sheets[FMath::Min(Stock, 1)], Barks[Stock].TileCm, FDetail());
			if (Tree.Stock == EStock::Snag)
			{
				continue;
			}
			Cards::FTree Portrait;
			Portrait.Mesh = &Tree.Near;
			Portrait.Skins = { &Barks[Stock].Skin, &BoughSkins[Stock] };
			if (Tree.bSapling)
			{
				// It stands in the open, where nothing dark is behind it: against the sun, on a phone, a fir's picture was a
				// black cone (sRGB 7 of 255). Drawn as light as the near sapling, without the dusk a grown crown has.
				Portrait.Light = Tree.Stock == EStock::Fir ? 1.7f : 1.f;
				auto SmallAt = [&CellSize](int32 Place) { return FIntPoint(1024 + Place * CellSize.X / 2, 3 * CellSize.Y + CellSize.Y / 2); };
				const FIntPoint Half(CellSize.X / 2, CellSize.Y / 4);
				const bool bSmallest = Tree.Kind == EMapMesh::FirSapling;
				for (int32 Side = 0; Side < 2; ++Side)
				{
					const FIntPoint Corner = SmallAt(NextSmall) + FIntPoint(0, bSmallest ? Side * Half.Y : 0);
					(Side == 0 ? Tree.Front : Tree.Side) = Atlas.Draw(MakeArrayView(&Portrait, 1), Side * UE_HALF_PI, FIntRect(Corner, Corner + (bSmallest ? Half : CellSize / 2)));
					NextSmall += bSmallest ? Side : 1;
				}
				if (Tree.Kind == EMapMesh::FirSapling2 || Tree.Kind == EMapMesh::PineSapling)
				{
					FFromAbove& Crown = Crowns[Stock];
					Crown.Reach = ReachOf(Tree.Near.GetBounds());
					Portrait.Transform = FTransform3f(FQuat4f(FVector3f::ForwardVector, -UE_HALF_PI));
					const FIntPoint Corner = SmallAt(7) + FIntPoint(0, Stock * Half.Y);
					Crown.Picture = Atlas.Draw(MakeArrayView(&Portrait, 1), 0.f, FIntRect(Corner, Corner + Half), -Crown.Reach);
				}
				continue;
			}
			for (int32 Side = 0; Side < 2; ++Side, ++NextCell)
			{
				const FIntPoint Corner(NextCell % 8 * CellSize.X, NextCell / 8 * CellSize.Y);
				(Side == 0 ? Tree.Front : Tree.Side) = Atlas.Draw(MakeArrayView(&Portrait, 1), Side * UE_HALF_PI, FIntRect(Corner, Corner + CellSize), -20.f, /*bTufts*/ Tree.Stock == EStock::Pine);
			}
			// Each card bent to pass through the trunk where it leans: flat, the two crossed at the foot alone, and a crooked
			// pine seen between them had two trunks.
			for (int32 Row = 0; Row < 3; ++Row)
			{
				constexpr float Heights[] = { 0.f, Cards::FCell::Waist, 1.f };
				const FVector3f Trunk = OnTrunk(Tree.Plan.Stems[0], FMath::Lerp(Tree.Front.Foot, Tree.Front.Top, Heights[Row]) / 100.f) * 100.f;
				Tree.Front.Forward[Row] = Trunk.Y;
				Tree.Side.Forward[Row] = -Trunk.X;
			}
			Portraits.Add(Portrait);
			Far.Conifers.Emplace(Tree.Front, Tree.Side);
		}
		checkf(NextCell <= 24 && NextSmall <= 7, TEXT("The conifers' pictures run out of their part of the atlas."));

		// Four of the broadleaves beside them in the last row, for the far woods: one maple among oaks and a birch, for the
		// haze turns a hillside of orange maples pink (gate 1).
		constexpr EMapMesh LeafyKinds[] = { EMapMesh::TreeBroad, EMapMesh::Banyan, EMapMesh::Birch2, EMapMesh::TreeRain };
		FIronveilMeshBuilder LeafyMeshes[UE_ARRAY_COUNT(LeafyKinds)];
		Cards::FSkin LeafySkins[UE_ARRAY_COUNT(LeafyKinds)][2];
		TArray<Cards::FTree> LeafyPortraits;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(LeafyKinds); ++Index)
		{
			const UStaticMesh* const Mesh = Out.Mesh(LeafyKinds[Index]);
			if (!Cards::ReadMesh(Mesh, LeafyMeshes[Index]))
			{
				UE_LOG(LogIronveilContent, Warning, TEXT("Conifers: broadleaf %d has no mesh to picture for the far woods."), Index);
				continue;
			}
			Cards::FTree Portrait;
			Portrait.Mesh = &LeafyMeshes[Index];
			for (int32 Section = 0; Section < 2; ++Section)
			{
				Portrait.Skins.Add(Cards::ReadSkin(Mesh->GetMaterial(Section), LeafySkins[Index][Section]) ? &LeafySkins[Index][Section] : nullptr);
			}
			const FIntPoint Corner(1024 + Index * CellSize.X, 3 * CellSize.Y);
			Far.Broadleaves.Add(Atlas.Draw(MakeArrayView(&Portrait, 1), 0.f, FIntRect(Corner, Corner + FIntPoint(CellSize.X, CellSize.Y / 2))));
			LeafyPortraits.Add(Portrait);
		}
		// Whole stands some 40 m long: tall trees behind, younger ones closing the gaps between their stems in front, a few
		// broadleaves in two of them.
		FRandomStream Random(2203);
		for (int32 Stand = 0; Stand < 4; ++Stand)
		{
			TArray<Cards::FTree> Row;
			constexpr int32 Tall = 14;
			constexpr int32 Count = 30;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const bool bLeafy = LeafyPortraits.Num() && Stand >= 2 && Random.FRand() < 0.3f;
				Cards::FTree& Tree = Row.Add_GetRef(bLeafy ? LeafyPortraits[Random.RandRange(0, LeafyPortraits.Num() - 1)] : Portraits[Random.RandRange(0, Portraits.Num() - 1)]);
				const bool bTall = Index < Tall;
				const float Across = FMath::Lerp(-1850.f, 1850.f, bTall ? (Index + 0.5f) / Tall : (Index - Tall + 0.5f) / (Count - Tall)) + Random.FRandRange(-120.f, 120.f);
				// The card is seen from +Y.
				const float Toward = bTall ? Random.FRandRange(-600.f, 100.f) : Random.FRandRange(150.f, 800.f);
				Tree.Transform = FTransform3f(FQuat4f(FVector3f::UpVector, Random.FRandRange(0.f, 2.f * UE_PI)), FVector3f(Across, Toward, Random.FRandRange(-120.f, 60.f)),
					FVector3f(bTall ? Random.FRandRange(0.82f, 1.12f) : Random.FRandRange(0.42f, 0.78f)));
			}
			const FIntPoint Corner(Stand % 2 * 512, 3 * CellSize.Y + Stand / 2 * 256);
			Far.Stands.Add(Atlas.Draw(Row, 0.f, FIntRect(Corner, Corner + FIntPoint(512, 256)), 0.f));
		}
		UTexture2D* AtlasColour = nullptr;
		UTexture2D* AtlasNormal = nullptr;
		if (!Atlas.Save(TEXT("T_BD_TreeCards"), AtlasColour, AtlasNormal))
		{
			return false;
		}
		Far.Material = Cards::MakeMaterial(AtlasColour, AtlasNormal, Macro);
		if (!Far.Material)
		{
			return false;
		}

		// Each tree at four levels, by how far away it is seen: near, then coarser cards in the same places, then its
		// pictures with its largest boughs standing out of them, then its pictures alone.
		FDetail Middle;
		Middle.FewerSides = 3;
		Middle.ThinnestStem = 0.013f;
		Middle.Slimmest = 0.014f;
		Middle.PointStep = 2;
		Middle.Segments = 2;
		// Most of what the woods' shadows cost is trees at this level.
		Middle.ShortUnder = 1.8f;
		Middle.SideSegments = 1;
		Middle.Ends = 1;
		FDetail Distant;
		Distant.ThinnestStem = 100.f;
		Distant.Segments = 1;
		Distant.Ends = 0;
		Distant.bOutlineOnly = true;
		Distant.Share = 0.45f;
		Distant.Grow = 1.1f;
		Distant.bFlat = true;
		FDetail BareFar;
		BareFar.FewerSides = 5;
		BareFar.ThinnestStem = 0.024f;
		BareFar.Slimmest = 0.03f;
		BareFar.PointStep = 3;
		FDetail BarePole = BareFar;
		BarePole.FewerSides = 7;
		BarePole.ThinnestStem = 0.1f;
		BarePole.PointStep = 7;
		bool bOk = true;
		for (FTree& Tree : Trees)
		{
			const int32 Stock = static_cast<int32>(Tree.Stock);
			const FSheet& Sheet = Sheets[FMath::Min(Stock, 1)];
			const FBox3f Bounds = Tree.Near.GetBounds();
			const bool bPictures = Tree.Stock != EStock::Snag;
			const int32 Sections = bPictures ? 3 : (Tree.Stock == EStock::Snag ? 1 : 2);
			TArray<FIronveilMeshBuilder> LODs;
			TArray<float> Sizes = { 1.f };
			LODs.Reserve(4);
			auto Level = [&](const FDetail& Detail, float From, bool bCards)
			{
				FIronveilMeshBuilder& Mesh = LODs.Emplace_GetRef(Sections);
				if (LODs.Num() > 1)
				{
					Sizes.Add(ScreenAt(Bounds, From));
				}
				if (!bCards || Detail.bOutlineOnly)
				{
					BuildPlan(Mesh, Tree.Plan, Sheet, Barks[Stock].TileCm, Detail);
				}
				if (bCards)
				{
					Cards::AddCard(Mesh, 2, Tree.Front, FVector3f::ZeroVector, 0.f, 1.f, false, FLinearColor::White);
					Cards::AddCard(Mesh, 2, Tree.Side, FVector3f::ZeroVector, UE_HALF_PI, 1.f, false, FLinearColor::White);
				}
				if (bCards && Tree.bSapling)
				{
					AddCrown(Mesh, Crowns[Stock], ReachOf(Bounds), 0.3f * Bounds.Max.Z);
				}
			};
			Level(FDetail(), 0.f, false);
			Level(Middle, Tree.bSapling ? 12.f : 16.f, false);
			if (Tree.bSapling)
			{
				Level(FDetail(), 20.f + 3.f * Tree.Plan.Height, true);
			}
			else if (bPictures)
			{
				Level(Distant, PicturesFrom, true);
				Level(FDetail(), 76.f, true);
			}
			else
			{
				Level(BareFar, 52.f, false);
				Level(BarePole, 110.f, false);
			}
			TArray<const FIronveilMeshBuilder*> Pointers;
			for (const FIronveilMeshBuilder& LOD : LODs)
			{
				Pointers.Add(&LOD);
			}
			TArray<UMaterialInterface*> Materials = { Barks[Stock].Material };
			if (Sections > 1)
			{
				Materials.Add(Sheet.Material);
			}
			if (bPictures)
			{
				Materials.Add(Far.Material);
			}
			FIronveilMeshCollisionShapes Shapes;
			if (Tree.TrunkRadius > 0.f)
			{
				Shapes.Capsules.Add({ FVector3f(0.f, 0.f, Tree.TrunkHeight * 0.5f), Tree.TrunkRadius, Tree.TrunkHeight - 2.f * Tree.TrunkRadius });
			}
			UStaticMesh* const Mesh = IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / Tree.Name, Pointers, Sizes, Materials,
				Tree.TrunkRadius > 0.f ? EIronveilMeshCollision::Simple : EIronveilMeshCollision::None, Shapes, -1, /*bFullPrecisionUVs*/ true);
			Out.Meshes[static_cast<int32>(Tree.Kind)] = Mesh;
			bOk &= Mesh != nullptr;
			const float Reach = ReachOf(Bounds);
			Reaches.Add(Tree.Kind, Tree.Room > 0.f ? Tree.Room : Reach / 100.0);
			Feet.Add(Tree.Kind, Tree.Plan.Stems[0].Radii[0]);
			int32 ShadowTriangles = 0;
			if (bPictures && Mesh)
			{
				if (UStaticMesh* const Caster = BuildCaster(Tree.Name, Tree.Plan, Sheet, Barks[Stock].TileCm, { Tree.Front, Tree.Side }, Materials, Tree.bSapling, ShadowTriangles))
				{
					Out.ShadowCasters.Add(Mesh, Caster);
				}
			}
			auto Triangles = [&LODs](int32 LOD) { return LODs.IsValidIndex(LOD) ? LODs[LOD].NumTriangles() : 0; };
			FIronveilMeshBuilder Leaves(2);
			FDetail Leafy;
			Leafy.ThinnestStem = 100.f;
			BuildPlan(Leaves, Tree.Plan, Sheet, Barks[Stock].TileCm, Leafy);
			UE_LOG(LogIronveilContent, Display, TEXT("Vegetation|%s|%d|%d|%d|%d|height %.0f cm|reach %.0f cm|%d boughs, the lowest card from %.0f cm|collision %d|shadow %d"), Tree.Name, Triangles(0), Triangles(1), Triangles(2), Triangles(3),
				Bounds.Max.Z, Reach, Tree.Plan.Boughs.Num(), Tree.Plan.Boughs.Num() ? Leaves.GetBounds().Min.Z : 0.f, Shapes.Capsules.Num(), ShadowTriangles);
		}
		for (const FRetired& Gone : Retired)
		{
			Out.Meshes[static_cast<int32>(Gone.Kind)] = Gone.StandIn == EMapMesh::Count ? nullptr : Out.Mesh(Gone.StandIn);
			Reaches.Add(Gone.Kind, Reaches.FindRef(Gone.StandIn));
			Feet.Add(Gone.Kind, Feet.FindRef(Gone.StandIn));
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Conifers built in %.1f s."), FPlatformTime::Seconds() - Start);
		return bOk;
	}

	/** A root as it runs from the trunk: how far out (m), how high its back stands over the ground there, and half its width. */
	struct FRootPoint
	{
		FVector2f At = FVector2f::ZeroVector;
		float Back = 0.f;
		float Half = 0.05f;
	};

	/** Every point of a root across it: how far to its side in halves of its width, how much of its normal is sideways, and its light. */
	struct FRootEdge
	{
		float Across;
		float Sideways;
		float Light;
		bool bBuried;
	};

	void AddRoot(FIronveilMeshBuilder& Mesh, const TArray<FRootPoint>& Points, TConstArrayView<FRootEdge> Edges, TFunctionRef<FLinearColor(float)> BarkAt, float Tile)
	{
		// Its sides go this deep, so where the ground falls away under it they show as a bank of bark, never as air.
		constexpr float Deep = 0.15f;
		auto Middle = [&Points](int32 Index) { return FVector3f(Points[Index].At.X, Points[Index].At.Y, Points[Index].Back); };
		float Length = 0.f;
		int32 Before = INDEX_NONE;
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			const FRootPoint& Point = Points[Index];
			const FVector3f Along = (Middle(FMath::Min(Index + 1, Points.Num() - 1)) - Middle(FMath::Max(Index - 1, 0))).GetSafeNormal();
			const FVector2f Flat = (Points[FMath::Min(Index + 1, Points.Num() - 1)].At - Points[FMath::Max(Index - 1, 0)].At).GetSafeNormal();
			const FVector3f Side(-Flat.Y, Flat.X, 0.f);
			const FVector3f Over = FVector3f::CrossProduct(Along, Side);
			Length += Index > 0 ? FVector3f::Distance(Middle(Index), Middle(Index - 1)) : 0.f;
			const FLinearColor Bark = BarkAt(FMath::Max(Point.Back, 0.f));
			int32 First = INDEX_NONE;
			auto PlaceOf = [&](const FRootEdge& Edge)
			{
				const FVector3f Off = Side * (Edge.Across * Point.Half);
				return Edge.bBuried ? FVector3f(Point.At.X, Point.At.Y, FMath::Min(Point.Back - 0.02f, 0.f) - Deep) + Off : Middle(Index) + Off - Over * (0.42f * Point.Half * Edge.Across * Edge.Across);
			};
			// The bark as wide as the root is round, measured across it from its back.
			TArray<float, TInlineAllocator<5>> Rounds;
			Rounds.SetNumZeroed(Edges.Num());
			const int32 Back = Edges.Num() / 2;
			for (int32 Edge = Back + 1; Edge < Edges.Num(); ++Edge)
			{
				Rounds[Edge] = Rounds[Edge - 1] + FVector3f::Distance(PlaceOf(Edges[Edge]), PlaceOf(Edges[Edge - 1]));
				Rounds[2 * Back - Edge] = -Rounds[Edge];
			}
			for (int32 Place = 0; Place < Edges.Num(); ++Place)
			{
				const FRootEdge& Edge = Edges[Place];
				const FVector3f Normal = (Side * Edge.Sideways + Over * FMath::Sqrt(1.f - FMath::Square(Edge.Sideways))).GetSafeNormal();
				const FLinearColor Colour = Bark * Edge.Light;
				const int32 Vertex = Mesh.AddVertex(PlaceOf(Edge) * 100.f, Normal, FLinearColor(Shade(Colour.R), Shade(Colour.G), Shade(Colour.B), 0.f), FVector2f(Rounds[Place] / Tile, Length / Tile));
				// The bark's right runs across it, its down along it from the trunk.
				Mesh.SetTangent(Vertex, Side, FVector3f::DotProduct(FVector3f::CrossProduct(Normal, Side), Along) < 0.f ? -1.f : 1.f);
				First = First == INDEX_NONE ? Vertex : First;
			}
			for (int32 Edge = 0; Before != INDEX_NONE && Edge + 1 < Edges.Num(); ++Edge)
			{
				const float Sideways = 0.5f * (Edges[Edge].Sideways + Edges[Edge + 1].Sideways);
				Mesh.AddQuad(BarkSection, Before + Edge, Before + Edge + 1, First + Edge + 1, First + Edge, Side * Sideways + Over * FMath::Sqrt(1.f - FMath::Square(Sideways)));
			}
			Before = First;
		}
	}

	UStaticMesh* BuildRoots(bool bPine)
	{
		FRandomStream Random(bPine ? 233 : 229);
		auto Range = [&Random](float Low, float High) { return Random.FRandRange(Low, High); };
		auto BarkAt = [bPine](float Z) { return bPine ? PineBark(0.f) : FirBark(Z); };
		const float Tile = bPine ? 0.75f : 0.8f;
		// Its back, two shoulders, and its sides down in the soil, in the dusk close to the ground.
		const FRootEdge Near[] = { { -1.3f, -0.95f, 0.5f, true }, { -0.75f, -0.62f, 0.86f, false }, { 0.f, 0.f, 1.f, false }, { 0.75f, 0.62f, 0.86f, false }, { 1.3f, 0.95f, 0.5f, true } };
		const FRootEdge Distant[] = { { -1.4f, -0.8f, 0.55f, true }, { 0.f, 0.f, 0.97f, false }, { 1.4f, 0.8f, 0.55f, true } };
		// How far out its points lie, in shares of the way from the trunk's foot to its end; the first is inside the trunk.
		constexpr float Foot = 0.27f;
		const float NearAt[] = { -1.f, 0.f, 0.05f, 0.13f, 0.27f, 0.48f, 0.74f, 1.f };
		const float ForkAt[] = { 0.f, 0.3f, 0.65f, 1.f };
		const float DistantAt[] = { -1.f, 0.05f, 0.27f, 1.f };
		FIronveilMeshBuilder Mesh;
		FIronveilMeshBuilder Coarse;
		auto Lay = [&](const FVector2f& From, float Yaw, float First, float Length, float Half, float Rise, bool bFork)
		{
			const float Swing = Range(0.18f, 0.42f) * (Random.FRand() < 0.5f ? -1.f : 1.f);
			const float Phase = Range(0.f, UE_TWO_PI);
			const float Shelf = Range(0.03f, 0.05f) * (bFork ? 0.6f : 1.f);
			auto PointAt = [&](float T)
			{
				FRootPoint Point;
				if (T < 0.f)
				{
					// Deep inside the trunk, so on a slope the root's top leans no farther out than its bark.
					Point.At = From + FVector2f(FMath::Cos(Yaw), FMath::Sin(Yaw)) * 0.06f;
					Point.Back = Rise + 0.12f;
					Point.Half = Half * 0.3f;
					return Point;
				}
				const float Turned = Yaw + Swing * FMath::Sin(T * 3.6f + Phase) * T;
				Point.At = From + FVector2f(FMath::Cos(Turned), FMath::Sin(Turned)) * (First + (Length - First) * T);
				// Off the trunk in a steep curve, then a back a hand wide a few centimetres out of the soil, and into it.
				Point.Back = Rise * FMath::Exp(-(Length - First) * T / 0.17f) + (Shelf + 0.012f * FMath::Sin(T * 11.f + Phase)) * FMath::SmoothStep(0.f, 0.1f, T) * (1.f - T) - 0.11f * FMath::SmoothStep(0.55f, 1.f, T);
				// Coming out of the bark as a point that widens downward.
				Point.Half = Half * FMath::Lerp(1.f, 0.3f, FMath::Pow(T, 0.6f)) * (1.f + 0.1f * FMath::Sin(T * 9.f + Phase * 1.7f)) * FMath::Lerp(0.3f, 1.f, FMath::SmoothStep(0.f, bFork ? 0.01f : 0.11f, T));
				return Point;
			};
			auto Run = [&PointAt](TConstArrayView<float> Places)
			{
				TArray<FRootPoint> Points;
				for (const float T : Places)
				{
					Points.Add(PointAt(T));
				}
				return Points;
			};
			AddRoot(Mesh, bFork ? Run(ForkAt) : Run(NearAt), Near, BarkAt, Tile);
			if (!bFork)
			{
				AddRoot(Coarse, Run(DistantAt), Distant, BarkAt, Tile);
			}
			// Where one may fork off it, and heading which way: to the side it does not itself turn to.
			const FVector2f Split = PointAt(0.3f).At;
			const FVector2f Ahead = PointAt(0.38f).At - Split;
			const float Turns = FVector2f::CrossProduct(Ahead, PointAt(1.f).At - Split) < 0.f ? 1.f : -1.f;
			return TPair<FVector2f, float>(Split, FMath::Atan2(Ahead.Y, Ahead.X) + Turns * Range(0.45f, 0.75f));
		};
		const int32 Count = bPine ? 5 : 6;
		const float Phase = Range(0.f, UE_TWO_PI);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			// Strong ones and weak ones by turns, none like the next.
			const bool bStrong = Index % 2 == 0;
			const float Yaw = Phase + (Index + Range(-0.24f, 0.24f)) * UE_TWO_PI / Count;
			const float Length = bStrong ? Range(1.5f, 2.3f) : Range(0.8f, 1.3f);
			const float Half = bStrong ? Range(0.115f, 0.145f) : Range(0.08f, 0.105f);
			const TPair<FVector2f, float> Split = Lay(FVector2f::ZeroVector, Yaw, Foot, Length, Half, bStrong ? Range(0.42f, 0.6f) : Range(0.26f, 0.38f), false);
			if (bStrong && Random.FRand() < 0.75f)
			{
				Lay(Split.Key, Split.Value, 0.f, Length * 0.45f, Half * 0.6f, 0.02f, true);
			}
		}
		const FString Bark = bPine ? TEXT("Pine") : TEXT("Fir");
		const FString Name = FString(TEXT("MI_BD_ConiferBark_")) + Bark;
		UMaterialInterface* const Material = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("%s.%s"), *(IronveilMapArt::ArtRoot / Name), *Name));
		UE_LOG(LogIronveilContent, Display, TEXT("  SM_SL_Roots_%s: %d triangles near, %d far."), *Bark, Mesh.NumTriangles(), Coarse.NumTriangles());
		return Material ? IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / (TEXT("SM_SL_Roots_") + Bark), { &Mesh, &Coarse }, { 1.f, ScreenAt(Mesh.GetBounds(), 11.f) }, { Material }, EIronveilMeshCollision::None) : nullptr;
	}
}

bool IronveilMapConifers::Build(UTexture2D* Macro, IronveilMapArt::FLibrary& Out)
{
	return IronveilMapConifersDetail::Build(Macro, Out);
}

bool IronveilMapConifers::IsConifer(EMapMesh Kind)
{
	switch (Kind)
	{
	case EMapMesh::Fir:
	case EMapMesh::Fir2:
	case EMapMesh::Fir3:
	case EMapMesh::FirForest2:
	case EMapMesh::FirThin:
	case EMapMesh::FirThin2:
	case EMapMesh::FirHalfDead:
	case EMapMesh::FirHalfDead2:
	case EMapMesh::TallPine:
	case EMapMesh::TallPine2:
	case EMapMesh::PineOld:
	case EMapMesh::PineOld2:
	case EMapMesh::Snag:
	case EMapMesh::Snag2:
	case EMapMesh::Snag3:
	case EMapMesh::FirSapling:
	case EMapMesh::FirSapling2:
	case EMapMesh::FirSapling3:
	case EMapMesh::PineSapling:
		return true;
	default:
		return false;
	}
}

double IronveilMapConifers::CrownRadius(EMapMesh Kind)
{
	return IronveilMapConifersDetail::Reaches.FindRef(Kind);
}

double IronveilMapConifers::FootRadius(EMapMesh Kind)
{
	return IronveilMapConifersDetail::Feet.FindRef(Kind);
}

UStaticMesh* IronveilMapConifers::BuildRoots(EMapMesh Kind)
{
	return IronveilMapConifersDetail::BuildRoots(Kind == EMapMesh::TallPine);
}

const IronveilMapConifers::FFarWoods& IronveilMapConifers::FarWoods()
{
	return IronveilMapConifersDetail::Far;
}

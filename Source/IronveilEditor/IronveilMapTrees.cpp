#include "IronveilMapFoliage.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMapPlantTextures.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

/*
 * The map's trees, palms, bamboo, bananas and shrubs (the tree set redesigned 2026-12-12), built the way a battle
 * royale's trees are: a strong, readable trunk and limbs, and a full crown of leaf masses on them
 * (IronveilMapPlantTextures paints the barks and leaves):
 *
 * - Structure first. A trunk with a root flare, girth and lean; scaffold limbs and branches as continuous tapering
 *   tubes along curves (each thinner than its parent, swollen where it leaves it), reaching out to the tree's crown
 *   shape: a great spreading dome, an upright oval, a slim airy column, a small round head, a pine's cone.
 * - Crowns of leaf masses. Every branch end (and the outer limbs along their length) carries a puff: a rounded mass
 *   of leaf-cluster cards, a cap on top, a shell of tilted cards round it and two crossed through its middle, so it
 *   is full from every side, from under it and from above. The puffs overlap into one crown with hollows between
 *   them, and the limbs run visibly into them. The pine's branches leave its trunk in tiers and carry boughs
 *   instead: one lying along each branch, two rolled either side of it, side boughs forking off it, tassels under it.
 * - Lit as masses. A puff's normals are its own ball's, turned a little toward the crown's surface, so each mass has
 *   a sunlit top and a shaded underside and the crown reads as clusters, not as flat cards; the vertex colour darkens
 *   the undersides and the crown's inside; each puff has its own shade, each limb's puffs theirs, and each planted tree
 *   its own (per instance, in M_BD_Leaves).
 * - Four LODs from one plan, so the shape never changes when they switch: every card; then fewer cards per puff, a
 *   little larger; fewer again; and the caps and crossed cards alone on the trunk (trees are drawn to 600 m).
 */
namespace IronveilMapTreesDetail
{
	namespace Textures = IronveilMapPlantTextures;
	using EBark = Textures::EBark;
	using ESheet = Textures::ESheet;
	using FBark = Textures::FBark;
	using FCardShape = Textures::FCardShape;
	using FSheet = Textures::FSheet;
	using FPin = FIronveilMaterialPin;

	constexpr int32 BarkSection = 0;
	constexpr int32 LeafSection = 1;
	constexpr float GoldenAngle = 2.39996f;

	/** Bark and leaves sway together: the same wind, weighted by the vertex alpha (0 at the root, 1 at the tips). */
	constexpr float TreeWindAmplitude = 16.f;
	constexpr float TreeWindSpeed = 1.1f;

	FLinearColor Scaled(const FLinearColor& Color, float Factor)
	{
		return FLinearColor(Color.R * Factor, Color.G * Factor, Color.B * Factor, Color.A);
	}

	FLinearColor WithWind(const FLinearColor& Color, float Wind)
	{
		return FLinearColor(FMath::Clamp(Color.R, 0.f, 1.f), FMath::Clamp(Color.G, 0.f, 1.f), FMath::Clamp(Color.B, 0.f, 1.f), FMath::Clamp(Wind, 0.f, 1.f));
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Materials.

	/**
	 * M_BD_Leaves: one master for every species' leaves (its sheet a parameter): masked, two-sided foliage lit through
	 * from behind, times the vertex tint and shade and a shade of its own per planted tree.
	 */
	UMaterial* MakeLeavesMaterial(UTexture2D* DefaultSheet, UTexture2D* Macro)
	{
		UMaterial* Material = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_Leaves"));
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
		const FPin Leaves = Graph.TextureParameter(TEXT("Leaves"), DefaultSheet, Graph.TexCoord(0));
		const FPin Vertex = Graph.VertexColor();
		const FPin Tint = Graph.Power({ Vertex.Expression, 0 }, 2.2f);
		// Each planted tree a little warmer or cooler, lighter or darker, so a grove of one species never reads as one
		// tree copied.
		const FPin Random = Graph.PerInstanceRandom();
		const FPin Hue = Graph.Lerp(Graph.Color(FLinearColor(1.06f, 1.02f, 0.88f)), Graph.Color(FLinearColor(0.93f, 0.99f, 1.05f)), Random);
		const FPin Light = Graph.Lerp(Graph.Scalar(0.9f), Graph.Scalar(1.08f), Graph.Frac(Graph.Mul(Random, Graph.Scalar(7.13f))));
		const FPin BackShade = Graph.Lerp(Graph.Scalar(0.8f), Graph.Scalar(1.f), Graph.Add(Graph.Mul(Graph.TwoSidedSign(), Graph.Scalar(0.5f)), Graph.Scalar(0.5f)));
		const FPin Albedo = Graph.Mul(Graph.Mul(Graph.Mul(Leaves, Tint), Graph.Mul(Hue, Light)), Graph.MacroVariation(Macro, 0.12f));
		Graph.Output(Graph.Mul(Albedo, BackShade), MP_BaseColor);
		// Sunlight through the leaves, a little warmer than their colour: the shaded side of a crown glows instead of
		// going black (the two-sided foliage model, supported on phones too).
		Graph.Output(Graph.Mul(Albedo, Graph.Color(FLinearColor(0.5f, 0.6f, 0.3f))), MP_SubsurfaceColor);
		Graph.Output(Graph.BothSidesNormal(), MP_Normal);
		Graph.Output({ Leaves.Expression, 4 }, MP_OpacityMask);
		// Matte, with no specular at all: looking toward the sun, cards seen edge-on mirrored it and washed whole
		// patches of a crown out to a milky white (any specular leaves a glancing-angle highlight); the gloss is
		// painted into the leaves instead.
		Graph.Output(Graph.Scalar(1.f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.f), MP_Specular);
		Graph.Output(Graph.Wind({ Vertex.Expression, 4 }, TreeWindAmplitude, TreeWindSpeed, 1.f), MP_WorldPositionOffset);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/** M_BD_Bark: albedo (roughness in its alpha) and normal map as parameters, times the vertex tint and shade. */
	UMaterial* MakeBarkMaterial(UTexture2D* Albedo, UTexture2D* Normal, UTexture2D* Macro)
	{
		UMaterial* Material = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_Bark"));
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		FIronveilMaterialGraph Graph(*Material);
		const FPin UV = Graph.TexCoord(0);
		const FPin Bark = Graph.TextureParameter(TEXT("Bark"), Albedo, UV);
		const FPin BarkNormal = Graph.TextureParameter(TEXT("BarkNormal"), Normal, UV, /*bNormalMap*/ true);
		const FPin Vertex = Graph.VertexColor();
		const FPin Tint = Graph.Power({ Vertex.Expression, 0 }, 2.2f);
		const FPin Light = Graph.Lerp(Graph.Scalar(0.9f), Graph.Scalar(1.06f), Graph.PerInstanceRandom());
		Graph.Output(Graph.Mul(Graph.Mul(Graph.Mul({ Bark.Expression, 0 }, Tint), Light), Graph.MacroVariation(Macro, 0.1f)), MP_BaseColor);
		Graph.Output({ Bark.Expression, 4 }, MP_Roughness);
		Graph.Output(Graph.Scalar(0.35f), MP_Specular);
		Graph.Output({ BarkNormal.Expression, 0 }, MP_Normal);
		Graph.Output(Graph.Wind({ Vertex.Expression, 4 }, TreeWindAmplitude, TreeWindSpeed, 1.f), MP_WorldPositionOffset);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	struct FTextureValue
	{
		FName Name;
		UTexture2D* Texture = nullptr;
	};

	UMaterialInterface* MakeInstance(UMaterial* Parent, const FString& Name, const TArray<FTextureValue>& TextureValues)
	{
		if (!Parent)
		{
			return nullptr;
		}
		for (const FTextureValue& Value : TextureValues)
		{
			if (!Value.Texture)
			{
				return nullptr;
			}
		}
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, *Name, RF_Public | RF_Standalone);
		Instance->SetParentEditorOnly(Parent);
		for (const FTextureValue& Value : TextureValues)
		{
			Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(Value.Name), Value.Texture);
		}
		Instance->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Instance) ? Instance : nullptr;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// The crown's envelope: the space a species fills, its silhouette.

	struct FEnvelope
	{
		/** The crown's axis (X, Y); Z unused. */
		FVector3f Center = FVector3f::ZeroVector;
		float Bottom = 300.f;
		float Top = 1100.f;
		float Radius = 550.f;
		/** Its Y radius over its X radius. */
		float Squash = 1.f;
		/** Height share where it is widest. */
		float WidestAt = 0.45f;
		/** Shapes below and above the widest point: 0.5 round, less boxy (flat), more tapering. */
		float Lower = 0.5f;
		float Upper = 0.5f;
		/** Lobes round it, so no crown is a smooth ball. */
		float Lumps = 0.1f;
		float Phase = 0.f;

		float RadiusAt(float H, float Azimuth) const
		{
			const float X = H < WidestAt ? (WidestAt - H) / WidestAt : (H - WidestAt) / (1.f - WidestAt);
			const float Profile = FMath::Pow(FMath::Max(1.f - X * X, 0.f), H < WidestAt ? Lower : Upper);
			const float Lump = 1.f + Lumps * (0.55f * FMath::Cos(3.f * Azimuth + Phase + 2.5f * H) + 0.3f * FMath::Cos(5.f * Azimuth + Phase * 1.7f - 3.f * H)
				+ 0.15f * FMath::Cos(2.f * Azimuth + Phase * 0.6f));
			return Radius * Profile * Lump;
		}

		/** 0 on the axis, 1 on the surface, over 1 outside. */
		float Inside(const FVector3f& P) const
		{
			const float H = (P.Z - Bottom) / (Top - Bottom);
			if (H <= 0.f || H >= 1.f)
			{
				return 10.f;
			}
			const float DX = P.X - Center.X;
			const float DY = (P.Y - Center.Y) / Squash;
			const float R = RadiusAt(H, FMath::Atan2(DY, DX));
			return R > 1.f ? FMath::Sqrt(DX * DX + DY * DY) / R : 10.f;
		}

		/**
		 * How far along Direction from From the envelope ends (having entered it, if From starts below it). A limb that
		 * leaves the trunk under the crown and reaches out nearly level, never entering it, ends under its edge: where
		 * it is as far from the axis as the crown is wide.
		 */
		float DistanceToSurface(const FVector3f& From, const FVector3f& Direction) const
		{
			bool bEntered = false;
			float LastInside = 0.f;
			for (float T = 0.f; T < 4000.f; T += 10.f)
			{
				if (Inside(From + Direction * T) <= 1.f)
				{
					bEntered = true;
					LastInside = T;
				}
				else if (bEntered)
				{
					break;
				}
			}
			if (bEntered)
			{
				return LastInside;
			}
			for (float T = 10.f; T < 4000.f; T += 10.f)
			{
				const FVector3f P = From + Direction * T;
				const float DX = P.X - Center.X;
				const float DY = (P.Y - Center.Y) / Squash;
				const float H = P.Z <= Bottom ? WidestAt : FMath::Clamp((P.Z - Bottom) / (Top - Bottom), 0.02f, 0.98f);
				if (FMath::Sqrt(DX * DX + DY * DY) >= RadiusAt(H, FMath::Atan2(DY, DX)))
				{
					return T;
				}
			}
			return Radius * 0.4f;
		}

		float HeightShare(const FVector3f& P) const
		{
			return FMath::Clamp((P.Z - Bottom) / (Top - Bottom), 0.f, 1.f);
		}

		/** The normal of the crown's rounded surface near P, tipped a little toward the sky: what its leaves are lit by. */
		FVector3f NormalAt(const FVector3f& P) const
		{
			const float Middle = FMath::Lerp(Bottom, Top, 0.45f);
			const FVector3f Offset((P.X - Center.X) / Radius, (P.Y - Center.Y) / (Radius * Squash), (P.Z - Middle) / ((Top - Bottom) * 0.55f));
			return (Offset.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector) + FVector3f(0.f, 0.f, 0.25f)).GetSafeNormal();
		}
	};

	// -------------------------------------------------------------------------------------------------------------------
	// Stems: trunks, limbs, branches, shoots, culms and roots as continuous tapering tubes.

	struct FStem
	{
		TArray<FVector3f> Points;
		TArray<float> Radii;
		TArray<float> Lengths;
		int32 Level = 0;
		/** The scaffold limb (or culm) it belongs to, so that limb's sprays share a shade; INDEX_NONE on a trunk. */
		int32 Limb = INDEX_NONE;
		/** Stems grown from it: a shoot has none. */
		int32 Children = 0;
		float WindStart = 0.f;
		float WindEnd = 0.f;
		/** The root flare at the foot of a trunk: how much wider, and in how many lobes (0 round). */
		float Flare = 0.f;
		int32 FlareLobes = 5;
		float FlareHeight = 100.f;
		float FlarePhase = 0.f;
		/** An uneven section, so a trunk is never a perfect cylinder. */
		float Bumpy = 0.f;
		float BumpPhase = 0.f;
		/** Girth swelling and thinning along it (a palm's good years and bad ones). */
		float Swell = 0.f;
		float SwellPhase = 0.f;
		/** It ends in the ground: no tip. */
		bool bBuried = false;
		/** A twig left with no leaves on it (it ends outside the crown): not drawn. */
		bool bBare = false;
		/** The stem it grew from; INDEX_NONE on a trunk. */
		int32 Parent = INDEX_NONE;
		/** Bark from this height up stands in the crown's own shade, this much darker (1: no darker). */
		float CrownShade = 1.f;
		float CrownShadeFrom = 0.f;
		/** Bark dark where it meets the ground (trunks) or its parent (in the crotch). */
		bool bGrounded = false;
		/** Its own tint over the plant's bark tint (a bamboo culm's age). */
		FLinearColor Tint = FLinearColor::White;
		/** At least this many sides close up (a bamboo culm is round however thin), at most this many rings. */
		int32 MinSides = 3;
		int32 MaxRings = 18;

		float Length() const { return Lengths.Num() ? Lengths.Last() : 0.f; }

		int32 Find(float T, float& Alpha) const
		{
			const float Distance = FMath::Clamp(T, 0.f, 1.f) * Length();
			int32 Index = 0;
			while (Index + 2 < Lengths.Num() && Lengths[Index + 1] < Distance)
			{
				++Index;
			}
			const float Span = FMath::Max(Lengths[Index + 1] - Lengths[Index], 0.001f);
			Alpha = FMath::Clamp((Distance - Lengths[Index]) / Span, 0.f, 1.f);
			return Index;
		}

		FVector3f At(float T) const
		{
			float Alpha = 0.f;
			const int32 Index = Find(T, Alpha);
			return FMath::Lerp(Points[Index], Points[Index + 1], Alpha);
		}

		FVector3f DirectionAt(float T) const
		{
			float Alpha = 0.f;
			const int32 Index = Find(T, Alpha);
			const FVector3f Here = (Points[Index + 1] - Points[Index]).GetSafeNormal();
			const int32 Next = FMath::Min(Index + 1, Points.Num() - 2);
			const FVector3f There = (Points[Next + 1] - Points[Next]).GetSafeNormal();
			return FMath::Lerp(Here, There, Alpha).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		}

		float RadiusAt(float T) const
		{
			float Alpha = 0.f;
			const int32 Index = Find(T, Alpha);
			return FMath::Lerp(Radii[Index], Radii[Index + 1], Alpha);
		}

		float WindAt(float T) const { return FMath::Lerp(WindStart, WindEnd, FMath::Clamp(T, 0.f, 1.f)); }
		float CrownShadeAt(float Z) const { return CrownShade < 1.f ? FMath::Lerp(1.f, CrownShade, FMath::SmoothStep(CrownShadeFrom, CrownShadeFrom + 80.f, Z)) : 1.f; }
	};

	FVector3f Bezier(const FVector3f& A, const FVector3f& B, const FVector3f& C, const FVector3f& D, float T)
	{
		const float S = 1.f - T;
		return A * (S * S * S) + B * (3.f * S * S * T) + C * (3.f * S * T * T) + D * (T * T * T);
	}

	void Perpendiculars(const FVector3f& Direction, FVector3f& A, FVector3f& B)
	{
		const FVector3f Helper = FMath::Abs(Direction.Z) < 0.9f ? FVector3f::UpVector : FVector3f::ForwardVector;
		A = FVector3f::CrossProduct(Helper, Direction).GetSafeNormal();
		B = FVector3f::CrossProduct(Direction, A);
	}

	/** A stem along a curve from Start (leaving along StartDirection) to End (arriving along EndDirection), bowed a little sideways. */
	FStem MakeStem(const FVector3f& Start, const FVector3f& StartDirection, const FVector3f& End, const FVector3f& EndDirection, float StartRadius, float EndRadius, float Wiggle,
		FRandomStream& Random, int32 Samples)
	{
		FStem Stem;
		const float Span = FVector3f::Distance(Start, End);
		const FVector3f C1 = Start + StartDirection * Span * 0.36f;
		const FVector3f C2 = End - EndDirection * Span * 0.36f;
		FVector3f SideA;
		FVector3f SideB;
		Perpendiculars((End - Start).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector), SideA, SideB);
		const float Phase = Random.FRandRange(0.f, 2.f * PI);
		const FVector3f Bow = (SideA * FMath::Cos(Phase) + SideB * FMath::Sin(Phase)) * Wiggle * Span;
		const FVector3f Kink = (SideA * FMath::Sin(Phase) - SideB * FMath::Cos(Phase)) * Wiggle * Span * 0.45f;
		float Length = 0.f;
		for (int32 Index = 0; Index <= Samples; ++Index)
		{
			const float T = static_cast<float>(Index) / Samples;
			const FVector3f Point = Bezier(Start, C1, C2, End, T) + Bow * FMath::Sin(PI * T) + Kink * FMath::Sin(2.f * PI * T);
			if (Index > 0)
			{
				Length += FVector3f::Distance(Point, Stem.Points.Last());
			}
			Stem.Points.Add(Point);
			Stem.Lengths.Add(Length);
			Stem.Radii.Add(FMath::Lerp(StartRadius, EndRadius, FMath::Pow(T, 0.85f)));
		}
		return Stem;
	}

	/**
	 * A stem's bark: Rings + 1 rings of Sides + 1 vertices (the seam doubled for its UVs), the trunk's rings closer
	 * near the ground where its flare is. UVs go a whole number of times round and keep the texture square along the
	 * stem; tangents run with U, for the normal map. Normals come from the surface itself, so flares and bumps light.
	 * Section is the bark's unless the stem is drawn in another material (a fallen tree's soil-caked roots).
	 */
	void AddStemMesh(FIronveilMeshBuilder& Mesh, const FStem& Stem, int32 Sides, int32 Rings, const FLinearColor& Tint, float BarkTile, bool bMoss, int32 Section = BarkSection)
	{
		const float Length = Stem.Length();
		if (Length < 1.f || Sides < 3 || Rings < 1)
		{
			return;
		}
		const float Round = 2.f * PI * FMath::Max(Stem.RadiusAt(0.5f), 0.5f);
		const int32 Wraps = FMath::Max(1, FMath::RoundToInt(Round / BarkTile));
		const float TileLength = Round / Wraps;
		const int32 Columns = Sides + 1;

		TArray<FVector3f> Positions;
		TArray<FVector3f> Radials;
		TArray<float> Ts;
		Positions.SetNumUninitialized((Rings + 1) * Columns);
		Radials.SetNumUninitialized((Rings + 1) * Columns);
		FVector3f A;
		FVector3f B;
		Perpendiculars(Stem.DirectionAt(0.f), A, B);
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			float T = static_cast<float>(Ring) / Rings;
			if (Stem.Flare > 0.f)
			{
				T = FMath::Pow(T, 1.6f);
			}
			Ts.Add(T);
			const FVector3f Center = Stem.At(T);
			const FVector3f Tangent = Stem.DirectionAt(T);
			// Carried along the stem without twisting.
			A = (A - Tangent * FVector3f::DotProduct(A, Tangent)).GetSafeNormal(UE_SMALL_NUMBER, A);
			B = FVector3f::CrossProduct(Tangent, A);
			const float Along = T * Length;
			float Radius = Stem.RadiusAt(T);
			if (Stem.Swell > 0.f)
			{
				Radius *= 1.f + Stem.Swell * (0.6f * FMath::Sin(Along / 150.f + Stem.SwellPhase) + 0.4f * FMath::Sin(Along / 57.f + Stem.SwellPhase * 1.7f));
			}
			const float Flare = Stem.Flare > 0.f ? Stem.Flare * FMath::Square(1.f - FMath::SmoothStep(0.f, Stem.FlareHeight, FMath::Max(Center.Z, 0.f))) : 0.f;
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const float Theta = 2.f * PI * (Column % Sides) / Sides;
				const FVector3f Radial = A * FMath::Cos(Theta) + B * FMath::Sin(Theta);
				float R = Radius;
				if (Stem.Bumpy > 0.f)
				{
					R *= 1.f + Stem.Bumpy * (0.6f * FMath::Sin(2.f * Theta + Stem.BumpPhase + Along * 0.011f) + 0.4f * FMath::Sin(3.f * Theta + Stem.BumpPhase * 1.3f - Along * 0.017f));
				}
				if (Flare > 0.f)
				{
					const float Lobe = Stem.FlareLobes > 0 ? FMath::Pow(0.5f + 0.5f * FMath::Cos(Stem.FlareLobes * Theta + Stem.FlarePhase), 3.f) : 0.5f;
					R *= 1.f + Flare * (0.35f + 0.65f * Lobe);
				}
				Positions[Ring * Columns + Column] = Center + Radial * R;
				Radials[Ring * Columns + Column] = Radial;
			}
		}

		TArray<int32> Vertices;
		Vertices.SetNumUninitialized((Rings + 1) * Columns);
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			const float T = Ts[Ring];
			const FVector3f Center = Stem.At(T);
			// Darker where it meets the ground, or in the crotch where it leaves its parent.
			const float Shade = (Stem.bGrounded ? FMath::Lerp(0.72f, 1.f, FMath::SmoothStep(-20.f, 150.f, Center.Z)) : FMath::Lerp(0.8f, 1.f, FMath::SmoothStep(0.f, 0.14f, T)))
				* Stem.CrownShadeAt(Center.Z);
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const int32 Previous = Column == 0 ? Sides - 1 : Column - 1;
				const int32 Next = Column == Sides ? 1 : Column + 1;
				const FVector3f Around = Positions[Ring * Columns + Next] - Positions[Ring * Columns + Previous];
				const FVector3f Up = Positions[FMath::Min(Ring + 1, Rings) * Columns + Column] - Positions[FMath::Max(Ring - 1, 0) * Columns + Column];
				FVector3f Normal = FVector3f::CrossProduct(Up, Around).GetSafeNormal(UE_SMALL_NUMBER, Radials[Ring * Columns + Column]);
				if (FVector3f::DotProduct(Normal, Radials[Ring * Columns + Column]) < 0.f)
				{
					Normal = -Normal;
				}
				FLinearColor Color = Scaled(Tint, Shade);
				if (bMoss && Stem.bGrounded)
				{
					// A green bloom of moss and algae low on the shady side.
					const float Theta = 2.f * PI * (Column % Sides) / Sides;
					const float Moss = (1.f - FMath::SmoothStep(0.f, 190.f, Center.Z)) * FMath::Max(FMath::Cos(Theta - 0.6f), 0.f) * 0.5f;
					Color = FMath::Lerp(Color, FLinearColor(Color.R * 0.72f, Color.G * 0.92f, Color.B * 0.55f), Moss);
				}
				const FVector2f UV(static_cast<float>(Column) / Sides * Wraps, T * Length / TileLength);
				const int32 Vertex = Mesh.AddVertex(Positions[Ring * Columns + Column], Normal, WithWind(Color, Stem.WindAt(T)), UV);
				Mesh.SetTangent(Vertex, Around.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::CrossProduct(Stem.DirectionAt(T), Normal)));
				Vertices[Ring * Columns + Column] = Vertex;
			}
		}
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			for (int32 Column = 0; Column < Sides; ++Column)
			{
				const FVector3f Facing = (Radials[Ring * Columns + Column] + Radials[Ring * Columns + Column + 1]).GetSafeNormal();
				Mesh.AddQuad(Section, Vertices[Ring * Columns + Column], Vertices[Ring * Columns + Column + 1], Vertices[(Ring + 1) * Columns + Column + 1],
					Vertices[(Ring + 1) * Columns + Column], Facing);
			}
		}
		if (!Stem.bBuried)
		{
			// A short rounded tip, so a cut-off branch never shows a hole.
			const FVector3f Direction = Stem.DirectionAt(1.f);
			const FVector3f TipPoint = Stem.At(1.f) + Direction * Stem.RadiusAt(1.f) * 1.3f;
			const int32 Tip = Mesh.AddVertex(TipPoint, Direction, WithWind(Scaled(Tint, Stem.CrownShadeAt(TipPoint.Z)), Stem.WindEnd), FVector2f(0.5f * Wraps, (Length + Stem.RadiusAt(1.f)) / TileLength));
			for (int32 Column = 0; Column < Sides; ++Column)
			{
				Mesh.AddTriangle(Section, Vertices[Rings * Columns + Column], Vertices[Rings * Columns + Column + 1], Tip, Direction);
			}
		}
	}

	/** How finely to draw a stem at an LOD; false to leave it out. */
	bool StemDetail(const FStem& Stem, int32 LOD, int32& Sides, int32& Rings)
	{
		if (Stem.bBare)
		{
			return false;
		}
		const float Radius = Stem.RadiusAt(0.f);
		const float Length = Stem.Length();
		const bool bTrunk = Stem.bGrounded && !Stem.bBuried;
		const bool bThin = Stem.Level >= 3 || Radius < 2.f;
		if (LOD == 0)
		{
			Sides = FMath::Clamp(FMath::RoundToInt(Radius / 4.f) + 3, FMath::Max(3, Stem.MinSides), 14);
			Rings = bTrunk ? FMath::Clamp(FMath::RoundToInt(Length / 45.f), Stem.Flare > 0.f ? 10 : 4, Stem.MaxRings) : FMath::Clamp(FMath::RoundToInt(Length / 60.f), 1, 8);
			if (bThin)
			{
				// Shoots: thin, and mostly among the leaves.
				Sides = 3;
				Rings = FMath::Min(Rings, 2);
			}
			else if (!bTrunk && Stem.Level >= 2)
			{
				// Boughs inside the leaf masses: seen only in glimpses.
				Sides = FMath::Min(Sides, 4);
				Rings = FMath::Min(Rings, 3);
			}
			else if (!bTrunk)
			{
				// The limbs under the crown are seen close from below: round, and bending smoothly.
				Sides = FMath::Clamp(Sides + 1, 6, 9);
				Rings = FMath::Clamp(FMath::RoundToInt(Length / 45.f), 2, 10);
			}
			return true;
		}
		if (LOD == 1)
		{
			if (bThin)
			{
				return false;
			}
			Sides = FMath::Clamp(FMath::RoundToInt(Radius / 7.f) + 3, FMath::Max(3, Stem.MinSides - 2), 8);
			Rings = bTrunk ? FMath::Clamp(FMath::RoundToInt(Length / 110.f), Stem.Flare > 0.f ? 5 : 2, FMath::Min(8, Stem.MaxRings)) : FMath::Clamp(FMath::RoundToInt(Length / 110.f), 1, 4);
			return true;
		}
		if (LOD >= 3)
		{
			// The farthest: the trunks alone.
			Sides = 4;
			Rings = 2;
			return bTrunk && Stem.Level == 0;
		}
		if (Radius < 8.f || Stem.Level >= 2)
		{
			return false;
		}
		Sides = FMath::Clamp(FMath::RoundToInt(Radius / 10.f) + 3, 4, 6);
		Rings = bTrunk ? 3 : 2;
		return true;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Growing a tree from its species.

	/** One order of branching: limbs off the trunk, branches off limbs, shoots off branches. */
	struct FStemLevel
	{
		int32 Count = 0;
		/** Where along the parent they leave it. */
		FVector2f Along = FVector2f(0.3f, 1.f);
		/** Degrees off the parent's direction. */
		FVector2f Angle = FVector2f(30.f, 55.f);
		/** How far toward the envelope's surface they reach. */
		FVector2f Reach = FVector2f(0.7f, 0.95f);
		/** At most this share of the parent's length. */
		float MaxLength = 1.f;
		/** The base radius as a share of the parent's there (pipe model), and the tip's as a share of the base. */
		float Radius = 0.6f;
		float Tip = 0.3f;
		/** The end turns up (over 0) or droops (under 0). */
		float Bend = 0.f;
		/** Pushed away from the crown's axis. */
		float Out = 0.3f;
		/** The rise or fall of the direction damped: layered, level branches. */
		float Flatten = 0.f;
		float Wiggle = 0.06f;
		/** The first climbs nearly straight on from its parent's top, up the middle, so the crown is whole over the trunk. */
		bool bLeader = false;
		/** Over 0: they leave the parent in tiers of this many, evenly round it at one height (a pine's whorls). */
		int32 Whorl = 0;
		/** They leave the parent climbing at least this steeply (the direction's rise, -1 to 1): a shrub's never run along the ground. */
		float MinRise = -1.f;
		/** Not drawn: thin branches whose boughs are painted with a stem of their own (a pine's), which would only show as pale sticks. */
		bool bUndrawn = false;
	};

	FStemLevel Branching(int32 Count, FVector2f Along, FVector2f Angle, FVector2f Reach, float MaxLength, float Radius, float Tip, float Bend, float Out, float Flatten, float Wiggle)
	{
		FStemLevel Result;
		Result.Count = Count;
		Result.Along = Along;
		Result.Angle = Angle;
		Result.Reach = Reach;
		Result.MaxLength = MaxLength;
		Result.Radius = Radius;
		Result.Tip = Tip;
		Result.Bend = Bend;
		Result.Out = Out;
		Result.Flatten = Flatten;
		Result.Wiggle = Wiggle;
		return Result;
	}

	/** How a plant's leaves are laid on its skeleton. */
	enum class ECrown : uint8
	{
		/** Sprays along the leafy stems and at their tips (bamboo). */
		Sprays,
		/** A rounded mass of leaf clusters at every branch end and along the outer stems (broadleaves, shrubs). */
		Puffs,
		/** Boughs along the branches of a tree with a leader (the pine). */
		Boughs
	};

	/** How a plant carries its leaves. */
	struct FFoliage
	{
		ECrown Crown = ECrown::Sprays;
		ESheet Sheet = ESheet::Canopy;
		/** The sheet's cells to use; one listed twice is used twice as often. */
		TArray<int32> Sprays = { 0, 1, 2, 3 };
		/** Sprays and boughs: a card's size (cm); a hanging tassel's for boughs. */
		FVector2f CardSize = FVector2f(100.f, 120.f);
		/** Sprays along a leafy stem, or tassels under a bough's branch, this far apart (cm). */
		float Spacing = 50.f;
		bool bTipCard = true;
		/** The first order of stems that carries leaves and from how far along it; the orders past it from DeeperFromT. */
		int32 FromLevel = 2;
		float FromT = 0.5f;
		float DeeperFromT = 0.2f;
		/** Sprays lean up by this much: 0 straight out from the twig, 1 well up. */
		float UpBias = 0.35f;
		/**
		 * Boughs: closed round the leader, with a spire of short boughs at the top, more wrapped round it up the crown and a
		 * skirt at each branch's foot, so the trunk never shows (a fir's dense cone); off for a pine's open crown, its
		 * limbs and trunk showing between the tufts out along them, its top a rounded tuft.
		 */
		bool bClosedCrown = true;
		/** Boughs: the tassels along a branch hang down (-0.75, a fir's) or turn up into tufts (over 0, a pine's). */
		float TasselLift = -0.75f;
		/** Sprays face between the sky (0) and out of the crown's side (1), somewhere in this range. */
		FVector2f Facing = FVector2f(0.2f, 0.85f);
		/** Tips droop (a share of the card's size) and sides cup. */
		float Droop = 0.12f;
		float Cup = 0.1f;
		/** No sprays deeper in the crown than this (0 on its axis, 1 at its surface). */
		float InnerBare = 0.f;
		/** Sprays: the outermost this many are kept. */
		int32 MaxCards = 600;
		/** Puffs: a mass's radius (cm), and its height as a share of that. */
		FVector2f PuffRadius = FVector2f(150.f, 190.f);
		float PuffFlat = 0.8f;
		/** Puffs along a leafy stem this far apart (cm); 0 for branch ends only. */
		float PuffSpacing = 0.f;
		/** Two puffs keep this share of the sum of their radii apart: under it the second is left out. */
		float PuffApart = 0.5f;
		/** Masses are added round the crown's outline wherever the limbs left it bare. */
		bool bFillCrown = true;
		/** Cards in a puff: a cap, two crossed through its middle, the rest its shell. */
		int32 PuffCards = 12;
		/** A card's size as a multiple of its puff's radius. */
		FVector2f PuffCardSize = FVector2f(1.3f, 1.6f);
		/** How far a shell card's rim bends back round its puff (a share of its size). */
		float Dome = 0.14f;
		FLinearColor Tint = FLinearColor(0.95f, 0.95f, 0.95f);
		/** Each card's or puff's own shade: warmer or cooler (R and B), lighter or darker (G); each limb's share part of it. */
		FLinearColor Jitter = FLinearColor(0.07f, 0.07f, 0.07f);
		/** The vertex shade deep inside and under the crown (1 on its sunlit top); the material squares it, about. */
		float InnerShade = 0.7f;
		/** How far the normals turn toward the crown's surface: 1 lit wholly as the crown's volume. */
		float VolumeNormals = 0.6f;
		/** Puffs on a tree with a leader: one over its top too. */
		bool bLeaderPuff = false;
		/** The share of the cards each LOD keeps, and how much bigger they grow to cover for the rest. */
		TArray<float> LodShare = { 1.f, 0.55f, 0.26f, 0.11f };
		TArray<float> LodGrow = { 1.f, 1.32f, 1.9f, 2.8f };
	};

	struct FSpecies
	{
		int32 Seed = 1;
		int32 Stems = 1;
		float StemSpread = 0.f;
		/** Over 0 with more than one stem: the stems fork this high off one short trunk instead of each rising from the ground. */
		float ForkHeight = 0.f;
		/** To the fork, or to the top for a tree with a leader (bExcurrent). */
		float TrunkHeight = 300.f;
		float TrunkRadius = 35.f;
		float TrunkTip = 0.65f;
		float Lean = 0.04f;
		float Sinuous = 0.04f;
		float Flare = 0.35f;
		int32 FlareLobes = 5;
		float FlareHeight = 110.f;
		float Bumpy = 0.05f;
		bool bExcurrent = false;
		FEnvelope Envelope;
		TArray<FStemLevel> Levels;
		FFoliage Leaves;
		float Wind = 1.f;
		EBark Bark = EBark::Oak;
		FLinearColor BarkTint = FLinearColor::White;
		/** Bark inside the crown this much darker (1: no darker): a conifer's leader and branches stand in its own deep shade. */
		float CrownBarkShade = 1.f;
		bool bMoss = false;
	};

	struct FSkeleton
	{
		TArray<FStem> Stems;
	};

	FSkeleton GrowTree(const FSpecies& Species)
	{
		FRandomStream Random(Species.Seed);
		FSkeleton Tree;
		const FEnvelope& Crown = Species.Envelope;
		const float StartYaw = Random.FRandRange(0.f, 2.f * PI);
		// A clump forking low leaves its stems from inside the top of one short trunk (added last, so no limb grows on it).
		const bool bForked = Species.Stems > 1 && Species.ForkHeight > 0.f;
		for (int32 Index = 0; Index < Species.Stems; ++Index)
		{
			const float Yaw = StartYaw + 2.f * PI * Index / Species.Stems + Random.FRandRange(-0.35f, 0.35f);
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const float Spread = Species.Stems > 1 ? FMath::DegreesToRadians(Species.StemSpread * Random.FRandRange(0.7f, 1.2f)) : 0.f;
			const float LeanYaw = Random.FRandRange(0.f, 2.f * PI);
			const FVector3f LeanDirection(FMath::Cos(LeanYaw), FMath::Sin(LeanYaw), 0.f);
			// A forked stem starts on the trunk's axis, so its open lower end stays inside the trunk however it leans.
			const FVector3f Base = bForked ? FVector3f(0.f, 0.f, Species.ForkHeight - 20.f)
				: Out * (Species.Stems > 1 ? Species.TrunkRadius * 0.9f : 0.f) + FVector3f(0.f, 0.f, -40.f);
			const FVector3f Up = FVector3f::UpVector * FMath::Cos(Spread) + Out * FMath::Sin(Spread);
			const float Height = Species.TrunkHeight * (Species.Stems > 1 ? Random.FRandRange(0.85f, 1.1f) : 1.f);
			const FVector3f Top = Base + Up * (Height - Base.Z) + LeanDirection * Species.Lean * Height;
			const FVector3f TopDirection = (Up + LeanDirection * Species.Lean * 0.6f).GetSafeNormal();
			FStem Trunk = MakeStem(Base, Up, Top, TopDirection, Species.TrunkRadius, Species.TrunkRadius * Species.TrunkTip, Species.Sinuous, Random, 20);
			Trunk.Level = 0;
			Trunk.WindEnd = Species.bExcurrent ? 0.3f * Species.Wind : 0.06f * Species.Wind;
			Trunk.Flare = bForked ? 0.f : Species.Flare;
			Trunk.FlareLobes = Species.FlareLobes;
			Trunk.FlareHeight = Species.FlareHeight;
			Trunk.FlarePhase = Random.FRandRange(0.f, 2.f * PI);
			Trunk.Bumpy = Species.TrunkRadius > 12.f ? Species.Bumpy : 0.f;
			Trunk.BumpPhase = Random.FRandRange(0.f, 2.f * PI);
			Trunk.bGrounded = true;
			Trunk.CrownShade = Species.CrownBarkShade;
			Trunk.CrownShadeFrom = Crown.Bottom - 40.f;
			Tree.Stems.Add(MoveTemp(Trunk));
		}

		int32 First = 0;
		int32 Last = Tree.Stems.Num();
		for (int32 LevelIndex = 0; LevelIndex < Species.Levels.Num(); ++LevelIndex)
		{
			const FStemLevel& Level = Species.Levels[LevelIndex];
			const int32 NextFirst = Tree.Stems.Num();
			for (int32 ParentIndex = First; ParentIndex < Last; ++ParentIndex)
			{
				const FStem Parent = Tree.Stems[ParentIndex];
				const float Phase = Random.FRandRange(0.f, 2.f * PI);
				for (int32 Child = 0; Child < Level.Count; ++Child)
				{
					const bool bLeader = Level.bLeader && Child == 0;
					const int32 Tiers = Level.Whorl > 0 ? FMath::Max(Level.Count / Level.Whorl, 1) : 0;
					const int32 Tier = Level.Whorl > 0 ? Child / Level.Whorl : 0;
					const float Spot = Level.Whorl > 0 ? (Tier + 0.5f + Random.FRandRange(-0.32f, 0.32f)) / Tiers : (Child + Random.FRandRange(0.25f, 0.75f)) / Level.Count;
					const float T = bLeader ? Level.Along.Y : FMath::Lerp(Level.Along.X, Level.Along.Y, Spot);
					const FVector3f Start = Parent.At(T);
					const FVector3f ParentDirection = Parent.DirectionAt(T);
					FVector3f A;
					FVector3f B;
					Perpendiculars(ParentDirection, A, B);
					const float Azimuth = Level.Whorl > 0 ? Phase + Tier * 0.9f + (Child % Level.Whorl) * 2.f * PI / Level.Whorl + Random.FRandRange(-0.15f, 0.15f)
						: Phase + Child * GoldenAngle + Random.FRandRange(-0.3f, 0.3f);
					const FVector3f Around = A * FMath::Cos(Azimuth) + B * FMath::Sin(Azimuth);
					const float Spread = static_cast<float>(Random.FRandRange(Level.Angle.X, Level.Angle.Y));
					const float Angle = FMath::DegreesToRadians(bLeader ? Spread * 0.15f : Spread);
					FVector3f Direction = ParentDirection * FMath::Cos(Angle) + Around * FMath::Sin(Angle);
					FVector3f Outward(Start.X - Crown.Center.X, Start.Y - Crown.Center.Y, 0.f);
					Outward = Outward.Size() > 15.f ? Outward.GetSafeNormal() : FVector3f(Around.X, Around.Y, 0.f).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::ForwardVector);
					Direction += Outward * (bLeader ? 0.f : Level.Out);
					Direction.Z *= 1.f - Level.Flatten;
					// Never steeply down: a branch below its limb reads as a dead one hanging.
					Direction.Z = FMath::Max(Direction.Z, -0.2f);
					Direction = Direction.GetSafeNormal(UE_SMALL_NUMBER, Outward);
					// Never back in toward the trunk.
					const float Inward = -FVector3f::DotProduct(FVector3f(Direction.X, Direction.Y, 0.f), Outward);
					if (Inward > 0.15f)
					{
						Direction = (Direction + Outward * (Inward + 0.15f)).GetSafeNormal(UE_SMALL_NUMBER, Outward);
					}
					if (Direction.Z < Level.MinRise)
					{
						const FVector3f Ground = FVector3f(Direction.X, Direction.Y, 0.f).GetSafeNormal(UE_SMALL_NUMBER, Outward);
						Direction = Ground * FMath::Sqrt(1.f - FMath::Square(Level.MinRise)) + FVector3f::UpVector * Level.MinRise;
					}
					const float ToEdge = Crown.DistanceToSurface(Start, Direction);
					const float Length = FMath::Min(ToEdge * Random.FRandRange(Level.Reach.X, Level.Reach.Y), Parent.Length() * Level.MaxLength);
					if (Length < 25.f)
					{
						continue;
					}
					const FVector3f End = Start + Direction * Length + FVector3f(0.f, 0.f, Level.Bend * Length * 0.3f);
					const FVector3f EndDirection = (Direction + FVector3f(0.f, 0.f, Level.Bend)).GetSafeNormal(UE_SMALL_NUMBER, Direction);
					const float ParentRadius = Parent.RadiusAt(T);
					const float Radius = ParentRadius * FMath::Min(Level.Radius, 0.8f);
					// Swollen where it leaves its parent: the branch collar.
					FStem Stem = MakeStem(Start, Direction, End, EndDirection, Radius * 1.15f, Radius * Level.Tip, Level.Wiggle, Random, LevelIndex == 0 ? 12 : 8);
					for (int32 Point = 0; Point < Stem.Radii.Num(); ++Point)
					{
						const float Collar = 1.f - FMath::SmoothStep(0.f, ParentRadius * 2.5f + 10.f, Stem.Lengths[Point]);
						Stem.Radii[Point] = FMath::Lerp(Radius * Level.Tip, Radius, FMath::Pow(1.f - Stem.Lengths[Point] / FMath::Max(Stem.Length(), 1.f), 0.9f)) * (1.f + 0.25f * Collar);
					}
					Stem.Level = LevelIndex + 1;
					Stem.Parent = ParentIndex;
					Stem.bBare = Level.bUndrawn;
					Stem.CrownShade = Species.CrownBarkShade;
					Stem.CrownShadeFrom = Crown.Bottom - 40.f;
					Stem.Limb = LevelIndex == 0 ? Tree.Stems.Num() : Parent.Limb;
					Stem.WindStart = Parent.WindAt(T);
					Stem.WindEnd = FMath::Min(Stem.WindStart + (0.2f + 0.45f * Length / Crown.Radius) * Species.Wind, 1.f);
					Stem.Bumpy = LevelIndex == 0 && Radius > 8.f ? 0.03f : 0.f;
					Stem.BumpPhase = Random.FRandRange(0.f, 2.f * PI);
					Tree.Stems.Add(MoveTemp(Stem));
					++Tree.Stems[ParentIndex].Children;
				}
			}
			First = NextFirst;
			Last = Tree.Stems.Num();
		}
		if (bForked)
		{
			// The short trunk the stems fork from, as thick as they are together, flared into the ground; its rounded top
			// stands in the crotch between them.
			const float Radius = Species.TrunkRadius * FMath::Sqrt(static_cast<float>(Species.Stems));
			FStem Foot = MakeStem(FVector3f(0.f, 0.f, -40.f), FVector3f::UpVector, FVector3f(0.f, 0.f, Species.ForkHeight + 15.f), FVector3f::UpVector, Radius * 1.1f, Radius, 0.02f,
				Random, 6);
			Foot.Level = 0;
			Foot.Flare = Species.Flare;
			Foot.FlareLobes = Species.FlareLobes;
			Foot.FlareHeight = Species.FlareHeight;
			Foot.FlarePhase = Random.FRandRange(0.f, 2.f * PI);
			Foot.Bumpy = Species.Bumpy;
			Foot.BumpPhase = Random.FRandRange(0.f, 2.f * PI);
			Foot.bGrounded = true;
			Tree.Stems.Add(MoveTemp(Foot));
		}
		return Tree;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Leaves: painted sprays on the shoots.

	struct FCard
	{
		/** Where it joins its twig. */
		FVector3f Base = FVector3f::ZeroVector;
		/** Out from the twig along the painting (its Y), and the card's face. */
		FVector3f Axis = FVector3f::UpVector;
		FVector3f Facing = FVector3f::ForwardVector;
		float Size = 100.f;
		int32 Spray = 0;
		bool bMirror = false;
		float Droop = 0.f;
		float Cup = 0.f;
		/** Its rim bent back from its face (a share of its size): a shell card wrapping its puff. */
		float Dome = 0.f;
		/** The puff it belongs to (its radii zero for none): its normals are that ball's. */
		FVector3f Puff = FVector3f::ZeroVector;
		FVector3f PuffRadii = FVector3f::ZeroVector;
		/** The wind weight where it joins the twig, and how much more at its far end. */
		float Wind = 0.f;
		float TipWind = 0.f;
		FLinearColor Color = FLinearColor::White;
		/** The LODs keep the cards with the highest Keep (outer ones rank higher, so the crown keeps its outline). */
		float Keep = 0.f;
	};

	/** A warmer or cooler, lighter or darker shade around white: Jitter.R and .B for the warmth, .G for the lightness. */
	FLinearColor ShadeJitter(const FLinearColor& Jitter, FRandomStream& Random)
	{
		const float Warm = Random.FRandRange(-1.f, 1.f);
		const float Light = Random.FRandRange(-1.f, 1.f) * Jitter.G;
		return FLinearColor(1.f + Warm * Jitter.R + Light, 1.f + Light, 1.f - Warm * Jitter.B + Light);
	}

	/**
	 * Places the sprays along the plant's leafy stems: a few along each (turning round it by the golden angle, as
	 * leaves do) and one at its tip, each pointing out of the crown the way such a spray grows, shaded by how deep in
	 * the crown and how low it is. Returned outermost first, at most MaxCards.
	 */
	TArray<FCard> PlaceCards(const FSkeleton& Tree, const FFoliage& Leaves, const FEnvelope& Crown, const TArray<FCardShape>& Shapes, int32 Seed)
	{
		FRandomStream Random(Seed);
		const FVector3f Up = FVector3f::UpVector;
		TArray<FCard> Cards;
		TMap<int32, FLinearColor> LimbShades;
		for (const FStem& Stem : Tree.Stems)
		{
			if (Stem.Level < Leaves.FromLevel || Stem.Length() < 10.f)
			{
				continue;
			}
			if (!LimbShades.Contains(Stem.Limb))
			{
				LimbShades.Add(Stem.Limb, ShadeJitter(Leaves.Jitter * 0.6f, Random));
			}
			const FLinearColor LimbShade = LimbShades[Stem.Limb];
			const float From = Stem.Level == Leaves.FromLevel ? Leaves.FromT : Leaves.DeeperFromT;
			const int32 Count = FMath::RoundToInt(Stem.Length() * (1.f - From) / Leaves.Spacing);
			const float Phase = Random.FRandRange(0.f, 2.f * PI);
			for (int32 Index = 0; Index <= Count; ++Index)
			{
				const bool bTip = Index == Count;
				if (bTip && !Leaves.bTipCard)
				{
					continue;
				}
				const float T = bTip ? 1.f : From + (1.f - From) * (Index + Random.FRandRange(0.25f, 0.75f)) / FMath::Max(Count, 1);
				const FVector3f At = Stem.At(T);
				const FVector3f Direction = Stem.DirectionAt(T);
				FVector3f A;
				FVector3f B;
				Perpendiculars(Direction, A, B);
				const float Azimuth = Phase + Index * GoldenAngle + Random.FRandRange(-0.4f, 0.4f);
				FVector3f Around = A * FMath::Cos(Azimuth) + B * FMath::Sin(Azimuth);
				FVector3f Outward(At.X - Crown.Center.X, At.Y - Crown.Center.Y, 0.f);
				Outward = Outward.Size() > 30.f ? Outward.GetSafeNormal() : FVector3f(Around.X, Around.Y, 0.f).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::ForwardVector);
				// Sprays grow out of the crown toward the light, not back into it.
				if (FVector3f::DotProduct(Around, Outward) < -0.3f)
				{
					Around = -Around;
				}

				FCard Card;
				Card.Spray = FMath::Clamp(Leaves.Sprays[Random.RandRange(0, Leaves.Sprays.Num() - 1)], 0, Shapes.Num() - 1);
				Card.bMirror = Random.FRand() < 0.5f;
				// A clump's leaves are painted smaller: its card is drawn bigger by as much.
				const float LeafScale = FMath::Clamp(Shapes[Card.Spray].LeafScale, 0.2f, 1.f);
				const bool bClump = LeafScale < 0.99f;
				Card.Size = Random.FRandRange(Leaves.CardSize.X, Leaves.CardSize.Y) / LeafScale;
				Card.Cup = Leaves.Cup;
				Card.Base = bTip ? At : At + Around * Stem.RadiusAt(T) * 0.8f;
				const FVector3f Reach = bTip ? Direction : Direction * 0.5f + Around * 0.8f + Outward * 0.3f;
				Card.Axis = (Reach.GetSafeNormal(UE_SMALL_NUMBER, Outward) + Up * Leaves.UpBias).GetSafeNormal(UE_SMALL_NUMBER, Up);
				// Faced between the sky and the crown's side (so a crown is full seen from above and from the ground
				// round it), then rolled about its axis, so no two sprays lie alike.
				const FVector3f UpFace = (Up - Card.Axis * FVector3f::DotProduct(Up, Card.Axis)).GetSafeNormal(UE_SMALL_NUMBER, Outward);
				const FVector3f OutFace = (Outward - Card.Axis * FVector3f::DotProduct(Outward, Card.Axis)).GetSafeNormal(UE_SMALL_NUMBER, UpFace);
				const FVector3f Facing = FMath::Lerp(UpFace, OutFace, static_cast<float>(Random.FRandRange(Leaves.Facing.X, Leaves.Facing.Y))).GetSafeNormal(UE_SMALL_NUMBER, UpFace);
				const float Roll = Random.FRandRange(-0.5f, 0.5f);
				const FVector3f Side = FVector3f::CrossProduct(Card.Axis, Facing);
				Card.Facing = (Facing * FMath::Cos(Roll) + Side * FMath::Sin(Roll)).GetSafeNormal(UE_SMALL_NUMBER, Facing);
				Card.Droop = Leaves.Droop;

				if (bClump)
				{
					// A clump is a leafy branchlet: drawn back over its twig, so its leaves sit round it, not a card's
					// length out past the crown.
					Card.Base -= Card.Axis * (Shapes[Card.Spray].Middle.Y * Card.Size * 0.45f);
				}
				const FVector3f Middle = Card.Base + Card.Axis * (Shapes[Card.Spray].Middle.Y * Card.Size);
				const float Depth = FMath::Min(Crown.Inside(Middle), 1.2f);
				if (Depth < Leaves.InnerBare)
				{
					continue;
				}
				const float Exposure = FMath::Clamp(FMath::SmoothStep(0.3f, 1.f, Depth) * 0.65f + Crown.HeightShare(Middle) * 0.35f, 0.f, 1.f);
				Card.Size *= FMath::Lerp(0.85f, 1.f, Exposure);
				Card.Color = Scaled(Leaves.Tint * LimbShade * ShadeJitter(Leaves.Jitter, Random), FMath::Lerp(Leaves.InnerShade, 1.f, Exposure));
				Card.Wind = Stem.WindAt(T);
				Card.TipWind = Stem.WindEnd > 0.f ? 0.15f : 0.f;
				// The far LODs keep clumps first: few cards, the most leaves.
				Card.Keep = Random.FRand() * 0.7f + Exposure * 0.3f + (bClump ? 0.25f : 0.f);
				Cards.Add(Card);
			}
		}
		Cards.StableSort([](const FCard& A, const FCard& B) { return A.Keep > B.Keep; });
		if (Cards.Num() > Leaves.MaxCards)
		{
			// A crown cut back here is thinner than its spacing asks for: raise MaxCards rather than tighten the spacing.
			UE_LOG(LogIronveilContent, Display, TEXT("Vegetation cards|%s|placed %d|kept %d"), IronveilMapPlantTextures::SheetName(Leaves.Sheet), Cards.Num(), Leaves.MaxCards);
			Cards.SetNum(Leaves.MaxCards);
		}
		return Cards;
	}

	FVector3f Out0(float Yaw) { return FVector3f(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f); }

	FVector3f RandomUnit(FRandomStream& Random)
	{
		const float Z = Random.FRandRange(-1.f, 1.f);
		const float Angle = Random.FRandRange(0.f, 2.f * PI);
		const float Flat = FMath::Sqrt(FMath::Max(1.f - Z * Z, 0.f));
		return FVector3f(Flat * FMath::Cos(Angle), Flat * FMath::Sin(Angle), Z);
	}

	void SortAndLog(TArray<FCard>& Cards, const FFoliage& Leaves, int32 Masses)
	{
		Cards.StableSort([](const FCard& A, const FCard& B) { return A.Keep > B.Keep; });
		UE_LOG(LogIronveilContent, Display, TEXT("Vegetation cards|%s|masses %d|cards %d"), IronveilMapPlantTextures::SheetName(Leaves.Sheet), Masses, Cards.Num());
	}

	/**
	 * A broadleaf's crown: a puff at every branch end, more along the leafy stems (none crowding another), each a cap
	 * card over it, two cards crossed upright through its middle (so it is never seen through) and a shell of cards
	 * round it, tilted every way and bent back round it. Each card is shaded by where on its puff it sits (top and
	 * outer side light, underside dark) and by how deep and how low in the crown its puff is. Returned ranked so every
	 * LOD thins all the puffs evenly, keeping their caps and crossed cards longest.
	 */
	TArray<FCard> PlacePuffs(FSkeleton& Tree, const FFoliage& Leaves, const FEnvelope& Crown, const TArray<FCardShape>& Shapes, int32 Seed)
	{
		FRandomStream Random(Seed);
		const FVector3f Up = FVector3f::UpVector;
		struct FPuff
		{
			FVector3f Center = FVector3f::ZeroVector;
			float Radius = 100.f;
			float Wind = 0.f;
			int32 Limb = INDEX_NONE;
			/** A small mass closing a hole or covering a limb's end: half the cards. */
			bool bSmall = false;
		};
		TArray<FPuff> Puffs;
		auto Offer = [&](FVector3f Center, float Radius, float Wind, int32 Limb)
		{
			// No mass hangs out under the crown: its lowest leaves end about at the crown's bottom, clear of the ground.
			Center.Z = FMath::Max(Center.Z, Crown.Bottom + Radius * 0.7f);
			for (const FPuff& Other : Puffs)
			{
				if (FVector3f::Distance(Other.Center, Center) < (Other.Radius + Radius) * Leaves.PuffApart)
				{
					return;
				}
			}
			Puffs.Add({ Center, Radius, Wind, Limb, false });
		};
		// The branch ends first: they draw the crown's outline.
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (const FStem& Stem : Tree.Stems)
			{
				if (Pass == 0 && Stem.Level == 0 && Leaves.bLeaderPuff)
				{
					const float Radius = Random.FRandRange(Leaves.PuffRadius.X, Leaves.PuffRadius.Y);
					Offer(Stem.At(1.f) - Stem.DirectionAt(1.f) * (Radius * 0.3f), Radius, Stem.WindEnd, Stem.Limb);
				}
				if (Stem.Level < Leaves.FromLevel || Stem.Length() < 10.f)
				{
					continue;
				}
				if (Pass == 0)
				{
					if (Stem.Children == 0)
					{
						const float Radius = Random.FRandRange(Leaves.PuffRadius.X, Leaves.PuffRadius.Y);
						Offer(Stem.At(1.f) + Stem.DirectionAt(1.f) * (Radius * 0.2f) + Up * (Radius * 0.15f), Radius, Stem.WindEnd, Stem.Limb);
					}
					continue;
				}
				if (Leaves.PuffSpacing <= 0.f)
				{
					continue;
				}
				const float From = Stem.Level == Leaves.FromLevel ? Leaves.FromT : Leaves.DeeperFromT;
				const int32 Count = FMath::RoundToInt(Stem.Length() * (1.f - From) / Leaves.PuffSpacing);
				for (int32 Index = 0; Index < Count; ++Index)
				{
					const float T = From + (1.f - From) * (Index + Random.FRandRange(0.25f, 0.75f)) / Count;
					const float Radius = Random.FRandRange(Leaves.PuffRadius.X, Leaves.PuffRadius.Y) * 0.9f;
					Offer(Stem.At(T) + Up * (Radius * Random.FRandRange(0.15f, 0.45f)) + RandomUnit(Random) * (Radius * 0.25f), Radius, Stem.WindAt(T), Stem.Limb);
				}
			}
		}

		// Then the crown's outline itself, ring by ring: wherever the limbs left a side of it bare, a mass is set just
		// inside its surface (and a few under its middle), so the crown is whole from every side and from below.
		const float Typical = 0.5f * (Leaves.PuffRadius.X + Leaves.PuffRadius.Y);
		const float FillStep = Typical;
		const float CrownHeight = Crown.Top - Crown.Bottom;
		const int32 Rows = FMath::Max(2, FMath::RoundToInt(CrownHeight * 0.84f / FillStep));
		// A mass set by the crown's shape, not by a branch, sways and is shaded with the mass nearest it.
		auto NearestTo = [&](const FVector3f& Center)
		{
			FPuff Like;
			Like.Wind = 0.5f;
			float Nearest = TNumericLimits<float>::Max();
			for (const FPuff& Other : Puffs)
			{
				const float Distance = FVector3f::DistSquared(Other.Center, Center);
				if (Distance < Nearest)
				{
					Nearest = Distance;
					Like = Other;
				}
			}
			return Like;
		};
		auto Fill = [&](float H, float Azimuth, float Share)
		{
			const float Radius = Random.FRandRange(Leaves.PuffRadius.X, Leaves.PuffRadius.Y) * Random.FRandRange(0.7f, 1.15f);
			const float Out = FMath::Max(Crown.RadiusAt(H, Azimuth) - Radius * 0.7f, 0.f) * Share;
			const FVector3f Center(Crown.Center.X + FMath::Cos(Azimuth) * Out, Crown.Center.Y + FMath::Sin(Azimuth) * Out * Crown.Squash, Crown.Bottom + H * CrownHeight);
			const FPuff Like = NearestTo(Center);
			Offer(Center, Radius, Like.Wind, Like.Limb);
		};
		for (int32 Row = 0; Row <= Rows && Leaves.bFillCrown; ++Row)
		{
			const float H = FMath::Lerp(0.1f, 0.94f, static_cast<float>(Row) / Rows);
			const float Ring = FMath::Max(Crown.RadiusAt(H, 0.f) - Typical * 0.7f, 0.f);
			const int32 Count = FMath::Max(1, FMath::RoundToInt(2.f * PI * Ring / FillStep));
			const float Start = Random.FRandRange(0.f, 2.f * PI);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Fill(H, Start + 2.f * PI * (Index + Random.FRandRange(-0.2f, 0.2f)) / Count, 1.f);
			}
			Fill(H, Start, 0.f);
			const int32 Inner = H < 0.5f ? FMath::RoundToInt(PI * Ring / FillStep) : 0;
			for (int32 Index = 0; Index < Inner; ++Index)
			{
				Fill(H, Start + 1.f + 2.f * PI * Index / Inner, 0.45f);
			}
		}

		// Inside a mass's leaves: within its flattened ball, short of the shell's ragged edge.
		auto InMass = [&](const FVector3f& Point, const FVector3f& Center, float Radius)
		{
			FVector3f Offset = Point - Center;
			Offset.Z /= FMath::Max(Leaves.PuffFlat, 0.3f);
			return Offset.Size() < Radius * 0.9f;
		};
		auto Covered = [&](const FVector3f& Point)
		{
			for (const FPuff& Puff : Puffs)
			{
				if (InMass(Point, Puff.Center, Puff.Radius))
				{
					return true;
				}
			}
			return false;
		};
		const float Small = FMath::Max(Leaves.PuffRadius.X * 0.85f, Typical * 0.8f);
		const float SmallLowest = Crown.Bottom + Small * 0.7f;

		// Then the holes: any spot just inside the crown's surface that no mass reaches gets a small one of its own, so
		// no side of the crown shows the sky through it.
		int32 Closed = 0;
		const float GapStep = Small * 1.1f;
		const int32 GapRows = FMath::Max(2, FMath::RoundToInt(CrownHeight * 0.84f / GapStep));
		for (int32 Row = 0; Row <= GapRows && Leaves.bFillCrown; ++Row)
		{
			const float H = FMath::Lerp(0.1f, 0.94f, static_cast<float>(Row) / GapRows);
			const int32 Count = FMath::Max(1, FMath::RoundToInt(2.f * PI * FMath::Max(Crown.RadiusAt(H, 0.f) - Small * 0.7f, 0.f) / GapStep));
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const float Azimuth = 2.f * PI * (Index + 0.5f * (Row % 2)) / Count;
				const float Out = FMath::Max(Crown.RadiusAt(H, Azimuth) - Small * 0.7f, 0.f);
				const FVector3f Center(Crown.Center.X + FMath::Cos(Azimuth) * Out, Crown.Center.Y + FMath::Sin(Azimuth) * Out * Crown.Squash,
					FMath::Max(Crown.Bottom + H * CrownHeight, SmallLowest));
				if (!Covered(Center))
				{
					const FPuff Like = NearestTo(Center);
					Puffs.Add({ Center, Small, Like.Wind, Like.Limb, true });
					++Closed;
				}
				// The upper crown is closed half way in as well: seen level, a gap there shows the sky right through it.
				const FVector3f Inner(Crown.Center.X + (Center.X - Crown.Center.X) * 0.45f, Crown.Center.Y + (Center.Y - Crown.Center.Y) * 0.45f, Center.Z);
				if (H > 0.45f && Index % 2 == 0 && !Covered(Inner))
				{
					const FPuff Like = NearestTo(Inner);
					Puffs.Add({ Inner, Small, Like.Wind, Like.Limb, true });
					++Closed;
				}
			}
		}

		// No limb ends bare. From the twigs inward: one whose tip no mass covers gets a small mass there; where no leaves
		// may hang (out under the crown) it is not drawn, and neither is a limb left with no drawn twig and a bare tip.
		int32 Hidden = 0;
		TArray<int32> HiddenChildren;
		HiddenChildren.Init(0, Tree.Stems.Num());
		for (int32 Index = Tree.Stems.Num() - 1; Index >= 0; --Index)
		{
			FStem& Stem = Tree.Stems[Index];
			const FVector3f Tip = Stem.At(1.f);
			if (Stem.Level < FMath::Max(Leaves.FromLevel, 1) || Stem.Children > HiddenChildren[Index] || Covered(Tip))
			{
				continue;
			}
			const FVector3f Center(Tip.X, Tip.Y, FMath::Max(Tip.Z, SmallLowest));
			if (Stem.Children == 0 && InMass(Tip, Center, Small))
			{
				Puffs.Add({ Center, Small, Stem.WindEnd, Stem.Limb, true });
				continue;
			}
			Stem.bBare = true;
			++Hidden;
			if (Stem.Parent != INDEX_NONE)
			{
				++HiddenChildren[Stem.Parent];
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Vegetation crown|%s|holes closed %d|bare stems hidden %d"), IronveilMapPlantTextures::SheetName(Leaves.Sheet), Closed, Hidden);

		TArray<FCard> Cards;
		TMap<int32, FLinearColor> LimbShades;
		const int32 PerPuff = FMath::Max(Leaves.PuffCards, 4);
		for (const FPuff& Puff : Puffs)
		{
			if (!LimbShades.Contains(Puff.Limb))
			{
				LimbShades.Add(Puff.Limb, ShadeJitter(Leaves.Jitter * 0.6f, Random));
			}
			const FLinearColor PuffShade = LimbShades[Puff.Limb] * ShadeJitter(Leaves.Jitter, Random);
			const float AnyYaw = Random.FRandRange(0.f, 2.f * PI);
			FVector3f Outward(Puff.Center.X - Crown.Center.X, Puff.Center.Y - Crown.Center.Y, 0.f);
			Outward = Outward.Size() > 30.f ? Outward.GetSafeNormal() : FVector3f(FMath::Cos(AnyYaw), FMath::Sin(AnyYaw), 0.f);
			const FVector3f Across = FVector3f::CrossProduct(Up, Outward);
			const FVector3f Radii(Puff.Radius, Puff.Radius, Puff.Radius * Leaves.PuffFlat);
			const FVector3f Sun = (Up * 0.85f + Outward * 0.35f).GetSafeNormal();
			const float CrownLight = FMath::Clamp(FMath::SmoothStep(0.25f, 1.f, FMath::Min(Crown.Inside(Puff.Center), 1.2f)) * 0.6f + Crown.HeightShare(Puff.Center) * 0.4f, 0.f, 1.f);
			const float Phase = Random.FRand();
			const int32 PuffCards = Puff.bSmall ? FMath::Max(PerPuff / 2, 5) : PerPuff;
			for (int32 Index = 0; Index < PuffCards; ++Index)
			{
				FVector3f Direction;
				float Reach = 0.5f;
				float Scale = 1.f;
				float Tilt = 0.45f;
				float Dome = Leaves.Dome;
				float Rank = 1.f;
				float Lit = 0.4f;
				if (Index == 0)
				{
					// The cap.
					Direction = (Up + Outward * 0.35f + RandomUnit(Random) * 0.15f).GetSafeNormal();
					Tilt = 0.2f;
					Lit = 1.f;
				}
				else if (Index < 3)
				{
					// The two crossed through the middle.
					const float Yaw = Random.FRandRange(-0.4f, 0.4f) + (Index == 2 ? 0.5f * PI : 0.f);
					Direction = Outward * FMath::Cos(Yaw) + Across * FMath::Sin(Yaw);
					Reach = 0.12f;
					Scale = 1.2f;
					Tilt = 0.f;
					Dome = 0.f;
					Rank = 1.f - 0.03f * Index;
				}
				else
				{
					// The shell, spread evenly round the puff however many of its cards an LOD keeps.
					const float Z = FMath::Lerp(0.9f, -0.5f, FMath::Frac((Index - 3) * 0.618034f + Phase));
					const float Azimuth = Index * GoldenAngle + Phase * 2.f * PI;
					const float Flat = FMath::Sqrt(FMath::Max(1.f - Z * Z, 0.f));
					Direction = FVector3f(Flat * FMath::Cos(Azimuth), Flat * FMath::Sin(Azimuth), Z);
					Reach = Random.FRandRange(0.5f, 0.8f);
					Rank = 0.88f - 0.8f * (Index - 3) / FMath::Max(PuffCards - 3, 1);
					Lit = 0.5f + 0.5f * FVector3f::DotProduct(Direction, Sun);
				}
				FCard Card;
				Card.Facing = (Direction + RandomUnit(Random) * Tilt).GetSafeNormal(UE_SMALL_NUMBER, Direction);
				// The cluster grows up and out across its card.
				const FVector3f Grow = Up * 0.7f + Outward * 0.3f + RandomUnit(Random) * 0.6f;
				FVector3f AnyA;
				FVector3f AnyB;
				Perpendiculars(Card.Facing, AnyA, AnyB);
				Card.Axis = (Grow - Card.Facing * FVector3f::DotProduct(Grow, Card.Facing)).GetSafeNormal(UE_SMALL_NUMBER, AnyA);
				Card.Spray = FMath::Clamp(Leaves.Sprays[Random.RandRange(0, Leaves.Sprays.Num() - 1)], 0, Shapes.Num() - 1);
				Card.bMirror = Random.FRand() < 0.5f;
				Card.Size = Puff.Radius * Random.FRandRange(Leaves.PuffCardSize.X, Leaves.PuffCardSize.Y) * Scale;
				const FCardShape& Shape = Shapes[Card.Spray];
				const FVector3f Side = FVector3f::CrossProduct(Card.Facing, Card.Axis);
				const FVector3f Middle = Puff.Center + Direction * Radii * Reach;
				Card.Base = Middle - Card.Axis * (Shape.Middle.Y * Card.Size) - Side * (Shape.Middle.X * (Card.bMirror ? -1.f : 1.f) * Card.Size);
				Card.Dome = Dome;
				Card.Puff = Puff.Center;
				Card.PuffRadii = Radii;
				const float Exposure = FMath::Clamp(0.55f * Lit + 0.45f * CrownLight, 0.f, 1.f);
				Card.Color = Scaled(Leaves.Tint * PuffShade, FMath::Lerp(Leaves.InnerShade, 1.f, Exposure));
				Card.Wind = Puff.Wind;
				Card.TipWind = Puff.Wind > 0.f ? 0.12f : 0.f;
				Card.Keep = Rank + Random.FRand() * 0.04f;
				Cards.Add(Card);
			}
		}
		SortAndLog(Cards, Leaves, Puffs.Num());
		return Cards;
	}

	/**
	 * A pine's foliage: on every branch a bough lying along it (seen from above and below), two more rolled either side
	 * of it (seen from beside the tree), side boughs forking off it and tassels hanging under it; a tuft of boughs
	 * climbing round the leader's top. The LODs drop the tassels first, then the side and rolled boughs.
	 */
	TArray<FCard> PlaceBoughs(const FSkeleton& Tree, const FFoliage& Leaves, const FEnvelope& Crown, const TArray<FCardShape>& Shapes, int32 Seed)
	{
		FRandomStream Random(Seed);
		const FVector3f Up = FVector3f::UpVector;
		TArray<FCard> Cards;
		auto Add = [&](const FVector3f& Base, const FVector3f& Axis, const FVector3f& Toward, float Size, float Wind, float Keep, float Shade)
		{
			FCard Card;
			Card.Base = Base;
			Card.Axis = Axis;
			Card.Facing = (Toward - Axis * FVector3f::DotProduct(Toward, Axis)).GetSafeNormal(UE_SMALL_NUMBER, Up);
			Card.Size = Size;
			Card.Spray = FMath::Clamp(Leaves.Sprays[Random.RandRange(0, Leaves.Sprays.Num() - 1)], 0, Shapes.Num() - 1);
			Card.bMirror = Random.FRand() < 0.5f;
			Card.Droop = Leaves.Droop;
			Card.Cup = Leaves.Cup;
			const FVector3f Middle = Base + Axis * (Size * 0.5f);
			const float Exposure = FMath::Clamp(FMath::SmoothStep(0.2f, 1.f, FMath::Min(Crown.Inside(Middle), 1.2f)) * 0.6f + Crown.HeightShare(Middle) * 0.4f, 0.f, 1.f);
			Card.Color = Scaled(Leaves.Tint * ShadeJitter(Leaves.Jitter, Random), FMath::Lerp(Leaves.InnerShade, 1.f, Exposure) * Shade);
			Card.Wind = Wind;
			Card.TipWind = 0.2f;
			Card.Keep = Keep + Random.FRand() * 0.05f;
			Cards.Add(Card);
		};
		int32 Branches = 0;
		for (const FStem& Stem : Tree.Stems)
		{
			if (Stem.Level == 0)
			{
				const FVector3f Top = Stem.At(1.f);
				const float Start = Random.FRandRange(0.f, 2.f * PI);
				// The tip: three sprays standing crossed over the leader's end, so it never ends in a bare spike.
				for (int32 Index = 0; Index < 3; ++Index)
				{
					const FVector3f Out = Out0(Start + Index * PI / 3.f);
					Add(Top - Up * 52.f, (Up + Out * Random.FRandRange(-0.08f, 0.08f)).GetSafeNormal(), Out, Leaves.CardSize.X * (Leaves.bClosedCrown ? 1.35f : 0.9f), Stem.WindEnd, 0.96f, 1.f);
				}
				if (!Leaves.bClosedCrown)
				{
					continue;
				}
				// The top: a spire of short boughs sloping down and out all round the leader, shorter toward the tip.
				for (int32 Index = 0; Index < 9; ++Index)
				{
					const float Yaw = Start + Index * GoldenAngle;
					const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
					const float Down = 15.f + 16.f * Index;
					Add(Top - Up * Down, (Out * 0.8f - Up * 0.45f).GetSafeNormal(), Up, Random.FRandRange(Leaves.CardSize.X, Leaves.CardSize.Y) * (0.45f + 0.055f * Index), Stem.WindEnd, 0.95f, 1.f);
				}
				// Short boughs hanging close round the leader all the way up the crown, turning as they climb, so the
				// trunk never shows as a bare pole between the tiers from any side. They start at the crown's foot: a
				// tall pine's bare trunk below its high crown keeps clear of them.
				const float WrapFrom = FMath::Max(0.33f, Crown.Bottom / FMath::Max(Top.Z, 1.f));
				const int32 Wraps = FMath::Max(FMath::RoundToInt(44.f * (0.95f - WrapFrom) / 0.62f), 8);
				for (int32 Index = 0; Index < Wraps; ++Index)
				{
					const float Share = (Index + 0.5f) / Wraps;
					const float T = FMath::Lerp(WrapFrom, 0.95f, Share);
					const FVector3f Out = Out0(Start + Index * GoldenAngle);
					Add(Stem.At(T) + Out * (Stem.RadiusAt(T) + 3.f) + Up * 10.f, (Out * 0.42f - Up * 0.9f).GetSafeNormal(), Out,
						Random.FRandRange(Leaves.CardSize.X, Leaves.CardSize.Y) * FMath::Lerp(1.25f, 0.7f, Share), Stem.WindAt(T), 0.9f, 0.82f);
				}
				// A second turn of them round the top third, where the tiers are short and the leader showed between them.
				const int32 TopWraps = 16;
				for (int32 Index = 0; Index < TopWraps; ++Index)
				{
					const float T = FMath::Lerp(0.7f, 0.97f, (Index + 0.5f) / TopWraps);
					const FVector3f Out = Out0(Start + PI + Index * GoldenAngle);
					Add(Stem.At(T) + Out * (Stem.RadiusAt(T) + 3.f) + Up * 10.f, (Out * 0.42f - Up * 0.9f).GetSafeNormal(), Out,
						Random.FRandRange(Leaves.CardSize.X, Leaves.CardSize.Y) * 0.8f, Stem.WindAt(T), 0.88f, 0.82f);
				}
				continue;
			}
			if (Stem.Level != 1 || Stem.Length() < 30.f)
			{
				continue;
			}
			++Branches;
			// An open crown's limbs bare for their inner part, their needles gathered into clumps out along them.
			const bool bOpen = !Leaves.bClosedCrown;
			const FVector3f Start = Stem.At(bOpen ? 0.4f : 0.06f);
			const FVector3f End = Stem.At(1.f);
			const FVector3f Axis = (End - Start).GetSafeNormal(UE_SMALL_NUMBER, Up);
			// The painted bough is about nine tenths of its card long.
			const float Size = FVector3f::Distance(End, Start) * 1.25f;
			const float Wind = Stem.WindAt(0.5f);
			Add(Start, Axis, Up, Size, Wind, 1.f, 1.f);
			const FVector3f UpFace = (Up - Axis * FVector3f::DotProduct(Up, Axis)).GetSafeNormal(UE_SMALL_NUMBER, Up);
			const FVector3f SideFace = FVector3f::CrossProduct(Axis, UpFace);
			const FVector3f Out = FVector3f(Axis.X, Axis.Y, 0.f).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::ForwardVector);
			const FVector3f Across = FVector3f::CrossProduct(Up, Out);
			for (const float Sign : { -1.f, 1.f })
			{
				// Rolled either side into a shallow roof over the branch.
				const float Roll = Sign * Random.FRandRange(0.45f, 0.7f);
				// An open crown's limb keeps one, its clump rounded on one side and the limb left to show on the other.
				if (!bOpen || Sign > 0.f)
				{
					Add(Start, Axis, UpFace * FMath::Cos(Roll) + SideFace * FMath::Sin(Roll), Size * Random.FRandRange(0.85f, 0.98f), Wind, 0.7f, 0.92f);
				}
				// Side boughs forking off the branch, level with it, so each tier of branches closes into a skirt.
				for (const float T : { 0.3f, 0.58f })
				{
					if (bOpen && T < 0.5f)
					{
						continue;
					}
					const FVector3f SideAxis = (Axis * 0.75f + Across * (Sign * Random.FRandRange(0.6f, 0.9f)) - Up * Random.FRandRange(0.2f, 0.45f)).GetSafeNormal();
					Add(Stem.At(T), SideAxis, Up, Size * (1.f - T) * Random.FRandRange(0.8f, 0.95f), Stem.WindAt(T), 0.55f, 0.96f);
				}
			}
			// A skirt close in round the trunk, broadside to whoever looks at the tree, so the trunk never shows through a
			// tier from any side.
			for (const float T : { 0.06f, 0.2f })
			{
				if (!Leaves.bClosedCrown)
				{
					break;
				}
				const float Turn = Random.FRandRange(-0.5f, 0.5f);
				Add(Stem.At(T) + Up * 12.f, (Out * 0.45f - Up * 0.9f).GetSafeNormal(), Out * FMath::Cos(Turn) + Across * FMath::Sin(Turn),
					Random.FRandRange(Leaves.CardSize.X, Leaves.CardSize.Y) * 1.2f, Stem.WindAt(T), 0.6f, 0.8f);
			}
			const int32 Count = FMath::RoundToInt(Stem.Length() * 0.65f / FMath::Max(Leaves.Spacing, 1.f));
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const float T = (bOpen ? 0.45f : 0.3f) + (bOpen ? 0.5f : 0.65f) * (Index + Random.FRand()) / Count;
				const float Yaw = Random.FRandRange(0.f, 2.f * PI);
				Add(Stem.At(T), (Out * 0.5f + Up * Leaves.TasselLift + RandomUnit(Random) * 0.3f).GetSafeNormal(), Out * FMath::Cos(Yaw) + Across * FMath::Sin(Yaw),
					Random.FRandRange(Leaves.CardSize.X, Leaves.CardSize.Y), Stem.WindAt(T), 0.3f, 0.85f);
			}
		}
		SortAndLog(Cards, Leaves, Branches);
		return Cards;
	}

	/**
	 * A card cut to its spray's outline: a fan of eight triangles round the painting's middle, cupped across and
	 * drooping toward its far end. Grow > 1 for a far LOD's fewer, bigger cards, grown about the middle so the crown
	 * keeps its outline.
	 */
	void AddCard(FIronveilMeshBuilder& Mesh, const FCard& Card, const FCardShape& Shape, const FEnvelope& Crown, float VolumeNormals, float Grow)
	{
		const float Size = Card.Size * Grow;
		const FVector3f Side = FVector3f::CrossProduct(Card.Facing, Card.Axis).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::RightVector);
		const float Mirror = Card.bMirror ? -1.f : 1.f;
		const FVector3f Base = Card.Base + Card.Axis * (Shape.Middle.Y * Card.Size * (1.f - Grow));
		const bool bPuff = Card.PuffRadii.X > 0.f;
		auto Vertex = [&](const FVector2f& Local)
		{
			const float Bend = Card.Cup * Local.X * Local.X * 2.f - Card.Dome * (Local - Shape.Middle).SizeSquared() * 4.f;
			const FVector3f P = Base + Side * (Local.X * Mirror * Size) + Card.Axis * (Local.Y * Size) + Card.Facing * (Bend * Size) - FVector3f::UpVector * (Card.Droop * Size * Local.Y * Local.Y);
			// Lit as part of a mass: a puff's card by its puff's ball, any other by its own outer side, both turned toward
			// the crown's surface.
			const FVector3f Volume = Crown.NormalAt(P);
			FVector3f Normal;
			if (bPuff)
			{
				const FVector3f Ball = ((P - Card.Puff) / Card.PuffRadii).GetSafeNormal(UE_SMALL_NUMBER, Card.Facing);
				Normal = (Ball * (1.f - VolumeNormals) + Volume * VolumeNormals + FVector3f(0.f, 0.f, 0.12f)).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
			}
			else
			{
				const FVector3f Own = FVector3f::DotProduct(Card.Facing, Volume) < 0.f ? -Card.Facing : Card.Facing;
				Normal = FMath::Lerp(Own, Volume, VolumeNormals).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
			}
			return Mesh.AddVertex(P, Normal, WithWind(Card.Color, Card.Wind + Card.TipWind * FMath::Max(Local.Y, 0.f)), Shape.UV(Local));
		};
		const int32 Middle = Vertex(Shape.Middle);
		int32 First = INDEX_NONE;
		int32 Previous = INDEX_NONE;
		for (const FVector2f& Corner : Shape.Outline)
		{
			const int32 Index = Vertex(Corner);
			if (Previous == INDEX_NONE)
			{
				First = Index;
			}
			else
			{
				Mesh.AddTriangle(LeafSection, Middle, Previous, Index, Card.Facing);
			}
			Previous = Index;
		}
		if (First != INDEX_NONE && Previous != First)
		{
			Mesh.AddTriangle(LeafSection, Middle, Previous, First, Card.Facing);
		}
	}

	/** A plant planned once and drawn at every LOD from the same plan. */
	struct FPlan
	{
		FSkeleton Tree;
		TArray<FCard> Cards;
		FEnvelope Crown;
		FLinearColor BarkTint = FLinearColor::White;
		bool bMoss = false;
		float VolumeNormals = 0.6f;
		TArray<float> LodShare = { 1.f, 0.55f, 0.26f, 0.11f };
		TArray<float> LodGrow = { 1.f, 1.32f, 1.9f, 2.8f };
	};

	FPlan PlanTree(const FSpecies& Species, const FSheet& Sheet)
	{
		FPlan Plan;
		Plan.Tree = GrowTree(Species);
		Plan.Crown = Species.Envelope;
		const int32 Seed = Species.Seed * 7 + 3;
		switch (Species.Leaves.Crown)
		{
		case ECrown::Puffs: Plan.Cards = PlacePuffs(Plan.Tree, Species.Leaves, Species.Envelope, Sheet.Sprays, Seed); break;
		case ECrown::Boughs: Plan.Cards = PlaceBoughs(Plan.Tree, Species.Leaves, Species.Envelope, Sheet.Sprays, Seed); break;
		default: Plan.Cards = PlaceCards(Plan.Tree, Species.Leaves, Species.Envelope, Sheet.Sprays, Seed); break;
		}
		Plan.LodShare = Species.Leaves.LodShare;
		Plan.LodGrow = Species.Leaves.LodGrow;
		Plan.BarkTint = Species.BarkTint;
		Plan.bMoss = Species.bMoss;
		Plan.VolumeNormals = Species.Leaves.VolumeNormals;
		return Plan;
	}

	void BuildPlan(FIronveilMeshBuilder& Mesh, const FPlan& Plan, const FSheet& Sheet, float BarkTile, int32 LOD)
	{
		for (const FStem& Stem : Plan.Tree.Stems)
		{
			int32 Sides = 0;
			int32 Rings = 0;
			if (StemDetail(Stem, LOD, Sides, Rings))
			{
				AddStemMesh(Mesh, Stem, Sides, Rings, Plan.BarkTint * Stem.Tint, BarkTile, Plan.bMoss);
			}
		}
		const int32 Detail = FMath::Clamp(LOD, 0, FMath::Min(Plan.LodShare.Num(), Plan.LodGrow.Num()) - 1);
		const int32 Kept = FMath::Max(1, FMath::RoundToInt(Plan.Cards.Num() * Plan.LodShare[Detail]));
		for (int32 Index = 0; Index < FMath::Min(Kept, Plan.Cards.Num()); ++Index)
		{
			const FCard& Card = Plan.Cards[Index];
			AddCard(Mesh, Card, Sheet.Sprays[Card.Spray], Plan.Crown, Plan.VolumeNormals, Plan.LodGrow[Detail]);
		}
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Fruit and other small round parts.

	/** An ellipsoid along Axis (Radii.Z) with one texture spot for its colour (UV), Sides round and Rows from end to end. */
	void AddEllipsoid(FIronveilMeshBuilder& Mesh, int32 Section, const FVector3f& Center, const FVector3f& Axis, const FVector3f& Radii, int32 Sides, int32 Rows,
		const FVector2f& UV, const FLinearColor& Color, float Wind)
	{
		FVector3f A;
		FVector3f B;
		Perpendiculars(Axis, A, B);
		TArray<int32> Grid;
		for (int32 Row = 0; Row <= Rows; ++Row)
		{
			const float Polar = PI * Row / Rows;
			for (int32 Column = 0; Column < Sides; ++Column)
			{
				const float Theta = 2.f * PI * Column / Sides;
				const FVector3f Unit = (A * FMath::Cos(Theta) + B * FMath::Sin(Theta)) * FMath::Sin(Polar) + Axis * FMath::Cos(Polar);
				const FVector3f Offset = (A * FMath::Cos(Theta) * Radii.X + B * FMath::Sin(Theta) * Radii.Y) * FMath::Sin(Polar) + Axis * (FMath::Cos(Polar) * Radii.Z);
				// Lit a little from above, darker underneath (the vertex colour's shade).
				const float Shade = FMath::Lerp(0.78f, 1.f, 0.5f + 0.5f * Unit.Z);
				Grid.Add(Mesh.AddVertex(Center + Offset, Unit, WithWind(Scaled(Color, Shade), Wind), UV));
			}
		}
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Column = 0; Column < Sides; ++Column)
			{
				const int32 Next = (Column + 1) % Sides;
				const int32 V0 = Grid[Row * Sides + Column];
				const int32 V1 = Grid[Row * Sides + Next];
				const int32 V2 = Grid[(Row + 1) * Sides + Next];
				const int32 V3 = Grid[(Row + 1) * Sides + Column];
				const FVector3f Facing = (Mesh.GetVertices()[V0].Normal + Mesh.GetVertices()[V2].Normal).GetSafeNormal(UE_SMALL_NUMBER, Axis);
				if (Row == 0)
				{
					Mesh.AddTriangle(Section, V0, V2, V3, Facing);
				}
				else if (Row == Rows - 1)
				{
					Mesh.AddTriangle(Section, V0, V1, V2, Facing);
				}
				else
				{
					Mesh.AddQuad(Section, V0, V1, V2, V3, Facing);
				}
			}
		}
	}

	// -------------------------------------------------------------------------------------------------------------------
	// The coconut palm.

	/**
	 * A coconut palm's trunk: a swollen bole on a mat of roots fanning into the ground, then slender and of nearly the
	 * same girth all the way up (a little fuller and thinner by turns, as the tree's good and poor years left it),
	 * leaning out from its foot and curving back up toward the light, ringed by the scars of fallen fronds (its bark).
	 */
	void AddPalmTrunk(FIronveilMeshBuilder& Mesh, const FVector3f& Top, float Curve, bool bTall, float Tile, int32 LOD)
	{
		FRandomStream Random(bTall ? 186 : 185);
		const float Height = Top.Z;
		const FVector3f Base(0.f, 0.f, -30.f);
		FStem Trunk = MakeStem(Base, FVector3f(Curve * 1.1f / Height, 0.f, 1.f).GetSafeNormal(), Top, FVector3f(-0.06f, 0.f, 1.f).GetSafeNormal(), 24.f, 19.f, 0.012f, Random, 28);
		for (int32 Point = 0; Point < Trunk.Radii.Num(); ++Point)
		{
			const float Share = Trunk.Lengths[Point] / FMath::Max(Trunk.Length(), 1.f);
			const float Bole = 1.f + 0.3f * (1.f - FMath::SmoothStep(0.f, 170.f, Trunk.Points[Point].Z));
			const float Neck = 1.f - 0.1f * FMath::SmoothStep(0.82f, 1.f, Share);
			Trunk.Radii[Point] = FMath::Lerp(18.f, 14.f, Share) * Bole * Neck;
		}
		Trunk.Flare = 0.32f;
		Trunk.FlareLobes = 0;
		Trunk.FlareHeight = 55.f;
		Trunk.Swell = 0.045f;
		Trunk.SwellPhase = Random.FRandRange(0.f, 2.f * PI);
		Trunk.Bumpy = 0.025f;
		Trunk.BumpPhase = Random.FRandRange(0.f, 2.f * PI);
		Trunk.WindEnd = 0.3f;
		Trunk.bGrounded = true;
		const int32 Sides[] = { 14, 9, 6, 4 };
		const int32 Rings[] = { 20, 10, 5, 3 };
		AddStemMesh(Mesh, Trunk, Sides[LOD], Rings[LOD], FLinearColor(0.8f, 0.76f, 0.7f), Tile, false);

		// The root mat: dozens of thin roots fanning out of the bole into the ground.
		const int32 Roots = LOD == 0 ? 16 : (LOD == 1 ? 8 : 0);
		for (int32 Root = 0; Root < Roots; ++Root)
		{
			const float Yaw = Root * GoldenAngle + Random.FRandRange(-0.2f, 0.2f);
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const FVector3f Start = Out * 31.f + FVector3f(0.f, 0.f, Random.FRandRange(4.f, 30.f));
			const FVector3f End = Out * Random.FRandRange(52.f, 80.f) - FVector3f(0.f, 0.f, 12.f);
			const float Radius = Random.FRandRange(1.8f, 3.f);
			FStem Stem = MakeStem(Start, (Out + FVector3f(0.f, 0.f, -0.4f)).GetSafeNormal(), End, (Out * 0.4f - FVector3f::UpVector).GetSafeNormal(), Radius, Radius * 0.7f, 0.06f, Random, 3);
			Stem.bBuried = true;
			Stem.bGrounded = true;
			AddStemMesh(Mesh, Stem, LOD == 0 ? 4 : 3, 2, FLinearColor(0.8f, 0.6f, 0.45f), Tile, false);
		}
	}

	/**
	 * A coconut palm: the trunk above; a full, heavy crown of fronds in a spiral, the young ones held up, the old ones
	 * arching over and hanging well below the crown, each a rib with its leaflets either side in a V that deepens toward the tip; two dead fronds
	 * hanging brown against the trunk; frond bases wrapped round the crown; bunches of coconuts on their stalks under
	 * it. The tall one is straighter, with fewer fronds.
	 */
	void BuildPalm(FIronveilMeshBuilder& Mesh, const FBox2f& Frond, const FVector2f& NutUV, float Tile, bool bTall, int32 LOD)
	{
		FRandomStream Random(bTall ? 86 : 85);
		const float Height = bTall ? 760.f : 610.f;
		const float Curve = bTall ? 55.f : 110.f;
		const FVector3f Top(Curve, Random.FRandRange(-25.f, 25.f), Height);
		AddPalmTrunk(Mesh, Top, Curve, bTall, Tile, LOD);

		const FVector3f Crown = Top + FVector3f(0.f, 0.f, 10.f);
		const int32 Green = bTall ? 28 : 32;
		constexpr int32 Dead = 2;
		const int32 Steps = LOD == 0 ? 8 : (LOD == 1 ? 5 : (LOD == 2 ? 3 : 2));
		// Near, each side of a frond is two strips, so the leaflets fold down from the rib and then hang at their tips.
		const bool bHanging = LOD < 2;
		const float Start = Random.FRandRange(0.f, 2.f * PI);
		const FVector3f LightCenter = Crown - FVector3f(0.f, 0.f, 110.f);
		for (int32 FrondIndex = 0; FrondIndex < Green + Dead; ++FrondIndex)
		{
			FRandomStream FrondRandom(FrondIndex * 31 + (bTall ? 7 : 3));
			const bool bDead = FrondIndex >= Green;
			// The LODs keep a share of the fronds, spread round the crown; the far ones drop the dead.
			const bool bShown = LOD == 0 || (LOD == 1 ? FrondIndex % 3 != 2 : (FrondIndex % (LOD == 2 ? 2 : 3) == 0 && !bDead));
			const float Yaw = Start + FrondIndex * GoldenAngle + FrondRandom.FRandRange(-0.15f, 0.15f);
			const float Age = bDead ? 1.f : (FrondIndex + 0.5f) / Green;
			if (!bShown)
			{
				continue;
			}
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const FVector3f Across(-Out.Y, Out.X, 0.f);
			const float Elevation = FMath::DegreesToRadians(bDead ? FrondRandom.FRandRange(-78.f, -62.f) : FMath::Lerp(68.f, -36.f, Age) + FrondRandom.FRandRange(-7.f, 7.f));
			const float Length = (bDead ? 250.f : FMath::Lerp(270.f, 380.f, FMath::Min(Age * 1.5f, 1.f))) * FrondRandom.FRandRange(0.92f, 1.06f);
			const float Droop = bDead ? 0.15f : FMath::Lerp(0.35f, 1.15f, Age);
			const FVector3f Direction = Out * FMath::Cos(Elevation) + FVector3f::UpVector * FMath::Sin(Elevation);
			const float HalfWidth = bDead ? 36.f : FMath::Lerp(76.f, 96.f, Age) * FrondRandom.FRandRange(0.92f, 1.08f);
			const float Twist = bDead ? 0.f : FrondRandom.FRandRange(-0.3f, 0.3f);
			const float Tone = bDead ? 1.f : FrondRandom.FRandRange(0.88f, 1.06f);
			const FVector3f Root = Crown + Out * 14.f;
			int32 Previous[5] = { INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE };
			const int32 Columns = bHanging ? 5 : 3;
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				const float T = static_cast<float>(Step) / Steps;
				const FVector3f Rib = Root + Direction * Length * T - FVector3f(0.f, 0.f, Droop * Length * T * T * 0.55f);
				// The frond rolls a little along its length, so no two lie flat the same way.
				const float Roll = Twist * T;
				const FVector3f Side = Across * FMath::Cos(Roll) + FVector3f::UpVector * FMath::Sin(Roll);
				const float Fold = FMath::DegreesToRadians(bDead ? 72.f : FMath::Lerp(16.f, 38.f, T));
				const float Hang = FMath::DegreesToRadians(bDead ? 80.f : FMath::Lerp(40.f, 66.f, T));
				const float Width = HalfWidth * FMath::Min(T * 4.f + 0.1f, 1.f) * (1.f - 0.45f * T * T);
				const float Inner = bHanging ? 0.62f : 1.f;
				const FVector3f Drop(0.f, 0.f, 1.f);
				FVector3f Points[5];
				float Across01[5];
				const FVector3f InLeft = Rib - Side * Width * Inner * FMath::Cos(Fold) - Drop * Width * Inner * FMath::Sin(Fold);
				const FVector3f InRight = Rib + Side * Width * Inner * FMath::Cos(Fold) - Drop * Width * Inner * FMath::Sin(Fold);
				if (bHanging)
				{
					const float Outer = Width * (1.f - Inner);
					Points[0] = InLeft - Side * Outer * FMath::Cos(Hang) - Drop * Outer * FMath::Sin(Hang);
					Points[1] = InLeft;
					Points[2] = Rib;
					Points[3] = InRight;
					Points[4] = InRight + Side * Outer * FMath::Cos(Hang) - Drop * Outer * FMath::Sin(Hang);
					const float Marks[5] = { 0.f, 0.5f * (1.f - Inner), 0.5f, 0.5f * (1.f + Inner), 1.f };
					FMemory::Memcpy(Across01, Marks, sizeof(Marks));
				}
				else
				{
					Points[0] = InLeft;
					Points[1] = Rib;
					Points[2] = InRight;
					Across01[0] = 0.f;
					Across01[1] = 0.5f;
					Across01[2] = 1.f;
				}
				const float U = FMath::Lerp(Frond.Min.X, Frond.Max.X, T);
				// Darker toward the crown's heart and on the old low fronds; the young ones up top catch the sun.
				const float Shade = Tone * FMath::Lerp(0.6f, 1.f, FMath::Clamp(0.25f + 0.55f * T + 0.35f * (1.f - Age), 0.f, 1.f));
				const float Wind = bDead ? 0.3f + 0.3f * T : 0.35f + 0.65f * T;
				auto Normal = [&](const FVector3f& P) { return FMath::Lerp(FVector3f::UpVector, (P - LightCenter).GetSafeNormal(), 0.55f).GetSafeNormal(); };
				int32 Row[5] = { INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE };
				for (int32 Column = 0; Column < Columns; ++Column)
				{
					// The hanging leaflet tips sit in the frond's own shadow.
					const bool bEdge = bHanging && (Column == 0 || Column == 4);
					const float Lit = Shade * (bEdge ? 0.86f : 1.f);
					const FLinearColor Color = bDead ? FLinearColor(0.95f * Lit, 0.66f * Lit, 0.34f * Lit) : FLinearColor(0.6f * Lit, 0.82f * Lit, 0.52f * Lit);
					Row[Column] = Mesh.AddVertex(Points[Column], Normal(Points[Column]), WithWind(Color, Wind), FVector2f(U, FMath::Lerp(Frond.Min.Y, Frond.Max.Y, Across01[Column])));
				}
				if (Step > 0)
				{
					for (int32 Column = 0; Column + 1 < Columns; ++Column)
					{
						Mesh.AddQuad(LeafSection, Previous[Column], Row[Column], Row[Column + 1], Previous[Column + 1], FVector3f::UpVector);
					}
				}
				FMemory::Memcpy(Previous, Row, sizeof(Row));
			}
			if (LOD == 0)
			{
				// The frond's woody base wrapped round the crown.
				FRandomStream BootRandom(FrondIndex);
				FStem Boot = MakeStem(Crown - FVector3f(0.f, 0.f, 35.f), (Out * 0.4f + FVector3f::UpVector).GetSafeNormal(), Root + Direction * 40.f, Direction, 9.f, 4.f, 0.f, BootRandom, 3);
				Boot.WindStart = 0.3f;
				Boot.WindEnd = 0.4f;
				AddStemMesh(Mesh, Boot, 4, 2, FLinearColor(0.75f, 0.68f, 0.55f), Tile, false);
			}
		}
		if (LOD < 2)
		{
			// Bunches of coconuts on stout stalks from among the frond bases, green to ripening brown, coloured from the
			// frond's rib in the leaf sheet.
			FRandomStream NutRandom(bTall ? 92 : 91);
			const int32 Bunches = 3;
			for (int32 Bunch = 0; Bunch < Bunches; ++Bunch)
			{
				const float Yaw = Start + 1.1f + Bunch * 2.3f;
				const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
				const FVector3f StalkStart = Crown + Out * 16.f - FVector3f(0.f, 0.f, 30.f + Bunch * 8.f);
				const FVector3f StalkEnd = StalkStart + Out * 34.f - FVector3f(0.f, 0.f, 26.f);
				if (LOD == 0)
				{
					FStem Stalk = MakeStem(StalkStart, (Out + FVector3f::UpVector * 0.2f).GetSafeNormal(), StalkEnd, (Out - FVector3f::UpVector).GetSafeNormal(), 3.f, 2.f, 0.f, NutRandom, 3);
					Stalk.WindStart = 0.3f;
					Stalk.WindEnd = 0.32f;
					AddStemMesh(Mesh, Stalk, 4, 2, FLinearColor(0.82f, 0.72f, 0.5f), Tile, false);
				}
				const int32 Nuts = LOD == 0 ? 5 + Bunch % 2 : 3;
				const FLinearColor Ripe = Bunch == 2 ? FLinearColor(0.95f, 0.72f, 0.42f) : FLinearColor(0.92f, 1.f, 0.72f);
				for (int32 Nut = 0; Nut < Nuts; ++Nut)
				{
					const float Around = Nut * GoldenAngle + NutRandom.FRandRange(-0.2f, 0.2f);
					const FVector3f Offset = FVector3f(FMath::Cos(Around), FMath::Sin(Around), 0.f) * 13.f - FVector3f(0.f, 0.f, (Nut % 3) * 9.f);
					const FVector3f Center = StalkEnd + Offset - FVector3f(0.f, 0.f, 6.f);
					const FVector3f Axis = (Offset.GetSafeNormal() * 0.6f - FVector3f::UpVector).GetSafeNormal();
					const float Size = NutRandom.FRandRange(0.92f, 1.08f);
					AddEllipsoid(Mesh, LeafSection, Center, Axis, FVector3f(12.f, 11.f, 14.f) * Size, LOD == 0 ? 8 : 5, LOD == 0 ? 5 : 3, NutUV,
						Scaled(Ripe, NutRandom.FRandRange(0.9f, 1.f)), 0.3f);
				}
			}
		}
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Bamboo: a clump of culms.

	/**
	 * A clump of bamboo (bash jhar): seventeen culms from one base, the middle ones tallest, leaning out a little more
	 * the farther out they stand and arching over at the top under their leaves; branches from the nodes of the upper
	 * half, short, alternate and drooping, each with sprays of long narrow leaves; two young culms not yet branched;
	 * culms green when young, yellowing with age.
	 */
	FPlan PlanBamboo(const FSheet& Sheet)
	{
		FRandomStream Random(301);
		FPlan Plan;
		FSkeleton& Tree = Plan.Tree;
		const FVector3f Up = FVector3f::UpVector;
		constexpr int32 Culms = 17;
		for (int32 CulmIndex = 0; CulmIndex < Culms; ++CulmIndex)
		{
			const float Yaw = CulmIndex * GoldenAngle + Random.FRandRange(-0.3f, 0.3f);
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const float Ring = FMath::Sqrt(Random.FRandRange(0.03f, 1.f));
			const bool bYoung = CulmIndex % 8 == 3;
			const float Height = (bYoung ? Random.FRandRange(280.f, 400.f) : Random.FRandRange(620.f, 780.f)) * FMath::Lerp(1.05f, 0.86f, Ring);
			const float Lean = FMath::DegreesToRadians(FMath::Lerp(3.f, 17.f, Ring) + Random.FRandRange(-3.f, 3.f));
			// The outer culms bow out and their tips hang past level: a fountain, not a bundle of sticks. The bend runs
			// over the culm's upper part, where its leaves hang along it.
			const float Arch = FMath::DegreesToRadians(bYoung ? 4.f : FMath::Lerp(38.f, 74.f, Ring) + Random.FRandRange(-6.f, 6.f));
			const FVector3f StartDirection = Up * FMath::Cos(Lean) + Out * FMath::Sin(Lean);
			const FVector3f MidDirection = Up * FMath::Cos(Lean + Arch * 0.5f) + Out * FMath::Sin(Lean + Arch * 0.5f);
			const FVector3f EndDirection = Up * FMath::Cos(Lean + Arch) + Out * FMath::Sin(Lean + Arch);
			const FVector3f Base = Out * (Ring * 62.f) - FVector3f(0.f, 0.f, 25.f);
			const FVector3f End = Base + StartDirection * (Height * 0.62f) + MidDirection * (Height * 0.4f);
			const float Radius = bYoung ? 4.6f : Random.FRandRange(5.f, 6.4f);
			FStem Culm = MakeStem(Base, StartDirection, End, EndDirection, Radius, Radius * 0.32f, 0.006f, Random, 18);
			for (int32 Point = 0; Point < Culm.Radii.Num(); ++Point)
			{
				// A culm keeps its girth most of the way up.
				Culm.Radii[Point] = FMath::Lerp(Radius, Radius * 0.32f, FMath::Pow(Culm.Lengths[Point] / FMath::Max(Culm.Length(), 1.f), 2.2f));
			}
			Culm.Level = 0;
			Culm.Limb = CulmIndex;
			Culm.bGrounded = true;
			Culm.WindEnd = bYoung ? 0.45f : 0.8f;
			Culm.MinSides = 6;
			Culm.MaxRings = 12;
			const float Age = Random.FRand();
			Culm.Tint = bYoung ? FLinearColor(0.82f, 1.f, 0.72f) : FMath::Lerp(FLinearColor(0.88f, 1.f, 0.78f), FLinearColor(1.f, 0.92f, 0.68f), Age);
			const int32 CulmStem = Tree.Stems.Add(MoveTemp(Culm));
			if (bYoung)
			{
				continue;
			}
			float Side = Random.FRand() < 0.5f ? 1.f : -1.f;
			for (float T = 0.42f; T < 0.95f; T += Random.FRandRange(0.045f, 0.07f), Side = -Side)
			{
				const FStem& Parent = Tree.Stems[CulmStem];
				const FVector3f Start = Parent.At(T);
				const FVector3f Along = Parent.DirectionAt(T);
				FVector3f A;
				FVector3f B;
				Perpendiculars(Along, A, B);
				const float Turn = Random.FRandRange(-0.6f, 0.6f);
				const FVector3f Around = (A * FMath::Cos(Turn) + B * FMath::Sin(Turn)) * Side;
				const FVector3f Direction = (Around * 0.85f + Along * 0.45f + Out * 0.25f).GetSafeNormal();
				const float Length = Random.FRandRange(70.f, 150.f) * (1.15f - 0.4f * T);
				const FVector3f BranchEnd = Start + Direction * Length - Up * (Length * 0.28f);
				const float BranchRadius = Random.FRandRange(0.9f, 1.3f);
				const float Wind = Parent.WindAt(T);
				FStem Branch = MakeStem(Start, Direction, BranchEnd, (Direction - Up * 0.7f).GetSafeNormal(), BranchRadius, BranchRadius * 0.45f, 0.06f, Random, 4);
				Branch.Level = 1;
				Branch.Limb = CulmIndex;
				Branch.WindStart = Wind;
				Branch.WindEnd = FMath::Min(Wind + 0.2f, 1.f);
				Branch.Tint = Tree.Stems[CulmStem].Tint;
				Tree.Stems.Add(MoveTemp(Branch));
				++Tree.Stems[CulmStem].Children;
			}
		}
		Plan.Crown.Bottom = 250.f;
		Plan.Crown.Top = 1150.f;
		Plan.Crown.Radius = 480.f;
		Plan.Crown.WidestAt = 0.62f;
		Plan.Crown.Lower = 0.7f;
		Plan.Crown.Upper = 0.6f;
		FFoliage Leaves;
		Leaves.Crown = ECrown::Sprays;
		Leaves.Sheet = ESheet::Bamboo;
		Leaves.Sprays = { 0, 1, 2, 3, 2, 3, 2, 3 };
		Leaves.CardSize = FVector2f(72.f, 96.f);
		Leaves.Spacing = 24.f;
		Leaves.FromLevel = 0;
		Leaves.FromT = 0.55f;
		Leaves.DeeperFromT = 0.15f;
		Leaves.UpBias = 0.f;
		Leaves.Droop = 0.25f;
		Leaves.Cup = 0.06f;
		Leaves.MaxCards = 850;
		Leaves.Tint = FLinearColor(0.95f, 0.97f, 0.92f);
		Leaves.InnerShade = 0.72f;
		Leaves.VolumeNormals = 0.5f;
		Plan.Cards = PlaceCards(Tree, Leaves, Plan.Crown, Sheet.Sprays, 302);
		Plan.BarkTint = FLinearColor(0.95f, 0.95f, 0.92f);
		Plan.VolumeNormals = Leaves.VolumeNormals;
		return Plan;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// The banana plant.

	/** How wide the painted banana leaf is at U along its strip (0 base .. 1 tip), as IronveilMapPlantTextures paints it. */
	float BananaLeafProfile(float U)
	{
		float Profile = FMath::Pow(FMath::SmoothStep(0.05f, 0.2f, U), 0.6f);
		if (U > 0.82f)
		{
			Profile *= FMath::Sqrt(FMath::Max(1.f - FMath::Square((U - 0.82f) / 0.18f), 0.f));
		}
		return Profile;
	}

	/**
	 * A banana leaf along a strip: the midrib from Root out along Out at Elevation, arching and drooping toward its tip,
	 * the blade either side of it folded a little down, cut to the painted leaf's outline so its clear corners are not
	 * drawn.
	 */
	void AddBananaLeaf(FIronveilMeshBuilder& Mesh, const FBox2f& Strip, const FVector3f& Root, const FVector3f& Out, float Elevation, float Length, float HalfWidth,
		float Droop, float FoldDegrees, int32 Steps, const FLinearColor& Tint, float Wind, const FVector3f& LightCenter)
	{
		const FVector3f Across(-Out.Y, Out.X, 0.f);
		const FVector3f Direction = Out * FMath::Cos(Elevation) + FVector3f::UpVector * FMath::Sin(Elevation);
		const float MidV = (Strip.Min.Y + Strip.Max.Y) * 0.5f;
		const float HalfV = (Strip.Max.Y - Strip.Min.Y) * 0.5f;
		int32 Previous[3] = { INDEX_NONE, INDEX_NONE, INDEX_NONE };
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			// Steps closer at the base, where the leaf widens fast.
			const float T = FMath::Pow(static_cast<float>(Step) / Steps, 1.25f);
			const FVector3f Rib = Root + Direction * (Length * T) - FVector3f(0.f, 0.f, Droop * Length * T * T * 0.6f);
			const float Cover = FMath::Clamp(BananaLeafProfile(T) + 0.06f, 0.05f, 1.f);
			const float Width = HalfWidth * Cover;
			const float Fold = FMath::DegreesToRadians(FoldDegrees * (0.6f + 0.4f * T));
			const FVector3f Left = Rib - Across * Width * FMath::Cos(Fold) - FVector3f(0.f, 0.f, Width * FMath::Sin(Fold));
			const FVector3f Right = Rib + Across * Width * FMath::Cos(Fold) - FVector3f(0.f, 0.f, Width * FMath::Sin(Fold));
			const float U = FMath::Lerp(Strip.Min.X, Strip.Max.X, T);
			const float Shade = FMath::Lerp(0.8f, 1.f, FMath::Clamp(0.4f + 0.6f * T, 0.f, 1.f));
			const FLinearColor Color = Scaled(Tint, Shade);
			const float LeafWind = Wind * (0.4f + 0.6f * T);
			auto Normal = [&](const FVector3f& P) { return FMath::Lerp(FVector3f::UpVector, (P - LightCenter).GetSafeNormal(), 0.45f).GetSafeNormal(); };
			int32 Row[3];
			Row[0] = Mesh.AddVertex(Left, Normal(Left), WithWind(Color, LeafWind), FVector2f(U, MidV - HalfV * Cover));
			Row[1] = Mesh.AddVertex(Rib, Normal(Rib), WithWind(Color, LeafWind), FVector2f(U, MidV));
			Row[2] = Mesh.AddVertex(Right, Normal(Right), WithWind(Color, LeafWind), FVector2f(U, MidV + HalfV * Cover));
			if (Step > 0)
			{
				Mesh.AddQuad(LeafSection, Previous[0], Row[0], Row[1], Previous[1], FVector3f::UpVector);
				Mesh.AddQuad(LeafSection, Previous[1], Row[1], Row[2], Previous[2], FVector3f::UpVector);
			}
			FMemory::Memcpy(Previous, Row, sizeof(Row));
		}
	}

	/**
	 * A banana plant (kola gach): a stout pseudostem of overlapping sheaths, a crown of great paddle leaves in a spiral
	 * (the young ones up, the old ones arching out and drooping, torn along their veins), the newest still rolled, two
	 * dead leaves hanging brown against the stem; a bunch of green bananas on its stalk with the purple bud (mocha) at
	 * its end; two young suckers at its foot.
	 */
	void BuildBanana(FIronveilMeshBuilder& Mesh, const FSheet& Sheet, float Tile, int32 LOD)
	{
		FRandomStream Random(401);
		const FBox2f GreenLeaf = Sheet.Strips[0];
		const FBox2f DryLeaf = Sheet.Strips[Sheet.Strips.Num() > 1 ? 1 : 0];
		const FVector3f Up = FVector3f::UpVector;
		const int32 Steps = LOD == 0 ? 10 : (LOD == 1 ? 6 : (LOD == 2 ? 3 : 2));
		auto Plant = [&](const FVector3f& Foot, float Height, float Radius, int32 Leaves, float LeafLength, bool bMain)
		{
			const float LeanYaw = Random.FRandRange(0.f, 2.f * PI);
			const FVector3f Lean(FMath::Cos(LeanYaw), FMath::Sin(LeanYaw), 0.f);
			const FVector3f Top = Foot + Up * Height + Lean * (Height * 0.06f);
			FStem Stem = MakeStem(Foot - FVector3f(0.f, 0.f, 20.f), Up, Top, (Up + Lean * 0.1f).GetSafeNormal(), Radius, Radius * 0.74f, 0.01f, Random, 8);
			Stem.Flare = 0.18f;
			Stem.FlareLobes = 0;
			Stem.FlareHeight = 40.f;
			Stem.Bumpy = 0.04f;
			Stem.BumpPhase = Random.FRandRange(0.f, 2.f * PI);
			Stem.bGrounded = true;
			Stem.WindEnd = 0.12f;
			const int32 Sides[] = { 10, 7, 5, 4 };
			const int32 Rings[] = { 6, 3, 2, 1 };
			AddStemMesh(Mesh, Stem, Sides[LOD], Rings[LOD], FLinearColor(0.92f, 0.95f, 0.84f), Tile, false);
			const FVector3f LightCenter = Top - Up * 60.f;
			const float Start = Random.FRandRange(0.f, 2.f * PI);
			for (int32 Leaf = 0; Leaf < Leaves; ++Leaf)
			{
				FRandomStream LeafRandom(Leaf * 17 + (bMain ? 5 : 11) + static_cast<int32>(Foot.X));
				const float Age = (Leaf + 0.5f) / Leaves;
				const float Yaw = Start + Leaf * GoldenAngle + LeafRandom.FRandRange(-0.15f, 0.15f);
				const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
				const float Elevation = FMath::DegreesToRadians(FMath::Lerp(66.f, -4.f, Age) + LeafRandom.FRandRange(-6.f, 6.f));
				const float Length = LeafLength * FMath::Lerp(0.8f, 1.05f, Age) * LeafRandom.FRandRange(0.93f, 1.05f);
				const float Droop = FMath::Lerp(0.2f, 1.05f, Age);
				const FLinearColor Tint = FLinearColor(0.97f, 0.98f, 0.93f) * LeafRandom.FRandRange(0.92f, 1.f);
				if (LOD >= 2 && Leaf % 2 == 1 && Leaf != Leaves - 1)
				{
					continue;
				}
				AddBananaLeaf(Mesh, GreenLeaf, Top - Up * (Age * 22.f) + Out * Radius * 0.5f, Out, Elevation, Length, Length * 0.17f, Droop, 14.f, Steps, Tint, 0.75f, LightCenter);
			}
			if (!bMain || LOD >= 2)
			{
				return Top;
			}
			// The newest leaf still rolled into a pale cigar above the crown.
			FStem Cigar = MakeStem(Top - Up * 10.f, Up, Top + Up * 75.f + Lean * 6.f, Up, Radius * 0.32f, Radius * 0.12f, 0.02f, Random, 4);
			Cigar.WindStart = 0.12f;
			Cigar.WindEnd = 0.3f;
			AddStemMesh(Mesh, Cigar, LOD == 0 ? 6 : 4, LOD == 0 ? 3 : 1, FLinearColor(0.78f, 1.f, 0.6f), Tile, false);
			// Dead leaves hanging brown down the stem.
			for (int32 Dead = 0; Dead < 2; ++Dead)
			{
				const float Yaw = Start + 1.3f + Dead * 2.9f;
				const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
				AddBananaLeaf(Mesh, DryLeaf, Top - Up * 30.f + Out * Radius, Out, FMath::DegreesToRadians(-78.f + Dead * 6.f), LeafLength * 0.78f, LeafLength * 0.1f, 0.05f, 45.f,
					FMath::Max(Steps / 2, 2), FLinearColor(0.95f, 0.85f, 0.7f), 0.25f, LightCenter);
			}
			return Top;
		};

		const FVector3f Top = Plant(FVector3f::ZeroVector, 235.f, 14.f, 11, 265.f, true);
		if (LOD < 2)
		{
			Plant(FVector3f(52.f, -28.f, 0.f), 115.f, 6.f, 4, 105.f, false);
			Plant(FVector3f(-30.f, 46.f, 0.f), 75.f, 4.5f, 3, 78.f, false);
		}
		if (LOD >= 2)
		{
			return;
		}
		// The bunch: a stout stalk arching out of the crown and down, hands of bananas curving up round it, the
		// purple bud at its end.
		FRandomStream BunchRandom(402);
		const FVector3f Out(FMath::Cos(0.6f), FMath::Sin(0.6f), 0.f);
		FStem Stalk = MakeStem(Top - Up * 15.f, (Out * 0.7f + Up * 0.4f).GetSafeNormal(), Top + Out * 65.f - Up * 95.f, -Up, 3.4f, 2.6f, 0.02f, BunchRandom, 8);
		Stalk.WindStart = 0.12f;
		Stalk.WindEnd = 0.2f;
		AddStemMesh(Mesh, Stalk, LOD == 0 ? 6 : 4, LOD == 0 ? 6 : 3, FLinearColor(0.8f, 0.92f, 0.6f), Tile, false);
		const int32 Hands = LOD == 0 ? 5 : 3;
		for (int32 Hand = 0; Hand < Hands; ++Hand)
		{
			const float T = 0.45f + 0.4f * Hand / FMath::Max(Hands - 1, 1);
			const FVector3f At = Stalk.At(T);
			const int32 Fingers = LOD == 0 ? 7 : 4;
			for (int32 Finger = 0; Finger < Fingers; ++Finger)
			{
				const float Around = 2.f * PI * Finger / Fingers + Hand * 0.5f;
				const FVector3f Side(FMath::Cos(Around), FMath::Sin(Around), 0.f);
				const FVector3f From = At + Side * 3.f;
				const FVector3f To = From + Side * 9.f + Up * 11.f;
				FStem Banana = MakeStem(From, (Side + Up * 0.2f).GetSafeNormal(), To, (Up + Side * 0.3f).GetSafeNormal(), 1.9f, 1.3f, 0.f, BunchRandom, 3);
				Banana.WindStart = 0.2f;
				Banana.WindEnd = 0.2f;
				AddStemMesh(Mesh, Banana, LOD == 0 ? 5 : 3, 2, FLinearColor(0.72f, 0.95f, 0.45f), Tile, false);
			}
		}
		const FVector3f Bud = Stalk.At(1.f) - Up * 14.f;
		AddEllipsoid(Mesh, BarkSection, Bud, -Up, FVector3f(7.f, 7.f, 15.f), LOD == 0 ? 8 : 5, LOD == 0 ? 5 : 3, FVector2f(0.5f, 0.5f), FLinearColor(0.62f, 0.2f, 0.3f), 0.2f);
	}

	FIronveilMeshCollisionShapes TrunkShape(float Radius, float Height)
	{
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Capsules.Add({ FVector3f(0.f, 0.f, Height * 0.5f), Radius, FMath::Max(Height - Radius * 2.f, 0.f) });
		return Shapes;
	}

	/**
	 * A clump's collision, from its own skeleton: upright capsules up its trunk and each of its stems, one for every 30 cm
	 * a stem leans across, each wide enough to hold the stem over its part, so a player meets every stem where it stands.
	 */
	FIronveilMeshCollisionShapes ClumpShape(const FSpecies& Species)
	{
		FIronveilMeshCollisionShapes Shapes;
		const FSkeleton Skeleton = GrowTree(Species);
		for (const FStem& Stem : Skeleton.Stems)
		{
			if (Stem.Level > 0)
			{
				continue;
			}
			const FVector3f Foot = Stem.At(0.f);
			const FVector3f Head = Stem.At(1.f);
			const int32 Parts = FMath::Clamp(FMath::CeilToInt(FVector2f(Head.X - Foot.X, Head.Y - Foot.Y).Size() / 30.f), 1, 4);
			for (int32 Part = 0; Part < Parts; ++Part)
			{
				const float From = static_cast<float>(Part) / Parts;
				const float To = static_cast<float>(Part + 1) / Parts;
				const FVector3f Low = Stem.At(From);
				const FVector3f High = Stem.At(To);
				const float Bottom = FMath::Max(Low.Z, 0.f);
				if (High.Z <= Bottom)
				{
					continue;
				}
				const float Radius = Stem.RadiusAt(From) + FVector2f(High.X - Low.X, High.Y - Low.Y).Size() * 0.5f;
				// Cap centres at the part's ends, so the rounded caps overlap the next part's and no shot slips through a bend.
				Shapes.Capsules.Add({ FVector3f((Low.X + High.X) * 0.5f, (Low.Y + High.Y) * 0.5f, (Bottom + High.Z) * 0.5f), Radius, FMath::Max(High.Z - Bottom, 0.f) });
			}
		}
		return Shapes;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// The mangrove's roots.

	/**
	 * The roots round a mangrove's foot (the origin, on the mud), laid as a mesh of their own so a tree set down into the
	 * mud never buries them: a few roots arching out of the foot's wood half a metre over the mud and diving back into it
	 * one to two metres out, and a carpet of pencil-thin breathing roots standing a hand's height out of the mud all
	 * round, blunt-tipped and paler than the arches, lightening toward their tips. Bark alone, the arches dark where they
	 * meet the mud; the farthest LOD keeps the arches alone.
	 */
	void BuildMangroveRoots(FIronveilMeshBuilder& Mesh, float Tile, const FLinearColor& Tint, int32 LOD)
	{
		FRandomStream Random(71);
		const int32 Detail = FMath::Clamp(LOD, 0, 2);
		constexpr int32 ArchSides[] = { 6, 4, 3 };
		constexpr int32 ArchRings[] = { 6, 4, 2 };
		const float Start = Random.FRandRange(0.f, 2.f * PI);
		for (int32 Arch = 0; Arch < 6; ++Arch)
		{
			const float Yaw = Start + Arch * GoldenAngle + Random.FRandRange(-0.25f, 0.25f);
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			// Starting near the foot's axis, so its open end stays inside the wood even on a tilted, deep-set tree.
			const FVector3f From = Out * 2.f + FVector3f(0.f, 0.f, Random.FRandRange(20.f, 40.f));
			const FVector3f To = Out * Random.FRandRange(120.f, 220.f) - FVector3f(0.f, 0.f, 15.f);
			FStem Root = MakeStem(From, (Out + FVector3f(0.f, 0.f, 0.6f)).GetSafeNormal(), To, (Out * 0.3f - FVector3f::UpVector).GetSafeNormal(), 5.5f, 2.f, 0.08f, Random, 8);
			Root.bGrounded = true;
			Root.bBuried = true;
			AddStemMesh(Mesh, Root, ArchSides[Detail], ArchRings[Detail], Tint, Tile, false);
		}
		// The breathing roots a sixth paler than the arches, their weathered tips paler still (they are not grounded).
		const FLinearColor PencilTint(Tint.R * 1.16f, Tint.G * 1.16f, Tint.B * 1.16f, Tint.A);
		constexpr int32 Pencils[] = { 60, 26, 0 };
		for (int32 Pencil = 0; Pencil < Pencils[Detail]; ++Pencil)
		{
			const float Yaw = Pencil * GoldenAngle + Random.FRandRange(-0.4f, 0.4f);
			// Spread evenly by distance, so they thin out away from the tree as on the mud.
			const float Distance = FMath::Lerp(35.f, 250.f, Random.FRand());
			const FVector3f Foot(FMath::Cos(Yaw) * Distance, FMath::Sin(Yaw) * Distance, -6.f);
			const FVector3f Up = FVector3f(Random.FRandRange(-0.15f, 0.15f), Random.FRandRange(-0.15f, 0.15f), 1.f).GetSafeNormal();
			// A little thicker farther off, so they still read once fewer are drawn; blunt at the tip, not spikes.
			const float Radius = Detail == 0 ? 1.5f : 2.f;
			FStem Stem = MakeStem(Foot, Up, Foot + Up * Random.FRandRange(18.f, 36.f), Up, Radius, Radius * 0.66f, 0.f, Random, 1);
			AddStemMesh(Mesh, Stem, Detail == 0 ? 6 : 3, 1, PencilTint, Tile, false);
		}
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Cut and fallen wood: the timber camp's logs and stumps, and the tree the storm brought down. Bark as on the trees
	// (section 0), sawn or broken ends in end grain (section 1, EBark::CutWood), a fallen tree's root plate in earth
	// (section 2). No wind: wood on the ground never sways.

	constexpr int32 CutSection = 1;
	constexpr int32 EarthSection = 2;

	/** A smooth, wrapping wobble round a section (Around 0..1): a log or a stump is never a perfect circle. */
	float Wobble(float Around, float Along, float Bumpy, float Phase)
	{
		const float Theta = 2.f * PI * Around;
		return 1.f + Bumpy * (0.6f * FMath::Sin(2.f * Theta + Phase + Along * 0.011f) + 0.4f * FMath::Sin(3.f * Theta + Phase * 1.3f - Along * 0.017f));
	}

	/**
	 * A length of trunk as a grid of rings: Centers along it, each ring's points at RadiusAt(ring, angle) round it in the
	 * plane across Axis; bark UVs wrapping a whole number of tiles round, shaded darker underneath (ShadeAt), its rings'
	 * points returned for the caps. Normals come from the grid, so bumps and flares light right.
	 */
	TArray<int32> AddBarkGrid(FIronveilMeshBuilder& Mesh, const TArray<FVector3f>& Centers, const FVector3f& Axis, int32 Sides, TFunctionRef<float(int32, float)> RadiusAt,
		TFunctionRef<float(int32, const FVector3f&)> OffsetAlong, TFunctionRef<float(int32, const FVector3f&)> ShadeAt, const FLinearColor& Tint, float BarkTile,
		TArray<FVector3f>& OutPositions)
	{
		const int32 Rings = Centers.Num() - 1;
		const int32 Columns = Sides + 1;
		FVector3f SideA;
		FVector3f SideB;
		Perpendiculars(Axis, SideA, SideB);
		float MeanRadius = 0.f;
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			MeanRadius += RadiusAt(Ring, 0.f) / (Rings + 1);
		}
		const float Round = 2.f * PI * FMath::Max(MeanRadius, 1.f);
		const int32 Wraps = FMath::Max(1, FMath::RoundToInt(Round / BarkTile));
		const float TileLength = Round / Wraps;
		OutPositions.SetNumUninitialized((Rings + 1) * Columns);
		TArray<FVector3f> Radials;
		Radials.SetNumUninitialized((Rings + 1) * Columns);
		TArray<float> Along;
		Along.SetNumZeroed(Rings + 1);
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			if (Ring > 0)
			{
				Along[Ring] = Along[Ring - 1] + FVector3f::Distance(Centers[Ring], Centers[Ring - 1]);
			}
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const float Around = static_cast<float>(Column % Sides) / Sides;
				const FVector3f Radial = SideA * FMath::Cos(2.f * PI * Around) + SideB * FMath::Sin(2.f * PI * Around);
				const FVector3f Point = Centers[Ring] + Radial * RadiusAt(Ring, Around);
				OutPositions[Ring * Columns + Column] = Point + Axis * OffsetAlong(Ring, Radial);
				Radials[Ring * Columns + Column] = Radial;
			}
		}
		TArray<int32> Vertices;
		Vertices.SetNumUninitialized((Rings + 1) * Columns);
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const int32 Previous = Column == 0 ? Sides - 1 : Column - 1;
				const int32 Next = Column == Sides ? 1 : Column + 1;
				const FVector3f Around = OutPositions[Ring * Columns + Next] - OutPositions[Ring * Columns + Previous];
				const FVector3f Up = OutPositions[FMath::Min(Ring + 1, Rings) * Columns + Column] - OutPositions[FMath::Max(Ring - 1, 0) * Columns + Column];
				const FVector3f& Radial = Radials[Ring * Columns + Column];
				FVector3f Normal = FVector3f::CrossProduct(Up, Around).GetSafeNormal(UE_SMALL_NUMBER, Radial);
				if (FVector3f::DotProduct(Normal, Radial) < 0.f)
				{
					Normal = -Normal;
				}
				const FVector2f UV(static_cast<float>(Column) / Sides * Wraps, Along[Ring] / TileLength);
				const int32 Vertex = Mesh.AddVertex(OutPositions[Ring * Columns + Column], Normal, WithWind(Scaled(Tint, ShadeAt(Ring, Normal)), 0.f), UV);
				Mesh.SetTangent(Vertex, Around.GetSafeNormal(UE_SMALL_NUMBER, Axis));
				Vertices[Ring * Columns + Column] = Vertex;
			}
		}
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			for (int32 Column = 0; Column < Sides; ++Column)
			{
				const FVector3f Facing = (Radials[Ring * Columns + Column] + Radials[Ring * Columns + Column + 1]).GetSafeNormal();
				Mesh.AddQuad(BarkSection, Vertices[Ring * Columns + Column], Vertices[Ring * Columns + Column + 1], Vertices[(Ring + 1) * Columns + Column + 1],
					Vertices[(Ring + 1) * Columns + Column], Facing);
			}
		}
		return Vertices;
	}

	/**
	 * A cut end: the ring's points (Sides of them, from Positions' row Row) fanned to Middle in end grain, facing Out, its
	 * UVs planar across the disc (turned by Spin) so the rings centre on the heart and the texture's bark rim meets the
	 * bark. Splinter pushes the middle out along Out (a broken end's torn fibres; 0 for a saw cut). RingScale and
	 * PithShift give each end its own rings: wider or tighter, the heart a little off the middle as it grew. A torn end
	 * (bTorn) shows no rings or saw marks: its UVs take a small patch of the sapwood, so the rings there run across it as
	 * the fibres' streaks.
	 */
	void AddCutEnd(FIronveilMeshBuilder& Mesh, const TArray<FVector3f>& Positions, int32 Row, int32 Sides, const FVector3f& Middle, const FVector3f& Out, float Spin,
		const FLinearColor& Shade, float Splinter = 0.f, float RingScale = 1.f, const FVector2f& PithShift = FVector2f::ZeroVector, bool bTorn = false)
	{
		const int32 Columns = Sides + 1;
		FVector3f SideA;
		FVector3f SideB;
		Perpendiculars(Out, SideA, SideB);
		float Reach = 1.f;
		for (int32 Column = 0; Column < Sides; ++Column)
		{
			Reach = FMath::Max(Reach, FVector3f::Distance(Positions[Row * Columns + Column], Middle));
		}
		const float Cos = FMath::Cos(Spin);
		const float Sin = FMath::Sin(Spin);
		auto UVOf = [&](const FVector3f& Point)
		{
			const FVector3f Offset = Point - Middle;
			const float A = FVector3f::DotProduct(Offset, SideA);
			const float B = FVector3f::DotProduct(Offset, SideB);
			if (bTorn)
			{
				const float Patch = 0.12f / Reach;
				return FVector2f(0.8f + (A * Cos - B * Sin) * Patch, 0.5f + (A * Sin + B * Cos) * Patch * 0.4f);
			}
			// The texture's bark rim (0.9 of its disc) just inside the outline.
			const float Scale = RingScale * 0.5f / (Reach * 1.04f);
			return FVector2f(0.5f + (A * Cos - B * Sin) * Scale, 0.5f + (A * Sin + B * Cos) * Scale) + PithShift;
		};
		const FLinearColor Color = WithWind(Shade, 0.f);
		const FVector3f Tip = Middle + Out * Splinter;
		const int32 Center = Mesh.AddVertex(Tip, Out, Color, UVOf(Middle));
		TArray<int32> Rim;
		for (int32 Column = 0; Column < Sides; ++Column)
		{
			const FVector3f& Point = Positions[Row * Columns + Column];
			Rim.Add(Mesh.AddVertex(Point, Out, Color, UVOf(Point)));
		}
		for (int32 Column = 0; Column < Sides; ++Column)
		{
			Mesh.AddTriangle(CutSection, Rim[Column], Rim[(Column + 1) % Sides], Center, Out);
		}
	}

	/**
	 * A sawn log (EMapMesh::Log, Log2) along X, centred on the origin: Length long, Radius at its butt tapering by Taper,
	 * an uneven section, a bow, two or three knots where branches were trimmed, each end cut a few degrees off square.
	 */
	void BuildLog(FIronveilMeshBuilder& Mesh, float Length, float Radius, float Taper, float Bow, int32 Seed, float Tile, const FLinearColor& Tint, int32 LOD)
	{
		FRandomStream Random(Seed);
		constexpr int32 SidesAt[] = { 14, 9, 6 };
		const int32 Detail = FMath::Clamp(LOD, 0, 2);
		const int32 Sides = SidesAt[Detail];
		const int32 Rings = Detail == 0 ? FMath::Clamp(FMath::RoundToInt(Length / 50.f), 2, 8) : (Detail == 1 && Length > 100.f ? 4 : 1);
		const float Phase = Random.FRandRange(0.f, 2.f * PI);
		const float BowAngle = Random.FRandRange(0.f, 2.f * PI);
		struct FKnot { float X; float Around; float Size; };
		TArray<FKnot> Knots;
		// A thin pole's knots are smaller, so they never swell it by a third.
		const float KnotScale = FMath::Min(1.f, Radius / 19.f);
		for (int32 Knot = 0; Knot < 3; ++Knot)
		{
			Knots.Add({ static_cast<float>(Random.FRandRange(-0.38f, 0.42f)) * Length, static_cast<float>(Random.FRand()), static_cast<float>(Random.FRandRange(4.f, 7.f)) * KnotScale });
		}
		const float SlantStart = Random.FRandRange(-0.07f, 0.07f);
		const float SlantEnd = Random.FRandRange(-0.09f, 0.09f);
		TArray<FVector3f> Centers;
		TArray<float> Xs;
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			const float T = static_cast<float>(Ring) / Rings;
			const float X = (T - 0.5f) * Length;
			const float Bend = Bow * FMath::Sin(PI * T);
			Centers.Add(FVector3f(X, Bend * FMath::Cos(BowAngle), Bend * FMath::Sin(BowAngle)));
			Xs.Add(X);
		}
		auto RadiusAt = [&](int32 Ring, float Around)
		{
			const float T = static_cast<float>(Ring) / Rings;
			float R = Radius * FMath::Lerp(1.f, Taper, T) * Wobble(Around, Xs[Ring], Detail == 2 ? 0.f : 0.05f, Phase);
			for (const FKnot& Knot : Knots)
			{
				float Off = FMath::Abs(Around - Knot.Around);
				Off = FMath::Min(Off, 1.f - Off) * 2.f * PI * Radius;
				R += Knot.Size * 0.45f * FMath::Exp(-(FMath::Square((Xs[Ring] - Knot.X) / 9.f) + FMath::Square(Off / 7.f)));
			}
			return R;
		};
		// The cut ends a few degrees off square.
		auto OffsetAlong = [&](int32 Ring, const FVector3f& Radial)
		{
			return Ring == 0 ? Radial.Y * Radius * FMath::Tan(SlantStart) : (Ring == Rings ? Radial.Y * Radius * FMath::Tan(SlantEnd) : 0.f);
		};
		auto ShadeAt = [&](int32, const FVector3f& Normal) { return FMath::Lerp(0.72f, 1.f, 0.5f + 0.5f * Normal.Z); };
		TArray<FVector3f> Positions;
		AddBarkGrid(Mesh, Centers, FVector3f::ForwardVector, Sides, RadiusAt, OffsetAlong, ShadeAt, Tint, Tile, Positions);
		// Each end its own rings, its heart off the middle and its own shade (drawn in the same order at every detail level).
		const float SpinStart = Random.FRandRange(0.f, 2.f * PI);
		const float SpinEnd = Random.FRandRange(0.f, 2.f * PI);
		auto EndLook = [&Random](float& RingScale, FVector2f& PithShift, FLinearColor& Shade)
		{
			RingScale = Random.FRandRange(0.8f, 0.92f);
			PithShift = FVector2f(Random.FRandRange(-0.03f, 0.03f), Random.FRandRange(-0.03f, 0.03f));
			const float Tone = Random.FRandRange(0.84f, 1.f);
			Shade = FLinearColor(Tone, Tone, Tone);
		};
		float ScaleStart, ScaleEnd;
		FVector2f PithStart, PithEnd;
		FLinearColor ShadeStart, ShadeEnd;
		EndLook(ScaleStart, PithStart, ShadeStart);
		EndLook(ScaleEnd, PithEnd, ShadeEnd);
		AddCutEnd(Mesh, Positions, 0, Sides, Centers[0], FVector3f(-1.f, FMath::Tan(SlantStart), 0.f).GetSafeNormal(), SpinStart, ShadeStart, 0.f, ScaleStart, PithStart);
		AddCutEnd(Mesh, Positions, Rings, Sides, Centers[Rings], FVector3f(1.f, -FMath::Tan(SlantEnd), 0.f).GetSafeNormal(), SpinEnd, ShadeEnd, 0.f, ScaleEnd, PithEnd);
	}

	/**
	 * A felled tree's stump (EMapMesh::Stump): its top a saw cut a few degrees off level at Height, its foot flaring into
	 * five root buttresses that run on under the ground, darker low down where the soil splashes it.
	 */
	void BuildStump(FIronveilMeshBuilder& Mesh, float Tile, const FLinearColor& Tint, int32 LOD)
	{
		FRandomStream Random(811);
		constexpr float Height = 48.f;
		constexpr float Radius = 21.f;
		constexpr int32 SidesAt[] = { 16, 10, 7 };
		const int32 Detail = FMath::Clamp(LOD, 0, 2);
		const int32 Sides = SidesAt[Detail];
		const TArray<float> Zs = Detail == 0 ? TArray<float>{ -22.f, -9.f, 0.f, 6.f, 13.f, 21.f, 30.f, 39.f, Height } : (Detail == 1 ? TArray<float>{ -22.f, 0.f, 14.f, 30.f, Height } : TArray<float>{ -22.f, 8.f, Height });
		const float Phase = Random.FRandRange(0.f, 2.f * PI);
		const float Slant = 0.09f;
		TArray<FVector3f> Centers;
		for (const float Z : Zs)
		{
			Centers.Add(FVector3f(0.f, 0.f, Z));
		}
		auto RadiusAt = [&](int32 Ring, float Around)
		{
			const float Z = Zs[Ring];
			const float Lobe = FMath::Pow(0.5f + 0.5f * FMath::Cos(5.f * 2.f * PI * Around + Phase), 3.f);
			const float Flare = 0.75f * FMath::Square(1.f - FMath::SmoothStep(-6.f, 34.f, Z));
			return Radius * Wobble(Around, Z, 0.06f, Phase) * (1.f + Flare * (0.3f + 0.7f * Lobe));
		};
		auto OffsetAlong = [&](int32 Ring, const FVector3f& Radial) { return Ring == Zs.Num() - 1 ? Radial.X * Radius * FMath::Tan(Slant) : 0.f; };
		auto ShadeAt = [&](int32 Ring, const FVector3f&) { return FMath::Lerp(0.68f, 1.f, FMath::SmoothStep(-10.f, 30.f, Zs[Ring])); };
		TArray<FVector3f> Positions;
		AddBarkGrid(Mesh, Centers, FVector3f::UpVector, Sides, RadiusAt, OffsetAlong, ShadeAt, Tint, Tile, Positions);
		AddCutEnd(Mesh, Positions, Zs.Num() - 1, Sides, Centers.Last(), FVector3f(-FMath::Tan(Slant), 0.f, 1.f).GetSafeNormal(), Random.FRandRange(0.f, 2.f * PI),
			FLinearColor(0.88f, 0.88f, 0.88f));
	}

	/** A windthrown tree's root plate: a ragged disc of earth stood on end across X, round Center (see AddRootPlate). */
	struct FRootPlate
	{
		FVector3f Center = FVector3f::ZeroVector;
		/** Half its width (along Y) and half its height. */
		float Wide = 0.f;
		float High = 0.f;
		/** Half the thickness of the torn soil round its rim. */
		float Rim = 0.f;
		/** How far its torn face bulges out toward -X at the middle, and its turf face toward +X. */
		float Bulge = 0.f;
		float BackBulge = 0.f;
		/** The outline's reach all round, one per sector (1: on the ellipse). */
		TArray<float> Ragged;

		float RaggedAt(float Angle) const
		{
			const float Sector = FMath::Fmod(Angle / (2.f * PI) + 1.f, 1.f) * Ragged.Num();
			const int32 A = FMath::FloorToInt(Sector) % Ragged.Num();
			return FMath::Lerp(Ragged[A], Ragged[(A + 1) % Ragged.Num()], Sector - FMath::FloorToFloat(Sector));
		}

		/** A point on the torn face (bBack: the turf face) Fraction of the way out from its middle to its rim. */
		FVector3f At(float Fraction, float Angle, bool bBack) const
		{
			const float Out = Fraction * RaggedAt(Angle);
			const float Dome = FMath::Sqrt(FMath::Max(1.f - Fraction * Fraction, 0.f));
			const float X = bBack ? Rim + BackBulge * Dome : -Rim - Bulge * Dome;
			return Center + FVector3f(X, FMath::Cos(Angle) * Wide * Out, FMath::Sin(Angle) * High * Out);
		}
	};

	/** Smooth noise about -1..1 through the soil, lumps Scale cm across, the same at every detail level. */
	float SoilNoise(const FVector3f& Point, float Scale, float Seed)
	{
		return FMath::PerlinNoise3D(FVector(Point.X / Scale + Seed, Point.Y / Scale + Seed * 1.7f, Point.Z / Scale + Seed * 0.6f));
	}

	/**
	 * A root plate in earth (section 2): its torn face a dome of clods, the turf face it carried lumpy and patched green,
	 * straw and bare soil, and a band of broken soil round its rim, pushed out in lumps. Every jostle and shade comes from
	 * where the point is (SoilNoise), so each detail level shows the same plate. M_BD_Surface reads its vertex colour as
	 * stored, so each shade is written raised to 2.2 to come out as meant.
	 */
	void AddRootPlate(FIronveilMeshBuilder& Mesh, const FRootPlate& Plate, int32 Sectors, int32 Rings)
	{
		auto Stored = [](const FLinearColor& Seen) { return FLinearColor(FMath::Pow(Seen.R, 2.2f), FMath::Pow(Seen.G, 2.2f), FMath::Pow(Seen.B, 2.2f), 1.f); };
		// Darker toward the ground, where it is damp and shaded.
		auto Low = [&](const FVector3f& Point) { return FMath::Lerp(0.66f, 1.f, FMath::SmoothStep(Plate.Center.Z - Plate.High, Plate.Center.Z + Plate.High * 0.6f, Point.Z)); };
		// Rows of Sectors points each (round and closed), the first row a single middle point when bMiddle; normals
		// averaged from its own triangles and turned to face along Facing.
		auto AddPatch = [&](const TArray<FVector3f>& Points, int32 Rows, bool bMiddle, TFunctionRef<FVector3f(const FVector3f&)> Facing,
			TFunctionRef<FLinearColor(int32, const FVector3f&)> ColorAt)
		{
			auto Index = [&](int32 Row, int32 Sector)
			{
				return bMiddle ? (Row == 0 ? 0 : 1 + (Row - 1) * Sectors + Sector % Sectors) : Row * Sectors + Sector % Sectors;
			};
			TArray<FIntVector> Triangles;
			for (int32 Row = 0; Row + 1 < Rows; ++Row)
			{
				for (int32 Sector = 0; Sector < Sectors; ++Sector)
				{
					if (bMiddle && Row == 0)
					{
						Triangles.Add(FIntVector(0, Index(1, Sector), Index(1, Sector + 1)));
						continue;
					}
					Triangles.Add(FIntVector(Index(Row, Sector), Index(Row + 1, Sector), Index(Row + 1, Sector + 1)));
					Triangles.Add(FIntVector(Index(Row, Sector), Index(Row + 1, Sector + 1), Index(Row, Sector + 1)));
				}
			}
			TArray<FVector3f> Normals;
			Normals.Init(FVector3f::ZeroVector, Points.Num());
			for (const FIntVector& Triangle : Triangles)
			{
				FVector3f Normal = FVector3f::CrossProduct(Points[Triangle.Y] - Points[Triangle.X], Points[Triangle.Z] - Points[Triangle.X]);
				if (FVector3f::DotProduct(Normal, Facing(Points[Triangle.X])) < 0.f)
				{
					Normal = -Normal;
				}
				Normals[Triangle.X] += Normal;
				Normals[Triangle.Y] += Normal;
				Normals[Triangle.Z] += Normal;
			}
			TArray<int32> Vertices;
			for (int32 Point = 0; Point < Points.Num(); ++Point)
			{
				const int32 Row = bMiddle ? (Point == 0 ? 0 : 1 + (Point - 1) / Sectors) : Point / Sectors;
				Vertices.Add(Mesh.AddVertex(Points[Point], Normals[Point].GetSafeNormal(UE_SMALL_NUMBER, Facing(Points[Point])), ColorAt(Row, Points[Point])));
			}
			for (const FIntVector& Triangle : Triangles)
			{
				Mesh.AddTriangle(EarthSection, Vertices[Triangle.X], Vertices[Triangle.Y], Vertices[Triangle.Z], Facing(Points[Triangle.X]));
			}
		};
		auto AngleOf = [&](int32 Sector) { return 2.f * PI * Sector / Sectors; };
		auto Outward = [&](const FVector3f& Point)
		{
			const FVector3f Off = Point - Plate.Center;
			return FVector3f(0.f, Off.Y / FMath::Square(Plate.Wide), Off.Z / FMath::Square(Plate.High)).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		};

		// The torn face: soil in clods, each a different brown, paler clay showing here and there.
		TArray<FVector3f> Torn;
		Torn.Add(Plate.At(0.f, 0.f, false));
		for (int32 Ring = 1; Ring <= Rings; ++Ring)
		{
			const float Fraction = static_cast<float>(Ring) / Rings;
			for (int32 Sector = 0; Sector < Sectors; ++Sector)
			{
				FVector3f Point = Plate.At(Fraction, AngleOf(Sector) + (Ring % 2) * PI / Sectors, false);
				if (Ring < Rings)
				{
					Point += FVector3f(-FMath::Lerp(-0.4f, 1.f, 0.5f + 0.5f * SoilNoise(Point, 22.f, 1.f)) * 12.f, SoilNoise(Point, 22.f, 2.f) * 7.f,
						SoilNoise(Point, 22.f, 3.f) * 7.f);
				}
				Torn.Add(Point);
			}
		}
		AddPatch(Torn, Rings + 1, true, [](const FVector3f&) { return FVector3f(-1.f, 0.f, 0.f); }, [&](int32 Row, const FVector3f& Point)
		{
			const float Clod = SoilNoise(Point, 9.f, 4.f);
			FLinearColor Seen = FMath::Lerp(FLinearColor(0.56f, 0.47f, 0.4f), FLinearColor(0.95f, 0.86f, 0.75f), FMath::Clamp(0.5f + Clod * 1.6f, 0.f, 1.f));
			if (Clod > 0.25f)
			{
				Seen = FLinearColor(1.f, 0.93f, 0.8f);
			}
			return Stored(Scaled(Seen, Low(Point) * FMath::Lerp(0.85f, 1.f, static_cast<float>(Row) / Rings)));
		});

		// The turf face, toward the trunk: the meadow it was, lumpy, in patches of green, dry straw and bare soil.
		TArray<FVector3f> Turf;
		Turf.Add(Plate.At(0.f, 0.f, true));
		for (int32 Ring = 1; Ring <= Rings; ++Ring)
		{
			const float Fraction = static_cast<float>(Ring) / Rings;
			for (int32 Sector = 0; Sector < Sectors; ++Sector)
			{
				const FVector3f Point = Plate.At(Fraction, AngleOf(Sector) + (Ring % 2) * PI / Sectors, true);
				Turf.Add(Point + FVector3f(Ring < Rings ? SoilNoise(Point, 26.f, 5.f) * 10.f : 0.f, 0.f, 0.f));
			}
		}
		AddPatch(Turf, Rings + 1, true, [](const FVector3f&) { return FVector3f(1.f, 0.f, 0.f); }, [&](int32, const FVector3f& Point)
		{
			const float Patch = SoilNoise(Point, 12.f, 6.f);
			const FLinearColor Grass = FMath::Lerp(FLinearColor(0.38f, 0.52f, 0.27f), FLinearColor(0.72f, 0.64f, 0.45f), FMath::Clamp(0.5f + SoilNoise(Point, 20.f, 7.f) * 1.8f, 0.f, 1.f));
			const FLinearColor Seen = Patch < -0.12f ? FLinearColor(0.6f, 0.5f, 0.38f) : Grass;
			return Stored(Scaled(Seen, Low(Point)));
		});

		// The rim: the torn face's edge, a ring of broken soil pushed out in lumps, and the turf face's edge.
		const bool bOddRim = Rings % 2 == 1;
		TArray<FVector3f> Band;
		for (int32 Sector = 0; Sector < Sectors; ++Sector)
		{
			Band.Add(Torn[1 + (Rings - 1) * Sectors + Sector]);
		}
		for (int32 Sector = 0; Sector < Sectors; ++Sector)
		{
			const float Angle = AngleOf(Sector) + (bOddRim ? PI / Sectors : 0.f);
			const FVector3f Edge = Plate.At(1.f, Angle, false) + FVector3f(Plate.Rim, 0.f, 0.f);
			Band.Add(Edge + Outward(Edge) * (8.5f + 4.5f * SoilNoise(Edge, 18.f, 8.f) * 2.f) + FVector3f(SoilNoise(Edge, 18.f, 9.f) * 5.f, 0.f, 0.f));
		}
		for (int32 Sector = 0; Sector < Sectors; ++Sector)
		{
			Band.Add(Turf[1 + (Rings - 1) * Sectors + Sector]);
		}
		AddPatch(Band, 3, false, Outward, [&](int32 Row, const FVector3f& Point)
		{
			return Stored(Scaled(Row == 2 ? FLinearColor(0.62f, 0.64f, 0.42f) : FLinearColor(0.84f, 0.75f, 0.64f), Low(Point)));
		});
	}

	/**
	 * A limb snapped off a fallen trunk: bark along Stem (its rings across its overall direction), ending in a break
	 * slanted across it, torn fibres standing a little out of it.
	 */
	void AddSnappedLimb(FIronveilMeshBuilder& Mesh, const FStem& Stem, int32 Sides, float Tile, const FLinearColor& Tint, float Spin)
	{
		const int32 Last = Stem.Points.Num() - 1;
		const FVector3f Axis = (Stem.Points.Last() - Stem.Points[0]).GetSafeNormal();
		FVector3f Side;
		FVector3f Other;
		Perpendiculars(Axis, Side, Other);
		Side = Side * FMath::Cos(Spin) + Other * FMath::Sin(Spin);
		constexpr float Slant = 0.9f;
		auto RadiusAt = [&](int32 Ring, float Around) { return Stem.Radii[Ring] * Wobble(Around, Stem.Lengths[Ring], 0.06f, Spin); };
		auto OffsetAlong = [&](int32 Ring, const FVector3f& Radial) { return Ring == Last ? FVector3f::DotProduct(Radial, Side) * Stem.Radii[Last] * Slant : 0.f; };
		auto ShadeAt = [](int32, const FVector3f& Normal) { return FMath::Lerp(0.7f, 1.f, 0.5f + 0.5f * Normal.Z); };
		TArray<FVector3f> Positions;
		AddBarkGrid(Mesh, Stem.Points, Axis, Sides, RadiusAt, OffsetAlong, ShadeAt, Tint, Tile, Positions);
		AddCutEnd(Mesh, Positions, Last, Sides, Stem.Points[Last], (Axis - Side * Slant).GetSafeNormal(), Spin, FLinearColor(0.62f, 0.6f, 0.56f), Stem.Radii[Last] * 0.25f, 1.f,
			FVector2f::ZeroVector, true);
	}

	/** The fallen tree's trunk and root plate (see BuildFallenTree), shared with its collision. */
	namespace Windthrow
	{
		constexpr float Length = 800.f;
		constexpr float Radius = 32.f;
		constexpr float TipShare = 0.42f;
		constexpr float Raised = 76.f;

		/** Where the trunk's middle lies X along it: raised on the plate, settling to the ground, the far fork bent aside. */
		FVector3f CenterAt(float X)
		{
			const float Settled = Radius * FMath::Lerp(1.f, TipShare, FMath::Clamp(X / Length, 0.f, 1.f)) * 0.85f;
			const float Z = FMath::Lerp(Raised, Settled, FMath::SmoothStep(0.f, 420.f, X));
			return FVector3f(X, 14.f * FMath::Sin(X / Length * PI * 0.9f) + 45.f * FMath::SmoothStep(280.f, 800.f, X), Z);
		}

		/** The trunk's radius X along it, before its flare and its uneven section. */
		float RadiusAt(float X)
		{
			return Radius * FMath::Lerp(1.f, TipShare, FMath::Clamp(X / Length, 0.f, 1.f));
		}

		/** How much wider the trunk flares where it leaves the root plate (at most, on a buttress). */
		float FlareAt(float X)
		{
			return FMath::Square(1.f - FMath::SmoothStep(-20.f, 170.f, X));
		}

		/**
		 * The root plate: a little wider than it is high, its foot in the ground, its outline torn (from its own stream,
		 * 30 samples, so every detail level has the same edge), bitten in at two places where soil fell away.
		 */
		FRootPlate Plate()
		{
			FRootPlate Made;
			Made.Center = FVector3f(-28.f, 0.f, Raised + 4.f);
			Made.Wide = 104.f;
			Made.High = 90.f;
			Made.Rim = 12.f;
			Made.Bulge = 30.f;
			Made.BackBulge = 14.f;
			FRandomStream Random(931);
			constexpr int32 Samples = 30;
			for (int32 Sample = 0; Sample < Samples; ++Sample)
			{
				const float Angle = 2.f * PI * Sample / Samples;
				float Reach = 1.f + 0.12f * FMath::Sin(3.f * Angle + 0.8f) + 0.08f * FMath::Sin(7.f * Angle + 2.1f) + Random.FRandRange(-0.18f, 0.18f);
				// Its foot stays in the ground.
				if (FMath::Sin(Angle) < -0.55f)
				{
					Reach = FMath::Max(Reach, 1.02f);
				}
				Made.Ragged.Add(FMath::Clamp(Reach, 0.68f, 1.28f));
			}
			for (const int32 Bite : { 5, 17 })
			{
				Made.Ragged[Bite] = 0.72f;
				Made.Ragged[Bite - 1] = FMath::Lerp(Made.Ragged[Bite - 1], 0.72f, 0.5f);
				Made.Ragged[Bite + 1] = FMath::Lerp(Made.Ragged[Bite + 1], 0.72f, 0.5f);
			}
			return Made;
		}

		/** A limb snapped in the fall: At along the trunk, turned Yaw (degrees) off it, rising Rise, Reach long, Thick at its base. */
		struct FLimb { float At; float Yaw; float Rise; float Reach; float Thick; };

		/** The fork torn off short, standing up out of the trunk; two reaching down to prop it on the ground; three stubs. */
		constexpr FLimb Limbs[] = { { 290.f, 35.f, 0.7f, 120.f, 21.f }, { 400.f, -72.f, -0.3f, 250.f, 12.f }, { 590.f, 58.f, -0.25f, 205.f, 10.f },
			{ 470.f, 55.f, 0.85f, 95.f, 9.f }, { 220.f, 82.f, 0.2f, 70.f, 10.f }, { 690.f, -40.f, 0.6f, 55.f, 7.f } };

		/** A limb's swell where it leaves the trunk: its radius is this much thicker there. */
		constexpr float LimbSwell = 0.4f;

		/** Where a limb ends, resting on the ground rather than going into it. */
		FVector3f LimbEnd(const FLimb& Limb)
		{
			const float Yaw = FMath::DegreesToRadians(Limb.Yaw);
			const FVector3f Direction = FVector3f(FMath::Cos(Yaw) * 0.6f, FMath::Sin(Yaw), Limb.Rise).GetSafeNormal();
			FVector3f End = CenterAt(Limb.At) + Direction * Limb.Reach;
			End.Z = FMath::Max(End.Z, Limb.Thick * 0.55f);
			return End;
		}
	}

	/**
	 * The tree the storm brought down (EMapMesh::FallenTree), along X: its root plate torn up on end at the origin (the
	 * soil's torn face away from the trunk with the roots snapped off in it, the turf it carried toward the trunk with
	 * the surface roots running out over it from the trunk's flare), the trunk resting on the plate and settling to lie
	 * on the ground. At about 3 m it forked: one fork torn off short, standing up out of it, the other lying on along the
	 * ground, bent aside, its end snapped off at about 8 m where the crown broke away. Its limbs are snapped short, two
	 * of them propping it on the ground. Each part draws from its own random stream and lower detail levels leave parts
	 * out rather than drawing others, so nothing jumps between them.
	 */
	void BuildFallenTree(FIronveilMeshBuilder& Mesh, float Tile, const FLinearColor& Tint, int32 LOD)
	{
		using namespace Windthrow;
		const int32 Detail = FMath::Clamp(LOD, 0, 2);
		constexpr int32 SidesAt[] = { 14, 9, 6 };
		const int32 Sides = SidesAt[Detail];
		const int32 Rings = Detail == 0 ? 22 : (Detail == 1 ? 9 : 4);
		constexpr float Phase = 2.1f;
		// The trunk: from inside the root plate out to the break.
		TArray<FVector3f> Centers;
		TArray<float> Xs;
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			const float X = FMath::Lerp(-20.f, Length, FMath::Pow(static_cast<float>(Ring) / Rings, 1.15f));
			Centers.Add(CenterAt(X));
			Xs.Add(X);
		}
		// The break slants 35 degrees across the trunk, its long side up and to the side, where the fibres held longest.
		const FVector3f Onward = (Centers.Last() - Centers[Rings - 1]).GetSafeNormal();
		const FVector3f Across = FVector3f::CrossProduct(Onward, FVector3f::UpVector).GetSafeNormal();
		FVector3f LongSide = FVector3f::UpVector * 0.7f + Across * 0.7f;
		LongSide = (LongSide - Onward * FVector3f::DotProduct(LongSide, Onward)).GetSafeNormal();
		const float BreakSlant = FMath::Tan(FMath::DegreesToRadians(35.f));
		const float BreakRadius = RadiusAt(Length);
		auto TrunkRadius = [&](int32 Ring, float Around)
		{
			const float X = Xs[Ring];
			const float Lobe = FMath::Pow(0.5f + 0.5f * FMath::Cos(6.f * 2.f * PI * Around + Phase), 3.f);
			return RadiusAt(X) * Wobble(Around, X, Detail == 2 ? 0.f : 0.06f, Phase) * (1.f + FlareAt(X) * (0.3f + 0.7f * Lobe));
		};
		auto OffsetAlong = [&](int32 Ring, const FVector3f& Radial) { return Ring == Rings ? FVector3f::DotProduct(Radial, LongSide) * BreakRadius * BreakSlant : 0.f; };
		auto ShadeAt = [&](int32, const FVector3f& Normal) { return FMath::Lerp(0.66f, 1.f, 0.5f + 0.5f * Normal.Z); };
		TArray<FVector3f> Positions;
		AddBarkGrid(Mesh, Centers, (Centers.Last() - Centers[0]).GetSafeNormal(), Sides, TrunkRadius, OffsetAlong, ShadeAt, Tint, Tile, Positions);
		const FLinearColor Weathered(0.6f, 0.58f, 0.55f);
		AddCutEnd(Mesh, Positions, Rings, Sides, Centers.Last(), (Onward - LongSide * BreakSlant).GetSafeNormal(), 0.7f, Weathered, 4.f, 1.f, FVector2f::ZeroVector, true);
		// Splinters torn out of the break's long side: slabs of the trunk's outer wood side by side along one jagged edge,
		// bark still on their outsides, pale wood inside, splaying a little; the middle one longest. Placed by angle round
		// the long side, so every detail level puts them in the same place (far off only the middle one).
		{
			FRandomStream Random(951);
			float Reaches[3];
			for (float& Reach : Reaches)
			{
				Reach = Random.FRandRange(14.f, 38.f);
			}
			Reaches[1] *= 1.5f;
			const FVector3f Tip = Centers.Last();
			const FVector3f Ortho = FVector3f::CrossProduct(Onward, LongSide);
			const int32 Row = Rings * (Sides + 1);
			// The break's edge at an angle from the long side's middle (radians), between the ring's points.
			auto EdgeAt = [&](float Angle)
			{
				FVector3f Point = Positions[Row];
				for (int32 Column = 0; Column < Sides; ++Column)
				{
					const FVector3f From = Positions[Row + Column] - Tip;
					const FVector3f To = Positions[Row + (Column + 1) % Sides] - Tip;
					const float A0 = FMath::Atan2(FVector3f::DotProduct(From, Ortho), FVector3f::DotProduct(From, LongSide));
					float A1 = FMath::Atan2(FVector3f::DotProduct(To, Ortho), FVector3f::DotProduct(To, LongSide));
					if (A1 < A0 - PI)
					{
						A1 += 2.f * PI;
					}
					if (A1 > A0 + PI)
					{
						A1 -= 2.f * PI;
					}
					const float Low = FMath::Min(A0, A1);
					const float High = FMath::Max(A0, A1);
					if (Angle >= Low && Angle <= High && High - Low > UE_SMALL_NUMBER)
					{
						const float Blend = (Angle - A0) / (A1 - A0);
						Point = FMath::Lerp(Positions[Row + Column], Positions[Row + (Column + 1) % Sides], Blend);
						break;
					}
				}
				return Point;
			};
			const float Width = FMath::DegreesToRadians(50.f);
			const FLinearColor Wood = WithWind(Scaled(Weathered, 0.8f), 0.f);
			const FLinearColor Bark = WithWind(Scaled(Tint, 0.85f), 0.f);
			for (int32 Index = 0; Index < 3; ++Index)
			{
				if (Detail == 2 || (Detail == 1 && Index != 1))
				{
					continue;
				}
				const float Middle = (Index - 1) * Width;
				const FVector3f A = EdgeAt(Middle - Width * 0.5f);
				const FVector3f B = EdgeAt(Middle + Width * 0.5f);
				const FVector3f Base = (A + B) * 0.5f;
				const FVector3f Outward = (Base - Tip - Onward * FVector3f::DotProduct(Base - Tip, Onward)).GetSafeNormal();
				const float Reach = Reaches[Index];
				const FVector3f Inner = FMath::Lerp(Base, Tip, 0.35f);
				const FVector3f Apex = FMath::Lerp(Base, Tip, 0.2f) + Onward * Reach + Outward * Reach * 0.12f;
				const FVector3f Facing = FVector3f::CrossProduct(Onward, Outward);
				// Its outside: the trunk's bark, a narrow strip of it.
				const int32 BA = Mesh.AddVertex(A, Outward, Bark, FVector2f(0.f, 0.f));
				const int32 BB = Mesh.AddVertex(B, Outward, Bark, FVector2f(0.15f, 0.f));
				const int32 BT = Mesh.AddVertex(Apex, Outward, Bark, FVector2f(0.07f, Reach / 115.f));
				Mesh.AddTriangle(BarkSection, BA, BB, BT, Outward);
				// Its torn insides.
				const int32 VA = Mesh.AddVertex(A, -Facing, Wood, FVector2f(0.8f, 0.48f));
				const int32 VB = Mesh.AddVertex(B, Facing, Wood, FVector2f(0.81f, 0.5f));
				const int32 VI = Mesh.AddVertex(Inner, -Outward, Wood, FVector2f(0.79f, 0.5f));
				const int32 VT = Mesh.AddVertex(Apex, Onward, Wood, FVector2f(0.8f, 0.53f));
				Mesh.AddTriangle(CutSection, VB, VI, VT, Facing);
				Mesh.AddTriangle(CutSection, VI, VA, VT, -Facing);
			}
		}

		const FRootPlate Root = Plate();
		AddRootPlate(Mesh, Root, Detail == 0 ? 30 : (Detail == 1 ? 16 : 10), Detail == 0 ? 7 : (Detail == 1 ? 4 : 2));
		auto Soil = [](float R, float G, float B) { return FLinearColor(FMath::Pow(R, 2.2f), FMath::Pow(G, 2.2f), FMath::Pow(B, 2.2f), 1.f); };
		// A root laid over a face of the plate, Samples long, from Out From to Out To (past 1: off the rim, drooping), its
		// radius Thick tapering to EndShare of it, its start sunk in the soil and (bSink) its end sinking back in short of
		// the rim. About BarkShare of it, from its start, is bare bark in the trunk's tint, where it leaves the trunk; the
		// rest is caked in soil.
		const int32 RootSamples = Detail == 0 ? 6 : 4;
		auto LaidRoot = [&](float Angle, float Bend, float From, float To, float Thick, float EndShare, bool bBack, bool bSink, const FLinearColor& Color, int32 RootSides,
			float BarkShare)
		{
			FStem Stem;
			for (int32 Index = 0; Index <= RootSamples; ++Index)
			{
				const float T = static_cast<float>(Index) / RootSamples;
				const float Out = FMath::Lerp(From, To, T);
				const float Turned = Angle + Bend * T * T;
				const float RootRadius = FMath::Lerp(Thick, Thick * EndShare, T);
				const float Beyond = FMath::Max(Out - 1.f, 0.f);
				const float Rise = FMath::Lerp(-0.8f, 0.35f, FMath::SmoothStep(0.f, 0.2f, T));
				const float Proud = bSink ? FMath::Lerp(Rise, -0.9f, FMath::SmoothStep(0.6f, 1.f, T)) : Rise;
				const FVector3f Radial(0.f, FMath::Cos(Turned), FMath::Sin(Turned));
				const float Facing = bBack ? 1.f : -1.f;
				FVector3f Point = Root.At(FMath::Min(Out, 1.f), Turned, bBack) + Radial * Beyond * Root.Wide
					+ FVector3f(Facing * (RootRadius * Proud + Beyond * 40.f), 0.f, -Beyond * 70.f);
				Point.Z = FMath::Max(Point.Z, RootRadius * 0.5f);
				Stem.Lengths.Add(Index == 0 ? 0.f : Stem.Lengths.Last() + FVector3f::Distance(Point, Stem.Points.Last()));
				Stem.Points.Add(Point);
				Stem.Radii.Add(RootRadius);
			}
			const int32 Split = FMath::Clamp(FMath::RoundToInt(BarkShare * RootSamples), 0, RootSamples - 1);
			if (Split == 0)
			{
				AddStemMesh(Mesh, Stem, RootSides, RootSamples, Color, Tile, false, EarthSection);
				return;
			}
			// The soil starts a sample short of the bark's end, a little thicker, so it sleeves over the joint.
			FStem Bare;
			FStem Caked;
			Bare.bBuried = true;
			for (int32 Index = 0; Index <= RootSamples; ++Index)
			{
				if (Index <= Split)
				{
					Bare.Points.Add(Stem.Points[Index]);
					Bare.Radii.Add(Stem.Radii[Index]);
					Bare.Lengths.Add(Stem.Lengths[Index]);
				}
				if (Index >= Split - 1)
				{
					const float Sleeve = Index == Split - 1 ? 1.06f : (Index == Split ? 1.03f : 1.f);
					Caked.Points.Add(Stem.Points[Index]);
					Caked.Radii.Add(Stem.Radii[Index] * Sleeve);
					Caked.Lengths.Add(Stem.Lengths[Index]);
				}
			}
			AddStemMesh(Mesh, Bare, RootSides, Split, Scaled(Tint, 0.9f), Tile, false);
			AddStemMesh(Mesh, Caked, RootSides, RootSamples - Split + 1, Color, Tile, false, EarthSection);
		};
		// The main roots across the torn face from its middle: some running off the rim, some sinking back short of it.
		{
			FRandomStream Random(941);
			struct FMainRoot { float Angle; float Bend; float From; float Past; float Thick; };
			TArray<FMainRoot> Roots;
			for (int32 Index = 0; Index < 8; ++Index)
			{
				const float Angle = (Index + Random.FRandRange(-0.3f, 0.3f)) * 2.f * PI / 8.f;
				const float Bend = Random.FRandRange(-0.45f, 0.45f);
				const float From = Random.FRandRange(0.06f, 0.3f);
				const float Past = Index % 3 == 2 ? Random.FRandRange(-0.35f, -0.15f) : Random.FRandRange(0.04f, 0.2f);
				Roots.Add({ Angle, Bend, From, Past, static_cast<float>(Random.FRandRange(6.f, 13.f)) });
			}
			// Fewer far off, still spread all round.
			constexpr int32 Order[] = { 0, 4, 2, 6, 1, 5, 3, 7 };
			const int32 Drawn = Detail == 0 ? 8 : (Detail == 1 ? 5 : 4);
			for (int32 Index = 0; Index < Drawn; ++Index)
			{
				const FMainRoot& Main = Roots[Order[Index]];
				LaidRoot(Main.Angle, Main.Bend, Main.From, 1.f + Main.Past, Main.Thick, 0.35f, false, Main.Past < 0.f, Soil(0.66f, 0.52f, 0.42f), 5, 0.f);
			}
			// The taproot's stub, snapped where it went down, standing out of the middle of the face.
			const FVector3f Start = Root.At(0.f, 0.f, false) + FVector3f(10.f, 6.f, -8.f);
			FStem Tap = MakeStem(Start, FVector3f(-1.f, 0.15f, -0.25f).GetSafeNormal(), Start + FVector3f(-44.f, 10.f, -22.f), FVector3f(-1.f, 0.2f, -0.6f).GetSafeNormal(), 11.f, 6.f,
				0.1f, Random, 4);
			AddStemMesh(Mesh, Tap, Detail == 0 ? 8 : 5, Detail == 0 ? 3 : 1, Soil(0.62f, 0.5f, 0.4f), Tile, false, EarthSection);
		}
		// The surface roots on the turf face, running out from the trunk's flare to the rim.
		{
			FRandomStream Random(953);
			struct FSurfaceRoot { float Angle; float Bend; float Thick; float To; };
			TArray<FSurfaceRoot> Roots;
			for (int32 Index = 0; Index < 5; ++Index)
			{
				const float Angle = 0.4f + Index * 2.f * PI / 5.f + Random.FRandRange(-0.3f, 0.3f);
				const float Bend = Random.FRandRange(-0.3f, 0.3f);
				const float Thick = Random.FRandRange(11.f, 16.f);
				Roots.Add({ Angle, Bend, Thick, static_cast<float>(Random.FRandRange(0.94f, 1.02f)) });
			}
			constexpr int32 Order[] = { 0, 2, 4, 1, 3 };
			const int32 Drawn = Detail == 2 ? 3 : 5;
			for (int32 Index = 0; Index < Drawn; ++Index)
			{
				const FSurfaceRoot& Surface = Roots[Order[Index]];
				LaidRoot(Surface.Angle, Surface.Bend, 0.42f, Surface.To, Surface.Thick, 4.f / Surface.Thick, true, false, Soil(0.6f, 0.5f, 0.4f), Detail == 0 ? 6 : 5, 0.75f);
			}
		}
		// The fine roots hanging off the torn face in a few clumps.
		{
			FRandomStream Random(947);
			const float Clumps[] = { Random.FRandRange(0.35f, 0.65f) * PI, Random.FRandRange(1.05f, 1.3f) * PI, Random.FRandRange(-0.25f, 0.15f) * PI };
			TArray<FStem> Fine;
			for (int32 Index = 0; Index < 8; ++Index)
			{
				const float Angle = Clumps[Index % 3] + Random.FRandRange(-0.35f, 0.35f);
				const float Out = Random.FRandRange(0.55f, 0.97f);
				const FVector3f Start = Root.At(Out, Angle, false) + FVector3f(2.f, 0.f, 0.f);
				const FVector3f Radial(0.f, FMath::Cos(Angle), FMath::Sin(Angle));
				const FVector3f Leave = (FVector3f(-0.6f, 0.f, 0.f) + Radial * 0.5f).GetSafeNormal();
				const FVector3f Arrive = (Leave * 0.3f + FVector3f(0.f, 0.f, -1.f)).GetSafeNormal();
				const float Thick = Random.FRandRange(1.2f, 2.5f);
				FVector3f End = Start + (Leave * 0.4f + Arrive * 0.6f).GetSafeNormal() * Random.FRandRange(25.f, 50.f);
				End.Z = FMath::Max(End.Z, Thick);
				Fine.Add(MakeStem(Start, Leave, End, Arrive, Thick, Thick * 0.4f, 0.25f, Random, 4));
			}
			const int32 Drawn = Detail == 0 ? 8 : (Detail == 1 ? 4 : 0);
			for (int32 Index = 0; Index < Drawn; ++Index)
			{
				AddStemMesh(Mesh, Fine[Index], 4, Detail == 0 ? 3 : 2, Soil(0.74f, 0.62f, 0.5f), Tile, false, EarthSection);
			}
		}
		// The limbs, all snapped in the fall (see Limbs), each swelling where it leaves the trunk.
		{
			FRandomStream Random(961);
			const int32 Drawn = Detail == 2 ? 3 : 6;
			for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(Limbs)); ++Index)
			{
				const FLimb& Limb = Limbs[Index];
				const FVector3f Base = CenterAt(Limb.At);
				const FVector3f End = LimbEnd(Limb);
				const FVector3f Along = (End - Base).GetSafeNormal();
				FStem Stem = MakeStem(Base, Along, End, Along, Limb.Thick, Limb.Thick * 0.55f, 0.06f, Random, Detail == 0 ? 5 : 2);
				const float Spin = Random.FRandRange(0.f, 2.f * PI);
				for (int32 Point = 0; Point < Stem.Radii.Num(); ++Point)
				{
					Stem.Radii[Point] *= 1.f + LimbSwell * (1.f - FMath::SmoothStep(0.f, 0.3f, Stem.Lengths[Point] / FMath::Max(Stem.Lengths.Last(), 1.f)));
				}
				if (Index < Drawn)
				{
					AddSnappedLimb(Mesh, Stem, Detail == 0 ? (Index == 0 ? 10 : 8) : 5, Tile, Tint, Spin);
				}
			}
		}
	}

	/**
	 * Collision for a fallen tree, worked out from the same trunk and plate: a box round the root plate, and boxes along
	 * the trunk short enough near the plate (where it slopes and flares) to hug it, so its top is where the bark is.
	 */
	FIronveilMeshCollisionShapes FallenTreeShape()
	{
		using namespace Windthrow;
		FIronveilMeshCollisionShapes Shapes;
		const FRootPlate Root = Plate();
		float Side = 0.f;
		float Top = 0.f;
		for (int32 Sample = 0; Sample < Root.Ragged.Num(); ++Sample)
		{
			const float Angle = 2.f * PI * Sample / Root.Ragged.Num();
			Side = FMath::Max(Side, FMath::Abs(FMath::Cos(Angle)) * Root.Wide * Root.Ragged[Sample]);
			Top = FMath::Max(Top, FMath::Sin(Angle) * Root.High * Root.Ragged[Sample]);
		}
		// Out past the ragged outline by the turf's lumps and the clods on the torn face.
		Shapes.Boxes.Add(FBox3f(FVector3f(Root.Center.X - Root.Rim - Root.Bulge - 12.f, -Side - 18.f, -20.f),
			FVector3f(Root.Center.X + Root.Rim + Root.BackBulge * 0.5f, Side + 18.f, Root.Center.Z + Top + 18.f)));
		const float Edges[] = { Root.Center.X + Root.Rim + Root.BackBulge * 0.5f, 40.f, 80.f, 120.f, 170.f, 230.f, 300.f, 380.f, 470.f, 600.f, Length };
		for (int32 Segment = 0; Segment + 1 < static_cast<int32>(UE_ARRAY_COUNT(Edges)); ++Segment)
		{
			FBox3f Box(ForceInit);
			for (int32 Step = 0; Step <= 8; ++Step)
			{
				const float X = FMath::Lerp(Edges[Segment], Edges[Segment + 1], Step / 8.f);
				const FVector3f Center = CenterAt(X);
				const float Reach = RadiusAt(X) * (1.f + FlareAt(X)) * 1.06f;
				Box += FVector3f(X, Center.Y - Reach, FMath::Max(Center.Z - Reach, 0.f));
				Box += FVector3f(X, Center.Y + Reach, Center.Z + Reach);
			}
			Shapes.Boxes.Add(Box);
		}
		// The fork standing up out of the trunk, in two boxes along it so they hug its slant; the other limbs are thin
		// enough to step through. Its swollen base is inside the trunk's own boxes, so the first starts a quarter of the
		// way up, clear of the trunk's far side, where a player peeks over it.
		const FLimb& Fork = Limbs[0];
		const FVector3f ForkBase = CenterAt(Fork.At);
		const FVector3f ForkEnd = LimbEnd(Fork);
		const FVector3f ForkLow = FMath::Lerp(ForkBase, ForkEnd, 0.25f);
		const FVector3f ForkMiddle = FMath::Lerp(ForkBase, ForkEnd, 0.5f);
		const float LowRadius = Fork.Thick;
		const float MiddleRadius = FMath::Lerp(Fork.Thick, Fork.Thick * 0.55f, 0.5f);
		const float EndRadius = Fork.Thick * 0.55f;
		Shapes.Boxes.Add(FBox3f((ForkLow - LowRadius).ComponentMin(ForkMiddle - MiddleRadius), (ForkLow + LowRadius).ComponentMax(ForkMiddle + MiddleRadius)));
		Shapes.Boxes.Add(FBox3f((ForkMiddle - MiddleRadius).ComponentMin(ForkEnd - EndRadius), (ForkMiddle + MiddleRadius).ComponentMax(ForkEnd + EndRadius)));
		return Shapes;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// The trees, each a design of its own: its trunk, the way it branches, its crown's shape and its leaves.

	/**
	 * The great spreading tree (the oak's place in a set): a massive, flared trunk forking at about 2.5 m into heavy
	 * limbs that reach out and up, under a broad dome of big leaf masses, wider than it is tall, with room to see and
	 * fight under it. Size scales the whole tree, Wide its crown's spread alone (the giant's is broader than it is tall); the seed gives
	 * each its own limbs.
	 */
	FSpecies Canopy(float Size, int32 Seed, float Wide = 1.f)
	{
		const float Leafy = FMath::Sqrt(Size);
		FSpecies Species;
		Species.Seed = Seed;
		Species.TrunkHeight = 165.f + 150.f * Size;
		Species.TrunkRadius = 62.f * Size;
		Species.TrunkTip = 0.74f;
		Species.Lean = 0.04f;
		Species.Sinuous = 0.05f;
		Species.Flare = 0.6f;
		Species.FlareLobes = 6;
		Species.FlareHeight = 150.f * Size;
		Species.Bumpy = 0.07f;
		Species.Envelope.Bottom = 190.f + 150.f * Size;
		Species.Envelope.Top = 190.f + 1050.f * Size;
		Species.Envelope.Radius = 600.f * Size * Wide;
		Species.Envelope.WidestAt = 0.4f;
		Species.Envelope.Lower = 0.3f;
		Species.Envelope.Upper = 0.55f;
		Species.Envelope.Lumps = 0.26f;
		Species.Envelope.Phase = Seed * 1.7f;
		// A leader up the middle, so the dome is whole over the trunk, and five limbs spreading round it.
		Species.Levels = {
			Branching(6, { 0.84f, 1.f }, { 24.f, 50.f }, { 0.6f, 0.8f }, 4.f, 0.68f, 0.45f, 0.25f, 0.55f, 0.05f, 0.08f),
			Branching(4, { 0.3f, 1.f }, { 28.f, 55.f }, { 0.75f, 0.95f }, 0.8f, 0.6f, 0.4f, 0.2f, 0.45f, 0.05f, 0.1f),
			Branching(2, { 0.45f, 1.f }, { 25.f, 50.f }, { 0.85f, 1.f }, 0.6f, 0.55f, 0.35f, 0.2f, 0.3f, 0.f, 0.12f) };
		Species.Levels[0].bLeader = true;
		FFoliage& Leaves = Species.Leaves;
		Leaves.Crown = ECrown::Puffs;
		Leaves.Sheet = ESheet::Canopy;
		Leaves.FromLevel = 1;
		Leaves.FromT = 0.5f;
		Leaves.DeeperFromT = 0.25f;
		Leaves.PuffRadius = FVector2f(140.f, 220.f) * Leafy;
		Leaves.PuffFlat = 0.72f;
		// Masses kept apart, so the crown is open and irregular with sky and limbs showing through it.
		Leaves.PuffApart = 0.56f;
		Leaves.PuffSpacing = 210.f * Leafy;
		Leaves.PuffCards = 12;
		Leaves.Tint = FLinearColor(0.95f, 0.97f, 0.93f);
		// Warm and cool by whole limb (each limb's masses share a shade): autumn turns a crown in patches, some limbs
		// going olive-gold while the rest stay green, never leaf by leaf.
		Leaves.Jitter = FLinearColor(0.18f, 0.07f, 0.18f);
		Leaves.InnerShade = 0.56f;
		Leaves.VolumeNormals = 0.35f;
		Leaves.LodShare = { 1.f, 0.58f, 0.3f, 0.16f };
		Leaves.LodGrow = { 1.f, 1.15f, 1.45f, 1.9f };
		Species.Bark = EBark::Furrowed;
		Species.BarkTint = FLinearColor(0.56f, 0.5f, 0.44f);
		Species.bMoss = true;
		return Species;
	}

	/**
	 * The upright tree (the maple's place): a clean trunk to about 2.8 m, limbs climbing steeply from its fork, a tall
	 * oval crown of medium leaf masses, lighter and a little yellower than the great tree's.
	 */
	FSpecies Shade(float Size, int32 Seed)
	{
		const float Leafy = FMath::Sqrt(Size);
		FSpecies Species;
		Species.Seed = Seed;
		Species.TrunkHeight = 175.f + 150.f * Size;
		Species.TrunkRadius = 36.f * Size;
		Species.TrunkTip = 0.78f;
		Species.Lean = 0.04f;
		Species.Sinuous = 0.045f;
		Species.Flare = 0.45f;
		Species.FlareLobes = 5;
		Species.FlareHeight = 110.f * Size;
		Species.Bumpy = 0.06f;
		Species.Envelope.Bottom = 190.f + 150.f * Size;
		Species.Envelope.Top = 190.f + 1010.f * Size;
		Species.Envelope.Radius = 520.f * Size;
		Species.Envelope.WidestAt = 0.45f;
		Species.Envelope.Lower = 0.4f;
		Species.Envelope.Upper = 0.6f;
		Species.Envelope.Lumps = 0.22f;
		Species.Envelope.Phase = Seed * 1.3f;
		Species.Levels = {
			Branching(6, { 0.7f, 1.f }, { 15.f, 45.f }, { 0.6f, 0.8f }, 4.f, 0.7f, 0.45f, 0.2f, 0.35f, 0.f, 0.08f),
			Branching(4, { 0.3f, 1.f }, { 28.f, 52.f }, { 0.75f, 0.95f }, 0.75f, 0.58f, 0.4f, 0.2f, 0.4f, 0.05f, 0.1f),
			Branching(2, { 0.45f, 1.f }, { 25.f, 50.f }, { 0.85f, 1.f }, 0.6f, 0.55f, 0.35f, 0.2f, 0.3f, 0.f, 0.12f) };
		Species.Levels[0].bLeader = true;
		FFoliage& Leaves = Species.Leaves;
		Leaves.Crown = ECrown::Puffs;
		Leaves.Sheet = ESheet::Shade;
		Leaves.FromLevel = 1;
		Leaves.FromT = 0.45f;
		Leaves.DeeperFromT = 0.25f;
		Leaves.PuffRadius = FVector2f(115.f, 180.f) * Leafy;
		Leaves.PuffFlat = 0.78f;
		Leaves.PuffApart = 0.54f;
		Leaves.PuffSpacing = 190.f * Leafy;
		Leaves.PuffCards = 12;
		Leaves.Tint = FLinearColor(0.96f, 0.97f, 0.92f);
		Leaves.InnerShade = 0.58f;
		Leaves.VolumeNormals = 0.35f;
		Leaves.LodShare = { 1.f, 0.58f, 0.3f, 0.16f };
		Leaves.LodGrow = { 1.f, 1.15f, 1.45f, 1.9f };
		Species.Bark = EBark::Oak;
		Species.BarkTint = FLinearColor(0.6f, 0.54f, 0.48f);
		Species.bMoss = true;
		return Species;
	}

	/**
	 * The slim pale tree (the birch's place): a slender white trunk to the very top, thin branches climbing from its
	 * upper two thirds, small airy masses of little hanging leaves: a narrow, light column with sky through it.
	 */
	FSpecies Birch()
	{
		FSpecies Species;
		Species.Seed = 31;
		Species.bExcurrent = true;
		Species.TrunkHeight = 650.f;
		Species.TrunkRadius = 12.5f;
		Species.TrunkTip = 0.14f;
		Species.Lean = 0.015f;
		Species.Sinuous = 0.025f;
		Species.Flare = 0.3f;
		Species.FlareLobes = 4;
		Species.FlareHeight = 60.f;
		Species.Bumpy = 0.03f;
		Species.Envelope.Bottom = 255.f;
		Species.Envelope.Top = 700.f;
		Species.Envelope.Radius = 160.f;
		Species.Envelope.WidestAt = 0.35f;
		Species.Envelope.Lower = 0.5f;
		Species.Envelope.Upper = 0.8f;
		Species.Envelope.Lumps = 0.12f;
		Species.Envelope.Phase = 2.8f;
		Species.Levels = {
			Branching(13, { 0.33f, 0.96f }, { 30.f, 50.f }, { 0.7f, 1.f }, 0.3f, 0.42f, 0.35f, -0.1f, 0.3f, 0.1f, 0.1f),
			Branching(2, { 0.4f, 1.f }, { 30.f, 50.f }, { 0.8f, 1.f }, 0.6f, 0.6f, 0.4f, -0.3f, 0.3f, 0.f, 0.12f) };
		FFoliage& Leaves = Species.Leaves;
		Leaves.Crown = ECrown::Puffs;
		Leaves.Sheet = ESheet::Birch;
		Leaves.FromLevel = 1;
		Leaves.FromT = 0.45f;
		Leaves.DeeperFromT = 0.2f;
		Leaves.bLeaderPuff = true;
		Leaves.PuffRadius = FVector2f(56.f, 84.f);
		Leaves.PuffFlat = 1.15f;
		Leaves.PuffApart = 0.42f;
		Leaves.PuffSpacing = 88.f;
		Leaves.PuffCards = 9;
		Leaves.Tint = FLinearColor(0.97f, 0.98f, 0.93f);
		Leaves.InnerShade = 0.7f;
		Leaves.VolumeNormals = 0.35f;
		Leaves.LodShare = { 1.f, 0.6f, 0.34f, 0.2f };
		Leaves.LodGrow = { 1.f, 1.15f, 1.4f, 1.8f };
		Species.Bark = EBark::Birch;
		Species.BarkTint = FLinearColor(0.9f, 0.9f, 0.88f);
		return Species;
	}

	/**
	 * The small bushy tree: a short trunk forking at about 2 m into a dense round head of small glossy leaves, about 4.5 m
	 * high: the tree of yards, field corners and roadsides, between the big trees and the shrubs.
	 */
	FSpecies Bushy()
	{
		FSpecies Species;
		Species.Seed = 34;
		Species.TrunkHeight = 195.f;
		Species.TrunkRadius = 13.f;
		Species.TrunkTip = 0.8f;
		Species.Lean = 0.05f;
		Species.Sinuous = 0.05f;
		Species.Flare = 0.3f;
		Species.FlareLobes = 4;
		Species.FlareHeight = 55.f;
		Species.Bumpy = 0.04f;
		Species.Envelope.Bottom = 215.f;
		Species.Envelope.Top = 440.f;
		Species.Envelope.Radius = 185.f;
		Species.Envelope.WidestAt = 0.5f;
		Species.Envelope.Lower = 0.45f;
		Species.Envelope.Upper = 0.55f;
		Species.Envelope.Lumps = 0.12f;
		Species.Envelope.Phase = 0.7f;
		Species.Levels = {
			Branching(5, { 0.7f, 1.f }, { 20.f, 55.f }, { 0.6f, 0.8f }, 4.f, 0.7f, 0.45f, 0.2f, 0.4f, 0.f, 0.08f),
			Branching(3, { 0.35f, 1.f }, { 28.f, 52.f }, { 0.8f, 1.f }, 0.75f, 0.6f, 0.4f, 0.2f, 0.4f, 0.f, 0.1f) };
		Species.Levels[0].bLeader = true;
		FFoliage& Leaves = Species.Leaves;
		Leaves.Crown = ECrown::Puffs;
		Leaves.Sheet = ESheet::Shrub;
		Leaves.FromLevel = 1;
		Leaves.FromT = 0.45f;
		Leaves.DeeperFromT = 0.15f;
		Leaves.PuffRadius = FVector2f(68.f, 102.f);
		Leaves.PuffFlat = 0.8f;
		Leaves.PuffApart = 0.34f;
		Leaves.PuffSpacing = 78.f;
		Leaves.PuffCards = 9;
		Leaves.Tint = FLinearColor(0.97f, 0.98f, 0.94f);
		Leaves.InnerShade = 0.58f;
		Leaves.VolumeNormals = 0.35f;
		Leaves.LodShare = { 1.f, 0.6f, 0.34f, 0.2f };
		Leaves.LodGrow = { 1.f, 1.15f, 1.4f, 1.8f };
		Species.Bark = EBark::Smooth;
		Species.BarkTint = FLinearColor(0.68f, 0.63f, 0.56f);
		return Species;
	}

	/**
	 * The Sundarbans' mangrove, the low round-crowned baen of the coast's mud: the small bushy tree's crown, at the same
	 * height off the ground, on Stems slim leaning stems that fork off one short trunk 0.7 to 0.85 m up, its bark pale
	 * grey-green and its leaves a darker, duller green than the bushy tree's. Its roots are a mesh of their own
	 * (BuildMangroveRoots).
	 */
	FSpecies Mangrove(int32 Seed, int32 Stems)
	{
		FSpecies Species = Bushy();
		Species.Seed = Seed;
		Species.Stems = Stems;
		Species.StemSpread = 17.f;
		Species.ForkHeight = Stems > 2 ? 70.f : 85.f;
		Species.TrunkHeight = 190.f;
		Species.TrunkRadius = Stems > 2 ? 9.f : 10.5f;
		Species.Lean = 0.08f;
		Species.Flare = 0.15f;
		Species.FlareHeight = 35.f;
		Species.Levels[0].Count = Stems > 2 ? 2 : 3;
		Species.Envelope.Lumps = 0.16f;
		Species.Envelope.Phase = 2.2f;
		// The green held back most, so the shrubs' glossy green comes out a darker, duller green than the bushy tree's.
		Species.Leaves.Tint = FLinearColor(0.93f, 0.8f, 0.88f);
		Species.BarkTint = FLinearColor(0.78f, 0.78f, 0.7f);
		return Species;
	}

	/**
	 * The pine: a straight trunk to a pointed top, branches all the way up from about 2.4 m, long and sagging low down
	 * and short near the top, each carrying a bough of dark blue-green needles: a tall cone.
	 */
	FSpecies Pine()
	{
		FSpecies Species;
		Species.Seed = 25;
		Species.bExcurrent = true;
		Species.TrunkHeight = 820.f;
		Species.TrunkRadius = 21.f;
		Species.TrunkTip = 0.1f;
		Species.Lean = 0.02f;
		Species.Sinuous = 0.02f;
		Species.Flare = 0.3f;
		Species.FlareLobes = 5;
		Species.FlareHeight = 70.f;
		Species.Bumpy = 0.05f;
		Species.Envelope.Bottom = 235.f;
		Species.Envelope.Top = 860.f;
		Species.Envelope.Radius = 235.f;
		Species.Envelope.WidestAt = 0.12f;
		Species.Envelope.Lower = 0.7f;
		Species.Envelope.Upper = 1.15f;
		Species.Envelope.Lumps = 0.1f;
		Species.Envelope.Phase = 1.9f;
		// Ten loose tiers of five branches, drooping, so each tier's boughs overlap the tier below into one cone.
		Species.Levels = { Branching(50, { 0.3f, 0.97f }, { 94.f, 110.f }, { 0.7f, 1.f }, 0.3f, 0.15f, 0.35f, -0.2f, 0.3f, 0.3f, 0.04f) };
		Species.Levels[0].Whorl = 5;
		Species.Levels[0].bUndrawn = true;
		FFoliage& Leaves = Species.Leaves;
		Leaves.Crown = ECrown::Boughs;
		Leaves.Sheet = ESheet::Pine;
		Leaves.CardSize = FVector2f(64.f, 96.f);
		Leaves.Spacing = 40.f;
		Leaves.Droop = 0.1f;
		Leaves.Cup = 0.05f;
		Leaves.Tint = FLinearColor(0.97f, 0.98f, 0.97f);
		Leaves.Jitter = FLinearColor(0.05f, 0.06f, 0.05f);
		Leaves.InnerShade = 0.7f;
		Leaves.VolumeNormals = 0.7f;
		Leaves.LodShare = { 1.f, 0.5f, 0.26f, 0.1f };
		Leaves.LodGrow = { 1.f, 1.12f, 1.3f, 1.6f };
		Species.Bark = EBark::Pine;
		Species.BarkTint = FLinearColor(0.45f, 0.39f, 0.35f);
		Species.CrownBarkShade = 0.35f;
		return Species;
	}

	/**
	 * The fir: the temperate woods' dark spire, about 15 m high. Fifteen tiers of six drooping boughs from about 3.6 m to the
	 * very top (their tips hang to about 1.5 m, so a player under one stays in sight), overlapping into one dense cone that narrows to a sharp tip; its needles darker than the pine's.
	 */
	FSpecies Fir()
	{
		FSpecies Species = Pine();
		Species.Seed = 41;
		Species.TrunkHeight = 1500.f;
		Species.TrunkRadius = 31.f;
		Species.TrunkTip = 0.08f;
		Species.Flare = 0.35f;
		Species.FlareHeight = 95.f;
		Species.Envelope.Bottom = 340.f;
		Species.Envelope.Top = 1560.f;
		Species.Envelope.Radius = 320.f;
		Species.Envelope.WidestAt = 0.08f;
		Species.Envelope.Lower = 0.6f;
		Species.Envelope.Upper = 1.3f;
		Species.Envelope.Lumps = 0.18f;
		Species.Envelope.Phase = 0.7f;
		// Eleven tiers of six, far enough apart that sky shows between some of them, so the cone is never one smooth mass.
		Species.Levels = { Branching(66, { 0.24f, 0.985f }, { 95.f, 112.f }, { 0.6f, 1.f }, 0.25f, 0.15f, 0.35f, -0.25f, 0.3f, 0.35f, 0.06f) };
		Species.Levels[0].Whorl = 6;
		Species.Levels[0].bUndrawn = true;
		FFoliage& Leaves = Species.Leaves;
		Leaves.CardSize = FVector2f(78.f, 118.f);
		Leaves.Spacing = 44.f;
		// The woods' dark mass, darker than the pines; each bough its own shade, deep shadow between the tiers.
		Leaves.Tint = FLinearColor(0.72f, 0.77f, 0.77f);
		Leaves.Jitter = FLinearColor(0.06f, 0.1f, 0.06f);
		Leaves.InnerShade = 0.52f;
		// Firs stand in groups: the far LOD keeps fewer, bigger boughs.
		Leaves.LodShare = { 1.f, 0.5f, 0.26f, 0.065f };
		Species.BarkTint = FLinearColor(0.4f, 0.36f, 0.33f);
		return Species;
	}

	/**
	 * The tall pine: a straight trunk, bare to about 8.5 m, warm orange-brown, then 28 stout limbs staggered over the
	 * top 8 m, uneven and turning up at their ends into tufts of dark blue-green needles, the trunk and limbs showing
	 * between them, its top a rounded tuft: the open, irregular pine crown that stands over the woods' edges and the open
	 * ground, unlike the fir's closed spire (2026-12-21 reference review: the earlier pine's one flat layer of needle pads
	 * read as an umbrella, so these tufts lie on three or four levels).
	 */
	FSpecies TallPine()
	{
		FSpecies Species = Pine();
		Species.Seed = 47;
		Species.TrunkHeight = 1650.f;
		Species.TrunkRadius = 29.f;
		Species.TrunkTip = 0.2f;
		Species.Lean = 0.012f;
		Species.Sinuous = 0.03f;
		Species.FlareHeight = 85.f;
		Species.Envelope.Bottom = 850.f;
		Species.Envelope.Top = 1720.f;
		Species.Envelope.Radius = 400.f;
		Species.Envelope.WidestAt = 0.5f;
		Species.Envelope.Lower = 0.5f;
		Species.Envelope.Upper = 0.4f;
		Species.Envelope.Lumps = 0.35f;
		Species.Envelope.Phase = 4.1f;
		Species.Levels = { Branching(28, { 0.52f, 0.97f }, { 55.f, 80.f }, { 0.6f, 1.f }, 0.35f, 0.4f, 0.35f, 0.3f, 0.4f, 0.3f, 0.15f) };
		FFoliage& Leaves = Species.Leaves;
		Leaves.bClosedCrown = false;
		Leaves.TasselLift = 0.6f;
		Leaves.CardSize = FVector2f(90.f, 118.f);
		Leaves.Spacing = 24.f;
		Leaves.Droop = 0.06f;
		// A lighter blue-green than the fir's, as a pine's needles are.
		Leaves.Tint = FLinearColor(0.8f, 0.88f, 0.9f);
		Leaves.Jitter = FLinearColor(0.05f, 0.08f, 0.05f);
		Leaves.InnerShade = 0.58f;
		Species.BarkTint = FLinearColor(0.68f, 0.48f, 0.36f);
		Species.CrownBarkShade = 1.f;
		return Species;
	}

	/**
	 * The snag: a dead tree about 15 m high standing in the open and at the woods' edges, its bark long gone to dark
	 * weathered grey wood, its top broken off, its limbs broken short or still long, thin twigs drooping from them. No
	 * leaves.
	 */
	FSpecies Snag()
	{
		FSpecies Species;
		Species.Seed = 53;
		Species.bExcurrent = true;
		Species.TrunkHeight = 1500.f;
		Species.TrunkRadius = 33.f;
		// Snapped off, not tapering to a point: the end is closed by AddBrokenEnd.
		Species.TrunkTip = 0.5f;
		Species.Lean = 0.05f;
		Species.Sinuous = 0.03f;
		Species.Flare = 0.4f;
		Species.FlareLobes = 5;
		Species.FlareHeight = 80.f;
		Species.Bumpy = 0.08f;
		Species.Envelope.Bottom = 450.f;
		Species.Envelope.Top = 1520.f;
		Species.Envelope.Radius = 380.f;
		Species.Envelope.WidestAt = 0.4f;
		Species.Envelope.Lumps = 0.2f;
		Species.Envelope.Phase = 2.2f;
		// Limbs only up to four fifths of the trunk, so its top stands bare as a snapped stump; some broken short, two or
		// three still long, all ending blunt where they broke.
		Species.Levels = {
			Branching(13, { 0.3f, 0.82f }, { 55.f, 85.f }, { 0.3f, 1.f }, 0.3f, 0.42f, 0.8f, 0.1f, 0.3f, 0.1f, 0.12f),
			Branching(4, { 0.3f, 0.95f }, { 35.f, 65.f }, { 0.4f, 0.7f }, 0.5f, 0.45f, 0.4f, -0.15f, 0.25f, 0.f, 0.15f),
			Branching(3, { 0.3f, 1.f }, { 40.f, 80.f }, { 0.5f, 0.8f }, 0.5f, 0.4f, 0.3f, -0.35f, 0.2f, 0.f, 0.18f) };
		Species.Bark = EBark::DeadWood;
		Species.BarkTint = FLinearColor(0.58f, 0.57f, 0.55f);
		Species.Wind = 0.f;
		return Species;
	}

	/**
	 * Closes a dead stem's snapped-off end (the snag's top and its broken limbs): splinters standing round a sunken middle,
	 * the ring a hair wider than the stem so it hides the tube's own end, in the stem's own weathered wood, both faces
	 * drawn, so a broken end never shows as an open pipe from any side.
	 */
	void AddBrokenEnd(FIronveilMeshBuilder& Mesh, const FStem& Stem, int32 Sides, const FLinearColor& Tint, int32 Seed)
	{
		const float Radius = Stem.RadiusAt(1.f);
		if (Radius < 1.5f || Sides < 3)
		{
			return;
		}
		FRandomStream Random(Seed);
		const FVector3f Direction = Stem.DirectionAt(1.f);
		FVector3f A;
		FVector3f B;
		Perpendiculars(Direction, A, B);
		const FVector3f End = Stem.At(1.f);
		const FLinearColor Color = WithWind(Tint, Stem.WindAt(1.f));
		const int32 Middle = Mesh.AddVertex(End - Direction * (Radius * 0.25f), Direction, Color, FVector2f(0.5f, 0.5f));
		TArray<int32> Rim;
		for (int32 Side = 0; Side < Sides; ++Side)
		{
			const float Theta = 2.f * PI * Side / Sides;
			const FVector3f Radial = A * FMath::Cos(Theta) + B * FMath::Sin(Theta);
			// Every other point a splinter up to most of a radius over the break, the rest torn nearly level.
			const float Splinter = (Side % 2 == 0 ? Random.FRandRange(0.3f, 0.9f) : Random.FRandRange(0.f, 0.2f)) * Radius;
			const FVector3f Point = End + Radial * (Radius * 1.04f) + Direction * (Splinter - Radius * 0.1f);
			Rim.Add(Mesh.AddVertex(Point, (Direction + Radial * 0.6f).GetSafeNormal(), Color, FVector2f(static_cast<float>(Side) / Sides, 0.5f + Splinter / 60.f)));
		}
		for (int32 Side = 0; Side < Sides; ++Side)
		{
			Mesh.AddTriangle(BarkSection, Rim[Side], Rim[(Side + 1) % Sides], Middle, Direction);
			Mesh.AddTriangle(BarkSection, Rim[Side], Rim[(Side + 1) % Sides], Middle, -Direction);
		}
	}

	/**
	 * A shrub: many thin stems from the ground under rounded masses of small glossy leaves. The low one is a dense
	 * mound about 1.4 m high; the tall one a looser clump to about 2.6 m with pale new growth. Shrubs never sway (no
	 * wind weight anywhere), so they stand still however a player moves round or through them.
	 */
	FSpecies Shrub(bool bTall)
	{
		FSpecies Species;
		Species.Seed = bTall ? 53 : 52;
		Species.Stems = bTall ? 7 : 9;
		Species.StemSpread = bTall ? 18.f : 17.f;
		Species.TrunkHeight = bTall ? 120.f : 60.f;
		Species.TrunkRadius = 2.5f;
		Species.TrunkTip = 0.6f;
		Species.Lean = 0.f;
		Species.Sinuous = 0.08f;
		Species.Flare = 0.f;
		Species.Envelope.Bottom = bTall ? 50.f : 34.f;
		Species.Envelope.Top = bTall ? 235.f : 122.f;
		Species.Envelope.Radius = bTall ? 115.f : 108.f;
		Species.Envelope.Squash = 0.9f;
		Species.Envelope.WidestAt = bTall ? 0.5f : 0.4f;
		Species.Envelope.Lower = bTall ? 0.45f : 0.22f;
		Species.Envelope.Upper = 0.55f;
		Species.Envelope.Lumps = bTall ? 0.15f : 0.3f;
		Species.Envelope.Phase = bTall ? 2.4f : 1.1f;
		Species.Levels = { Branching(3, { 0.4f, 1.f }, { 20.f, 50.f }, { 0.75f, 0.95f }, 3.f, 0.75f, 0.5f, 0.2f, 0.25f, 0.f, 0.1f) };
		if (!bTall)
		{
			// The low one's branches leave its stems clear of the ground and climb: none lies along the ground.
			Species.Levels[0].Along = FVector2f(0.62f, 1.f);
			Species.Levels[0].MinRise = 0.55f;
		}
		FFoliage& Leaves = Species.Leaves;
		Leaves.Crown = ECrown::Puffs;
		Leaves.Sheet = ESheet::Shrub;
		Leaves.Sprays = bTall ? TArray<int32>{ 2, 3 } : TArray<int32>{ 0, 1 };
		Leaves.FromLevel = bTall ? 0 : 1;
		Leaves.FromT = 0.45f;
		Leaves.PuffSpacing = bTall ? 55.f : 40.f;
		Leaves.PuffRadius = bTall ? FVector2f(42.f, 58.f) : FVector2f(22.f, 52.f);
		Leaves.PuffFlat = 0.9f;
		Leaves.PuffCards = 9;
		Leaves.Tint = FLinearColor(0.95f, 0.97f, 0.93f);
		Leaves.InnerShade = 0.66f;
		Leaves.VolumeNormals = 0.3f;
		Leaves.LodShare = { 1.f, 0.6f, 0.34f };
		Leaves.LodGrow = { 1.f, 1.15f, 1.4f };
		Species.Wind = 0.f;
		Species.Bark = EBark::Smooth;
		Species.BarkTint = FLinearColor(0.62f, 0.56f, 0.5f);
		return Species;
	}

	// -------------------------------------------------------------------------------------------------------------------

	bool Build(UTexture2D* Macro, IronveilMapArt::FLibrary& Out)
	{
		const double Start = FPlatformTime::Seconds();
		FBark Barks[static_cast<int32>(EBark::Count)];
		FSheet Sheets[static_cast<int32>(ESheet::Count)];
		if (!Textures::BuildBarks(Barks) || !Textures::BuildSheets(Sheets))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Bengal Delta plants: the bark or leaf textures could not be made."));
			return false;
		}
		const FSheet& PalmSheet = Sheets[static_cast<int32>(ESheet::Palm)];
		const FSheet& BananaSheet = Sheets[static_cast<int32>(ESheet::Banana)];
		if (PalmSheet.Strips.Num() < 1 || BananaSheet.Strips.Num() < 1)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Bengal Delta plants: the palm or banana leaf strips are missing."));
			return false;
		}
		UMaterial* LeafParent = MakeLeavesMaterial(PalmSheet.Texture, Macro);
		UMaterial* BarkParent = MakeBarkMaterial(Barks[0].Albedo, Barks[0].Normal, Macro);
		UMaterialInterface* LeafMaterials[static_cast<int32>(ESheet::Count)] = {};
		UMaterialInterface* BarkMaterials[static_cast<int32>(EBark::Count)] = {};
		bool bOk = LeafParent && BarkParent;
		for (int32 Index = 0; Index < static_cast<int32>(ESheet::Count) && bOk; ++Index)
		{
			LeafMaterials[Index] = MakeInstance(LeafParent, FString::Printf(TEXT("MI_BD_Leaves_%s"), Textures::SheetName(static_cast<ESheet>(Index))), { { TEXT("Leaves"), Sheets[Index].Texture } });
			bOk &= LeafMaterials[Index] != nullptr;
		}
		for (int32 Index = 0; Index < static_cast<int32>(EBark::Count) && bOk; ++Index)
		{
			BarkMaterials[Index] = MakeInstance(BarkParent, FString::Printf(TEXT("MI_BD_Bark_%s"), Textures::BarkName(static_cast<EBark>(Index))),
				{ { TEXT("Bark"), Barks[Index].Albedo }, { TEXT("BarkNormal"), Barks[Index].Normal } });
			bOk &= BarkMaterials[Index] != nullptr;
		}
		if (!bOk)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Bengal Delta plants: the leaf or bark materials could not be made."));
			return false;
		}

		// bLeaves false: bark alone (a mangrove's roots), one section.
		auto Save = [&](EMapMesh Kind, const TCHAR* Name, EBark Bark, ESheet Sheet, TFunctionRef<void(FIronveilMeshBuilder&, int32)> BuildIt, const FIronveilMeshCollisionShapes& Shapes,
			const TArray<float>& ScreenSizes, bool bLeaves = true, const TArray<UMaterialInterface*>& Extra = {})
		{
			const int32 Sections = (bLeaves ? 2 : 1) + Extra.Num();
			TArray<FIronveilMeshBuilder> LODs;
			TArray<const FIronveilMeshBuilder*> Pointers;
			LODs.Reserve(ScreenSizes.Num());
			for (int32 LOD = 0; LOD < ScreenSizes.Num(); ++LOD)
			{
				BuildIt(LODs.Emplace_GetRef(Sections), LOD);
			}
			for (const FIronveilMeshBuilder& LOD : LODs)
			{
				Pointers.Add(&LOD);
			}
			TArray<UMaterialInterface*> Materials = { BarkMaterials[static_cast<int32>(Bark)] };
			if (bLeaves)
			{
				Materials.Add(LeafMaterials[static_cast<int32>(Sheet)]);
			}
			Materials.Append(Extra);
			const EIronveilMeshCollision Collision = (Shapes.Boxes.Num() + Shapes.Capsules.Num()) > 0 ? EIronveilMeshCollision::Simple : EIronveilMeshCollision::None;
			UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / Name, Pointers, ScreenSizes, Materials, Collision, Shapes);
			Out.Meshes[static_cast<int32>(Kind)] = Mesh;
			// One line per plant for the vegetation review: triangles per LOD, its height, how far its crown reaches and how
			// high its lowest leaf hangs.
			const FBox3f Bounds = LODs[0].GetBounds();
			const float Reach = FMath::Max(FMath::Max(-Bounds.Min.X, Bounds.Max.X), FMath::Max(-Bounds.Min.Y, Bounds.Max.Y));
			FString LowestLeaf = TEXT("no leaves");
			if (bLeaves && LODs[0].GetSectionIndices(LeafSection).Num() > 0)
			{
				float Lowest = TNumericLimits<float>::Max();
				for (const int32 Vertex : LODs[0].GetSectionIndices(LeafSection))
				{
					Lowest = FMath::Min(Lowest, LODs[0].GetVertices()[Vertex].Position.Z);
				}
				LowestLeaf = FString::Printf(TEXT("leaves from %.0f cm"), Lowest);
			}
			UE_LOG(LogIronveilContent, Display, TEXT("Vegetation|%s|%d|%d|%d|%d|height %.0f cm|reach %.0f cm|%s|collision %d"), Name, LODs[0].NumTriangles(),
				LODs.Num() > 1 ? LODs[1].NumTriangles() : 0, LODs.Num() > 2 ? LODs[2].NumTriangles() : 0, LODs.Num() > 3 ? LODs[3].NumTriangles() : 0, Bounds.Max.Z, Reach,
				*LowestLeaf, Shapes.Capsules.Num() + Shapes.Boxes.Num());
			bOk &= Mesh != nullptr;
		};
		auto Tree = [&](EMapMesh Kind, const TCHAR* Name, const FSpecies& Species, FIronveilMeshCollisionShapes Shapes, const TArray<float>& ScreenSizes)
		{
			const FSheet& Sheet = Sheets[static_cast<int32>(Species.Leaves.Sheet)];
			const FPlan Plan = PlanTree(Species, Sheet);
			const float Tile = Barks[static_cast<int32>(Species.Bark)].TileCm;
			Save(Kind, Name, Species.Bark, Species.Leaves.Sheet, [&Plan, &Sheet, Tile](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildPlan(Mesh, Plan, Sheet, Tile, LOD); }, Shapes,
				ScreenSizes);
		};
		// The fourth, for trees far off: a few grown cards per mass on the trunk alone.
		const TArray<float> TreeLODs = { 1.f, 0.35f, 0.12f, 0.04f };
		// Shrubs keep their full build until they are small on screen, so they never change shape near a player.
		const TArray<float> ShrubLODs = { 1.f, 0.05f, 0.02f };

		// The great spreading tree in two sizes with different limbs, and the island's one giant by the bazaar.
		// Full grown, 11 to 12 m, as the reference's autumn broadleaves stand (2026-12-21; they were 7 m).
		Tree(EMapMesh::TreeRain, TEXT("SM_BD_CanopyTree"), Canopy(0.85f, 2), TrunkShape(52.f, 400.f), TreeLODs);
		Tree(EMapMesh::TreeRain2, TEXT("SM_BD_CanopyTree2"), Canopy(0.75f, 6), TrunkShape(46.f, 380.f), TreeLODs);
		Tree(EMapMesh::Banyan, TEXT("SM_BD_GreatTree"), Canopy(0.9f, 9, 1.25f), TrunkShape(56.f, 420.f), TreeLODs);
		// The upright tree in two sizes.
		Tree(EMapMesh::TreeBroad, TEXT("SM_BD_ShadeTree"), Shade(0.85f, 11), TrunkShape(30.f, 420.f), TreeLODs);
		FSpecies YoungUpright = Shade(0.7f, 14);
		YoungUpright.Leaves.Sheet = ESheet::Autumn;
		// A mass on the leader too: without it the young crown parts into two lobes over a notch (heart-shaped).
		YoungUpright.Leaves.bLeaderPuff = true;
		Tree(EMapMesh::TreeBroad2, TEXT("SM_BD_ShadeTree2"), YoungUpright, TrunkShape(25.f, 380.f), TreeLODs);
		// The pine, the slim pale tree and the small bushy tree.
		Tree(EMapMesh::Pine, TEXT("SM_BD_Pine"), Pine(), TrunkShape(22.f, 480.f), TreeLODs);
		Tree(EMapMesh::TreeBroad3, TEXT("SM_BD_Birch"), Birch(), TrunkShape(13.f, 420.f), TreeLODs);
		Tree(EMapMesh::TreeColumn2, TEXT("SM_BD_BushyTree"), Bushy(), TrunkShape(15.f, 195.f), TreeLODs);
		// The temperate woods' tall conifers, and the dead snag grown bare: its skeleton alone, so no limb is hidden as a
		// leafless twig would be.
		Tree(EMapMesh::Fir, TEXT("SM_BD_Fir"), Fir(), TrunkShape(30.f, 520.f), TreeLODs);
		Tree(EMapMesh::TallPine, TEXT("SM_BD_TallPine"), TallPine(), TrunkShape(28.f, 720.f), TreeLODs);
		{
			const FSpecies Dead = Snag();
			FPlan Bare;
			Bare.Tree = GrowTree(Dead);
			Bare.Crown = Dead.Envelope;
			Bare.BarkTint = Dead.BarkTint;
			const float Tile = Barks[static_cast<int32>(Dead.Bark)].TileCm;
			const FSheet& Unused = Sheets[static_cast<int32>(ESheet::Pine)];
			Save(EMapMesh::Snag, TEXT("SM_BD_Snag"), Dead.Bark, ESheet::Pine, [&Bare, &Unused, Tile](FIronveilMeshBuilder& Mesh, int32 LOD)
			{
				BuildPlan(Mesh, Bare, Unused, Tile, LOD);
				// The trunk's and the limbs' snapped ends closed; the twigs end in points.
				for (int32 Index = 0; Index < Bare.Tree.Stems.Num(); ++Index)
				{
					const FStem& Stem = Bare.Tree.Stems[Index];
					int32 Sides = 0;
					int32 Rings = 0;
					if (Stem.Level <= 1 && StemDetail(Stem, LOD, Sides, Rings))
					{
						AddBrokenEnd(Mesh, Stem, Sides, Bare.BarkTint * Stem.Tint, 53 + Index);
					}
				}
			}, TrunkShape(31.f, 1100.f), TreeLODs, false);
		}
		// The mangrove in two growths, and the roots laid on the mud round each.
		const FSpecies ThreeStemmed = Mangrove(61, 3);
		const FSpecies TwoStemmed = Mangrove(64, 2);
		Tree(EMapMesh::Mangrove, TEXT("SM_BD_Mangrove"), ThreeStemmed, ClumpShape(ThreeStemmed), TreeLODs);
		Tree(EMapMesh::Mangrove2, TEXT("SM_BD_Mangrove2"), TwoStemmed, ClumpShape(TwoStemmed), TreeLODs);
		{
			const float Tile = Barks[static_cast<int32>(ThreeStemmed.Bark)].TileCm;
			const FLinearColor Tint = ThreeStemmed.BarkTint;
			Save(EMapMesh::MangroveRoots, TEXT("SM_BD_MangroveRoots"), ThreeStemmed.Bark, ThreeStemmed.Leaves.Sheet,
				[Tile, Tint](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildMangroveRoots(Mesh, Tile, Tint, LOD); }, {}, { 1.f, 0.4f, 0.15f }, false);
		}
		// The shrubs.
		Tree(EMapMesh::Bush, TEXT("SM_BD_Shrub"), Shrub(false), {}, ShrubLODs);
		Tree(EMapMesh::Bush2, TEXT("SM_BD_Shrub2"), Shrub(true), {}, ShrubLODs);

		// The coconut palms, the bamboo and the banana, each grown its own way.
		const float PalmTile = Barks[static_cast<int32>(EBark::Palm)].TileCm;
		const FBox2f Frond = PalmSheet.Strips[0];
		// The coconuts' colour: a spot on the frond's rib, a third of the way along.
		const FVector2f RibUV(FMath::Lerp(Frond.Min.X, Frond.Max.X, 0.3f), (Frond.Min.Y + Frond.Max.Y) * 0.5f);
		Save(EMapMesh::Palm, TEXT("SM_BD_Palm"), EBark::Palm, ESheet::Palm, [&](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildPalm(Mesh, Frond, RibUV, PalmTile, false, LOD); },
			TrunkShape(20.f, 340.f), TreeLODs);
		Save(EMapMesh::Palm2, TEXT("SM_BD_Palm2"), EBark::Palm, ESheet::Palm, [&](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildPalm(Mesh, Frond, RibUV, PalmTile, true, LOD); },
			TrunkShape(20.f, 430.f), TreeLODs);
		{
			const FSheet& BambooSheet = Sheets[static_cast<int32>(ESheet::Bamboo)];
			const FPlan Bamboo = PlanBamboo(BambooSheet);
			const float Tile = Barks[static_cast<int32>(EBark::Bamboo)].TileCm;
			Save(EMapMesh::Bamboo, TEXT("SM_BD_Bamboo"), EBark::Bamboo, ESheet::Bamboo,
				[&Bamboo, &BambooSheet, Tile](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildPlan(Mesh, Bamboo, BambooSheet, Tile, LOD); }, TrunkShape(58.f, 500.f), TreeLODs);
		}
		const float BananaTile = Barks[static_cast<int32>(EBark::Banana)].TileCm;
		Save(EMapMesh::Banana, TEXT("SM_BD_Banana"), EBark::Banana, ESheet::Banana, [&](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildBanana(Mesh, BananaSheet, BananaTile, LOD); },
			TrunkShape(14.f, 250.f), TreeLODs);

		// Cut and fallen wood: the timber camp's pine logs (two cuts) and stumps, and the storm's fallen spreading tree, in
		// their trees' barks with end grain on their cut and broken ends and earth on the fallen tree's root plate.
		{
			UMaterialInterface* Cut = BarkMaterials[static_cast<int32>(EBark::CutWood)];
			UMaterialInterface* Earth = Out.Surface(EMapSurface::Earth);
			const float PineTile = Barks[static_cast<int32>(EBark::Pine)].TileCm;
			// Felled logs weather paler than a living tree's bark.
			const FLinearColor PineTint = Scaled(Pine().BarkTint, 1.25f);
			const float FurrowedTile = Barks[static_cast<int32>(EBark::Furrowed)].TileCm;
			const FLinearColor CanopyTint = Canopy(0.5f, 2).BarkTint;
			// A box round the log, reaching out on the side its bow bends to (BuildLog's bow, from the same seed).
			auto LogShape = [](float Length, float Radius, float Bow, int32 Seed)
			{
				FRandomStream Random(Seed);
				Random.FRandRange(0.f, 2.f * PI);
				const float BowAngle = Random.FRandRange(0.f, 2.f * PI);
				const FVector2f Bend(Bow * FMath::Cos(BowAngle), Bow * FMath::Sin(BowAngle));
				FIronveilMeshCollisionShapes Shapes;
				Shapes.Boxes.Add(FBox3f(FVector3f(-Length * 0.5f, -Radius + FMath::Min(Bend.X, 0.f), -Radius + FMath::Min(Bend.Y, 0.f)),
					FVector3f(Length * 0.5f, Radius + FMath::Max(Bend.X, 0.f), Radius + FMath::Max(Bend.Y, 0.f))));
				return Shapes;
			};
			const TArray<float> WoodLODs = { 1.f, 0.25f, 0.08f };
			Save(EMapMesh::Log, TEXT("SM_BD_Log"), EBark::Pine, ESheet::Pine,
				[PineTile, PineTint](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildLog(Mesh, 420.f, 19.f, 0.86f, 4.f, 821, PineTile, PineTint, LOD); }, LogShape(420.f, 19.f, 4.f, 821), WoodLODs,
				false, { Cut });
			Save(EMapMesh::Log2, TEXT("SM_BD_Log2"), EBark::Pine, ESheet::Pine,
				[PineTile, PineTint](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildLog(Mesh, 460.f, 22.f, 0.8f, 9.f, 833, PineTile, PineTint, LOD); }, LogShape(460.f, 22.f, 9.f, 833), WoodLODs,
				false, { Cut });
			Save(EMapMesh::Pole, TEXT("SM_BD_Pole"), EBark::Pine, ESheet::Pine,
				[PineTile, PineTint](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildLog(Mesh, 500.f, 10.f, 0.85f, 3.f, 861, PineTile, PineTint, LOD); }, LogShape(500.f, 10.f, 3.f, 861), WoodLODs,
				false, { Cut });
			Save(EMapMesh::LogRound, TEXT("SM_BD_LogRound"), EBark::Pine, ESheet::Pine,
				[PineTile, PineTint](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildLog(Mesh, 46.f, 21.f, 0.98f, 0.f, 851, PineTile, PineTint, LOD); }, LogShape(46.f, 21.f, 0.f, 851),
				{ 1.f, 0.15f, 0.05f }, false, { Cut });
			FIronveilMeshCollisionShapes StumpShape;
			StumpShape.Boxes.Add(FBox3f(FVector3f(-26.f, -26.f, 0.f), FVector3f(26.f, 26.f, 48.f)));
			Save(EMapMesh::Stump, TEXT("SM_BD_Stump"), EBark::Pine, ESheet::Pine, [PineTile, PineTint](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildStump(Mesh, PineTile, PineTint, LOD); },
				StumpShape, { 1.f, 0.2f, 0.06f }, false, { Cut });
			Save(EMapMesh::FallenTree, TEXT("SM_BD_FallenTree"), EBark::Furrowed, ESheet::Canopy,
				[FurrowedTile, CanopyTint](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildFallenTree(Mesh, FurrowedTile, CanopyTint, LOD); }, FallenTreeShape(), { 1.f, 0.3f, 0.1f }, false,
				{ Cut, Earth });
		}

		// The kinds the map does not plant share designed meshes (FIronveilMapKit::ApprovedPlant), so nothing that
		// still names one draws nothing.
		const TPair<EMapMesh, EMapMesh> Aliases[] = { { EMapMesh::Cherry, EMapMesh::TreeRain }, { EMapMesh::Maple, EMapMesh::TreeBroad } };
		for (const TPair<EMapMesh, EMapMesh>& Alias : Aliases)
		{
			Out.Meshes[static_cast<int32>(Alias.Key)] = Out.Meshes[static_cast<int32>(Alias.Value)];
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Bengal Delta plants built in %.1f s."), FPlatformTime::Seconds() - Start);
		return bOk;
	}
}

bool IronveilMapFoliage::BuildPlants(UTexture2D* Macro, IronveilMapArt::FLibrary& Out)
{
	return IronveilMapTreesDetail::Build(Macro, Out);
}

// The crowns' reach as built (the generator's "Vegetation|...|reach" log line), so planting keeps them clear of walls
// and of each other. The palms' fronds sit far above a wall, so their radius stays smaller than their reach.
double IronveilMapFoliage::CrownRadius(EMapMesh Kind)
{
	switch (Kind)
	{
	case EMapMesh::TreeBroad: return 5.3;
	case EMapMesh::Maple: return 3.5;
	case EMapMesh::TreeBroad2: return 5.0;
	case EMapMesh::TreeBroad3: return 2.0;
	case EMapMesh::TreeColumn2: return 2.5;
	case EMapMesh::Mangrove:
	case EMapMesh::Mangrove2: return 2.6;
	case EMapMesh::TreeRain: return 7.5;
	case EMapMesh::Cherry: return 4.4;
	case EMapMesh::TreeRain2: return 6.7;
	case EMapMesh::Banyan: return 9.4;
	case EMapMesh::Pine: return 2.5;
	case EMapMesh::Fir: return 3.6;
	case EMapMesh::TallPine: return 4.1;
	case EMapMesh::Snag: return 3.5;
	case EMapMesh::Palm:
	case EMapMesh::Palm2: return 3.0;
	case EMapMesh::Bamboo: return 4.9;
	case EMapMesh::Banana: return 2.6;
	case EMapMesh::Bush2: return 1.5;
	default: return 1.0;
	}
}

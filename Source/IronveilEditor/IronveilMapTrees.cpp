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
 * The map's trees, palms, bamboo, bananas and shrubs (redesigned 2026-12-04), each grown the way its species grows and
 * dressed in its own bark and leaves (IronveilMapPlantTextures paints both):
 *
 * - Structure first. A trunk with its species' root flare, girth and lean; scaffold limbs, branches and shoots as
 *   continuous tapering tubes along curves (each thinner than its parent, swollen where it leaves it), reaching out to
 *   the species' crown shape: a mango's dense dome on a short trunk, a rain tree's umbrella on great spreading limbs, a
 *   banyan's level limbs held up by pillar roots, a casuarina's and a mast tree's straight leaders with short branches
 *   all the way up.
 * - Leaves where leaves grow. Every leaf card is a painted spray of the species' leaves on its twig, anchored on a
 *   shoot of the skeleton and pointing the way such a spray grows from it (out and up, or hanging); none floats free,
 *   and the inside of a broad crown is bare wood, as on a real tree. Each card is cut to its painting's eight-sided
 *   outline, so little of it is clear pixels (which matters most on phones).
 * - Lit as one crown. Card normals turn toward the crown's own rounded surface, so it shades as a volume (light on top,
 *   darker beneath) whichever way its cards face; the vertex colour darkens deep in it and under it; each card has its
 *   own shade, each limb's sprays theirs, and each planted tree its own (per instance, in M_BD_Leaves).
 * - Four LODs from one plan, so the shape never changes when they switch: every card; then the outer half of the cards,
 *   larger; a quarter; a tenth with the trunk alone (trees are drawn to 600 m). The coconut palm keeps the fronds it had
 *   since 2026-11-13 on a new trunk.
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
		Graph.Output(Graph.Mul(Albedo, Graph.Color(FLinearColor(0.68f, 0.78f, 0.42f))), MP_SubsurfaceColor);
		Graph.Output(Graph.BothSidesNormal(), MP_Normal);
		// Fine needles hanging straight down, seen edge on from under the tree, would smear into streaks: where an
		// instance turns EdgeFade on (1), a card fades out as it turns edge on to the camera. Off (0) for broad leaves.
		const FPin FromCamera = Graph.CameraRelativePosition();
		const FPin Facing = Graph.Abs(Graph.Dot(Graph.FaceNormal(FromCamera), Graph.Normalize(FromCamera)));
		const FPin Fade = Graph.Saturate(Graph.Mul(Graph.Sub(Facing, Graph.Scalar(0.2f)), Graph.Scalar(5.f)));
		const FPin EdgeFade = Graph.ScalarParameter(TEXT("EdgeFade"), 0.f);
		Graph.Output(Graph.Mul({ Leaves.Expression, 4 }, Graph.Lerp(Graph.Scalar(1.f), Fade, EdgeFade)), MP_OpacityMask);
		// Matte, with little specular: seen at a glancing angle, leaves would mirror the sky and wash out to white; the
		// gloss is painted into the leaves instead.
		Graph.Output(Graph.Scalar(0.85f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.1f), MP_Specular);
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

	struct FScalarValue
	{
		FName Name;
		float Value = 0.f;
	};

	UMaterialInterface* MakeInstance(UMaterial* Parent, const FString& Name, const TArray<FTextureValue>& TextureValues, const TArray<FScalarValue>& ScalarValues = {})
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
		for (const FScalarValue& Value : ScalarValues)
		{
			Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(Value.Name), Value.Value);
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
		/** Bark dark where it meets the ground (trunks) or its parent (in the crotch). */
		bool bGrounded = false;
		/** A root (a banyan's): never carries leaves. */
		bool bRoot = false;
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
	 */
	void AddStemMesh(FIronveilMeshBuilder& Mesh, const FStem& Stem, int32 Sides, int32 Rings, const FLinearColor& Tint, float BarkTile, bool bMoss)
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
			const float Shade = Stem.bGrounded ? FMath::Lerp(0.72f, 1.f, FMath::SmoothStep(-20.f, 150.f, Center.Z)) : FMath::Lerp(0.8f, 1.f, FMath::SmoothStep(0.f, 0.14f, T));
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
				Mesh.AddQuad(BarkSection, Vertices[Ring * Columns + Column], Vertices[Ring * Columns + Column + 1], Vertices[(Ring + 1) * Columns + Column + 1],
					Vertices[(Ring + 1) * Columns + Column], Facing);
			}
		}
		if (!Stem.bBuried)
		{
			// A short rounded tip, so a cut-off branch never shows a hole.
			const FVector3f Direction = Stem.DirectionAt(1.f);
			const FVector3f TipPoint = Stem.At(1.f) + Direction * Stem.RadiusAt(1.f) * 1.3f;
			const int32 Tip = Mesh.AddVertex(TipPoint, Direction, WithWind(Tint, Stem.WindEnd), FVector2f(0.5f * Wraps, (Length + Stem.RadiusAt(1.f)) / TileLength));
			for (int32 Column = 0; Column < Sides; ++Column)
			{
				Mesh.AddTriangle(BarkSection, Vertices[Rings * Columns + Column], Vertices[Rings * Columns + Column + 1], Tip, Direction);
			}
		}
	}

	/** How finely to draw a stem at an LOD; false to leave it out. */
	bool StemDetail(const FStem& Stem, int32 LOD, int32& Sides, int32& Rings)
	{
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
				// Shoots and hanging roots: thin, and mostly among the leaves.
				Sides = 3;
				Rings = FMath::Min(Rings, 2);
			}
			return true;
		}
		if (Stem.bRoot && Radius < 5.f)
		{
			return false;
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

	/** How a species carries its leaves. */
	struct FFoliage
	{
		ESheet Sheet = ESheet::Mango;
		/** The sheet's cells to use (0 and 1 single sprays, 2 and 3 clumps); one listed twice is used twice as often. */
		TArray<int32> Sprays = { 0 };
		/** A single spray's card size (cm) at the crown's surface, deeper in a little smaller; a clump's is bigger. */
		FVector2f CardSize = FVector2f(100.f, 120.f);
		/** Sprays along a leafy stem, this far apart (cm), and one at its tip. */
		float Spacing = 50.f;
		bool bTipCard = true;
		/** The first order of stems that carries leaves and from how far along it; the orders past it from DeeperFromT. */
		int32 FromLevel = 2;
		float FromT = 0.5f;
		float DeeperFromT = 0.2f;
		/** Sprays hang from their twigs (casuarina, mast tree): the share that hangs down; the rest reach out and down. */
		bool bHanging = false;
		float HangShare = 0.75f;
		/** How far a hanging spray tips out of the crown: fine needles hung straight down read as streaks from below. */
		float HangOut = 0.3f;
		/**
		 * Sprays reaching out from hanging foliage are rolled about their length by up to this (radians), so neighbouring
		 * tufts cross each other instead of stacking into one combed sheet.
		 */
		float ReachRoll = 0.f;
		/** Upright sprays lean up by this much: 0 straight out from the twig, 1 well up. */
		float UpBias = 0.35f;
		/**
		 * Upright sprays face between the sky (0) and out of the crown's side (1), somewhere in this range: a shrub,
		 * seen mostly from beside it, faces its leaves out.
		 */
		FVector2f Facing = FVector2f(0.2f, 0.85f);
		/** Their tips droop (a share of the card's size) and their sides cup. */
		float Droop = 0.12f;
		float Cup = 0.1f;
		/** No sprays deeper in the crown than this (0 on its axis, 1 at its surface): its inside is bare wood. */
		float InnerBare = 0.f;
		/** The outermost this many are kept. */
		int32 MaxCards = 600;
		FLinearColor Tint = FLinearColor(0.95f, 0.95f, 0.95f);
		/** Each card's own shade: warmer or cooler (R and B), lighter or darker (G); each limb's sprays share part of it. */
		FLinearColor Jitter = FLinearColor(0.07f, 0.07f, 0.07f);
		/** The vertex shade deep inside and under the crown (1 on its sunlit top); the material squares it, about. */
		float InnerShade = 0.7f;
		/** How far the card normals turn toward the crown's surface: 1 lit wholly as the crown's volume. */
		float VolumeNormals = 0.6f;
	};

	struct FSpecies
	{
		int32 Seed = 1;
		int32 Stems = 1;
		float StemSpread = 0.f;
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
		EBark Bark = EBark::Mango;
		FLinearColor BarkTint = FLinearColor::White;
		bool bMoss = false;
		/** A banyan's roots: clusters of thin aerial roots hanging from its limbs, and pillar roots grown down from them. */
		int32 HangingRoots = 0;
		int32 PillarRoots = 0;
	};

	struct FSkeleton
	{
		TArray<FStem> Stems;
		/** Pillar roots, for collision: X, Y, the height they reach, their radius at the ground. */
		TArray<FVector4f> Pillars;
	};

	/** A banyan's pillar roots: each from a limb some metres out, straight down into the ground, thickening as it goes. */
	void GrowPillarRoots(FSkeleton& Tree, const FSpecies& Species, FRandomStream& Random)
	{
		TArray<int32> Limbs;
		for (int32 Index = 0; Index < Tree.Stems.Num(); ++Index)
		{
			if (Tree.Stems[Index].Level == 1)
			{
				Limbs.Add(Index);
			}
		}
		for (int32 Root = 0; Root < Species.PillarRoots && Limbs.Num() > 0; ++Root)
		{
			const FStem Limb = Tree.Stems[Limbs[(Root * Limbs.Num()) / Species.PillarRoots]];
			const float Reach = Random.FRandRange(380.f, 600.f);
			float T = -1.f;
			for (float Probe = 0.2f; Probe <= 1.f; Probe += 0.02f)
			{
				const FVector3f At = Limb.At(Probe);
				if (FVector2f(At.X, At.Y).Size() >= Reach)
				{
					T = Probe;
					break;
				}
			}
			if (T < 0.f)
			{
				continue;
			}
			const FVector3f Joint = Limb.At(T);
			if (Joint.Z < 300.f)
			{
				continue;
			}
			const float Radius = Random.FRandRange(15.f, 24.f);
			const FVector3f Foot(Joint.X + Random.FRandRange(-20.f, 20.f), Joint.Y + Random.FRandRange(-20.f, 20.f), -30.f);
			FStem Stem = MakeStem(Foot, FVector3f::UpVector, Joint, FVector3f::UpVector, Radius, Radius * 0.62f, 0.045f, Random, 10);
			Stem.Level = 1;
			Stem.Limb = Limb.Limb;
			Stem.bRoot = true;
			Stem.bGrounded = true;
			Stem.Flare = 0.5f;
			Stem.FlareLobes = 4;
			Stem.FlareHeight = 90.f;
			Stem.FlarePhase = Random.FRandRange(0.f, 2.f * PI);
			Stem.Bumpy = 0.12f;
			Stem.BumpPhase = Random.FRandRange(0.f, 2.f * PI);
			Stem.WindEnd = Limb.WindAt(T) * 0.5f;
			Tree.Pillars.Add(FVector4f(Foot.X, Foot.Y, Joint.Z, Radius));
			Tree.Stems.Add(MoveTemp(Stem));
		}
	}

	/** Clusters of a banyan's thin aerial roots hanging from its limbs and branches, ending well over a player's head. */
	void GrowHangingRoots(FSkeleton& Tree, const FSpecies& Species, FRandomStream& Random)
	{
		TArray<int32> Holders;
		for (int32 Index = 0; Index < Tree.Stems.Num(); ++Index)
		{
			const FStem& Stem = Tree.Stems[Index];
			if ((Stem.Level == 1 || Stem.Level == 2) && !Stem.bRoot)
			{
				Holders.Add(Index);
			}
		}
		for (int32 Cluster = 0; Cluster < Species.HangingRoots && Holders.Num() > 0; ++Cluster)
		{
			const FStem Holder = Tree.Stems[Holders[Random.RandRange(0, Holders.Num() - 1)]];
			const float T = Random.FRandRange(0.25f, 0.85f);
			const FVector3f Start = Holder.At(T);
			if (Start.Z < 400.f)
			{
				continue;
			}
			const int32 Strands = Random.RandRange(3, 6);
			for (int32 Strand = 0; Strand < Strands; ++Strand)
			{
				const float Along = FMath::Clamp(T + Random.FRandRange(-0.05f, 0.05f), 0.f, 1.f);
				const FVector3f From = Holder.At(Along) - FVector3f(0.f, 0.f, Holder.RadiusAt(Along) * 0.6f);
				const float EndZ = Random.FRandRange(240.f, FMath::Max(260.f, From.Z - 150.f));
				const FVector3f To(From.X + Random.FRandRange(-12.f, 12.f), From.Y + Random.FRandRange(-12.f, 12.f), EndZ);
				const float Radius = Random.FRandRange(1.4f, 3.2f);
				FStem Stem = MakeStem(From, -FVector3f::UpVector, To, -FVector3f::UpVector, Radius, Radius * 0.6f, 0.025f, Random, 4);
				Stem.Level = 3;
				Stem.Limb = Holder.Limb;
				Stem.bRoot = true;
				Stem.WindStart = Holder.WindAt(Along);
				Stem.WindEnd = FMath::Min(Stem.WindStart + 0.3f, 1.f);
				Tree.Stems.Add(MoveTemp(Stem));
			}
		}
	}

	FSkeleton GrowTree(const FSpecies& Species)
	{
		FRandomStream Random(Species.Seed);
		FSkeleton Tree;
		const FEnvelope& Crown = Species.Envelope;
		const float StartYaw = Random.FRandRange(0.f, 2.f * PI);
		for (int32 Index = 0; Index < Species.Stems; ++Index)
		{
			const float Yaw = StartYaw + 2.f * PI * Index / Species.Stems + Random.FRandRange(-0.35f, 0.35f);
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const float Spread = Species.Stems > 1 ? FMath::DegreesToRadians(Species.StemSpread * Random.FRandRange(0.7f, 1.2f)) : 0.f;
			const float LeanYaw = Random.FRandRange(0.f, 2.f * PI);
			const FVector3f LeanDirection(FMath::Cos(LeanYaw), FMath::Sin(LeanYaw), 0.f);
			const FVector3f Base = Out * (Species.Stems > 1 ? Species.TrunkRadius * 0.9f : 0.f) + FVector3f(0.f, 0.f, -40.f);
			const FVector3f Up = FVector3f::UpVector * FMath::Cos(Spread) + Out * FMath::Sin(Spread);
			const float Height = Species.TrunkHeight * (Species.Stems > 1 ? Random.FRandRange(0.85f, 1.1f) : 1.f);
			const FVector3f Top = Base + Up * (Height + 40.f) + LeanDirection * Species.Lean * Height;
			const FVector3f TopDirection = (Up + LeanDirection * Species.Lean * 0.6f).GetSafeNormal();
			FStem Trunk = MakeStem(Base, Up, Top, TopDirection, Species.TrunkRadius, Species.TrunkRadius * Species.TrunkTip, Species.Sinuous, Random, 20);
			Trunk.Level = 0;
			Trunk.WindEnd = Species.bExcurrent ? 0.3f * Species.Wind : 0.06f * Species.Wind;
			Trunk.Flare = Species.Flare;
			Trunk.FlareLobes = Species.FlareLobes;
			Trunk.FlareHeight = Species.FlareHeight;
			Trunk.FlarePhase = Random.FRandRange(0.f, 2.f * PI);
			Trunk.Bumpy = Species.TrunkRadius > 12.f ? Species.Bumpy : 0.f;
			Trunk.BumpPhase = Random.FRandRange(0.f, 2.f * PI);
			Trunk.bGrounded = true;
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
					const float Spot = (Child + Random.FRandRange(0.25f, 0.75f)) / Level.Count;
					const float T = bLeader ? Level.Along.Y : FMath::Lerp(Level.Along.X, Level.Along.Y, Spot);
					const FVector3f Start = Parent.At(T);
					const FVector3f ParentDirection = Parent.DirectionAt(T);
					FVector3f A;
					FVector3f B;
					Perpendiculars(ParentDirection, A, B);
					const float Azimuth = Phase + Child * GoldenAngle + Random.FRandRange(-0.3f, 0.3f);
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
		GrowPillarRoots(Tree, Species, Random);
		GrowHangingRoots(Tree, Species, Random);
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
			if (Stem.bRoot || Stem.Level < Leaves.FromLevel || Stem.Length() < 10.f)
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
				if (Leaves.bHanging)
				{
					Card.Base = At + Around * Stem.RadiusAt(T) * 0.8f;
					if (Random.FRand() < Leaves.HangShare)
					{
						Card.Axis = (-Up + Outward * Leaves.HangOut + Around * 0.2f).GetSafeNormal();
						// Its face turned out of the crown, some way round either side.
						const float Yaw = Random.FRandRange(-0.8f, 0.8f);
						const FVector3f Out = Outward * FMath::Cos(Yaw) + FVector3f::CrossProduct(Up, Outward) * FMath::Sin(Yaw);
						Card.Facing = (Out - Card.Axis * FVector3f::DotProduct(Out, Card.Axis)).GetSafeNormal(UE_SMALL_NUMBER, Outward);
					}
					else
					{
						// Reaching out and down, seen from above as much as from the side.
						Card.Axis = (Outward * 0.85f + Around * 0.3f - Up * 0.5f).GetSafeNormal();
						Card.Facing = (Up - Card.Axis * FVector3f::DotProduct(Up, Card.Axis)).GetSafeNormal(UE_SMALL_NUMBER, Outward);
						if (Leaves.ReachRoll > 0.f)
						{
							const float Roll = Random.FRandRange(-Leaves.ReachRoll, Leaves.ReachRoll);
							const FVector3f Side = FVector3f::CrossProduct(Card.Axis, Card.Facing);
							Card.Facing = (Card.Facing * FMath::Cos(Roll) + Side * FMath::Sin(Roll)).GetSafeNormal(UE_SMALL_NUMBER, Card.Facing);
						}
					}
				}
				else
				{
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
				}

				if (bClump && !Leaves.bHanging)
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
		auto Vertex = [&](const FVector2f& Local)
		{
			const FVector3f P = Base + Side * (Local.X * Mirror * Size) + Card.Axis * (Local.Y * Size) + Card.Facing * (Card.Cup * Size * Local.X * Local.X * 2.f)
				- FVector3f::UpVector * (Card.Droop * Size * Local.Y * Local.Y);
			// Lit as part of the crown: the card's own normal (its outer side) turned toward the crown's surface.
			const FVector3f Volume = Crown.NormalAt(P);
			const FVector3f Own = FVector3f::DotProduct(Card.Facing, Volume) < 0.f ? -Card.Facing : Card.Facing;
			const FVector3f Normal = FMath::Lerp(Own, Volume, VolumeNormals).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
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

	/** The share of a plant's cards each LOD keeps, and how much bigger they grow to cover for the rest. */
	constexpr float CardShare[] = { 1.f, 0.55f, 0.26f, 0.11f };
	constexpr float CardGrow[] = { 1.f, 1.32f, 1.9f, 2.8f };

	/** A plant planned once and drawn at every LOD from the same plan. */
	struct FPlan
	{
		FSkeleton Tree;
		TArray<FCard> Cards;
		FEnvelope Crown;
		FLinearColor BarkTint = FLinearColor::White;
		bool bMoss = false;
		float VolumeNormals = 0.6f;
	};

	FPlan PlanTree(const FSpecies& Species, const FSheet& Sheet)
	{
		FPlan Plan;
		Plan.Tree = GrowTree(Species);
		Plan.Crown = Species.Envelope;
		Plan.Cards = PlaceCards(Plan.Tree, Species.Leaves, Species.Envelope, Sheet.Sprays, Species.Seed * 7 + 3);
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
		const int32 Detail = FMath::Clamp(LOD, 0, static_cast<int32>(UE_ARRAY_COUNT(CardShare)) - 1);
		const int32 Kept = FMath::Max(1, FMath::RoundToInt(Plan.Cards.Num() * CardShare[Detail]));
		for (int32 Index = 0; Index < FMath::Min(Kept, Plan.Cards.Num()); ++Index)
		{
			const FCard& Card = Plan.Cards[Index];
			AddCard(Mesh, Card, Sheet.Sprays[Card.Spray], Plan.Crown, Plan.VolumeNormals, CardGrow[Detail]);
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
	// The coconut palm: the fronds it has had since 2026-11-13, on a new trunk.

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
			Trunk.Radii[Point] = FMath::Lerp(22.f, 18.5f, Share) * Bole * Neck;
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
		const int32 Rings[] = { 30, 12, 5, 3 };
		AddStemMesh(Mesh, Trunk, Sides[LOD], Rings[LOD], FLinearColor(0.93f, 0.89f, 0.83f), Tile, false);

		// The root mat: dozens of thin roots fanning out of the bole into the ground.
		const int32 Roots = LOD == 0 ? 30 : (LOD == 1 ? 12 : 0);
		for (int32 Root = 0; Root < Roots; ++Root)
		{
			const float Yaw = Root * GoldenAngle + Random.FRandRange(-0.2f, 0.2f);
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const FVector3f Start = Out * 26.f + FVector3f(0.f, 0.f, Random.FRandRange(4.f, 30.f));
			const FVector3f End = Out * Random.FRandRange(46.f, 72.f) - FVector3f(0.f, 0.f, 12.f);
			const float Radius = Random.FRandRange(1.8f, 3.f);
			FStem Stem = MakeStem(Start, (Out + FVector3f(0.f, 0.f, -0.4f)).GetSafeNormal(), End, (Out * 0.4f - FVector3f::UpVector).GetSafeNormal(), Radius, Radius * 0.7f, 0.06f, Random, 3);
			Stem.bBuried = true;
			Stem.bGrounded = true;
			AddStemMesh(Mesh, Stem, LOD == 0 ? 4 : 3, 2, FLinearColor(0.8f, 0.6f, 0.45f), Tile, false);
		}
	}

	/**
	 * A coconut palm: the trunk above; a full crown of fronds in a spiral, the young ones held up, the old ones arching
	 * over and drooping, each a rib with its leaflets either side in a V that deepens toward the tip; two dead fronds
	 * hanging brown against the trunk; frond bases wrapped round the crown; bunches of coconuts on their stalks under
	 * it. The tall one is straighter, with fewer fronds.
	 */
	void BuildPalm(FIronveilMeshBuilder& Mesh, const FBox2f& Frond, const FVector2f& NutUV, float Tile, bool bTall, int32 LOD)
	{
		FRandomStream Random(bTall ? 86 : 85);
		const float Height = bTall ? 1480.f : 1200.f;
		const float Curve = bTall ? 100.f : 210.f;
		const FVector3f Top(Curve, Random.FRandRange(-25.f, 25.f), Height);
		// The fronds' random sequence as it was when the trunk was grown from this stream (one draw), so they are unchanged.
		Random.FRandRange(0.f, 2.f * PI);
		AddPalmTrunk(Mesh, Top, Curve, bTall, Tile, LOD);

		const FVector3f Crown = Top + FVector3f(0.f, 0.f, 10.f);
		const int32 Green = bTall ? 22 : 26;
		constexpr int32 Dead = 2;
		const int32 Steps = LOD == 0 ? 9 : (LOD == 1 ? 5 : (LOD == 2 ? 3 : 2));
		const float Start = Random.FRandRange(0.f, 2.f * PI);
		const FVector3f LightCenter = Crown - FVector3f(0.f, 0.f, 150.f);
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
			const float Elevation = FMath::DegreesToRadians(bDead ? FrondRandom.FRandRange(-78.f, -62.f) : FMath::Lerp(64.f, -24.f, Age) + FrondRandom.FRandRange(-7.f, 7.f));
			const float Length = (bDead ? 420.f : FMath::Lerp(440.f, 620.f, FMath::Min(Age * 1.5f, 1.f))) * FrondRandom.FRandRange(0.92f, 1.06f);
			const float Droop = bDead ? 0.15f : FMath::Lerp(0.3f, 0.95f, Age);
			const FVector3f Direction = Out * FMath::Cos(Elevation) + FVector3f::UpVector * FMath::Sin(Elevation);
			const float HalfWidth = bDead ? 60.f : FMath::Lerp(125.f, 160.f, Age);
			const FVector3f Root = Crown + Out * 14.f;
			int32 Previous[3] = { INDEX_NONE, INDEX_NONE, INDEX_NONE };
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				const float T = static_cast<float>(Step) / Steps;
				const FVector3f Rib = Root + Direction * Length * T - FVector3f(0.f, 0.f, Droop * Length * T * T * 0.55f);
				const float Fold = FMath::DegreesToRadians(bDead ? 72.f : FMath::Lerp(14.f, 42.f, T));
				const float Width = HalfWidth * FMath::Min(T * 3.5f + 0.12f, 1.f) * (1.f - 0.35f * T * T);
				const FVector3f Left = Rib - Across * Width * FMath::Cos(Fold) - FVector3f(0.f, 0.f, Width * FMath::Sin(Fold));
				const FVector3f Right = Rib + Across * Width * FMath::Cos(Fold) - FVector3f(0.f, 0.f, Width * FMath::Sin(Fold));
				const float U = FMath::Lerp(Frond.Min.X, Frond.Max.X, T);
				const float Shade = FMath::Lerp(0.74f, 1.f, FMath::Clamp(0.45f + 0.4f * T + 0.3f * (1.f - Age), 0.f, 1.f));
				const FLinearColor Color = bDead ? FLinearColor(0.95f * Shade, 0.66f * Shade, 0.34f * Shade) : FLinearColor(0.97f * Shade, 0.97f * Shade, 0.9f * Shade);
				const float Wind = bDead ? 0.3f + 0.3f * T : 0.35f + 0.65f * T;
				auto Normal = [&](const FVector3f& P) { return FMath::Lerp(FVector3f::UpVector, (P - LightCenter).GetSafeNormal(), 0.55f).GetSafeNormal(); };
				int32 Row[3];
				Row[0] = Mesh.AddVertex(Left, Normal(Left), WithWind(Color, Wind), FVector2f(U, Frond.Min.Y));
				Row[1] = Mesh.AddVertex(Rib, Normal(Rib), WithWind(Color, Wind), FVector2f(U, (Frond.Min.Y + Frond.Max.Y) * 0.5f));
				Row[2] = Mesh.AddVertex(Right, Normal(Right), WithWind(Color, Wind), FVector2f(U, Frond.Max.Y));
				if (Step > 0)
				{
					Mesh.AddQuad(LeafSection, Previous[0], Row[0], Row[1], Previous[1], FVector3f::UpVector);
					Mesh.AddQuad(LeafSection, Previous[1], Row[1], Row[2], Previous[2], FVector3f::UpVector);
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
			const float Height = (bYoung ? Random.FRandRange(380.f, 560.f) : Random.FRandRange(950.f, 1200.f)) * FMath::Lerp(1.05f, 0.86f, Ring);
			const float Lean = FMath::DegreesToRadians(FMath::Lerp(3.f, 17.f, Ring) + Random.FRandRange(-3.f, 3.f));
			// The outer culms bow out and their tips hang past level: a fountain, not a bundle of sticks. The bend runs
			// over the culm's upper part, where its leaves hang along it.
			const float Arch = FMath::DegreesToRadians(bYoung ? 4.f : FMath::Lerp(45.f, 92.f, Ring) + Random.FRandRange(-6.f, 6.f));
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

	// -------------------------------------------------------------------------------------------------------------------
	// The species, each after the real tree.

	/**
	 * Mango (aam): a short, stout trunk of dark, scaly bark forking low into a few big limbs that climb steeply, then
	 * spread into a dense, dark, evenly domed crown about as broad as it is tall, its leaves crowded in whorls at the
	 * ends of the shoots; a flush of copper-red young leaves here and there.
	 */
	FSpecies Mango(float Size, int32 Seed)
	{
		FSpecies Species;
		Species.Seed = Seed;
		Species.TrunkHeight = 270.f * Size;
		Species.TrunkRadius = 36.f * Size;
		Species.TrunkTip = 0.8f;
		Species.Lean = 0.05f;
		Species.Sinuous = 0.05f;
		Species.Flare = 0.4f;
		Species.FlareLobes = 5;
		Species.FlareHeight = 90.f * Size;
		Species.Bumpy = 0.07f;
		Species.Envelope.Bottom = 290.f * Size;
		Species.Envelope.Top = 1120.f * Size;
		Species.Envelope.Radius = 610.f * Size;
		Species.Envelope.WidestAt = 0.42f;
		Species.Envelope.Lower = 0.32f;
		Species.Envelope.Upper = 0.6f;
		// An even dome: deep lumps would dent it into lobes from some sides.
		Species.Envelope.Lumps = 0.06f;
		Species.Envelope.Phase = Seed * 1.3f;
		// Some limbs climb nearly straight up the middle, so the dome is whole from every side; a young tree's few limbs,
		// pushed out as far as a grown one's, would leave its middle open.
		const float LimbOut = Size > 0.9f ? 0.4f : 0.2f;
		// The leader and, round it, five spreading limbs on a grown tree, four on a young one.
		const int32 Limbs = Size > 0.9f ? 6 : 5;
		Species.Levels = {
			Branching(Limbs, { 0.78f, 1.f }, { 10.f, 42.f }, { 0.6f, 0.78f }, 4.f, 0.74f, 0.45f, 0.2f, LimbOut, 0.f, 0.08f),
			Branching(4, { 0.3f, 1.f }, { 28.f, 52.f }, { 0.7f, 0.92f }, 0.75f, 0.58f, 0.4f, 0.2f, 0.45f, 0.05f, 0.1f),
			Branching(5, { 0.35f, 1.f }, { 25.f, 55.f }, { 0.8f, 1.f }, 0.6f, 0.55f, 0.35f, 0.25f, 0.3f, 0.f, 0.12f) };
		Species.Levels[0].bLeader = true;
		FFoliage& Leaves = Species.Leaves;
		Leaves.Sheet = ESheet::Mango;
		Leaves.Sprays = { 0, 0, 1, 2, 3, 2, 3, 2, 3, 2, 3 };
		Leaves.CardSize = FVector2f(96.f, 126.f) * FMath::Sqrt(Size);
		// Dense and dark: no sky through a mango's dome.
		Leaves.Spacing = 30.f * FMath::Sqrt(Size);
		Leaves.FromLevel = 2;
		Leaves.FromT = 0.45f;
		Leaves.DeeperFromT = 0.25f;
		Leaves.UpBias = 0.45f;
		Leaves.InnerBare = 0.1f;
		Leaves.MaxCards = Size > 0.9f ? 900 : 640;
		Leaves.Tint = FLinearColor(0.92f, 0.96f, 0.9f);
		Leaves.InnerShade = 0.66f;
		Species.Bark = EBark::Mango;
		Species.BarkTint = FLinearColor(0.96f, 0.93f, 0.9f);
		Species.bMoss = true;
		return Species;
	}

	/**
	 * Rain tree (shirish): a massive, flared trunk forking at about 4 m into great limbs that spread out nearly level and
	 * turn up at their ends, under a vast umbrella of fine, feathery leaves, domed on top and flat beneath, wider than
	 * the tree is tall; the crown starts high (about 6.5 m), so the ground under it can be seen and fought across.
	 */
	FSpecies Rain(float Size, int32 Seed)
	{
		FSpecies Species;
		Species.Seed = Seed;
		Species.TrunkHeight = 430.f * Size;
		Species.TrunkRadius = 56.f * Size;
		Species.TrunkTip = 0.72f;
		Species.Lean = 0.03f;
		Species.Sinuous = 0.04f;
		Species.Flare = 0.55f;
		Species.FlareLobes = 6;
		Species.FlareHeight = 150.f * Size;
		Species.Bumpy = 0.06f;
		Species.Envelope.Bottom = 600.f * Size;
		Species.Envelope.Top = 1380.f * Size;
		Species.Envelope.Radius = 880.f * Size;
		Species.Envelope.WidestAt = 0.32f;
		Species.Envelope.Lower = 0.18f;
		Species.Envelope.Upper = 0.42f;
		Species.Envelope.Lumps = 0.15f;
		Species.Envelope.Phase = Seed * 1.7f;
		Species.Levels = {
			Branching(5, { 0.82f, 1.f }, { 55.f, 72.f }, { 0.55f, 0.72f }, 3.5f, 0.66f, 0.45f, 0.35f, 0.9f, 0.3f, 0.06f),
			Branching(6, { 0.3f, 1.f }, { 25.f, 48.f }, { 0.7f, 0.92f }, 0.85f, 0.6f, 0.42f, 0.25f, 0.5f, 0.15f, 0.08f),
			Branching(6, { 0.3f, 1.f }, { 25.f, 55.f }, { 0.8f, 1.f }, 0.65f, 0.5f, 0.35f, 0.35f, 0.3f, 0.1f, 0.1f) };
		FFoliage& Leaves = Species.Leaves;
		Leaves.Sheet = ESheet::Rain;
		Leaves.Sprays = { 0, 0, 2, 2, 2, 2, 3, 2, 2, 2, 1, 3 };
		Leaves.CardSize = FVector2f(150.f, 190.f) * FMath::Sqrt(Size);
		Leaves.Spacing = 64.f * FMath::Sqrt(Size);
		Leaves.FromLevel = 1;
		Leaves.FromT = 0.55f;
		Leaves.DeeperFromT = 0.2f;
		Leaves.UpBias = 0.6f;
		Leaves.InnerBare = 0.3f;
		Leaves.MaxCards = Size > 0.9f ? 900 : 650;
		Leaves.Tint = FLinearColor(0.93f, 0.96f, 0.9f);
		Leaves.InnerShade = 0.68f;
		Species.Bark = EBark::Rain;
		Species.BarkTint = FLinearColor(0.96f, 0.94f, 0.9f);
		Species.bMoss = true;
		return Species;
	}

	/**
	 * Banyan (bot): the bazaar's great tree. Three stems fused into one massive, sinewy trunk of smooth pale bark, great
	 * limbs spreading out nearly level, held up by pillar roots grown down from them into the ground, curtains of thin
	 * aerial roots hanging from them; a broad, dense dome of big, dark, leathery leaves with red figs among them.
	 */
	FSpecies Banyan()
	{
		FSpecies Species;
		Species.Seed = 77;
		Species.Stems = 3;
		Species.StemSpread = 7.f;
		Species.TrunkHeight = 380.f;
		Species.TrunkRadius = 48.f;
		Species.TrunkTip = 0.78f;
		Species.Lean = 0.02f;
		Species.Sinuous = 0.04f;
		Species.Flare = 0.6f;
		Species.FlareLobes = 7;
		Species.FlareHeight = 140.f;
		Species.Bumpy = 0.1f;
		Species.Envelope.Bottom = 520.f;
		Species.Envelope.Top = 1350.f;
		Species.Envelope.Radius = 1050.f;
		Species.Envelope.WidestAt = 0.3f;
		Species.Envelope.Lower = 0.2f;
		Species.Envelope.Upper = 0.5f;
		Species.Envelope.Lumps = 0.15f;
		Species.Envelope.Phase = 2.2f;
		// Four limbs, some climbing through the middle, so the dome is whole and thickest over the trunk.
		Species.Levels = {
			Branching(4, { 0.75f, 1.f }, { 20.f, 75.f }, { 0.6f, 0.8f }, 3.5f, 0.6f, 0.42f, 0.15f, 0.5f, 0.5f, 0.07f),
			Branching(5, { 0.25f, 1.f }, { 25.f, 50.f }, { 0.7f, 0.9f }, 0.6f, 0.55f, 0.4f, 0.3f, 0.5f, 0.15f, 0.09f),
			Branching(5, { 0.3f, 1.f }, { 25.f, 55.f }, { 0.8f, 1.f }, 0.5f, 0.5f, 0.35f, 0.3f, 0.3f, 0.f, 0.1f) };
		FFoliage& Leaves = Species.Leaves;
		Leaves.Sheet = ESheet::Banyan;
		Leaves.Sprays = { 0, 0, 1, 2, 3, 2, 3, 2, 3, 2, 3 };
		Leaves.CardSize = FVector2f(125.f, 155.f);
		Leaves.Spacing = 48.f;
		Leaves.FromLevel = 1;
		Leaves.FromT = 0.5f;
		Leaves.DeeperFromT = 0.2f;
		Leaves.UpBias = 0.45f;
		Leaves.InnerBare = 0.05f;
		Leaves.MaxCards = 1100;
		Leaves.Tint = FLinearColor(0.92f, 0.95f, 0.9f);
		Leaves.InnerShade = 0.64f;
		Species.Bark = EBark::Banyan;
		// Darker than the painting, so the sun does not wash the pale bark out to white.
		Species.BarkTint = FLinearColor(0.72f, 0.7f, 0.66f);
		Species.bMoss = true;
		Species.HangingRoots = 16;
		Species.PillarRoots = 4;
		return Species;
	}

	/**
	 * Casuarina (jhau): a straight trunk to the very top, short branches all the way up, wide low down and short near the
	 * top, from which hang soft tassels of fine jointed needles: a tall, airy, grey-green cone that sighs in the sea wind.
	 */
	FSpecies Casuarina()
	{
		FSpecies Species;
		Species.Seed = 25;
		Species.bExcurrent = true;
		Species.TrunkHeight = 1750.f;
		Species.TrunkRadius = 30.f;
		Species.TrunkTip = 0.12f;
		Species.Lean = 0.03f;
		Species.Sinuous = 0.03f;
		Species.Flare = 0.3f;
		Species.FlareLobes = 5;
		Species.FlareHeight = 90.f;
		Species.Bumpy = 0.05f;
		Species.Envelope.Bottom = 380.f;
		Species.Envelope.Top = 1850.f;
		Species.Envelope.Radius = 380.f;
		Species.Envelope.WidestAt = 0.25f;
		Species.Envelope.Lower = 0.5f;
		Species.Envelope.Upper = 1.f;
		Species.Envelope.Lumps = 0.16f;
		Species.Envelope.Phase = 1.9f;
		Species.Levels = {
			Branching(40, { 0.18f, 0.97f }, { 50.f, 75.f }, { 0.75f, 0.95f }, 0.24f, 0.28f, 0.35f, 0.15f, 0.25f, 0.4f, 0.12f),
			Branching(8, { 0.2f, 1.f }, { 25.f, 50.f }, { 0.8f, 1.f }, 0.5f, 0.6f, 0.4f, -0.15f, 0.3f, 0.3f, 0.12f) };
		FFoliage& Leaves = Species.Leaves;
		Leaves.Sheet = ESheet::Casuarina;
		Leaves.Sprays = { 0, 1, 2, 3, 2, 3, 2, 3 };
		Leaves.CardSize = FVector2f(80.f, 108.f);
		Leaves.Spacing = 26.f;
		Leaves.FromLevel = 1;
		Leaves.FromT = 0.3f;
		Leaves.DeeperFromT = 0.1f;
		Leaves.bHanging = true;
		// Half reach out and down from the twigs, so from under the tree each branch shows a ring of needles fanning out,
		// not only hanging panes seen edge on.
		Leaves.HangShare = 0.5f;
		Leaves.HangOut = 0.7f;
		Leaves.ReachRoll = 0.6f;
		Leaves.InnerBare = 0.25f;
		Leaves.MaxCards = 1000;
		Leaves.Tint = FLinearColor(0.97f, 0.98f, 0.97f);
		Leaves.Jitter = FLinearColor(0.05f, 0.06f, 0.05f);
		Leaves.InnerShade = 0.74f;
		Leaves.VolumeNormals = 0.5f;
		Species.Bark = EBark::Casuarina;
		Species.BarkTint = FLinearColor(0.78f, 0.74f, 0.7f);
		return Species;
	}

	/**
	 * Mast tree (debdaru): a straight, slender leader to a pointed top, short branches drooping from it all the way down,
	 * hung with long, narrow, wavy-edged leaves: a tall, narrow column of dark glossy green, the roadside and courtyard
	 * tree of Bengal.
	 */
	FSpecies Debdaru(float Size, int32 Seed)
	{
		FSpecies Species;
		Species.Seed = Seed;
		Species.bExcurrent = true;
		Species.TrunkHeight = 1300.f * Size;
		Species.TrunkRadius = 22.f * Size;
		Species.TrunkTip = 0.1f;
		Species.Lean = 0.015f;
		Species.Sinuous = 0.02f;
		Species.Flare = 0.25f;
		Species.FlareLobes = 4;
		Species.FlareHeight = 60.f;
		Species.Bumpy = 0.03f;
		Species.Envelope.Bottom = 190.f * Size;
		Species.Envelope.Top = 1380.f * Size;
		Species.Envelope.Radius = 240.f * Size;
		Species.Envelope.WidestAt = 0.25f;
		Species.Envelope.Lower = 0.6f;
		Species.Envelope.Upper = 0.85f;
		Species.Envelope.Lumps = 0.06f;
		Species.Envelope.Phase = Seed * 0.9f;
		Species.Levels = { Branching(Size > 0.9f ? 80 : 60, { 0.12f, 0.98f }, { 70.f, 95.f }, { 0.8f, 1.f }, 0.15f, 0.25f, 0.35f, -0.4f, 0.4f, 0.2f, 0.1f) };
		FFoliage& Leaves = Species.Leaves;
		Leaves.Sheet = ESheet::Debdaru;
		Leaves.Sprays = { 0, 1, 2, 3, 2, 3, 2, 3 };
		Leaves.CardSize = FVector2f(80.f, 104.f) * FMath::Sqrt(Size);
		Leaves.Spacing = 18.f;
		Leaves.FromLevel = 0;
		Leaves.FromT = 0.12f;
		Leaves.DeeperFromT = 0.1f;
		Leaves.bHanging = true;
		Leaves.HangShare = 0.85f;
		Leaves.InnerBare = 0.f;
		Leaves.MaxCards = Size > 0.9f ? 720 : 500;
		Leaves.Tint = FLinearColor(0.93f, 0.97f, 0.92f);
		Leaves.InnerShade = 0.76f;
		Leaves.VolumeNormals = 0.45f;
		Species.Bark = EBark::Debdaru;
		Species.BarkTint = FLinearColor(0.95f, 0.95f, 0.93f);
		return Species;
	}

	/**
	 * Ixora (rangan): a dense, rounded garden shrub about 1.1 m high, many thin stems from the ground under glossy
	 * leaves in pairs, scarlet flower heads at the shoot tips. Shrubs never sway (no wind weight anywhere), so they stand
	 * still however a player moves round or through them.
	 */
	FSpecies Ixora()
	{
		FSpecies Species;
		Species.Seed = 52;
		Species.Stems = 16;
		Species.StemSpread = 30.f;
		Species.TrunkHeight = 30.f;
		Species.TrunkRadius = 2.2f;
		Species.TrunkTip = 0.6f;
		Species.Lean = 0.f;
		Species.Sinuous = 0.08f;
		Species.Flare = 0.f;
		Species.Envelope.Bottom = 8.f;
		Species.Envelope.Top = 118.f;
		Species.Envelope.Radius = 72.f;
		Species.Envelope.Squash = 0.9f;
		Species.Envelope.WidestAt = 0.5f;
		Species.Envelope.Lower = 0.4f;
		Species.Envelope.Upper = 0.55f;
		Species.Envelope.Lumps = 0.15f;
		Species.Envelope.Phase = 1.1f;
		Species.Levels = {
			Branching(4, { 0.4f, 1.f }, { 20.f, 50.f }, { 0.75f, 0.95f }, 3.f, 0.75f, 0.5f, 0.2f, 0.25f, 0.f, 0.1f),
			Branching(3, { 0.4f, 1.f }, { 20.f, 45.f }, { 0.85f, 1.f }, 0.7f, 0.7f, 0.45f, 0.2f, 0.4f, 0.f, 0.12f) };
		FFoliage& Leaves = Species.Leaves;
		Leaves.Sheet = ESheet::Shrub;
		Leaves.Sprays = { 0, 2, 2 };
		Leaves.CardSize = FVector2f(32.f, 42.f);
		Leaves.Spacing = 10.f;
		Leaves.FromLevel = 0;
		Leaves.FromT = 0.1f;
		Leaves.DeeperFromT = 0.15f;
		Leaves.UpBias = 0.35f;
		Leaves.Facing = FVector2f(0.45f, 1.f);
		Leaves.MaxCards = 380;
		Leaves.Tint = FLinearColor(0.93f, 0.96f, 0.92f);
		Leaves.InnerShade = 0.7f;
		Species.Wind = 0.f;
		Species.Bark = EBark::Debdaru;
		Species.BarkTint = FLinearColor(0.62f, 0.56f, 0.5f);
		return Species;
	}

	/**
	 * Wild morning glory (dhol kolmi): the shrub of every ditch and pond bank, a wide clump of tall, leaning stems to
	 * about 2 m, heart-shaped leaves along their upper parts and pale pink trumpet flowers at their tips.
	 */
	FSpecies Kolmi()
	{
		FSpecies Species;
		Species.Seed = 53;
		Species.Stems = 12;
		Species.StemSpread = 24.f;
		Species.TrunkHeight = 165.f;
		Species.TrunkRadius = 1.5f;
		Species.TrunkTip = 0.5f;
		Species.Lean = 0.1f;
		Species.Sinuous = 0.06f;
		Species.Flare = 0.f;
		Species.bExcurrent = true;
		Species.Envelope.Bottom = 0.f;
		Species.Envelope.Top = 215.f;
		Species.Envelope.Radius = 120.f;
		Species.Envelope.Squash = 0.82f;
		Species.Envelope.WidestAt = 0.62f;
		Species.Envelope.Lower = 0.6f;
		Species.Envelope.Upper = 0.5f;
		Species.Envelope.Lumps = 0.22f;
		Species.Envelope.Phase = 2.4f;
		Species.Levels = { Branching(2, { 0.45f, 0.9f }, { 25.f, 45.f }, { 0.8f, 1.f }, 0.35f, 0.75f, 0.5f, 0.2f, 0.4f, 0.f, 0.1f) };
		FFoliage& Leaves = Species.Leaves;
		Leaves.Sheet = ESheet::Shrub;
		Leaves.Sprays = { 1, 3, 3 };
		Leaves.CardSize = FVector2f(46.f, 58.f);
		Leaves.Spacing = 22.f;
		Leaves.FromLevel = 0;
		Leaves.FromT = 0.4f;
		Leaves.DeeperFromT = 0.1f;
		Leaves.UpBias = 0.4f;
		Leaves.MaxCards = 200;
		Leaves.Tint = FLinearColor(0.95f, 0.97f, 0.93f);
		Leaves.InnerShade = 0.72f;
		Species.Wind = 0.f;
		Species.Bark = EBark::Debdaru;
		Species.BarkTint = FLinearColor(0.72f, 0.86f, 0.56f);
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
			// The casuarina's needles fade out edge on (M_BD_Leaves' EdgeFade); every broad leaf keeps its shape.
			const bool bNeedles = static_cast<ESheet>(Index) == ESheet::Casuarina;
			LeafMaterials[Index] = MakeInstance(LeafParent, FString::Printf(TEXT("MI_BD_Leaves_%s"), Textures::SheetName(static_cast<ESheet>(Index))), { { TEXT("Leaves"), Sheets[Index].Texture } },
				{ { TEXT("EdgeFade"), bNeedles ? 1.f : 0.f } });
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

		auto Save = [&](EMapMesh Kind, const TCHAR* Name, EBark Bark, ESheet Sheet, TFunctionRef<void(FIronveilMeshBuilder&, int32)> BuildIt, const FIronveilMeshCollisionShapes& Shapes,
			const TArray<float>& ScreenSizes)
		{
			TArray<FIronveilMeshBuilder> LODs;
			TArray<const FIronveilMeshBuilder*> Pointers;
			LODs.Reserve(ScreenSizes.Num());
			for (int32 LOD = 0; LOD < ScreenSizes.Num(); ++LOD)
			{
				BuildIt(LODs.Emplace_GetRef(2), LOD);
			}
			for (const FIronveilMeshBuilder& LOD : LODs)
			{
				Pointers.Add(&LOD);
			}
			const EIronveilMeshCollision Collision = (Shapes.Boxes.Num() + Shapes.Capsules.Num()) > 0 ? EIronveilMeshCollision::Simple : EIronveilMeshCollision::None;
			UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / Name, Pointers, ScreenSizes,
				{ BarkMaterials[static_cast<int32>(Bark)], LeafMaterials[static_cast<int32>(Sheet)] }, Collision, Shapes);
			Out.Meshes[static_cast<int32>(Kind)] = Mesh;
			// One line per plant for the vegetation review: triangles per LOD, its height and how far its crown reaches.
			const FBox3f Bounds = LODs[0].GetBounds();
			const float Reach = FMath::Max(FMath::Max(-Bounds.Min.X, Bounds.Max.X), FMath::Max(-Bounds.Min.Y, Bounds.Max.Y));
			UE_LOG(LogIronveilContent, Display, TEXT("Vegetation|%s|%d|%d|%d|%d|height %.0f cm|reach %.0f cm|collision %d"), Name, LODs[0].NumTriangles(),
				LODs.Num() > 1 ? LODs[1].NumTriangles() : 0, LODs.Num() > 2 ? LODs[2].NumTriangles() : 0, LODs.Num() > 3 ? LODs[3].NumTriangles() : 0, Bounds.Max.Z, Reach,
				Shapes.Capsules.Num() + Shapes.Boxes.Num());
			bOk &= Mesh != nullptr;
		};
		auto Tree = [&](EMapMesh Kind, const TCHAR* Name, const FSpecies& Species, FIronveilMeshCollisionShapes Shapes, const TArray<float>& ScreenSizes)
		{
			const FSheet& Sheet = Sheets[static_cast<int32>(Species.Leaves.Sheet)];
			const FPlan Plan = PlanTree(Species, Sheet);
			for (const FVector4f& Pillar : Plan.Tree.Pillars)
			{
				Shapes.Capsules.Add({ FVector3f(Pillar.X, Pillar.Y, Pillar.Z * 0.5f), Pillar.W, FMath::Max(Pillar.Z - Pillar.W * 2.f, 0.f) });
			}
			const float Tile = Barks[static_cast<int32>(Species.Bark)].TileCm;
			Save(Kind, Name, Species.Bark, Species.Leaves.Sheet, [&Plan, &Sheet, Tile](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildPlan(Mesh, Plan, Sheet, Tile, LOD); }, Shapes,
				ScreenSizes);
		};
		// The fourth, for trees far off: a tenth of the cards, grown, on the trunk alone.
		const TArray<float> TreeLODs = { 1.f, 0.35f, 0.12f, 0.04f };
		// Shrubs keep their full build until they are small on screen, so they never change shape near a player.
		const TArray<float> ShrubLODs = { 1.f, 0.05f, 0.02f };

		// The broadleaves, each grown and young, so neighbours differ in size and shape.
		Tree(EMapMesh::TreeBroad, TEXT("SM_BD_Mango"), Mango(1.f, 11), TrunkShape(38.f, 320.f), TreeLODs);
		Tree(EMapMesh::TreeBroad2, TEXT("SM_BD_MangoYoung"), Mango(0.72f, 14), TrunkShape(28.f, 240.f), TreeLODs);
		Tree(EMapMesh::TreeRain, TEXT("SM_BD_RainTree"), Rain(1.f, 2), TrunkShape(60.f, 480.f), TreeLODs);
		Tree(EMapMesh::TreeRain2, TEXT("SM_BD_RainTreeYoung"), Rain(0.78f, 6), TrunkShape(46.f, 380.f), TreeLODs);
		Tree(EMapMesh::Banyan, TEXT("SM_BD_Banyan"), Banyan(), TrunkShape(95.f, 450.f), TreeLODs);
		// The trees with a leader.
		Tree(EMapMesh::Pine, TEXT("SM_BD_Casuarina"), Casuarina(), TrunkShape(32.f, 900.f), TreeLODs);
		Tree(EMapMesh::TreeBroad3, TEXT("SM_BD_Debdaru"), Debdaru(1.f, 31), TrunkShape(24.f, 700.f), TreeLODs);
		Tree(EMapMesh::TreeColumn2, TEXT("SM_BD_DebdaruYoung"), Debdaru(0.72f, 34), TrunkShape(18.f, 500.f), TreeLODs);
		// The shrubs.
		Tree(EMapMesh::Bush, TEXT("SM_BD_Ixora"), Ixora(), {}, ShrubLODs);
		Tree(EMapMesh::Bush2, TEXT("SM_BD_Kolmi"), Kolmi(), {}, ShrubLODs);

		// The coconut palms, the bamboo and the banana, each grown its own way.
		const float PalmTile = Barks[static_cast<int32>(EBark::Palm)].TileCm;
		const FBox2f Frond = PalmSheet.Strips[0];
		// The coconuts' colour: a spot on the frond's rib, a third of the way along.
		const FVector2f RibUV(FMath::Lerp(Frond.Min.X, Frond.Max.X, 0.3f), (Frond.Min.Y + Frond.Max.Y) * 0.5f);
		Save(EMapMesh::Palm, TEXT("SM_BD_Palm"), EBark::Palm, ESheet::Palm, [&](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildPalm(Mesh, Frond, RibUV, PalmTile, false, LOD); },
			TrunkShape(28.f, 600.f), TreeLODs);
		Save(EMapMesh::Palm2, TEXT("SM_BD_Palm2"), EBark::Palm, ESheet::Palm, [&](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildPalm(Mesh, Frond, RibUV, PalmTile, true, LOD); },
			TrunkShape(28.f, 750.f), TreeLODs);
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

		// The kinds the map no longer plants share designed meshes (FIronveilMapKit::ApprovedPlant), so nothing that
		// still names one draws nothing.
		const TPair<EMapMesh, EMapMesh> Aliases[] = { { EMapMesh::Cherry, EMapMesh::TreeRain }, { EMapMesh::Maple, EMapMesh::TreeBroad }, { EMapMesh::Mangrove, EMapMesh::Palm } };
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
	case EMapMesh::TreeBroad:
	case EMapMesh::Maple: return 6.7;
	case EMapMesh::TreeBroad2: return 5.3;
	case EMapMesh::TreeBroad3: return 2.7;
	case EMapMesh::TreeColumn2: return 1.9;
	case EMapMesh::TreeRain:
	case EMapMesh::Cherry: return 10.5;
	case EMapMesh::TreeRain2: return 8.3;
	case EMapMesh::Banyan: return 11.3;
	case EMapMesh::Pine: return 5.0;
	case EMapMesh::Palm:
	case EMapMesh::Palm2:
	case EMapMesh::Mangrove: return 5.2;
	case EMapMesh::Bamboo: return 6.9;
	case EMapMesh::Banana: return 2.6;
	case EMapMesh::Bush2: return 1.5;
	default: return 1.0;
	}
}

#include "IronveilMapFoliage.h"

#include "Algo/Sort.h"
#include "Async/ParallelFor.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "ImageUtils.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "World/IronveilGroundCover.h"

namespace
{
	FLinearColor Scaled(const FLinearColor& Color, float Factor)
	{
		return FLinearColor(Color.R * Factor, Color.G * Factor, Color.B * Factor, Color.A);
	}

	using FPlantPin = FIronveilMaterialPin;

	/**
	 * M_BD_Grass: the clump's vertex colours (alpha is height up the blade), dried toward straw in patches across the
	 * map, swaying, and shrunk into its own root as it nears the edge of the ring round the player
	 * (AIronveilGroundCover sets Focus, FadeStart and FadeEnd), so the ring's edge is a smooth band, never a line.
	 */
	UMaterial* MakeGrassMaterial(UTexture2D* Macro)
	{
		UMaterial* Material = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_Grass"));
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		Material->TwoSided = true;
		FIronveilMaterialGraph Graph(*Material);
		const FPlantPin Vertex = Graph.VertexColor();
		const FPlantPin Up = { Vertex.Expression, 4 };
		const FPlantPin World = Graph.WorldPosition();
		const FPlantPin DryValue = { Graph.Texture(Macro, Graph.Div(Graph.Mask(World, true, true), Graph.Scalar(5200.f))).Expression, 1 };
		const FPlantPin Dry = Graph.Mul(Graph.Saturate(Graph.Mul(Graph.Sub(DryValue, Graph.Scalar(0.5f)), Graph.Scalar(3.5f))), Graph.Scalar(0.75f));
		const FPlantPin Straw = Graph.Lerp(Graph.Color(FLinearColor::White), Graph.Color(FLinearColor(1.5f, 1.22f, 0.55f)), Dry);
		const FPlantPin Color = Graph.Mul(Graph.Mul(Graph.Power({ Vertex.Expression, 0 }, 2.2f), Straw), Graph.MacroVariation(Macro, 0.1f));
		Graph.Output(Color, MP_BaseColor);
		Graph.Output(Graph.BothSidesNormal(), MP_Normal);
		Graph.Output(Graph.Scalar(0.78f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.28f), MP_Specular);

		// Each clump shrinks into its root (the instance's origin, a few centimetres under the ground) by its distance from
		// Focus, the player the camera follows: full size inside FadeStart, gone at FadeEnd, smoothly between. A tile loaded
		// in sight (a respawn, a teleport) grows in over half a second from the time in custom data 0 plus 1 (0, never set,
		// means grown, so clumps placed in a level never fade). At size 0 every vertex sits on the root and nothing is
		// drawn, whatever the clump's scale or lean. The defaults keep a clump full size anywhere.
		const FPlantPin Root = Graph.ObjectPosition();
		const FPlantPin Focus = Graph.Mask(Graph.ColorParameter(TEXT("Focus"), FLinearColor::Black), true, true, true);
		const FPlantPin FadeStart = Graph.ScalarParameter(TEXT("FadeStart"), 1.0e7f);
		const FPlantPin FadeEnd = Graph.ScalarParameter(TEXT("FadeEnd"), 1.1e7f);
		const FPlantPin Near = Graph.Saturate(Graph.Div(Graph.Sub(FadeEnd, Graph.Distance(Focus, Root)), Graph.Sub(FadeEnd, FadeStart)));
		const FPlantPin Smooth = Graph.Mul(Graph.Mul(Near, Near), Graph.Sub(Graph.Scalar(3.f), Graph.Mul(Near, Graph.Scalar(2.f))));
		const FPlantPin Since = Graph.CustomData(TEXT("GrowingSince"), 0);
		const FPlantPin Growing = Graph.Saturate(Graph.Mul(Graph.Add(Graph.Sub(Graph.Time(), Since), Graph.Scalar(1.f)), Graph.Scalar(2.f)));
		const FPlantPin Grown = Graph.Lerp(Graph.Scalar(1.f), Growing, Graph.Step(Graph.Scalar(0.5f), Since));
		const FPlantPin Size = Graph.Mul(Smooth, Grown);
		const FPlantPin Sway = Graph.Wind(Graph.Mul(Up, Up), 9.f, 1.9f, 3.f);
		const FPlantPin Shrink = Graph.Mul(Graph.Sub(Root, World), Graph.OneMinus(Size));
		Graph.Output(Graph.Add(Graph.Mul(Sway, Size), Shrink), MP_WorldPositionOffset);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	UMaterialInterface* MakeGrassInstance(UMaterial* Parent, const TCHAR* Name)
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package || !Parent)
		{
			return nullptr;
		}
		UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, Name, RF_Public | RF_Standalone);
		Instance->SetParentEditorOnly(Parent);
		Instance->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Instance) ? Instance : nullptr;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Ground cover clumps: blades of geometry (opaque, so no overdraw from cut-out cards), vertex colour from root to tip.
	// One level of detail each: a farther, lighter clump with fewer blades would visibly thin the grass in patches as
	// the player moves, and the clumps shrink away into the ground before they are small enough to need one.

	/** One blade from Base, leaning along Bend as it rises; Segments quads tapering to a point. */
	void AddBlade(FIronveilMeshBuilder& Mesh, const FVector3f& Base, float Yaw, float Height, float Width, float Bend, int32 Segments,
		const FLinearColor& Root, const FLinearColor& Tip)
	{
		const FVector3f Facing(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
		const FVector3f Across(-Facing.Y, Facing.X, 0.f);
		// Lit mostly as if facing the sky, so blades read the same from either side.
		const FVector3f Normal = (FVector3f::UpVector * 0.75f + Facing * 0.25f).GetSafeNormal();
		int32 PreviousLeft = INDEX_NONE;
		int32 PreviousRight = INDEX_NONE;
		for (int32 Step = 0; Step <= Segments; ++Step)
		{
			const float T = static_cast<float>(Step) / Segments;
			const FVector3f Spine = Base + FVector3f(0.f, 0.f, Height * T * (1.f - 0.25f * Bend * T)) + Facing * Bend * Height * T * T;
			FLinearColor Color = FMath::Lerp(Root, Tip, T);
			Color.A = T;
			if (Step == Segments)
			{
				const int32 Point = Mesh.AddVertex(Spine, Normal, Color);
				Mesh.AddTriangle(0, PreviousLeft, PreviousRight, Point, Facing);
				break;
			}
			const float Half = Width * 0.5f * FMath::Pow(1.f - T, 0.8f);
			const int32 Left = Mesh.AddVertex(Spine - Across * Half, Normal, Color);
			const int32 Right = Mesh.AddVertex(Spine + Across * Half, Normal, Color);
			if (Step > 0)
			{
				Mesh.AddQuad(0, PreviousLeft, PreviousRight, Right, Left, Facing);
			}
			PreviousLeft = Left;
			PreviousRight = Right;
		}
	}

	FVector3f ClumpPoint(FRandomStream& Random, float Radius)
	{
		const float Angle = Random.FRandRange(0.f, 2.f * PI);
		const float Reach = FMath::Sqrt(Random.FRand()) * Radius;
		return FVector3f(FMath::Cos(Angle) * Reach, FMath::Sin(Angle) * Reach, 0.f);
	}

	const FLinearColor GrassRoot(0.035f, 0.07f, 0.014f);
	const FLinearColor GrassTips[] = { { 0.15f, 0.27f, 0.05f }, { 0.19f, 0.3f, 0.06f }, { 0.12f, 0.23f, 0.04f }, { 0.25f, 0.28f, 0.08f } };

	void BuildShortGrass(FIronveilMeshBuilder& Mesh)
	{
		FRandomStream Random(301);
		const int32 Blades = 26;
		for (int32 Blade = 0; Blade < Blades; ++Blade)
		{
			const FVector3f Base = ClumpPoint(Random, 26.f);
			AddBlade(Mesh, Base, Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(20.f, 42.f), Random.FRandRange(2.2f, 3.4f), Random.FRandRange(0.2f, 0.5f),
				2, GrassRoot, GrassTips[Random.RandHelper(UE_ARRAY_COUNT(GrassTips))]);
		}
	}

	void BuildTallGrass(FIronveilMeshBuilder& Mesh)
	{
		FRandomStream Random(302);
		const int32 Blades = 30;
		const FLinearColor TallTips[] = { { 0.17f, 0.27f, 0.05f }, { 0.23f, 0.28f, 0.07f }, { 0.14f, 0.24f, 0.045f }, { 0.31f, 0.28f, 0.1f } };
		for (int32 Blade = 0; Blade < Blades; ++Blade)
		{
			const FVector3f Base = ClumpPoint(Random, 32.f);
			AddBlade(Mesh, Base, Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(48.f, 95.f), Random.FRandRange(2.2f, 3.2f), Random.FRandRange(0.25f, 0.6f),
				3, GrassRoot, TallTips[Random.RandHelper(UE_ARRAY_COUNT(TallTips))]);
		}
		// Seed stalks standing over the blades, a straw-coloured head on each.
		const int32 Stalks = 3;
		const FLinearColor Straw(0.2f, 0.18f, 0.09f);
		for (int32 Stalk = 0; Stalk < Stalks; ++Stalk)
		{
			const FVector3f Base = ClumpPoint(Random, 20.f);
			const float Yaw = Random.FRandRange(0.f, 2.f * PI);
			const float Height = Random.FRandRange(85.f, 115.f);
			AddBlade(Mesh, Base, Yaw, Height, 0.7f, 0.12f, 2, GrassRoot, Straw);
			const FVector3f Head = Base + FVector3f(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f) * 0.12f * Height + FVector3f(0.f, 0.f, Height * 0.97f);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				AddBlade(Mesh, Head - FVector3f(0.f, 0.f, 12.f), Yaw + Side * PI * 0.5f, 13.f, 1.3f, 0.f, 1, Straw, Scaled(Straw, 1.1f));
			}
		}
	}

	void BuildFlowers(FIronveilMeshBuilder& Mesh)
	{
		FRandomStream Random(303);
		const FLinearColor Petals[] = { { 0.7f, 0.12f, 0.3f }, { 0.78f, 0.78f, 0.72f }, { 0.75f, 0.5f, 0.04f }, { 0.35f, 0.12f, 0.6f }, { 0.8f, 0.3f, 0.45f } };
		for (int32 Blade = 0; Blade < 8; ++Blade)
		{
			AddBlade(Mesh, ClumpPoint(Random, 18.f), Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(14.f, 26.f), 2.f, 0.4f, 1, GrassRoot, GrassTips[Random.RandHelper(UE_ARRAY_COUNT(GrassTips))]);
		}
		const FLinearColor Petal = Petals[Random.RandHelper(UE_ARRAY_COUNT(Petals))];
		const int32 Stems = 7;
		for (int32 Stem = 0; Stem < Stems; ++Stem)
		{
			const FVector3f Base = ClumpPoint(Random, 20.f);
			const float Height = Random.FRandRange(22.f, 42.f);
			AddBlade(Mesh, Base, Random.FRandRange(0.f, 2.f * PI), Height, 0.8f, 0.05f, 1, GrassRoot, FLinearColor(0.06f, 0.12f, 0.02f));
			// The head: five petals round a centre, facing up.
			const FVector3f Head = Base + FVector3f(0.f, 0.f, Height);
			const FLinearColor Color = FLinearColor(Petal.R, Petal.G, Petal.B, 1.f) * Random.FRandRange(0.85f, 1.1f);
			const FLinearColor HeadColor(Color.R, Color.G, Color.B, 1.f);
			const int32 Middle = Mesh.AddVertex(Head + FVector3f(0.f, 0.f, 0.5f), FVector3f::UpVector, FLinearColor(0.6f, 0.45f, 0.05f, 1.f));
			const float Radius = Random.FRandRange(2.4f, 3.6f);
			const int32 PetalCount = 5;
			for (int32 Index = 0; Index < PetalCount; ++Index)
			{
				const float A0 = 2.f * PI * Index / PetalCount;
				const float A1 = A0 + 2.f * PI / PetalCount * 0.8f;
				const int32 V0 = Mesh.AddVertex(Head + FVector3f(FMath::Cos(A0), FMath::Sin(A0), 0.15f) * Radius, FVector3f::UpVector, HeadColor);
				const int32 V1 = Mesh.AddVertex(Head + FVector3f(FMath::Cos(A1), FMath::Sin(A1), 0.15f) * Radius, FVector3f::UpVector, HeadColor);
				Mesh.AddTriangle(0, Middle, V0, V1, FVector3f::UpVector);
			}
		}
	}

	void BuildReeds(FIronveilMeshBuilder& Mesh)
	{
		FRandomStream Random(304);
		const FLinearColor ReedRoot(0.03f, 0.04f, 0.015f);
		const FLinearColor ReedTips[] = { { 0.11f, 0.16f, 0.04f }, { 0.15f, 0.17f, 0.05f }, { 0.08f, 0.13f, 0.03f } };
		const int32 Blades = 14;
		for (int32 Blade = 0; Blade < Blades; ++Blade)
		{
			AddBlade(Mesh, ClumpPoint(Random, 30.f), Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(120.f, 190.f), Random.FRandRange(2.4f, 3.4f),
				Random.FRandRange(0.12f, 0.35f), 4, ReedRoot, ReedTips[Random.RandHelper(UE_ARRAY_COUNT(ReedTips))]);
		}
		const FLinearColor Cattail(0.13f, 0.075f, 0.035f);
		for (int32 Head = 0; Head < 3; ++Head)
		{
			const FVector3f Base = ClumpPoint(Random, 16.f);
			const float Height = Random.FRandRange(150.f, 185.f);
			AddBlade(Mesh, Base, Random.FRandRange(0.f, 2.f * PI), Height, 1.f, 0.f, 1, ReedRoot, FLinearColor(0.1f, 0.12f, 0.04f));
			// The brown spike just under the stalk's tip, as a slim four-sided column.
			const FVector3f Bottom = Base + FVector3f(0.f, 0.f, Height - 26.f);
			for (int32 Side = 0; Side < 4; ++Side)
			{
				const float A0 = PI * 0.5f * Side;
				const float A1 = A0 + PI * 0.5f;
				const FVector3f D0(FMath::Cos(A0), FMath::Sin(A0), 0.f);
				const FVector3f D1(FMath::Cos(A1), FMath::Sin(A1), 0.f);
				const FVector3f Out = (D0 + D1).GetSafeNormal();
				const int32 B0 = Mesh.AddVertex(Bottom + D0 * 1.6f, Out, FLinearColor(Cattail.R, Cattail.G, Cattail.B, 0.85f));
				const int32 B1 = Mesh.AddVertex(Bottom + D1 * 1.6f, Out, FLinearColor(Cattail.R, Cattail.G, Cattail.B, 0.85f));
				const int32 T0 = Mesh.AddVertex(Bottom + D0 * 1.6f + FVector3f(0.f, 0.f, 20.f), Out, FLinearColor(Cattail.R, Cattail.G, Cattail.B, 0.95f));
				const int32 T1 = Mesh.AddVertex(Bottom + D1 * 1.6f + FVector3f(0.f, 0.f, 20.f), Out, FLinearColor(Cattail.R, Cattail.G, Cattail.B, 0.95f));
				Mesh.AddQuad(0, B0, B1, T1, T0, Out);
			}
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Where the ground cover grows (2026-11-14: the user found grass sprinkled at random over the whole island). It grows
	// where it would: in fallow meadows (coherent patches over about a third of the open country, more on the hills and
	// by the river), along the river's banks above their beaches and round ponds, round the paddies, at the back of the
	// sea's beaches and round the trees; not on the ground people work and walk (the places' yards and a band round them,
	// the roads' verges), nor on sand, mud, rock or the swamp. Gone-wild places (the palace's old gardens, the abandoned
	// tea estate) are long grass; lawns (the fort's court, the resort's garden) short grass only.

	/** How a place's ground is kept. */
	enum class EPlaceGround : uint8
	{
		/** Worked and walked bare, with a band round it where grass comes back. */
		Worked,
		/** Mown: short grass only. */
		Lawn,
		/** Long gone wild: meadow and long grass. */
		Wild,
		/** The village's open ground between its yards: fewer meadows, no bare band. */
		Village,
	};

	struct FPlaceGround
	{
		FVector2D Center;
		FVector2D HalfSize;
		EPlaceGround Ground;
	};

	/**
	 * Every place's ground: each levelled area (worked, unless it is one of the places kept otherwise below) and the
	 * trodden or wild ground no levelled area marks.
	 */
	TArray<FPlaceGround> PlaceGrounds(const FIronveilMapGeography& Geography)
	{
		using namespace IronveilMapLayout;
		const FPlaceGround Kept[] = {
			{ On(Village, { 255.0, 1255.0 }), { 125.0, 95.0 }, EPlaceGround::Village },
			{ On(Fort, { 1572.0, 1250.0 }), { 80.0, 62.0 }, EPlaceGround::Lawn },
			{ ResortCenter, { 42.0, 75.0 }, EPlaceGround::Lawn },
			{ ResortCenter + FVector2D(5.0, 95.0), { 10.0, 10.0 }, EPlaceGround::Lawn },
			{ PalaceCenter, { 57.0, 50.0 }, EPlaceGround::Wild },
			{ On(TeaGardens, { 1420.0, 1672.0 }), { 42.0, 32.0 }, EPlaceGround::Wild },
			{ On(TeaGardens, { 1452.0, 1742.0 }), { 24.0, 28.0 }, EPlaceGround::Wild },
			{ LookoutHillCenter, { 13.0, 11.0 }, EPlaceGround::Wild },
		};
		TArray<FPlaceGround> Out;
		for (const FIronveilMapGeography::FLevelledArea& Area : Geography.GetLevelledAreas())
		{
			EPlaceGround Ground = EPlaceGround::Worked;
			for (const FPlaceGround& Place : Kept)
			{
				if (FVector2D::Distance(Place.Center, Area.Center) < 1.0 && FVector2D::Distance(Place.HalfSize, Area.HalfSize) < 1.0)
				{
					Ground = Place.Ground;
				}
			}
			Out.Add({ Area.Center, Area.HalfSize, Ground });
		}
		// Ground no levelled area marks: the palace's old gardens round its compound wall and the tea estate's slopes,
		// gone wild; the crash site's scrub; the relief camp's and the island ghat's trodden ground.
		Out.Add({ PalaceCenter, { 93.0, 86.0 }, EPlaceGround::Wild });
		Out.Add({ On(TeaGardens, { 1452.5, 1700.0 }), { 92.5, 100.0 }, EPlaceGround::Wild });
		Out.Add({ { 820.0, 1010.0 }, { 20.0, 14.0 }, EPlaceGround::Wild });
		Out.Add({ { 485.0, 820.0 }, { 19.0, 17.0 }, EPlaceGround::Worked });
		Out.Add({ { 271.0, 962.0 }, { 8.0, 8.0 }, EPlaceGround::Worked });
		return Out;
	}

	/** How far P lies outside a rectangle (metres), 0 inside. */
	double GapOutside(const FVector2D& P, const FVector2D& Center, const FVector2D& HalfSize)
	{
		const double DX = FMath::Max(FMath::Abs(P.X - Center.X) - HalfSize.X, 0.0);
		const double DY = FMath::Max(FMath::Abs(P.Y - Center.Y) - HalfSize.Y, 0.0);
		return FMath::Sqrt(DX * DX + DY * DY);
	}

	uint8 CoverByte(double Value)
	{
		return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Value * 255.0), 0, 255));
	}

	double Perlin(const FVector2D& P, double Scale, const FVector2D& Offset)
	{
		return FMath::PerlinNoise2D(FVector2D(P.X / Scale + Offset.X, P.Y / Scale + Offset.Y));
	}

	/** What the cover at a point is made from, before the meadows' thresholds are known. */
	struct FCoverTerms
	{
		/** Ground that can carry grass at all (not sand, mud, paddy, rock, swamp, or bare). */
		double Turf = 0.0;
		/** 1 away from worked ground, 0 on it and in its bare band. */
		double PlaceClear = 1.0;
		/** 0 on the river's sand and on mud (to their last trace), 1 where they have faded out. */
		double ShoreClear = 1.0;
		double Lawn = 0.0;
		double Wild = 0.0;
		double Village = 0.0;
		/** The nearest worked ground, metres outside it. */
		double WorkedGap = 1.0e6;
		double Road = 1.0e6;
		double MainEdge = 1.0e6;
		double Hill = 0.0;
		double Slope = 0.0;
		/** The meadow field and the flower drift field (noise, before thresholds). */
		double Meadow = 0.0;
		double Drift = 0.0;
		bool bEligible = false;
		bool bBare = false;
		bool bWet = false;
	};

	FCoverTerms CoverTermsAt(const FIronveilMapKit& Kit, const TArray<FPlaceGround>& Places, const FVector2D& P, float Height)
	{
		const FIronveilMapGeography& Geography = Kit.Geography;
		FCoverTerms Terms;
		Terms.Road = Geography.RoadDistance(P);
		const double Paved = FMath::Max3(FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::On(IronveilMapLayout::OldTown, { 1201.0, 1240.0 }), FVector2D(116.0, 108.0), 1.0),
			FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::On(IronveilMapLayout::Port, { 1487.0, 296.0 }), FVector2D(80.0, 58.0), 1.0),
			FMath::Max(FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::PalaceCenter, FVector2D(56.0, 49.0), 1.0),
				FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::QuarryCenter, FVector2D(41.0, 36.0), 1.0)));
		Terms.bBare = !Kit.IsFree(P, 0.4) || Terms.Road < 0.7 || Paved > 0.5;
		const double Sea = Geography.SeaDistance(P);
		double PondEdge = 1.0e6;
		for (const FVector3d& Pond : Geography.GetPonds())
		{
			PondEdge = FMath::Min(PondEdge, FVector2D::Distance(P, FVector2D(Pond.X, Pond.Y)) - Pond.Z);
		}
		// Reeds by ponds only: the river's and the creek's edges are bare sand and mud (the user, 2026-12-14).
		Terms.bWet = Sea < -6.0 && PondEdge < 6.0 && Height > -55.f && Height < 75.f;

		const FLinearColor Ground = Geography.GroundWeights(P);
		Terms.Slope = Geography.SlopeAt(P);
		// The terrain material lays rock from about 28 degrees (a slope of 0.12 and up).
		const double Rock = FMath::Clamp((Terms.Slope - 0.12) * 8.0, 0.0, 1.0);
		const double Swamp = FIronveilMapGeography::SwampWeight(P, 30.0);
		Terms.Turf = (1.0 - Ground.R) * (1.0 - Ground.G) * (1.0 - Ground.B) * (1.0 - Ground.A) * (1.0 - Rock) * (1.0 - Swamp);
		Terms.MainEdge = P.Y > 400.0 && P.Y < 1120.0 ? FMath::Abs(P.X - FIronveilMapGeography::RiverCenter(P.Y)) - FIronveilMapGeography::RiverHalf(P.Y) : 1.0e6;
		// The river's sand and the bare earth of its banks, and all mud, stay bare to their last trace (the user,
		// 2026-12-14: no grass at all on the white and grey ground along the river, as in their reference): the grass
		// starts where they have faded out.
		// By the river the cells around the point count too: the terrain blends its colours across a whole cell, so
		// a tuft on a cell next to sand would still stand on greyish ground.
		double RiverBare = 0.0;
		if (Terms.MainEdge < 45.0)
		{
			constexpr double Cell = FIronveilMapGeography::GridSpacing;
			for (int32 DY = -1; DY <= 1; ++DY)
			{
				for (int32 DX = -1; DX <= 1; ++DX)
				{
					const FLinearColor Near = DX == 0 && DY == 0 ? Ground : Geography.GroundWeights(P + FVector2D(DX * Cell, DY * Cell));
					RiverBare = FMath::Max(RiverBare, static_cast<double>(FMath::Max(Near.G, Near.R)));
				}
			}
		}
		const double Bare = FMath::Max(static_cast<double>(Ground.B), RiverBare);
		Terms.ShoreClear = 1.0 - FMath::SmoothStep(0.02, 0.08, Bare);

		double Hard = 0.0;
		for (const FPlaceGround& Place : Places)
		{
			const double Gap = GapOutside(P, Place.Center, Place.HalfSize);
			switch (Place.Ground)
			{
			case EPlaceGround::Worked:
				Hard = FMath::Max(Hard, 1.0 - FMath::SmoothStep(6.0, 18.0, Gap));
				Terms.WorkedGap = FMath::Min(Terms.WorkedGap, Gap);
				break;
			case EPlaceGround::Lawn:
				Terms.Lawn = FMath::Max(Terms.Lawn, 1.0 - FMath::SmoothStep(0.0, 4.0, Gap));
				break;
			case EPlaceGround::Wild:
				Terms.Wild = FMath::Max(Terms.Wild, 1.0 - FMath::SmoothStep(0.0, 15.0, Gap));
				break;
			case EPlaceGround::Village:
				Terms.Village = FMath::Max(Terms.Village, 1.0 - FMath::SmoothStep(0.0, 20.0, Gap));
				break;
			}
		}
		// A lawn or wild ground is not cleared by the worked ground round or under it (the fort's yard, the palace's).
		Terms.PlaceClear = 1.0 - Hard * (1.0 - FMath::Max(Terms.Lawn, Terms.Wild));

		Terms.Hill = FMath::SmoothStep(2400.0, 3600.0, static_cast<double>(Height));

		// The meadows: a warped (so it has no grid of its own), three-octave noise field, cut later at a share of the
		// open land. More on the hills, the slopes, by the river and in wild places; fewer round settlements, along the
		// roads and in the village.
		const FVector2D Warped = P + FVector2D(Perlin(P, 70.0, { 41.3, 7.9 }), Perlin(P, 70.0, { -13.1, 29.4 })) * 18.0;
		Terms.Meadow = 0.6 * Perlin(Warped, 120.0, { 3.7, 11.2 }) + 0.3 * Perlin(Warped, 55.0, { -8.4, 5.3 }) + 0.1 * Perlin(Warped, 23.0, { 17.6, -2.9 })
			+ 0.06 * (1.0 - FMath::SmoothStep(30.0, 90.0, Terms.MainEdge)) + 0.08 * Terms.Hill + 0.06 * FMath::SmoothStep(0.02, 0.08, Terms.Slope)
			+ 0.12 * Terms.Wild - 0.12 * Terms.Village - 0.15 * (1.0 - FMath::SmoothStep(20.0, 60.0, Terms.WorkedGap)) - 0.06 * (1.0 - FMath::SmoothStep(8.0, 25.0, Terms.Road));
		Terms.Drift = Perlin(P, 35.0, { 9.1, -31.7 }) + 0.5 * Perlin(P, 15.0, { -3.3, 12.9 });
		Terms.bEligible = !Terms.bBare && Height >= 12.f && Terms.Turf > 0.5 && Terms.PlaceClear > 0.5 && Terms.Road > 7.0;
		return Terms;
	}

	/** The cut-off points of the meadow and flower fields over the open land: so their shares are the same however the noise falls. */
	struct FCoverThresholds
	{
		double MeadowLow = 0.0;
		double MeadowHigh = 0.0;
		double CoreLow = 0.0;
		double CoreHigh = 0.0;
		double DriftLow = 0.0;
		double DriftHigh = 0.0;
	};

	/** The share of the open land under meadow (about a third), and how much of it is long grass at the heart. */
	constexpr double MeadowShare = 0.35;

	FColor GroundCoverAt(const FIronveilMapKit& Kit, const FCoverTerms& Terms, const FCoverThresholds& Cut, const FVector2D& P, float Height)
	{
		if (Terms.bBare)
		{
			return FColor(0, 0, 0, 0);
		}
		const FIronveilMapGeography& Geography = Kit.Geography;
		// Breaks along the banks (where people and cattle come down to the water), about a third of their length.
		const double Gaps = FMath::SmoothStep(-0.15, 0.05, Perlin(P, 40.0, { 61.7, -23.3 }));
		double Reeds = 0.0;
		if (Terms.bWet)
		{
			Reeds = 0.9 * FMath::SmoothStep(-55.0, -25.0, static_cast<double>(Height)) * (1.0 - FMath::SmoothStep(35.0, 75.0, static_cast<double>(Height))) * Gaps * (1.0 - Terms.Hill);
		}
		if (Height < 12.f)
		{
			return FColor(0, 0, 0, CoverByte(Reeds * Terms.PlaceClear));
		}

		// Trees: thinner grass in a crown's shade, long grass round the foot of the trunk, none through it.
		double Crown = 0.0;
		const double Trunk = Kit.DistanceToTree(P, 20.0, &Crown);
		const double TrunkClear = FMath::SmoothStep(0.6, 1.2, Trunk);
		const double Shade = Crown > 0.0 && Trunk < Crown ? 1.0 - 0.5 * (1.0 - FMath::SmoothStep(0.35, 0.9, Trunk / Crown)) : 1.0;
		const double TreeFoot = FMath::SmoothStep(0.8, 1.5, Trunk) * (1.0 - FMath::SmoothStep(1.5, 4.0, Trunk));

		// Banks: the river's (a belt of kash grass above its beach) and the ponds'; the paddies' bunds; the dunes.
		const double Bank = FMath::SmoothStep(2.5, 5.0, Terms.MainEdge) * (1.0 - FMath::SmoothStep(16.0, 26.0, Terms.MainEdge));
		double PondEdge = 1.0e6;
		for (const FVector3d& Pond : Geography.GetPonds())
		{
			PondEdge = FMath::Min(PondEdge, FVector2D::Distance(P, FVector2D(Pond.X, Pond.Y)) - Pond.Z);
		}
		const double PondBank = FMath::SmoothStep(1.5, 3.5, PondEdge) * (1.0 - FMath::SmoothStep(8.0, 13.0, PondEdge));
		double PaddyGap = 1.0e6;
		for (const FBox2D& Field : FIronveilMapGeography::GetPaddyFields())
		{
			PaddyGap = FMath::Min(PaddyGap, GapOutside(P, Field.GetCenter(), Field.GetExtent()));
		}
		const double FieldEdge = FMath::SmoothStep(0.5, 1.5, PaddyGap) * (1.0 - FMath::SmoothStep(4.0, 7.0, PaddyGap));
		const FLinearColor Ground = Geography.GroundWeights(P);
		const double Dune = FMath::SmoothStep(0.12, 0.3, static_cast<double>(Ground.G)) * (1.0 - FMath::SmoothStep(0.6, 0.85, static_cast<double>(Ground.G)))
			* FMath::SmoothStep(-0.2, 0.0, Perlin(P, 30.0, { -5.5, 44.1 }));

		const double Meadow = FMath::SmoothStep(Cut.MeadowLow, Cut.MeadowHigh, Terms.Meadow);
		const double Core = FMath::SmoothStep(Cut.CoreLow, Cut.CoreHigh, Terms.Meadow);
		const double Drift = FMath::SmoothStep(Cut.DriftLow, Cut.DriftHigh, Terms.Drift);
		const double HardClear = Terms.PlaceClear;
		const double RoadShort = FMath::SmoothStep(3.5, 7.0, Terms.Road);
		const double RoadTall = FMath::SmoothStep(7.0, 14.0, Terms.Road);

		const double Short = Terms.Turf * Terms.ShoreClear * RoadShort * Shade * TrunkClear
			* FMath::Max(FMath::Max(0.85 * Meadow * Terms.PlaceClear, 0.6 * Bank * HardClear), FMath::Max3(0.5 * PondBank * HardClear, 0.5 * FieldEdge * Terms.PlaceClear, 0.6 * Terms.Lawn));
		const double Tall = TrunkClear * Terms.ShoreClear * (1.0 - Terms.Lawn) * FMath::Max(
			Terms.Turf * RoadTall * FMath::Max(FMath::Max3(0.75 * Core * Meadow * Terms.PlaceClear, 0.7 * Bank * Gaps * HardClear, 0.55 * FieldEdge * Terms.PlaceClear),
				FMath::Max(0.45 * PondBank * Gaps * HardClear, 0.6 * TreeFoot * Meadow * Terms.PlaceClear)),
			0.55 * Dune * (1.0 - Ground.R) * (1.0 - Ground.B) * Terms.PlaceClear * RoadTall);
		const double Flowers = Terms.Turf * Terms.ShoreClear * Terms.PlaceClear * RoadShort * Meadow * Drift * 0.6 * (1.0 - Terms.Hill) * Shade * TrunkClear * (1.0 - Terms.Lawn);
		return FColor(CoverByte(Short), CoverByte(Tall), CoverByte(Flowers), CoverByte(Reeds * HardClear));
	}
}

bool IronveilMapFoliage::BuildGroundCover(UTexture2D* Macro, TArray<UStaticMesh*>& OutMeshes)
{
	UMaterial* Grass = MakeGrassMaterial(Macro);
	if (!Grass)
	{
		return false;
	}
	struct FKind
	{
		const TCHAR* Mesh;
		const TCHAR* Material;
		void (*BuildIt)(FIronveilMeshBuilder&);
	};
	const FKind Kinds[] = {
		{ TEXT("SM_BD_GrassShort"), TEXT("MI_BD_GrassShort"), &BuildShortGrass },
		{ TEXT("SM_BD_GrassTall"), TEXT("MI_BD_GrassTall"), &BuildTallGrass },
		{ TEXT("SM_BD_Flowers"), TEXT("MI_BD_Flowers"), &BuildFlowers },
		{ TEXT("SM_BD_Reeds"), TEXT("MI_BD_Reeds"), &BuildReeds },
	};
	static_assert(UE_ARRAY_COUNT(Kinds) == static_cast<int32>(ECover::Count), "One clump per cover channel.");
	bool bOk = true;
	for (const FKind& Kind : Kinds)
	{
		UMaterialInterface* Material = MakeGrassInstance(Grass, Kind.Material);
		FIronveilMeshBuilder Clump;
		Kind.BuildIt(Clump);
		UStaticMesh* Mesh = Material ? IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / Kind.Mesh, { &Clump }, { 1.f }, { Material }, EIronveilMeshCollision::None) : nullptr;
		UE_LOG(LogIronveilContent, Display, TEXT("  %s: %d triangles."), Kind.Mesh, Clump.NumTriangles());
		OutMeshes.Add(Mesh);
		bOk &= Mesh != nullptr;
	}
	return bOk;
}

void IronveilMapFoliage::BakeGroundCover(const FIronveilMapKit& Kit, const TArray<UStaticMesh*>& Meshes, AIronveilGroundCover& Cover)
{
	const FIronveilMapGeography& Geography = Kit.Geography;
	const double Spacing = FIronveilMapGeography::GridSpacing;
	const int32 Points = FMath::RoundToInt(FIronveilMapGeography::MapSize / Spacing) + 1;
	const int32 MarginPoints = FMath::RoundToInt(FIronveilMapGeography::Margin / Spacing);
	// Row I runs along world X (the map's north), column J along world Y (its east), from the south-west corner.
	Cover.GridOrigin = FIronveilMapGeography::ToWorld2D(FVector2D::ZeroVector);
	Cover.GridSpacing = static_cast<float>(Spacing * 100.0);
	Cover.GridPoints = Points;
	Cover.HeightOffset = -2000.f;
	Cover.Heights.SetNumUninitialized(Points * Points);
	Cover.Cover.SetNumUninitialized(Points * Points);
	// Two passes: what makes up the cover at each point, then (once the meadow and flower fields' cut-offs over the
	// open land are known) how much of each kind grows there.
	const TArray<FPlaceGround> Places = PlaceGrounds(Geography);
	TArray<FCoverTerms> Terms;
	Terms.SetNum(Points * Points);
	ParallelFor(Points, [&](int32 I)
	{
		for (int32 J = 0; J < Points; ++J)
		{
			const FVector2D Metres(J * Spacing, I * Spacing);
			const float Height = Geography.GridHeight(MarginPoints + J, MarginPoints + I);
			Cover.Heights[I * Points + J] = static_cast<uint16>(FMath::Clamp(FMath::RoundToInt(Height - Cover.HeightOffset), 0, 65535));
			Terms[I * Points + J] = CoverTermsAt(Kit, Places, Metres, Height);
		}
	});
	TArray<double> Meadows;
	TArray<double> Drifts;
	for (const FCoverTerms& Point : Terms)
	{
		if (Point.bEligible)
		{
			Meadows.Add(Point.Meadow);
			Drifts.Add(Point.Drift);
		}
	}
	Algo::Sort(Meadows);
	Algo::Sort(Drifts);
	auto Quantile = [](const TArray<double>& Values, double Share)
	{
		return Values.Num() > 0 ? Values[FMath::Clamp(FMath::FloorToInt(Share * Values.Num()), 0, Values.Num() - 1)] : 0.0;
	};
	FCoverThresholds Cut;
	Cut.MeadowLow = Quantile(Meadows, 1.0 - MeadowShare - 0.08);
	Cut.MeadowHigh = Quantile(Meadows, 1.0 - MeadowShare + 0.08);
	Cut.CoreLow = Quantile(Meadows, 0.84);
	Cut.CoreHigh = Quantile(Meadows, 0.9);
	Cut.DriftLow = Quantile(Drifts, 0.8);
	Cut.DriftHigh = Quantile(Drifts, 0.88);
	ParallelFor(Points, [&](int32 I)
	{
		for (int32 J = 0; J < Points; ++J)
		{
			const FVector2D Metres(J * Spacing, I * Spacing);
			const float Height = Geography.GridHeight(MarginPoints + J, MarginPoints + I);
			Cover.Cover[I * Points + J] = GroundCoverAt(Kit, Terms[I * Points + J], Cut, Metres, Height);
		}
	});

	// Each kind's density, sizes, draw distance and tile: tiles about half the kind's distance across, so a few dozen
	// are loaded round the player.
	struct FSpec
	{
		float Density;
		float MinScale;
		float MaxScale;
		float Distance;
		float TileSize;
	};
	const FSpec Specs[] = {
		{ 1.5f, 0.75f, 1.25f, 3500.f, 1600.f },
		{ 0.55f, 0.8f, 1.3f, 5000.f, 2400.f },
		{ 0.22f, 0.8f, 1.2f, 3000.f, 1600.f },
		{ 0.9f, 0.8f, 1.3f, 5500.f, 2400.f },
	};
	static_assert(UE_ARRAY_COUNT(Specs) == static_cast<int32>(ECover::Count), "One spec per cover channel.");
	Cover.Kinds.Reset();
	for (int32 Index = 0; Index < Meshes.Num() && Index < UE_ARRAY_COUNT(Specs); ++Index)
	{
		FIronveilGroundCoverKind& Kind = Cover.Kinds.AddDefaulted_GetRef();
		Kind.Mesh = Meshes[Index];
		Kind.Density = Specs[Index].Density;
		Kind.MinScale = Specs[Index].MinScale;
		Kind.MaxScale = Specs[Index].MaxScale;
		Kind.Distance = Specs[Index].Distance;
		Kind.TileSize = Specs[Index].TileSize;
		Kind.Channel = Index;
	}

	// A picture of where each kind grows (Saved/BengalDelta_GroundCover.png, north up, not in source control), to judge
	// the placement outside the editor: short grass light green, tall grass dark green, flowers pink, reeds teal, bare
	// land sand, the sea blue.
	{
		TArray<FColor> Pixels;
		Pixels.SetNumUninitialized(Points * Points);
		for (int32 I = 0; I < Points; ++I)
		{
			for (int32 J = 0; J < Points; ++J)
			{
				const FColor& Value = Cover.Cover[I * Points + J];
				FLinearColor Color = Geography.SeaDistance(FVector2D(J * Spacing, I * Spacing)) > 0.0 ? FLinearColor(0.16f, 0.3f, 0.5f) : FLinearColor(0.78f, 0.72f, 0.58f);
				Color = FMath::Lerp(Color, FLinearColor(0.45f, 0.75f, 0.3f), Value.R / 255.f);
				Color = FMath::Lerp(Color, FLinearColor(0.12f, 0.38f, 0.1f), Value.G / 255.f);
				Color = FMath::Lerp(Color, FLinearColor(0.9f, 0.35f, 0.6f), Value.B / 255.f);
				Color = FMath::Lerp(Color, FLinearColor(0.1f, 0.6f, 0.6f), Value.A / 255.f);
				Pixels[(Points - 1 - I) * Points + J] = Color.ToFColor(true);
			}
		}
		FImageUtils::SaveImageByExtension(*(FPaths::ProjectSavedDir() / TEXT("BengalDelta_GroundCover.png")), FImageView(Pixels.GetData(), Points, Points));
	}

	// The shares of the island's land (not of the square, half of which is sea) each kind grows on.
	int64 Land = 0;
	int64 Covered[4] = {};
	for (int32 Index = 0; Index < Cover.Cover.Num(); ++Index)
	{
		const FVector2D Metres((Index % Points) * Spacing, (Index / Points) * Spacing);
		if (Geography.SeaDistance(Metres) > 0.0)
		{
			continue;
		}
		const FColor& Value = Cover.Cover[Index];
		++Land;
		Covered[0] += Value.R > 10;
		Covered[1] += Value.G > 10;
		Covered[2] += Value.B > 10;
		Covered[3] += Value.A > 10;
	}
	const double LandShare = 100.0 / FMath::Max<int64>(Land, 1);
	UE_LOG(LogIronveilContent, Display, TEXT("Ground cover: %d x %d points; of the land, grass on %.0f%%, tall grass %.0f%%, flowers %.1f%%, reeds %.1f%%; meadows over %.0f%% of the open land."),
		Points, Points, Covered[0] * LandShare, Covered[1] * LandShare, Covered[2] * LandShare, Covered[3] * LandShare, MeadowShare * 100.0);
}

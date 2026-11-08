#include "IronveilMapFoliage.h"

#include "Async/ParallelFor.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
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
	 * map, swaying, and pressed into the ground over the last stretch before FadeDistance (cm from the camera), so the
	 * edge of the scattered ring never shows. Height is about the clump's tallest blade (cm).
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

		const FPlantPin FadeDistance = Graph.ScalarParameter(TEXT("FadeDistance"), 4000.f);
		const FPlantPin Distance = Graph.Distance(Graph.CameraPosition(), World);
		const FPlantPin FadeStart = Graph.Mul(FadeDistance, Graph.Scalar(0.72f));
		const FPlantPin Fade = Graph.Saturate(Graph.Div(Graph.Sub(Distance, FadeStart), Graph.Mul(FadeDistance, Graph.Scalar(0.28f))));
		const FPlantPin Sink = Graph.Mul(Graph.Mul(Up, Graph.ScalarParameter(TEXT("Height"), 60.f)), Fade);
		const FPlantPin Sway = Graph.Wind(Graph.Mul(Up, Up), 9.f, 1.9f, 3.f);
		Graph.Output(Graph.Add(Sway, Graph.Mul(Graph.Color(FLinearColor(0.f, 0.f, -1.f)), Sink)), MP_WorldPositionOffset);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	UMaterialInterface* MakeGrassInstance(UMaterial* Parent, const TCHAR* Name, float Height)
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package || !Parent)
		{
			return nullptr;
		}
		UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, Name, RF_Public | RF_Standalone);
		Instance->SetParentEditorOnly(Parent);
		Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Height")), Height);
		Instance->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Instance) ? Instance : nullptr;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Ground cover clumps: blades of geometry (opaque, so no overdraw from cut-out cards), vertex colour from root to tip.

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

	void BuildShortGrass(FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		FRandomStream Random(301);
		const int32 Blades = bDetailed ? 26 : 14;
		for (int32 Blade = 0; Blade < Blades; ++Blade)
		{
			const FVector3f Base = ClumpPoint(Random, 26.f);
			AddBlade(Mesh, Base, Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(20.f, 42.f), Random.FRandRange(2.2f, 3.4f), Random.FRandRange(0.2f, 0.5f),
				bDetailed ? 2 : 1, GrassRoot, GrassTips[Random.RandHelper(UE_ARRAY_COUNT(GrassTips))]);
		}
	}

	void BuildTallGrass(FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		FRandomStream Random(302);
		const int32 Blades = bDetailed ? 30 : 15;
		const FLinearColor TallTips[] = { { 0.17f, 0.27f, 0.05f }, { 0.23f, 0.28f, 0.07f }, { 0.14f, 0.24f, 0.045f }, { 0.31f, 0.28f, 0.1f } };
		for (int32 Blade = 0; Blade < Blades; ++Blade)
		{
			const FVector3f Base = ClumpPoint(Random, 32.f);
			AddBlade(Mesh, Base, Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(48.f, 95.f), Random.FRandRange(2.2f, 3.2f), Random.FRandRange(0.25f, 0.6f),
				bDetailed ? 3 : 2, GrassRoot, TallTips[Random.RandHelper(UE_ARRAY_COUNT(TallTips))]);
		}
		// Seed stalks standing over the blades, a straw-coloured head on each.
		const int32 Stalks = bDetailed ? 3 : 1;
		const FLinearColor Straw(0.2f, 0.18f, 0.09f);
		for (int32 Stalk = 0; Stalk < Stalks; ++Stalk)
		{
			const FVector3f Base = ClumpPoint(Random, 20.f);
			const float Yaw = Random.FRandRange(0.f, 2.f * PI);
			const float Height = Random.FRandRange(85.f, 115.f);
			AddBlade(Mesh, Base, Yaw, Height, 0.7f, 0.12f, bDetailed ? 2 : 1, GrassRoot, Straw);
			const FVector3f Head = Base + FVector3f(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f) * 0.12f * Height + FVector3f(0.f, 0.f, Height * 0.97f);
			for (int32 Side = 0; Side < (bDetailed ? 2 : 1); ++Side)
			{
				AddBlade(Mesh, Head - FVector3f(0.f, 0.f, 12.f), Yaw + Side * PI * 0.5f, 13.f, 1.3f, 0.f, 1, Straw, Scaled(Straw, 1.1f));
			}
		}
	}

	void BuildFlowers(FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		FRandomStream Random(303);
		const FLinearColor Petals[] = { { 0.7f, 0.12f, 0.3f }, { 0.78f, 0.78f, 0.72f }, { 0.75f, 0.5f, 0.04f }, { 0.35f, 0.12f, 0.6f }, { 0.8f, 0.3f, 0.45f } };
		for (int32 Blade = 0; Blade < (bDetailed ? 8 : 4); ++Blade)
		{
			AddBlade(Mesh, ClumpPoint(Random, 18.f), Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(14.f, 26.f), 2.f, 0.4f, 1, GrassRoot, GrassTips[Random.RandHelper(UE_ARRAY_COUNT(GrassTips))]);
		}
		const FLinearColor Petal = Petals[Random.RandHelper(UE_ARRAY_COUNT(Petals))];
		const int32 Stems = bDetailed ? 7 : 4;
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
			const int32 PetalCount = bDetailed ? 5 : 3;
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

	void BuildReeds(FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		FRandomStream Random(304);
		const FLinearColor ReedRoot(0.03f, 0.04f, 0.015f);
		const FLinearColor ReedTips[] = { { 0.11f, 0.16f, 0.04f }, { 0.15f, 0.17f, 0.05f }, { 0.08f, 0.13f, 0.03f } };
		const int32 Blades = bDetailed ? 14 : 7;
		for (int32 Blade = 0; Blade < Blades; ++Blade)
		{
			AddBlade(Mesh, ClumpPoint(Random, 30.f), Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(120.f, 190.f), Random.FRandRange(2.4f, 3.4f),
				Random.FRandRange(0.12f, 0.35f), bDetailed ? 4 : 2, ReedRoot, ReedTips[Random.RandHelper(UE_ARRAY_COUNT(ReedTips))]);
		}
		const FLinearColor Cattail(0.13f, 0.075f, 0.035f);
		for (int32 Head = 0; Head < (bDetailed ? 3 : 1); ++Head)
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
	// Where the ground cover grows.

	/** Built-up ground: the towns, the yards and the beach front have little long grass. */
	double TownWeight(const FVector2D& P)
	{
		struct FArea { FVector2D Center; FVector2D HalfSize; };
		using namespace IronveilMapLayout;
		const FArea Areas[] = {
			{ On(OldTown, { 1201.0, 1240.0 }), { 120.0, 110.0 } }, { On(Port, { 1487.0, 327.0 }), { 92.0, 100.0 } }, { On(Cantonment, { 450.0, 1373.0 }), { 130.0, 95.0 } },
			{ On(BrickFields, { 520.0, 880.0 }), { 105.0, 75.0 } }, { On(ShipYard, { 1215.0, 345.0 }), { 130.0, 135.0 } }, { On(Fort, { 1580.0, 1250.0 }), { 75.0, 65.0 } },
		};
		double Weight = 0.0;
		for (const FArea& Area : Areas)
		{
			Weight = FMath::Max(Weight, FIronveilMapGeography::RectangleWeight(P, Area.Center, Area.HalfSize, 25.0));
		}
		return Weight;
	}

	uint8 CoverByte(double Value)
	{
		return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Value * 255.0), 0, 255));
	}

	float Noise01(const FVector2D& P, double Scale, double Offset)
	{
		return 0.5f + 0.5f * FMath::PerlinNoise2D(FVector2D(P.X / Scale + Offset, P.Y / Scale - Offset));
	}

	FColor GroundCoverAt(const FIronveilMapKit& Kit, const FVector2D& P, float Height)
	{
		const FIronveilMapGeography& Geography = Kit.Geography;
		const double Road = Geography.RoadDistance(P);
		const double Paved = FMath::Max3(FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::On(IronveilMapLayout::OldTown, { 1201.0, 1240.0 }), FVector2D(116.0, 108.0), 1.0),
			FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::On(IronveilMapLayout::Port, { 1487.0, 327.0 }), FVector2D(80.0, 90.0), 1.0),
			FMath::Max(FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::PalaceCenter, FVector2D(76.0, 66.0), 1.0),
				FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::QuarryCenter, FVector2D(41.0, 36.0), 1.0)));
		if (!Kit.IsFree(P, 0.4) || Road < 0.7 || Paved > 0.5)
		{
			return FColor(0, 0, 0, 0);
		}
		const double River = Geography.RiverDistance(P);
		const double Sea = Geography.SeaDistance(P);
		bool bPondEdge = false;
		for (const FVector3d& Pond : Geography.GetPonds())
		{
			bPondEdge |= FVector2D::Distance(P, FVector2D(Pond.X, Pond.Y)) - Pond.Z < 6.0;
		}
		const float Clumps = Noise01(P, 9.0, 3.1);

		// Reeds in the shallows and on the wet banks of the rivers, channels and ponds (not the salt sea).
		double Reeds = 0.0;
		if (Sea < -6.0 && (River < 8.0 || bPondEdge) && Height > -55.f && Height < 75.f)
		{
			Reeds = 0.9 * FMath::SmoothStep(-55.0, -25.0, static_cast<double>(Height)) * (1.0 - FMath::SmoothStep(35.0, 75.0, static_cast<double>(Height))) * (0.45 + 0.55 * Clumps);
		}
		if (Height < 12.f)
		{
			return FColor(0, 0, 0, CoverByte(Reeds));
		}

		const FLinearColor Ground = Geography.GroundWeights(P);
		const double Grass = (1.0 - Ground.R) * (1.0 - Ground.G) * (1.0 - 0.85 * Ground.B);
		const double Town = TownWeight(P);
		double Short = Grass * (0.45 + 0.55 * Noise01(P, 14.0, 0.7));
		// Young rice in the paddy fields reads as close green cover.
		Short = FMath::Max(Short, 0.85 * Ground.A);
		double Tall = Grass * FMath::SmoothStep(0.35, 0.62, static_cast<double>(Noise01(P, 55.0, 17.0))) * (1.0 - 0.85 * Town) * FMath::SmoothStep(1.5, 8.0, Road) * (1.0 - Ground.A);
		// Dune grass along the back of the beaches.
		Tall = FMath::Max(Tall, Ground.G * FMath::SmoothStep(-90.0, -35.0, Sea) * (1.0 - FMath::SmoothStep(-30.0, -14.0, Sea)) * 0.45 * Clumps);
		const double Flowers = Grass * FMath::SmoothStep(0.55, 0.78, static_cast<double>(Noise01(P, 28.0, 31.0))) * (1.0 - Town) * (1.0 - Ground.A) * 0.8;
		// Clumps of reeds on the mud flats and in the swamp.
		Reeds = FMath::Max(Reeds, Ground.B * FMath::SmoothStep(0.55, 0.75, static_cast<double>(Clumps)) * 0.55 * (Height < 150.f ? 1.0 : 0.0));
		return FColor(CoverByte(Short), CoverByte(Tall), CoverByte(Flowers), CoverByte(Reeds));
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
		float Height;
		void (*BuildIt)(FIronveilMeshBuilder&, bool);
		float LODScreenSize;
	};
	const FKind Kinds[] = {
		{ TEXT("SM_BD_GrassShort"), TEXT("MI_BD_GrassShort"), 45.f, &BuildShortGrass, 0.04f },
		{ TEXT("SM_BD_GrassTall"), TEXT("MI_BD_GrassTall"), 110.f, &BuildTallGrass, 0.05f },
		{ TEXT("SM_BD_Flowers"), TEXT("MI_BD_Flowers"), 45.f, &BuildFlowers, 0.04f },
		{ TEXT("SM_BD_Reeds"), TEXT("MI_BD_Reeds"), 190.f, &BuildReeds, 0.06f },
	};
	static_assert(UE_ARRAY_COUNT(Kinds) == static_cast<int32>(ECover::Count), "One clump per cover channel.");
	bool bOk = true;
	for (const FKind& Kind : Kinds)
	{
		UMaterialInterface* Material = MakeGrassInstance(Grass, Kind.Material, Kind.Height);
		FIronveilMeshBuilder Detailed;
		Kind.BuildIt(Detailed, true);
		FIronveilMeshBuilder Light;
		Kind.BuildIt(Light, false);
		UStaticMesh* Mesh = Material ? IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / Kind.Mesh, { &Detailed, &Light }, { 1.f, Kind.LODScreenSize }, { Material }, EIronveilMeshCollision::None) : nullptr;
		UE_LOG(LogIronveilContent, Display, TEXT("  %s: %d / %d triangles."), Kind.Mesh, Detailed.NumTriangles(), Light.NumTriangles());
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
	ParallelFor(Points, [&](int32 I)
	{
		for (int32 J = 0; J < Points; ++J)
		{
			const FVector2D Metres(J * Spacing, I * Spacing);
			const float Height = Geography.GridHeight(MarginPoints + J, MarginPoints + I);
			Cover.Heights[I * Points + J] = static_cast<uint16>(FMath::Clamp(FMath::RoundToInt(Height - Cover.HeightOffset), 0, 65535));
			Cover.Cover[I * Points + J] = GroundCoverAt(Kit, Metres, Height);
		}
	});

	struct FSpec
	{
		float Density;
		float MinScale;
		float MaxScale;
		float Distance;
	};
	const FSpec Specs[] = {
		{ 1.5f, 0.75f, 1.25f, 3500.f },
		{ 0.55f, 0.8f, 1.3f, 5000.f },
		{ 0.22f, 0.8f, 1.2f, 3000.f },
		{ 0.9f, 0.8f, 1.3f, 5500.f },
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
		Kind.Channel = Index;
	}

	int64 Covered[4] = {};
	for (const FColor& Value : Cover.Cover)
	{
		Covered[0] += Value.R > 10;
		Covered[1] += Value.G > 10;
		Covered[2] += Value.B > 10;
		Covered[3] += Value.A > 10;
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Ground cover: %d x %d points; grass %.0f%%, tall grass %.0f%%, flowers %.0f%%, reeds %.0f%% of them."), Points, Points,
		100.0 * Covered[0] / Cover.Cover.Num(), 100.0 * Covered[1] / Cover.Cover.Num(), 100.0 * Covered[2] / Cover.Cover.Num(), 100.0 * Covered[3] / Cover.Cover.Num());
}

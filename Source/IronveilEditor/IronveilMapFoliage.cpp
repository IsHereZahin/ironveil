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
	/**
	 * M_BD_Grass (or Name under Folder): the ground cover's blades in their vertex colours, dried toward straw in patches,
	 * swaying in the wind, shrinking into their roots at the edge of the ring round the player. Specular and Roughness: the
	 * blades' sheen, which at grazing angles reflects the sky over their colour.
	 */
	UMaterial* MakeGrassMaterial(UTexture2D* Macro, const FString& Folder = IronveilMapArt::ArtRoot, const TCHAR* Name = TEXT("M_BD_Grass"), float Specular = 0.28f,
		float Roughness = 0.78f)
	{
		UMaterial* Material = IronveilMapMaterials::New(Folder, Name);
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
		// Patches dried toward straw over more than half the map (late-season country, as on the owner's 2026-12-21
		// reference); all of it on the dry hillside, a little greener in its hollows.
		const FPlantPin DryPatches = Graph.Mul(Graph.Saturate(Graph.Mul(Graph.Sub(DryValue, Graph.Scalar(0.44f)), Graph.Scalar(3.5f))), Graph.Scalar(0.85f));
		const FPlantPin Hillside = Graph.Mul(IronveilMapArt::DryHillsideWeight(Graph, DryValue), Graph.Add(Graph.Scalar(0.75f), Graph.Mul(DryValue, Graph.Scalar(0.3f))));
		const FPlantPin Dry = Graph.Max(DryPatches, Graph.Saturate(Hillside));
		const FPlantPin Straw = Graph.Lerp(Graph.Color(FLinearColor::White), Graph.Color(FLinearColor(1.5f, 1.22f, 0.55f)), Dry);
		const FPlantPin Color = Graph.Mul(Graph.Mul(Graph.Power({ Vertex.Expression, 0 }, 2.2f), Straw), Graph.MacroVariation(Macro, 0.1f));
		Graph.Output(Color, MP_BaseColor);
		Graph.Output(Graph.BothSidesNormal(), MP_Normal);
		Graph.Output(Graph.Scalar(Roughness), MP_Roughness);
		Graph.Output(Graph.Scalar(Specular), MP_Specular);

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

	/**
	 * One blade from Base, leaning along Bend as it rises; Segments quads tapering to a point. Its vertex alpha (how far
	 * the wind moves it) runs from SwayRoot at its root to 1 at its tip: 0 for a blade out of the ground, 1 for a head or
	 * an ear on the tip of its stalk, so it sways with the stalk instead of hanging still while the stalk moves under it.
	 * With TipWidth, it tapers no narrower than that and ends square instead of in a point (a stalk an ear sits on).
	 */
	void AddBlade(FIronveilMeshBuilder& Mesh, const FVector3f& Base, float Yaw, float Height, float Width, float Bend, int32 Segments,
		const FLinearColor& Root, const FLinearColor& Tip, float SwayRoot = 0.f, float TipWidth = 0.f)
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
			Color.A = FMath::Lerp(SwayRoot, 1.f, T);
			if (Step == Segments && TipWidth <= 0.f)
			{
				const int32 Point = Mesh.AddVertex(Spine, Normal, Color);
				Mesh.AddTriangle(0, PreviousLeft, PreviousRight, Point, Facing);
				break;
			}
			const float Half = FMath::Max(Width * 0.5f * FMath::Pow(1.f - T, 0.8f), TipWidth * 0.5f);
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

	// Olive rather than fresh green, so the lawn sits in the warm autumn ground under it (slice review 7, 2026-12-22: the
	// blades read cooler than the earth between them).
	const FLinearColor GrassRoot(0.045f, 0.07f, 0.016f);
	const FLinearColor GrassTips[] = { { 0.2f, 0.27f, 0.06f }, { 0.24f, 0.295f, 0.07f }, { 0.17f, 0.235f, 0.05f }, { 0.27f, 0.28f, 0.085f } };
	/** Late-season grass gone to straw at its tips. */
	const FLinearColor StrawTip(0.32f, 0.28f, 0.12f);

	void BuildShortGrass(FIronveilMeshBuilder& Mesh)
	{
		FRandomStream Random(301);
		const int32 Blades = 26;
		for (int32 Blade = 0; Blade < Blades; ++Blade)
		{
			// Two blades in five gone to straw, and a little longer than a mown lawn's (slice review 6, 2026-12-22: tufts
			// all one fresh green read as planted, against the reference's autumn grass).
			const FVector3f Base = ClumpPoint(Random, 26.f);
			const FLinearColor& Tip = Random.FRand() < 0.4f ? StrawTip : GrassTips[Random.RandHelper(UE_ARRAY_COUNT(GrassTips))];
			AddBlade(Mesh, Base, Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(25.f, 50.f), Random.FRandRange(2.2f, 3.4f), Random.FRandRange(0.2f, 0.5f),
				2, GrassRoot, Tip);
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
				AddBlade(Mesh, Head - FVector3f(0.f, 0.f, 12.f), Yaw + Side * PI * 0.5f, 13.f, 1.3f, 0.f, 1, Straw, Scaled(Straw, 1.1f), 1.f);
			}
		}
	}

	/**
	 * Long grass left standing through the autumn and gone to straw (slice review 11, 2026-12-22: no golden margin along
	 * any fence or verge): forty-five blades 95 to 140 cm falling open from the clump's middle, golden ochre over darker
	 * stems, and six seed stalks over them, a head on each; tall enough to hide a crouching player (vegetation review
	 * 12: at 80 to 120 cm in paler colours it read cream and knee high).
	 */
	void BuildStraw(FIronveilMeshBuilder& Mesh)
	{
		FRandomStream Random(305);
		const FLinearColor Root(0.21f, 0.155f, 0.054f);
		const FLinearColor Tips[] = { { 0.45f, 0.31f, 0.114f }, { 0.49f, 0.34f, 0.127f }, { 0.41f, 0.285f, 0.1f }, { 0.535f, 0.386f, 0.16f } };
		for (int32 Blade = 0; Blade < 45; ++Blade)
		{
			const FVector3f Base = ClumpPoint(Random, 30.f);
			const float Out = FMath::Atan2(Base.Y, Base.X) + Random.FRandRange(-0.6f, 0.6f);
			AddBlade(Mesh, Base, Out, Random.FRandRange(95.f, 140.f), Random.FRandRange(2.f, 3.f), Random.FRandRange(0.3f, 0.6f), 3, Root,
				Tips[Random.RandHelper(UE_ARRAY_COUNT(Tips))]);
		}
		const FLinearColor Head(0.5f, 0.36f, 0.15f);
		for (int32 Stalk = 0; Stalk < 6; ++Stalk)
		{
			const FVector3f Base = ClumpPoint(Random, 22.f);
			const float Yaw = Random.FRandRange(0.f, 2.f * PI);
			const float Height = Random.FRandRange(125.f, 155.f);
			AddBlade(Mesh, Base, Yaw, Height, 0.8f, 0.15f, 2, Root, Head);
			const FVector3f Top = Base + FVector3f(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f) * 0.15f * Height + FVector3f(0.f, 0.f, Height * 0.96f);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				AddBlade(Mesh, Top - FVector3f(0.f, 0.f, 14.f), Yaw + Side * PI * 0.5f, 15.f, 1.6f, 0.f, 1, Head, Scaled(Head, 1.1f), 1.f);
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

	/**
	 * A ripe ear of grain from Base, rising on from its stalk and nodding over along Yaw in one smooth arc (Droop 1 turns it
	 * 120 degrees from upright, its tip pointing down past level): spindle-shaped, narrow where it leaves the stalk, fullest a third of the way along and drawn to a point,
	 * darker at its root than at its tip; bearded with Awns fine hairs from its upper half, fanning out past its tip. So it
	 * reads as a head of grain, not a flake. It sways with its stalk (vertex alpha 1 all along).
	 */
	void AddEar(FIronveilMeshBuilder& Mesh, FRandomStream& Random, const FVector3f& Base, float Yaw, float Length, float Width, float Droop, const FLinearColor& Color,
		int32 Awns)
	{
		const FVector3f Facing(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
		// Its width turned 40 degrees up from level, so it shows its shape from the side as well as from above.
		const FVector3f Across = (FVector3f(-Facing.Y, Facing.X, 0.f) * 0.77f + FVector3f::UpVector * 0.64f).GetSafeNormal();
		const FVector3f Normal = (FVector3f::UpVector * 0.75f + Facing * 0.25f).GetSafeNormal();
		// An arc of Length turning Bend from upright: no corner where it leaves the stalk, none along it.
		const float Bend = FMath::DegreesToRadians(120.f) * Droop;
		const float Radius = Length / Bend;
		auto SpineAt = [&](float T) { return Base + Facing * Radius * (1.f - FMath::Cos(Bend * T)) + FVector3f::UpVector * Radius * FMath::Sin(Bend * T); };
		auto TangentAt = [&](float T) { return Facing * FMath::Sin(Bend * T) + FVector3f::UpVector * FMath::Cos(Bend * T); };
		const FLinearColor Root = Scaled(Color, 0.72f);
		constexpr int32 Segments = 4;
		int32 PreviousLeft = INDEX_NONE;
		int32 PreviousRight = INDEX_NONE;
		for (int32 Step = 0; Step <= Segments; ++Step)
		{
			const float T = static_cast<float>(Step) / Segments;
			const FVector3f Spine = SpineAt(T);
			FLinearColor Shade = FMath::Lerp(Root, Color, T);
			Shade.A = 1.f;
			if (Step == Segments)
			{
				const int32 Point = Mesh.AddVertex(Spine, Normal, Shade);
				Mesh.AddTriangle(0, PreviousLeft, PreviousRight, Point, Facing);
				break;
			}
			const float Half = Width * 0.5f * FMath::Sin(PI * (0.08f + 0.92f * T));
			const int32 Left = Mesh.AddVertex(Spine - Across * Half, Normal, Shade);
			const int32 Right = Mesh.AddVertex(Spine + Across * Half, Normal, Shade);
			if (Step > 0)
			{
				Mesh.AddQuad(0, PreviousLeft, PreviousRight, Right, Left, Facing);
			}
			PreviousLeft = Left;
			PreviousRight = Right;
		}
		// The awns: each a hair 6 to 9 cm long from the ear's upper half, along the ear's line where it leaves it, fanned up
		// to 20 degrees to either side and lifted a little, so the beard stands out past the tip.
		FLinearColor Hair = Scaled(Color, 1.08f);
		Hair.A = 1.f;
		for (int32 Awn = 0; Awn < Awns; ++Awn)
		{
			const float T = 0.55f + 0.35f * (Awns > 1 ? static_cast<float>(Awn) / (Awns - 1) : 0.5f);
			const FVector3f From = SpineAt(T);
			const FVector3f Along = TangentAt(T);
			const float Fan = FMath::DegreesToRadians(Random.FRandRange(-20.f, 20.f));
			const FVector3f Turned(Along.X * FMath::Cos(Fan) - Along.Y * FMath::Sin(Fan), Along.X * FMath::Sin(Fan) + Along.Y * FMath::Cos(Fan), Along.Z);
			const FVector3f Direction = (Turned + FVector3f(0.f, 0.f, 0.35f)).GetSafeNormal();
			FVector3f Side = FVector3f::CrossProduct(Direction, FVector3f::UpVector);
			Side = Side.SizeSquared() > 0.01f ? Side.GetSafeNormal() : FVector3f(-Facing.Y, Facing.X, 0.f);
			const int32 Left = Mesh.AddVertex(From - Side * 0.2f, Normal, Hair);
			const int32 Right = Mesh.AddVertex(From + Side * 0.2f, Normal, Hair);
			const int32 End = Mesh.AddVertex(From + Direction * Random.FRandRange(6.f, 9.f), Normal, Hair);
			Mesh.AddTriangle(0, Left, Right, End, Facing);
		}
	}

	/**
	 * Ripe grain, as in the user's reference field (2026-12-14): a stool of golden stalks about a metre tall, each with its
	 * bearded ear nodding over at the top, and a few dry leaves round the foot. Thin and opaque; about 230 triangles a
	 * clump, a field of it a little more than a meadow's short and long grass together.
	 */
	void BuildGrain(FIronveilMeshBuilder& Mesh)
	{
		FRandomStream Random(304);
		const FLinearColor StalkRoot(0.19f, 0.15f, 0.06f);
		const FLinearColor StalkTips[] = { { 0.46f, 0.34f, 0.11f }, { 0.42f, 0.3f, 0.095f }, { 0.49f, 0.37f, 0.14f } };
		// About 12 per cent apart, so neighbouring ears differ.
		const FLinearColor Ears[] = { { 0.51f, 0.37f, 0.12f }, { 0.45f, 0.32f, 0.1f }, { 0.57f, 0.42f, 0.16f } };
		const int32 Stalks = 17;
		for (int32 Stalk = 0; Stalk < Stalks; ++Stalk)
		{
			const FVector3f Base = ClumpPoint(Random, 32.f);
			const float Yaw = Random.FRandRange(0.f, 2.f * PI);
			const float Height = Random.FRandRange(80.f, 106.f);
			const float Bend = Random.FRandRange(0.05f, 0.18f);
			const FLinearColor& Tip = StalkTips[Random.RandHelper(UE_ARRAY_COUNT(StalkTips))];
			AddBlade(Mesh, Base, Yaw, Height, 1.2f, Bend, 2, StalkRoot, Tip, 0.f, 0.4f);
			// The ear, from just under the stalk's square tip, nodding on over the way the stalk leans.
			const FVector3f Facing(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const FVector3f Top = Base + FVector3f(0.f, 0.f, Height * (1.f - 0.25f * Bend)) + Facing * Bend * Height;
			AddEar(Mesh, Random, Top - FVector3f(0.f, 0.f, 1.5f), Yaw, Random.FRandRange(12.f, 16.f), Random.FRandRange(2.f, 2.6f), Random.FRandRange(0.75f, 1.1f),
				Ears[Random.RandHelper(UE_ARRAY_COUNT(Ears))], 2);
		}
		// Dry leaves round the foot, paler toward their tips.
		for (int32 Leaf = 0; Leaf < 4; ++Leaf)
		{
			AddBlade(Mesh, ClumpPoint(Random, 22.f), Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(38.f, 58.f), Random.FRandRange(2.f, 2.6f), Random.FRandRange(0.5f, 0.8f),
				2, StalkRoot, FLinearColor(0.42f, 0.35f, 0.16f));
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
		// A small map's own ground (the slice) has only its levelled pads, none of the island's places.
		if (Geography.IsFlat())
		{
			return Out;
		}
		// Ground no levelled area marks: the palace's old gardens round its compound wall and the tea estate's slopes,
		// gone wild; the crash site's scrub; the relief camp's and the island ghat's trodden ground.
		Out.Add({ PalaceCenter, { 93.0, 86.0 }, EPlaceGround::Wild });
		Out.Add({ On(TeaGardens, { 1452.5, 1700.0 }), { 92.5, 100.0 }, EPlaceGround::Wild });
		Out.Add({ { 820.0, 1010.0 }, { 20.0, 14.0 }, EPlaceGround::Wild });
		// Old Town's garden: a mown lawn, inside the town's worked ground.
		Out.Add({ On(OldTown, TownGardenCenter), TownGardenHalf, EPlaceGround::Lawn });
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
		/** Ripe grain over a field's plots (0..1). */
		double Grain = 0.0;
		bool bEligible = false;
		bool bBare = false;
	};

	/**
	 * Ripe grain fills a field's plots (both fields, 2026-12-14, as in the user's reference): none on the bunds between
	 * them, which stay bare earth to walk, on the plot already cut, at the water or on a road.
	 */
	double GrainAt(const FIronveilMapGeography& Geography, const FVector2D& P, double Road)
	{
		if (!FIronveilMapGeography::IsPaddy(P) || FIronveilMapGeography::GetHarvestedPlot().ExpandBy(0.3).IsInside(P) || Geography.IsWater(P, 10.f))
		{
			return 0.0;
		}
		return FMath::SmoothStep(0.45, 0.9, FIronveilMapGeography::PaddyBundGap(P)) * FMath::SmoothStep(1.0, 2.0, Road);
	}

	FCoverTerms CoverTermsAt(const FIronveilMapKit& Kit, const TArray<FPlaceGround>& Places, const FVector2D& P, float Height)
	{
		const FIronveilMapGeography& Geography = Kit.Geography;
		FCoverTerms Terms;
		Terms.Road = Geography.RoadDistance(P);
		// Old Town, the port, the palace and the quarry are paved or bare, but for the town garden's lawn.
		const double Garden = FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::On(IronveilMapLayout::OldTown, IronveilMapLayout::TownGardenCenter),
			IronveilMapLayout::TownGardenHalf, 1.0);
		const double Paved = Geography.IsFlat() ? 0.0 : (1.0 - Garden) * FMath::Max3(FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::On(IronveilMapLayout::OldTown, { 1201.0, 1240.0 }), FVector2D(116.0, 108.0), 1.0),
			FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::On(IronveilMapLayout::Port, { 1487.0, 296.0 }), FVector2D(80.0, 58.0), 1.0),
			FMath::Max(FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::PalaceCenter, FVector2D(56.0, 49.0), 1.0),
				FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::QuarryCenter, FVector2D(41.0, 36.0), 1.0)));
		Terms.bBare = !Kit.IsFree(P, 0.4) || Terms.Road < 0.7 || Paved > 0.5;
		// A small map's crop stands where its own ground says, clear of the roads and tracks through it.
		Terms.Grain = Geography.IsFlat() ? Geography.FlatCropAt(P) * FMath::SmoothStep(1.0, 2.0, Terms.Road) : GrainAt(Geography, P, Terms.Road);

		const FLinearColor Ground = Geography.GroundWeights(P);
		Terms.Slope = Geography.SlopeAt(P);
		// The terrain material lays rock from about 28 degrees (a slope of 0.12 and up).
		const double Rock = FMath::Clamp((Terms.Slope - 0.12) * 8.0, 0.0, 1.0);
		const double Swamp = Geography.IsFlat() ? 0.0 : FIronveilMapGeography::SwampWeight(P, 30.0);
		Terms.Turf = (1.0 - Ground.R) * (1.0 - Ground.G) * (1.0 - Ground.B) * (1.0 - Ground.A) * (1.0 - Rock) * (1.0 - Swamp);
		Terms.MainEdge = !Geography.IsFlat() && P.Y > 400.0 && P.Y < 1120.0 ? FMath::Abs(P.X - FIronveilMapGeography::RiverCenter(P.Y)) - FIronveilMapGeography::RiverHalf(P.Y) : 1.0e6;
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

		// The island's hills (its high east) grow more meadow; a small map's own ground has no such hills, and its
		// ring of far hills must not draw the meadows away from the playable middle.
		Terms.Hill = Geography.IsFlat() ? 0.0 : FMath::SmoothStep(2400.0, 3600.0, static_cast<double>(Height));

		// The meadows: a warped (so it has no grid of its own), three-octave noise field, cut later at a share of the
		// open land. More on the hills, the slopes, by the river and in wild places; fewer round settlements, along the
		// roads and in the village.
		const FVector2D Warped = P + FVector2D(Perlin(P, 70.0, { 41.3, 7.9 }), Perlin(P, 70.0, { -13.1, 29.4 })) * 18.0;
		Terms.Meadow = 0.6 * Perlin(Warped, 120.0, { 3.7, 11.2 }) + 0.3 * Perlin(Warped, 55.0, { -8.4, 5.3 }) + 0.1 * Perlin(Warped, 23.0, { 17.6, -2.9 })
			+ 0.06 * (1.0 - FMath::SmoothStep(30.0, 90.0, Terms.MainEdge)) + 0.08 * Terms.Hill + (Geography.IsFlat() ? 0.0 : 0.06 * FMath::SmoothStep(0.02, 0.08, Terms.Slope))
			+ 0.12 * Terms.Wild - 0.12 * Terms.Village - (Geography.IsFlat() ? 0.0 : 0.15 * (1.0 - FMath::SmoothStep(20.0, 60.0, Terms.WorkedGap)))
			- 0.06 * (1.0 - FMath::SmoothStep(8.0, 25.0, Terms.Road));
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


	FColor GroundCoverAt(const FIronveilMapKit& Kit, const FCoverTerms& Terms, const FCoverThresholds& Cut, const FVector2D& P, float Height)
	{
		// The fields are reserved ground (nothing else stands in them), so their grain comes before the bare test.
		if (Terms.Grain > 0.0)
		{
			return FColor(0, 0, 0, CoverByte(Terms.Grain));
		}
		if (Terms.bBare || Height < 12.f)
		{
			return FColor(0, 0, 0, 0);
		}
		const FIronveilMapGeography& Geography = Kit.Geography;
		// Breaks along the banks (where people and cattle come down to the water), about a third of their length.
		const double Gaps = FMath::SmoothStep(-0.15, 0.05, Perlin(P, 40.0, { 61.7, -23.3 }));

		// Trees: thinner grass in a crown's shade, long grass round the foot of the trunk, none through it.
		double Crown = 0.0;
		const double Trunk = Kit.DistanceToTree(P, 20.0, &Crown);
		const double TrunkClear = FMath::SmoothStep(0.6, 1.2, Trunk);
		const double Shade = Crown > 0.0 && Trunk < Crown ? 1.0 - 0.5 * (1.0 - FMath::SmoothStep(0.35, 0.9, Trunk / Crown)) : 1.0;
		// In a wood (several trunks within 9 m) the floor lies in shade and needles: thin grass and no long tufts.
		const double Wood = FMath::SmoothStep(2.5, 5.5, static_cast<double>(Kit.TreesWithin(P, 9.0)));
		const double TreeFoot = FMath::SmoothStep(0.8, 1.5, Trunk) * (1.0 - FMath::SmoothStep(1.5, 4.0, Trunk)) * (1.0 - Wood);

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

		// A small map's lawns grow right up to its buildings: its own baked wear already bares the ground where feet go
		// (vegetation review, Round 7, 2026-12-22: no grass at all within 15 m of any building).
		const double LawnClear = Geography.IsFlat() ? 1.0 : Terms.PlaceClear;
		// No lawn tufts standing on a small map's leaf litter; they keep to its glades (vegetation review 10, 2026-12-22).
		const double OffLitter = 1.0 - Geography.FlatLitterAt(P);
		// A small map's tufts thin on its mown yards and gather in its rough patches (slice review 11, 2026-12-22: tufts
		// spread evenly over every lawn).
		const double Rough = Geography.HasFlatData() ? FMath::Clamp(0.3 + 1.6 * Geography.FlatDataAt(P).X, 0.0, 1.0) : 1.0;
		const double Short = Terms.Turf * Terms.ShoreClear * RoadShort * Shade * TrunkClear * (1.0 - 0.75 * Wood) * OffLitter * Rough
			* FMath::Max(FMath::Max(0.85 * Meadow * LawnClear, 0.6 * Bank * HardClear), FMath::Max3(0.5 * PondBank * HardClear, 0.5 * FieldEdge * LawnClear, 0.6 * Terms.Lawn));
		const double MeadowTall = TrunkClear * Terms.ShoreClear * (1.0 - Terms.Lawn) * (1.0 - Wood) * FMath::Max(
			Terms.Turf * RoadTall * FMath::Max(FMath::Max3(0.75 * Core * Meadow * Terms.PlaceClear, 0.7 * Bank * Gaps * HardClear, 0.55 * FieldEdge * Terms.PlaceClear),
				FMath::Max(0.45 * PondBank * Gaps * HardClear, 0.6 * TreeFoot * Meadow * Terms.PlaceClear)),
			0.55 * Dune * (1.0 - Ground.R) * (1.0 - Ground.B) * Terms.PlaceClear * RoadTall);
		// A small map's own long grass along its walls, fences and field margins (slice review 4, 2026-12-22).
		const double EdgeTall = Geography.IsFlat() ? 0.7 * Geography.FlatTallAt(P) * Terms.Turf * TrunkClear * Terms.PlaceClear * (1.0 - Wood) : 0.0;
		const double Tall = FMath::Max(MeadowTall, EdgeTall);
		const double Flowers = Terms.Turf * Terms.ShoreClear * Terms.PlaceClear * RoadShort * Meadow * Drift * 0.6 * (1.0 - Terms.Hill) * Shade * TrunkClear * (1.0 - Terms.Lawn) * (1.0 - Wood);
		return FColor(CoverByte(Short), CoverByte(Tall), CoverByte(Flowers), 0);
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
		{ TEXT("SM_BD_Grain"), TEXT("MI_BD_Grain"), &BuildGrain },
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

UStaticMesh* IronveilMapFoliage::BuildStrawGrass(UTexture2D* Macro, const FString& Root)
{
	// Its own matte material: in the grass's sheen the straw reflected the pale sky and read cream rather than golden
	// (round 12, 2026-12-22: sRGB 197, 182, 149 in sun against 153, 120, 64 asked).
	UMaterial* const Material = Macro ? MakeGrassMaterial(Macro, Root, TEXT("M_SL_StrawGrass"), 0.06f, 0.95f) : nullptr;
	if (!Material)
	{
		return nullptr;
	}
	FIronveilMeshBuilder Clump;
	BuildStraw(Clump);
	UStaticMesh* const Mesh = IronveilMeshAssets::SaveStaticMesh(Root / TEXT("SM_SL_StrawGrass"), { &Clump }, { 1.f }, { Material }, EIronveilMeshCollision::None);
	UE_LOG(LogIronveilContent, Display, TEXT("  SM_SL_StrawGrass: %d triangles."), Clump.NumTriangles());
	return Mesh;
}

void IronveilMapFoliage::BakeGroundCover(const FIronveilMapKit& Kit, const TArray<UStaticMesh*>& Meshes, AIronveilGroundCover& Cover, double MeadowShare, double TallShare,
	double GrainScale, double GrainDensity)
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
	Cut.CoreLow = Quantile(Meadows, 1.0 - TallShare - 0.03);
	Cut.CoreHigh = Quantile(Meadows, 1.0 - TallShare + 0.03);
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
		// Grain: close enough that the stools meet into one standing crop at eye height.
		{ 1.9f, 0.85f, 1.15f, 5500.f, 2400.f },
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
		// A small map's lawn two-thirds closer, so its patches hold 5 to 6 clumps a square metre, and drawn less far to pay
		// for it (vegetation review, Round 7, 2026-12-22: 6 m stretches of bare lawn at the player's feet).
		if (Index == static_cast<int32>(ECover::Grass) && Kit.Geography.IsFlat())
		{
			Kind.Density *= 1.67f;
			Kind.Distance = 2800.f;
		}
		if (Index == static_cast<int32>(ECover::Grain))
		{
			Kind.Density *= static_cast<float>(GrainDensity);
			Kind.MinScale *= static_cast<float>(GrainScale);
			Kind.MaxScale *= static_cast<float>(GrainScale);
		}
		// Grass and flowers in clumps (slice reviews 4 and 5, 2026-12-22: tufts spread evenly over the lawn read as
		// generated), the tall grass most; the crop stays even. The short grass gathered further, into patches a few
		// metres across with bare lawn between (slice review 6): as many clumps, so it costs no more to draw.
		Kind.Clumping = Index == static_cast<int32>(ECover::TallGrass) ? 2.5f : (Index == static_cast<int32>(ECover::Grain) ? 0.f : (Index == static_cast<int32>(ECover::Flowers) ? 1.5f : 2.f));
	}

	// A picture of where each kind grows (Saved/BengalDelta_GroundCover.png, north up, not in source control), to judge
	// the placement outside the editor: short grass light green, tall grass dark green, flowers pink, grain gold, bare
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
				Color = FMath::Lerp(Color, FLinearColor(0.85f, 0.68f, 0.2f), Value.A / 255.f);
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
	UE_LOG(LogIronveilContent, Display, TEXT("Ground cover: %d x %d points; of the land, grass on %.0f%%, tall grass %.0f%%, flowers %.1f%%, grain %.1f%%; meadows over %.0f%% of the open land."),
		Points, Points, Covered[0] * LandShare, Covered[1] * LandShare, Covered[2] * LandShare, Covered[3] * LandShare, MeadowShare * 100.0);
}

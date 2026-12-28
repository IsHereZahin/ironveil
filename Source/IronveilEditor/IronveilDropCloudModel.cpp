#include "IronveilDropCloudModel.h"

#include "Drop/IronveilDropClouds.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"
#include "Math/RandomStream.h"

namespace IronveilDropCloudModelDetail
{
	using FPin = FIronveilMaterialPin;
	using ECloudData = UIronveilDropClouds::EData;

	/** The block of cloud, laid over and over: how wide (cm), and how many clouds in it. Seen from 205 m, it never repeats in a picture. */
	constexpr float Block = 42000.f;
	constexpr int32 Clouds = 12;
	/** Half the width of a cloud's largest heap, from the smallest cloud to the largest (cm). */
	constexpr float Smallest = 1500.f;
	constexpr float Largest = 2400.f;
	/** Of a heap's square picture so much of the height is used, above and below its middle: the rest is empty air (TALL in BuildDropClouds.py, which leaves it so). */
	constexpr float HeapHeight = 0.64f;
	/** The two in the player's own way (UIronveilDropClouds::StandInTheWay): half their width, and which picture. */
	const FVector2f OwnHeaps[] = { FVector2f(1400.f, 1.f), FVector2f(1600.f, 3.f) };

	/**
	 * The heaps a cloud is joined of, in shares of its largest: how far along the cloud each stands, and how wide it is. Alone,
	 * each was a ball of cotton (drop gate 3, 2026-12-27); a heap's width apart, they were three in a row (the drop's world, round 3).
	 */
	const FVector2f CloudParts[] = { FVector2f(0.f, 1.f), FVector2f(0.74f, 0.62f), FVector2f(-0.66f, 0.5f) };
	/** How far under a heap's middle its foot is, in halves of its width (FOOT in BuildDropClouds.py): a cloud's heaps stand on one level. */
	constexpr float HeapFoot = 0.27f;
	/** The layer reaches so far over and under its middle (cm): UIronveilDropClouds' share of the 250 m the plane flies at. */
	constexpr float LayerHalf = 1125.f;

	/** How far apart two places in the block are, across its edges as well (in blocks). */
	float ApartInBlock(const FVector2f& A, const FVector2f& B)
	{
		const FVector2f Off(FMath::Abs(A.X - B.X), FMath::Abs(A.Y - B.Y));
		return FVector2f(FMath::Min(Off.X, 1.f - Off.X), FMath::Min(Off.Y, 1.f - Off.Y)).Size();
	}

	/**
	 * Evenly over the block and across its edges, 0 to 1 either way: each goes where it is farthest from those there are, the
	 * best of some tries. Thrown at random they stood in clumps with holes to fall through; of 24 tries some came within 74 m of
	 * each other and made one row, of 60 none within 95 m.
	 */
	TArray<FVector2f> SpreadClouds(FRandomStream& Random)
	{
		constexpr int32 Tries = 60;
		TArray<FVector2f> Places;
		while (Places.Num() < Clouds)
		{
			FVector2f Best = FVector2f::ZeroVector;
			float BestRoom = -1.f;
			for (int32 Try = 0; Try < Tries; ++Try)
			{
				const FVector2f At(Random.FRand(), Random.FRand());
				float Room = 2.f;
				for (const FVector2f& Other : Places)
				{
					Room = FMath::Min(Room, ApartInBlock(At, Other));
				}
				if (Room > BestRoom)
				{
					Best = At;
					BestRoom = Room;
				}
			}
			Places.Add(Best);
		}
		return Places;
	}

	/** How high in the layer each cloud stands, -1 to 1: every one on a level of its own, neighbours as far apart in height as may be, or they make a row. */
	TArray<float> SpreadLevels(const TArray<FVector2f>& Places)
	{
		constexpr float Near = 13000.f / Block;
		TArray<float> Free;
		for (int32 Level = 0; Level < Places.Num(); ++Level)
		{
			Free.Add((Level + 0.5f) / Places.Num() * 2.f - 1.f);
		}
		TArray<float> Levels;
		for (int32 Index = 0; Index < Places.Num(); ++Index)
		{
			int32 Best = 0;
			float BestApart = -1.f;
			for (int32 Try = 0; Try < Free.Num(); ++Try)
			{
				float Apart = 2.f;
				for (int32 Other = 0; Other < Index; ++Other)
				{
					Apart = ApartInBlock(Places[Index], Places[Other]) < Near ? FMath::Min(Apart, FMath::Abs(Free[Try] - Levels[Other])) : Apart;
				}
				if (Apart > BestApart + UE_KINDA_SMALL_NUMBER)
				{
					Best = Try;
					BestApart = Apart;
				}
			}
			Levels.Add(Free[Best]);
			Free.RemoveAt(Best);
		}
		return Levels;
	}

	/** Channel 0: the corner, -1 to 1. 1: where in the block. 2: how high in the layer, -1 to 1, and half the width. 3: which picture, and 1 or 2 for the player's own two. */
	void AddHeap(FIronveilMeshBuilder& Mesh, const FVector2f& Place, float Up, float Half, int32 Picture, float Own)
	{
		int32 Corners[4];
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			const FVector2f At(Corner == 0 || Corner == 3 ? -1.f : 1.f, Corner < 2 ? -1.f : 1.f);
			// Standing in the block, so that the box round the mesh is the block's.
			const FVector3f Rest((Place.X - 0.5f) * Block, (Place.Y - 0.5f) * Block + At.X * Half, At.Y * HeapHeight * Half);
			Corners[Corner] = Mesh.AddVertex(Rest, FVector3f::UpVector, FLinearColor::White, At);
			Mesh.SetData(Corners[Corner], Place);
			Mesh.SetChannel(2, Corners[Corner], FVector2f(Up, Half));
			Mesh.SetChannel(3, Corners[Corner], FVector2f(static_cast<float>(Picture % 4), Own));
		}
		Mesh.AddQuad(0, Corners[0], Corners[1], Corners[2], Corners[3], FVector3f(-1.f, 0.f, 0.f));
	}

	bool SaveMesh(UMaterial* Material)
	{
		FRandomStream Random(5);
		FIronveilMeshBuilder Mesh(1);
		const TArray<FVector2f> Places = SpreadClouds(Random);
		const TArray<float> Levels = SpreadLevels(Places);
		for (int32 Index = 0; Index < Places.Num(); ++Index)
		{
			const float Half = Random.FRandRange(Smallest, Largest);
			const float Bearing = Random.FRandRange(0.f, UE_TWO_PI);
			const FVector2f Way = FVector2f(FMath::Cos(Bearing), FMath::Sin(Bearing)) * (Half / Block);
			for (int32 Part = 0; Part < static_cast<int32>(UE_ARRAY_COUNT(CloudParts)); ++Part)
			{
				// The smaller ones let down until their feet are level with the largest one's.
				const float Up = Levels[Index] - HeapFoot * Half * (1.f - CloudParts[Part].Y) / LayerHalf;
				AddHeap(Mesh, Places[Index] + Way * CloudParts[Part].X, Up, Half * CloudParts[Part].Y, Index + Part * 3, 0.f);
			}
		}
		for (int32 Own = 0; Own < static_cast<int32>(UE_ARRAY_COUNT(OwnHeaps)); ++Own)
		{
			AddHeap(Mesh, FVector2f(0.5f, 0.5f), 0.f, OwnHeaps[Own].X, static_cast<int32>(OwnHeaps[Own].Y), Own + 1.f);
		}
		return IronveilMeshAssets::SaveStaticMesh(TEXT("/Game/Items/Models/SM_Drop_Puffs"), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None,
			FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true) != nullptr;
	}

	/**
	 * Where a heap's corner is, from the eye. Every heap is taken from the block nearest to the eye. Shows: there is less of
	 * it the farther off it is, and none right before the eye, where it would be a grey sheet over the picture. Light: how
	 * much of the picture's light from the right and from the left counts, the rest being that from above.
	 */
	const TCHAR* const HeapCode = TEXT(R"(
float3 Layer = Ray - Rest;
float3 Middle;
float There = 1.0;
if (Kind.y < 0.5)
{
	float2 At0 = Layer.xy + Place * Block;
	Middle = float3(At0 - Block * floor(At0 / Block + 0.5), Layer.z + Size.x * Spread);
}
else
{
	Middle = Layer + (Kind.y < 1.5 ? First : Second);
	There = smoothstep(0.0, 0.4, Clock - Since);
}
float3 Right = ResolvedView.ViewRight;
float3 Up = ResolvedView.ViewUp;
Shows = There * (1.0 - smoothstep(15000.0, 20500.0, length(Middle))) * smoothstep(400.0, 1500.0, dot(Middle, ResolvedView.ViewForward));
float Aside = dot(ToSun, Right);
float3 From = float3(max(Aside, 0.0) + 0.15, max(-Aside, 0.0) + 0.15, max(dot(ToSun, Up), 0.0) + 0.35);
Light = From.xy / (From.x + From.y + From.z);
return Shows > 0.004 ? Middle + (Right * At.x + Up * (At.y * Height)) * Size.y : Middle;)");

	/** M_DropPuffs: unlit, since the heaps' light and shade are in their picture; its colours are cloud's in this map's low sun and blue shade. */
	UMaterial* MakeMaterial(UTexture2D* Puffs)
	{
		UMaterial* const Material = Puffs ? IronveilMapMaterials::New(TEXT("/Game/Items/Sheets"), TEXT("M_DropPuffs")) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		Material->NumCustomizedUVs = 3;
		FIronveilMaterialGraph Graph(*Material);
		auto Data = [&Graph](const TCHAR* Name, ECloudData Index, int32 Offset = 0) { return Graph.CustomData(Name, static_cast<int32>(Index) + Offset); };
		auto Three = [&](const TCHAR* X, const TCHAR* Y, const TCHAR* Z, ECloudData First) { return Graph.Append(Graph.Append(Data(X, First), Data(Y, First, 1)), Data(Z, First, 2)); };
		const FVector ToSun = -IronveilMapArt::SunRotation.Vector();

		const FPin At = Graph.TexCoord(0);
		const FPin Kind = Graph.TexCoord(3);
		const FPin Ray = Graph.CameraRelativePosition();
		const FPin Heap = Graph.Custom(HeapCode,
			{ { TEXT("Ray"), Ray }, { TEXT("Rest"), Graph.LocalToWorldVector(Graph.MeshPosition()) }, { TEXT("At"), At }, { TEXT("Place"), Graph.TexCoord(1) }, { TEXT("Size"), Graph.TexCoord(2) },
				{ TEXT("Kind"), Kind }, { TEXT("Block"), Graph.Scalar(Block) }, { TEXT("Height"), Graph.Scalar(HeapHeight) }, { TEXT("Spread"), Data(TEXT("Spread"), ECloudData::Spread) },
				{ TEXT("First"), Three(TEXT("FirstX"), TEXT("FirstY"), TEXT("FirstZ"), ECloudData::First) }, { TEXT("Second"), Three(TEXT("SecondX"), TEXT("SecondY"), TEXT("SecondZ"), ECloudData::Second) },
				{ TEXT("Clock"), Graph.Time() }, { TEXT("Since"), Data(TEXT("Since"), ECloudData::Since) },
				{ TEXT("ToSun"), Graph.Mask(Graph.Color(FLinearColor(static_cast<float>(ToSun.X), static_cast<float>(ToSun.Y), static_cast<float>(ToSun.Z))), true, true, true) } },
			3, { { TEXT("Shows"), 1 }, { TEXT("Light"), 2 } });
		Graph.Output(Graph.Custom(TEXT("return Heap - Ray;"), { { TEXT("Heap"), Heap }, { TEXT("Ray"), Ray } }, 3), MP_WorldPositionOffset);
		// The four pictures lie two by two; a hair inside each, or its neighbour shows along its edge.
		Graph.Output(Graph.Custom(TEXT("float2 In = float2(At.x, -At.y * Height) * 0.498 + 0.5; return (In + float2(fmod(Kind.x, 2.0), floor(Kind.x * 0.5 + 0.01))) * 0.5;"),
			{ { TEXT("At"), At }, { TEXT("Height"), Graph.Scalar(HeapHeight) }, { TEXT("Kind"), Kind } }, 2), MP_CustomizedUVs0);
		const FPin Light = FPin{ Heap.Expression, 2 };
		Graph.Output(Graph.Append(FPin{ Heap.Expression, 1 }, Graph.Mask(Light, true, false)), MP_CustomizedUVs1);
		Graph.Output(Graph.Append(Graph.Mask(Light, false, true), Graph.Scalar(0.f)), MP_CustomizedUVs2);

		// In the pixels the channels are what the corners handed on.
		const FPin Handed = Graph.TexCoord(1);
		const FPin FromLeft = Graph.TexCoord(2);
		const FPin Picture = Graph.TextureParameter(TEXT("Puffs"), Puffs, Graph.TexCoord(0));
		Graph.Output(Graph.Custom(TEXT("float Lit = dot(Picture, float3(Handed.y, FromLeft.x, 1.0 - Handed.y - FromLeft.x)); return lerp(float3(0.24, 0.29, 0.37), float3(0.87, 0.84, 0.78), saturate((Lit - 0.24) / 0.5));"),
			{ { TEXT("Picture"), Picture }, { TEXT("Handed"), Handed }, { TEXT("FromLeft"), FromLeft } }, 3), MP_EmissiveColor);
		Graph.Output(Graph.Custom(TEXT("return Alpha * Handed.x * 0.62;"), { { TEXT("Alpha"), FPin{ Picture.Expression, 4 } }, { TEXT("Handed"), Handed } }, 1), MP_Opacity);
		return IronveilMapMaterials::Finish(Material, Graph);
	}
}

bool IronveilDropCloudModel::Build(UTexture2D* Puffs)
{
	using namespace IronveilDropCloudModelDetail;

	UMaterial* const Look = MakeMaterial(Puffs);
	const bool bSaved = Look && SaveMesh(Look);
	UE_LOG(LogIronveilContent, Display, TEXT("Drop clouds: %s, %d of %d heaps, and %d in the player's way."), bSaved ? TEXT("saved") : TEXT("not saved"), Clouds, static_cast<int32>(UE_ARRAY_COUNT(CloudParts)), static_cast<int32>(UE_ARRAY_COUNT(OwnHeaps)));
	return bSaved;
}

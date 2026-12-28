#include "IronveilMapKit.h"
#include "IronveilMapShowcase.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Core/IronveilCollision.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "Drop/IronveilDepartureScene.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "GameFramework/PlayerStart.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapFittings.h"
#include "IronveilMapFoliage.h"
#include "IronveilMapGeography.h"
#include "IronveilMapHouseParts.h"
#include "IronveilMapFar.h"
#include "IronveilMapMerge.h"
#include "IronveilMapProps.h"
#include "IronveilMapWallArt.h"
#include "IronveilMeshBuilder.h"
#include "Items/ItemPickup.h"

namespace
{
	constexpr double CellMetres = 200.0;
	constexpr double ReserveCellMetres = 50.0;
	constexpr double TreeCellCm = 2000.0;
	/** Metres: as much as a DarkFoot reaches at the most, so those over a place lie in its cell or in one beside it. */
	constexpr double DarkFootCell = 4.0;
	/** The open ground kept round every building (metres), so trees and scattered things leave a way past it. */
	constexpr double StructureMargin = 2.0;
	/** How much of two neighbouring crowns' reach their trunks keep apart: in a copse their crowns meet, never merge. */
	constexpr double TreeCrownShare = 0.65;
	// Windows run from 85 cm to 2.5 m and are 1.5 m wide, so a player can vault in and out through them (tucked, the
	// body is 1.2 m tall; see UIronveilCharacterMovementComponent's vault) and the camera can look out past their frames.
	constexpr float WindowSill = 85.f;
	constexpr float WindowHead = 250.f;
	constexpr float WindowWidth = 150.f;
	/**
	 * Every door, outside and between rooms: 1.5 by 2.5 m. The camera follows 2.6 m behind the player, 50 cm over the
	 * right shoulder and up to 2.4 m high when looking down, so a narrower or lower door would catch it on the jamb or
	 * the head and push it in on to the player's back; two can pass in it.
	 */
	constexpr float MapDoorWidth = 150.f;
	constexpr float MapDoorHeight = 250.f;
	/** Pickups float this far above what they rest on. */
	constexpr float MapPickupHeight = 45.f;
	/** Map loot comes back this long after it is taken (the elimination modes; the battle royale will not refill). */
	constexpr float MapPickupRespawnSeconds = 90.f;
	/** PlayerStart capsules are centred about this far above the floor. */
	constexpr float MapSpawnHeight = 100.f;

	float CullDistance(EMapCull Cull)
	{
		switch (Cull)
		{
		case EMapCull::Building: return 65000.f;
		// Trees out to 600 m (their far LOD is a few hundred triangles), so the island seen from a hill or from the air
		// is wooded, not bare.
		case EMapCull::Tree: return 60000.f;
		case EMapCull::Prop: return 18000.f;
		case EMapCull::Small: return 11000.f;
		case EMapCull::Grass: return 5000.f;
		default: return 0.f;
		}
	}

	/**
	 * What the match's start may leave out of the picture where it stands behind the bunker's hill: houses, props and undergrowth, whose
	 * absence nobody sees from there. Not the trees and what is always drawn: those stand over the hill, against the sky.
	 */
	bool MayBeLeftOut(EMapCull Cull)
	{
		return Cull != EMapCull::Tree && Cull != EMapCull::Never;
	}

	FIntPoint CellOf(const FVector& World)
	{
		const FVector2D Metres = FIronveilMapGeography::MapFromWorld2D(FVector2D(World));
		return FIntPoint(FMath::FloorToInt(Metres.X / CellMetres), FMath::FloorToInt(Metres.Y / CellMetres));
	}

	FIntPoint ReserveCellOf(const FVector2D& Metres)
	{
		return FIntPoint(FMath::FloorToInt(Metres.X / ReserveCellMetres), FMath::FloorToInt(Metres.Y / ReserveCellMetres));
	}

	/** A map-metre direction for a part's yaw: UE yaw turns local X from north (+X) toward east (+Y). */
	FVector2D YawToMetres(float Yaw)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		return FVector2D(FMath::Sin(Radians), FMath::Cos(Radians));
	}
}

FMapFrame FMapFrame::Child(const FVector& LocalOrigin, float LocalYaw) const
{
	return FMapFrame(FTransform(FRotator(0.f, LocalYaw, 0.f), LocalOrigin) * Transform);
}

FIronveilMapKit::FIronveilMapKit(const FIronveilMapGeography& InGeography, const IronveilMapArt::FLibrary& InArt, FIronveilMapMarks& InMarks)
	: Geography(InGeography)
	, Art(InArt)
	, Marks(InMarks)
{
}

void FIronveilMapKit::Add(const FGroupKey& Key, const FTransform& Transform)
{
	if (!Key.Mesh || (bMerging && Merge(Key, Transform)))
	{
		return;
	}
	if (bMerging)
	{
		MergeOthers.Add(Key.Mesh->GetBoundingBox().TransformBy(Transform));
	}
	Groups.FindOrAdd(Key).Add(Transform);
}

bool FIronveilMapKit::Merge(const FGroupKey& Key, const FTransform& Transform)
{
	EMapMesh Shape = EMapMesh::Cube;
	if (Key.Mesh == Art.Mesh(EMapMesh::Cylinder))
	{
		Shape = EMapMesh::Cylinder;
	}
	else if (Key.Mesh == Art.Mesh(EMapMesh::Prism))
	{
		Shape = EMapMesh::Prism;
	}
	else if (Key.Mesh != Art.Mesh(EMapMesh::Cube))
	{
		return false;
	}
	// Only the walls' look, which projects its pattern by the world's axes: glass, roofs and the rest read the part's
	// own axes or its mesh's UVs, which a merged mesh no longer has.
	const UMaterial* Base = Key.Material ? Key.Material->GetBaseMaterial() : nullptr;
	if (!Base || Base->GetFName() != FName(TEXT("M_BD_Surface")) || Key.bHidden)
	{
		return false;
	}
	MergePieces.Add({ Shape, Key.Material, Transform });
	if (Key.Collision != EMapCollision::None)
	{
		FGroupKey Hidden = Key;
		Hidden.Material = nullptr;
		Hidden.bHidden = true;
		Hidden.bCastShadow = false;
		Groups.FindOrAdd(Hidden).Add(Transform);
	}
	return true;
}

void FIronveilMapKit::BeginMerge(const FString& Root, const FString& Name)
{
	ensureMsgf(!bMerging, TEXT("BeginMerge(%s) inside the merge of %s"), *Name, *MergeName);
	bMerging = true;
	MergeRoot = Root;
	MergeName = Name;
	MergePieces.Reset();
	MergeOthers.Reset();
	MergeRooms.Reset();
}

void FIronveilMapKit::InsideRoom(const FMapFrame& In, const FBox& Local, bool bUnderRoof)
{
	if (bMerging)
	{
		MergeRooms.Add({ In.Transform, Local, bUnderRoof });
	}
}

void FIronveilMapKit::EndMerge()
{
	bMerging = false;
	const TArray<FMergePiece> Pieces = MoveTemp(MergePieces);
	MergePieces.Reset();
	const TArray<FBox> Others = MoveTemp(MergeOthers);
	MergeOthers.Reset();
	if (Pieces.Num() == 0)
	{
		return;
	}
	IronveilMapMerge::FParts Scene;
	Scene.Geography = &Geography;
	Scene.Others = Others;
	for (const FMergeRoom& Room : MergeRooms)
	{
		Scene.Rooms.Add({ Room.Frame, Room.Box, Room.bUnderRoof });
	}
	MergeRooms.Reset();
	for (const FMergePiece& Piece : Pieces)
	{
		Scene.Pieces.Add({ Piece.Shape, Piece.Material, Piece.Transform });
	}
	IronveilMapMerge::FDrawn Drawn;
	IronveilMapMerge::Draw(Scene, Drawn);
	const int32 Finishes = Drawn.Materials.Num();
	IronveilMapFar::Thin(Drawn);
	UStaticMesh* Mesh = IronveilMapMerge::Save(MergeRoot / FString::Printf(TEXT("SM_%s"), *MergeName), Drawn);
	if (!Mesh)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Merge %s: the mesh could not be saved."), *MergeName);
		return;
	}
	UStaticMesh* Shadow = IronveilMapFar::SaveShadow(MergeRoot / FString::Printf(TEXT("SM_%s_Shadow"), *MergeName), Drawn);
	MergedMeshes.Add({ Mesh, Shadow, Drawn.Origin, MergeName });
	UE_LOG(LogIronveilContent, Display, TEXT("Merge %s: %d parts in %d finishes, %d triangles near, %d in the middle, %d far."), *MergeName, Pieces.Num(), Finishes,
		Drawn.LODs[0].NumTriangles(), Drawn.LODs[1].NumTriangles(), Drawn.LODs[2].NumTriangles());
}

void FIronveilMapKit::Box(EMapSurface Look, const FVector& Center, const FVector& Size, const FQuat& Rotation, EMapCollision Collision, EMapCull Cull)
{
	FGroupKey Key;
	Key.Mesh = Art.Mesh(EMapMesh::Cube);
	const bool bUnseen = Collision == EMapCollision::Invisible || Collision == EMapCollision::Railing;
	Key.Material = bUnseen ? nullptr : Art.Surface(Look);
	Key.Collision = Collision;
	// Big pieces stay drawn from far away; small ones cast no shadow.
	const float Largest = Size.GetMax();
	Key.Cull = Largest > 2500.f && Cull == EMapCull::Building ? EMapCull::Never : Cull;
	Key.bCastShadow = Largest > 60.f && !bUnseen;
	Key.Cell = CellOf(Center);
	Add(Key, FTransform(Rotation, Center, Size / 100.f));
}

void FIronveilMapKit::Box(const FMapFrame& Frame, EMapSurface Look, const FVector& LocalCenter, const FVector& Size, const FQuat& LocalRotation, EMapCollision Collision, EMapCull Cull)
{
	Box(Look, Frame.World(LocalCenter), Size, Frame.Rotation(LocalRotation), Collision, Cull);
}

void FIronveilMapKit::Finish(const FMapFrame& Frame, EMapSurface Look, const FVector& LocalCenter, const FVector& Size, EMapCull Cull)
{
	FGroupKey Key;
	Key.Mesh = Art.Mesh(EMapMesh::Cube);
	Key.Material = Art.Surface(Look);
	Key.Collision = EMapCollision::None;
	Key.Cull = Cull;
	Key.bCastShadow = false;
	const FVector Center = Frame.World(LocalCenter);
	Key.Cell = CellOf(Center);
	Add(Key, FTransform(Frame.Rotation(), Center, Size / 100.f));
}

void FIronveilMapKit::Solid(const FMapFrame& Frame, const FVector& LocalCenter, const FVector& Size, const FQuat& LocalRotation, EMapCull Cull)
{
	FGroupKey Key;
	Key.Mesh = Art.Mesh(EMapMesh::Cube);
	Key.Collision = EMapCollision::Block;
	Key.Cull = Cull;
	Key.bCastShadow = false;
	Key.bHidden = true;
	const FVector Center = Frame.World(LocalCenter);
	Key.Cell = CellOf(Center);
	Groups.FindOrAdd(Key).Add(FTransform(Frame.Rotation(LocalRotation), Center, Size / 100.f));
}

void FIronveilMapKit::CameraPane(const FMapFrame& Frame, const FVector& LocalCenter, const FVector& Size)
{
	StopCameras(Frame, LocalCenter, Size, EMapCollision::CameraPane);
}

void FIronveilMapKit::CameraSolid(const FMapFrame& Frame, const FVector& LocalCenter, const FVector& Size)
{
	StopCameras(Frame, LocalCenter, Size, EMapCollision::CameraSolid);
}

void FIronveilMapKit::StopCameras(const FMapFrame& Frame, const FVector& LocalCenter, const FVector& Size, EMapCollision Collision)
{
	FGroupKey Key;
	Key.Mesh = Art.Mesh(EMapMesh::Cube);
	Key.Collision = Collision;
	Key.Cull = EMapCull::Prop;
	Key.bCastShadow = false;
	Key.bHidden = true;
	const FVector Center = Frame.World(LocalCenter);
	Key.Cell = CellOf(Center);
	Groups.FindOrAdd(Key).Add(FTransform(Frame.Rotation(), Center, Size / 100.f));
}

void FIronveilMapKit::Cylinder(EMapSurface Look, const FVector& Center, float Diameter, float Height, const FQuat& Rotation, EMapCollision Collision, EMapCull Cull)
{
	FGroupKey Key;
	Key.Mesh = Art.Mesh(EMapMesh::Cylinder);
	Key.Material = Art.Surface(Look);
	Key.Collision = Collision;
	Key.Cull = FMath::Max(Diameter, Height) > 2500.f && Cull == EMapCull::Building ? EMapCull::Never : Cull;
	Key.bCastShadow = FMath::Max(Diameter, Height) > 60.f;
	Key.Cell = CellOf(Center);
	Add(Key, FTransform(Rotation, Center, FVector(Diameter, Diameter, Height) / 100.f));
}

bool FIronveilMapKit::Allow(const FString& Kind, int32 Limit)
{
	int32& Count = Allowed.FindOrAdd(Kind);
	if (Count >= Limit)
	{
		++Refused.FindOrAdd(Kind);
		return false;
	}
	++Count;
	return true;
}

EMapMesh FIronveilMapKit::ApprovedPlant(EMapMesh Kind)
{
	// The garden trees have no design of their own: the spreading tree and the upright tree stand in for them. Since
	// 2026-12-21 the map is temperate autumn country (the owner's gameplay reference), so the tropical plants are no longer
	// grown: the coconut palms stand as tall pines and firs, the bamboo clumps as firs and the bananas as dead snags.
	switch (Kind)
	{
	case EMapMesh::Cherry:
		return EMapMesh::TreeRain;
	case EMapMesh::Maple:
		return EMapMesh::TreeBroad;
	case EMapMesh::Palm:
		return EMapMesh::TallPine;
	case EMapMesh::Palm2:
	case EMapMesh::Bamboo:
		return EMapMesh::Fir;
	case EMapMesh::Banana:
		return EMapMesh::Snag;
	default:
		return Kind;
	}
}

bool FIronveilMapKit::Mesh(EMapMesh Kind, const FTransform& Transform, EMapCollision Collision, EMapCull Cull, UMaterialInterface* Material, bool bCastShadow)
{
	Kind = ApprovedPlant(Kind);
	// Two big bushes and two small ones on the whole map.
	if ((Kind == EMapMesh::Bush2 && !Allow(TEXT("Big bush"), 2)) || (Kind == EMapMesh::Bush && !Allow(TEXT("Small bush"), 2)))
	{
		return false;
	}
	UStaticMesh* const StandIn = StandIns.FindRef(Kind);
	FGroupKey Key;
	Key.Mesh = StandIn ? StandIn : Art.Mesh(Kind);
	Key.Material = StandIn ? nullptr : Material;
	Key.Collision = Collision;
	Key.Cull = Cull;
	Key.bCastShadow = bCastShadow;
	Key.Cell = CellOf(Transform.GetLocation());
	Add(Key, Transform);
	if (Cull == EMapCull::Tree)
	{
		const FVector2D World(Transform.GetLocation());
		const int32 Index = Trees.Add({ World, static_cast<float>(IronveilMapFoliage::CrownRadius(Kind) * Transform.GetScale3D().X), Kind });
		TreeCells.FindOrAdd(FIntPoint(FMath::FloorToInt(World.X / TreeCellCm), FMath::FloorToInt(World.Y / TreeCellCm))).Add(Index);
	}
	return true;
}

void FIronveilMapKit::Clump(UStaticMesh* ClumpMesh, const FTransform& Transform, EMapCull Cull, bool bCastShadow)
{
	if (!ClumpMesh)
	{
		return;
	}
	FGroupKey Key;
	Key.Mesh = ClumpMesh;
	Key.Collision = EMapCollision::None;
	Key.Cull = Cull;
	Key.bCastShadow = bCastShadow;
	Key.Cell = CellOf(Transform.GetLocation());
	Add(Key, Transform);
}

bool FIronveilMapKit::Prop(UStaticMesh* PropMesh, const FTransform& Transform, EMapCollision Collision, EMapCull Cull, bool bCastShadow)
{
	if (!PropMesh)
	{
		return false;
	}
	FGroupKey Key;
	Key.Mesh = PropMesh;
	Key.Collision = Collision;
	Key.Cull = Cull;
	Key.bCastShadow = bCastShadow;
	Key.Cell = CellOf(Transform.GetLocation());
	SolidProps.Add(PropMesh);
	Add(Key, Transform);
	return true;
}

void FIronveilMapKit::Indoors(UStaticMesh* RoomMesh, const FTransform& Transform, EMapCull Cull)
{
	if (!RoomMesh)
	{
		return;
	}
	FGroupKey Key;
	Key.Mesh = RoomMesh;
	Key.Collision = EMapCollision::None;
	Key.Cull = Cull;
	Key.bCastShadow = false;
	Key.Cell = CellOf(Transform.GetLocation());
	Groups.FindOrAdd(Key).Add(Transform);
}

void FIronveilMapKit::Substitute(EMapMesh Kind, UStaticMesh* StandIn)
{
	if (StandIn)
	{
		StandIns.Add(Kind, StandIn);
		SolidProps.Add(StandIn);
	}
}

void FIronveilMapKit::EachTree(TFunctionRef<void(const FVector2D& World, EMapMesh Kind, float Scale)> Visit) const
{
	for (const FTreeSpot& Tree : Trees)
	{
		const double Crown = IronveilMapFoliage::CrownRadius(Tree.Kind);
		Visit(Tree.World, Tree.Kind, Crown > 0.0 ? static_cast<float>(Tree.Crown / Crown) : 1.f);
	}
}

void FIronveilMapKit::LogPlantMix() const
{
	TMap<EMapMesh, int32> Counts;
	TMap<EMapMesh, int32> SameNeighbour;
	for (int32 Index = 0; Index < Trees.Num(); ++Index)
	{
		const FTreeSpot& Tree = Trees[Index];
		++Counts.FindOrAdd(Tree.Kind);
		// The nearest other tree within the cells round this one (trees stand at least MinTreeGap apart).
		const FIntPoint Cell(FMath::FloorToInt(Tree.World.X / TreeCellCm), FMath::FloorToInt(Tree.World.Y / TreeCellCm));
		double Nearest = TNumericLimits<double>::Max();
		EMapMesh NearestKind = EMapMesh::Count;
		for (int32 DY = -1; DY <= 1; ++DY)
		{
			for (int32 DX = -1; DX <= 1; ++DX)
			{
				if (const TArray<int32>* Found = TreeCells.Find(Cell + FIntPoint(DX, DY)))
				{
					for (const int32 Other : *Found)
					{
						const double Distance = FVector2D::DistSquared(Tree.World, Trees[Other].World);
						if (Other != Index && Distance < Nearest)
						{
							Nearest = Distance;
							NearestKind = Trees[Other].Kind;
						}
					}
				}
			}
		}
		if (NearestKind == Tree.Kind)
		{
			++SameNeighbour.FindOrAdd(Tree.Kind);
		}
	}
	for (const TPair<EMapMesh, int32>& Count : Counts)
	{
		const int32* Same = SameNeighbour.Find(Count.Key);
		const UStaticMesh* Mesh = Art.Mesh(Count.Key);
		UE_LOG(LogIronveilContent, Display, TEXT("Plant mix|%s|%d|same-kind neighbour %.0f%%"), Mesh ? *Mesh->GetName() : TEXT("?"), Count.Value,
			100.0 * (Same ? *Same : 0) / FMath::Max(Count.Value, 1));
	}
}

bool FIronveilMapKit::HasRoomForTree(const FVector2D& Metres, double Crown, double MinGap) const
{
	const FVector2D World = FIronveilMapGeography::ToWorld2D(Metres);
	const FIntPoint Cell(FMath::FloorToInt(World.X / TreeCellCm), FMath::FloorToInt(World.Y / TreeCellCm));
	// The biggest crowns (the spreading trees) side by side keep 15 m apart: always within the next cell.
	for (int32 DY = -1; DY <= 1; ++DY)
	{
		for (int32 DX = -1; DX <= 1; ++DX)
		{
			const TArray<int32>* Found = TreeCells.Find(Cell + FIntPoint(DX, DY));
			if (!Found)
			{
				continue;
			}
			for (const int32 Index : *Found)
			{
				const FTreeSpot& Other = Trees[Index];
				const double Gap = FMath::Max(MinGap, (Crown + Other.Crown) * TreeCrownShare);
				if (FVector2D::DistSquared(World, Other.World) < FMath::Square(Gap * 100.0))
				{
					return false;
				}
			}
		}
	}
	return true;
}

void FIronveilMapKit::EachTreeNear(const FVector2D& Metres, double Reach, TFunctionRef<void(double Away, double Crown, EMapMesh Kind)> Visit) const
{
	const FVector2D World = FIronveilMapGeography::ToWorld2D(Metres);
	const FIntPoint Cell(FMath::FloorToInt(World.X / TreeCellCm), FMath::FloorToInt(World.Y / TreeCellCm));
	const int32 Cells = FMath::Max(1, FMath::CeilToInt(Reach * 100.0 / TreeCellCm));
	for (int32 DY = -Cells; DY <= Cells; ++DY)
	{
		for (int32 DX = -Cells; DX <= Cells; ++DX)
		{
			if (const TArray<int32>* Found = TreeCells.Find(Cell + FIntPoint(DX, DY)))
			{
				for (const int32 Index : *Found)
				{
					if (const double Away = FVector2D::Distance(World, Trees[Index].World) / 100.0; Away <= Reach)
					{
						Visit(Away, Trees[Index].Crown, Trees[Index].Kind);
					}
				}
			}
		}
	}
}

int32 FIronveilMapKit::TreesWithin(const FVector2D& Metres, double Reach) const
{
	int32 Count = 0;
	EachTreeNear(Metres, Reach, [&Count](double, double, EMapMesh) { ++Count; });
	return Count;
}

double FIronveilMapKit::DistanceToTree(const FVector2D& Metres, double Reach, double* OutCrown, EMapMesh* OutKind) const
{
	double Nearest = Reach;
	double NearestCrown = 0.0;
	EachTreeNear(Metres, Reach, [&](double Away, double Crown, EMapMesh Kind)
	{
		if (Away < Nearest)
		{
			Nearest = Away;
			NearestCrown = Crown;
			if (OutKind)
			{
				*OutKind = Kind;
			}
		}
	});
	if (OutCrown)
	{
		*OutCrown = NearestCrown;
	}
	return Nearest;
}

void FIronveilMapKit::DarkFoot(const FVector2D& Metres, double Reach)
{
	const FIntPoint Cell(FMath::FloorToInt(Metres.X / DarkFootCell), FMath::FloorToInt(Metres.Y / DarkFootCell));
	DarkFeet.FindOrAdd(Cell).Add(FVector(Metres, FMath::Min(Reach, DarkFootCell)));
}

double FIronveilMapKit::DarkFootAt(const FVector2D& Metres) const
{
	const FIntPoint Cell(FMath::FloorToInt(Metres.X / DarkFootCell), FMath::FloorToInt(Metres.Y / DarkFootCell));
	double Dark = 0.0;
	for (int32 DY = -1; DY <= 1; ++DY)
	{
		for (int32 DX = -1; DX <= 1; ++DX)
		{
			if (const TArray<FVector>* Found = DarkFeet.Find(Cell + FIntPoint(DX, DY)))
			{
				for (const FVector& Foot : *Found)
				{
					Dark = FMath::Max(Dark, 1.0 - FMath::SmoothStep(0.45 * Foot.Z, Foot.Z, FVector2D::Distance(Metres, FVector2D(Foot))));
				}
			}
		}
	}
	return Dark;
}

void FIronveilMapKit::Route(const FString& Name, TArray<FVector> Points)
{
	if (Points.Num() >= 2)
	{
		Routes.Add({ Name, MoveTemp(Points) });
	}
}

void FIronveilMapKit::KeepClear(const FString& What, const FVector& Center, const FVector2D& HalfSize, float Yaw, float Bottom, float Top)
{
	const double Radians = FMath::DegreesToRadians(Yaw);
	ClearZones.Add({ What, FVector2D(Center), HalfSize, FVector2D(FMath::Cos(Radians), FMath::Sin(Radians)), Bottom, Top });
}

TArray<FBox2D> FIronveilMapKit::CoverOnGround(double LeastHeight) const
{
	TArray<FBox2D> Out;
	for (const TPair<FGroupKey, TArray<FTransform>>& Group : Groups)
	{
		if (Group.Key.Collision != EMapCollision::Block || !Group.Key.Mesh)
		{
			continue;
		}
		const FBox MeshBounds = Group.Key.Mesh->GetBoundingBox();
		for (const FTransform& Transform : Group.Value)
		{
			const FVector Foot = Transform.GetLocation();
			const FBox Bounds = Group.Key.Cull == EMapCull::Tree ? FBox(Foot - FVector(30.f, 30.f, 0.f), Foot + FVector(30.f, 30.f, 400.f)) : MeshBounds.TransformBy(Transform);
			const FVector Size = Bounds.GetSize();
			const double Ground = Geography.GroundAt(FIronveilMapGeography::MapFromWorld2D(FVector2D(Bounds.GetCenter()))).Z;
			if (FMath::Max(Size.X, Size.Y) < 50.0 || Bounds.Max.Z - Ground < LeastHeight || Bounds.Min.Z - Ground > 60.0)
			{
				continue;
			}
			FBox2D& Box = Out.Emplace_GetRef(ForceInit);
			Box += FIronveilMapGeography::MapFromWorld2D(FVector2D(Bounds.Min));
			Box += FIronveilMapGeography::MapFromWorld2D(FVector2D(Bounds.Max));
		}
	}
	return Out;
}

TArray<FIronveilMapKit::FStructureFootprint> FIronveilMapKit::HeavyInShade(const FVector2D& ToSun) const
{
	/** How far behind a building's wall its shade still lies (metres): twice the height of the lowest eaves, the sun 27 degrees up. */
	constexpr double ShadeReach = 9.0;
	auto InStructure = [this](const FVector2D& Point)
	{
		return Structures.ContainsByPredicate([&Point](const FReserved& Entry)
		{
			const FVector2D Offset = Point - Entry.Center;
			return FMath::Abs(Offset.X * Entry.Cos + Offset.Y * Entry.Sin) <= Entry.HalfSize.X && FMath::Abs(-Offset.X * Entry.Sin + Offset.Y * Entry.Cos) <= Entry.HalfSize.Y;
		});
	};
	TArray<FStructureFootprint> Out;
	for (const TPair<FGroupKey, TArray<FTransform>>& Group : Groups)
	{
		const FGroupKey& Key = Group.Key;
		if (Key.Collision != EMapCollision::Block || !Key.Mesh || Key.bHidden || Key.Cull == EMapCull::Tree)
		{
			continue;
		}
		const FBox MeshBounds = Key.Mesh->GetBoundingBox();
		for (const FTransform& Transform : Group.Value)
		{
			const FBox Bounds = MeshBounds.TransformBy(Transform);
			const FVector2D Center = FIronveilMapGeography::MapFromWorld2D(FVector2D(Bounds.GetCenter()));
			// The mesh's own box turned with it; for one laid on its end the square round it.
			const FVector Forward = Transform.GetRotation().GetAxisX();
			const bool bUpright = FVector2D(Forward).SizeSquared() > 0.25;
			const FVector Extent = bUpright ? MeshBounds.GetExtent() * Transform.GetScale3D().GetAbs() : Bounds.GetExtent();
			const FVector2D Half = FVector2D(Extent) / 100.0;
			// On the ground, not on a lorry's bed; from a drum to a lorry, no post and no wall.
			const double Ground = Geography.GroundAt(Center).Z;
			if (Bounds.Min.Z - Ground > 70.0 || Bounds.Max.Z - Ground < 30.0 || Half.GetMin() < 0.18 || Half.GetMax() > 4.0 || InStructure(Center))
			{
				continue;
			}
			bool bShaded = false;
			for (double Way = 0.5; Way <= ShadeReach && !bShaded; Way += 0.5)
			{
				bShaded = InStructure(Center + ToSun * Way);
			}
			if (bShaded)
			{
				// World X runs along the map's Y.
				Out.Add({ Center, Half, bUpright ? FVector2D(Forward.Y, Forward.X).GetSafeNormal() : FVector2D(0.0, 1.0) });
			}
		}
	}
	return Out;
}

int32 FIronveilMapKit::AuditKeepClear() const
{
	// The zones bucketed by 20 m cell, then every solid piece tested against those in its cells: its own turned box on
	// the ground (for a tree, only its trunk, which is all that stops a player) against the zone's turned box, and their
	// heights. A turned piece's world bounds would reach far past it (a wall at 45 degrees fills a square), so a house
	// standing at an angle would seem to block its own doors.
	constexpr double Cell = 2000.0;
	TMap<FIntPoint, TArray<int32>> Cells;
	auto CellOf = [](double X, double Y) { return FIntPoint(FMath::FloorToInt(X / Cell), FMath::FloorToInt(Y / Cell)); };
	for (int32 Index = 0; Index < ClearZones.Num(); ++Index)
	{
		const FClearZone& Zone = ClearZones[Index];
		const double Reach = Zone.Half.Size();
		const FIntPoint Min = CellOf(Zone.Center.X - Reach, Zone.Center.Y - Reach);
		const FIntPoint Max = CellOf(Zone.Center.X + Reach, Zone.Center.Y + Reach);
		for (int32 X = Min.X; X <= Max.X; ++X)
		{
			for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
			{
				Cells.FindOrAdd(FIntPoint(X, Y)).Add(Index);
			}
		}
	}
	const TSet<UStaticMesh*> Plain = { Art.Mesh(EMapMesh::Cube), Art.Mesh(EMapMesh::Cylinder), Art.Mesh(EMapMesh::Prism), Art.Mesh(EMapMesh::Wedge), Art.Mesh(EMapMesh::Sphere),
		Art.Mesh(EMapMesh::ArchEnd), Art.Mesh(EMapMesh::Rock), Art.Mesh(EMapMesh::RockSlab), Art.Mesh(EMapMesh::RockTall), Art.Mesh(EMapMesh::Hull), Art.Mesh(EMapMesh::HullOpen),
		Art.Mesh(EMapMesh::Chimney), Art.Mesh(EMapMesh::RailPost), Art.Mesh(EMapMesh::RailBar), Art.Mesh(EMapMesh::RailPanel), Art.Mesh(EMapMesh::Speedboat),
		Art.Mesh(EMapMesh::EngineBoat), Art.Mesh(EMapMesh::CountryBoat), Art.Mesh(EMapMesh::StrawStack), Art.Mesh(EMapMesh::Sofa), Art.Mesh(EMapMesh::Bed),
		Art.Mesh(EMapMesh::Wardrobe), Art.Mesh(EMapMesh::Sideboard), Art.Mesh(EMapMesh::ShelfUnit), Art.Mesh(EMapMesh::CounterDoors), Art.Mesh(EMapMesh::CounterDrawers),
		Art.Mesh(EMapMesh::CounterTop), Art.Mesh(EMapMesh::DiningTable), Art.Mesh(EMapMesh::SmallTable), Art.Mesh(EMapMesh::Desk), Art.Mesh(EMapMesh::Crate), Art.Mesh(EMapMesh::Sandbag),
		Art.Mesh(EMapMesh::FencePicket), Art.Mesh(EMapMesh::FenceRail), Art.Mesh(EMapMesh::FenceBamboo), Art.Mesh(EMapMesh::WaterDrum), Art.Mesh(EMapMesh::RoofTank),
		Art.Mesh(EMapMesh::GardenBench), Art.Mesh(EMapMesh::WoodStack), Art.Mesh(EMapMesh::Generator), Art.Mesh(EMapMesh::Bollard), Art.Mesh(EMapMesh::LitterBin),
		Art.Mesh(EMapMesh::PlasticChair), Art.Mesh(EMapMesh::PlasticTable), Art.Mesh(EMapMesh::FenceBoard), Art.Mesh(EMapMesh::PrecastWall), Art.Mesh(EMapMesh::RazorWire),
		Art.Mesh(EMapMesh::JerseyBarrier), Art.Mesh(EMapMesh::ArchHut), Art.Mesh(EMapMesh::Greenhouse), Art.Mesh(EMapMesh::RoundBale), Art.Mesh(EMapMesh::Pallet),
		Art.Mesh(EMapMesh::PalletStack), Art.Mesh(EMapMesh::Dumpster), Art.Mesh(EMapMesh::CarWreck), Art.Mesh(EMapMesh::Hatchback), Art.Mesh(EMapMesh::Saloon),
		Art.Mesh(EMapMesh::Bus), Art.Mesh(EMapMesh::GravelHeap), Art.Mesh(EMapMesh::Dish),
		Art.Mesh(EMapMesh::Hopper) };
	int32 Found = 0;
	TSet<int32> Reported;
	for (const TPair<FGroupKey, TArray<FTransform>>& Group : Groups)
	{
		if (Group.Key.Collision != EMapCollision::Block || !Group.Key.Mesh)
		{
			continue;
		}
		const bool bPlant = !Plain.Contains(Group.Key.Mesh) && !SolidProps.Contains(Group.Key.Mesh);
		const FBox MeshBounds = Group.Key.Mesh->GetBoundingBox();
		for (const FTransform& Transform : Group.Value)
		{
			const FBox Bounds = bPlant ? FBox(Transform.GetLocation() - FVector(40.f, 40.f, 0.f), Transform.GetLocation() + FVector(40.f, 40.f, 400.f)) : MeshBounds.TransformBy(Transform);
			// Its box on the ground: the bounds' square, or for an upright plain piece its own box turned with it (a
			// pitched or sloping one's full extents, which only ever overstate its footprint).
			FVector2D PieceCenter(Bounds.GetCenter());
			FVector2D PieceAxisX(1.0, 0.0);
			FVector2D PieceHalf(Bounds.GetExtent());
			if (!bPlant)
			{
				const FVector Forward = Transform.GetRotation().GetAxisX();
				const FVector2D Flat(Forward.X, Forward.Y);
				if (Flat.SizeSquared() > 0.25)
				{
					const FVector Extent = MeshBounds.GetExtent() * Transform.GetScale3D().GetAbs();
					PieceCenter = FVector2D(Transform.TransformPosition(MeshBounds.GetCenter()));
					PieceAxisX = Flat.GetSafeNormal();
					PieceHalf = FVector2D(Extent.X, Extent.Y);
				}
			}
			const FVector2D PieceAxisY(-PieceAxisX.Y, PieceAxisX.X);
			const FIntPoint Min = CellOf(Bounds.Min.X, Bounds.Min.Y);
			const FIntPoint Max = CellOf(Bounds.Max.X, Bounds.Max.Y);
			for (int32 X = Min.X; X <= Max.X; ++X)
			{
				for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
				{
					const TArray<int32>* Candidates = Cells.Find(FIntPoint(X, Y));
					if (!Candidates)
					{
						continue;
					}
					for (const int32 Index : *Candidates)
					{
						const FClearZone& Zone = ClearZones[Index];
						if (Reported.Contains(Index) || Bounds.Max.Z <= Zone.Bottom || Bounds.Min.Z >= Zone.Top)
						{
							continue;
						}
						// Separating axes: the piece's own two, then the zone's.
						const FVector2D AxisY(-Zone.AxisX.Y, Zone.AxisX.X);
						const FVector2D BoxCenter = PieceCenter;
						const FVector2D Delta = PieceCenter - Zone.Center;
						bool bApart = false;
						for (const FVector2D& Axis : { PieceAxisX, PieceAxisY, Zone.AxisX, AxisY })
						{
							const double PieceReach = FMath::Abs(FVector2D::DotProduct(Axis, PieceAxisX)) * PieceHalf.X + FMath::Abs(FVector2D::DotProduct(Axis, PieceAxisY)) * PieceHalf.Y;
							const double ZoneReach = FMath::Abs(FVector2D::DotProduct(Axis, Zone.AxisX)) * Zone.Half.X + FMath::Abs(FVector2D::DotProduct(Axis, AxisY)) * Zone.Half.Y;
							bApart |= FMath::Abs(FVector2D::DotProduct(Delta, Axis)) > PieceReach + ZoneReach;
						}
						if (bApart)
						{
							continue;
						}
						Reported.Add(Index);
						++Found;
						if (Found <= 150)
						{
							const FVector2D Metres = FIronveilMapGeography::MapFromWorld2D(BoxCenter);
							UE_LOG(LogIronveilContent, Warning, TEXT("Kept clear: %s is blocked by %s (%s) at (%.1f, %.1f), %.0f to %.0f cm up."), *Zone.What, *GetNameSafe(Group.Key.Mesh),
								*GetNameSafe(Group.Key.Material), Metres.X, Metres.Y, Bounds.Min.Z, Bounds.Max.Z);
						}
					}
				}
			}
		}
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Kept clear: %d of %d doors and windows have something solid standing in front of them."), Found, ClearZones.Num());
	return Found;
}

bool FIronveilMapKit::NearKeepClear(const FVector2D& Metres, double Radius) const
{
	const FVector2D World = FIronveilMapGeography::ToWorld2D(Metres);
	for (const FClearZone& Zone : ClearZones)
	{
		const FVector2D Delta = World - Zone.Center;
		const FVector2D AxisY(-Zone.AxisX.Y, Zone.AxisX.X);
		const double Along = FMath::Max(FMath::Abs(FVector2D::DotProduct(Delta, Zone.AxisX)) - Zone.Half.X, 0.0);
		const double Across = FMath::Max(FMath::Abs(FVector2D::DotProduct(Delta, AxisY)) - Zone.Half.Y, 0.0);
		if (FMath::Sqrt(Along * Along + Across * Across) < Radius * 100.0)
		{
			return true;
		}
	}
	return false;
}

void FIronveilMapKit::Pickup(const FVector& FloorLocation, TSubclassOf<UItemDefinition> Item, int32 Count)
{
	Pickups.Add({ FloorLocation + FVector(0.f, 0.f, MapPickupHeight), Item, Count });
}

namespace
{
	/** Bits of ELootTheme, for which kinds of place an item turns up in. */
	constexpr uint8 Theme(ELootTheme Kind) { return static_cast<uint8>(1u << static_cast<uint8>(Kind)); }
	constexpr uint8 Homes = Theme(ELootTheme::Residential);
	constexpr uint8 Shops = Theme(ELootTheme::Commercial);
	constexpr uint8 Works = Theme(ELootTheme::Industrial);
	constexpr uint8 Army = Theme(ELootTheme::Military);
	constexpr uint8 Clinic = Theme(ELootTheme::Medical);
	constexpr uint8 Stores = Theme(ELootTheme::Warehouse);
	constexpr uint8 Rare = Theme(ELootTheme::HighValue);
	constexpr uint8 Anywhere = Homes | Shops | Works | Army | Clinic | Stores | Rare;

	struct FLootEntry
	{
		TSubclassOf<UItemDefinition> Item;
		int32 Count;
		int32 Weight;
		ELootTier MinTier;
		ELootTier MaxTier;
		uint8 Themes;
	};

	/** Every item that lies about, where it is found and how often. */
	const TArray<FLootEntry>& LootEntries()
	{
		using T = ELootTier;
		static const TArray<FLootEntry> Entries = {
			// Weapons (each comes with rounds for it).
			{ UWeaponDef_Pistol::StaticClass(), 1, 16, T::Basic, T::Medium, Homes | Shops | Works | Stores },
			{ UWeaponDef_SMG::StaticClass(), 1, 12, T::Basic, T::Good, Homes | Shops | Works | Stores },
			{ UWeaponDef_Shotgun::StaticClass(), 1, 11, T::Basic, T::Good, Homes | Shops | Works },
			{ UWeaponDef_AssaultRifle::StaticClass(), 1, 13, T::Medium, T::Best, Shops | Works | Army | Stores | Rare },
			{ UWeaponDef_DMR::StaticClass(), 1, 6, T::Good, T::Best, Army | Stores | Rare },
			{ UWeaponDef_Sniper::StaticClass(), 1, 3, T::Good, T::Best, Army | Rare },
			// Ammunition by the box.
			{ UAmmoDef_Pistol::StaticClass(), 30, 14, T::Basic, T::Good, Homes | Shops | Works | Stores },
			{ UAmmoDef_Shotgun::StaticClass(), 10, 9, T::Basic, T::Good, Homes | Shops | Works },
			{ UAmmoDef_Rifle::StaticClass(), 45, 14, T::Medium, T::Best, Shops | Works | Army | Stores | Rare },
			{ UAmmoDef_Rifle762::StaticClass(), 30, 7, T::Good, T::Best, Army | Stores | Rare },
			{ UAmmoDef_Magnum::StaticClass(), 10, 4, T::Good, T::Best, Army | Rare },
			// Healing: small things anywhere, kits where people kept them, med kits rarely.
			{ UHealingDef_Bandage::StaticClass(), 5, 14, T::Basic, T::Best, Anywhere },
			{ UHealingDef_FirstAid::StaticClass(), 1, 9, T::Basic, T::Best, Homes | Shops | Clinic | Stores | Army },
			{ UHealingDef_Medkit::StaticClass(), 1, 4, T::Medium, T::Best, Clinic | Army | Rare },
			{ UHealingDef_EnergyDrink::StaticClass(), 2, 9, T::Basic, T::Best, Homes | Shops | Stores | Works },
			// Throwables.
			{ UThrowableDef_FragGrenade::StaticClass(), 1, 8, T::Medium, T::Best, Works | Army | Stores | Rare },
			{ UThrowableDef_Smoke::StaticClass(), 1, 6, T::Medium, T::Best, Army | Stores | Shops },
			{ UThrowableDef_Flash::StaticClass(), 1, 5, T::Medium, T::Best, Army | Shops },
			{ UThrowableDef_Incendiary::StaticClass(), 1, 5, T::Basic, T::Best, Works | Homes | Stores },
			// Armour and backpacks: light gear in homes and shops, the heavy pieces with the army and the rare finds.
			{ UArmorDef_HelmetLevel1::StaticClass(), 1, 8, T::Basic, T::Medium, Homes | Shops | Works | Stores },
			{ UArmorDef_VestLevel1::StaticClass(), 1, 7, T::Basic, T::Medium, Homes | Shops | Works | Stores },
			{ UArmorDef_HelmetLevel2::StaticClass(), 1, 6, T::Medium, T::Best, Army | Stores | Rare | Works },
			{ UArmorDef_VestLevel2::StaticClass(), 1, 5, T::Medium, T::Best, Army | Stores | Rare },
			{ UArmorDef_HelmetLevel3::StaticClass(), 1, 2, T::Good, T::Best, Army | Rare },
			{ UArmorDef_VestLevel3::StaticClass(), 1, 2, T::Best, T::Best, Army | Rare },
			{ UBackpackDef_Level1::StaticClass(), 1, 7, T::Basic, T::Medium, Homes | Shops | Stores | Clinic },
			{ UBackpackDef_Level2::StaticClass(), 1, 5, T::Medium, T::Best, Stores | Army | Works },
			{ UBackpackDef_Level3::StaticClass(), 1, 2, T::Good, T::Best, Army | Rare },
			// Attachments.
			{ UAttachmentDef_RedDot::StaticClass(), 1, 6, T::Basic, T::Good, Homes | Shops | Stores },
			{ UAttachmentDef_Holo::StaticClass(), 1, 5, T::Medium, T::Best, Shops | Stores | Army },
			{ UAttachmentDef_Scope2x::StaticClass(), 1, 4, T::Medium, T::Best, Stores | Army },
			{ UAttachmentDef_Scope4x::StaticClass(), 1, 3, T::Good, T::Best, Army | Rare },
			{ UAttachmentDef_Scope8x::StaticClass(), 1, 1, T::Good, T::Best, Army | Rare },
			{ UAttachmentDef_Suppressor::StaticClass(), 1, 3, T::Good, T::Best, Army | Rare },
			{ UAttachmentDef_ExtendedMag::StaticClass(), 1, 5, T::Medium, T::Best, Stores | Army | Shops },
			{ UAttachmentDef_VerticalGrip::StaticClass(), 1, 4, T::Medium, T::Best, Stores | Army },
			{ UAttachmentDef_AngledGrip::StaticClass(), 1, 4, T::Medium, T::Best, Stores | Army },
			{ UAttachmentDef_TacticalStock::StaticClass(), 1, 3, T::Good, T::Best, Army | Stores },
		};
		return Entries;
	}

	ELootTheme ThemeForTier(ELootTier Tier)
	{
		switch (Tier)
		{
		case ELootTier::Basic: return ELootTheme::Residential;
		case ELootTier::Medium: return ELootTheme::Commercial;
		case ELootTier::Good: return ELootTheme::Military;
		default: return ELootTheme::HighValue;
		}
	}
}

void FIronveilMapKit::Loot(const FVector& FloorLocation, ELootTier Tier, FRandomStream& Random, ELootTheme Theme, float Spread)
{
	const ELootTheme Place = Theme == ELootTheme::Auto ? ThemeForTier(Tier) : Theme;
	TArray<const FLootEntry*> Table;
	int32 Total = 0;
	for (const FLootEntry& Entry : LootEntries())
	{
		if ((Entry.Themes & ::Theme(Place)) && Tier >= Entry.MinTier && Tier <= Entry.MaxTier)
		{
			Table.Add(&Entry);
			// The relief camp is mostly healing.
			const bool bHealing = Entry.Item->IsChildOf(UHealingDefinition::StaticClass());
			Total += Entry.Weight * (Place == ELootTheme::Medical && bHealing ? 3 : 1);
		}
	}
	if (Total <= 0)
	{
		return;
	}
	const int32 Items = Tier == ELootTier::Best ? Random.RandRange(2, 3) : (Tier == ELootTier::Good ? 2 : Random.RandRange(1, 2));
	for (int32 Index = 0; Index < Items; ++Index)
	{
		int32 Roll = Random.RandRange(0, Total - 1);
		for (const FLootEntry* Entry : Table)
		{
			const bool bHealing = Entry->Item->IsChildOf(UHealingDefinition::StaticClass());
			Roll -= Entry->Weight * (Place == ELootTheme::Medical && bHealing ? 3 : 1);
			if (Roll >= 0)
			{
				continue;
			}
			const FVector Offset(Random.FRandRange(-Spread, Spread), Random.FRandRange(-Spread, Spread), 0.f);
			Pickup(FloorLocation + Offset, Entry->Item, Entry->Count);
			// A weapon comes with a box of its rounds beside it.
			if (const UWeaponDefinition* Weapon = Cast<UWeaponDefinition>(Entry->Item->GetDefaultObject()))
			{
				if (Weapon->AmmoType)
				{
					Pickup(FloorLocation + Offset + FVector(Spread, 0.f, 0.f), Weapon->AmmoType, FMath::Max(Weapon->Firing.MagazineSize * 2, 10));
				}
			}
			break;
		}
	}
}

void FIronveilMapKit::Spawn(const FVector& FloorLocation, float Yaw, FName Tag)
{
	Spawns.Add({ FloorLocation + FVector(0.f, 0.f, MapSpawnHeight), Yaw, Tag });
}

void FIronveilMapKit::Reserve(const FVector2D& DesignCenter, const FVector2D& HalfSizeMetres, float Yaw, double Clearance)
{
	// Footprints are kept in map metres, so places built in their own designs still keep each other's ground.
	const FVector2D CenterMetres = FIronveilMapGeography::Shifted(DesignCenter);
	FReserved Entry;
	Entry.Center = CenterMetres;
	Entry.HalfSize = HalfSizeMetres + FVector2D(Clearance);
	const FVector2D Axis = YawToMetres(Yaw);
	Entry.Cos = Axis.X;
	Entry.Sin = Axis.Y;
	const int32 Index = Reserved.Add(Entry);
	const double Reach = Entry.HalfSize.Size();
	const FIntPoint Min = ReserveCellOf(CenterMetres - FVector2D(Reach));
	const FIntPoint Max = ReserveCellOf(CenterMetres + FVector2D(Reach));
	for (int32 X = Min.X; X <= Max.X; ++X)
	{
		for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
		{
			ReservedCells.FindOrAdd(FIntPoint(X, Y)).Add(Index);
		}
	}
}

void FIronveilMapKit::AddRoadObstacle(const FVector2D& DesignCenter, const FVector2D& HalfSizeMetres, float Yaw)
{
	FReserved Entry;
	Entry.Center = FIronveilMapGeography::Shifted(DesignCenter);
	Entry.HalfSize = HalfSizeMetres;
	const FVector2D Axis = YawToMetres(Yaw);
	Entry.Cos = Axis.X;
	Entry.Sin = Axis.Y;
	RoadObstacles.Add(Entry);
}

bool FIronveilMapKit::IsRoadObstacle(const FVector2D& Design, double Clearance) const
{
	const FVector2D Metres = FIronveilMapGeography::Shifted(Design);
	for (const FReserved& Entry : RoadObstacles)
	{
		const FVector2D Offset = Metres - Entry.Center;
		const double LocalX = Offset.X * Entry.Cos + Offset.Y * Entry.Sin;
		const double LocalY = -Offset.X * Entry.Sin + Offset.Y * Entry.Cos;
		if (FMath::Abs(LocalX) < Entry.HalfSize.X + Clearance && FMath::Abs(LocalY) < Entry.HalfSize.Y + Clearance)
		{
			return true;
		}
	}
	return false;
}

bool FIronveilMapKit::IsFree(const FVector2D& Design, double Clearance, bool bUpToWalls) const
{
	const FVector2D Metres = FIronveilMapGeography::Shifted(Design);
	const TArray<int32>* Candidates = ReservedCells.Find(ReserveCellOf(Metres));
	if (!Candidates)
	{
		return true;
	}
	for (const int32 Index : *Candidates)
	{
		const FReserved& Entry = Reserved[Index];
		const FVector2D Offset = Metres - Entry.Center;
		// Local X along (Cos, Sin) in map metres; local Y square to it.
		const double LocalX = Offset.X * Entry.Cos + Offset.Y * Entry.Sin;
		const double LocalY = -Offset.X * Entry.Sin + Offset.Y * Entry.Cos;
		const double Kept = Clearance - (bUpToWalls ? Entry.Margin : 0.0);
		if (FMath::Abs(LocalX) < Entry.HalfSize.X + Kept && FMath::Abs(LocalY) < Entry.HalfSize.Y + Kept)
		{
			return false;
		}
	}
	return true;
}

void FIronveilMapKit::Footprint(const FVector2D& CenterMetres, const FVector2D& HalfSizeMetres, float Yaw, const FLinearColor& MapColor)
{
	Reserve(CenterMetres, HalfSizeMetres, Yaw, StructureMargin);
	Reserved.Last().Margin = StructureMargin;
	Marks.AddRect(CenterMetres, HalfSizeMetres, 90.f - Yaw, MapColor);
	FReserved Entry;
	Entry.Center = FIronveilMapGeography::Shifted(CenterMetres);
	Entry.HalfSize = HalfSizeMetres;
	const FVector2D Axis = YawToMetres(Yaw);
	Entry.Cos = Axis.X;
	Entry.Sin = Axis.Y;
	const int32 Index = Structures.Add(Entry);
	const double Reach = Entry.HalfSize.Size();
	const FIntPoint Min = ReserveCellOf(Entry.Center - FVector2D(Reach));
	const FIntPoint Max = ReserveCellOf(Entry.Center + FVector2D(Reach));
	for (int32 X = Min.X; X <= Max.X; ++X)
	{
		for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
		{
			StructureCells.FindOrAdd(FIntPoint(X, Y)).Add(Index);
		}
	}
}

TArray<FIronveilMapKit::FStructureFootprint> FIronveilMapKit::GetStructureFootprints() const
{
	TArray<FStructureFootprint> Out;
	Out.Reserve(Structures.Num());
	for (const FReserved& Entry : Structures)
	{
		Out.Add({ Entry.Center, Entry.HalfSize, FVector2D(Entry.Cos, Entry.Sin) });
	}
	return Out;
}

bool FIronveilMapKit::ClearOfStructures(const FVector2D& Design, double Clearance, const FVector2D* StandingOn) const
{
	const FVector2D Metres = FIronveilMapGeography::Shifted(Design);
	auto Holds = [](const FReserved& Entry, const FVector2D& Point)
	{
		const FVector2D Offset = Point - Entry.Center;
		return FMath::Abs(Offset.X * Entry.Cos + Offset.Y * Entry.Sin) <= Entry.HalfSize.X && FMath::Abs(-Offset.X * Entry.Sin + Offset.Y * Entry.Cos) <= Entry.HalfSize.Y;
	};
	const FVector2D Base = StandingOn ? FIronveilMapGeography::Shifted(*StandingOn) : FVector2D::ZeroVector;
	const FIntPoint Min = ReserveCellOf(Metres - FVector2D(Clearance));
	const FIntPoint Max = ReserveCellOf(Metres + FVector2D(Clearance));
	for (int32 X = Min.X; X <= Max.X; ++X)
	{
		for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
		{
			const TArray<int32>* Candidates = StructureCells.Find(FIntPoint(X, Y));
			if (!Candidates)
			{
				continue;
			}
			for (const int32 Index : *Candidates)
			{
				const FReserved& Entry = Structures[Index];
				if (StandingOn && Holds(Entry, Base))
				{
					continue;
				}
				const FVector2D Offset = Metres - Entry.Center;
				const double Along = FMath::Max(FMath::Abs(Offset.X * Entry.Cos + Offset.Y * Entry.Sin) - Entry.HalfSize.X, 0.0);
				const double Across = FMath::Max(FMath::Abs(-Offset.X * Entry.Sin + Offset.Y * Entry.Cos) - Entry.HalfSize.Y, 0.0);
				if (Along * Along + Across * Across < Clearance * Clearance)
				{
					return false;
				}
			}
		}
	}
	return true;
}

int32 FIronveilMapKit::NumInstances() const
{
	int32 Count = 0;
	for (const TPair<FGroupKey, TArray<FTransform>>& Group : Groups)
	{
		Count += Group.Value.Num();
	}
	return Count;
}

void FIronveilMapKit::Place(UWorld& World) const
{
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	TMap<FIntPoint, AActor*> CellActors;
	auto CellActor = [&](const FIntPoint& Cell)
	{
		if (AActor** Found = CellActors.Find(Cell))
		{
			return *Found;
		}
		const FVector2D CenterMetres((Cell.X + 0.5) * CellMetres, (Cell.Y + 0.5) * CellMetres);
		const FVector2D Center = FIronveilMapGeography::ToWorld2D(CenterMetres);
		AActor* Actor = World.SpawnActor<AActor>(AActor::StaticClass(), FTransform(FVector(Center.X, Center.Y, 0.f)), Parameters);
		USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
		Root->SetMobility(EComponentMobility::Static);
		Root->SetWorldLocation(FVector(Center.X, Center.Y, 0.f));
		Actor->SetRootComponent(Root);
		Actor->AddInstanceComponent(Root);
		Root->RegisterComponent();
		Actor->SetActorLabel(FString::Printf(TEXT("BD_Cell_%d_%d"), Cell.X, Cell.Y));
		Actor->SetFolderPath(TEXT("BengalDelta/Cells"));
		CellActors.Add(Cell, Actor);
		return Actor;
	};

	// The pylons, their cables, the mast and the water tower's bracing stand still, their materials only widen them. Marked as
	// moving all the same, a cable kept the dark of whatever had just passed before it, a leaf or a canopy, for ten pictures: it
	// came out doubled or in dots (vegetation review, round 7, 2026-12-28). Unmarked, it is drawn afresh there. The power wires
	// keep the mark: they are what passes before the cables, and it is by theirs that the cables are drawn afresh.
	auto IsFarSteel = [this](const FGroupKey& Key)
	{
		if (Key.Cull != EMapCull::Never || !Key.Mesh)
		{
			return false;
		}
		for (const EMapMesh Kind : { EMapMesh::PowerWire, EMapMesh::TowerSteel })
		{
			const UStaticMesh* const Thin = Art.Mesh(Kind);
			if (Thin && Thin->GetMaterial(0) == Key.Mesh->GetMaterial(0))
			{
				return true;
			}
		}
		return false;
	};

	for (const TPair<FGroupKey, TArray<FTransform>>& Group : Groups)
	{
		const FGroupKey& Key = Group.Key;
		AActor* Actor = CellActor(Key.Cell);
		UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(Actor, NAME_None, RF_Transactional);
		Component->SetMobility(EComponentMobility::Static);
		Component->SetStaticMesh(Key.Mesh);
		if (Key.Material)
		{
			Component->SetMaterial(0, Key.Material);
		}
		switch (Key.Collision)
		{
		case EMapCollision::Block:
			Component->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			break;
		case EMapCollision::None:
			Component->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			break;
		case EMapCollision::Invisible:
			Component->SetCollisionProfileName(TEXT("InvisibleWall"));
			Component->SetHiddenInGame(true);
			Component->SetVisibility(false);
			break;
		case EMapCollision::Railing:
			// Stops players only: shots, sight lines and the camera pass, as they would between the railing's posts.
			Component->SetCollisionProfileName(TEXT("InvisibleWall"));
			Component->SetCollisionResponseToChannel(IronveilCollision::Weapon, ECR_Ignore);
			Component->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
			Component->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
			Component->SetHiddenInGame(true);
			Component->SetVisibility(false);
			break;
		case EMapCollision::CameraPane:
		case EMapCollision::CameraSolid:
			Component->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Component->SetCollisionObjectType(IronveilCollision::CameraPane);
			Component->SetCollisionResponseToAllChannels(ECR_Ignore);
			Component->SetCollisionResponseToChannel(Key.Collision == EMapCollision::CameraPane ? IronveilCollision::CameraPane : ECC_Camera, ECR_Block);
			Component->SetCanEverAffectNavigation(false);
			break;
		}
		if (Key.bHidden)
		{
			Component->SetHiddenInGame(true);
			Component->SetVisibility(false);
		}
		else if (MayBeLeftOut(Key.Cull) && Key.Collision != EMapCollision::Invisible && Key.Collision != EMapCollision::Railing)
		{
			Component->ComponentTags.Add(AIronveilDepartureScene::LeftOutTag);
		}
		UStaticMesh* const Stand = Key.bCastShadow && !Key.bHidden ? Art.ShadowCasters.FindRef(Key.Mesh) : nullptr;
		Component->SetCastShadow(Key.bCastShadow && !Stand);
		Component->SetCullDistances(0, FMath::RoundToInt(CullDistance(Key.Cull)));
		// Only what stands big in the picture writes its own motion in the wind (the anti-aliasing needs it to let go of a
		// trunk's or a crown's last picture): it is one more drawing of each, too dear for every tuft. And the shrubs, for they
		// bow out of a player's sight and smeared.
		Component->bWorldPositionOffsetWritesVelocity = (Key.Cull != EMapCull::Prop && Key.Cull != EMapCull::Small && Key.Cull != EMapCull::Grass && !IsFarSteel(Key))
			|| Art.Bowing.Contains(Key.Mesh);
		Component->SetupAttachment(Actor->GetRootComponent());
		Actor->AddInstanceComponent(Component);
		Component->RegisterComponent();
		Component->AddInstances(Group.Value, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true, /*bUpdateNavigation*/ false);
		if (Stand)
		{
			// Their shadows come from plain stand-ins no view draws, as a merged building's do.
			UInstancedStaticMeshComponent* const Caster = NewObject<UInstancedStaticMeshComponent>(Actor, NAME_None, RF_Transactional);
			Caster->SetMobility(EComponentMobility::Static);
			Caster->SetStaticMesh(Stand);
			Caster->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			Caster->SetRenderInMainPass(false);
			Caster->SetRenderInDepthPass(false);
			Caster->SetCullDistances(0, FMath::RoundToInt(CullDistance(Key.Cull)));
			Caster->ComponentTags = Component->ComponentTags;
			Caster->SetupAttachment(Actor->GetRootComponent());
			Actor->AddInstanceComponent(Caster);
			Caster->RegisterComponent();
			Caster->AddInstances(Group.Value, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true, /*bUpdateNavigation*/ false);
		}
	}

	// The merged buildings: drawn only (their parts' hidden boxes collide), as far as a building.
	for (const FMergedMesh& Merged : MergedMeshes)
	{
		AStaticMeshActor* Actor = World.SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(Merged.Origin), Parameters);
		UStaticMeshComponent* Component = Actor->GetStaticMeshComponent();
		Component->SetMobility(EComponentMobility::Static);
		Component->SetStaticMesh(Merged.Mesh);
		Component->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		Component->LDMaxDrawDistance = CullDistance(EMapCull::Building);
		Component->ComponentTags.Add(AIronveilDepartureScene::LeftOutTag);
		if (Merged.Shadow)
		{
			// Its shadow is cast by a plain mesh of its own, which no view draws: one call a cascade instead of one a finish.
			Component->SetCastShadow(false);
			UStaticMeshComponent* Caster = NewObject<UStaticMeshComponent>(Actor, TEXT("Shadow"), RF_Transactional);
			Caster->SetMobility(EComponentMobility::Static);
			Caster->SetStaticMesh(Merged.Shadow);
			Caster->ComponentTags = Component->ComponentTags;
			Caster->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			Caster->SetRenderInMainPass(false);
			Caster->SetRenderInDepthPass(false);
			Caster->SetupAttachment(Component);
			Actor->AddInstanceComponent(Caster);
			Caster->RegisterComponent();
		}
		Actor->SetActorLabel(FString::Printf(TEXT("BD_Merged_%s"), *Merged.Name));
		Actor->SetFolderPath(TEXT("BengalDelta/Merged"));
	}

	for (const FSpawnPlacement& Spawn : Spawns)
	{
		APlayerStart* Start = World.SpawnActor<APlayerStart>(APlayerStart::StaticClass(), FTransform(FRotator(0.f, Spawn.Yaw, 0.f), Spawn.Location), Parameters);
		Start->PlayerStartTag = Spawn.Tag;
		Start->SetFolderPath(*FString::Printf(TEXT("BengalDelta/Spawns/%s"), *Spawn.Tag.ToString()));
	}
	for (const FPickupPlacement& Placement : Pickups)
	{
		AIronveilItemPickup* Pickup = World.SpawnActor<AIronveilItemPickup>(AIronveilItemPickup::StaticClass(), FTransform(Placement.Location), Parameters);
		FItemGrant Contents;
		Contents.Item = Placement.Item;
		Contents.Count = Placement.Count;
		Pickup->SetContents(Contents, MapPickupRespawnSeconds);
		Pickup->SetFolderPath(TEXT("BengalDelta/Pickups"));
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Placed %d instances in %d groups over %d cells, %d spawns and %d pickups."),
		NumInstances(), Groups.Num(), CellActors.Num(), Spawns.Num(), Pickups.Num());
}

// -------------------------------------------------------------------------------------------------------------------
// Buildings and other structures.

namespace
{
	constexpr float WallThickness = 20.f;
	/** The stair towers' steps. */
	constexpr float StepRise = 20.f;
	constexpr float StepDepth = 28.f;

	using FOpening = FMapOpening;
	using IronveilMapBuild::Wall;
	using IronveilMapBuild::Slab;
	using IronveilMapBuild::GroundUnder;

	/** Evenly spaced windows along a wall of Length, skipping any that would overlap Keep (a door). */
	TArray<FOpening> WindowRow(float Length, float Bottom, float Top, float Width, const TArray<FOpening>& Keep)
	{
		TArray<FOpening> Result = Keep;
		const int32 Count = FMath::Max(1, FMath::FloorToInt((Length - 160.f) / 320.f));
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const float Center = Length * (Index + 0.5f) / Count;
			bool bClear = Center - Width * 0.5f > 50.f && Center + Width * 0.5f < Length - 50.f;
			for (const FOpening& Other : Keep)
			{
				bClear &= FMath::Abs(Center - Other.Center) > (Width + Other.Width) * 0.5f + 40.f;
			}
			if (bClear)
			{
				Result.Add({ Center, Width, Bottom, Top, true });
			}
		}
		return Result;
	}

	/** A dark pane and a sill set into a closed facade: windows on buildings that cannot be entered. */
	void FakeWindows(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Trim, float Start, float Length, float Y, float Outward, float Z0, float FloorHeight)
	{
		const float Head = FMath::Min(WindowHead, FloorHeight - 45.f);
		// As sparse as a real house's (about one window to 5 m of wall), not a window every bay.
		TArray<FOpening> Windows;
		const int32 Count = FMath::Max(1, FMath::FloorToInt((Length - 200.f) / 520.f));
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Windows.Add({ Length * (Index + 0.5f) / Count, WindowWidth, WindowSill, Head, true });
		}
		for (const FOpening& Window : Windows)
		{
			const float X = Start + Window.Center;
			if (Kit.IsMerging())
			{
				IronveilMapFittings::BlindWindow(Kit, Frame, { Trim, Length < 400.f ? 1 : 2, 1, false }, X, FMath::Min(Window.Width, Length - 150.f), Z0 + WindowSill + (Length < 400.f ? 30.f : 0.f),
					Z0 + Head, Y, Outward);
				continue;
			}
			// A room drawn behind the pane (2026-12-22, slice review 7: plain glass on a closed block read as a black panel).
			Kit.Box(Frame, EMapSurface::RoomWindow, FVector(X, Y + Outward * 3.f, Z0 + (WindowSill + Head) * 0.5f), FVector(Window.Width, 4.f, Head - WindowSill), FQuat::Identity,
				EMapCollision::None, EMapCull::Prop);
			Kit.Box(Frame, Trim, FVector(X, Y + Outward * 6.f, Z0 + WindowSill - 4.f), FVector(Window.Width + 16.f, 12.f, 8.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			// Its frame and a cross of glazing bars, so it reads as a window and not a panel (slice review 7, 2026-12-22).
			const float Mid = Z0 + (WindowSill + Head) * 0.5f;
			const float Tall = Head - WindowSill;
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Frame, Trim, FVector(X + Side * (Window.Width * 0.5f + 3.f), Y + Outward * 5.5f, Mid), FVector(6.f, 5.f, Tall + 6.f), FQuat::Identity, EMapCollision::None,
					EMapCull::Small);
			}
			Kit.Box(Frame, Trim, FVector(X, Y + Outward * 5.5f, Z0 + Head + 3.f), FVector(Window.Width + 12.f, 5.f, 6.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			Kit.Box(Frame, Trim, FVector(X, Y + Outward * 5.5f, Mid), FVector(4.f, 4.f, Tall), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			Kit.Box(Frame, Trim, FVector(X, Y + Outward * 5.5f, Z0 + WindowSill + Tall * 0.62f), FVector(Window.Width, 4.f, 4.f), FQuat::Identity, EMapCollision::None,
				EMapCull::Small);
		}
	}
}

void IronveilMapBuild::Wall(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, EMapSurface Trim, float Start, float Length, float Y, float Z0, float Height,
	TArray<FMapOpening> Openings, float Outward, float Thickness, bool bHeadMould)
{
	Openings.Sort([](const FMapOpening& A, const FMapOpening& B) { return A.Center < B.Center; });
	auto Piece = [&](float X0, float X1, float Bottom, float Top)
	{
		if (X1 - X0 > 1.f && Top - Bottom > 1.f)
		{
			Kit.Box(Frame, Look, FVector(Start + (X0 + X1) * 0.5f, Y, Z0 + (Bottom + Top) * 0.5f), FVector(X1 - X0, Thickness, Top - Bottom));
		}
	};
	float Cursor = 0.f;
	for (const FMapOpening& Opening : Openings)
	{
		const float Left = FMath::Clamp(Opening.Center - Opening.Width * 0.5f, Cursor, Length);
		const float Right = FMath::Clamp(Opening.Center + Opening.Width * 0.5f, Left, Length);
		Piece(Cursor, Left, 0.f, Height);
		Piece(Left, Right, 0.f, Opening.Bottom);
		Piece(Left, Right, Opening.Top, Height);
		if (Opening.bWindow && Right - Left > 10.f)
		{
			// The window's finish, every piece a little proud of the wall's faces so none shares a plane with them (which
			// flickers): a frame lining the opening, a sill board across its foot standing out past the outer face and a
			// little into the room, and a head moulding over it outside.
			const float X = Start + (Left + Right) * 0.5f;
			const float Clear = Right - Left;
			const float Face = Y + Outward * Thickness * 0.5f;
			const float Lining = Thickness + 2.f;
			// To the shoulder camera the wall goes on across the opening. It slid through open windows into the houses
			// behind the player and saw them only through the frame (drop gate 3, 2026-12-27).
			Kit.CameraPane(Frame, FVector(X, Y, Z0 + (Opening.Bottom + Opening.Top) * 0.5f), FVector(Clear, Thickness, Opening.Top - Opening.Bottom));
			for (const float Jamb : { Left + 2.f, Right - 2.f })
			{
				Kit.Box(Frame, Trim, FVector(Start + Jamb, Y, Z0 + (Opening.Bottom + Opening.Top) * 0.5f), FVector(4.f, Lining, Opening.Top - Opening.Bottom), FQuat::Identity,
					EMapCollision::None, EMapCull::Prop);
			}
			Kit.Box(Frame, Trim, FVector(X, Y, Z0 + Opening.Top - 2.f), FVector(Clear, Lining, 4.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			Kit.Box(Frame, Trim, FVector(X, Y + Outward * 3.f, Z0 + Opening.Bottom - 1.f), FVector(Clear + 12.f, Thickness + 10.f, 6.f), FQuat::Identity, EMapCollision::Block,
				EMapCull::Prop);
			if (bHeadMould)
			{
				Kit.Box(Frame, Trim, FVector(X, Face + Outward * 1.5f, Z0 + Opening.Top + 6.f), FVector(Clear + 16.f, 5.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
		}
		else if (!Opening.bWindow && Opening.Bottom < 1.f && Right - Left > 10.f && Right - Left <= 400.f && Opening.Top < Height - 1.f)
		{
			// A door's lining in the trim, a little proud of both faces, so every door of a building has the same frame
			// as its windows; it has no collision, so the way through stays its full width.
			const float Lining = Thickness + 2.f;
			for (const float Jamb : { Left + 3.f, Right - 3.f })
			{
				Kit.Box(Frame, Trim, FVector(Start + Jamb, Y, Z0 + Opening.Top * 0.5f), FVector(6.f, Lining, Opening.Top), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
			Kit.Box(Frame, Trim, FVector(Start + (Left + Right) * 0.5f, Y, Z0 + Opening.Top - 3.f), FVector(Right - Left, Lining, 6.f), FQuat::Identity, EMapCollision::None,
				EMapCull::Prop);
		}
		Cursor = Right;
	}
	Piece(Cursor, Length, 0.f, Height);
}

void IronveilMapBuild::Slab(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, const FVector2D& Min, const FVector2D& Max, float Top, const FBox2D& Hole, float Thickness)
{
	auto Piece = [&](const FVector2D& A, const FVector2D& B)
	{
		if (B.X - A.X > 1.f && B.Y - A.Y > 1.f)
		{
			Kit.Box(Frame, Look, FVector((A.X + B.X) * 0.5f, (A.Y + B.Y) * 0.5f, Top - Thickness * 0.5f), FVector(B.X - A.X, B.Y - A.Y, Thickness));
		}
	};
	if (!Hole.bIsValid)
	{
		Piece(Min, Max);
		return;
	}
	// Up to four pieces round the hole: left and right of it full depth, then in front of and behind it.
	const FBox2D Cut(FVector2D(FMath::Max(Hole.Min.X, Min.X), FMath::Max(Hole.Min.Y, Min.Y)), FVector2D(FMath::Min(Hole.Max.X, Max.X), FMath::Min(Hole.Max.Y, Max.Y)));
	Piece(Min, FVector2D(Cut.Min.X, Max.Y));
	Piece(FVector2D(Cut.Max.X, Min.Y), Max);
	Piece(FVector2D(Cut.Min.X, Min.Y), FVector2D(Cut.Max.X, Cut.Min.Y));
	Piece(FVector2D(Cut.Min.X, Cut.Max.Y), FVector2D(Cut.Max.X, Max.Y));
}

float IronveilMapBuild::GroundUnder(const FIronveilMapKit& Kit, const FVector2D& CenterMetres, float Yaw, float Width, float Depth, float& OutLowest)
{
	const FMapFrame Frame(FVector(FIronveilMapGeography::ToWorld2D(CenterMetres), 0.f), Yaw);
	float Highest = -1.0e9f;
	OutLowest = 1.0e9f;
	for (const FVector2D& Corner : { FVector2D(-0.5f, -0.5f), FVector2D(0.5f, -0.5f), FVector2D(0.5f, 0.5f), FVector2D(-0.5f, 0.5f), FVector2D(0.f, 0.f),
		FVector2D(0.f, -0.5f), FVector2D(0.f, 0.5f), FVector2D(-0.5f, 0.f), FVector2D(0.5f, 0.f) })
	{
		const FVector World = Frame.World(FVector(Corner.X * Width, Corner.Y * Depth, 0.f));
		const float Height = Kit.Geography.HeightAt(FIronveilMapGeography::FromWorld2D(FVector2D(World)));
		Highest = FMath::Max(Highest, Height);
		OutLowest = FMath::Min(OutLowest, Height);
	}
	return Highest;
}

// A named namespace: the editor module may build in unity mode, where other files keep helpers of the same names.
namespace IronveilMapKitDetail
{
	/** How far apart a railing's posts stand (a player, 68 cm across, is kept off by its unseen panel anyway). */
	constexpr float RailPostSpacing = 110.f;
	constexpr float RailPost = 5.f;
	/** The gap a cast railing leaves between its panels, where only its two bare rails run, as on the coast's jetties. */
	constexpr float CastPanelGap = 60.f;
	/** A level cast railing shorter than this (with its ends) is one solid block of the casting: no room for openings. */
	constexpr float CastStubLength = 70.f;
	/** Up a stair a cast railing stands on posts instead of panels, spaced evenly at most this far apart. */
	constexpr float CastPostSpacing = 180.f;
	/** How far a cast railing's posts stand above its top rail, their sloped heads clear of it. */
	constexpr float CastPostProud = 3.f;

	FString PlaceName(const FString& Label, const FVector2D& CenterMetres)
	{
		return FString::Printf(TEXT("%s (%.0f, %.0f)"), *Label, CenterMetres.X, CenterMetres.Y);
	}

	/** A box from A to B (local), turned to lie along it, Thickness by Height across. */
	void Beam(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, const FVector& A, const FVector& B, float Thickness, float Height, EMapCollision Collision,
		EMapCull Cull = EMapCull::Prop)
	{
		const FVector Span = B - A;
		const float Length = Span.Size();
		if (Length < 1.f)
		{
			return;
		}
		Kit.Box(Frame, Look, (A + B) * 0.5f, FVector(Length, Thickness, Height), FRotationMatrix::MakeFromX(Span).ToQuat(), Collision, Cull);
	}

	/**
	 * A railing following the line From..To (local points on what it stands on, which may climb): posts (or a cast
	 * railing's panels) up from the line, a top rail and a middle rail along it, and the unseen panel that stops
	 * players; or a solid wall.
	 */
	void RailingAlong(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& From, const FVector& To, EMapSurface Look, IronveilMapBuild::ERailStyle Style)
	{
		using namespace IronveilMapBuild;
		const FVector Up(0.f, 0.f, RailHeight);
		const FVector Span = To - From;
		const float Across = FVector(Span.X, Span.Y, 0.f).Size();
		if (Across < 5.f)
		{
			return;
		}
		if (Style == ERailStyle::Solid)
		{
			// Level or stepped with the stair it guards: one block per stretch of rise, a hand's width thick.
			const int32 Pieces = FMath::Max(1, FMath::CeilToInt(FMath::Abs(Span.Z) / 20.f));
			for (int32 Piece = 0; Piece < Pieces; ++Piece)
			{
				const float A = static_cast<float>(Piece) / Pieces;
				const float B = static_cast<float>(Piece + 1) / Pieces;
				const FVector Low = From + Span * A;
				const FVector High = From + Span * B;
				const float Base = FMath::Min(Low.Z, High.Z) - 40.f;
				const float Top = FMath::Max(Low.Z, High.Z) + RailHeight;
				const FVector Middle((Low.X + High.X) * 0.5f, (Low.Y + High.Y) * 0.5f, (Base + Top) * 0.5f);
				const FVector Flat(High.X - Low.X, High.Y - Low.Y, 0.f);
				Kit.Box(Frame, Look, Middle, FVector(Flat.Size() + 2.f, 18.f, Top - Base), FRotationMatrix::MakeFromX(Flat).ToQuat(), EMapCollision::Block, EMapCull::Prop);
			}
			return;
		}
		// On a stair the posts reach down into the steps, so none stands clear of the step under it.
		const float Sink = FMath::Abs(Span.Z) > 1.f ? 40.f : 0.f;
		if (Style == ERailStyle::Concrete)
		{
			// Cast concrete as on the coast's jetties: the panels (or a stair's posts) painted in Look, and two rails of
			// bare concrete running through their top and middle bars from end to end, as one casting.
			using namespace IronveilMapArt;
			UMaterialInterface* Paint = Kit.Art.Surface(Look);
			UMaterialInterface* Bare = Kit.Art.Surface(EMapSurface::Paving);
			const FVector Along = Span.GetSafeNormal();
			const float HeightScale = RailHeight / RailPanelHeight;
			const float TopRail = (RailPanelTopBar + RailPanelHeight) * 0.5f * HeightScale;
			const float MiddleRail = (RailPanelMiddleBar + RailPanelMiddleBarTop) * 0.5f * HeightScale;
			// How far the last panel or post reaches past each end of the line, and how far past each end the rails run.
			float EndReach = RailPanelDepth * 0.5f;
			float PastFrom = EndReach - 3.f;
			float PastTo = EndReach - 3.f;
			if (Sink == 0.f)
			{
				// Level: a panel every 1.6 m or so, all stretched alike to fill the line exactly; the end ones reach half
				// their depth past its ends, so two lines meeting at a corner close it.
				const float Run = Across + RailPanelDepth;
				const FQuat Facing = FRotationMatrix::MakeFromX(FVector(Span.X, Span.Y, 0.f)).ToQuat();
				if (Run < CastStubLength)
				{
					Kit.Box(Frame, Look, From + Span * 0.5f + FVector(0.f, 0.f, RailHeight * 0.5f), FVector(Run, RailPanelDepth, RailHeight), Facing, EMapCollision::Block, EMapCull::Prop);
				}
				else
				{
					int32 Panels = FMath::Max(1, FMath::RoundToInt((Run + CastPanelGap) / (RailPanelWidth + CastPanelGap)));
					if (Panels == 1 && Run > RailPanelWidth * 1.3f)
					{
						Panels = 2;
					}
					const float Fit = Run / (Panels * RailPanelWidth + (Panels - 1) * CastPanelGap);
					for (int32 Panel = 0; Panel < Panels; ++Panel)
					{
						const float Centre = (Panel * (RailPanelWidth + CastPanelGap) + RailPanelWidth * 0.5f) * Fit - RailPanelDepth * 0.5f;
						Kit.Mesh(EMapMesh::RailPanel, FTransform(Frame.Rotation(Facing), Frame.World(From + Along * Centre), FVector(Fit, 1.f, HeightScale)), EMapCollision::Block,
							EMapCull::Prop, Paint);
					}
				}
			}
			else
			{
				// Up a stair, where a panel cannot follow the pitch: posts, stretched to stand a little above the top rail.
				// The top rail climbs through each and stands taller on the slant, so they rise by as much to keep their
				// heads above it on the uphill side. The one at the stair's head stands on the level the stair climbs to,
				// where the panels it meets are: as tall as they are, the rails ending at its middle, well inside it.
				const float Slope = FMath::Abs(Span.Z) / Across;
				const float PostTop = TopRail + RailBarDepth * 0.5f * FMath::Sqrt(1.f + Slope * Slope) + RailPostWidth * 0.5f * Slope + CastPostProud;
				const FVector PostScale(1.f, 1.f, (PostTop + Sink) / RailPostHeight);
				const FVector HeadScale(1.f, 1.f, (RailHeight + Sink) / RailPostHeight);
				const int32 Gaps = FMath::Max(1, FMath::CeilToInt(Across / CastPostSpacing));
				const int32 Head = Span.Z > 0.f ? Gaps : 0;
				for (int32 Post = 0; Post <= Gaps; ++Post)
				{
					const FVector Foot = From + Span * (static_cast<float>(Post) / Gaps) - FVector(0.f, 0.f, Sink);
					Kit.Mesh(EMapMesh::RailPost, FTransform(Frame.Rotation(FQuat::Identity), Frame.World(Foot), Post == Head ? HeadScale : PostScale), EMapCollision::Block,
						EMapCull::Prop, Paint);
				}
				EndReach = RailPostWidth * 0.5f;
				PastFrom = Head == 0 ? 0.f : EndReach - 3.f;
				PastTo = Head == Gaps ? 0.f : EndReach - 3.f;
			}
			// Short of the last panels' or posts' outer faces, so a rail's flat end never shows.
			auto Rail = [&](float Height, EMapCollision Collision)
			{
				const FVector A = Frame.World(From - Along * PastFrom + FVector(0.f, 0.f, Height));
				const FVector B = Frame.World(To + Along * PastTo + FVector(0.f, 0.f, Height));
				const FVector Scale(FVector::Dist(A, B) / RailBarLength, 1.f, 1.f);
				Kit.Mesh(EMapMesh::RailBar, FTransform(FRotationMatrix::MakeFromX(B - A).ToQuat(), A, Scale), Collision, EMapCull::Prop, Bare);
			};
			Rail(TopRail, EMapCollision::Block);
			Rail(MiddleRail, EMapCollision::None);
		}
		else
		{
			const int32 Gaps = FMath::Max(1, FMath::CeilToInt(Across / RailPostSpacing));
			for (int32 Post = 0; Post <= Gaps; ++Post)
			{
				const FVector Foot = From + Span * (static_cast<float>(Post) / Gaps);
				Kit.Box(Frame, Look, Foot + FVector(0.f, 0.f, (RailHeight - Sink) * 0.5f), FVector(RailPost, RailPost, RailHeight + Sink), FQuat::Identity, EMapCollision::Block,
					EMapCull::Prop);
			}
			Beam(Kit, Frame, Look, From + Up, To + Up, 6.f, 5.f, EMapCollision::Block);
			Beam(Kit, Frame, Look, From + Up * 0.5f, To + Up * 0.5f, 4.f, 4.f, EMapCollision::None, EMapCull::Prop);
		}
		// The panel reaches from just above the floor to the top rail, so nothing walks under or between.
		Beam(Kit, Frame, Look, From + FVector(0.f, 0.f, RailHeight * 0.5f + 5.f), To + FVector(0.f, 0.f, RailHeight * 0.5f + 5.f), 4.f, RailHeight - 10.f, EMapCollision::Railing);
	}

	/** Steps up from FaceY outward to the floor of a door Width wide at local X, Rise above the ground in front. */
	float EntranceSteps(FIronveilMapKit& Kit, const FMapFrame& Frame, float X, float FaceY, float Outward, float Width, float Rise, EMapSurface Look)
	{
		using namespace IronveilMapBuild;
		// Up to a hand's height is one easy step on to the plinth.
		if (Rise <= 26.f)
		{
			return 0.f;
		}
		constexpr float Riser = 18.f;
		constexpr float Tread = 30.f;
		const float Run = StairRun(Rise, Riser, Tread);
		// The stair climbs along its frame's X toward the door: turned to face back at the wall.
		const FMapFrame Flight = Frame.Child(FVector(X, FaceY + Outward * Run, 0.f), Outward < 0.f ? 90.f : -90.f);
		const EStairRail Rails = Rise > 90.f ? EStairRail::Both : EStairRail::None;
		Stairs(Kit, Flight, FVector(0.f, 0.f, -Rise), Rise, Width, Look, Riser, Tread, Rails, EMapSurface::Metal);
		// A footing under it, so the steps never stand clear of falling ground.
		Kit.Box(Flight, Look, FVector(Run * 0.5f, 0.f, -Rise - 40.f), FVector(Run, Width, 80.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// Kept clear of trees, props and spawn points, as the building is.
		const FVector2D Middle = FIronveilMapGeography::FromWorld2D(FVector2D(Flight.World(FVector(Run * 0.5f, 0.f, 0.f))));
		Kit.Reserve(Middle, FVector2D(Run * 0.005f, Width * 0.005f), Flight.Rotation().Rotator().Yaw, 0.5);
		return Run;
	}
}

namespace IronveilMapKitDetail
{
	/**
	 * What is laid on the ground before a door (FBuildingSpec::EFrontage), from just under its bottom step outward: a
	 * landing, a path on to a road close in front meeting its surface flush, a garden path, or a forecourt with a kerb.
	 * One slab following the ground's fall along it, reaching well below the ground at its edges so it never floats, and
	 * never more than a few centimetres proud of it (no vault prompt on a doorstep). Its ground is reserved, so nothing
	 * grows or stands on it.
	 */
	void LayFrontage(FIronveilMapKit& Kit, const FMapFrame& Frame, const FBuildingSpec& Spec, FBuildingSpec::EFrontage Kind, float DoorX, float FaceY, float Outward,
		float StepsRun, float StepsWidth)
	{
		using EFrontage = FBuildingSpec::EFrontage;
		if (Kind == EFrontage::None)
		{
			return;
		}
		const float Floor = Frame.World(FVector::ZeroVector).Z;
		auto Metres = [&](float X, float Y) { return FIronveilMapGeography::FromWorld2D(FVector2D(Frame.World(FVector(X, Y, 0.f)))); };
		auto Ground = [&](float X, float Y) { return Kit.Geography.HeightAt(Metres(X, Y)); };
		// From 10 cm under the bottom step.
		const float Start = FaceY + Outward * FMath::Max(StepsRun - 10.f, 0.f);
		const bool bCourt = Kind == EFrontage::Court;
		// A garden path narrower than its gate; a landing a little wider than the steps.
		const float Width = bCourt ? Spec.FrontageWidth : (Kind == EFrontage::Path ? 130.f : FMath::Max(StepsWidth + 60.f, 180.f));
		// A garden path's depth counts from the door's wall, so it ends at the gate whatever the steps' length.
		float Length = bCourt ? Spec.FrontageDepth + 10.f : (Kind == EFrontage::Path ? FMath::Max(Spec.FrontageDepth - (StepsRun - 10.f), 60.f) : 170.f);
		// Over the ground: a forecourt a little higher, above any road's surface, so a road ending on it runs under its edge.
		const float Lift = bCourt ? 9.f : 3.f;
		float EndTop = 0.f;
		bool bToRoad = false;
		if (!bCourt)
		{
			// A road or lane a few metres on: run the paving on to its edge (at either side of the paving, whichever is
			// further, so no corner of ground is left between them), stopping short of anything standing in the way.
			const float Reach = Length + 600.f;
			float Hit = -1.f;
			for (float Along = 40.f; Along <= Reach; Along += 25.f)
			{
				bool bBlocked = false;
				bool bOnRoad = true;
				for (const float Side : { -0.5f, 0.f, 0.5f })
				{
					const FVector2D P = Metres(DoorX + Side * Width, Start + Outward * Along);
					bOnRoad &= Kit.Geography.RoadDistance(P) <= 0.0;
					bBlocked |= Along > 60.f && !Kit.ClearOfStructures(P, 0.25);
				}
				if (bBlocked)
				{
					break;
				}
				if (bOnRoad)
				{
					Hit = Along;
					break;
				}
			}
			if (Hit > 0.f)
			{
				// On a metre under the road, just below its surface: a road's end is square where its reach is round,
				// and a street's verge lies under the paving, so the two meet with nothing between them.
				Length = Hit + 120.f;
				double Edge = 0.0;
				float Surface = 0.f;
				if (Kit.Geography.RoadSurfaceAt(Metres(DoorX, Start + Outward * Hit), Edge, Surface))
				{
					EndTop = Surface - 1.f;
					bToRoad = true;
				}
			}
		}
		const float StartTop = Ground(DoorX, Start) + Lift;
		// Ground in front as high as the floor (a house in a dip): no paving to stand at its threshold.
		if (StartTop > Floor - 3.f)
		{
			return;
		}
		// A road higher than the door's threshold: a landing only (a path never climbs from the foot of the steps to over
		// the floor it serves).
		if (bToRoad && EndTop > Floor - 3.f)
		{
			bToRoad = false;
			Length = 170.f;
		}
		if (!bToRoad)
		{
			// On ground rising in front, never above the door's clear space; the rising ground covers its far end.
			// A forecourt as much as a path follows the ground's fall away from the door.
			EndTop = FMath::Min(Ground(DoorX, Start + Outward * Length) + Lift, Floor + 15.f);
		}
		// Deep enough under its lowest corner that no edge stands clear of falling ground.
		float LowestGround = TNumericLimits<float>::Max();
		for (const float Side : { -0.5f, 0.5f })
		{
			for (const float Share : { 0.f, 0.5f, 1.f })
			{
				LowestGround = FMath::Min(LowestGround, Ground(DoorX + Side * Width, Start + Outward * Length * Share));
			}
		}
		const float Thickness = FMath::Max(30.f, FMath::Min(StartTop, EndTop) - LowestGround + 10.f);
		const FVector Along(0.f, Outward * Length, EndTop - StartTop);
		const FQuat Rotation = FRotationMatrix::MakeFromYZ(Along.GetSafeNormal(), FVector::UpVector).ToQuat();
		const FVector TopMiddle(DoorX, Start + Outward * Length * 0.5f, (StartTop + EndTop) * 0.5f - Floor);
		const FVector Middle = TopMiddle - Rotation.RotateVector(FVector(0.f, 0.f, Thickness * 0.5f));
		Kit.Box(Frame, Spec.FrontageLook, Middle, FVector(Width, Along.Size(), Thickness), Rotation, EMapCollision::Block, EMapCull::Prop);
		if (bCourt)
		{
			// A kerb round it, a little proud of the paving.
			constexpr float Kerb = 25.f;
			const float HalfW = Width * 0.5f - Kerb * 0.5f;
			const float HalfL = Along.Size() * 0.5f - Kerb * 0.5f;
			const FVector Sides[] = { FVector(-HalfW, 0.f, 0.f), FVector(HalfW, 0.f, 0.f), FVector(0.f, -HalfL, 0.f), FVector(0.f, HalfL, 0.f) };
			const FVector Sizes[] = { FVector(Kerb, Along.Size(), 0.f), FVector(Kerb, Along.Size(), 0.f), FVector(Width, Kerb, 0.f), FVector(Width, Kerb, 0.f) };
			for (int32 Index = 0; Index < 4; ++Index)
			{
				const FVector KerbMiddle = TopMiddle + Rotation.RotateVector(Sides[Index] + FVector(0.f, 0.f, 2.f - Thickness * 0.5f));
				Kit.Box(Frame, EMapSurface::Stone, KerbMiddle, FVector(Sizes[Index].X, Sizes[Index].Y, Thickness + 4.f), Rotation, EMapCollision::Block, EMapCull::Prop);
			}
		}
		const FVector2D Centre = Metres(DoorX, Start + Outward * Length * 0.5f);
		Kit.Reserve(Centre, FVector2D(Width / 200.0, Length / 200.0), Spec.Yaw, 0.3);
		if (bCourt || bToRoad)
		{
			// The forecourts and the paths that meet a road, for checking each one (pictures from the log).
			const FVector Door = Frame.World(FVector(DoorX, FaceY, 0.f));
			const FVector Out = Frame.World(FVector(DoorX, FaceY + Outward * 100.f, 0.f)) - Door;
			UE_LOG(LogIronveilContent, Display, TEXT("Frontage: %s %s at world (%.0f, %.0f) facing (%.3f, %.3f), %.1f by %.1f m, height %.0f."), *Spec.Label,
				bCourt ? TEXT("court") : TEXT("path to a road"), Door.X, Door.Y, Out.X / 100.f, Out.Y / 100.f, Width / 100.f, Length / 100.f, StartTop);
		}
	}
}

float IronveilMapBuild::DoorSteps(FIronveilMapKit& Kit, const FMapFrame& Frame, float X, float FaceY, float Outward, float Width, EMapSurface Look)
{
	using namespace IronveilMapKitDetail;
	const float Floor = Frame.World(FVector::ZeroVector).Z;
	auto Below = [&](float Y)
	{
		const FVector World = Frame.World(FVector(X, Y, 0.f));
		return Floor - Kit.Geography.HeightAt(FIronveilMapGeography::FromWorld2D(FVector2D(World)));
	};
	// The rise to the ground just outside, then to where the steps would end, whichever is lower.
	float Rise = Below(FaceY + Outward * 100.f);
	Rise = FMath::Max(Rise, Below(FaceY + Outward * (StairRun(FMath::Max(Rise, 1.f), 18.f, 30.f) + 20.f)));
	return EntranceSteps(Kit, Frame, X, FaceY, Outward, Width, Rise, Look);
}

FVector IronveilMapBuild::OutsideDoor(const FIronveilMapKit& Kit, const FMapFrame& Frame, float X, float FaceY, float Outward, float Run)
{
	const FVector World = Frame.World(FVector(X, FaceY + Outward * (Run + 70.f), 0.f));
	return FVector(World.X, World.Y, Kit.Geography.HeightAt(FIronveilMapGeography::FromWorld2D(FVector2D(World))));
}

float IronveilMapBuild::StairRun(float Rise, float StepHeight, float StepDepthValue)
{
	return FMath::Max(1, FMath::RoundToInt(Rise / StepHeight)) * StepDepthValue;
}

void IronveilMapBuild::Railing(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& From, const FVector& To, EMapSurface Look, ERailStyle Style)
{
	using namespace IronveilMapKitDetail;
	RailingAlong(Kit, Frame, From, To, Look, Style);
}

float IronveilMapBuild::Stairs(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& Bottom, float Rise, float Width, EMapSurface Look, float StepHeight, float StepDepthValue,
	EStairRail Rails, EMapSurface RailLook, ERailStyle RailStyle)
{
	using namespace IronveilMapKitDetail;
	const int32 Steps = FMath::Max(1, FMath::RoundToInt(Rise / StepHeight));
	const float Height = Rise / Steps;
	for (int32 Step = 1; Step <= Steps; ++Step)
	{
		const float Top = Bottom.Z + Height * Step;
		const float X = Bottom.X + StepDepthValue * (Step - 0.5f);
		Kit.Box(Frame, Look, FVector(X, Bottom.Y, (Bottom.Z + Top) * 0.5f), FVector(StepDepthValue, Width, Top - Bottom.Z), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	}
	const float Run = Steps * StepDepthValue;
	// The railing follows the line of the step edges, from the foot of the first step to the head of the last, set
	// in a little from the stair's side so a solid one (or a cast one's stout posts) does not overhang it.
	const float Inset = RailStyle == ERailStyle::Posts ? 4.f : 9.f;
	for (const float Side : { 1.f, -1.f })
	{
		const bool bWanted = Rails == EStairRail::Both || (Side > 0.f ? Rails == EStairRail::Left : Rails == EStairRail::Right);
		if (!bWanted)
		{
			continue;
		}
		const float Y = Bottom.Y + Side * (Width * 0.5f - Inset);
		RailingAlong(Kit, Frame, FVector(Bottom.X, Y, Bottom.Z + Height), FVector(Bottom.X + Run, Y, Bottom.Z + Rise), RailLook, RailStyle);
	}
	return Run;
}

namespace IronveilMapKitDetail
{
	/**
	 * A stair core as homes and offices build them: two flights side by side, each climbing half a storey, the first
	 * from the core's open front toward the back wall, a half landing across the back, the second back to the front,
	 * with a wall between the flights and walls down both sides (a dog-leg stair). It stands against the back wall in
	 * the middle of the building, away from the corners and the doors, with clear floor in front of it on every storey.
	 */
	struct FStairCore
	{
		bool bValid = false;
		/** Local X of the core's middle; Y of the back wall's inner face and of the core's open front. */
		float CenterX = 0.f;
		float BackY = 0.f;
		float FrontY = 0.f;
		/** One flight's run along Y, its steps and their rise. */
		float Run = 0.f;
		int32 Steps = 0;
		float StepHeight = 0.f;
		/** The first flight climbs on the -X side (else on the +X side). */
		bool bFirstOnLeft = true;

		/** Wide enough for two players abreast, up or down, or passing each other. */
		static constexpr float FlightWidth = 180.f;
		static constexpr float Spine = 20.f;
		static constexpr float SideWall = 15.f;
		/** As deep as a flight is wide, so two can turn on it together. */
		static constexpr float HalfLanding = 180.f;
		static constexpr float Tread = 28.f;
		/** Clear floor kept in front of the core on every storey: room for two to turn from one flight to the next. */
		static constexpr float Approach = 200.f;
		/** Never closer than this to a side wall, so the core never stands in a corner. */
		static constexpr float SideClearance = 120.f;

		float InnerHalf() const { return FlightWidth + Spine * 0.5f; }
		float OuterHalf() const { return InnerHalf() + SideWall; }
		float FirstX() const { return CenterX + (bFirstOnLeft ? -1.f : 1.f) * (Spine * 0.5f + FlightWidth * 0.5f); }
		float SecondX() const { return CenterX + (bFirstOnLeft ? 1.f : -1.f) * (Spine * 0.5f + FlightWidth * 0.5f); }
		float LandingY() const { return FrontY + Run + HalfLanding * 0.5f; }
		/** The well both flights and the half landing fill, inside the core's walls. */
		FBox2D Well() const { return FBox2D(FVector2D(CenterX - InnerHalf(), FrontY), FVector2D(CenterX + InnerHalf(), BackY)); }
		FBox2D Footprint() const { return FBox2D(FVector2D(CenterX - OuterHalf(), FrontY), FVector2D(CenterX + OuterHalf(), BackY)); }
		FBox2D ApproachZone() const { return FBox2D(FVector2D(CenterX - OuterHalf(), FrontY - Approach), FVector2D(CenterX + OuterHalf(), FrontY)); }
		/** The X range of the first flight's half of the well (from the side wall to the spine). */
		FVector2D FirstSide() const
		{
			return bFirstOnLeft ? FVector2D(CenterX - InnerHalf(), CenterX - Spine * 0.5f) : FVector2D(CenterX + Spine * 0.5f, CenterX + InnerHalf());
		}
		FVector2D SecondSide() const
		{
			return bFirstOnLeft ? FVector2D(CenterX + Spine * 0.5f, CenterX + InnerHalf()) : FVector2D(CenterX - InnerHalf(), CenterX - Spine * 0.5f);
		}
	};

	/**
	 * Where a building of this plan puts its stair core, or none when it is too small for one: in the middle of the back
	 * wall, or with Side against the left (-1) or right (+1) wall (a side hall's stair, along a terrace's party wall).
	 */
	FStairCore PlanStairCore(const FVector2D& InnerMin, const FVector2D& InnerMax, float FloorHeight, float DoorX, float Side = 0.f)
	{
		FStairCore Core;
		Core.Steps = FMath::CeilToInt(FloorHeight * 0.5f / 19.f);
		Core.StepHeight = FloorHeight * 0.5f / Core.Steps;
		Core.Run = Core.Steps * FStairCore::Tread;
		Core.BackY = InnerMax.Y;
		Core.FrontY = Core.BackY - Core.Run - FStairCore::HalfLanding;
		// In from the front door (1.5 m), the approach, then the core.
		const bool bDeepEnough = Core.FrontY - FStairCore::Approach >= InnerMin.Y + 150.f;
		const float MinX = InnerMin.X + FStairCore::SideClearance + Core.OuterHalf();
		const float MaxX = InnerMax.X - FStairCore::SideClearance - Core.OuterHalf();
		Core.bValid = bDeepEnough && MinX <= MaxX;
		Core.CenterX = MinX <= MaxX ? FMath::Clamp(0.f, MinX, MaxX) : 0.f;
		if (Side != 0.f)
		{
			// With a room's width (2.5 m) left beside it.
			Core.CenterX = Side > 0.f ? InnerMax.X - Core.OuterHalf() : InnerMin.X + Core.OuterHalf();
			Core.bValid = bDeepEnough && InnerMax.X - InnerMin.X >= Core.OuterHalf() * 2.f + 250.f;
		}
		// The first flight on the door's side: the way in leads straight to it.
		Core.bFirstOnLeft = DoorX <= Core.CenterX;
		return Core;
	}

	/**
	 * One flight of solid steps with a sloping soffit under it (so the flight above it on the next storey leaves full
	 * headroom): it climbs along the frame's +X from Bottom (local) by Rise in Steps steps, Width wide.
	 */
	void SoffitFlight(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& Bottom, float Rise, int32 Steps, float Tread, float Width, EMapSurface Look)
	{
		const float Height = Rise / Steps;
		constexpr float Waist = 14.f;
		for (int32 Step = 1; Step <= Steps; ++Step)
		{
			const float Top = Bottom.Z + Height * Step;
			Kit.Box(Frame, Look, FVector(Bottom.X + Tread * (Step - 0.5f), Bottom.Y, Top - (Height + Waist) * 0.5f), FVector(Tread, Width, Height + Waist), FQuat::Identity,
				EMapCollision::Block, EMapCull::Prop);
		}
		// The soffit: a slab under the steps' back corners, from the second step to the last.
		const float Pitch = FMath::Atan2(Height, Tread);
		const FVector From(Bottom.X + Tread, Bottom.Y, Bottom.Z - Waist + 4.f);
		const FVector To(Bottom.X + Tread * Steps, Bottom.Y, Bottom.Z + Height * (Steps - 1) - Waist + 4.f);
		const FVector Span = To - From;
		const FVector Middle = (From + To) * 0.5f - FVector(0.f, 0.f, 8.f / FMath::Cos(Pitch));
		// Plastered underneath, whatever the steps are laid with.
		Kit.Box(Frame, Kit.IsMerging() ? EMapSurface::PlasterWhite : Look, Middle, FVector(Span.Size() + Tread * 0.5f, Width, 16.f), FQuat(FVector::RightVector, -Pitch), EMapCollision::Block,
			EMapCull::Prop);
	}

	/** A plain handrail on a wall beside a flight (no collision): along local +X from From to To at hand height. */
	void Handrail(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& From, const FVector& To, EMapSurface Look)
	{
		const FVector Up(0.f, 0.f, 90.f);
		Beam(Kit, Frame, Look, From + Up, To + Up, 7.f, 7.f, EMapCollision::None, EMapCull::Prop);
	}

	/**
	 * The core's storey Floor: its side walls and spine (a storey high), and, when Climbs, the two flights and the
	 * half landing up to the next storey. Look is the walls' look, StairLook the steps', RailLook the rails'. bFlightAbove:
	 * the next storey climbs on, over this one's first flight.
	 */
	void BuildStairCoreStorey(FIronveilMapKit& Kit, const FMapFrame& Frame, const FStairCore& Core, float Z0, float FloorHeight, bool bClimbs, EMapSurface Look, EMapSurface StairLook,
		EMapSurface RailLook, bool bFlightAbove = false)
	{
		const float Depth = Core.BackY - Core.FrontY;
		for (const float Side : { -1.f, 1.f })
		{
			Kit.Box(Frame, Look, FVector(Core.CenterX + Side * (Core.InnerHalf() + FStairCore::SideWall * 0.5f), (Core.FrontY + Core.BackY) * 0.5f, Z0 + FloorHeight * 0.5f),
				FVector(FStairCore::SideWall, Depth, FloorHeight));
		}
		// The spine between the flights, stopping where the half landing runs round its end.
		Kit.Box(Frame, Look, FVector(Core.CenterX, Core.FrontY + Core.Run * 0.5f, Z0 + FloorHeight * 0.5f), FVector(FStairCore::Spine, Core.Run, FloorHeight));
		if (!bClimbs)
		{
			return;
		}
		const float Half = FloorHeight * 0.5f;
		// First flight toward the back (a frame turned +90 climbs along +Y; its Y is the building's -X).
		const FMapFrame Up = Frame.Child(FVector(Core.FirstX(), Core.FrontY, 0.f), 90.f);
		SoffitFlight(Kit, Up, FVector(0.f, 0.f, Z0), Half, Core.Steps, FStairCore::Tread, FStairCore::FlightWidth, StairLook);
		// The half landing across the back.
		Kit.Box(Frame, StairLook, FVector(Core.CenterX, Core.FrontY + Core.Run + FStairCore::HalfLanding * 0.5f, Z0 + Half - 10.f),
			FVector(Core.InnerHalf() * 2.f, FStairCore::HalfLanding, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// Second flight back toward the front (turned -90 it climbs along -Y).
		const FMapFrame Back = Frame.Child(FVector(Core.SecondX(), Core.FrontY + Core.Run, 0.f), -90.f);
		SoffitFlight(Kit, Back, FVector(0.f, 0.f, Z0 + Half), Half, Core.Steps, FStairCore::Tread, FStairCore::FlightWidth, StairLook);
		if (Kit.IsMerging())
		{
			// The landing's underside and the slab's edge round the well, plastered like the ceiling they carry on.
			Kit.Finish(Frame, EMapSurface::PlasterWhite, FVector(Core.CenterX, Core.FrontY + Core.Run + FStairCore::HalfLanding * 0.5f, Z0 + Half - 21.f),
				FVector(Core.InnerHalf() * 2.f, FStairCore::HalfLanding, 2.f));
			Kit.Finish(Frame, EMapSurface::PlasterWhite, FVector(Core.CenterX, Core.FrontY + Core.Run + 0.6f, Z0 + Half - 11.5f), FVector(Core.InnerHalf() * 2.f, 2.f, 21.f));
			if (bFlightAbove)
			{
				// The ceiling carried on under the next flight's first step to where its soffit starts: a black slot was left
				// between them (gate 3, 2026-12-24). The step hides the slab's edge.
				Kit.Finish(Frame, EMapSurface::PlasterWhite, FVector(Core.CenterX, Core.FrontY + 12.f, Z0 + FloorHeight - 21.f), FVector(Core.InnerHalf() * 2.f, 24.f, 2.f));
			}
			else
			{
				Kit.Finish(Frame, EMapSurface::PlasterWhite, FVector(Core.CenterX, Core.FrontY + 0.6f, Z0 + FloorHeight - 11.5f), FVector(Core.InnerHalf() * 2.f, 2.f, 21.f));
			}
		}
		// Handrails on the side walls, following each flight.
		// Clear of the wall's face (no flicker where they would meet it), thick enough to read from across the room.
		const float FirstWall = Core.CenterX + (Core.bFirstOnLeft ? -1.f : 1.f) * (Core.InnerHalf() - 9.f);
		const float SecondWall = Core.CenterX + (Core.bFirstOnLeft ? 1.f : -1.f) * (Core.InnerHalf() - 9.f);
		if (Kit.IsMerging())
		{
			// Round, its ends turned into the wall on plates, and on cranked iron brackets under it: square and sawn off it
			// read as a loose board (gate 1, 2026-12-23).
			struct FRail
			{
				float X;
				float Front;
				float Back;
			};
			for (const FRail& Rail : { FRail{ FirstWall, Z0 + 90.f, Z0 + Half + 90.f }, FRail{ SecondWall, Z0 + FloorHeight + 90.f, Z0 + Half + 90.f } })
			{
				constexpr float Thick = 5.2f;
				const float Toward = Rail.X < Core.CenterX ? -1.f : 1.f;
				const float Face = Rail.X + Toward * 9.f;
				// Down (or up) the flight, then level a hand's length over the half landing.
				const FVector Foot(Rail.X, Core.FrontY + 5.f, FMath::Lerp(Rail.Front, Rail.Back, 5.f / Core.Run));
				const FVector Bend(Rail.X, Core.FrontY + Core.Run, Rail.Back);
				const FVector End(Rail.X, Core.FrontY + Core.Run + 24.f, Rail.Back);
				IronveilMapFittings::Rod(Kit, Frame, RailLook, Foot, Bend, Thick);
				IronveilMapFittings::Rod(Kit, Frame, RailLook, Bend - FVector(0.f, 1.2f, 0.f), End, Thick);
				for (const FVector& Stop : { Foot, End })
				{
					// The turn: a short length askew, then straight into the wall.
					const float In = Stop.Y < Core.FrontY + 50.f ? -1.f : 1.f;
					const FVector Corner = Stop + FVector(Toward * 2.6f, In * 1.6f, 0.f);
					IronveilMapFittings::Rod(Kit, Frame, RailLook, Stop - FVector(0.f, In * 1.5f, 0.f), Corner, Thick);
					IronveilMapFittings::Rod(Kit, Frame, RailLook, Corner - FVector(Toward * 1.f, In * 0.4f, 0.f), FVector(Face, Corner.Y, Corner.Z), Thick);
					Kit.Cylinder(RailLook, Frame.World(FVector(Face - Toward * 0.8f, Corner.Y, Corner.Z)), 9.f, 1.6f, Frame.Rotation(FQuat(FVector::RightVector, HALF_PI)), EMapCollision::None, EMapCull::Small);
				}
				for (const float Share : { 0.14f, 0.5f, 0.86f })
				{
					const FVector On(Rail.X, Core.FrontY + Core.Run * Share, FMath::Lerp(Rail.Front, Rail.Back, Share));
					const FVector Elbow = On - FVector(0.f, 0.f, 6.5f);
					IronveilMapFittings::Rod(Kit, Frame, EMapSurface::PaintBlack, On - FVector(0.f, 0.f, 1.5f), Elbow, 1.6f);
					IronveilMapFittings::Rod(Kit, Frame, EMapSurface::PaintBlack, Elbow, FVector(Face, Elbow.Y, Elbow.Z - 1.5f), 1.6f);
					Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(FVector(Face - Toward * 0.5f, Elbow.Y, Elbow.Z - 1.5f)), 6.5f, 1.f, Frame.Rotation(FQuat(FVector::RightVector, HALF_PI)),
						EMapCollision::None, EMapCull::Small);
				}
			}
			return;
		}
		Beam(Kit, Frame, RailLook, FVector(FirstWall, Core.FrontY, Z0 + 90.f), FVector(FirstWall, Core.FrontY + Core.Run, Z0 + Half + 90.f), 7.f, 7.f, EMapCollision::None, EMapCull::Prop);
		Beam(Kit, Frame, RailLook, FVector(SecondWall, Core.FrontY + Core.Run, Z0 + Half + 90.f), FVector(SecondWall, Core.FrontY, Z0 + FloorHeight + 90.f), 7.f, 7.f, EMapCollision::None,
			EMapCull::Prop);
	}

	/** A piece of furniture's spot against a wall: its middle and turn (local), and its footprint. */
	struct FFurnitureSpot
	{
		FVector Center;
		float Yaw = 0.f;
		FBox2D Box;
	};

	/**
	 * A spot against one of the room's walls, chosen at random, for a piece SizeX along the wall and SizeY out from it
	 * (its local +Y toward the wall), Gap clear of the wall.
	 */
	FFurnitureSpot AgainstWall(FRandomStream& Random, const FVector2D& InnerMin, const FVector2D& InnerMax, float Z0, float SizeX, float SizeY, float Gap)
	{
		FFurnitureSpot Spot;
		const int32 Wall = Random.RandRange(0, 3);
		const float Out = Gap + SizeY * 0.5f;
		if (Wall < 2)
		{
			const float X = Random.FRandRange(InnerMin.X + SizeX * 0.5f + 40.f, FMath::Max(InnerMin.X + SizeX * 0.5f + 41.f, InnerMax.X - SizeX * 0.5f - 40.f));
			const bool bBack = Wall == 0;
			Spot.Center = FVector(X, bBack ? InnerMax.Y - Out : InnerMin.Y + Out, Z0);
			Spot.Yaw = bBack ? 0.f : 180.f;
			Spot.Box = FBox2D(FVector2D(X - SizeX * 0.5f, Spot.Center.Y - SizeY * 0.5f), FVector2D(X + SizeX * 0.5f, Spot.Center.Y + SizeY * 0.5f));
		}
		else
		{
			const float Y = Random.FRandRange(InnerMin.Y + SizeX * 0.5f + 40.f, FMath::Max(InnerMin.Y + SizeX * 0.5f + 41.f, InnerMax.Y - SizeX * 0.5f - 40.f));
			const bool bLeft = Wall == 2;
			Spot.Center = FVector(bLeft ? InnerMin.X + Out : InnerMax.X - Out, Y, Z0);
			// Turned +90 a piece's +Y points to the building's -X (the left wall), turned -90 to its +X.
			Spot.Yaw = bLeft ? 90.f : -90.f;
			Spot.Box = FBox2D(FVector2D(Spot.Center.X - SizeY * 0.5f, Y - SizeX * 0.5f), FVector2D(Spot.Center.X + SizeY * 0.5f, Y + SizeX * 0.5f));
		}
		return Spot;
	}

	// ----------------------------------------------------------------------------------------------------------------
	// Floor plans (Local/Design/House_Architecture_Spec.md): rooms first, then the windows, inner walls, doorways and
	// furniture that follow from them.
	// ----------------------------------------------------------------------------------------------------------------

	/** What a room on a floor is for: its windows, furniture and doorway follow from it. */
	enum class ERoom : uint8
	{
		Hall,
		GreatHall,
		Living,
		Dining,
		Kitchen,
		Bedroom,
		Study,
		Shop,
		Workshop,
		Classroom,
		Office,
		Guest,
		/** Shelving and open floor. */
		Store
	};

	bool IsCirculation(ERoom Kind)
	{
		return Kind == ERoom::Hall || Kind == ERoom::GreatHall;
	}

	const TCHAR* RoomName(ERoom Kind)
	{
		static const TCHAR* const Names[] = { TEXT("Hall"), TEXT("GreatHall"), TEXT("Living"), TEXT("Dining"), TEXT("Kitchen"), TEXT("Bedroom"), TEXT("Study"), TEXT("Shop"), TEXT("Workshop"), TEXT("Classroom"), TEXT("Office"), TEXT("Guest"), TEXT("Store") };
		static_assert(UE_ARRAY_COUNT(Names) == static_cast<int32>(ERoom::Store) + 1, "a name for every room");
		return Names[static_cast<int32>(Kind)];
	}

	struct FRoom
	{
		FBox2D Box = FBox2D(ForceInit);
		ERoom Kind = ERoom::Hall;
		/** Its doorway: a point on the side it is entered from and one inside it, a little way off the wall each. */
		bool bHasDoor = false;
		FVector2D DoorOutside = FVector2D::ZeroVector;
		FVector2D DoorInside = FVector2D::ZeroVector;
	};

	/** An inner wall along X (at Y = At) or along Y (at X = At) from Start to End, with openings (middle, width). */
	struct FInnerWall
	{
		bool bAlongX = true;
		float At = 0.f;
		float Start = 0.f;
		float End = 0.f;
		TArray<FVector2D> Openings;
	};

	struct FFloorPlan
	{
		TArray<FRoom> Rooms;
		TArray<FInnerWall> Walls;
		/** A great hall's well open to the floor below, railed round on this floor (invalid when there is none). */
		FBox2D Void = FBox2D(ForceInit);
	};

	/** A doorway between rooms: as wide and as tall as every door (MapDoorWidth). */
	constexpr float InnerDoorWidth = MapDoorWidth;
	constexpr float InnerDoorHeight = MapDoorHeight;
	constexpr float InnerWallThickness = 12.f;
	/** Upstairs round a great hall's void: room for two to pass. */
	constexpr float GalleryWidth = 220.f;
	/**
	 * No room narrower than this; a strip narrower stays part of the room beside it. With the camera 2.6 m behind a
	 * player, a room must be 5 m across for them to see the doorway they face and fight in it, as the rooms of the
	 * battle royale games on phones are (5 m and up, most of them 6 to 8 m, few to a floor).
	 */
	constexpr float MinRoomWidth = 500.f;
	/** Rooms this deep or deeper are split into a front room and a back room (each 6 m or more), else run through. */
	constexpr float TwoRowDepth = 1200.f;
	/** Side by side along a wide stretch (offices, classrooms, a hotel's rooms), rooms about this wide. */
	constexpr float TargetRoomWidth = 800.f;
	/** The stretch of wall a doorway needs: its width and a little wall either side. */
	constexpr float DoorStretch = InnerDoorWidth + 50.f;

	struct FPlanInputs
	{
		FVector2D Min = FVector2D::ZeroVector;
		FVector2D Max = FVector2D::ZeroVector;
		bool bStairs = false;
		FStairCore Core;
		float DoorX = 0.f;
		int32 Floors = 1;
		FBuildingSpec::EPlan Plan = FBuildingSpec::EPlan::Auto;
		FBuildingSpec::EUse Use = FBuildingSpec::EUse::Home;
		bool bShopFront = false;
		bool bWorkTables = false;
		/** Each floor a flat of its own, the upper ones reached by a stair outside (FBuildingSpec::bOutsideStair). */
		bool bOutsideStair = false;
		/** The upper flats' door at the head of the outside stair. */
		float UpperDoorX = 0.f;
	};

	/**
	 * Whether a home's floors are two rooms side by side, either side of the middle of its inner box (X = 0), rather than
	 * one room: when both come out 5 m wide or more, the stair's with the core and 1.2 m of floor beside it.
	 */
	bool HomeHasTwoRooms(FBuildingSpec::EUse Use, FBuildingSpec::EPlan Plan, bool bStairs, float InnerWidth)
	{
		using EPlan = FBuildingSpec::EPlan;
		if (Use != FBuildingSpec::EUse::Home || Plan == EPlan::GreatHall || Plan == EPlan::Open || Plan == EPlan::SideHall)
		{
			return false;
		}
		const float StairRoom = 2.f * FStairCore().OuterHalf() + FStairCore::SideClearance;
		return InnerWidth >= 2.f * (bStairs ? FMath::Max(StairRoom, MinRoomWidth) : MinRoomWidth);
	}

	/** Where a room stands in a plan: what it is for follows from it. */
	struct FRoomPlace
	{
		int32 Floor = 0;
		bool bFront = true;
		bool bLeft = true;
		/** How many rooms on from the hall (or from the front door's room). */
		int32 Column = 0;
	};

	/**
	 * What a room of an office, a school, a barracks, a hotel or a great house is for, by where it stands. A great house
	 * keeps its formal rooms below (the living room at the front with the study behind it, the dining room across the
	 * hall with the kitchen behind it) and its bedrooms above.
	 */
	ERoom RoomFor(const FPlanInputs& In, const FRoomPlace& Place)
	{
		using EUse = FBuildingSpec::EUse;
		const bool bGround = Place.Floor == 0;
		const bool bFront = Place.bFront;
		switch (In.Use)
		{
		case EUse::Hotel:
		{
			// Below, along the front either side of the lobby in turn, the lounge and the restaurant by it, then a shop and
			// the restaurant's far end; the kitchen, the offices and a store behind. Guest rooms above.
			static const ERoom FrontRooms[] = { ERoom::Living, ERoom::Dining, ERoom::Shop, ERoom::Dining };
			static const ERoom BackRooms[] = { ERoom::Kitchen, ERoom::Office, ERoom::Store, ERoom::Office };
			const int32 Turn = (Place.Column * 2 + (Place.bLeft ? 0 : 1)) % 4;
			return bGround ? (bFront ? FrontRooms[Turn] : BackRooms[Turn]) : ERoom::Guest;
		}
		case EUse::School:
			return bGround && !bFront && Place.Column == 0 ? ERoom::Office : ERoom::Classroom;
		case EUse::Office:
			return ERoom::Office;
		case EUse::Barracks:
			if (bGround && In.Floors > 1)
			{
				return bFront ? ERoom::Office : ERoom::Kitchen;
			}
			// A single storey: the office by the front door, bunk rooms beyond it.
			return bGround && bFront && Place.Column == 0 && Place.bLeft ? ERoom::Office : ERoom::Guest;
		case EUse::Store:
			return ERoom::Store;
		default:
			break;
		}
		if (!bGround)
		{
			return ERoom::Bedroom;
		}
		if (Place.bLeft)
		{
			return bFront ? ERoom::Living : ERoom::Study;
		}
		return bFront ? ERoom::Dining : ERoom::Kitchen;
	}

	/**
	 * What a home's room is for: the entrance's (the front door's below, the stair's above, a flat's door at the head of
	 * an outside stair) or the one beside it. The day rooms below, the living room and the kitchen; bedrooms above; a
	 * home of one floor (a cottage, a flat, the home over a shop) its living room and its bedroom.
	 */
	ERoom HomeRoom(const FPlanInputs& In, int32 Floor, bool bEntrance)
	{
		const int32 Below = In.bShopFront || In.bWorkTables ? 1 : 0;
		if (In.bOutsideStair || In.Floors - Below <= 1)
		{
			return bEntrance ? ERoom::Living : ERoom::Bedroom;
		}
		if (Floor <= Below)
		{
			return bEntrance ? ERoom::Living : ERoom::Kitchen;
		}
		return ERoom::Bedroom;
	}

	int32 AddInnerWall(FFloorPlan& Plan, bool bAlongX, float At, float Start, float End)
	{
		FInnerWall& Wall = Plan.Walls.AddDefaulted_GetRef();
		Wall.bAlongX = bAlongX;
		Wall.At = At;
		Wall.Start = Start;
		Wall.End = End;
		return Plan.Walls.Num() - 1;
	}

	/** A doorway in a wall at Along, into Room, which lies Toward (+1 or -1) across the wall from where it is entered. */
	void AddDoorway(FFloorPlan& Plan, int32 WallIndex, float Along, FRoom& Room, float Toward)
	{
		FInnerWall& Wall = Plan.Walls[WallIndex];
		const float Lowest = Wall.Start + InnerDoorWidth * 0.5f + 25.f;
		Along = FMath::Clamp(Along, Lowest, FMath::Max(Wall.End - InnerDoorWidth * 0.5f - 25.f, Lowest));
		Wall.Openings.Add(FVector2D(Along, InnerDoorWidth));
		const FVector2D OnWall = Wall.bAlongX ? FVector2D(Along, Wall.At) : FVector2D(Wall.At, Along);
		const FVector2D Normal = Wall.bAlongX ? FVector2D(0.f, Toward) : FVector2D(Toward, 0.f);
		Room.bHasDoor = true;
		Room.DoorInside = OnWall + Normal * 110.f;
		Room.DoorOutside = OnWall - Normal * 110.f;
	}

	FRoom MakeRoom(float X0, float Y0, float X1, float Y1, ERoom Kind)
	{
		FRoom Room;
		Room.Box = FBox2D(FVector2D(FMath::Min(X0, X1), FMath::Min(Y0, Y1)), FVector2D(FMath::Max(X0, X1), FMath::Max(Y0, Y1)));
		Room.Kind = Kind;
		return Room;
	}

	/** In square metres. */
	float RoomArea(const FRoom& Room)
	{
		return static_cast<float>(Room.Box.GetArea()) / 10000.f;
	}

	/** How many rooms 5 m wide or more a stretch this wide holds, each about TargetRoomWidth. */
	int32 RoomsAcross(float Span, float Target)
	{
		return FMath::Clamp(FMath::RoundToInt(Span / Target), 1, FMath::Max(1, FMath::FloorToInt(Span / MinRoomWidth)));
	}

	/**
	 * Where the front door of a floor of rooms side by side (PlanRowFloor) stands: where the design puts it, unless that
	 * is on or beside a wall between two rooms, then in the middle of its room's front.
	 */
	float RowFloorDoorX(float MinX, float MaxX, float DoorX)
	{
		const float Width = MaxX - MinX;
		const int32 Columns = RoomsAcross(Width, TargetRoomWidth);
		const float ColumnWidth = Width / Columns;
		const float Lo = MinX + ColumnWidth * FMath::Clamp(FMath::FloorToInt((DoorX - MinX) / ColumnWidth), 0, Columns - 1);
		return DoorX < Lo + 150.f || DoorX > Lo + ColumnWidth - 150.f ? Lo + ColumnWidth * 0.5f : DoorX;
	}

	/**
	 * A home's floor: one room, or two side by side either side of the middle with a doorway between, the entrance's and
	 * the one beside it. The stair stands at the back of the entrance's room against the wall between, so a player coming
	 * up it faces that room's open floor, the doorway to the side.
	 */
	void PlanHomeFloor(FFloorPlan& Out, const FPlanInputs& In, int32 Floor, bool bTwoRooms)
	{
		const FVector2D& Min = In.Min;
		const FVector2D& Max = In.Max;
		if (!bTwoRooms)
		{
			Out.Rooms.Add(MakeRoom(Min.X, Min.Y, Max.X, Max.Y, HomeRoom(In, Floor, true)));
			return;
		}
		// The entrance's side: the stair's, else that of the door this floor is entered by.
		const float EntryX = In.bStairs ? In.Core.CenterX : (Floor > 0 && In.bOutsideStair ? In.UpperDoorX : In.DoorX);
		const bool bEntryLeft = EntryX <= 0.f;
		const int32 Between = AddInnerWall(Out, false, 0.f, Min.Y, Max.Y);
		FRoom Entrance = MakeRoom(bEntryLeft ? Min.X : 0.f, Min.Y, bEntryLeft ? 0.f : Max.X, Max.Y, HomeRoom(In, Floor, true));
		FRoom Beside = MakeRoom(bEntryLeft ? 0.f : Min.X, Min.Y, bEntryLeft ? Max.X : 0.f, Max.Y, HomeRoom(In, Floor, false));
		// The doorway halfway from the front wall to the stair, else halfway back.
		const float DoorY = In.bStairs ? (Min.Y + In.Core.FrontY) * 0.5f : (Min.Y + Max.Y) * 0.5f;
		AddDoorway(Out, Between, DoorY, Beside, bEntryLeft ? 1.f : -1.f);
		Out.Rooms.Add(Entrance);
		Out.Rooms.Add(Beside);
	}

	/**
	 * A floor with no stair and no hall (an office, a barracks or a school of one storey): rooms side by side across it,
	 * the front door's first and each next entered from the one before it; in a deep building a front room and a back
	 * room, the front door's back room entered from its front room.
	 */
	void PlanRowFloor(FFloorPlan& Out, const FPlanInputs& In, int32 Floor)
	{
		const FVector2D& Min = In.Min;
		const FVector2D& Max = In.Max;
		const float Width = Max.X - Min.X;
		const float Depth = Max.Y - Min.Y;
		const int32 Columns = RoomsAcross(Width, TargetRoomWidth);
		const float ColumnWidth = Width / Columns;
		const int32 DoorColumn = FMath::Clamp(FMath::FloorToInt((In.DoorX - Min.X) / ColumnWidth), 0, Columns - 1);
		const bool bTwoRows = Depth >= TwoRowDepth;
		const float Split = bTwoRows ? Min.Y + Depth * 0.5f : Max.Y;
		const int32 Across = bTwoRows ? AddInnerWall(Out, true, Split, Min.X, Max.X) : INDEX_NONE;
		for (int32 Column = 0; Column < Columns; ++Column)
		{
			const float A = Min.X + ColumnWidth * Column;
			const float B = A + ColumnWidth;
			FRoomPlace Place;
			Place.Floor = Floor;
			Place.Column = FMath::Abs(Column - DoorColumn);
			Place.bLeft = Column <= DoorColumn;
			// The wall on the front door's side of this column's rooms, a doorway through it into each.
			const int32 Toward = Column == DoorColumn ? INDEX_NONE : AddInnerWall(Out, false, Column < DoorColumn ? B : A, Min.Y, Max.Y);
			const float Into = Column < DoorColumn ? -1.f : 1.f;
			for (int32 Row = 0; Row < (bTwoRows ? 2 : 1); ++Row)
			{
				const float Y0 = Row == 0 ? Min.Y : Split;
				const float Y1 = Row == 0 ? Split : Max.Y;
				Place.bFront = Row == 0;
				FRoom Room = MakeRoom(A, Y0, B, Y1, RoomFor(In, Place));
				if (Toward != INDEX_NONE)
				{
					AddDoorway(Out, Toward, (Y0 + Y1) * 0.5f, Room, Into);
				}
				else if (Row == 1)
				{
					AddDoorway(Out, Across, (A + B) * 0.5f, Room, 1.f);
				}
				Out.Rooms.Add(Room);
			}
		}
	}

	/**
	 * A floor with a stair hall (an office, a school, a barracks, a hotel, a great house): the hall from the front wall
	 * back to the stair, as wide as the core (a great hall two fifths of the width, a gallery round its void upstairs),
	 * and either side of it rooms 5 m wide or more, through from front to back or, in a deep building, a front room and
	 * a back room; a wide side has rooms side by side, each entered from the one before. A side too narrow for a room is
	 * part of the hall, and with no side left the floor is one room.
	 */
	void PlanHallFloor(FFloorPlan& Out, const FPlanInputs& In, bool bGreat, int32 Floor)
	{
		const FVector2D& Min = In.Min;
		const FVector2D& Max = In.Max;
		const float Width = Max.X - Min.X;
		const float Depth = Max.Y - Min.Y;
		const bool bGround = Floor == 0;
		float HallMin = In.DoorX - 100.f;
		float HallMax = In.DoorX + 100.f;
		if (In.bStairs)
		{
			HallMin = In.Core.CenterX - In.Core.OuterHalf();
			HallMax = In.Core.CenterX + In.Core.OuterHalf();
		}
		if (bGreat)
		{
			const float Half = FMath::Max(HallMax - HallMin, Width * 0.4f) * 0.5f;
			HallMin = -Half;
			HallMax = Half;
		}
		HallMin = FMath::Max(HallMin, Min.X);
		HallMax = FMath::Min(HallMax, Max.X);
		// The hall runs back to the front of the core, whose own walls close the rooms beside it (unless the hall is
		// wider than the core, as a great hall is).
		const float CoreFront = In.bStairs ? In.Core.FrontY : Max.Y;
		const bool bCoreFillsHall = In.bStairs && !bGreat;

		struct FZone
		{
			float X0;
			float X1;
			bool bLeft;
		};
		TArray<FZone> Zones;
		float HallLo = HallMin;
		float HallHi = HallMax;
		if (HallMin - Min.X >= MinRoomWidth)
		{
			Zones.Add({ static_cast<float>(Min.X), HallMin, true });
		}
		else
		{
			HallLo = static_cast<float>(Min.X);
		}
		if (Max.X - HallMax >= MinRoomWidth)
		{
			Zones.Add({ HallMax, static_cast<float>(Max.X), false });
		}
		else
		{
			HallHi = static_cast<float>(Max.X);
		}
		if (Zones.IsEmpty())
		{
			FRoomPlace Whole;
			Whole.Floor = Floor;
			Out.Rooms.Add(MakeRoom(Min.X, Min.Y, Max.X, Max.Y, RoomFor(In, Whole)));
			return;
		}
		// The hall; upstairs the landing. Its rooms open off its sides, so a player coming up the stair never faces a
		// doorway straight ahead.
		Out.Rooms.Add(MakeRoom(HallLo, Min.Y, HallHi, Max.Y, bGreat ? ERoom::GreatHall : ERoom::Hall));
		if (bGreat && !bGround)
		{
			// Upstairs the great hall is a gallery round its void, its back the landing in front of the stair.
			const FBox2D Void(FVector2D(HallLo + GalleryWidth, Min.Y + GalleryWidth), FVector2D(HallHi - GalleryWidth, CoreFront - FStairCore::Approach));
			if (Void.Max.X - Void.Min.X >= 300.f && Void.Max.Y - Void.Min.Y >= 300.f)
			{
				Out.Void = Void;
			}
		}
		for (const FZone& Zone : Zones)
		{
			const float Boundary = Zone.bLeft ? Zone.X1 : Zone.X0;
			const float ZoneWidth = Zone.X1 - Zone.X0;
			// From the hall wall into the zone.
			const float IntoZone = Zone.bLeft ? -1.f : 1.f;
			const float HallWallEnd = bCoreFillsHall ? CoreFront : Max.Y;
			const int32 HallWall = AddInnerWall(Out, false, Boundary, Min.Y, HallWallEnd);
			// A doorway off the hall (or the landing) into a room spanning Y0 to Y1, where the open stretch of hall wall
			// beside it is long enough.
			auto DoorOffHall = [&](float Y0, float Y1, FRoom& Room)
			{
				const float To = FMath::Min(Y1, HallWallEnd);
				if (To - Y0 < DoorStretch)
				{
					return false;
				}
				AddDoorway(Out, HallWall, (Y0 + To) * 0.5f, Room, IntoZone);
				return true;
			};
			const int32 Columns = RoomsAcross(ZoneWidth, bGreat ? 950.f : TargetRoomWidth);
			auto ColumnEdge = [&](int32 Column) { return Boundary + IntoZone * ZoneWidth * Column / Columns; };
			// A front room and a back room in a deep building: the back one's doorway off the hall too where the hall wall
			// in front of the core leaves room for it with the front room keeping two fifths of the depth, else it is
			// entered through the front room.
			const bool bTwoRows = Depth >= TwoRowDepth;
			float Split = Max.Y;
			int32 Across = INDEX_NONE;
			if (bTwoRows)
			{
				Split = Min.Y + Depth * 0.5f;
				if (bCoreFillsHall && Split > HallWallEnd - DoorStretch && HallWallEnd - DoorStretch >= Min.Y + Depth * 0.4f)
				{
					Split = HallWallEnd - DoorStretch;
				}
				Across = AddInnerWall(Out, true, Split, Zone.X0, Zone.X1);
			}
			FRoomPlace Place;
			Place.Floor = Floor;
			Place.bLeft = Zone.bLeft;
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const float A = ColumnEdge(Column);
				const float B = ColumnEdge(Column + 1);
				Place.Column = Column;
				// Between this column and the one before it, a wall with a doorway into each of this column's rooms.
				const int32 Before = Column > 0 ? AddInnerWall(Out, false, A, Min.Y, Max.Y) : INDEX_NONE;
				for (int32 Row = 0; Row < (bTwoRows ? 2 : 1); ++Row)
				{
					const float Y0 = Row == 0 ? Min.Y : Split;
					const float Y1 = Row == 0 ? Split : Max.Y;
					Place.bFront = Row == 0;
					FRoom Room = MakeRoom(A, Y0, B, Y1, RoomFor(In, Place));
					if (Before != INDEX_NONE)
					{
						AddDoorway(Out, Before, (Y0 + Y1) * 0.5f, Room, IntoZone);
					}
					else if (Row == 0)
					{
						if (!DoorOffHall(Y0, Y1, Room))
						{
							AddDoorway(Out, HallWall, Y0 + (FMath::Min(Y1, HallWallEnd) - Y0) * 0.5f, Room, IntoZone);
						}
					}
					else if (!DoorOffHall(Y0, FMath::Min(HallWallEnd, Y0 + 420.f), Room))
					{
						AddDoorway(Out, Across, (A + B) * 0.5f, Room, 1.f);
					}
					Out.Rooms.Add(Room);
				}
			}
		}
	}

	/**
	 * The canvas a building's soft furnishings are covered in, chosen to go with its walls: a deep red with warm walls
	 * (ochre, pink, terracotta, cream, brick, stone, red or rusty tin), undyed jute with earth, bamboo and timber, a blue
	 * with cool ones (white, mint, blue, grey, green or blue tin, concrete).
	 */
	EMapSurface FabricFor(EMapSurface Wall)
	{
		switch (Wall)
		{
		case EMapSurface::PlasterOchre:
		case EMapSurface::PlasterPink:
		case EMapSurface::PlasterTerracotta:
		case EMapSurface::PlasterCream:
		case EMapSurface::BrickRed:
		case EMapSurface::BrickOld:
		case EMapSurface::Stone:
		case EMapSurface::TinRed:
		case EMapSurface::TinRust:
		case EMapSurface::CanvasRed:
			return EMapSurface::CanvasRed;
		case EMapSurface::Earth:
		case EMapSurface::Bamboo:
		case EMapSurface::Wood:
		case EMapSurface::WoodDark:
			return EMapSurface::Sandbag;
		default:
			return EMapSurface::CanvasBlue;
		}
	}

	/** Whether a wall of this look shows inside as it is (tin, timber, bamboo, earth), rather than plastered. */
	bool ShowsInside(EMapSurface Wall)
	{
		switch (Wall)
		{
		case EMapSurface::TinBlue:
		case EMapSurface::TinRed:
		case EMapSurface::TinGreen:
		case EMapSurface::TinRust:
		case EMapSurface::TinGrey:
		case EMapSurface::Wood:
		case EMapSurface::WoodDark:
		case EMapSurface::Bamboo:
		case EMapSurface::Earth:
		case EMapSurface::BoardRed:
		case EMapSurface::BoardNatural:
		case EMapSurface::Weave:
		case EMapSurface::MudPlaster:
		case EMapSurface::ContainerRed:
		case EMapSurface::ContainerBlue:
		case EMapSurface::ContainerGreen:
		case EMapSurface::ContainerOrange:
		case EMapSurface::ContainerGrey:
		case EMapSurface::CanvasRed:
		case EMapSurface::CanvasBlue:
		case EMapSurface::CanvasYellow:
			return true;
		default:
			return false;
		}
	}

	/** Every floor's plan for a building's inner box (local cm, inside the outer walls). */
	TArray<FFloorPlan> PlanFloors(const FPlanInputs& In)
	{
		using EPlan = FBuildingSpec::EPlan;
		const FVector2D& Min = In.Min;
		const FVector2D& Max = In.Max;
		const EPlan Plan = In.Plan == EPlan::Auto ? EPlan::CentralHall : In.Plan;
		const bool bGreat = Plan == EPlan::GreatHall;
		const bool bHome = In.Use == FBuildingSpec::EUse::Home;
		const bool bTwoRooms = HomeHasTwoRooms(In.Use, Plan, In.bStairs, Max.X - Min.X);

		TArray<FFloorPlan> Plans;
		Plans.SetNum(In.Floors);
		for (int32 Floor = 0; Floor < In.Floors; ++Floor)
		{
			FFloorPlan& Out = Plans[Floor];
			const bool bGround = Floor == 0;
			// Open: one room the whole floor (a shop or a workshop below, a warehouse, a barn, a barn conversion's great
			// room).
			const bool bOpenFloor = Plan == EPlan::Open || (Plan == EPlan::GreatRoom && (bGround || !In.bStairs));
			if (bOpenFloor || (bGround && (In.bShopFront || In.bWorkTables)))
			{
				ERoom Kind = bGround ? ERoom::Living : ERoom::Bedroom;
				if (bGround && In.bShopFront)
				{
					Kind = ERoom::Shop;
				}
				else if (In.bWorkTables)
				{
					Kind = ERoom::Workshop;
				}
				else if (In.Use == FBuildingSpec::EUse::Store)
				{
					Kind = ERoom::Store;
				}
				Out.Rooms.Add(MakeRoom(Min.X, Min.Y, Max.X, Max.Y, Kind));
				continue;
			}
			if (bHome && !bGreat)
			{
				PlanHomeFloor(Out, In, Floor, bTwoRooms);
			}
			else if (!In.bStairs && !bGreat)
			{
				PlanRowFloor(Out, In, Floor);
			}
			else
			{
				PlanHallFloor(Out, In, bGreat, Floor);
			}
		}
		return Plans;
	}

	/** The windows one room gives one face of the building: their middles along the face (plan cm) and their size. */
	struct FRoomLight
	{
		ERoom Kind = ERoom::Hall;
		/** The room's stretch of the face. */
		float A = 0.f;
		float B = 0.f;
		float Width = 0.f;
		float Bottom = 0.f;
		float Top = 0.f;
		TArray<float> Centers;
	};

	/**
	 * The windows each room of a floor asks for on one face (0 front, -Y; 1 back, +Y; 2 left, -X; 3 right, +X):
	 *  - a room one on its own stretch of wall, two over 6.5 m, three over 10 m, so its walls keep room for furniture;
	 *  - a side wall lights a room with no window front or back, and one in the middle of a room deeper than 8 m;
	 *  - the hall none on the ground floor (the door is there) and one over the door above; a great hall a tall pair
	 *    either side of its door, and the same above with one over the door.
	 */
	TArray<FRoomLight> FaceLights(const FFloorPlan& Plan, int32 Face, const FVector2D& Min, const FVector2D& Max, float Sill, float Head, float DoorX, int32 Floor)
	{
		TArray<FRoomLight> Lights;
		const bool bAlongX = Face < 2;
		auto Touches = [&](const FBox2D& Box, int32 Which)
		{
			switch (Which)
			{
			case 0: return Box.Min.Y <= Min.Y + 1.f;
			case 1: return Box.Max.Y >= Max.Y - 1.f;
			case 2: return Box.Min.X <= Min.X + 1.f;
			default: return Box.Max.X >= Max.X - 1.f;
			}
		};
		for (const FRoom& Room : Plan.Rooms)
		{
			if (!Touches(Room.Box, Face))
			{
				continue;
			}
			const float A = static_cast<float>(bAlongX ? Room.Box.Min.X : Room.Box.Min.Y);
			const float B = static_cast<float>(bAlongX ? Room.Box.Max.X : Room.Box.Max.Y);
			const float Length = B - A;
			const bool bLitFrontOrBack = Touches(Room.Box, 0) || Touches(Room.Box, 1);
			if (!bAlongX && bLitFrontOrBack && Length < 800.f)
			{
				continue;
			}
			const bool bSideOfLitRoom = !bAlongX && bLitFrontOrBack;
			FRoomLight& Light = Lights.AddDefaulted_GetRef();
			Light.Kind = Room.Kind;
			Light.A = A;
			Light.B = B;
			Light.Width = WindowWidth;
			Light.Bottom = Sill;
			Light.Top = Head;
			switch (Room.Kind)
			{
			case ERoom::Hall:
				// Over the front door on the floors above it.
				if (Face == 0 && Floor > 0 && DoorX > A + 80.f && DoorX < B - 80.f)
				{
					Light.Centers.Add(DoorX);
				}
				break;
			case ERoom::GreatHall:
				if (Face == 0 && Length >= 600.f)
				{
					Light.Centers.Add(A + Length * 0.22f);
					Light.Centers.Add(B - Length * 0.22f);
					if (Floor > 0)
					{
						Light.Centers.Add((A + B) * 0.5f);
					}
				}
				break;
			default:
			{
				// A room the front door opens into lights the wall either side of the door instead.
				TArray<FVector2D> Stretches = { FVector2D(A, B) };
				constexpr float DoorClear = 65.f + 40.f;
				if (Face == 0 && Floor == 0 && DoorX > A && DoorX < B)
				{
					Stretches = { FVector2D(A, DoorX - DoorClear), FVector2D(DoorX + DoorClear, B) };
				}
				for (const FVector2D& Stretch : Stretches)
				{
					const float From = static_cast<float>(Stretch.X);
					const float Span = static_cast<float>(Stretch.Y - Stretch.X);
					const int32 Count = Span < 200.f ? 0 : (bSideOfLitRoom ? 1 : (Span >= 1000.f ? 3 : (Span >= 650.f ? 2 : 1)));
					for (int32 Index = 0; Index < Count; ++Index)
					{
						Light.Centers.Add(From + Span * (Index + 0.5f) / Count);
					}
				}
				break;
			}
			}
		}
		return Lights;
	}

	/**
	 * The windows the rooms of one floor give one face of the building, as openings along that wall from its start (-W/2
	 * for the front and back, -D/2 + T for the sides). The front and the back are laid out in bays: the windows of the
	 * first floor of rooms (over a shop, the floor above it) fix them, the front door's line is one, and every floor above
	 * puts its windows in them, so they stand over one another however the rooms above are divided. A room with no bay
	 * over it keeps its own window; a store goes without. Every window has at least 40 cm of wall between it and the
	 * room's inner walls.
	 */
	TArray<FMapOpening> RoomWindows(const TArray<FFloorPlan>& Plans, int32 Floor, int32 Face, const FVector2D& Min, const FVector2D& Max, float W, float D, float T, float Sill,
		float Head, float DoorX)
	{
		TArray<FRoomLight> Lights = FaceLights(Plans[Floor], Face, Min, Max, Sill, Head, DoorX, Floor);
		int32 Reference = 0;
		while (Reference + 1 < Plans.Num() && Plans[Reference].Rooms.Num() == 1
			&& (Plans[Reference].Rooms[0].Kind == ERoom::Shop || Plans[Reference].Rooms[0].Kind == ERoom::Workshop))
		{
			++Reference;
		}
		if (Face < 2 && Floor > Reference)
		{
			TArray<float> Bays;
			for (const FRoomLight& Light : FaceLights(Plans[Reference], Face, Min, Max, Sill, Head, DoorX, Reference))
			{
				Bays.Append(Light.Centers);
			}
			if (Face == 0)
			{
				Bays.AddUnique(DoorX);
			}
			for (FRoomLight& Light : Lights)
			{
				const float Lo = Light.A + 40.f + Light.Width * 0.5f;
				const float Hi = Light.B - 40.f - Light.Width * 0.5f;
				TArray<float> Free = Bays.FilterByPredicate([&](float Bay) { return Bay >= Lo && Bay <= Hi; });
				if (Free.IsEmpty())
				{
					if (Light.Kind == ERoom::Store)
					{
						Light.Centers.Reset();
					}
					continue;
				}
				TArray<float> Snapped;
				for (const float Center : Light.Centers)
				{
					int32 Nearest = INDEX_NONE;
					for (int32 Index = 0; Index < Free.Num(); ++Index)
					{
						if (Nearest == INDEX_NONE || FMath::Abs(Free[Index] - Center) < FMath::Abs(Free[Nearest] - Center))
						{
							Nearest = Index;
						}
					}
					if (Nearest != INDEX_NONE)
					{
						Snapped.Add(Free[Nearest]);
						Free.RemoveAt(Nearest);
					}
				}
				Light.Centers = MoveTemp(Snapped);
			}
		}
		const float Start = Face < 2 ? -W * 0.5f : -D * 0.5f + T;
		TArray<FMapOpening> Windows;
		for (const FRoomLight& Light : Lights)
		{
			for (const float Center : Light.Centers)
			{
				if (Center - Light.Width * 0.5f < Light.A + 40.f || Center + Light.Width * 0.5f > Light.B - 40.f)
				{
					continue;
				}
				Windows.Add({ Center - Start, Light.Width, Light.Bottom, Light.Top, true });
			}
		}
		return Windows;
	}

	/** A slab from Min to Max with rectangular holes cut out of it (a stair's well, a great hall's void). */
	void SlabWithHoles(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, const FVector2D& Min, const FVector2D& Max, float Top, const TArray<FBox2D>& Holes, float Thickness)
	{
		TArray<float> Xs = { static_cast<float>(Min.X), static_cast<float>(Max.X) };
		TArray<float> Ys = { static_cast<float>(Min.Y), static_cast<float>(Max.Y) };
		for (const FBox2D& Hole : Holes)
		{
			if (!Hole.bIsValid)
			{
				continue;
			}
			Xs.Add(FMath::Clamp(static_cast<float>(Hole.Min.X), static_cast<float>(Min.X), static_cast<float>(Max.X)));
			Xs.Add(FMath::Clamp(static_cast<float>(Hole.Max.X), static_cast<float>(Min.X), static_cast<float>(Max.X)));
			Ys.Add(FMath::Clamp(static_cast<float>(Hole.Min.Y), static_cast<float>(Min.Y), static_cast<float>(Max.Y)));
			Ys.Add(FMath::Clamp(static_cast<float>(Hole.Max.Y), static_cast<float>(Min.Y), static_cast<float>(Max.Y)));
		}
		Xs.Sort();
		Ys.Sort();
		auto InHole = [&](float X, float Y)
		{
			for (const FBox2D& Hole : Holes)
			{
				if (Hole.bIsValid && X > Hole.Min.X && X < Hole.Max.X && Y > Hole.Min.Y && Y < Hole.Max.Y)
				{
					return true;
				}
			}
			return false;
		};
		// Each band between two Y cuts, as runs of cells along X that are not in a hole.
		for (int32 Row = 0; Row + 1 < Ys.Num(); ++Row)
		{
			const float Y0 = Ys[Row];
			const float Y1 = Ys[Row + 1];
			if (Y1 - Y0 < 1.f)
			{
				continue;
			}
			float RunStart = TNumericLimits<float>::Max();
			for (int32 Column = 0; Column + 1 < Xs.Num() + 1; ++Column)
			{
				const bool bEnd = Column + 1 >= Xs.Num();
				const float X0 = bEnd ? Xs.Last() : Xs[Column];
				const float X1 = bEnd ? Xs.Last() : Xs[Column + 1];
				const bool bSolid = !bEnd && X1 - X0 >= 1.f && !InHole((X0 + X1) * 0.5f, (Y0 + Y1) * 0.5f);
				const bool bSkip = !bEnd && X1 - X0 < 1.f;
				if (bSkip)
				{
					continue;
				}
				if (bSolid && RunStart == TNumericLimits<float>::Max())
				{
					RunStart = X0;
				}
				if (!bSolid && RunStart != TNumericLimits<float>::Max())
				{
					Kit.Box(Frame, Look, FVector((RunStart + X0) * 0.5f, (Y0 + Y1) * 0.5f, Top - Thickness * 0.5f), FVector(X0 - RunStart, Y1 - Y0, Thickness));
					RunStart = TNumericLimits<float>::Max();
				}
			}
		}
	}
}

namespace IronveilMapKitDetail
{
	/**
	 * How a roof look is laid: in modelled courses with ridge tiles (clay tiles, slates), in corrugated sheets under a
	 * flashing (tin, painted by Material), or as a plain panel (Course is Count). Gauge is how far one course runs down
	 * the roof, or the longest sheet.
	 */
	struct FRoofCover
	{
		EMapMesh Course = EMapMesh::Count;
		EMapMesh Ridge = EMapMesh::Count;
		float Gauge = 0.f;
		bool bSlate = false;
		bool bTin = false;
		UMaterialInterface* Material = nullptr;

		bool IsLaid() const { return Course != EMapMesh::Count; }
	};

	FRoofCover CoverOf(const FIronveilMapKit& Kit, EMapSurface Look)
	{
		switch (Look)
		{
		case EMapSurface::RoofTile:
		case EMapSurface::RoofTileTurned:
			return { EMapMesh::RoofCourseTile, EMapMesh::RidgeTile, IronveilMapProps::TileGauge };
		case EMapSurface::RoofSlate:
		case EMapSurface::RoofSlateTurned:
			return { EMapMesh::RoofCourseSlate, EMapMesh::RidgeSlate, IronveilMapProps::SlateGauge, true };
		default:
			if (UMaterialInterface* Sheet = Kit.Art.TinSheets.FindRef(Look))
			{
				return { EMapMesh::TinSheet, EMapMesh::TinRidge, IronveilMapProps::TinSheetLength, false, true, Sheet };
			}
			return {};
		}
	}

	/** The radius of the half-round ridge tiles (EMapMesh::RidgeTile). */
	constexpr float RidgeRadius = 12.5f;

	/**
	 * Ridge tiles along a ridge on the frame's X from MinX to MaxX, whose deck tops meet at DeckTop over Y = 0 at Pitch
	 * (radians): sunk until their edges rest on the courses either side.
	 */
	void RidgeTiles(FIronveilMapKit& Kit, const FMapFrame& Frame, const FRoofCover& Cover, float MinX, float MaxX, float DeckTop, float Pitch)
	{
		const EMapCull Cull = MaxX - MinX > 2500.f ? EMapCull::Never : EMapCull::Building;
		if (Cover.bTin)
		{
			// The flashing's flaps fall 20 degrees: stretched up to lie on a steeper pitch, its crest over the sheets'.
			const float Steeper = FMath::Max(1.f, FMath::Tan(Pitch) / FMath::Tan(FMath::DegreesToRadians(20.f)));
			Kit.Mesh(Cover.Ridge, FTransform(Frame.Rotation(), Frame.World(FVector((MinX + MaxX) * 0.5f, 0.f, DeckTop + 2.8f)), FVector((MaxX - MinX + 4.f) / 100.f, 1.f, Steeper)),
				EMapCollision::None, Cull, Cover.Material);
			return;
		}
		const FVector Local((MinX + MaxX) * 0.5f, 0.f, DeckTop + 2.f - RidgeRadius * FMath::Tan(Pitch));
		Kit.Mesh(Cover.Ridge, FTransform(Frame.Rotation(), Frame.World(Local), FVector((MaxX - MinX + 6.f) / 100.f, 1.f, 1.f)), EMapCollision::None, Cull);
	}

	/**
	 * A moulded band (EMapMesh::Cornice, Scale times its size) round a W x D block at local height Z: the front and back
	 * runs return round the corners, the sides run between them.
	 */
	void CorniceRound(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, float W, float D, float Z, float Scale)
	{
		UMaterialInterface* Material = Kit.Art.Surface(Look);
		const float Return = 7.f * Scale;
		for (const float Sign : { -1.f, 1.f })
		{
			Kit.Mesh(EMapMesh::Cornice, FTransform(Frame.Rotation(FQuat(FVector::UpVector, Sign > 0.f ? PI : 0.f)), Frame.World(FVector(0.f, Sign * D * 0.5f, Z)),
				FVector((W + 2.f * Return) / 100.f, Scale, Scale)), EMapCollision::None, EMapCull::Prop, Material);
			Kit.Mesh(EMapMesh::Cornice, FTransform(Frame.Rotation(FQuat(FVector::UpVector, Sign * HALF_PI)), Frame.World(FVector(Sign * W * 0.5f, 0.f, Z)),
				FVector(D / 100.f, Scale, Scale)), EMapCollision::None, EMapCull::Prop, Material);
		}
	}
}

void IronveilMapBuild::Building(FIronveilMapKit& Kit, const FBuildingSpec& InSpec)
{
	using namespace IronveilMapKitDetail;
	// Two floors at most (towns stay low enough to see across and to tell where shots come from); three for the map's
	// two landmarks, the palace and the manor.
	const int32 MaxFloors = InSpec.bLandmark ? 3 : 2;
	// One of every design on the map: a design built once stands nowhere else (a house design's or the palace's own
	// buildings are parts of it, counted with it).
	if (!IronveilMapShowcase::IsPartOfBigger()
		&& !Kit.Allow(FString::Printf(TEXT("Building %s %.0fx%.0f %d %.0f %d %d %d %d %d"), *InSpec.Label, InSpec.Width, InSpec.Depth, FMath::Min(InSpec.Floors, MaxFloors),
			InSpec.FloorHeight, static_cast<int32>(InSpec.RoofKind), static_cast<int32>(InSpec.Plan), static_cast<int32>(InSpec.Use), InSpec.bShopFront ? 1 : 0, InSpec.bEnterable ? 1 : 0)))
	{
		return;
	}
	FBuildingSpec Spec = InSpec;
	Spec.Floors = FMath::Clamp(Spec.Floors, 1, MaxFloors);
	// A building that is not a home, left to choose, gets rooms for what it is: an open floor for work, offices for a
	// clinic or a ghat's ticket office, a barracks' office and bunk rooms.
	if (Spec.Use == FBuildingSpec::EUse::Home && Spec.Plan == FBuildingSpec::EPlan::Auto)
	{
		switch (Spec.LootTheme)
		{
		case ELootTheme::Industrial:
		case ELootTheme::Warehouse:
			Spec.Plan = FBuildingSpec::EPlan::Open;
			Spec.Use = FBuildingSpec::EUse::Store;
			break;
		case ELootTheme::Medical:
		case ELootTheme::Commercial:
			Spec.Use = FBuildingSpec::EUse::Office;
			break;
		case ELootTheme::Military:
			Spec.Use = FBuildingSpec::EUse::Barracks;
			break;
		default:
			break;
		}
	}
	FRandomStream Random(Spec.Seed);
	const float W = Spec.Width;
	const float D = Spec.Depth;
	const float T = WallThickness;
	const float FH = Spec.FloorHeight;
	float Lowest = 0.f;
	const float Highest = GroundUnder(Kit, Spec.Center, Spec.Yaw, W, D, Lowest);
	const bool bOnPodium = Spec.FloorZ > 0.f;
	const float Floor0 = bOnPodium ? Spec.FloorZ : Highest + 25.f;
	const FVector2D CenterWorld = FIronveilMapGeography::ToWorld2D(Spec.Center);
	const FMapFrame Frame(FVector(CenterWorld.X, CenterWorld.Y, Floor0), Spec.Yaw);
	Kit.Footprint(Spec.Center, FVector2D(W, D) / 200.0, Spec.Yaw, Spec.MapColor);
	const FString Name = PlaceName(Spec.Label, Spec.Center);
	IronveilMapShowcase::RecordBuilding(InSpec, Name);
	/** The ground under a local point, in local height (below the floor is negative). */
	auto GroundAt = [&](const FVector2D& Local)
	{
		const FVector World = Frame.World(FVector(Local.X, Local.Y, 0.f));
		return Kit.Geography.HeightAt(FIronveilMapGeography::FromWorld2D(FVector2D(World))) - Floor0;
	};

	// The dressing's defaults (FBuildingSpec): the steps in the socle's look, the upper walls in the wall's, the frames,
	// hoods, bands and corners in the trim's, the rooms lime white where the walls are masonry (tin, timber, bamboo and
	// earth show inside as they are).
	auto Or = [](EMapSurface Look, EMapSurface Default) { return Look != EMapSurface::Count ? Look : Default; };
	const EMapSurface StepLook = Or(Spec.StepLook, Spec.Socle);
	const EMapSurface UpperWall = Or(Spec.UpperWall, Spec.Wall);
	const EMapSurface TopWall = Spec.Floors > 1 ? UpperWall : Spec.Wall;
	const EMapSurface FrameLook = Or(Spec.FrameLook, Spec.Trim);
	const EMapSurface HoodLook = Or(Spec.HoodLook, Spec.Hood == FBuildingSpec::EHood::BrickLintel ? EMapSurface::BrickOld
		: (Spec.Hood == FBuildingSpec::EHood::TinHood ? EMapSurface::TinGrey : (Spec.Hood == FBuildingSpec::EHood::Lintel ? EMapSurface::WoodDark : Spec.Trim)));
	const EMapSurface BandLook = Or(Spec.BandLook, Spec.Trim);
	const EMapSurface CornerLook = Or(Spec.CornerLook, Spec.Trim);
	const EMapSurface Interior = Or(Spec.Interior, ShowsInside(Spec.Wall) ? Spec.Wall : EMapSurface::PlasterWhite);
	auto InteriorAt = [&Spec, Interior](int32 Floor) { return Floor > 0 && Spec.UpperInterior != EMapSurface::Count ? Spec.UpperInterior : Interior; };
	auto Papered = [](EMapSurface Look) { return Look == EMapSurface::PaperSprig || Look == EMapSurface::PaperStripe; };
	const FBuildingSpec::EWindows WindowKind = Spec.Use == FBuildingSpec::EUse::Store ? FBuildingSpec::EWindows::None : Spec.Windows;
	// Rough sheds and huts show their boards or thatch overhead instead of a plastered ceiling.
	const bool bRough = Spec.FloorLook == EMapSurface::Wood || Spec.FloorLook == EMapSurface::WoodDark || Spec.FloorLook == EMapSurface::Earth
		|| Spec.FloorLook == EMapSurface::MudPlaster || Spec.FloorLook == EMapSurface::Weave;

	// The plinth down into the ground in the socle's look, its top a finger under the floor, and over it the ground
	// floor's own finish under the walls (boards, tiles, terrazzo), so the rooms' floor is never the plinth.
	constexpr float FloorFinish = 1.5f;
	const float PlinthDepth = Floor0 - (Lowest - 60.f) - FloorFinish;
	Kit.Box(Frame, Spec.Socle, FVector(0.f, 0.f, -FloorFinish - PlinthDepth * 0.5f), FVector(W + 16.f, D + 16.f, PlinthDepth));
	// A shop's tiles run on over the plinth's edge to its step: a strip of the ground showed between them (gate 3, 2026-12-24).
	const float Sill = Kit.IsMerging() && Spec.bShopFront ? 10.f : 0.f;
	Kit.Box(Frame, Spec.FloorLook, FVector(0.f, -Sill * 0.5f, -FloorFinish * 0.5f), FVector(W, D + Sill, FloorFinish));
	float DoorCenter = FMath::Clamp(Spec.DoorAt >= 0.f ? W * Spec.DoorAt : W * (0.35f + 0.3f * Random.FRand()), 160.f, W - 160.f);
	float DoorX = Spec.bShopFront ? 0.f : DoorCenter - W * 0.5f;
	const float FrontDoorWidth = Spec.bShopFront ? W - 160.f : MapDoorWidth;
	const FVector2D InnerMin(-W * 0.5f + T, -D * 0.5f + T);
	const FVector2D InnerMax(W * 0.5f - T, D * 0.5f - T);

	// The stair core, when there is an upper floor or a roof to reach.
	const bool bWantsStairs = Spec.bEnterable && !Spec.bOutsideStair && (Spec.Floors > 1 || Spec.bRoofAccess);
	// A side hall: the stair against the party wall (or the right-hand wall), the front door into the hall beside it.
	const bool bSideHall = Spec.Plan == FBuildingSpec::EPlan::SideHall && !Spec.bShopFront;
	FStairCore Core = bWantsStairs ? PlanStairCore(InnerMin, InnerMax, FH, DoorX, bSideHall ? (Spec.bFlushLeft && !Spec.bFlushRight ? -1.f : 1.f) : 0.f) : FStairCore();
	if (bWantsStairs && bSideHall && !Core.bValid)
	{
		Core = PlanStairCore(InnerMin, InnerMax, FH, DoorX);
	}
	// A home of two rooms a floor: the front door in the front of one of them (where the design puts it, else the middle
	// of that room's front), the stair at the back of that room, its outer side on the wall down the middle between the
	// two.
	const bool bTwoRooms = Spec.bEnterable && HomeHasTwoRooms(Spec.Use, Spec.Plan, Core.bValid, InnerMax.X - InnerMin.X);
	if (bTwoRooms)
	{
		const bool bDoorLeft = Spec.bShopFront || DoorX <= 0.f;
		const float RoomLo = bDoorLeft ? static_cast<float>(InnerMin.X) : 0.f;
		const float RoomHi = bDoorLeft ? 0.f : static_cast<float>(InnerMax.X);
		if (!Spec.bShopFront && (DoorX < RoomLo + 150.f || DoorX > RoomHi - 150.f))
		{
			DoorX = (RoomLo + RoomHi) * 0.5f;
		}
		if (Core.bValid)
		{
			// The first flight beside the wall between the rooms, the second arriving on the room's open side: a player
			// stepping off it has the room ahead, the wall 3 m away and the doorway well to the side, with space round
			// them for the camera.
			Core.CenterX = (bDoorLeft ? -1.f : 1.f) * Core.OuterHalf();
			Core.bFirstOnLeft = !bDoorLeft;
		}
	}
	else if (bSideHall && Core.bValid && Core.CenterX != 0.f)
	{
		DoorX = Core.CenterX;
		Core.bFirstOnLeft = true;
	}
	else if (Spec.bEnterable && !Core.bValid && Spec.Use != FBuildingSpec::EUse::Home && Spec.Plan != FBuildingSpec::EPlan::GreatHall && Spec.Plan != FBuildingSpec::EPlan::Open
		&& Spec.Plan != FBuildingSpec::EPlan::GreatRoom && !Spec.bShopFront && !Spec.bWorkTables)
	{
		// Rooms side by side with no hall: the door in one room's front, never on the wall between two.
		DoorX = RowFloorDoorX(InnerMin.X, InnerMax.X, DoorX);
	}
	else if (Core.bValid && !Spec.bShopFront && Spec.Plan != FBuildingSpec::EPlan::Open && Spec.Plan != FBuildingSpec::EPlan::GreatRoom
		&& FMath::Abs(DoorX - Core.CenterX) > Core.OuterHalf() - 80.f)
	{
		// The hall runs from the front door to the stair: a door beside it moves on to its line.
		if (Spec.DoorAt >= 0.f)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("%s: its front door (%.2f of its width) is outside the hall in front of its stair; it moves to the hall."), *Name, Spec.DoorAt);
		}
		DoorX = Core.CenterX;
		Core.bFirstOnLeft = true;
	}
	// The door's opening stands where its frame, canopy and steps are.
	if (!Spec.bShopFront)
	{
		DoorCenter = DoorX + W * 0.5f;
	}
	if (bWantsStairs && !Core.bValid)
	{
		UE_LOG(LogIronveilContent, Warning, TEXT("%s is %.0f x %.0f cm, too small for a stair core (floors %.0f cm): its upper floors cannot be reached."), *Name, W, D, FH);
	}
	const bool bStairs = Core.bValid;
	const bool bFlatRoof = Spec.RoofKind == FBuildingSpec::ERoof::Flat;
	const bool bRoofHut = bStairs && Spec.bRoofAccess && bFlatRoof;
	const int32 StairFloors = bStairs ? (bRoofHut ? Spec.Floors : Spec.Floors - 1) : 0;
	const EMapSurface RailLook = Kit.IsMerging() || Spec.FloorLook == EMapSurface::Wood || Spec.FloorLook == EMapSurface::WoodDark || Spec.FloorLook == EMapSurface::FloorBoards ? EMapSurface::WoodDark
		: EMapSurface::Metal;

	// Every floor's plan: rooms, the inner walls between them and their doorways, a great hall's void.
	FPlanInputs PlanIn;
	PlanIn.Min = InnerMin;
	PlanIn.Max = InnerMax;
	PlanIn.bStairs = bStairs;
	PlanIn.Core = Core;
	PlanIn.DoorX = DoorX;
	PlanIn.Floors = Spec.Floors;
	PlanIn.Plan = Spec.Plan;
	PlanIn.Use = Spec.Use;
	PlanIn.bShopFront = Spec.bShopFront;
	PlanIn.bWorkTables = Spec.bWorkTables;
	PlanIn.bOutsideStair = Spec.bOutsideStair;
	PlanIn.UpperDoorX = Spec.UpperDoors.IsEmpty() ? DoorX : Spec.UpperDoors[0].X;
	const TArray<FFloorPlan> Plans = Spec.bEnterable ? PlanFloors(PlanIn) : TArray<FFloorPlan>();
	// A back door on wide buildings, into the hall or the kitchen (one household's) or another day room against the back
	// wall, never a bedroom, and clear of the core: opposite the front door where that room allows, else in the
	// middle of its free stretch of wall.
	bool bBackDoor = false;
	float BackDoorX = W * 0.5f - DoorCenter;
	if (Spec.bEnterable && W > 900.f && Spec.bBackDoor && Plans.Num() > 0)
	{
		constexpr float BackDoorHalf = MapDoorWidth * 0.5f;
		const int32 Kitchens = Plans[0].Rooms.FilterByPredicate([](const FRoom& Room) { return Room.Kind == ERoom::Kitchen; }).Num();
		const ERoom Wanted[] = { ERoom::Hall, ERoom::GreatHall, ERoom::Kitchen, ERoom::Living, ERoom::Dining, ERoom::Study, ERoom::Shop, ERoom::Workshop, ERoom::Store,
			ERoom::Office, ERoom::Classroom };
		for (const ERoom Kind : Wanted)
		{
			for (const FRoom& Room : Plans[0].Rooms)
			{
				if (bBackDoor || Room.Kind != Kind || Room.Box.Max.Y < InnerMax.Y - 1.f || (Kind == ERoom::Kitchen && Kitchens > 1))
				{
					continue;
				}
				float Lo = static_cast<float>(Room.Box.Min.X) + BackDoorHalf + 40.f;
				float Hi = static_cast<float>(Room.Box.Max.X) - BackDoorHalf - 40.f;
				if (bStairs)
				{
					// The wider side of the room beside the core.
					const float CoreLo = Core.CenterX - Core.OuterHalf() - BackDoorHalf - 50.f;
					const float CoreHi = Core.CenterX + Core.OuterHalf() + BackDoorHalf + 50.f;
					if (CoreHi > Lo && CoreLo < Hi)
					{
						if (CoreLo - Lo >= Hi - CoreHi)
						{
							Hi = CoreLo;
						}
						else
						{
							Lo = CoreHi;
						}
					}
				}
				if (Hi < Lo)
				{
					continue;
				}
				// Opposite the front door where the room allows, else the middle of its free stretch, else either end of
				// it: the first with clear ground behind it (nothing built there already, a wall or a shed).
				const float Opposite = W * 0.5f - DoorCenter;
				for (const float X : { Opposite >= Lo && Opposite <= Hi ? Opposite : (Lo + Hi) * 0.5f, Lo, Hi })
				{
					auto ClearBehind = [&](float Out)
					{
						return Kit.ClearOfStructures(FIronveilMapGeography::FromWorld2D(FVector2D(Frame.World(FVector(X, D * 0.5f + Out, 0.f)))), 0.6, &Spec.Center);
					};
					if (!bBackDoor && ClearBehind(80.f) && ClearBehind(180.f))
					{
						BackDoorX = X;
						bBackDoor = true;
					}
				}
			}
		}
	}
	// One finish inside a building: the inner walls and the stair core in the rooms' finish (the outer walls lined with it),
	// the doors framed in the trim like the windows, the stair's treads in the floor's.
	const EMapSurface Fabric = FabricFor(Spec.Wall);

	// The doors' steps down to the ground in front of them.
	float FrontStepsRun = 0.f;
	float BackStepsRun = 0.f;
	const float FrontFace = Spec.Porch > 0.f ? -D * 0.5f - Spec.Porch : -D * 0.5f - 10.f;
	const float BackFace = D * 0.5f + 10.f;
	if (Spec.bEnterable && !bOnPodium)
	{
		if (GroundAt(FVector2D(DoorX, FrontFace - 100.f)) > 20.f)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("%s: the ground in front of its door stands %.0f cm above its floor."), *Name, GroundAt(FVector2D(DoorX, FrontFace - 100.f)));
		}
		FrontStepsRun = DoorSteps(Kit, Frame, DoorX, FrontFace, -1.f, Spec.FrontStepsWidth > 0.f ? Spec.FrontStepsWidth : FrontDoorWidth + 100.f, StepLook);
		if (bBackDoor)
		{
			BackStepsRun = DoorSteps(Kit, Frame, BackDoorX, BackFace, 1.f, 220.f, StepLook);
		}
	}
	if (Spec.bEnterable && !bOnPodium)
	{
		const float FrontStepsWidth = Spec.FrontStepsWidth > 0.f ? Spec.FrontStepsWidth : FrontDoorWidth + 100.f;
		LayFrontage(Kit, Frame, Spec, Spec.Frontage, DoorX, FrontFace, -1.f, FrontStepsRun, FrontStepsWidth);
		if (bBackDoor)
		{
			LayFrontage(Kit, Frame, Spec, Spec.Frontage == FBuildingSpec::EFrontage::None ? FBuildingSpec::EFrontage::None : FBuildingSpec::EFrontage::Landing, BackDoorX, BackFace,
				1.f, BackStepsRun, 220.f);
		}
	}
	if (Spec.bEnterable)
	{
		// The clear space before each door: its width and a little more, two metres out (past any steps), head high.
		const FVector FrontClear = Frame.World(FVector(DoorX, FrontFace - FrontStepsRun - 110.f, 0.f));
		Kit.KeepClear(Name + TEXT(": front door"), Frame.World(FVector(DoorX, FrontFace - 110.f, 0.f)), FVector2D(FrontDoorWidth * 0.5f + 40.f, 100.f), Spec.Yaw, Floor0 + 30.f, Floor0 + 210.f);
		Kit.Reserve(FIronveilMapGeography::FromWorld2D(FVector2D(FrontClear)), FVector2D(FrontDoorWidth * 0.005f + 0.6, 1.4), Spec.Yaw, 0.0);
		if (bBackDoor)
		{
			const FVector BackClear = Frame.World(FVector(BackDoorX, BackFace + BackStepsRun + 110.f, 0.f));
			Kit.KeepClear(Name + TEXT(": back door"), Frame.World(FVector(BackDoorX, BackFace + 110.f, 0.f)), FVector2D(100.f, 100.f), Spec.Yaw, Floor0 + 30.f, Floor0 + 210.f);
			Kit.Reserve(FIronveilMapGeography::FromWorld2D(FVector2D(BackClear)), FVector2D(1.2, 1.4), Spec.Yaw, 0.0);
		}
	}

	// The upper floors' front doors: one out on to each balcony, and any the caller asks for (a portico's roof). The
	// balconies take turns along the front, the first on the side away from the front door, so no balcony is ever over
	// another and none over the door's canopy.
	struct FUpperDoorway
	{
		int32 Floor;
		float X;
		/** How far out its floor reaches (cm): a walk route goes out to the middle of it. */
		float Reach;
		/** A balcony the kit builds (rather than the caller's roof). */
		bool bBalcony;
		float BalconyLength;
	};
	TArray<FUpperDoorway> Doorways;
	constexpr float UpperDoorWidth = 140.f;
	constexpr float BalconyDepth = 120.f;
	if (Spec.bEnterable && Spec.bBalconies && W > 700.f && Spec.Floors > 1 && Spec.bSingleMiddleBalcony)
	{
		Doorways.Add({ 1, 0.f, BalconyDepth, true, FMath::Min(W * 0.45f, 420.f) });
	}
	else if (Spec.bEnterable && Spec.bBalconies && W > 700.f && Spec.Floors > 1)
	{
		const int32 Count = Spec.Floors - 1;
		const int32 Slots = FMath::Max(Count, 2);
		const float SlotWidth = W / Slots;
		const float Length = FMath::Min(SlotWidth - 80.f, 420.f);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const int32 Slot = DoorX < 0.f ? Slots - 1 - Index : Index;
			Doorways.Add({ Index + 1, -W * 0.5f + SlotWidth * (Slot + 0.5f), BalconyDepth, true, Length });
		}
	}
	for (const FBuildingSpec::FUpperDoor& Door : Spec.UpperDoors)
	{
		if (Spec.bEnterable && Door.Floor >= 1 && Door.Floor < Spec.Floors)
		{
			Doorways.Add({ Door.Floor, Door.X, Door.Reach, false, 0.f });
		}
	}
	Doorways.Sort([](const FUpperDoorway& A, const FUpperDoorway& B) { return A.X < B.X; });

	// The walls' openings, storey by storey, decided before anything is placed so the furniture keeps clear of them.
	const float WindowTop = FMath::Min(WindowHead, FH - 45.f);
	TArray<TArray<FOpening>> FrontOpenings;
	TArray<TArray<FOpening>> BackOpenings;
	TArray<TArray<FOpening>> LeftOpenings;
	TArray<TArray<FOpening>> RightOpenings;
	// Turned 90 degrees, local X runs along the building's depth (from -D/2 + T) and local Y toward the building's -X,
	// so the left wall (-W/2) is at local Y = +W/2.
	const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
	for (int32 Floor = 0; Floor < Spec.Floors; ++Floor)
	{
		TArray<FOpening> FrontKeep;
		TArray<FOpening> BackKeep;
		if (Floor == 0)
		{
			FrontKeep.Add(Spec.bShopFront ? FOpening{ W * 0.5f, W - 160.f, 0.f, 270.f, false } : FOpening{ DoorCenter, MapDoorWidth, 0.f, MapDoorHeight, false });
			if (bBackDoor)
			{
				BackKeep.Add({ BackDoorX + W * 0.5f, MapDoorWidth, 0.f, MapDoorHeight, false });
			}
		}
		for (const FUpperDoorway& Doorway : Doorways)
		{
			if (Doorway.Floor == Floor)
			{
				// From the floor itself: no sill to climb.
				FrontKeep.Add({ Doorway.X + W * 0.5f, UpperDoorWidth, 0.f, FMath::Min(MapDoorHeight, FH - 40.f), false });
			}
		}
		// The windows the floor's rooms ask for, kept clear of its doors.
		auto Compose = [](TArray<FOpening> Keep, const TArray<FOpening>& Windows)
		{
			const int32 Kept = Keep.Num();
			for (const FOpening& Window : Windows)
			{
				bool bClear = true;
				for (int32 Index = 0; Index < Kept; ++Index)
				{
					bClear &= FMath::Abs(Window.Center - Keep[Index].Center) > (Window.Width + Keep[Index].Width) * 0.5f + 40.f;
				}
				if (bClear)
				{
					Keep.Add(Window);
				}
			}
			return Keep;
		};
		const bool bPlanned = Plans.IsValidIndex(Floor);
		auto FaceWindows = [&](int32 Face)
		{
			TArray<FOpening> Windows = RoomWindows(Plans, Floor, Face, InnerMin, InnerMax, W, D, T, WindowSill, WindowTop, DoorX);
			// None looking straight into another building's wall (a neighbour, a tower, a column) a metre or two away; the
			// podium or the landing the building stands on is below its windows.
			Windows.RemoveAll([&](const FOpening& Window)
			{
				const float Along = (Face < 2 ? -W * 0.5f : -D * 0.5f + T) + Window.Center;
				const FVector Local = Face == 0 ? FVector(Along, -D * 0.5f - 120.f, 0.f)
					: (Face == 1 ? FVector(Along, D * 0.5f + 120.f, 0.f) : (Face == 2 ? FVector(-W * 0.5f - 120.f, Along, 0.f) : FVector(W * 0.5f + 120.f, Along, 0.f)));
				return !Kit.ClearOfStructures(FIronveilMapGeography::FromWorld2D(FVector2D(Frame.World(Local))), 0.6, &Spec.Center);
			});
			return Windows;
		};
		TArray<FOpening> Back = bPlanned ? Compose(BackKeep, FaceWindows(1)) : WindowRow(W, WindowSill, WindowTop, WindowWidth, BackKeep);
		if (bStairs)
		{
			// No window where the core stands against the back wall, nor on the stair.
			const float CoreMin = Core.CenterX - Core.OuterHalf() - 30.f + W * 0.5f;
			const float CoreMax = Core.CenterX + Core.OuterHalf() + 30.f + W * 0.5f;
			Back.RemoveAll([&](const FOpening& Window)
			{
				return Window.bWindow && Window.Center + Window.Width * 0.5f > CoreMin && Window.Center - Window.Width * 0.5f < CoreMax;
			});
		}
		TArray<FOpening> FrontRow = bPlanned ? Compose(FrontKeep, FaceWindows(0)) : WindowRow(W, WindowSill, WindowTop, WindowWidth, FrontKeep);
		if (Floor == 0)
		{
			// None behind what the caller fixes to the front wall (slice review 5, 2026-12-22: a window ran on behind the
			// barn's roller door).
			FrontRow.RemoveAll([&](const FOpening& Window)
			{
				return Window.bWindow && Spec.FrontBlanks.ContainsByPredicate([&](const FVector2f& Blank)
				{
					return FMath::Abs(Window.Center - (Blank.X + W * 0.5f)) < (Window.Width + Blank.Y) * 0.5f + 40.f;
				});
			});
		}
		FrontOpenings.Add(FrontRow);
		BackOpenings.Add(Back);
		// No window in a side wall another building stands against: it would look into that building's wall.
		LeftOpenings.Add(Spec.bFlushLeft ? TArray<FOpening>() : (bPlanned ? FaceWindows(2) : WindowRow(D - 2.f * T, WindowSill, WindowTop, WindowWidth - 10.f, {})));
		RightOpenings.Add(Spec.bFlushRight ? TArray<FOpening>() : (bPlanned ? FaceWindows(3) : WindowRow(D - 2.f * T, WindowSill, WindowTop, WindowWidth - 10.f, {})));
	}
	// No window by the head of a flight: a player stepping off the stairs is never put straight in front of one.
	if (bStairs)
	{
		const FVector2D Arrival(Core.SecondX(), Core.FrontY - 40.f);
		for (int32 Floor = 1; Floor < Spec.Floors; ++Floor)
		{
			auto Near = [&](const FVector2D& WindowMiddle) { return FVector2D::Distance(WindowMiddle, Arrival) < 220.f; };
			FrontOpenings[Floor].RemoveAll([&](const FOpening& O) { return O.bWindow && Near(FVector2D(-W * 0.5f + O.Center, InnerMin.Y)); });
			LeftOpenings[Floor].RemoveAll([&](const FOpening& O) { return O.bWindow && Near(FVector2D(InnerMin.X, -D * 0.5f + T + O.Center)); });
			RightOpenings[Floor].RemoveAll([&](const FOpening& O) { return O.bWindow && Near(FVector2D(InnerMax.X, -D * 0.5f + T + O.Center)); });
		}
	}
	// The plans as built, for drawing them to check by eye (run with -LogCmds="LogIronveilContent Verbose").
	if (Spec.bEnterable && UE_LOG_ACTIVE(LogIronveilContent, Verbose))
	{
		const FBox2D CoreBox = bStairs ? Core.Footprint() : FBox2D(FVector2D::ZeroVector, FVector2D::ZeroVector);
		// Then where it stands in the world (its middle, its ground floor's height, its yaw) and its storey height.
		UE_LOG(LogIronveilContent, Verbose, TEXT("Plan|%s|%.1f|%.1f|%.0f|%.0f|%.0f|%d|%.0f|%.0f|%.0f|%.0f|%.0f|%.0f|%.0f|%.0f|%.0f|%.1f|%.0f"), *Name, Spec.Center.X, Spec.Center.Y, W, D, T,
			Spec.Floors, DoorX, bBackDoor ? BackDoorX : 99999.f, CoreBox.Min.X, CoreBox.Min.Y, CoreBox.Max.X, CoreBox.Max.Y, CenterWorld.X, CenterWorld.Y, Floor0, Spec.Yaw, FH);
		for (int32 Floor = 0; Floor < Spec.Floors; ++Floor)
		{
			if (Plans.IsValidIndex(Floor))
			{
				for (const FRoom& Room : Plans[Floor].Rooms)
				{
					UE_LOG(LogIronveilContent, Verbose, TEXT("Plan.Room|%s|%d|%s|%.0f|%.0f|%.0f|%.0f"), *Name, Floor, RoomName(Room.Kind), Room.Box.Min.X, Room.Box.Min.Y, Room.Box.Max.X,
						Room.Box.Max.Y);
				}
				for (const FInnerWall& Inner : Plans[Floor].Walls)
				{
					FString Openings;
					for (const FVector2D& Opening : Inner.Openings)
					{
						Openings += FString::Printf(TEXT("%.0f:%.0f;"), Opening.X, Opening.Y);
					}
					UE_LOG(LogIronveilContent, Verbose, TEXT("Plan.Wall|%s|%d|%d|%.0f|%.0f|%.0f|%s"), *Name, Floor, Inner.bAlongX ? 1 : 0, Inner.At, Inner.Start, Inner.End, *Openings);
				}
				const FBox2D& Void = Plans[Floor].Void;
				if (Void.bIsValid)
				{
					UE_LOG(LogIronveilContent, Verbose, TEXT("Plan.Void|%s|%d|%.0f|%.0f|%.0f|%.0f"), *Name, Floor, Void.Min.X, Void.Min.Y, Void.Max.X, Void.Max.Y);
				}
			}
			const TArray<FOpening>* Faces[] = { &FrontOpenings[Floor], &BackOpenings[Floor], &LeftOpenings[Floor], &RightOpenings[Floor] };
			for (int32 Face = 0; Face < 4; ++Face)
			{
				for (const FOpening& Opening : *Faces[Face])
				{
					UE_LOG(LogIronveilContent, Verbose, TEXT("Plan.Opening|%s|%d|%d|%.0f|%.0f|%.0f|%.0f|%d"), *Name, Floor, Face, Opening.Center, Opening.Width, Opening.Bottom, Opening.Top,
						Opening.bWindow ? 1 : 0);
				}
			}
		}
	}

	// Kept clear on each floor: the core and the floor in front of it, a strip inside every window and door, the
	// partition doorways, and the straight stretches of the way through.
	TArray<TArray<FBox2D>> KeepZones;
	TArray<TArray<TPair<FVector2D, FVector2D>>> KeepPaths;
	/** The floor kept clear beside each doorway past its passage, given up only to a room that would otherwise stay bare. */
	TArray<TArray<FBox2D>> BesideDoors;
	KeepZones.SetNum(Spec.Floors + 1);
	KeepPaths.SetNum(Spec.Floors + 1);
	BesideDoors.SetNum(Spec.Floors + 1);
	for (int32 Floor = 0; Floor < Spec.Floors; ++Floor)
	{
		TArray<FBox2D>& Zones = KeepZones[Floor];
		if (bStairs)
		{
			Zones.Add(Core.Footprint().ExpandBy(10.f));
			Zones.Add(Core.ApproachZone());
		}
		auto WindowStrip = [&](const FVector2D& A, const FVector2D& B) { Zones.Add(FBox2D(TArray<FVector2D>{ A, B })); };
		for (const FOpening& O : FrontOpenings[Floor])
		{
			const float X = -W * 0.5f + O.Center;
			const float Reach = O.bWindow ? 110.f : 170.f;
			WindowStrip(FVector2D(X - O.Width * 0.5f - 35.f, InnerMin.Y), FVector2D(X + O.Width * 0.5f + 35.f, InnerMin.Y + Reach));
		}
		for (const FOpening& O : BackOpenings[Floor])
		{
			if (O.Bottom > FH * 0.4f)
			{
				continue;
			}
			const float X = -W * 0.5f + O.Center;
			const float Reach = O.bWindow ? 110.f : 170.f;
			WindowStrip(FVector2D(X - O.Width * 0.5f - 35.f, InnerMax.Y - Reach), FVector2D(X + O.Width * 0.5f + 35.f, InnerMax.Y));
		}
		for (const FOpening& O : LeftOpenings[Floor])
		{
			const float Y = -D * 0.5f + T + O.Center;
			WindowStrip(FVector2D(InnerMin.X, Y - O.Width * 0.5f - 35.f), FVector2D(InnerMin.X + 110.f, Y + O.Width * 0.5f + 35.f));
		}
		for (const FOpening& O : RightOpenings[Floor])
		{
			const float Y = -D * 0.5f + T + O.Center;
			WindowStrip(FVector2D(InnerMax.X - 110.f, Y - O.Width * 0.5f - 35.f), FVector2D(InnerMax.X, Y + O.Width * 0.5f + 35.f));
		}
		if (Plans.IsValidIndex(Floor))
		{
			// Before and beside every doorway on both sides, 1.5 m deep: its passage and 30 cm past each jamb always, and on
			// to 80 cm past them where the room has furniture enough elsewhere, room to stand at the door, beside it out of
			// sight, and to turn through it with the camera.
			auto DoorZone = [](const FInnerWall& Inner, const FVector2D& Opening, float Past)
			{
				const float Half = static_cast<float>(Opening.Y) * 0.5f + Past;
				return Inner.bAlongX ? FBox2D(FVector2D(Opening.X - Half, Inner.At - 150.f), FVector2D(Opening.X + Half, Inner.At + 150.f))
									 : FBox2D(FVector2D(Inner.At - 150.f, Opening.X - Half), FVector2D(Inner.At + 150.f, Opening.X + Half));
			};
			for (const FInnerWall& Inner : Plans[Floor].Walls)
			{
				for (const FVector2D& Opening : Inner.Openings)
				{
					Zones.Add(DoorZone(Inner, Opening, 30.f));
					BesideDoors[Floor].Add(DoorZone(Inner, Opening, 80.f));
				}
			}
		}
	}

	// The way through, in local points on the floors: in at the front door, up every flight, out on the roof. The
	// furniture keeps clear of it, and the walk check follows it.
	TArray<FVector> Way;
	if (Spec.bEnterable)
	{
		// On a podium the doors open level on to it; otherwise the way starts on the ground before the door's steps.
		const FVector Outside = bOnPodium ? FVector(DoorX, FrontFace - 150.f, 0.f) : Frame.Local(OutsideDoor(Kit, Frame, DoorX, FrontFace, -1.f, FrontStepsRun));
		Way.Add(Outside);
		Way.Add(FVector(DoorX, InnerMin.Y + 60.f, 0.f));
		for (int32 Floor = 0; Floor < StairFloors; ++Floor)
		{
			const float Z = Floor * FH;
			// Up the first flight from the floor in front of it, round the half landing, and down the second flight's
			// length to the next floor, stepping off on to the floor in front of the core.
			Way.Add(FVector(Core.FirstX(), Core.FrontY - 70.f, Z));
			Way.Add(FVector(Core.FirstX(), Core.LandingY(), Z + FH * 0.5f));
			Way.Add(FVector(Core.SecondX(), Core.LandingY(), Z + FH * 0.5f));
			Way.Add(FVector(Core.SecondX(), Core.FrontY - 70.f, Z + FH));
		}
		for (int32 Floor = 0; Floor < StairFloors; ++Floor)
		{
			const float Z = Floor * FH;
			const float Out = Core.FrontY - FStairCore::Approach * 0.5f;
			Kit.Route(FString::Printf(TEXT("%s: stairs from floor %d, two abreast"), *Name, Floor),
				{ Frame.World(FVector(Core.FirstX(), Out, Z)), Frame.World(FVector(Core.FirstX(), Core.FrontY - 10.f, Z)), Frame.World(FVector(Core.FirstX(), Core.LandingY(), Z + FH * 0.5f)),
				  Frame.World(FVector(Core.SecondX(), Core.LandingY(), Z + FH * 0.5f)), Frame.World(FVector(Core.SecondX(), Core.FrontY - 10.f, Z + FH)),
				  Frame.World(FVector(Core.SecondX(), Out, Z + FH)) });
		}
		if (bRoofHut)
		{
			// Out of the stair house's door on to the roof.
			Way.Add(FVector(Core.SecondX(), Core.FrontY - FStairCore::Approach - 120.f, Spec.Floors * FH));
		}
		else if (StairFloors > 0)
		{
			// On to the top floor's landing in front of the core (a great hall's gallery railing stands at its far edge).
			Way.Add(FVector(Core.SecondX(), Core.FrontY - FStairCore::Approach * 0.5f, StairFloors * FH));
		}
		// In through each door to a metre and a half inside it.
		KeepPaths[0].Add({ FVector2D(DoorX, -D * 0.5f), FVector2D(DoorX, InnerMin.Y + 150.f) });
		if (bBackDoor)
		{
			KeepPaths[0].Add({ FVector2D(BackDoorX, D * 0.5f), FVector2D(BackDoorX, InnerMax.Y - 150.f) });
		}
		for (int32 Index = 1; Index + 1 < Way.Num(); ++Index)
		{
			const FVector& A = Way[Index];
			const FVector& B = Way[Index + 1];
			const int32 Floor = FMath::RoundToInt(A.Z / FH);
			if (FMath::IsNearlyEqual(A.Z, B.Z, 1.f) && FMath::IsNearlyEqual(A.Z, Floor * FH, 1.f) && Floor >= 0 && Floor < KeepPaths.Num())
			{
				KeepPaths[Floor].Add({ FVector2D(A), FVector2D(B) });
			}
		}
		TArray<FVector> WayInWorld;
		for (const FVector& Local : Way)
		{
			WayInWorld.Add(Frame.World(Local));
		}
		Kit.Route(Name + TEXT(": in at the front door") + (StairFloors > 0 ? (bRoofHut ? TEXT(" and up to the roof") : TEXT(" and up every floor")) : TEXT("")), MoveTemp(WayInWorld));
		if (bBackDoor)
		{
			Kit.Route(Name + TEXT(": in at the back door"), { bOnPodium ? Frame.World(FVector(BackDoorX, BackFace + 150.f, 0.f)) : OutsideDoor(Kit, Frame, BackDoorX, BackFace, 1.f, BackStepsRun),
				Frame.World(FVector(BackDoorX, InnerMax.Y - 60.f, 0.f)) });
		}
		// Into a room through its doorway, on the ground floor and on the top floor the stairs reach.
		TArray<int32> RoomFloors = { 0 };
		if (StairFloors > 0)
		{
			RoomFloors.AddUnique(FMath::Min(StairFloors, Spec.Floors - 1));
		}
		for (const int32 RoomFloor : RoomFloors)
		{
			if (!Plans.IsValidIndex(RoomFloor))
			{
				continue;
			}
			const FRoom* Entered = Plans[RoomFloor].Rooms.FindByPredicate([](const FRoom& Room) { return Room.bHasDoor; });
			if (Entered)
			{
				const float Z = RoomFloor * FH;
				Kit.Route(FString::Printf(TEXT("%s: into a room on floor %d"), *Name, RoomFloor), { Frame.World(FVector(Entered->DoorOutside, Z)), Frame.World(FVector(Entered->DoorInside, Z)) });
			}
		}
		// From the head of the stair on every floor it reaches to each doorway off that floor's landing (the hall, or the
		// room the stair stands in) and a metre through it, and out of the stair house on to the roof: a player coming up
		// gets to every door unstopped, with room to stand at it (kept clear of furniture); the walk check's camera test
		// watches the view there.
		if (bStairs)
		{
			const FVector2D Arrival(Core.SecondX(), Core.FrontY - 70.f);
			for (int32 Floor = 1; Floor <= StairFloors && Floor < Spec.Floors; ++Floor)
			{
				const FRoom* Landing = Plans.IsValidIndex(Floor) ? Plans[Floor].Rooms.FindByPredicate([&](const FRoom& Room) { return Room.Box.IsInside(Arrival); }) : nullptr;
				if (!Landing)
				{
					continue;
				}
				const float Z = Floor * FH;
				for (const FRoom& Room : Plans[Floor].Rooms)
				{
					if (!Room.bHasDoor || &Room == Landing || !Landing->Box.IsInside(Room.DoorOutside))
					{
						continue;
					}
					const FVector2D Through = Room.DoorInside + (Room.DoorInside - Room.DoorOutside).GetSafeNormal() * 100.f;
					KeepPaths[Floor].Add({ Arrival, Room.DoorOutside });
					KeepPaths[Floor].Add({ Room.DoorInside, Through });
					Kit.Route(FString::Printf(TEXT("%s: stairhead to the %s door on floor %d"), *Name, *FString(RoomName(Room.Kind)).ToLower(), Floor),
						{ Frame.World(FVector(Arrival, Z)), Frame.World(FVector(Room.DoorOutside, Z)), Frame.World(FVector(Room.DoorInside, Z)), Frame.World(FVector(Through, Z)) });
				}
			}
			if (bRoofHut)
			{
				const float Top = Spec.Floors * FH;
				const float HutFront = Core.FrontY - FStairCore::Approach;
				Kit.Route(Name + TEXT(": stairhead out on to the roof"), { Frame.World(FVector(Arrival, Top)), Frame.World(FVector(Core.SecondX(), HutFront + 60.f, Top)),
					Frame.World(FVector(Core.SecondX(), HutFront - 150.f, Top)) });
			}
		}
		// Out of the room through each upper door on to its balcony or roof, level all the way.
		for (const FUpperDoorway& Doorway : Doorways)
		{
			const float Z = Doorway.Floor * FH;
			KeepPaths[Doorway.Floor].Add({ FVector2D(Doorway.X, -D * 0.5f), FVector2D(Doorway.X, InnerMin.Y + 150.f) });
			Kit.Route(FString::Printf(TEXT("%s: out on to the %s from floor %d"), *Name, Doorway.bBalcony ? TEXT("balcony") : TEXT("portico roof"), Doorway.Floor),
				{ Frame.World(FVector(Doorway.X, InnerMin.Y + 150.f, Z)), Frame.World(FVector(Doorway.X, -D * 0.5f - Doorway.Reach * 0.5f, Z)) });
		}
	}
	/** Whether a piece of furniture over Box (local) on Floor stays out of the core, the doors, windows and the way. */
	bool bBesideDoorsFree = false;
	auto IsClear = [&](int32 Floor, const FBox2D& Box)
	{
		for (const FBox2D& Zone : KeepZones[Floor])
		{
			if (Zone.ExpandBy(10.f).Intersect(Box))
			{
				return false;
			}
		}
		for (const FBox2D& Zone : BesideDoors[Floor])
		{
			if (!bBesideDoorsFree && Zone.ExpandBy(10.f).Intersect(Box))
			{
				return false;
			}
		}
		for (const TPair<FVector2D, FVector2D>& Path : KeepPaths[Floor])
		{
			// Room for a player (34 cm round) and a little more either side of the line.
			const FBox2D Swept = FBox2D(TArray<FVector2D>{ Path.Key, Path.Value }).ExpandBy(1.f);
			if (!Swept.ExpandBy(60.f).Intersect(Box))
			{
				continue;
			}
			const FVector2D Corners[] = { Box.Min, FVector2D(Box.Max.X, Box.Min.Y), Box.Max, FVector2D(Box.Min.X, Box.Max.Y), Box.GetCenter() };
			for (const FVector2D& Corner : Corners)
			{
				if (FMath::PointDistToSegment(FVector(Corner, 0.f), FVector(Path.Key, 0.f), FVector(Path.Value, 0.f)) < 60.f)
				{
					return false;
				}
			}
			// A long box can straddle the line with all its corners away from it.
			for (int32 Sample = 0; Sample <= 8; ++Sample)
			{
				const FVector2D P = FMath::Lerp(Path.Key, Path.Value, Sample / 8.f);
				if (Box.ExpandBy(60.f).IsInside(P))
				{
					return false;
				}
			}
		}
		return true;
	};
	auto Footprint2D = [](const FVector& Center, float SizeX, float SizeY)
	{
		return FBox2D(FVector2D(Center.X - SizeX * 0.5f, Center.Y - SizeY * 0.5f), FVector2D(Center.X + SizeX * 0.5f, Center.Y + SizeY * 0.5f));
	};

	// The house's dressing: the walls' faces, what is hung in their openings and over them, and the rooms' finish (from a
	// stream of its own, so the furniture and the loot stand where they did).
	FRandomStream Dressing(Spec.Seed * 31 + 7);
	using IronveilMapHouseParts::WindowLeafWidth;
	using IronveilMapHouseParts::WindowLeafHeight;
	using IronveilMapHouseParts::DoorLeafWidth;
	using IronveilMapHouseParts::DoorLeafHeight;
	using IronveilMapHouseParts::CurtainWidth;
	auto WallAt = [&](int32 Floor) { return Floor == 0 ? Spec.Wall : UpperWall; };
	/**
	 * An outer wall's face: the frame it is built in, where its openings are measured from, its wall's middle line, which
	 * way is out, its outer face's ends along its X and the rooms' (its inner face's).
	 */
	struct FFace
	{
		const FMapFrame* In;
		float Start;
		float WallY;
		float Outward;
		float OuterMin;
		float OuterMax;
		float InnerLo;
		float InnerHi;
	};
	const FFace Faces[4] = {
		{ &Frame, -W * 0.5f, -D * 0.5f + T * 0.5f, -1.f, -W * 0.5f, W * 0.5f, static_cast<float>(InnerMin.X), static_cast<float>(InnerMax.X) },
		{ &Frame, -W * 0.5f, D * 0.5f - T * 0.5f, 1.f, -W * 0.5f, W * 0.5f, static_cast<float>(InnerMin.X), static_cast<float>(InnerMax.X) },
		{ &Side, -D * 0.5f + T, W * 0.5f - T * 0.5f, 1.f, -D * 0.5f, D * 0.5f, static_cast<float>(InnerMin.Y), static_cast<float>(InnerMax.Y) },
		{ &Side, -D * 0.5f + T, -W * 0.5f + T * 0.5f, -1.f, -D * 0.5f, D * 0.5f, static_cast<float>(InnerMin.Y), static_cast<float>(InnerMax.Y) },
	};
	auto FaceOpenings = [&](int32 Floor, int32 Face) -> const TArray<FOpening>&
	{
		return Face == 0 ? FrontOpenings[Floor] : (Face == 1 ? BackOpenings[Floor] : (Face == 2 ? LeftOpenings[Floor] : RightOpenings[Floor]));
	};
	/** A box on a face's frame as the building's plan has it (a side face's X is the building's Y, its Y the building's -X). */
	auto ToPlan = [](int32 Face, const FBox2D& Box)
	{
		return Face < 2 ? Box : FBox2D(FVector2D(-Box.Max.Y, Box.Min.X), FVector2D(-Box.Min.Y, Box.Max.X));
	};
	/**
	 * What stands against a face's inner side on a floor, as spans along it: the rooms' corners, its own openings, the
	 * partitions meeting it and the stair core.
	 */
	auto InnerBlocks = [&](int32 Floor, int32 Face)
	{
		const FFace& F = Faces[Face];
		TArray<FVector2D> Blocks = { FVector2D(-1.e5, F.InnerLo), FVector2D(F.InnerHi, 1.e5) };
		for (const FOpening& O : FaceOpenings(Floor, Face))
		{
			Blocks.Add(FVector2D(F.Start + O.Center - O.Width * 0.5f, F.Start + O.Center + O.Width * 0.5f));
		}
		if (Plans.IsValidIndex(Floor))
		{
			for (const FInnerWall& Inner : Plans[Floor].Walls)
			{
				const bool bMeets = Face < 2 ? !Inner.bAlongX && (Face == 0 ? Inner.Start <= InnerMin.Y + 5.0 : Inner.End >= InnerMax.Y - 5.0)
											 : Inner.bAlongX && (Face == 2 ? Inner.Start <= InnerMin.X + 5.0 : Inner.End >= InnerMax.X - 5.0);
				if (bMeets)
				{
					Blocks.Add(FVector2D(Inner.At - InnerWallThickness, Inner.At + InnerWallThickness));
				}
			}
		}
		if (bStairs)
		{
			const FBox2D Box = Core.Footprint();
			const bool bTouches = Face == 0 ? Box.Min.Y <= InnerMin.Y + 5.0 : (Face == 1 ? Box.Max.Y >= InnerMax.Y - 5.0 : (Face == 2 ? Box.Min.X <= InnerMin.X + 5.0 : Box.Max.X >= InnerMax.X - 5.0));
			if (bTouches)
			{
				Blocks.Add(Face < 2 ? FVector2D(Box.Min.X, Box.Max.X) : FVector2D(Box.Min.Y, Box.Max.Y));
			}
		}
		return Blocks;
	};
	/** The free run of wall from X toward Dir (-1 or +1) before the nearest of Blocks. */
	auto FreeRun = [](const TArray<FVector2D>& Blocks, float X, float Dir)
	{
		double Free = 1.e5;
		for (const FVector2D& Block : Blocks)
		{
			const double Gap = Dir < 0.f ? X - Block.Y : Block.X - X;
			if (Gap > -1.0)
			{
				Free = FMath::Min(Free, FMath::Max(Gap, 0.0));
			}
		}
		return static_cast<float>(Free);
	};
	/** The free run of a face's outer side from X toward Dir: to its corner (and the corner's dressing), or halfway to the next opening. */
	auto OuterFree = [&](int32 Floor, int32 Face, float X, float Dir)
	{
		const FFace& F = Faces[Face];
		const float Corner = Spec.Corners == FBuildingSpec::ECorners::None ? 8.f : 60.f;
		float Free = Dir < 0.f ? X - (F.OuterMin + Corner) : (F.OuterMax - Corner) - X;
		for (const FOpening& O : FaceOpenings(Floor, Face))
		{
			const float Gap = Dir < 0.f ? X - (F.Start + O.Center + O.Width * 0.5f) : (F.Start + O.Center - O.Width * 0.5f) - X;
			if (Gap > 1.f)
			{
				Free = FMath::Min(Free, Gap * 0.5f);
			}
		}
		return Free;
	};
	/** A part hung from its hinge (its model's X = 0 edge, from its foot up) in a face's frame, turned Yaw about the hinge. */
	auto Hinged = [&](const FMapFrame& In, EMapMesh Kind, const FVector& Hinge, float Yaw, const FVector& Scale, EMapSurface Paint)
	{
		Kit.Mesh(Kind, FTransform(In.Rotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw))), In.World(Hinge), Scale), EMapCollision::None, EMapCull::Prop,
			IronveilMapWallArt::Fitted(Kit.Art, Paint));
	};
	const EMapSurface CurtainLook = Or(Spec.CurtainLook, FabricFor(Spec.Wall));
	/** Whether a window is glazed shut (FBuildingSpec::bGlazed): all but the first on its floor, looked for from the back round. */
	auto Glazed = [&](int32 Floor, int32 Face, const FOpening& O)
	{
		if (!Spec.bGlazed)
		{
			return false;
		}
		for (const int32 Tried : { 1, 2, 3, 0 })
		{
			for (const FOpening& Each : FaceOpenings(Floor, Tried))
			{
				if (Each.bWindow && Each.Top - Each.Bottom >= 120.f)
				{
					return Tried != Face || !FMath::IsNearlyEqual(Each.Center, O.Center);
				}
			}
		}
		return true;
	};
	/** A window's leaves, shutters, curtains (Inside: what stands against the face's inner side). */
	auto DressWindow = [&](int32 Floor, int32 Face, const FOpening& O, const TArray<FVector2D>& InsideBlocks)
	{
		const FFace& F = Faces[Face];
		const FMapFrame& In = *F.In;
		const float Z0 = Floor * FH;
		const float Out = F.Outward;
		const float L = F.Start + O.Center - O.Width * 0.5f;
		const float R = F.Start + O.Center + O.Width * 0.5f;
		const float InnerY = F.WallY - Out * T * 0.5f;
		const float OuterY = F.WallY + Out * T * 0.5f;
		const float Height = O.Top - O.Bottom;
		const float Leaf = O.Width * 0.5f;
		const float FreeL = OuterFree(Floor, Face, L, -1.f);
		const float FreeR = OuterFree(Floor, Face, R, 1.f);
		// Leaves opened out flat against the wall where it has room beside the opening (else standing out square from it,
		// or left off): hinged on the outer face at the jambs, clear of the sill's ends.
		auto OutwardPair = [&](EMapMesh Kind, const FVector& Scale, EMapSurface Paint, float Thick, bool bSquareIfTight)
		{
			// Shutters come in pairs: one alone beside a window reads as a mistake, so both go where either has no room.
			if (!bSquareIfTight && FMath::Min(FreeL, FreeR) < Leaf + 5.f)
			{
				return;
			}
			for (const float SideSign : { -1.f, 1.f })
			{
				const bool bRoom = (SideSign < 0.f ? FreeL : FreeR) >= Leaf + 5.f;
				if (!bRoom && !bSquareIfTight)
				{
					continue;
				}
				const float Angle = bRoom ? 173.f + 5.f * Dressing.FRand() : 86.f + 8.f * Dressing.FRand();
				const float Yaw = SideSign < 0.f ? Out * Angle : 180.f - Out * Angle;
				Hinged(In, Kind, FVector(SideSign < 0.f ? L : R, OuterY + Out * (Thick * 0.5f + 0.5f), Z0 + O.Bottom + 3.f), Yaw, Scale, Paint);
			}
		};
		const bool bGlazed = Glazed(Floor, Face, O);
		if (bGlazed)
		{
			const bool bSteel = Spec.Windows == FBuildingSpec::EWindows::SteelOut;
			IronveilMapFittings::Window(Kit, In, { FrameLook, bSteel ? 3 : 2, bSteel ? 2 : 1, true }, (L + R) * 0.5f, O.Width, Z0 + O.Bottom, Z0 + O.Top, OuterY, Out);
		}
		switch (bGlazed ? FBuildingSpec::EWindows::None : WindowKind)
		{
		case FBuildingSpec::EWindows::Casement:
		{
			// Two glazed leaves opened into the room at the jambs, square to the wall or a little past.
			const float Angle = 80.f + 20.f * Dressing.FRand();
			for (const float SideSign : { -1.f, 1.f })
			{
				const float Yaw = SideSign < 0.f ? -Out * Angle : 180.f + Out * Angle;
				Hinged(In, EMapMesh::WindowLeaf, FVector(SideSign < 0.f ? L + 7.f : R - 7.f, InnerY + Out * 4.f, Z0 + O.Bottom + 2.f), Yaw,
					FVector((Leaf - 7.f) / WindowLeafWidth, 1.f, (Height - 4.f) / WindowLeafHeight), FrameLook);
			}
			break;
		}
		case FBuildingSpec::EWindows::SteelOut:
			OutwardPair(EMapMesh::WindowLeaf, FVector(Leaf / WindowLeafWidth, 1.f, (Height - 4.f) / WindowLeafHeight), FrameLook, 5.f, true);
			break;
		case FBuildingSpec::EWindows::Board:
			OutwardPair(EMapMesh::DoorPlank, FVector(Leaf / DoorLeafWidth, 1.f, (Height - 4.f) / DoorLeafHeight), Spec.ShutterLook, 4.f, true);
			break;
		case FBuildingSpec::EWindows::Flap:
		{
			// A woven flap hinged at the head, propped out 60 degrees: shade over the opening, nothing in it.
			const float FlapHeight = Height + 10.f;
			const float Tilt = FMath::DegreesToRadians(60.f);
			const FVector Hinge((L + R) * 0.5f, OuterY + Out * 2.f, Z0 + O.Top + 5.f);
			Kit.Box(In, EMapSurface::Weave, Hinge + FVector(0.f, Out * FlapHeight * 0.5f * FMath::Sin(Tilt), -FlapHeight * 0.5f * FMath::Cos(Tilt)), FVector(O.Width + 12.f, 3.f, FlapHeight),
				FQuat(FVector::ForwardVector, Out * Tilt), EMapCollision::None, EMapCull::Prop);
			break;
		}
		default:
			if (!bGlazed && Kit.IsMerging() && Height >= 90.f)
			{
				using EOpen = FBuildingSpec::EOpenWindows;
				const int32 Turn = Face + FMath::RoundToInt(O.Center / 90.f);
				const EOpen As = Spec.OpenWindows != EOpen::Mixed ? Spec.OpenWindows : (Turn % 2 == 0 ? EOpen::Propped : EOpen::Broken);
				IronveilMapFittings::OpenWindow(Kit, In, { FrameLook, 2, 1, false }, As, (L + R) * 0.5f, O.Width, Z0 + O.Bottom, Z0 + O.Top, OuterY, Out, T, 7001 + Turn * 13 + Floor * 101);
			}
			break;
		}
		if (bGlazed)
		{
			// The window board inside, over the wall's lining, its nosing into the room.
			Kit.Box(In, Spec.Trim, FVector((L + R) * 0.5f, InnerY - Out * 5.f, Z0 + O.Bottom + 1.5f), FVector(O.Width + 16.f, 16.f, 3.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
		if (Spec.bShutters && (WindowKind == FBuildingSpec::EWindows::Casement || WindowKind == FBuildingSpec::EWindows::None))
		{
			// Shutters folded back flat on the wall either side (left off where the wall has no room for them).
			if (Spec.bBoardShutters)
			{
				OutwardPair(EMapMesh::DoorPlank, FVector(Leaf / DoorLeafWidth, 1.f, (Height - 4.f) / DoorLeafHeight), Spec.ShutterLook, 4.f, false);
			}
			else
			{
				OutwardPair(EMapMesh::LouvreShutter, FVector(Leaf / WindowLeafWidth, 1.f, (Height - 4.f) / WindowLeafHeight), Spec.ShutterLook, 4.f, false);
			}
		}
		// A shop's own windows have none: only the rooms over it.
		const bool bShopFloor = Spec.bShopFront && Floor == 0 && Kit.IsMerging();
		if (Spec.bCurtains && WindowKind != FBuildingSpec::EWindows::Flap && !bShopFloor)
		{
			// Drawn back beside the jambs inside, clear of the opening, on a rail across its head.
			const float Rail = Z0 + O.Top + 14.f;
			const float Y = InnerY - Out * 8.f;
			bool bAny = false;
			for (const float SideSign : { -1.f, 1.f })
			{
				const float Edge = SideSign < 0.f ? L : R;
				if (FreeRun(InsideBlocks, Edge, SideSign) < CurtainWidth + 12.f)
				{
					continue;
				}
				if (Kit.IsMerging())
				{
					IronveilMapFittings::Curtain(Kit, In, FVector(Edge + SideSign * (4.f + CurtainWidth * 0.5f), Y, Rail), SideSign < 0.f, CurtainLook, Spec.bTiedCurtains);
				}
				else
				{
					Hinged(In, EMapMesh::Curtain, FVector(SideSign < 0.f ? Edge - 4.f - CurtainWidth : Edge + 4.f, Y, Rail), 0.f, FVector::OneVector, CurtainLook);
				}
				bAny = true;
			}
			if (bAny)
			{
				Kit.Finish(In, EMapSurface::Metal, FVector((L + R) * 0.5f, Y, Rail + 1.f), FVector(O.Width + 2.f * CurtainWidth + 16.f, 2.f, 2.f));
			}
		}
		if (Spec.bBlinds && WindowKind != FBuildingSpec::EWindows::Flap && !bShopFloor)
		{
			// A quarter to two fifths of the way down, never under 1.9 m, so a player inside still sees and shoots out.
			const float Drop = FMath::Min(Height * Dressing.FRandRange(0.25f, 0.4f), O.Top - 190.f);
			if (Drop > 15.f)
			{
				const float Y = InnerY - Out * 4.f;
				// Plain linen in a finished house: a strong colour behind glass reads as a painted panel.
				const EMapSurface BlindLook = Kit.IsMerging() ? EMapSurface::Linen : CurtainLook;
				Kit.Box(In, BlindLook, FVector((L + R) * 0.5f, Y, Z0 + O.Top - Drop * 0.5f), FVector(O.Width - 6.f, 1.5f, Drop), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
				Kit.Box(In, EMapSurface::Metal, FVector((L + R) * 0.5f, Y, Z0 + O.Top - Drop - 1.5f), FVector(O.Width - 6.f, 3.f, 3.f), FQuat::Identity, EMapCollision::None,
					EMapCull::Small);
			}
		}
	};
	/** What stands over an opening outside (FBuildingSpec::Hood); a door gets all but the surround (it has its frame). */
	auto DressHood = [&](int32 Floor, int32 Face, const FOpening& O)
	{
		const FFace& F = Faces[Face];
		const FMapFrame& In = *F.In;
		const float Z0 = Floor * FH;
		const float Out = F.Outward;
		const float Mid = F.Start + O.Center;
		const float OuterY = F.WallY + Out * T * 0.5f;
		switch (Spec.Hood)
		{
		case FBuildingSpec::EHood::Surround:
			if (O.bWindow)
			{
				for (const float X : { Mid - O.Width * 0.5f - 6.f, Mid + O.Width * 0.5f + 6.f })
				{
					Kit.Finish(In, HoodLook, FVector(X, OuterY + Out * 1.5f, Z0 + (O.Bottom + O.Top) * 0.5f), FVector(12.f, 3.f, O.Top - O.Bottom));
				}
				Kit.Finish(In, HoodLook, FVector(Mid, OuterY + Out * 2.f, Z0 + O.Top + 9.f), FVector(O.Width + 32.f, 4.f, 18.f));
			}
			break;
		case FBuildingSpec::EHood::Chajja:
			// Its underside 12 cm over the head: on the ground floor over the camera of a player walking past.
			Kit.Box(In, HoodLook, FVector(Mid, OuterY + Out * 22.5f, Z0 + O.Top + 16.f), FVector(O.Width + 50.f, 45.f, 8.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			break;
		case FBuildingSpec::EHood::Lintel:
			Kit.Finish(In, HoodLook, FVector(Mid, OuterY + Out * 0.5f, Z0 + O.Top + 7.5f), FVector(O.Width + 50.f, 7.f, 15.f));
			break;
		case FBuildingSpec::EHood::BrickLintel:
			Kit.Finish(In, HoodLook, FVector(Mid, OuterY + Out * 0.5f, Z0 + O.Top + 11.f), FVector(O.Width + 30.f, 7.f, 22.f));
			break;
		case FBuildingSpec::EHood::TinHood:
		{
			const float Slope = FMath::DegreesToRadians(20.f);
			Kit.Box(In, HoodLook, FVector(Mid, OuterY + Out * 25.f, Z0 + O.Top + 20.f), FVector(O.Width + 40.f, 54.f, 2.f), FQuat(FVector::ForwardVector, -Out * Slope), EMapCollision::None,
				EMapCull::Prop);
			for (const float X : { Mid - O.Width * 0.5f - 10.f, Mid + O.Width * 0.5f + 10.f })
			{
				Kit.Finish(In, EMapSurface::WoodDark, FVector(X, OuterY + Out * 20.f, Z0 + O.Top + 12.f), FVector(4.f, 40.f, 4.f));
			}
			break;
		}
		default:
			break;
		}
	};
	/**
	 * An outer door's leaves, folded back inside flat against the wall where it has room beside the jamb (else standing
	 * open square to it), the floor they stand over kept clear of furniture.
	 */
	auto DressDoor = [&](int32 Floor, int32 Face, const FOpening& O, bool bFront, const TArray<FVector2D>& InsideBlocks)
	{
		if (Spec.Doors == FBuildingSpec::EDoors::None || O.Width > 160.f || O.Top - O.Bottom < 200.f)
		{
			return;
		}
		const FFace& F = Faces[Face];
		const FMapFrame& In = *F.In;
		const float Z0 = Floor * FH;
		const float Out = F.Outward;
		const float L = F.Start + O.Center - O.Width * 0.5f;
		const float R = F.Start + O.Center + O.Width * 0.5f;
		const float InnerY = F.WallY - Out * T * 0.5f;
		const float Leaf = O.Width * 0.5f - 7.f;
		const EMapMesh Kind = Spec.Doors == FBuildingSpec::EDoors::Plank ? EMapMesh::DoorPlank
			: (Spec.Doors == FBuildingSpec::EDoors::Glazed || !bFront ? EMapMesh::DoorLeafGlazed : EMapMesh::DoorLeaf);
		for (const float SideSign : { -1.f, 1.f })
		{
			const float Edge = SideSign < 0.f ? L : R;
			const bool bFlat = FreeRun(InsideBlocks, Edge, SideSign) >= Leaf + 12.f;
			const float Angle = bFlat ? 168.f + 6.f * Dressing.FRand() : 92.f + 6.f * Dressing.FRand();
			const float Yaw = SideSign < 0.f ? -Out * Angle : 180.f + Out * Angle;
			const FVector Hinge(Edge - SideSign * 7.f, InnerY - Out * 3.f, Z0 + 0.5f);
			Hinged(In, Kind, Hinge, Yaw, FVector(Leaf / DoorLeafWidth, 1.f, (O.Top - O.Bottom - 2.f) / DoorLeafHeight), Spec.DoorLook);
			const float Radians = FMath::DegreesToRadians(Yaw);
			const FVector2D From(Hinge.X, Hinge.Y);
			const FVector2D To = From + FVector2D(FMath::Cos(Radians), FMath::Sin(Radians)) * Leaf;
			KeepZones[Floor].Add(ToPlan(Face, FBox2D(TArray<FVector2D>{ From, To }).ExpandBy(8.f)));
		}
	};
	const bool bSkirting = Spec.Skirting != EMapSurface::Count;
	/**
	 * The rooms' finish along one face of a wall in a frame, from X0 to X1, the face at FaceY with the room toward Into:
	 * the lining where the wall is not in the rooms' finish itself, the dado below DadoHeight and its rail, and the
	 * skirting along the floor, all round the openings (their middles measured from OpeningStart) and broken at the doors.
	 */
	auto LineFace = [&](const FMapFrame& In, float X0, float X1, float FaceY, float Into, float Z0, float Height, TArray<FOpening> Openings, float OpeningStart, bool bLining)
	{
		const bool bUpper = Z0 > 1.f && Spec.UpperInterior != EMapSurface::Count;
		const bool bDado = Spec.Dado != EMapSurface::Count && !bUpper;
		const EMapSurface Lining = bUpper ? Spec.UpperInterior : Interior;
		if (!bLining && !bDado && !bSkirting)
		{
			return;
		}
		Openings.Sort([](const FOpening& A, const FOpening& B) { return A.Center < B.Center; });
		auto Strip = [&](EMapSurface Look, float A, float B, float Bottom, float Top, float Off, float Thick)
		{
			if (B - A > 1.f && Top - Bottom > 1.f)
			{
				Kit.Finish(In, Look, FVector((A + B) * 0.5f, FaceY + Into * (Off + Thick * 0.5f), Z0 + (Bottom + Top) * 0.5f), FVector(B - A, Thick, Top - Bottom));
			}
		};
		auto Piece = [&](float A, float B, float Bottom, float Top, bool bFloorEdge)
		{
			const float Split = bDado ? FMath::Clamp(Spec.DadoHeight, Bottom, Top) : Bottom;
			if (bDado)
			{
				Strip(Spec.Dado, A, B, Bottom, Split, 0.3f, 1.f);
			}
			if (bLining && Papered(Lining))
			{
				// Paper up to a picture rail over the windows' heads, distemper above it.
				const float Rail = FMath::Clamp(FMath::Min(Height - 56.f, 254.f), Split, Top);
				Strip(Lining, A, B, Split, Rail, 0.3f, 1.f);
				Strip(EMapSurface::PlasterCream, A, B, Rail, Top, 0.3f, 1.f);
				if (Rail > Split + 2.f && Rail < Top - 2.f)
				{
					Strip(Spec.Skirting, A, B, Rail - 2.f, Rail + 2.f, 1.3f, 2.f);
				}
			}
			else if (bLining)
			{
				Strip(Lining, A, B, Split, Top, 0.3f, 1.f);
			}
			if (bDado && Spec.DadoHeight > Bottom + 2.f && Spec.DadoHeight < Top - 2.f)
			{
				Strip(Spec.Trim, A, B, Spec.DadoHeight - 1.5f, Spec.DadoHeight + 1.5f, 1.3f, 1.6f);
			}
			if (bSkirting && bFloorEdge && (bLining || bDado))
			{
				Strip(Spec.Skirting, A, B, 0.f, 10.f, 1.3f, 1.2f);
			}
		};
		float Cursor = X0;
		for (const FOpening& O : Openings)
		{
			const float Left = FMath::Clamp(OpeningStart + O.Center - O.Width * 0.5f, Cursor, X1);
			const float Right = FMath::Clamp(OpeningStart + O.Center + O.Width * 0.5f, Left, X1);
			Piece(Cursor, Left, 0.f, Height, true);
			if (O.Bottom > 1.f)
			{
				Piece(Left, Right, 0.f, O.Bottom, true);
			}
			if (O.Top < Height - 1.f)
			{
				Piece(Left, Right, O.Top, Height, false);
			}
			Cursor = Right;
		}
		Piece(Cursor, X1, 0.f, Height, true);
	};

	if (Spec.bEnterable)
	{
		// The rooms, and under a pitched roof what of its gables shows inside, for the merge to tell in from out.
		Kit.InsideRoom(Frame, FBox(FVector(InnerMin, -3.0), FVector(InnerMax, Spec.Floors * FH)));
		if (!bFlatRoof)
		{
			Kit.InsideRoom(Frame, FBox(FVector(InnerMin, Spec.Floors * FH), FVector(InnerMax, Spec.Floors * FH + 500.0)), true);
		}
	}
	for (int32 Floor = 0; Floor < Spec.Floors; ++Floor)
	{
		const float Z0 = Floor * FH;
		if (!Spec.bEnterable)
		{
			continue;
		}
		const EMapSurface Outer = WallAt(Floor);
		const bool bHeadMould = Spec.Hood == FBuildingSpec::EHood::None;
		Wall(Kit, Frame, Outer, Spec.Trim, -W * 0.5f, W, -D * 0.5f + T * 0.5f, Z0, FH, FrontOpenings[Floor], -1.f, T, bHeadMould);
		Wall(Kit, Frame, Outer, Spec.Trim, -W * 0.5f, W, D * 0.5f - T * 0.5f, Z0, FH, BackOpenings[Floor], 1.f, T, bHeadMould);
		Wall(Kit, Side, Outer, Spec.Trim, -D * 0.5f + T, D - 2.f * T, W * 0.5f - T * 0.5f, Z0, FH, LeftOpenings[Floor], 1.f, T, bHeadMould);
		Wall(Kit, Side, Outer, Spec.Trim, -D * 0.5f + T, D - 2.f * T, -W * 0.5f + T * 0.5f, Z0, FH, RightOpenings[Floor], -1.f, T, bHeadMould);
		// Each outer wall's inner face lined, its windows dressed, a hood over its openings, its doors' leaves.
		for (int32 Face = 0; Face < 4; ++Face)
		{
			const FFace& F = Faces[Face];
			const TArray<FVector2D> InsideBlocks = InnerBlocks(Floor, Face);
			LineFace(*F.In, F.InnerLo, F.InnerHi, F.WallY - F.Outward * T * 0.5f, -F.Outward, Z0, FH, FaceOpenings(Floor, Face), F.Start, InteriorAt(Floor) != Outer);
			for (const FOpening& O : FaceOpenings(Floor, Face))
			{
				const bool bFrontDoor = Face == 0 && Floor == 0 && !O.bWindow && O.Bottom < 1.f;
				if (O.bWindow && O.Top - O.Bottom >= 120.f)
				{
					DressWindow(Floor, Face, O, InsideBlocks);
				}
				else if (!O.bWindow && O.Bottom < 1.f)
				{
					DressDoor(Floor, Face, O, bFrontDoor, InsideBlocks);
				}
				if (O.Top - O.Bottom >= 120.f && O.Width <= 400.f && !(bFrontDoor && Spec.bDoorCanopy))
				{
					DressHood(Floor, Face, O);
				}
			}
		}
		// The clear space outside each window a player can climb through (a door's is kept below): a metre and a half
		// out, from just above the sill to the head.
		auto KeepWindowsClear = [&](const FMapFrame& In, const TArray<FOpening>& Openings, float Start, float FaceY, float Outward, const TCHAR* Wall)
		{
			for (const FOpening& Window : Openings)
			{
				if (!Window.bWindow || Window.Top - Window.Bottom < 120.f)
				{
					continue;
				}
				const FVector Middle = In.World(FVector(Start + Window.Center, FaceY + Outward * 85.f, 0.f));
				Kit.KeepClear(FString::Printf(TEXT("%s: window in the %s wall, floor %d"), *Name, Wall, Floor), Middle, FVector2D(Window.Width * 0.5f, 70.f), In.Rotation().Rotator().Yaw,
					Floor0 + Z0 + Window.Bottom + 25.f, Floor0 + Z0 + Window.Top - 10.f);
			}
		};
		KeepWindowsClear(Frame, FrontOpenings[Floor], -W * 0.5f, -D * 0.5f, -1.f, TEXT("front"));
		KeepWindowsClear(Frame, BackOpenings[Floor], -W * 0.5f, D * 0.5f, 1.f, TEXT("back"));
		KeepWindowsClear(Side, LeftOpenings[Floor], -D * 0.5f + T, W * 0.5f, 1.f, TEXT("left"));
		KeepWindowsClear(Side, RightOpenings[Floor], -D * 0.5f + T, -W * 0.5f, -1.f, TEXT("right"));
		if (Floor == 0 && !Spec.bShopFront)
		{
			// The front door's frame, and a canopy over it on brackets.
			const float X = DoorX;
			if (Spec.bDoorLamp)
			{
				// A lantern on the wall beside it, on whichever side has the room.
				const float SideSign = OuterFree(0, 0, X + MapDoorWidth * 0.5f, 1.f) >= 70.f ? 1.f : -1.f;
				Kit.Mesh(EMapMesh::WallLamp, FTransform(Frame.Rotation(), Frame.World(FVector(X + SideSign * (MapDoorWidth * 0.5f + 42.f), -D * 0.5f, Z0 + 205.f))), EMapCollision::None,
					EMapCull::Prop);
			}
			for (const float SideSign : { -1.f, 1.f })
			{
				Kit.Box(Frame, Spec.Trim, FVector(X + SideSign * (MapDoorWidth * 0.5f + 8.f), -D * 0.5f - 4.f, Z0 + (MapDoorHeight + 5.f) * 0.5f), FVector(16.f, 10.f, MapDoorHeight + 5.f),
					FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
			Kit.Box(Frame, Spec.Trim, FVector(X, -D * 0.5f - 4.f, Z0 + MapDoorHeight + 8.f), FVector(MapDoorWidth + 32.f, 10.f, 16.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			if (Kit.IsMerging())
			{
				// A worn threshold under the door, its nose over the step, and a drip board over the frame.
				Kit.Box(Frame, StepLook, FVector(X, -D * 0.5f + 3.f, Z0 - 1.2f), FVector(MapDoorWidth + 4.f, T + 20.f, 5.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
				Kit.Box(Frame, Spec.Trim, FVector(X, -D * 0.5f - 8.f, Z0 + MapDoorHeight + 18.f), FVector(MapDoorWidth + 44.f, 18.f, 4.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
			if (Spec.bDoorCanopy)
			{
				RoofPanel(Kit, Frame, Spec.Roof, FVector(X, -D * 0.5f - 50.f, Z0 + MapDoorHeight + 45.f), FVector(MapDoorWidth + 70.f, 110.f, 8.f), FMath::DegreesToRadians(18.f),
					EMapCollision::Block, EMapCull::Prop);
				for (const float SideSign : { -1.f, 1.f })
				{
					Kit.Box(Frame, Spec.Trim, FVector(X + SideSign * (MapDoorWidth * 0.5f + 15.f), -D * 0.5f - 40.f, Z0 + MapDoorHeight + 17.f), FVector(8.f, 80.f, 8.f),
						FQuat(FVector::ForwardVector, FMath::DegreesToRadians(-35.f)), EMapCollision::None, EMapCull::Small);
				}
			}
		}
		if (Spec.bShopFront && Floor == 0)
		{
			// The rolling shutter rolled up into its box over the opening (hanging half down, to 1.8 m, it caught the camera
			// of a player walking in), and a sign board above the shop, standing out past the box.
			Kit.Box(Frame, EMapSurface::TinGrey, FVector(0.f, -D * 0.5f - 7.f, 282.f), FVector(W - 150.f, 14.f, 20.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			const EMapSurface Signs[] = { EMapSurface::CanvasRed, EMapSurface::CanvasBlue, EMapSurface::CanvasYellow, EMapSurface::PaintWhite };
			const EMapSurface Sign = Spec.SignLook != EMapSurface::Count ? Spec.SignLook : Signs[Random.RandRange(0, 3)];
			Kit.Box(Frame, Sign, FVector(0.f, -D * 0.5f - 20.f, 300.f), FVector(W - 120.f, 10.f, 50.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			if (Spec.SignArt)
			{
				Kit.Clump(Spec.SignArt, FTransform(Frame.Rotation(), Frame.World(FVector(0.f, -D * 0.5f - 25.5f, 300.f)), FVector((W - 120.f) / 100.f, 1.f, 0.5f)), EMapCull::Prop, false);
			}
			// A white edge round the board, behind it.
			Kit.Box(Frame, EMapSurface::PaintWhite, FVector(0.f, -D * 0.5f - 16.f, 300.f), FVector(W - 110.f, 6.f, 60.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			// The shop window (2026-12-22 slice review: an open hole showing the stair read as a blockout): glass set 12 cm
			// into the opening over a riser, on black frames with a mullion about every 1.2 m, the doorway in the middle
			// left open under a glazed transom. The glass stops players and shots; the way in is the doorway. Clear panes
			// with the shop's own display behind them (gate review G20, 2026-12-23: a room drawn on the glass read as grey).
			const float Opening = W - 160.f;
			const float GlassY = -D * 0.5f + 12.f;
			auto Pane = [&](float X, float Width, float Bottom, float Top)
			{
				Kit.Mesh(EMapMesh::Cube, FTransform(Frame.Rotation(), Frame.World(FVector(X, GlassY, Z0 + (Bottom + Top) * 0.5f)), FVector(Width, 1.2f, Top - Bottom) / 100.f),
					EMapCollision::Block, EMapCull::Prop, IronveilMapWallArt::Pane(), false);
			};
			constexpr float Riser = 60.f;
			constexpr float Head = 262.f;
			constexpr float DoorWay = 140.f;
			constexpr float DoorTop = 228.f;
			for (const float SideSign : { -1.f, 1.f })
			{
				const float From = SideSign * DoorWay * 0.5f;
				const float To = SideSign * Opening * 0.5f;
				const float Mid = (From + To) * 0.5f;
				const float Span = FMath::Abs(To - From);
				Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(Mid, GlassY, Z0 + Riser * 0.5f), FVector(Span, 16.f, Riser), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				Pane(Mid, Span, Riser, Head);
				Kit.Box(Frame, EMapSurface::PaintBlack, FVector(Mid, GlassY - 4.f, Z0 + Riser), FVector(Span, 8.f, 6.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
				Kit.Box(Frame, EMapSurface::PaintBlack, FVector(Mid, GlassY - 9.f, Z0 + Riser + 3.5f), FVector(Span, 7.f, 2.5f), FQuat(FVector::ForwardVector, FMath::DegreesToRadians(8.f)),
					EMapCollision::None, EMapCull::Prop);
				// The window's display: a boarded stage at the riser's height with a low back, and stock laid out on it.
				constexpr float Stage = 58.f;
				const float StageY = GlassY + 8.f + Stage * 0.5f;
				Kit.Box(Frame, EMapSurface::WoodDark, FVector(Mid, StageY, Z0 + Riser - 2.f), FVector(Span, Stage, 4.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
				// Seen from the shop its back is a wall of the room: boarded and capped there, where a plain sheet read as concrete.
				const float StageBack = Riser + (Kit.IsMerging() ? 26.f : 48.f);
				Kit.Box(Frame, Kit.IsMerging() ? EMapSurface::BoardGrey : EMapSurface::PaintWhite, FVector(Mid, GlassY + 7.f + Stage, Z0 + StageBack * 0.5f), FVector(Span, 3.f, StageBack), FQuat::Identity,
					EMapCollision::Block, EMapCull::Prop);
				if (Kit.IsMerging())
				{
					Kit.Box(Frame, EMapSurface::WoodDark, FVector(Mid, GlassY + 7.f + Stage, Z0 + StageBack + 1.5f), FVector(Span, 7.f, 3.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
					Kit.Box(Frame, EMapSurface::WoodDark, FVector(Mid, GlassY + 9.4f + Stage, Z0 + 6.f), FVector(Span, 2.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
				}
				KeepZones[Floor].Add(FBox2D(FVector2D(FMath::Min(From, To), GlassY), FVector2D(FMath::Max(From, To), GlassY + Stage + 90.f)));
				const int32 Bays = FMath::Max(1, FMath::FloorToInt(Span / 118.f));
				for (int32 Bay = 0; Bay < Bays; ++Bay)
				{
					const float BayX = FMath::Lerp(From, To, (Bay + 0.5f) / Bays);
					IronveilMapFittings::Stock(Kit, Frame, Bay + (SideSign > 0.f ? 1 : 0), FVector(BayX, StageY + 3.f, Z0 + Riser), 0.f, FMath::Min(1.f, Span / Bays / 122.f));
				}
				const int32 Panes = FMath::Max(1, FMath::RoundToInt(Span / 120.f));
				for (int32 Bar = 0; Bar <= Panes; ++Bar)
				{
					const float X = From + (To - From) * Bar / Panes;
					Kit.Box(Frame, EMapSurface::PaintBlack, FVector(X, GlassY - 4.f, Z0 + (Riser + Head) * 0.5f), FVector(6.f, 8.f, Head - Riser), FQuat::Identity, EMapCollision::None,
						EMapCull::Prop);
				}
			}
			Kit.Box(Frame, EMapSurface::PaintBlack, FVector(0.f, GlassY - 4.f, Z0 + Head + 4.f), FVector(Opening, 8.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			Pane(0.f, DoorWay, DoorTop, Head);
			// The shop's door, one glazed leaf standing open inside against the display's end.
			Hinged(Frame, EMapMesh::DoorLeafGlazed, FVector(-DoorWay * 0.5f + 5.f, GlassY + 6.f, Z0 + 0.5f), 88.f, FVector((DoorWay - 10.f) / DoorLeafWidth, 1.f, (DoorTop - 4.f) / DoorLeafHeight),
				Spec.DoorLook);
			if (Spec.AwningLook != EMapSurface::Count)
			{
				IronveilMapFittings::Awning(Kit, Frame, -Opening * 0.5f - 20.f, Opening * 0.5f + 20.f, -D * 0.5f, -1.f, Z0 + 264.f, 105.f, Spec.AwningLook);
			}
			Kit.Box(Frame, EMapSurface::PaintBlack, FVector(0.f, GlassY - 4.f, Z0 + DoorTop), FVector(DoorWay, 8.f, 6.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			// The meter box on the pier beside the window, and the downpipes down both front corners from the roof.
			Kit.Box(Frame, EMapSurface::TinGrey, FVector(Opening * 0.5f + 40.f, -D * 0.5f - 7.5f, Z0 + 140.f), FVector(30.f, 15.f, 40.f), FQuat::Identity, EMapCollision::None,
				EMapCull::Small);
			const float PipeTop = Spec.Floors * FH + 40.f;
			for (const float SideSign : { -1.f, 1.f })
			{
				// Galvanised grey: render grey disappeared against a white wall (slice review 4, 2026-12-22).
				Kit.Cylinder(EMapSurface::Galvanised, Frame.World(FVector(SideSign * (W * 0.5f - 12.f), -D * 0.5f - 6.f, (PipeTop - 20.f) * 0.5f)), 8.f, PipeTop + 20.f, Frame.Rotation(),
					EMapCollision::None, EMapCull::Prop);
			}
		}
		if (Plans.IsValidIndex(Floor))
		{
			for (const FInnerWall& Inner : Plans[Floor].Walls)
			{
				TArray<FOpening> Openings;
				for (const FVector2D& Opening : Inner.Openings)
				{
					// A doorway head high; a corridor's mouth up to the ceiling.
					const bool bDoorway = Opening.Y <= InnerDoorWidth + 1.0;
					Openings.Add({ static_cast<float>(Opening.X) - Inner.Start, static_cast<float>(Opening.Y), 0.f, bDoorway ? InnerDoorHeight : FH - 20.f, false });
				}
				// Along Y it is built turned (the side frame's X is the building's Y, its Y the building's -X).
				const FMapFrame& In = Inner.bAlongX ? Frame : Side;
				const float At = Inner.bAlongX ? Inner.At : -Inner.At;
				Wall(Kit, In, InteriorAt(Floor), Spec.Trim, Inner.Start, Inner.End - Inner.Start, At, Z0, FH - 20.f, Openings, 1.f, InnerWallThickness);
				for (const float Into : { -1.f, 1.f })
				{
					LineFace(In, Inner.Start, Inner.End, At + Into * InnerWallThickness * 0.5f, Into, Z0, FH - 20.f, Openings, Inner.Start, Papered(InteriorAt(Floor)));
				}
			}
			if (Plans[Floor].Void.bIsValid)
			{
				// A balustrade round the great hall's void, a little back from its edge: the gallery looks down into it.
				const FBox2D Rim = Plans[Floor].Void.ExpandBy(4.f);
				const FVector2D Corners[] = { Rim.Min, FVector2D(Rim.Max.X, Rim.Min.Y), Rim.Max, FVector2D(Rim.Min.X, Rim.Max.Y) };
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					const FVector2D& From = Corners[Corner];
					const FVector2D& To = Corners[(Corner + 1) % 4];
					Railing(Kit, Frame, FVector(From.X, From.Y, Z0), FVector(To.X, To.Y, Z0), RailLook);
				}
			}
		}

		// The stair core on this storey (its flights when it climbs from here).
		const bool bClimb = Floor < StairFloors;
		if (bStairs)
		{
			const EMapSurface CoreLook = InteriorAt(Floor);
			BuildStairCoreStorey(Kit, Frame, Core, Z0, FH, bClimb, CoreLook, Spec.StairLook == EMapSurface::Count ? Spec.FloorLook : Spec.StairLook, RailLook, Floor + 1 < StairFloors);
			if (Floor == 0 && bClimb)
			{
				// Under the second flight a cupboard, closed off from the hall.
				const FVector2D Second = Core.SecondSide();
				Kit.Box(Frame, CoreLook, FVector((Second.X + Second.Y) * 0.5f, Core.FrontY - 8.f, Z0 + (FH - 20.f) * 0.5f), FVector(Second.Y - Second.X, 16.f, FH - 20.f));
			}
			if (!bClimb)
			{
				// The top storey: a railing across the first flight's side of the well, the second flight arriving beside it.
				const FVector2D First = Core.FirstSide();
				Railing(Kit, Frame, FVector(First.X + 2.f, Core.FrontY - 4.f, Z0), FVector(First.Y - 2.f, Core.FrontY - 4.f, Z0), RailLook);
			}
		}

		// Furniture by room against its walls, never in a doorway, under a window or in the way through; halls, corridors
		// and the great hall stay clear, so a fight moves through them. Then loot, in the rooms.
		TArray<FBox2D> Furniture;
		auto TryPlace = [&](TFunctionRef<FFurnitureSpot()> Choose, TFunctionRef<void(const FMapFrame&)> Build)
		{
			for (int32 Attempt = 0; Attempt < 24; ++Attempt)
			{
				const FFurnitureSpot Spot = Choose();
				bool bFree = IsClear(Floor, Spot.Box);
				for (const FBox2D& Piece : Furniture)
				{
					bFree &= !Piece.ExpandBy(30.f).Intersect(Spot.Box);
				}
				if (bFree)
				{
					Build(Frame.Child(Spot.Center, Spot.Yaw));
					Furniture.Add(Spot.Box);
					UE_LOG(LogIronveilContent, Verbose, TEXT("Plan.Piece|%s|%d|%.0f|%.0f|%.0f|%.0f"), *Name, Floor, Spot.Box.Min.X, Spot.Box.Min.Y, Spot.Box.Max.X, Spot.Box.Max.Y);
					return;
				}
			}
		};
		auto SpotIn = [&](const FBox2D& Box, float Margin)
		{
			const float X0 = static_cast<float>(Box.Min.X) + Margin;
			const float X1 = FMath::Max(X0, static_cast<float>(Box.Max.X) - Margin);
			const float Y0 = static_cast<float>(Box.Min.Y) + Margin;
			const float Y1 = FMath::Max(Y0, static_cast<float>(Box.Max.Y) - Margin);
			return FVector(Random.FRandRange(X0, X1), Random.FRandRange(Y0, Y1), Z0);
		};
		// The pieces (IronveilMapBuild's furniture), each in its own frame with its back (local +Y) to its wall.
		auto Table = [&](const FMapFrame& At, float Length, float TableWidth) { FurnitureTable(Kit, At, Length, TableWidth); };
		auto Sofa = [&](const FMapFrame& At) { FurnitureSofa(Kit, At, Fabric); };
		auto Bed = [&](const FMapFrame& At) { FurnitureBed(Kit, At, Fabric); };
		auto Cupboard = [&](const FMapFrame& At, float Length, float Height) { FurnitureCupboard(Kit, At, Length, Height); };
		auto Counter = [&](const FMapFrame& At, float Length) { FurnitureCounter(Kit, At, Length); };
		auto Desk = [&](const FMapFrame& At) { FurnitureDesk(Kit, At); };
		auto CrateStack = [&](const FMapFrame& At) { FurnitureCrates(Kit, At); };
		if (Plans.IsValidIndex(Floor))
		{
			for (const FRoom& Room : Plans[Floor].Rooms)
			{
				const FVector2D RoomMin = Room.Box.Min + FVector2D(InnerWallThickness);
				const FVector2D RoomMax = Room.Box.Max - FVector2D(InnerWallThickness);
				const int32 PiecesBefore = Furniture.Num();
				if (IsCirculation(Room.Kind) || RoomMax.X - RoomMin.X < 240.f || RoomMax.Y - RoomMin.Y < 240.f)
				{
					continue;
				}
				const FBox2D Inner(RoomMin, RoomMax);
				if (Spec.Furnish)
				{
					FRoomSpace Space;
					Space.Frame = Frame;
					// To the linings themselves: the outer walls' stand two centimetres in, a partition is half its thickness off the
					// line between two rooms.
					auto Within = [](double Line, double Outer) { return FMath::Abs(Line - Outer) < 1.0 ? 2.5 : InnerWallThickness * 0.5 + 2.5; };
					Space.Inner = FBox2D(Room.Box.Min + FVector2D(Within(Room.Box.Min.X, InnerMin.X), Within(Room.Box.Min.Y, InnerMin.Y)),
						Room.Box.Max - FVector2D(Within(Room.Box.Max.X, InnerMax.X), Within(Room.Box.Max.Y, InnerMax.Y)));
					Space.FloorZ = Z0;
					Space.Height = FH - 22.f;
					Space.Floor = Floor;
					Space.Core = bStairs ? Core.Footprint() : FBox2D(ForceInit);
					Space.IsClear = [&](const FBox2D& Box) { return IsClear(Floor, Box); };
					Space.Taken = &Furniture;
					if (Spec.Furnish(Kit, Space))
					{
						continue;
					}
				}
				// A big room (16 m2 and over 3.2 m each way) takes a bed and up to two wardrobes against its walls, as
				// cover; a smaller one at most one wardrobe and no bed, so every room keeps its floor to move and fight on.
				const FVector2D InnerSize = RoomMax - RoomMin;
				const bool bBigRoom = RoomArea(Room) >= 16.f && FMath::Min(InnerSize.X, InnerSize.Y) >= 320.f;
				const int32 MaxCupboards = bBigRoom ? 2 : 1;
				auto Against = [&](float SizeX, float SizeY, float Gap) { return AgainstWall(Random, RoomMin, RoomMax, Z0, SizeX, SizeY, Gap); };
				auto Free = [&](float SizeX, float SizeY, float Margin)
				{
					const FVector Where = SpotIn(Inner, Margin);
					return FFurnitureSpot{ Where, 0.f, Footprint2D(Where, SizeX, SizeY) };
				};
				switch (Room.Kind)
				{
				case ERoom::Living:
					TryPlace([&] { return Against(200.f, 95.f, 4.f); }, Sofa);
					TryPlace([&] { return Free(120.f, 70.f, 110.f); }, [&](const FMapFrame& At) { Table(At, 120.f, 70.f); });
					TryPlace([&] { return Against(110.f, 50.f, 3.f); }, [&](const FMapFrame& At) { Cupboard(At, 110.f, 180.f); });
					if (RoomArea(Room) >= 30.f)
					{
						// A second sofa across the room: waist-high cover in the open.
						TryPlace([&] { return Against(200.f, 95.f, 4.f); }, Sofa);
					}
					if (RoomArea(Room) >= 40.f && !Plans[Floor].Rooms.ContainsByPredicate([](const FRoom& Other) { return Other.Kind == ERoom::Kitchen; }))
					{
						// A great room: its kitchen along a wall and its dining table.
						TryPlace([&] { return Against(300.f, 64.f, 2.f); }, [&](const FMapFrame& At) { Counter(At, 300.f); });
						TryPlace([&] { return Free(200.f, 100.f, 150.f); }, [&](const FMapFrame& At) { Table(At, 200.f, 100.f); });
					}
					break;
				case ERoom::Store:
				{
					// Shelving along the walls, about one run for every 35 m2; in a big store crate stacks out on the floor,
					// chest-high cover between them.
					const int32 Shelves = FMath::Clamp(FMath::RoundToInt(RoomArea(Room) / 35.f), MaxCupboards, 5);
					for (int32 Shelf = 0; Shelf < Shelves; ++Shelf)
					{
						TryPlace([&] { return Against(240.f, 50.f, 3.f); }, [&](const FMapFrame& At) { FurnitureShelves(Kit, At, 240.f); });
					}
					for (int32 Stack = 0, Stacks = FMath::Clamp(FMath::FloorToInt((RoomArea(Room) - 40.f) / 30.f), 0, 4); Stack < Stacks; ++Stack)
					{
						TryPlace([&] { return Free(110.f, 110.f, 170.f); }, CrateStack);
					}
					break;
				}
				case ERoom::Dining:
					TryPlace([&] { return Free(200.f, 100.f, 120.f); }, [&](const FMapFrame& At) { Table(At, 200.f, 100.f); });
					TryPlace([&] { return Against(160.f, 50.f, 3.f); }, [&](const FMapFrame& At) { Cupboard(At, 160.f, 90.f); });
					break;
				case ERoom::Kitchen:
					TryPlace([&] { return Against(240.f, 64.f, 2.f); }, [&](const FMapFrame& At) { Counter(At, 240.f); });
					if (RoomArea(Room) >= 30.f)
					{
						// A kitchen this size is the dining room too.
						TryPlace([&] { return Free(200.f, 100.f, 150.f); }, [&](const FMapFrame& At) { Table(At, 200.f, 100.f); });
						TryPlace([&] { return Against(160.f, 50.f, 3.f); }, [&](const FMapFrame& At) { Cupboard(At, 160.f, 90.f); });
					}
					else
					{
						TryPlace([&] { return Free(120.f, 80.f, 110.f); }, [&](const FMapFrame& At) { Table(At, 120.f, 80.f); });
					}
					break;
				case ERoom::Bedroom:
				case ERoom::Guest:
					if (bBigRoom)
					{
						TryPlace([&] { return Against(160.f, 210.f, 2.f); }, Bed);
					}
					// A wardrobe against a wall as cover, a second in a room big enough to want it.
					for (int32 Wardrobe = 0; Wardrobe < (RoomArea(Room) >= 30.f ? MaxCupboards : 1); ++Wardrobe)
					{
						TryPlace([&] { return Against(110.f, 50.f, 3.f); }, [&](const FMapFrame& At) { Cupboard(At, 110.f, 190.f); });
					}
					break;
				case ERoom::Study:
				case ERoom::Office:
				{
					TryPlace([&] { return Against(140.f, 70.f, 4.f); }, Desk);
					TryPlace([&] { return Against(180.f, 50.f, 3.f); }, [&](const FMapFrame& At) { Cupboard(At, 180.f, 190.f); });
					// An office a desk for every 15 m2 or so (up to four); a big study a reading table in the middle.
					const int32 Desks = Room.Kind == ERoom::Office ? FMath::Clamp(FMath::RoundToInt(RoomArea(Room) / 15.f), 2, 4) : 1;
					for (int32 Extra = 1; Extra < Desks; ++Extra)
					{
						TryPlace([&] { return Against(140.f, 70.f, 4.f); }, Desk);
					}
					if (Room.Kind == ERoom::Study && RoomArea(Room) >= 30.f)
					{
						TryPlace([&] { return Free(160.f, 90.f, 150.f); }, [&](const FMapFrame& At) { Table(At, 160.f, 90.f); });
					}
					break;
				}
				case ERoom::Classroom:
					for (int32 Row = 0, Rows = FMath::Clamp(FMath::RoundToInt(RoomArea(Room) / 6.f), 6, 12); Row < Rows; ++Row)
					{
						TryPlace([&] { return Free(120.f, 55.f, 100.f); }, [&](const FMapFrame& At) { Table(At, 120.f, 55.f); });
					}
					TryPlace([&] { return Against(140.f, 70.f, 4.f); }, Desk);
					break;
				case ERoom::Shop:
					for (int32 Shelf = 0; Shelf < MaxCupboards; ++Shelf)
					{
						TryPlace([&] { return Against(220.f, 50.f, 3.f); }, [&](const FMapFrame& At) { Cupboard(At, 220.f, 180.f); });
					}
					TryPlace([&] { return Free(180.f, 60.f, 140.f); }, [&](const FMapFrame& At) { Counter(At, 180.f); });
					break;
				case ERoom::Workshop:
					for (int32 Bench = 0; Bench < 4; ++Bench)
					{
						const float Length = Random.FRandRange(180.f, 260.f);
						TryPlace([&] { return Free(Length, 80.f, 160.f); }, [&](const FMapFrame& At) { Table(At, Length, 80.f); });
					}
					break;
				default:
					break;
				}
				// A home's or an office's big room more cover, one piece for every 25 m2 over 30 (a sideboard against a
				// wall, a sofa, a table out in the floor), so no stretch of it lies open from wall to wall.
				const bool bFurnished = Room.Kind == ERoom::Living || Room.Kind == ERoom::Dining || Room.Kind == ERoom::Kitchen || Room.Kind == ERoom::Bedroom
					|| Room.Kind == ERoom::Guest || Room.Kind == ERoom::Study || Room.Kind == ERoom::Office;
				const int32 ExtraCover = bFurnished ? FMath::Clamp(FMath::FloorToInt((RoomArea(Room) - 30.f) / 25.f), 0, 4) : 0;
				for (int32 Piece = 0; Piece < ExtraCover; ++Piece)
				{
					switch (Piece % 3)
					{
					case 0:
						TryPlace([&] { return Against(160.f, 50.f, 3.f); }, [&](const FMapFrame& At) { Cupboard(At, 160.f, 90.f); });
						break;
					case 1:
						TryPlace([&] { return Free(160.f, 90.f, 150.f); }, [&](const FMapFrame& At) { Table(At, 160.f, 90.f); });
						break;
					default:
						TryPlace([&] { return Against(200.f, 95.f, 4.f); }, Sofa);
						break;
					}
				}
				if (Furniture.Num() == PiecesBefore)
				{
					// A room of doorways and windows with no wall to spare: a low sideboard in the floor kept beside a door (out of
					// its passage), else a table out in the middle of the room.
					bBesideDoorsFree = true;
					TryPlace([&] { return Against(160.f, 50.f, 3.f); }, [&](const FMapFrame& At) { Cupboard(At, 160.f, 90.f); });
					bBesideDoorsFree = false;
					if (Furniture.Num() == PiecesBefore)
					{
						TryPlace([&] { return Free(160.f, 90.f, 150.f); }, [&](const FMapFrame& At) { Table(At, 160.f, 90.f); });
					}
				}
			}
			// Not every room has something in it; loot lies in the open in the rooms, never under furniture or in the way.
			TArray<const FRoom*> LootRooms;
			for (const FRoom& Room : Plans[Floor].Rooms)
			{
				if (!IsCirculation(Room.Kind))
				{
					LootRooms.Add(&Room);
				}
			}
			if (LootRooms.IsEmpty() && !Plans[Floor].Rooms.IsEmpty())
			{
				LootRooms.Add(&Plans[Floor].Rooms[0]);
			}
			for (int32 Spot = 0; Spot < Spec.LootSpotsPerFloor && !LootRooms.IsEmpty(); ++Spot)
			{
				if (Random.FRand() >= 0.6f)
				{
					continue;
				}
				// A room with open floor for it: up to five rooms tried, a dozen spots in each.
				bool bPlaced = false;
				for (int32 Try = 0; Try < 5 && !bPlaced; ++Try)
				{
					const FRoom& Room = *LootRooms[Random.RandRange(0, LootRooms.Num() - 1)];
					for (int32 Attempt = 0; Attempt < 12 && !bPlaced; ++Attempt)
					{
						constexpr float IndoorSpread = 25.f;
						// The whole spread of what lies there (an item up to 25 cm off the spot either way, its ammunition 25 cm
						// beyond it, along the world's axes, so up to 56 cm off) clear of the walls and the furniture.
						const FVector Where = SpotIn(Room.Box, 75.f);
						const FBox2D Box = Footprint2D(Where, 130.f, 130.f);
						bool bFree = IsClear(Floor, Box);
						for (const FBox2D& Piece : Furniture)
						{
							bFree &= !Piece.ExpandBy(20.f).Intersect(Box);
						}
						if (bFree && (!Plans[Floor].Void.bIsValid || !Plans[Floor].Void.ExpandBy(60.f).IsInside(FVector2D(Where))))
						{
							Kit.Loot(Frame.World(Where), Spec.Loot, Random, Spec.LootTheme, IndoorSpread);
							bPlaced = true;
						}
					}
				}
			}
		}

		// A lamp or a fan hanging in the middle of each room from its ceiling (none over a stair or a hall's open void).
		if (Spec.Fittings != FBuildingSpec::EFittings::None && Plans.IsValidIndex(Floor))
		{
			const float Ceiling = Z0 + FH - (bRough ? 20.f : 22.f);
			for (const FRoom& Room : Plans[Floor].Rooms)
			{
				const FVector2D Middle = Room.Box.GetCenter();
				const bool bOverVoid = (Plans[Floor].Void.bIsValid && Plans[Floor].Void.ExpandBy(60.f).IsInside(Middle))
					|| (Plans.IsValidIndex(Floor + 1) && Plans[Floor + 1].Void.bIsValid && Plans[Floor + 1].Void.ExpandBy(60.f).IsInside(Middle));
				// A room furnished by hand has its own lamp (IronveilMapRooms).
				const bool bOwnLamp = Kit.IsMerging() && Spec.Furnish;
				if (bOwnLamp || Room.Box.GetSize().GetMin() < 250.0 || bOverVoid || (bStairs && Core.Footprint().ExpandBy(60.f).IsInside(Middle)))
				{
					continue;
				}
				if (Spec.Fittings == FBuildingSpec::EFittings::Fan)
				{
					Kit.Mesh(EMapMesh::CeilingFan, FTransform(Frame.Rotation(FQuat(FVector::UpVector, Dressing.FRand() * PI)), Frame.World(FVector(Middle, Ceiling))), EMapCollision::None,
						EMapCull::Prop);
				}
				else
				{
					// A short cord and a drum shade, its rim 2.45 m up or higher: over a player's head and the camera.
					Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(FVector(Middle, Ceiling - 8.f)), 1.5f, 16.f, Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
					Kit.Cylinder(EMapSurface::PaintWhite, Frame.World(FVector(Middle, Ceiling - 24.f)), 36.f, 16.f, Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
				}
			}
		}

		// The floor above, the flat roof, or the ceiling under a pitched roof (the roof space is closed off), with the
		// core's well cut out where its flights climb through.
		TArray<FBox2D> Holes;
		if (bClimb)
		{
			// Merged, the slab's edges end inside the well's walls: flush with their faces they showed through them in strips.
			const FVector2D Hidden(Kit.IsMerging() ? 2.0 : 0.0, 0.0);
			Holes.Add(FBox2D(Core.Well().Min - Hidden, Core.Well().Max + Hidden));
		}
		if (Plans.IsValidIndex(Floor + 1) && Plans[Floor + 1].Void.bIsValid)
		{
			Holes.Add(Plans[Floor + 1].Void);
		}
		EMapSurface SlabLook = Spec.UpperFloorLook != EMapSurface::Count && Floor + 1 < Spec.Floors ? Spec.UpperFloorLook : Spec.FloorLook;
		if (Kit.IsMerging() && bFlatRoof && Floor + 1 == Spec.Floors)
		{
			// Out in the rain a roof is asphalt or cement, not the shop's floor tiles.
			SlabLook = EMapSurface::ConcreteDark;
		}
		SlabWithHoles(Kit, Frame, SlabLook, InnerMin, InnerMax, Z0 + FH, Holes, 20.f);
		// A plastered ceiling under it (rough sheds and huts show the boards themselves).
		if (!bRough)
		{
			SlabWithHoles(Kit, Frame, EMapSurface::PlasterWhite, InnerMin, InnerMax, Z0 + FH - 20.f, Holes, 2.f);
		}
		for (const FUpperDoorway& Balcony : Doorways)
		{
			if (!Balcony.bBalcony || Balcony.Floor != Floor)
			{
				continue;
			}
			// Its top level with the floor inside and the wall's top under the door, so a player walks straight out.
			const float Length = Balcony.BalconyLength;
			Kit.Box(Frame, StepLook, FVector(Balcony.X, -D * 0.5f - BalconyDepth * 0.5f, Z0 - 10.f), FVector(Length, BalconyDepth, 20.f));
			const float Front = -D * 0.5f - BalconyDepth + 3.f;
			Railing(Kit, Frame, FVector(Balcony.X - Length * 0.5f + 3.f, Front, Z0), FVector(Balcony.X + Length * 0.5f - 3.f, Front, Z0), EMapSurface::Metal);
			for (const float End : { -1.f, 1.f })
			{
				const float X = Balcony.X + End * (Length * 0.5f - 3.f);
				Railing(Kit, Frame, FVector(X, Front, Z0), FVector(X, -D * 0.5f - 2.f, Z0), EMapSurface::Metal);
			}
		}
	}

	const float Top = Spec.Floors * FH;
	// A band round the building at each floor line (a moulded cornice, or the slab's edge showing): it marks the storeys
	// from far away. The front's stops either side of an upper door, so nothing lies across its threshold.
	UMaterialInterface* TrimMaterial = Kit.Art.Surface(Spec.Trim);
	UMaterialInterface* BandMaterial = Kit.Art.Surface(BandLook);
	for (int32 Floor = 1; Floor < Spec.Floors && Spec.FloorBand != FBuildingSpec::EFloorBand::None; ++Floor)
	{
		const float Z = Floor * FH;
		const bool bCornice = Spec.FloorBand == FBuildingSpec::EFloorBand::Cornice;
		// Along a face from X0 to X1 (local X in Frame, or turned by Turn), its face at FaceY.
		auto Band = [&](float X0, float X1, float FaceY, float Turn)
		{
			if (X1 - X0 <= 1.f)
			{
				return;
			}
			const FMapFrame Along = Frame.Child(FVector::ZeroVector, Turn);
			if (bCornice)
			{
				Kit.Mesh(EMapMesh::Cornice, FTransform(Along.Rotation(), Along.World(FVector((X0 + X1) * 0.5f, FaceY, Z)), FVector((X1 - X0) / 100.f, 1.f, 1.f)), EMapCollision::None,
					EMapCull::Prop, BandMaterial);
			}
			else
			{
				Kit.Finish(Along, BandLook, FVector((X0 + X1) * 0.5f, FaceY - 1.f, Z - 9.f), FVector(X1 - X0, 2.f, 22.f), EMapCull::Building);
			}
		};
		const float Past = bCornice ? 7.f : 2.f;
		float BandStart = -W * 0.5f - Past;
		for (const FUpperDoorway& Doorway : Doorways)
		{
			if (Doorway.Floor == Floor)
			{
				Band(BandStart, Doorway.X - UpperDoorWidth * 0.5f, -D * 0.5f, 0.f);
				BandStart = Doorway.X + UpperDoorWidth * 0.5f;
			}
		}
		Band(BandStart, W * 0.5f + Past, -D * 0.5f, 0.f);
		// The back and the sides, turned so each band's face looks out.
		Band(-W * 0.5f - Past, W * 0.5f + Past, -D * 0.5f, 180.f);
		Band(-D * 0.5f, D * 0.5f, -W * 0.5f, 90.f);
		Band(-D * 0.5f, D * 0.5f, -W * 0.5f, -90.f);
	}
	// The socle round the walls' foot, from the plinth's top, broken at the doors and left off a wall a neighbour stands
	// against; the corners' dressing up from it.
	if (Spec.SocleHeight > 0.f)
	{
		for (int32 Face = 0; Face < 4; ++Face)
		{
			if ((Face == 2 && Spec.bFlushLeft) || (Face == 3 && Spec.bFlushRight))
			{
				continue;
			}
			const FFace& F = Faces[Face];
			const float FaceY = F.WallY + F.Outward * T * 0.5f;
			// The front and back bands run on past the sides' faces, round the corners.
			const float Past = Face < 2 ? 4.f : 0.f;
			auto Band = [&](float A, float B)
			{
				if (B - A > 1.f)
				{
					Kit.Finish(*F.In, Spec.Socle, FVector((A + B) * 0.5f, FaceY + F.Outward * 2.f, (Spec.SocleHeight - FloorFinish) * 0.5f), FVector(B - A, 4.f, Spec.SocleHeight + FloorFinish),
						EMapCull::Building);
				}
			};
			TArray<FOpening> Doors;
			if (Spec.bEnterable)
			{
				Doors = FaceOpenings(0, Face).FilterByPredicate([](const FOpening& O) { return !O.bWindow && O.Bottom < 1.f; });
				Doors.Sort([](const FOpening& A, const FOpening& B) { return A.Center < B.Center; });
			}
			float Cursor = F.OuterMin - Past;
			for (const FOpening& O : Doors)
			{
				Band(Cursor, F.Start + O.Center - O.Width * 0.5f);
				Cursor = F.Start + O.Center + O.Width * 0.5f;
			}
			Band(Cursor, F.OuterMax + Past);
		}
	}
	if (Spec.Corners != FBuildingSpec::ECorners::None)
	{
		// A strip up each free corner, Along wide on the front or back face and AlongSide on the side face, Proud of them.
		auto Corner = [&](float Along, float AlongSide, float Proud, float Z0, float Z1)
		{
			for (const float SX : { -1.f, 1.f })
			{
				if ((SX < 0.f && Spec.bFlushLeft) || (SX > 0.f && Spec.bFlushRight))
				{
					continue;
				}
				for (const float SY : { -1.f, 1.f })
				{
					Kit.Finish(Frame, CornerLook, FVector(SX * (W * 0.5f - Along * 0.5f + Proud * 0.5f), SY * (D * 0.5f + Proud * 0.5f), (Z0 + Z1) * 0.5f), FVector(Along + Proud, Proud, Z1 - Z0),
						EMapCull::Building);
					Kit.Finish(Frame, CornerLook, FVector(SX * (W * 0.5f + Proud * 0.5f), SY * (D * 0.5f - AlongSide * 0.5f), (Z0 + Z1) * 0.5f), FVector(Proud, AlongSide, Z1 - Z0),
						EMapCull::Building);
				}
			}
		};
		const float Base = FMath::Max(Spec.SocleHeight, 0.f);
		switch (Spec.Corners)
		{
		case FBuildingSpec::ECorners::Quoins:
			// Long and short blocks in turn, each face's the other way about, so they bond round the corner.
			for (int32 Block = 0; Base + Block * 48.f + 40.f <= Top; ++Block)
			{
				const bool bLong = Block % 2 == 0;
				Corner(bLong ? 55.f : 35.f, bLong ? 35.f : 55.f, 2.5f, Base + Block * 48.f, Base + Block * 48.f + 40.f);
			}
			break;
		case FBuildingSpec::ECorners::Pilaster:
			Corner(35.f, 35.f, 2.f, Base, Top);
			break;
		case FBuildingSpec::ECorners::Columns:
			Corner(25.f, 25.f, 3.f, -FloorFinish, Top + (bFlatRoof ? 40.f : 0.f));
			break;
		case FBuildingSpec::ECorners::Boards:
			Corner(12.f, 12.f, 2.f, Base, Top);
			break;
		default:
			break;
		}
	}
	TArray<FBox2D> Fixed[4];
	// Air conditioners' outdoor units on the back and side walls, each in the middle of the widest stretch of wall left
	// between the openings (and their shutters) on its floor, and a satellite dish up by the roof.
	if (Spec.bEnterable && (Spec.WallUnits > 0 || Spec.bDish))
	{
		const float Margin = Spec.bShutters ? 90.f : 20.f;
		auto WidestGap = [&](int32 Floor, int32 Face, float& OutMiddle)
		{
			const FFace& F = Faces[Face];
			TArray<FOpening> Openings = FaceOpenings(Floor, Face);
			Openings.Sort([](const FOpening& A, const FOpening& B) { return A.Center < B.Center; });
			float Cursor = F.OuterMin + 60.f;
			float Best = 0.f;
			auto Try = [&](float End)
			{
				if (End - Cursor > Best)
				{
					Best = End - Cursor;
					OutMiddle = (End + Cursor) * 0.5f;
				}
			};
			for (const FOpening& O : Openings)
			{
				Try(F.Start + O.Center - O.Width * 0.5f - Margin);
				Cursor = FMath::Max(Cursor, F.Start + O.Center + O.Width * 0.5f + Margin);
			}
			Try(F.OuterMax - 60.f);
			return Best;
		};
		// On a face's outer side at X, Z up: the part's back to the wall, its front out.
		auto OnWall = [&](int32 Face, EMapMesh Kind, float X, float Z)
		{
			const FFace& F = Faces[Face];
			Kit.Mesh(Kind, FTransform(F.In->Rotation(FQuat(FVector::UpVector, F.Outward < 0.f ? 0.f : PI)), F.In->World(FVector(X, F.WallY + F.Outward * T * 0.5f, Z))), EMapCollision::None,
				EMapCull::Prop);
			Fixed[Face].Add(FBox2D(FVector2D(X - 60.f, Z - 45.f), FVector2D(X + 60.f, Z + 75.f)));
		};
		int32 Units = Spec.WallUnits;
		for (int32 Floor = 0; Floor < Spec.Floors && Units > 0; ++Floor)
		{
			for (const int32 Face : { 1, 2, 3 })
			{
				float Middle = 0.f;
				if (Units > 0 && !(Face == 2 && Spec.bFlushLeft) && !(Face == 3 && Spec.bFlushRight) && WidestGap(Floor, Face, Middle) >= 120.f)
				{
					OnWall(Face, EMapMesh::ACUnit, Middle, Floor * FH + 150.f);
					--Units;
				}
			}
		}
		float Middle = 0.f;
		const int32 DishFace = Spec.bFlushRight ? 2 : 3;
		if (Spec.bDish && WidestGap(Spec.Floors - 1, DishFace, Middle) >= 80.f)
		{
			OnWall(DishFace, EMapMesh::SatelliteDish, Middle, Top - 60.f);
		}
	}
	if (!Spec.bEnterable)
	{
		// A closed block: one body with windows on its faces.
		Kit.Box(Frame, Spec.Wall, FVector(0.f, 0.f, Top * 0.5f), FVector(W, D, Top));
		for (int32 Floor = 0; Floor < Spec.Floors; ++Floor)
		{
			const float Z0 = Floor * FH;
			if (Kit.IsMerging() && Floor == 0 && !Spec.bShopFront && W < 500.f)
			{
				// A small shut building shows its door, not a window: framed, barred and padlocked.
				const float X = Spec.DoorAt >= 0.f ? W * (Spec.DoorAt - 0.5f) : 0.f;
				const float DoorTop = FMath::Min(MapDoorHeight, FH - 40.f);
				constexpr float Leaf = 104.f;
				Hinged(Frame, EMapMesh::DoorPlank, FVector(X - Leaf * 0.5f, -D * 0.5f - 2.4f, 2.f), 0.f, FVector(Leaf / DoorLeafWidth, 1.f, (DoorTop - 4.f) / DoorLeafHeight), Spec.DoorLook);
				for (const float JambSide : { -1.f, 1.f })
				{
					Kit.Box(Frame, Spec.Trim, FVector(X + JambSide * (Leaf * 0.5f + 5.f), -D * 0.5f - 4.f, DoorTop * 0.5f), FVector(10.f, 11.f, DoorTop), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
				}
				Kit.Box(Frame, Spec.Trim, FVector(X, -D * 0.5f - 4.f, DoorTop + 4.f), FVector(Leaf + 24.f, 12.f, 11.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
				Kit.Box(Frame, StepLook, FVector(X, -D * 0.5f - 14.f, -3.f), FVector(Leaf + 26.f, 34.f, 8.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
				Kit.Box(Frame, EMapSurface::RustDark, FVector(X + 22.f, -D * 0.5f - 5.6f, 118.f), FVector(62.f, 1.4f, 4.6f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
				Kit.Box(Frame, EMapSurface::Metal, FVector(X + 46.f, -D * 0.5f - 7.2f, 112.f), FVector(4.6f, 2.2f, 7.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
			else
			{
				FakeWindows(Kit, Frame, Spec.Trim, -W * 0.5f, W, -D * 0.5f, -1.f, Z0, FH);
			}
			FakeWindows(Kit, Frame, Spec.Trim, -W * 0.5f, W, D * 0.5f, 1.f, Z0, FH);
			FakeWindows(Kit, Side, Spec.Trim, -D * 0.5f, D, W * 0.5f, 1.f, Z0, FH);
			FakeWindows(Kit, Side, Spec.Trim, -D * 0.5f, D, -W * 0.5f, -1.f, Z0, FH);
			if (Floor == 0 && Spec.bShopFront)
			{
				Kit.Box(Frame, EMapSurface::TinGrey, FVector(0.f, -D * 0.5f - 4.f, 130.f), FVector(W - 160.f, 8.f, 260.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
		}
	}

	switch (Spec.RoofKind)
	{
	case FBuildingSpec::ERoof::Flat:
	{
		// A parapet round the roof (chest-high cover, low enough to vault): the walls carried on up past the roof under a
		// coping in the trim's look, and a cornice along the roof's line.
		const float Parapet = 80.f;
		Kit.Box(Frame, TopWall, FVector(0.f, -D * 0.5f + T * 0.5f, Top + Parapet * 0.5f), FVector(W, T, Parapet));
		Kit.Box(Frame, TopWall, FVector(0.f, D * 0.5f - T * 0.5f, Top + Parapet * 0.5f), FVector(W, T, Parapet));
		Kit.Box(Frame, TopWall, FVector(-W * 0.5f + T * 0.5f, 0.f, Top + Parapet * 0.5f), FVector(T, D - 2.f * T, Parapet));
		Kit.Box(Frame, TopWall, FVector(W * 0.5f - T * 0.5f, 0.f, Top + Parapet * 0.5f), FVector(T, D - 2.f * T, Parapet));
		if (Kit.IsMerging())
		{
			// A square course like the slab's edge a floor below: rounded, it read as a foam pipe (gate 3, 2026-12-24).
			constexpr float Proud = 7.f;
			constexpr float In = 2.f;
			for (const float Sign : { -1.f, 1.f })
			{
				Kit.Finish(Frame, BandLook, FVector(0.f, Sign * (D * 0.5f + (Proud - In) * 0.5f), Top - 6.f), FVector(W + 2.f * Proud, Proud + In, 22.f), EMapCull::Building);
				Kit.Finish(Frame, BandLook, FVector(Sign * (W * 0.5f + (Proud - In) * 0.5f), 0.f, Top - 6.f), FVector(Proud + In, D - 2.f * In, 22.f), EMapCull::Building);
			}
		}
		else
		{
			CorniceRound(Kit, Frame, Spec.Trim, W, D, Top - 6.f, 1.3f);
		}
		{
			// The coping overhangs both faces; along the back it stops either side of the stair house standing on it.
			constexpr float Over = 5.f;
			auto Coping = [&](float From, float To, float Across, bool bAlongY)
			{
				if (To - From > 1.f)
				{
					const FVector Local = bAlongY ? FVector(Across, (From + To) * 0.5f, Top + Parapet) : FVector((From + To) * 0.5f, Across, Top + Parapet);
					Kit.Mesh(EMapMesh::Coping, FTransform(Frame.Rotation(FQuat(FVector::UpVector, bAlongY ? HALF_PI : 0.f)), Frame.World(Local), FVector((To - From) / 100.f, T / 20.f, 1.f)),
						EMapCollision::None, EMapCull::Prop, TrimMaterial);
				}
			};
			Coping(-W * 0.5f - Over, W * 0.5f + Over, -D * 0.5f + T * 0.5f, false);
			if (Spec.bEnterable && bRoofHut)
			{
				Coping(-W * 0.5f - Over, Core.CenterX - Core.OuterHalf(), D * 0.5f - T * 0.5f, false);
				Coping(Core.CenterX + Core.OuterHalf(), W * 0.5f + Over, D * 0.5f - T * 0.5f, false);
			}
			else
			{
				Coping(-W * 0.5f - Over, W * 0.5f + Over, D * 0.5f - T * 0.5f, false);
			}
			Coping(-D * 0.5f + T + Over, D * 0.5f - T - Over, -W * 0.5f + T * 0.5f, true);
			Coping(-D * 0.5f + T + Over, D * 0.5f - T - Over, W * 0.5f - T * 0.5f, true);
		}
		if (!Spec.bEnterable)
		{
			break;
		}
		// The stair house: the core's walls carried up a storey over its well, a landing inside in front of it, and a
		// door in its front wall where the second flight arrives.
		FBox2D Hut(ForceInit);
		FBox2D DoorStep(ForceInit);
		if (bRoofHut)
		{
			constexpr float HutHeight = 290.f;
			const float HutFront = Core.FrontY - FStairCore::Approach;
			const float MinX = Core.CenterX - Core.OuterHalf();
			const float MaxX = Core.CenterX + Core.OuterHalf();
			Hut = FBox2D(FVector2D(MinX, HutFront - T * 0.5f), FVector2D(MaxX, Core.BackY + T));
			Kit.InsideRoom(Frame, FBox(FVector(Core.CenterX - Core.InnerHalf(), HutFront + FStairCore::SideWall * 0.5f, Top - 3.f), FVector(Core.CenterX + Core.InnerHalf(), Core.BackY, Top + HutHeight)));
			BuildStairCoreStorey(Kit, Frame, Core, Top, HutHeight, false, TopWall, Spec.FloorLook, RailLook);
			for (const float SideSign : { -1.f, 1.f })
			{
				const float X = Core.CenterX + SideSign * (Core.InnerHalf() + FStairCore::SideWall * 0.5f);
				Kit.Box(Frame, TopWall, FVector(X, (HutFront + Core.FrontY) * 0.5f, Top + HutHeight * 0.5f), FVector(FStairCore::SideWall, Core.FrontY - HutFront, HutHeight));
			}
			// A little thicker than the parapet it stands on, so their faces never share a plane and flicker.
			Kit.Box(Frame, TopWall, FVector(Core.CenterX, D * 0.5f - T * 0.5f, Top + HutHeight * 0.5f), FVector(MaxX - MinX, T + 2.f, HutHeight));
			Wall(Kit, Frame, TopWall, Spec.Trim, MinX, MaxX - MinX, HutFront, Top, HutHeight, { { Core.SecondX() - MinX, 160.f, 0.f, MapDoorHeight, false } }, -1.f, FStairCore::SideWall);
			const FVector2D First = Core.FirstSide();
			Railing(Kit, Frame, FVector(First.X + 2.f, Core.FrontY - 4.f, Top), FVector(First.Y - 2.f, Core.FrontY - 4.f, Top), RailLook);
			Kit.Box(Frame, Spec.Roof, FVector(Core.CenterX, (HutFront + Core.BackY) * 0.5f, Top + HutHeight + 10.f), FVector(MaxX - MinX + 50.f, Core.BackY - HutFront + 50.f, 20.f));
			if (Kit.IsMerging())
			{
				// A bare white block over the roofs from every side until it was finished like the house under it.
				IronveilMapFittings::StairHouse(Kit, Frame, FBox2D(FVector2D(MinX, HutFront - FStairCore::SideWall * 0.5f), FVector2D(MaxX, D * 0.5f + 1.f)), Top, HutHeight, Core.SecondX(), 160.f,
					MapDoorHeight, Spec.Corners == FBuildingSpec::ECorners::None ? Spec.Trim : Spec.CornerLook, Spec.DoorLook);
			}
			DoorStep = FBox2D(FVector2D(Core.SecondX() - 100.f, HutFront - 200.f), FVector2D(Core.SecondX() + 100.f, HutFront));
		}
		if (Spec.bRoofTanks)
		{
			for (int32 Tank = 0; Tank < 1 + Random.RandRange(0, 1); ++Tank)
			{
				for (int32 Attempt = 0; Attempt < 10; ++Attempt)
				{
					const FVector Spot(Random.FRandRange(InnerMin.X + 120.f, InnerMax.X - 120.f), Random.FRandRange(InnerMin.Y + 120.f, InnerMax.Y - 120.f), Top);
					const FBox2D Box = Footprint2D(Spot, 160.f, 160.f);
					if ((Hut.bIsValid && Hut.ExpandBy(80.f).Intersect(Box)) || (DoorStep.bIsValid && DoorStep.ExpandBy(40.f).Intersect(Box)))
					{
						continue;
					}
					Kit.Box(Frame, EMapSurface::ConcreteDark, Spot + FVector(0.f, 0.f, 30.f), FVector(150.f, 150.f, 60.f));
					Kit.Mesh(EMapMesh::RoofTank, FTransform(Frame.Rotation(FQuat(FVector::UpVector, Random.FRand() * PI)), Frame.World(Spot + FVector(0.f, 0.f, 60.f)), FVector(1.15f)),
						EMapCollision::Block, EMapCull::Prop);
					break;
				}
			}
		}
		break;
	}
	case FBuildingSpec::ERoof::Gable:
	case FBuildingSpec::ERoof::Gambrel:
	{
		// The ridge runs along the roof frame's X: side to side, or front to back when the gable faces the street.
		const FMapFrame RoofFrame = Spec.bRidgeAlongDepth ? Frame.Child(FVector::ZeroVector, 90.f) : Frame;
		const float Length = Spec.bRidgeAlongDepth ? D : W;
		const float Span = Spec.bRidgeAlongDepth ? W : D;
		const EMapSurface RoofLook = RoofLookAlong(Spec.Roof, RoofFrame);
		float RidgeHeight = 0.f;
		if (Spec.RoofKind == FBuildingSpec::ERoof::Gable)
		{
			// In the roof frame X runs along the building's X (ridge side to side) or its Y (ridge front to back, where the
			// frame's Y is the building's -X): a wall against a neighbour is a gable end in the one, an eave in the other.
			const bool bAlongDepth = Spec.bRidgeAlongDepth;
			PitchedRoof(Kit, RoofFrame, Length, Span, Top, Spec.RoofPitch, RoofLook, TopWall, T, !bAlongDepth && Spec.bFlushLeft, !bAlongDepth && Spec.bFlushRight,
				bAlongDepth && Spec.bFlushRight, bAlongDepth && Spec.bFlushLeft, Spec.Trim, true, Spec.Eave);
			RidgeHeight = Span * 0.5f * FMath::Tan(FMath::DegreesToRadians(Spec.RoofPitch));
			if (Spec.bGableVents)
			{
				// A roof space's vent two fifths up each free gable (slice review 10, 2026-12-22: blank gables): a trim
				// plate, a dark opening and four slats across it, each a little prouder than the last.
				for (const float EndSign : { -1.f, 1.f })
				{
					if (EndSign < 0.f ? (!bAlongDepth && Spec.bFlushLeft) : (!bAlongDepth && Spec.bFlushRight))
					{
						continue;
					}
					const float Face = EndSign * Length * 0.5f;
					const float Middle = Top + RidgeHeight * 0.42f;
					Kit.Box(RoofFrame, Spec.Trim, FVector(Face + EndSign * 1.f, 0.f, Middle), FVector(2.f, 52.f, 38.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
					Kit.Box(RoofFrame, EMapSurface::PaintBlack, FVector(Face + EndSign * 2.f, 0.f, Middle), FVector(1.f, 42.f, 28.f), FQuat::Identity, EMapCollision::None,
						EMapCull::Prop);
					for (int32 Slat = 0; Slat < 4; ++Slat)
					{
						Kit.Box(RoofFrame, Spec.Trim, FVector(Face + EndSign * 3.5f, 0.f, Middle - 10.5f + Slat * 7.f), FVector(4.f, 44.f, 2.5f),
							FQuat(FVector::RightVector, EndSign * FMath::DegreesToRadians(30.f)), EMapCollision::None, EMapCull::Prop);
					}
				}
			}
		}
		else
		{
			// Steep lower slopes over the outer 30% of each half, then the shallow upper roof: the end walls are a
			// rectangle with a triangle at each side (a prism half hidden in the rectangle) and one on top.
			const float Half = Span * 0.5f;
			const float Lower = Half * 0.3f;
			const float LowerRise = Lower * FMath::Tan(FMath::DegreesToRadians(62.f));
			const float UpperRise = (Half - Lower) * FMath::Tan(FMath::DegreesToRadians(Spec.RoofPitch));
			const float LowerLength = Lower / FMath::Cos(FMath::DegreesToRadians(62.f));
			const float UpperLength = (Half - Lower) / FMath::Cos(FMath::DegreesToRadians(Spec.RoofPitch));
			UMaterialInterface* WallMaterial = Kit.Art.Surface(TopWall);
			for (const float SideSign : { -1.f, 1.f })
			{
				RoofPanel(Kit, RoofFrame, RoofLook, FVector(0.f, SideSign * (Half - Lower * 0.5f + 12.f), Top + LowerRise * 0.5f), FVector(Length + 60.f, LowerLength + 30.f, 10.f),
					-SideSign * FMath::DegreesToRadians(62.f));
				RoofPanel(Kit, RoofFrame, RoofLook, FVector(0.f, SideSign * (Half - Lower) * 0.5f, Top + LowerRise + UpperRise * 0.5f + 4.f), FVector(Length + 60.f, UpperLength + 14.f, 10.f),
					-SideSign * FMath::DegreesToRadians(Spec.RoofPitch));
			}
			for (const float EndSign : { -1.f, 1.f })
			{
				const float X = EndSign * (Length * 0.5f - T * 0.5f);
				Kit.Box(RoofFrame, TopWall, FVector(X, 0.f, Top + LowerRise * 0.5f), FVector(T, 2.f * (Half - Lower), LowerRise));
				for (const float SideSign : { -1.f, 1.f })
				{
					Kit.Mesh(EMapMesh::Prism, FTransform(RoofFrame.Rotation(), RoofFrame.World(FVector(X, SideSign * (Half - Lower), Top)), FVector(T / 100.f, 2.f * Lower / 100.f, LowerRise / 100.f)),
						EMapCollision::Block, EMapCull::Building, WallMaterial);
				}
				Kit.Mesh(EMapMesh::Prism, FTransform(RoofFrame.Rotation(), RoofFrame.World(FVector(X, 0.f, Top + LowerRise)), FVector(T / 100.f, 2.f * (Half - Lower) / 100.f, UpperRise / 100.f)),
					EMapCollision::Block, EMapCull::Building, WallMaterial);
			}
			const FRoofCover Cover = CoverOf(Kit, RoofLook);
			if (Cover.IsLaid())
			{
				const float UpperPitch = FMath::DegreesToRadians(Spec.RoofPitch);
				RidgeTiles(Kit, RoofFrame, Cover, -Length * 0.5f - 30.f, Length * 0.5f + 30.f, Top + LowerRise + UpperRise + 4.f + 5.f / FMath::Cos(UpperPitch), UpperPitch);
			}
			else
			{
				Kit.Box(RoofFrame, RoofLook, FVector(0.f, 0.f, Top + LowerRise + UpperRise + 8.f), FVector(Length + 60.f, 26.f, 14.f));
			}
			RidgeHeight = LowerRise + UpperRise;
		}
		// Chimneys at the ends of the ridge, standing a little clear of it, with a capping slab: they rise from the
		// ceiling through the closed roof space, never into a room.
		for (int32 Chimney = 0; Chimney < FMath::Min(Spec.Chimneys, 2); ++Chimney)
		{
			const float X = (Chimney == 0 ? 1.f : -1.f) * (Length * 0.5f - 90.f);
			const float Height = RidgeHeight + 130.f;
			Kit.Box(RoofFrame, EMapSurface::BrickRed, FVector(X, Span * 0.12f, Top + 2.f + Height * 0.5f), FVector(70.f, 70.f, Height));
			Kit.Mesh(EMapMesh::ChimneyTop, FTransform(RoofFrame.Rotation(), RoofFrame.World(FVector(X, Span * 0.12f, Top + 2.f + Height))), EMapCollision::None, EMapCull::Prop);
		}
		break;
	}
	case FBuildingSpec::ERoof::Shed:
	{
		const float Pitch = FMath::DegreesToRadians(9.f);
		const float Overhang = 50.f;
		const float Rise = D * FMath::Tan(Pitch);
		const float PanelLength = (D + 2.f * Overhang) / FMath::Cos(Pitch);
		// Turned the negative way about X, the panel falls toward +Y: high at the front (-Y), low at the back. It
		// stops flush over a side wall that stands against a neighbour.
		const float MinX = -W * 0.5f - (Spec.bFlushLeft ? 0.f : Overhang);
		const float MaxX = W * 0.5f + (Spec.bFlushRight ? 0.f : Overhang);
		RoofPanel(Kit, Frame, Spec.Roof, FVector((MinX + MaxX) * 0.5f, 0.f, Top + Rise * 0.5f + 4.f), FVector(MaxX - MinX, PanelLength, 8.f), -Pitch);
		// The raised front wall fills up to the roof's high edge, and a wedge on each side wall closes the gap under
		// the slope, so no daylight shows between the walls and the roof.
		Kit.Box(Frame, TopWall, FVector(0.f, -D * 0.5f + T * 0.5f, Top + Rise * 0.5f), FVector(W, T, Rise));
		UMaterialInterface* WallMaterial = Kit.Art.Surface(TopWall);
		for (const float SideSign : { -1.f, 1.f })
		{
			Kit.Mesh(EMapMesh::Wedge, FTransform(Frame.Rotation(), Frame.World(FVector(SideSign * (W * 0.5f - T * 0.5f), 0.f, Top)), FVector(T / 100.f, D / 100.f, Rise / 100.f)),
				EMapCollision::Block, EMapCull::Building, WallMaterial);
		}
		break;
	}
	}

	if (Spec.bFittings)
	{
		using IronveilMapFittings::ERole;
		const bool bSteel = Spec.Wall == EMapSurface::CladTeal || Spec.Wall == EMapSurface::CladBlue || Spec.Wall == EMapSurface::CladOlive;
		const float EaveDrop = Spec.RoofKind == FBuildingSpec::ERoof::Gable ? Spec.Eave * FMath::Tan(FMath::DegreesToRadians(Spec.RoofPitch)) + 12.f : 14.f;
		for (int32 Face = 0; Face < 4; ++Face)
		{
			if ((Face == 2 && Spec.bFlushLeft) || (Face == 3 && Spec.bFlushRight))
			{
				continue;
			}
			const FFace& F = Faces[Face];
			const float Corner = Spec.Corners == FBuildingSpec::ECorners::None ? 14.f : 40.f;
			IronveilMapFittings::FFace Wall;
			Wall.In = *F.In;
			Wall.FaceY = F.WallY + F.Outward * T * 0.5f;
			Wall.Outward = F.Outward;
			Wall.Min = F.OuterMin + Corner;
			Wall.Max = F.OuterMax - Corner;
			Wall.Eaves = Top - (Face < 2 || Spec.RoofKind == FBuildingSpec::ERoof::Flat ? EaveDrop : 0.f);
			Wall.Taken = Fixed[Face];
			for (int32 Floor = 0; Spec.bEnterable && Floor < Spec.Floors; ++Floor)
			{
				for (const FOpening& O : FaceOpenings(Floor, Face))
				{
					// An open window's leaves and any shutters lie flat on the wall beside it.
					const float Beside = O.Width * 0.5f + (O.bWindow && (Spec.bShutters || (WindowKind == FBuildingSpec::EWindows::SteelOut && !Glazed(Floor, Face, O))) ? O.Width * 0.5f + 8.f : 24.f);
					const float Over = !O.bWindow && Face == 0 && Spec.bDoorCanopy ? 90.f : 26.f;
					Wall.Taken.Add(FBox2D(FVector2D(F.Start + O.Center - FMath::Max(Beside, Over > 50.f ? 125.f : 0.f), Floor * FH + O.Bottom - 26.f),
						FVector2D(F.Start + O.Center + FMath::Max(Beside, Over > 50.f ? 125.f : 0.f), Floor * FH + O.Top + Over)));
				}
			}
			if (Face == 0)
			{
				if (Spec.bDoorLamp)
				{
					Wall.Taken.Add(FBox2D(FVector2D(DoorX - 150.f, 170.f), FVector2D(DoorX + 150.f, 250.f)));
				}
				for (const FVector2f& Blank : Spec.FrontBlanks)
				{
					Wall.Taken.Add(FBox2D(FVector2D(Blank.X - Blank.Y * 0.5f - 10.f, -100.f), FVector2D(Blank.X + Blank.Y * 0.5f + 10.f, FH)));
				}
			}
			if (Face < 2 && Spec.RoofKind == FBuildingSpec::ERoof::Gable)
			{
				// The downpipe beside each eaves wall's corner (PitchedRoof).
				const float PipeX = F.Outward * (W * 0.5f - 18.f);
				Wall.Taken.Add(FBox2D(FVector2D(PipeX - 12.f, -200.f), FVector2D(PipeX + 12.f, FH)));
			}
			const bool bBack = Face == 1;
			ERole Role = Face == 0 ? ERole::HouseFront : (bBack ? ERole::HouseBack : ERole::HouseEnd);
			if (!Spec.bEnterable)
			{
				Role = ERole::ShedSide;
			}
			else if (bSteel)
			{
				Role = Face == 0 ? ERole::BarnFront : (bBack ? ERole::BarnBack : ERole::BarnEnd);
			}
			else if (Spec.bShopFront)
			{
				Role = bBack ? ERole::ShopBack : ERole::ShopEnd;
			}
			if (!(Face == 0 && (Spec.bShopFront || !Spec.bEnterable)))
			{
				IronveilMapFittings::Dress(Kit, Wall, Role);
			}
		}
	}
}

EMapSurface IronveilMapBuild::RoofLookAlong(EMapSurface Roof, const FMapFrame& Frame)
{
	const FVector RidgeAxis = Frame.Rotation().RotateVector(FVector::ForwardVector);
	if (FMath::Abs(RidgeAxis.Y) <= FMath::Abs(RidgeAxis.X))
	{
		return Roof;
	}
	switch (Roof)
	{
	case EMapSurface::RoofTile: return EMapSurface::RoofTileTurned;
	case EMapSurface::RoofSlate: return EMapSurface::RoofSlateTurned;
	default: return Roof;
	}
}

void IronveilMapBuild::SandbagStack(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& Local, float LocalYaw, int32 Rows)
{
	for (int32 Row = 0; Row < Rows; ++Row)
	{
		// Each row turned end for end from the one under it, as bags are laid, and a few degrees off true.
		const float Yaw = LocalYaw + (Row % 2 ? 180.f : 0.f) + (Row - 1) * 2.5f;
		Kit.Mesh(EMapMesh::Sandbag, FTransform(Frame.Rotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw))), Frame.World(Local + FVector(0.f, 0.f, 15.f + Row * 30.f))),
			EMapCollision::Block, EMapCull::Prop);
	}
}

void IronveilMapBuild::SandbagWall(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& From, const FVector& To, int32 Rows)
{
	const FVector Along = To - From;
	const float Length = static_cast<float>(Along.Size2D());
	if (Length < 1.f)
	{
		return;
	}
	const int32 Bags = FMath::Max(1, FMath::RoundToInt(Length / 100.f));
	const float Bag = Length / Bags;
	const FQuat Turn(FVector::UpVector, FMath::Atan2(static_cast<float>(Along.Y), static_cast<float>(Along.X)));
	const FVector Dir = Along / Length;
	for (int32 Row = 0; Row < Rows; ++Row)
	{
		// Every other row half a bag along, as bags are laid; its ends trimmed to the wall's.
		const float Offset = Row % 2 ? Bag * 0.5f : 0.f;
		for (int32 Index = 0; Index <= Bags; ++Index)
		{
			const float A = FMath::Clamp(Index * Bag - Offset, 0.f, Length);
			const float B = FMath::Clamp((Index + 1) * Bag - Offset, 0.f, Length);
			if (B - A < 20.f)
			{
				continue;
			}
			// Bags turned end for end now and then, a degree or two off the line; their rounded ends just meet.
			const bool bFlip = ((Index * 7 + Row * 3) % 5) < 2;
			const float Skew = static_cast<float>(((Index * 13 + Row * 5) % 7) - 3) * 0.7f;
			const FQuat Laid = Turn * FQuat(FVector::UpVector, FMath::DegreesToRadians((bFlip ? 180.f : 0.f) + Skew));
			Kit.Mesh(EMapMesh::Sandbag, FTransform(Frame.Rotation(Laid), Frame.World(From + Dir * ((A + B) * 0.5f) + FVector(0.f, 0.f, 15.f + Row * 30.f)),
				FVector((B - A + 2.f) / 100.f, 1.f, 1.f)), EMapCollision::Block, EMapCull::Prop);
		}
	}
}

void IronveilMapBuild::SandbagArc(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& Local, float Radius, int32 Bags, float FacingYaw)
{
	for (int32 Bag = 0; Bag < Bags; ++Bag)
	{
		const float Angle = FacingYaw - 70.f + 140.f * Bag / FMath::Max(Bags - 1, 1);
		const float Radians = FMath::DegreesToRadians(Angle);
		const FVector Spot = Local + FVector(FMath::Cos(Radians), FMath::Sin(Radians), 0.f) * Radius;
		// Each stack on the ground where it stands, sunk a little so none shows daylight under it on a slope.
		const FVector Ground = Kit.Geography.GroundAt(FIronveilMapGeography::FromWorld2D(FVector2D(Frame.World(Spot))), -4.f);
		SandbagStack(Kit, FMapFrame(Ground, Frame.Rotation().Rotator().Yaw), FVector::ZeroVector, Angle + 90.f);
	}
}

void IronveilMapBuild::FlagPole(FIronveilMapKit& Kit, const FMapFrame& At, float Height, EMapSurface FlagLook)
{
	Kit.Box(At, EMapSurface::Metal, FVector(0.f, 0.f, Height * 0.5f), FVector(12.f, 12.f, Height), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	Kit.Box(At, EMapSurface::Metal, FVector(0.f, 0.f, Height + 6.f), FVector(20.f, 20.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
	Kit.Box(At, FlagLook, FVector(0.f, -66.f, Height - 70.f), FVector(4.f, 120.f, 76.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
}

bool IronveilMapBuild::Haystack(FIronveilMapKit& Kit, const FVector& Ground, float Size)
{
	if (!Kit.Allow(TEXT("Haystack")))
	{
		return false;
	}
	// The modelled stack is 3 m across at scale 1. Turned by where it stands, so its lumps never face the same way twice;
	// drawn as far as buildings are, as it stands out over the open fields.
	const float Yaw = static_cast<float>(FMath::Frac(Ground.X * 0.000137 + Ground.Y * 0.000071) * 360.0);
	Kit.Mesh(EMapMesh::StrawStack, FTransform(FRotator(0.f, Yaw, 0.f), Ground, FVector(Size / 300.f)), EMapCollision::Block, EMapCull::Building);
	return true;
}

void IronveilMapBuild::TubeWell(FIronveilMapKit& Kit, const FVector& Ground)
{
	if (!Kit.Allow(TEXT("Tube well")))
	{
		return;
	}
	// The modelled pump on its apron, the apron's top 8 cm over the ground, turned by where it stands.
	const float Yaw = static_cast<float>(FMath::Frac(Ground.X * 0.00031 + Ground.Y * 0.00017) * 360.0);
	Kit.Mesh(EMapMesh::HandPump, FTransform(FRotator(0.f, Yaw, 0.f), Ground + FVector(0.f, 0.f, 8.f)), EMapCollision::None, EMapCull::Small);
}

namespace IronveilMapKitDetail
{
	/** A piece of modelled furniture at Local in At's frame, turned LocalYaw more and stretched by Scale; Cover replaces its first section's surface. */
	void PlaceFurniture(FIronveilMapKit& Kit, const FMapFrame& At, EMapMesh Kind, const FVector& Local, const FVector& Scale, UMaterialInterface* Cover = nullptr,
		float LocalYaw = 0.f)
	{
		Kit.Mesh(Kind, FTransform(At.Rotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(LocalYaw))), At.World(Local), Scale), EMapCollision::Block, EMapCull::Prop, Cover);
	}

	/** The surface to cover a piece in Fabric: none when it is the cover the piece is modelled in, so they draw together. */
	UMaterialInterface* CoverIn(FIronveilMapKit& Kit, EMapSurface Fabric)
	{
		return Fabric == EMapSurface::CanvasBlue ? nullptr : Kit.Art.Surface(Fabric);
	}
}

void IronveilMapBuild::FurnitureTable(FIronveilMapKit& Kit, const FMapFrame& At, float Length, float Width)
{
	// The dining table's design from 1.4 m long, the small table's below that; either stretched to the size asked for.
	using namespace IronveilMapKitDetail;
	if (Length >= 140.f)
	{
		PlaceFurniture(Kit, At, EMapMesh::DiningTable, FVector::ZeroVector, FVector(Length / 160.f, Width / 90.f, 1.f));
	}
	else
	{
		PlaceFurniture(Kit, At, EMapMesh::SmallTable, FVector::ZeroVector, FVector(Length / 120.f, Width / 70.f, 1.f));
	}
}

void IronveilMapBuild::FurnitureSofa(FIronveilMapKit& Kit, const FMapFrame& At, EMapSurface Fabric)
{
	using namespace IronveilMapKitDetail;
	PlaceFurniture(Kit, At, EMapMesh::Sofa, FVector::ZeroVector, FVector::OneVector, CoverIn(Kit, Fabric));
}

void IronveilMapBuild::FurnitureBed(FIronveilMapKit& Kit, const FMapFrame& At, EMapSurface Fabric)
{
	// Its headboard is 2 cm deeper than the space it is given: drawn forward off the wall by that.
	using namespace IronveilMapKitDetail;
	PlaceFurniture(Kit, At, EMapMesh::Bed, FVector(0.f, -2.f, 0.f), FVector::OneVector, CoverIn(Kit, Fabric));
}

void IronveilMapBuild::FurnitureCupboard(FIronveilMapKit& Kit, const FMapFrame& At, float Length, float Height)
{
	// Low, a sideboard; tall, wardrobes side by side, as many as the length takes at about their own width, each stretched
	// a little to fill it.
	using namespace IronveilMapKitDetail;
	if (Height < 150.f)
	{
		PlaceFurniture(Kit, At, EMapMesh::Sideboard, FVector::ZeroVector, FVector(Length / 165.f, 1.f, Height / 90.f));
		return;
	}
	const int32 Count = FMath::Max(1, FMath::RoundToInt(Length / 115.f));
	const float Width = Length / Count;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		PlaceFurniture(Kit, At, EMapMesh::Wardrobe, FVector(-Length * 0.5f + Width * (Index + 0.5f), 0.f, 0.f), FVector(Width / 115.f, 1.f, Height / 192.f));
	}
}

void IronveilMapBuild::FurnitureShelves(FIronveilMapKit& Kit, const FMapFrame& At, float Length)
{
	using namespace IronveilMapKitDetail;
	const int32 Count = FMath::Max(1, FMath::RoundToInt(Length / 120.f));
	const float Width = Length / Count;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		PlaceFurniture(Kit, At, EMapMesh::ShelfUnit, FVector(-Length * 0.5f + Width * (Index + 0.5f), 0.f, 0.f), FVector(Width / 120.f, 1.f, 1.f));
	}
}

void IronveilMapBuild::FurnitureCounter(FIronveilMapKit& Kit, const FMapFrame& At, float Length)
{
	// Base cabinets about 60 cm wide in a run, a bank of drawers first and every third after, one worktop over them all.
	using namespace IronveilMapKitDetail;
	const int32 Count = FMath::Max(1, FMath::RoundToInt(Length / 60.f));
	const float Width = Length / Count;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		PlaceFurniture(Kit, At, Index % 3 == 0 ? EMapMesh::CounterDrawers : EMapMesh::CounterDoors, FVector(-Length * 0.5f + Width * (Index + 0.5f), 0.f, 0.f),
			FVector(Width / 60.f, 1.f, 1.f));
	}
	PlaceFurniture(Kit, At, EMapMesh::CounterTop, FVector::ZeroVector, FVector((Length + 4.f) / 100.f, 1.f, 1.f));
}

void IronveilMapBuild::FurnitureDesk(FIronveilMapKit& Kit, const FMapFrame& At)
{
	using namespace IronveilMapKitDetail;
	PlaceFurniture(Kit, At, EMapMesh::Desk, FVector::ZeroVector, FVector::OneVector);
}

void IronveilMapBuild::FurnitureCrates(FIronveilMapKit& Kit, const FMapFrame& At)
{
	// Two crates side by side and one across them on top, each set down a little askew (by where the stack stands).
	using namespace IronveilMapKitDetail;
	const FVector Where = At.World(FVector::ZeroVector);
	const float Skew = static_cast<float>(FMath::Frac(Where.X * 0.0137 + Where.Y * 0.0071) * 6.0 - 3.0);
	PlaceFurniture(Kit, At, EMapMesh::Crate, FVector(0.f, -28.5f, 0.f), FVector::OneVector, nullptr, Skew);
	PlaceFurniture(Kit, At, EMapMesh::Crate, FVector(1.5f, 28.5f, 0.f), FVector::OneVector, nullptr, -Skew * 0.7f);
	PlaceFurniture(Kit, At, EMapMesh::Crate, FVector(-2.f, 0.f, 55.f), FVector::OneVector, nullptr, 90.f + Skew * 1.5f);
}

void IronveilMapBuild::RoofPanel(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, const FVector& LocalCenter, const FVector& Size, float Angle, EMapCollision Collision,
	EMapCull Cull)
{
	using namespace IronveilMapKitDetail;
	const FQuat Pitch(FVector::ForwardVector, Angle);
	const FRoofCover Cover = CoverOf(Kit, Look);
	if (!Cover.IsLaid())
	{
		Kit.Box(Frame, Look, LocalCenter, Size, Pitch, Collision, Cull);
		return;
	}
	// The deck the courses are laid on: sawn boards seen from under the eaves; under tin, the sheets' own undersides.
	Kit.Box(Frame, Cover.bTin ? Look : EMapSurface::WoodDark, LocalCenter, Size, Pitch, Collision, Cull);
	// In the courses' own frame +Y runs down the slope (to the panel's +Y when it is turned the negative way about X)
	// and +Z off the deck's top.
	const FQuat Down = Angle <= 0.f ? Pitch : Pitch * FQuat(FVector::UpVector, PI);
	// The lowest course's lip stands past the deck's low edge, and every course's ends past the deck's ends, as tiles
	// overhang the barge boards and fascias they are laid over.
	constexpr float LipPast = 6.f;
	constexpr float EndsPast = 3.f;
	const float Run = Size.Y + LipPast;
	const int32 Courses = FMath::Max(1, FMath::CeilToInt(Run / Cover.Gauge));
	const EMapCull CourseCull = Size.X > 2500.f && Cull == EMapCull::Building ? EMapCull::Never : Cull;
	if (Cover.bTin)
	{
		// Sheets in rows of equal length down the roof, each row's lower end riding over the next one's top, sheets
		// side by side across it (stretched a little to fill it), lifted off the deck so their troughs never touch it.
		const float RowLength = Run / Courses;
		const float Across = Size.X + 2.f * EndsPast;
		const int32 Columns = FMath::Max(1, FMath::RoundToInt(Across / IronveilMapProps::TinSheetWidth));
		const float Width = Across / Columns;
		for (int32 Row = 0; Row < Courses; ++Row)
		{
			const float LipY = Size.Y * 0.5f + LipPast - Row * RowLength;
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const FVector Local = LocalCenter + Down.RotateVector(FVector(-Across * 0.5f + (Column + 0.5f) * Width, LipY - RowLength, Size.Z * 0.5f + 0.3f));
				Kit.Mesh(Cover.Course, FTransform(Frame.Rotation(Down), Frame.World(Local), FVector(Width / IronveilMapProps::TinSheetWidth, RowLength / 100.f, 1.f)),
					EMapCollision::None, CourseCull, Cover.Material);
			}
		}
		return;
	}
	for (int32 Course = 0; Course < Courses; ++Course)
	{
		// Up from the lowest lip: this course's lip and its upper edge, the top one cut short at the deck's high edge.
		const float LipY = Size.Y * 0.5f + LipPast - Course * Cover.Gauge;
		const float CourseLength = FMath::Min(Cover.Gauge, Run - Course * Cover.Gauge);
		const FVector Local = LocalCenter + Down.RotateVector(FVector(0.f, LipY - CourseLength, Size.Z * 0.5f));
		Kit.Mesh(Cover.Course, FTransform(Frame.Rotation(Down), Frame.World(Local), FVector((Size.X + 2.f * EndsPast) / 100.f, CourseLength / Cover.Gauge, 1.f)), EMapCollision::None,
			CourseCull);
	}
}

void IronveilMapBuild::PitchedRoof(FIronveilMapKit& Kit, const FMapFrame& Frame, float Length, float Span, float Top, float PitchDegrees, EMapSurface RoofLook, EMapSurface WallLook, float WallThicknessCm,
	bool bFlushMinX, bool bFlushMaxX, bool bFlushMinY, bool bFlushMaxY, EMapSurface TrimLook, bool bGutters, float Overhang)
{
	using namespace IronveilMapKitDetail;
	constexpr float PanelThickness = 12.f;
	const float Pitch = FMath::DegreesToRadians(PitchDegrees);
	const float Rise = Span * 0.5f * FMath::Tan(Pitch);
	const FRoofCover Cover = CoverOf(Kit, RoofLook);
	// Along the ridge the roof overhangs both gable ends, but stops flush where a neighbour stands against one.
	// A finished building's verges stand close over its gables; its eaves reach out to throw the rain clear.
	const bool bFinished = Kit.IsMerging();
	const float Verge = bFinished ? FMath::Min(Overhang, 12.f) : Overhang;
	const float MinX = -Length * 0.5f - (bFlushMinX ? 0.f : Verge);
	const float MaxX = Length * 0.5f + (bFlushMaxX ? 0.f : Verge);
	// Where each pitch's deck top meets the ridge line over the middle.
	const float RidgeTop = Top + Rise + PanelThickness * 0.5f + PanelThickness * 0.5f / FMath::Cos(Pitch);
	for (const float SideSign : { -1.f, 1.f })
	{
		// Each slope's top edge meets the ridge over the middle; the eaves hang Overhang past the wall (or end over
		// the wall's face where it stands against a neighbour).
		const bool bFlush = SideSign < 0.f ? bFlushMinY : bFlushMaxY;
		const float Half = Span * 0.5f + (bFlush ? 0.f : Overhang);
		const float PanelLength = Half / FMath::Cos(Pitch);
		const FVector Center((MinX + MaxX) * 0.5f, SideSign * Half * 0.5f, Top + Rise - Half * 0.5f * FMath::Tan(Pitch) + PanelThickness * 0.5f);
		RoofPanel(Kit, Frame, RoofLook, Center, FVector(MaxX - MinX, PanelLength + 6.f, PanelThickness), -SideSign * Pitch);
		if (!Cover.IsLaid())
		{
			continue;
		}
		// The deck's top at its eave, out from the ridge line and down it.
		const float EaveOut = Half + PanelThickness * 0.5f * FMath::Sin(Pitch) + 3.f * FMath::Cos(Pitch);
		const float EaveTop = RidgeTop - EaveOut * FMath::Tan(Pitch);
		// Barge boards under the courses' ends along each verge that stands free, eave to ridge.
		const float SlopeLength = EaveOut / FMath::Cos(Pitch);
		const FVector Normal(0.f, SideSign * FMath::Sin(Pitch), FMath::Cos(Pitch));
		for (const float EndSign : { -1.f, 1.f })
		{
			if (EndSign < 0.f ? bFlushMinX : bFlushMaxX)
			{
				continue;
			}
			// A centimetre proud of the deck's end, so the two never share a plane (which flickers in a merged building).
			const FVector OnDeck((EndSign < 0.f ? MinX : MaxX) - EndSign * 1.f, SideSign * EaveOut * 0.5f, (RidgeTop + EaveTop) * 0.5f);
			const FQuat Along(FVector::ForwardVector, -SideSign * Pitch);
			if (bFinished)
			{
				// Two boards, the upper standing out over the lower, as a verge is built up.
				Kit.Box(Frame, TrimLook, OnDeck - Normal * 10.f, FVector(3.f, SlopeLength, 18.f), Along, EMapCollision::None, EMapCull::Prop);
				Kit.Box(Frame, TrimLook, OnDeck + FVector(EndSign * 2.f, 0.f, 0.f) - Normal * 3.f, FVector(3.f, SlopeLength + 1.f, 6.f), Along, EMapCollision::None, EMapCull::Prop);
			}
			else
			{
				Kit.Box(Frame, TrimLook, OnDeck - Normal * 12.f, FVector(4.f, SlopeLength, 24.f), Along, EMapCollision::None, EMapCull::Prop);
			}
		}
		if (bFlush)
		{
			continue;
		}
		// A fascia along the eave, the gutter hung under the courses' lips in front of it, and a downpipe from one end
		// of it down the wall: white under clay tiles, black under slates.
		const float MidX = (MinX + MaxX) * 0.5f;
		Kit.Box(Frame, TrimLook, FVector(MidX, SideSign * (EaveOut + 1.5f), EaveTop - (bFinished ? 8.f : 10.f)), FVector(MaxX - MinX, 3.f, bFinished ? 17.f : 22.f), FQuat::Identity,
			EMapCollision::None, EMapCull::Prop);
		if (bFinished)
		{
			// The rafters' ends under the boards, wall to fascia, every 60 cm, and the wall plate they sit on.
			const float Reach = (EaveOut - Span * 0.5f) / FMath::Cos(Pitch);
			const float RafterOut = (EaveOut + Span * 0.5f) * 0.5f;
			const int32 Rafters = FMath::Max(2, FMath::RoundToInt((MaxX - MinX - 20.f) / 60.f));
			for (int32 Rafter = 0; Rafter <= Rafters; ++Rafter)
			{
				const FVector OnDeck(FMath::Lerp(MinX + 10.f, MaxX - 10.f, static_cast<float>(Rafter) / Rafters), SideSign * RafterOut, RidgeTop - RafterOut * FMath::Tan(Pitch));
				Kit.Box(Frame, Cover.bTin ? EMapSurface::WoodDark : TrimLook, OnDeck - Normal * (PanelThickness + 5.f), FVector(5.f, Reach + 6.f, 10.f), FQuat(FVector::ForwardVector, -SideSign * Pitch),
					EMapCollision::None, EMapCull::Prop);
			}
		}
		if (!bGutters)
		{
			continue;
		}
		// Galvanised under tin (2026-12-22 slice review: tin roofs had no gutters at all).
		const EMapSurface PipeLook = Cover.bSlate ? EMapSurface::PaintBlack : (Cover.bTin ? EMapSurface::Galvanised : EMapSurface::PaintWhite);
		const float GutterY = SideSign * (EaveOut + 3.f + 6.5f);
		const float GutterTop = EaveTop - 4.f;
		Kit.Mesh(EMapMesh::Gutter, FTransform(Frame.Rotation(FQuat(FVector::UpVector, SideSign < 0.f ? PI : 0.f)), Frame.World(FVector(MidX, GutterY, GutterTop)),
			FVector((MaxX - MinX - 10.f) / 100.f, 1.f, 1.f)), EMapCollision::None, EMapCull::Prop, Cover.bSlate || Cover.bTin ? Kit.Art.Surface(PipeLook) : nullptr);
		// Each side's downpipe at the other end from the opposite side's, beside the corner.
		const float PipeX = SideSign * (Length * 0.5f - 18.f);
		const float WallY = SideSign * (Span * 0.5f + 6.f);
		const float NeckTop = GutterTop - 10.f;
		const float NeckBottom = NeckTop - 30.f;
		auto Pipe = [&](const FVector& From, const FVector& To)
		{
			const FVector Along = To - From;
			Kit.Cylinder(PipeLook, Frame.World((From + To) * 0.5f), 7.f, Along.Size(), Frame.Rotation(FQuat::FindBetweenNormals(FVector::UpVector, Along.GetSafeNormal())),
				EMapCollision::None, EMapCull::Prop);
		};
		Pipe(FVector(PipeX, GutterY, GutterTop - 4.f), FVector(PipeX, GutterY, NeckTop));
		Pipe(FVector(PipeX, GutterY, NeckTop), FVector(PipeX, WallY, NeckBottom));
		Pipe(FVector(PipeX, WallY, NeckBottom), FVector(PipeX, WallY, -20.f));
		if (bFinished)
		{
			// The gutter's brackets off the fascia, the pipe's collars and the clips that hold it to the wall.
			const int32 Brackets = FMath::Max(2, FMath::RoundToInt((MaxX - MinX) / 95.f));
			for (int32 Bracket = 0; Bracket <= Brackets; ++Bracket)
			{
				const float X = FMath::Lerp(MinX + 12.f, MaxX - 12.f, static_cast<float>(Bracket) / Brackets);
				Kit.Box(Frame, PipeLook, FVector(X, GutterY, GutterTop - 7.f), FVector(2.6f, 13.f, 1.2f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
				Kit.Box(Frame, PipeLook, FVector(X, GutterY + SideSign * 6.9f, GutterTop - 3.f), FVector(2.6f, 1.2f, 8.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
			for (float Z = 18.f; Z < NeckBottom; Z += 110.f)
			{
				Kit.Cylinder(PipeLook, Frame.World(FVector(PipeX, WallY, Z)), 9.f, 6.f, Frame.Rotation(), EMapCollision::None, EMapCull::Prop);
				Kit.Box(Frame, PipeLook, FVector(PipeX, SideSign * (Span * 0.5f + 2.f), Z), FVector(14.f, 4.f, 3.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
		}
	}
	if (Cover.IsLaid())
	{
		RidgeTiles(Kit, Frame, Cover, MinX, MaxX, RidgeTop, Pitch);
	}
	else
	{
		Kit.Box(Frame, RoofLook, FVector((MinX + MaxX) * 0.5f, 0.f, Top + Rise + PanelThickness), FVector(MaxX - MinX, 26.f, 16.f));
	}
	// The gable ends: solid triangles as thick as the wall, in the wall's own look.
	UMaterialInterface* WallMaterial = Kit.Art.Surface(WallLook);
	for (const float EndSign : { -1.f, 1.f })
	{
		const FVector Base = Frame.World(FVector(EndSign * (Length * 0.5f - WallThicknessCm * 0.5f), 0.f, Top));
		Kit.Mesh(EMapMesh::Prism, FTransform(Frame.Rotation(), Base, FVector(WallThicknessCm / 100.f, Span / 100.f, Rise / 100.f)), EMapCollision::Block, EMapCull::Building, WallMaterial);
	}
}

float IronveilMapBuild::OpenShed(FIronveilMapKit& Kit, const FVector2D& CenterMetres, float Yaw, float Width, float Depth, float Height, EMapSurface Roof, EMapSurface Posts,
	EShedUse Use, int32 Seed)
{
	using namespace IronveilMapKitDetail;
	FRandomStream Random(Seed);
	float Lowest = 0.f;
	const float Highest = GroundUnder(Kit, CenterMetres, Yaw, Width + 40.f, Depth + 40.f, Lowest);
	const FVector2D World = FIronveilMapGeography::ToWorld2D(CenterMetres);
	const FMapFrame Frame(FVector(World.X, World.Y, Highest + 12.f), Yaw);
	const bool bTimber = Posts == EMapSurface::Wood || Posts == EMapSurface::WoodDark || Posts == EMapSurface::Bamboo;
	const EMapSurface FloorLook = Use == EShedUse::Shelter || !bTimber ? EMapSurface::Concrete : EMapSurface::Earth;
	// The raised floor, down into the ground where it falls away.
	const float Plinth = 12.f + (Highest - Lowest) + 30.f;
	Kit.Box(Frame, FloorLook, FVector(0.f, 0.f, -Plinth * 0.5f), FVector(Width + 40.f, Depth + 40.f, Plinth), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	// The roof falls from the front to the back: the front posts stand taller.
	const float Pitch = FMath::DegreesToRadians(10.f);
	const float Rise = Depth * FMath::Tan(Pitch);
	const float FrontTop = Height + Rise;
	const int32 Bays = FMath::Max(1, FMath::RoundToInt(Width / 320.f));
	const float PostSize = bTimber ? 14.f : 10.f;
	for (int32 Post = 0; Post <= Bays; ++Post)
	{
		const float X = -Width * 0.5f + Width * Post / Bays;
		for (const float Side : { -1.f, 1.f })
		{
			const float Top = Side < 0.f ? FrontTop : Height;
			const float Y = Side * Depth * 0.5f;
			Kit.Box(Frame, Posts, FVector(X, Y, Top * 0.5f), FVector(PostSize, PostSize, Top), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			// Knee braces from the post up to the plate, along it, either side of an inner post.
			for (const float Dir : { -1.f, 1.f })
			{
				if ((Post == 0 && Dir < 0.f) || (Post == Bays && Dir > 0.f))
				{
					continue;
				}
				Beam(Kit, Frame, Posts, FVector(X, Y, Top - 75.f), FVector(X + Dir * 60.f, Y, Top - 12.f), 7.f, 7.f, EMapCollision::None, EMapCull::Small);
			}
		}
	}
	// Wall plates along the front and back, rafters across under the sheet.
	for (const float Side : { -1.f, 1.f })
	{
		const float Top = Side < 0.f ? FrontTop : Height;
		Kit.Box(Frame, Posts, FVector(0.f, Side * Depth * 0.5f, Top + 9.f), FVector(Width + 30.f, PostSize + 2.f, 18.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	}
	const int32 Rafters = FMath::Max(2, FMath::RoundToInt(Width / 110.f));
	for (int32 Rafter = 0; Rafter <= Rafters; ++Rafter)
	{
		const float X = -Width * 0.5f + Width * Rafter / Rafters;
		Beam(Kit, Frame, Posts, FVector(X, -Depth * 0.5f - 30.f, FrontTop + 18.f + 30.f * FMath::Tan(Pitch)), FVector(X, Depth * 0.5f + 30.f, Height + 18.f - 30.f * FMath::Tan(Pitch)),
			7.f, 12.f, EMapCollision::None, EMapCull::Small);
	}
	// The sheet: turned the negative way about X it falls toward +Y, the back; a fascia board along its front edge.
	const float PanelLength = (Depth + 90.f) / FMath::Cos(Pitch);
	RoofPanel(Kit, Frame, Roof, FVector(0.f, 0.f, (FrontTop + Height) * 0.5f + 28.f), FVector(Width + 70.f, PanelLength, 5.f), -Pitch, EMapCollision::Block, EMapCull::Prop);
	Kit.Box(Frame, Posts, FVector(0.f, -Depth * 0.5f - 46.f, FrontTop + 24.f), FVector(Width + 74.f, 4.f, 20.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);

	// The use's screens and fittings, kept to the back half so the open front stays clear.
	switch (Use)
	{
	case EShedUse::Cattle:
	{
		Kit.Box(Frame, EMapSurface::Bamboo, FVector(0.f, Depth * 0.5f + 4.f, 90.f), FVector(Width, 6.f, 180.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Bamboo, FVector(Width * 0.5f + 4.f, Depth * 0.2f, 80.f), FVector(6.f, Depth * 0.6f, 160.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::WoodDark, FVector(-Width * 0.15f, Depth * 0.5f - 45.f, 25.f), FVector(FMath::Min(Width * 0.5f, 360.f), 60.f, 50.f), FQuat::Identity,
			EMapCollision::Block, EMapCull::Prop);
		Kit.Cylinder(EMapSurface::Bamboo, Frame.World(FVector(Width * 0.3f, Depth * 0.2f, 60.f)), 170.f, 120.f, Frame.Rotation(), EMapCollision::Block, EMapCull::Prop);
		break;
	}
	case EShedUse::Stall:
	{
		const float Counter = FMath::Min(Width - 120.f, 320.f);
		Kit.Box(Frame, EMapSurface::Wood, FVector(-Width * 0.12f, -Depth * 0.5f + 70.f, 45.f), FVector(Counter, 70.f, 90.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::WoodDark, FVector(-Width * 0.12f, -Depth * 0.5f + 70.f, 92.f), FVector(Counter + 10.f, 80.f, 5.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		// Shelves on brackets against the back screen.
		Kit.Box(Frame, EMapSurface::Bamboo, FVector(0.f, Depth * 0.5f + 4.f, 110.f), FVector(Width, 6.f, 220.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		for (const float Z : { 110.f, 160.f })
		{
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(0.f, Depth * 0.5f - 18.f, Z), FVector(Width * 0.7f, 36.f, 4.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
		const EMapSurface Goods[] = { EMapSurface::CanvasYellow, EMapSurface::CanvasRed, EMapSurface::PlasterMint, EMapSurface::CanvasBlue };
		for (int32 Item = 0; Item < 5; ++Item)
		{
			Kit.Box(Frame, Goods[(Item + Seed) % 4], FVector(-Width * 0.3f + Item * Width * 0.13f, Depth * 0.5f - 18.f, 125.f + (Item % 2) * 50.f), FVector(28.f, 22.f, 26.f), FQuat::Identity,
				EMapCollision::None, EMapCull::Small);
		}
		// A clay stove with a kettle on it, at the counter's end.
		Kit.Box(Frame, EMapSurface::BrickOld, FVector(Width * 0.3f, -Depth * 0.5f + 70.f, 35.f), FVector(60.f, 60.f, 70.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Cylinder(EMapSurface::Metal, Frame.World(FVector(Width * 0.3f, -Depth * 0.5f + 70.f, 84.f)), 26.f, 28.f, Frame.Rotation(), EMapCollision::None, EMapCull::Small);
		// A bench outside for the customers, and the sign board on the front plate.
		Kit.Box(Frame, EMapSurface::Wood, FVector(-Width * 0.1f, -Depth * 0.5f - 90.f, 22.f), FVector(FMath::Min(Width - 100.f, 260.f), 36.f, 44.f), FQuat::Identity, EMapCollision::Block,
			EMapCull::Prop);
		const EMapSurface Signs[] = { EMapSurface::CanvasYellow, EMapSurface::CanvasRed, EMapSurface::PaintGreen };
		Kit.Box(Frame, Signs[Seed % 3], FVector(0.f, -Depth * 0.5f - 12.f, FrontTop - 25.f), FVector(FMath::Min(Width * 0.6f, 260.f), 4.f, 40.f), FQuat::Identity, EMapCollision::None,
			EMapCull::Small);
		break;
	}
	case EShedUse::Workshop:
	{
		Kit.Box(Frame, EMapSurface::Wood, FVector(-Width * 0.2f, Depth * 0.5f - 50.f, 78.f), FVector(FMath::Min(Width * 0.4f, 280.f), 70.f, 6.f), FQuat::Identity, EMapCollision::Block,
			EMapCull::Prop);
		for (const float End : { -1.f, 1.f })
		{
			Kit.Box(Frame, EMapSurface::WoodDark, FVector(-Width * 0.2f + End * FMath::Min(Width * 0.18f, 125.f), Depth * 0.5f - 50.f, 38.f), FVector(8.f, 60.f, 76.f), FQuat::Identity,
				EMapCollision::Block, EMapCull::Prop);
		}
		for (int32 Layer = 0; Layer < 4; ++Layer)
		{
			Kit.Box(Frame, EMapSurface::Wood, FVector(Width * 0.25f, Depth * 0.3f, 8.f + Layer * 14.f), FVector(FMath::Min(Width * 0.35f, 320.f) - Layer * 10.f, 90.f, 12.f),
				FQuat(FVector::UpVector, Random.FRandRange(-0.05f, 0.05f)), EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Cylinder(EMapSurface::RustDark, Frame.World(FVector(Width * 0.42f, -Depth * 0.1f, 45.f)), 58.f, 90.f, Frame.Rotation(), EMapCollision::Block, EMapCull::Prop);
		break;
	}
	case EShedUse::Shelter:
	{
		Kit.Box(Frame, EMapSurface::TinGrey, FVector(0.f, Depth * 0.5f + 3.f, Height * 0.5f + 20.f), FVector(Width, 5.f, Height - 40.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Wood, FVector(0.f, Depth * 0.5f - 30.f, 45.f), FVector(Width - 80.f, 40.f, 6.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		for (const float End : { -1.f, 1.f })
		{
			Kit.Box(Frame, EMapSurface::Metal, FVector(End * (Width * 0.5f - 70.f), Depth * 0.5f - 30.f, 22.f), FVector(6.f, 36.f, 44.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
		}
		break;
	}
	}
	Kit.Footprint(CenterMetres, FVector2D(Width + 70.f, Depth + 90.f) / 200.0, Yaw, FLinearColor(0.6f, 0.45f, 0.32f));
	return Frame.World(FVector::ZeroVector).Z;
}

bool IronveilMapBuild::Bus(FIronveilMapKit& Kit, const FVector& Location, float Yaw, int32 Seed)
{
	if (!Kit.Allow(TEXT("Bus")))
	{
		return false;
	}
	FRandomStream Random(Seed);
	// Where it stands on a road, the road walks go round it.
	Kit.AddRoadObstacle(FIronveilMapGeography::FromWorld2D(FVector2D(Location)), FVector2D(6.0, 1.6), Yaw);
	// The modelled bus (EMapMesh::Bus) in one of a town fleet's liveries; big cover, so drawn as far as the trees.
	const EMapSurface Liveries[] = { EMapSurface::CarRed, EMapSurface::CarBlue, EMapSurface::PlasterCream, EMapSurface::PaintWhite };
	Kit.Mesh(EMapMesh::Bus, FTransform(FRotator(0.f, Yaw, 0.f), Location), EMapCollision::Block, EMapCull::Tree, Kit.Art.Surface(Liveries[Random.RandRange(0, 3)]));
	Kit.Marks.AddRect(FIronveilMapGeography::FromWorld2D(FVector2D(Location)), FVector2D(5.5, 1.25), 90.f - Yaw, FLinearColor(0.75f, 0.35f, 0.25f));
	return true;
}

void IronveilMapBuild::Container(FIronveilMapKit& Kit, const FVector& Base, float Yaw, EMapSurface Look)
{
	const FMapFrame Frame(Base, Yaw);
	Kit.Box(Frame, Look, FVector(0.f, 0.f, 129.5f), FVector(606.f, 244.f, 259.f));
	// Door frame and bars at one end.
	Kit.Box(Frame, EMapSurface::Metal, FVector(305.f, 0.f, 129.5f), FVector(6.f, 230.f, 245.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	Kit.Marks.AddRect(FIronveilMapGeography::FromWorld2D(FVector2D(Base)), FVector2D(3.03, 1.22), 90.f - Yaw,
		Look == EMapSurface::ContainerRed ? FLinearColor(0.7f, 0.25f, 0.2f) : (Look == EMapSurface::ContainerBlue ? FLinearColor(0.3f, 0.45f, 0.7f) :
		(Look == EMapSurface::ContainerGreen ? FLinearColor(0.3f, 0.6f, 0.35f) : (Look == EMapSurface::ContainerOrange ? FLinearColor(0.9f, 0.55f, 0.2f) : FLinearColor(0.6f, 0.62f, 0.65f)))));
}

namespace
{
	/** A square bar Thick across from From to To in Frame: an oar's loom, a tiller, a rail. */
	void BoatBar(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, const FVector& From, const FVector& To, float Thick, EMapCollision Collision = EMapCollision::None)
	{
		const FVector Span = To - From;
		if (Span.SizeSquared() > 1.0)
		{
			Kit.Box(Frame, Look, (From + To) * 0.5, FVector(Span.Size(), Thick, Thick), FRotationMatrix::MakeFromX(Span).ToQuat(), Collision, EMapCull::Small);
		}
	}

	/** An upright cylinder, Diameter by Height and centred at Local in Frame, turned by LocalRotation. */
	void BoatCylinder(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, const FVector& Local, float Diameter, float Height, const FQuat& LocalRotation = FQuat::Identity,
		EMapCollision Collision = EMapCollision::None, EMapCull Cull = EMapCull::Small)
	{
		Kit.Cylinder(Look, Frame.World(Local), Diameter, Height, Frame.Rotation(LocalRotation), Collision, Cull);
	}

	/**
	 * The passenger speedboat's fittings: four benches across it (a white moulded base, a blue seat and back cushion),
	 * the helm to starboard ahead of them (console, raked windscreen, wheel), a blue canopy over the benches on six steel
	 * posts standing on the gunwales, twin outboards on the transom and white fenders hung over each side.
	 */
	void SpeedboatFittings(FIronveilMapKit& Kit, const FMapFrame& Boat, const IronveilMapArt::FBoatHull& Hull)
	{
		const float Floor = Hull.FloorHeight;
		// Each part as wide as the inside where it is narrowest, so none shows through the hull's flared sides.
		constexpr float SeatTop = 42.f;
		for (const float U : { 0.13f, 0.26f, 0.39f, 0.52f })
		{
			const float X = Hull.X(U);
			const float Base = Hull.InsideHalfWidth(U, Floor) - 2.f;
			const float Cushion = Hull.InsideHalfWidth(U, Floor + SeatTop - 7.f) - 4.f;
			Kit.Box(Boat, EMapSurface::PaintWhite, FVector(X, 0.f, Floor + (SeatTop - 7.f) * 0.5f), FVector(40.f, Base * 2.f, SeatTop - 7.f), FQuat::Identity, EMapCollision::Block,
				EMapCull::Prop);
			Kit.Box(Boat, EMapSurface::CanvasBlue, FVector(X + 1.f, 0.f, Floor + SeatTop - 3.5f), FVector(38.f, Cushion * 2.f, 7.f), FQuat::Identity, EMapCollision::Block,
				EMapCull::Small);
			// Its back cushion, leaning aft.
			Kit.Box(Boat, EMapSurface::CanvasBlue, FVector(X - 21.f, 0.f, Floor + SeatTop + 16.f), FVector(7.f, Cushion * 2.f, 32.f), FQuat(FVector::RightVector, -0.2f),
				EMapCollision::Block, EMapCull::Small);
		}
		// The helm to starboard (local +Y).
		const float HelmX = Hull.X(0.65f);
		const float HelmY = Hull.InsideHalfWidth(0.65f, Floor) - 34.f;
		Kit.Box(Boat, EMapSurface::PaintWhite, FVector(HelmX, HelmY, Floor + 45.f), FVector(52.f, 62.f, 90.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Boat, EMapSurface::Window, FVector(HelmX + 8.f, HelmY, Floor + 106.f), FVector(4.f, 62.f, 38.f), FQuat(FVector::RightVector, -0.55f), EMapCollision::None,
			EMapCull::Small);
		BoatCylinder(Kit, Boat, EMapSurface::PaintBlack, FVector(HelmX - 30.f, HelmY, Floor + 84.f), 34.f, 4.f, FQuat(FVector::RightVector, -1.1f));

		// The canopy: flat over the middle, its sides falling to the gunwales' line, a valance hanging under its edges all
		// round (the fore and aft ones following its shape).
		constexpr float Flat = 55.f;
		constexpr float Fall = 0.26f;
		const float CanopyTop = Hull.Depth + 158.f;
		const float CanopyHalf = Hull.Beam * 0.5f + 4.f;
		const float Slope = (CanopyHalf - Flat) * 0.5f;
		const float Eave = CanopyTop - (CanopyHalf - Flat) * FMath::Tan(Fall);
		const float X0 = Hull.X(0.08f);
		const float X1 = Hull.X(0.6f);
		const float MidX = (X0 + X1) * 0.5f;
		auto CanopyPanel = [&](float Y, float Z, float Width, float Angle)
		{
			const FQuat Tilt(FVector::ForwardVector, Angle);
			Kit.Box(Boat, EMapSurface::CanvasBlue, FVector(MidX, Y, Z), FVector(X1 - X0, Width, 3.f), Tilt, EMapCollision::None, EMapCull::Prop);
			for (const float X : { X0, X1 })
			{
				Kit.Box(Boat, EMapSurface::CanvasBlue, FVector(X, Y, Z) + Tilt.RotateVector(FVector(0.f, 0.f, -9.5f)), FVector(2.f, Width, 16.f), Tilt, EMapCollision::None,
					EMapCull::Small);
			}
		};
		CanopyPanel(0.f, CanopyTop, Flat * 2.f, 0.f);
		for (const float Side : { -1.f, 1.f })
		{
			CanopyPanel(Side * (Flat + Slope), CanopyTop - Slope * FMath::Tan(Fall), Slope * 2.f / FMath::Cos(Fall) + 1.f, -Side * Fall);
			Kit.Box(Boat, EMapSurface::CanvasBlue, FVector(MidX, Side * CanopyHalf, Eave - 10.f), FVector(X1 - X0, 2.f, 20.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
		for (const float U : { 0.1f, 0.34f, 0.58f })
		{
			const float PostY = Hull.HalfBeam(U) - 6.f;
			const float Foot = Hull.Gunwale(U);
			// Up into the canvas, so no gap shows between a post's head and the slope it holds.
			const float Head = CanopyTop - (PostY - Flat) * FMath::Tan(Fall) - 1.f;
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Boat, EMapSurface::Metal, FVector(Hull.X(U), Side * PostY, (Foot + Head) * 0.5f), FVector(5.f, 5.f, Head - Foot), FQuat::Identity, EMapCollision::Block,
					EMapCull::Prop);
			}
		}

		// The outboards, each clamped over the transom's top: its hood a long black block with a domed top, sitting on a
		// narrower lower cowling with a steel band at the seam between them, so it reads as a motor rather than a ball;
		// its slim leg down into the water with the cavitation plate and gearcase.
		const float Transom = Hull.X(0.f);
		const float Top = Hull.Gunwale(0.f);
		const float MotorX = Transom - 33.f;
		for (const float Y : { -44.f, 44.f })
		{
			Kit.Box(Boat, EMapSurface::PaintBlack, FVector(Transom - 6.f, Y, Top - 8.f), FVector(12.f, 20.f, 26.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
			Kit.Box(Boat, EMapSurface::PaintBlack, FVector(MotorX + 2.f, Y, Top - 1.f), FVector(44.f, 30.f, 18.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
			Kit.Box(Boat, EMapSurface::Metal, FVector(MotorX, Y, Top + 8.5f), FVector(57.f, 37.f, 2.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			Kit.Box(Boat, EMapSurface::PaintBlack, FVector(MotorX, Y, Top + 19.f), FVector(56.f, 36.f, 22.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
			Kit.Mesh(EMapMesh::Sphere, FTransform(Boat.Rotation(), Boat.World(FVector(MotorX, Y, Top + 30.f)), FVector(0.56f, 0.36f, 0.24f)), EMapCollision::Block, EMapCull::Small,
				Kit.Art.Surface(EMapSurface::PaintBlack));
			// The leg reaches up into the lower cowling, so no gap shows under it.
			Kit.Box(Boat, EMapSurface::PaintBlack, FVector(MotorX + 3.f, Y, (Top - 1.f) * 0.5f), FVector(24.f, 10.f, Top - 11.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
			Kit.Box(Boat, EMapSurface::PaintBlack, FVector(MotorX + 2.f, Y, Hull.Draft - 6.f), FVector(34.f, 24.f, 2.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
			Kit.Box(Boat, EMapSurface::PaintBlack, FVector(MotorX + 2.f, Y, 4.f), FVector(42.f, 11.f, 16.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
		}
		// Fenders hung against the hull on lanyards from the gunwale.
		constexpr float FenderDiameter = 17.f;
		for (const float U : { 0.3f, 0.55f })
		{
			for (const float Side : { -1.f, 1.f })
			{
				const float Gunwale = Hull.Gunwale(U);
				const float Middle = Gunwale - 34.f;
				const float Y = Side * (Hull.InsideHalfWidth(U, Middle) + Hull.Shell + FenderDiameter * 0.5f);
				BoatCylinder(Kit, Boat, EMapSurface::PaintWhite, FVector(Hull.X(U), Y, Middle), FenderDiameter, 44.f);
				BoatBar(Kit, Boat, EMapSurface::Sandbag, FVector(Hull.X(U), Y, Gunwale - 12.f), FVector(Hull.X(U), Side * (Hull.HalfBeam(U) - 2.f), Gunwale + 1.f), 1.5f);
			}
		}
	}

	/**
	 * The engine boat's fittings: over its after half a cabin open at the sides, an arched roof of green corrugated sheets
	 * on six posts standing on the gunwales, a rail along each side and thwarts under it; the engine abaft it, its exhaust
	 * standing up past the roof's edge; the rudder and tiller over the transom; a mast with a red pennant on the foredeck;
	 * sacks and a crate in the hold.
	 */
	void EngineBoatFittings(FIronveilMapKit& Kit, const FMapFrame& Boat, const IronveilMapArt::FBoatHull& Hull)
	{
		const float Floor = Hull.FloorHeight;
		constexpr float CabinFrom = 0.19f;
		constexpr float CabinTo = 0.45f;
		// The roof: sheets round an arc of Radius from eave to eave, wide enough to cover the beam.
		constexpr float Eave = 262.f;
		constexpr float Radius = 230.f;
		constexpr float Spread = 0.66f;
		constexpr int32 Sheets = 7;
		const float CenterZ = Eave - Radius * FMath::Cos(Spread);
		const float RoofX0 = Hull.X(CabinFrom) - 30.f;
		const float RoofX1 = Hull.X(CabinTo) + 30.f;
		for (int32 Sheet = 0; Sheet < Sheets; ++Sheet)
		{
			const float Angle = -Spread + (Sheet + 0.5f) * 2.f * Spread / Sheets;
			Kit.Box(Boat, EMapSurface::TinGreen, FVector((RoofX0 + RoofX1) * 0.5f, Radius * FMath::Sin(Angle), CenterZ + Radius * FMath::Cos(Angle)),
				FVector(RoofX1 - RoofX0, 2.f * Spread * Radius / Sheets + 2.f, 3.f), FQuat(FVector::ForwardVector, -Angle), EMapCollision::Block, EMapCull::Prop);
		}
		const float PostUs[] = { CabinFrom, (CabinFrom + CabinTo) * 0.5f, CabinTo };
		for (const float Side : { -1.f, 1.f })
		{
			auto PostAt = [&](float U, float Z) { return FVector(Hull.X(U), Side * (Hull.HalfBeam(U) - 4.f), Z); };
			for (const float U : PostUs)
			{
				const float Y = Hull.HalfBeam(U) - 4.f;
				const float Foot = Hull.Gunwale(U);
				const float Head = CenterZ + FMath::Sqrt(FMath::Max(Radius * Radius - Y * Y, 0.f)) - 2.f;
				Kit.Box(Boat, EMapSurface::WoodDark, PostAt(U, (Foot + Head) * 0.5f), FVector(8.f, 8.f, Head - Foot), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			}
			for (int32 Post = 0; Post + 1 < UE_ARRAY_COUNT(PostUs); ++Post)
			{
				BoatBar(Kit, Boat, EMapSurface::WoodDark, PostAt(PostUs[Post], Hull.Gunwale(PostUs[Post]) + 55.f), PostAt(PostUs[Post + 1], Hull.Gunwale(PostUs[Post + 1]) + 55.f), 7.f,
					EMapCollision::Block);
			}
		}
		for (const float U : { 0.25f, 0.39f })
		{
			const float Z = Hull.Gunwale(U) - 16.f;
			Kit.Box(Boat, EMapSurface::Wood, FVector(Hull.X(U), 0.f, Z), FVector(28.f, Hull.InsideHalfWidth(U, Z - 3.f) * 2.f, 6.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
		}

		const float EngineX = Hull.X(0.1f);
		Kit.Box(Boat, EMapSurface::PaintGreen, FVector(EngineX, 0.f, Floor + 27.f), FVector(80.f, 64.f, 54.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Boat, EMapSurface::PaintBlack, FVector(EngineX, 0.f, Floor + 58.f), FVector(60.f, 44.f, 8.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
		constexpr float ExhaustTop = 330.f;
		BoatCylinder(Kit, Boat, EMapSurface::PaintBlack, FVector(EngineX + 20.f, 22.f, (Floor + 62.f + ExhaustTop) * 0.5f), 12.f, ExhaustTop - Floor - 62.f);

		const float Stern = Hull.X(0.f);
		const float SternTop = Hull.Gunwale(0.f);
		Kit.Box(Boat, EMapSurface::WoodDark, FVector(Stern - 24.f, 0.f, 48.f), FVector(40.f, 6.f, 100.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Boat, EMapSurface::WoodDark, FVector(Stern - 8.f, 0.f, (98.f + SternTop + 18.f) * 0.5f), FVector(8.f, 8.f, SternTop + 18.f - 98.f), FQuat::Identity,
			EMapCollision::Block, EMapCull::Small);
		BoatBar(Kit, Boat, EMapSurface::WoodDark, FVector(Stern - 8.f, 0.f, SternTop + 12.f), FVector(Stern + 120.f, 0.f, SternTop + 26.f), 7.f);

		constexpr float MastAt = 0.86f;
		const float MastFoot = Hull.DeckTop(MastAt);
		BoatCylinder(Kit, Boat, EMapSurface::WoodDark, FVector(Hull.X(MastAt), 0.f, MastFoot + 160.f), 11.f, 320.f, FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		Kit.Box(Boat, EMapSurface::PaintRed, FVector(Hull.X(MastAt) - 38.f, 0.f, MastFoot + 298.f), FVector(68.f, 2.f, 30.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);

		const float HoldX = Hull.X(0.6f);
		IronveilMapBuild::Sack(Kit, Boat, FVector(HoldX, -40.f, Floor + 15.f), FVector(95.f, 58.f, 32.f), 8.f);
		IronveilMapBuild::Sack(Kit, Boat, FVector(HoldX + 8.f, 22.f, Floor + 15.f), FVector(95.f, 58.f, 32.f), -5.f);
		IronveilMapBuild::Sack(Kit, Boat, FVector(HoldX + 2.f, -10.f, Floor + 42.f), FVector(92.f, 56.f, 30.f), 3.f);
		Kit.Box(Boat, EMapSurface::Wood, FVector(Hull.X(0.7f), 10.f, Floor + 30.f), FVector(70.f, 60.f, 60.f), FQuat(FVector::UpVector, 0.15f), EMapCollision::Block, EMapCull::Prop);
	}

	/**
	 * The country boat's fittings: its hood (the chhoi) of bamboo matting arched over the middle from gunwale to gunwale,
	 * bound to a dark cane hoop at each end; thwarts across it; two oars lying along it; and the long steering oar over
	 * its stern, its blade down in the water.
	 */
	void CountryBoatFittings(FIronveilMapKit& Kit, const FMapFrame& Boat, const IronveilMapArt::FBoatHull& Hull)
	{
		constexpr float HoodFrom = 0.38f;
		constexpr float HoodTo = 0.64f;
		constexpr float Radius = 110.f;
		constexpr float Spread = 1.f;
		constexpr int32 Slats = 9;
		const float Spring = FMath::Max(Hull.Gunwale(HoodFrom), Hull.Gunwale(HoodTo)) + 2.f;
		const float CenterZ = Spring - Radius * FMath::Cos(Spread);
		const float X0 = Hull.X(HoodFrom);
		const float X1 = Hull.X(HoodTo);
		const float SlatWidth = 2.f * Spread * Radius / Slats + 1.5f;
		for (int32 Slat = 0; Slat < Slats; ++Slat)
		{
			const float Angle = -Spread + (Slat + 0.5f) * 2.f * Spread / Slats;
			const FQuat Turn(FVector::ForwardVector, -Angle);
			const FVector Out(0.f, FMath::Sin(Angle), FMath::Cos(Angle));
			const FVector Arc = Out * Radius + FVector(0.f, 0.f, CenterZ);
			Kit.Box(Boat, EMapSurface::Bamboo, Arc + FVector((X0 + X1) * 0.5f, 0.f, 0.f), FVector(X1 - X0, SlatWidth, 3.f), Turn, EMapCollision::Block, EMapCull::Prop);
			for (const float X : { X0 + 3.f, X1 - 3.f })
			{
				Kit.Box(Boat, EMapSurface::WoodDark, Arc + Out * 2.5f + FVector(X, 0.f, 0.f), FVector(6.f, SlatWidth, 3.f), Turn, EMapCollision::None, EMapCull::Small);
			}
		}
		for (const float U : { 0.24f, 0.72f, 0.79f })
		{
			const float Z = Hull.Gunwale(U) - 12.f;
			Kit.Box(Boat, EMapSurface::Wood, FVector(Hull.X(U), 0.f, Z), FVector(24.f, Hull.InsideHalfWidth(U, Z - 3.f) * 2.f, 5.f), FQuat::Identity, EMapCollision::Block,
				EMapCull::Small);
		}
		for (const float Side : { -1.f, 1.f })
		{
			const FVector Grip(Hull.X(0.24f) + 10.f, Side * 30.f, Hull.Gunwale(0.24f) - 6.f);
			const FVector Tip(Hull.X(0.7f), Side * 42.f, Hull.Gunwale(0.72f) - 6.f);
			BoatBar(Kit, Boat, EMapSurface::WoodDark, Grip, Tip, 6.f);
			const FVector Along = (Tip - Grip).GetSafeNormal();
			Kit.Box(Boat, EMapSurface::WoodDark, Tip + Along * 24.f, FVector(50.f, 16.f, 2.5f), FRotationMatrix::MakeFromX(Along).ToQuat(), EMapCollision::None, EMapCull::Small);
		}
		const FVector Pivot(Hull.X(0.07f), 22.f, Hull.DeckTop(0.07f) + 20.f);
		const FVector Blade(Hull.X(0.f) - 150.f, 34.f, Hull.Draft - 40.f);
		const FVector Down = (Blade - Pivot).GetSafeNormal();
		BoatBar(Kit, Boat, EMapSurface::WoodDark, Pivot - Down * 60.f, Blade, 8.f);
		Kit.Box(Boat, EMapSurface::WoodDark, Blade + Down * 20.f, FVector(60.f, 4.f, 24.f), FRotationMatrix::MakeFromX(Down).ToQuat(), EMapCollision::None, EMapCull::Small);
	}
}

FMapFrame IronveilMapBuild::SmallBoat(FIronveilMapKit& Kit, EMapMesh Kind, const FVector& Keel, float Yaw, float Heel)
{
	const IronveilMapArt::FBoatHull& Hull = IronveilMapArt::BoatHull(Kind);
	const FMapFrame Boat(FTransform(FRotator(0.f, Yaw, Heel), Keel));
	Kit.Mesh(Kind, Boat.Transform, EMapCollision::Block, EMapCull::Prop);
	switch (Kind)
	{
	case EMapMesh::Speedboat:
		SpeedboatFittings(Kit, Boat, Hull);
		break;
	case EMapMesh::EngineBoat:
		EngineBoatFittings(Kit, Boat, Hull);
		break;
	default:
		CountryBoatFittings(Kit, Boat, Hull);
		break;
	}
	Kit.Box(Boat, EMapSurface::Metal, FVector(Hull.X(SmallBoatBowCleatAt), 0.f, Hull.DeckTop(SmallBoatBowCleatAt) + 2.f), FVector(18.f, 6.f, 5.f), FQuat::Identity,
		EMapCollision::None, EMapCull::Small);
	return Boat;
}

float IronveilMapBuild::SmallBoatKeel(EMapMesh Kind, float Ground)
{
	return FMath::Max(Ground - 3.f, FIronveilMapGeography::WaterLevel - IronveilMapArt::BoatHull(Kind).Draft);
}

FVector IronveilMapBuild::SmallBoatBowCleat(const FMapFrame& Boat, EMapMesh Kind)
{
	const IronveilMapArt::FBoatHull& Hull = IronveilMapArt::BoatHull(Kind);
	return Boat.World(FVector(Hull.X(SmallBoatBowCleatAt), 0.f, Hull.DeckTop(SmallBoatBowCleatAt) + 4.f));
}

void IronveilMapBuild::MooringLine(FIronveilMapKit& Kit, const FVector& From, const FVector& To)
{
	const FVector Middle = (From + To) * 0.5 - FVector(0.0, 0.0, FVector::Dist(From, To) * 0.06);
	for (const FVector& End : { From, To })
	{
		const FVector Span = Middle - End;
		Kit.Box(EMapSurface::Sandbag, (End + Middle) * 0.5, FVector(Span.Size() + 2.0, 3.0, 3.0), FRotationMatrix::MakeFromX(Span).ToQuat(), EMapCollision::None, EMapCull::Small);
	}
}

void IronveilMapBuild::Sack(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& Local, const FVector& Size, float Yaw, EMapCollision Collision)
{
	const FQuat Turn = Frame.Rotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw)));
	const FVector Center = Frame.World(Local);
	Kit.Mesh(EMapMesh::Sphere, FTransform(Turn, Center, Size / 100.0), Collision, EMapCull::Prop, Kit.Art.Surface(EMapSurface::Sandbag));
	// A thin slab round its middle whose corners stand out of the bulge: the seam and the four corners of a filled sack
	// lying flat, so it reads as a sack, not a stone.
	Kit.Box(EMapSurface::Sandbag, Center, FVector(Size.X * 0.92, Size.Y * 0.86, Size.Z * 0.25), Turn, EMapCollision::None, EMapCull::Prop);
}

void IronveilMapBuild::AddShowcaseItems(FIronveilShowcaseList& Out)
{
	using IronveilMapShowcase::FaceWalk;
	auto Frame = [](const FIronveilMapKit& Kit, const FVector2D& Center) { return FMapFrame(Kit.Geography.GroundAt(Center), FaceWalk); };
	struct FShed
	{
		const TCHAR* Name;
		float Width;
		float Depth;
		float Height;
		EMapSurface Roof;
		EMapSurface Posts;
		EShedUse Use;
	};
	const FShed Sheds[] = {
		{ TEXT("Open shed: cattle"), 900.f, 520.f, 260.f, EMapSurface::TinRust, EMapSurface::Bamboo, EShedUse::Cattle },
		{ TEXT("Open shed: tea stall"), 500.f, 360.f, 240.f, EMapSurface::TinBlue, EMapSurface::Bamboo, EShedUse::Stall },
		{ TEXT("Open shed: workers' shed"), 800.f, 500.f, 280.f, EMapSurface::TinGrey, EMapSurface::WoodDark, EShedUse::Workshop },
		{ TEXT("Open shed: shelter"), 600.f, 220.f, 240.f, EMapSurface::TinGrey, EMapSurface::Metal, EShedUse::Shelter },
	};
	for (const FShed& Shed : Sheds)
	{
		Out.Add({ TEXT("Sheds and huts"), Shed.Name, FVector2D(Shed.Width / 100.0 + 2.0, Shed.Depth / 100.0 + 3.0), [Shed](FIronveilMapKit& Kit, const FVector2D& Center)
		{
			OpenShed(Kit, Center, FaceWalk, Shed.Width, Shed.Depth, Shed.Height, Shed.Roof, Shed.Posts, Shed.Use, 6100);
		} });
	}
	Out.Add({ TEXT("Vehicles, boats and aircraft"), TEXT("Bus"), FVector2D(12.0, 4.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Bus(Kit, Kit.Geography.GroundAt(Center), 0.f, 6130);
	} });
	Out.Add({ TEXT("Props"), TEXT("Shipping container"), FVector2D(7.0, 3.5), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Container(Kit, Kit.Geography.GroundAt(Center), 0.f, EMapSurface::ContainerGreen);
	} });
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Stair, railed both sides"), FVector2D(7.0, 4.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Stairs(Kit, Frame(Kit, Center), FVector(-250.f, 0.f, 0.f), 300.f, 180.f, EMapSurface::Concrete, 20.f, 28.f, EStairRail::Both, EMapSurface::Metal, ERailStyle::Posts);
	} });
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Stair, brick parapets"), FVector2D(7.0, 4.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Stairs(Kit, Frame(Kit, Center), FVector(-250.f, 0.f, 0.f), 300.f, 180.f, EMapSurface::BrickOld, 20.f, 28.f, EStairRail::Both, EMapSurface::BrickOld, ERailStyle::Solid);
	} });
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Railing, iron"), FVector2D(8.0, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Railing(Kit, Frame(Kit, Center), FVector(-400.f, 0.f, 0.f), FVector(400.f, 0.f, 0.f), EMapSurface::Metal, ERailStyle::Posts);
	} });
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Railing, timber"), FVector2D(8.0, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Railing(Kit, Frame(Kit, Center), FVector(-400.f, 0.f, 0.f), FVector(400.f, 0.f, 0.f), EMapSurface::WoodDark, ERailStyle::Posts);
	} });
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Parapet, stone"), FVector2D(8.0, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Railing(Kit, Frame(Kit, Center), FVector(-400.f, 0.f, 0.f), FVector(400.f, 0.f, 0.f), EMapSurface::Stone, ERailStyle::Solid);
	} });
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Railing, jetty concrete"), FVector2D(8.0, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Railing(Kit, Frame(Kit, Center), FVector(-400.f, 0.f, 0.f), FVector(400.f, 0.f, 0.f), EMapSurface::PaintAzure, ERailStyle::Concrete);
	} });
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Wall with a door and a window"), FVector2D(8.0, 2.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Wall(Kit, Frame(Kit, Center), EMapSurface::PlasterCream, EMapSurface::PaintWhite, -400.f, 800.f, 0.f, 0.f, 300.f,
			{ { 220.f, MapDoorWidth, 0.f, MapDoorHeight, false }, { 560.f, WindowWidth, 90.f, 220.f, true } }, -1.f);
	} });
	Out.Add({ TEXT("Props"), TEXT("Sandbag wall"), FVector2D(6.0, 2.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		SandbagWall(Kit, Frame(Kit, Center), FVector(-250.f, 0.f, 0.f), FVector(250.f, 0.f, 0.f));
	} });
	Out.Add({ TEXT("Props"), TEXT("Sandbag arc"), FVector2D(6.0, 5.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		SandbagArc(Kit, Frame(Kit, Center), FVector::ZeroVector, 220.f, 9, -90.f);
	} });
	Out.Add({ TEXT("Props"), TEXT("Flagpole"), FVector2D(3.0, 3.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FlagPole(Kit, Frame(Kit, Center), 900.f, EMapSurface::PaintGreen); } });
	Out.Add({ TEXT("Props"), TEXT("Haystack"), FVector2D(4.0, 4.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { Haystack(Kit, Kit.Geography.GroundAt(Center, -10.f), 300.f); } });
	Out.Add({ TEXT("Props"), TEXT("Tube well"), FVector2D(3.0, 3.0), [](FIronveilMapKit& Kit, const FVector2D& Center) { TubeWell(Kit, Kit.Geography.GroundAt(Center)); } });
	Out.Add({ TEXT("Furniture"), TEXT("Dining table"), FVector2D(3.0, 2.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureTable(Kit, Frame(Kit, Center), 200.f, 100.f); } });
	Out.Add({ TEXT("Furniture"), TEXT("Small table"), FVector2D(2.0, 2.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureTable(Kit, Frame(Kit, Center), 120.f, 70.f); } });
	Out.Add({ TEXT("Furniture"), TEXT("Sofa"), FVector2D(3.0, 2.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureSofa(Kit, Frame(Kit, Center)); } });
	Out.Add({ TEXT("Furniture"), TEXT("Bed"), FVector2D(2.5, 3.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureBed(Kit, Frame(Kit, Center)); } });
	Out.Add({ TEXT("Furniture"), TEXT("Wardrobe"), FVector2D(2.0, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureCupboard(Kit, Frame(Kit, Center), 110.f, 190.f); } });
	Out.Add({ TEXT("Furniture"), TEXT("Shelves"), FVector2D(3.0, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureShelves(Kit, Frame(Kit, Center), 240.f); } });
	Out.Add({ TEXT("Furniture"), TEXT("Sideboard"), FVector2D(2.5, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureCupboard(Kit, Frame(Kit, Center), 160.f, 90.f); } });
	Out.Add({ TEXT("Furniture"), TEXT("Kitchen counter"), FVector2D(3.5, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureCounter(Kit, Frame(Kit, Center), 240.f); } });
	Out.Add({ TEXT("Furniture"), TEXT("Desk"), FVector2D(2.0, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureDesk(Kit, Frame(Kit, Center)); } });
	Out.Add({ TEXT("Furniture"), TEXT("Crate stack"), FVector2D(2.0, 2.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureCrates(Kit, Frame(Kit, Center)); } });
}

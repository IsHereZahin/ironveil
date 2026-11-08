#include "IronveilMapKit.h"
#include "IronveilMapShowcase.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Core/IronveilCollision.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapFoliage.h"
#include "IronveilMapGeography.h"
#include "Items/ItemPickup.h"

namespace
{
	constexpr double CellMetres = 200.0;
	constexpr double ReserveCellMetres = 50.0;
	constexpr double TreeCellCm = 2000.0;
	/** How much of two neighbouring crowns' reach their trunks keep apart: in a copse their crowns meet, never merge. */
	constexpr double TreeCrownShare = 0.65;
	// Windows run from 85 cm to 2.5 m and are 1.3 m wide, so a player can vault in and out through them (tucked, the
	// body is 1.2 m tall; see UIronveilCharacterMovementComponent's vault).
	constexpr float WindowSill = 85.f;
	constexpr float WindowHead = 250.f;
	constexpr float WindowWidth = 130.f;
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
		case EMapCull::Tree: return 32000.f;
		case EMapCull::Prop: return 18000.f;
		case EMapCull::Small: return 11000.f;
		default: return 0.f;
		}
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
	if (Key.Mesh)
	{
		Groups.FindOrAdd(Key).Add(Transform);
	}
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

void FIronveilMapKit::Mesh(EMapMesh Kind, const FTransform& Transform, EMapCollision Collision, EMapCull Cull, UMaterialInterface* Material, bool bCastShadow)
{
	FGroupKey Key;
	Key.Mesh = Art.Mesh(Kind);
	Key.Material = Material;
	Key.Collision = Collision;
	Key.Cull = Cull;
	Key.bCastShadow = bCastShadow;
	Key.Cell = CellOf(Transform.GetLocation());
	Add(Key, Transform);
	if (Cull == EMapCull::Tree)
	{
		const FVector2D World(Transform.GetLocation());
		const int32 Index = Trees.Add({ World, static_cast<float>(IronveilMapFoliage::CrownRadius(Kind) * Transform.GetScale3D().X) });
		TreeCells.FindOrAdd(FIntPoint(FMath::FloorToInt(World.X / TreeCellCm), FMath::FloorToInt(World.Y / TreeCellCm))).Add(Index);
	}
}

bool FIronveilMapKit::HasRoomForTree(const FVector2D& Metres, double Crown, double MinGap) const
{
	const FVector2D World = FIronveilMapGeography::ToWorld2D(Metres);
	const FIntPoint Cell(FMath::FloorToInt(World.X / TreeCellCm), FMath::FloorToInt(World.Y / TreeCellCm));
	// The biggest crowns (rain trees, about 10 m) side by side keep 15 m apart: always within the next cell.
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

int32 FIronveilMapKit::AuditKeepClear() const
{
	// The zones bucketed by 20 m cell, then every solid piece tested against those in its cells: its bounds (for a tree,
	// only its trunk, which is all that stops a player) against the zone's turned box, and their heights.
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
		Art.Mesh(EMapMesh::ArchEnd), Art.Mesh(EMapMesh::Rock), Art.Mesh(EMapMesh::Hull), Art.Mesh(EMapMesh::HullOpen), Art.Mesh(EMapMesh::Chimney) };
	int32 Found = 0;
	TSet<int32> Reported;
	for (const TPair<FGroupKey, TArray<FTransform>>& Group : Groups)
	{
		if (Group.Key.Collision != EMapCollision::Block || !Group.Key.Mesh)
		{
			continue;
		}
		const bool bPlant = !Plain.Contains(Group.Key.Mesh);
		const FBox MeshBounds = Group.Key.Mesh->GetBoundingBox();
		for (const FTransform& Transform : Group.Value)
		{
			const FBox Bounds = bPlant ? FBox(Transform.GetLocation() - FVector(40.f, 40.f, 0.f), Transform.GetLocation() + FVector(40.f, 40.f, 400.f)) : MeshBounds.TransformBy(Transform);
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
						// Separating axes: the world's X and Y (the piece's box), then the zone's own two.
						const FVector2D AxisY(-Zone.AxisX.Y, Zone.AxisX.X);
						const FVector2D ZoneExtent = FVector2D(FMath::Abs(Zone.AxisX.X) * Zone.Half.X + FMath::Abs(AxisY.X) * Zone.Half.Y,
							FMath::Abs(Zone.AxisX.Y) * Zone.Half.X + FMath::Abs(AxisY.Y) * Zone.Half.Y);
						const FVector2D BoxCenter(Bounds.GetCenter());
						const FVector2D BoxHalf(Bounds.GetExtent());
						const FVector2D Delta = BoxCenter - Zone.Center;
						bool bApart = FMath::Abs(Delta.X) > ZoneExtent.X + BoxHalf.X || FMath::Abs(Delta.Y) > ZoneExtent.Y + BoxHalf.Y;
						for (const FVector2D& Axis : { Zone.AxisX, AxisY })
						{
							const double BoxReach = FMath::Abs(Axis.X) * BoxHalf.X + FMath::Abs(Axis.Y) * BoxHalf.Y;
							const double ZoneReach = Axis == Zone.AxisX ? Zone.Half.X : Zone.Half.Y;
							bApart |= FMath::Abs(FVector2D::DotProduct(Delta, Axis)) > BoxReach + ZoneReach;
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

bool FIronveilMapKit::IsFree(const FVector2D& Design, double Clearance) const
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
		if (FMath::Abs(LocalX) < Entry.HalfSize.X + Clearance && FMath::Abs(LocalY) < Entry.HalfSize.Y + Clearance)
		{
			return false;
		}
	}
	return true;
}

void FIronveilMapKit::Footprint(const FVector2D& CenterMetres, const FVector2D& HalfSizeMetres, float Yaw, const FLinearColor& MapColor)
{
	Reserve(CenterMetres, HalfSizeMetres, Yaw);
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
		}
		Component->SetCastShadow(Key.bCastShadow);
		Component->SetCullDistances(0, FMath::RoundToInt(CullDistance(Key.Cull)));
		Component->SetupAttachment(Actor->GetRootComponent());
		Actor->AddInstanceComponent(Component);
		Component->RegisterComponent();
		Component->AddInstances(Group.Value, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true, /*bUpdateNavigation*/ false);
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
			Kit.Box(Frame, EMapSurface::Window, FVector(X, Y + Outward * 3.f, Z0 + (WindowSill + Head) * 0.5f), FVector(Window.Width, 4.f, Head - WindowSill), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			Kit.Box(Frame, Trim, FVector(X, Y + Outward * 6.f, Z0 + WindowSill - 4.f), FVector(Window.Width + 16.f, 12.f, 8.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
	}
}

void IronveilMapBuild::Wall(FIronveilMapKit& Kit, const FMapFrame& Frame, EMapSurface Look, EMapSurface Trim, float Start, float Length, float Y, float Z0, float Height,
	TArray<FMapOpening> Openings, float Outward, float Thickness)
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
			for (const float Jamb : { Left + 2.f, Right - 2.f })
			{
				Kit.Box(Frame, Trim, FVector(Start + Jamb, Y, Z0 + (Opening.Bottom + Opening.Top) * 0.5f), FVector(4.f, Lining, Opening.Top - Opening.Bottom), FQuat::Identity,
					EMapCollision::None, EMapCull::Prop);
			}
			Kit.Box(Frame, Trim, FVector(X, Y, Z0 + Opening.Top - 2.f), FVector(Clear, Lining, 4.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			Kit.Box(Frame, Trim, FVector(X, Y + Outward * 3.f, Z0 + Opening.Bottom - 1.f), FVector(Clear + 12.f, Thickness + 10.f, 6.f), FQuat::Identity, EMapCollision::Block,
				EMapCull::Prop);
			Kit.Box(Frame, Trim, FVector(X, Face + Outward * 1.5f, Z0 + Opening.Top + 6.f), FVector(Clear + 16.f, 5.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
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
	 * A railing following the line From..To (local points on what it stands on, which may climb): posts up from the
	 * line, a top rail and a middle rail along it, and the unseen panel that stops players; or a solid wall.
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
		const int32 Gaps = FMath::Max(1, FMath::CeilToInt(Across / RailPostSpacing));
		for (int32 Post = 0; Post <= Gaps; ++Post)
		{
			const FVector Foot = From + Span * (static_cast<float>(Post) / Gaps);
			Kit.Box(Frame, Look, Foot + FVector(0.f, 0.f, (RailHeight - Sink) * 0.5f), FVector(RailPost, RailPost, RailHeight + Sink), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Beam(Kit, Frame, Look, From + Up, To + Up, 6.f, 5.f, EMapCollision::Block);
		Beam(Kit, Frame, Look, From + Up * 0.5f, To + Up * 0.5f, 3.f, 3.f, EMapCollision::None, EMapCull::Small);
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
	// in a little from the stair's side so a solid one does not overhang it.
	const float Inset = RailStyle == ERailStyle::Solid ? 9.f : 4.f;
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
		Kit.Box(Frame, Look, Middle, FVector(Span.Size() + Tread * 0.5f, Width, 16.f), FQuat(FVector::RightVector, -Pitch), EMapCollision::Block, EMapCull::Prop);
	}

	/** A plain handrail on a wall beside a flight (no collision): along local +X from From to To at hand height. */
	void Handrail(FIronveilMapKit& Kit, const FMapFrame& Frame, const FVector& From, const FVector& To, EMapSurface Look)
	{
		const FVector Up(0.f, 0.f, 90.f);
		Beam(Kit, Frame, Look, From + Up, To + Up, 5.f, 5.f, EMapCollision::None, EMapCull::Small);
	}

	/**
	 * The core's storey Floor: its side walls and spine (a storey high), and, when Climbs, the two flights and the
	 * half landing up to the next storey. Look is the walls' look, StairLook the steps', RailLook the rails'.
	 */
	void BuildStairCoreStorey(FIronveilMapKit& Kit, const FMapFrame& Frame, const FStairCore& Core, float Z0, float FloorHeight, bool bClimbs, EMapSurface Look, EMapSurface StairLook,
		EMapSurface RailLook)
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
		// Handrails on the side walls, following each flight.
		const float FirstWall = Core.CenterX + (Core.bFirstOnLeft ? -1.f : 1.f) * (Core.InnerHalf() - 4.f);
		const float SecondWall = Core.CenterX + (Core.bFirstOnLeft ? 1.f : -1.f) * (Core.InnerHalf() - 4.f);
		Beam(Kit, Frame, RailLook, FVector(FirstWall, Core.FrontY, Z0 + 90.f), FVector(FirstWall, Core.FrontY + Core.Run, Z0 + Half + 90.f), 5.f, 5.f, EMapCollision::None, EMapCull::Small);
		Beam(Kit, Frame, RailLook, FVector(SecondWall, Core.FrontY + Core.Run, Z0 + Half + 90.f), FVector(SecondWall, Core.FrontY, Z0 + FloorHeight + 90.f), 5.f, 5.f, EMapCollision::None,
			EMapCull::Small);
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
		Corridor,
		GreatHall,
		Living,
		Dining,
		Kitchen,
		Bedroom,
		Bath,
		Study,
		Shop,
		Workshop,
		Classroom,
		Office,
		Guest,
		/** A walk-in wardrobe off a suite's bedroom. */
		Dressing,
		/** Shelving and open floor. */
		Store
	};

	bool IsCirculation(ERoom Kind)
	{
		return Kind == ERoom::Hall || Kind == ERoom::Corridor || Kind == ERoom::GreatHall;
	}

	const TCHAR* RoomName(ERoom Kind)
	{
		static const TCHAR* const Names[] = { TEXT("Hall"), TEXT("Corridor"), TEXT("GreatHall"), TEXT("Living"), TEXT("Dining"), TEXT("Kitchen"), TEXT("Bedroom"), TEXT("Bath"),
			TEXT("Study"), TEXT("Shop"), TEXT("Workshop"), TEXT("Classroom"), TEXT("Office"), TEXT("Guest"), TEXT("Dressing"), TEXT("Store") };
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

	/** A doorway between rooms: one player with room to spare, and head high. */
	constexpr float InnerDoorWidth = 110.f;
	constexpr float InnerDoorHeight = 220.f;
	constexpr float InnerWallThickness = 12.f;
	constexpr float CorridorWidth = 180.f;
	/** Upstairs round a great hall's void: room for two to pass. */
	constexpr float GalleryWidth = 220.f;
	/** Narrower than this beside the hall, a strip stays part of the hall rather than becoming a room. */
	constexpr float MinRoomWidth = 250.f;
	/** The stretch of wall a doorway needs: its width and a little wall either side. */
	constexpr float DoorStretch = InnerDoorWidth + 50.f;
	/** A bath carved from a bedroom: as deep as a bath and a basin. */
	constexpr float BathDepth = 240.f;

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
	};

	/** Where a room stands in a plan: what it is for follows from it. */
	struct FRoomPlace
	{
		int32 Floor = 0;
		bool bFront = true;
		bool bLeft = true;
		int32 Column = 0;
		int32 Columns = 1;
		/** One room through from the front wall to the back. */
		bool bThrough = false;
		/** The only row of rooms beside the hall (a side hall's). */
		bool bOnlyZone = false;
	};

	/**
	 * What the room at this place in a plan is for. A home keeps its day rooms below and its bedrooms above (each floor's
	 * bath is added once the floor is planned): the living room at the front with the study behind it, the dining room
	 * across the hall with the kitchen behind it; a one-storey home has its day rooms on one side of the hall and its
	 * bedrooms on the other; a block of flats a flat either side of the stair, its living room and bedroom to the front,
	 * kitchen and bath behind. Over a shop or a workshop the home starts on the floor above.
	 */
	ERoom RoomFor(const FPlanInputs& In, FBuildingSpec::EPlan Plan, const FRoomPlace& Place)
	{
		using EUse = FBuildingSpec::EUse;
		const bool bGround = Place.Floor == 0;
		const bool bFront = Place.bFront;
		switch (In.Use)
		{
		case EUse::Hotel:
		{
			// Below, the lounge by the lobby, then the restaurant, a shop and the restaurant's far end along the front; the
			// kitchen, the offices and a store behind. Guest rooms above.
			static const ERoom FrontRooms[] = { ERoom::Living, ERoom::Dining, ERoom::Shop, ERoom::Dining };
			static const ERoom BackRooms[] = { ERoom::Kitchen, ERoom::Office, ERoom::Store, ERoom::Office };
			return bGround ? (bFront ? FrontRooms[Place.Column % 4] : BackRooms[Place.Column % 4]) : ERoom::Guest;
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
			return bGround && bFront ? ERoom::Office : ERoom::Guest;
		case EUse::Store:
			return ERoom::Store;
		default:
			break;
		}
		if (Plan == FBuildingSpec::EPlan::Corridor && Place.Columns > 1)
		{
			if (bFront)
			{
				return Place.Column % 2 == 0 ? ERoom::Living : ERoom::Bedroom;
			}
			return Place.Column % 2 == 0 ? ERoom::Kitchen : ERoom::Bath;
		}
		const int32 Below = In.bShopFront || In.bWorkTables ? 1 : 0;
		const bool bOneStorey = In.Floors - Below <= 1;
		const bool bDay = Place.Floor <= Below;
		if (!bDay || (bOneStorey && !Place.bLeft && !Place.bOnlyZone))
		{
			return ERoom::Bedroom;
		}
		if (Place.Column > 0)
		{
			// Further from the hall: a library and a salon to the front, an office and a study behind (a one-storey home's
			// bedrooms behind).
			if (!bFront && bOneStorey)
			{
				return ERoom::Bedroom;
			}
			return bFront ? (Place.bLeft ? ERoom::Study : ERoom::Living) : (Place.bLeft ? ERoom::Office : ERoom::Study);
		}
		if (Place.bThrough)
		{
			return Place.bLeft || Place.bOnlyZone ? ERoom::Living : ERoom::Kitchen;
		}
		if (Place.bOnlyZone)
		{
			return bFront ? ERoom::Living : (bOneStorey ? ERoom::Bedroom : ERoom::Kitchen);
		}
		if (Place.bLeft)
		{
			return bFront ? ERoom::Living : (bOneStorey ? ERoom::Kitchen : ERoom::Study);
		}
		return bFront ? ERoom::Dining : ERoom::Kitchen;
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

	/**
	 * A large bedroom against a side wall becomes a suite: the outer half of it a dressing room (to the front) and a bath
	 * (behind), each through a doorway from the bedroom, which keeps the inner half and its own doorway. The split falls
	 * between the room's two windows, so the front keeps its rhythm.
	 */
	void AddSuites(FFloorPlan& Plan, const FPlanInputs& In)
	{
		const int32 Count = Plan.Rooms.Num();
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FRoom Room = Plan.Rooms[Index];
			const FVector2D Size = Room.Box.GetSize();
			const bool bOuterLeft = Room.Box.Min.X <= In.Min.X + 1.f;
			const bool bOuterRight = Room.Box.Max.X >= In.Max.X - 1.f;
			if (Room.Kind != ERoom::Bedroom || Size.X < 600.f || Size.Y < 500.f || bOuterLeft == bOuterRight)
			{
				continue;
			}
			const float Half = static_cast<float>(Room.Box.GetCenter().X);
			if (Room.bHasDoor && (bOuterLeft ? Room.DoorInside.X < Half + 70.f : Room.DoorInside.X > Half - 70.f))
			{
				continue;
			}
			const float X0 = bOuterLeft ? static_cast<float>(Room.Box.Min.X) : Half;
			const float X1 = bOuterLeft ? Half : static_cast<float>(Room.Box.Max.X);
			const float Y0 = static_cast<float>(Room.Box.Min.Y);
			const float Y1 = static_cast<float>(Room.Box.Max.Y);
			const float MidY = (Y0 + Y1) * 0.5f;
			const float Toward = bOuterLeft ? -1.f : 1.f;
			FRoom Dressing = MakeRoom(X0, Y0, X1, MidY, ERoom::Dressing);
			FRoom Bath = MakeRoom(X0, MidY, X1, Y1, ERoom::Bath);
			const int32 Between = AddInnerWall(Plan, false, Half, Y0, Y1);
			AddDoorway(Plan, Between, (Y0 + MidY) * 0.5f, Dressing, Toward);
			AddDoorway(Plan, Between, (MidY + Y1) * 0.5f, Bath, Toward);
			AddInnerWall(Plan, true, MidY, X0, X1);
			Room.Box = bOuterLeft ? FBox2D(FVector2D(Half, Y0), FVector2D(Room.Box.Max)) : FBox2D(FVector2D(Room.Box.Min), FVector2D(Half, Y1));
			Plan.Rooms[Index] = Room;
			Plan.Rooms.Add(Dressing);
			Plan.Rooms.Add(Bath);
		}
	}

	/**
	 * A floor of bedrooms with no bath gets one, entered from a bedroom: the back of the largest bedroom against the back
	 * wall, else the outer end of a long one against a side wall, else the smallest bedroom becomes it.
	 */
	void AddBath(FFloorPlan& Plan, const FPlanInputs& In)
	{
		const bool bHasBath = Plan.Rooms.ContainsByPredicate([](const FRoom& Room) { return Room.Kind == ERoom::Bath; });
		const bool bHasBedroom = Plan.Rooms.ContainsByPredicate([](const FRoom& Room) { return Room.Kind == ERoom::Bedroom; });
		if (bHasBath || !bHasBedroom)
		{
			return;
		}
		constexpr float MinBedroom = 280.f;
		int32 Best = INDEX_NONE;
		bool bAtBack = true;
		for (int32 Index = 0; Index < Plan.Rooms.Num(); ++Index)
		{
			const FRoom& Room = Plan.Rooms[Index];
			const FVector2D Size = Room.Box.GetSize();
			const bool bDoorClear = !Room.bHasDoor || Room.DoorInside.Y < Room.Box.Max.Y - BathDepth - 60.f;
			if (Room.Kind == ERoom::Bedroom && Room.Box.Max.Y >= In.Max.Y - 1.f && Size.Y >= MinBedroom + BathDepth && Size.X >= 200.f && bDoorClear
				&& (Best == INDEX_NONE || RoomArea(Room) > RoomArea(Plan.Rooms[Best])))
			{
				Best = Index;
			}
		}
		if (Best == INDEX_NONE)
		{
			bAtBack = false;
			for (int32 Index = 0; Index < Plan.Rooms.Num(); ++Index)
			{
				const FRoom& Room = Plan.Rooms[Index];
				const FVector2D Size = Room.Box.GetSize();
				const bool bOuterLeft = Room.Box.Min.X <= In.Min.X + 1.f;
				const bool bOuterRight = Room.Box.Max.X >= In.Max.X - 1.f;
				const bool bDoorClear = !Room.bHasDoor
					|| (bOuterLeft ? Room.DoorInside.X > Room.Box.Min.X + BathDepth + 60.f : Room.DoorInside.X < Room.Box.Max.X - BathDepth - 60.f);
				// Of two alike, the one at the back: the bath's small window goes there rather than in the front.
				auto Score = [&](const FRoom& Candidate) { return RoomArea(Candidate) + (Candidate.Box.Max.Y >= In.Max.Y - 1.f ? 0.5f : 0.f); };
				if (Room.Kind == ERoom::Bedroom && bOuterLeft != bOuterRight && Size.X >= MinBedroom + BathDepth && Size.Y >= 200.f && bDoorClear
					&& (Best == INDEX_NONE || Score(Room) > Score(Plan.Rooms[Best])))
				{
					Best = Index;
				}
			}
		}
		if (Best == INDEX_NONE)
		{
			// With a bedroom to spare, a small one given over to the bath: one off the front only if no other will do.
			const int32 Bedrooms = Plan.Rooms.FilterByPredicate([](const FRoom& Room) { return Room.Kind == ERoom::Bedroom; }).Num();
			int32 Smallest = INDEX_NONE;
			for (int32 Pass = 0; Pass < 2 && Smallest == INDEX_NONE; ++Pass)
			{
				for (int32 Index = 0; Index < Plan.Rooms.Num(); ++Index)
				{
					const FRoom& Room = Plan.Rooms[Index];
					const bool bOffFront = Room.Box.Min.Y > In.Min.Y + 1.f;
					if (Room.Kind == ERoom::Bedroom && RoomArea(Room) <= 14.f && (bOffFront || Pass == 1)
						&& (Smallest == INDEX_NONE || RoomArea(Room) < RoomArea(Plan.Rooms[Smallest])))
					{
						Smallest = Index;
					}
				}
			}
			if (Smallest != INDEX_NONE && Bedrooms > 1)
			{
				Plan.Rooms[Smallest].Kind = ERoom::Bath;
			}
			return;
		}
		FRoom Room = Plan.Rooms[Best];
		const float X0 = static_cast<float>(Room.Box.Min.X);
		const float X1 = static_cast<float>(Room.Box.Max.X);
		const float Y0 = static_cast<float>(Room.Box.Min.Y);
		const float Y1 = static_cast<float>(Room.Box.Max.Y);
		FRoom Bath;
		if (bAtBack)
		{
			const float Y = Y1 - BathDepth;
			Bath = MakeRoom(X0, Y, X1, Y1, ERoom::Bath);
			AddDoorway(Plan, AddInnerWall(Plan, true, Y, X0, X1), (X0 + X1) * 0.5f, Bath, 1.f);
			Room.Box.Max.Y = Y;
		}
		else
		{
			const bool bLeft = X0 <= In.Min.X + 1.f;
			const float X = bLeft ? X0 + BathDepth : X1 - BathDepth;
			Bath = MakeRoom(bLeft ? X0 : X, Y0, bLeft ? X : X1, Y1, ERoom::Bath);
			AddDoorway(Plan, AddInnerWall(Plan, false, X, Y0, Y1), (Y0 + Y1) * 0.5f, Bath, bLeft ? -1.f : 1.f);
			if (bLeft)
			{
				Room.Box.Min.X = X;
			}
			else
			{
				Room.Box.Max.X = X;
			}
		}
		Plan.Rooms[Best] = Room;
		Plan.Rooms.Add(Bath);
	}

	/** Every floor's plan for a building's inner box (local cm, inside the outer walls). */
	TArray<FFloorPlan> PlanFloors(const FPlanInputs& In)
	{
		using EPlan = FBuildingSpec::EPlan;
		using EUse = FBuildingSpec::EUse;
		const FVector2D& Min = In.Min;
		const FVector2D& Max = In.Max;
		const float Width = Max.X - Min.X;
		const float Depth = Max.Y - Min.Y;
		EPlan Plan = In.Plan;
		if (Plan == EPlan::Auto)
		{
			Plan = Width >= 1500.f ? EPlan::Corridor : EPlan::CentralHall;
		}
		const bool bGreat = Plan == EPlan::GreatHall;
		const bool bHome = In.Use == EUse::Home;
		// The hall: in front of the stair core and as wide as it; a great hall two fifths of the building's width; on a
		// house with no stair, two metres wide from the front door through to the back.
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
		const bool bCottage = bHome && !In.bStairs && Width < 1000.f && Plan != EPlan::Open && Plan != EPlan::GreatRoom && Plan != EPlan::Corridor;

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
				else if (In.Use == EUse::Store)
				{
					Kind = ERoom::Store;
				}
				Out.Rooms.Add(MakeRoom(Min.X, Min.Y, Max.X, Max.Y, Kind));
				continue;
			}
			if (bCottage)
			{
				// A cottage: the living room across the front; behind it a kitchen, a narrow bath and a bedroom, each off
				// it. A small one (an annex, a hut whose kitchen stands apart) has just the bath and the bedroom.
				const float Split = Min.Y + Depth * 0.55f;
				Out.Rooms.Add(MakeRoom(Min.X, Min.Y, Max.X, Split, ERoom::Living));
				const int32 Across = AddInnerWall(Out, true, Split, Min.X, Max.X);
				constexpr float CottageBath = 200.f;
				TArray<TPair<float, ERoom>> Row;
				if (Width >= 740.f)
				{
					Row = { { (Width - CottageBath) * 0.5f, ERoom::Kitchen }, { CottageBath, ERoom::Bath }, { (Width - CottageBath) * 0.5f, ERoom::Bedroom } };
				}
				else
				{
					Row = { { CottageBath, ERoom::Bath }, { Width - CottageBath, ERoom::Bedroom } };
				}
				float X0 = static_cast<float>(Min.X);
				for (int32 Index = 0; Index < Row.Num(); ++Index)
				{
					const float X1 = X0 + Row[Index].Key;
					FRoom Room = MakeRoom(X0, Split, X1, Max.Y, Row[Index].Value);
					AddDoorway(Out, Across, (X0 + X1) * 0.5f, Room, 1.f);
					Out.Rooms.Add(Room);
					if (Index > 0)
					{
						AddInnerWall(Out, false, X0, Split, Max.Y);
					}
					X0 = X1;
				}
				continue;
			}

			// The zones either side of the hall; a strip too narrow for a room stays part of the hall.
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
				// Too narrow for rooms beside a hall: one room through, for whatever the building is.
				FRoomPlace Whole;
				Whole.Floor = Floor;
				Whole.bThrough = true;
				Whole.bOnlyZone = true;
				Out.Rooms.Add(MakeRoom(Min.X, Min.Y, Max.X, Max.Y, RoomFor(In, Plan, Whole)));
				continue;
			}
			// Upstairs in a home deep enough for it, a bedroom across the front of the hall (over the front door), the
			// landing in front of the core behind it; the stair arrives at its doorway.
			const bool bBoxRoom = !bGround && bHome && bCoreFillsHall && Plan != EPlan::Corridor && CoreFront - FStairCore::Approach - Min.Y >= 250.f;
			const float Landing = bBoxRoom ? CoreFront - FStairCore::Approach : static_cast<float>(Min.Y);
			Out.Rooms.Add(MakeRoom(HallLo, Landing, HallHi, Max.Y, bGreat ? ERoom::GreatHall : ERoom::Hall));
			if (bBoxRoom)
			{
				FRoom BoxRoom = MakeRoom(HallLo, Min.Y, HallHi, Landing, ERoom::Bedroom);
				AddDoorway(Out, AddInnerWall(Out, true, Landing, HallLo, HallHi), In.Core.SecondX(), BoxRoom, -1.f);
				Out.Rooms.Add(BoxRoom);
			}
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
					const float From = FMath::Max(Y0, Landing);
					const float To = FMath::Min(Y1, HallWallEnd);
					if (To - From < DoorStretch)
					{
						return false;
					}
					AddDoorway(Out, HallWall, (From + To) * 0.5f, Room, IntoZone);
					return true;
				};
				const float Target = Plan == EPlan::Corridor ? 450.f : (bGreat ? 800.f : 650.f);
				const int32 Columns = FMath::Max(1, FMath::RoundToInt(ZoneWidth / Target));
				auto ColumnEdge = [&](int32 Column) { return Boundary + IntoZone * ZoneWidth * Column / Columns; };
				FRoomPlace Place;
				Place.Floor = Floor;
				Place.bLeft = Zone.bLeft;
				Place.Columns = Columns;
				Place.bOnlyZone = Zones.Num() == 1;
				if (Columns > 1 && Depth >= 900.f)
				{
					// A corridor from the hall across the zone, rooms in front of it and behind it, each off it.
					const float Middle = FMath::Min(Min.Y + Depth * 0.5f, CoreFront - CorridorWidth * 0.5f - 10.f);
					const float Front = Middle - CorridorWidth * 0.5f;
					const float Back = Middle + CorridorWidth * 0.5f;
					Out.Rooms.Add(MakeRoom(Zone.X0, Front, Zone.X1, Back, ERoom::Corridor));
					Out.Walls[HallWall].Openings.Add(FVector2D(Middle, CorridorWidth - 10.f));
					const int32 FrontWall = AddInnerWall(Out, true, Front, Zone.X0, Zone.X1);
					const int32 BackWall = AddInnerWall(Out, true, Back, Zone.X0, Zone.X1);
					for (int32 Column = 0; Column < Columns; ++Column)
					{
						const float A = ColumnEdge(Column);
						const float B = ColumnEdge(Column + 1);
						if (Column > 0)
						{
							AddInnerWall(Out, false, A, Min.Y, Front);
							AddInnerWall(Out, false, A, Back, Max.Y);
						}
						Place.Column = Column;
						Place.bFront = true;
						FRoom FrontRoom = MakeRoom(A, Min.Y, B, Front, RoomFor(In, Plan, Place));
						AddDoorway(Out, FrontWall, (A + B) * 0.5f, FrontRoom, -1.f);
						Out.Rooms.Add(FrontRoom);
						Place.bFront = false;
						FRoom BackRoom = MakeRoom(A, Back, B, Max.Y, RoomFor(In, Plan, Place));
						AddDoorway(Out, BackWall, (A + B) * 0.5f, BackRoom, 1.f);
						Out.Rooms.Add(BackRoom);
					}
					continue;
				}
				if (Columns > 1 || Depth < 640.f)
				{
					// One row of rooms through from front to back, the first off the hall, each next off the one before.
					Place.bThrough = true;
					for (int32 Column = 0; Column < Columns; ++Column)
					{
						const float A = ColumnEdge(Column);
						const float B = ColumnEdge(Column + 1);
						Place.Column = Column;
						FRoom Room = MakeRoom(A, Min.Y, B, Max.Y, RoomFor(In, Plan, Place));
						if (Column == 0)
						{
							if (!DoorOffHall(Min.Y, Max.Y, Room))
							{
								AddDoorway(Out, HallWall, Min.Y + Depth * 0.35f, Room, IntoZone);
							}
						}
						else
						{
							AddDoorway(Out, AddInnerWall(Out, false, A, Min.Y, Max.Y), Min.Y + Depth * 0.5f, Room, IntoZone);
						}
						Out.Rooms.Add(Room);
					}
					continue;
				}
				// A front room and a back room. The front one's doorway is off the hall (upstairs over a box room, off the
				// landing, so it reaches back to it); the back one's too where the hall wall in front of the core leaves
				// room for it with the front room keeping two fifths of the depth, else it is entered through the front
				// room (a kitchen behind the dining room, a bath behind a bedroom).
				float Split = Min.Y + Depth * 0.5f;
				if (bBoxRoom)
				{
					Split = FMath::Max(Split, Landing + DoorStretch);
				}
				else if (bCoreFillsHall && Split > HallWallEnd - DoorStretch && HallWallEnd - DoorStretch >= Min.Y + Depth * 0.4f)
				{
					Split = HallWallEnd - DoorStretch;
				}
				const int32 Between = AddInnerWall(Out, true, Split, Zone.X0, Zone.X1);
				Place.bFront = true;
				FRoom FrontRoom = MakeRoom(Zone.X0, Min.Y, Zone.X1, Split, RoomFor(In, Plan, Place));
				if (!DoorOffHall(Min.Y, Split, FrontRoom))
				{
					AddDoorway(Out, HallWall, (Min.Y + Split) * 0.5f, FrontRoom, IntoZone);
				}
				Out.Rooms.Add(FrontRoom);
				Place.bFront = false;
				FRoom BackRoom = MakeRoom(Zone.X0, Split, Zone.X1, Max.Y, RoomFor(In, Plan, Place));
				if (!DoorOffHall(Split, FMath::Min(HallWallEnd, Split + 420.f), BackRoom))
				{
					AddDoorway(Out, Between, Boundary + IntoZone * 100.f, BackRoom, 1.f);
					// A room upstairs reached only through a bedroom: the first on the floor its en-suite (a dressing room
					// with the bath behind it, where there is the depth), any other its dressing room.
					if (BackRoom.Kind == ERoom::Bedroom && RoomArea(BackRoom) <= 18.f)
					{
						const bool bFirst = !Out.Rooms.ContainsByPredicate([](const FRoom& Room) { return Room.Kind == ERoom::Bath; });
						if (!bFirst)
						{
							BackRoom.Kind = ERoom::Dressing;
						}
						else if (Max.Y - Split >= 440.f && RoomArea(BackRoom) > 12.f)
						{
							BackRoom.Kind = ERoom::Dressing;
							const float BathFront = static_cast<float>(Max.Y) - BathDepth;
							FRoom Bath = MakeRoom(Zone.X0, BathFront, Zone.X1, Max.Y, ERoom::Bath);
							AddDoorway(Out, AddInnerWall(Out, true, BathFront, Zone.X0, Zone.X1), (Zone.X0 + Zone.X1) * 0.5f, Bath, 1.f);
							BackRoom.Box.Max.Y = BathFront;
							Out.Rooms.Add(Bath);
						}
						else
						{
							BackRoom.Kind = ERoom::Bath;
						}
					}
				}
				Out.Rooms.Add(BackRoom);
			}
		}
		// A home's bedrooms: the large ones made suites, and a bath on every floor of bedrooms.
		if (bHome)
		{
			for (FFloorPlan& FloorPlan : Plans)
			{
				AddSuites(FloorPlan, In);
				AddBath(FloorPlan, In);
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
	 *  - a room one on its own stretch of wall, two over 5.4 m, three over 9 m; a bath one small, high window;
	 *  - a side wall lights a room with no window front or back (a corridor's end), and a room deeper than 8 m;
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
			case ERoom::Corridor:
				Light.Centers.Add((A + B) * 0.5f);
				break;
			case ERoom::Bath:
				if (Length >= 160.f)
				{
					Light.Width = 70.f;
					Light.Bottom = FMath::Max(Sill, 150.f);
					Light.Top = FMath::Min(Head, Light.Bottom + 60.f);
					Light.Centers.Add((A + B) * 0.5f);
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
					const int32 Count = Span >= 900.f ? 3 : (Span >= 540.f ? 2 : (Span >= 200.f ? 1 : 0));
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
	 * over it keeps its own window (a bath its small one); a dressing room or a store goes without. Every window has at
	 * least 40 cm of wall between it and the room's inner walls.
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
					if (Light.Kind == ERoom::Dressing || Light.Kind == ERoom::Store)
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

void IronveilMapBuild::Building(FIronveilMapKit& Kit, const FBuildingSpec& InSpec)
{
	using namespace IronveilMapKitDetail;
	// No building over three floors: towns stay low enough to see across and to tell where shots come from.
	constexpr int32 MaxFloors = 3;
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

	// Plinth down into the ground.
	const float PlinthDepth = Floor0 - (Lowest - 60.f);
	Kit.Box(Frame, Spec.FloorLook, FVector(0.f, 0.f, -PlinthDepth * 0.5f), FVector(W + 20.f, D + 20.f, PlinthDepth));
	float DoorCenter = FMath::Clamp(Spec.DoorAt >= 0.f ? W * Spec.DoorAt : W * (0.35f + 0.3f * Random.FRand()), 160.f, W - 160.f);
	float DoorX = Spec.bShopFront ? 0.f : DoorCenter - W * 0.5f;
	const float FrontDoorWidth = Spec.bShopFront ? W - 160.f : 130.f;
	const FVector2D InnerMin(-W * 0.5f + T, -D * 0.5f + T);
	const FVector2D InnerMax(W * 0.5f - T, D * 0.5f - T);

	// The stair core, when there is an upper floor or a roof to reach.
	const bool bWantsStairs = Spec.bEnterable && (Spec.Floors > 1 || Spec.bRoofAccess);
	// A side hall: the stair against the party wall (or the right-hand wall), the front door into the hall beside it.
	const bool bSideHall = Spec.Plan == FBuildingSpec::EPlan::SideHall && !Spec.bShopFront;
	FStairCore Core = bWantsStairs ? PlanStairCore(InnerMin, InnerMax, FH, DoorX, bSideHall ? (Spec.bFlushLeft && !Spec.bFlushRight ? -1.f : 1.f) : 0.f) : FStairCore();
	if (bWantsStairs && bSideHall && !Core.bValid)
	{
		Core = PlanStairCore(InnerMin, InnerMax, FH, DoorX);
	}
	if (bSideHall && Core.bValid && Core.CenterX != 0.f)
	{
		DoorX = Core.CenterX;
		Core.bFirstOnLeft = true;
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
	const EMapSurface RailLook = Spec.FloorLook == EMapSurface::Wood || Spec.FloorLook == EMapSurface::WoodDark ? EMapSurface::WoodDark : EMapSurface::Metal;
	const EMapSurface CoreLook = Spec.Wall;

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
	const TArray<FFloorPlan> Plans = Spec.bEnterable ? PlanFloors(PlanIn) : TArray<FFloorPlan>();
	// A back door on wide buildings, into the hall or the kitchen (one household's) or another day room against the back
	// wall, never a bedroom or a bath, and clear of the core: opposite the front door where that room allows, else in the
	// middle of its free stretch of wall.
	bool bBackDoor = false;
	float BackDoorX = W * 0.5f - DoorCenter;
	if (Spec.bEnterable && W > 900.f && Spec.bBackDoor && Plans.Num() > 0)
	{
		constexpr float BackDoorHalf = 60.f;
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
	// Inner walls are plastered (a stone or brick house is plastered inside).
	const bool bPlastered = Spec.Wall == EMapSurface::PlasterWhite || Spec.Wall == EMapSurface::PlasterCream || Spec.Wall == EMapSurface::PlasterOchre
		|| Spec.Wall == EMapSurface::PlasterBlue || Spec.Wall == EMapSurface::PlasterMint || Spec.Wall == EMapSurface::PlasterPink || Spec.Wall == EMapSurface::PlasterTerracotta;
	const EMapSurface Inside = bPlastered ? Spec.Wall : EMapSurface::PlasterWhite;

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
		FrontStepsRun = DoorSteps(Kit, Frame, DoorX, FrontFace, -1.f, Spec.FrontStepsWidth > 0.f ? Spec.FrontStepsWidth : FrontDoorWidth + 100.f, Spec.FloorLook);
		if (bBackDoor)
		{
			BackStepsRun = DoorSteps(Kit, Frame, BackDoorX, BackFace, 1.f, 220.f, Spec.FloorLook);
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
	constexpr float UpperDoorWidth = 120.f;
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
			FrontKeep.Add(Spec.bShopFront ? FOpening{ W * 0.5f, W - 160.f, 0.f, 270.f, false } : FOpening{ DoorCenter, 130.f, 0.f, 235.f, false });
			if (bBackDoor)
			{
				BackKeep.Add({ BackDoorX + W * 0.5f, 120.f, 0.f, 235.f, false });
			}
		}
		for (const FUpperDoorway& Doorway : Doorways)
		{
			if (Doorway.Floor == Floor)
			{
				// From the floor itself: no sill to climb.
				FrontKeep.Add({ Doorway.X + W * 0.5f, UpperDoorWidth, 0.f, FMath::Min(225.f, FH - 45.f), false });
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
			// No window where the core stands against the back wall; a small one lights each half landing instead.
			const float CoreMin = Core.CenterX - Core.OuterHalf() - 30.f + W * 0.5f;
			const float CoreMax = Core.CenterX + Core.OuterHalf() + 30.f + W * 0.5f;
			Back.RemoveAll([&](const FOpening& Window)
			{
				return Window.bWindow && Window.Center + Window.Width * 0.5f > CoreMin && Window.Center - Window.Width * 0.5f < CoreMax;
			});
			if (Floor < StairFloors)
			{
				const float Landing = FH * 0.5f;
				Back.Add({ Core.CenterX + W * 0.5f, 80.f, Landing + 70.f, FH - 30.f, true });
			}
		}
		FrontOpenings.Add(bPlanned ? Compose(FrontKeep, FaceWindows(0)) : WindowRow(W, WindowSill, WindowTop, WindowWidth, FrontKeep));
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
		UE_LOG(LogIronveilContent, Verbose, TEXT("Plan|%s|%.1f|%.1f|%.0f|%.0f|%.0f|%d|%.0f|%.0f|%.0f|%.0f|%.0f|%.0f"), *Name, Spec.Center.X, Spec.Center.Y, W, D, T, Spec.Floors, DoorX,
			bBackDoor ? BackDoorX : 99999.f, CoreBox.Min.X, CoreBox.Min.Y, CoreBox.Max.X, CoreBox.Max.Y);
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
	KeepZones.SetNum(Spec.Floors + 1);
	KeepPaths.SetNum(Spec.Floors + 1);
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
			// Both sides of every doorway and a corridor's mouth.
			for (const FInnerWall& Inner : Plans[Floor].Walls)
			{
				for (const FVector2D& Opening : Inner.Openings)
				{
					const float Half = static_cast<float>(Opening.Y) * 0.5f + 30.f;
					Zones.Add(Inner.bAlongX ? FBox2D(FVector2D(Opening.X - Half, Inner.At - 120.f), FVector2D(Opening.X + Half, Inner.At + 120.f))
											: FBox2D(FVector2D(Inner.At - 120.f, Opening.X - Half), FVector2D(Inner.At + 120.f, Opening.X + Half)));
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
	auto IsClear = [&](int32 Floor, const FBox2D& Box)
	{
		for (const FBox2D& Zone : KeepZones[Floor])
		{
			if (Zone.ExpandBy(10.f).Intersect(Box))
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

	for (int32 Floor = 0; Floor < Spec.Floors; ++Floor)
	{
		const float Z0 = Floor * FH;
		if (!Spec.bEnterable)
		{
			continue;
		}
		Wall(Kit, Frame, Spec.Wall, Spec.Trim, -W * 0.5f, W, -D * 0.5f + T * 0.5f, Z0, FH, FrontOpenings[Floor], -1.f);
		Wall(Kit, Frame, Spec.Wall, Spec.Trim, -W * 0.5f, W, D * 0.5f - T * 0.5f, Z0, FH, BackOpenings[Floor], 1.f);
		Wall(Kit, Side, Spec.Wall, Spec.Trim, -D * 0.5f + T, D - 2.f * T, W * 0.5f - T * 0.5f, Z0, FH, LeftOpenings[Floor], 1.f);
		Wall(Kit, Side, Spec.Wall, Spec.Trim, -D * 0.5f + T, D - 2.f * T, -W * 0.5f + T * 0.5f, Z0, FH, RightOpenings[Floor], -1.f);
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
		if (Spec.bShutters)
		{
			// A pair of shutters folded back beside each full window, on the front and the back.
			for (const float Face : { -1.f, 1.f })
			{
				for (const FOpening& Window : Face < 0.f ? FrontOpenings[Floor] : BackOpenings[Floor])
				{
					if (!Window.bWindow || Window.Top - Window.Bottom < 120.f)
					{
						continue;
					}
					const float Leaf = Window.Width * 0.5f;
					for (const float SideSign : { -1.f, 1.f })
					{
						const float X = -W * 0.5f + Window.Center + SideSign * (Window.Width * 0.5f + Leaf * 0.5f + 10.f);
						Kit.Box(Frame, Spec.ShutterLook, FVector(X, Face * (D * 0.5f + 5.f), Z0 + (Window.Bottom + Window.Top) * 0.5f), FVector(Leaf, 5.f, Window.Top - Window.Bottom),
							FQuat::Identity, EMapCollision::None, EMapCull::Prop);
					}
				}
			}
		}
		if (Floor == 0 && !Spec.bShopFront)
		{
			// The front door's frame, and a canopy over it on brackets.
			const float X = DoorX;
			for (const float SideSign : { -1.f, 1.f })
			{
				Kit.Box(Frame, Spec.Trim, FVector(X + SideSign * 73.f, -D * 0.5f - 4.f, Z0 + 120.f), FVector(16.f, 10.f, 240.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
			Kit.Box(Frame, Spec.Trim, FVector(X, -D * 0.5f - 4.f, Z0 + 243.f), FVector(162.f, 10.f, 16.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			if (Spec.bDoorCanopy)
			{
				Kit.Box(Frame, Spec.Roof, FVector(X, -D * 0.5f - 50.f, Z0 + 290.f), FVector(200.f, 110.f, 8.f), FQuat(FVector::ForwardVector, FMath::DegreesToRadians(18.f)),
					EMapCollision::Block, EMapCull::Prop);
				for (const float SideSign : { -1.f, 1.f })
				{
					Kit.Box(Frame, Spec.Trim, FVector(X + SideSign * 90.f, -D * 0.5f - 40.f, Z0 + 262.f), FVector(8.f, 80.f, 8.f), FQuat(FVector::ForwardVector, FMath::DegreesToRadians(-35.f)),
						EMapCollision::None, EMapCull::Small);
				}
			}
		}
		if (Spec.bShopFront && Floor == 0)
		{
			// A rolling shutter half down, and a sign board above the shop.
			Kit.Box(Frame, EMapSurface::TinGrey, FVector(0.f, -D * 0.5f - 6.f, 270.f - 45.f), FVector(W - 160.f, 8.f, 90.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			const EMapSurface Signs[] = { EMapSurface::CanvasRed, EMapSurface::CanvasBlue, EMapSurface::CanvasYellow, EMapSurface::PaintWhite };
			Kit.Box(Frame, Signs[Random.RandRange(0, 3)], FVector(0.f, -D * 0.5f - 14.f, 300.f), FVector(W - 120.f, 10.f, 50.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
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
				Wall(Kit, Inner.bAlongX ? Frame : Side, Inside, Spec.Trim, Inner.Start, Inner.End - Inner.Start, Inner.bAlongX ? Inner.At : -Inner.At, Z0, FH - 20.f, Openings, 1.f,
					InnerWallThickness);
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
			BuildStairCoreStorey(Kit, Frame, Core, Z0, FH, bClimb, CoreLook, Spec.FloorLook, RailLook);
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
			for (int32 Attempt = 0; Attempt < 14; ++Attempt)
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
		auto Sofa = [&](const FMapFrame& At) { FurnitureSofa(Kit, At); };
		auto Bed = [&](const FMapFrame& At) { FurnitureBed(Kit, At); };
		auto Cupboard = [&](const FMapFrame& At, float Length, float Height) { FurnitureCupboard(Kit, At, Length, Height); };
		auto Counter = [&](const FMapFrame& At, float Length) { FurnitureCounter(Kit, At, Length); };
		auto Tub = [&](const FMapFrame& At) { FurnitureTub(Kit, At); };
		auto Desk = [&](const FMapFrame& At) { FurnitureDesk(Kit, At); };
		if (Plans.IsValidIndex(Floor))
		{
			for (const FRoom& Room : Plans[Floor].Rooms)
			{
				const FVector2D RoomMin = Room.Box.Min + FVector2D(InnerWallThickness);
				const FVector2D RoomMax = Room.Box.Max - FVector2D(InnerWallThickness);
				if (IsCirculation(Room.Kind) || RoomMax.X - RoomMin.X < 240.f || RoomMax.Y - RoomMin.Y < 240.f)
				{
					continue;
				}
				const FBox2D Inner(RoomMin, RoomMax);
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
					if (RoomArea(Room) >= 40.f && !Plans[Floor].Rooms.ContainsByPredicate([](const FRoom& Other) { return Other.Kind == ERoom::Kitchen; }))
					{
						// A great room: its kitchen along a wall and its dining table.
						TryPlace([&] { return Against(300.f, 64.f, 2.f); }, [&](const FMapFrame& At) { Counter(At, 300.f); });
						TryPlace([&] { return Free(200.f, 100.f, 150.f); }, [&](const FMapFrame& At) { Table(At, 200.f, 100.f); });
					}
					break;
				case ERoom::Dressing:
					for (int32 Wardrobe = 0; Wardrobe < 2; ++Wardrobe)
					{
						TryPlace([&] { return Against(120.f, 50.f, 3.f); }, [&](const FMapFrame& At) { Cupboard(At, 120.f, 200.f); });
					}
					break;
				case ERoom::Store:
					for (int32 Shelf = 0; Shelf < 3; ++Shelf)
					{
						TryPlace([&] { return Against(240.f, 50.f, 3.f); }, [&](const FMapFrame& At) { Cupboard(At, 240.f, 200.f); });
					}
					break;
				case ERoom::Dining:
					TryPlace([&] { return Free(200.f, 100.f, 120.f); }, [&](const FMapFrame& At) { Table(At, 200.f, 100.f); });
					TryPlace([&] { return Against(160.f, 50.f, 3.f); }, [&](const FMapFrame& At) { Cupboard(At, 160.f, 90.f); });
					break;
				case ERoom::Kitchen:
					TryPlace([&] { return Against(240.f, 64.f, 2.f); }, [&](const FMapFrame& At) { Counter(At, 240.f); });
					TryPlace([&] { return Free(120.f, 80.f, 110.f); }, [&](const FMapFrame& At) { Table(At, 120.f, 80.f); });
					break;
				case ERoom::Bedroom:
				case ERoom::Guest:
					TryPlace([&] { return Against(160.f, 210.f, 2.f); }, Bed);
					TryPlace([&] { return Against(110.f, 50.f, 3.f); }, [&](const FMapFrame& At) { Cupboard(At, 110.f, 190.f); });
					break;
				case ERoom::Bath:
					TryPlace([&] { return Against(165.f, 72.f, 2.f); }, Tub);
					break;
				case ERoom::Study:
				case ERoom::Office:
					TryPlace([&] { return Against(140.f, 70.f, 4.f); }, Desk);
					TryPlace([&] { return Against(180.f, 50.f, 3.f); }, [&](const FMapFrame& At) { Cupboard(At, 180.f, 190.f); });
					if (Room.Kind == ERoom::Office)
					{
						TryPlace([&] { return Against(140.f, 70.f, 4.f); }, Desk);
					}
					break;
				case ERoom::Classroom:
					for (int32 Row = 0; Row < 6; ++Row)
					{
						TryPlace([&] { return Free(120.f, 55.f, 100.f); }, [&](const FMapFrame& At) { Table(At, 120.f, 55.f); });
					}
					TryPlace([&] { return Against(140.f, 70.f, 4.f); }, Desk);
					break;
				case ERoom::Shop:
					for (int32 Shelf = 0; Shelf < 2; ++Shelf)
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

		// The floor above, the flat roof, or the ceiling under a pitched roof (the roof space is closed off), with the
		// core's well cut out where its flights climb through.
		TArray<FBox2D> Holes;
		if (bClimb)
		{
			Holes.Add(Core.Well());
		}
		if (Plans.IsValidIndex(Floor + 1) && Plans[Floor + 1].Void.bIsValid)
		{
			Holes.Add(Plans[Floor + 1].Void);
		}
		SlabWithHoles(Kit, Frame, Spec.FloorLook, InnerMin, InnerMax, Z0 + FH, Holes, 20.f);
		// A plastered ceiling under it (rough sheds and huts show the boards themselves).
		const bool bRough = Spec.FloorLook == EMapSurface::Wood || Spec.FloorLook == EMapSurface::WoodDark || Spec.FloorLook == EMapSurface::Earth;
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
			Kit.Box(Frame, Spec.FloorLook, FVector(Balcony.X, -D * 0.5f - BalconyDepth * 0.5f, Z0 - 10.f), FVector(Length, BalconyDepth, 20.f));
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
	// A band of trim round the building at each floor line: it marks the storeys from far away.
	for (int32 Floor = 1; Floor < Spec.Floors; ++Floor)
	{
		const float Z = Floor * FH;
		// The front's band stops either side of an upper door, so nothing lies across its threshold.
		float BandStart = -W * 0.5f - 8.f;
		auto FrontBand = [&](float X0, float X1)
		{
			if (X1 - X0 > 1.f)
			{
				Kit.Box(Frame, Spec.Trim, FVector((X0 + X1) * 0.5f, -D * 0.5f, Z), FVector(X1 - X0, 16.f, 18.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
		};
		for (const FUpperDoorway& Doorway : Doorways)
		{
			if (Doorway.Floor == Floor)
			{
				FrontBand(BandStart, Doorway.X - UpperDoorWidth * 0.5f);
				BandStart = Doorway.X + UpperDoorWidth * 0.5f;
			}
		}
		FrontBand(BandStart, W * 0.5f + 8.f);
		Kit.Box(Frame, Spec.Trim, FVector(0.f, D * 0.5f, Z), FVector(W + 16.f, 16.f, 18.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Frame, Spec.Trim, FVector(-W * 0.5f, 0.f, Z), FVector(16.f, D, 18.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Frame, Spec.Trim, FVector(W * 0.5f, 0.f, Z), FVector(16.f, D, 18.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	}
	if (!Spec.bEnterable)
	{
		// A closed block: one body with windows on its faces.
		Kit.Box(Frame, Spec.Wall, FVector(0.f, 0.f, Top * 0.5f), FVector(W, D, Top));
		for (int32 Floor = 0; Floor < Spec.Floors; ++Floor)
		{
			const float Z0 = Floor * FH;
			FakeWindows(Kit, Frame, Spec.Trim, -W * 0.5f, W, -D * 0.5f, -1.f, Z0, FH);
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
		// A parapet round the roof: chest-high cover, low enough to vault.
		const float Parapet = 80.f;
		Kit.Box(Frame, Spec.Trim, FVector(0.f, -D * 0.5f + T * 0.5f, Top + Parapet * 0.5f), FVector(W, T, Parapet));
		Kit.Box(Frame, Spec.Trim, FVector(0.f, D * 0.5f - T * 0.5f, Top + Parapet * 0.5f), FVector(W, T, Parapet));
		Kit.Box(Frame, Spec.Trim, FVector(-W * 0.5f + T * 0.5f, 0.f, Top + Parapet * 0.5f), FVector(T, D - 2.f * T, Parapet));
		Kit.Box(Frame, Spec.Trim, FVector(W * 0.5f - T * 0.5f, 0.f, Top + Parapet * 0.5f), FVector(T, D - 2.f * T, Parapet));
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
			constexpr float HutHeight = 270.f;
			const float HutFront = Core.FrontY - FStairCore::Approach;
			const float MinX = Core.CenterX - Core.OuterHalf();
			const float MaxX = Core.CenterX + Core.OuterHalf();
			Hut = FBox2D(FVector2D(MinX, HutFront - T * 0.5f), FVector2D(MaxX, Core.BackY + T));
			BuildStairCoreStorey(Kit, Frame, Core, Top, HutHeight, false, CoreLook, Spec.FloorLook, RailLook);
			for (const float SideSign : { -1.f, 1.f })
			{
				const float X = Core.CenterX + SideSign * (Core.InnerHalf() + FStairCore::SideWall * 0.5f);
				Kit.Box(Frame, CoreLook, FVector(X, (HutFront + Core.FrontY) * 0.5f, Top + HutHeight * 0.5f), FVector(FStairCore::SideWall, Core.FrontY - HutFront, HutHeight));
			}
			// A little thicker than the parapet it stands on, so their faces never share a plane and flicker.
			Kit.Box(Frame, CoreLook, FVector(Core.CenterX, D * 0.5f - T * 0.5f, Top + HutHeight * 0.5f), FVector(MaxX - MinX, T + 2.f, HutHeight));
			Wall(Kit, Frame, CoreLook, Spec.Trim, MinX, MaxX - MinX, HutFront, Top, HutHeight, { { Core.SecondX() - MinX, 100.f, 0.f, 220.f, false } }, -1.f, FStairCore::SideWall);
			const FVector2D First = Core.FirstSide();
			Railing(Kit, Frame, FVector(First.X + 2.f, Core.FrontY - 4.f, Top), FVector(First.Y - 2.f, Core.FrontY - 4.f, Top), RailLook);
			Kit.Box(Frame, Spec.Roof, FVector(Core.CenterX, (HutFront + Core.BackY) * 0.5f, Top + HutHeight + 10.f), FVector(MaxX - MinX + 50.f, Core.BackY - HutFront + 50.f, 20.f));
			DoorStep = FBox2D(FVector2D(Core.SecondX() - 90.f, HutFront - 200.f), FVector2D(Core.SecondX() + 90.f, HutFront));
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
					Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(Spot + FVector(0.f, 0.f, 135.f)), 130.f, 150.f, Frame.Rotation());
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
			PitchedRoof(Kit, RoofFrame, Length, Span, Top, Spec.RoofPitch, RoofLook, Spec.Wall, T, !bAlongDepth && Spec.bFlushLeft, !bAlongDepth && Spec.bFlushRight,
				bAlongDepth && Spec.bFlushRight, bAlongDepth && Spec.bFlushLeft);
			RidgeHeight = Span * 0.5f * FMath::Tan(FMath::DegreesToRadians(Spec.RoofPitch));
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
			UMaterialInterface* WallMaterial = Kit.Art.Surface(Spec.Wall);
			for (const float SideSign : { -1.f, 1.f })
			{
				Kit.Box(RoofFrame, RoofLook, FVector(0.f, SideSign * (Half - Lower * 0.5f + 12.f), Top + LowerRise * 0.5f), FVector(Length + 60.f, LowerLength + 30.f, 10.f),
					FQuat(FVector::ForwardVector, -SideSign * FMath::DegreesToRadians(62.f)));
				Kit.Box(RoofFrame, RoofLook, FVector(0.f, SideSign * (Half - Lower) * 0.5f, Top + LowerRise + UpperRise * 0.5f + 4.f), FVector(Length + 60.f, UpperLength + 14.f, 10.f),
					FQuat(FVector::ForwardVector, -SideSign * FMath::DegreesToRadians(Spec.RoofPitch)));
			}
			for (const float EndSign : { -1.f, 1.f })
			{
				const float X = EndSign * (Length * 0.5f - T * 0.5f);
				Kit.Box(RoofFrame, Spec.Wall, FVector(X, 0.f, Top + LowerRise * 0.5f), FVector(T, 2.f * (Half - Lower), LowerRise));
				for (const float SideSign : { -1.f, 1.f })
				{
					Kit.Mesh(EMapMesh::Prism, FTransform(RoofFrame.Rotation(), RoofFrame.World(FVector(X, SideSign * (Half - Lower), Top)), FVector(T / 100.f, 2.f * Lower / 100.f, LowerRise / 100.f)),
						EMapCollision::Block, EMapCull::Building, WallMaterial);
				}
				Kit.Mesh(EMapMesh::Prism, FTransform(RoofFrame.Rotation(), RoofFrame.World(FVector(X, 0.f, Top + LowerRise)), FVector(T / 100.f, 2.f * (Half - Lower) / 100.f, UpperRise / 100.f)),
					EMapCollision::Block, EMapCull::Building, WallMaterial);
			}
			Kit.Box(RoofFrame, RoofLook, FVector(0.f, 0.f, Top + LowerRise + UpperRise + 8.f), FVector(Length + 60.f, 26.f, 14.f));
			RidgeHeight = LowerRise + UpperRise;
		}
		// Chimneys at the ends of the ridge, standing a little clear of it, with a capping slab: they rise from the
		// ceiling through the closed roof space, never into a room.
		for (int32 Chimney = 0; Chimney < FMath::Min(Spec.Chimneys, 2); ++Chimney)
		{
			const float X = (Chimney == 0 ? 1.f : -1.f) * (Length * 0.5f - 90.f);
			const float Height = RidgeHeight + 130.f;
			Kit.Box(RoofFrame, EMapSurface::BrickRed, FVector(X, Span * 0.12f, Top + 2.f + Height * 0.5f), FVector(70.f, 70.f, Height));
			Kit.Box(RoofFrame, EMapSurface::ConcreteDark, FVector(X, Span * 0.12f, Top + Height + 8.f), FVector(90.f, 90.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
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
		Kit.Box(Frame, Spec.Roof, FVector((MinX + MaxX) * 0.5f, 0.f, Top + Rise * 0.5f + 4.f), FVector(MaxX - MinX, PanelLength, 8.f), FQuat(FVector::ForwardVector, -Pitch));
		// The raised front wall fills up to the roof's high edge, and a wedge on each side wall closes the gap under
		// the slope, so no daylight shows between the walls and the roof.
		Kit.Box(Frame, Spec.Wall, FVector(0.f, -D * 0.5f + T * 0.5f, Top + Rise * 0.5f), FVector(W, T, Rise));
		UMaterialInterface* WallMaterial = Kit.Art.Surface(Spec.Wall);
		for (const float SideSign : { -1.f, 1.f })
		{
			Kit.Mesh(EMapMesh::Wedge, FTransform(Frame.Rotation(), Frame.World(FVector(SideSign * (W * 0.5f - T * 0.5f), 0.f, Top)), FVector(T / 100.f, D / 100.f, Rise / 100.f)),
				EMapCollision::Block, EMapCull::Building, WallMaterial);
		}
		break;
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
		Kit.Box(Frame, EMapSurface::Sandbag, Local + FVector(0.f, 0.f, 15.f + Row * 30.f), FVector(100.f, 50.f, 30.f), FQuat(FVector::UpVector, FMath::DegreesToRadians(LocalYaw)),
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
			Kit.Box(Frame, EMapSurface::Sandbag, From + Dir * ((A + B) * 0.5f) + FVector(0.f, 0.f, 15.f + Row * 30.f), FVector(B - A - 4.f, 50.f, 30.f), Turn, EMapCollision::Block,
				EMapCull::Prop);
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

void IronveilMapBuild::Haystack(FIronveilMapKit& Kit, const FVector& Ground, float Size)
{
	Kit.Cylinder(EMapSurface::Bamboo, Ground + FVector(0.f, 0.f, Size * 0.4f), Size, Size * 0.8f, FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	Kit.Cylinder(EMapSurface::Bamboo, Ground + FVector(0.f, 0.f, Size * 0.95f), Size * 0.65f, Size * 0.3f, FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	Kit.Cylinder(EMapSurface::WoodDark, Ground + FVector(0.f, 0.f, Size * 1.15f), 12.f, 120.f, FQuat::Identity, EMapCollision::None, EMapCull::Small);
}

void IronveilMapBuild::TubeWell(FIronveilMapKit& Kit, const FVector& Ground)
{
	Kit.Box(EMapSurface::Concrete, Ground + FVector(0.f, 0.f, 4.f), FVector(160.f, 160.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
	Kit.Cylinder(EMapSurface::PaintGreen, Ground + FVector(0.f, 0.f, 50.f), 14.f, 90.f, FQuat::Identity, EMapCollision::None, EMapCull::Small);
	Kit.Box(EMapSurface::PaintGreen, Ground + FVector(0.f, 25.f, 92.f), FVector(10.f, 60.f, 8.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
}

void IronveilMapBuild::FurnitureTable(FIronveilMapKit& Kit, const FMapFrame& At, float Length, float Width)
{
	Kit.Box(At, EMapSurface::Wood, FVector(0.f, 0.f, 74.f), FVector(Length, Width, 6.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	for (const FVector2D& Leg : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(-1, 1), FVector2D(1, 1) })
	{
		Kit.Box(At, EMapSurface::Wood, FVector(Leg.X * (Length * 0.5f - 8.f), Leg.Y * (Width * 0.5f - 8.f), 36.f), FVector(6.f, 6.f, 72.f), FQuat::Identity, EMapCollision::None,
			EMapCull::Small);
	}
}

void IronveilMapBuild::FurnitureSofa(FIronveilMapKit& Kit, const FMapFrame& At)
{
	Kit.Box(At, EMapSurface::CanvasBlue, FVector(0.f, -5.f, 22.f), FVector(200.f, 85.f, 44.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	Kit.Box(At, EMapSurface::CanvasBlue, FVector(0.f, 33.f, 55.f), FVector(200.f, 20.f, 66.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
}

void IronveilMapBuild::FurnitureBed(FIronveilMapKit& Kit, const FMapFrame& At)
{
	Kit.Box(At, EMapSurface::PaintWhite, FVector(0.f, -5.f, 25.f), FVector(150.f, 200.f, 50.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	Kit.Box(At, EMapSurface::WoodDark, FVector(0.f, 100.f, 50.f), FVector(160.f, 8.f, 100.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
}

void IronveilMapBuild::FurnitureCupboard(FIronveilMapKit& Kit, const FMapFrame& At, float Length, float Height)
{
	Kit.Box(At, EMapSurface::WoodDark, FVector(0.f, 0.f, Height * 0.5f), FVector(Length, 50.f, Height), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
}

void IronveilMapBuild::FurnitureCounter(FIronveilMapKit& Kit, const FMapFrame& At, float Length)
{
	Kit.Box(At, EMapSurface::PaintWhite, FVector(0.f, 0.f, 44.f), FVector(Length, 60.f, 88.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	Kit.Box(At, EMapSurface::WoodDark, FVector(0.f, -2.f, 90.f), FVector(Length + 4.f, 64.f, 4.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
}

void IronveilMapBuild::FurnitureTub(FIronveilMapKit& Kit, const FMapFrame& At)
{
	Kit.Box(At, EMapSurface::PaintWhite, FVector(0.f, 0.f, 28.f), FVector(165.f, 72.f, 56.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
}

void IronveilMapBuild::FurnitureDesk(FIronveilMapKit& Kit, const FMapFrame& At)
{
	Kit.Box(At, EMapSurface::Wood, FVector(0.f, 0.f, 74.f), FVector(140.f, 70.f, 4.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	for (const float End : { -1.f, 1.f })
	{
		Kit.Box(At, EMapSurface::WoodDark, FVector(End * 64.f, 0.f, 36.f), FVector(6.f, 64.f, 72.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
	}
}

void IronveilMapBuild::PitchedRoof(FIronveilMapKit& Kit, const FMapFrame& Frame, float Length, float Span, float Top, float PitchDegrees, EMapSurface RoofLook, EMapSurface WallLook, float WallThicknessCm,
	bool bFlushMinX, bool bFlushMaxX, bool bFlushMinY, bool bFlushMaxY)
{
	constexpr float Overhang = 45.f;
	constexpr float PanelThickness = 12.f;
	const float Pitch = FMath::DegreesToRadians(PitchDegrees);
	const float Rise = Span * 0.5f * FMath::Tan(Pitch);
	// Along the ridge the roof overhangs both gable ends, but stops flush where a neighbour stands against one.
	const float MinX = -Length * 0.5f - (bFlushMinX ? 0.f : Overhang);
	const float MaxX = Length * 0.5f + (bFlushMaxX ? 0.f : Overhang);
	for (const float SideSign : { -1.f, 1.f })
	{
		// Each slope's top edge meets the ridge over the middle; the eaves hang Overhang past the wall (or end over
		// the wall's face where it stands against a neighbour).
		const bool bFlush = SideSign < 0.f ? bFlushMinY : bFlushMaxY;
		const float Half = Span * 0.5f + (bFlush ? 0.f : Overhang);
		const float PanelLength = Half / FMath::Cos(Pitch);
		const FVector Center((MinX + MaxX) * 0.5f, SideSign * Half * 0.5f, Top + Rise - Half * 0.5f * FMath::Tan(Pitch) + PanelThickness * 0.5f);
		Kit.Box(Frame, RoofLook, Center, FVector(MaxX - MinX, PanelLength + 6.f, PanelThickness), FQuat(FVector::ForwardVector, -SideSign * Pitch));
	}
	Kit.Box(Frame, RoofLook, FVector((MinX + MaxX) * 0.5f, 0.f, Top + Rise + PanelThickness), FVector(MaxX - MinX, 26.f, 16.f));
	// The gable ends: solid triangles as thick as the wall, in the wall's own look.
	UMaterialInterface* WallMaterial = Kit.Art.Surface(WallLook);
	for (const float EndSign : { -1.f, 1.f })
	{
		const FVector Base = Frame.World(FVector(EndSign * (Length * 0.5f - WallThicknessCm * 0.5f), 0.f, Top));
		Kit.Mesh(EMapMesh::Prism, FTransform(Frame.Rotation(), Base, FVector(WallThicknessCm / 100.f, Span / 100.f, Rise / 100.f)), EMapCollision::Block, EMapCull::Building, WallMaterial);
	}
}

void IronveilMapBuild::StairTower(FIronveilMapKit& Kit, const FVector2D& CenterMetres, float Yaw, float Height, EMapSurface Walls, EMapSurface Roof, ELootTier Loot, int32 Seed)
{
	using namespace IronveilMapKitDetail;
	FRandomStream Random(Seed);
	constexpr float T = WallThickness;
	/** Each flight two players wide, a corner landing as wide again at each end of it. */
	constexpr float Lane = 180.f;
	constexpr int32 StepsPerFlight = 10;
	constexpr float Inner = Lane + StepsPerFlight * StepDepth * 0.5f;
	constexpr float Outer = (Inner + T) * 2.f;
	constexpr float FlightRise = StepsPerFlight * StepRise;
	float Lowest = 0.f;
	const float Highest = GroundUnder(Kit, CenterMetres, Yaw, Outer, Outer, Lowest);
	const float Floor0 = Highest + 15.f;
	const FVector2D CenterWorld = FIronveilMapGeography::ToWorld2D(CenterMetres);
	const FMapFrame Frame(FVector(CenterWorld.X, CenterWorld.Y, Floor0), Yaw);
	Kit.Footprint(CenterMetres, FVector2D(Outer / 200.f), Yaw, FLinearColor(0.55f, 0.52f, 0.48f));
	const EMapSurface RailLook = Walls == EMapSurface::Wood ? EMapSurface::WoodDark : EMapSurface::Metal;

	const int32 Flights = FMath::Max(2, FMath::CeilToInt(Height / FlightRise));
	const float Deck = Flights * FlightRise;
	Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(0.f, 0.f, (Lowest - 60.f - Floor0) * 0.5f), FVector(Outer + 20.f, Outer + 20.f, Floor0 - Lowest + 60.f));

	// Walls with a door low on the left (-X) side and slit windows up each side. The side frame's Y runs toward -X.
	const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
	for (int32 Level = 0; Level * FlightRise * 2.f < Deck; ++Level)
	{
		const float Z0 = Level * FlightRise * 2.f;
		const float Span = FMath::Min(FlightRise * 2.f, Deck - Z0);
		const TArray<FOpening> Slit = { { Outer * 0.5f, 60.f, Span * 0.4f, Span * 0.4f + 90.f, false } };
		const TArray<FOpening> Door = { { Outer * 0.5f - T, 130.f, 0.f, 235.f, false } };
		Wall(Kit, Frame, Walls, Walls, -Outer * 0.5f, Outer, -Outer * 0.5f + T * 0.5f, Z0, Span, Slit, -1.f);
		Wall(Kit, Frame, Walls, Walls, -Outer * 0.5f, Outer, Outer * 0.5f - T * 0.5f, Z0, Span, Slit, 1.f);
		Wall(Kit, Side, Walls, Walls, -Outer * 0.5f + T, Outer - 2.f * T, Outer * 0.5f - T * 0.5f, Z0, Span, Level == 0 ? Door : Slit, 1.f);
		Wall(Kit, Side, Walls, Walls, -Outer * 0.5f + T, Outer - 2.f * T, -Outer * 0.5f + T * 0.5f, Z0, Span, Slit, -1.f);
	}
	// Steps up to the door from the ground outside it.
	auto GroundAt = [&](const FMapFrame& In, const FVector2D& Local)
	{
		const FVector World = In.World(FVector(Local.X, Local.Y, 0.f));
		return Kit.Geography.HeightAt(FIronveilMapGeography::FromWorld2D(FVector2D(World))) - Floor0;
	};
	const float DoorFace = Outer * 0.5f + 10.f;
	const float DoorRise = -GroundAt(Side, FVector2D(0.f, DoorFace + 100.f));
	const float DoorSteps = EntranceSteps(Kit, Side, 0.f, DoorFace, 1.f, 230.f, DoorRise, EMapSurface::ConcreteDark);

	// Flights round the inside along the walls, each a lane wide, with a landing in each corner. Flight N runs along
	// side N % 4 from one corner to the next; Inward points from that wall toward the middle, open down the shaft,
	// so a railing runs along every flight's inner edge (the railings of one flight and the next meet at the inner
	// corner of the landing between them).
	const FVector2D Corners[4] = { FVector2D(-Inner, -Inner), FVector2D(Inner, -Inner), FVector2D(Inner, Inner), FVector2D(-Inner, Inner) };
	auto SideOf = [&](int32 Flight, FVector2D& OutFrom, FVector2D& OutAlong, FVector2D& OutInward)
	{
		const int32 SideIndex = Flight % 4;
		OutFrom = Corners[SideIndex];
		OutAlong = (Corners[(SideIndex + 1) % 4] - OutFrom).GetSafeNormal();
		OutInward = FVector2D(-OutAlong.Y, OutAlong.X);
	};
	TArray<FVector> Way;
	const float WayOut = DoorFace + DoorSteps + 70.f;
	Way.Add(Side.World(FVector(0.f, WayOut, GroundAt(Side, FVector2D(0.f, WayOut)))));
	Way.Add(Frame.World(FVector(-Inner + Lane * 0.5f, 0.f, 0.f)));
	Way.Add(Frame.World(FVector(-Inner + Lane * 0.5f, -Inner + Lane * 0.5f, 0.f)));
	for (int32 Flight = 0; Flight < Flights; ++Flight)
	{
		FVector2D From;
		FVector2D Along;
		FVector2D Inward;
		SideOf(Flight, From, Along, Inward);
		const float Base = Flight * FlightRise;
		const FVector Size(FMath::Abs(Along.X) > 0.5f ? StepDepth : Lane, FMath::Abs(Along.X) > 0.5f ? Lane : StepDepth, 40.f);
		for (int32 Step = 1; Step <= StepsPerFlight; ++Step)
		{
			const FVector2D Spot = From + Along * (Lane + StepDepth * (Step - 0.5f)) + Inward * (Lane * 0.5f);
			Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(Spot.X, Spot.Y, Base + StepRise * Step - 20.f), Size, FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		// In a frame turned along the flight (its Y being Inward), from the foot of the first step to the head of the last.
		const FMapFrame Run = Frame.Child(FVector(From.X, From.Y, Base), FMath::RadiansToDegrees(FMath::Atan2(Along.Y, Along.X)));
		Railing(Kit, Run, FVector(Lane, Lane - 4.f, StepRise), FVector(Lane + StepsPerFlight * StepDepth, Lane - 4.f, FlightRise), RailLook);
		const FVector2D To = From + Along * (Inner * 2.f);
		const FVector2D Landing = To - Along * (Lane * 0.5f) + Inward * (Lane * 0.5f);
		if (Flight < Flights - 1)
		{
			// The corner the flight arrives in.
			Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(Landing.X, Landing.Y, Base + FlightRise - 15.f), FVector(Lane, Lane, 30.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
		}
		Way.Add(Frame.World(FVector(Landing.X, Landing.Y, Base + FlightRise)));
	}

	// The lookout: a deck open over the last flight (but not the corner it arrives in), railed along the opening's
	// edge, a parapet, corner posts and a roof.
	FVector2D From;
	FVector2D Along;
	FVector2D Inward;
	SideOf(Flights - 1, From, Along, Inward);
	FBox2D Well(ForceInit);
	Well += From;
	Well += From + Inward * Lane;
	Well += From + Along * (Inner * 2.f - Lane);
	Well += From + Along * (Inner * 2.f - Lane) + Inward * Lane;
	Slab(Kit, Frame, EMapSurface::ConcreteDark, FVector2D(-Inner), FVector2D(Inner), Deck, Well);
	{
		const FMapFrame Top = Frame.Child(FVector(From.X, From.Y, Deck), FMath::RadiansToDegrees(FMath::Atan2(Along.Y, Along.X)));
		Railing(Kit, Top, FVector(0.f, Lane + 3.f, 0.f), FVector(Inner * 2.f - Lane, Lane + 3.f, 0.f), RailLook);
	}
	const float Parapet = 100.f;
	Kit.Box(Frame, Walls, FVector(0.f, -Outer * 0.5f + T * 0.5f, Deck + Parapet * 0.5f), FVector(Outer, T, Parapet));
	Kit.Box(Frame, Walls, FVector(0.f, Outer * 0.5f - T * 0.5f, Deck + Parapet * 0.5f), FVector(Outer, T, Parapet));
	Kit.Box(Frame, Walls, FVector(-Outer * 0.5f + T * 0.5f, 0.f, Deck + Parapet * 0.5f), FVector(T, Outer - 2.f * T, Parapet));
	Kit.Box(Frame, Walls, FVector(Outer * 0.5f - T * 0.5f, 0.f, Deck + Parapet * 0.5f), FVector(T, Outer - 2.f * T, Parapet));
	for (const FVector2D& Corner : { FVector2D(-1.f, -1.f), FVector2D(1.f, -1.f), FVector2D(1.f, 1.f), FVector2D(-1.f, 1.f) })
	{
		Kit.Box(Frame, Walls, FVector(Corner.X * (Outer * 0.5f - 15.f), Corner.Y * (Outer * 0.5f - 15.f), Deck + 150.f), FVector(30.f, 30.f, 300.f));
	}
	Kit.Box(Frame, Roof, FVector(0.f, 0.f, Deck + 310.f), FVector(Outer + 80.f, Outer + 80.f, 20.f));
	Kit.Loot(Frame.World(FVector(0.f, 0.f, Deck)), Loot, Random);
	Kit.Loot(Frame.World(FVector(60.f, 0.f, 0.f)), Loot, Random);
	{
		// Off the last landing straight in from its wall to the middle line, then along it to the middle: never over
		// the well beside the last flight.
		const FVector2D Off = From + Along * (Inner * 2.f - Lane * 0.5f) + Inward * Inner;
		Way.Add(Frame.World(FVector(Off.X, Off.Y, Deck)));
	}
	Way.Add(Frame.World(FVector(0.f, 0.f, Deck)));
	// Inside, from the foot of the first flight to the lookout: two abreast (the door is one player wide).
	TArray<FVector> Abreast(Way.GetData() + 1, Way.Num() - 1);
	Kit.Route(PlaceName(TEXT("Stair tower"), CenterMetres) + TEXT(": up to the lookout, two abreast"), MoveTemp(Abreast));
	Kit.Route(PlaceName(TEXT("Stair tower"), CenterMetres) + TEXT(": in and up to the lookout"), MoveTemp(Way));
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
	Kit.Box(Frame, Roof, FVector(0.f, 0.f, (FrontTop + Height) * 0.5f + 28.f), FVector(Width + 70.f, PanelLength, 5.f), FQuat(FVector::ForwardVector, -Pitch), EMapCollision::Block, EMapCull::Prop);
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

void IronveilMapBuild::Vehicle(FIronveilMapKit& Kit, const FVector& Location, float Yaw, bool bBus, int32 Seed)
{
	FRandomStream Random(Seed);
	const FMapFrame Frame(Location, Yaw);
	// Where it stands on a road, the road walks go round it.
	Kit.AddRoadObstacle(FIronveilMapGeography::FromWorld2D(FVector2D(Location)), bBus ? FVector2D(6.0, 1.6) : FVector2D(3.5, 1.4), Yaw);
	const FQuat WheelTurn(FVector::ForwardVector, PI * 0.5f);
	auto Wheel = [&](float X, float Y)
	{
		Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(FVector(X, Y, 50.f)), 100.f, 30.f, Frame.Rotation(WheelTurn), EMapCollision::Block, EMapCull::Prop);
	};
	if (bBus)
	{
		const EMapSurface Bodies[] = { EMapSurface::CanvasRed, EMapSurface::CanvasBlue, EMapSurface::TinGreen, EMapSurface::PlasterCream };
		const EMapSurface Body = Bodies[Random.RandRange(0, 3)];
		Kit.Box(Frame, Body, FVector(0.f, 0.f, 175.f), FVector(1100.f, 250.f, 250.f));
		Kit.Box(Frame, EMapSurface::Window, FVector(0.f, 0.f, 215.f), FVector(1060.f, 254.f, 80.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Frame, EMapSurface::Window, FVector(552.f, 0.f, 210.f), FVector(6.f, 220.f, 110.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		for (const float X : { -380.f, 380.f })
		{
			Wheel(X, -110.f);
			Wheel(X, 110.f);
		}
		Kit.Marks.AddRect(FIronveilMapGeography::FromWorld2D(FVector2D(Location)), FVector2D(5.5, 1.25), 90.f - Yaw, FLinearColor(0.75f, 0.35f, 0.25f));
		return;
	}
	const EMapSurface Cabs[] = { EMapSurface::CanvasYellow, EMapSurface::CanvasBlue, EMapSurface::TinRed, EMapSurface::TinGreen };
	Kit.Box(Frame, EMapSurface::ConcreteDark, FVector(-40.f, 0.f, 70.f), FVector(680.f, 220.f, 40.f));
	Kit.Box(Frame, Cabs[Random.RandRange(0, 3)], FVector(240.f, 0.f, 175.f), FVector(160.f, 230.f, 180.f));
	Kit.Box(Frame, EMapSurface::Window, FVector(322.f, 0.f, 205.f), FVector(6.f, 200.f, 70.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	const EMapSurface Loads[] = { EMapSurface::CanvasYellow, EMapSurface::TinRust, EMapSurface::WoodDark, EMapSurface::CanvasRed };
	Kit.Box(Frame, Loads[Random.RandRange(0, 3)], FVector(-130.f, 0.f, 200.f), FVector(440.f, 236.f, 220.f));
	for (const float X : { -260.f, -120.f, 240.f })
	{
		Wheel(X, -100.f);
		Wheel(X, 100.f);
	}
	Kit.Marks.AddRect(FIronveilMapGeography::FromWorld2D(FVector2D(Location)), FVector2D(3.4, 1.15), 90.f - Yaw, FLinearColor(0.7f, 0.62f, 0.3f));
}

void IronveilMapBuild::Rickshaw(FIronveilMapKit& Kit, const FVector& Location, float Yaw, int32 Seed)
{
	FRandomStream Random(Seed);
	const FMapFrame Frame(Location, Yaw);
	const FQuat WheelTurn(FVector::ForwardVector, PI * 0.5f);
	const EMapSurface Hoods[] = { EMapSurface::CanvasRed, EMapSurface::CanvasBlue, EMapSurface::CanvasYellow };
	Kit.Box(Frame, EMapSurface::Metal, FVector(0.f, 0.f, 45.f), FVector(220.f, 12.f, 10.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
	Kit.Box(Frame, EMapSurface::CanvasRed, FVector(-50.f, 0.f, 85.f), FVector(70.f, 110.f, 25.f), FQuat::Identity, EMapCollision::Block, EMapCull::Small);
	// Its frame, wheels and hood are thin, but no one walks through a rickshaw.
	Kit.Box(Frame, EMapSurface::Metal, FVector(10.f, 0.f, 100.f), FVector(240.f, 120.f, 200.f), FQuat::Identity, EMapCollision::Railing, EMapCull::Small);
	Kit.Reserve(FIronveilMapGeography::FromWorld2D(FVector2D(Location)), FVector2D(1.3, 0.7), Yaw, 0.3);
	Kit.Box(Frame, Hoods[Random.RandRange(0, 2)], FVector(-60.f, 0.f, 160.f), FVector(60.f, 116.f, 90.f), FQuat(FVector::RightVector, 0.25f), EMapCollision::None, EMapCull::Small);
	for (const FVector& Hub : { FVector(-50.f, -60.f, 35.f), FVector(-50.f, 60.f, 35.f), FVector(100.f, 0.f, 35.f) })
	{
		Kit.Cylinder(EMapSurface::PaintBlack, Frame.World(Hub), 70.f, 6.f, Frame.Rotation(WheelTurn), EMapCollision::None, EMapCull::Small);
	}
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
	Out.Add({ TEXT("Towers and masts"), TEXT("Stair tower, concrete"), FVector2D(8.0, 8.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		StairTower(Kit, Center, 0.f, 1200.f, EMapSurface::Concrete, EMapSurface::TinRust, ELootTier::Good, 6110);
	} });
	Out.Add({ TEXT("Towers and masts"), TEXT("Stair tower, timber"), FVector2D(8.0, 8.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		StairTower(Kit, Center, 0.f, 1500.f, EMapSurface::Wood, EMapSurface::TinGreen, ELootTier::Medium, 6111);
	} });
	for (int32 Seed = 0; Seed < 3; ++Seed)
	{
		Out.Add({ TEXT("Vehicles, boats and aircraft"), FString::Printf(TEXT("Truck, look %d"), Seed + 1), FVector2D(10.0, 4.0), [Seed](FIronveilMapKit& Kit, const FVector2D& Center)
		{
			Vehicle(Kit, Kit.Geography.GroundAt(Center), 0.f, false, 6120 + Seed);
		} });
	}
	for (int32 Seed = 0; Seed < 2; ++Seed)
	{
		Out.Add({ TEXT("Vehicles, boats and aircraft"), FString::Printf(TEXT("Bus, look %d"), Seed + 1), FVector2D(12.0, 4.0), [Seed](FIronveilMapKit& Kit, const FVector2D& Center)
		{
			Vehicle(Kit, Kit.Geography.GroundAt(Center), 0.f, true, 6130 + Seed);
		} });
	}
	Out.Add({ TEXT("Vehicles, boats and aircraft"), TEXT("Cycle rickshaw"), FVector2D(3.0, 2.0), [](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Rickshaw(Kit, Kit.Geography.GroundAt(Center), 0.f, 6140);
	} });
	for (const EMapSurface Look : { EMapSurface::ContainerRed, EMapSurface::ContainerBlue, EMapSurface::ContainerGreen, EMapSurface::ContainerOrange, EMapSurface::ContainerGrey })
	{
		Out.Add({ TEXT("Props"), TEXT("Shipping container"), FVector2D(7.0, 3.5), [Look](FIronveilMapKit& Kit, const FVector2D& Center)
		{
			Container(Kit, Kit.Geography.GroundAt(Center), 0.f, Look);
		} });
	}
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
	Out.Add({ TEXT("Stairs, railings, walls and fences"), TEXT("Wall with a door and a window"), FVector2D(8.0, 2.0), [Frame](FIronveilMapKit& Kit, const FVector2D& Center)
	{
		Wall(Kit, Frame(Kit, Center), EMapSurface::PlasterCream, EMapSurface::PaintWhite, -400.f, 800.f, 0.f, 0.f, 300.f,
			{ { 220.f, 130.f, 0.f, 235.f, false }, { 560.f, 130.f, 90.f, 220.f, true } }, -1.f);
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
	Out.Add({ TEXT("Furniture"), TEXT("Shelves"), FVector2D(3.0, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureCupboard(Kit, Frame(Kit, Center), 240.f, 200.f); } });
	Out.Add({ TEXT("Furniture"), TEXT("Sideboard"), FVector2D(2.5, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureCupboard(Kit, Frame(Kit, Center), 160.f, 90.f); } });
	Out.Add({ TEXT("Furniture"), TEXT("Kitchen counter"), FVector2D(3.5, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureCounter(Kit, Frame(Kit, Center), 240.f); } });
	Out.Add({ TEXT("Furniture"), TEXT("Bath tub"), FVector2D(2.5, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureTub(Kit, Frame(Kit, Center)); } });
	Out.Add({ TEXT("Furniture"), TEXT("Desk"), FVector2D(2.0, 1.5), [Frame](FIronveilMapKit& Kit, const FVector2D& Center) { FurnitureDesk(Kit, Frame(Kit, Center)); } });
}

#include "IronveilMapKit.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Core/IronveilCollision.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapGeography.h"
#include "Items/ItemPickup.h"

namespace
{
	constexpr double CellMetres = 200.0;
	constexpr double ReserveCellMetres = 50.0;
	// Windows run from 85 cm to 2.5 m and are 1.3 m wide, so a player can vault in and out through them (tucked, the
	// body is 1.2 m tall; see UIronveilCharacterMovementComponent's vault).
	constexpr float WindowSill = 85.f;
	constexpr float WindowHead = 250.f;
	constexpr float WindowWidth = 130.f;
	/** Pickups float this far above what they rest on. */
	constexpr float PickupHeight = 45.f;
	/** Map loot comes back this long after it is taken (the elimination modes; the battle royale will not refill). */
	constexpr float PickupRespawnSeconds = 90.f;
	/** PlayerStart capsules are centred about this far above the floor. */
	constexpr float SpawnHeight = 100.f;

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
}

void FIronveilMapKit::Route(const FString& Name, TArray<FVector> Points)
{
	if (Points.Num() >= 2)
	{
		Routes.Add({ Name, MoveTemp(Points) });
	}
}

void FIronveilMapKit::Pickup(const FVector& FloorLocation, TSubclassOf<UItemDefinition> Item, int32 Count)
{
	Pickups.Add({ FloorLocation + FVector(0.f, 0.f, PickupHeight), Item, Count });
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

void FIronveilMapKit::Loot(const FVector& FloorLocation, ELootTier Tier, FRandomStream& Random, ELootTheme Theme)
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
			const FVector Offset(Random.FRandRange(-45.f, 45.f), Random.FRandRange(-45.f, 45.f), 0.f);
			Pickup(FloorLocation + Offset, Entry->Item, Entry->Count);
			// A weapon comes with a box of its rounds beside it.
			if (const UWeaponDefinition* Weapon = Cast<UWeaponDefinition>(Entry->Item->GetDefaultObject()))
			{
				if (Weapon->AmmoType)
				{
					Pickup(FloorLocation + Offset + FVector(45.f, 0.f, 0.f), Weapon->AmmoType, FMath::Max(Weapon->Firing.MagazineSize * 2, 10));
				}
			}
			break;
		}
	}
}

void FIronveilMapKit::Spawn(const FVector& FloorLocation, float Yaw, FName Tag)
{
	Spawns.Add({ FloorLocation + FVector(0.f, 0.f, SpawnHeight), Yaw, Tag });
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
		Pickup->SetContents(Contents, PickupRespawnSeconds);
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
	constexpr float StairWidth = 110.f;
	constexpr float StepRise = 20.f;
	constexpr float StepDepth = 28.f;
	/** Clear floor before a flight's first step and past its last: room for a player (68 cm across) to turn on and off it. */
	constexpr float StairLanding = 110.f;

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
		for (const FOpening& Window : WindowRow(Length, WindowSill, Head, WindowWidth, {}))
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
		if (Opening.bWindow)
		{
			// A sill sticking out a little under the window and a lintel over it.
			Kit.Box(Frame, Trim, FVector(Start + (Left + Right) * 0.5f, Y + Outward * 6.f, Z0 + Opening.Bottom - 4.f), FVector(Right - Left + 16.f, Thickness + 12.f, 8.f),
				FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			Kit.Box(Frame, Trim, FVector(Start + (Left + Right) * 0.5f, Y + Outward * 4.f, Z0 + Opening.Top + 7.f), FVector(Right - Left + 24.f, Thickness + 8.f, 14.f),
				FQuat::Identity, EMapCollision::None, EMapCull::Prop);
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

void IronveilMapBuild::Building(FIronveilMapKit& Kit, const FBuildingSpec& InSpec)
{
	using namespace IronveilMapKitDetail;
	// No building over three floors: towns stay low enough to see across and to tell where shots come from.
	constexpr int32 MaxFloors = 3;
	FBuildingSpec Spec = InSpec;
	Spec.Floors = FMath::Clamp(Spec.Floors, 1, MaxFloors);
	FRandomStream Random(Spec.Seed);
	const float W = Spec.Width;
	const float D = Spec.Depth;
	const float T = WallThickness;
	const float FH = Spec.FloorHeight;
	float Lowest = 0.f;
	const float Highest = GroundUnder(Kit, Spec.Center, Spec.Yaw, W, D, Lowest);
	const float Floor0 = Highest + 25.f;
	const FVector2D CenterWorld = FIronveilMapGeography::ToWorld2D(Spec.Center);
	const FMapFrame Frame(FVector(CenterWorld.X, CenterWorld.Y, Floor0), Spec.Yaw);
	Kit.Footprint(Spec.Center, FVector2D(W, D) / 200.0, Spec.Yaw, Spec.MapColor);
	const FString Name = PlaceName(Spec.Label, Spec.Center);
	/** The ground under a local point, in local height (below the floor is negative). */
	auto GroundAt = [&](const FVector2D& Local)
	{
		const FVector World = Frame.World(FVector(Local.X, Local.Y, 0.f));
		return Kit.Geography.HeightAt(FIronveilMapGeography::FromWorld2D(FVector2D(World))) - Floor0;
	};

	// Plinth down into the ground.
	const float PlinthDepth = Floor0 - (Lowest - 60.f);
	Kit.Box(Frame, Spec.FloorLook, FVector(0.f, 0.f, -PlinthDepth * 0.5f), FVector(W + 20.f, D + 20.f, PlinthDepth));
	const float DoorCenter = FMath::Clamp(Spec.DoorAt >= 0.f ? W * Spec.DoorAt : W * (0.35f + 0.3f * Random.FRand()), 160.f, W - 160.f);
	const float DoorX = Spec.bShopFront ? 0.f : DoorCenter - W * 0.5f;
	const float DoorWidth = Spec.bShopFront ? W - 160.f : 130.f;
	const bool bBackDoor = Spec.bEnterable && W > 900.f && Spec.bBackDoor;
	const float BackDoorX = W * 0.5f - DoorCenter;

	// The stairs: a straight flight a floor high in a lane against a side wall (even floors the left wall climbing
	// toward the back, odd floors the right wall climbing toward the front), with a clear landing before its first
	// step and past its last, so a player turns on to it and off it without catching on walls or railings.
	const float Run = StairRun(FH, StepRise, StepDepth);
	const FVector2D InnerMin(-W * 0.5f + T, -D * 0.5f + T);
	const FVector2D InnerMax(W * 0.5f - T, D * 0.5f - T);
	const bool bWantsStairs = Spec.bEnterable && (Spec.Floors > 1 || Spec.bRoofAccess);
	const bool bStairs = bWantsStairs && D >= 2.f * T + 2.f * StairLanding + Run && W >= 2.f * StairWidth + 300.f;
	if (bWantsStairs && !bStairs)
	{
		UE_LOG(LogIronveilContent, Warning, TEXT("%s is %.0f x %.0f cm, too small for its stairs (floors %.0f cm): its upper floors cannot be reached."), *Name, W, D, FH);
	}
	auto StairLane = [&](int32 Floor)
	{
		const bool bLeft = Floor % 2 == 0;
		const float X0 = bLeft ? InnerMin.X : InnerMax.X - StairWidth;
		const float Y0 = bLeft ? InnerMin.Y + StairLanding : InnerMax.Y - StairLanding - Run;
		return FBox2D(FVector2D(X0, Y0), FVector2D(X0 + StairWidth, Y0 + Run));
	};
	// The middle strip between the stair lanes, where furniture and loot may go.
	const float FreeMinX = InnerMin.X + (bStairs ? StairWidth + 60.f : 60.f);
	const float FreeMaxX = InnerMax.X - (bStairs ? StairWidth + 60.f : 60.f);
	const int32 StairFloors = bStairs ? (Spec.bRoofAccess && Spec.RoofKind == FBuildingSpec::ERoof::Flat ? Spec.Floors : Spec.Floors - 1) : 0;
	const bool bRoofHut = bStairs && Spec.bRoofAccess && Spec.RoofKind == FBuildingSpec::ERoof::Flat;
	const EMapSurface RailLook = Spec.FloorLook == EMapSurface::Wood || Spec.FloorLook == EMapSurface::WoodDark ? EMapSurface::WoodDark : EMapSurface::Metal;

	// A partition with a doorway across big floors, between the stair lanes: its doorway chosen now, so the way
	// through the building can pass it.
	const bool bPartition = Spec.bEnterable && W >= 1300.f && D >= 1000.f && FreeMaxX - FreeMinX > 400.f;
	const float PartitionY = D * 0.15f;
	TArray<float> PartitionDoors;
	for (int32 Floor = 0; Floor < Spec.Floors; ++Floor)
	{
		PartitionDoors.Add(FreeMinX + (FreeMaxX - FreeMinX) * (0.3f + 0.4f * Random.FRand()));
	}

	// The doors' steps down to the ground in front of them.
	float FrontStepsRun = 0.f;
	float BackStepsRun = 0.f;
	const float FrontFace = Spec.Porch > 0.f ? -D * 0.5f - Spec.Porch : -D * 0.5f - 10.f;
	const float BackFace = D * 0.5f + 10.f;
	if (Spec.bEnterable)
	{
		if (GroundAt(FVector2D(DoorX, FrontFace - 100.f)) > 20.f)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("%s: the ground in front of its door stands %.0f cm above its floor."), *Name, GroundAt(FVector2D(DoorX, FrontFace - 100.f)));
		}
		FrontStepsRun = DoorSteps(Kit, Frame, DoorX, FrontFace, -1.f, Spec.FrontStepsWidth > 0.f ? Spec.FrontStepsWidth : DoorWidth + 50.f, Spec.FloorLook);
		if (bBackDoor)
		{
			BackStepsRun = DoorSteps(Kit, Frame, BackDoorX, BackFace, 1.f, 170.f, Spec.FloorLook);
		}
	}

	// The way through, in local points on the floors: in at the front door, up every flight, out on the roof. The
	// furniture keeps clear of it, and the walk check follows it.
	TArray<FVector> Way;
	// Kept clear on each floor: the lanes and their landings, and the straight stretches of the way across it.
	TArray<TArray<FBox2D>> KeepZones;
	TArray<TArray<TPair<FVector2D, FVector2D>>> KeepPaths;
	KeepZones.SetNum(Spec.Floors + 1);
	KeepPaths.SetNum(Spec.Floors + 1);
	if (Spec.bEnterable)
	{
		const FVector Outside = Frame.Local(OutsideDoor(Kit, Frame, DoorX, FrontFace, -1.f, FrontStepsRun));
		Way.Add(Outside);
		Way.Add(FVector(DoorX, InnerMin.Y + 60.f, 0.f));
		auto Go = [&](const FVector& Next, int32 Floor)
		{
			const FVector Last = Way.Last();
			// Across the partition's line, through its doorway.
			if (bPartition && (Last.Y - PartitionY) * (Next.Y - PartitionY) < 0.f)
			{
				const float Side = Next.Y > Last.Y ? 1.f : -1.f;
				const float DoorwayX = PartitionDoors[FMath::Min(Floor, PartitionDoors.Num() - 1)];
				Way.Add(FVector(DoorwayX, PartitionY - Side * 80.f, Next.Z));
				Way.Add(FVector(DoorwayX, PartitionY + Side * 80.f, Next.Z));
			}
			Way.Add(Next);
		};
		for (int32 Floor = 0; Floor < StairFloors; ++Floor)
		{
			const FBox2D Lane = StairLane(Floor);
			const bool bLeft = Floor % 2 == 0;
			const float LaneX = Lane.GetCenter().X;
			const float FootY = bLeft ? Lane.Min.Y - StairLanding * 0.5f : Lane.Max.Y + StairLanding * 0.5f;
			const float HeadY = bLeft ? Lane.Max.Y + StairLanding * 0.5f : Lane.Min.Y - StairLanding * 0.5f;
			// Across a floor the way runs between points beside the landings, out in the room, and steps sideways on
			// to a flight and off it: never over the bottom steps of the flight it has just come down.
			const float RoomX = bLeft ? Lane.Max.X + 90.f : Lane.Min.X - 90.f;
			const bool bOutOnRoof = bRoofHut && Floor == Spec.Floors - 1;
			Go(FVector(RoomX, FootY, Floor * FH), Floor);
			Way.Add(FVector(LaneX, FootY, Floor * FH));
			Way.Add(FVector(LaneX, HeadY, (Floor + 1) * FH));
			if (!bOutOnRoof)
			{
				Way.Add(FVector(RoomX, HeadY, (Floor + 1) * FH));
			}
			const FBox2D Foot(FVector2D(Lane.Min.X, FootY - StairLanding * 0.5f), FVector2D(Lane.Max.X, FootY + StairLanding * 0.5f));
			const FBox2D Head(FVector2D(Lane.Min.X, HeadY - StairLanding * 0.5f), FVector2D(Lane.Max.X, HeadY + StairLanding * 0.5f));
			KeepZones[Floor].Add(Lane);
			KeepZones[Floor].Add(Foot);
			KeepZones[Floor + 1].Add(Head);
		}
		if (bRoofHut)
		{
			// Out of the stair house's side door on to the roof.
			const bool bLeft = (Spec.Floors - 1) % 2 == 0;
			const FBox2D Lane = StairLane(Spec.Floors - 1);
			const FVector Head = Way.Last();
			Way.Add(FVector(bLeft ? Lane.Max.X + 150.f : Lane.Min.X - 150.f, Head.Y, Head.Z));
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
			if (FMath::IsNearlyEqual(A.Z, B.Z, 1.f) && Floor >= 0 && Floor < KeepPaths.Num())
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
			Kit.Route(Name + TEXT(": in at the back door"), { OutsideDoor(Kit, Frame, BackDoorX, BackFace, 1.f, BackStepsRun), Frame.World(FVector(BackDoorX, InnerMax.Y - 60.f, 0.f)) });
		}
	}
	/** Whether a piece of furniture over Box (local) on Floor stays out of the stairs, their landings and the way. */
	auto IsClear = [&](int32 Floor, const FBox2D& Box)
	{
		for (const FBox2D& Zone : KeepZones[Floor])
		{
			if (Zone.ExpandBy(20.f).Intersect(Box))
			{
				return false;
			}
		}
		for (const TPair<FVector2D, FVector2D>& Path : KeepPaths[Floor])
		{
			// Room for a player (34 cm round) and a little more either side of the line.
			const FBox2D Swept = FBox2D(TArray<FVector2D>{ Path.Key, Path.Value }).ExpandBy(1.f);
			if (!Swept.ExpandBy(55.f).Intersect(Box))
			{
				continue;
			}
			const FVector2D Corners[] = { Box.Min, FVector2D(Box.Max.X, Box.Min.Y), Box.Max, FVector2D(Box.Min.X, Box.Max.Y), Box.GetCenter() };
			for (const FVector2D& Corner : Corners)
			{
				if (FMath::PointDistToSegment(FVector(Corner, 0.f), FVector(Path.Key, 0.f), FVector(Path.Value, 0.f)) < 55.f)
				{
					return false;
				}
			}
			// A long box can straddle the line with all its corners away from it.
			for (int32 Sample = 0; Sample <= 8; ++Sample)
			{
				const FVector2D P = FMath::Lerp(Path.Key, Path.Value, Sample / 8.f);
				if (Box.ExpandBy(55.f).IsInside(P))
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
		// Outer walls with windows, the door on the ground floor's front (and a back door on wide buildings).
		TArray<FOpening> FrontKeep;
		TArray<FOpening> BackKeep;
		if (Floor == 0)
		{
			if (Spec.bShopFront)
			{
				FrontKeep.Add({ W * 0.5f, W - 160.f, 0.f, 270.f, false });
			}
			else
			{
				FrontKeep.Add({ DoorCenter, 130.f, 0.f, 235.f, false });
			}
			if (bBackDoor)
			{
				BackKeep.Add({ W - DoorCenter, 120.f, 0.f, 235.f, false });
			}
		}
		const float WindowTop = FMath::Min(WindowHead, FH - 45.f);
		const TArray<FOpening> FrontOpenings = WindowRow(W, WindowSill, WindowTop, WindowWidth, FrontKeep);
		const TArray<FOpening> BackOpenings = WindowRow(W, WindowSill, WindowTop, WindowWidth, BackKeep);
		Wall(Kit, Frame, Spec.Wall, Spec.Trim, -W * 0.5f, W, -D * 0.5f + T * 0.5f, Z0, FH, FrontOpenings, -1.f);
		Wall(Kit, Frame, Spec.Wall, Spec.Trim, -W * 0.5f, W, D * 0.5f - T * 0.5f, Z0, FH, BackOpenings, 1.f);
		if (Spec.bShutters)
		{
			// A pair of shutters folded back beside each window, on the front and the back.
			for (const float Face : { -1.f, 1.f })
			{
				for (const FOpening& Window : Face < 0.f ? FrontOpenings : BackOpenings)
				{
					if (!Window.bWindow)
					{
						continue;
					}
					const float Leaf = Window.Width * 0.5f;
					for (const float Side : { -1.f, 1.f })
					{
						const float X = -W * 0.5f + Window.Center + Side * (Window.Width * 0.5f + Leaf * 0.5f + 6.f);
						Kit.Box(Frame, Spec.ShutterLook, FVector(X, Face * (D * 0.5f + 4.f), Z0 + (Window.Bottom + Window.Top) * 0.5f), FVector(Leaf, 5.f, Window.Top - Window.Bottom),
							FQuat::Identity, EMapCollision::None, EMapCull::Prop);
					}
				}
			}
		}
		if (Floor == 0 && !Spec.bShopFront)
		{
			// The front door's frame, and a canopy over it on brackets.
			const float X = DoorX;
			for (const float Side : { -1.f, 1.f })
			{
				Kit.Box(Frame, Spec.Trim, FVector(X + Side * 73.f, -D * 0.5f - 4.f, Z0 + 120.f), FVector(16.f, 10.f, 240.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			}
			Kit.Box(Frame, Spec.Trim, FVector(X, -D * 0.5f - 4.f, Z0 + 243.f), FVector(162.f, 10.f, 16.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
			if (Spec.bDoorCanopy)
			{
				Kit.Box(Frame, Spec.Roof, FVector(X, -D * 0.5f - 50.f, Z0 + 290.f), FVector(200.f, 110.f, 8.f), FQuat(FVector::ForwardVector, FMath::DegreesToRadians(18.f)),
					EMapCollision::Block, EMapCull::Prop);
				for (const float Side : { -1.f, 1.f })
				{
					Kit.Box(Frame, Spec.Trim, FVector(X + Side * 90.f, -D * 0.5f - 40.f, Z0 + 262.f), FVector(8.f, 80.f, 8.f), FQuat(FVector::ForwardVector, FMath::DegreesToRadians(-35.f)),
						EMapCollision::None, EMapCull::Small);
				}
			}
		}
		// Turned 90 degrees, local X runs along the building's depth and local Y toward the building's -X, so the
		// left wall (-W/2) is at local Y = +W/2 and faces +Y. No window where this floor's stair climbs against the
		// wall: the steps would cut across it.
		const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
		auto SideWindows = [&](bool bLeftWall)
		{
			TArray<FOpening> Windows = WindowRow(D - 2.f * T, WindowSill, WindowTop, WindowWidth - 10.f, {});
			if (Floor < StairFloors && (Floor % 2 == 0) == bLeftWall)
			{
				const FBox2D Lane = StairLane(Floor);
				Windows.RemoveAll([&](const FOpening& Window)
				{
					const float Y = -D * 0.5f + T + Window.Center;
					return Y + Window.Width * 0.5f > Lane.Min.Y - 30.f && Y - Window.Width * 0.5f < Lane.Max.Y + 30.f;
				});
			}
			return Windows;
		};
		Wall(Kit, Side, Spec.Wall, Spec.Trim, -D * 0.5f + T, D - 2.f * T, W * 0.5f - T * 0.5f, Z0, FH, SideWindows(true), 1.f);
		Wall(Kit, Side, Spec.Wall, Spec.Trim, -D * 0.5f + T, D - 2.f * T, -W * 0.5f + T * 0.5f, Z0, FH, SideWindows(false), -1.f);

		if (Spec.bShopFront && Floor == 0)
		{
			// A rolling shutter half down, and a sign board above the shop.
			Kit.Box(Frame, EMapSurface::TinGrey, FVector(0.f, -D * 0.5f - 6.f, 270.f - 45.f), FVector(W - 160.f, 8.f, 90.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
			const EMapSurface Signs[] = { EMapSurface::CanvasRed, EMapSurface::CanvasBlue, EMapSurface::CanvasYellow, EMapSurface::PaintWhite };
			Kit.Box(Frame, Signs[Random.RandRange(0, 3)], FVector(0.f, -D * 0.5f - 14.f, 300.f), FVector(W - 120.f, 10.f, 50.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}

		if (bPartition)
		{
			const float Length = FreeMaxX - FreeMinX;
			Wall(Kit, Frame, Spec.Wall, Spec.Trim, FreeMinX, Length, PartitionY, Z0, FH - 20.f, { { PartitionDoors[Floor] - FreeMinX, 130.f, 0.f, 235.f, false } }, 1.f);
		}

		// Furniture for cover, and loot, kept off the stairs, their landings and the way through.
		TArray<FBox2D> Furniture;
		auto TryPlace = [&](TFunctionRef<FVector()> Spot, float SizeX, float SizeY, TFunctionRef<void(const FVector&)> Build)
		{
			for (int32 Attempt = 0; Attempt < 10; ++Attempt)
			{
				const FVector Where = Spot();
				const FBox2D Box = Footprint2D(Where, SizeX, SizeY);
				if (IsClear(Floor, Box) && !(bPartition && FMath::Abs(Where.Y - PartitionY) < SizeY * 0.5f + 20.f))
				{
					Build(Where);
					Furniture.Add(Box);
					return;
				}
			}
		};
		if (FreeMaxX - FreeMinX > 200.f)
		{
			auto RandomSpot = [&](float Margin)
			{
				return FVector(Random.FRandRange(FreeMinX + Margin, FreeMaxX - Margin), Random.FRandRange(InnerMin.Y + 80.f + Margin, InnerMax.Y - 80.f - Margin), Z0);
			};
			if (Spec.bWorkTables)
			{
				for (float Y = InnerMin.Y + 200.f; Y < InnerMax.Y - 200.f; Y += 220.f)
				{
					for (float X = FreeMinX + 180.f; X < FreeMaxX - 180.f; X += 420.f)
					{
						const FBox2D Box = Footprint2D(FVector(X, Y, Z0), 300.f, 80.f);
						if (IsClear(Floor, Box) && !(bPartition && FMath::Abs(Y - PartitionY) < 60.f))
						{
							Kit.Box(Frame, EMapSurface::Wood, FVector(X, Y, Z0 + 38.f), FVector(300.f, 80.f, 76.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
							Furniture.Add(Box);
						}
					}
				}
			}
			else
			{
				// A table, and a sofa downstairs or a bed upstairs against the back wall: furniture a home has, not
				// boxes for cover.
				TryPlace([&] { return RandomSpot(120.f); }, 140.f, 80.f, [&](const FVector& Table)
				{
					Kit.Box(Frame, EMapSurface::Wood, Table + FVector(0.f, 0.f, 72.f), FVector(140.f, 80.f, 6.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
					for (const FVector2D& Leg : { FVector2D(-62, -32), FVector2D(62, -32), FVector2D(-62, 32), FVector2D(62, 32) })
					{
						Kit.Box(Frame, EMapSurface::Wood, Table + FVector(Leg.X, Leg.Y, 35.f), FVector(6.f, 6.f, 70.f), FQuat::Identity, EMapCollision::None, EMapCull::Small);
					}
				});
				auto AgainstBack = [&] { return FVector(Random.FRandRange(FreeMinX + 120.f, FMath::Max(FreeMinX + 121.f, FreeMaxX - 120.f)), InnerMax.Y - 60.f, Z0); };
				if (Floor == 0)
				{
					TryPlace([&] { return AgainstBack() + FVector(0.f, -10.f, 0.f); }, 200.f, 105.f, [&](const FVector& Sofa)
					{
						Kit.Box(Frame, EMapSurface::CanvasBlue, Sofa + FVector(0.f, 0.f, 22.f), FVector(200.f, 85.f, 44.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
						Kit.Box(Frame, EMapSurface::CanvasBlue, Sofa + FVector(0.f, 38.f, 55.f), FVector(200.f, 20.f, 66.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
					});
				}
				else
				{
					TryPlace([&] { return AgainstBack() + FVector(0.f, -60.f, 0.f); }, 160.f, 210.f, [&](const FVector& Bed)
					{
						Kit.Box(Frame, EMapSurface::PaintWhite, Bed + FVector(0.f, 0.f, 25.f), FVector(150.f, 200.f, 50.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
						Kit.Box(Frame, EMapSurface::WoodDark, Bed + FVector(0.f, 105.f, 50.f), FVector(160.f, 8.f, 100.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
					});
				}
				if (D > 700.f)
				{
					// A tall cupboard against the back wall.
					TryPlace([&] { return FVector(Random.FRandRange(FreeMinX + 60.f, FreeMaxX - 60.f), InnerMax.Y - 30.f, Z0); }, 110.f, 50.f, [&](const FVector& Cupboard)
					{
						Kit.Box(Frame, EMapSurface::WoodDark, Cupboard + FVector(0.f, 0.f, 90.f), FVector(110.f, 50.f, 180.f), FQuat::Identity, EMapCollision::Block, EMapCull::Prop);
					});
				}
			}
			// Not every room has something in it; loot lies in the open, never under the furniture.
			for (int32 Spot = 0; Spot < Spec.LootSpotsPerFloor; ++Spot)
			{
				if (Random.FRand() >= 0.6f)
				{
					continue;
				}
				for (int32 Attempt = 0; Attempt < 10; ++Attempt)
				{
					const FVector Where = RandomSpot(60.f);
					const FBox2D Box = Footprint2D(Where, 90.f, 90.f);
					bool bFree = !(bPartition && FMath::Abs(Where.Y - PartitionY) < 70.f);
					for (const FBox2D& Zone : KeepZones[Floor])
					{
						bFree &= !Zone.Intersect(Box);
					}
					for (const FBox2D& Piece : Furniture)
					{
						bFree &= !Piece.ExpandBy(20.f).Intersect(Box);
					}
					if (bFree)
					{
						Kit.Loot(Frame.World(Where), Spec.Loot, Random, Spec.LootTheme);
						break;
					}
				}
			}
		}

		// The floor above (or the flat roof), with the well of this floor's stairs cut out of it.
		const bool bTop = Floor == Spec.Floors - 1;
		const bool bClimb = Floor < StairFloors;
		const FBox2D Lane = bClimb ? StairLane(Floor) : FBox2D(ForceInit);
		if (bClimb)
		{
			// Stairs climb along a child frame's X: turned +90 it runs toward +Y (its Y being the building's -X),
			// turned -90 toward -Y (its Y being the building's +X). Either way the room is on the flight's -Y side,
			// where its railing goes.
			const bool bLeft = Floor % 2 == 0;
			const FMapFrame Flight = Frame.Child(FVector(0.f, bLeft ? Lane.Min.Y : Lane.Max.Y, 0.f), bLeft ? 90.f : -90.f);
			const float LaneCenter = (Lane.Min.X + Lane.Max.X) * 0.5f * (bLeft ? -1.f : 1.f);
			Stairs(Kit, Flight, FVector(0.f, LaneCenter, Z0), FH, StairWidth, Spec.FloorLook, StepRise, StepDepth, EStairRail::Right, RailLook);
		}
		if (!bTop || Spec.RoofKind == FBuildingSpec::ERoof::Flat)
		{
			Slab(Kit, Frame, Spec.FloorLook, InnerMin, InnerMax, Z0 + FH, bClimb ? Lane : FBox2D(ForceInit));
			// Railings round the well on the floor above, open where the stairs arrive (on the roof the stair house
			// stands round it instead).
			if (bClimb && !(bTop && bRoofHut))
			{
				const bool bLeft = Floor % 2 == 0;
				const float InnerEdge = bLeft ? Lane.Max.X : Lane.Min.X;
				const float StartEdge = bLeft ? Lane.Min.Y : Lane.Max.Y;
				Railing(Kit, Frame, FVector(InnerEdge, Lane.Min.Y, Z0 + FH), FVector(InnerEdge, Lane.Max.Y, Z0 + FH), RailLook);
				Railing(Kit, Frame, FVector(Lane.Min.X, StartEdge, Z0 + FH), FVector(Lane.Max.X, StartEdge, Z0 + FH), RailLook);
			}
		}
		if (Spec.bBalconies && Floor > 0 && W > 700.f)
		{
			const float Length = FMath::Min(W * 0.5f, 500.f);
			Kit.Box(Frame, Spec.FloorLook, FVector(0.f, -D * 0.5f - 60.f, Z0 - 10.f), FVector(Length, 120.f, 20.f));
			const float Front = -D * 0.5f - 117.f;
			Railing(Kit, Frame, FVector(-Length * 0.5f + 3.f, Front, Z0), FVector(Length * 0.5f - 3.f, Front, Z0), EMapSurface::Metal);
			for (const float End : { -1.f, 1.f })
			{
				Railing(Kit, Frame, FVector(End * (Length * 0.5f - 3.f), Front, Z0), FVector(End * (Length * 0.5f - 3.f), -D * 0.5f - 2.f, Z0), EMapSurface::Metal);
			}
		}
	}

	const float Top = Spec.Floors * FH;
	// A band of trim round the building at each floor line: it marks the storeys from far away.
	for (int32 Floor = 1; Floor < Spec.Floors; ++Floor)
	{
		const float Z = Floor * FH;
		Kit.Box(Frame, Spec.Trim, FVector(0.f, -D * 0.5f, Z), FVector(W + 16.f, 16.f, 18.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Frame, Spec.Trim, FVector(0.f, D * 0.5f, Z), FVector(W + 16.f, 16.f, 18.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Frame, Spec.Trim, FVector(-W * 0.5f, 0.f, Z), FVector(16.f, D, 18.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		Kit.Box(Frame, Spec.Trim, FVector(W * 0.5f, 0.f, Z), FVector(16.f, D, 18.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
	}
	if (!Spec.bEnterable)
	{
		// A closed block: one body with windows on its faces.
		Kit.Box(Frame, Spec.Wall, FVector(0.f, 0.f, Top * 0.5f), FVector(W, D, Top));
		const FMapFrame Side = Frame.Child(FVector::ZeroVector, 90.f);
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
		// The stair house over the last flight: its long outer wall on the building's side wall, the inner one just
		// clear of the stair's railing, a landing past the top step as deep as the others, and the door in the inner
		// wall beside that landing, out on to the roof.
		FBox2D Hut(ForceInit);
		FBox2D DoorStep(ForceInit);
		if (bRoofHut)
		{
			const FBox2D Lane = StairLane(Spec.Floors - 1);
			const bool bLeft = (Spec.Floors - 1) % 2 == 0;
			constexpr float HutHeight = 260.f;
			const float OuterX = bLeft ? -W * 0.5f + T * 0.5f : W * 0.5f - T * 0.5f;
			const float InnerX = bLeft ? Lane.Max.X + 10.f + T * 0.5f : Lane.Min.X - 10.f - T * 0.5f;
			const float StartY = bLeft ? Lane.Min.Y - 10.f - T * 0.5f : Lane.Max.Y + 10.f + T * 0.5f;
			const float EndY = bLeft ? Lane.Max.Y + StairLanding + T * 0.5f : Lane.Min.Y - StairLanding - T * 0.5f;
			const float MinX = FMath::Min(OuterX, InnerX);
			const float MaxX = FMath::Max(OuterX, InnerX);
			const float MinY = FMath::Min(StartY, EndY);
			const float MaxY = FMath::Max(StartY, EndY);
			Hut = FBox2D(FVector2D(MinX - T * 0.5f, MinY - T * 0.5f), FVector2D(MaxX + T * 0.5f, MaxY + T * 0.5f));
			Kit.Box(Frame, Spec.Wall, FVector((MinX + MaxX) * 0.5f, StartY, Top + HutHeight * 0.5f), FVector(MaxX - MinX + T, T, HutHeight));
			Kit.Box(Frame, Spec.Wall, FVector((MinX + MaxX) * 0.5f, EndY, Top + HutHeight * 0.5f), FVector(MaxX - MinX + T, T, HutHeight));
			// A little thicker than the parapet it stands on, so their faces never share a plane and flicker.
			Kit.Box(Frame, Spec.Wall, FVector(OuterX, (MinY + MaxY) * 0.5f, Top + HutHeight * 0.5f), FVector(T + 2.f, MaxY - MinY, HutHeight));
			// The inner wall runs along the hut's length in a side frame (its X along the building's Y); the door is
			// centred on the landing.
			const FMapFrame Along = Frame.Child(FVector::ZeroVector, 90.f);
			const float LandingY = bLeft ? Lane.Max.Y + StairLanding * 0.5f : Lane.Min.Y - StairLanding * 0.5f;
			Wall(Kit, Along, Spec.Wall, Spec.Trim, MinY, MaxY - MinY, -InnerX, Top, HutHeight, { { LandingY - MinY, 100.f, 0.f, 220.f, false } }, bLeft ? -1.f : 1.f);
			Kit.Box(Frame, Spec.Roof, FVector((MinX + MaxX) * 0.5f, (MinY + MaxY) * 0.5f, Top + HutHeight + 10.f), FVector(MaxX - MinX + 60.f, MaxY - MinY + 60.f, 20.f));
			DoorStep = FBox2D(FVector2D(bLeft ? MaxX : MinX - 180.f, LandingY - 90.f), FVector2D(bLeft ? MaxX + 180.f : MinX, LandingY + 90.f));
		}
		if (Spec.bRoofTanks)
		{
			for (int32 Tank = 0; Tank < 1 + Random.RandRange(0, 1); ++Tank)
			{
				for (int32 Attempt = 0; Attempt < 10; ++Attempt)
				{
					const FVector Spot(Random.FRandRange(FreeMinX + 80.f, FMath::Max(FreeMinX + 81.f, FreeMaxX - 80.f)), Random.FRandRange(InnerMin.Y + 100.f, InnerMax.Y - 100.f), Top);
					const FBox2D Box = Footprint2D(Spot, 160.f, 160.f);
					if ((Hut.bIsValid && Hut.ExpandBy(60.f).Intersect(Box)) || (DoorStep.bIsValid && DoorStep.Intersect(Box)))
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
		// Chimneys at the ends of the ridge, standing a little clear of it, with a capping slab.
		for (int32 Chimney = 0; Chimney < FMath::Min(Spec.Chimneys, 2); ++Chimney)
		{
			const float X = (Chimney == 0 ? 1.f : -1.f) * (Length * 0.5f - 90.f);
			const float Height = RidgeHeight + 130.f;
			Kit.Box(RoofFrame, EMapSurface::BrickRed, FVector(X, Span * 0.12f, Top + Height * 0.5f - 20.f), FVector(70.f, 70.f, Height + 40.f));
			Kit.Box(RoofFrame, EMapSurface::ConcreteDark, FVector(X, Span * 0.12f, Top + Height + 6.f), FVector(90.f, 90.f, 12.f), FQuat::Identity, EMapCollision::None, EMapCull::Prop);
		}
		break;
	}
	case FBuildingSpec::ERoof::Shed:
	{
		const float Pitch = FMath::DegreesToRadians(9.f);
		const float Overhang = 50.f;
		{
			const float Rise = D * FMath::Tan(Pitch);
			const float PanelLength = (D + 2.f * Overhang) / FMath::Cos(Pitch);
			// Turned the negative way about X, the panel falls toward +Y: high at the front (-Y), low at the back. It
			// stops flush over a side wall that stands against a neighbour.
			const float MinX = -W * 0.5f - (Spec.bFlushLeft ? 0.f : Overhang);
			const float MaxX = W * 0.5f + (Spec.bFlushRight ? 0.f : Overhang);
			Kit.Box(Frame, Spec.Roof, FVector((MinX + MaxX) * 0.5f, 0.f, Top + Rise * 0.5f + 4.f), FVector(MaxX - MinX, PanelLength, 8.f), FQuat(FVector::ForwardVector, -Pitch));
			// The raised front wall fills up to the roof's high edge.
			Kit.Box(Frame, Spec.Wall, FVector(0.f, -D * 0.5f + T * 0.5f, Top + Rise * 0.5f), FVector(W, T, Rise));
		}
		break;
	}
	}
}

EMapSurface IronveilMapBuild::RoofLookAlong(EMapSurface Roof, const FMapFrame& Frame)
{
	const FVector Ridge = Frame.Rotation().RotateVector(FVector::ForwardVector);
	if (FMath::Abs(Ridge.Y) <= FMath::Abs(Ridge.X))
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
	constexpr float Outer = 520.f;
	constexpr float T = WallThickness;
	constexpr float Inner = Outer * 0.5f - T;
	constexpr float Lane = 100.f;
	constexpr int32 StepsPerFlight = 10;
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
	const float DoorSteps = EntranceSteps(Kit, Side, 0.f, DoorFace, 1.f, 170.f, DoorRise, EMapSurface::ConcreteDark);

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
	Kit.Route(PlaceName(TEXT("Stair tower"), CenterMetres) + TEXT(": in and up to the lookout"), MoveTemp(Way));
}

void IronveilMapBuild::Vehicle(FIronveilMapKit& Kit, const FVector& Location, float Yaw, bool bBus, int32 Seed)
{
	FRandomStream Random(Seed);
	const FMapFrame Frame(Location, Yaw);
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

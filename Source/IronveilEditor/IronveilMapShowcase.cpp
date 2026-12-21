#include "IronveilMapShowcase.h"

#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapBarriers.h"
#include "IronveilMapCompounds.h"
#include "IronveilMapFoliage.h"
#include "IronveilMapHilltops.h"
#include "IronveilMapHouses.h"
#include "IronveilMapKit.h"
#include "IronveilMapPalace.h"
#include "IronveilMapPlaces.h"
#include "IronveilMapQuarry.h"
#include "IronveilMapResort.h"
#include "IronveilMapRiver.h"
#include "IronveilMapStory.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "Items/ItemDefinition.h"

namespace IronveilMapShowcaseDetail
{
	/** Recording is on (the map is being built) and how deep inside a bigger object's builder the building is. */
	bool GRecording = false;
	int32 GPartOfDepth = 0;

	struct FRecorded
	{
		FBuildingSpec Spec;
		FString Name;
	};
	TArray<FRecorded> GRecorded;

	/** The sections, in the order they stand from north to south; any other follows them. */
	const TCHAR* const SectionOrder[] = {
		TEXT("Houses"), TEXT("Buildings"), TEXT("Landmarks"), TEXT("Sheds and huts"), TEXT("Towers and masts"), TEXT("Bridges and waterside"),
		TEXT("Stairs, railings, walls and fences"), TEXT("Vehicles, boats and aircraft"), TEXT("Props"), TEXT("Furniture"), TEXT("Trees and plants"),
		TEXT("Rocks"), TEXT("Loot"),
	};

	/** The showcase's ground: flat at this height (world cm), its north-west corner here (map metres). */
	constexpr float GroundHeight = 100.f;
	const FVector2D Origin(400.0, 1100.0);
	/** Between neighbours in a row, the walk in front of a row, and between a walk and the next row (metres). */
	constexpr double ItemGap = 8.0;
	constexpr double WalkDepth = 8.0;
	constexpr double RowGap = 6.0;
	/** A row wraps beyond this length. */
	constexpr double MaxRowLength = 480.0;
	/** The road section: its size south of the rows. */
	constexpr double RoadsDepth = 130.0;

	FString UseName(const FBuildingSpec& Spec)
	{
		using EUse = FBuildingSpec::EUse;
		switch (Spec.Use)
		{
		case EUse::Hotel: return TEXT("hotel");
		case EUse::School: return TEXT("school");
		case EUse::Office: return TEXT("offices");
		case EUse::Barracks: return TEXT("barracks");
		case EUse::Store: return TEXT("store");
		default: break;
		}
		if (Spec.bShopFront)
		{
			return TEXT("shop");
		}
		if (Spec.bWorkTables)
		{
			return TEXT("workshop");
		}
		return Spec.bEnterable ? TEXT("home") : TEXT("closed block");
	}

	/** One of each building the map raised from a spec of its own (alike ones shown once). */
	void AddRecordedBuildings(FIronveilShowcaseList& Out)
	{
		TSet<FString> Seen;
		for (const FRecorded& Recorded : GRecorded)
		{
			const FBuildingSpec& Spec = Recorded.Spec;
			const FString Key = FString::Printf(TEXT("%s|%.0f|%.0f|%d|%.0f|%d|%d|%d|%d|%d|%d"), *Spec.Label, Spec.Width, Spec.Depth, Spec.Floors, Spec.FloorHeight,
				static_cast<int32>(Spec.RoofKind), static_cast<int32>(Spec.Plan), static_cast<int32>(Spec.Use), Spec.bShopFront ? 1 : 0, Spec.bEnterable ? 1 : 0,
				static_cast<int32>(Spec.LootTheme));
			if (Seen.Contains(Key))
			{
				continue;
			}
			Seen.Add(Key);
			const FString Name = !Spec.Label.IsEmpty() ? Spec.Label
				: FString::Printf(TEXT("%s, %.0f x %.0f m, %d floor%s"), *UseName(Spec), Spec.Width / 100.f, Spec.Depth / 100.f, Spec.Floors, Spec.Floors > 1 ? TEXT("s") : TEXT(""));
			const double Front = Spec.Frontage == FBuildingSpec::EFrontage::Court ? Spec.FrontageDepth / 100.0 : 4.0;
			FIronveilShowcaseItem& Item = Out.AddDefaulted_GetRef();
			Item.Section = TEXT("Buildings");
			Item.Name = Name;
			Item.Size = FVector2D(Spec.Width / 100.0 + 2.0, Spec.Depth / 100.0 + Spec.Porch / 100.0 + Front + 2.0);
			Item.Build = [Spec, Front](FIronveilMapKit& Kit, const FVector2D& Center)
			{
				FBuildingSpec Copy = Spec;
				// Its middle a little north, so its steps and its frontage stand in its own space.
				Copy.Center = Center + FVector2D(0.0, (Front + Spec.Porch / 100.0) * 0.5);
				Copy.Yaw = IronveilMapShowcase::FaceWalk;
				Copy.FloorZ = 0.f;
				IronveilMapBuild::Building(Kit, Copy);
			};
		}
	}

	/** Every tree, mangrove and shrub the map plants (FIronveilMapKit::ApprovedPlant), at full size, each mangrove over its roots. */
	void AddPlants(FIronveilShowcaseList& Out)
	{
		struct FPlant
		{
			EMapMesh Kind;
			const TCHAR* Name;
		};
		const FPlant Plants[] = {
			{ EMapMesh::TreeRain, TEXT("Great spreading tree") }, { EMapMesh::TreeRain2, TEXT("Spreading tree") }, { EMapMesh::Banyan, TEXT("Giant spreading tree") },
			{ EMapMesh::TreeBroad, TEXT("Upright tree") }, { EMapMesh::TreeBroad2, TEXT("Young upright tree") }, { EMapMesh::Pine, TEXT("Pine") },
			{ EMapMesh::TreeBroad3, TEXT("Slim pale tree") }, { EMapMesh::TreeColumn2, TEXT("Small bushy tree") }, { EMapMesh::Mangrove, TEXT("Mangrove") },
			{ EMapMesh::Mangrove2, TEXT("Two-stemmed mangrove") }, { EMapMesh::Fir, TEXT("Fir") }, { EMapMesh::TallPine, TEXT("Tall pine") },
			{ EMapMesh::Snag, TEXT("Dead snag") }, { EMapMesh::Bush, TEXT("Low shrub") }, { EMapMesh::Bush2, TEXT("Tall shrub") },
		};
		for (const FPlant& Plant : Plants)
		{
			const double Crown = IronveilMapFoliage::CrownRadius(Plant.Kind);
			const EMapMesh Kind = Plant.Kind;
			Out.Add({ TEXT("Trees and plants"), Plant.Name, FVector2D(Crown * 2.0, Crown * 2.0), [Kind](FIronveilMapKit& Kit, const FVector2D& Center)
			{
				const bool bSolid = Kind != EMapMesh::Bush && Kind != EMapMesh::Bush2;
				Kit.Mesh(Kind, FTransform(FRotator::ZeroRotator, Kit.Geography.GroundAt(Center, -15.f)), bSolid ? EMapCollision::Block : EMapCollision::None,
					bSolid ? EMapCull::Tree : EMapCull::Small, nullptr, bSolid);
				if (Kind == EMapMesh::Mangrove || Kind == EMapMesh::Mangrove2)
				{
					Kit.Mesh(EMapMesh::MangroveRoots, FTransform(FRotator::ZeroRotator, Kit.Geography.GroundAt(Center)), EMapCollision::None, EMapCull::Small, nullptr, false);
				}
			} });
		}
		for (const float Scale : { 0.8f, 1.5f, 2.2f })
		{
			Out.Add({ TEXT("Rocks"), FString::Printf(TEXT("Rock at %.1fx"), Scale), FVector2D(3.0 * Scale), [Scale](FIronveilMapKit& Kit, const FVector2D& Center)
			{
				Kit.Mesh(EMapMesh::Rock, FTransform(FRotator(0.f, 30.f, 0.f), Kit.Geography.GroundAt(Center, -20.f * Scale), FVector(Scale)), EMapCollision::Block, EMapCull::Prop);
			} });
		}
		// The two other rock shapes the outcrops and boulder clusters mix with the first.
		struct FRockShape { EMapMesh Kind; const TCHAR* Name; float Scale; };
		for (const FRockShape& Shape : { FRockShape{ EMapMesh::RockSlab, TEXT("Rock slab"), 1.f }, FRockShape{ EMapMesh::RockTall, TEXT("Tall boulder"), 1.2f } })
		{
			const EMapMesh Kind = Shape.Kind;
			const float Scale = Shape.Scale;
			Out.Add({ TEXT("Rocks"), Shape.Name, FVector2D(3.2 * Scale), [Kind, Scale](FIronveilMapKit& Kit, const FVector2D& Center)
			{
				Kit.Mesh(Kind, FTransform(FRotator(0.f, 30.f, 0.f), Kit.Geography.GroundAt(Center, -20.f * Scale), FVector(Scale)), EMapCollision::Block, EMapCull::Prop);
			} });
		}
	}

	/** One of every item the game has, lying where it would be picked up. */
	void AddLoot(FIronveilShowcaseList& Out)
	{
		for (const TSubclassOf<UItemDefinition>& Item : IronveilItems::AllItems())
		{
			if (!Item)
			{
				continue;
			}
			const UItemDefinition* Definition = Item->GetDefaultObject<UItemDefinition>();
			const FString Name = Definition && !Definition->DisplayName.IsEmpty() ? Definition->DisplayName.ToString() : Item->GetName();
			Out.Add({ TEXT("Loot"), Name, FVector2D(2.0, 2.0), [Item](FIronveilMapKit& Kit, const FVector2D& Center) { Kit.Pickup(Kit.Geography.GroundAt(Center), Item, 1); } });
		}
	}

	/**
	 * The road section's roads (map metres), laid flat: the highway with a local road meeting it, a crossroads of town
	 * streets, an earth track leaving the local road, a local road running on into a track, and a road ending on a yard.
	 */
	TArray<FIronveilMapGeography::FRoad> ShowcaseRoads(const FVector2D& At)
	{
		using FRoad = FIronveilMapGeography::FRoad;
		auto Make = [](FRoad::EKind Kind, double Width, std::initializer_list<FVector2D> Corners, double Bend = 0.0)
		{
			FRoad Road;
			Road.Kind = Kind;
			Road.Width = Width;
			Road.bPaved = Kind != FRoad::EKind::Track;
			// Each inner corner rounded over Bend metres either side of it, then a point every 3 m along the way.
			const TArray<FVector2D> Line(Corners);
			TArray<FVector2D> Path = { Line[0] };
			for (int32 Index = 1; Index + 1 < Line.Num(); ++Index)
			{
				const FVector2D A = Line[Index] - (Line[Index] - Line[Index - 1]).GetSafeNormal() * Bend;
				const FVector2D B = Line[Index] + (Line[Index + 1] - Line[Index]).GetSafeNormal() * Bend;
				for (int32 Step = 0; Step <= 8; ++Step)
				{
					const double T = Step / 8.0;
					Path.Add(A * (1.0 - T) * (1.0 - T) + Line[Index] * (2.0 * (1.0 - T) * T) + B * (T * T));
				}
			}
			Path.Add(Line.Last());
			for (int32 Index = 0; Index + 1 < Path.Num(); ++Index)
			{
				const int32 Steps = FMath::Max(1, FMath::CeilToInt(FVector2D::Distance(Path[Index], Path[Index + 1]) / 3.0));
				for (int32 Step = 0; Step < Steps; ++Step)
				{
					Road.Points.Add(FMath::Lerp(Path[Index], Path[Index + 1], static_cast<double>(Step) / Steps));
				}
			}
			Road.Points.Add(Path.Last());
			return Road;
		};
		using EKind = FRoad::EKind;
		TArray<FRoad> Roads;
		// The highway across the section, between two yards.
		FRoad Highway = Make(EKind::Highway, 8.0, { At + FVector2D(0.0, 0.0), At + FVector2D(330.0, 0.0) });
		Highway.Start.Kind = FRoad::EEnd::Pad;
		Highway.End.Kind = FRoad::EEnd::Pad;
		Roads.Add(Highway);
		// A local road meeting it, turning east and ending on a yard.
		FRoad Local = Make(EKind::Local, 5.5, { At + FVector2D(60.0, 0.0), At + FVector2D(60.0, -45.0), At + FVector2D(115.0, -58.0) }, 12.0);
		Local.End.Kind = FRoad::EEnd::Pad;
		Roads.Add(Local);
		// A crossroads of town streets over the highway, each ending on a square.
		for (const double Side : { 1.0, -1.0 })
		{
			FRoad Street = Make(EKind::Street, 5.0, { At + FVector2D(160.0, 0.0), At + FVector2D(160.0, 50.0 * Side) });
			Street.End.Kind = FRoad::EEnd::Pad;
			Roads.Add(Street);
		}
		// An earth track leaving the local road for a farm yard.
		FRoad Track = Make(EKind::Track, 3.5, { At + FVector2D(60.0, -25.0), At + FVector2D(30.0, -35.0), At + FVector2D(15.0, -58.0) }, 10.0);
		Track.End.Kind = FRoad::EEnd::Pad;
		Roads.Add(Track);
		// A local road running on into a track.
		FRoad RunsOn = Make(EKind::Local, 5.5, { At + FVector2D(250.0, 0.0), At + FVector2D(250.0, 32.0) });
		RunsOn.End.Kind = FRoad::EEnd::Continue;
		Roads.Add(RunsOn);
		FRoad RunOn = Make(EKind::Track, 3.5, { At + FVector2D(250.0, 32.0), At + FVector2D(250.0, 46.0), At + FVector2D(280.0, 56.0), At + FVector2D(305.0, 58.0) }, 10.0);
		RunOn.End.Kind = FRoad::EEnd::Pad;
		Roads.Add(RunOn);
		return Roads;
	}

	/**
	 * The road section's footpath (map metres): leaving the local road's east side between the highway's junction and
	 * the local road's bend, across the open ground to where it peters out in the grass, as the map's landing paths and
	 * village lanes do (FinishPaths moves its start to the road's edge).
	 */
	TArray<FIronveilMapGeography::FPath> ShowcasePaths(const FVector2D& At)
	{
		return { FIronveilMapGeography::MakePath({ At + FVector2D(60.0, -14.0), At + FVector2D(73.0, -16.0), At + FVector2D(86.0, -21.0), At + FVector2D(98.0, -28.0) }, 2.0) };
	}
}

using namespace IronveilMapShowcaseDetail;

IronveilMapShowcase::FScopedRecording::FScopedRecording()
{
	GRecording = true;
	GRecorded.Reset();
}

IronveilMapShowcase::FScopedRecording::~FScopedRecording()
{
	GRecording = false;
}

IronveilMapShowcase::FScopedPartOf::FScopedPartOf()
{
	++GPartOfDepth;
}

IronveilMapShowcase::FScopedPartOf::~FScopedPartOf()
{
	--GPartOfDepth;
}

bool IronveilMapShowcase::IsPartOfBigger()
{
	return GPartOfDepth > 0;
}

void IronveilMapShowcase::RecordBuilding(const FBuildingSpec& Spec, const FString& Name)
{
	if (GRecording && GPartOfDepth == 0)
	{
		GRecorded.Add({ Spec, Name });
	}
}

FIronveilShowcaseList IronveilMapShowcase::Items()
{
	FIronveilShowcaseList Out;
	IronveilMapHouses::AddShowcaseItems(Out);
	AddRecordedBuildings(Out);
	IronveilMapBuild::AddShowcaseItems(Out);
	IronveilMapPlaces::AddShowcaseItems(Out);
	IronveilMapStory::AddShowcaseItems(Out);
	IronveilMapCompounds::AddShowcaseItems(Out);
	IronveilMapPalace::AddShowcaseItems(Out);
	IronveilMapResort::AddShowcaseItems(Out);
	IronveilMapQuarry::AddShowcaseItems(Out);
	IronveilMapRiver::AddShowcaseItems(Out);
	IronveilMapHilltops::AddShowcaseItems(Out);
	IronveilMapBarriers::AddShowcaseItems(Out);
	AddPlants(Out);
	AddLoot(Out);
	return Out;
}

IronveilMapShowcase::FPlan IronveilMapShowcase::Lay(const FIronveilShowcaseList& Items)
{
	FPlan Plan;
	// The sections in their order, each with its items in the order they were offered.
	TArray<FString> Sections;
	for (const TCHAR* Section : SectionOrder)
	{
		Sections.Add(Section);
	}
	for (const FIronveilShowcaseItem& Item : Items)
	{
		Sections.AddUnique(Item.Section);
	}
	double Top = Origin.Y;
	for (int32 SectionIndex = 0; SectionIndex < Sections.Num(); ++SectionIndex)
	{
		TArray<int32> Members;
		for (int32 Index = 0; Index < Items.Num(); ++Index)
		{
			if (Items[Index].Section == Sections[SectionIndex])
			{
				Members.Add(Index);
			}
		}
		if (Members.IsEmpty())
		{
			continue;
		}
		// Rows of the section, each as deep as its deepest item, its walk along its front (south) side.
		int32 Next = 0;
		bool bFirstRow = true;
		while (Next < Members.Num())
		{
			TArray<int32> Row;
			double Length = 0.0;
			double Depth = 0.0;
			while (Next < Members.Num())
			{
				const FVector2D Size = Items[Members[Next]].Size;
				if (!Row.IsEmpty() && Length + Size.X > MaxRowLength)
				{
					break;
				}
				Row.Add(Members[Next++]);
				Length += Size.X + ItemGap;
				Depth = FMath::Max(Depth, Size.Y);
			}
			// The first row of each section starts after a header band at its west end.
			double X = Origin.X + (bFirstRow ? 14.0 : 0.0);
			if (bFirstRow)
			{
				Plan.Headers.Add({ FBox2D(FVector2D(Origin.X, Top - Depth - WalkDepth), FVector2D(Origin.X + 8.0, Top)), SectionIndex });
			}
			for (const int32 Index : Row)
			{
				const FVector2D Size = Items[Index].Size;
				// Front edges in line along the walk.
				Plan.Placed.Add({ Index, FVector2D(X + Size.X * 0.5, Top - Depth + Size.Y * 0.5) });
				X += Size.X + ItemGap;
			}
			const FBox2D Walk(FVector2D(Origin.X, Top - Depth - WalkDepth), FVector2D(X, Top - Depth));
			Plan.Walks.Add(Walk);
			Plan.Bounds += FBox2D(FVector2D(Origin.X, Top - Depth - WalkDepth), FVector2D(X, Top));
			Top -= Depth + WalkDepth + RowGap;
			bFirstRow = false;
		}
		Top -= RowGap;
	}
	// The roads south of the rows, and a patch of each ground cover beside them.
	const FVector2D RoadsAt(Origin.X + 20.0, Top - RoadsDepth * 0.5);
	Plan.Ground.Height = GroundHeight;
	Plan.Ground.Roads = ShowcaseRoads(RoadsAt);
	UE_LOG(LogIronveilContent, Display, TEXT("Showcase|Roads|%.1f|%.1f|the highway's west end"), RoadsAt.X, RoadsAt.Y);
	Plan.Ground.Paths = ShowcasePaths(RoadsAt);
	Plan.Bounds += FBox2D(FVector2D(Origin.X, Top - RoadsDepth), FVector2D(Origin.X + 360.0, Top));
	for (int32 Cover = 0; Cover < 4; ++Cover)
	{
		TArray<FVector2D>& Patch = Plan.CoverPatches.AddDefaulted_GetRef();
		const FVector2D PatchAt = RoadsAt + FVector2D(372.0 + Cover * 16.0, 0.0);
		for (int32 Clump = 0; Clump < 40; ++Clump)
		{
			Patch.Add(PatchAt + FVector2D((Clump % 5) * 2.2 - 4.4, (Clump / 5) * 2.2 - 7.7));
		}
	}
	Plan.Bounds += FBox2D(RoadsAt + FVector2D(360.0, -12.0), RoadsAt + FVector2D(440.0, 12.0));
	Plan.Bounds = Plan.Bounds.ExpandBy(30.0);
	Plan.Spawn = Plan.Walks.Num() > 0 ? FVector2D(Origin.X + 4.0, Plan.Walks[0].GetCenter().Y) : Origin;
	return Plan;
}

void IronveilMapShowcase::Build(FIronveilMapKit& Kit, const FPlan& Plan, const FIronveilShowcaseList& Items)
{
	// The ground: one slab of earth under everything, its top at the flat ground's height; a paved walk in front of
	// every row; a coloured band heading each section.
	const FVector2D Middle = Plan.Bounds.GetCenter();
	const FVector2D Extent = Plan.Bounds.GetSize();
	// World X runs along the map's Y and world Y along its X.
	Kit.Box(EMapSurface::Earth, FVector(FIronveilMapGeography::ToWorld2D(Middle), GroundHeight - 30.f), FVector(Extent.Y * 100.0, Extent.X * 100.0, 60.0), FQuat::Identity,
		EMapCollision::Block, EMapCull::Never);
	for (const FBox2D& Walk : Plan.Walks)
	{
		const FVector2D Size = Walk.GetSize();
		Kit.Box(EMapSurface::Paving, FVector(FIronveilMapGeography::ToWorld2D(Walk.GetCenter()), GroundHeight - 6.f), FVector(Size.Y * 100.0, Size.X * 100.0, 14.0),
			FQuat::Identity, EMapCollision::Block, EMapCull::Building);
	}
	const EMapSurface Bands[] = { EMapSurface::PaintGreen, EMapSurface::PaintBlue, EMapSurface::CanvasRed, EMapSurface::CanvasYellow, EMapSurface::PaintWhite,
		EMapSurface::PlasterOchre, EMapSurface::PlasterMint, EMapSurface::ContainerOrange };
	for (const TPair<FBox2D, int32>& Header : Plan.Headers)
	{
		const FVector2D Size = Header.Key.GetSize();
		Kit.Box(Bands[Header.Value % UE_ARRAY_COUNT(Bands)], FVector(FIronveilMapGeography::ToWorld2D(Header.Key.GetCenter()), GroundHeight - 5.f),
			FVector(Size.Y * 100.0, Size.X * 100.0, 14.0), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
	}
	for (const FPlan::FPlaced& Placed : Plan.Placed)
	{
		const FIronveilShowcaseItem& Item = Items[Placed.Item];
		// Each object whole, as if it stood alone: the map's one-of-each counts do not carry from one to the next.
		Kit.ResetAllowed();
		Item.Build(Kit, Placed.Center);
		// Its world spot too (cm, on the ground), for cameras placed with ironveil.ViewFrom.
		const FVector2D World = FIronveilMapGeography::ToWorld2D(Placed.Center);
		UE_LOG(LogIronveilContent, Display, TEXT("Showcase|%s|%s|%.1f|%.1f|%.1f|%.1f|world %.0f %.0f %.0f"), *Item.Section, *Item.Name, Placed.Center.X, Placed.Center.Y, Item.Size.X,
			Item.Size.Y, World.X, World.Y, GroundHeight);
	}
	// What stands by the roads on the map stands by them here: a checkpoint on the highway, and power lines along the
	// paved roads wherever the items leave them room.
	if (Plan.Ground.Roads.Num() > 0)
	{
		IronveilMapStory::AddShowcaseRoadside(Kit, Plan.Ground.Roads[0].Points[Plan.Ground.Roads[0].Points.Num() * 3 / 4]);
		IronveilMapPlaces::BuildCrosswalks(Kit);
		IronveilMapBarriers::PowerLines(Kit);
		// The yards the roads end on: concrete for a paved road, trodden earth for a track.
		for (const FIronveilMapGeography::FRoad& Road : Plan.Ground.Roads)
		{
			for (const bool bStart : { true, false })
			{
				if ((bStart ? Road.Start.Kind : Road.End.Kind) != FIronveilMapGeography::FRoad::EEnd::Pad || Road.Points.Num() < 2)
				{
					continue;
				}
				const FVector2D End = bStart ? Road.Points[0] : Road.Points.Last();
				const FVector2D Out = (End - (bStart ? Road.Points[1] : Road.Points[Road.Points.Num() - 2])).GetSafeNormal();
				Kit.Box(Road.bPaved ? EMapSurface::Concrete : EMapSurface::Earth, FVector(FIronveilMapGeography::ToWorld2D(End + Out * 6.0), GroundHeight - 2.f),
					FVector(1200.f, 1200.f, 14.f), FQuat::Identity, EMapCollision::Block, EMapCull::Building);
			}
		}
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Showcase: %d objects in rows, %d roads and %d paths, %d instances."), Plan.Placed.Num(), Plan.Ground.Roads.Num(),
		Plan.Ground.Paths.Num(), Kit.NumInstances());
}

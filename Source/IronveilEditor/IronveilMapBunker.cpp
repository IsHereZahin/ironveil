#include "IronveilMapBunker.h"

#include "Components/BoxComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "IronveilBunkerModel.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapKit.h"
#include "IronveilMapScans.h"
#include "IronveilMeshBuilder.h"
#include "NavAreas/NavArea_Null.h"
#include "World/IronveilAircraftBunker.h"

// What stands on that land: nothing but the bunker, the ways over it, the strip's own mesh and the actor.
namespace IronveilMapBunkerDetail
{
	using namespace IronveilMapBunker;

	/** Kept clear for it (m, its own space): the hill but for its outer flanks, where a tree may stand; the apron; where the players wait; and the strip with the wings over it. */
	const FBox2D Kept[] = { { { -54.0, -45.0 }, { 2.0, 46.0 } }, { { 0.0, -26.0 }, { 75.0, 26.0 } }, { { 14.0, 24.0 }, { 47.0, 54.0 } }, { { 75.0, -22.0 }, { 370.0, 22.0 } } };

	/**
	 * What of it stands in the turf (Tools/BunkerMeasures.py: TOWER, BOXES, MAST, CUTTING), as the plan shows it: its middle and half its
	 * size (m) and its turn, for the grass, which would grow through the floors.
	 */
	struct FStanding
	{
		FVector2D Middle;
		FVector2D Half;
		float Turn;
	};
	const FStanding InTheTurf[] = { { { -11.0, 16.4 }, { 3.1, 3.1 }, -39.f }, { { -15.0, -5.0 }, { 2.3, 1.5 }, -36.f }, { { -8.0, -19.0 }, { 2.3, 1.5 }, -36.f }, { { -14.0, -17.0 }, { 0.9, 0.9 }, 0.f },
		{ { -51.5, -4.0 }, { 4.2, 2.0 }, 0.f } };

	/** Where players start in the modes without an aircraft, clear of the ground all run aboard over: far out on the apron, on the crest and behind the hill. Never in the hall, which has two ways out. */
	const FVector2D Starts[] = { { 60.0, -8.0 }, { -18.6, -3.0 }, { -70.0, 12.0 } };

	/**
	 * The hollows nobody gets into (m, its own space): between the land under it and the hall's floor, over the hall's roof and the back
	 * way's, and under the turf of its skirts. The navigation mesh had a floor in each, some 5,100 m2, and who fights beside the hill looks
	 * for hidden places near by, however they are reached (AIronveilBotController::FindCover). Each ends 60 cm or more under the turf.
	 */
	const FBox Sealed[] = {
		FBox(FVector(-60.0, -45.0, -14.0), FVector(13.5, 45.0, -0.55)),
		FBox(FVector(-33.5, -19.0, 7.4), FVector(-5.5, 19.0, 12.0)),
		FBox(FVector(-5.5, -14.5, 9.0), FVector(-2.2, 14.5, 11.6)),
		FBox(FVector(-47.5, -11.2, 2.2), FVector(-36.0, -2.0, 3.0)),
		FBox(FVector(-42.0, -38.0, -0.5), FVector(0.0, -30.0, 1.6)),
		FBox(FVector(-49.0, -29.0, -0.5), FVector(-40.0, -11.0, 1.4)),
		FBox(FVector(-49.0, 11.0, -0.5), FVector(-41.0, 33.0, 0.35)),
	};

	/** Keeps the navigation mesh out of them. Only the generator needs these: the mesh is saved with the map. */
	void Seal(AIronveilAircraftBunker& Bunker)
	{
		for (const FBox& Hollow : Sealed)
		{
			UBoxComponent* const Box = NewObject<UBoxComponent>(&Bunker, NAME_None, RF_Transactional);
			Box->bIsEditorOnly = true;
			Box->SetMobility(EComponentMobility::Static);
			Box->SetupAttachment(Bunker.GetRootComponent());
			Box->SetRelativeLocation(Hollow.GetCenter() * 100.0);
			Box->SetBoxExtent(Hollow.GetExtent() * 100.0, /*bUpdateOverlaps*/ false);
			Box->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			Box->SetGenerateOverlapEvents(false);
			Box->bDynamicObstacle = true;
			Box->SetAreaClassOverride(UNavArea_Null::StaticClass());
			Bunker.AddInstanceComponent(Box);
			Box->RegisterComponent();
		}
	}

	/** What lies on the hall's floor: by the stands and in the corners, out of the ways through it and of the aircraft's wheels. */
	struct FFind
	{
		FVector2D At;
		ELootTier Tier;
		ELootTheme Theme;
	};
	const FFind Finds[] = { { { -14.4, 15.2 }, ELootTier::Good, ELootTheme::Military }, { { -31.9, 5.2 }, ELootTier::Good, ELootTheme::Military }, { { -26.4, -15.4 }, ELootTier::Medium, ELootTheme::Industrial },
		{ { -5.6, -15.9 }, ELootTier::Medium, ELootTheme::Industrial } };

	/** A corner of the strip on its paving, in the bunker's space (cm). */
	FVector3f OnStrip(const FIronveilDepartureSite& Start, double X, double Y, double Lift = 0.0)
	{
		return FVector3f(FVector(X * 100.0, Y * 100.0, Start.GroundAt(X * 100.0) + Lift));
	}

	FVector3f UpFromStrip(const FIronveilDepartureSite& Start, double X) { return FVector3f(FVector(-Start.SlopeAt(X * 100.0), 0.0, 1.0).GetSafeNormal()); }

	/** The strip's mesh: the paving, and in the land's own material what lies over its edge. */
	constexpr int32 PavedSection = 0;
	constexpr int32 FringeSection = 1;

	/**
	 * The paving's edge from the one wing wall's end round apron and strip to the other's, in steps a stride long before the players and longer far out
	 * (m, the bunker's space). No two are alike long: evenly set, their corners lay along the strip like folds in a cloth.
	 */
	TArray<FVector2D> WalkPavingEdge()
	{
		constexpr double Stride = 0.8;
		constexpr double FarStride = 2.5;
		constexpr double WallsEnd = 13.9;
		FRandomStream Random(1913);
		TArray<FVector2D> Places;
		for (const FVector2D& Corner : PavingEdge())
		{
			if (Corner.X < WallsEnd)
			{
				continue;
			}
			const FVector2D From = Places.IsEmpty() ? Corner : Places.Last();
			const FVector2D Way = (Corner - From).GetSafeNormal();
			const double Long = FVector2D::Distance(From, Corner);
			auto StepAt = [&](double Gone) { return FMath::Lerp(Stride, FarStride, FMath::SmoothStep(90.0, 170.0, (From + Way * Gone).X)) * Random.FRandRange(0.6f, 1.4f); };
			for (double Gone = StepAt(0.0); Gone < Long - 0.4 * Stride; Gone += StepAt(Gone))
			{
				Places.Add(From + Way * Gone);
			}
			Places.Add(Corner);
		}
		return Places;
	}

	/**
	 * The band of earth and grass that has grown and washed over the paving's edge all round, 30 to 90 cm of it and farther over the strip's
	 * broken end: a ribbon of the land's own material from under the land over the edge and down into the slabs. It goes out and in slowly, over many
	 * steps, and its crest hardly rises and falls: looked at along the strip each step's own width and height stood there as a tooth. Painted on the
	 * slabs alone it did too, and the paving's mesh met the land in a ruled line (2026-12-28).
	 */
	void LayFringe(FIronveilMeshBuilder& Mesh, const FIronveilMapGeography& Ground, const FSite& Site)
	{
		// How far out of the edge it comes up from under the land, which far out lies up to 25 cm lower there than the slabs (m, cm).
		constexpr double Outside = 1.6;
		constexpr double OutsideLies = -40.0;
		constexpr double CrestOver = 0.05;
		constexpr double InsideLies = -1.2;
		constexpr double StripEnd = IronveilDeparture::StripEnd / 100.0;
		constexpr int32 Columns = 3;
		const FIronveilDepartureSite Start = Site.InWorld();
		// The land's relief is drawn along world X.
		const FVector3f Tangent(FVector(FVector2D(1.0, 0.0).GetRotated(-Site.Yaw), 0.0));
		const TArray<FVector2D> Places = WalkPavingEdge();
		const int32 First = Mesh.NumVertices();
		FRandomStream Random(2812);
		// From -1 to 1 along the edge, from one swell of it to the next so many metres; each use its own swells.
		double Gone = 0.0;
		auto Swell = [&Gone](double Long, double Own) { return FMath::Clamp(1.6 * FMath::PerlinNoise1D(static_cast<float>(Gone / Long + Own)), -1.0, 1.0); };
		for (int32 Index = 0; Index < Places.Num(); ++Index)
		{
			const FVector2D& At = Places[Index];
			const FVector2D Way = (Places[FMath::Min(Index + 1, Places.Num() - 1)] - Places[FMath::Max(Index - 1, 0)]).GetSafeNormal();
			const FVector2D Out(-Way.Y, Way.X);
			Gone += Index > 0 ? FVector2D::Distance(At, Places[Index - 1]) : 0.0;
			const double Much = FMath::Clamp(0.5 + 0.45 * Swell(9.7, 3.1) + 0.3 * Swell(3.7, 41.7) + Random.FRandRange(-0.12f, 0.12f), 0.0, 1.0);
			const double OnEnd = FMath::SmoothStep(StripEnd - 14.0, StripEnd - 5.0, At.X);
			const double Inside = FMath::Lerp(0.4, 1.3, Much) * (1.0 + OnEnd);
			const TPair<double, double> Across[Columns] = { { Outside, OutsideLies }, { -CrestOver, 2.2 + 0.5 * Swell(12.3, 77.3) }, { -Inside, InsideLies } };
			for (const TPair<double, double>& Column : Across)
			{
				const FVector2D Place = At + Out * Column.Key;
				const FVector2D Map = Site.ToMap(Place);
				// As the land's own corners (AddLandVertex in IronveilMapGeography.cpp).
				FLinearColor Weights = Ground.FineGroundWeights(Map);
				Weights.B = static_cast<float>(Ground.FlatLitterAt(Map));
				const int32 Vertex = Mesh.AddVertex(OnStrip(Start, Place.X, Place.Y, Column.Value), UpFromStrip(Start, Place.X), Weights, FVector2f(Place / 100.0));
				Mesh.SetTangent(Vertex, Tangent);
				Mesh.SetData(Vertex, FVector2f(Ground.FlatDataAt(Map)));
			}
			for (int32 Column = 1; Index > 0 && Column < Columns; ++Column)
			{
				const int32 Here = First + Index * Columns + Column;
				Mesh.AddQuad(FringeSection, Here - Columns - 1, Here - Columns, Here, Here - 1, FVector3f::UpVector);
			}
		}
	}
}

void IronveilMapBunker::Claim(FIronveilMapKit& Kit, const FSite& Site)
{
	using namespace IronveilMapBunkerDetail;
	for (const FBox2D& Box : Kept)
	{
		Kit.Reserve(Site.ToMap(Box.GetCenter()), Box.GetExtent(), Site.Yaw, 0.5);
	}
	const FLinearColor Concrete(0.42f, 0.42f, 0.4f);
	for (const FStanding& Thing : InTheTurf)
	{
		Kit.Footprint(Site.ToMap(Thing.Middle), Thing.Half, Site.Yaw + Thing.Turn, Concrete);
	}

	TArray<IronveilBunkerModel::FWay> Ways;
	IronveilBunkerModel::ReadWays(Ways);
	for (const IronveilBunkerModel::FWay& Way : Ways)
	{
		TArray<FVector> Points;
		for (int32 Index = 0; Index < Way.Places.Num(); ++Index)
		{
			const FVector& Place = Way.Places[Index];
			const FVector2D Map = Site.ToMap(FVector2D(Place) / 100.0);
			const bool bOnTheLand = Place.Z <= IronveilBunkerModel::OnTheLand;
			Points.Add(FVector(FIronveilMapGeography::MapToWorld2D(Map), bOnTheLand ? Kit.Geography.HeightAt(Map) : Site.Level + Place.Z));
			if (Index > 0 && bOnTheLand && Way.Places[Index - 1].Z <= IronveilBunkerModel::OnTheLand)
			{
				// Nothing is set down in the way round it.
				constexpr double HalfWay = 2.0;
				const FVector2D From = Site.ToMap(FVector2D(Way.Places[Index - 1]) / 100.0);
				const FVector2D Along = Map - From;
				Kit.Reserve((From + Map) * 0.5, FVector2D(Along.Size() * 0.5 + HalfWay, HalfWay), static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Along.X, Along.Y))), 0.0);
			}
		}
		Kit.Route(FString::Printf(TEXT("%s: %s"), Site.Name, *Way.Name), MoveTemp(Points));
	}

	for (const FVector2D& Local : Starts)
	{
		const FVector2D Map = Site.ToMap(Local);
		Kit.Reserve(Map, FVector2D(1.5, 1.5), Site.Yaw, 0.5);
		// Looking back at the gate, or over it.
		Kit.Spawn(FVector(FIronveilMapGeography::MapToWorld2D(Map), Kit.Geography.HeightAt(Map)), Site.Yaw + 180.f, TEXT("FFA"));
	}

	FRandomStream Random(2060);
	for (const FFind& Find : Finds)
	{
		constexpr float Spread = 40.f;
		Kit.Loot(FVector(FIronveilMapGeography::MapToWorld2D(Site.ToMap(Find.At)), Site.Level), Find.Tier, Random, Find.Theme, Spread);
	}
}

void IronveilMapBunker::Bushes(FIronveilMapKit& Kit, const IronveilMapScans::FLibrary& Scans, const FSite& Site)
{
	struct FBush
	{
		EMapScan Kind;
		FVector2D At;
		float Yaw;
		float Scale;
	};
	// In four bunches, none alike, off the ways round the flanks and to the back door (Tools/BunkerSolids.py's WAYS). Knee to chest high: cover to
	// crouch behind that hides nobody who stands.
	const FBush Set[] = { { EMapScan::ShrubOlive, { -54.0, 12.4 }, 40.f, 1.15f }, { EMapScan::ShrubRustSmall, { -52.7, 14.5 }, 210.f, 1.4f }, { EMapScan::ShrubOliveSmall, { -55.9, 14.0 }, 118.f, 1.25f },
		{ EMapScan::ShrubRust, { -55.0, -14.6 }, 300.f, 1.1f }, { EMapScan::ShrubOliveSmall, { -53.3, -16.5 }, 75.f, 1.5f }, { EMapScan::ShrubOliveSmall, { -54.4, -12.3 }, 160.f, 1.1f },
		{ EMapScan::ShrubOlive, { -48.4, 27.0 }, 255.f, 1.2f }, { EMapScan::ShrubOliveSmall, { -47.2, 29.4 }, 20.f, 1.45f },
		{ EMapScan::ShrubOlive, { -48.0, -27.4 }, 95.f, 1.05f }, { EMapScan::ShrubRustSmall, { -46.4, -29.3 }, 330.f, 1.35f } };
	// The scans' lowest sprays begin a hand over their foot, and the land is drawn in flat triangles.
	constexpr double Sunk = 12.0;
	for (const FBush& Bush : Set)
	{
		const FVector2D Map = Site.ToMap(Bush.At);
		const FVector Foot(FIronveilMapGeography::MapToWorld2D(Map), Kit.Geography.HeightAt(Map) - Sunk);
		Kit.Prop(Scans.Mesh(Bush.Kind), FTransform(FRotator(0.f, Bush.Yaw, 0.f), Foot, FVector(Bush.Scale)), EMapCollision::None, EMapCull::Prop);
	}
}

UStaticMesh* IronveilMapBunker::BuildStrip(const FIronveilMapGeography& Ground, const FSite& Site, const FString& PackageName)
{
	using namespace IronveilMapBunkerDetail;
	const UStaticMesh* const Body = IronveilBunkerModel::LoadPart(TEXT("SM_Bunker"));
	if (!Body)
	{
		return nullptr;
	}
	constexpr double From = IronveilDeparture::ApronEnd / 100.0;
	// Whole up to here; past it the slabs' own broken edge.
	constexpr double To = IronveilDeparture::StripEnd / 100.0 - 10.0;
	constexpr double Bend = IronveilDeparture::StripBend / 100.0;
	// Bent over its first metres, straight from there: a player walks on the start of it, so the bend is drawn in steps of 5 m.
	TArray<double> Rows;
	for (int32 Step = 0; Step <= 8; ++Step)
	{
		Rows.Add(From + Bend * Step / 8.0);
	}
	Rows.Add((Rows.Last() + To) * 0.5);
	Rows.Add(To);
	constexpr double Deep = -60.0;
	const FIronveilDepartureSite Start = Site.InWorld();
	FIronveilMeshBuilder Mesh(2);
	auto Corner = [&](double X, double Y)
	{
		const FVector3f Place = OnStrip(Start, X, Y);
		// The paving's material reads the plan (cm) from the first pair and how much lamplight falls there, none, from the second.
		const int32 Vertex = Mesh.AddVertex(Place, UpFromStrip(Start, X), FLinearColor::White, FVector2f(Place.X, Place.Y));
		Mesh.SetTangent(Vertex, FVector3f::ForwardVector, 1.f);
		Mesh.SetData(Vertex, FVector2f::ZeroVector);
		return Vertex;
	};
	auto Slab = [&](double X0, double X1, double X2, double X3, double Y0, double Y1)
	{
		Mesh.AddQuad(PavedSection, Corner(X0, Y0), Corner(X1, Y0), Corner(X2, Y1), Corner(X3, Y1), FVector3f::UpVector);
	};
	FIronveilMeshCollisionShapes Shapes;
	for (int32 Row = 1; Row < Rows.Num(); ++Row)
	{
		Slab(Rows[Row - 1], Rows[Row], Rows[Row], Rows[Row - 1], -StripHalf, StripHalf);
		TArray<FVector3f>& Hull = Shapes.Hulls.AddDefaulted_GetRef();
		for (const double X : { Rows[Row - 1], Rows[Row] })
		{
			for (const double Lift : { 0.0, Deep })
			{
				Hull.Add(OnStrip(Start, X, -StripHalf, Lift));
				Hull.Add(OnStrip(Start, X, StripHalf, Lift));
			}
		}
	}
	const TConstArrayView<FVector2D> Edge = PavingEdge();
	for (int32 Index = 1; Index < Edge.Num(); ++Index)
	{
		const FVector2D& A = Edge[Index - 1];
		const FVector2D& B = Edge[Index];
		if (A.X > To && B.X > To && !FMath::IsNearlyEqual(A.Y, B.Y))
		{
			Slab(To, A.X, B.X, To, A.Y, B.Y);
		}
	}
	LayFringe(Mesh, Ground, Site);
	return IronveilMeshAssets::SaveStaticMesh(PackageName, { &Mesh }, { 1.f }, { Body->GetMaterial(IronveilBunkerModel::PavingSlot), nullptr }, EIronveilMeshCollision::Simple, Shapes, -1, /*bFullPrecisionUVs*/ true,
		/*ShadowLODs*/ 0);
}

bool IronveilMapBunker::Place(UWorld& World, const FSite& Site, UMaterialInterface* Land, UStaticMesh* Strip, const FString& Folder)
{
	UStaticMesh* const Body = IronveilBunkerModel::LoadPart(TEXT("SM_Bunker"));
	UStaticMesh* const Lamps = IronveilBunkerModel::LoadPart(TEXT("SM_Bunker_Lamps"));
	UStaticMesh* const Rails = IronveilBunkerModel::LoadPart(TEXT("SM_Bunker_Rails"));
	UStaticMesh* const Barrier = IronveilBunkerModel::LoadPart(TEXT("SM_Bunker_Barrier"));
	USkeletalMesh* const Gate = IronveilBunkerModel::LoadGate();
	if (!Body || !Lamps || !Rails || !Barrier || !Gate || !Land || !Strip)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("%s cannot be set down without all of its parts."), Site.Name);
		return false;
	}
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FIronveilDepartureSite Start = Site.InWorld();
	AIronveilAircraftBunker* const Bunker = World.SpawnActor<AIronveilAircraftBunker>(AIronveilAircraftBunker::StaticClass(), Start.GetWorld(), Parameters);
	Bunker->PlaceName = FText::FromString(Site.Name);
	Bunker->StripRise = Site.StripRise;
	Bunker->Body->SetStaticMesh(Body);
	Bunker->Body->SetMaterial(IronveilBunkerModel::HillSlot, Land);
	Bunker->Strip->SetStaticMesh(Strip);
	Bunker->Strip->SetMaterial(IronveilMapBunkerDetail::FringeSection, Land);
	// Level ground, as the terrain and the roads: nothing lies under it to be shaded.
	Bunker->Strip->SetCastShadow(false);
	Bunker->Lamps->SetStaticMesh(Lamps);
	Bunker->Rails->SetStaticMesh(Rails);
	Bunker->Gate->SetSkinnedAssetAndUpdate(Gate);
	Bunker->Barrier->SetStaticMesh(Barrier);
	const double At = Site.BarrierAt * 100.0;
	Bunker->Barrier->SetRelativeLocationAndRotation(FVector(At, 0.0, Start.GroundAt(At)), FRotator(FMath::RadiansToDegrees(FMath::Atan(Start.SlopeAt(At))), 0.0, 0.0));
	IronveilMapBunkerDetail::Seal(*Bunker);
	Bunker->SetActorLabel(Site.Name);
	Bunker->SetFolderPath(*Folder);
	return true;
}

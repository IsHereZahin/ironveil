#include "World/IronveilGroundCover.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UnrealEngine.h"

namespace
{
	// Phones get a sparser, shorter ring and a smaller loading budget a frame: grass is the most expensive thing on
	// screen per square metre.
#if PLATFORM_ANDROID || PLATFORM_IOS
	constexpr float DefaultGroundCoverDensity = 0.6f;
	constexpr float DefaultGroundCoverDistance = 0.75f;
	constexpr int32 TilesPerFrame = 1;
	constexpr int32 InstancesPerFrame = 600;
#else
	constexpr float DefaultGroundCoverDensity = 1.f;
	constexpr float DefaultGroundCoverDistance = 1.f;
	constexpr int32 TilesPerFrame = 2;
	constexpr int32 InstancesPerFrame = 2000;
#endif

	TAutoConsoleVariable<int32> CVarGroundCover(
		TEXT("ironveil.GroundCover"),
		1,
		TEXT("Draw grass, flowers and grain round the player (1) or not (0)."));

	TAutoConsoleVariable<float> CVarGroundCoverDensity(
		TEXT("ironveil.GroundCoverDensity"),
		DefaultGroundCoverDensity,
		TEXT("Ground cover clumps, as a fraction (0..1) of the map's full density; a lower density keeps a subset of the same clumps."));

	TAutoConsoleVariable<float> CVarGroundCoverDistance(
		TEXT("ironveil.GroundCoverDistance"),
		DefaultGroundCoverDistance,
		TEXT("How far ground cover is drawn, as a fraction of each kind's own distance (tall grass and grain, which hide players, never less than their full distance)."));

	TAutoConsoleVariable<int32> CVarGroundCoverStats(
		TEXT("ironveil.GroundCoverStats"),
		0,
		TEXT("Development: log the ground cover's loaded tiles and clumps every two seconds, and how many tiles had to load inside the visible ring."));

	/** Tiles are loaded this far (cm) beyond where a kind's clumps have shrunk away, more when moving fast. */
	constexpr float MinGuard = 800.f;
	constexpr float MaxGuard = 4000.f;
	/** Seconds of movement the guard covers on top of MinGuard. */
	constexpr float GuardSeconds = 0.5f;
	/** A loaded tile is kept at least this long (s), so walking back and forth at the edge never reloads it. */
	constexpr double MinKeepSeconds = 3.0;
	constexpr int32 MaxReleasesPerFrame = 4;
	/** At most this many tiles are scattered a frame, empty ones included (empty ones take no budget otherwise). */
	constexpr int32 MaxScansPerFrame = 16;
	/** A focus moving farther than this in one frame (cm) has jumped: a respawn, a teleport or a new view target. */
	constexpr float JumpDistance = 2500.f;
	/** A view target farther than this from the camera (cm) is not what the player is looking round. */
	constexpr float FocusMaxCameraGap = 1500.f;
	/** The fade's centre follows the focus at once up to this speed (cm/s); a faster hop glides over a few frames. */
	constexpr float FadeFocusMaxSpeed = 3000.f;
	constexpr float FadeFocusGlideRate = 12.f;
	/** The fade band: clumps start shrinking at this fraction of the radius and are gone at the radius. */
	constexpr float FadeStartFraction = 0.65f;
	/**
	 * Clumps are culled on the GPU past the radius plus this (cm), measured from the camera: farther than the camera is
	 * from the player, so a culled clump has always already shrunk away (2.6 m, and 4 m over the dead).
	 */
	constexpr float CullMargin = 500.f;
	/** Clumps sit this far into the ground, so no edge floats over a slope. */
	constexpr float GroundSink = 4.f;
	/** Below this amount a channel grows nothing. */
	constexpr float MinCover = 0.08f;
	/** Clumps lean up to this far off upright either way (degrees). */
	constexpr float MaxLean = 7.f;
	/** The clumping noise's cell (cm), its cut-offs, and the share of the ground its clumps cover on average (measured). */
	constexpr float ClumpCell = 250.f;
	constexpr float ClumpLow = 0.5f;
	constexpr float ClumpHigh = 0.8f;
	constexpr float ClumpMean = 0.28f;
	/** Grass kinds that hide a player lying in them: drawn as far on every platform, so nobody sees what others cannot. */
	constexpr int32 TallGrassChannel = 1;
	constexpr int32 GrainChannel = 3;

	const FName FadeStartParameter(TEXT("FadeStart"));
	const FName FadeEndParameter(TEXT("FadeEnd"));
	const FName FocusParameter(TEXT("Focus"));

	uint32 HashGroundLattice(int32 X, int32 Y, int32 Salt)
	{
		uint32 N = static_cast<uint32>(X) * 73856093u ^ static_cast<uint32>(Y) * 19349663u ^ static_cast<uint32>(Salt) * 83492791u;
		N = (N ^ (N >> 13)) * 1274126177u;
		return (N ^ (N >> 16)) | 1u;
	}

	/** A few deterministic random numbers per lattice point (xorshift). */
	struct FGroundLatticeRandom
	{
		uint32 State;

		explicit FGroundLatticeRandom(uint32 Seed) : State(Seed) {}

		float Next()
		{
			State ^= State << 13;
			State ^= State >> 17;
			State ^= State << 5;
			return static_cast<float>(State & 0xFFFFFF) / 16777215.f;
		}
	};

	/** A smooth noise over the ground (0 to 1, changing over about Cell cm), fixed in the world like the lattice. */
	float GroundNoise(const FVector2D& Point, float Cell, int32 Salt)
	{
		const FVector2D Scaled = Point / Cell;
		const int32 X = FMath::FloorToInt(Scaled.X);
		const int32 Y = FMath::FloorToInt(Scaled.Y);
		const float FX = static_cast<float>(Scaled.X - X);
		const float FY = static_cast<float>(Scaled.Y - Y);
		auto Corner = [Salt](int32 CX, int32 CY) { return FGroundLatticeRandom(HashGroundLattice(CX, CY, Salt)).Next(); };
		const float SX = FX * FX * (3.f - 2.f * FX);
		const float SY = FY * FY * (3.f - 2.f * FY);
		return FMath::Lerp(FMath::Lerp(Corner(X, Y), Corner(X + 1, Y), SX), FMath::Lerp(Corner(X, Y + 1), Corner(X + 1, Y + 1), SX), SY);
	}
}

AIronveilGroundCover::AIronveilGroundCover()
{
	PrimaryActorTick.bCanEverTick = true;
	// After the pawn and the camera have moved, so the tiles and the fade are this frame's.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Static);
	SetCanBeDamaged(false);
}

void AIronveilGroundCover::BeginPlay()
{
	Super::BeginPlay();

	const bool bValidGrids = GridPoints > 1 && Heights.Num() == GridPoints * GridPoints && Cover.Num() == Heights.Num();
	if (GetNetMode() == NM_DedicatedServer || !bValidGrids)
	{
		SetActorTickEnabled(false);
		return;
	}

	States.SetNum(Kinds.Num());
	for (int32 Index = 0; Index < Kinds.Num(); ++Index)
	{
		UMaterialInterface* Parent = Kinds[Index].Look ? Kinds[Index].Look.Get() : (Kinds[Index].Mesh ? Kinds[Index].Mesh->GetMaterial(0) : nullptr);
		Materials.Add(Parent ? UMaterialInstanceDynamic::Create(Parent, this) : nullptr);
		// A spare component per kind made now, so its shaders are ready (precached when it registers) before the
		// first tile needs them.
		if (Kinds[Index].Mesh && Kinds[Index].TileSize > 0.f)
		{
			States[Index].Free.Add(TakeComponent(Index));
		}
	}
}

void AIronveilGroundCover::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	FVector Focus;
	if (!GetFocus(Focus))
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const float DistanceScale = CVarGroundCover.GetValueOnGameThread() != 0 ? FMath::Max(CVarGroundCoverDistance.GetValueOnGameThread(), 0.f) : 0.f;
	const float DensityScale = FMath::Clamp(CVarGroundCoverDensity.GetValueOnGameThread(), 0.f, 1.f);

	// A respawn, a teleport or a new view target is not movement: load round the new spot first and faster, and let
	// the old spot go at once.
	const float Moved = static_cast<float>(FVector::Dist(Focus, LastFocus));
	const bool bJumped = !bHasFocus || Moved > JumpDistance;
	Speed = bJumped ? 0.f : FMath::FInterpTo(Speed, Moved / FMath::Max(DeltaSeconds, 0.001f), DeltaSeconds, 4.f);
	if (bJumped)
	{
		HurryUntil = Now + 1.0;
	}
	LastFocus = Focus;
	bHasFocus = true;
	// The fade's centre glides over a short hop of the focus (a view target switch close by, the focus falling back to
	// the camera) instead of moving the whole fade band in one frame.
	const float FadeGap = static_cast<float>(FVector::Dist(FadeFocus, Focus));
	FadeFocus = bJumped || FadeGap <= FadeFocusMaxSpeed * DeltaSeconds ? Focus : FadeFocus + (Focus - FadeFocus) * FMath::Min(1.f, DeltaSeconds * FadeFocusGlideRate);

	// The engine scales draw distances by the view distance scalability; the cull distances divide it back out.
	const float ViewScale = FMath::Max(GetCachedScalabilityCVars().ViewDistanceScale, 0.1f);
	const bool bViewScaleChanged = !FMath::IsNearlyEqual(ViewScale, CullViewScale);
	CullViewScale = ViewScale;

	const float Above = FMath::Max(0.f, static_cast<float>(Focus.Z) - HeightAt(FVector2D(Focus)) - 200.f);
	const float Guard = FMath::Clamp(MinGuard + GuardSeconds * Speed, MinGuard, MaxGuard);
	Wanted.Reset();
	int32 Released = 0;
	const int32 ReleaseLimit = bJumped ? 64 : MaxReleasesPerFrame;
	for (int32 KindIndex = 0; KindIndex < Kinds.Num(); ++KindIndex)
	{
		const FIronveilGroundCoverKind& Kind = Kinds[KindIndex];
		FKindState& State = States[KindIndex];
		const bool bConceals = Kind.Channel == TallGrassChannel || Kind.Channel == GrainChannel;
		const float Radius = Kind.Distance * (bConceals && DistanceScale > 0.f ? FMath::Max(DistanceScale, 1.f) : DistanceScale);
		if (!FMath::IsNearlyEqual(Radius, State.Radius) || !FMath::IsNearlyEqual(DensityScale, State.Density))
		{
			// New settings: the tiles are scattered again (they grow back in where they are in sight).
			ReleaseAll(KindIndex);
			State.Radius = Radius;
			State.Density = DensityScale;
			ApplyRadius(KindIndex);
		}
		else if (bViewScaleChanged)
		{
			ApplyRadius(KindIndex);
		}
		if (UMaterialInstanceDynamic* Material = Materials[KindIndex])
		{
			Material->SetVectorParameterValue(FocusParameter, FLinearColor(FVector3f(FadeFocus)));
		}
		if (!Kind.Mesh || Kind.TileSize <= 0.f || Radius <= 0.f || DensityScale <= 0.f)
		{
			continue;
		}

		const float Load = Radius + Guard;
		const float Keep = Load + FMath::Max(MinGuard, 0.5f * Kind.TileSize);
		for (auto It = State.Tiles.CreateIterator(); It; ++It)
		{
			FTile& Tile = It.Value();
			if (Released < ReleaseLimit && (bJumped || Now - Tile.LoadedAt > MinKeepSeconds) && TileMetric(KindIndex, It.Key(), Focus, Above) > Keep)
			{
				ReleaseTile(KindIndex, Tile);
				It.RemoveCurrent();
				++Released;
				continue;
			}
			// A component waits for its shaders before it gets a render proxy: its grow-in starts when it is first drawn.
			if (!Tile.bStamped && Tile.Component->SceneProxy)
			{
				Tile.Component->SetCustomPrimitiveDataFloat(0, static_cast<float>(Now) + 1.f);
				Tile.bStamped = true;
			}
		}

		const FIntPoint Low(FMath::FloorToInt((Focus.X - Load) / Kind.TileSize), FMath::FloorToInt((Focus.Y - Load) / Kind.TileSize));
		const FIntPoint High(FMath::FloorToInt((Focus.X + Load) / Kind.TileSize), FMath::FloorToInt((Focus.Y + Load) / Kind.TileSize));
		for (int32 X = Low.X; X <= High.X; ++X)
		{
			for (int32 Y = Low.Y; Y <= High.Y; ++Y)
			{
				const FIntPoint Tile(X, Y);
				const float Metric = TileMetric(KindIndex, Tile, Focus, Above);
				if (Metric <= Load && !State.Tiles.Contains(Tile) && !State.Empty.Contains(Tile))
				{
					// Ranked by how far beyond its own kind's visible edge it is, so all kinds share one queue.
					Wanted.Add({ KindIndex, Tile, Metric - Radius });
				}
			}
		}
	}

	Wanted.Sort([](const FWantedTile& A, const FWantedTile& B) { return A.Urgency < B.Urgency; });
	// Just jumped, or behind (a wanted tile already in sight): catch up four times faster.
	const bool bHurry = Now < HurryUntil || (Wanted.Num() > 0 && Wanted[0].Urgency < 0.f);
	const int32 TileLimit = (bHurry ? 4 : 1) * TilesPerFrame;
	const int32 InstanceLimit = (bHurry ? 4 : 1) * InstancesPerFrame;
	int32 Tiles = 0;
	int32 Instances = 0;
	for (int32 Index = 0; Index < Wanted.Num() && Index < MaxScansPerFrame && Tiles < TileLimit && Instances < InstanceLimit; ++Index)
	{
		const int32 Added = LoadTile(Wanted[Index], Now);
		if (Added > 0)
		{
			++Tiles;
			Instances += Added;
			if (Wanted[Index].Urgency < 0.f && !bJumped && Now >= HurryUntil)
			{
				++LateLoads;
			}
		}
	}

#if !UE_BUILD_SHIPPING
	if (CVarGroundCoverStats.GetValueOnGameThread() != 0 && Now >= NextStatsAt)
	{
		NextStatsAt = Now + 2.0;
		int32 LoadedTiles = 0;
		int32 LoadedInstances = 0;
		for (const FKindState& State : States)
		{
			for (const TPair<FIntPoint, FTile>& Pair : State.Tiles)
			{
				++LoadedTiles;
				LoadedInstances += Pair.Value.Component->GetInstanceCount();
			}
		}
		UE_LOG(LogIronveil, Display, TEXT("Ground cover: %d tiles, %d clumps loaded; %d tiles loaded inside the visible ring while moving (should stay 0); speed %.0f cm/s."),
			LoadedTiles, LoadedInstances, LateLoads, Speed);
	}
#endif
}

bool AIronveilGroundCover::GetFocus(FVector& OutFocus) const
{
	const UWorld* World = GetWorld();
	const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
	const APlayerCameraManager* Camera = Player ? Player->PlayerCameraManager.Get() : nullptr;
	if (!Camera)
	{
		return false;
	}
	const FVector CameraLocation = Camera->GetCameraLocation();
	const AActor* Target = Camera->GetViewTarget();
	// The player being watched (yourself, or whoever you spectate), so turning the camera round them changes nothing;
	// a camera far from any player (a free camera, a death view) has the grass round itself.
	const bool bNearTarget = Target && FVector::DistSquared(Target->GetActorLocation(), CameraLocation) < FMath::Square(FocusMaxCameraGap);
	OutFocus = bNearTarget ? Target->GetActorLocation() : CameraLocation;
	return true;
}

float AIronveilGroundCover::TileMetric(int32 KindIndex, const FIntPoint& Tile, const FVector& Focus, float Above) const
{
	const float Size = Kinds[KindIndex].TileSize;
	const FVector2D Min(Tile.X * Size, Tile.Y * Size);
	const FVector2D Nearest(FMath::Clamp<double>(Focus.X, Min.X, Min.X + Size), FMath::Clamp<double>(Focus.Y, Min.Y, Min.Y + Size));
	// Height over the ground counts too, so a player high in the air (parachuting) loads nothing until near the ground.
	return FMath::Sqrt(static_cast<float>(FVector2D::DistSquared(FVector2D(Focus), Nearest)) + FMath::Square(Above));
}

void AIronveilGroundCover::ScatterTile(int32 KindIndex, const FIntPoint& Tile, float DensityScale, TArray<FTransform>& Out) const
{
	const FIronveilGroundCoverKind& Kind = Kinds[KindIndex];
	if (Kind.Density <= 0.f)
	{
		return;
	}
	// One candidate per cell of the full-density lattice, fixed in the world: a lower density keeps a subset of the
	// same clumps (phones show some of what a PC shows, at the same spots), and a tile loaded again is identical. A kind
	// that gathers into clumps has a denser lattice, thinned out between its clumps.
	const float Gather = 1.f + FMath::Max(Kind.Clumping, 0.f);
	const float Spacing = 100.f / FMath::Sqrt(Kind.Density * Gather);
	const FVector2D Min(Tile.X * Kind.TileSize, Tile.Y * Kind.TileSize);
	const FVector2D Max = Min + FVector2D(Kind.TileSize);
	const float GridMax = (GridPoints - 1) * GridSpacing;
	for (int32 I = FMath::FloorToInt(Min.X / Spacing); I <= FMath::FloorToInt(Max.X / Spacing); ++I)
	{
		for (int32 J = FMath::FloorToInt(Min.Y / Spacing); J <= FMath::FloorToInt(Max.Y / Spacing); ++J)
		{
			FGroundLatticeRandom Random(HashGroundLattice(I, J, KindIndex * 7919 + 17));
			// Each draw into its own value, one at a time, so every compiler takes them in the same order.
			const float JitterX = Random.Next();
			const float JitterY = Random.Next();
			const float Keep = Random.Next();
			const float Size = Random.Next();
			const float Pitch = Random.Next();
			const float Yaw = Random.Next();
			const float Roll = Random.Next();
			const float Thin = Random.Next();
			const FVector2D Point((I + JitterX) * Spacing, (J + JitterY) * Spacing);
			// Each point belongs to the one tile whose half-open square holds it: no clump is doubled or dropped at a seam.
			if (Point.X < Min.X || Point.X >= Max.X || Point.Y < Min.Y || Point.Y >= Max.Y)
			{
				continue;
			}
			const FVector2D InGrid = Point - GridOrigin;
			if (InGrid.X < 0.f || InGrid.Y < 0.f || InGrid.X >= GridMax || InGrid.Y >= GridMax)
			{
				continue;
			}
			const float Amount = CoverAt(Point, Kind.Channel);
			// Kept in proportion to the clump noise, scaled so that on average one candidate in Gather is kept.
			// Kinds of one channel gather in the same places: with drifts of its own the tall grass stood out of the bare turf
			// between the rough grass's, one pale tuft at a time (vegetation review, round 7, 2026-12-28).
			const float Bunch = Gather > 1.f
				? FMath::Min(FMath::SmoothStep(ClumpLow, ClumpHigh, GroundNoise(Point, ClumpCell, Kind.Channel * 7919 + 29)) / (Gather * ClumpMean), 1.f)
				: 1.f;
			if (Amount < MinCover || Keep > Amount * Bunch || Thin >= DensityScale)
			{
				continue;
			}
			// Thinner cover is shorter as well as sparser, so patches fade out at their edges.
			const float Scale = FMath::Lerp(Kind.MinScale, Kind.MaxScale, Size) * (0.7f + 0.3f * Amount);
			FQuat Rotation = FRotator((Pitch - 0.5f) * 2.f * MaxLean, Yaw * 360.f, (Roll - 0.5f) * 2.f * MaxLean).Quaternion();
			if (Kind.bOnSlope)
			{
				const float Reach = 60.f;
				const FVector Slope(HeightAt(Point - FVector2D(Reach, 0.f)) - HeightAt(Point + FVector2D(Reach, 0.f)), HeightAt(Point - FVector2D(0.f, Reach)) - HeightAt(Point + FVector2D(0.f, Reach)),
					2.f * Reach);
				Rotation = FQuat::FindBetweenNormals(FVector::UpVector, Slope.GetSafeNormal()) * FRotator(0.f, Yaw * 360.f, 0.f).Quaternion();
			}
			Out.Emplace(Rotation, FVector(Point.X, Point.Y, HeightAt(Point) - GroundSink), FVector(Scale));
		}
	}
}

int32 AIronveilGroundCover::LoadTile(const FWantedTile& WantedTile, double Now)
{
	FKindState& State = States[WantedTile.Kind];
	Scratch.Reset();
	ScatterTile(WantedTile.Kind, WantedTile.Tile, State.Density, Scratch);
	if (Scratch.Num() == 0)
	{
		State.Empty.Add(WantedTile.Tile);
		return 0;
	}
	UInstancedStaticMeshComponent* Component = TakeComponent(WantedTile.Kind);
	ApplyCullDistances(WantedTile.Kind, *Component);
	Component->AddInstances(Scratch, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true, /*bUpdateNavigation*/ false);
	// Timed again when its proxy first exists; a tile in sight then grows in over half a second instead of popping.
	Component->SetCustomPrimitiveDataFloat(0, static_cast<float>(Now) + 1.f);
	FTile& Tile = State.Tiles.Add(WantedTile.Tile);
	Tile.Component = Component;
	Tile.LoadedAt = Now;
	Tile.bStamped = false;
	return Scratch.Num();
}

UInstancedStaticMeshComponent* AIronveilGroundCover::TakeComponent(int32 KindIndex)
{
	FKindState& State = States[KindIndex];
	if (State.Free.Num() > 0)
	{
		return State.Free.Pop(EAllowShrinking::No);
	}
	// A plain instanced component: drawn whole from its first frame (no cluster tree to build), culled and given its
	// level of detail per clump on the GPU.
	UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
	Component->SetMobility(EComponentMobility::Static);
	Component->SetStaticMesh(Kinds[KindIndex].Mesh);
	if (Materials.IsValidIndex(KindIndex) && Materials[KindIndex])
	{
		Component->SetMaterial(0, Materials[KindIndex]);
	}
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetCanEverAffectNavigation(false);
	Component->SetCastShadow(false);
	// Grass stays out of distance fields, global illumination and ray tracing, and takes no decals.
	Component->bAffectDistanceFieldLighting = false;
	Component->bAffectDynamicIndirectLighting = false;
	Component->bVisibleInRayTracing = false;
	Component->bReceivesDecals = false;
	// Nor does it write its own motion in the wind: a second drawing of every tile, for blades that sway a centimetre.
	Component->bWorldPositionOffsetWritesVelocity = false;
	Component->SetupAttachment(RootComponent);
	Component->RegisterComponent();
	Components.Add(Component);
	return Component;
}

void AIronveilGroundCover::ReleaseTile(int32 KindIndex, FTile& Tile)
{
	// Only ever out of sight. An instanced component with no instances has no render proxy, so a spare one costs nothing.
	Tile.Component->ClearInstances();
	States[KindIndex].Free.Add(Tile.Component);
}

void AIronveilGroundCover::ReleaseAll(int32 KindIndex)
{
	FKindState& State = States[KindIndex];
	for (TPair<FIntPoint, FTile>& Pair : State.Tiles)
	{
		ReleaseTile(KindIndex, Pair.Value);
	}
	State.Tiles.Reset();
	State.Empty.Reset();
}

void AIronveilGroundCover::ApplyRadius(int32 KindIndex)
{
	FKindState& State = States[KindIndex];
	if (UMaterialInstanceDynamic* Material = Materials[KindIndex])
	{
		Material->SetScalarParameterValue(FadeStartParameter, State.Radius * FadeStartFraction);
		Material->SetScalarParameterValue(FadeEndParameter, FMath::Max(State.Radius, 1.f));
	}
	for (TPair<FIntPoint, FTile>& Pair : State.Tiles)
	{
		ApplyCullDistances(KindIndex, *Pair.Value.Component);
	}
}

void AIronveilGroundCover::ApplyCullDistances(int32 KindIndex, UInstancedStaticMeshComponent& Component) const
{
	// Measured from the camera and scaled by the view distance scalability, which the engine applies: dividing it back
	// out keeps grass that still shows from being cut at any quality setting.
	const float Reach = (States[KindIndex].Radius + CullMargin) / FMath::Max(CullViewScale, 0.1f);
	// Each clump past the band (already shrunk away) is skipped on the GPU...
	Component.SetCullDistances(0, FMath::CeilToInt(Reach));
	// ...and a whole tile past it (its middle plus half its diagonal) draws nothing at all.
	Component.SetCullDistance(Reach + Kinds[KindIndex].TileSize * 0.7072f / FMath::Max(CullViewScale, 0.1f));
}

float AIronveilGroundCover::HeightAt(const FVector2D& World) const
{
	const float GX = (World.X - GridOrigin.X) / GridSpacing;
	const float GY = (World.Y - GridOrigin.Y) / GridSpacing;
	const int32 I = FMath::Clamp(FMath::FloorToInt(GX), 0, GridPoints - 2);
	const int32 J = FMath::Clamp(FMath::FloorToInt(GY), 0, GridPoints - 2);
	// FX runs along world Y and FY along world X, as the map generator's cells split along the same diagonal.
	const float FX = FMath::Clamp(GY - J, 0.f, 1.f);
	const float FY = FMath::Clamp(GX - I, 0.f, 1.f);
	auto At = [this](int32 Row, int32 Column) { return static_cast<float>(Heights[Row * GridPoints + Column]) + HeightOffset; };
	const float H00 = At(I, J);
	const float HAlongY = At(I, J + 1);
	const float HAlongX = At(I + 1, J);
	const float H11 = At(I + 1, J + 1);
	if (FX + FY <= 1.f)
	{
		return H00 + (HAlongY - H00) * FX + (HAlongX - H00) * FY;
	}
	return H11 + (HAlongX - H11) * (1.f - FX) + (HAlongY - H11) * (1.f - FY);
}

float AIronveilGroundCover::CoverAt(const FVector2D& World, int32 Channel) const
{
	const float GX = (World.X - GridOrigin.X) / GridSpacing;
	const float GY = (World.Y - GridOrigin.Y) / GridSpacing;
	const int32 I = FMath::Clamp(FMath::FloorToInt(GX), 0, GridPoints - 2);
	const int32 J = FMath::Clamp(FMath::FloorToInt(GY), 0, GridPoints - 2);
	const float FX = FMath::Clamp(GX - I, 0.f, 1.f);
	const float FY = FMath::Clamp(GY - J, 0.f, 1.f);
	auto At = [this, Channel](int32 Row, int32 Column)
	{
		const FColor& Value = Cover[Row * GridPoints + Column];
		const uint8 Byte = Channel == 0 ? Value.R : (Channel == 1 ? Value.G : (Channel == 2 ? Value.B : Value.A));
		return Byte / 255.f;
	};
	return FMath::Lerp(FMath::Lerp(At(I, J), At(I, J + 1), FY), FMath::Lerp(At(I + 1, J), At(I + 1, J + 1), FY), FX);
}

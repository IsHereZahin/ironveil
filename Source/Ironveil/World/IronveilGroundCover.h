#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "IronveilGroundCover.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;

/** One kind of ground cover (a grass, flower or grain clump) and where it grows: one channel of the cover map. */
USTRUCT()
struct FIronveilGroundCoverKind
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	TObjectPtr<UStaticMesh> Mesh;

	/** The material it wears here instead of its mesh's own (a map's grass reading that map's ground textures); none for the mesh's. */
	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	TObjectPtr<UMaterialInterface> Look;

	/** Clumps per square metre where its channel is full. */
	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	float Density = 1.f;

	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	float MinScale = 0.8f;

	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	float MaxScale = 1.2f;

	/** Seen within this distance of the player (cm), times ironveil.GroundCoverDistance; shrinks away toward it. */
	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	float Distance = 4000.f;

	/** The side of the square tiles it is loaded in (cm), anchored at the world's origin. */
	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	float TileSize = 1600.f;

	/** The cover map channel it reads: 0 R, 1 G, 2 B, 3 A. */
	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	int32 Channel = 0;

	/**
	 * How much it gathers into clumps a metre or two across, as tall grass and flowers grow, rather than spreading
	 * evenly (0). Its lattice is 1 + Clumping times as dense and a slow noise keeps the clumps, so about as many grow.
	 */
	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	float Clumping = 0.f;

	/** Laid along the ground's slope, for a patch wide enough that one edge would float and the other sink; else upright. */
	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	bool bOnSlope = false;
};

/**
 * Grass, flowers and grain round the player, so the land reads as a real place up close without storing millions of
 * instances in the map. The map's generator bakes two grids over the playable area: the ground's height (matching the
 * terrain mesh exactly) and how much of each kind grows there.
 *
 * At run time each kind is loaded in square tiles fixed in the world, each scattered once from a hashed lattice (the
 * same clumps always come back to the same spots) into its own instanced component, and kept until it is well out of
 * range. Tiles load beyond the distance where the clumps have shrunk away and are never refilled in sight, so nothing
 * appears, vanishes or changes while the player moves or turns. The material shrinks each clump into its root by its
 * distance from the player (the camera's view target), so the edge of the grass is a smooth band that moves only with
 * the player. Purely visual: no collision, no shadows, nothing on a dedicated server.
 */
UCLASS(NotBlueprintable)
class IRONVEIL_API AIronveilGroundCover : public AActor
{
	GENERATED_BODY()

public:
	AIronveilGroundCover();

	/** The grids' first point (smallest world X and Y, cm). */
	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	FVector2D GridOrigin = FVector2D::ZeroVector;

	/** Between neighbouring points (cm). */
	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	float GridSpacing = 312.5f;

	/** Points per side; both grids are GridPoints squared, row I along world X, column J along world Y. */
	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	int32 GridPoints = 0;

	/** The ground's height at each point, in cm above HeightOffset. */
	UPROPERTY()
	TArray<uint16> Heights;

	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	float HeightOffset = -2000.f;

	/** How much of each kind grows at each point, 0..255 per channel. */
	UPROPERTY()
	TArray<FColor> Cover;

	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	TArray<FIronveilGroundCoverKind> Kinds;

	/** The ground height (cm) at a world XY inside the grid, on the terrain mesh's own triangles. */
	float HeightAt(const FVector2D& World) const;

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	/** One loaded tile of one kind. Its component is also held in Components, for the garbage collector. */
	struct FTile
	{
		UInstancedStaticMeshComponent* Component = nullptr;
		double LoadedAt = 0.0;
		/** Whether its grow-in has been timed from the frame it was first drawn. */
		bool bStamped = false;
	};

	/** Per kind: its loaded tiles, the tiles known to grow nothing, spare components, and the settings they were made at. */
	struct FKindState
	{
		TMap<FIntPoint, FTile> Tiles;
		TSet<FIntPoint> Empty;
		TArray<UInstancedStaticMeshComponent*> Free;
		float Radius = -1.f;
		float Density = -1.f;
	};

	/** A tile to load, and how far its nearest point is beyond the kind's visible edge (cm; below 0 it is overdue). */
	struct FWantedTile
	{
		int32 Kind = 0;
		FIntPoint Tile;
		float Urgency = 0.f;
	};

	/** The point the grass is seen round (the player the camera follows, or a camera far from any player). */
	bool GetFocus(FVector& OutFocus) const;
	/** How far a tile is from Focus (cm): to its nearest point across the ground, and up to a focus high in the air. */
	float TileMetric(int32 KindIndex, const FIntPoint& Tile, const FVector& Focus, float Above) const;
	/** The clumps of one tile, at a density scale (0..1) that keeps a stable subset of the full lattice. */
	void ScatterTile(int32 KindIndex, const FIntPoint& Tile, float DensityScale, TArray<FTransform>& Out) const;
	/** Loads a tile; returns how many clumps it holds (0 for a tile that grows nothing, then remembered as empty). */
	int32 LoadTile(const FWantedTile& Wanted, double Now);
	UInstancedStaticMeshComponent* TakeComponent(int32 KindIndex);
	void ReleaseTile(int32 KindIndex, FTile& Tile);
	void ReleaseAll(int32 KindIndex);
	/** Sets a kind's fade band and the distances its components draw to, from its current radius. */
	void ApplyRadius(int32 KindIndex);
	void ApplyCullDistances(int32 KindIndex, UInstancedStaticMeshComponent& Component) const;
	/** A channel's amount (0..1) at a world XY, blended between the grid points. */
	float CoverAt(const FVector2D& World, int32 Channel) const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;

	/** One per kind, shared by all its tiles: its fade band and the focus are set here. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;

	TArray<FKindState> States;
	TArray<FWantedTile> Wanted;
	TArray<FTransform> Scratch;
	FVector LastFocus = FVector::ZeroVector;
	/** Where the material's fade is centred: the focus, gliding over a short hop rather than snapping. */
	FVector FadeFocus = FVector::ZeroVector;
	bool bHasFocus = false;
	/** How fast the focus moves (cm/s, smoothed): faster movement loads tiles farther ahead. */
	float Speed = 0.f;
	/** After a respawn or a teleport, tiles load several times faster until then. */
	double HurryUntil = 0.0;
	/** The view distance scalability the cull distances were last set for. */
	float CullViewScale = -1.f;

	// Development builds: how many tiles had to load already inside the visible ring (they grow in, they do not pop),
	// and the most that were loaded at once, for ironveil.GroundCoverStats.
	int32 LateLoads = 0;
	int32 StatsLoads = 0;
	double NextStatsAt = 0.0;
};

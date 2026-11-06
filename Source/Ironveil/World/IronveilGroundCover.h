#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "IronveilGroundCover.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UStaticMesh;

/** One kind of ground cover (a grass, flower or reed clump) and where it grows: one channel of the cover map. */
USTRUCT()
struct FIronveilGroundCoverKind
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	TObjectPtr<UStaticMesh> Mesh;

	/** Clumps per square metre where its channel is full. */
	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	float Density = 1.f;

	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	float MinScale = 0.8f;

	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	float MaxScale = 1.2f;

	/** Drawn within this distance of the camera (cm), times ironveil.GroundCoverDistance; shrinks away toward it. */
	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	float Distance = 4000.f;

	/** The cover map channel it reads: 0 R, 1 G, 2 B, 3 A. */
	UPROPERTY(EditAnywhere, Category = "Ground Cover")
	int32 Channel = 0;
};

/**
 * Grass, flowers and reeds round the viewer, so the land reads as a real place up close without storing millions of
 * instances in the map. The map's generator bakes two grids over the playable area: the ground's height (matching the
 * terrain mesh exactly) and how much of each kind grows there. At run time each kind is scattered over a ring round the
 * camera from a fixed, hashed lattice (the same clumps come back to the same spots), rebuilt as the camera moves on.
 * Purely visual: no collision, no shadows, nothing on a dedicated server.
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
	bool GetViewLocation(FVector& OutLocation) const;
	/** Re-scatters one kind round Center within Radius (cm). */
	void Rebuild(int32 KindIndex, const FVector2D& Center, float Radius, float DensityScale);
	/** A channel's amount (0..1) at a world XY, blended between the grid points. */
	float CoverAt(const FVector2D& World, int32 Channel) const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Components;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;

	/** Per kind: where it was last scattered round, at which radius and density. */
	TArray<FVector2D> BuiltCenters;
	TArray<float> BuiltRadii;
	TArray<float> BuiltDensities;
};

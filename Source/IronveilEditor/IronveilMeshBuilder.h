#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UStaticMesh;
struct FMeshDescription;

/**
 * Geometry built in code for the generated maps: triangles in sections (one material each), with per-vertex normals and
 * colours, written out as static mesh assets. Faces are added with the side they face, so the winding is always right.
 */
class FIronveilMeshBuilder
{
public:
	struct FVertex
	{
		FVector3f Position = FVector3f::ZeroVector;
		FVector3f Normal = FVector3f::UpVector;
		FVector2f UV = FVector2f::ZeroVector;
		FLinearColor Color = FLinearColor::White;
		/** The direction the texture's U runs along the surface, for normal maps; zero picks any direction. */
		FVector3f Tangent = FVector3f::ZeroVector;
	};

	explicit FIronveilMeshBuilder(int32 SectionCount = 1);

	int32 AddVertex(const FVector3f& Position, const FVector3f& Normal, const FLinearColor& Color = FLinearColor::White, const FVector2f& UV = FVector2f::ZeroVector);
	/** Sets a vertex's tangent (see FVertex::Tangent). */
	void SetTangent(int32 Vertex, const FVector3f& Tangent);
	/** A triangle seen from the side Facing points to (its winding is chosen to match). */
	void AddTriangle(int32 Section, int32 A, int32 B, int32 C, const FVector3f& Facing);
	/** A quad A-B-C-D (in order round its edge) seen from Facing. */
	void AddQuad(int32 Section, int32 A, int32 B, int32 C, int32 D, const FVector3f& Facing);

	/** A box with flat faces, HalfSize along its own axes, turned by Rotation about Center. */
	void AddBox(int32 Section, const FVector3f& Center, const FVector3f& HalfSize, const FQuat4f& Rotation, const FLinearColor& Color);

	/**
	 * A tube from Base along Axis for Length, Sides round, its radius going from BaseRadius to TopRadius; smooth sides,
	 * optional flat caps.
	 */
	void AddTube(int32 Section, const FVector3f& Base, const FVector3f& Axis, float Length, float BaseRadius, float TopRadius, int32 Sides,
		const FLinearColor& Color, bool bCaps = true, const FLinearColor* TopColor = nullptr);

	/**
	 * A rounded lump: a sphere of Radii (subdivided Detail times from an octahedron) pushed in and out by noise of the
	 * given Roughness. Colour comes from ColorAt(unit direction from the centre).
	 */
	void AddBlob(int32 Section, const FVector3f& Center, const FVector3f& Radii, int32 Detail, float Roughness, int32 Seed,
		TFunctionRef<FLinearColor(const FVector3f&)> ColorAt);

	/** Copies another builder's triangles in, moved by Transform (its sections map to the same indices). */
	void Append(const FIronveilMeshBuilder& Other, const FTransform3f& Transform);

	int32 NumTriangles() const;
	FBox3f GetBounds() const;
	const TArray<FVertex>& GetVertices() const { return Vertices; }
	/** A section's triangles, three vertex indices each. */
	const TArray<int32>& GetSectionIndices(int32 Section) const { return SectionIndices[Section]; }

	void ToMeshDescription(FMeshDescription& Description) const;

private:
	TArray<FVertex> Vertices;
	TArray<TArray<int32>> SectionIndices;
};

/** How a generated mesh collides. */
enum class EIronveilMeshCollision : uint8
{
	/** Nothing: walked and shot through (leaves, grass, small props). */
	None,
	/** Its own triangles (terrain, hulls): exact, for static scenery. */
	Exact,
	/** The boxes and capsules given (a tree's trunk). */
	Simple
};

struct FIronveilMeshCollisionShapes
{
	TArray<FBox3f> Boxes;
	/** Capsules: a centre, a radius and the length between the end caps' centres, upright. */
	struct FCapsule
	{
		FVector3f Center;
		float Radius;
		float Length;
	};
	TArray<FCapsule> Capsules;
};

namespace IronveilMeshAssets
{
	/**
	 * Saves the builders as one static mesh asset (LODs[0] is the full detail), each section with its material, each
	 * LOD shown from its screen size down. With Exact collision, only the first CollisionSections sections collide
	 * (all of them when negative). bFullPrecisionUVs keeps long UV runs exact (a road's markings). Returns null on failure.
	 */
	UStaticMesh* SaveStaticMesh(const FString& PackageName, const TArray<const FIronveilMeshBuilder*>& LODs, const TArray<float>& ScreenSizes,
		const TArray<UMaterialInterface*>& SectionMaterials, EIronveilMeshCollision Collision, const FIronveilMeshCollisionShapes& Shapes = FIronveilMeshCollisionShapes(),
		int32 CollisionSections = -1, bool bFullPrecisionUVs = false);
}

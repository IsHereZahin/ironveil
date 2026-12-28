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
		/** Which way the texture's V runs from there: -1 along the tangent crossed with the normal, 1 the other way. */
		float BinormalSign = -1.f;
		/** Values a material reads from the second UV channel (a merged building's weathering); see SetData. */
		FVector2f Data = FVector2f::ZeroVector;
	};

	explicit FIronveilMeshBuilder(int32 SectionCount = 1);

	int32 AddVertex(const FVector3f& Position, const FVector3f& Normal, const FLinearColor& Color = FLinearColor::White, const FVector2f& UV = FVector2f::ZeroVector);
	/** Sets a vertex's tangent (see FVertex::Tangent). */
	void SetTangent(int32 Vertex, const FVector3f& Tangent, float BinormalSign = -1.f);
	/** Sets a vertex's data (see FVertex::Data); a mesh with any written gets a second UV channel. */
	void SetData(int32 Vertex, const FVector2f& Data);
	/** Values for a UV channel after the second (2 and on), for a mesh moved by its material; Append does not carry them over. */
	void SetChannel(int32 Channel, int32 Vertex, const FVector2f& Data);
	/** A direction as two numbers from -1 to 1 (octahedral), for SetData; UnpackDirection is the HLSL that turns "Packed" back into it. */
	static FVector2f PackDirection(const FVector3f& Direction);
	static const TCHAR* const UnpackDirection;
	/** A triangle seen from the side Facing points to (its winding is chosen to match). */
	void AddTriangle(int32 Section, int32 A, int32 B, int32 C, const FVector3f& Facing);
	/** A quad A-B-C-D (in order round its edge) seen from Facing. */
	void AddQuad(int32 Section, int32 A, int32 B, int32 C, int32 D, const FVector3f& Facing);

	/** A box with flat faces, HalfSize along its own axes, turned by Rotation about Center. */
	void AddBox(int32 Section, const FVector3f& Center, const FVector3f& HalfSize, const FQuat4f& Rotation, const FLinearColor& Color);
	/**
	 * A box whose edges are cut back by Bevel (a 45-degree strip, its normals turning from one face's to the other's, so
	 * the edge catches a line of light): the edges whose bits are set in Edges, edge (Along, LowSign, HighSign) at bit
	 * Along * 4 + (LowSign > 0 ? 2 : 0) + (HighSign > 0 ? 1 : 0), where Along is the axis it runs along and LowSign and
	 * HighSign the sides of the other two axes, lower axis first (BevelledEdge). Its faces along its own X are cut into
	 * Segments strips (for data that changes along them). Each vertex's data is DataAt(its position, its normal).
	 */
	void AddBevelledBox(int32 Section, const FVector3f& Center, const FVector3f& HalfSize, const FQuat4f& Rotation, float Bevel, uint32 Edges, int32 Segments,
		const FLinearColor& Color, TFunctionRef<FVector2f(const FVector3f& Position, const FVector3f& Normal)> DataAt);
	/** AddBevelledBox's bit for the edge along axis Along (0 to 2) on the LowSign side of the lower other axis and the HighSign side of the higher. */
	static int32 BevelledEdge(int32 Along, float LowSign, float HighSign) { return Along * 4 + (LowSign > 0.f ? 2 : 0) + (HighSign > 0.f ? 1 : 0); }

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
	int32 NumVertices() const { return Vertices.Num(); }
	FBox3f GetBounds() const;
	const TArray<FVertex>& GetVertices() const { return Vertices; }
	/** A section's triangles, three vertex indices each. */
	const TArray<int32>& GetSectionIndices(int32 Section) const { return SectionIndices[Section]; }

	void ToMeshDescription(FMeshDescription& Description) const;

private:
	TArray<FVertex> Vertices;
	TArray<TArray<int32>> SectionIndices;
	bool bHasData = false;
	/** Channel 2 and on, a value a vertex. */
	TArray<TArray<FVector2f>> MoreChannels;
};

/** How a generated mesh collides. */
enum class EIronveilMeshCollision : uint8
{
	/** Nothing: walked and shot through (leaves, grass, small props). */
	None,
	/** Its own triangles (terrain, hulls): exact, for static scenery. */
	Exact,
	/** The boxes, capsules and convex bodies given (a tree's trunk). */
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
	/** Convex bodies, each by its corners. */
	TArray<TArray<FVector3f>> Hulls;
};

namespace IronveilMeshAssets
{
	/**
	 * Saves the builders as one static mesh asset (LODs[0] is the full detail), each section with its material, each
	 * LOD shown from its screen size down. With Exact collision, only the first CollisionSections sections collide
	 * (all of them when negative). bFullPrecisionUVs keeps long UV runs exact (a road's markings). The first ShadowLODs LODs
	 * cast shadows (all of them when negative): a small plant's or prop's is lost to sight long before the thing is, and costs
	 * a draw call in every cascade. Returns null on failure.
	 */
	UStaticMesh* SaveStaticMesh(const FString& PackageName, const TArray<const FIronveilMeshBuilder*>& LODs, const TArray<float>& ScreenSizes,
		const TArray<UMaterialInterface*>& SectionMaterials, EIronveilMeshCollision Collision, const FIronveilMeshCollisionShapes& Shapes = FIronveilMeshCollisionShapes(),
		int32 CollisionSections = -1, bool bFullPrecisionUVs = false, int32 ShadowLODs = -1);
}

#pragma once

#include "CoreMinimal.h"
#include "IronveilMapArt.h"
#include "IronveilMeshBuilder.h"

class FIronveilMapGeography;
class UMaterialInterface;
class UStaticMesh;

/**
 * Draws a building's (or a prop's) boxes, cylinders and gable prisms as one mesh dressed in the finished surfaces
 * (IronveilMapWallArt): each part's pattern laid in centimetres along the wall or its own grain, sheeting modelled with
 * its ribs, boarding with its joints, free edges cut back to catch the light, and what no one can see left out.
 */
namespace IronveilMapMerge
{
	struct FPiece
	{
		/** Cube, Cylinder or Prism, the art library's unit shapes. */
		EMapMesh Shape = EMapMesh::Cube;
		/** The plain look's material (IronveilMapArt's Surfaces). */
		UMaterialInterface* Material = nullptr;
		FTransform Transform;
	};

	/** A room, or the space under a roof, inside a building: its box in the building's frame. */
	struct FRoom
	{
		FTransform Frame;
		FBox Box = FBox(ForceInit);
		/** Only what a roof or a ceiling really lies over: the box of a gable reaches out over its slopes. */
		bool bUnderRoof = false;
	};

	struct FParts
	{
		TArray<FPiece> Pieces;
		/** The rooms among the parts: what faces into one is indoors. Without any, what lies overhead tells. */
		TArray<FRoom> Rooms;
		/** Boxes of what stands among the parts but is not drawn here (roof sheets, a sill's own mesh): ledges and shelter. */
		TArray<FBox> Others;
		/** The ground they stand on; without it, level ground at height 0 (a mesh placed many times). */
		const FIronveilMapGeography* Geography = nullptr;
	};

	struct FDrawn
	{
		TArray<UMaterialInterface*> Materials;
		/** The mesh's origin (cm, in the parts' space): the middle of its parts, at the lowest. */
		FVector Origin = FVector::ZeroVector;
		/** Full detail; ribs without their returns and no bevels; flat. */
		TArray<FIronveilMeshBuilder> LODs;
	};

	/** Draws the parts; bAtOrigin leaves the mesh's origin at the parts' own (0, 0, 0). */
	void Draw(const FParts& Scene, FDrawn& Out, bool bAtOrigin = false);

	UStaticMesh* Save(const FString& PackageName, const FDrawn& Drawn, EIronveilMeshCollision Collision = EIronveilMeshCollision::None,
		const FIronveilMeshCollisionShapes& Shapes = FIronveilMeshCollisionShapes());
}

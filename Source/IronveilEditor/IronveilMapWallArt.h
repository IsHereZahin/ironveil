#pragma once

#include "CoreMinimal.h"
#include "IronveilMapArt.h"
#include "IronveilMeshBuilder.h"

class UMaterialInterface;
class UTexture2D;

/**
 * The finished buildings' surfaces (gate review G8 and G9, 2026-12-23: walls read as one flat projected pattern): one
 * material, M_BD_Wall, laid along a mesh's own UVs in centimetres, with a scanned finish, what shows where it has come
 * away (brick under render, rust under paint, timber under a frame's paint), hairline cracks, the run-off under every
 * ledge, a damp and splashed foot, and on sheeting its screws, laps and the rust that runs from them.
 *
 * Only meshes built for it can wear it: IronveilMapMerge's buildings and the fences and walls of IronveilMapBarriers.
 * Each gives, per vertex: UV0 the place on the surface (cm, U along the grain or the wall, V down), UV1 how far below
 * the ledge the rain falls from and how high over the ground (cm), and a colour of (tone, openness, run, 1 - edge).
 */
namespace IronveilMapWallArt
{
	/** Which way a surface's UVs run. */
	enum class EGrain : uint8
	{
		/** Across the wall and down it, the same on every part of a building, so its pattern runs on from part to part. */
		Wall,
		/** Along each part's own length, every part from its own place in the pattern: sawn timber. */
		Along,
	};

	/** The relief an outside wall in a look is modelled with (IronveilMapMerge). */
	enum class EProfile : uint8
	{
		Flat,
		/** Trapezoid sheeting, a rib every RibPitch. */
		Ribs,
		/** Upright boards with a gap between each. */
		Boards,
		/** A roller door's level slats. */
		Slats,
	};

	inline constexpr float RibPitch = 20.f;
	/** A sheet's cover: five ribs, its laps and its own weathering. */
	inline constexpr float SheetWidth = 100.f;
	/** How far apart the rows of screws stand up a sheet. */
	inline constexpr float ScrewRows = 140.f;
	/** The scanned planks' rows: how wide each is, and how many the texture holds. */
	inline constexpr float PlankRow = 15.f;
	inline constexpr int32 PlankRows = 12;

	struct FSkin
	{
		UMaterialInterface* Material = nullptr;
		EGrain Grain = EGrain::Wall;
		EProfile Profile = EProfile::Flat;
	};

	/** A look as the plain surfaces (M_BD_Surface) have it, which the finished ones start from. */
	struct FPlainLook
	{
		EMapSurface Look = EMapSurface::Concrete;
		FString Name;
		UTexture2D* Pattern = nullptr;
		UTexture2D* Bumps = nullptr;
		FLinearColor Tint = FLinearColor::White;
		float TileSize = 100.f;
		float Roughness = 0.85f;
		float Metallic = 0.f;
		float Grime = 0.f;
		UMaterialInterface* Plain = nullptr;
	};

	/** Every neutral scan's average grey (T_BD_Wall_*): divided by it, a scan is 1 on average and a look's tint alone sets its colour. */
	inline constexpr float ScanMean = 0.45f;

	/** M_BD_Wall's own steps (HLSL, each the body of a function), for a material that lays more over them: IronveilBunkerLook. */
	struct FSteps
	{
		const TCHAR* Wear = nullptr;
		const TCHAR* Foot = nullptr;
		const TCHAR* Color = nullptr;
		const TCHAR* Normal = nullptr;
	};
	FSteps Steps();

	/** Imports the scans and makes M_BD_Wall and M_BD_Pane. The looks' own instances are made as they are first asked for. */
	bool Build(TArray<FPlainLook> Looks, UTexture2D* FlatBumps, UTexture2D* SkyClouds);

	/**
	 * The finish that takes over from a plain look's material on a merged building; null for glass and the like. A small
	 * part (a meter box, a bracket) in a sheeting look is plain painted metal, not a scrap of corrugation.
	 */
	const FSkin* SkinOf(const UMaterialInterface* Plain, bool bSmall);
	UMaterialInterface* Material(EMapSurface Look, bool bSmall = false);
	/** A look on a part modelled elsewhere and dressed for M_BD_Wall (Dressed): a door leaf, a picket. The plain look for one with no finish. */
	UMaterialInterface* Fitted(const IronveilMapArt::FLibrary& Art, EMapSurface Look);
	/** A look on sheeting whose ribs a mesh of its own models (the arched hut's), with its screws, laps and rust. */
	UMaterialInterface* Sheeting(EMapSurface Look);

	/** Where a point of a mesh lies on its surface (see M_BD_Wall's UVs): U and V in cm, the ways they run, and the weather there. */
	struct FPlace
	{
		FVector2f UV = FVector2f::ZeroVector;
		FVector3f U = FVector3f::ForwardVector;
		FVector3f V = FVector3f(0.f, 0.f, -1.f);
		/** How far below the ledge the rain falls from, 20000 indoors, and how high over the ground (cm). */
		float Below = 200.f;
		float Above = 100.f;
	};
	/** The same mesh laid out for M_BD_Wall: its shades kept as tone, each vertex placed by PlaceOf. */
	FIronveilMeshBuilder Dressed(const FIronveilMeshBuilder& Plain, int32 Sections, TFunctionRef<FPlace(const FIronveilMeshBuilder::FVertex&)> PlaceOf);
	/** PlaceOf for joinery: the grain upright, its foot Lift cm over the ground. */
	FPlace Joinery(const FIronveilMeshBuilder::FVertex& Vertex, float Lift);

	/**
	 * M_BD_Pane: clear glass, the land and the photographed sky over it, more at a glancing view, dusty toward its foot.
	 * What stands behind shows through.
	 */
	UMaterialInterface* Pane();
	/** The same for a splinter of one: hardly there but for its glint. As a pane it stood white against a dark room (gate 2, 2026-12-24). */
	UMaterialInterface* Shard();

	/**
	 * A vertex's colour for M_BD_Wall: its tone, how open it lies (0 a groove's bottom), how much of the run-off from its
	 * ledge reaches it (0 at the end of a ledge whose wall goes on beside it) and whether it is an edge.
	 */
	FLinearColor VertexData(float Tone, float Open, float Run, bool bEdge);
}

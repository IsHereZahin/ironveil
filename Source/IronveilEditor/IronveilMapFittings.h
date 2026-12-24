#pragma once

#include "CoreMinimal.h"
#include "IronveilMapKit.h"

/**
 * What makes a wall a finished building's (gate review G8, 2026-12-23: bare walls with holes in them): glazed windows
 * set back in their openings, and the things a used building carries on its walls, each fixed to something and leading
 * somewhere: a meter box on its conduit, a waste pipe into its gully, a tap with a hose on a hanger, vents, lamps and
 * the cable between them. All in boxes and cylinders, so a merged building (FIronveilMapKit::BeginMerge) draws them in
 * its own mesh; nothing here stands where a player walks.
 */
namespace IronveilMapFittings
{
	/** Saves the shop's stock (SM_BD_Stock_*, SM_BD_Goods_*), the curtains (SM_SL_Curtain_*) and their materials. */
	bool Build();

	/** A window's build: its frame's paint, how many lights across, and its glazing bars (0: one clear light each). */
	struct FWindow
	{
		EMapSurface Frame = EMapSurface::PaintWhite;
		int32 Lights = 2;
		int32 Bars = 1;
		/** A narrow row of top lights over a transom. */
		bool bTopLights = true;
	};

	/**
	 * A glazed window filling an opening Width wide from Bottom to Top about X, in a wall whose outer face is at FaceY on
	 * a frame's local Y, Outward its outer side: a frame 7 cm wide set SetBack into the wall, sashes, bars, a fastener and
	 * clear panes behind them (M_BD_Pane). Players are stopped, sight and shots are not.
	 */
	void Window(FIronveilMapKit& Kit, const FMapFrame& In, const FWindow& Kind, float X, float Width, float Bottom, float Top, float FaceY, float Outward, float SetBack = 10.f);

	/**
	 * What stands in a window left open to climb through (FBuildingSpec::EOpenWindows but Mixed), T the wall's thickness:
	 * a frame with its sashes swung out, one with its glass broken out, or a propped plank shutter. No collision, and the
	 * middle of the opening stays clear; Seed sets which panes went and how far each leaf stands open.
	 */
	void OpenWindow(FIronveilMapKit& Kit, const FMapFrame& In, const FWindow& Kind, FBuildingSpec::EOpenWindows As, float X, float Width, float Bottom, float Top, float FaceY, float Outward, float T,
		int32 Seed);

	/** A window fixed on a closed building's face (nothing behind it but the wall): a deep surround and a drawn room. */
	void BlindWindow(FIronveilMapKit& Kit, const FMapFrame& In, const FWindow& Kind, float X, float Width, float Bottom, float Top, float FaceY, float Outward);

	/** A wall's outer face to dress: its span along the frame's X, its outer face, and what is already on it. */
	struct FFace
	{
		FMapFrame In;
		float FaceY = 0.f;
		float Outward = -1.f;
		float Min = 0.f;
		float Max = 0.f;
		/** The ground at its foot and the underside of its eaves (local Z). */
		float Foot = -25.f;
		float Eaves = 300.f;
		/** What stands in the way (openings with their shutters, lamps), as (X, Z) boxes. */
		TArray<FBox2D> Taken;
	};

	enum class ERole : uint8
	{
		/** A house's street side: letters, a number, air bricks, a line in under the eaves. */
		HouseFront,
		/** A house's back: soil and waste pipes, a flue, a tap and hose, a vent. */
		HouseBack,
		/** A house's end: the meter, its supply, a vent and a lamp. */
		HouseEnd,
		/** A shop's back or side: a duct, a switch cabinet, conduits. */
		ShopBack,
		ShopEnd,
		/** A steel barn's: a louvre, a switch box, a hose reel, a floodlight. */
		BarnFront,
		BarnBack,
		BarnEnd,
		/** A shed's or a garage's: a lamp, a hook board, a vent. */
		ShedSide,
	};

	void Dress(FIronveilMapKit& Kit, FFace& Face, ERole Role);

	// The fittings one by one, for a builder that sets its own: each at X along the face and Z over the frame's origin.
	void MeterBox(FIronveilMapKit& Kit, const FFace& Face, float X, float Z);
	void Louvre(FIronveilMapKit& Kit, const FFace& Face, float X, float Z, float Width, float Height, EMapSurface Look);
	void BulkheadLamp(FIronveilMapKit& Kit, const FFace& Face, float X, float Z);
	void TapAndHose(FIronveilMapKit& Kit, const FFace& Face, float X);
	/** A pipe standing on the wall from Z0 up to Z1 on clips. */
	void Pipe(FIronveilMapKit& Kit, const FFace& Face, EMapSurface Look, float X, float Z0, float Z1, float Diameter, float Off = 2.f);
	/** A cable along the wall at Z, sagging a little between its clips. */
	void Cable(FIronveilMapKit& Kit, const FFace& Face, float X0, float X1, float Z);

	/**
	 * A stair house on a flat roof, finished: Walls are its outer faces on the building's plan, its front at local -Y with
	 * the doorway DoorWidth wide about DoorX, its foot on the roof at Foot. An upstand and corner strips, a band and a
	 * flashing under and round its slab, louvres, a high window at the back, a sliding steel door run back, a lamp, and on
	 * top a flue and an aerial.
	 */
	void StairHouse(FIronveilMapKit& Kit, const FMapFrame& In, const FBox2D& Walls, float Foot, float Height, float DoorX, float DoorWidth, float DoorTop, EMapSurface Band, EMapSurface DoorLook);

	/** The rain cap over a stove pipe Diameter wide whose mouth is at Mouth: a shallow cone on three straps. */
	void FlueCap(FIronveilMapKit& Kit, const FMapFrame& In, const FVector& Mouth, float Diameter, EMapSurface Look);

	/** A round bar between two points of a frame (no collision). */
	void Rod(FIronveilMapKit& Kit, const FMapFrame& In, EMapSurface Look, const FVector& A, const FVector& B, float Diameter);

	/** A curtain hanging inside a window from Rail, a point of its rail over the curtain's middle; bLeft the one toward the frame's -X, bTied held back by a band. */
	void Curtain(FIronveilMapKit& Kit, const FMapFrame& In, const FVector& Rail, bool bLeft, EMapSurface Look, bool bTied);

	/** Stock's crates of fruit without the shelf of packs behind them: for a stand out of doors. */
	constexpr int32 FruitCrates = 3;
	/** A row of the shop's stock on a shelf, Kind 0 to 3, 120 cm across and 45 deep about Local, its face toward -Y. */
	void Stock(FIronveilMapKit& Kit, const FMapFrame& In, int32 Kind, const FVector& Local, float Yaw = 0.f, float Scale = 1.f);
	/** The goods for one bay of the shop's shelving, 0 to 3, each stocked its own way; and for a drinks cooler. */
	constexpr int32 CoolerGoods = 4;
	/** A bay's goods (SM_BD_Goods_*), set down where the bay stands: its shelves are the Gondola's or the Cooler's (IronveilMapFurniture). */
	UStaticMesh* Goods(int32 Variant);
	/** A striped canvas awning over a shop front from X0 to X1: its rail on the wall at Z, reaching Out over the steps. */
	void Awning(FIronveilMapKit& Kit, const FMapFrame& In, float X0, float X1, float FaceY, float Outward, float Z, float Out, EMapSurface Stripe);
}

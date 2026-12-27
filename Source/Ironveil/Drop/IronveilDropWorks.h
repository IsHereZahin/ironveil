#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDropSite.h"

class UPoseableMeshComponent;

/** Two engines under each wing. */
inline constexpr int32 IronveilDropPropellers = 4;

/** How everything that moves on the drop's transport stands at one moment. */
struct FIronveilDropWorksPose
{
	/** 0 folded away, 1 down. */
	float Gear = 1.f;
	/** 0 in the wing, 1 out. */
	float Flaps = 0.f;
	/** The ramp's fall below level (degrees): its rams go with it. */
	float Ramp = 0.f;
	/** How far the wheels have rolled (cm). */
	double Rolled = 0.0;
	/** How far the ground pushes the main legs (left, right) and the nose leg up; below 0 they hang lower (cm). */
	double MainPushed[2] = {};
	double NosePushed = 0.0;
	/** How the beams the main wheels stand on lean against the body, to lie on the ground (degrees, up in front above 0). */
	double BeamLean[2] = {};
	/** How far each propeller has turned (degrees), from left to right, and whether its blades are seen one by one: at power they are the blur's. */
	double Blades[IronveilDropPropellers] = {};
	bool bBlades = false;
};

/**
 * The drop transport's wheels, legs, doors, flaps, propeller blades and ramp's rams: SK_Drop_Works, one mesh on bones and so
 * one draw (Tools/DropWorks.py, whose `pose` does the same sums for the pictures). Every bone lies along the aircraft's axes,
 * straight under the root.
 */
namespace IronveilDropWorks
{
	/** What it is drawn with, 0 the finest. The last has the ramp's rams alone: over the land, and for whoever sits inside. */
	inline constexpr int32 LevelCount = 4;
	inline constexpr int32 RamsOnly = LevelCount - 1;

	/** Left, right, nose. */
	inline constexpr int32 LegCount = 3;

	/** Where a leg's wheels are, in the world: the spot whose ground it stands on. Place is the aircraft's. */
	FVector LegAt(const FTransform& Place, int32 Leg);

	/** Stands every leg on the ground under it, level or not: they give way to it, and hang a little lower off it. Ground has one for each leg. */
	void StandOn(const FTransform& Place, TConstArrayView<FIronveilDropGround> Ground, FIronveilDropWorksPose& Pose);

	/** Moves the bones and draws the mesh at this level from now on. */
	void Apply(UPoseableMeshComponent& Mesh, const FIronveilDropWorksPose& Pose, int32 Level);
}

/** What the drop's materials read from each part (custom primitive data: IronveilItemModels.cpp, IronveilDropAircraft.cpp, IronveilDropLamps.cpp). */
namespace IronveilDropData
{
	/** M_DropHold: how far the ramp stands open, 0 to 1, and with it the day that falls in. */
	inline constexpr int32 HoldOpen = 0;
	/** M_DropBlur: how much there is to see of the wing tips' trails, or of the first propeller's disc and in the next numbers of the others', 0 to 1. */
	inline constexpr int32 BlurStrength = 0;
	/** M_DropBlur: how far the first propeller has turned (turns, 0 to 1), and in the next numbers the others. */
	inline constexpr int32 BlurTurn = BlurStrength + IronveilDropPropellers;
	/** M_DropLamps: how bright the lamps in the noses of the wheel fairings, those on the nose leg's doors and the beacons are, 0 to 1. */
	inline constexpr int32 LampsLanding = 0;
	inline constexpr int32 LampsTaxi = 1;
	inline constexpr int32 LampsBeacon = 2;
	/** M_DropWake, for every puff: where its middle is on the ground (X, Y, Z from the mesh's own place, cm) and how much of its life is behind it, 0 to 1. */
	inline constexpr int32 WakePuffs = 0;
	inline constexpr int32 WakePuffSize = 4;
	inline constexpr int32 WakePuffCount = 8;
	/** M_DropWake: how large the puffs are. */
	inline constexpr int32 WakeSize = WakePuffs + WakePuffSize * WakePuffCount;
	inline constexpr int32 WakeCount = WakeSize + 1;
}

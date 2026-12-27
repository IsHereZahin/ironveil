#pragma once

#include "Components/StaticMeshComponent.h"
#include "CoreMinimal.h"
#include "IronveilDropClouds.generated.h"

/**
 * The broken cloud a jump goes through: heaps of it in a layer under the plane, standing still in the air, so that they grow
 * and rush by the way the body falls and the view turns. One small mesh for all of them and one draw; its material
 * (IronveilDropCloudModel, M_DropPuffs) lays the same block of cloud over and over round the eye, turns every heap to it and
 * lights it by the sun, so nothing here ticks. On this machine only.
 */
UCLASS(Transient)
class IRONVEIL_API UIronveilDropClouds : public UStaticMeshComponent
{
	GENERATED_BODY()

public:
	/** What the material reads, by its place in the custom primitive data. */
	enum class EData : uint8
	{
		/** How far the heaps stand over and under the layer's middle (cm). */
		Spread,
		/** Three numbers each: the two heaps in this player's own way, from the layer's middle (cm). */
		First,
		Second = First + 3,
		/** The world's time from which those two are there. */
		Since = Second + 3
	};

	UIronveilDropClouds();

	/**
	 * Loads it and hangs it under the plane, which flies PlaneHeight over the map's lowest ground (cm): the flight's own number,
	 * not one felt for from the plane, which is still over nothing at all when this is asked for (film drop-11: 125 m).
	 */
	void Hang(const FVector& Plane, float PlaneHeight);

	/** Not drawn once the player (Eye: how high in the world) is so far under the layer that all of it has faded. */
	void ShowFrom(double Eye);

	/**
	 * Two heaps for a player who has just jumped, one on either side of their way, so that everybody goes through cloud, also
	 * where the layer has a gap. Right: of the view (level); Stick: in the world, as IronveilDropPhysics takes it.
	 */
	void StandInTheWay(const FVector& Body, const FVector& Velocity, const FVector2D& Stick, const FVector& Right);
};

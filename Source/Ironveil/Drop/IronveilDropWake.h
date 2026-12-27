#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDropSite.h"

class UStaticMeshComponent;

/**
 * The dust the transport stirs up: blown out of the hall as its engines start, thrown up beside its wheels and behind its
 * propellers as it rolls out, and again on its run. Eight large, thin puffs, one mesh and so one draw (SM_Drop_Wake and
 * M_DropWake: IronveilDropWakeModel). Where each of them is follows from the clock alone: nothing is thrown, kept or left to
 * chance, so every machine shows the same dust, and so does one that comes in late.
 */
namespace IronveilDropWake
{
	/** Puts every puff where it is at this time of the departure's clock. Hidden and free of cost while there is none. */
	void Show(UStaticMeshComponent& Wake, const FIronveilDropSite& Site, double Seconds);
}

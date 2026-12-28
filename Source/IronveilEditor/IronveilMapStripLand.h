#pragma once

#include "CoreMinimal.h"

class FIronveilMapKit;
namespace IronveilMapBunker
{
	struct FSite;
}

/**
 * What stands round an aircraft bunker's apron and on the fields beside its strip: what the strip's own people used and what
 * the farm has put there since. Each thing stands there once, each is something to get behind, and all of it is off the
 * aircraft's way, the waiting players and the climb-out.
 */
namespace IronveilMapStripLand
{
	/** At the apron's own rim: the servicing steps, a stand of cargo and the tug with its bar. For a bunker on any map. */
	void Apron(FIronveilMapKit& Kit, const FString& Root, const IronveilMapBunker::FSite& Site);

	/** On Brackenford's fields south of the bunker's hill: the fuel stand, a row of road blocks, the watch hut, drain pipes, a gun post and a deck of logs. */
	void Fields(FIronveilMapKit& Kit, const FString& Root);
}

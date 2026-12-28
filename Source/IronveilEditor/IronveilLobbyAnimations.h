#pragma once

#include "CoreMinimal.h"

class USkeleton;

/** How the hero waits on the lobby's stage (ALobbyHero), and the one of his emotes that is a clip, posed on our own body's bones. */
namespace IronveilLobbyAnimations
{
	/**
	 * A_Lobby_Idle: his weight on one leg and a hand on his hip, breathing, swaying a little, and a look aside once in the loop.
	 * A_Lobby_GearUp: from there and back to it, a glove pulled tight, a tug at the strap on his chest, a fist on his heart and a nod.
	 */
	bool Build(USkeleton* Skeleton);
}

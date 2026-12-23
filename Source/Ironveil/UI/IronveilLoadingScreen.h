#pragma once

#include "CoreMinimal.h"

class SWidget;
class UTexture2D;

/**
 * The deploy screen between the lobby and a match: the map's name over a view of it, the mode, a tip and a moving bar.
 *
 * It is a pure Slate widget handed to the engine's movie player, which draws it on its own thread while UEngine::LoadMap
 * blocks the game thread, so the screen keeps moving instead of freezing on the last lobby frame. The movie player
 * shows it from the start of the next map load until that map has opened, then forgets it.
 */
namespace IronveilLoadingScreen
{
	struct FContent
	{
		FText MapName;
		/** One line under the name, such as "Solo, 16 players". */
		FText Details;
		/** A wide view of the place, filling the screen; may be null. Both pictures are held for as long as the screen shows. */
		UTexture2D* View = nullptr;
		/** The place from above, shown beside the text when there is no view of it; may be null. */
		UTexture2D* Picture = nullptr;
	};

	/** Sets the screen up for the next map load. Does nothing where the movie player is off (editor, servers). */
	void ShowDuringNextLoad(const FContent& Content);

	/** The screen itself, for development checks that show it in the viewport to take a picture of it. */
	TSharedRef<SWidget> MakeWidget(const FContent& Content);
}

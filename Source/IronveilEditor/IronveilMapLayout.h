#pragma once

#include "CoreMinimal.h"

/**
 * Where the Bengal Delta's places stand on its 1.5 km map. Each place's builder (IronveilMapPlaces) and the ground made
 * for it (levelled area, paddies, ponds, its hills) are written in the coordinates of the original 2 km design; the
 * place is moved onto the smaller map whole, by its shift, so its streets and buildings keep their sizes and layout and
 * only the empty country between places is gone.
 */
namespace IronveilMapLayout
{
	inline const FVector2D Village(-90.0, -410.0);
	inline const FVector2D Cantonment(-160.0, -455.0);
	inline const FVector2D BrickFields(-170.0, -415.0);
	inline const FVector2D Sundarbans(-150.0, -330.0);
	inline const FVector2D TeaGardens(-370.0, -420.0);
	inline const FVector2D OldTown(-295.0, -475.0);
	/** The fort, on the eastern ridge above Old Town and the port. */
	inline const FVector2D Fort(-185.0, -385.0);
	/** The ship-breaking yard and the port along the coast. */
	inline const FVector2D Coast(-290.0, -110.0);

	/** A point of the design, moved by its place's shift. */
	inline FVector2D On(const FVector2D& Shift, const FVector2D& Design) { return Design + Shift; }
}

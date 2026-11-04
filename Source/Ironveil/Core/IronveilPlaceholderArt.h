#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UPrimitiveComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Engine basic shapes used as stand-in art until real meshes exist. Centralised so replacing placeholders is a
 * search for this namespace, and so gameplay classes never hard-code engine asset paths themselves.
 */
namespace IronveilPlaceholderArt
{
	/** Engine basic shapes are 100 units across. */
	inline constexpr float BasicShapeSize = 100.f;

	IRONVEIL_API UStaticMesh* Cube();
	IRONVEIL_API UStaticMesh* Sphere();
	IRONVEIL_API UStaticMesh* Cylinder();
	/** A flat square in the XY plane, facing +Z. */
	IRONVEIL_API UStaticMesh* Plane();

	IRONVEIL_API UMaterialInterface* ShapeMaterial();
	IRONVEIL_API UMaterialInterface* GridMaterial();

	/** Purely visual: no collision, no overlap events. */
	IRONVEIL_API void MakeCosmetic(UStaticMeshComponent* Mesh);

	/** Gives the component its own tinted material instance. Call only where something renders (not dedicated servers). */
	IRONVEIL_API void Tint(UPrimitiveComponent* Component, const FLinearColor& Color);
}

#include "Core/IronveilSettings.h"

#include "Engine/World.h"
#include "UObject/Package.h"

bool UIronveilSettings::IsBlockoutMap(const UWorld* World) const
{
	if (!World)
	{
		return false;
	}

	// PIE worlds live in "UEDPIE_<n>_" prefixed packages; compare against the source map.
	const FString PackageName = UWorld::RemovePIEPrefix(World->GetPackage()->GetName());
	for (const FSoftObjectPath& Map : BlockoutMaps)
	{
		if (Map.GetLongPackageName() == PackageName)
		{
			return true;
		}
	}
	return false;
}

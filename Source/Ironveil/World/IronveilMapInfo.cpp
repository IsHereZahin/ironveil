#include "World/IronveilMapInfo.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"

const AIronveilMapInfo* AIronveilMapInfo::Find(const UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<AIronveilMapInfo> It(const_cast<UWorld*>(World)); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

FVector2D AIronveilMapInfo::WorldToMapUV(const FVector& WorldLocation) const
{
	// North (+X) is up the picture and east (+Y) to the right, so V runs down from the north edge.
	const float Size = FMath::Max(WorldSize, 1.f);
	const float U = (WorldLocation.Y - WorldMin.Y) / Size;
	const float V = 1.f - (WorldLocation.X - WorldMin.X) / Size;
	return FVector2D(U, V);
}

const FIronveilMapPlace* AIronveilMapInfo::FindPlaceAt(const FVector& WorldLocation) const
{
	const FIronveilMapPlace* Best = nullptr;
	float BestDistance = TNumericLimits<float>::Max();
	for (const FIronveilMapPlace& Place : Places)
	{
		const float Distance = FVector2D::Distance(FVector2D(WorldLocation), Place.Location);
		if (Distance <= Place.Radius && Distance < BestDistance)
		{
			Best = &Place;
			BestDistance = Distance;
		}
	}
	return Best;
}

#include "Characters/IronveilHitPlaces.h"

#include "Core/IronveilLog.h"
#include "Misc/PackageName.h"

namespace
{
	/** The place at Index, counted in places, and on the line between two. */
	FVector3f PlaceBetween(TConstArrayView<FVector3f> Places, float Index)
	{
		if (Places.IsEmpty())
		{
			return FVector3f::ZeroVector;
		}
		const float Inside = FMath::Clamp(Index, 0.f, static_cast<float>(Places.Num() - 1));
		const int32 First = FMath::FloorToInt32(Inside);
		return FMath::Lerp(Places[First], Places[FMath::Min(First + 1, Places.Num() - 1)], Inside - static_cast<float>(First));
	}
}

const TCHAR* const UIronveilHitPlaces::PackageName = TEXT("/Game/Characters/Animations/DA_HitPlaces");

FVector3f FIronveilHitMoves::At(float Pitch, float Speed, float Direction) const
{
	const FVector3f Still = PlaceBetween(Look, (Pitch / 180.f + 0.5f) * static_cast<float>(Look.Num() - 1));
	const float Way = FMath::Fmod(Direction + 360.f, 360.f) * static_cast<float>(WayCount) / 360.f;
	const int32 First = FMath::FloorToInt32(Way) % WayCount;
	const int32 Next = (First + 1) % WayCount;
	FVector3f Slower = FVector3f::ZeroVector;
	float SlowerSpeed = 0.f;
	for (int32 Row = 0; Row < Speeds.Num() && Ways.IsValidIndex((Row + 1) * WayCount - 1); ++Row)
	{
		const FVector3f Moved = FMath::Lerp(Ways[Row * WayCount + First], Ways[Row * WayCount + Next], FMath::Frac(Way));
		if (Speed < Speeds[Row])
		{
			return Still + FMath::Lerp(Slower, Moved, (Speed - SlowerSpeed) / (Speeds[Row] - SlowerSpeed));
		}
		Slower = Moved;
		SlowerSpeed = Speeds[Row];
	}
	return Still + Slower;
}

FVector3f FIronveilHitPath::At(const TArray<FVector3f>& Places, float Time) const
{
	return PlaceBetween(Places, Seconds > 0.f ? Time / Seconds * static_cast<float>(Places.Num() - 1) : 0.f);
}

FVector3f FIronveilHitStyle::RunAt(float Speed, float Knees) const
{
	float Index = 0.f;
	for (int32 Next = 1; Next < RunSpeeds.Num(); ++Next)
	{
		Index += FMath::Clamp((Speed - RunSpeeds[Next - 1]) / (RunSpeeds[Next] - RunSpeeds[Next - 1]), 0.f, 1.f);
	}
	return FMath::Lerp(PlaceBetween(Run, Index), PlaceBetween(RunLow, Index), Knees);
}

const UIronveilHitPlaces* UIronveilHitPlaces::Load()
{
	const UIronveilHitPlaces* const Places = LoadObject<UIronveilHitPlaces>(nullptr, *FString::Printf(TEXT("%s.%s"), PackageName, *FPackageName::GetShortName(PackageName)), nullptr, LOAD_NoWarn);
	if (!Places || Places->Styles.IsEmpty())
	{
		UE_LOG(LogIronveil, Error, TEXT("No %s: shots at a head miss what is drawn of it. The IronveilContent commandlet makes it with the clips."), PackageName);
		return nullptr;
	}
	return Places;
}

const FIronveilHitStyle* UIronveilHitPlaces::FindStyle(FName Name) const
{
	const FIronveilHitStyle* const Found = Styles.FindByPredicate([Name](const FIronveilHitStyle& Style) { return Style.Name == Name; });
	return Found || Styles.IsEmpty() ? Found : &Styles.Last();
}

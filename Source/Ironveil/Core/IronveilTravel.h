#pragma once

#include "CoreMinimal.h"

struct FIronveilPlayableMap;

/**
 * Client-side travel between the frontend and a match. Single-player opens the match map locally;
 * in later phases these become "find/join a session" calls without changing the UI that uses them.
 */
namespace IronveilTravel
{
	IRONVEIL_API void OpenFrontend(const UObject* WorldContextObject);
	IRONVEIL_API void OpenMatch(const UObject* WorldContextObject);
	/** A match on Map, by its rules, with extra URL options (for example "?Mode=FFA?MatchSize=16"). */
	IRONVEIL_API void OpenMatchOn(const UObject* WorldContextObject, const FIronveilPlayableMap& Map, const FString& Options);
}

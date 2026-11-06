#include "Core/IronveilTravel.h"

#include "Core/IronveilLog.h"
#include "Core/IronveilSettings.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	void OpenMap(const UObject* WorldContextObject, const FSoftObjectPath& Map, const TCHAR* GameModeAlias, const FString& ExtraOptions = FString())
	{
		if (Map.IsNull())
		{
			UE_LOG(LogIronveil, Error, TEXT("Travel failed: the target map is not set in Project Settings > Game > Ironveil."));
			return;
		}

		// Aliases are declared in DefaultEngine.ini (GameModeClassAliases).
		const FString Options = FString::Printf(TEXT("game=%s%s"), GameModeAlias, *ExtraOptions);
		UGameplayStatics::OpenLevel(WorldContextObject, FName(*Map.GetLongPackageName()), /*bAbsolute*/ true, Options);
	}
}

void IronveilTravel::OpenFrontend(const UObject* WorldContextObject)
{
	OpenMap(WorldContextObject, GetDefault<UIronveilSettings>()->FrontendMap, TEXT("Frontend"));
}

void IronveilTravel::OpenMatch(const UObject* WorldContextObject)
{
	OpenMap(WorldContextObject, GetDefault<UIronveilSettings>()->MatchMap, TEXT("Elimination"));
}

void IronveilTravel::OpenMatchOn(const UObject* WorldContextObject, const FSoftObjectPath& Map, const FString& Options)
{
	OpenMap(WorldContextObject, Map, TEXT("Elimination"), Options);
}

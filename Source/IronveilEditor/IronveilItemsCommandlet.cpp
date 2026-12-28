#include "IronveilItemsCommandlet.h"

#include "IronveilBunkerModel.h"
#include "IronveilCanopyModel.h"
#include "IronveilDustModel.h"
#include "IronveilItemModels.h"
#include "Misc/Parse.h"

UIronveilItemsCommandlet::UIronveilItemsCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UIronveilItemsCommandlet::Main(const FString& Params)
{
	FString OnlySheet;
	FParse::Value(*Params, TEXT("Sheet="), OnlySheet);
	if (OnlySheet == TEXT("Canopy"))
	{
		return IronveilCanopyModel::Build() ? 0 : 1;
	}
	// Of its own: it uses the small map's art, which has to have been made once before.
	if (OnlySheet == TEXT("Bunker"))
	{
		return IronveilBunkerModel::Build() ? 0 : 1;
	}
	if (OnlySheet == TEXT("Dust"))
	{
		return IronveilDustModel::Build() ? 0 : 1;
	}
	return IronveilItemModels::Build(OnlySheet) && (!OnlySheet.IsEmpty() || (IronveilCanopyModel::Build() && IronveilDustModel::Build())) ? 0 : 1;
}

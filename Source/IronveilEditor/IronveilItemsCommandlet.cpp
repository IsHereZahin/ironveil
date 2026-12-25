#include "IronveilItemsCommandlet.h"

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
	return IronveilItemModels::Build(OnlySheet) ? 0 : 1;
}

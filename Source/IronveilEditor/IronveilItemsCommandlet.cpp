#include "IronveilItemsCommandlet.h"

#include "IronveilItemModels.h"

UIronveilItemsCommandlet::UIronveilItemsCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UIronveilItemsCommandlet::Main(const FString& Params)
{
	return IronveilItemModels::Build() ? 0 : 1;
}

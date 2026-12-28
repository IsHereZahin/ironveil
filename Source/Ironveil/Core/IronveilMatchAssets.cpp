#include "Core/IronveilMatchAssets.h"

#include "Algo/AnyOf.h"
#include "Algo/Transform.h"
#include "Animation/AnimMontage.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Core/IronveilLog.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Misc/CoreDelegates.h"

namespace
{
	/** Everything in these is a match's own: guns, items and their cases, effects and sounds. All of it is small. */
	const FName Folders[] = { TEXT("/Game/Weapons/Effects"), TEXT("/Game/Weapons/Sounds"), TEXT("/Game/Items/Models"), TEXT("/Game/Items/Sounds") };
	/** Here only the moves that are asked for by name; the body's animation blueprint brings the rest itself. */
	const FName MovesFolder = TEXT("/Game/Characters/Animations");

	/** What lies elsewhere and is asked for by name: the players' body and its shade, how a bot thinks, and how well one is seen. */
	const TCHAR* const MatchAlsoNeeds[] = {
		TEXT("/Game/Characters/Rigger/SKM_Rigger.SKM_Rigger"),
		TEXT("/Game/Characters/Animations/ABP_IronveilBody.ABP_IronveilBody_C"),
		TEXT("/Game/Characters/Rigger/SM_ContactShade.SM_ContactShade"),
		TEXT("/Game/AI/ST_Bot.ST_Bot"),
		TEXT("/Game/Maps/MPC_Sight.MPC_Sight"),
	};
	/** The same for the opening: the parachutes' packs, the cloth of one that is let go, and the cloud on the way up. */
	const TCHAR* const OpeningAlsoNeeds[] = {
		TEXT("/Game/Characters/Rigger/SKM_Rigger_Pack.SKM_Rigger_Pack"),
		TEXT("/Game/Characters/Rigger/SKM_Rigger_PackOpen.SKM_Rigger_PackOpen"),
		TEXT("/Game/Items/Sheets/MI_DropCloth_Going.MI_DropCloth_Going"),
		TEXT("/Game/Items/Sheets/M_DepartureCloud.M_DepartureCloud"),
	};
	/** What in the folders is the opening's alone is known by its name: the bunker's gate, the aircraft, the way aboard and the drop. */
	const TCHAR* const OpeningNames[] = { TEXT("S_Gate_"), TEXT("S_Plane_"), TEXT("S_Step_"), TEXT("S_Drop_"), TEXT("SM_Drop_"), TEXT("SK_Drop_"), TEXT("AM_Board_"), TEXT("AM_Drop_") };

	bool IsForOpening(const FAssetData& Asset)
	{
		const FString Name = Asset.AssetName.ToString();
		return Algo::AnyOf(OpeningNames, [&Name](const TCHAR* Beginning) { return Name.StartsWith(Beginning, ESearchCase::CaseSensitive); });
	}

	TArray<FAssetData> FindInFolders()
	{
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
#if WITH_EDITOR
		// Run from the project's own files, the registry is still going through them as the first match opens, and knows a few of these only.
		TArray<FString> Paths = { MovesFolder.ToString() };
		Algo::Transform(Folders, Paths, [](const FName& Folder) { return Folder.ToString(); });
		Registry.ScanPathsSynchronous(Paths);
#endif
		TArray<FAssetData> Found;
		Registry.GetAssetsByPaths(TArray<FName>(Folders, UE_ARRAY_COUNT(Folders)), Found);
		FARFilter Moves;
		Moves.PackagePaths.Add(MovesFolder);
		Moves.ClassPaths.Add(UAnimMontage::StaticClass()->GetClassPathName());
		Registry.GetAssets(Moves, Found);
		return Found;
	}
}

FIronveilMatchAssets::~FIronveilMatchAssets()
{
	SetSeen(false);
	Release();
}

void FIronveilMatchAssets::Hold()
{
	if (ForMatch && ForOpening)
	{
		return;
	}
	TArray<FSoftObjectPath> MatchPaths;
	TArray<FSoftObjectPath> OpeningPaths;
	for (const FAssetData& Asset : FindInFolders())
	{
		(IsForOpening(Asset) ? OpeningPaths : MatchPaths).Add(Asset.GetSoftObjectPath());
	}
	Algo::Transform(MatchAlsoNeeds, MatchPaths, [](const TCHAR* Path) { return FSoftObjectPath(Path); });
	Algo::Transform(OpeningAlsoNeeds, OpeningPaths, [](const TCHAR* Path) { return FSoftObjectPath(Path); });
	UE_LOG(LogIronveil, Display, TEXT("Match assets: %d to hold, and %d for its opening%s."), MatchPaths.Num(), OpeningPaths.Num(), ForMatch ? TEXT(" again") : TEXT(""));

	FStreamableManager& Manager = UAssetManager::GetStreamableManager();
	if (!ForMatch)
	{
		ForMatch = Manager.RequestAsyncLoad(MoveTemp(MatchPaths));
	}
	if (!ForOpening)
	{
		ForOpening = Manager.RequestAsyncLoad(MoveTemp(OpeningPaths));
	}
}

bool FIronveilMatchAssets::IsReady() const
{
	return (!ForMatch || ForMatch->HasLoadCompleted()) && (!ForOpening || ForOpening->HasLoadCompleted());
}

void FIronveilMatchAssets::WaitUntilReady()
{
	const double Began = FPlatformTime::Seconds();
	for (const TSharedPtr<FStreamableHandle>& Held : { ForMatch, ForOpening })
	{
		if (Held)
		{
			Held->WaitUntilComplete();
		}
	}
	UE_LOG(LogIronveil, Display, TEXT("Match assets: all there, waited for %.2f s as the map opened."), FPlatformTime::Seconds() - Began);
}

void FIronveilMatchAssets::ReleaseOpening()
{
	if (ForOpening)
	{
		UE_LOG(LogIronveil, Display, TEXT("Match assets: the opening's are let go."));
		ForOpening->ReleaseHandle();
		ForOpening.Reset();
	}
}

void FIronveilMatchAssets::Release()
{
	ReleaseOpening();
	if (ForMatch)
	{
		ForMatch->ReleaseHandle();
		ForMatch.Reset();
	}
}

void FIronveilMatchAssets::SetSeen(bool bSeen)
{
#if !UE_BUILD_SHIPPING
	FCoreDelegates::OnSyncLoadPackage.Remove(Watching);
	Watching.Reset();
	if (bSeen)
	{
		SeenSince = FPlatformTime::Seconds();
		Watching = FCoreDelegates::OnSyncLoadPackage.AddRaw(this, &FIronveilMatchAssets::ReportReadAtOnce);
	}
#endif
}

#if !UE_BUILD_SHIPPING
void FIronveilMatchAssets::ReportReadAtOnce(const FString& Package) const
{
	UE_LOG(LogIronveil, Display, TEXT("Match assets: %s was read at once, %.1f s into the match."), *Package, FPlatformTime::Seconds() - SeenSince);
}
#endif

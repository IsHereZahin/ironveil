#include "Player/IronveilProfile.h"

#include "Core/IronveilLog.h"
#include "Kismet/GameplayStatics.h"

// A named namespace: the module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilProfileDetail
{
	const TCHAR* const ProfileSlot = TEXT("Profile");
	constexpr int32 ProfileUserIndex = 0;

	int32 GetDayKey(const FDateTime& Time)
	{
		return Time.GetYear() * 10000 + Time.GetMonth() * 100 + Time.GetDay();
	}
}

UIronveilProfile* UIronveilProfile::Load()
{
	using namespace IronveilProfileDetail;
	UIronveilProfile* Profile = UGameplayStatics::DoesSaveGameExist(ProfileSlot, ProfileUserIndex)
		? Cast<UIronveilProfile>(UGameplayStatics::LoadGameFromSlot(ProfileSlot, ProfileUserIndex))
		: nullptr;
	if (!Profile)
	{
		Profile = NewObject<UIronveilProfile>();
	}
	Profile->Sanitize();
	// The lobby's operations reset at local midnight (UMainMenuWidget), so the day is the local date too.
	const int32 Today = GetDayKey(FDateTime::Now());
	if (Profile->Daily.Day != Today)
	{
		Profile->Daily = FIronveilDailyProgress();
		Profile->Daily.Day = Today;
	}
	return Profile;
}

bool UIronveilProfile::Save()
{
	using namespace IronveilProfileDetail;
	const bool bSaved = UGameplayStatics::SaveGameToSlot(this, ProfileSlot, ProfileUserIndex);
	if (!bSaved)
	{
		UE_LOG(LogIronveil, Warning, TEXT("Profile NOT saved: the device refused the write."));
	}
	return bSaved;
}

void UIronveilProfile::Record(const FIronveilMatchRecord& Match, const FIronveilRewards& Rewards)
{
	TotalXP += Rewards.TotalXP;
	Iron += Rewards.Iron;
	++Matches;
	Wins += Match.bVictory ? 1 : 0;
	Kills += FMath::Max(Match.Kills, 0);
	if (Match.Placement > 0 && (BestPlacement == 0 || Match.Placement < BestPlacement))
	{
		BestPlacement = Match.Placement;
	}
	Daily = IronveilRewards::AddMatch(Daily, Match);
	Daily.Completed |= Rewards.DailiesCompleted;
}

void UIronveilProfile::Sanitize()
{
	TotalXP = FMath::Max(TotalXP, 0);
	Iron = FMath::Max(Iron, 0);
	Veil = FMath::Max(Veil, 0);
	Matches = FMath::Max(Matches, 0);
	Wins = FMath::Clamp(Wins, 0, Matches);
	Kills = FMath::Max(Kills, 0);
	BestPlacement = FMath::Max(BestPlacement, 0);
}

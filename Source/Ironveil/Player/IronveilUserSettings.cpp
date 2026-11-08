#include "Player/IronveilUserSettings.h"

#include "Core/IronveilLog.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	const TCHAR* SettingsSlot = TEXT("IronveilSettings");
	constexpr int32 SettingsUserIndex = 0;
}

uint8 FIronveilLootPreferences::ToBits() const
{
	return (bAutoPickup ? 1 : 0) | (bOnlyUsableAmmo ? 2 : 0) | (bAutoAttachments ? 4 : 0) | (bAutoHealing ? 8 : 0) | (bAutoThrowables ? 16 : 0);
}

FIronveilLootPreferences FIronveilLootPreferences::FromBits(uint8 Bits)
{
	FIronveilLootPreferences Preferences;
	Preferences.bAutoPickup = (Bits & 1) != 0;
	Preferences.bOnlyUsableAmmo = (Bits & 2) != 0;
	Preferences.bAutoAttachments = (Bits & 4) != 0;
	Preferences.bAutoHealing = (Bits & 8) != 0;
	Preferences.bAutoThrowables = (Bits & 16) != 0;
	return Preferences;
}

void FIronveilControlSettings::Clamp()
{
	LookSensitivity = FMath::Clamp(LookSensitivity, MinSensitivity, MaxSensitivity);
	ScopeSensitivity = FMath::Clamp(ScopeSensitivity, MinSensitivity, MaxSensitivity);
}

FIronveilControlSettings UIronveilUserSettings::Load()
{
	const UIronveilUserSettings* Saved = UGameplayStatics::DoesSaveGameExist(SettingsSlot, SettingsUserIndex)
		? Cast<UIronveilUserSettings>(UGameplayStatics::LoadGameFromSlot(SettingsSlot, SettingsUserIndex))
		: nullptr;
	FIronveilControlSettings Settings = Saved ? Saved->Controls : FIronveilControlSettings();
	Settings.Clamp();
	return Settings;
}

bool UIronveilUserSettings::Save(const FIronveilControlSettings& Settings)
{
	UIronveilUserSettings* ToSave = Cast<UIronveilUserSettings>(UGameplayStatics::CreateSaveGameObject(StaticClass()));
	if (!ToSave)
	{
		return false;
	}
	ToSave->Controls = Settings;
	ToSave->Controls.Clamp();
	const bool bSaved = UGameplayStatics::SaveGameToSlot(ToSave, SettingsSlot, SettingsUserIndex);
	UE_LOG(LogIronveil, Log, TEXT("Settings %s: look %.2f, scope %.2f, left fire %s."), bSaved ? TEXT("saved") : TEXT("NOT saved"),
		ToSave->Controls.LookSensitivity, ToSave->Controls.ScopeSensitivity, ToSave->Controls.bLeftFireButton ? TEXT("on") : TEXT("off"));
	return bSaved;
}

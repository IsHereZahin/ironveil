#include "UI/InterfaceSettings.h"

#include "AudioDevice.h"
#include "Core/IronveilLog.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Scalability.h"

namespace IronveilInterfaceDetail
{
	const TCHAR* SaveSlot = TEXT("IronveilInterface");
	constexpr int32 SaveUserIndex = 0;
	constexpr int32 HighestDetail = 3;
	constexpr int32 LowestResolution = 50;
	/** What phones are paced to when nobody asks for anything else. */
	constexpr int32 MobileFrameRate = 60;

	TOptional<FIronveilInterfaceChoices> InUse;
	int32 Revision = 0;
	int32 SavedRevision = 0;

	/** What the device was given, as found before the first change of ours. */
	TOptional<Scalability::FQualityLevels> DeviceLevels;
	TOptional<float> DeviceFrameRate;
	/** Set once a pick has reached the engine, so going back to the device's own choice is carried out too. */
	bool bFrameRatePicked = false;

	void ApplyPicture(const FIronveilInterfaceChoices& Settings)
	{
		const Scalability::FQualityLevels Now = Scalability::GetQualityLevels();
		if (!DeviceLevels.IsSet())
		{
			DeviceLevels = Now;
		}
		Scalability::FQualityLevels Wanted = DeviceLevels.GetValue();
		if (Settings.Detail != FIronveilInterfaceChoices::DeviceDefault)
		{
			Wanted.ShadowQuality = Settings.Detail;
			Wanted.GlobalIlluminationQuality = Settings.Detail;
			Wanted.ReflectionQuality = Settings.Detail;
			Wanted.EffectsQuality = Settings.Detail;
			Wanted.ShadingQuality = Settings.Detail;
			Wanted.AntiAliasingQuality = Settings.Detail;
		}
		if (Settings.Resolution != FIronveilInterfaceChoices::DeviceDefault)
		{
			Wanted.ResolutionQuality = static_cast<float>(Settings.Resolution);
		}
		if (Wanted != Now)
		{
			// Forced: a phone's device profile sets these with a higher priority than a plain change has.
			Scalability::SetQualityLevels(Wanted, /*bForce*/ true);
		}
	}

	void ApplyFrameRate(const FIronveilInterfaceChoices& Settings)
	{
		if (!GEngine)
		{
			return;
		}
		if (!DeviceFrameRate.IsSet())
		{
			DeviceFrameRate = GEngine->GetMaxFPS();
		}
		const bool bPicked = Settings.FrameRate != FIronveilInterfaceChoices::DeviceDefault;
		if (!bPicked && !bFrameRatePicked)
		{
			return;
		}
		bFrameRatePicked = bPicked;
#if PLATFORM_ANDROID || PLATFORM_IOS
		// Phones hand frames to the display at a steady pace; the engine's own limiter would only fight it.
		const int32 Pace = bPicked && Settings.FrameRate > 0 ? Settings.FrameRate : MobileFrameRate;
		IConsoleManager::Get().ProcessUserConsoleInput(*FString::Printf(TEXT("r.SetFramePace %d"), Pace), *GLog, nullptr);
#else
		GEngine->SetMaxFPS(bPicked ? static_cast<float>(Settings.FrameRate) : DeviceFrameRate.GetValue());
#endif
	}

	void ApplyVolume(const FIronveilInterfaceChoices& Settings, const UWorld* World)
	{
		// On the main submix, which every sound ends in: the engine's own fades (the cut to a match) work on another gain.
		FAudioDeviceHandle Audio = World ? World->GetAudioDevice() : FAudioDeviceHandle();
		if (Audio.IsValid())
		{
			Audio->SetSubmixOutputVolume(&Audio->GetMainSubmixObject(), Settings.Volume);
		}
	}
}

void FIronveilInterfaceChoices::Clamp()
{
	using namespace IronveilInterfaceDetail;

	ControlSize = FMath::Clamp(ControlSize, MinControlSize, MaxControlSize);
	ControlOpacity = FMath::Clamp(ControlOpacity, MinControlOpacity, 1.f);
	for (auto It = ControlSpots.CreateIterator(); It; ++It)
	{
		if (It.Key() >= static_cast<uint8>(EIronveilTouchSpot::Count) || It.Value().ContainsNaN())
		{
			It.RemoveCurrent();
			continue;
		}
		It.Value() = FVector2D(FMath::Clamp(It.Value().X, 0.0, 1.0), FMath::Clamp(It.Value().Y, 0.0, 1.0));
	}
	Detail = Detail < 0 ? DeviceDefault : FMath::Min(Detail, HighestDetail);
	Resolution = Resolution < 0 ? DeviceDefault : FMath::Clamp(Resolution, LowestResolution, 100);
	FrameRate = FrameRate < 0 ? DeviceDefault : FrameRate;
	Volume = FMath::Clamp(Volume, 0.f, 1.f);
}

const FIronveilInterfaceChoices& UIronveilInterfaceSettings::Get()
{
	using namespace IronveilInterfaceDetail;

	if (!InUse.IsSet())
	{
		const UIronveilInterfaceSettings* Saved = UGameplayStatics::DoesSaveGameExist(SaveSlot, SaveUserIndex)
			? Cast<UIronveilInterfaceSettings>(UGameplayStatics::LoadGameFromSlot(SaveSlot, SaveUserIndex))
			: nullptr;
		InUse = Saved ? Saved->Interface : FIronveilInterfaceChoices();
		InUse->Clamp();
	}
	return InUse.GetValue();
}

void UIronveilInterfaceSettings::Set(const FIronveilInterfaceChoices& NewSettings, const UWorld* World)
{
	using namespace IronveilInterfaceDetail;

	InUse = NewSettings;
	InUse->Clamp();
	++Revision;
	Apply(World);
}

bool UIronveilInterfaceSettings::Save()
{
	using namespace IronveilInterfaceDetail;

	if (Revision == SavedRevision)
	{
		return true;
	}
	UIronveilInterfaceSettings* ToSave = Cast<UIronveilInterfaceSettings>(UGameplayStatics::CreateSaveGameObject(StaticClass()));
	if (!ToSave)
	{
		return false;
	}
	ToSave->Interface = Get();
	const bool bSaved = UGameplayStatics::SaveGameToSlot(ToSave, SaveSlot, SaveUserIndex);
	SavedRevision = bSaved ? Revision : SavedRevision;
	UE_LOG(LogIronveil, Log, TEXT("Interface settings %s: controls %.2f at %.2f, %d moved, detail %d, resolution %d, frame rate %d, volume %.2f."),
		bSaved ? TEXT("saved") : TEXT("NOT saved"), ToSave->Interface.ControlSize, ToSave->Interface.ControlOpacity, ToSave->Interface.ControlSpots.Num(),
		ToSave->Interface.Detail, ToSave->Interface.Resolution, ToSave->Interface.FrameRate, ToSave->Interface.Volume);
	return bSaved;
}

void UIronveilInterfaceSettings::Apply(const UWorld* World)
{
	using namespace IronveilInterfaceDetail;

	const FIronveilInterfaceChoices& Settings = Get();
	ApplyPicture(Settings);
	ApplyFrameRate(Settings);
	ApplyVolume(Settings, World);
}

int32 UIronveilInterfaceSettings::GetRevision()
{
	return IronveilInterfaceDetail::Revision;
}

int32 UIronveilInterfaceSettings::GetDetailInUse()
{
	const int32 Picked = Get().Detail;
	return Picked >= 0 ? Picked : FMath::Clamp(Scalability::GetQualityLevels().ShadowQuality, 0, IronveilInterfaceDetail::HighestDetail);
}

int32 UIronveilInterfaceSettings::GetResolutionInUse()
{
	const int32 Picked = Get().Resolution;
	return Picked >= 0 ? Picked : 100;
}

int32 UIronveilInterfaceSettings::GetFrameRateInUse()
{
	const int32 Picked = Get().FrameRate;
#if PLATFORM_ANDROID || PLATFORM_IOS
	return Picked >= 0 ? Picked : IronveilInterfaceDetail::MobileFrameRate;
#else
	return Picked >= 0 ? Picked : (GEngine ? FMath::RoundToInt(GEngine->GetMaxFPS()) : 0);
#endif
}

#if !UE_BUILD_SHIPPING
namespace
{
	/** Tries a setting without a finger and without saving it, to photograph what it does. */
	FAutoConsoleCommandWithWorldAndArgs CmdInterface(
		TEXT("ironveil.Interface"),
		TEXT("Sets an interface setting for this run: <size|opacity|detail|resolution|framerate|volume|vibration|readout> <value>, or ")
		TEXT("'spot <number in EIronveilTouchSpot> <X> <Y>' to move a touch control, in shares of the safe area."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 2)
			{
				return;
			}
			const FString Name = Args[0].ToLower();
			const float Value = FCString::Atof(*Args[1]);
			FIronveilInterfaceChoices Changed = UIronveilInterfaceSettings::Get();
			if (Name == TEXT("size"))
			{
				Changed.ControlSize = Value;
			}
			else if (Name == TEXT("opacity"))
			{
				Changed.ControlOpacity = Value;
			}
			else if (Name == TEXT("detail"))
			{
				Changed.Detail = FMath::RoundToInt(Value);
			}
			else if (Name == TEXT("resolution"))
			{
				Changed.Resolution = FMath::RoundToInt(Value);
			}
			else if (Name == TEXT("framerate"))
			{
				Changed.FrameRate = FMath::RoundToInt(Value);
			}
			else if (Name == TEXT("volume"))
			{
				Changed.Volume = Value;
			}
			else if (Name == TEXT("vibration"))
			{
				Changed.bVibration = Value != 0.f;
			}
			else if (Name == TEXT("spot") && Args.Num() == 4)
			{
				// One that does not exist is dropped again as the settings are put to work (Clamp).
				Changed.ControlSpots.Add(static_cast<uint8>(FMath::RoundToInt(Value)), FVector2D(FCString::Atof(*Args[2]), FCString::Atof(*Args[3])));
			}
			else if (Name == TEXT("readout"))
			{
				Changed.bPerformanceReadout = Value != 0.f;
			}
			UIronveilInterfaceSettings::Set(Changed, World);
			UE_LOG(LogIronveil, Log, TEXT("ironveil.Interface: detail %d, resolution %d, frame rate %d in use."), UIronveilInterfaceSettings::GetDetailInUse(),
				UIronveilInterfaceSettings::GetResolutionInUse(), UIronveilInterfaceSettings::GetFrameRateInUse());
		}));
}
#endif

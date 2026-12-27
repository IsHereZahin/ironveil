#include "Drop/IronveilDropPlane.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Drop/IronveilDropClock.h"
#include "Drop/IronveilDropWake.h"
#include "Drop/IronveilDropWorks.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	/** It flies on past the land this long after its door has shut, until nobody can still be looking at it. */
	constexpr double SecondsPastTheLand = 25.0;
	constexpr float EngineFadeSeconds = 2.f;

	/** So long an engine takes from its start to idle. */
	constexpr double EngineSpinsUp = 2.5;
	static_assert(UE_ARRAY_COUNT(IronveilDropClock::EngineStarts) == IronveilDropPropellers);
	/** Over the land they have been running for longer than that. */
	constexpr double LongRunning = 1000.0;

	/**
	 * Degrees a second the propellers are drawn turning. Slower than they would: past half the gap between two of the five
	 * blades (36 degrees) from one picture to the next, at 30 a second, they would seem to turn back. The rest is the blur's.
	 */
	constexpr double PropellerTurn = 700.0;
	/** Each stands a little on from its neighbour: alike, the four looked like one stamp. */
	constexpr double PropellerStagger = 26.0;
	/** An engine's blur begins at this share of its speed at idle, and is whole at that speed. */
	constexpr double BlurFrom = 0.35;
	/** Under this much power the blades are seen one by one; the disc is whole from a little above it, and thin at idle. */
	constexpr float BladesSeenBelow = 0.3f;
	constexpr float DiscWholeFrom = 0.35f;
	constexpr float DiscAtIdle = 0.25f;

	/** A heavy thing on moving air: it rolls, nods and rides up and down a little, each in its own time (degrees, cm, seconds). */
	constexpr double RollBy = 1.5;
	constexpr double RollSeconds = 5.3;
	constexpr double NodBy = 0.5;
	constexpr double NodSeconds = 4.1;
	constexpr double RideBy = 30.0;
	constexpr double RideSeconds = 6.0;
	constexpr float CruisePower = 0.62f;

	/**
	 * Over the land the ramp comes down for the jump and goes up again behind the last: so long it takes. It is down in the
	 * very moment the count on the screen reaches 0 and the first may jump, and starts up again this long after the last may.
	 */
	constexpr double JumpRampSeconds = 3.5;
	constexpr double JumpRampStays = 0.5;

	/** The lamps come up in this time and stay on. The beacons flash for as long as an engine turns. */
	constexpr double LampSeconds = 0.6;
	constexpr double BeaconEvery = 1.15;
	constexpr double BeaconWhole = 0.07;
	constexpr double BeaconGone = 0.26;

	/**
	 * The body without its wings, and the room inside its lining, in its own space (cm; Tools/DropAirframe.py, DropHold.py).
	 * Behind the hinge the room ends at the shut ramp.
	 */
	const FBox BodyBox(FVector(-1175.0, -176.0, -190.0), FVector(1125.0, 176.0, 190.0));
	const FBox RoomBox(FVector(-780.0, -156.0, IronveilDeparture::FloorHeight), FVector(880.0, 156.0, 128.0));

	/** The finest levels are for the eye this near, the crudest beyond this (cm, as seen through the lens the game is mostly played with). */
	constexpr double NearSight = 1500.0;
	constexpr double FarSight = 6000.0;
	constexpr double UsualHalfLens = 40.0;

	/** How loud the engines are, and their roar on top of them, which comes in over so much of their power (0 to 1). */
	struct FEngineMix
	{
		float Engines;
		float Roar;
		FVector2f RoarFrom;
	};
	/**
	 * At the start everybody listens for them: the roar is there from low power on, since a phone's speaker plays next to
	 * nothing of the engines' hum, and at full power close by the two together just fill the scale.
	 */
	const FEngineMix MixAtStart = { 0.55f, 0.55f, FVector2f(0.f, 0.45f) };
	/** Over the land they lie under a match. */
	const FEngineMix MixOverLand = { 0.7f, 0.8f, FVector2f(0.45f, 1.f) };
	/** The engines at idle and at full power. */
	const FVector2f EnginePitch(0.75f, 1.15f);
	const FVector2f EngineShare(0.55f, 1.f);
	/** As the first of them turns over, the share of their pitch at idle. */
	constexpr float PitchAtStart = 0.55f;
	/** How much of them comes through the walls into the shut hold, and how loud the hold itself is there, idling and at power. */
	constexpr float HeardThroughWalls = 0.4f;
	const FVector2f CabinLoudness(0.45f, 0.85f);
	/** Softer than this a loop is not played at all. */
	constexpr float Unheard = 0.01f;

	/** S_Plane_Ramp lasts this long and ends in the ramp's thud: it ends with the ramp's own way (IronveilDropSoundsContent.cpp). */
	constexpr double RampWhineSeconds = 3.5;
	/** Shutting it is softer: the last of them still walk by it in the hold, and their boots are to be heard. */
	constexpr float ShuttingLoudness = 0.5f;

	/** A picture this much late still shows what happened in between; later than that it is over (seconds). */
	constexpr double LatestNotice = 0.5;

	/**
	 * Its sheets are kept in full from the moment it is known until it is gone (seconds): the picture often cuts to it, and
	 * the hold was a flat brown for a third of a second until its own had been read (drop gate 2).
	 */
	constexpr float SheetsKept = 180.f;

	/** How fast an engine turns so long after its start, 1 at idle, and how far its propeller has turned since then (degrees). */
	double EngineSpeed(double Since)
	{
		return FMath::Square(FMath::Clamp(Since / EngineSpinsUp, 0.0, 1.0));
	}

	double EngineTurned(double Since)
	{
		const double Starting = FMath::Clamp(Since / EngineSpinsUp, 0.0, 1.0);
		return PropellerTurn * (EngineSpinsUp * Starting * Starting * Starting / 3.0 + FMath::Max(Since - EngineSpinsUp, 0.0));
	}

	double Swing(double Time, double Seconds)
	{
		return FMath::Sin(Time * UE_DOUBLE_TWO_PI / Seconds);
	}

	template <typename T>
	T* LoadPlanePart(const TCHAR* Folder, const TCHAR* Name)
	{
		return Cast<T>(FSoftObjectPath(FString::Printf(TEXT("/Game/Items/%s/%s.%s"), Folder, Name, Name)).TryLoad());
	}

	/** A loop this loud and this high; unheard, it does not run. */
	void SetLoop(UAudioComponent& Loop, float Loudness, float Pitch)
	{
		const bool bHeard = Loop.GetSound() && Loudness > Unheard;
		if (bHeard)
		{
			Loop.SetVolumeMultiplier(Loudness);
			Loop.SetPitchMultiplier(Pitch);
		}
		if (bHeard && !Loop.IsPlaying())
		{
			Loop.Play();
		}
		else if (!bHeard && Loop.IsPlaying())
		{
			Loop.Stop();
		}
	}
}

struct AIronveilDropPlane::FSight
{
	/** The eye is in the hold. */
	bool bInside = false;
	/** From where it is, the way in at the tail can be seen. */
	bool bSeesOpening = false;
	/** 0 the finest, 2 the crudest. */
	int32 Level = 0;
	/** How far the ramp stands open, 0 to 1 on the ground. */
	float Open = 0.f;
};

AIronveilDropPlane::AIronveilDropPlane()
{
	PrimaryActorTick.bCanEverTick = true;
	// After the camera: at a cut into the hold, that very picture shows the hold.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	SetReplicates(false);

	Hull = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Hull"));
	SetRootComponent(Hull);
	IronveilPlaceholderArt::MakeCosmetic(Hull);
	// Seen from inside it is not drawn, and still keeps the sun off whoever sits there.
	Hull->bCastHiddenShadow = true;
	Hold = AddPart(TEXT("Hold"));
	Hold->CastShadow = false;
	Ramp = AddPart(TEXT("Ramp"));
	Ramp->SetRelativeLocation(FVector(IronveilDeparture::RampHinge, 0.0, IronveilDeparture::FloorHeight));
	Propellers = AddPart(TEXT("Propellers"));
	Propellers->CastShadow = false;
	Trails = AddPart(TEXT("Trails"));
	Trails->CastShadow = false;
	Lamps = AddPart(TEXT("Lamps"));
	Lamps->CastShadow = false;
	Wake = AddPart(TEXT("Wake"));
	Wake->CastShadow = false;
	// It lies where the ground is, and level with nothing of the aircraft's.
	Wake->SetUsingAbsoluteLocation(true);
	Wake->SetUsingAbsoluteRotation(true);
	Wake->SetVisibility(false);

	Works = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("Works"));
	Works->SetupAttachment(Hull);
	Works->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Works->SetGenerateOverlapEvents(false);
	Works->SetCanEverAffectNavigation(false);
	Works->CastShadow = true;
	// Its bones are set here, once a picture.
	Works->PrimaryComponentTick.bStartWithTickEnabled = false;

	Engines = AddLoop(TEXT("Engines"));
	Roar = AddLoop(TEXT("Roar"));
	Cabin = AddLoop(TEXT("Cabin"));
}

UStaticMeshComponent* AIronveilDropPlane::AddPart(const TCHAR* Name)
{
	UStaticMeshComponent* const Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	Part->SetupAttachment(Hull);
	IronveilPlaceholderArt::MakeCosmetic(Part);
	return Part;
}

UAudioComponent* AIronveilDropPlane::AddLoop(const TCHAR* Name)
{
	UAudioComponent* const Loop = CreateDefaultSubobject<UAudioComponent>(Name);
	Loop->SetupAttachment(Hull);
	Loop->bAutoActivate = false;
	return Loop;
}

void AIronveilDropPlane::Depart(const FIronveilDeparture& InDeparture)
{
	Departure = InDeparture;
	Prepare();
}

void AIronveilDropPlane::Fly(const FIronveilFlight& InFlight)
{
	Flight = InFlight;
	Prepare();
}

void AIronveilDropPlane::LoadParts()
{
	const TCHAR* const Models = TEXT("Models");
	const TCHAR* const Sounds = TEXT("Sounds");
	Hull->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Plane")));
	Hold->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Hold")));
	Ramp->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Ramp")));
	Trails->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Trails")));
	Lamps->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Lamps")));
	Wake->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Wake")));
	Propellers->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Propeller")));
	Works->SetSkinnedAssetAndUpdate(LoadPlanePart<USkeletalMesh>(Models, TEXT("SK_Drop_Works")));

	Engines->SetSound(LoadPlanePart<USoundBase>(Sounds, TEXT("S_Drop_Plane")));
	Roar->SetSound(LoadPlanePart<USoundBase>(Sounds, TEXT("S_Plane_Roar")));
	Cabin->SetSound(LoadPlanePart<USoundBase>(Sounds, TEXT("S_Plane_Cabin")));
	RampWhine = LoadPlanePart<USoundBase>(Sounds, TEXT("S_Plane_Ramp"));
}

void AIronveilDropPlane::Prepare()
{
	if (!bLoaded)
	{
		LoadParts();
		bLoaded = true;
	}
	// Planned, with no clock yet (players still coming in): read and ready, and nowhere to be seen or heard.
	const bool bUnderWay = Flight.IsSet() || Departure.IsSet();
	SetActorHiddenInGame(!bUnderWay);
	SetActorTickEnabled(bUnderWay);
	LastSeconds.Reset();
	for (UMeshComponent* const Part : std::initializer_list<UMeshComponent*>{ Hull, Hold, Works })
	{
		Part->PrestreamTextures(SheetsKept, /*bPrioritizeCharacterTextures*/ false);
	}
}

bool AIronveilDropPlane::IsDeparting(double ServerTime) const
{
	return Departure.IsSet() && (Departure.GetSeconds(ServerTime) < IronveilDeparture::Ends || !Flight.IsSet());
}

FIronveilAirPose AIronveilDropPlane::PoseInFlight(double ServerTime) const
{
	FIronveilAirPose Pose;
	Pose.Place = FTransform(FRotator(NodBy * Swing(ServerTime, NodSeconds), Flight.Heading, RollBy * Swing(ServerTime, RollSeconds)),
		Flight.GetLocation(ServerTime) + FVector(0.0, 0.0, RideBy * Swing(ServerTime, RideSeconds)));
	const double Seconds = ServerTime - Flight.StartTime;
	const double Down = Flight.DoorOpens;
	const double Up = Flight.DoorCloses + JumpRampStays;
	const double Open = FMath::SmoothStep(Down - JumpRampSeconds, Down, Seconds) * (1.0 - FMath::SmoothStep(Up, Up + JumpRampSeconds, Seconds));
	Pose.Ramp = static_cast<float>(FMath::Lerp(IronveilDeparture::RampShutAngle, IronveilDeparture::RampJumpAngle, Open));
	Pose.Gear = 0.f;
	Pose.Throttle = CruisePower;
	Pose.Speed = Flight.Speed;
	Pose.bOnGround = false;
	return Pose;
}

AIronveilDropPlane::FSight AIronveilDropPlane::LookAt(const FIronveilAirPose& Pose) const
{
	FSight Sight;
	Sight.Open = static_cast<float>(FMath::Clamp((Pose.Ramp - IronveilDeparture::RampShutAngle) / (IronveilDeparture::RampGroundAngle - IronveilDeparture::RampShutAngle), 0.0, 1.0));
	const APlayerController* const Viewer = GetWorld()->GetFirstPlayerController();
	const APlayerCameraManager* const Camera = Viewer ? Viewer->PlayerCameraManager.Get() : nullptr;
	if (!Camera)
	{
		Sight.bSeesOpening = Sight.Open > 0.f;
		return Sight;
	}
	const FVector Eye = Pose.Place.InverseTransformPositionNoScale(Camera->GetCameraLocation());
	// Over the shut ramp's own line through the hinge the eye is inside, under it the way in can be seen.
	const FVector FromHinge = Eye - FVector(IronveilDeparture::RampHinge, 0.0, IronveilDeparture::FloorHeight);
	const double Shut = FMath::DegreesToRadians(IronveilDeparture::RampShutAngle);
	const double OverRamp = FromHinge.Z * FMath::Cos(Shut) - FromHinge.X * FMath::Sin(Shut);
	Sight.bInside = RoomBox.IsInsideOrOn(Eye) && (FromHinge.X > 0.0 || OverRamp > 0.0);
	Sight.bSeesOpening = Sight.Open > 0.f && OverRamp < 0.0;

	const double Lens = FMath::Tan(FMath::DegreesToRadians(Camera->GetFOVAngle() * 0.5)) / FMath::Tan(FMath::DegreesToRadians(UsualHalfLens));
	const double Distance = FMath::Sqrt(BodyBox.ComputeSquaredDistanceToPoint(Eye)) * Lens;
	Sight.Level = Distance < NearSight ? 0 : Distance < FarSight ? 1 : 2;
	return Sight;
}

void AIronveilDropPlane::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const AGameStateBase* State = GetWorld()->GetGameState();
	if (!State || !(Flight.IsSet() || Departure.IsSet()))
	{
		return;
	}
	const double Now = State->GetServerWorldTimeSeconds();
	const bool bDeparting = IsDeparting(Now);
	if (!bDeparting && Now > Flight.StartTime + Flight.DoorCloses + SecondsPastTheLand)
	{
		SetActorHiddenInGame(true);
		SetActorTickEnabled(false);
		for (UAudioComponent* const Loop : { Engines.Get(), Roar.Get(), Cabin.Get() })
		{
			Loop->FadeOut(EngineFadeSeconds, 0.f);
		}
		return;
	}
	const FIronveilAirPose Pose = bDeparting ? Site.AircraftAt(Departure.GetSeconds(Now)) : PoseInFlight(Now);
	SetActorTransform(Pose.Place);
	const FSight Sight = LookAt(Pose);
	const double Seconds = bDeparting ? Departure.GetSeconds(Now) : Now - Flight.StartTime;
	Draw(Pose, Sight, Seconds, !bDeparting);
	LightLamps(Pose, Seconds, bDeparting && !Sight.bInside && Seconds > IronveilDropClock::EnginesFrom);
	if (bDeparting && !Sight.bInside)
	{
		IronveilDropWake::Show(*Wake, Site, Seconds);
	}
	else
	{
		Wake->SetVisibility(false);
	}
	double Running = 0.0;
	for (const double Start : IronveilDropClock::EngineStarts)
	{
		Running += (bDeparting ? EngineSpeed(Seconds - Start) : 1.0) / IronveilDropPropellers;
	}
	PlayLoops(Pose, Sight, static_cast<float>(Running), bDeparting);

	if (LastSeconds.IsSet() && bLastDeparting == bDeparting)
	{
		PlayMoments(FMath::Max(LastSeconds.GetValue(), Seconds - LatestNotice), Seconds, bDeparting);
	}
	LastSeconds = Seconds;
	bLastDeparting = bDeparting;
}

void AIronveilDropPlane::Draw(const FIronveilAirPose& Pose, const FSight& Sight, double Seconds, bool bOverLand)
{
	const bool bInHold = Sight.bInside || Sight.bSeesOpening;
	Hull->SetVisibility(!Sight.bInside);
	Ramp->SetRelativeRotation(FRotator(Pose.Ramp, 0.0, 0.0));
	Hold->SetVisibility(bInHold);
	if (bInHold)
	{
		// Over the land it is a glimpse behind those who jump.
		Hold->SetForcedLodModel(1 + (Sight.bInside ? 0 : FMath::Min(Sight.Level + (bOverLand ? 1 : 0), 2)));
		Hold->SetCustomPrimitiveDataFloat(IronveilDropData::HoldOpen, Sight.Open);
	}

	FIronveilDropWorksPose Moved;
	Moved.Gear = Pose.Gear;
	Moved.Flaps = Pose.Flaps;
	Moved.Ramp = Pose.Ramp;
	Moved.Rolled = Pose.Rolled;
	Moved.bBlades = Pose.Throttle < BladesSeenBelow;
	const float Disc = FMath::GetMappedRangeValueClamped(FVector2f(0.f, DiscWholeFrom), FVector2f(DiscAtIdle, 1.f), Pose.Throttle);
	FVector4 Blurs(0.0, 0.0, 0.0, 0.0);
	FVector4 Turns(0.0, 0.0, 0.0, 0.0);
	for (int32 Index = 0; Index < IronveilDropPropellers; ++Index)
	{
		const double Since = bOverLand ? Seconds + LongRunning : Seconds - IronveilDropClock::EngineStarts[Index];
		Moved.Blades[Index] = FMath::Fmod(EngineTurned(Since) + PropellerStagger * Index, 360.0);
		Turns[Index] = Moved.Blades[Index] / 360.0;
		Blurs[Index] = Disc * FMath::SmoothStep(BlurFrom, 1.0, EngineSpeed(Since));
	}
	Propellers->SetVisibility(!Sight.bInside && Blurs != FVector4(0.0, 0.0, 0.0, 0.0));
	Propellers->SetCustomPrimitiveDataVector4(IronveilDropData::BlurStrength, Blurs);
	Propellers->SetCustomPrimitiveDataVector4(IronveilDropData::BlurTurn, Turns);

	const bool bPartsOut = !Sight.bInside && (Pose.Gear > 0.f || Pose.Flaps > 0.f || Moved.bBlades);
	Works->SetVisibility(bPartsOut || bInHold);
	if (bPartsOut || bInHold)
	{
		const FVector Heading = Pose.Place.GetUnitAxis(EAxis::X).GetSafeNormal2D();
		FIronveilDropGround Ground[IronveilDropWorks::LegCount];
		for (int32 Leg = 0; Leg < IronveilDropWorks::LegCount; ++Leg)
		{
			Ground[Leg] = Site.GroundUnder(IronveilDropWorks::LegAt(Pose.Place, Leg), Heading);
		}
		IronveilDropWorks::StandOn(Pose.Place, Ground, Moved);
		IronveilDropWorks::Apply(*Works, Moved, bPartsOut ? Sight.Level : IronveilDropWorks::RamsOnly);
	}

	// None on its wheels, nor as slow as it flies with them out.
	const float Trail = Pose.bOnGround ? 0.f : 1.f - Pose.Gear;
	Trails->SetVisibility(!Sight.bInside && Trail > 0.f);
	Trails->SetCustomPrimitiveDataFloat(IronveilDropData::BlurStrength, Trail);
}

void AIronveilDropPlane::LightLamps(const FIronveilAirPose& Pose, double Seconds, bool bSeen)
{
	Lamps->SetVisibility(bSeen);
	if (!bSeen)
	{
		return;
	}
	const double Flash = Seconds - BeaconEvery * FMath::FloorToDouble(Seconds / BeaconEvery);
	const float Lit = static_cast<float>(FMath::SmoothStep(IronveilDropClock::LampsOn, IronveilDropClock::LampsOn + LampSeconds, Seconds));
	Lamps->SetCustomPrimitiveDataFloat(IronveilDropData::LampsLanding, Lit);
	// They sit on the doors beside the nose leg: there are none with the wheels in.
	Lamps->SetCustomPrimitiveDataFloat(IronveilDropData::LampsTaxi, Pose.Gear < 1.f ? 0.f : Lit);
	Lamps->SetCustomPrimitiveDataFloat(IronveilDropData::LampsBeacon, static_cast<float>(1.0 - FMath::SmoothStep(BeaconWhole, BeaconGone, Flash)));
}

void AIronveilDropPlane::PlayLoops(const FIronveilAirPose& Pose, const FSight& Sight, float Running, bool bDeparting)
{
	const FEngineMix& Mix = bDeparting ? MixAtStart : MixOverLand;
	const float Outside = (Sight.bInside ? FMath::Lerp(HeardThroughWalls, 1.f, Sight.Open) : 1.f) * Running;
	const float Pitch = FMath::Lerp(EnginePitch.X, EnginePitch.Y, Pose.Throttle) * FMath::Lerp(PitchAtStart, 1.f, Running);
	SetLoop(*Engines, Mix.Engines * FMath::Lerp(EngineShare.X, EngineShare.Y, Pose.Throttle) * Outside, Pitch);
	// Both are made for full power: at less they are lower with the engines, or the three would be out of tune.
	const float WithEngines = Pitch / EnginePitch.Y;
	SetLoop(*Roar, Mix.Roar * FMath::SmoothStep(Mix.RoarFrom.X, Mix.RoarFrom.Y, Pose.Throttle) * Outside, WithEngines);
	SetLoop(*Cabin, Sight.bInside ? (1.f - Sight.Open) * FMath::Lerp(CabinLoudness.X, CabinLoudness.Y, Pose.Throttle) : 0.f, WithEngines);
}

void AIronveilDropPlane::PlayMoments(double From, double Until, bool bDeparting)
{
	auto Passed = [From, Until](double Moment) { return From < Moment && Moment <= Until; };
	// Both ways the ramp's whine ends as the ramp comes to rest.
	const double RestsOpen = bDeparting ? IronveilDropClock::RampDown : Flight.DoorOpens;
	const double RestsShut = bDeparting ? Site.RampShut : Flight.DoorCloses + JumpRampStays + JumpRampSeconds;
	for (const TPair<double, float>& Way : { TPair<double, float>(RestsOpen, 1.f), TPair<double, float>(RestsShut, ShuttingLoudness) })
	{
		if (RampWhine && Passed(Way.Key - RampWhineSeconds))
		{
			UGameplayStatics::SpawnSoundAttached(RampWhine, Hull, NAME_None, FVector(IronveilDeparture::RampHinge, 0.0, IronveilDeparture::FloorHeight), FRotator::ZeroRotator,
				EAttachLocation::KeepRelativeOffset, /*bStopWhenAttachedToDestroyed*/ false, Way.Value);
		}
	}
}

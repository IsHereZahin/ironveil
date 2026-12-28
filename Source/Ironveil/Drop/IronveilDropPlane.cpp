#include "Drop/IronveilDropPlane.h"

#include "Camera/PlayerCameraManager.h"
#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Components/AudioComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilPlaceholderArt.h"
#include "Drop/IronveilDropClock.h"
#include "Drop/IronveilDropWake.h"
#include "Drop/IronveilDropWorks.h"
#include "Drop/IronveilSeated.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "UObject/SoftObjectPath.h"
#include "World/IronveilAircraftBunker.h"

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

	/** The climb's trails behind its tips are gone between these on the opening's clock, before the first cloud lies over them. */
	const FVector2D TrailsGo(IronveilDropClock::CloudFrom - 1.0, IronveilDropClock::CloudFrom - 0.3);
	/** Those over the land fade out between these distances from the eye (cm): farther off they are too thin and pale to be worth their draw. */
	const FVector2D TrailsSeenWithin(9000.0, 14000.0);

	/** Over the land the eye behind it is used to the day: the hold's lamps look so much darker than from a seat, and its far end lies in the dark. */
	constexpr float HoldDimmedByDay = 0.7f;
	/** How high it is there for what its round windows show (metres). */
	constexpr double WindowsHighOverLand = 200.0;

	/** So much of the day is kept off it while the hall is shut: lit as in the open it shone out of the dark (bunker review 8). Short of all, or its nose would be a black hole behind the opening leaves. */
	constexpr float ShutHallDark = 0.85f;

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
	 * At the start everybody listens for them: the roar is there from low power on, since a phone's speaker plays more of it
	 * than of the engines' hum, a little of it even as they idle; and at full power close by the two together just fill the
	 * scale.
	 */
	const FEngineMix MixAtStart = { 0.52f, 0.52f, FVector2f(-0.25f, 0.45f) };
	/** Over the land they lie under a match. */
	const FEngineMix MixOverLand = { 0.6f, 0.6f, FVector2f(0.45f, 1.f) };
	/** The engines at idle and at full power. */
	const FVector2f EnginePitch(0.75f, 1.15f);
	const FVector2f EngineShare(0.55f, 1.f);
	/** An engine joins their loop from this share of its speed at idle on, and is all there at that speed: S_Plane_Starts has it until then. */
	constexpr double JoinsFrom = 0.4;
	constexpr float StartsLoudness = 1.f;
	/** How much of them comes through the walls into the shut hold, and how loud the hold itself is there, idling and at power. */
	constexpr float HeardThroughWalls = 0.4f;
	const FVector2f CabinLoudness(0.4f, 0.76f);
	/** Softer than this a loop is not played at all. */
	constexpr float Unheard = 0.01f;

	/** S_Plane_Ramp lasts this long and ends in the ramp's thud: it ends with the ramp's own way (IronveilDropSoundsContent.cpp). */
	constexpr double RampWhineSeconds = 3.5;
	/** Shutting it is softer: the last of them still walk by it in the hold, and their boots are to be heard. */
	constexpr float ShuttingLoudness = 0.5f;

	/** In its own space (cm): the nose wheels and the two axles of the main ones (IronveilDropWorks.cpp), all this far down. */
	constexpr double Axles[] = { 812.0, 72.0, -72.0 };
	constexpr double AxlesDown = -236.0;
	/** Its shade lies so far over the ground, which is not quite even all along it (cm). */
	constexpr double ShadeLift = 3.0;
	/** The wheels' goes as they leave the ground, from where their legs hang free, and the belly's as that rises over its height on the stand (cm). */
	const FVector2D ShadeOfWheels(9.0, 60.0);
	const FVector2D ShadeOfBelly(0.0, 350.0);

	/** In the bunker's: the gate's rails (Tools/BunkerMeasures.py), and how far apart the joints of its slabs are (its paving's look). */
	constexpr double Rails[] = { -310.0, -260.0 };
	constexpr double SlabLong = 500.0;
	/** As fast as it rolls out (cm/s), and how loud a wheel then is on either; slower it is softer, and a little deeper. */
	constexpr double RollsAt = 460.0;
	constexpr float RailLoudness = 1.f;
	constexpr float JointLoudness = 0.38f;
	const FVector2f WheelPitch(0.9f, 1.04f);

	/** S_Plane_Brakes has the stand so long after its beginning (IronveilDropSoundsContent.cpp). */
	constexpr double BrakesSeconds = 3.0;
	constexpr float BrakesLoudness = 0.35f;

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

	/** Without what is over this pitch (Hz). */
	void SetHighCut(UAudioComponent& Voice, float HighCut)
	{
		if (Voice.LowPassFilterFrequency != HighCut)
		{
			// The engine's own setter reaches only what is playing already.
			Voice.LowPassFilterFrequency = HighCut;
			Voice.SetLowPassFilterFrequency(HighCut);
		}
	}

	/** A loop this loud, this high and no brighter than this; unheard, it does not run. */
	void SetLoop(UAudioComponent& Loop, float Loudness, float Pitch, float HighCut)
	{
		const bool bHeard = Loop.GetSound() && Loudness > Unheard;
		if (bHeard)
		{
			Loop.SetVolumeMultiplier(Loudness);
			Loop.SetPitchMultiplier(Pitch);
			SetHighCut(Loop, HighCut);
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
	/** How far it is from the body (cm, as seen through the usual lens). */
	double Away = 0.0;
	/** 0 the finest, 2 the crudest. */
	int32 Level = 0;
	/** How far the ramp stands open, 0 to 1 on the ground. */
	float Open = 0.f;
	/** Where the eye is in the world, and with it the ear; none without a camera. */
	TOptional<FVector> Eye;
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
	Belts = AddPart(TEXT("Belts"));
	Belts->CastShadow = false;
	Belts->SetVisibility(false);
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
	Shade = AddPart(TEXT("Shade"));
	Shade->CastShadow = false;
	Shade->SetUsingAbsoluteLocation(true);
	Shade->SetUsingAbsoluteRotation(true);
	// The dust drifts over it.
	Shade->SetTranslucentSortPriority(-1);
	Shade->SetVisibility(false);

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
	Starts = AddLoop(TEXT("Starts"));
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
	Loop->bEnableLowPassFilter = true;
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
	Belts->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Belts")));
	Ramp->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Ramp")));
	Trails->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Trails")));
	Lamps->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Lamps")));
	Wake->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Wake")));
	Shade->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Shade")));
	Propellers->SetStaticMesh(LoadPlanePart<UStaticMesh>(Models, TEXT("SM_Drop_Propeller")));
	Works->SetSkinnedAssetAndUpdate(LoadPlanePart<USkeletalMesh>(Models, TEXT("SK_Drop_Works")));

	Engines->SetSound(LoadPlanePart<USoundBase>(Sounds, TEXT("S_Drop_Plane")));
	Roar->SetSound(LoadPlanePart<USoundBase>(Sounds, TEXT("S_Plane_Roar")));
	Cabin->SetSound(LoadPlanePart<USoundBase>(Sounds, TEXT("S_Plane_Cabin")));
	RampWhine = LoadPlanePart<USoundBase>(Sounds, TEXT("S_Plane_Ramp"));
	Starts->SetSound(IronveilOpeningSounds::EngineStarts.Load());
	WheelOnRail = LoadPlanePart<USoundBase>(Sounds, TEXT("S_Plane_Rail"));
	WheelOnJoint = LoadPlanePart<USoundBase>(Sounds, TEXT("S_Plane_Joint"));
	Brakes = LoadPlanePart<USoundBase>(Sounds, TEXT("S_Plane_Brakes"));
	for (USoundBase* const Short : { WheelOnRail.Get(), WheelOnJoint.Get(), Brakes.Get() })
	{
		// Read from the disk as they are first heard, they would come after the wheel.
		UGameplayStatics::PrimeSound(Short);
	}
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
	return Departure.IsSet() && (Departure.GetSeconds(ServerTime) < IronveilDropClock::Ends || !Flight.IsSet());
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
	Sight.Eye = Camera->GetCameraLocation();
	const FVector Eye = Pose.Place.InverseTransformPositionNoScale(Sight.Eye.GetValue());
	// Over the shut ramp's own line through the hinge the eye is inside, under it the way in can be seen.
	const FVector FromHinge = Eye - FVector(IronveilDeparture::RampHinge, 0.0, IronveilDeparture::FloorHeight);
	const double Shut = FMath::DegreesToRadians(IronveilDeparture::RampShutAngle);
	const double OverRamp = FromHinge.Z * FMath::Cos(Shut) - FromHinge.X * FMath::Sin(Shut);
	Sight.bInside = RoomBox.IsInsideOrOn(Eye) && (FromHinge.X > 0.0 || OverRamp > 0.0);
	Sight.bSeesOpening = Sight.Open > 0.f && OverRamp < 0.0;

	const double Lens = FMath::Tan(FMath::DegreesToRadians(Camera->GetFOVAngle() * 0.5)) / FMath::Tan(FMath::DegreesToRadians(UsualHalfLens));
	Sight.Away = FMath::Sqrt(BodyBox.ComputeSquaredDistanceToPoint(Eye)) * Lens;
	Sight.Level = Sight.Away < NearSight ? 0 : Sight.Away < FarSight ? 1 : 2;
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
	CloseBelts(Sight, bDeparting);
	LightLamps(Pose, Seconds, bDeparting && !Sight.bInside && Seconds > IronveilDropClock::EnginesFrom);
	if (bDeparting && !Sight.bInside)
	{
		IronveilDropWake::Show(*Wake, Site, Seconds);
	}
	else
	{
		Wake->SetVisibility(false);
	}
	LayShade(Pose, bDeparting && !Sight.bInside);
	PlayLoops(Pose, Sight, Seconds, bDeparting);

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
		// Over the land it is a glimpse behind those who jump, but never the crudest from as near as they are: a bare wall with a black door.
		Hold->SetForcedLodModel(1 + (Sight.bInside ? 0 : FMath::Max(Sight.Level, bOverLand ? 1 : 0)));
		Hold->SetCustomPrimitiveDataFloat(IronveilDropData::HoldOpen, Sight.Open);
		Hold->SetCustomPrimitiveDataFloat(IronveilDropData::HoldDimmed, bOverLand && !Sight.bInside ? HoldDimmedByDay : 0.f);
		const FVector Middle = Pose.Place.GetLocation();
		const FVector Ahead = Pose.Place.GetUnitAxis(EAxis::X).GetSafeNormal2D();
		const double High = bOverLand ? WindowsHighOverLand : (Middle.Z - Site.GroundUnder(Middle, Ahead).Height) * 0.01;
		Hold->SetCustomPrimitiveDataFloat(IronveilDropData::HoldGone, static_cast<float>(FMath::Frac((Middle | Ahead) / IronveilDropData::HoldGoneEvery)));
		Hold->SetCustomPrimitiveDataFloat(IronveilDropData::HoldHigh, static_cast<float>(High));
	}

	// In the shut hall it stands in the dark, and the day comes in on it with the gate.
	const float InDark = bOverLand ? 0.f : ShutHallDark * static_cast<float>(1.0 - IronveilBunkerGate::GetShare(Seconds));
	for (UPrimitiveComponent* const Part : std::initializer_list<UPrimitiveComponent*>{ Hull, Ramp, Works })
	{
		Part->SetCustomPrimitiveDataFloat(IronveilDropData::SheetInDark, InDark);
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
	const double TrailGone = bOverLand ? FMath::SmoothStep(TrailsSeenWithin.X, TrailsSeenWithin.Y, Sight.Away) : FMath::SmoothStep(TrailsGo.X, TrailsGo.Y, Seconds);
	const float Trail = Pose.bOnGround ? 0.f : (1.f - Pose.Gear) * static_cast<float>(1.0 - TrailGone);
	Trails->SetVisibility(!Sight.bInside && Trail > 0.f);
	Trails->SetCustomPrimitiveDataFloat(IronveilDropData::BlurStrength, Trail);
	Trails->SetCustomPrimitiveDataFloat(IronveilDropData::BlurOverLand, bOverLand ? 1.f : 0.f);
}

void AIronveilDropPlane::CloseBelts(const FSight& Sight, bool bDeparting)
{
	float Across[IronveilDeparture::SeatCount] = {};
	bool bAny = false;
	// From farther off than the finest hold is drawn for, nobody could tell.
	if (bDeparting && Hold->IsVisible() && Sight.Level == 0)
	{
		for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
		{
			const int32 Seat = It->GetBoarder().Seat;
			if (It->GetDropStage() == EIronveilDropStage::Boarding && Seat >= 0 && Seat < IronveilDeparture::SeatCount)
			{
				Across[Seat] = FIronveilSeated::GetBelt(Seat, -It->GetIronveilMovement()->GetBoardingPose().SitsIn);
				bAny |= Across[Seat] > 0.f;
			}
		}
	}
	Belts->SetVisibility(bAny);
	if (!bAny)
	{
		return;
	}
	for (int32 Seat = 0; Seat < IronveilDeparture::SeatCount; ++Seat)
	{
		Belts->SetCustomPrimitiveDataFloat(IronveilDropData::Belts + Seat, Across[Seat]);
	}
	Belts->SetCustomPrimitiveDataFloat(IronveilDropData::BeltsOpen, Sight.Open);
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

void AIronveilDropPlane::LayShade(const FIronveilAirPose& Pose, bool bSeen)
{
	if (!bSeen)
	{
		Shade->SetVisibility(false);
		return;
	}
	const FVector Heading = Pose.Place.GetUnitAxis(EAxis::X).GetSafeNormal2D();
	const FVector Main = Pose.Place.TransformPositionNoScale(FVector(0.0, 0.0, AxlesDown));
	const FVector Nose = Pose.Place.TransformPositionNoScale(FVector(Axles[0], 0.0, AxlesDown));
	const double UnderMain = Site.GroundUnder(Main, Heading).Height;
	const double UnderNose = Site.GroundUnder(Nose, Heading).Height;
	auto GetLeft = [](const FVector2D& Goes, double Over) { return static_cast<float>(1.0 - FMath::SmoothStep(Goes.X, Goes.Y, Over)); };
	const float OfBelly = GetLeft(ShadeOfBelly, Main.Z - UnderMain);
	Shade->SetVisibility(OfBelly > 0.f);
	const double Rises = FMath::RadiansToDegrees(FMath::Atan2(UnderNose - UnderMain, FVector::Dist2D(Nose, Main)));
	Shade->SetWorldLocationAndRotation(FVector(Main.X, Main.Y, UnderMain + ShadeLift), FRotator(Rises, Heading.Rotation().Yaw, 0.0));
	Shade->SetCustomPrimitiveDataFloat(IronveilDropData::ShadeMain, GetLeft(ShadeOfWheels, Main.Z - UnderMain));
	Shade->SetCustomPrimitiveDataFloat(IronveilDropData::ShadeNose, GetLeft(ShadeOfWheels, Nose.Z - UnderNose));
	Shade->SetCustomPrimitiveDataFloat(IronveilDropData::ShadeBelly, OfBelly);
}

FIronveilHallHearing AIronveilDropPlane::HearEngines(const FIronveilAirPose& Pose, const FSight& Sight, double Seconds) const
{
	if (!Sight.Eye.IsSet())
	{
		return FIronveilHallHearing();
	}
	const FTransform Bunker = Departure.Site.GetWorld();
	return IronveilOpeningSounds::HearFromHall(Bunker.InverseTransformPositionNoScale(Pose.Place.GetLocation()), Bunker.InverseTransformPositionNoScale(Sight.Eye.GetValue()),
		IronveilBunkerGate::GetShare(Seconds));
}

void AIronveilDropPlane::PlayLoops(const FIronveilAirPose& Pose, const FSight& Sight, double Seconds, bool bDeparting)
{
	double Running = 1.0;
	FIronveilHallHearing Hall;
	if (bDeparting)
	{
		Running = 0.0;
		for (const double Start : IronveilDropClock::EngineStarts)
		{
			Running += FMath::SmoothStep(JoinsFrom, 1.0, EngineSpeed(Seconds - Start)) / IronveilDropPropellers;
		}
		Hall = HearEngines(Pose, Sight, Seconds);
	}
	const FEngineMix& Mix = bDeparting ? MixAtStart : MixOverLand;
	const float Outside = (Sight.bInside ? FMath::Lerp(HeardThroughWalls, 1.f, Sight.Open) : 1.f) * Hall.Loudness;
	// Four alike are twice as loud as one, not four times.
	const float AllOfThem = Outside * static_cast<float>(FMath::Sqrt(Running));
	const float Pitch = FMath::Lerp(EnginePitch.X, EnginePitch.Y, Pose.Throttle);
	const float EngineLoudness = Mix.Engines * FMath::Lerp(EngineShare.X, EngineShare.Y, Pose.Throttle) * AllOfThem * Hall.Boom;
	SetLoop(*Engines, EngineLoudness, Pitch, Hall.HighCut);
	// Both are made for full power: at less they are lower with the engines, or the three would be out of tune.
	const float WithEngines = Pitch / EnginePitch.Y;
	const float RoarLoudness = Mix.Roar * FMath::SmoothStep(Mix.RoarFrom.X, Mix.RoarFrom.Y, Pose.Throttle) * AllOfThem;
	SetLoop(*Roar, RoarLoudness, WithEngines, Hall.HighCut);
	const float CabinShare = Sight.bInside ? (1.f - Sight.Open) * FMath::Lerp(CabinLoudness.X, CabinLoudness.Y, Pose.Throttle) : 0.f;
	SetLoop(*Cabin, CabinShare, WithEngines, FIronveilHallHearing().HighCut);
	if (!bDeparting)
	{
		return;
	}
	Starts->SetVolumeMultiplier(StartsLoudness * Outside);
	SetHighCut(*Starts, Hall.HighCut);
	StartsVoice.Follow(*Starts, IronveilOpeningSounds::EngineStarts, Seconds);
	if (!LastSeconds.IsSet() || FMath::FloorToInt(Seconds) != FMath::FloorToInt(LastSeconds.GetValue()))
	{
		UE_LOG(LogIronveil, Verbose, TEXT("Opening sound: at %.1f s the engines %.3f, their roar %.3f, the hold %.3f, their starts %.3f; pitch %.2f, nothing over %.0f Hz."),
			Seconds, EngineLoudness, RoarLoudness, CabinShare, StartsLoudness * Outside, Pitch, Hall.HighCut);
	}
}

void AIronveilDropPlane::PlayOnce(USoundBase* Sound, const FVector& Place, float Loudness, float Pitch)
{
	if (Sound)
	{
		UGameplayStatics::SpawnSoundAttached(Sound, Hull, NAME_None, Place, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, /*bStopWhenAttachedToDestroyed*/ false, Loudness, Pitch);
	}
}

void AIronveilDropPlane::PlayMoments(double From, double Until, bool bDeparting)
{
	auto Passed = [From, Until](double Moment) { return From < Moment && Moment <= Until; };
	// Both ways the ramp's whine ends as the ramp comes to rest.
	const double RestsOpen = bDeparting ? IronveilDropClock::RampDown : Flight.DoorOpens;
	const double RestsShut = bDeparting ? Site.GetRampShut() : Flight.DoorCloses + JumpRampStays + JumpRampSeconds;
	for (const TPair<double, float>& Way : { TPair<double, float>(RestsOpen, 1.f), TPair<double, float>(RestsShut, ShuttingLoudness) })
	{
		if (Passed(Way.Key - RampWhineSeconds))
		{
			PlayOnce(RampWhine, FVector(IronveilDeparture::RampHinge, 0.0, IronveilDeparture::FloorHeight), Way.Value);
		}
	}
	if (!bDeparting)
	{
		return;
	}
	if (Passed(IronveilDropClock::Stands - BrakesSeconds))
	{
		PlayOnce(Brakes, FVector(0.0, 0.0, AxlesDown), BrakesLoudness);
	}
	if (Until > IronveilDropClock::RollsFrom && From < IronveilDropClock::Stands)
	{
		PlayWheels(From, Until);
	}
}

void AIronveilDropPlane::PlayWheels(double From, double Until)
{
	const FIronveilAirPose Now = Site.AircraftAt(Until);
	const double Before = IronveilDeparture::HallX + Site.AircraftAt(From).Rolled;
	const double After = IronveilDeparture::HallX + Now.Rolled;
	const float Hurry = static_cast<float>(FMath::Clamp(Now.Speed / RollsAt, 0.0, 1.0));
	const float Pitch = FMath::Lerp(WheelPitch.X, WheelPitch.Y, Hurry) * FMath::FRandRange(0.97f, 1.03f);
	for (const double Axle : Axles)
	{
		const FVector Place(Axle, 0.0, AxlesDown);
		for (const double Rail : Rails)
		{
			if (Before + Axle < Rail && Rail <= After + Axle)
			{
				PlayOnce(WheelOnRail, Place, RailLoudness * FMath::Sqrt(Hurry), Pitch);
			}
		}
		if (FMath::FloorToInt((Before + Axle) / SlabLong) != FMath::FloorToInt((After + Axle) / SlabLong))
		{
			PlayOnce(WheelOnJoint, Place, JointLoudness * Hurry, Pitch);
		}
	}
}

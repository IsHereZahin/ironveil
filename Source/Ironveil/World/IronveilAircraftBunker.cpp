#include "World/IronveilAircraftBunker.h"

#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IronveilCollision.h"
#include "Engine/CollisionProfile.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameModes/IronveilGameState.h"
#include "Sound/SoundBase.h"

#define LOCTEXT_NAMESPACE "IronveilAircraftBunker"

namespace
{
	using namespace IronveilDropClock;
	using namespace IronveilBunkerGate;

	/** A site names the bunker by its place, sent in whole cm. */
	constexpr double SamePlaceWithin = 100.0;

	/** The gate's bones, the right half first. The inner leaves meet in the middle and run before the outer ones, all of them into the hill's sides. */
	const FName InnerLeaves[] = { TEXT("LeafRightInner"), TEXT("LeafLeftInner") };
	const FName OuterLeaves[] = { TEXT("LeafRightOuter"), TEXT("LeafLeftOuter") };
	/** One in each outer leaf, on hinges at its side away from the middle; they open into the hall, by so much (degrees). */
	const FName SmallDoors[] = { TEXT("WicketRight"), TEXT("WicketLeft") };
	constexpr double SmallDoorsTurn = 105.0;
	constexpr double SmallDoorsOver = 1.2;

	/** The jolt (the inner leaves: cm), and then they part: heavy, so long to gather speed and to come to rest. */
	constexpr double JoltOver = 0.08;
	constexpr double JoltBy = 5.0;
	constexpr double PartsFrom = GateOpens + 0.9;
	constexpr double LeavesTake = GateOpen - PartsFrom;
	constexpr double LeavesGather = 1.2;
	constexpr double LeavesSettle = 1.5;
	static_assert(GateShutAgain - GateShutsAgain == LeavesTake || GateShutAgain - GateShutsAgain > LeavesTake - 0.01);

	/** The hall's lamps come on while the leaves part. */
	constexpr double HallLampsFrom = GateOpens + 1.6;
	constexpr double HallLampsOver = 4.0;
	/** The red lamps begin to turn with the horn, before anything moves, and go out as the aircraft stands. */
	constexpr double WarnsFrom = GateOpens - 1.0;
	constexpr double WarnsUntil = Stands;
	constexpr double WarnsFadeOver = 0.4;
	constexpr double WarningTurnSeconds = 1.3;

	/** Everything is over and at rest. */
	constexpr double AtRest = GateShutAgain + SmallDoorsOver;

	/** The shut gate (cm): its steel from back to front, half its width and its height; the ways through its small doors, from and to on both sides, and their height. */
	const FVector2D GateSteel(-330.0, -240.0);
	constexpr double GateHalf = 1760.0;
	constexpr double GateHigh = 1060.0;
	const FVector2D DoorWay(1230.0, 1370.0);
	constexpr double DoorHigh = 235.0;

	/** The ring round the waiting: so thick and so high, that no jump goes over it. */
	constexpr double RingThick = 100.0;
	constexpr double RingHigh = 800.0;
	constexpr double RingDeep = 100.0;

	/** As between a railing's posts: shots, sight lines and the camera pass. */
	void StopOnlyPlayers(UPrimitiveComponent& Part)
	{
		Part.SetCollisionProfileName(TEXT("InvisibleWall"));
		Part.SetCollisionResponseToChannel(IronveilCollision::Weapon, ECR_Ignore);
		Part.SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Part.SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	}

	double Smooth(double From, double Over, double At) { return FMath::SmoothStep(From, From + Over, At); }

	/** Where the horn hangs on the wall, and the middle of the gate's steel; how loud each is beside the engines and everybody's boots. */
	const FVector HornPlace(130.0, 1780.0, 510.0);
	const FVector GateMiddle(-285.0, 0.0, 300.0);
	constexpr float HornLoudness = 0.75f;
	constexpr float GateLoudness = 1.f;

	/** A heavy thing on rails: gathers speed, runs, comes to rest. 0 to 1 over its whole time. */
	double Slide(double Since)
	{
		const double At = FMath::Clamp(Since, 0.0, LeavesTake);
		const double Pace = 1.0 / (LeavesTake - 0.5 * (LeavesGather + LeavesSettle));
		if (At < LeavesGather)
		{
			return Pace * At * At / (2.0 * LeavesGather);
		}
		const double Left = LeavesTake - At;
		return Left < LeavesSettle ? 1.0 - Pace * Left * Left / (2.0 * LeavesSettle) : Pace * (At - 0.5 * LeavesGather);
	}
}

double IronveilBunkerGate::GetShare(double Seconds)
{
	const double Jolt = JoltBy / InnerGoes * FMath::Clamp((Seconds - JoltAt) / JoltOver, 0.0, 1.0);
	const double Opened = FMath::Max(Slide(Seconds - PartsFrom), Jolt);
	return Opened * (1.0 - Slide(Seconds - GateShutsAgain));
}

AIronveilAircraftBunker::AIronveilAircraftBunker()
	: PlaceName(LOCTEXT("Bunker", "Aircraft Bunker"))
{
	// Only while a start moves it.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetMobility(EComponentMobility::Static);
	SetRootComponent(Body);
	Strip = AddPart(TEXT("Strip"));
	Lamps = AddPart(TEXT("Lamps"));
	Lamps->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Lamps->CastShadow = false;

	Barrier = AddPart(TEXT("Barrier"));
	for (UStaticMeshComponent* Ground : { Body.Get(), Strip.Get(), Barrier.Get() })
	{
		// A mesh is of the dynamic kind unless told: the dead, their crates and the dust fell through the hill to the land under it.
		Ground->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	}
	Rails = AddPart(TEXT("Rails"));
	StopOnlyPlayers(*Rails);
	Rails->SetHiddenInGame(true);
	Rails->SetVisibility(false);
	Rails->CastShadow = false;

	Gate = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("Gate"));
	Gate->SetupAttachment(Body);
	Gate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Gate->SetGenerateOverlapEvents(false);
	Gate->SetCanEverAffectNavigation(false);
	Gate->CastShadow = true;

	const auto Across = [](double From, double To, double Bottom) { return FBox(FVector(GateSteel.X, From, Bottom), FVector(GateSteel.Y, To, GateHigh)); };
	const FName Solid = UCollisionProfile::BlockAll_ProfileName;
	GateWalls = {
		AddWall(TEXT("GateMiddle"), Across(-DoorWay.X, DoorWay.X, 0.0), Solid),
		AddWall(TEXT("GateRight"), Across(DoorWay.Y, GateHalf, 0.0), Solid),
		AddWall(TEXT("GateLeft"), Across(-GateHalf, -DoorWay.Y, 0.0), Solid),
		AddWall(TEXT("GateOverDoorRight"), Across(DoorWay.X, DoorWay.Y, DoorHigh), Solid),
		AddWall(TEXT("GateOverDoorLeft"), Across(-DoorWay.Y, -DoorWay.X, DoorHigh), Solid) };

	const FBox2D& Ring = IronveilDeparture::WaitingBox;
	const auto Side = [](const FVector2D& Min, const FVector2D& Max) { return FBox(FVector(Min, -RingDeep), FVector(Max, RingHigh)); };
	const FName Unseen = UCollisionProfile::NoCollision_ProfileName;
	WaitingWalls = {
		AddWall(TEXT("RingNear"), Side(FVector2D(Ring.Min.X - RingThick, Ring.Min.Y - RingThick), FVector2D(Ring.Min.X, Ring.Max.Y + RingThick)), Unseen),
		AddWall(TEXT("RingFar"), Side(FVector2D(Ring.Max.X, Ring.Min.Y - RingThick), FVector2D(Ring.Max.X + RingThick, Ring.Max.Y + RingThick)), Unseen),
		AddWall(TEXT("RingIn"), Side(FVector2D(Ring.Min.X, Ring.Min.Y - RingThick), FVector2D(Ring.Max.X, Ring.Min.Y)), Unseen),
		AddWall(TEXT("RingOut"), Side(FVector2D(Ring.Min.X, Ring.Max.Y), FVector2D(Ring.Max.X, Ring.Max.Y + RingThick)), Unseen) };
	for (UBoxComponent* Wall : WaitingWalls)
	{
		StopOnlyPlayers(*Wall);
		Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Wall->SetCanEverAffectNavigation(false);
	}

	HornSound = AddVoice(TEXT("HornSound"), HornPlace, HornLoudness);
	GateSound = AddVoice(TEXT("GateSound"), GateMiddle, GateLoudness);
}

UStaticMeshComponent* AIronveilAircraftBunker::AddPart(const TCHAR* Name)
{
	UStaticMeshComponent* const Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	Part->SetMobility(EComponentMobility::Static);
	Part->SetupAttachment(Body);
	return Part;
}

UBoxComponent* AIronveilAircraftBunker::AddWall(const TCHAR* Name, const FBox& Box, FName Profile)
{
	UBoxComponent* const Wall = CreateDefaultSubobject<UBoxComponent>(Name);
	Wall->SetMobility(EComponentMobility::Static);
	Wall->SetupAttachment(Body);
	Wall->SetRelativeLocation(Box.GetCenter());
	Wall->SetBoxExtent(Box.GetExtent(), /*bUpdateOverlaps*/ false);
	Wall->SetCollisionProfileName(Profile);
	Wall->SetGenerateOverlapEvents(false);
	return Wall;
}

UAudioComponent* AIronveilAircraftBunker::AddVoice(const TCHAR* Name, const FVector& Place, float Loudness)
{
	UAudioComponent* const Voice = CreateDefaultSubobject<UAudioComponent>(Name);
	Voice->SetupAttachment(Body);
	Voice->SetRelativeLocation(Place);
	Voice->bAutoActivate = false;
	Voice->VolumeMultiplier = Loudness;
	return Voice;
}

const AIronveilAircraftBunker* AIronveilAircraftBunker::Choose(const UWorld& World)
{
	TArray<const AIronveilAircraftBunker*, TInlineAllocator<4>> Found;
	for (TActorIterator<AIronveilAircraftBunker> It(&World); It; ++It)
	{
		Found.Add(*It);
	}
	return Found.IsEmpty() ? nullptr : Found[FMath::RandHelper(Found.Num())];
}

AIronveilAircraftBunker* AIronveilAircraftBunker::FindAt(const UWorld& World, const FIronveilDepartureSite& Site)
{
	for (TActorIterator<AIronveilAircraftBunker> It(&World); It; ++It)
	{
		if (FVector::DistSquared(It->GetActorLocation(), Site.Place) < FMath::Square(SamePlaceWithin))
		{
			return *It;
		}
	}
	return nullptr;
}

FIronveilDepartureSite AIronveilAircraftBunker::GetSite() const
{
	FIronveilDepartureSite Site;
	Site.Place = GetActorLocation();
	Site.Yaw = static_cast<float>(GetActorRotation().Yaw);
	Site.Rise = StripRise;
	return Site;
}

void AIronveilAircraftBunker::BeginPlay()
{
	Super::BeginPlay();
	if (!Departure.bPlanned)
	{
		Stand(AtRest);
	}
}

void AIronveilAircraftBunker::Follow(const FIronveilDeparture& InDeparture)
{
	Departure = InDeparture;
	SetActorTickEnabled(Departure.bPlanned);
	if (!Departure.bPlanned)
	{
		Stand(AtRest);
	}
	else if (!HornSound->GetSound() && GetNetMode() != NM_DedicatedServer)
	{
		HornSound->SetSound(IronveilOpeningSounds::Horn.Load());
		GateSound->SetSound(IronveilOpeningSounds::Gate.Load());
	}
}

void AIronveilAircraftBunker::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const AIronveilGameState* const State = GetWorld()->GetGameState<AIronveilGameState>();
	if (!State)
	{
		return;
	}
	// Before the players stand there it waits as it will then.
	const double Seconds = Departure.IsSet() ? Departure.GetSeconds(State->GetServerWorldTimeSeconds()) : 0.0;
	Stand(Seconds);
	if (Seconds >= AtRest)
	{
		Departure = FIronveilDeparture();
		SetActorTickEnabled(false);
		// Both are long over, and would be kept for as long as the bunker stands.
		HornSound->SetSound(nullptr);
		GateSound->SetSound(nullptr);
	}
}

void AIronveilAircraftBunker::Stand(double Seconds)
{
	const double Share = GetShare(Seconds);
	const ECollisionEnabled::Type Shut = Seconds < GateOpens || Seconds >= GateShutAgain ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision;
	const ECollisionEnabled::Type Waiting = Seconds < Ends ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision;
	for (UBoxComponent* Wall : GateWalls)
	{
		Wall->SetCollisionEnabled(Shut);
	}
	for (UBoxComponent* Wall : WaitingWalls)
	{
		Wall->SetCollisionEnabled(Waiting);
	}
	// Up under the cloud, when the aircraft has long gone over it.
	const bool bClosed = Seconds >= GateShutsAgain;
	Barrier->SetCollisionEnabled(bClosed ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	Barrier->SetVisibility(bClosed);
	MoveGate(Share, Smooth(GateShutAgain, SmallDoorsOver, Seconds));
	HornVoice.Follow(*HornSound, IronveilOpeningSounds::Horn, Seconds);
	GateVoice.Follow(*GateSound, IronveilOpeningSounds::Gate, Seconds);

	const float Hall = static_cast<float>(Smooth(HallLampsFrom, HallLampsOver, Seconds));
	const double Opening = Smooth(WarnsFrom, WarnsFadeOver, Seconds) * (1.0 - Smooth(WarnsUntil, WarnsFadeOver, Seconds));
	const double Shutting = Smooth(GateShutsAgain, WarnsFadeOver, Seconds) * (1.0 - Smooth(GateShutAgain, WarnsFadeOver, Seconds));
	for (UPrimitiveComponent* Part : { static_cast<UPrimitiveComponent*>(Body), static_cast<UPrimitiveComponent*>(Gate) })
	{
		Part->SetCustomPrimitiveDataFloat(IronveilBunkerData::HallLamps, Hall);
		Part->SetCustomPrimitiveDataFloat(IronveilBunkerData::GateOpen, static_cast<float>(Share));
	}
	Lamps->SetCustomPrimitiveDataFloat(IronveilBunkerData::HallLamps, Hall);
	Lamps->SetCustomPrimitiveDataFloat(IronveilBunkerData::WarningLamps, static_cast<float>(Opening + Shutting));
	Lamps->SetCustomPrimitiveDataFloat(IronveilBunkerData::WarningTurn, static_cast<float>(FMath::Frac(FMath::Max(Seconds, 0.0) / WarningTurnSeconds)));
}

void AIronveilAircraftBunker::MoveGate(double Share, double DoorsOpen)
{
	const USkinnedAsset* const Mesh = Gate->GetSkinnedAsset();
	if (!Mesh)
	{
		return;
	}
	const FReferenceSkeleton& Bones = Mesh->GetRefSkeleton();
	const auto Put = [this, &Bones](FName Bone, const FVector& Moved, double Turned)
	{
		if (const int32 Index = Bones.FindBoneIndex(Bone); Gate->BoneSpaceTransforms.IsValidIndex(Index))
		{
			// Each lies along the bunker's axes, straight under the root.
			Gate->BoneSpaceTransforms[Index] = FTransform(FRotator(0.0, Turned, 0.0), Bones.GetRefBonePose()[Index].GetTranslation() + Moved);
		}
	};
	for (int32 Half = 0; Half < 2; ++Half)
	{
		const double Side = Half == 0 ? 1.0 : -1.0;
		const FVector OuterMoved(0.0, Side * OuterGoes * Share, 0.0);
		Put(InnerLeaves[Half], FVector(0.0, Side * InnerGoes * Share, 0.0), 0.0);
		Put(OuterLeaves[Half], OuterMoved, 0.0);
		Put(SmallDoors[Half], OuterMoved, -Side * SmallDoorsTurn * DoorsOpen);
	}
	Gate->RefreshBoneTransforms();
}

#undef LOCTEXT_NAMESPACE

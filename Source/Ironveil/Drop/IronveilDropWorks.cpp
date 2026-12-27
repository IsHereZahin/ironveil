#include "Drop/IronveilDropWorks.h"

#include "Components/PoseableMeshComponent.h"
#include "Drop/IronveilDeparture.h"
#include "Engine/SkinnedAsset.h"
#include "ReferenceSkeleton.h"

namespace IronveilDropWorksDetail
{
	/** As Tools/DropWorks.py models them (cm): the wheels' radii, where they stand, half the way between the two wheels of a beam. */
	constexpr double MainWheel = 64.0;
	constexpr double NoseWheel = 42.0;
	constexpr double MainOut = 192.0;
	constexpr double BeamHalf = 72.0;
	constexpr double NoseWheelsAt = 812.0;
	/** The legs by number: left, right and this one. */
	constexpr int32 NoseIndex = IronveilDropWorks::LegCount - 1;

	/** The main legs rise straight into their wells, the nose leg swings forward, once the doors stand open (degrees, cm, shares of the gear's way). */
	constexpr double MainRises = 62.0;
	constexpr double NoseSwings = 90.0;
	constexpr double DoorsOpenBy = 0.35;
	constexpr double LegsMoveFrom = 0.25;
	constexpr double SomeShutFrom = 0.88;

	/** The flaps slide back and down before they are all the way turned. */
	constexpr double FlapBack = 62.0;
	constexpr double FlapDown = 14.0;
	constexpr double FlapTurn = 38.0;
	constexpr double FlapSlidBy = 0.6;

	/** Where a ram holds the ramp: along it from its hinge, and over its top. */
	constexpr double RamAlong = 188.0;
	constexpr double RamOver = 7.0;

	/** A leg gives way this far under a push, and hangs this much lower with no weight on it. */
	constexpr double LegGives = 14.0;
	constexpr double LegHangs = 9.0;

	const FName MainLegs[] = { TEXT("MainLeft"), TEXT("MainRight") };
	const FName FrontWheels[] = { TEXT("WheelLF"), TEXT("WheelRF") };
	const FName RearWheels[] = { TEXT("WheelLR"), TEXT("WheelRR") };
	const FName NoseWheels = TEXT("NoseWheels");
	const FName NoseFork = TEXT("NoseFork");
	const FName NoseLeg = TEXT("NoseLeg");
	const FName Wells = TEXT("Wells");
	const FName FlapBones[] = { TEXT("FlapIn"), TEXT("FlapMiddle"), TEXT("FlapOut") };
	const FName PropellerBones[IronveilDropPropellers] = { TEXT("Propeller1"), TEXT("Propeller2"), TEXT("Propeller3"), TEXT("Propeller4") };
	const FName RamBody = TEXT("RamBody");
	const FName RamRod = TEXT("RamRod");

	/**
	 * How far each door is rolled open: to the right, below 0 to the left (degrees). The outer ones lie up against the
	 * fairings and those beside the nose leg under the belly, so that none hides a wheel; the pair before the nose leg shuts
	 * again behind it.
	 */
	struct FDoor
	{
		FName Bone;
		double Opens;
		bool bShutsAgain = false;
	};
	const FDoor Doors[] = { { TEXT("DoorRIn"), 86.0 }, { TEXT("DoorLIn"), -86.0 }, { TEXT("DoorROut"), -200.0 }, { TEXT("DoorLOut"), 200.0 }, { TEXT("DoorNR"), -176.0 }, { TEXT("DoorNL"), 176.0 },
		{ TEXT("DoorNRFront"), -100.0, true }, { TEXT("DoorNLFront"), 100.0, true } };

	double Smooth(double Share) { return FMath::SmoothStep(0.0, 1.0, Share); }
	FRotator Pitched(double Degrees) { return FRotator(Degrees, 0.0, 0.0); }
	FRotator Rolled(double Degrees) { return FRotator(0.0, 0.0, Degrees); }

	/** The mesh's bones: where each stands in the model, and where it is put now. */
	class FBones
	{
	public:
		explicit FBones(UPoseableMeshComponent& InMesh) : Mesh(InMesh), Rest(InMesh.GetSkinnedAsset()->GetRefSkeleton()) {}

		FVector At(FName Bone) const
		{
			const int32 Index = Rest.FindBoneIndex(Bone);
			return Index != INDEX_NONE ? Rest.GetRefBonePose()[Index].GetTranslation() : FVector::ZeroVector;
		}

		void Put(FName Bone, const FVector& Place, const FRotator& Turn = FRotator::ZeroRotator, double Size = 1.0)
		{
			const int32 Index = Rest.FindBoneIndex(Bone);
			if (Mesh.BoneSpaceTransforms.IsValidIndex(Index))
			{
				Mesh.BoneSpaceTransforms[Index] = FTransform(Turn, Place, FVector(Size));
			}
		}

	private:
		UPoseableMeshComponent& Mesh;
		const FReferenceSkeleton& Rest;
	};

	/** The legs, the wheels on them and their doors. Folded away they are not drawn at all. */
	void PutGear(FBones& Bones, const FIronveilDropWorksPose& Pose)
	{
		const double Shown = Pose.Gear > 0.f ? 1.0 : 0.0;
		const double Down = Smooth((Pose.Gear - LegsMoveFrom) / (1.0 - LegsMoveFrom));
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FRotator Lean = Pitched(Pose.BeamLean[Side] * Down);
			const FVector Beam = Bones.At(MainLegs[Side]) + FVector(0.0, 0.0, (1.0 - Down) * MainRises + Pose.MainPushed[Side] * Down);
			const FRotator Turned = Pitched(-FMath::Fmod(FMath::RadiansToDegrees(Pose.Rolled / MainWheel), 360.0));
			Bones.Put(MainLegs[Side], Beam, Lean, Shown);
			Bones.Put(FrontWheels[Side], Beam + Lean.RotateVector(FVector(BeamHalf, 0.0, 0.0)), Turned, Shown);
			Bones.Put(RearWheels[Side], Beam - Lean.RotateVector(FVector(BeamHalf, 0.0, 0.0)), Turned, Shown);
		}

		const double Swung = NoseSwings * (1.0 - Down);
		const FVector Hip = Bones.At(NoseLeg);
		const FVector Axle = Hip + Pitched(Swung).RotateVector(Bones.At(NoseFork) - Hip + FVector(0.0, 0.0, Pose.NosePushed * Down));
		Bones.Put(NoseLeg, Hip, Pitched(Swung), Shown);
		Bones.Put(NoseFork, Axle, Pitched(Swung), Shown);
		Bones.Put(NoseWheels, Axle, Pitched(Swung - FMath::Fmod(FMath::RadiansToDegrees(Pose.Rolled / NoseWheel), 360.0)), Shown);

		const double Open = Smooth(Pose.Gear / DoorsOpenBy);
		const double ShutAgain = Smooth((Pose.Gear - SomeShutFrom) / (1.0 - SomeShutFrom));
		for (const FDoor& Door : Doors)
		{
			Bones.Put(Door.Bone, Bones.At(Door.Bone), Rolled(Door.Opens * Open * (Door.bShutsAgain ? 1.0 - ShutAgain : 1.0)), Shown);
		}
		Bones.Put(Wells, FVector::ZeroVector, FRotator::ZeroRotator, Shown);
	}

	/** Both rams hang in the hold and hold the ramp's eyes: each half of them looks at the other. */
	void PutRams(FBones& Bones, double Ramp)
	{
		const double Fall = FMath::DegreesToRadians(Ramp);
		const FVector Top = Bones.At(RamBody);
		const FVector Foot(IronveilDeparture::RampHinge - RamAlong * FMath::Cos(Fall) - RamOver * FMath::Sin(Fall), 0.0, IronveilDeparture::FloorHeight - RamAlong * FMath::Sin(Fall) + RamOver * FMath::Cos(Fall));
		auto Slope = [](const FVector& Way) { return FMath::RadiansToDegrees(FMath::Atan2(Way.Z, -Way.X)); };
		const FRotator Turn = Pitched(Slope(Bones.At(RamRod) - Top) - Slope(Foot - Top));
		Bones.Put(RamBody, Top, Turn);
		Bones.Put(RamRod, Foot, Turn);
	}

	/** The wheels of a leg as the aircraft stands on level ground: their radius, and the middle of their axle in its own space. */
	struct FLeg
	{
		double Radius;
		FVector Axle;
	};

	FLeg GetLeg(int32 Leg)
	{
		const double Radius = Leg == NoseIndex ? NoseWheel : MainWheel;
		const double Height = Radius - IronveilDeparture::StandsAt;
		return { Radius, Leg == NoseIndex ? FVector(NoseWheelsAt, 0.0, Height) : FVector(0.0, Leg == 0 ? -MainOut : MainOut, Height) };
	}

	/** How a leg meets its ground. */
	struct FMeeting
	{
		/** How far its wheels must go up along it to stand there, below 0 down (cm). */
		double Push;
		/** How the ground lies against the body: up in front above 0 (degrees). */
		double Lean;
	};

	FMeeting Meet(const FTransform& Place, int32 Leg, const FIronveilDropGround& Ground)
	{
		const FLeg Wheels = GetLeg(Leg);
		const FVector Heading = Place.GetUnitAxis(EAxis::X).GetSafeNormal2D();
		const FVector Up = FVector(Heading.X * -Ground.Slope, Heading.Y * -Ground.Slope, 1.0).GetSafeNormal();
		const FVector UpInAircraft = Place.InverseTransformVectorNoScale(Up);
		// Over a slope a wheel stands nearer to the ground than the height straight under its axle says.
		const double Clear = (Place.TransformPositionNoScale(Wheels.Axle).Z - Ground.Height) * Up.Z;
		return { (Wheels.Radius - Clear) / FMath::Max(UpInAircraft.Z, 0.5), -FMath::RadiansToDegrees(FMath::Atan2(UpInAircraft.X, UpInAircraft.Z)) };
	}
}

FVector IronveilDropWorks::LegAt(const FTransform& Place, int32 Leg)
{
	return Place.TransformPositionNoScale(IronveilDropWorksDetail::GetLeg(Leg).Axle);
}

void IronveilDropWorks::StandOn(const FTransform& Place, TConstArrayView<FIronveilDropGround> Ground, FIronveilDropWorksPose& Pose)
{
	using namespace IronveilDropWorksDetail;

	check(Ground.Num() == LegCount);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FMeeting Main = Meet(Place, Side, Ground[Side]);
		Pose.MainPushed[Side] = FMath::Clamp(Main.Push, -LegHangs, LegGives);
		// In the air the beam lies along the body; from its lower wheel's touch on the ground swings it along the ground.
		const double Free = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp((-LegHangs - Main.Push) / BeamHalf, 0.0, 1.0)));
		Pose.BeamLean[Side] = FMath::Sign(Main.Lean) * FMath::Max(FMath::Abs(Main.Lean) - Free, 0.0);
	}
	Pose.NosePushed = FMath::Clamp(Meet(Place, NoseIndex, Ground[NoseIndex]).Push, -LegHangs, LegGives);
}

void IronveilDropWorks::Apply(UPoseableMeshComponent& Mesh, const FIronveilDropWorksPose& Pose, int32 Level)
{
	using namespace IronveilDropWorksDetail;

	if (!Mesh.GetSkinnedAsset())
	{
		return;
	}
	FBones Bones(Mesh);
	PutRams(Bones, Pose.Ramp);
	if (Level < RamsOnly)
	{
		PutGear(Bones, Pose);
		const FVector Slid = FVector(-FlapBack, 0.0, -FlapDown) * Smooth(Pose.Flaps / FlapSlidBy);
		for (const FName& Flap : FlapBones)
		{
			Bones.Put(Flap, Bones.At(Flap) + Slid, Pitched(FlapTurn * Pose.Flaps));
		}
		const double Seen = Pose.bBlades ? 1.0 : 0.0;
		for (int32 Index = 0; Index < IronveilDropPropellers; ++Index)
		{
			Bones.Put(PropellerBones[Index], Bones.At(PropellerBones[Index]), Rolled(Pose.Blades[Index]), Seen);
		}
	}
	Mesh.SetForcedLOD(Level + 1);
	Mesh.UpdateLODStatus();
	Mesh.RefreshBoneTransforms();
}

#include "IronveilHitPlacesContent.h"

#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Characters/IronveilHitPlaces.h"
#include "Engine/SkeletalMesh.h"
#include "IronveilEditorAssets.h"
#include "IronveilPoseCraft.h"
#include "Misc/PackageName.h"
#include "SkeletalMeshAttributes.h"

namespace IronveilHitPlacesContentDetail
{
	using namespace IronveilPoseCraft;
	using IronveilHitPlacesContent::FStyle;

	const FName Hips(TEXT("pelvis"));
	const FName Neck(TEXT("neck_01"));
	const FName Head(TEXT("head"));
	/** What a raised weapon and the look turn, from the hips to the head. */
	const FName Back[] = { TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05"), Neck, TEXT("neck_02"), Head };
	constexpr int32 BackCount = UE_ARRAY_COUNT(Back);

	/** How often a stride is looked at, and a clip that begins and ends (a second). */
	constexpr int32 SamplesAStride = 24;
	constexpr float SamplesASecond = 60.f;
	/** The look is written down every so many degrees. */
	constexpr float LookStep = 15.f;
	/** A head that goes further than this round the middle of its stride (cm) is not where shots at it are taken to hit. */
	constexpr float MostRound = 5.f;
	/** Half the drawn head's length, width and depth are between these (cm), or something else was measured. */
	const FVector2f HeadHalf(6.f, 15.f);

	FVector3f InBody(const FVector& InClip)
	{
		// A clip has the body's left along X and its front along Y.
		return FVector3f(static_cast<float>(InClip.Y), static_cast<float>(-InClip.X), static_cast<float>(InClip.Z));
	}

	/** One hold style's clips put together, and what was measured of them. */
	class FMeasure
	{
	public:
		FMeasure(const FReferenceSkeleton& InBones, const FStyle& InStyle, const FVector& InSkull, int32 InDepth) : Bones(InBones), Style(InStyle), Skull(InSkull), Depth(InDepth) {}

		bool Take(FIronveilHitStyle& Out);

	private:
		using FTurns = TStaticArray<FQuat, BackCount>;

		static FTurns GetTurns(const FPose& Pose)
		{
			FTurns Turns;
			for (int32 Index = 0; Index < BackCount; ++Index)
			{
				Turns[Index] = Pose.Transform(Back[Index]).GetRotation();
			}
			return Turns;
		}

		static void SetTurns(FPose& Pose, const FTurns& Turns)
		{
			for (int32 Index = 0; Index < BackCount; ++Index)
			{
				Pose.Orient(Back[Index], Turns[Index]);
			}
		}

		/** The clip's own keys: one that is laid over others answers with what it adds once it is compressed. */
		FPose Read(const UAnimSequence& Clip, double Time) const
		{
			TArray<FTransform> Local = Bones.GetRefBonePose();
			for (int32 Index = 0; Index < Local.Num(); ++Index)
			{
				Clip.GetBoneTransform(Local[Index], FSkeletonPoseBoneIndex(Index), FAnimExtractContext(Time), /*bUseRawData*/ true);
			}
			FPose Pose(Bones);
			Pose.TakeFrom(Local);
			return Pose;
		}

		/** The weapon held up over the clip's legs, as the graph's layered blend turns the back: in the body's space, more of it with every bone. */
		void HoldUp(FPose& Pose, const FTurns& Held) const
		{
			FTurns Turns = GetTurns(Pose);
			for (int32 Index = 0; Index < BackCount; ++Index)
			{
				Turns[Index] = FQuat::Slerp(Turns[Index], Held[Index], FMath::Min(static_cast<float>(Index + 1) / static_cast<float>(Depth), 1.f));
			}
			SetTurns(Pose, Turns);
		}

		FVector3f GetSkull(const FPose& Pose) const { return InBody(Pose.Transform(Head).TransformPosition(Skull)); }

		/** The middle of where the head goes in one round of Clip, its weapon held up as Held has it. */
		FVector3f GetStride(const UAnimSequence& Clip, const FTurns* Held);

		/** Still is what the body holds keeping still, null for the clip in the blend itself. */
		bool TakeMoves(const UBlendSpace* Moves, const UAnimSequence* Aim, bool bLooks, FIronveilHitMoves& Out);
		bool TakeRun(FIronveilHitStyle& Out);
		bool TakePath(const UAnimSequence* Clip, bool bHeldUp, bool bTrunk, FIronveilHitPath& Out) const;
		/** Which foot a leap goes off is not known where nothing is drawn: between the two clips. */
		bool TakeBetween(const UAnimSequence* Right, const UAnimSequence* Left, FIronveilHitPath& Out) const;
		/** Every LookStep degrees: how the look turns the back from level, in the body's space. */
		TArray<FTurns> GetLooks() const;

		const FReferenceSkeleton& Bones;
		const FStyle& Style;
		FVector Skull;
		int32 Depth;
		float Furthest = 0.f;
	};

	FVector3f FMeasure::GetStride(const UAnimSequence& Clip, const FTurns* Held)
	{
		TArray<FVector3f> Places;
		FBox3f Bounds(ForceInit);
		for (int32 Index = 0; Index < SamplesAStride; ++Index)
		{
			FPose Pose = Read(Clip, Clip.GetPlayLength() * Index / SamplesAStride);
			if (Held)
			{
				HoldUp(Pose, *Held);
			}
			Places.Add(GetSkull(Pose));
			Bounds += Places.Last();
		}
		float Round = 0.f;
		for (const FVector3f& Place : Places)
		{
			Round = FMath::Max(Round, FVector3f::Dist(Place, Bounds.GetCenter()));
		}
		Furthest = FMath::Max(Furthest, Round);
		if (Round > MostRound)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("HitPlaces|%s|the head goes %.1f cm round the middle of its stride (%.1f ahead and back, %.1f aside, %.1f up and down)."), *Clip.GetName(), Round,
				Bounds.GetExtent().X, Bounds.GetExtent().Y, Bounds.GetExtent().Z);
		}
		return Bounds.GetCenter();
	}

	TArray<FMeasure::FTurns> FMeasure::GetLooks() const
	{
		TArray<TPair<float, FTurns>> Known;
		const FTurns Level = GetTurns(Read(*Style.Aim, 0.0));
		for (const FBlendSample& Sample : Style.Look->GetBlendSamples())
		{
			if (Sample.Animation)
			{
				FTurns Turns = GetTurns(Read(*Sample.Animation, 0.0));
				for (int32 Index = 0; Index < BackCount; ++Index)
				{
					Turns[Index] = Turns[Index] * Level[Index].Inverse();
				}
				Known.Emplace(static_cast<float>(Sample.SampleValue.Y) * 90.f, Turns);
			}
		}
		Known.Sort([](const TPair<float, FTurns>& A, const TPair<float, FTurns>& B) { return A.Key < B.Key; });
		TArray<FTurns> Looks;
		for (float Pitch = -90.f; Known.Num() > 1 && Pitch <= 90.f; Pitch += LookStep)
		{
			int32 Next = 1;
			while (Next < Known.Num() - 1 && Known[Next].Key < Pitch)
			{
				++Next;
			}
			const TPair<float, FTurns>& From = Known[Next - 1];
			const TPair<float, FTurns>& To = Known[Next];
			FTurns& Look = Looks.AddDefaulted_GetRef();
			for (int32 Index = 0; Index < BackCount; ++Index)
			{
				Look[Index] = FQuat::Slerp(From.Value[Index], To.Value[Index], FMath::Clamp((Pitch - From.Key) / (To.Key - From.Key), 0.f, 1.f));
			}
		}
		return Looks;
	}

	bool FMeasure::TakeMoves(const UBlendSpace* Moves, const UAnimSequence* Aim, bool bLooks, FIronveilHitMoves& Out)
	{
		if (!Moves)
		{
			return false;
		}
		TArray<FBlendSample> Samples = Moves->GetBlendSamples();
		Samples.StableSort([](const FBlendSample& A, const FBlendSample& B) { return A.SampleValue.Y < B.SampleValue.Y; });
		if (Samples.IsEmpty() || Samples.ContainsByPredicate([](const FBlendSample& Sample) { return !Sample.Animation; }))
		{
			return false;
		}
		// Keeping still is its slowest row, the same clip every way.
		const FTurns Held = Aim ? GetTurns(Read(*Aim, 0.0)) : FTurns();
		const FVector3f Still = GetStride(*Samples[0].Animation, Aim ? &Held : nullptr);
		Out.Look = { Still };
		if (Aim && bLooks)
		{
			Out.Look.Reset();
			for (const FTurns& Look : GetLooks())
			{
				FPose Pose = Read(*Samples[0].Animation, 0.0);
				HoldUp(Pose, Held);
				FTurns Turns = GetTurns(Pose);
				for (int32 Index = 0; Index < BackCount; ++Index)
				{
					Turns[Index] = Look[Index] * Turns[Index];
				}
				SetTurns(Pose, Turns);
				Out.Look.Add(GetSkull(Pose));
			}
		}
		int32 Ways = 0;
		for (const FBlendSample& Sample : Samples)
		{
			if (Sample.SampleValue.Y <= 0.0)
			{
				continue;
			}
			const float Speed = static_cast<float>(Sample.SampleValue.Y);
			if (Out.Speeds.IsEmpty() || Out.Speeds.Last() < Speed)
			{
				Out.Speeds.Add(Speed);
				Out.Ways.AddZeroed(FIronveilHitMoves::WayCount);
			}
			// Straight back is at both ends of the blend's axis.
			const int32 Way = (FMath::RoundToInt32(Sample.SampleValue.X * FIronveilHitMoves::WayCount / 360.0) + FIronveilHitMoves::WayCount) % FIronveilHitMoves::WayCount;
			Out.Ways[(Out.Speeds.Num() - 1) * FIronveilHitMoves::WayCount + Way] = GetStride(*Sample.Animation, Aim ? &Held : nullptr) - Still;
			Ways |= 1 << ((Out.Speeds.Num() - 1) * FIronveilHitMoves::WayCount + Way);
		}
		return !Out.Look.IsEmpty() && Ways == (1 << Out.Ways.Num()) - 1;
	}

	bool FMeasure::TakeRun(FIronveilHitStyle& Out)
	{
		TArray<FBlendSample> Samples = Style.Run.Run->GetBlendSamples();
		Samples.StableSort([](const FBlendSample& A, const FBlendSample& B) { return A.SampleValue.X < B.SampleValue.X; });
		for (const FBlendSample& Sample : Samples)
		{
			if (!Sample.Animation)
			{
				return false;
			}
			const FVector3f Place = GetStride(*Sample.Animation, nullptr);
			if (Sample.SampleValue.Y > 0.5)
			{
				Out.RunLow.Add(Place);
				continue;
			}
			Out.RunSpeeds.Add(static_cast<float>(Sample.SampleValue.X));
			Out.Run.Add(Place);
		}
		return !Out.Run.IsEmpty() && Out.Run.Num() == Out.RunLow.Num();
	}

	bool FMeasure::TakePath(const UAnimSequence* Clip, bool bHeldUp, bool bTrunk, FIronveilHitPath& Out) const
	{
		if (!Clip)
		{
			return false;
		}
		Out.Seconds = Clip->GetPlayLength();
		const int32 Steps = FMath::Max(FMath::RoundToInt32(Out.Seconds * SamplesASecond), 1);
		const FTurns Held = Style.Aim ? GetTurns(Read(*Style.Aim, 0.0)) : FTurns();
		for (int32 Index = 0; Index <= Steps; ++Index)
		{
			FPose Pose = Read(*Clip, Out.Seconds * Index / Steps);
			Out.Skull.Add(GetSkull(Pose));
			if (bTrunk)
			{
				Out.Neck.Add(InBody(Pose.Position(Neck)));
				Out.Hips.Add(InBody(Pose.Position(Hips)));
			}
			if (bHeldUp && Style.Aim)
			{
				HoldUp(Pose, Held);
				Out.HeldUp.Add(GetSkull(Pose));
			}
		}
		return true;
	}

	bool FMeasure::TakeBetween(const UAnimSequence* Right, const UAnimSequence* Left, FIronveilHitPath& Out) const
	{
		FIronveilHitPath Other;
		if (!TakePath(Right, true, false, Out) || !TakePath(Left, true, false, Other) || Other.Skull.Num() != Out.Skull.Num())
		{
			return false;
		}
		auto Halve = [](TArray<FVector3f>& Places, const TArray<FVector3f>& Others)
		{
			for (int32 Index = 0; Index < Places.Num() && Others.IsValidIndex(Index); ++Index)
			{
				Places[Index] = (Places[Index] + Others[Index]) * 0.5f;
			}
		};
		Halve(Out.Skull, Other.Skull);
		Halve(Out.HeldUp, Other.HeldUp);
		return true;
	}

	bool FMeasure::Take(FIronveilHitStyle& Out)
	{
		Out.Name = Style.Name;
		if (!Style.Run.IsWhole() || !Style.Fall.IsWhole() || !Style.Low.IsWhole() || (Style.Aim && (!Style.CrouchedAim || !Style.Look)))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("HitPlaces: a clip of %s is missing."), *Style.Name.ToString());
			return false;
		}
		bool bOk = TakeMoves(Style.Stand, Style.Aim, true, Out.Standing);
		bOk &= TakeMoves(Style.Crouch, Style.CrouchedAim, true, Out.Crouched);
		bOk &= TakeMoves(Style.Prone, nullptr, false, Out.Lying);
		bOk &= TakeMoves(Style.LowCrawl ? Style.LowCrawl : Style.Prone, nullptr, false, Out.CrawlingLow);
		Out.Ready = GetStride(*Style.Run.Ready, nullptr);
		bOk &= TakeRun(Out);
		bOk &= TakePath(Style.Run.Settle, true, false, Out.Settle);
		bOk &= TakePath(Style.Run.Air, true, false, Out.Air);
		bOk &= TakePath(Style.Fall.OnTheSpot, true, false, Out.Fall);
		bOk &= TakePath(Style.Low.Vault, false, true, Out.Vault);
		bOk &= TakePath(Style.Low.LieDown, false, true, Out.LieDown);
		bOk &= TakePath(Style.Low.GetUp, false, true, Out.GetUp);
		bOk &= TakeBetween(Style.Run.LeapRight, Style.Run.LeapLeft, Out.Leap);
		bOk &= TakeBetween(Style.Fall.Right, Style.Fall.Left, Out.LeapFall);
		if (!bOk)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("HitPlaces: the clips of %s could not all be measured."), *Style.Name.ToString());
			return false;
		}
		auto Say = [this](const TCHAR* Stance, const FVector3f& Place)
		{
			UE_LOG(LogIronveilContent, Display, TEXT("HitPlaces|%s|%s|%.1f ahead|%.1f right|%.1f up"), *Style.Name.ToString(), Stance, Place.X, Place.Y, Place.Z);
		};
		Say(TEXT("weapon up"), Out.Standing.Look[Out.Standing.Look.Num() / 2]);
		Say(TEXT("ready"), Out.Ready);
		Say(TEXT("fastest run"), Out.Run.Last());
		Say(TEXT("crouched"), Out.Crouched.Look[Out.Crouched.Look.Num() / 2]);
		Say(TEXT("lying"), Out.Lying.Look[0]);
		Say(TEXT("crawling low"), Out.CrawlingLow.Look[0]);
		UE_LOG(LogIronveilContent, Display, TEXT("HitPlaces|%s|at most %.1f cm round the middle of a stride"), *Style.Name.ToString(), Furthest);
		return true;
	}

	/** The middle of the drawn head in its bone's space: of all that goes mostly with it, hair and jaw too. */
	bool FindSkull(FVector& Out)
	{
		const USkeletalMesh* const Body = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Characters/Rigger/SKM_Rigger.SKM_Rigger"));
		const FMeshDescription* const Description = Body ? Body->GetMeshDescription(0) : nullptr;
		if (!Description)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("HitPlaces: no SKM_Rigger to measure the head of; run IronveilCharacter first."));
			return false;
		}
		const int32 HeadIndex = Body->GetRefSkeleton().FindBoneIndex(Head);
		const FTransform OnBody = FPose(Body->GetRefSkeleton()).Transform(Head);
		const FSkeletalMeshConstAttributes Attributes(*Description);
		const TVertexAttributesConstRef<FVector3f> Positions = Attributes.GetVertexPositions();
		const FSkinWeightsVertexAttributesConstRef Weights = Attributes.GetVertexSkinWeights();
		FBox Bounds(ForceInit);
		for (const FVertexID Vertex : Description->Vertices().GetElementIDs())
		{
			float Most = 0.f;
			int32 Bone = INDEX_NONE;
			for (const UE::AnimationCore::FBoneWeight Weight : Weights.Get(Vertex))
			{
				if (Weight.GetWeight() > Most)
				{
					Most = Weight.GetWeight();
					Bone = Weight.GetBoneIndex();
				}
			}
			if (Bone == HeadIndex)
			{
				Bounds += OnBody.InverseTransformPosition(FVector(Positions[Vertex]));
			}
		}
		const FVector Half = Bounds.IsValid ? Bounds.GetExtent() : FVector::ZeroVector;
		if (Half.GetMin() < HeadHalf.X || Half.GetMax() > HeadHalf.Y)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("HitPlaces: the drawn head came out %s cm to a side, which is no head."), *Half.ToCompactString());
			return false;
		}
		Out = Bounds.GetCenter();
		UE_LOG(LogIronveilContent, Display, TEXT("HitPlaces|the skull's middle on its bone|%s|half its size|%s"), *Out.ToCompactString(), *Half.ToCompactString());
		return true;
	}
}

bool IronveilHitPlacesContent::Build(const USkeleton& Skeleton, TConstArrayView<FStyle> Styles, int32 UpperBodyDepth)
{
	using namespace IronveilHitPlacesContentDetail;

	FVector Skull;
	if (!FindSkull(Skull))
	{
		return false;
	}
	const FString Name = FPackageName::GetShortName(UIronveilHitPlaces::PackageName);
	UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(UIronveilHitPlaces::PackageName, FPackageName::GetAssetPackageExtension());
	if (!Package)
	{
		return false;
	}
	UIronveilHitPlaces* const Places = NewObject<UIronveilHitPlaces>(Package, *Name, RF_Public | RF_Standalone);
	Places->SkullOnHead = FVector3f(Skull);
	const FReferenceSkeleton Bones = GetOwnBones(Skeleton);
	for (const FStyle& Style : Styles)
	{
		if (!FMeasure(Bones, Style, Skull, UpperBodyDepth).Take(Places->Styles.AddDefaulted_GetRef()))
		{
			return false;
		}
	}
	return IronveilEditorAssets::SaveAsset(Places);
}

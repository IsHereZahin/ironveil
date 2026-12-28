#include "IronveilContentCommandlet.h"

#include "AnimGraphNode_BlendListByBool.h"
#include "AnimGraphNode_BlendListByInt.h"
#include "AnimGraphNode_BlendSpaceEvaluator.h"
#include "AnimGraphNode_BlendSpacePlayer.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_ModifyBone.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_RotationOffsetBlendSpace.h"
#include "AnimGraphNode_SaveCachedPose.h"
#include "AnimGraphNode_SequenceEvaluator.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_Slot.h"
#include "AnimGraphNode_TwoBoneIK.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "BoneControllers/AnimNode_ModifyBone.h"
#include "BoneControllers/AnimNode_TwoBoneIK.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Animation/Skeleton.h"
#include "Characters/IronveilAnimInstance.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Factories/AnimBlueprintFactory.h"
#include "HAL/FileManager.h"
#include "IronveilAimAnimations.h"
#include "IronveilHitPlacesContent.h"
#include "IronveilDeathAnimations.h"
#include "IronveilDropSoundsContent.h"
#include "IronveilEditorAssets.h"
#include "IronveilFallAnimations.h"
#include "IronveilFireAnimations.h"
#include "IronveilLobbyAnimations.h"
#include "IronveilPoseCraft.h"
#include "IronveilProceduralAnimations.h"
#include "IronveilReloadAnimations.h"
#include "IronveilStanceAnimations.h"
#include "IronveilRunAnimations.h"
#include "IronveilWeaponEffectsContent.h"
#include "IronveilWeaponSoundsContent.h"
#include "K2Node.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

namespace
{
	const FString OutputRoot = TEXT("/Game/Characters/Animations");
	const TCHAR* SkeletonPath = TEXT("/Game/Characters/Mannequins/Meshes/SK_Mannequin.SK_Mannequin");

	/** Into and out of the clips that lie down and get up: they begin and end in the poses either side of them. */
	constexpr float StanceBlendTime = 0.07f;
	/** The weapon comes up to fight at once; how it goes down is the anim instance's (UIronveilAnimInstance::WeaponDownEase). */
	constexpr float RaiseWeaponTime = 0.05f;
	/** Lying down, off the shoulder as a crawl begins. */
	constexpr float LowerWeaponLyingTime = 0.1f;
	/** Off the ground and back on it: quick, since each has its own first pose. */
	constexpr float AirBlendTime = 0.07f;
	/** Between standing and bent knees: the legs, and with them the trunk of whoever holds a weapon up. */
	constexpr float CrouchBlendTime = 0.1f;

	/**
	 * Where the upper-body weapon pose takes over from the legs. It eases in over UpperBodyBlendDepth spine bones, so
	 * when the hips turn away from the view (strafing) the difference is shared up the spine as a person twists,
	 * instead of folding at one joint.
	 */
	const FName UpperBodyRootBone = TEXT("spine_01");
	constexpr int32 UpperBodyBlendDepth = 4;
	// The left hand is held on the weapon relative to the right hand, which holds it; the elbow bends as it already does.
	const FName RightHandBone = TEXT("hand_r");
	const FName LeftHandBone = TEXT("hand_l");
	const FName LeftElbowBone = TEXT("lowerarm_l");
	/** The left arm's root: its own layer, so it can hang free while the right hand changes weapon. */
	const FName LeftArmRootBone = TEXT("clavicle_l");
	/** How long the body takes to ease from one weapon's hold to the next's. */
	constexpr float HoldStyleBlendTime = 0.25f;

	using IronveilStanceAnimations::FMoveClip;

	/** One hold style: with free hands it is movement only, nothing held up. */
	struct FHoldStyleClips
	{
		FString Name;
		IronveilRunAnimations::ECarry Carry;

		bool IsArmed() const { return Carry != IronveilRunAnimations::ECarry::Free; }
	};

	UPackage* MakeFreshPackage(const FString& PackageName)
	{
		return IronveilEditorAssets::MakeFreshPackage(PackageName, FPackageName::GetAssetPackageExtension());
	}

	using IronveilEditorAssets::SaveAsset;

	UBlendSpace* MakeMoveBlendSpace(const FString& Name, USkeleton* Skeleton, const TArray<FMoveClip>& Samples, float MaxSpeed)
	{
		UPackage* Package = MakeFreshPackage(OutputRoot / Name);
		if (!Package)
		{
			return nullptr;
		}

		UBlendSpace* BlendSpace = NewObject<UBlendSpace>(Package, *Name, RF_Public | RF_Standalone | RF_Transactional);
		BlendSpace->SetSkeleton(Skeleton);

		// The axis settings are protected; the editor's details panel edits them through reflection too.
		FStructProperty* AxesProperty = FindFProperty<FStructProperty>(UBlendSpace::StaticClass(), TEXT("BlendParameters"));
		FBlendParameter* Axes = AxesProperty ? AxesProperty->ContainerPtrToValuePtr<FBlendParameter>(BlendSpace) : nullptr;
		if (!Axes)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("UBlendSpace has no BlendParameters property."));
			return nullptr;
		}
		Axes[0].DisplayName = TEXT("Direction");
		Axes[0].Min = -180.f;
		Axes[0].Max = 180.f;
		Axes[0].GridNum = 8;
		Axes[0].bWrapInput = true;
		Axes[1].DisplayName = TEXT("Speed");
		Axes[1].Min = 0.f;
		Axes[1].Max = MaxSpeed;
		Axes[1].GridNum = 4;
		// Smoothing hides the instant flips of direction when a stick changes quadrant.
		BlendSpace->InterpolationParam[0].InterpolationTime = 0.1f;
		BlendSpace->InterpolationParam[1].InterpolationTime = 0.08f;

		bool bAllAdded = true;
		for (const FMoveClip& Sample : Samples)
		{
			if (!Sample.Clip || BlendSpace->AddSample(Sample.Clip, FVector(Sample.Direction, Sample.Speed, 0.f)) == INDEX_NONE)
			{
				UE_LOG(LogIronveilContent, Error, TEXT("%s: could not add %s at (%.0f, %.0f)."), *Name, *GetNameSafe(Sample.Clip), Sample.Direction, Sample.Speed);
				bAllAdded = false;
			}
		}
		BlendSpace->ResampleData();
		return bAllAdded && SaveAsset(BlendSpace) ? BlendSpace : nullptr;
	}

	/** Idle at every direction on the zero-speed row, so slowing down in any direction settles into the idle pose. */
	void AddIdleRow(TArray<FMoveClip>& Samples, UAnimSequence* Idle)
	{
		for (const float Direction : { -180.f, -135.f, -90.f, -45.f, 0.f, 45.f, 90.f, 135.f, 180.f })
		{
			Samples.Add({ Idle, Direction, 0.f });
		}
	}

	/** The clip that goes straight back sits at both ends of the wrapped direction axis. */
	void AddMoves(TArray<FMoveClip>& Samples, TConstArrayView<FMoveClip> Moves)
	{
		for (const FMoveClip& Move : Moves)
		{
			Samples.Add(Move);
			if (Move.Direction == 180.f)
			{
				Samples.Add({ Move.Clip, -180.f, Move.Speed });
			}
		}
	}

	/** Crouched movement for every hold style (the weapon pose is laid over the upper body). */
	UBlendSpace* MakeCrouchBlendSpace(USkeleton* Skeleton)
	{
		const TArray<FMoveClip> Clips = IronveilStanceAnimations::BuildCrouching(Skeleton);
		if (Clips.IsEmpty())
		{
			return nullptr;
		}
		TArray<FMoveClip> Samples;
		AddIdleRow(Samples, Clips[0].Clip);
		AddMoves(Samples, TConstArrayView<FMoveClip>(Clips).RightChop(1));
		return MakeMoveBlendSpace(TEXT("BS_Crouch_Move"), Skeleton, Samples, Clips.Last().Speed);
	}

	/** Places nodes and wires pins in a graph, reporting any pin it cannot find. */
	class FGraphBuilder
	{
	public:
		explicit FGraphBuilder(UEdGraph& InGraph) : Graph(InGraph) {}

		template <typename NodeT>
		NodeT* Add(int32 X, int32 Y, TFunctionRef<void(NodeT&)> Setup)
		{
			FGraphNodeCreator<NodeT> Creator(Graph);
			NodeT* Node = Creator.CreateNode(/*bSelectNewNode*/ false);
			Node->NodePosX = X;
			Node->NodePosY = Y;
			Setup(*Node);
			Creator.Finalize();
			return Node;
		}

		/** A getter for one of the Blueprint's (or its native parent's) variables, returning its output pin. */
		UEdGraphPin* Variable(FName Name, int32 X, int32 Y)
		{
			UK2Node_VariableGet* Getter = Add<UK2Node_VariableGet>(X, Y, [Name](UK2Node_VariableGet& Node)
			{
				Node.VariableReference.SetSelfMember(Name);
			});
			UEdGraphPin* Pin = Getter->GetValuePin();
			if (!Pin)
			{
				Fail(FString::Printf(TEXT("no variable %s"), *Name.ToString()));
			}
			return Pin;
		}

		UEdGraphPin* Pin(UEdGraphNode* Node, FName Name, EEdGraphPinDirection Direction = EGPD_Input)
		{
			for (UEdGraphPin* Candidate : Node ? Node->Pins : TArray<UEdGraphPin*>())
			{
				if (Candidate->Direction == Direction && Candidate->PinName == Name)
				{
					return Candidate;
				}
			}
			FString Available;
			for (const UEdGraphPin* Candidate : Node ? Node->Pins : TArray<UEdGraphPin*>())
			{
				Available += FString::Printf(TEXT(" %s(%s)"), *Candidate->PinName.ToString(), Candidate->Direction == EGPD_Input ? TEXT("in") : TEXT("out"));
			}
			Fail(FString::Printf(TEXT("%s has no pin %s; it has:%s"), *GetNameSafe(Node ? Node->GetClass() : nullptr), *Name.ToString(), *Available));
			return nullptr;
		}

		UEdGraphPin* PoseOut(UEdGraphNode* Node) { return Pin(Node, TEXT("Pose"), EGPD_Output); }

		void Connect(UEdGraphPin* From, UEdGraphPin* To)
		{
			if (!From || !To)
			{
				Fail(TEXT("a connection is missing a pin"));
				return;
			}
			if (!Graph.GetSchema()->TryCreateConnection(From, To))
			{
				Fail(FString::Printf(TEXT("could not connect %s to %s"), *From->PinName.ToString(), *To->PinName.ToString()));
			}
		}

		/** Shows or hides a node property as a pin. A hidden pin's value comes from the node's property. */
		void SetPinShown(UAnimGraphNode_Base& Node, FName Property, bool bShown)
		{
			for (FOptionalPinFromProperty& Option : Node.ShowPinForProperties)
			{
				if (Option.PropertyName == Property)
				{
					Option.bShowPin = bShown;
					Node.ReconstructNode();
					return;
				}
			}
			Fail(FString::Printf(TEXT("%s has no optional pin %s"), *Node.GetClass()->GetName(), *Property.ToString()));
		}

		/** A node's private runtime settings, reached through reflection as its details panel does. */
		template <typename SettingsT>
		SettingsT* Settings(UAnimGraphNode_Base& Node)
		{
			FStructProperty* NodeProperty = FindFProperty<FStructProperty>(Node.GetClass(), TEXT("Node"));
			SettingsT* Found = NodeProperty ? NodeProperty->ContainerPtrToValuePtr<SettingsT>(&Node) : nullptr;
			if (!Found)
			{
				Fail(FString::Printf(TEXT("%s has no Node property"), *Node.GetClass()->GetName()));
			}
			return Found;
		}

		bool HasFailed() const { return bFailed; }

		void Fail(const FString& Message)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: %s."), *Graph.GetName(), *Message);
			bFailed = true;
		}

	private:
		UEdGraph& Graph;
		bool bFailed = false;
	};

	bool CompileAndSave(UBlueprint* Blueprint)
	{
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		FCompilerResultsLog Results;
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::None, &Results);
		for (const TSharedRef<FTokenizedMessage>& Message : Results.Messages)
		{
			UE_LOG(LogIronveilContent, Display, TEXT("  %s compile: %s"), *Blueprint->GetName(), *Message->ToText().ToString());
		}
		if (Results.NumErrors > 0 || Blueprint->Status == BS_Error)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s failed to compile (%d errors)."), *Blueprint->GetName(), Results.NumErrors);
			return false;
		}
		return SaveAsset(Blueprint);
	}

	/** One hold style's assets: its movement, and for a weapon, how the upper body holds it. */
	struct FHoldStyleAssets
	{
		FName Name;
		/** Facing the view, by speed and direction; and running where the body faces, by speed. */
		UBlendSpace* StandMove = nullptr;
		IronveilRunAnimations::FClips Run;
		/** Off a height, where the jump's clips end. */
		IronveilFallAnimations::FClips Fall;
		/** Down to the ground, up again, and over a wall. */
		IronveilStanceAnimations::FClips Low;
		/** Lying down: still, or crawling (the clip holds the weapon itself). With a weapon there is the crawl on the forearms too, with it low. */
		UBlendSpace* ProneMove = nullptr;
		UBlendSpace* LowCrawl = nullptr;
		/** The weapon held up to aim: the upper body's pose facing the view, on straight legs and on bent ones. None with the hands free. */
		UAnimSequence* AimPose = nullptr;
		UAnimSequence* CrouchedAimPose = nullptr;
		UBlendSpace* AimOffset = nullptr;
		/** Where the left hand holds the weapon, in the right hand's space (measured from AimPose). */
		FVector LeftHandInRightHand = FVector::ZeroVector;

		bool IsArmed() const { return AimPose != nullptr; }
	};

	/** A bone's component-space transform in the first frame of a clip, built up from its parents. */
	FTransform GetClipBoneInComponentSpace(const UAnimSequence& Clip, const FReferenceSkeleton& Bones, FName BoneName)
	{
		FTransform Result = FTransform::Identity;
		const FAnimExtractContext FirstFrame(0.0);
		for (int32 Index = Bones.FindBoneIndex(BoneName); Index != INDEX_NONE; Index = Bones.GetParentIndex(Index))
		{
			FTransform Local;
			Clip.GetBoneTransform(Local, FSkeletonPoseBoneIndex(Index), FirstFrame, /*bUseRawData*/ false);
			Result = Result * Local;
		}
		return Result;
	}

	/** Sets an input pin's default value, as typing it into the node would. */
	void SetPinDefault(FGraphBuilder& Build, UEdGraphNode* Node, FName PinName, const FString& Value)
	{
		if (UEdGraphPin* Pin = Build.Pin(Node, PinName))
		{
			Node->GetSchema()->TrySetDefaultValue(*Pin, Value);
		}
	}

	/** A clip shown at the time a variable of the anim instance names, rather than played. */
	UAnimGraphNode_SequenceEvaluator* AddClipAt(FGraphBuilder& Build, UAnimSequence* Clip, FName TimeVariable, int32 X, int32 Y)
	{
		UAnimGraphNode_SequenceEvaluator* Evaluator = Build.Add<UAnimGraphNode_SequenceEvaluator>(X, Y, [Clip](UAnimGraphNode_SequenceEvaluator& Node)
		{
			Node.SetAnimationAsset(Clip);
		});
		Build.Connect(Build.Variable(TimeVariable, X - 250, Y), Build.Pin(Evaluator, TEXT("ExplicitTime")));
		return Evaluator;
	}

	/** A "blend poses by int": Variable of the anim instance picks the input, eased into over that input's own time. */
	UAnimGraphNode_BlendListByInt* AddBlendByInt(FGraphBuilder& Build, FName Variable, int32 X, int32 Y, TConstArrayView<float> BlendTimes)
	{
		UAnimGraphNode_BlendListByInt* Blend = Build.Add<UAnimGraphNode_BlendListByInt>(X, Y, [](UAnimGraphNode_BlendListByInt&) {});
		auto CountInputs = [Blend]()
		{
			return Blend->Pins.FilterByPredicate([](const UEdGraphPin* Pin)
			{
				return Pin->Direction == EGPD_Input && Pin->PinName.ToString().StartsWith(TEXT("BlendPose_"));
			}).Num();
		};
		while (CountInputs() < BlendTimes.Num())
		{
			Blend->AddPinToBlendList();
		}
		for (int32 Index = 0; Index < BlendTimes.Num(); ++Index)
		{
			SetPinDefault(Build, Blend, *FString::Printf(TEXT("BlendTime_%d"), Index), FString::SanitizeFloat(BlendTimes[Index]));
		}
		Build.Connect(Build.Variable(Variable, X - 250, Y - 100), Build.Pin(Blend, TEXT("ActiveChildIndex")));
		return Blend;
	}

	/** One input per hold style. */
	UAnimGraphNode_BlendListByInt* AddHoldStyleBlend(FGraphBuilder& Build, int32 X, int32 Y, int32 StyleCount)
	{
		TArray<float> BlendTimes;
		BlendTimes.Init(HoldStyleBlendTime, StyleCount);
		return AddBlendByInt(Build, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, HoldStyleIndex), X, Y, BlendTimes);
	}

	template <typename EnumType>
	FName BlendInput(EnumType Input)
	{
		return *FString::Printf(TEXT("BlendPose_%d"), static_cast<int32>(Input));
	}

	template <typename EnumType>
	FName BlendTimeInput(EnumType Input)
	{
		return *FString::Printf(TEXT("BlendTime_%d"), static_cast<int32>(Input));
	}

	/** Crouched or standing: every such choice in the graph eases alike, or the trunk would come down before the knees. */
	UAnimGraphNode_BlendListByBool* AddCrouchBlend(FGraphBuilder& Build, UEdGraphPin* Crouched, UEdGraphPin* Standing, int32 X, int32 Y)
	{
		UAnimGraphNode_BlendListByBool* Blend = Build.Add<UAnimGraphNode_BlendListByBool>(X, Y, [](UAnimGraphNode_BlendListByBool&) {});
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, bIsCrouched), X - 200, Y - 160), Build.Pin(Blend, TEXT("bActiveValue")));
		Build.Connect(Crouched, Build.Pin(Blend, TEXT("BlendPose_0")));
		Build.Connect(Standing, Build.Pin(Blend, TEXT("BlendPose_1")));
		for (const TCHAR* BlendTimePin : { TEXT("BlendTime_0"), TEXT("BlendTime_1") })
		{
			SetPinDefault(Build, Blend, BlendTimePin, FString::SanitizeFloat(CrouchBlendTime));
		}
		return Blend;
	}

	/**
	 * ABP_IronveilBody, the body's graph, left to right:
	 * - per hold style, the legs: with nobody to fight the run (by speed), the stop that ends it and standing; facing the
	 *   view, crouched or prone, movement by speed and direction; or a jump in the air; the hold style in use eased in;
	 * - per hold style, the upper body: the weapon held up, or carried low (the moving body's own arms, as with the hands
	 *   free); the montage slot, so fire and reload move the arms only, and over it, on bent knees, a slot for what a
	 *   montage does otherwise there;
	 * - that upper body laid over the moving body from spine_01, with the left arm on its own layer so it can hang free
	 *   while the weapon changes; both layers fade out lying down (UpperBodyWeight), where the prone clips are whole;
	 * - the hold style's aim offset for looking up and down (faded out lying down too);
	 * - the right hand turned and placed by IK when it reaches to where a weapon is carried (UWeaponCarryComponent);
	 * - the left hand kept on the weapon by IK.
	 */
	UAnimBlueprint* MakeBodyAnimBlueprint(USkeleton* Skeleton, UBlendSpace* CrouchMove, const TArray<FHoldStyleAssets>& Styles)
	{
		const FString Name = TEXT("ABP_IronveilBody");
		UPackage* Package = (CrouchMove && !Styles.IsEmpty()) ? MakeFreshPackage(OutputRoot / Name) : nullptr;
		if (!Package)
		{
			return nullptr;
		}

		UAnimBlueprintFactory* Factory = NewObject<UAnimBlueprintFactory>();
		Factory->BlueprintType = BPTYPE_Normal;
		Factory->ParentClass = UIronveilAnimInstance::StaticClass();
		Factory->TargetSkeleton = Skeleton;
		UAnimBlueprint* Blueprint = Cast<UAnimBlueprint>(Factory->FactoryCreateNew(UAnimBlueprint::StaticClass(), Package, *Name,
			RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));
		UEdGraph* Graph = nullptr;
		for (UEdGraph* Candidate : Blueprint ? Blueprint->FunctionGraphs : TArray<TObjectPtr<UEdGraph>>())
		{
			if (Candidate->GetFName() == UEdGraphSchema_K2::GN_AnimGraph)
			{
				Graph = Candidate;
			}
		}
		UAnimGraphNode_Root* Root = Graph ? FBlueprintEditorUtils::GetAnimGraphRoot(Graph) : nullptr;
		if (!Root)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: the new anim blueprint has no AnimGraph root."), *Name);
			return nullptr;
		}

		FGraphBuilder Build(*Graph);
		const int32 StyleCount = Styles.Num();
		auto Variable = [&Build](FName VariableName, int32 X, int32 Y) { return Build.Variable(VariableName, X, Y); };

		// The legs: each style's movement, standing or crouched, or falling.
		UAnimGraphNode_BlendListByInt* Legs = AddHoldStyleBlend(Build, -2400, -300, StyleCount);
		for (int32 Index = 0; Index < StyleCount; ++Index)
		{
			const FHoldStyleAssets& Style = Styles[Index];
			const int32 Y = -1200 + Index * 600;
			// Facing the view, the legs step any way in the run's own rhythm, so that a shot does not break its stride; crouched and crawling, as fast as the ground goes by.
			auto AddSteps = [&Build, &Variable](UBlendSpace* Steps, FName SpeedVariable, int32 StepsY)
			{
				UAnimGraphNode_BlendSpaceEvaluator* Evaluator = Build.Add<UAnimGraphNode_BlendSpaceEvaluator>(-3600, StepsY, [Steps](UAnimGraphNode_BlendSpaceEvaluator& Node)
				{
					Node.SetAnimationAsset(Steps);
				});
				Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, Direction), -3900, StepsY), Build.Pin(Evaluator, TEXT("X")));
				Build.Connect(Variable(SpeedVariable, -3900, StepsY + 30), Build.Pin(Evaluator, TEXT("Y")));
				Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RunPhase), -3900, StepsY + 60), Build.Pin(Evaluator, TEXT("NormalizedTime")));
				return Evaluator;
			};
			UAnimGraphNode_BlendSpaceEvaluator* Stand = AddSteps(Style.StandMove, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RunPoseSpeed), Y);

			// With nobody to fight, clips that carry the weapon too: the run, standing, and the end of a run or a jump on the spot.
			UAnimGraphNode_BlendSpaceEvaluator* Run = Build.Add<UAnimGraphNode_BlendSpaceEvaluator>(-3900, Y - 260, [&Style](UAnimGraphNode_BlendSpaceEvaluator& Node)
			{
				Node.SetAnimationAsset(Style.Run.Run);
			});
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RunPoseSpeed), -4200, Y - 260), Build.Pin(Run, TEXT("X")));
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RunDip), -4200, Y - 230), Build.Pin(Run, TEXT("Y")));
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RunPhase), -4200, Y - 200), Build.Pin(Run, TEXT("NormalizedTime")));
			UAnimGraphNode_SequencePlayer* Ready = Build.Add<UAnimGraphNode_SequencePlayer>(-3900, Y - 340, [&Style](UAnimGraphNode_SequencePlayer& Node)
			{
				Node.SetAnimationAsset(Style.Run.Ready);
			});
			UAnimGraphNode_SequenceEvaluator* Settle = AddClipAt(Build, Style.Run.Settle, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, SettleTime), -3900, Y - 420);
			using ELegs = UIronveilAnimInstance::ELegs;
			const float EasedByInstance[static_cast<int32>(ELegs::Count)] = {};
			UAnimGraphNode_BlendListByInt* Upright = AddBlendByInt(Build, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, Legs), -3400, Y - 200, EasedByInstance);
			auto AddLegs = [&](ELegs Which, UEdGraphPin* Pose, FName Ease)
			{
				Build.Connect(Pose, Build.Pin(Upright, BlendInput(Which)));
				Build.Connect(Variable(Ease, -3650, Y - 420 + 40 * static_cast<int32>(Which)), Build.Pin(Upright, BlendTimeInput(Which)));
			};
			AddLegs(ELegs::FacingView, Build.PoseOut(Stand), GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, LegsEase));
			AddLegs(ELegs::Run, Build.PoseOut(Run), GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, LegsEase));
			AddLegs(ELegs::Ready, Build.PoseOut(Ready), GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, ReadyEase));
			AddLegs(ELegs::Settle, Build.PoseOut(Settle), GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, SettleEase));

			UAnimGraphNode_BlendSpaceEvaluator* Crouch = AddSteps(CrouchMove, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, Speed), Y + 220);

			UAnimGraphNode_BlendListByBool* Ground = AddCrouchBlend(Build, Build.PoseOut(Crouch), Build.PoseOut(Upright), -3200, Y + 100);

			// Lying down takes over from the crouched or standing movement, by a clip that goes down and one that gets up.
			UAnimGraphNode_BlendSpaceEvaluator* Prone = AddSteps(Style.ProneMove, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, Speed), Y + 440);
			using EStance = UIronveilAnimInstance::EStance;
			float StanceBlendTimes[static_cast<int32>(EStance::Count)];
			for (float& Time : StanceBlendTimes)
			{
				Time = StanceBlendTime;
			}
			UAnimGraphNode_BlendListByInt* Stance = AddBlendByInt(Build, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, Stance), -3050, Y + 250, StanceBlendTimes);
			Build.Connect(Build.PoseOut(Ground), Build.Pin(Stance, BlendInput(EStance::OnFeet)));
			UEdGraphPin* Lying = Build.PoseOut(Prone);
			if (Style.IsArmed())
			{
				// Crawling with nobody to shoot at the weapon comes off the shoulder; it is back there as fast as from a run.
				UAnimGraphNode_BlendListByBool* LowOrUp = Build.Add<UAnimGraphNode_BlendListByBool>(-3250, Y + 460, [](UAnimGraphNode_BlendListByBool&) {});
				Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, bCrawlsLow), -3450, Y + 400), Build.Pin(LowOrUp, TEXT("bActiveValue")));
				Build.Connect(Build.PoseOut(AddSteps(Style.LowCrawl, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, Speed), Y + 530)), Build.Pin(LowOrUp, TEXT("BlendPose_0")));
				Build.Connect(Lying, Build.Pin(LowOrUp, TEXT("BlendPose_1")));
				SetPinDefault(Build, LowOrUp, TEXT("BlendTime_0"), FString::SanitizeFloat(LowerWeaponLyingTime));
				SetPinDefault(Build, LowOrUp, TEXT("BlendTime_1"), FString::SanitizeFloat(RaiseWeaponTime));
				Lying = Build.PoseOut(LowOrUp);
			}
			Build.Connect(Lying, Build.Pin(Stance, BlendInput(EStance::Prone)));
			Build.Connect(Build.PoseOut(AddClipAt(Build, Style.Low.LieDown, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, StanceTime), -3300, Y + 300)), Build.Pin(Stance, BlendInput(EStance::LyingDown)));
			Build.Connect(Build.PoseOut(AddClipAt(Build, Style.Low.GetUp, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, StanceTime), -3300, Y + 380)), Build.Pin(Stance, BlendInput(EStance::GettingUp)));

			// Which clip is settled as the feet leave the ground, so nothing is eased between them.
			using EAir = UIronveilAnimInstance::EAir;
			const float AtOnce[static_cast<int32>(EAir::Count)] = {};
			UAnimGraphNode_BlendListByInt* Jump = AddBlendByInt(Build, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, AirClip), -3200, Y + 350, AtOnce);
			const TPair<EAir, UAnimSequence*> AirClips[] = { { EAir::OnTheSpot, Style.Run.Air }, { EAir::LeapRight, Style.Run.LeapRight }, { EAir::LeapLeft, Style.Run.LeapLeft } };
			for (const TPair<EAir, UAnimSequence*>& Clip : AirClips)
			{
				UAnimGraphNode_SequenceEvaluator* InAir = AddClipAt(Build, Clip.Value, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, AirTime), -3600, Y + 560 + 80 * static_cast<int32>(Clip.Key));
				Build.Connect(Build.PoseOut(InAir), Build.Pin(Jump, BlendInput(Clip.Key)));
			}
			Build.Connect(Build.PoseOut(AddClipAt(Build, Style.Low.Vault, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, VaultTime), -3600, Y + 560 + 80 * static_cast<int32>(EAir::Vault))), Build.Pin(Jump, BlendInput(EAir::Vault)));
			const TPair<EAir, UAnimSequence*> FallClips[] = { { EAir::Fall, Style.Fall.OnTheSpot }, { EAir::FallRight, Style.Fall.Right }, { EAir::FallLeft, Style.Fall.Left } };
			for (const TPair<EAir, UAnimSequence*>& Clip : FallClips)
			{
				UAnimGraphNode_SequenceEvaluator* Falling = AddClipAt(Build, Clip.Value, GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, FallTime), -3600, Y + 560 + 80 * static_cast<int32>(Clip.Key));
				Build.Connect(Build.PoseOut(Falling), Build.Pin(Jump, BlendInput(Clip.Key)));
			}
			UAnimGraphNode_BlendListByBool* Air = Build.Add<UAnimGraphNode_BlendListByBool>(-2900, Y + 150, [](UAnimGraphNode_BlendListByBool&) {});
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, bIsInAir), -3100, Y - 20), Build.Pin(Air, TEXT("bActiveValue")));
			Build.Connect(Build.PoseOut(Jump), Build.Pin(Air, TEXT("BlendPose_0")));
			Build.Connect(Build.PoseOut(Stance), Build.Pin(Air, TEXT("BlendPose_1")));
			for (const TCHAR* BlendTimePin : { TEXT("BlendTime_0"), TEXT("BlendTime_1") })
			{
				SetPinDefault(Build, Air, BlendTimePin, FString::SanitizeFloat(AirBlendTime));
			}
			Build.Connect(Build.PoseOut(Air), Build.Pin(Legs, *FString::Printf(TEXT("BlendPose_%d"), Index)));
		}

		// The moving body feeds the base of the layered blend and the upper body carrying the weapon low, so it is shared.
		UAnimGraphNode_SaveCachedPose* Locomotion = Build.Add<UAnimGraphNode_SaveCachedPose>(-2100, -300, [](UAnimGraphNode_SaveCachedPose& Node)
		{
			Node.CacheName = TEXT("Locomotion");
		});
		Build.Connect(Build.PoseOut(Legs), Build.Pin(Locomotion, TEXT("Pose")));
		auto UseCached = [&Build](UAnimGraphNode_SaveCachedPose* Saved, int32 X, int32 Y)
		{
			return Build.Add<UAnimGraphNode_UseCachedPose>(X, Y, [Saved](UAnimGraphNode_UseCachedPose& Node)
			{
				Node.SaveCachedPoseNode = Saved;
			});
		};

		// Upper body: each weapon held up, or carried low; the moving body's own with free hands.
		UAnimGraphNode_BlendListByInt* StylePose = AddHoldStyleBlend(Build, -2100, 300, StyleCount);
		for (int32 Index = 0; Index < StyleCount; ++Index)
		{
			const FHoldStyleAssets& Style = Styles[Index];
			const int32 Y = 200 + Index * 400;
			UEdGraphPin* StyleInput = Build.Pin(StylePose, *FString::Printf(TEXT("BlendPose_%d"), Index));
			if (!Style.IsArmed())
			{
				Build.Connect(Build.PoseOut(UseCached(Locomotion, -2600, Y)), StyleInput);
				continue;
			}
			auto AddAim = [&Build](UAnimSequence* Clip, int32 AimY)
			{
				UAnimGraphNode_SequencePlayer* Player = Build.Add<UAnimGraphNode_SequencePlayer>(-3300, AimY, [Clip](UAnimGraphNode_SequencePlayer& Node)
				{
					Node.SetAnimationAsset(Clip);
				});
				return Build.PoseOut(Player);
			};
			// Only the one in use is worked out.
			UAnimGraphNode_BlendListByBool* AimPose = AddCrouchBlend(Build, AddAim(Style.CrouchedAimPose, Y + 230), AddAim(Style.AimPose, Y + 150), -2900, Y + 150);
			UAnimGraphNode_BlendListByBool* CarryOrAim = Build.Add<UAnimGraphNode_BlendListByBool>(-2600, Y + 50, [](UAnimGraphNode_BlendListByBool&) {});
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, bIsCarrying), -2850, Y - 100), Build.Pin(CarryOrAim, TEXT("bActiveValue")));
			Build.Connect(Build.PoseOut(UseCached(Locomotion, -2900, Y)), Build.Pin(CarryOrAim, TEXT("BlendPose_0")));
			Build.Connect(Build.PoseOut(AimPose), Build.Pin(CarryOrAim, TEXT("BlendPose_1")));
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, WeaponDownEase), -2850, Y - 60), Build.Pin(CarryOrAim, TEXT("BlendTime_0")));
			SetPinDefault(Build, CarryOrAim, TEXT("BlendTime_1"), FString::SanitizeFloat(RaiseWeaponTime));
			Build.Connect(Build.PoseOut(CarryOrAim), StyleInput);
		}

		UAnimGraphNode_Slot* Slot = Build.Add<UAnimGraphNode_Slot>(-1800, 300, [](UAnimGraphNode_Slot& Node)
		{
			Node.Node.SlotName = FAnimSlotGroup::DefaultSlotName;
		});
		Build.Connect(Build.PoseOut(StylePose), Build.Pin(Slot, TEXT("Source")));

		// A montage made for bent knees too (the reload) goes over to that clip with the legs; any other passes through.
		UAnimGraphNode_SaveCachedPose* Handled = Build.Add<UAnimGraphNode_SaveCachedPose>(-1800, 500, [](UAnimGraphNode_SaveCachedPose& Node)
		{
			Node.CacheName = TEXT("WeaponHandled");
		});
		Build.Connect(Build.PoseOut(Slot), Build.Pin(Handled, TEXT("Pose")));
		UAnimGraphNode_Slot* CrouchedSlot = Build.Add<UAnimGraphNode_Slot>(-1800, 700, [](UAnimGraphNode_Slot& Node)
		{
			Node.Node.SlotName = UIronveilAnimInstance::CrouchedSlot;
		});
		Build.Connect(Build.PoseOut(UseCached(Handled, -2100, 700)), Build.Pin(CrouchedSlot, TEXT("Source")));
		UAnimGraphNode_BlendListByBool* HandledLow = AddCrouchBlend(Build, Build.PoseOut(CrouchedSlot), Build.PoseOut(UseCached(Handled, -1800, 850)), -1600, 500);

		// The upper body feeds two layers below, so it is evaluated once and shared.
		UAnimGraphNode_SaveCachedPose* WeaponPose = Build.Add<UAnimGraphNode_SaveCachedPose>(-1500, 300, [](UAnimGraphNode_SaveCachedPose& Node)
		{
			Node.CacheName = TEXT("WeaponUpperBody");
		});
		Build.Connect(Build.PoseOut(HandledLow), Build.Pin(WeaponPose, TEXT("Pose")));

		UAnimGraphNode_LayeredBoneBlend* Layered = Build.Add<UAnimGraphNode_LayeredBoneBlend>(-1000, 0, [](UAnimGraphNode_LayeredBoneBlend& Node)
		{
			// Mesh space: the chest keeps the weapon pose's upright facing (toward the view) whatever the hips do; the
			// blend depth spreads the turn between hips and chest over the lower spine.
			Node.Node.bMeshSpaceRotationBlend = true;
			Node.Node.AddPose();
			if (Node.Node.LayerSetup.Num() == 2)
			{
				FBranchFilter UpperBody;
				UpperBody.BoneName = UpperBodyRootBone;
				UpperBody.BlendDepth = UpperBodyBlendDepth;
				Node.Node.LayerSetup[0].BranchFilters.Add(UpperBody);
				// A later layer takes over the bones it names: the left arm, weighted on its own.
				FBranchFilter LeftArm;
				LeftArm.BoneName = LeftArmRootBone;
				Node.Node.LayerSetup[1].BranchFilters.Add(LeftArm);
			}
		});
		if (Layered->Node.LayerSetup.Num() != 2)
		{
			Build.Fail(TEXT("the layered blend did not get its left-arm layer"));
		}
		Build.Connect(Build.PoseOut(UseCached(Locomotion, -1300, -100)), Build.Pin(Layered, TEXT("BasePose")));
		Build.Connect(Build.PoseOut(UseCached(WeaponPose, -1300, 150)), Build.Pin(Layered, TEXT("BlendPoses_0")));
		Build.Connect(Build.PoseOut(UseCached(WeaponPose, -1300, 350)), Build.Pin(Layered, TEXT("BlendPoses_1")));
		Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, UpperBodyWeight), -1300, 280), Build.Pin(Layered, TEXT("BlendWeights_0")));
		Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, LeftArmLayerWeight), -1300, 500), Build.Pin(Layered, TEXT("BlendWeights_1")));

		// Look up and down with the weapon in hand's aim offset, each applied to the same body.
		UAnimGraphNode_SaveCachedPose* BodyPose = Build.Add<UAnimGraphNode_SaveCachedPose>(-700, 0, [](UAnimGraphNode_SaveCachedPose& Node)
		{
			Node.CacheName = TEXT("BodyWithWeapon");
		});
		Build.Connect(Build.PoseOut(Layered), Build.Pin(BodyPose, TEXT("Pose")));
		UAnimGraphNode_BlendListByInt* Aim = AddHoldStyleBlend(Build, 0, 0, StyleCount);
		for (int32 Index = 0; Index < StyleCount; ++Index)
		{
			const int32 Y = Index * 300;
			UEdGraphPin* StyleInput = Build.Pin(Aim, *FString::Printf(TEXT("BlendPose_%d"), Index));
			if (!Styles[Index].AimOffset)
			{
				Build.Connect(Build.PoseOut(UseCached(BodyPose, -300, Y)), StyleInput);
				continue;
			}
			UAnimGraphNode_RotationOffsetBlendSpace* AimOffset = Build.Add<UAnimGraphNode_RotationOffsetBlendSpace>(-300, Y, [&Styles, Index](UAnimGraphNode_RotationOffsetBlendSpace& Node)
			{
				Node.SetAnimationAsset(Styles[Index].AimOffset);
			});
			Build.Connect(Build.PoseOut(UseCached(BodyPose, -550, Y)), Build.Pin(AimOffset, TEXT("BasePose")));
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, AimPitchNormalized), -550, Y + 120), Build.Pin(AimOffset, TEXT("Y")));
			Build.SetPinShown(*AimOffset, GET_MEMBER_NAME_CHECKED(FAnimNode_RotationOffsetBlendSpace, Alpha), true);
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, AimOffsetWeight), -550, Y + 180), Build.Pin(AimOffset, TEXT("Alpha")));
			Build.Connect(Build.PoseOut(AimOffset), StyleInput);
		}

		// Reaching for a carried weapon: the right hand turns to hold it as it lies, then IK takes the hand there.
		UAnimGraphNode_ModifyBone* HandTurn = Build.Add<UAnimGraphNode_ModifyBone>(300, 0, [&Build](UAnimGraphNode_ModifyBone& Node)
		{
			if (FAnimNode_ModifyBone* Turn = Build.Settings<FAnimNode_ModifyBone>(Node))
			{
				Turn->BoneToModify.BoneName = RightHandBone;
				Turn->RotationMode = BMM_Replace;
				Turn->RotationSpace = BCS_ComponentSpace;
				Turn->TranslationMode = BMM_Ignore;
				Turn->ScaleMode = BMM_Ignore;
			}
		});
		Build.SetPinShown(*HandTurn, GET_MEMBER_NAME_CHECKED(FAnimNode_ModifyBone, Translation), false);
		Build.SetPinShown(*HandTurn, GET_MEMBER_NAME_CHECKED(FAnimNode_ModifyBone, Scale), false);
		Build.Connect(Build.PoseOut(Aim), Build.Pin(HandTurn, TEXT("ComponentPose")));
		Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RightHandReachRotation), 250, 250), Build.Pin(HandTurn, TEXT("Rotation")));
		Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RightHandReachAlpha), 250, 350), Build.Pin(HandTurn, TEXT("Alpha")));

		UAnimGraphNode_TwoBoneIK* HandReach = Build.Add<UAnimGraphNode_TwoBoneIK>(600, 0, [&Build](UAnimGraphNode_TwoBoneIK& Node)
		{
			if (FAnimNode_TwoBoneIK* IK = Build.Settings<FAnimNode_TwoBoneIK>(Node))
			{
				IK->IKBone.BoneName = RightHandBone;
				IK->EffectorLocationSpace = BCS_ComponentSpace;
				IK->JointTargetLocationSpace = BCS_ComponentSpace;
				IK->bAllowStretching = false;
			}
		});
		Build.Connect(Build.PoseOut(HandTurn), Build.Pin(HandReach, TEXT("ComponentPose")));
		Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RightHandReachLocation), 550, 250), Build.Pin(HandReach, TEXT("EffectorLocation")));
		Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RightElbowReachHint), 550, 350), Build.Pin(HandReach, TEXT("JointTargetLocation")));
		Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RightHandReachAlpha), 550, 450), Build.Pin(HandReach, TEXT("Alpha")));

		// The left hand stays on the weapon wherever the right hand holds it (the grip of the style in hand).
		UAnimGraphNode_TwoBoneIK* LeftHand = Build.Add<UAnimGraphNode_TwoBoneIK>(900, 0, [&Build](UAnimGraphNode_TwoBoneIK& Node)
		{
			if (FAnimNode_TwoBoneIK* IK = Build.Settings<FAnimNode_TwoBoneIK>(Node))
			{
				IK->IKBone.BoneName = LeftHandBone;
				IK->EffectorLocationSpace = BCS_BoneSpace;
				IK->EffectorTarget = FBoneSocketTarget(RightHandBone);
				IK->JointTargetLocationSpace = BCS_BoneSpace;
				IK->JointTarget = FBoneSocketTarget(LeftElbowBone);
				IK->JointTargetLocation = FVector::ZeroVector;
				IK->bAllowStretching = false;
			}
		});
		Build.SetPinShown(*LeftHand, GET_MEMBER_NAME_CHECKED(FAnimNode_TwoBoneIK, JointTargetLocation), false);
		Build.Connect(Build.PoseOut(HandReach), Build.Pin(LeftHand, TEXT("ComponentPose")));
		Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, LeftHandGrip), 850, 250), Build.Pin(LeftHand, TEXT("EffectorLocation")));
		Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, LeftHandIKAlpha), 850, 350), Build.Pin(LeftHand, TEXT("Alpha")));

		// Going over a wall, the left hand stays where it was put on its top while the body passes.
		UAnimGraphNode_TwoBoneIK* OnTheWall = Build.Add<UAnimGraphNode_TwoBoneIK>(1050, 200, [&Build](UAnimGraphNode_TwoBoneIK& Node)
		{
			if (FAnimNode_TwoBoneIK* IK = Build.Settings<FAnimNode_TwoBoneIK>(Node))
			{
				IK->IKBone.BoneName = LeftHandBone;
				IK->EffectorLocationSpace = BCS_ComponentSpace;
				IK->JointTargetLocationSpace = BCS_BoneSpace;
				IK->JointTarget = FBoneSocketTarget(LeftElbowBone);
				IK->JointTargetLocation = FVector::ZeroVector;
				IK->bAllowStretching = false;
			}
		});
		Build.SetPinShown(*OnTheWall, GET_MEMBER_NAME_CHECKED(FAnimNode_TwoBoneIK, JointTargetLocation), false);
		Build.Connect(Build.PoseOut(LeftHand), Build.Pin(OnTheWall, TEXT("ComponentPose")));
		Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, WallHand), 1000, 350), Build.Pin(OnTheWall, TEXT("EffectorLocation")));
		Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, WallHandAlpha), 1000, 420), Build.Pin(OnTheWall, TEXT("Alpha")));

		// Falling, hanging under the canopy and landing take the whole body, over all of the above.
		UAnimGraphNode_Slot* WholeBody = Build.Add<UAnimGraphNode_Slot>(1200, 0, [](UAnimGraphNode_Slot& Node)
		{
			Node.Node.SlotName = UIronveilAnimInstance::WholeBodySlot;
		});
		Build.Connect(Build.PoseOut(OnTheWall), Build.Pin(WholeBody, TEXT("Source")));
		Build.Connect(Build.PoseOut(WholeBody), Build.Pin(Root, TEXT("Result")));
		if (Build.HasFailed() || !CompileAndSave(Blueprint))
		{
			return nullptr;
		}

		// The styles' names and measured grips, in the graph's order, for the anim instance.
		UIronveilAnimInstance* Defaults = Cast<UIronveilAnimInstance>(Blueprint->GeneratedClass->GetDefaultObject());
		if (!Defaults)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s has no UIronveilAnimInstance defaults."), *Name);
			return nullptr;
		}
		Defaults->RunCycles = IronveilRunAnimations::Cycles();
		Defaults->HoldStyles.Reset();
		Defaults->HoldStyleLeftHandGrips.Reset();
		for (const FHoldStyleAssets& Style : Styles)
		{
			Defaults->HoldStyles.Add(Style.Name);
			Defaults->HoldStyleLeftHandGrips.Add(Style.LeftHandInRightHand);
		}
		Defaults->MarkPackageDirty();
		return SaveAsset(Blueprint) ? Blueprint : nullptr;
	}

	/** Makes one hold style's clips and its movement blend space. */
	bool BuildHoldStyle(const FHoldStyleClips& Clips, USkeleton* Skeleton, TConstArrayView<FMoveClip> Fighting, FHoldStyleAssets& OutStyle)
	{
		OutStyle.Name = *Clips.Name;
		bool bOk = true;

		// Weapons idle with the weapon up; free hands with the arms hanging.
		const bool bLong = Clips.Carry == IronveilRunAnimations::ECarry::Long;
		const IronveilAimAnimations::FClips Aim = Clips.IsArmed() ? IronveilAimAnimations::Build(Skeleton, Clips.Name, bLong) : IronveilAimAnimations::FClips();
		UAnimSequence* Idle = Clips.IsArmed() ? Aim.Aim : IronveilRunAnimations::BuildFreeIdle(Skeleton);
		TArray<FMoveClip> Samples;
		AddIdleRow(Samples, Idle);
		AddMoves(Samples, Fighting);
		bOk &= Idle != nullptr && !Fighting.IsEmpty();
		OutStyle.StandMove = bOk ? MakeMoveBlendSpace(FString::Printf(TEXT("BS_%s_Move"), *Clips.Name), Skeleton, Samples, Fighting.Last().Speed) : nullptr;
		OutStyle.Run = Idle ? IronveilRunAnimations::Build(Skeleton, Clips.Name, *Idle, Clips.Carry) : IronveilRunAnimations::FClips();
		OutStyle.Fall = Idle ? IronveilFallAnimations::Build(Skeleton, Clips.Name, *Idle, OutStyle.Run, Clips.Carry) : IronveilFallAnimations::FClips();
		// Lying down: still at rest, crawling at the prone speed in every direction.
		OutStyle.Low = Idle ? IronveilStanceAnimations::Build(Skeleton, Clips.Name, *Idle, Clips.Carry) : IronveilStanceAnimations::FClips();
		if (OutStyle.Low.IsWhole())
		{
			auto MakeCrawl = [&Clips, Skeleton](const TCHAR* Move, UAnimSequence* Still, const TArray<FMoveClip>& Ways)
			{
				TArray<FMoveClip> Crawl;
				AddIdleRow(Crawl, Still);
				AddMoves(Crawl, Ways);
				return MakeMoveBlendSpace(FString::Printf(TEXT("BS_%s_%s"), *Clips.Name, Move), Skeleton, Crawl, Ways.Last().Speed);
			};
			OutStyle.ProneMove = MakeCrawl(TEXT("Prone"), OutStyle.Low.ProneIdle, OutStyle.Low.ProneCrawl);
			OutStyle.LowCrawl = OutStyle.Low.LowIdle ? MakeCrawl(TEXT("Crawl"), OutStyle.Low.LowIdle, OutStyle.Low.LowCrawl) : nullptr;
		}
		bOk &= OutStyle.ProneMove != nullptr && (OutStyle.LowCrawl != nullptr) == Clips.IsArmed();
		bOk &= OutStyle.StandMove && OutStyle.Run.IsWhole() && OutStyle.Fall.IsWhole();
		if (!Clips.IsArmed())
		{
			return bOk;
		}

		OutStyle.AimPose = Aim.Aim;
		OutStyle.CrouchedAimPose = Aim.CrouchedAim;
		OutStyle.AimOffset = Aim.Look;
		bOk &= OutStyle.CrouchedAimPose && OutStyle.AimOffset;
		if (OutStyle.AimPose)
		{
			const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
			const FTransform Right = GetClipBoneInComponentSpace(*OutStyle.AimPose, Bones, RightHandBone);
			const FTransform Left = GetClipBoneInComponentSpace(*OutStyle.AimPose, Bones, LeftHandBone);
			OutStyle.LeftHandInRightHand = Left.GetRelativeTransform(Right).GetLocation();
			UE_LOG(LogIronveilContent, Display, TEXT("  %s: left hand at %s in the right hand's space."), *Clips.Name, *OutStyle.LeftHandInRightHand.ToCompactString());
		}
		return bOk;
	}

	/** Where the graph's clips take the head, for the shapes that shots hit. */
	bool MeasureHitPlaces(const USkeleton& Skeleton, const UBlendSpace* CrouchMove, const TArray<FHoldStyleAssets>& Styles)
	{
		TArray<IronveilHitPlacesContent::FStyle> Clips;
		for (const FHoldStyleAssets& Style : Styles)
		{
			Clips.Add({ Style.Name, Style.StandMove, CrouchMove, Style.ProneMove, Style.LowCrawl, Style.Run, Style.Fall, Style.Low, Style.AimPose, Style.CrouchedAimPose, Style.AimOffset });
		}
		return IronveilHitPlacesContent::Build(Skeleton, Clips, UpperBodyBlendDepth);
	}
}

UIronveilContentCommandlet::UIronveilContentCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UIronveilContentCommandlet::Main(const FString& Params)
{
	// -WeaponEffectsOnly: the flashes, puffs, marks and the burst alone, without rebuilding the animations.
	if (Params.Contains(TEXT("-WeaponEffectsOnly")))
	{
		return IronveilWeaponEffectsContent::Build() ? 0 : 1;
	}
	// -DropSoundsOnly: the sounds of the jump from the plane alone.
	if (Params.Contains(TEXT("-DropSoundsOnly")))
	{
		return IronveilDropSoundsContent::Build() ? 0 : 1;
	}
	USkeleton* Skeleton = LoadObject<USkeleton>(nullptr, SkeletonPath);
	if (!Skeleton)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Missing %s; copy Epic's mannequin pack to Content/Characters first."), SkeletonPath);
		return 1;
	}
	UBlendSpace* CrouchMove = MakeCrouchBlendSpace(Skeleton);
	const TArray<FMoveClip> Fighting = IronveilStanceAnimations::BuildFighting(Skeleton);
	bool bOk = CrouchMove != nullptr;

	// The hold styles, in the order the body's graph blends them (FWeaponPresentation::HoldStyle names a weapon's).
	TArray<FHoldStyleAssets> Styles;
	for (const FHoldStyleClips& Clips : { FHoldStyleClips{ TEXT("Rifle"), IronveilRunAnimations::ECarry::Long },
		FHoldStyleClips{ TEXT("Pistol"), IronveilRunAnimations::ECarry::Short },
		FHoldStyleClips{ UIronveilAnimInstance::UnarmedHoldStyle.ToString(), IronveilRunAnimations::ECarry::Free } })
	{
		bOk &= BuildHoldStyle(Clips, Skeleton, Fighting, Styles.AddDefaulted_GetRef());
	}
	bOk = bOk && MakeBodyAnimBlueprint(Skeleton, CrouchMove, Styles) != nullptr;
	bOk = bOk && MeasureHitPlaces(*Skeleton, CrouchMove, Styles);
	bOk &= IronveilProceduralAnimations::Build(Skeleton);
	bOk &= IronveilFireAnimations::Build(Skeleton);
	bOk &= IronveilDeathAnimations::Build(Skeleton);
	bOk &= IronveilReloadAnimations::Build(Skeleton);
	bOk &= IronveilLobbyAnimations::Build(Skeleton);

	// -AnimationsOnly: the body's clips and graph alone.
	if (!Params.Contains(TEXT("-AnimationsOnly")))
	{
		bOk &= IronveilWeaponEffectsContent::Build();
		bOk &= IronveilWeaponSoundsContent::Build();
		bOk &= IronveilDropSoundsContent::Build();
	}

	UE_LOG(LogIronveilContent, Display, TEXT("IronveilContent %s."), bOk ? TEXT("finished") : TEXT("FAILED"));
	return bOk ? 0 : 1;
}

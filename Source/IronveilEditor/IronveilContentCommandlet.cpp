#include "IronveilContentCommandlet.h"

#include "AnimGraphNode_BlendListByBool.h"
#include "AnimGraphNode_BlendListByInt.h"
#include "AnimGraphNode_BlendSpacePlayer.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_ModifyBone.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_RotationOffsetBlendSpace.h"
#include "AnimGraphNode_SaveCachedPose.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_Slot.h"
#include "AnimGraphNode_TwoBoneIK.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "BoneControllers/AnimNode_ModifyBone.h"
#include "BoneControllers/AnimNode_TwoBoneIK.h"
#include "Animation/AimOffsetBlendSpace.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Animation/Skeleton.h"
#include "Characters/IronveilAnimInstance.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Factories/AnimBlueprintFactory.h"
#include "Factories/AnimMontageFactory.h"
#include "HAL/FileManager.h"
#include "IronveilEditorAssets.h"
#include "IronveilProceduralAnimations.h"
#include "IronveilWeaponEffectsContent.h"
#include "IronveilWeaponFinishContent.h"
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
	const FString MannequinAnims = TEXT("/Game/Characters/Mannequins/Anims");
	const TCHAR* SkeletonPath = TEXT("/Game/Characters/Mannequins/Meshes/SK_Mannequin.SK_Mannequin");

	/** The engine's MoverExamples plugin ships crouch clips for the same mannequin rig; its content is mounted read-only. */
	const TCHAR* MoverExamplesRoot = TEXT("/MoverExamples/");
	const FString MoverCrouchFolder = TEXT("/MoverExamples/Characters/Mannequins/Animations/Manny");

	// Clips sit at the speeds they were authored for (measured from their root motion), so the feet match the ground
	// at any blend: aiming (300) walks, normal movement (500) is mostly jog, and sprinting (850) plays the jog faster
	// (UIronveilAnimInstance::MovePlayRate).
	constexpr float WalkSampleSpeed = 300.f;
	constexpr float JogSampleSpeed = 620.f;
	constexpr float CrouchSampleSpeed = 300.f;
	/** The crawl clips play at their natural rate at the prone speed (UIronveilCharacterMovementComponent::ProneSpeed). */
	constexpr float ProneSampleSpeed = 100.f;
	/** Getting down and up: long enough to read as the body going down, short enough to stay responsive. */
	constexpr float ProneBlendTime = 0.4f;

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

	struct FDirectionalClip
	{
		const TCHAR* Suffix;
		float Direction;
	};

	const FDirectionalClip EightWayClips[] = {
		{ TEXT("Fwd"), 0.f }, { TEXT("Fwd_Right"), 45.f }, { TEXT("Right"), 90.f }, { TEXT("Bwd_Right"), 135.f },
		{ TEXT("Bwd"), 180.f }, { TEXT("Bwd_Left"), -135.f }, { TEXT("Left"), -90.f }, { TEXT("Fwd_Left"), -45.f },
	};

	const FDirectionalClip FourWayClips[] = {
		{ TEXT("Fwd"), 0.f }, { TEXT("Right"), 90.f }, { TEXT("Bwd"), 180.f }, { TEXT("Left"), -90.f },
	};

	/**
	 * One hold style's clips in Epic's mannequin pack (the rifle and pistol aim folders are named slightly
	 * differently). Without an aim folder it is the free-hands style: movement only, nothing held up.
	 */
	struct FHoldStyleClips
	{
		FString Name;
		FString AimFolder;

		bool IsArmed() const { return !AimFolder.IsEmpty(); }
	};

	struct FMoveSample
	{
		UAnimSequence* Clip = nullptr;
		float Direction = 0.f;
		float Speed = 0.f;
	};

	template <typename AssetT>
	AssetT* LoadAsset(const FString& PackageName)
	{
		const FString ObjectPath = PackageName + TEXT(".") + FPackageName::GetShortName(PackageName);
		AssetT* Asset = LoadObject<AssetT>(nullptr, *ObjectPath);
		if (!Asset)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Missing source asset %s."), *ObjectPath);
		}
		return Asset;
	}

	UPackage* MakeFreshPackage(const FString& PackageName)
	{
		return IronveilEditorAssets::MakeFreshPackage(PackageName, FPackageName::GetAssetPackageExtension());
	}

	using IronveilEditorAssets::SaveAsset;

	void LogClipMotion(const UAnimSequence* Clip)
	{
		const double Length = Clip->GetPlayLength();
		const FTransform Motion = Clip->ExtractRootMotionFromRange(0.0, Length, FAnimExtractContext());
		const double Distance = Motion.GetTranslation().Size2D();
		UE_LOG(LogIronveilContent, Display, TEXT("  %s: %.2f s, root motion %.1f cm (%.0f cm/s)"), *Clip->GetName(), Length, Distance,
			Length > 0.0 ? Distance / Length : 0.0);
	}

	UAnimSequence* ImportCrouchClip(const FString& ClipName, USkeleton* Skeleton)
	{
		UAnimSequence* Source = LoadAsset<UAnimSequence>(MoverCrouchFolder / ClipName);
		UPackage* Package = Source ? MakeFreshPackage(OutputRoot / TEXT("Crouch") / ClipName) : nullptr;
		if (!Package)
		{
			return nullptr;
		}

		UAnimSequence* Copy = DuplicateObject<UAnimSequence>(Source, Package, *ClipName);
		Copy->SetFlags(RF_Public | RF_Standalone);
		// The two skeletons are the same rig, so tracks map across by bone name.
		if (!Copy->ReplaceSkeleton(Skeleton))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Could not move %s onto %s."), *ClipName, *Skeleton->GetName());
			return nullptr;
		}
		Copy->SetPreviewMesh(nullptr, /*bMarkAsDirty*/ false);
#if WITH_EDITORONLY_DATA
		// The import record points at the plugin's source file, which this copy was never imported from.
		Copy->AssetImportData = nullptr;
#endif
		LogClipMotion(Copy);
		return SaveAsset(Copy) ? Copy : nullptr;
	}

	UBlendSpace* MakeMoveBlendSpace(const FString& Name, USkeleton* Skeleton, const TArray<FMoveSample>& Samples, float MaxSpeed)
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
		BlendSpace->InterpolationParam[0].InterpolationTime = 0.15f;
		BlendSpace->InterpolationParam[1].InterpolationTime = 0.1f;

		bool bAllAdded = true;
		for (const FMoveSample& Sample : Samples)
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
	void AddIdleRow(TArray<FMoveSample>& Samples, UAnimSequence* Idle)
	{
		for (const float Direction : { -180.f, -135.f, -90.f, -45.f, 0.f, 45.f, 90.f, 135.f, 180.f })
		{
			Samples.Add({ Idle, Direction, 0.f });
		}
	}

	template <int32 N>
	bool AddDirectionalRow(TArray<FMoveSample>& Samples, const FString& ClipPrefix, const FDirectionalClip (&Clips)[N], float Speed,
		TFunctionRef<UAnimSequence*(const FString&)> LoadClip)
	{
		bool bAllFound = true;
		for (const FDirectionalClip& Entry : Clips)
		{
			UAnimSequence* Clip = LoadClip(ClipPrefix + Entry.Suffix);
			bAllFound &= Clip != nullptr;
			Samples.Add({ Clip, Entry.Direction, Speed });
			// Straight back sits at both ends of the wrapped direction axis.
			if (Entry.Direction == 180.f)
			{
				Samples.Add({ Clip, -180.f, Speed });
			}
		}
		return bAllFound;
	}

	/** Crouched movement for every hold style (the weapon pose is laid over the upper body): idle plus four directions. */
	UBlendSpace* MakeCrouchBlendSpace(USkeleton* Skeleton)
	{
		TArray<FMoveSample> Samples;
		UAnimSequence* Idle = ImportCrouchClip(TEXT("MM_Unarmed_Crouch_Idle"), Skeleton);
		AddIdleRow(Samples, Idle);
		const bool bAllFound = AddDirectionalRow(Samples, TEXT("MM_Unarmed_Crouch_Walk_"), FourWayClips, CrouchSampleSpeed,
			[Skeleton](const FString& ClipName) { return ImportCrouchClip(ClipName, Skeleton); });
		return (Idle && bAllFound) ? MakeMoveBlendSpace(TEXT("BS_Crouch_Move"), Skeleton, Samples, CrouchSampleSpeed) : nullptr;
	}

	UAnimMontage* MakeMontage(const FString& Name, UAnimSequence* Clip, USkeleton* Skeleton)
	{
		UPackage* Package = Clip ? MakeFreshPackage(OutputRoot / Name) : nullptr;
		if (!Package)
		{
			return nullptr;
		}
		UAnimMontageFactory* Factory = NewObject<UAnimMontageFactory>();
		Factory->SourceAnimation = Clip;
		Factory->TargetSkeleton = Skeleton;
		UAnimMontage* Montage = Cast<UAnimMontage>(Factory->FactoryCreateNew(UAnimMontage::StaticClass(), Package, *Name,
			RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));
		if (!Montage)
		{
			return nullptr;
		}
		Montage->BlendIn.SetBlendTime(0.1f);
		Montage->BlendOut.SetBlendTime(0.2f);
		return SaveAsset(Montage) ? Montage : nullptr;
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
		UBlendSpace* StandMove = nullptr;
		/** Lying down: still, or crawling (the clip holds the weapon itself). */
		UBlendSpace* ProneMove = nullptr;
		UAnimSequence* FallLoop = nullptr;
		/** The weapon held up to aim: the upper body's pose while not sprinting. None with the hands free. */
		UAnimSequence* AimPose = nullptr;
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

	/** A "blend poses by int" with one input per hold style, picked by HoldStyleIndex and eased between. */
	UAnimGraphNode_BlendListByInt* AddHoldStyleBlend(FGraphBuilder& Build, int32 X, int32 Y, int32 StyleCount)
	{
		UAnimGraphNode_BlendListByInt* Blend = Build.Add<UAnimGraphNode_BlendListByInt>(X, Y, [](UAnimGraphNode_BlendListByInt&) {});
		auto CountInputs = [Blend]()
		{
			return Blend->Pins.FilterByPredicate([](const UEdGraphPin* Pin)
			{
				return Pin->Direction == EGPD_Input && Pin->PinName.ToString().StartsWith(TEXT("BlendPose_"));
			}).Num();
		};
		while (CountInputs() < StyleCount)
		{
			Blend->AddPinToBlendList();
		}
		for (int32 Index = 0; Index < StyleCount; ++Index)
		{
			SetPinDefault(Build, Blend, *FString::Printf(TEXT("BlendTime_%d"), Index), FString::SanitizeFloat(HoldStyleBlendTime));
		}
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, HoldStyleIndex), X - 250, Y - 100), Build.Pin(Blend, TEXT("ActiveChildIndex")));
		return Blend;
	}

	/**
	 * ABP_IronveilBody, the body's graph, left to right:
	 * - per hold style, the legs: standing, crouched or prone movement (blend spaces by speed and direction), or the fall
	 *   loop in the air; the hold style in use eased in;
	 * - per hold style, the upper body: the weapon held up, or carried at the run while sprinting (the moving body's
	 *   own arms, as with the hands free); the montage slot, so fire and reload move the arms only;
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
			UAnimGraphNode_BlendSpacePlayer* Stand = Build.Add<UAnimGraphNode_BlendSpacePlayer>(-3600, Y, [&Style](UAnimGraphNode_BlendSpacePlayer& Node)
			{
				Node.SetAnimationAsset(Style.StandMove);
			});
			Build.SetPinShown(*Stand, TEXT("PlayRate"), true);
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, Direction), -3900, Y), Build.Pin(Stand, TEXT("X")));
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, Speed), -3900, Y + 60), Build.Pin(Stand, TEXT("Y")));
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, MovePlayRate), -3900, Y + 120), Build.Pin(Stand, TEXT("PlayRate")));

			UAnimGraphNode_BlendSpacePlayer* Crouch = Build.Add<UAnimGraphNode_BlendSpacePlayer>(-3600, Y + 220, [CrouchMove](UAnimGraphNode_BlendSpacePlayer& Node)
			{
				Node.SetAnimationAsset(CrouchMove);
			});
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, Direction), -3900, Y + 220), Build.Pin(Crouch, TEXT("X")));
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, Speed), -3900, Y + 280), Build.Pin(Crouch, TEXT("Y")));

			UAnimGraphNode_BlendListByBool* Ground = Build.Add<UAnimGraphNode_BlendListByBool>(-3200, Y + 100, [](UAnimGraphNode_BlendListByBool&) {});
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, bIsCrouched), -3400, Y - 60), Build.Pin(Ground, TEXT("bActiveValue")));
			Build.Connect(Build.PoseOut(Crouch), Build.Pin(Ground, TEXT("BlendPose_0")));
			Build.Connect(Build.PoseOut(Stand), Build.Pin(Ground, TEXT("BlendPose_1")));

			// Lying down is a deeper crouch: it takes over from the crouched or standing movement, easing the body down.
			UAnimGraphNode_BlendSpacePlayer* Prone = Build.Add<UAnimGraphNode_BlendSpacePlayer>(-3600, Y + 440, [&Style](UAnimGraphNode_BlendSpacePlayer& Node)
			{
				Node.SetAnimationAsset(Style.ProneMove);
			});
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, Direction), -3900, Y + 440), Build.Pin(Prone, TEXT("X")));
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, Speed), -3900, Y + 500), Build.Pin(Prone, TEXT("Y")));
			UAnimGraphNode_BlendListByBool* LyingDown = Build.Add<UAnimGraphNode_BlendListByBool>(-3050, Y + 250, [](UAnimGraphNode_BlendListByBool&) {});
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, bIsProne), -3250, Y + 180), Build.Pin(LyingDown, TEXT("bActiveValue")));
			Build.Connect(Build.PoseOut(Prone), Build.Pin(LyingDown, TEXT("BlendPose_0")));
			Build.Connect(Build.PoseOut(Ground), Build.Pin(LyingDown, TEXT("BlendPose_1")));
			for (const TCHAR* BlendTimePin : { TEXT("BlendTime_0"), TEXT("BlendTime_1") })
			{
				SetPinDefault(Build, LyingDown, BlendTimePin, FString::SanitizeFloat(ProneBlendTime));
			}

			UAnimGraphNode_SequencePlayer* Fall = Build.Add<UAnimGraphNode_SequencePlayer>(-3200, Y + 350, [&Style](UAnimGraphNode_SequencePlayer& Node)
			{
				Node.SetAnimationAsset(Style.FallLoop);
			});
			UAnimGraphNode_BlendListByBool* Air = Build.Add<UAnimGraphNode_BlendListByBool>(-2900, Y + 150, [](UAnimGraphNode_BlendListByBool&) {});
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, bIsInAir), -3100, Y - 20), Build.Pin(Air, TEXT("bActiveValue")));
			Build.Connect(Build.PoseOut(Fall), Build.Pin(Air, TEXT("BlendPose_0")));
			Build.Connect(Build.PoseOut(LyingDown), Build.Pin(Air, TEXT("BlendPose_1")));
			Build.Connect(Build.PoseOut(Air), Build.Pin(Legs, *FString::Printf(TEXT("BlendPose_%d"), Index)));
		}

		// The moving body feeds the base of the layered blend and the upper body while sprinting, so it is shared.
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

		// Upper body: each weapon held up, or carried at the run while sprinting; the moving body's own with free hands.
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
			UAnimGraphNode_SequencePlayer* AimPose = Build.Add<UAnimGraphNode_SequencePlayer>(-2900, Y + 150, [&Style](UAnimGraphNode_SequencePlayer& Node)
			{
				Node.SetAnimationAsset(Style.AimPose);
			});
			UAnimGraphNode_BlendListByBool* SprintOrAim = Build.Add<UAnimGraphNode_BlendListByBool>(-2600, Y + 50, [](UAnimGraphNode_BlendListByBool&) {});
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, bIsSprinting), -2850, Y - 100), Build.Pin(SprintOrAim, TEXT("bActiveValue")));
			Build.Connect(Build.PoseOut(UseCached(Locomotion, -2900, Y)), Build.Pin(SprintOrAim, TEXT("BlendPose_0")));
			Build.Connect(Build.PoseOut(AimPose), Build.Pin(SprintOrAim, TEXT("BlendPose_1")));
			Build.Connect(Build.PoseOut(SprintOrAim), StyleInput);
		}

		UAnimGraphNode_Slot* Slot = Build.Add<UAnimGraphNode_Slot>(-1800, 300, [](UAnimGraphNode_Slot& Node)
		{
			Node.Node.SlotName = FAnimSlotGroup::DefaultSlotName;
		});
		Build.Connect(Build.PoseOut(StylePose), Build.Pin(Slot, TEXT("Source")));

		// The upper body feeds two layers below, so it is evaluated once and shared.
		UAnimGraphNode_SaveCachedPose* WeaponPose = Build.Add<UAnimGraphNode_SaveCachedPose>(-1500, 300, [](UAnimGraphNode_SaveCachedPose& Node)
		{
			Node.CacheName = TEXT("WeaponUpperBody");
		});
		Build.Connect(Build.PoseOut(Slot), Build.Pin(WeaponPose, TEXT("Pose")));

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
			Build.Connect(Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, UpperBodyWeight), -550, Y + 180), Build.Pin(AimOffset, TEXT("Alpha")));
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

		Build.Connect(Build.PoseOut(LeftHand), Build.Pin(Root, TEXT("Result")));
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

	/** Loads one hold style's clips, makes its movement blend space and, for a weapon, its fire and reload montages. */
	bool BuildHoldStyle(const FHoldStyleClips& Clips, USkeleton* Skeleton, FHoldStyleAssets& OutStyle)
	{
		const FString Folder = MannequinAnims / Clips.Name;
		OutStyle.Name = *Clips.Name;
		bool bOk = true;

		// Weapons idle with the weapon up; free hands with the plain idle.
		UAnimSequence* Idle = Clips.IsArmed()
			? LoadAsset<UAnimSequence>(Folder / FString::Printf(TEXT("MF_%s_Idle_ADS"), *Clips.Name))
			: LoadAsset<UAnimSequence>(Folder / TEXT("MM_Idle"));
		TArray<FMoveSample> Samples;
		AddIdleRow(Samples, Idle);
		auto LoadClip = [](const FString& Path) { return LoadAsset<UAnimSequence>(Path); };
		bOk &= Idle != nullptr;
		bOk &= AddDirectionalRow(Samples, Folder / TEXT("Walk") / FString::Printf(TEXT("MF_%s_Walk_"), *Clips.Name), EightWayClips, WalkSampleSpeed, LoadClip);
		bOk &= AddDirectionalRow(Samples, Folder / TEXT("Jog") / FString::Printf(TEXT("MF_%s_Jog_"), *Clips.Name), EightWayClips, JogSampleSpeed, LoadClip);
		for (const FMoveSample& Sample : Samples)
		{
			if (Sample.Clip && Sample.Direction == 0.f && Sample.Speed > 0.f)
			{
				LogClipMotion(Sample.Clip);
			}
		}
		OutStyle.StandMove = bOk ? MakeMoveBlendSpace(FString::Printf(TEXT("BS_%s_Move"), *Clips.Name), Skeleton, Samples, JogSampleSpeed) : nullptr;
		// Lying down: still at rest, crawling at the prone speed in every direction.
		const IronveilProceduralAnimations::FProneClips Prone = Idle
			? IronveilProceduralAnimations::BuildProne(Skeleton, Clips.Name, *Idle, Clips.IsArmed())
			: IronveilProceduralAnimations::FProneClips();
		if (Prone.Idle && Prone.Crawl)
		{
			TArray<FMoveSample> ProneSamples;
			AddIdleRow(ProneSamples, Prone.Idle);
			for (const FDirectionalClip& Entry : EightWayClips)
			{
				ProneSamples.Add({ Prone.Crawl, Entry.Direction, ProneSampleSpeed });
				if (Entry.Direction == 180.f)
				{
					ProneSamples.Add({ Prone.Crawl, -180.f, ProneSampleSpeed });
				}
			}
			OutStyle.ProneMove = MakeMoveBlendSpace(FString::Printf(TEXT("BS_%s_Prone"), *Clips.Name), Skeleton, ProneSamples, ProneSampleSpeed);
		}
		bOk &= OutStyle.ProneMove != nullptr;
		OutStyle.FallLoop = Clips.IsArmed()
			? LoadAsset<UAnimSequence>(Folder / TEXT("Jump") / FString::Printf(TEXT("MM_%s_Jump_Fall_Loop"), *Clips.Name))
			: LoadAsset<UAnimSequence>(Folder / TEXT("Jump") / TEXT("MM_Fall_Loop"));
		bOk &= OutStyle.StandMove && OutStyle.FallLoop;
		if (!Clips.IsArmed())
		{
			return bOk;
		}

		OutStyle.AimPose = Idle;
		OutStyle.AimOffset = LoadAsset<UBlendSpace>(Folder / Clips.AimFolder / FString::Printf(TEXT("AO_%s"), *Clips.Name));
		bOk &= OutStyle.AimOffset != nullptr;
		if (OutStyle.AimPose)
		{
			const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
			const FTransform Right = GetClipBoneInComponentSpace(*OutStyle.AimPose, Bones, RightHandBone);
			const FTransform Left = GetClipBoneInComponentSpace(*OutStyle.AimPose, Bones, LeftHandBone);
			OutStyle.LeftHandInRightHand = Left.GetRelativeTransform(Right).GetLocation();
			UE_LOG(LogIronveilContent, Display, TEXT("  %s: left hand at %s in the right hand's space."), *Clips.Name, *OutStyle.LeftHandInRightHand.ToCompactString());
		}
		for (const TCHAR* Action : { TEXT("Fire"), TEXT("Reload") })
		{
			UAnimSequence* Clip = LoadAsset<UAnimSequence>(Folder / FString::Printf(TEXT("MM_%s_%s"), *Clips.Name, Action));
			bOk &= MakeMontage(FString::Printf(TEXT("AM_%s_%s"), *Clips.Name, Action), Clip, Skeleton) != nullptr;
		}
		return bOk;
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
	// -WeaponFinishOnly: the sample weapons' finish alone, without rebuilding the animations.
	if (Params.Contains(TEXT("-WeaponFinishOnly")))
	{
		return IronveilWeaponFinishContent::Build() ? 0 : 1;
	}
	USkeleton* Skeleton = LoadObject<USkeleton>(nullptr, SkeletonPath);
	if (!Skeleton)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Missing %s; copy Epic's mannequin pack to Content/Characters first."), SkeletonPath);
		return 1;
	}
	const FString MoverContent = FPaths::EnginePluginsDir() / TEXT("Experimental/MoverExamples/Content/");
	if (!IFileManager::Get().DirectoryExists(*MoverContent))
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Missing %s (the engine's MoverExamples plugin content)."), *MoverContent);
		return 1;
	}
	FPackageName::RegisterMountPoint(MoverExamplesRoot, MoverContent);

	UBlendSpace* CrouchMove = MakeCrouchBlendSpace(Skeleton);
	bool bOk = CrouchMove != nullptr;

	// The hold styles, in the order the body's graph blends them (FWeaponPresentation::HoldStyle names a weapon's).
	TArray<FHoldStyleAssets> Styles;
	for (const FHoldStyleClips& Clips : { FHoldStyleClips{ TEXT("Rifle"), TEXT("AIM") }, FHoldStyleClips{ TEXT("Pistol"), TEXT("Aim") },
		FHoldStyleClips{ UIronveilAnimInstance::UnarmedHoldStyle.ToString(), FString() } })
	{
		bOk &= BuildHoldStyle(Clips, Skeleton, Styles.AddDefaulted_GetRef());
	}
	bOk = bOk && MakeBodyAnimBlueprint(Skeleton, CrouchMove, Styles) != nullptr;
	FPackageName::UnRegisterMountPoint(MoverExamplesRoot, MoverContent);
	bOk &= IronveilProceduralAnimations::Build(Skeleton);

	bOk &= IronveilWeaponEffectsContent::Build();
	bOk &= IronveilWeaponFinishContent::Build();
	bOk &= IronveilWeaponSoundsContent::Build();

	UE_LOG(LogIronveilContent, Display, TEXT("IronveilContent %s."), bOk ? TEXT("finished") : TEXT("FAILED"));
	return bOk ? 0 : 1;
}

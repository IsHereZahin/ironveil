#include "IronveilContentCommandlet.h"

#include "AnimGraphNode_BlendListByBool.h"
#include "AnimGraphNode_BlendListByInt.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_ModifyBone.h"
#include "AnimGraphNode_RetargetPoseFromMesh.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_RotationOffsetBlendSpace.h"
#include "AnimGraphNode_SaveCachedPose.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_Slot.h"
#include "AnimGraphNode_TwoBoneIK.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "BoneControllers/AnimNode_ModifyBone.h"
#include "BoneControllers/AnimNode_TwoBoneIK.h"
#include "AnimNodes/AnimNode_RetargetPoseFromMesh.h"
#include "Animation/AimOffsetBlendSpace.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Characters/IronveilAnimInstance.h"
#include "Characters/IronveilCharacter.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/Texture.h"
#include "Factories/AnimBlueprintFactory.h"
#include "Factories/AnimMontageFactory.h"
#include "IronveilEditorAssets.h"
#include "IronveilWeaponEffectsContent.h"
#include "IronveilWeaponSoundsContent.h"
#include "K2Node.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "LODUtilities.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Misc/PackageName.h"
#include "Retargeter/IKRetargeter.h"
#include "UObject/Package.h"

namespace
{
	const FString OutputRoot = TEXT("/Game/Characters/Animations");
	const FString HeroRoot = TEXT("/Game/Characters/Hero");
	const FString MannequinAnims = TEXT("/Game/Characters/Mannequins/Anims");
	const TCHAR* SkeletonPath = TEXT("/Game/Characters/Mannequins/Meshes/SK_Mannequin.SK_Mannequin");

	// From Epic's Game Animation Sample (Tools/ImportGameAnimationSample.ps1).
	const TCHAR* RetargeterPath = TEXT("/Game/Characters/UE5_Mannequins/Rigs/RTG_UEFN_to_UE5_Mannequin.RTG_UEFN_to_UE5_Mannequin");
	const TCHAR* PawnInterfacePath = TEXT("/Game/Blueprints/BPI_SandboxCharacter_Pawn.BPI_SandboxCharacter_Pawn_C");
	const TCHAR* PropertiesStructPath = TEXT("/Game/Blueprints/Data/S_CharacterPropertiesForAnimation.S_CharacterPropertiesForAnimation");
	/** The interface function the sample's anim blueprint calls on its pawn every frame. */
	const FName PropertiesFunctionName = TEXT("Get_PropertiesForAnimation");
	/** The hero's variable holding the answer; AIronveilCharacter::RefreshLocomotionProperties finds it by this name. */
	const FName PropertiesVariableName = TEXT("LocomotionProperties");

	// The realistic body: the "Quantum Modular Character Free Sample" soldier from Fab (Tools/ImportQuantumCharacter.ps1).
	// Without it the hero keeps the mannequins.
	const TCHAR* SoldierMeshPath = TEXT("/Game/QuantumCharacter/Mesh/SKM_QuantumCharacter.SKM_QuantumCharacter");
	const FString SoldierRoot = TEXT("/Game/QuantumCharacter/");
	/** The mannequin whose sockets the weapons are fitted to; the soldier shares its rig. */
	const TCHAR* MannyMeshPath = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple");
	/** Sockets the game attaches to (AIronveilWeapon::HandSocket). */
	const FName BodySockets[] = { TEXT("HandGrip_R") };

	/** One generated level of detail: its share of the full mesh's triangles, and the screen size it starts at. */
	struct FSoldierLOD
	{
		float TrianglePercent;
		float ScreenSize;
	};
	// The full soldier is about 100k vertices, far too many for sixteen characters on a phone: three reduced levels
	// without the finger and toe detail bones, and phones never draw the full one (SoldierMobileMinLOD).
	const FSoldierLOD SoldierLODs[] = { { 0.30f, 0.6f }, { 0.12f, 0.3f }, { 0.05f, 0.15f } };
	constexpr int32 SoldierMobileMinLOD = 1;
	/** The soldier's textures are 4K; this keeps packages small and is plenty for a character on any screen. */
	constexpr int32 SoldierMaxTextureSize = 1024;

	/**
	 * Where the upper-body weapon pose takes over from the motion-matched body. It eases in over UpperBodyBlendDepth
	 * spine bones, so when the hips face away from the view (turning on the spot, strafing) the difference is shared up
	 * the spine as a person twists, instead of folding at one joint.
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

	/** One weapon's clips in Epic's mannequin pack; the rifle and pistol folders are named slightly differently. */
	struct FWeaponClipSet
	{
		FString Name;
		FString AimFolder;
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

	/** One hold style: a weapon's clips from Epic's mannequin pack. */
	struct FHoldStyleAssets
	{
		FName Name;
		/** The weapon held up to aim: the upper body's pose while not sprinting. */
		UAnimSequence* AimPose = nullptr;
		/** The weapon carried at a run: the upper body's motion while sprinting. */
		UAnimSequence* RunPose = nullptr;
		UBlendSpace* AimOffset = nullptr;
		/** Where the left hand holds the weapon, in the right hand's space (measured from AimPose). */
		FVector LeftHandInRightHand = FVector::ZeroVector;

		bool IsComplete() const { return AimPose && RunPose && AimOffset; }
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
	 * - the whole body, copied from the motion-matching driver through the retargeter;
	 * - per hold style, the weapon held up (or carried, while sprinting); the hold style in use eased in; the montage
	 *   slot, so fire and reload move the arms only;
	 * - that upper body laid over the moving body from spine_01, with the left arm on its own layer so it can hang free
	 *   while the weapon changes;
	 * - the hold style's aim offset for looking up and down;
	 * - the right hand turned and placed by IK when it reaches to where a weapon is carried (UWeaponCarryComponent);
	 * - the left hand kept on the weapon by IK.
	 */
	UAnimBlueprint* MakeBodyAnimBlueprint(USkeleton* Skeleton, UIKRetargeter* Retargeter, const TArray<FHoldStyleAssets>& Styles)
	{
		const FString Name = TEXT("ABP_IronveilBody");
		UPackage* Package = (Retargeter && !Styles.IsEmpty()) ? MakeFreshPackage(OutputRoot / Name) : nullptr;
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

		// The whole body, from the motion-matching driver. The node's settings are private to its editor class.
		UAnimGraphNode_RetargetPoseFromMesh* Retarget = Build.Add<UAnimGraphNode_RetargetPoseFromMesh>(-2400, -300, [Retargeter, &Build](UAnimGraphNode_RetargetPoseFromMesh& Node)
		{
			if (FAnimNode_RetargetPoseFromMesh* Settings = Build.Settings<FAnimNode_RetargetPoseFromMesh>(Node))
			{
				Settings->RetargetFrom = ERetargetSourceMode::CustomSkeletalMeshComponent;
				Settings->IKRetargeterAsset = Retargeter;
			}
		});
		Retarget->ReconstructNode();
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, LocomotionSource), -2700, -250), Build.Pin(Retarget, TEXT("SourceMeshComponent")));

		// Upper body: each style's weapon held up, or carried while sprinting; the style in hand; the montage slot.
		UAnimGraphNode_BlendListByInt* StylePose = AddHoldStyleBlend(Build, -2100, 300, StyleCount);
		for (int32 Index = 0; Index < StyleCount; ++Index)
		{
			const FHoldStyleAssets& Style = Styles[Index];
			const int32 Y = 200 + Index * 500;
			UAnimGraphNode_SequencePlayer* RunPose = Build.Add<UAnimGraphNode_SequencePlayer>(-3000, Y, [&Style](UAnimGraphNode_SequencePlayer& Node)
			{
				Node.SetAnimationAsset(Style.RunPose);
			});
			UAnimGraphNode_SequencePlayer* AimPose = Build.Add<UAnimGraphNode_SequencePlayer>(-3000, Y + 200, [&Style](UAnimGraphNode_SequencePlayer& Node)
			{
				Node.SetAnimationAsset(Style.AimPose);
			});
			UAnimGraphNode_BlendListByBool* SprintOrAim = Build.Add<UAnimGraphNode_BlendListByBool>(-2600, Y + 50, [](UAnimGraphNode_BlendListByBool&) {});
			Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, bIsSprinting), -2850, Y - 100), Build.Pin(SprintOrAim, TEXT("bActiveValue")));
			Build.Connect(Build.PoseOut(RunPose), Build.Pin(SprintOrAim, TEXT("BlendPose_0")));
			Build.Connect(Build.PoseOut(AimPose), Build.Pin(SprintOrAim, TEXT("BlendPose_1")));
			Build.Connect(Build.PoseOut(SprintOrAim), Build.Pin(StylePose, *FString::Printf(TEXT("BlendPose_%d"), Index)));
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
		auto UseCached = [&Build](UAnimGraphNode_SaveCachedPose* Saved, int32 X, int32 Y)
		{
			return Build.Add<UAnimGraphNode_UseCachedPose>(X, Y, [Saved](UAnimGraphNode_UseCachedPose& Node)
			{
				Node.SaveCachedPoseNode = Saved;
			});
		};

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
		Build.Connect(Build.PoseOut(Retarget), Build.Pin(Layered, TEXT("BasePose")));
		Build.Connect(Build.PoseOut(UseCached(WeaponPose, -1300, 150)), Build.Pin(Layered, TEXT("BlendPoses_0")));
		Build.Connect(Build.PoseOut(UseCached(WeaponPose, -1300, 350)), Build.Pin(Layered, TEXT("BlendPoses_1")));
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, LeftArmWeaponWeight), -1300, 500), Build.Pin(Layered, TEXT("BlendWeights_1")));

		// Look up and down with the style in hand's aim offset, each applied to the same body.
		UAnimGraphNode_SaveCachedPose* BodyPose = Build.Add<UAnimGraphNode_SaveCachedPose>(-700, 0, [](UAnimGraphNode_SaveCachedPose& Node)
		{
			Node.CacheName = TEXT("BodyWithWeapon");
		});
		Build.Connect(Build.PoseOut(Layered), Build.Pin(BodyPose, TEXT("Pose")));
		UAnimGraphNode_BlendListByInt* Aim = AddHoldStyleBlend(Build, 0, 0, StyleCount);
		for (int32 Index = 0; Index < StyleCount; ++Index)
		{
			const int32 Y = Index * 300;
			UAnimGraphNode_RotationOffsetBlendSpace* AimOffset = Build.Add<UAnimGraphNode_RotationOffsetBlendSpace>(-300, Y, [&Styles, Index](UAnimGraphNode_RotationOffsetBlendSpace& Node)
			{
				Node.SetAnimationAsset(Styles[Index].AimOffset);
			});
			Build.Connect(Build.PoseOut(UseCached(BodyPose, -550, Y)), Build.Pin(AimOffset, TEXT("BasePose")));
			Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, AimPitchNormalized), -550, Y + 120), Build.Pin(AimOffset, TEXT("Y")));
			Build.Connect(Build.PoseOut(AimOffset), Build.Pin(Aim, *FString::Printf(TEXT("BlendPose_%d"), Index)));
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
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RightHandReachRotation), 250, 250), Build.Pin(HandTurn, TEXT("Rotation")));
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RightHandReachAlpha), 250, 350), Build.Pin(HandTurn, TEXT("Alpha")));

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
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RightHandReachLocation), 550, 250), Build.Pin(HandReach, TEXT("EffectorLocation")));
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RightElbowReachHint), 550, 350), Build.Pin(HandReach, TEXT("JointTargetLocation")));
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, RightHandReachAlpha), 550, 450), Build.Pin(HandReach, TEXT("Alpha")));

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
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, LeftHandGrip), 850, 250), Build.Pin(LeftHand, TEXT("EffectorLocation")));
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, LeftHandIKAlpha), 850, 350), Build.Pin(LeftHand, TEXT("Alpha")));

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

	/** Loads one weapon's clips (a hold style) and makes its fire and reload montages. */
	bool BuildHoldStyle(const FWeaponClipSet& Set, USkeleton* Skeleton, FHoldStyleAssets& OutStyle)
	{
		const FString Folder = MannequinAnims / Set.Name;
		OutStyle.Name = *Set.Name;
		OutStyle.AimPose = LoadAsset<UAnimSequence>(Folder / FString::Printf(TEXT("MF_%s_Idle_ADS"), *Set.Name));
		OutStyle.RunPose = LoadAsset<UAnimSequence>(Folder / TEXT("Jog") / FString::Printf(TEXT("MF_%s_Jog_Fwd"), *Set.Name));
		OutStyle.AimOffset = LoadAsset<UBlendSpace>(Folder / Set.AimFolder / FString::Printf(TEXT("AO_%s"), *Set.Name));
		if (OutStyle.AimPose)
		{
			const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
			const FTransform Right = GetClipBoneInComponentSpace(*OutStyle.AimPose, Bones, RightHandBone);
			const FTransform Left = GetClipBoneInComponentSpace(*OutStyle.AimPose, Bones, LeftHandBone);
			OutStyle.LeftHandInRightHand = Left.GetRelativeTransform(Right).GetLocation();
			UE_LOG(LogIronveilContent, Display, TEXT("  %s: left hand at %s in the right hand's space."), *Set.Name, *OutStyle.LeftHandInRightHand.ToCompactString());
		}

		bool bOk = OutStyle.IsComplete();
		for (const TCHAR* Action : { TEXT("Fire"), TEXT("Reload") })
		{
			UAnimSequence* Clip = LoadAsset<UAnimSequence>(Folder / FString::Printf(TEXT("MM_%s_%s"), *Set.Name, Action));
			bOk &= MakeMontage(FString::Printf(TEXT("AM_%s_%s"), *Set.Name, Action), Clip, Skeleton) != nullptr;
		}
		return bOk;
	}

	/**
	 * Readies the imported soldier for the game: the weapon socket from the mannequin, reduced levels of detail for
	 * phones, and smaller textures. These change the local, uncommitted copy of the Fab content, and are redone on
	 * every run. Returns null when the soldier was never imported.
	 */
	USkeletalMesh* PrepareSoldier(bool& bOutOk)
	{
		bOutOk = true;
		if (!FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(FString(SoldierMeshPath))))
		{
			UE_LOG(LogIronveilContent, Display, TEXT("No soldier imported (Tools/ImportQuantumCharacter.ps1); the hero keeps the mannequins."));
			return nullptr;
		}
		USkeletalMesh* Soldier = LoadObject<USkeletalMesh>(nullptr, SoldierMeshPath);
		USkeletalMesh* Manny = LoadObject<USkeletalMesh>(nullptr, MannyMeshPath);
		USkeleton* Skeleton = Soldier ? Soldier->GetSkeleton() : nullptr;
		if (!Skeleton || !Manny)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Could not load %s with its skeleton, or %s."), SoldierMeshPath, MannyMeshPath);
			bOutOk = false;
			return nullptr;
		}

		// The same rig as the mannequin, so the mannequin's weapon offsets fit the soldier's hands.
		Skeleton->Modify();
		for (const FName SocketName : BodySockets)
		{
			const USkeletalMeshSocket* Source = Manny->FindSocket(SocketName);
			if (!Source)
			{
				UE_LOG(LogIronveilContent, Error, TEXT("%s has no socket %s to copy."), *Manny->GetName(), *SocketName.ToString());
				bOutOk = false;
				continue;
			}
			USkeletalMeshSocket* Socket = Soldier->FindSocket(SocketName);
			if (!Socket)
			{
				Socket = NewObject<USkeletalMeshSocket>(Skeleton);
				Skeleton->Sockets.Add(Socket);
			}
			Socket->SocketName = Source->SocketName;
			Socket->BoneName = Source->BoneName;
			Socket->RelativeLocation = Source->RelativeLocation;
			Socket->RelativeRotation = Source->RelativeRotation;
			Socket->RelativeScale = Source->RelativeScale;
		}

		// The reduced levels drop the soldier's extra finger and toe bones, which the mannequin's animations never move.
		TSet<FName> MannyBones;
		for (const FMeshBoneInfo& Bone : Manny->GetRefSkeleton().GetRefBoneInfo())
		{
			MannyBones.Add(Bone.Name);
		}
		TArray<FBoneReference> DetailBones;
		for (const FMeshBoneInfo& Bone : Soldier->GetRefSkeleton().GetRefBoneInfo())
		{
			if (!MannyBones.Contains(Bone.Name))
			{
				DetailBones.Add(FBoneReference(Bone.Name));
			}
		}

		const ITargetPlatform* Platform = GetTargetPlatformManagerRef().GetRunningTargetPlatform();
		Soldier->Modify();
		FSkeletalMeshUpdateContext UpdateContext;
		UpdateContext.SkeletalMesh = Soldier;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(SoldierLODs); ++Index)
		{
			const int32 LOD = Index + 1;
			if (Soldier->GetLODNum() <= LOD)
			{
				Soldier->AddLODInfo();
			}
			FSkeletalMeshLODInfo* Info = Soldier->GetLODInfo(LOD);
			Info->ReductionSettings.TerminationCriterion = SMTC_NumOfTriangles;
			Info->ReductionSettings.NumOfTrianglesPercentage = SoldierLODs[Index].TrianglePercent;
			Info->ReductionSettings.BaseLOD = 0;
			Info->ScreenSize = FPerPlatformFloat(SoldierLODs[Index].ScreenSize);
			Info->BonesToRemove = DetailBones;
			FLODUtilities::SimplifySkeletalMeshLOD(UpdateContext, LOD, Platform);
		}
		FPerPlatformInt MinLOD = Soldier->GetMinLod();
		MinLOD.PerPlatform.Add(TEXT("Android"), SoldierMobileMinLOD);
		Soldier->SetMinLod(MinLOD);
		Soldier->PostEditChange();
		const FSkeletalMeshRenderData* RenderData = Soldier->GetResourceForRendering();
		for (int32 LOD = 0; RenderData && LOD < RenderData->LODRenderData.Num(); ++LOD)
		{
			const FSkeletalMeshLODRenderData& LODData = RenderData->LODRenderData[LOD];
			UE_LOG(LogIronveilContent, Display, TEXT("  %s LOD%d: %d vertices, %d bones."), *Soldier->GetName(), LOD,
				LODData.GetNumVertices(), LODData.RequiredBones.Num());
		}

		// Every texture of the pack: materials only report their textures once their shaders are compiled, which a
		// commandlet without a renderer never does.
		IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
		AssetRegistry.ScanPathsSynchronous({ SoldierRoot }, /*bForceRescan*/ false);
		TArray<FAssetData> TextureAssets;
		AssetRegistry.GetAssetsByPath(FName(SoldierRoot.LeftChop(1)), TextureAssets, /*bRecursive*/ true);
		int32 Resized = 0;
		for (const FAssetData& Asset : TextureAssets)
		{
			if (!Asset.IsInstanceOf(UTexture::StaticClass()))
			{
				continue;
			}
			UTexture* Texture = Cast<UTexture>(Asset.GetAsset());
			if (Texture && Texture->MaxTextureSize != SoldierMaxTextureSize)
			{
				Texture->Modify();
				Texture->MaxTextureSize = SoldierMaxTextureSize;
				Texture->PostEditChange();
				bOutOk &= SaveAsset(Texture);
				++Resized;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("  %d soldier textures capped at %d."), Resized, SoldierMaxTextureSize);

		bOutOk &= SaveAsset(Skeleton);
		bOutOk &= SaveAsset(Soldier);
		return Soldier;
	}

	/**
	 * BP_IronveilHero: AIronveilCharacter plus the Game Animation Sample's pawn interface, so the sample's anim
	 * blueprint (run by UIronveilLocomotionDriver) can ask it for the movement each frame. Its one function refreshes
	 * the LocomotionProperties variable from C++ and returns it.
	 */
	UBlueprint* MakeHeroBlueprint(USkeletalMesh* Body)
	{
		UClass* Interface = LoadObject<UClass>(nullptr, PawnInterfacePath);
		UScriptStruct* PropertiesStruct = LoadObject<UScriptStruct>(nullptr, PropertiesStructPath);
		if (!Interface || !PropertiesStruct)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Missing %s or %s; run Tools/ImportGameAnimationSample.ps1 first."), PawnInterfacePath, PropertiesStructPath);
			return nullptr;
		}

		const FString Name = TEXT("BP_IronveilHero");
		UPackage* Package = MakeFreshPackage(HeroRoot / Name);
		UBlueprint* Blueprint = Package ? FKismetEditorUtilities::CreateBlueprint(AIronveilCharacter::StaticClass(), Package, *Name, BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass()) : nullptr;
		if (!Blueprint)
		{
			return nullptr;
		}

		FEdGraphPinType PropertiesType;
		PropertiesType.PinCategory = UEdGraphSchema_K2::PC_Struct;
		PropertiesType.PinSubCategoryObject = PropertiesStruct;
		if (!FBlueprintEditorUtils::AddMemberVariable(Blueprint, PropertiesVariableName, PropertiesType))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: could not add %s."), *Name, *PropertiesVariableName.ToString());
			return nullptr;
		}
		// Rebuilt every frame, so never saved with an instance.
		Blueprint->NewVariables.Last().PropertyFlags |= CPF_Transient;

		if (!FBlueprintEditorUtils::ImplementNewInterface(Blueprint, Interface->GetClassPathName()))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: could not implement %s."), *Name, *Interface->GetName());
			return nullptr;
		}
		UEdGraph* Graph = nullptr;
		for (const FBPInterfaceDescription& Description : Blueprint->ImplementedInterfaces)
		{
			for (UEdGraph* Candidate : Description.Graphs)
			{
				if (Candidate && Candidate->GetFName() == PropertiesFunctionName)
				{
					Graph = Candidate;
				}
			}
		}
		TArray<UK2Node_FunctionEntry*> Entries;
		if (Graph)
		{
			Graph->GetNodesOfClass(Entries);
		}
		if (Entries.Num() != 1)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: no %s graph with one entry from %s."), *Name, *PropertiesFunctionName.ToString(), *Interface->GetName());
			return nullptr;
		}

		FGraphBuilder Build(*Graph);
		UK2Node_FunctionResult* Result = FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entries[0]);
		UK2Node_CallFunction* Refresh = Build.Add<UK2Node_CallFunction>(250, 0, [](UK2Node_CallFunction& Node)
		{
			Node.SetFromFunction(AIronveilCharacter::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(AIronveilCharacter, RefreshLocomotionProperties)));
		});
		if (!Result)
		{
			Build.Fail(TEXT("no result node"));
			return nullptr;
		}
		Result->NodePosX = 600;
		Build.Connect(Build.Pin(Entries[0], UEdGraphSchema_K2::PN_Then, EGPD_Output), Build.Pin(Refresh, UEdGraphSchema_K2::PN_Execute));
		Build.Connect(Build.Pin(Refresh, UEdGraphSchema_K2::PN_Then, EGPD_Output), Build.Pin(Result, UEdGraphSchema_K2::PN_Execute));

		UEdGraphPin* Answer = nullptr;
		for (UEdGraphPin* Candidate : Result->Pins)
		{
			if (Candidate->Direction == EGPD_Input && Candidate->PinType.PinCategory == UEdGraphSchema_K2::PC_Struct)
			{
				Answer = Candidate;
			}
		}
		if (!Answer)
		{
			Build.Fail(TEXT("the result node has no struct input"));
			return nullptr;
		}
		Build.Connect(Build.Variable(PropertiesVariableName, 350, 150), Answer);
		if (Build.HasFailed() || !CompileAndSave(Blueprint))
		{
			return nullptr;
		}

		// Everyone wears the soldier when it was imported; otherwise the C++ default mannequins stay.
		if (Body)
		{
			UObject* Defaults = Blueprint->GeneratedClass->GetDefaultObject();
			FArrayProperty* MeshesProperty = FindFProperty<FArrayProperty>(AIronveilCharacter::StaticClass(), TEXT("BodyMeshes"));
			if (!MeshesProperty)
			{
				UE_LOG(LogIronveilContent, Error, TEXT("AIronveilCharacter has no BodyMeshes property."));
				return nullptr;
			}
			TArray<TSoftObjectPtr<USkeletalMesh>>& Meshes = *MeshesProperty->ContainerPtrToValuePtr<TArray<TSoftObjectPtr<USkeletalMesh>>>(Defaults);
			Meshes = { TSoftObjectPtr<USkeletalMesh>(Body) };
			Defaults->MarkPackageDirty();
			if (!SaveAsset(Blueprint))
			{
				return nullptr;
			}
		}
		return Blueprint;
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
	USkeleton* Skeleton = LoadObject<USkeleton>(nullptr, SkeletonPath);
	if (!Skeleton)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Missing %s; copy Epic's mannequin pack to Content/Characters first."), SkeletonPath);
		return 1;
	}
	UIKRetargeter* Retargeter = LoadObject<UIKRetargeter>(nullptr, RetargeterPath);
	if (!Retargeter)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Missing %s; run Tools/ImportGameAnimationSample.ps1 first."), RetargeterPath);
		return 1;
	}

	// The hold styles, in the order the body's graph blends them (FWeaponPresentation::HoldStyle names one).
	bool bOk = true;
	TArray<FHoldStyleAssets> Styles;
	for (const FWeaponClipSet& Set : { FWeaponClipSet{ TEXT("Rifle"), TEXT("AIM") }, FWeaponClipSet{ TEXT("Pistol"), TEXT("Aim") } })
	{
		bOk &= BuildHoldStyle(Set, Skeleton, Styles.AddDefaulted_GetRef());
	}
	bOk = bOk && MakeBodyAnimBlueprint(Skeleton, Retargeter, Styles) != nullptr;
	bOk &= IronveilWeaponEffectsContent::Build();
	bOk &= IronveilWeaponSoundsContent::Build();
	bool bSoldierOk = true;
	USkeletalMesh* Soldier = PrepareSoldier(bSoldierOk);
	bOk &= bSoldierOk;
	bOk &= MakeHeroBlueprint(Soldier) != nullptr;

	UE_LOG(LogIronveilContent, Display, TEXT("IronveilContent %s."), bOk ? TEXT("finished") : TEXT("FAILED"));
	return bOk ? 0 : 1;
}

#include "IronveilContentCommandlet.h"

#include "AnimGraphNode_BlendListByBool.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_RetargetPoseFromMesh.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_RotationOffsetBlendSpace.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_Slot.h"
#include "AnimGraphNode_TwoBoneIK.h"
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

	struct FWeaponGraphAssets
	{
		UIKRetargeter* Retargeter = nullptr;
		/** The weapon held up to aim: the upper body's pose while not sprinting. */
		UAnimSequence* AimPose = nullptr;
		/** The weapon carried at a run: the upper body's motion while sprinting. */
		UAnimSequence* RunPose = nullptr;
		UBlendSpace* AimOffset = nullptr;
		/** Where the left hand holds the weapon, in the right hand's space (measured from AimPose). */
		FVector LeftHandInRightHand = FVector::ZeroVector;

		bool IsComplete() const { return Retargeter && AimPose && RunPose && AimOffset; }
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

	/**
	 * The body's graph, left to right: the whole body copied from the motion-matching driver through the retargeter,
	 * the upper body from spine_01 up replaced by the weapon held up (or carried, while sprinting) with the montage slot
	 * so fire, reload and equip move only the arms, then the aim offset for looking up and down.
	 */
	UAnimBlueprint* MakeAnimBlueprint(const FString& Name, USkeleton* Skeleton, const FWeaponGraphAssets& Assets)
	{
		UPackage* Package = Assets.IsComplete() ? MakeFreshPackage(OutputRoot / Name) : nullptr;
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

		// The whole body, from the motion-matching driver. The node's settings are private to its editor class.
		UAnimGraphNode_RetargetPoseFromMesh* Retarget = Build.Add<UAnimGraphNode_RetargetPoseFromMesh>(-1300, -150, [&Assets, &Build](UAnimGraphNode_RetargetPoseFromMesh& Node)
		{
			FStructProperty* NodeProperty = FindFProperty<FStructProperty>(UAnimGraphNode_RetargetPoseFromMesh::StaticClass(), TEXT("Node"));
			FAnimNode_RetargetPoseFromMesh* Settings = NodeProperty ? NodeProperty->ContainerPtrToValuePtr<FAnimNode_RetargetPoseFromMesh>(&Node) : nullptr;
			if (!Settings)
			{
				Build.Fail(TEXT("UAnimGraphNode_RetargetPoseFromMesh has no Node property"));
				return;
			}
			Settings->RetargetFrom = ERetargetSourceMode::CustomSkeletalMeshComponent;
			Settings->IKRetargeterAsset = Assets.Retargeter;
		});
		Retarget->ReconstructNode();
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, LocomotionSource), -1600, -100), Build.Pin(Retarget, TEXT("SourceMeshComponent")));

		// Upper body: the weapon held up, or carried while sprinting, with the montage slot for the arms.
		UAnimGraphNode_SequencePlayer* RunPose = Build.Add<UAnimGraphNode_SequencePlayer>(-1600, 250, [&Assets](UAnimGraphNode_SequencePlayer& Node)
		{
			Node.SetAnimationAsset(Assets.RunPose);
		});
		UAnimGraphNode_SequencePlayer* AimPose = Build.Add<UAnimGraphNode_SequencePlayer>(-1600, 450, [&Assets](UAnimGraphNode_SequencePlayer& Node)
		{
			Node.SetAnimationAsset(Assets.AimPose);
		});
		UAnimGraphNode_BlendListByBool* UpperPose = Build.Add<UAnimGraphNode_BlendListByBool>(-1300, 300, [](UAnimGraphNode_BlendListByBool&) {});
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, bIsSprinting), -1550, 150), Build.Pin(UpperPose, TEXT("bActiveValue")));
		Build.Connect(Build.PoseOut(RunPose), Build.Pin(UpperPose, TEXT("BlendPose_0")));
		Build.Connect(Build.PoseOut(AimPose), Build.Pin(UpperPose, TEXT("BlendPose_1")));

		UAnimGraphNode_Slot* Slot = Build.Add<UAnimGraphNode_Slot>(-1000, 300, [](UAnimGraphNode_Slot& Node)
		{
			Node.Node.SlotName = FAnimSlotGroup::DefaultSlotName;
		});
		Build.Connect(Build.PoseOut(UpperPose), Build.Pin(Slot, TEXT("Source")));

		UAnimGraphNode_LayeredBoneBlend* Layered = Build.Add<UAnimGraphNode_LayeredBoneBlend>(-700, 0, [](UAnimGraphNode_LayeredBoneBlend& Node)
		{
			// Mesh space: the chest keeps the weapon pose's upright facing (toward the view) whatever the hips do; the
			// blend depth spreads the turn between hips and chest over the lower spine.
			Node.Node.bMeshSpaceRotationBlend = true;
			if (Node.Node.LayerSetup.Num() > 0)
			{
				FBranchFilter Filter;
				Filter.BoneName = UpperBodyRootBone;
				Filter.BlendDepth = UpperBodyBlendDepth;
				Node.Node.LayerSetup[0].BranchFilters.Add(Filter);
			}
		});
		Build.Connect(Build.PoseOut(Retarget), Build.Pin(Layered, TEXT("BasePose")));
		Build.Connect(Build.PoseOut(Slot), Build.Pin(Layered, TEXT("BlendPoses_0")));

		// Look up and down.
		UAnimGraphNode_RotationOffsetBlendSpace* Aim = Build.Add<UAnimGraphNode_RotationOffsetBlendSpace>(-400, 0, [&Assets](UAnimGraphNode_RotationOffsetBlendSpace& Node)
		{
			Node.SetAnimationAsset(Assets.AimOffset);
		});
		Build.Connect(Build.PoseOut(Layered), Build.Pin(Aim, TEXT("BasePose")));
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, AimPitchNormalized), -650, 250), Build.Pin(Aim, TEXT("Y")));

		// The left hand stays on the weapon wherever the right hand holds it (the same grip as in the aim pose).
		UAnimGraphNode_TwoBoneIK* LeftHand = Build.Add<UAnimGraphNode_TwoBoneIK>(-100, 0, [&Build, &Assets](UAnimGraphNode_TwoBoneIK& Node)
		{
			if (FAnimNode_TwoBoneIK* IK = Build.Settings<FAnimNode_TwoBoneIK>(Node))
			{
				IK->IKBone.BoneName = LeftHandBone;
				IK->EffectorLocationSpace = BCS_BoneSpace;
				IK->EffectorTarget = FBoneSocketTarget(RightHandBone);
				IK->EffectorLocation = Assets.LeftHandInRightHand;
				IK->JointTargetLocationSpace = BCS_BoneSpace;
				IK->JointTarget = FBoneSocketTarget(LeftElbowBone);
				IK->JointTargetLocation = FVector::ZeroVector;
				IK->bAllowStretching = false;
			}
		});
		Build.SetPinShown(*LeftHand, GET_MEMBER_NAME_CHECKED(FAnimNode_TwoBoneIK, EffectorLocation), false);
		Build.SetPinShown(*LeftHand, GET_MEMBER_NAME_CHECKED(FAnimNode_TwoBoneIK, JointTargetLocation), false);
		Build.Connect(Build.PoseOut(Aim), Build.Pin(LeftHand, TEXT("ComponentPose")));
		Build.Connect(Build.Variable(GET_MEMBER_NAME_CHECKED(UIronveilAnimInstance, LeftHandIKAlpha), -150, 250), Build.Pin(LeftHand, TEXT("Alpha")));

		Build.Connect(Build.PoseOut(LeftHand), Build.Pin(Root, TEXT("Result")));
		if (Build.HasFailed())
		{
			return nullptr;
		}
		return CompileAndSave(Blueprint) ? Blueprint : nullptr;
	}

	/** Builds one weapon's montages and body anim blueprint. */
	bool BuildWeapon(const FWeaponClipSet& Set, USkeleton* Skeleton, UIKRetargeter* Retargeter)
	{
		const FString Folder = MannequinAnims / Set.Name;
		bool bOk = true;

		FWeaponGraphAssets Assets;
		Assets.Retargeter = Retargeter;
		Assets.AimPose = LoadAsset<UAnimSequence>(Folder / FString::Printf(TEXT("MF_%s_Idle_ADS"), *Set.Name));
		Assets.RunPose = LoadAsset<UAnimSequence>(Folder / TEXT("Jog") / FString::Printf(TEXT("MF_%s_Jog_Fwd"), *Set.Name));
		Assets.AimOffset = LoadAsset<UBlendSpace>(Folder / Set.AimFolder / FString::Printf(TEXT("AO_%s"), *Set.Name));
		if (Assets.AimPose)
		{
			const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
			const FTransform Right = GetClipBoneInComponentSpace(*Assets.AimPose, Bones, RightHandBone);
			const FTransform Left = GetClipBoneInComponentSpace(*Assets.AimPose, Bones, LeftHandBone);
			Assets.LeftHandInRightHand = Left.GetRelativeTransform(Right).GetLocation();
			UE_LOG(LogIronveilContent, Display, TEXT("  %s: left hand at %s in the right hand's space."), *Set.Name, *Assets.LeftHandInRightHand.ToCompactString());
		}

		for (const TCHAR* Action : { TEXT("Fire"), TEXT("Reload"), TEXT("Equip") })
		{
			UAnimSequence* Clip = LoadAsset<UAnimSequence>(Folder / FString::Printf(TEXT("MM_%s_%s"), *Set.Name, Action));
			bOk &= MakeMontage(FString::Printf(TEXT("AM_%s_%s"), *Set.Name, Action), Clip, Skeleton) != nullptr;
		}

		bOk &= MakeAnimBlueprint(FString::Printf(TEXT("ABP_Ironveil%s"), *Set.Name), Skeleton, Assets) != nullptr;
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

	bool bOk = true;
	bOk &= BuildWeapon({ TEXT("Rifle"), TEXT("AIM") }, Skeleton, Retargeter);
	bOk &= BuildWeapon({ TEXT("Pistol"), TEXT("Aim") }, Skeleton, Retargeter);
	bool bSoldierOk = true;
	USkeletalMesh* Soldier = PrepareSoldier(bSoldierOk);
	bOk &= bSoldierOk;
	bOk &= MakeHeroBlueprint(Soldier) != nullptr;

	UE_LOG(LogIronveilContent, Display, TEXT("IronveilContent %s."), bOk ? TEXT("finished") : TEXT("FAILED"));
	return bOk ? 0 : 1;
}

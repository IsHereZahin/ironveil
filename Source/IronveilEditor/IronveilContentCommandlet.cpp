#include "IronveilContentCommandlet.h"

#include "AnimGraphNode_BlendListByBool.h"
#include "AnimGraphNode_BlendSpacePlayer.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_RotationOffsetBlendSpace.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_Slot.h"
#include "Animation/AimOffsetBlendSpace.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Characters/IronveilAnimInstance.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Factories/AnimBlueprintFactory.h"
#include "Factories/AnimMontageFactory.h"
#include "HAL/FileManager.h"
#include "K2Node.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogIronveilContent, Log, All);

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

	/** Where the upper-body weapon pose takes over from the legs. */
	const FName UpperBodyRootBone = TEXT("spine_01");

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

	/** One weapon's clips in Epic's mannequin pack; the rifle and pistol folders are named slightly differently. */
	struct FWeaponClipSet
	{
		FString Name;
		FString AimFolder;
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

	/** An empty package for a generated asset. The file an earlier run saved is deleted, so every run starts clean. */
	UPackage* MakeFreshPackage(const FString& PackageName)
	{
		if (FindPackage(nullptr, *PackageName))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s is already loaded, so it cannot be regenerated in this run."), *PackageName);
			return nullptr;
		}
		const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
		if (IFileManager::Get().FileExists(*Filename))
		{
			IFileManager::Get().Delete(*Filename, /*RequireExists*/ false, /*EvenReadOnly*/ true);
		}
		return CreatePackage(*PackageName);
	}

	bool SaveAsset(UObject* Asset)
	{
		if (!Asset)
		{
			return false;
		}
		UPackage* Package = Asset->GetOutermost();
		FAssetRegistryModule::AssetCreated(Asset);
		Package->MarkPackageDirty();

		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		const bool bSaved = UPackage::SavePackage(Package, Asset, *Filename, SaveArgs);
		UE_LOG(LogIronveilContent, Display, TEXT("%s %s"), bSaved ? TEXT("Saved") : TEXT("FAILED to save"), *Package->GetName());
		return bSaved;
	}

	void LogClipMotion(const UAnimSequence* Clip)
	{
		const double Length = Clip->GetPlayLength();
		const FTransform Motion = Clip->ExtractRootMotionFromRange(0.0, Length, FAnimExtractContext());
		const double Distance = Motion.GetTranslation().Size2D();
		UE_LOG(LogIronveilContent, Display, TEXT("  %s: %.2f s, root motion %.1f cm (%.0f cm/s), root motion %s"), *Clip->GetName(), Length, Distance,
			Length > 0.0 ? Distance / Length : 0.0, Clip->bEnableRootMotion ? TEXT("enabled") : TEXT("disabled"));
	}

	/** Reports a blend space's axes and samples, so the graph's inputs can be checked against them. */
	void LogBlendSpace(const UBlendSpace* BlendSpace)
	{
		if (!BlendSpace)
		{
			return;
		}
		UE_LOG(LogIronveilContent, Display, TEXT("  %s (%s):"), *BlendSpace->GetName(), *BlendSpace->GetClass()->GetName());
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const FBlendParameter& Parameter = BlendSpace->GetBlendParameter(Axis);
			UE_LOG(LogIronveilContent, Display, TEXT("    axis %d '%s' %.1f..%.1f"), Axis, *Parameter.DisplayName, Parameter.Min, Parameter.Max);
		}
		for (const FBlendSample& Sample : BlendSpace->GetBlendSamples())
		{
			UE_LOG(LogIronveilContent, Display, TEXT("    sample %s at %s (additive %d)"), *GetNameSafe(Sample.Animation.Get()), *Sample.SampleValue.ToString(),
				Sample.Animation ? static_cast<int32>(Sample.Animation->GetAdditiveAnimType()) : -1);
		}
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
	bool AddDirectionalRow(TArray<FMoveSample>& Samples, const FString& ClipPrefix, const FDirectionalClip (&Clips)[N], float Speed)
	{
		bool bAllFound = true;
		for (const FDirectionalClip& Entry : Clips)
		{
			UAnimSequence* Clip = LoadAsset<UAnimSequence>(ClipPrefix + Entry.Suffix);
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

	/** Places nodes and wires pins in an anim graph, reporting any pin it cannot find. */
	class FAnimGraphBuilder
	{
	public:
		explicit FAnimGraphBuilder(UEdGraph& InGraph) : Graph(InGraph) {}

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

		/** A getter for one of UIronveilAnimInstance's values, returning its output pin. */
		UEdGraphPin* Variable(FName Name, int32 X, int32 Y)
		{
			UK2Node_VariableGet* Getter = Add<UK2Node_VariableGet>(X, Y, [Name](UK2Node_VariableGet& Node)
			{
				Node.VariableReference.SetSelfMember(Name);
			});
			UEdGraphPin* Pin = Getter->GetValuePin();
			if (!Pin)
			{
				Fail(FString::Printf(TEXT("no variable %s on the parent class"), *Name.ToString()));
			}
			return Pin;
		}

		UEdGraphPin* Pin(UEdGraphNode* Node, const TCHAR* Name, EEdGraphPinDirection Direction = EGPD_Input)
		{
			for (UEdGraphPin* Candidate : Node->Pins)
			{
				if (Candidate->Direction == Direction && Candidate->PinName == Name)
				{
					return Candidate;
				}
			}
			FString Available;
			for (const UEdGraphPin* Candidate : Node->Pins)
			{
				Available += FString::Printf(TEXT(" %s(%s)"), *Candidate->PinName.ToString(), Candidate->Direction == EGPD_Input ? TEXT("in") : TEXT("out"));
			}
			Fail(FString::Printf(TEXT("%s has no pin %s; it has:%s"), *Node->GetClass()->GetName(), Name, *Available));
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

		/** Turns a hidden-by-default node property (such as PlayRate) into a pin. */
		void ShowPin(UAnimGraphNode_Base& Node, FName Property)
		{
			for (FOptionalPinFromProperty& Option : Node.ShowPinForProperties)
			{
				if (Option.PropertyName == Property)
				{
					Option.bShowPin = true;
					Node.ReconstructNode();
					return;
				}
			}
			Fail(FString::Printf(TEXT("%s has no optional pin %s"), *Node.GetClass()->GetName(), *Property.ToString()));
		}

		bool HasFailed() const { return bFailed; }

	private:
		void Fail(const FString& Message)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Anim graph: %s."), *Message);
			bFailed = true;
		}

		UEdGraph& Graph;
		bool bFailed = false;
	};

	struct FWeaponGraphAssets
	{
		UBlendSpace* StandMove = nullptr;
		UBlendSpace* CrouchMove = nullptr;
		UAnimSequence* FallLoop = nullptr;
		UAnimSequence* UpperBodyPose = nullptr;
		UBlendSpace* AimOffset = nullptr;

		bool IsComplete() const { return StandMove && CrouchMove && FallLoop && UpperBodyPose && AimOffset; }
	};

	/**
	 * The graph, left to right: standing or crouched movement (blend spaces), a fall loop while in the air, the upper
	 * body holding the weapon from spine_01 up (with the montage slot, so fire and reload only move the arms), then
	 * the aim offset for looking up and down.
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

		FAnimGraphBuilder Build(*Graph);

		// Movement: standing and crouched blend spaces, picked by the crouch flag.
		UAnimGraphNode_BlendSpacePlayer* StandMove = Build.Add<UAnimGraphNode_BlendSpacePlayer>(-1600, -300, [&Assets](UAnimGraphNode_BlendSpacePlayer& Node)
		{
			Node.SetAnimationAsset(Assets.StandMove);
		});
		Build.ShowPin(*StandMove, TEXT("PlayRate"));
		Build.Connect(Build.Variable(TEXT("Direction"), -1900, -320), Build.Pin(StandMove, TEXT("X")));
		Build.Connect(Build.Variable(TEXT("Speed"), -1900, -260), Build.Pin(StandMove, TEXT("Y")));
		Build.Connect(Build.Variable(TEXT("MovePlayRate"), -1900, -200), Build.Pin(StandMove, TEXT("PlayRate")));

		UAnimGraphNode_BlendSpacePlayer* CrouchMove = Build.Add<UAnimGraphNode_BlendSpacePlayer>(-1600, 0, [&Assets](UAnimGraphNode_BlendSpacePlayer& Node)
		{
			Node.SetAnimationAsset(Assets.CrouchMove);
		});
		Build.Connect(Build.Variable(TEXT("Direction"), -1900, -20), Build.Pin(CrouchMove, TEXT("X")));
		Build.Connect(Build.Variable(TEXT("Speed"), -1900, 40), Build.Pin(CrouchMove, TEXT("Y")));

		UAnimGraphNode_BlendListByBool* Ground = Build.Add<UAnimGraphNode_BlendListByBool>(-1250, -150, [](UAnimGraphNode_BlendListByBool&) {});
		Build.Connect(Build.Variable(TEXT("bIsCrouched"), -1500, -400), Build.Pin(Ground, TEXT("bActiveValue")));
		Build.Connect(Build.PoseOut(CrouchMove), Build.Pin(Ground, TEXT("BlendPose_0")));
		Build.Connect(Build.PoseOut(StandMove), Build.Pin(Ground, TEXT("BlendPose_1")));

		// In the air: the weapon's fall loop.
		UAnimGraphNode_SequencePlayer* Fall = Build.Add<UAnimGraphNode_SequencePlayer>(-1250, 200, [&Assets](UAnimGraphNode_SequencePlayer& Node)
		{
			Node.SetAnimationAsset(Assets.FallLoop);
		});
		UAnimGraphNode_BlendListByBool* Body = Build.Add<UAnimGraphNode_BlendListByBool>(-950, -50, [](UAnimGraphNode_BlendListByBool&) {});
		Build.Connect(Build.Variable(TEXT("bIsInAir"), -1150, -250), Build.Pin(Body, TEXT("bActiveValue")));
		Build.Connect(Build.PoseOut(Fall), Build.Pin(Body, TEXT("BlendPose_0")));
		Build.Connect(Build.PoseOut(Ground), Build.Pin(Body, TEXT("BlendPose_1")));

		// Upper body: the weapon held up, with the montage slot so fire, reload and equip play on the arms only.
		UAnimGraphNode_SequencePlayer* WeaponPose = Build.Add<UAnimGraphNode_SequencePlayer>(-1250, 450, [&Assets](UAnimGraphNode_SequencePlayer& Node)
		{
			Node.SetAnimationAsset(Assets.UpperBodyPose);
		});
		UAnimGraphNode_Slot* Slot = Build.Add<UAnimGraphNode_Slot>(-950, 450, [](UAnimGraphNode_Slot& Node)
		{
			Node.Node.SlotName = FAnimSlotGroup::DefaultSlotName;
		});
		Build.Connect(Build.PoseOut(WeaponPose), Build.Pin(Slot, TEXT("Source")));

		UAnimGraphNode_LayeredBoneBlend* Layered = Build.Add<UAnimGraphNode_LayeredBoneBlend>(-600, 100, [](UAnimGraphNode_LayeredBoneBlend& Node)
		{
			Node.Node.bMeshSpaceRotationBlend = true;
			if (Node.Node.LayerSetup.Num() > 0)
			{
				FBranchFilter Filter;
				Filter.BoneName = UpperBodyRootBone;
				Filter.BlendDepth = 0;
				Node.Node.LayerSetup[0].BranchFilters.Add(Filter);
			}
		});
		Build.Connect(Build.PoseOut(Body), Build.Pin(Layered, TEXT("BasePose")));
		Build.Connect(Build.PoseOut(Slot), Build.Pin(Layered, TEXT("BlendPoses_0")));
		Build.Connect(Build.Variable(TEXT("UpperBodyWeight"), -850, 650), Build.Pin(Layered, TEXT("BlendWeights_0")));

		// Look up and down.
		UAnimGraphNode_RotationOffsetBlendSpace* Aim = Build.Add<UAnimGraphNode_RotationOffsetBlendSpace>(-300, 100, [&Assets](UAnimGraphNode_RotationOffsetBlendSpace& Node)
		{
			Node.SetAnimationAsset(Assets.AimOffset);
		});
		Build.Connect(Build.PoseOut(Layered), Build.Pin(Aim, TEXT("BasePose")));
		Build.Connect(Build.Variable(TEXT("AimPitchNormalized"), -550, 350), Build.Pin(Aim, TEXT("Y")));

		Build.Connect(Build.PoseOut(Aim), Build.Pin(Root, TEXT("Result")));
		if (Build.HasFailed())
		{
			return nullptr;
		}

		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		FCompilerResultsLog Results;
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::None, &Results);
		for (const TSharedRef<FTokenizedMessage>& Message : Results.Messages)
		{
			UE_LOG(LogIronveilContent, Display, TEXT("  %s compile: %s"), *Name, *Message->ToText().ToString());
		}
		if (Results.NumErrors > 0 || Blueprint->Status == BS_Error)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s failed to compile (%d errors)."), *Name, Results.NumErrors);
			return nullptr;
		}
		return SaveAsset(Blueprint) ? Blueprint : nullptr;
	}

	/** Builds one weapon's blend space, montages and anim blueprint. */
	bool BuildWeapon(const FWeaponClipSet& Set, USkeleton* Skeleton, UBlendSpace* CrouchMove)
	{
		const FString Folder = MannequinAnims / Set.Name;
		bool bOk = true;

		UAnimSequence* Idle = LoadAsset<UAnimSequence>(Folder / FString::Printf(TEXT("MF_%s_Idle_ADS"), *Set.Name));
		TArray<FMoveSample> Samples;
		AddIdleRow(Samples, Idle);
		bOk &= AddDirectionalRow(Samples, Folder / TEXT("Walk") / FString::Printf(TEXT("MF_%s_Walk_"), *Set.Name), EightWayClips, WalkSampleSpeed);
		bOk &= AddDirectionalRow(Samples, Folder / TEXT("Jog") / FString::Printf(TEXT("MF_%s_Jog_"), *Set.Name), EightWayClips, JogSampleSpeed);
		for (const FMoveSample& Sample : Samples)
		{
			if (Sample.Clip && Sample.Direction == 0.f && Sample.Speed > 0.f)
			{
				LogClipMotion(Sample.Clip);
			}
		}

		FWeaponGraphAssets Assets;
		Assets.StandMove = MakeMoveBlendSpace(FString::Printf(TEXT("BS_%s_Move"), *Set.Name), Skeleton, Samples, JogSampleSpeed);
		Assets.CrouchMove = CrouchMove;
		Assets.FallLoop = LoadAsset<UAnimSequence>(Folder / TEXT("Jump") / FString::Printf(TEXT("MM_%s_Jump_Fall_Loop"), *Set.Name));
		Assets.UpperBodyPose = Idle;
		Assets.AimOffset = LoadAsset<UBlendSpace>(Folder / Set.AimFolder / FString::Printf(TEXT("AO_%s"), *Set.Name));
		LogBlendSpace(Assets.AimOffset);
		if (Idle)
		{
			UE_LOG(LogIronveilContent, Display, TEXT("  %s additive type %d"), *Idle->GetName(), static_cast<int32>(Idle->GetAdditiveAnimType()));
		}

		for (const TCHAR* Action : { TEXT("Fire"), TEXT("Reload"), TEXT("Equip") })
		{
			UAnimSequence* Clip = LoadAsset<UAnimSequence>(Folder / FString::Printf(TEXT("MM_%s_%s"), *Set.Name, Action));
			bOk &= MakeMontage(FString::Printf(TEXT("AM_%s_%s"), *Set.Name, Action), Clip, Skeleton) != nullptr;
		}

		bOk &= MakeAnimBlueprint(FString::Printf(TEXT("ABP_Ironveil%s"), *Set.Name), Skeleton, Assets) != nullptr;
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

	bool bOk = true;

	// Crouch: idle plus four directions, all on our skeleton.
	TArray<FMoveSample> CrouchSamples;
	UAnimSequence* CrouchIdle = ImportCrouchClip(TEXT("MM_Unarmed_Crouch_Idle"), Skeleton);
	bOk &= CrouchIdle != nullptr;
	AddIdleRow(CrouchSamples, CrouchIdle);
	for (const FDirectionalClip& Entry : FourWayClips)
	{
		UAnimSequence* Clip = ImportCrouchClip(FString::Printf(TEXT("MM_Unarmed_Crouch_Walk_%s"), Entry.Suffix), Skeleton);
		bOk &= Clip != nullptr;
		CrouchSamples.Add({ Clip, Entry.Direction, CrouchSampleSpeed });
		if (Entry.Direction == 180.f)
		{
			CrouchSamples.Add({ Clip, -180.f, CrouchSampleSpeed });
		}
	}
	UBlendSpace* CrouchMove = bOk ? MakeMoveBlendSpace(TEXT("BS_Crouch_Move"), Skeleton, CrouchSamples, CrouchSampleSpeed) : nullptr;
	bOk &= CrouchMove != nullptr;

	if (CrouchMove)
	{
		bOk &= BuildWeapon({ TEXT("Rifle"), TEXT("AIM") }, Skeleton, CrouchMove);
		bOk &= BuildWeapon({ TEXT("Pistol"), TEXT("Aim") }, Skeleton, CrouchMove);
	}

	FPackageName::UnRegisterMountPoint(MoverExamplesRoot, MoverContent);
	UE_LOG(LogIronveilContent, Display, TEXT("IronveilContent %s."), bOk ? TEXT("finished") : TEXT("FAILED"));
	return bOk ? 0 : 1;
}

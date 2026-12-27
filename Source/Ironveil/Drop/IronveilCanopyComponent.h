#pragma once

#include "Components/StaticMeshComponent.h"
#include "CoreMinimal.h"
#include "IronveilCanopyComponent.generated.h"

class UMaterialInterface;
class USkeletalMeshComponent;

/**
 * The canopy over a player, as this machine draws it: a small chute pulls a bundle up on its lines, the cells fill from the
 * middle outward, wing and wearer swing till they hang still, lean over into their turns and put their nose down to go faster.
 * At the landing its lines are let go and fade, the empty cloth sinks away beside the player and dissolves. Never on a
 * dedicated server.
 */
UCLASS(Transient)
class IRONVEIL_API UIronveilCanopyComponent : public UStaticMeshComponent
{
	GENERATED_BODY()

public:
	/** What the cloth's material reads of it, by its place in the custom primitive data (IronveilCanopyModel, M_DropCloth). */
	enum class EData : uint8
	{
		/** 1 all in its bundle, 0 every cell full. */
		Packed,
		/** 0 the viewer's own side, 1 to 3 the colours of the others. */
		Livery,
		/** Which of the prints it wears, 0 to 2. */
		Layout,
		/** How much the cloth ripples, 1 as it flies; over 1 it is flying fast and is drawn shorter from nose to tail. */
		Flutter,
		/** How far the bundle has run up on its lines, 0 to 1; below 0 only the small chute that pulls it is out. */
		Out,
		/** How wide the wing stands, 1 at rest. */
		Wide,
		/** 0 while it carries; let go, how much of its way out of sight is behind it, up to 1. */
		Going,
		/** Places in its own space, three numbers each: the hands on the brakes, and the straps the risers come out of. */
		HandL,
		HandR = HandL + 3,
		ShoulderL = HandR + 3,
		ShoulderR = ShoulderL + 3,
		/** Packed, Out, Wide and Going as they were a frame ago, for the motion vectors: the engine keeps no earlier custom data. */
		PackedBefore = ShoulderR + 3,
		OutBefore,
		WideBefore,
		GoingBefore
	};

	UIronveilCanopyComponent();

	/** Over the shoulders of Body, whose player's middle is Middle; hidden until it opens. */
	void HangFrom(USceneComponent* Middle, USkeletalMeshComponent* Body);

	/** Its cells teal over the viewer's own side, and in one of a few other colours over every other. */
	void Open(float Yaw);

	/** Lets go of the player: the cloth sinks away on the far side of them, seen toward ViewYaw. Nothing if it is not open. */
	void Fold(float ViewYaw);

	/** Every frame, open or not: the way its wearer faces and moves. Once let go it needs this no more. */
	void Follow(float DeltaSeconds, float Yaw, const FVector& Velocity);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Swinging, into its turn (roll), and nose down with speed or up with the brakes (pitch); the wearer hangs in line with it. */
	FRotator GetLean() const { return FRotator(Pitch + SwingPitch, 0.f, Roll + SwingRoll); }

	/** How fast it came down last: 0 gliding, 1 as fast as it can. It is kept after the landing. */
	float GetHaste() const { return Dive; }

private:
	enum class EPhase : uint8
	{
		Away,
		Open,
		Sinking
	};

	void Set(EData What, float Value) { SetCustomPrimitiveDataFloat(static_cast<int32>(What), Value); }
	void SetPlace(EData What, const FVector& Place);
	/** Once a frame while it shows: with the new shape goes the one before, for the motion vectors. */
	void SetShape(float InPacked, float InOut, float InWide);
	void SetGoing(float InGoing);
	void PutAway();
	/**
	 * Ahead of the first opening the viewer's own wing is drawn for a moment in both of its materials, a finger wide inside
	 * their chest, and a puff of dust with it: what a phone puts off until something is first drawn is behind it when the wing
	 * opens before their eyes.
	 */
	void Rehearse(float DeltaSeconds);
	void EndRehearsal();
	void SinkAway();
	/** The straps and the hands as they are now, for the risers and the brake lines to end on. */
	void HoldOn();
	void Swing();

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> Middle;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Body;

	/** The cloth once it is let go, which can dissolve; the wing's own cannot, and is the cheaper for it. */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> GoingCloth;

	/** The shape it is shown in: Packed, Out, Wide and Going of its data. */
	float Packed = 1.f;
	float Out = 0.f;
	float Wide = 1.f;
	float Going = 0.f;

	/** Seconds the rehearsal has really been drawn; over once it reaches its length. */
	float Rehearsed = 0.f;
	EPhase Phase = EPhase::Away;
	/** Seconds in this phase. */
	float Age = 0.f;
	float LastYaw = 0.f;
	/** Let go: where it hung, and the way it falls. */
	FVector LetGo = FVector::ZeroVector;
	FVector Away = FVector::ZeroVector;
	/** Leaning into a turn, and nose down with speed or up with the brakes (degrees). */
	float Roll = 0.f;
	float Pitch = 0.f;
	float SwingRoll = 0.f;
	float SwingPitch = 0.f;
	/** 0 gliding, 1 going down as fast as it can. */
	float Dive = 0.f;
	/** Where in its slow swing this player is, so that no two hang alike. */
	float SwingStart = 0.f;
};

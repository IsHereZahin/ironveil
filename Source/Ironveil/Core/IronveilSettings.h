#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "IronveilSettings.generated.h"

/**
 * Free Fire-style shot assistance ("bullet magnetism"): a human player's shot that would just miss a visible enemy
 * bends toward the body: the torso, or the head when the miss is high (over the shoulders), so aiming at the upper body
 * and dragging up while firing finds headshots, as Free Fire players expect. Here only the shot bends; the view follows
 * by FAimFollowSettings. The pull is strongest near the crosshair and fades smoothly toward the edge of the capture cone
 * and with range.
 */
USTRUCT()
struct IRONVEIL_API FShotAssistSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Shot Assistance")
	bool bEnabled = true;

	/** How much of the angle from the shot to the body is taken out where the pull is full (0 to 1). */
	UPROPERTY(EditAnywhere, Category = "Shot Assistance", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Strength = 0.85f;

	/** A body within this distance of the shot's line (at the body's range) is in the capture cone. */
	UPROPERTY(EditAnywhere, Category = "Shot Assistance", meta = (ClampMin = "0.0", Units = "cm"))
	float CaptureRadius = 140.f;

	/** The widest the capture cone gets, for enemies close by. */
	UPROPERTY(EditAnywhere, Category = "Shot Assistance", meta = (ClampMin = "0.0", ClampMax = "45.0", Units = "deg"))
	float MaxAngle = 12.f;

	/** Smoothing: the share of the cone, from its edge inward, over which the pull fades in (0 = full pull to the edge). */
	UPROPERTY(EditAnywhere, Category = "Shot Assistance", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float EdgeSmoothing = 0.45f;

	/** Full pull up to this range... */
	UPROPERTY(EditAnywhere, Category = "Shot Assistance", meta = (ClampMin = "0.0", Units = "cm"))
	float FullStrengthRange = 2500.f;

	/** ...fading to none at this range. */
	UPROPERTY(EditAnywhere, Category = "Shot Assistance", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxRange = 6000.f;

	/** The most a shot is ever bent. */
	UPROPERTY(EditAnywhere, Category = "Shot Assistance", meta = (ClampMin = "0.0", Units = "deg"))
	float MaxCorrection = 5.f;

	/** A shot missing over the shoulders bends to the head's middle instead of the top of the chest. */
	UPROPERTY(EditAnywhere, Category = "Shot Assistance")
	bool bHeadPull = true;

	/** The enemy assisted last stays preferred this long, so the pull does not flick between two enemies. */
	UPROPERTY(EditAnywhere, Category = "Shot Assistance", meta = (ClampMin = "0.0", Units = "s"))
	float StickySeconds = 0.8f;
};

/**
 * The view that turns to the enemy as a thumb fires (FIronveilAimFollow). Free Fire's was measured from film on 2026-12-28:
 * 2.5 to 5.2 degrees within four pictures of the press, then with the enemy as long as the button stays down. Whom it takes
 * and how far off is shot assistance's to say (FShotAssistSettings); with that off, this is off.
 */
USTRUCT()
struct IRONVEIL_API FAimFollowSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Aim Follow")
	bool bEnabled = true;

	/** The furthest off the crosshair an enemy may be, divided by the magnification of a sight. */
	UPROPERTY(EditAnywhere, Category = "Aim Follow", meta = (ClampMin = "0.0", ClampMax = "45.0", Units = "deg"))
	float MaxAngle = 6.f;

	/** How quickly the way left is closed, as a rate a second: as the button goes down (nine tenths of it in 0.07 s)... */
	UPROPERTY(EditAnywhere, Category = "Aim Follow", meta = (ClampMin = "0.0"))
	float CatchRate = 36.f;

	/** ...for this long, also if the thumb is up again by then... */
	UPROPERTY(EditAnywhere, Category = "Aim Follow", meta = (ClampMin = "0.0", Units = "s"))
	float CatchSeconds = 0.15f;

	/** ...and after it: a hand on the enemy's shoulder, no lock. Someone who runs across stays ahead of the crosshair. */
	UPROPERTY(EditAnywhere, Category = "Aim Follow", meta = (ClampMin = "0.0"))
	float FollowRate = 14.f;

	/** A thumb that turns the view itself, in screen heights a second: from X on it is let go, at Y altogether. */
	UPROPERTY(EditAnywhere, Category = "Aim Follow")
	FVector2D YieldSpeed = FVector2D(0.5, 1.4);
};

/**
 * How hard bots press a human player. Bots claim one of a human's attack slots before they fight, hunt or chase the
 * sound of that player's shots (UIronveilBotAttackSlots), so a player faces one bot most of the time and never a
 * crowd. Bots fighting bots are unaffected.
 */
USTRUCT()
struct IRONVEIL_API FBotPressureSettings
{
	GENERATED_BODY()

	/** The most bots that fight one human at the same time. */
	UPROPERTY(EditAnywhere, Category = "Bot Pressure", meta = (ClampMin = "1"))
	int32 MaxAttackersPerHuman = 2;

	/** A second bot joins only once the first has fought the human this long, or when the human shoots it first. */
	UPROPERTY(EditAnywhere, Category = "Bot Pressure", meta = (ClampMin = "0.0", Units = "s"))
	float SecondAttackerDelay = 15.f;

	/** After a bot stops fighting a human (lost sight, died), how long before another bot may start. */
	UPROPERTY(EditAnywhere, Category = "Bot Pressure", meta = (ClampMin = "0.0", Units = "s"))
	float AttackerCooldown = 4.f;

	/** The share of their weapons' damage bots deal to humans. */
	UPROPERTY(EditAnywhere, Category = "Bot Pressure", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DamageToHumansScale = 0.2f;
};

/** A map the lobby offers, with what it shows for it. */
USTRUCT()
struct IRONVEIL_API FIronveilPlayableMap
{
	GENERATED_BODY()

	UPROPERTY(config, EditAnywhere, Category = "Map")
	FString Name;

	UPROPERTY(config, EditAnywhere, Category = "Map", meta = (AllowedClasses = "/Script/Engine.World"))
	FSoftObjectPath Map;

	/** A top-down picture of it for the lobby's card (empty: an icon instead). */
	UPROPERTY(config, EditAnywhere, Category = "Map", meta = (AllowedClasses = "/Script/Engine.Texture2D"))
	FSoftObjectPath Picture;

	/** A wide view of the place for the loading screen (empty: the top-down picture instead). */
	UPROPERTY(config, EditAnywhere, Category = "Map", meta = (AllowedClasses = "/Script/Engine.Texture2D"))
	FSoftObjectPath LoadingPicture;

	UPROPERTY(config, EditAnywhere, Category = "Map")
	FString Description;

	/** Players in free-for-all and teams, humans first and bots for the rest. */
	UPROPERTY(config, EditAnywhere, Category = "Map", meta = (ClampMin = "2"))
	int32 MatchSize = 16;

	/** Bots against the humans in co-op (the map needs that many "Bot" spawns). */
	UPROPERTY(config, EditAnywhere, Category = "Map", meta = (ClampMin = "1"))
	int32 CoopBots = 6;

	/** A map to walk round alone (the asset showcase): it always opens in co-op with no bots, whatever mode is chosen. */
	UPROPERTY(config, EditAnywhere, Category = "Map")
	bool bFreeRoam = false;

	/** How a match on it is played: one of DefaultEngine.ini's GameModeClassAliases. */
	UPROPERTY(config, EditAnywhere, Category = "Map")
	FString Rules = TEXT("Elimination");
};

/** Project-wide game settings (Project Settings > Game > Ironveil, stored in DefaultGame.ini). */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Ironveil"))
class IRONVEIL_API UIronveilSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Map that hosts the main menu. */
	UPROPERTY(config, EditAnywhere, Category = "Maps", meta = (AllowedClasses = "/Script/Engine.World"))
	FSoftObjectPath FrontendMap;

	/** Map a new match is played on when none is chosen (tests, restarts without the lobby). */
	UPROPERTY(config, EditAnywhere, Category = "Maps", meta = (AllowedClasses = "/Script/Engine.World"))
	FSoftObjectPath MatchMap;

	/** The maps the lobby lets players choose, in its order; the first is chosen to begin with. */
	UPROPERTY(config, EditAnywhere, Category = "Maps")
	TArray<FIronveilPlayableMap> PlayableMaps;

	/** Maps that receive the code-generated test range at runtime. Remove a map once it has authored geometry. */
	UPROPERTY(config, EditAnywhere, Category = "Maps", meta = (AllowedClasses = "/Script/Engine.World"))
	TArray<FSoftObjectPath> BlockoutMaps;

	/** How long the server keeps each character's past positions for rewinding hitscan shots. */
	UPROPERTY(config, EditAnywhere, Category = "Lag Compensation", meta = (ClampMin = "0.1", Units = "s"))
	float LagCompensationHistorySeconds = 1.f;

	/**
	 * The most a shot is rewound, however high the shooter's ping. Limits how far into the past a deliberately
	 * slow connection can shoot; players above this get partial compensation.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Lag Compensation", meta = (ClampMin = "0.0", Units = "s"))
	float MaxLagCompensationSeconds = 0.4f;

	/**
	 * Added to the shooter's round-trip ping to get the rewind. A shooter sees other players one round trip late
	 * (their update travels to the client, the shot travels back), but the engine's ping also counts the frames the
	 * acknowledgement waits for, so it reads a little high. Measured best at about -0.06 s at 230 and 360 ms ping.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Lag Compensation", meta = (ClampMin = "-0.2", ClampMax = "0.2", Units = "s"))
	float LagCompensationOffsetSeconds = -0.05f;

	/** Free Fire-style shot assistance for human players; the server applies it, the shooter predicts it. */
	UPROPERTY(config, EditAnywhere, Category = "Shot Assistance")
	FShotAssistSettings ShotAssist;

	/** The view's own part of it, on the player's machine: touch only, and the player can turn it off. */
	UPROPERTY(config, EditAnywhere, Category = "Shot Assistance")
	FAimFollowSettings AimFollow;

	UPROPERTY(config, EditAnywhere, Category = "Bots")
	FBotPressureSettings BotPressure;

	bool IsBlockoutMap(const UWorld* World) const;
};

#pragma once

#include "CoreMinimal.h"

class AIronveilCharacter;
class UItemDefinition;
class UWeaponDefinition;
struct FItemGrant;

/**
 * How every item reads on screen, the same in the world labels, the nearby list, the pickup toasts, the bag and the
 * loot box: a glyph and an accent colour per category (weapons amber, ammunition its calibre's colour, armour blue,
 * healing green, throwables orange, attachments violet, backpacks tan), and a short detail line.
 */
namespace IronveilItemPresentation
{
	enum class ECategory : uint8
	{
		Weapon,
		Ammo,
		Armor,
		Healing,
		Throwable,
		Attachment,
		Backpack,
		Other
	};

	ECategory GetCategory(const UItemDefinition& Item);
	/** Its own pictogram: each weapon's silhouette, helmet or vest, each healing item and throwable, each attachment. */
	TCHAR GetGlyph(const UItemDefinition& Item);
	FLinearColor GetAccent(const UItemDefinition& Item);

	/**
	 * Its grade, 0 for none: armour and backpacks by level, sights by magnification (red dot 1, 2x 2, 4x and up 3),
	 * other attachments 2, healing by how much it does (bandage 1, first aid and drink 2, med kit 3).
	 */
	int32 GetTier(const UItemDefinition& Item);
	/** The colour a grade is drawn in everywhere (1 grey, 2 blue, 3 violet; anything else muted). */
	FLinearColor GetLevelColor(int32 Level);
	/** The colour of the item's tier, or its category's accent when it has none. */
	FLinearColor GetTierColor(const UItemDefinition& Item);

	/** Taking it would improve on what is worn: better armour for its slot, a bigger backpack. Character may be null. */
	bool IsUpgrade(const FItemGrant& Grant, const AIronveilCharacter* Character);

	/** A throwable's one-word name for the grenade slot: "Frag", "Smoke", "Flash", "Fire". */
	FText GetShortName(const UItemDefinition& Item);

	/** How a weapon fires, for the HUD: "Auto", "Burst" or "Single". */
	FText GetFireModeName(const UWeaponDefinition& Weapon);

	/** "Assault Rifle", "5.56 mm x30", "Vest Lv2". */
	FText GetName(const FItemGrant& Grant);

	/**
	 * What a player would want to know before taking it: what ammunition a weapon takes, what an attachment fits
	 * ("Fits your SMG", "No weapon for it"), what is left of a piece of armour, what a healing item does.
	 * Character may be null (no comparison then).
	 */
	FText GetDetail(const FItemGrant& Grant, const AIronveilCharacter* Character);
}

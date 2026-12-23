# Third-Party Notices

Ironveil ships the following third-party files. Their licences allow use, modification and redistribution in a commercial game, including inside packaged builds. The full licence texts are next to the files and are staged with every build.

| Files | Project | Licence | Licence text |
|---|---|---|---|
| `Content/UI/Fonts/Barlow-Regular.ttf`, `Barlow-Medium.ttf`, `Barlow-SemiBold.ttf` | Barlow, © 2017 The Barlow Project Authors | SIL Open Font License 1.1 | `Content/UI/Fonts/Barlow-OFL.txt` |
| `Content/UI/Fonts/BarlowSemiCondensed-Medium.ttf`, `BarlowSemiCondensed-SemiBold.ttf`, `BarlowSemiCondensed-Bold.ttf` | Barlow Semi Condensed, © 2017 The Barlow Project Authors | SIL Open Font License 1.1 | `Content/UI/Fonts/BarlowSemiCondensed-OFL.txt` |
| `Content/UI/Fonts/IronveilFigures-Medium.ttf`, `IronveilFigures-SemiBold.ttf`, `IronveilFigures-Bold.ttf` | Ironveil Figures, made from Barlow Semi Condensed, © 2017 The Barlow Project Authors | SIL Open Font License 1.1 | `Content/UI/Fonts/IronveilFigures-OFL.txt` |

Sources: the fonts come from [google/fonts](https://github.com/google/fonts) (`ofl/barlow`, `ofl/barlowsemicondensed`). The Barlow files are unmodified; Ironveil Figures is a modified version under its own name.

The SIL Open Font License does not allow selling the fonts on their own, or using the reserved font names for modified versions. Bundling them in the game is allowed.

## Epic Games Sample Content

| Files | Source in the engine install |
|---|---|
| `Content/Characters/Mannequins/**`: the UE5 mannequins Manny and Quinn, with their materials, textures, rigs and rifle, pistol, unarmed and death animations | `Templates/TemplateResources/High/Characters/Content/Mannequins` |
| `Content/Weapons/Rifle/**`, `Content/Weapons/Pistol/**`: the sample rifle and pistol models | `Templates/TemplateResources/Standard/Weapons/Content` |
| `Content/Maps/L_Arena.umap`: the sun, sky, cloud and fog actors of the engine's default level, copied by the `IronveilArena` commandlet (the rest of the map is generated) | `Engine/Content/Maps/Templates/Template_Default.umap` |
| `Content/Maps/BengalDelta/Art/Photo/**`: the Bengal Delta's photographic textures (grass, moss, gravel, slate, old brick, poured and weathered concrete, pine, steel, cut stone and cobbles, and the grass, gravel and slate normal maps), scaled down to 1024 or 512 pixels by the `IronveilMap` commandlet | Starter Content: `Samples/StarterContent/Content/StarterContent/Textures` (in the engine's source distribution) |

These files are © Epic Games, Inc. and are Unreal Engine content under the [Unreal Engine End User License Agreement](https://www.unrealengine.com/eula). They may be used and modified in products made with Unreal Engine, and distributed as part of such a product's packaged builds, but not on their own. The other assets in `Content/Characters/Animations` (blend spaces, montages, the body animation blueprint) are generated from them by the `IronveilContent` commandlet, as are the crouch clips in `Content/Characters/Animations/Crouch`, copied from the engine's `MoverExamples` plugin content.

## CC0 Scans and Photographs

Public domain under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/): no credit is required, it is given here for the record. The files are scaled down, regraded and packed by the `IronveilMap` commandlet and the scripts in `Tools`; the originals are not in the repository.

| Used for | Sets | Source |
|---|---|---|
| Bark | Bark001, Bark006, Bark007, Bark012, Bark014 | [ambientCG](https://ambientcg.com) |
| Broadleaf branches and leaves | LeafSet006, LeafSet007, LeafSet008, LeafSet011, LeafSet012, LeafSet016, LeafSet021, LeafSet027 | [ambientCG](https://ambientcg.com) |
| Fir and pine branches | fir_sapling_medium, pine_sapling_medium, fir_tree_01, pine_tree_01 | [Poly Haven](https://polyhaven.com) |
| Ground and roads | Grass004, Gravel022, Ground037, Ground106, Rock030, ScatteredLeaves009, Foliage001, Foliage003, Asphalt031, AsphaltDamageSet001 | [ambientCG](https://ambientcg.com) |
| Walls, roofs, floors and paint | Bricks105, Concrete040, Concrete042A, PaintedPlaster017, PaintedMetal004, Planks023A, Planks037A, CorrugatedSteel005, Rust009, Leaking001 | [ambientCG](https://ambientcg.com) |
| Rocks, stumps, trunks and branches | boulder_01, namaqualand_boulder_03, namaqualand_boulder_04, rock_moss_set_01, rock_moss_set_02, tree_stump_01, tree_stump_02, dead_tree_trunk, dead_tree_trunk_02, root_cluster_01, dry_branches_medium_01 | [Poly Haven](https://polyhaven.com) |
| Yard props and vehicle parts | Barrel_01, Barrel_02, barrel_03, concrete_road_barrier, concrete_road_barrier_02, old_tyre, rusted_wheel_rim_01, propane_tank, utility_box_01, utility_box_02, wooden_crate_02, wooden_military_crate, exterior_aircon_unit, trashbag, cement_bag, portable_generator, metal_jerrycan, wooden_ladder, covered_car | [Poly Haven](https://polyhaven.com) |
| Furniture, tools and shop fittings | ArmChair_01, CashRegister_01, Rockingchair_01, Shelf_01, Sofa_01, Television_01, WetFloorSign_01, WoodenTable_01, WoodenTable_03, barrel_stove, bench_vice_01, brass_pot_01, cardboard_box_01, combination_wrench, cross_pein_hammer, electric_stove, hand_truck, handsaw_wood, metal_office_desk, metal_stool_01, metal_stool_02, metal_tool_chest, metal_toolbox, oil_tin, old_bed_frame, painted_wooden_bench, painted_wooden_cabinet, painted_wooden_cabinet_02, painted_wooden_chair_01, painted_wooden_chair_02, painted_wooden_nightstand, painted_wooden_shelves, painted_wooden_stool, painted_wooden_table, plastic_broom, plastic_crate_02, round_wooden_table_02, rusted_spade_01, sledgehammer_01, steel_frame_shelves_01, tool_cart, vintage_day_bed, vintage_electric_kettle, vintage_grandfather_clock_01, vintage_oil_lamp, watering_can_metal_01, wicker_basket_01, wooden_axe | [Poly Haven](https://polyhaven.com) |
| Turf, straw and undergrowth | grass_medium_02, grass_bermuda_01, fern_02, nettle_plant, weed_plant_02, shrub_02, shrub_03 | [Poly Haven](https://polyhaven.com) |
| Sky | sunflowers_puresky (Sergej Majboroda, Jarod Guest) | [Poly Haven](https://polyhaven.com) |

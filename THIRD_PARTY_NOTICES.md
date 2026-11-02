# Third-Party Notices

Ironveil ships the following third-party files. Their licences allow use, modification and redistribution in a commercial game, including inside packaged builds. The full licence texts are next to the files and are staged with every build.

| Files | Project | Licence | Licence text |
|---|---|---|---|
| `Content/UI/Fonts/Rajdhani-SemiBold.ttf`, `Rajdhani-Bold.ttf` | Rajdhani, © 2014 Indian Type Foundry | SIL Open Font License 1.1 | `Content/UI/Fonts/Rajdhani-OFL.txt` |
| `Content/UI/Fonts/Barlow-Regular.ttf`, `Barlow-Medium.ttf`, `Barlow-SemiBold.ttf` | Barlow, © 2017 The Barlow Project Authors | SIL Open Font License 1.1 | `Content/UI/Fonts/Barlow-OFL.txt` |
| `Content/UI/Fonts/MaterialIcons-Regular.ttf`, `MaterialIcons-Regular.codepoints` | Material Icons, © Google | Apache License 2.0 | `Content/UI/Fonts/MaterialIcons-LICENSE.txt` |

Sources: the fonts come from [google/fonts](https://github.com/google/fonts) (`ofl/rajdhani`, `ofl/barlow`), and the icon font from [google/material-design-icons](https://github.com/google/material-design-icons) (`font/`). The files are unmodified.

The SIL Open Font License does not allow selling the fonts on their own, or using the reserved font names for modified versions. Bundling them in the game is allowed.

## Epic Games Sample Content

| Files | Source in the engine install |
|---|---|
| `Content/Characters/Mannequins/**`: the UE5 mannequins Manny and Quinn, with their materials, textures, rigs and rifle, pistol, unarmed and death animations | `Templates/TemplateResources/High/Characters/Content/Mannequins` |
| `Content/Weapons/Rifle/**`, `Content/Weapons/Pistol/**`: the sample rifle and pistol models | `Templates/TemplateResources/Standard/Weapons/Content` |
| `Content/Characters/Animations/Crouch/**`: the crouch idle and crouch-walk clips, moved onto the same mannequin skeleton | `Engine/Plugins/Experimental/MoverExamples/Content/Characters/Mannequins/Animations/Manny` |
| `Content/Maps/L_Arena.umap`: the sun, sky, cloud and fog actors of the engine's default level, copied by the `IronveilArena` commandlet (the rest of the map is generated) | `Engine/Content/Maps/Templates/Template_Default.umap` |

These files are © Epic Games, Inc. and are Unreal Engine content under the [Unreal Engine End User License Agreement](https://www.unrealengine.com/eula). They may be used and modified in products made with Unreal Engine, and distributed as part of such a product's packaged builds, but not on their own. The other assets in `Content/Characters/Animations` (blend spaces, montages, animation blueprints) are generated from them by the `IronveilContent` commandlet.

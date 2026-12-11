# Blender sources

`make_camera.py` builds the camera model from scratch and exports the FBX that Workbench imports:

```
blender.exe -b --factory-startup -P tools/blender/make_camera.py -- <addon>/Assets/Items/WarPhotographer/Camera_SLR/WP_Camera_SLR.fbx tools/blender/WP_Camera_SLR.blend
```

Notes learned the hard way:
- Visual meshes must end in `_LOD0`, or Workbench imports an empty `.xob`.
- Collider boxes are `UBX_*` objects with a custom property `usage` (the layer preset, e.g. `ItemFireView`).
- Blender coordinates: Z up, lens along +Y. The FBX export uses forward -Z, up Y, which lands as Enfusion Y up, lens +Z.
- `advance_lever_LOD0` is a separate mesh with its origin on the pivot (the shutter-dial axis) so it can be animated later. It needs a bone before an animation can drive it.

## Importing without the Workbench UI

`scripts/WorkbenchGame/WarPhotographer/WP_RegisterResourcesPlugin.c` registers new files and rebuilds registered ones:

```
ArmaReforgerWorkbenchSteamDiag.exe -gproj <addon.gproj> -addonsDir "<Arma Reforger>/addons" -wbModule=ResourceManager -plugin=WP_RegisterResourcesPlugin -wpFiles="<abs path>;<abs path>"
```

A brand-new FBX pops one "as Model / as Animation" question the first time. Rebuilds don't.

Files are built one at a time, and the plugin waits for each before exiting (`-wpSettleMs`, default 8000 ms after the
output appears; `-wpWaitMs`, default 60000 ms for it to appear). Building runs in the background, so before this an
FBX could come out with only some of its meshes, no meshes or no bones, and only the first new PNG of a run got its
`.edds`.

- **Skinned models** (moving parts on `i_*` bones) need `ExportSkinning 1` and `ExportSceneHierarchy 1` in the
  `.xob.meta`'s `FBXResourceClass PC` block, as in `WP_Camera_SLR.xob.meta`. A first import leaves them off, so the
  bones are missing: add the two lines, then run the plugin again on the FBX.
- **Workbench and the game must be the same version.** If Steam has updated Arma Reforger Tools but not the game,
  Workbench can't compile scripts ("Can't compile Game script module!" in the log), the plugin never runs and
  Workbench sits open. Update the game in Steam first.
- **Long paths crash texture conversion.** The texture converter (nvtt) can crash on paths over 260 characters, which
  deep `Assets/Characters/...` paths in a nested worktree can reach. Run from a shorter path, for example a directory
  junction to the checkout (`mklink /J C:\wp <checkout>`), and pass the `-gproj` and `-wpFiles` paths through it.

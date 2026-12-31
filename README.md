# DA2 Mod Framework

A mod loader for Dragon Age II (version 1.04, `DragonAge2.exe` of the EA/Steam release). Several mods can change the same talk
table, script, data table, item, creature or plot at once. The framework merges their changes when the game starts and writes
down who changed what, and who won where two mods wanted the same thing.

- Nothing of the game is changed on disk: no patched exe, no overwritten files. The merged copies exist only while the game runs. The one thing it adds is an empty `packages\core\override` folder if there is none. If the game folder is write-protected, the log and the merged copies go to `%TEMP%\DA2ModFramework`.
- Mods are folders in `Mods` with a `mod.json`. No programming is needed for texts, tables, items, creatures and plot conditions.
- Scripts are hooked before or after the game's own one, so nobody has to replace `module_core` any more.
- Native mods (C or C++) get a small interface: [`src/da2mf.h`](src/da2mf.h).

Download and install steps: [Nexus Mods](https://www.nexusmods.com/dragonage2/mods/4790) or the [releases](https://github.com/Kandro78/DA2-Mod-Framework/releases) here. Extract the zip into the game folder.

Create `Mods\loadorder.txt` to order framework folders. Later folders take priority. For ordinary override mods,
the game folder loads first and Documents follows. Text and table edits can be combined. Whole scripts and conversations normally use the last replacement.

## Automatic script merging

Keep each mod in a separate override subfolder. If one file overwrites another during installation, only the surviving copy is available.
Mods can share a compiled game script without a manifest when their changes fit a recognized pattern.

- The framework compares each copy with the installed game. It can combine independent constant changes in matching instructions.
- In 1.2.0, it also looks for small edits that still fit when a second mod moves code. It can keep a conditional wrapper that already calls an exact copy of the other replacement. Keep the wrapper's backup file installed.
- If two constant-only mods disagree on a value but have other independent edits, the later mod wins that value. The log shows both COMBINED and a conflict for the disputed operand.
- It recognizes standard event calls added around the main script and some simple wrappers that forward the event to an unchanged backup.
- Check DA2ModFramework.log for COMBINED entries marked automatic. Incompatible replacements use normal priority and appear as conflicts.
  Combining the instructions cannot guarantee that two mods' gameplay choices work together.

The framework also recognizes specific files from Anarchil's Patch v0.4 and the DA2 Community Patch. Keep each mod in
its own subfolder of override so both copies survive installation. The framework combines the potion and Bitter Pill
hooks with the Community Patch scripts, carries the magister change into the patched ambush script and keeps
Hadriana's staff and permanent death setting. Look for COMBINED entries in DA2ModFramework.log.
These special rules require exact file contents. Other versions go through the general checks above.

To uninstall, remove `bin_ship\winmm.dll` and the `DA2ModFramework` documentation folder. Keep your mods and load order.
If you renamed another loader to `bin_ship\winmm.chain.dll`, restore its original name after removing this DLL.

## Building

You need Windows and Visual Studio 2022 or its free Build Tools with "Desktop development with C++". Everything else is in the
repository.

```powershell
git clone https://github.com/Kandro78/DA2-Mod-Framework.git
cd DA2-Mod-Framework
powershell -ExecutionPolicy Bypass -File build.ps1
```

The result is `build\release\winmm.dll`; it goes into the game's `bin_ship` folder. `build\selftest` holds a build with test code
in it, which is not for playing. If Visual Studio is not found, name its folder: `build.ps1 -VsDir "<folder>"`.

The example mods in `Examples` hook two scripts. Their source is in `source`; compiled scripts are not in the repository. Compile
them into the `override` folder beside it with BioWare's Dragon Age toolset or another compiler that writes Dragon Age II scripts,
or let `build.ps1 -ScriptCompiler <command>` call yours.

The tests need an installed game (`DA2_DIR` = its folder) and the test tools of my other Dragon Age II mods, which are not public.
`build.ps1 -Tests` builds the test programs, and `test\offline.py` runs the mergers over the game's own files without starting the game.

## What is not in here

No file of the game, no dump or decompiled code of it, and no save. `tools\check_public.py` checks the whole history and every
release archive for that.

## License

[MIT](LICENSE). Dear ImGui in `third_party/imgui` has its own MIT license. For AI modification and training, please ask me first.

Dragon Age II is a trademark of Electronic Arts. This project is not connected with EA or BioWare.

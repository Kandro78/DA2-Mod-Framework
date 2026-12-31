# Making a mod for the DA2 Mod Framework

A mod is a folder in `Dragon Age II\Mods` with a `mod.json` in it. `Examples\ModA` and `Examples\ModB` are complete; copy one into
`Mods` and change it. After each start of the game, read `Mods\DA2ModFramework.log`: it lists the mods and their edits, up to 40 conflict details per pair, and errors with their line in
`mod.json`. If Mods is write-protected, the log is in `%TEMP%\DA2ModFramework`.

```json
{
  "name": "My Mod", "version": "1.0.0", "author": "me", "description": "...",
  "text": [], "tables": [], "scripts": [], "resources": [], "keys": []
}
```

All parts are optional. Comments with `//` and a comma before a closing bracket are allowed.

## Who wins

Mods load in alphabetical order of their folder names; the later one wins where two change the same thing to different values.
Players can create `Mods\loadorder.txt`, one folder name per line; mods it doesn't name load before those. A minus in
front (`-MyMod`) switches a mod off. "The same thing" is one string, one table cell, one field. Independent text and cell changes are kept. Within one mod its manifest refines its files.
Whole replacements for the same conversation, creature or incompatible script compete as files. The log names the winner. To combine
independent creature changes, use field edits. Two incompatible script bodies can still require a patch.

Files that lie loose in `packages\core\override`, in the game folder or in Documents, count too: their texts and tables are compared
with the game's own, and only what they really change is taken over. They load before all mods in `Mods`. The log labels the game root `override` and the other `Documents\override`.
Base game values copied into a whole table are ignored. Use a manifest to deliberately restore an original value.

An `.erf` archive in an override folder counts the same way, file by file; a loose file of the same name beside it wins. The archive
should store its file names. Missing table names are matched against known files or a unique game column layout.
If neither works, the table stays in its archive and the log reports an error. For duplicate unnamed scripts the log
uses the resource hash and archive names. Use different archive filenames so one pack cannot replace the other.

## Text

```json
"text": [
  { "locale": "en-us", "strings": { "379934": "Shield Bash!" } },
  { "file": "german.tsv", "locale": "de-de" },
  { "file": "fixes.json", "yield": true }
]
```

The numbers are string numbers of the talk tables. A `.tsv` file has one line per string: number, tab, text (`\n` is a line break).
A `.json` file is `{ "number": "text" }`. Without `locale` the text is used in every language. `yield` leaves a string alone if
somebody else has changed it, which is right for small corrections that should not undo a translation. For a new string, take a
number that nobody uses. Strings of the DLCs are in tables of their own and cannot be changed this way.

## Tables (M2DA, .gda)

```json
"tables": [
  { "table": "ABI_", "id": 101010, "set": { "Cost": 5 } },
  { "table": "ABI_", "id": 990001, "copy": 101010, "set": { "Cooldown": 8, "Label": "MY_ABILITY" } }
]
```

`table` is the sheet's name or file prefix from `m2da_base`, or any file of it (`abi_base`). `copy` makes a new row from an
existing one. Column names are not case-sensitive; a column whose name nobody knows is `"#<hash>"`. Rows of the DLCs are
encrypted by EA: the framework does not read them, and says so in the log.

A complete `.gda` in your `override` folder works as well. Its rows are merged cell by cell.

## Scripts

```json
"scripts": [ { "script": "module_core", "pre": "mymod_module", "post": "mymod_module_after" } ]
```

Your compiled script goes to `Mods\MyMod\override\mymod_module.ncs`. `pre` runs before the game's script, `post` after it, for every
event that script gets, with the same `GetCurrentEvent()`. Manifest hooks run in load order after any automatic hooks in the same phase. The main script also runs.
A hook cannot stop it. Hooks need a readable, compatible compiled script. Examples include `module_core`, `player_core`, `rules_core`, `creature_core`, area
and plot scripts. If another mod replaces the script as a whole, the hooks go around its copy.

### Compiled replacements in 1.2.0

If several mods replace the same named game script, the framework looks up the installed original, including BioWare patches.
It recognizes the following patterns without a mod ID or manifest.

- Multiple bodies can change different integer, float, same-length string or resource constants. They must keep the original
  instruction layout and every other instruction. With two providers, independent edits survive a disagreement on another
  constant. The later value wins that operand and the log reports its byte offset. A lone disagreement uses whole-file priority.
- For two scripts up to 1 MiB each, the framework can transfer up to 32 same-width changes onto a different layout.
  It matches the changed instruction and three neighbors on each side uniquely in both programs, ignoring relative jump distances.
  It accepts literals, integer equality changed to logical OR, and certain conditional branch edits with mapped destinations.
  For a forced jump after an integer comparison, it drops the input to preserve stack balance.
  If both directions work, the outputs must agree. An older game archive may supply the comparison for an older edit.
  When the base game lacks a script, matching readable DLC area copies can supply it.
- A void wrapper can already call a byte-identical copy of a second replacement. When the literal event target resolves to
  one such file, the wrapper stays intact, including conditions that can skip the call. Ship the companion with your mod.
- The framework recovers standard GetCurrentEvent and HandleEventRef calls around the entry jump. They can surround a single
  replacement body. Each target must be a distinct, available void script. A matching manifest call is skipped to avoid duplication.
- A simple void wrapper may save the original event in one local, do work and end in HandleEvent to a uniquely named,
  byte-identical copy of the game script. The framework removes the forwarding tail in a private copy and runs the prefix before
  the main code. This requires a recognized compiler layout with no early return, reassignment or by-reference changes.

Look for COMBINED and SCRIPT in DA2ModFramework.log. When any input fails the checks, the normal whole-file winner applies.
The framework cannot reconcile incompatible quest logic. Use explicit hooks for new work.

### Hook tips

- Look at the event type first and return. `rules_core` and `creature_core` run very often.
- The game stops scripts that call each other more than about nine levels deep. Hooks don't add a level to the game's own script.
- `PrintToLog("@MyMod some text")` writes a line to the framework's log (each different line once), or to your DLL if it listens.

## Items, creatures, placeables, plots

```json
"resources": [
  { "file": "prm000im_frozen_boots.uti", "edits": [
      { "path": "PropertiesList[PropertyID=1201].PropertyPower", "set": 3.5 },
      { "path": "PropertiesList", "add": { "PropertyID": 15, "PropertyPower": 2 } },
      { "path": "PropertiesList[PropertyID=8000]", "remove": true } ] },
  { "file": "plt_qcr000pt_main.plo", "conditions": [
      { "flag": 257, "or": { "all": [ { "plot": "qcr000pt_main", "flag": 3 }, { "not": { "plot": "isa200pt_thief", "flag": 7 } } ] } } ] }
]
```

For `.utc`, `.uti` and `.utp`, a path names the field; `[Field=value]` or `[0]` picks an entry of a list. In plots, `flag` is the number
of a condition flag (256 and up); `or` and `and` add to the condition that is there, so several mods can do it, `set` replaces it.
`plot` is the plot's name or GUID.

## Keys

```json
"keys": [ { "id": "wave", "label": { "en-us": "Wave", "de-de": "Winken" }, "default": "K" } ]
```

The key appears in the game's own Options > Key Bindings. If a game action has the default already (F5 and F9 save and load), the key starts empty and the player picks one.
A DLL hears about it with `OnKey("wave", ...)`.

## Native mods

Every 32-bit DLL in your folder that exports `DA2MF_Load` is loaded. The interface is `da2mf.h`, one file, MIT license; it explains
itself. Callbacks come on the game's main thread. One that crashes is switched off, and the log names it.

## Whole files

Anything else in `Mods\MyMod\override` is served to the game as if it were in its override folder. If two mods bring a file of the same
name, the later one wins and the log says so. Textures (`.dds`) are not found this way; they belong in the Documents override folder.

/* DA2 Mod Framework: the interface for native mods (Mods\<YourMod>\anything.dll, 32-bit).
   SPDX-License-Identifier: MIT. Copy this file into your project; nothing has to be linked.

   Your DLL exports one function:

     #include "da2mf.h"
     DA2MF_EXPORT int DA2MF_Load(const DA2MF_Api* api, const wchar_t* folder) {
         if (api->version < DA2MF_VERSION) return 0;    // 0: unload me again
         api->Log("hello from my mod");
         return 1;
     }

   It is called once, after the files are merged, on a thread of its own and outside the loader lock. Leave DllMain empty.
   Every callback comes on the game's main thread. Texts are UTF-8, except where the type says wchar_t. All functions return 1
   for done and 0 for not done, and never fail loudly. New functions are only ever added at the end. */
#ifndef DA2MF_H
#define DA2MF_H
#include <stdint.h>

#define DA2MF_VERSION 1
#ifdef __cplusplus
#define DA2MF_EXPORT extern "C" __declspec(dllexport)
#else
#define DA2MF_EXPORT __declspec(dllexport)
#endif

typedef void(__cdecl* DA2MF_Tick)(void* user);
typedef void(__cdecl* DA2MF_Message)(const char* text, void* user);

typedef struct DA2MF_Api {
    uint32_t version;

    /* A line in Mods\DA2ModFramework.log, with your mod's name in front. Any thread. */
    void(__cdecl* Log)(const char* text);

    /* Calls tick several times a frame while the game reads its input, also in the main menu; not during loading screens. */
    int(__cdecl* OnTick)(DA2MF_Tick tick, void* user);

    /* 1 while a save is loaded (0 in the main menu). Scripts run only then. Asks the game twice a second at most. */
    int(__cdecl* GameLoaded)(void);

    /* Runs a compiled script, like "runscript name arguments" in the console; it has run when this returns. 0: the game
       refused it. Main thread only (from a callback). */
    int(__cdecl* RunScript)(const char* name, const char* arguments);

    /* Scripts talk to you with PrintToLog("@<tag> <text>"); message gets <text>. Tags are not case-sensitive.
       Returns 0 on a game version whose script functions are unknown. */
    int(__cdecl* OnScript)(const char* tag, DA2MF_Message message, void* user);

    /* A string of the talk table in the player's language, as the game shows it (all mods merged). Returns the length without
       the closing 0, or 0 when there is no such string; the text is cut to size characters. The first call reads the tables. */
    int(__cdecl* GetText)(uint32_t strref, wchar_t* text, int size);

    /* A key from "keys" in your mod.json was pressed. The player sees and changes it in the game's own Options > Key Bindings. */
    int(__cdecl* OnKey)(const char* id, DA2MF_Tick pressed, void* user);
} DA2MF_Api;

typedef int(__cdecl* DA2MF_LoadFn)(const DA2MF_Api* api, const wchar_t* folder);
#endif

// The few texts the player sees, in the game's seven languages. Translations written by AI.
#pragma once
enum Text { tTitle, tMods, tNone, tConflicts, tProblems, tMerged, tLog, tClose, tKey, tOff, tCount };
static const char* const kTexts[7][tCount] = {
    {"Mod Framework", "%d mods loaded", "No mods in the Mods folder", "%d conflicts, the later mod wins", "%d errors, see the log", "Merged: %d texts, %d table cells, %d script hooks, %d files edited", "Details: Mods\\DA2ModFramework.log", "%s closes this list", "Show Mod List", "off"},
    {"Mod Framework", "%d Mods geladen", "Keine Mods im Ordner Mods", "%d Konflikte, die später geladene Mod gewinnt", "%d Fehler, siehe Protokoll", "Zusammengeführt: %d Texte, %d Tabellenzellen, %d Skript-Hooks, %d Dateien bearbeitet", "Einzelheiten: Mods\\DA2ModFramework.log", "%s schließt diese Liste", "Mod-Liste anzeigen", "aus"},
    {"Mod Framework", "%d mods chargés", "Aucun mod dans le dossier Mods", "%d conflits, le dernier mod chargé l'emporte", "%d erreurs, voir le journal", "Fusionnés : %d textes, %d cellules de table, %d points d'entrée de script, %d fichiers modifiés", "Détails : Mods\\DA2ModFramework.log", "%s ferme cette liste", "Afficher la liste des mods", "désactivé"},
    {"Mod Framework", "%d mods cargados", "No hay mods en la carpeta Mods", "%d conflictos, gana el último mod cargado", "%d errores, consulta el registro", "Combinados: %d textos, %d celdas de tablas, %d enganches de scripts, %d archivos editados", "Detalles: Mods\\DA2ModFramework.log", "%s cierra esta lista", "Mostrar lista de mods", "desactivado"},
    {"Mod Framework", "%d mod caricate", "Nessuna mod nella cartella Mods", "%d conflitti, prevale l'ultima mod caricata", "%d errori, vedi il registro", "Uniti: %d testi, %d celle di tabella, %d agganci di script, %d file modificati", "Dettagli: Mods\\DA2ModFramework.log", "%s chiude questo elenco", "Mostra elenco mod", "disattivata"},
    {"Mod Framework", "Wczytane mody: %d", "Brak modów w folderze Mods", "Konflikty: %d, wygrywa mod wczytany później", "Błędy: %d, zobacz dziennik", "Połączono: teksty: %d, komórki tabel: %d, podpięcia skryptów: %d, zmienione pliki: %d", "Szczegóły: Mods\\DA2ModFramework.log", "%s zamyka tę listę", "Pokaż listę modów", "wyłączony"},
    {"Mod Framework", "Загружено модов: %d", "В папке Mods нет модов", "Конфликтов: %d, действует мод, загруженный позже", "Ошибок: %d, см. журнал", "Объединено: текстов: %d, ячеек таблиц: %d, перехватов скриптов: %d, изменено файлов: %d", "Подробности: Mods\\DA2ModFramework.log", "%s закрывает этот список", "Показать список модов", "выключен"},
};
static int g_lang;
static wchar_t g_locale[16] = L"en-us";
static const char* T(Text t) { return kTexts[g_lang][t]; }
// HKLM\SOFTWARE\BioWare\Dragon Age II "Locale", en_US as the installer wrote it
static void FindLanguage() {
    static const wchar_t* const all[] = {L"en-us", L"de-de", L"fr-fr", L"es-es", L"it-it", L"pl-pl", L"ru-ru"};
    wchar_t w[16] = L""; DWORD n = sizeof w;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\BioWare\\Dragon Age II", L"Locale", RRF_RT_REG_SZ, nullptr, w, &n)) return;
    for (wchar_t* c = w; *c; c++) *c = *c == L'_' ? L'-' : towlower(*c);
    for (int i = 0; i < 7; i++) if (!wcscmp(w, all[i])) { g_lang = i; wcscpy_s(g_locale, w); }
}

// Runs before every event of module_core. Look at the event type first and return early for the rest.
void main()
{
    event ev = GetCurrentEvent();
    if (GetEventType(ev) != EVENT_TYPE_MODULE_LOAD) return;
    PrintToLog("@ModA module_core: a save was loaded");  // "@" sends the line to Mods\DA2ModFramework.log
}

// Runs after every event of rules_core, and there are many: keep it short.
void main()
{
    event ev = GetCurrentEvent();
    PrintToLog("@ModB rules_core: event " + IntToString(GetEventType(ev)));
}

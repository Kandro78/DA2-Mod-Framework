// Test only: what the game itself sees of the merged files. Abilities are table 1, the talk table goes through the engine.
void main()
{
    PrintToLog("@mftest name " + GetStringByStringId(379934));
    PrintToLog("@mftest desc " + GetStringByStringId(6204316));
    PrintToLog("@mftest cost " + FloatToString(GetM2DAFloat(1, "Cost", 101010)));
    PrintToLog("@mftest cooldown " + FloatToString(GetM2DAFloat(1, "Cooldown", 101010)));
    PrintToLog("@mftest pack text " + GetStringByStringId(379935));
    PrintToLog("@mftest pack cost " + FloatToString(GetM2DAFloat(1, "Cost", 101020)));
    PrintToLog("@mftest points " + IntToString(GetHashedM2DAInt(1, 946347110, 101010)) + " " + IntToString(GetHashedM2DAInt(1, 946347110, 213020)));
    PrintToLog("@mftest haste " + IntToString(GetHashedM2DAInt(1, 269175082, 304020)));
    PrintToLog("@mftest patch " + IntToString(GetM2DAInt(139, "ValidForTarget", 31)));
}

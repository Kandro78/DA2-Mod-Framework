static bool TestKey(size_t) { return false; }
static void TestFrame(IDXGISwapChain*) {}
static void TestTick() { static bool d; if (!d) { d = true; Log("MFTEST first tick"); } }

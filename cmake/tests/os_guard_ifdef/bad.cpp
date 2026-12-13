// Fixture: must FAIL the OS-code check (OS-specific #if).
#ifdef __linux__
int x = 1;
#endif

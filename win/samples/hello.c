#include <windows.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
int main(int argc, char **argv) {
    char path[MAX_PATH]; OSVERSIONINFOA v = { sizeof v };
    GetModuleFileNameA(NULL, path, sizeof path); GetVersionExA(&v);
    printf("Hello from a Windows program!\n  exe     : %s\n  windows : %lu.%lu build %lu\n", path, v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
    for (int i = 1; i < argc; i++) printf("  argv[%d] : %s\n", i, argv[i]);
    printf("  math    : sqrt(2)=%.6f pow(2,0.5)=%.6f sin(1)=%.6f\n", sqrt(argc + 1.0), pow(argc + 1.0, 0.5), sin(argc));
    MessageBoxA(NULL, "message box text", "title", MB_OK);
    return argc > 1 ? atoi(argv[1]) : 0;
}

#include <windows.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s (error %lu)\n", __LINE__, #x, GetLastError()); return 1; } } while (0)
int main(void) {
    DWORD n; char b[64] = {0}; WIN32_FIND_DATAA fd; WIN32_FIND_DATAW fw; LARGE_INTEGER sz; HANDLE h;
    CreateDirectoryA("C:\\tmp\\wt", NULL);
    h = CreateFileA("C:\\tmp\\wt\\One.txt", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); CHECK(h != INVALID_HANDLE_VALUE);
    CHECK(WriteFile(h, "windows file", 12, &n, NULL) && n == 12); SetFilePointer(h, 8, NULL, FILE_BEGIN); CHECK(ReadFile(h, b, 60, &n, NULL) && n == 4 && !strcmp(b, "file"));
    CHECK(GetFileSizeEx(h, &sz) && sz.QuadPart == 12); CloseHandle(h);
    CHECK(GetFileAttributesA("c:\\TMP\\WT\\ONE.TXT") != INVALID_FILE_ATTRIBUTES);           /* ignores case */
    CHECK(CreateFileA("C:\\none\\x", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND);
    h = CreateFileW(L"C:\\tmp\\wt\\\u65e5\u672c.txt", GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL); CHECK(h != INVALID_HANDLE_VALUE); CloseHandle(h);
    int cnt = 0, jp = 0; h = FindFirstFileW(L"C:\\tmp\\wt\\*.txt", &fw); CHECK(h != INVALID_HANDLE_VALUE); do { cnt++; jp |= fw.cFileName[0] == 0x65e5; } while (FindNextFileW(h, &fw)); FindClose(h); CHECK(cnt == 2 && jp);
    FILE *f = fopen("C:\\tmp\\wt\\t.dat", "wb+"); CHECK(f); for (int i = 0; i < 5000; i++) fwrite(&i, 4, 1, f); fseek(f, 4 * 1234, SEEK_SET); int v = 0; fread(&v, 4, 1, f); CHECK(v == 1234 && ftell(f) == 4940); fclose(f);
    h = CreateFileA("C:\\tmp\\wt\\t.dat", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); HANDLE m = CreateFileMappingA(h, NULL, PAGE_READONLY, 0, 0, NULL); int *p = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0); CHECK(p && p[4321] == 4321); UnmapViewOfFile(p); CloseHandle(h);
    CHECK(MoveFileA("C:\\tmp\\wt\\t.dat", "C:\\tmp\\wt\\u.dat")); CHECK(DeleteFileA("C:\\tmp\\wt\\u.dat")); CHECK(DeleteFileA("C:\\tmp\\wt\\One.txt")); CHECK(DeleteFileW(L"C:\\tmp\\wt\\\u65e5\u672c.txt")); CHECK(RemoveDirectoryA("C:\\tmp\\wt"));
    h = FindFirstFileA("C:\\windows\\*.exe", &fd); CHECK(h != INVALID_HANDLE_VALUE);
    char *q = VirtualAlloc(NULL, 1 << 20, MEM_RESERVE, PAGE_NOACCESS); CHECK(q && VirtualAlloc(q + 8192, 4096, MEM_COMMIT, PAGE_READWRITE)); q[8192] = 7; MEMORY_BASIC_INFORMATION mi; CHECK(VirtualQuery(q + 8192, &mi, sizeof mi) && mi.Protect == PAGE_READWRITE); CHECK(VirtualFree(q, 0, MEM_RELEASE));
    printf("files: all passed\n"); return 0;
}

#include <windows.h>
#include <stdio.h>
static CRITICAL_SECTION cs; static CONDITION_VARIABLE cv; static int total, ready; static HANDLE ev, sem; static __thread int tls = 5;
static DWORD WINAPI work(void *p) { WaitForSingleObject(ev, INFINITE); for (int i = 0; i < 20000; i++) { EnterCriticalSection(&cs); total++; LeaveCriticalSection(&cs); } tls += (int)(INT_PTR)p; ReleaseSemaphore(sem, 1, NULL); return tls; }
static DWORD WINAPI signaler(void *p) { Sleep(30); EnterCriticalSection(&cs); ready = 1; LeaveCriticalSection(&cs); WakeConditionVariable(&cv); return 0; }
int main(void) {
    HANDLE t[4]; DWORD c, sum = 0; InitializeCriticalSection(&cs); InitializeConditionVariable(&cv); ev = CreateEventA(NULL, TRUE, FALSE, NULL); sem = CreateSemaphoreA(NULL, 0, 10, NULL);
    for (int i = 0; i < 4; i++) t[i] = CreateThread(NULL, 0, work, (void *)(INT_PTR)i, 0, NULL);
    if (WaitForSingleObject(t[0], 50) != WAIT_TIMEOUT) return 1;
    SetEvent(ev); if (WaitForMultipleObjects(4, t, TRUE, 10000) != WAIT_OBJECT_0) return 2;
    for (int i = 0; i < 4; i++) { GetExitCodeThread(t[i], &c); sum += c; CloseHandle(t[i]); if (WaitForSingleObject(sem, 0)) return 3; } if (WaitForSingleObject(sem, 0) != WAIT_TIMEOUT) return 4;
    HANDLE s = CreateThread(NULL, 0, signaler, NULL, 0, NULL); EnterCriticalSection(&cs); while (!ready) if (!SleepConditionVariableCS(&cv, &cs, 5000)) return 5; LeaveCriticalSection(&cs); WaitForSingleObject(s, INFINITE);
    STARTUPINFOA si = { sizeof si }; PROCESS_INFORMATION pi; char cmd[] = "C:\\windows\\hello.exe 7"; if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return 6; WaitForSingleObject(pi.hProcess, INFINITE); GetExitCodeProcess(pi.hProcess, &c);
    printf("threads: total=%d sum=%lu tls=%d child=%lu\n", total, sum, tls, c); return 0;
}

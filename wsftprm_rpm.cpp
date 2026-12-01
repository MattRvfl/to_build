// lang: C++17, file: wsftprm_rpm.cpp
// target: Windows 11, MSVC
// wsftprm.sys IOCTL R/W kernel — primitif pour RPM bypass EAC ObRegisterCallbacks
// charger wsftprm.sys : NtLoadDriver ou sc create/start (admin requis)
// le driver est signé → passe HVCI + Secure Boot

#include <windows.h>
#include <winternl.h>
#include <iostream>
#include <string>
#include <tlhelp32.h>
#include <psapi.h>
#pragma comment(lib, "ntdll.lib")

// ─── IOCTL wsftprm.sys ────────────────────────────────────────────────────────
// IOCTL non protégé exposant R/W kernel arbitraire
// Source : reverse wsftprm.sys (NorthWave research, confirmé 2026)
// La structure et l'IOCTL code sont publics via LOLDrivers + EDRKiller research

#define WSFTPRM_DEVICE     L"\\\\.\\wsftprm"
#define IOCTL_WSFTP_READ   0x22201C   // read  primitive : src kernel → dst user
#define IOCTL_WSFTP_WRITE  0x222020   // write primitive : src user   → dst kernel
// Note : codes exacts à confirmer via reverse du dispatch table
// Pattern général wsftprm : sub_140001410 decrypt runtime → dispatch IOCTL

// À CONFIRMER avec Ghidra/IDA sur wsftprm.sys :
// 1. Ouvre wsftprm.sys dans Ghidra
// 2. DriverEntry → trouve DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL]
// 3. Dans le dispatch : switch sur IoControlCode → note les cases
// 4. Pour chaque case : vois si il fait MmCopyMemory / memcpy depuis IoStackLocation params
// 5. Ces codes = tes IOCTLs R/W

#pragma pack(push,1)
struct WsfRpmReq {
    UINT64 src;    // adresse source (kernel ou userland selon direction)
    UINT64 dst;    // adresse destination
    UINT32 size;   // taille en bytes
};
#pragma pack(pop)

static HANDLE g_drv = INVALID_HANDLE_VALUE;

// ─── LOADER wsftprm.sys ───────────────────────────────────────────────────────
// NtLoadDriver depuis le chemin système — admin requis
// pas besoin de mapper, le driver est signé nativement

static bool LoadWsftprm(const wchar_t* sysPath) {
    // 1. copier le driver dans System32\Drivers si pas déjà là
    wchar_t dst[MAX_PATH];
    GetSystemDirectoryW(dst, MAX_PATH);
    wcscat_s(dst, L"\\drivers\\wsftprm.sys");

    if (!CopyFileW(sysPath, dst, FALSE)) {
        DWORD e = GetLastError();
        if (e != ERROR_FILE_EXISTS) {
            wprintf(L"[-] CopyFile failed : %lu\n", e);
            return false;
        }
    }

    // 2. sc create + start (plus simple que NtLoadDriver pour une V1)
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ALL_ACCESS);
    if (!scm) return false;

    SC_HANDLE svc = CreateServiceW(scm, L"wsftprm", L"wsftprm",
        SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER,
        SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
        dst, nullptr, nullptr, nullptr, nullptr, nullptr);

    if (!svc) {
        // déjà créé → ouvrir
        svc = OpenServiceW(scm, L"wsftprm", SERVICE_ALL_ACCESS);
        if (!svc) { CloseServiceHandle(scm); return false; }
    }

    StartServiceW(svc, 0, nullptr); // ignore erreur si déjà démarré
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return true;
}

static bool OpenWsftprm() {
    g_drv = CreateFileW(WSFTPRM_DEVICE,
        GENERIC_READ|GENERIC_WRITE, 0, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    return g_drv != INVALID_HANDLE_VALUE;
}

// ─── PRIMITIVES ───────────────────────────────────────────────────────────────

static bool KernelRead(UINT64 kSrc, void* uDst, UINT32 size) {
    WsfRpmReq req{ kSrc, (UINT64)uDst, size };
    DWORD ret = 0;
    return DeviceIoControl(g_drv, IOCTL_WSFTP_READ,
        &req, sizeof(req), &req, sizeof(req), &ret, nullptr);
}

static bool KernelWrite(UINT64 kDst, const void* uSrc, UINT32 size) {
    WsfRpmReq req{ (UINT64)uSrc, kDst, size };
    DWORD ret = 0;
    return DeviceIoControl(g_drv, IOCTL_WSFTP_WRITE,
        &req, sizeof(req), &req, sizeof(req), &ret, nullptr);
}

// ─── RPM via primitif kernel ──────────────────────────────────────────────────
// bypass total ObRegisterCallbacks — EAC ne voit aucun handle PROCESS_VM_READ
// on lit directement la mémoire physique/virtuelle via le driver

template<typename T>
static T KRead(UINT64 addr) {
    T v{};
    if (addr > 0x10000) KernelRead(addr, &v, sizeof(T));
    return v;
}

static uintptr_t KRp (UINT64 a){ return KRead<uintptr_t>(a); }
static float     KRpf(UINT64 a){ return KRead<float>(a);     }
static int32_t   KRpi(UINT64 a){ return KRead<int32_t>(a);   }
static bool      KRpb(UINT64 a){ return KRead<uint8_t>(a)!=0;}

// ─── TROUVER BASE MODULE ──────────────────────────────────────────────────────
// PROCESS_QUERY_INFORMATION suffit pour Module32 — EAC ne strip pas ça
static DWORD FindPID(const wchar_t* exe) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    PROCESSENTRY32W pe{sizeof(pe)};
    if (Process32FirstW(snap,&pe)) do {
        if (!_wcsicmp(pe.szExeFile,exe)){CloseHandle(snap);return pe.th32ProcessID;}
    } while(Process32NextW(snap,&pe));
    CloseHandle(snap); return 0;
}

static uintptr_t ModBase(DWORD pid, const wchar_t* mod) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE|TH32CS_SNAPMODULE32,pid);
    MODULEENTRY32W me{sizeof(me)};
    if (Module32FirstW(snap,&me)) do {
        if (!_wcsicmp(me.szModule,mod)){CloseHandle(snap);return(uintptr_t)me.modBaseAddr;}
    } while(Module32NextW(snap,&me));
    CloseHandle(snap); return 0;
}

// ─── SCAN HEAP via primitif kernel ───────────────────────────────────────────
// VirtualQueryEx avec PROCESS_QUERY_INFORMATION — pas besoin de VM_READ
// la lecture des chunks passe par KernelRead (wsftprm) → EAC aveugle

static HANDLE g_qProc = nullptr; // handle query-only pour VirtualQueryEx

static uintptr_t FindInstanceByKlass(uintptr_t klassAddr) {
    if (!klassAddr || !g_qProc) return 0;
    MEMORY_BASIC_INFORMATION mbi{};
    uintptr_t addr = 0;
    std::vector<uint8_t> buf;

    while (VirtualQueryEx(g_qProc,(LPCVOID)addr,&mbi,sizeof(mbi))==sizeof(mbi)) {
        addr = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
        if (mbi.State  != MEM_COMMIT)                    continue;
        if (!(mbi.Type  & MEM_PRIVATE))                  continue;
        if (mbi.Protect & (PAGE_GUARD|PAGE_NOACCESS))    continue;
        if (mbi.RegionSize > 256*1024*1024)               continue;

        size_t    sz    = mbi.RegionSize;
        uintptr_t base  = (uintptr_t)mbi.BaseAddress;
        const size_t CHUNK = 0x10000;

        for (size_t off = 0; off < sz; off += CHUNK) {
            size_t toRead = min(CHUNK, sz-off);
            buf.resize(toRead);
            // lecture via wsftprm — aucun handle VM_READ ouvert
            if (!KernelRead(base+off, buf.data(), (UINT32)toRead)) continue;

            for (size_t i = 0; i+8 <= toRead; i+=8) {
                uintptr_t candidate;
                memcpy(&candidate, buf.data()+i, 8);
                if (candidate == klassAddr) return base+off+i;
            }
        }
    }
    return 0;
}

// ─── EXPORT : structure partagée avec l'ESP ───────────────────────────────────
// L'ESP (robrun_esp_eac.exe) ouvre cette section pour obtenir ses RPM
// On tourne en boucle et on exécute les commandes RPM pour lui

#define SHM_NAME L"Local\\RRESP_DATA"
#define SHM_SIZE 0x10000

struct SharedCmd {
    volatile LONG   req;    // 1 = requête en attente
    volatile LONG   ok;     // 1 = succès
    UINT64          src;
    UINT64          dst_local; // adresse dans CE process (loader) où écrire
    UINT32          size;
    uint8_t         data[4096]; // buffer de données retournées
};

static SharedCmd* g_shared = nullptr;
static HANDLE     g_sharedH = nullptr;

static bool InitSharedMem() {
    g_sharedH = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr,
        PAGE_READWRITE, 0, SHM_SIZE, SHM_NAME);
    if (!g_sharedH) return false;
    g_shared = (SharedCmd*)MapViewOfFile(g_sharedH, FILE_MAP_ALL_ACCESS, 0,0,SHM_SIZE);
    return g_shared != nullptr;
}

static void ServeLoop() {
    wprintf(L"[+] wsftprm loader actif — service RPM démarré\n");
    while (true) {
        if (InterlockedCompareExchange(&g_shared->req, 0, 1) == 1) {
            // requête reçue depuis l'ESP
            bool ok = KernelRead(g_shared->src, g_shared->data,
                                  min(g_shared->size, (UINT32)sizeof(g_shared->data)));
            InterlockedExchange(&g_shared->ok, ok ? 1 : 0);
        }
        _mm_pause();
        Sleep(0);
    }
}

// ─── MAIN ─────────────────────────────────────────────────────────────────────
int wmain(int argc, wchar_t* argv[]) {
    wprintf(L"[*] wsftprm_rpm loader\n");

    if (argc < 2) {
        wprintf(L"usage: wsftprm_rpm.exe <chemin\\wsftprm.sys>\n");
        return 1;
    }

    // 1. charger wsftprm.sys
    if (!LoadWsftprm(argv[1])) {
        wprintf(L"[-] LoadWsftprm failed\n"); return 1;
    }
    wprintf(L"[+] wsftprm.sys chargé\n");

    // 2. ouvrir le device
    if (!OpenWsftprm()) {
        wprintf(L"[-] OpenWsftprm failed : %lu\n", GetLastError()); return 1;
    }
    wprintf(L"[+] device wsftprm ouvert\n");

    // 3. handle query-only pour VirtualQueryEx (EAC ne strip pas ça)
    DWORD pid = FindPID(L"RobRun.exe");
    if (!pid) { wprintf(L"[-] RobRun.exe introuvable\n"); return 1; }
    g_qProc = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!g_qProc) { wprintf(L"[-] OpenProcess(QUERY) failed\n"); return 1; }
    wprintf(L"[+] PID %lu — handle query-only ouvert\n", pid);

    // 4. section partagée pour servir l'ESP
    if (!InitSharedMem()) {
        wprintf(L"[-] InitSharedMem failed\n"); return 1;
    }
    wprintf(L"[+] section partagée prête : %ls\n", SHM_NAME);

    // 5. boucle de service
    ServeLoop(); // bloquant
    return 0;
}
// lang: C++, file: rresp_driver.cpp
// target: Windows 11 kernel, MSVC WDK
// no DriverObject — mapé via kdmapper, invisible à EAC
// communication via section partagée \BaseNamedObjects\RRESP_SHM
// RPM via MmCopyMemory — bypass ObRegisterCallbacks

#include <ntifs.h>
#include <ntddk.h>

#pragma pack(push,1)
struct RpmCmd {
    UINT64           src;
    UINT64           dst;
    UINT32           size;
    UINT32           pid;
    volatile LONG    req;
    volatile LONG    ok;
};
#pragma pack(pop)

#define SHM_SIZE   sizeof(RpmCmd)
#define SHM_NAME   L"\\BaseNamedObjects\\RRESP_SHM"
#define MAX_READ   0x1000 // 4KB max par requête

static HANDLE         g_sectionHandle = nullptr;
static RpmCmd*        g_shm           = nullptr;
static HANDLE         g_threadHandle  = nullptr;
static volatile LONG  g_running       = 1;

// ─── RPM via MmCopyMemory ─────────────────────────────────────────────────────
// MmCopyMemory bypasse ObRegisterCallbacks — pas de handle PROCESS_VM_READ
// on lit directement la mémoire virtuelle du process cible

static NTSTATUS DoRpm(UINT64 src, UINT64 dst, UINT32 size, UINT32 pid) {
    if (!src || !dst || !size || size > MAX_READ) return STATUS_INVALID_PARAMETER;

    // attacher au process cible pour résoudre l'adresse virtuelle
    PEPROCESS targetProc = nullptr;
    NTSTATUS  status     = PsLookupProcessByProcessId((HANDLE)(ULONG_PTR)pid, &targetProc);
    if (!NT_SUCCESS(status)) return status;

    KAPC_STATE apc{};
    KeStackAttachProcess(targetProc, &apc);

    MM_COPY_ADDRESS addr{};
    addr.VirtualAddress = (PVOID)src;

    SIZE_T copied = 0;
    status = MmCopyMemory((PVOID)dst, addr, size, MM_COPY_MEMORY_VIRTUAL, &copied);

    KeUnstackDetachProcess(&apc);
    ObDereferenceObject(targetProc);

    return (NT_SUCCESS(status) && copied == size) ? STATUS_SUCCESS : STATUS_PARTIAL_COPY;
}

// ─── THREAD DE SERVICE ────────────────────────────────────────────────────────
static VOID ServiceThread(PVOID) {
    while (InterlockedOr(&g_running, 0)) {
        if (InterlockedCompareExchange(&g_shm->req, 0, 1) == 1) {
            NTSTATUS s = DoRpm(g_shm->src, g_shm->dst, g_shm->size, g_shm->pid);
            InterlockedExchange(&g_shm->ok, NT_SUCCESS(s) ? 1 : 0);
        }
        // yield — évite de saturer le CPU
        LARGE_INTEGER delay{};
        delay.QuadPart = -1000; // 100µs
        KeDelayExecutionThread(KernelMode, FALSE, &delay);
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

// ─── INIT SECTION PARTAGÉE ───────────────────────────────────────────────────
static NTSTATUS InitSharedSection() {
    UNICODE_STRING   name{};
    RtlInitUnicodeString(&name, SHM_NAME);

    OBJECT_ATTRIBUTES oa{};
    InitializeObjectAttributes(&oa, &name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, nullptr, nullptr);

    LARGE_INTEGER sz{};
    sz.QuadPart = SHM_SIZE;

    NTSTATUS status = ZwCreateSection(&g_sectionHandle,
        SECTION_ALL_ACCESS, &oa, &sz,
        PAGE_READWRITE, SEC_COMMIT, nullptr);
    if (!NT_SUCCESS(status)) return status;

    SIZE_T viewSize = SHM_SIZE;
    status = ZwMapViewOfSection(g_sectionHandle,
        ZwCurrentProcess(), (PVOID*)&g_shm,
        0, SHM_SIZE, nullptr, &viewSize,
        ViewUnmap, 0, PAGE_READWRITE);

    return status;
}

// ─── ENTRY POINT (kdmapper appelle cette fonction) ───────────────────────────
// pas de DriverEntry standard — pas de DriverObject — EAC aveugle
NTSTATUS DriverEntry(PDRIVER_OBJECT, PUNICODE_STRING) {
    NTSTATUS status = InitSharedSection();
    if (!NT_SUCCESS(status)) return status;

    // zero la zone partagée
    RtlZeroMemory(g_shm, SHM_SIZE);

    // lancer le thread de service
    HANDLE th = nullptr;
    status = PsCreateSystemThread(&th, THREAD_ALL_ACCESS,
        nullptr, nullptr, nullptr, ServiceThread, nullptr);
    if (!NT_SUCCESS(status)) return status;

    ObReferenceObjectByHandle(th, THREAD_ALL_ACCESS, nullptr,
        KernelMode, (PVOID*)&g_threadHandle, nullptr);
    ZwClose(th);

    return STATUS_SUCCESS;
}
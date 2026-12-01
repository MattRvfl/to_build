// lang: C++17, file: km_bridge.h, target: Windows 11, MSVC x64
#pragma once
#include <windows.h>
#include <cstdint>

#ifdef __cplusplus
extern "C" {
#endif

bool ReadKernelMemory(uintptr_t src, void* dst, size_t size);
bool WriteKernelMemory(uintptr_t dst, void* src, size_t size);
uintptr_t KM_CallKernelFunc(const char* name, uintptr_t a1, uintptr_t a2);
bool KM_Init();

#ifdef __cplusplus
}
#endif

static uintptr_t g_targetEPROCESS = 0;
static uintptr_t g_targetDirBase  = 0;

inline bool KM_AttachProcess(DWORD pid) {
    uintptr_t eproc = 0;
    eproc = KM_CallKernelFunc("PsLookupProcessByProcessId", (uintptr_t)pid, (uintptr_t)&eproc);
    if (!eproc) return false;
    g_targetEPROCESS = eproc;
    ReadKernelMemory(eproc + 0x28, &g_targetDirBase, 8);
    return g_targetDirBase != 0;
}

inline uintptr_t VirtToPhys(uintptr_t virt) {
    if (!g_targetDirBase) return 0;
    auto idx = [](uintptr_t v, int shift) { return (v >> shift) & 0x1FF; };
    uintptr_t pml4e_phys = (g_targetDirBase & ~0xFFFull) + idx(virt, 39) * 8;
    uintptr_t pml4e = 0; ReadKernelMemory(pml4e_phys, &pml4e, 8);
    if (!(pml4e & 1)) return 0;
    uintptr_t pdpte_phys = (pml4e & 0xFFFFFFFFF000ull) + idx(virt, 30) * 8;
    uintptr_t pdpte = 0; ReadKernelMemory(pdpte_phys, &pdpte, 8);
    if (!(pdpte & 1)) return 0;
    if (pdpte & (1 << 7)) return (pdpte & 0xFFFFFC0000000ull) + (virt & 0x3FFFFFFFull);
    uintptr_t pde_phys = (pdpte & 0xFFFFFFFFF000ull) + idx(virt, 21) * 8;
    uintptr_t pde = 0; ReadKernelMemory(pde_phys, &pde, 8);
    if (!(pde & 1)) return 0;
    if (pde & (1 << 7)) return (pde & 0xFFFFFFFE00000ull) + (virt & 0x1FFFFFull);
    uintptr_t pte_phys = (pde & 0xFFFFFFFFF000ull) + idx(virt, 12) * 8;
    uintptr_t pte = 0; ReadKernelMemory(pte_phys, &pte, 8);
    if (!(pte & 1)) return 0;
    return (pte & 0xFFFFFFFFF000ull) + (virt & 0xFFFull);
}

inline bool KM_Read(uintptr_t virt, void* buf, size_t size) {
    uint8_t* dst = (uint8_t*)buf;
    while (size > 0) {
        uintptr_t phys = VirtToPhys(virt);
        if (!phys) return false;
        size_t chunk = 0x1000 - (virt & 0xFFF);
        if (chunk > size) chunk = size;
        if (!ReadKernelMemory(phys, dst, chunk)) return false;
        virt += chunk; dst += chunk; size -= chunk;
    }
    return true;
}
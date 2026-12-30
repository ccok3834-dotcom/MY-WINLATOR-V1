#include "mywine.h"
#include <string.h>
#include <ctype.h>

static int str_icmp(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

LoadedDll *mywine_dll_register(MyWineProcess *proc, const char *name, uint64_t handle) {
    if (!proc || !name) return NULL;
    LoadedDll *existing = mywine_dll_find(proc, name);
    if (existing) return existing;

    for (size_t i = 0; i < MYWINE_MAX_DLLS; i++) {
        if (!proc->dlls[i].loaded) {
            proc->dlls[i].loaded = true;
            strncpy(proc->dlls[i].name, name, sizeof(proc->dlls[i].name) - 1);
            proc->dlls[i].name[sizeof(proc->dlls[i].name) - 1] = '\0';
            proc->dlls[i].base_handle = handle;
            proc->dlls[i].export_count = 0;
            return &proc->dlls[i];
        }
    }
    return NULL;
}

LoadedDll *mywine_dll_find(MyWineProcess *proc, const char *name) {
    if (!proc || !name) return NULL;
    for (size_t i = 0; i < MYWINE_MAX_DLLS; i++) {
        if (proc->dlls[i].loaded && str_icmp(proc->dlls[i].name, name) == 0) {
            return &proc->dlls[i];
        }
    }
    return NULL;
}

bool mywine_dll_add_export(LoadedDll *dll, const char *func_name, uint64_t addr) {
    if (!dll || !func_name || dll->export_count >= MYWINE_MAX_DLL_EXPORTS) return false;
    DllExportSymbol *sym = &dll->exports[dll->export_count++];
    strncpy(sym->name, func_name, sizeof(sym->name) - 1);
    sym->name[sizeof(sym->name) - 1] = '\0';
    sym->address = addr;
    return true;
}

uint64_t mywine_dll_resolve(MyWineProcess *proc, const char *dll_name, const char *func_name) {
    LoadedDll *dll = mywine_dll_find(proc, dll_name);
    if (!dll || !func_name) return 0;
    for (uint32_t i = 0; i < dll->export_count; i++) {
        if (strcmp(dll->exports[i].name, func_name) == 0) {
            return dll->exports[i].address;
        }
    }
    return 0;
}

bool mywine_dll_lookup_by_addr(const MyWineProcess *proc, uint64_t addr, const char **out_dll, const char **out_func) {
    if (!proc) return false;
    for (size_t i = 0; i < MYWINE_MAX_DLLS; i++) {
        if (!proc->dlls[i].loaded) continue;
        for (uint32_t j = 0; j < proc->dlls[i].export_count; j++) {
            if (proc->dlls[i].exports[j].address == addr) {
                if (out_dll) *out_dll = proc->dlls[i].name;
                if (out_func) *out_func = proc->dlls[i].exports[j].name;
                return true;
            }
        }
    }
    return false;
}

void mywine_dll_init_system(MyWineProcess *proc) {
    if (!proc) return;

    LoadedDll *k32 = mywine_dll_register(proc, "KERNEL32.DLL", 0x7FF800010000ULL);
    if (k32) {
        mywine_dll_add_export(k32, "GetLastError",     0x7FF800010100ULL);
        mywine_dll_add_export(k32, "SetLastError",     0x7FF800010110ULL);
        mywine_dll_add_export(k32, "GetModuleHandleA", 0x7FF800010120ULL);
        mywine_dll_add_export(k32, "GetProcAddress",   0x7FF800010130ULL);
        mywine_dll_add_export(k32, "VirtualAlloc",     0x7FF800010140ULL);
        mywine_dll_add_export(k32, "VirtualFree",      0x7FF800010150ULL);
        mywine_dll_add_export(k32, "CreateFileA",      0x7FF800010160ULL);
        mywine_dll_add_export(k32, "ReadFile",         0x7FF800010170ULL);
        mywine_dll_add_export(k32, "WriteFile",        0x7FF800010180ULL);
        mywine_dll_add_export(k32, "CloseHandle",      0x7FF800010190ULL);
        mywine_dll_add_export(k32, "ExitProcess",      0x7FF8000101A0ULL);
        mywine_dll_add_export(k32, "GetCommandLineA",  0x7FF8000101B0ULL);
    }

    LoadedDll *u32 = mywine_dll_register(proc, "USER32.DLL", 0x7FF800020000ULL);
    if (u32) {
        mywine_dll_add_export(u32, "MessageBoxA",      0x7FF800020100ULL);
        mywine_dll_add_export(u32, "GetSystemMetrics", 0x7FF800020110ULL);
        mywine_dll_add_export(u32, "PostQuitMessage",  0x7FF800020120ULL);
    }
}

#ifndef MYWINE_H
#define MYWINE_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "mybox64.h"

#ifdef __cplusplus
extern "C" {
#endif

/* PE Constants */
#define PE_DOS_SIGNATURE  0x5A4Du     /* "MZ" */
#define PE_NT_SIGNATURE   0x00004550u /* "PE\0\0" */
#define PE_MACHINE_I386   0x014Cu
#define PE_MACHINE_AMD64  0x8664u
#define PE_MAGIC_PE32     0x010Bu
#define PE_MAGIC_PE32PLUS 0x020Bu

/* PE Section Characteristics */
#define PE_SCN_MEM_EXECUTE 0x20000000u
#define PE_SCN_MEM_READ    0x40000000u
#define PE_SCN_MEM_WRITE   0x80000000u

/* Base Relocation Types */
#define PE_REL_BASED_ABSOLUTE 0u
#define PE_REL_BASED_HIGHLOW  3u
#define PE_REL_BASED_DIR64    10u

/* Data directory indices */
#define PE_DIR_EXPORT     0
#define PE_DIR_IMPORT     1
#define PE_DIR_BASERELOC  5
#define PE_NUM_DIRS       16

/* Win32 API Trampoline Range (Phase 4) */
#define MYWINE_TRAMPOLINE_MIN 0x7FF800000000ULL
#define MYWINE_TRAMPOLINE_MAX 0x7FF8FFFFFFFFULL
#define MYWINE_CMDLINE_VA     0x7FFE0000ULL

/* Win32 Constants */
#define WIN_MEM_COMMIT    0x1000u
#define WIN_MEM_RESERVE   0x2000u
#define WIN_MEM_RELEASE   0x8000u
#define WIN_PAGE_READONLY          0x02u
#define WIN_PAGE_READWRITE         0x04u
#define WIN_PAGE_EXECUTE_READ      0x20u
#define WIN_PAGE_EXECUTE_READWRITE 0x40u

#define WIN_GENERIC_READ   0x80000000u
#define WIN_GENERIC_WRITE  0x40000000u
#define WIN_CREATE_NEW     1u
#define WIN_CREATE_ALWAYS  2u
#define WIN_OPEN_EXISTING  3u
#define WIN_OPEN_ALWAYS    4u

#define WIN_IDOK           1u
#define WIN_INVALID_HANDLE ((uint64_t)-1)

#define WIN_ERROR_SUCCESS            0u
#define WIN_ERROR_FILE_NOT_FOUND     2u
#define WIN_ERROR_PATH_NOT_FOUND     3u
#define WIN_ERROR_ACCESS_DENIED      5u
#define WIN_ERROR_INVALID_HANDLE     6u
#define WIN_ERROR_NOT_ENOUGH_MEMORY  8u
#define WIN_ERROR_INVALID_PARAMETER  87u
#define WIN_ERROR_MOD_NOT_FOUND      126u
#define WIN_ERROR_PROC_NOT_FOUND     127u
#define WIN_ERROR_ALREADY_EXISTS     183u

typedef enum {
    MYWINE_OK = 0,
    MYWINE_ERR_INVALID_ARG = -1,
    MYWINE_ERR_IO = -2,
    MYWINE_ERR_INVALID_DOS = -3,
    MYWINE_ERR_INVALID_PE = -4,
    MYWINE_ERR_UNSUPPORTED_ARCH = -5,
    MYWINE_ERR_OUT_OF_MEMORY = -6,
    MYWINE_ERR_NOT_FOUND = -7,
    MYWINE_ERR_LIMIT = -8
} MyWineStatus;

typedef struct {
    char name[9];
    uint32_t virtual_size;
    uint32_t virtual_address;
    uint32_t raw_size;
    uint32_t raw_pointer;
    uint32_t characteristics;
} PeSectionInfo;

typedef struct {
    uint32_t virtual_address;
    uint32_t size;
} PeDataDir;

#define PE_MAX_SECTIONS 32
#define PE_MAX_IMPORTS  64
#define PE_MAX_EXPORTS  64

typedef struct {
    char dll_name[64];
    char func_name[64];
    uint16_t ordinal;
    bool by_ordinal;
    uint32_t iat_rva;
    uint64_t resolved_address;
} PeImportEntry;

typedef struct {
    char func_name[64];
    uint32_t rva;
    uint16_t ordinal;
} PeExportEntry;

typedef struct {
    bool is_valid;
    bool is_64bit;
    uint16_t machine;
    uint16_t num_sections;
    uint16_t characteristics;
    uint32_t entry_point_rva;
    uint64_t image_base;
    uint64_t loaded_base;
    uint32_t size_of_image;
    uint32_t size_of_headers;
    PeDataDir dirs[PE_NUM_DIRS];
    PeSectionInfo sections[PE_MAX_SECTIONS];
    PeImportEntry imports[PE_MAX_IMPORTS];
    uint32_t import_count;
    PeExportEntry exports[PE_MAX_EXPORTS];
    uint32_t export_count;
    uint32_t reloc_block_count;
    uint32_t reloc_entry_count;
    uint32_t relocs_applied;
    uint32_t imports_bound;
    uint32_t imports_unresolved;
    char error_msg[128];
} PeImageInfo;

/* DLL Registry */
typedef struct {
    char name[64];
    uint64_t address;
} DllExportSymbol;

#define MYWINE_MAX_DLLS 16
#define MYWINE_MAX_DLL_EXPORTS 32

typedef struct {
    bool loaded;
    char name[64];
    uint64_t base_handle;
    DllExportSymbol exports[MYWINE_MAX_DLL_EXPORTS];
    uint32_t export_count;
} LoadedDll;

/* Handle table for files */
#define MYWINE_MAX_HANDLES 32

typedef struct {
    bool in_use;
    int fd_or_state;
    void *fp; /* FILE* */
    char path[256];
    uint32_t access;
} WinHandle;

/* Process Runtime */
typedef struct {
    bool initialized;
    bool running;
    bool exited;
    int exit_code;
    uint32_t pid;
    uint32_t last_error;
    uint64_t api_calls_dispatched; /* Phase 4 */
    int desktop_width;             /* Phase 4: for GetSystemMetrics */
    int desktop_height;            /* Phase 4 */
    char last_message_box[256];    /* Phase 4: USER32 MessageBoxA capture */
    char container_root[256];
    char command_line[512];
    MyBox64Cpu cpu;
    PeImageInfo main_image;
    LoadedDll dlls[MYWINE_MAX_DLLS];
    WinHandle handles[MYWINE_MAX_HANDLES];
} MyWineProcess;

/* pe_loader.c */
MyWineStatus mywine_pe_parse_memory(const uint8_t *data, size_t size, PeImageInfo *out);
MyWineStatus mywine_pe_parse_file(const char *path, PeImageInfo *out);
const char *mywine_pe_arch_name(const PeImageInfo *info);
uint32_t mywine_pe_rva_to_offset(const PeImageInfo *info, uint32_t rva);
uint32_t mywine_pe_find_export_rva(const PeImageInfo *info, const char *func_name);
MyWineStatus mywine_pe_map_to_cpu(const uint8_t *data, size_t size, const PeImageInfo *info, MyBox64Cpu *cpu);
MyWineStatus mywine_pe_map_at_base(const uint8_t *data, size_t size, PeImageInfo *info, MyBox64Cpu *cpu, uint64_t loaded_base);
MyWineStatus mywine_pe_apply_relocations(const uint8_t *data, size_t size, PeImageInfo *info, MyBox64Cpu *cpu, uint64_t loaded_base);
MyWineStatus mywine_pe_bind_imports(const uint8_t *data, size_t size, PeImageInfo *info, MyWineProcess *proc, uint64_t loaded_base);

/* dll.c */
void mywine_dll_init_system(MyWineProcess *proc);
LoadedDll *mywine_dll_register(MyWineProcess *proc, const char *name, uint64_t handle);
LoadedDll *mywine_dll_find(MyWineProcess *proc, const char *name);
bool mywine_dll_add_export(LoadedDll *dll, const char *func_name, uint64_t addr);
uint64_t mywine_dll_resolve(MyWineProcess *proc, const char *dll_name, const char *func_name);
bool mywine_dll_lookup_by_addr(const MyWineProcess *proc, uint64_t addr, const char **out_dll, const char **out_func);

/* process.c */
MyWineStatus mywine_process_init(MyWineProcess *proc, const char *container_root, const char *cmdline, size_t mem_limit);
void mywine_process_destroy(MyWineProcess *proc);
MyWineStatus mywine_process_load_exe(MyWineProcess *proc, const char *exe_path);
MyWineStatus mywine_process_load_exe_at(MyWineProcess *proc, const char *exe_path, uint64_t override_base);
MyBox64Status mywine_process_step(MyWineProcess *proc); /* Phase 4: dispatches IAT trampolines */
MyBox64Status mywine_process_run(MyWineProcess *proc, uint64_t max_steps);

/* kernel32.c */
uint32_t win_GetLastError(MyWineProcess *proc);
void win_SetLastError(MyWineProcess *proc, uint32_t err);
uint64_t win_GetModuleHandleA(MyWineProcess *proc, const char *module_name);
uint64_t win_GetProcAddress(MyWineProcess *proc, uint64_t module_handle, const char *proc_name);
uint64_t win_VirtualAlloc(MyWineProcess *proc, uint64_t addr, size_t size, uint32_t alloc_type, uint32_t protect);
bool win_VirtualFree(MyWineProcess *proc, uint64_t addr, size_t size, uint32_t free_type);
uint64_t win_CreateFileA(MyWineProcess *proc, const char *filename, uint32_t desired_access, uint32_t creation_disp);
bool win_ReadFile(MyWineProcess *proc, uint64_t handle, void *buffer, uint32_t to_read, uint32_t *bytes_read);
bool win_WriteFile(MyWineProcess *proc, uint64_t handle, const void *buffer, uint32_t to_write, uint32_t *bytes_written);
bool win_CloseHandle(MyWineProcess *proc, uint64_t handle);
void win_ExitProcess(MyWineProcess *proc, uint32_t exit_code);
const char *win_GetCommandLineA(MyWineProcess *proc);

/* winapi.c (Phase 4 dispatcher) */
typedef struct {
    const char *dll;
    const char *name;
    bool implemented;
} WinApiStatusEntry;

size_t mywine_get_api_status_table(const WinApiStatusEntry **out_table);
bool mywine_is_api_implemented(const char *dll_name, const char *func_name);
bool mywine_dispatch_trampoline(MyWineProcess *proc, uint64_t target_addr);

#ifdef __cplusplus
}
#endif

#endif /* MYWINE_H */

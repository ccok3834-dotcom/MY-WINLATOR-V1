#include "mywine.h"
#include <stdio.h>
#include <string.h>

static bool is_path_safe_in_container(const char *rel_path) {
    if (!rel_path || rel_path[0] == '\0') return false;
    if (rel_path[0] == '/' || rel_path[0] == '\\') return false;
    if (strstr(rel_path, "..") != NULL) return false;
    return true;
}

uint32_t win_GetLastError(MyWineProcess *proc) {
    return proc ? proc->last_error : WIN_ERROR_INVALID_PARAMETER;
}

void win_SetLastError(MyWineProcess *proc, uint32_t err) {
    if (proc) proc->last_error = err;
}

uint64_t win_GetModuleHandleA(MyWineProcess *proc, const char *module_name) {
    if (!proc) return 0;
    if (module_name == NULL) {
        return proc->main_image.is_valid ? proc->main_image.image_base : 0x00400000ULL;
    }
    LoadedDll *dll = mywine_dll_find(proc, module_name);
    if (!dll) {
        proc->last_error = WIN_ERROR_MOD_NOT_FOUND;
        return 0;
    }
    proc->last_error = WIN_ERROR_SUCCESS;
    return dll->base_handle;
}

uint64_t win_GetProcAddress(MyWineProcess *proc, uint64_t module_handle, const char *proc_name) {
    if (!proc || !proc_name) {
        if (proc) proc->last_error = WIN_ERROR_INVALID_PARAMETER;
        return 0;
    }
    for (size_t i = 0; i < MYWINE_MAX_DLLS; i++) {
        if (proc->dlls[i].loaded && proc->dlls[i].base_handle == module_handle) {
            for (uint32_t j = 0; j < proc->dlls[i].export_count; j++) {
                if (strcmp(proc->dlls[i].exports[j].name, proc_name) == 0) {
                    proc->last_error = WIN_ERROR_SUCCESS;
                    return proc->dlls[i].exports[j].address;
                }
            }
            proc->last_error = WIN_ERROR_PROC_NOT_FOUND;
            return 0;
        }
    }
    proc->last_error = WIN_ERROR_MOD_NOT_FOUND;
    return 0;
}

uint64_t win_VirtualAlloc(MyWineProcess *proc, uint64_t addr, size_t size, uint32_t alloc_type, uint32_t protect) {
    (void)alloc_type;
    if (!proc || size == 0) {
        if (proc) proc->last_error = WIN_ERROR_INVALID_PARAMETER;
        return 0;
    }
    size_t aligned = (size + 0xFFFULL) & ~0xFFFULL;
    uint64_t base = addr;
    if (base == 0) {
        base = mybox64_mem_find_free(&proc->cpu.mem, 0x10000000ULL, aligned);
        if (base == 0) {
            proc->last_error = WIN_ERROR_NOT_ENOUGH_MEMORY;
            return 0;
        }
    }

    uint32_t perm = MEM_PERM_READ;
    if (protect == WIN_PAGE_READWRITE) perm = MEM_PERM_RW;
    else if (protect == WIN_PAGE_EXECUTE_READ) perm = MEM_PERM_READ | MEM_PERM_EXEC;
    else if (protect == WIN_PAGE_EXECUTE_READWRITE) perm = MEM_PERM_RWX;

    MyBox64Status st = mybox64_mem_map(&proc->cpu.mem, base, aligned, perm);
    if (st != MYBOX64_OK) {
        proc->last_error = WIN_ERROR_NOT_ENOUGH_MEMORY;
        return 0;
    }
    proc->last_error = WIN_ERROR_SUCCESS;
    return base;
}

bool win_VirtualFree(MyWineProcess *proc, uint64_t addr, size_t size, uint32_t free_type) {
    (void)size;
    if (!proc || addr == 0 || free_type != WIN_MEM_RELEASE) {
        if (proc) proc->last_error = WIN_ERROR_INVALID_PARAMETER;
        return false;
    }
    MyBox64Status st = mybox64_mem_unmap(&proc->cpu.mem, addr);
    if (st != MYBOX64_OK) {
        proc->last_error = WIN_ERROR_INVALID_PARAMETER;
        return false;
    }
    proc->last_error = WIN_ERROR_SUCCESS;
    return true;
}

uint64_t win_CreateFileA(MyWineProcess *proc, const char *filename, uint32_t desired_access, uint32_t creation_disp) {
    if (!proc || !filename) {
        if (proc) proc->last_error = WIN_ERROR_INVALID_PARAMETER;
        return WIN_INVALID_HANDLE;
    }
    if (!is_path_safe_in_container(filename)) {
        proc->last_error = WIN_ERROR_ACCESS_DENIED;
        return WIN_INVALID_HANDLE;
    }

    char full_path[512];
    snprintf(full_path, sizeof(full_path), "%s/%s", proc->container_root, filename);

    const char *mode = "rb";
    if (creation_disp == WIN_CREATE_ALWAYS || creation_disp == WIN_CREATE_NEW) {
        mode = (desired_access & WIN_GENERIC_READ) ? "w+b" : "wb";
    } else if (creation_disp == WIN_OPEN_EXISTING) {
        mode = (desired_access & WIN_GENERIC_WRITE) ? "r+b" : "rb";
    } else if (creation_disp == WIN_OPEN_ALWAYS) {
        mode = "a+b";
    }

    FILE *fp = fopen(full_path, mode);
    if (!fp) {
        proc->last_error = WIN_ERROR_FILE_NOT_FOUND;
        return WIN_INVALID_HANDLE;
    }

    for (size_t i = 0; i < MYWINE_MAX_HANDLES; i++) {
        if (!proc->handles[i].in_use) {
            proc->handles[i].in_use = true;
            proc->handles[i].fp = fp;
            proc->handles[i].access = desired_access;
            strncpy(proc->handles[i].path, full_path, sizeof(proc->handles[i].path) - 1);
            proc->last_error = WIN_ERROR_SUCCESS;
            return (uint64_t)(i + 100);
        }
    }

    fclose(fp);
    proc->last_error = WIN_ERROR_NOT_ENOUGH_MEMORY;
    return WIN_INVALID_HANDLE;
}

static WinHandle *lookup_handle(MyWineProcess *proc, uint64_t handle) {
    if (!proc || handle < 100) return NULL;
    size_t idx = (size_t)(handle - 100);
    if (idx >= MYWINE_MAX_HANDLES || !proc->handles[idx].in_use) return NULL;
    return &proc->handles[idx];
}

bool win_ReadFile(MyWineProcess *proc, uint64_t handle, void *buffer, uint32_t to_read, uint32_t *bytes_read) {
    WinHandle *wh = lookup_handle(proc, handle);
    if (!wh || !wh->fp || !buffer) {
        if (proc) proc->last_error = WIN_ERROR_INVALID_HANDLE;
        return false;
    }
    size_t n = fread(buffer, 1, to_read, (FILE *)wh->fp);
    if (bytes_read) *bytes_read = (uint32_t)n;
    proc->last_error = WIN_ERROR_SUCCESS;
    return true;
}

bool win_WriteFile(MyWineProcess *proc, uint64_t handle, const void *buffer, uint32_t to_write, uint32_t *bytes_written) {
    WinHandle *wh = lookup_handle(proc, handle);
    if (!wh || !wh->fp || !buffer) {
        if (proc) proc->last_error = WIN_ERROR_INVALID_HANDLE;
        return false;
    }
    size_t n = fwrite(buffer, 1, to_write, (FILE *)wh->fp);
    fflush((FILE *)wh->fp);
    if (bytes_written) *bytes_written = (uint32_t)n;
    proc->last_error = (n == to_write) ? WIN_ERROR_SUCCESS : WIN_ERROR_ACCESS_DENIED;
    return n == to_write;
}

bool win_CloseHandle(MyWineProcess *proc, uint64_t handle) {
    WinHandle *wh = lookup_handle(proc, handle);
    if (!wh) {
        if (proc) proc->last_error = WIN_ERROR_INVALID_HANDLE;
        return false;
    }
    if (wh->fp) fclose((FILE *)wh->fp);
    memset(wh, 0, sizeof(*wh));
    proc->last_error = WIN_ERROR_SUCCESS;
    return true;
}

void win_ExitProcess(MyWineProcess *proc, uint32_t exit_code) {
    if (!proc) return;
    proc->exited = true;
    proc->running = false;
    proc->exit_code = (int)exit_code;
    proc->cpu.halted = true;
}

const char *win_GetCommandLineA(MyWineProcess *proc) {
    return proc ? proc->command_line : "";
}

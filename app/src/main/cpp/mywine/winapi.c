#include "mywine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Honest registry distinguishing implemented vs unimplemented APIs */
static const WinApiStatusEntry g_api_table[] = {
    { "KERNEL32.DLL", "GetLastError",     true  },
    { "KERNEL32.DLL", "SetLastError",     true  },
    { "KERNEL32.DLL", "GetModuleHandleA", true  },
    { "KERNEL32.DLL", "GetProcAddress",   true  },
    { "KERNEL32.DLL", "VirtualAlloc",     true  },
    { "KERNEL32.DLL", "VirtualFree",      true  },
    { "KERNEL32.DLL", "CreateFileA",      true  },
    { "KERNEL32.DLL", "ReadFile",         true  },
    { "KERNEL32.DLL", "WriteFile",        true  },
    { "KERNEL32.DLL", "CloseHandle",      true  },
    { "KERNEL32.DLL", "ExitProcess",      true  },
    { "KERNEL32.DLL", "GetCommandLineA",  true  },
    { "USER32.DLL",   "MessageBoxA",      true  },
    { "USER32.DLL",   "GetSystemMetrics", true  },
    { "USER32.DLL",   "PostQuitMessage",  true  },
    { "KERNEL32.DLL", "CreateProcessA",   false },
    { "KERNEL32.DLL", "LoadLibraryA",     false },
    { "USER32.DLL",   "CreateWindowExA",  false },
    { "GDI32.DLL",    "BitBlt",           false },
    { "ADVAPI32.DLL", "RegOpenKeyExA",    false },
    { "WS2_32.DLL",   "WSAStartup",       false },
    { "D3D11.DLL",    "D3D11CreateDevice",false }
};

size_t mywine_get_api_status_table(const WinApiStatusEntry **out_table) {
    if (out_table) *out_table = g_api_table;
    return sizeof(g_api_table) / sizeof(g_api_table[0]);
}

bool mywine_is_api_implemented(const char *dll_name, const char *func_name) {
    if (!dll_name || !func_name) return false;
    size_t count = sizeof(g_api_table) / sizeof(g_api_table[0]);
    for (size_t i = 0; i < count; i++) {
        if (strcmp(g_api_table[i].dll, dll_name) == 0 &&
            strcmp(g_api_table[i].name, func_name) == 0) {
            return g_api_table[i].implemented;
        }
    }
    return false;
}

static bool read_guest_cstr(const MyBox64Cpu *cpu, uint64_t addr, char *out, size_t max_len) {
    if (!cpu || !out || max_len == 0) return false;
    out[0] = '\0';
    if (addr == 0) return false;
    for (size_t i = 0; i + 1 < max_len; i++) {
        uint8_t ch = 0;
        if (mybox64_mem_read(&cpu->mem, addr + i, &ch, 1) != MYBOX64_OK) {
            out[i] = '\0';
            return false;
        }
        out[i] = (char)ch;
        if (ch == '\0') return true;
    }
    out[max_len - 1] = '\0';
    return true;
}

static uint64_t read_win64_stack_arg(const MyBox64Cpu *cpu, size_t arg_index_zero_based) {
    /*
     * Called right AFTER popping the return address from [RSP].
     * Per Microsoft x64 ABI:
     *   shadow space is [RSP + 0x00 .. RSP + 0x1F]
     *   arg5 (index 4) is at [RSP + 0x20]
     *   arg6 (index 5) is at [RSP + 0x28], etc.
     */
    if (arg_index_zero_based < 4) return 0;
    uint64_t val = 0;
    uint64_t addr = cpu->regs.gpr[REG_RSP] + 0x20ULL + (arg_index_zero_based - 4) * 8ULL;
    mybox64_mem_read(&cpu->mem, addr, &val, 8);
    return val;
}

/*
 * Phase 4 Win64 x64 ABI Trampoline Dispatcher.
 * Pops return address from guest stack, reads RCX/RDX/R8/R9 (+ stack args),
 * invokes the real KERNEL32/USER32 handler, writes return value into RAX,
 * and sets RIP to return address.
 */
bool mywine_dispatch_trampoline(MyWineProcess *proc, uint64_t target_addr) {
    if (!proc) return false;

    const char *dll_name = NULL;
    const char *func_name = NULL;
    if (!mywine_dll_lookup_by_addr(proc, target_addr, &dll_name, &func_name)) {
        proc->last_error = WIN_ERROR_PROC_NOT_FOUND;
        return false;
    }

    /* Pop return address like RET */
    uint64_t ret_addr = 0;
    if (mybox64_mem_read(&proc->cpu.mem, proc->cpu.regs.gpr[REG_RSP], &ret_addr, 8) != MYBOX64_OK) {
        return false;
    }
    proc->cpu.regs.gpr[REG_RSP] += 8;

    /* Microsoft x64 Calling Convention arguments */
    uint64_t a1 = proc->cpu.regs.gpr[REG_RCX];
    uint64_t a2 = proc->cpu.regs.gpr[REG_RDX];
    uint64_t a3 = proc->cpu.regs.gpr[REG_R8];
    uint64_t a4 = proc->cpu.regs.gpr[REG_R9];
    uint64_t ret_val = 0;

    if (strcmp(dll_name, "KERNEL32.DLL") == 0) {
        if (strcmp(func_name, "GetLastError") == 0) {
            ret_val = win_GetLastError(proc);
        } else if (strcmp(func_name, "SetLastError") == 0) {
            win_SetLastError(proc, (uint32_t)a1);
            ret_val = 0;
        } else if (strcmp(func_name, "GetModuleHandleA") == 0) {
            char name_buf[128] = {0};
            const char *name_ptr = (a1 != 0 && read_guest_cstr(&proc->cpu, a1, name_buf, sizeof(name_buf))) ? name_buf : NULL;
            ret_val = win_GetModuleHandleA(proc, name_ptr);
        } else if (strcmp(func_name, "GetProcAddress") == 0) {
            char proc_buf[128] = {0};
            read_guest_cstr(&proc->cpu, a2, proc_buf, sizeof(proc_buf));
            ret_val = win_GetProcAddress(proc, a1, proc_buf);
        } else if (strcmp(func_name, "VirtualAlloc") == 0) {
            ret_val = win_VirtualAlloc(proc, a1, (size_t)a2, (uint32_t)a3, (uint32_t)a4);
        } else if (strcmp(func_name, "VirtualFree") == 0) {
            ret_val = win_VirtualFree(proc, a1, (size_t)a2, (uint32_t)a3) ? 1ULL : 0ULL;
        } else if (strcmp(func_name, "CreateFileA") == 0) {
            char file_buf[256] = {0};
            read_guest_cstr(&proc->cpu, a1, file_buf, sizeof(file_buf));
            uint64_t creation_disp = read_win64_stack_arg(&proc->cpu, 4);
            if (creation_disp == 0) creation_disp = WIN_OPEN_EXISTING;
            ret_val = win_CreateFileA(proc, file_buf, (uint32_t)a2, (uint32_t)creation_disp);
        } else if (strcmp(func_name, "ReadFile") == 0) {
            uint32_t to_read = (uint32_t)a3;
            uint32_t bytes_read = 0;
            uint8_t *tmp = to_read > 0 ? (uint8_t *)malloc(to_read) : NULL;
            bool ok = false;
            if (tmp && to_read > 0) {
                ok = win_ReadFile(proc, a1, tmp, to_read, &bytes_read);
                if (ok && bytes_read > 0) {
                    mybox64_mem_write(&proc->cpu.mem, a2, tmp, bytes_read);
                }
            }
            free(tmp);
            if (a4 != 0) mybox64_mem_write(&proc->cpu.mem, a4, &bytes_read, 4);
            ret_val = ok ? 1ULL : 0ULL;
        } else if (strcmp(func_name, "WriteFile") == 0) {
            uint32_t to_write = (uint32_t)a3;
            uint32_t bytes_written = 0;
            uint8_t *tmp = to_write > 0 ? (uint8_t *)malloc(to_write) : NULL;
            bool ok = false;
            if (tmp && mybox64_mem_read(&proc->cpu.mem, a2, tmp, to_write) == MYBOX64_OK) {
                ok = win_WriteFile(proc, a1, tmp, to_write, &bytes_written);
            }
            free(tmp);
            if (a4 != 0) mybox64_mem_write(&proc->cpu.mem, a4, &bytes_written, 4);
            ret_val = ok ? 1ULL : 0ULL;
        } else if (strcmp(func_name, "CloseHandle") == 0) {
            ret_val = win_CloseHandle(proc, a1) ? 1ULL : 0ULL;
        } else if (strcmp(func_name, "ExitProcess") == 0) {
            win_ExitProcess(proc, (uint32_t)a1);
            proc->api_calls_dispatched++;
            return true;
        } else if (strcmp(func_name, "GetCommandLineA") == 0) {
            const char *cmd = win_GetCommandLineA(proc);
            size_t len = strlen(cmd) + 1;
            mybox64_mem_write(&proc->cpu.mem, MYWINE_CMDLINE_VA, cmd, len);
            ret_val = MYWINE_CMDLINE_VA;
        }
    } else if (strcmp(dll_name, "USER32.DLL") == 0) {
        if (strcmp(func_name, "MessageBoxA") == 0) {
            char text_buf[128] = {0};
            char cap_buf[64] = {0};
            read_guest_cstr(&proc->cpu, a2, text_buf, sizeof(text_buf));
            read_guest_cstr(&proc->cpu, a3, cap_buf, sizeof(cap_buf));
            snprintf(proc->last_message_box, sizeof(proc->last_message_box), "%s: %s", cap_buf, text_buf);
            ret_val = WIN_IDOK;
        } else if (strcmp(func_name, "GetSystemMetrics") == 0) {
            if (a1 == 0) ret_val = (uint64_t)(proc->desktop_width > 0 ? proc->desktop_width : 1280);
            else if (a1 == 1) ret_val = (uint64_t)(proc->desktop_height > 0 ? proc->desktop_height : 720);
            else ret_val = 0;
        } else if (strcmp(func_name, "PostQuitMessage") == 0) {
            win_ExitProcess(proc, (uint32_t)a1);
            proc->api_calls_dispatched++;
            return true;
        }
    }

    proc->cpu.regs.gpr[REG_RAX] = ret_val;
    proc->cpu.regs.rip = ret_addr;
    proc->api_calls_dispatched++;
    return true;
}

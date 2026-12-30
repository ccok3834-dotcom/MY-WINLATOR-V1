#include "mywine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t g_next_pid = 1000;

MyWineStatus mywine_process_init(MyWineProcess *proc, const char *container_root, const char *cmdline, size_t mem_limit) {
    if (!proc) return MYWINE_ERR_INVALID_ARG;
    memset(proc, 0, sizeof(*proc));

    MyBox64Status st = mybox64_cpu_init(&proc->cpu, mem_limit, 0x000000007FF00000ULL, 1024 * 1024);
    if (st != MYBOX64_OK) return MYWINE_ERR_OUT_OF_MEMORY;

    /* Map scratch page for guest-visible command line string */
    mybox64_mem_map(&proc->cpu.mem, MYWINE_CMDLINE_VA, 4096, MEM_PERM_RW);

    if (container_root && container_root[0]) {
        strncpy(proc->container_root, container_root, sizeof(proc->container_root) - 1);
    } else {
        strncpy(proc->container_root, ".", sizeof(proc->container_root) - 1);
    }

    if (cmdline && cmdline[0]) {
        strncpy(proc->command_line, cmdline, sizeof(proc->command_line) - 1);
    } else {
        strncpy(proc->command_line, "app.exe", sizeof(proc->command_line) - 1);
    }

    proc->pid = g_next_pid++;
    proc->last_error = WIN_ERROR_SUCCESS;
    proc->desktop_width = 1280;
    proc->desktop_height = 720;
    proc->initialized = true;
    proc->running = true;
    proc->exited = false;

    mywine_dll_init_system(proc);
    return MYWINE_OK;
}

void mywine_process_destroy(MyWineProcess *proc) {
    if (!proc) return;
    for (size_t i = 0; i < MYWINE_MAX_HANDLES; i++) {
        if (proc->handles[i].in_use && proc->handles[i].fp) {
            fclose((FILE *)proc->handles[i].fp);
            proc->handles[i].fp = NULL;
            proc->handles[i].in_use = false;
        }
    }
    mybox64_cpu_destroy(&proc->cpu);
    proc->running = false;
    proc->initialized = false;
}

MyWineStatus mywine_process_load_exe_at(MyWineProcess *proc, const char *exe_path, uint64_t override_base) {
    if (!proc || !proc->initialized || !exe_path) return MYWINE_ERR_INVALID_ARG;

    FILE *fp = fopen(exe_path, "rb");
    if (!fp) return MYWINE_ERR_IO;
    fseek(fp, 0, SEEK_END);
    long fsize = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (fsize <= 0 || fsize > 64L * 1024L * 1024L) {
        fclose(fp);
        return MYWINE_ERR_IO;
    }

    uint8_t *buf = (uint8_t *)malloc((size_t)fsize);
    if (!buf) {
        fclose(fp);
        return MYWINE_ERR_OUT_OF_MEMORY;
    }
    size_t read_n = fread(buf, 1, (size_t)fsize, fp);
    fclose(fp);

    MyWineStatus st = mywine_pe_parse_memory(buf, read_n, &proc->main_image);
    if (st != MYWINE_OK) {
        free(buf);
        return st;
    }

    uint64_t target_base = override_base != 0 ? override_base : proc->main_image.image_base;
    st = mywine_pe_map_at_base(buf, read_n, &proc->main_image, &proc->cpu, target_base);
    if (st != MYWINE_OK) {
        free(buf);
        return st;
    }

    mywine_pe_apply_relocations(buf, read_n, &proc->main_image, &proc->cpu, target_base);
    mywine_pe_bind_imports(buf, read_n, &proc->main_image, proc, target_base);
    free(buf);

    mywine_dll_register(proc, "MAIN.EXE", target_base);
    return MYWINE_OK;
}

MyWineStatus mywine_process_load_exe(MyWineProcess *proc, const char *exe_path) {
    return mywine_process_load_exe_at(proc, exe_path, 0);
}

MyBox64Status mywine_process_step(MyWineProcess *proc) {
    if (!proc || !proc->initialized) return MYBOX64_ERR_INVALID_ARG;
    if (proc->exited || proc->cpu.halted) return MYBOX64_ERR_HALTED;

    uint64_t rip = proc->cpu.regs.rip;
    if (rip >= MYWINE_TRAMPOLINE_MIN && rip <= MYWINE_TRAMPOLINE_MAX) {
        if (!mywine_dispatch_trampoline(proc, rip)) {
            return MYBOX64_ERR_UNSUPPORTED_OP;
        }
        return (proc->exited || proc->cpu.halted) ? MYBOX64_ERR_HALTED : MYBOX64_OK;
    }

    return mybox64_cpu_step(&proc->cpu, NULL);
}

MyBox64Status mywine_process_run(MyWineProcess *proc, uint64_t max_steps) {
    if (!proc || !proc->initialized) return MYBOX64_ERR_INVALID_ARG;
    for (uint64_t i = 0; i < max_steps; i++) {
        MyBox64Status st = mywine_process_step(proc);
        if (st == MYBOX64_ERR_HALTED) return MYBOX64_OK;
        if (st != MYBOX64_OK) return st;
    }
    return MYBOX64_OK;
}

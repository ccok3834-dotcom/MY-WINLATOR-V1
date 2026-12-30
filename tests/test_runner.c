#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "mybox64.h"
#include "mywine.h"

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) do { \
    if (cond) { \
        g_passed++; \
    } else { \
        g_failed++; \
        fprintf(stderr, "[FAIL] Line %d: %s\n", __LINE__, msg); \
    } \
} while (0)

static void wr_u16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr_u32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void wr_u64(uint8_t *p, uint64_t v) { wr_u32(p, (uint32_t)v); wr_u32(p + 4, (uint32_t)(v >> 32)); }

static void test_registers(void) {
    MyBox64Regs regs;
    mybox64_regs_reset(&regs);
    mybox64_reg_write(&regs, REG_RAX, 0x1122334455667788ULL, 64, false);
    CHECK(mybox64_reg_read(&regs, REG_RAX, 64, false) == 0x1122334455667788ULL, "RAX 64-bit write/read");
    CHECK(mybox64_reg_read(&regs, REG_RAX, 16, false) == 0x7788ULL, "AX 16-bit read");
    CHECK(mybox64_reg_read(&regs, REG_RAX, 8, false) == 0x88ULL, "AL 8-bit read");
    CHECK(mybox64_reg_read(&regs, REG_RSP, 8, true) == 0x77ULL, "AH 8-bit high read");

    mybox64_reg_write(&regs, REG_RAX, 0xDEADBEEFULL, 32, false);
    CHECK(regs.gpr[REG_RAX] == 0x00000000DEADBEEFULL, "EAX 32-bit zero-extension");

    mybox64_reg_write(&regs, REG_R15, 0xCAFEBABE12345678ULL, 64, false);
    CHECK(mybox64_reg_read(&regs, REG_R15, 64, false) == 0xCAFEBABE12345678ULL, "R15 64-bit write/read");
    printf("[OK] CPU Register Test\n");
}

static void test_mov_add_sub_alu(void) {
    MyBox64Cpu cpu;
    CHECK(mybox64_cpu_init(&cpu, 16 * 1024 * 1024, 0x7FF00000ULL, 64 * 1024) == MYBOX64_OK, "CPU init");

    const uint8_t code[] = {
        0xB8, 0x0A, 0x00, 0x00, 0x00,       /* mov eax, 10 */
        0x83, 0xC0, 0x19,                   /* add eax, 25 -> 35 */
        0x83, 0xE8, 0x05,                   /* sub eax, 5  -> 30 */
        0x89, 0xC3,                         /* mov ebx, eax -> 30 */
        0x31, 0xC0,                         /* xor eax, eax -> 0 */
        0x83, 0xC8, 0x0F,                   /* or  eax, 0x0F -> 15 */
        0x83, 0xE0, 0x06,                   /* and eax, 0x06 -> 6 */
        0x83, 0xF8, 0x06,                   /* cmp eax, 6 */
        0x53,                               /* push rbx */
        0x59,                               /* pop rcx -> 30 */
        0xE8, 0x01, 0x00, 0x00, 0x00,       /* call +1 */
        0xF4,                               /* hlt */
        0x48, 0x83, 0xC1, 0x0C,             /* add rcx, 12 -> 42 */
        0xC3                                /* ret */
    };
    CHECK(mybox64_cpu_load_code(&cpu, 0x400000ULL, code, sizeof(code)) == MYBOX64_OK, "Load code");
    CHECK(mybox64_cpu_run(&cpu, 64) == MYBOX64_OK, "Run program cleanly to HLT");
    CHECK(cpu.regs.gpr[REG_RAX] == 6, "RAX == 6 after MOV/ADD/SUB/XOR/OR/AND");
    CHECK(cpu.regs.gpr[REG_RBX] == 30, "RBX == 30 after MOV");
    CHECK(cpu.regs.gpr[REG_RCX] == 42, "RCX == 42 after PUSH/POP/CALL/ADD/RET");
    CHECK((cpu.regs.rflags & RFLAG_ZF) == 0, "ZF cleared after ADD rcx, 12 (result=42)");

    MyBox64Cpu cmp_cpu;
    CHECK(mybox64_cpu_init(&cmp_cpu, 4 * 1024 * 1024, 0x7FF00000ULL, 16 * 1024) == MYBOX64_OK, "CMP CPU init");
    const uint8_t cmp_code[] = { 0xB8, 0x06, 0x00, 0x00, 0x00, 0x83, 0xF8, 0x06, 0xF4 };
    CHECK(mybox64_cpu_load_code(&cmp_cpu, 0x400000ULL, cmp_code, sizeof(cmp_code)) == MYBOX64_OK, "CMP load");
    CHECK(mybox64_cpu_run(&cmp_cpu, 16) == MYBOX64_OK, "CMP run");
    CHECK((cmp_cpu.regs.rflags & RFLAG_ZF) != 0, "ZF set after CMP eax, 6 when eax==6");
    mybox64_cpu_destroy(&cmp_cpu);

    const uint8_t bad_code[] = { 0x0F, 0xA2 }; /* CPUID */
    DecodedInstr bad_instr;
    CHECK(mybox64_decode(bad_code, sizeof(bad_code), &bad_instr) == MYBOX64_ERR_UNSUPPORTED_OP,
          "Unsupported opcode returns error");

    mybox64_cpu_destroy(&cpu);
    printf("[OK] Phase 1 MOV / ADD / SUB / ALU / CALL / RET Test\n");
}

static void test_phase2_cpu_extensions(void) {
    MyBox64Cpu cpu;
    CHECK(mybox64_cpu_init(&cpu, 16 * 1024 * 1024, 0x7FF00000ULL, 64 * 1024) == MYBOX64_OK, "Phase2 CPU init");

    /*
     * Test INC, DEC, NEG, NOT, SHL, SHR, SAR, IMUL, LEA, XCHG, MOVZX, MOVSX, TEST, Loop with JNE
     */
    const uint8_t code[] = {
        0xB8, 0x05, 0x00, 0x00, 0x00,   /* mov eax, 5 */
        0xFF, 0xC0,                     /* inc eax -> 6 */
        0xC1, 0xE0, 0x02,               /* shl eax, 2 -> 24 */
        0xC1, 0xE8, 0x01,               /* shr eax, 1 -> 12 */
        0xBB, 0x03, 0x00, 0x00, 0x00,   /* mov ebx, 3 */
        0x0F, 0xAF, 0xC3,               /* imul eax, ebx -> 36 */
        0xFF, 0xCB,                     /* dec ebx -> 2 */
        0x93,                           /* xchg eax, ebx -> eax=2, ebx=36 */
        0x93,                           /* xchg eax, ebx -> eax=36, ebx=2 */
        0x48, 0x8D, 0x4B, 0x10,         /* lea rcx, [rbx+0x10] -> rcx=18 */
        0xF7, 0xD9,                     /* neg ecx -> -18 (0xFFFFFFEE) */
        0x48, 0x0F, 0xBE, 0xD1,         /* movsx rdx, cl -> -18 sign-extended 64-bit */
        0x0F, 0xB6, 0xF1,               /* movzx esi, cl -> 0xEE (238) */
        0xF7, 0xD6,                     /* not esi -> ~238 = 0xFFFFFF11 */
        0x85, 0xC0,                     /* test eax, eax (36 -> ZF=0) */
        0xF4                            /* hlt */
    };
    CHECK(mybox64_cpu_load_code(&cpu, 0x400000ULL, code, sizeof(code)) == MYBOX64_OK, "Phase2 load");
    CHECK(mybox64_cpu_run(&cpu, 64) == MYBOX64_OK, "Phase2 run");
    CHECK(cpu.regs.gpr[REG_RAX] == 36, "INC/SHL/SHR/IMUL/XCHG -> RAX==36");
    CHECK(cpu.regs.gpr[REG_RBX] == 2, "DEC/XCHG -> RBX==2");
    CHECK(cpu.regs.gpr[REG_RCX] == 0xFFFFFFEEULL, "LEA + NEG -> ECX==-18");
    CHECK(cpu.regs.gpr[REG_RDX] == 0xFFFFFFFFFFFFFFEEULL, "MOVSX rdx, cl sign-extends -18");
    CHECK(cpu.regs.gpr[REG_RSI] == 0xFFFFFF11ULL, "MOVZX + NOT -> ESI==0xFFFFFF11");
    CHECK((cpu.regs.rflags & RFLAG_ZF) == 0, "TEST eax,eax clears ZF");

    /* Loop + Translation Cache Hit Test: sum 1..5 = 15 */
    MyBox64Cpu loop_cpu;
    CHECK(mybox64_cpu_init(&loop_cpu, 4 * 1024 * 1024, 0x7FF00000ULL, 16 * 1024) == MYBOX64_OK, "Loop CPU init");
    const uint8_t loop_code[] = {
        0x31, 0xC0,                   /* xor eax, eax  (sum=0) */
        0xB9, 0x05, 0x00, 0x00, 0x00, /* mov ecx, 5    (i=5) */
        /* loop @ +7: */
        0x01, 0xC8,                   /* add eax, ecx */
        0xFF, 0xC9,                   /* dec ecx */
        0x75, 0xFA,                   /* jne -6 (back to add eax, ecx) */
        0xF4                          /* hlt */
    };
    CHECK(mybox64_cpu_load_code(&loop_cpu, 0x400000ULL, loop_code, sizeof(loop_code)) == MYBOX64_OK, "Loop load");
    CHECK(mybox64_cpu_run(&loop_cpu, 64) == MYBOX64_OK, "Loop run");
    CHECK(loop_cpu.regs.gpr[REG_RAX] == 15, "Loop sum 1..5 == 15");
    CHECK(loop_cpu.cache.hits >= 12, "Translation cache hit repeatedly during loop");
    mybox64_cpu_destroy(&loop_cpu);

    /* SYSCALL trap test */
    MyBox64Cpu sc_cpu;
    CHECK(mybox64_cpu_init(&sc_cpu, 4 * 1024 * 1024, 0x7FF00000ULL, 16 * 1024) == MYBOX64_OK, "Syscall CPU init");
    const uint8_t sc_code[] = { 0x0F, 0x05, 0xF4 };
    CHECK(mybox64_cpu_load_code(&sc_cpu, 0x400000ULL, sc_code, sizeof(sc_code)) == MYBOX64_OK, "Syscall load");
    CHECK(mybox64_cpu_step(&sc_cpu, NULL) == MYBOX64_ERR_SYSCALL && sc_cpu.syscalls_trapped == 1,
          "SYSCALL returns trap status cleanly");
    mybox64_cpu_destroy(&sc_cpu);

    /* ARM64 Phase 2 translation encodings */
    const uint8_t imul_bytes[] = { 0x0F, 0xAF, 0xC3 }; /* imul eax, ebx */
    const uint8_t jne_bytes[]  = { 0x75, 0xFA };       /* jne -6 */
    DecodedInstr di;
    Arm64Block blk;
    CHECK(mybox64_decode(imul_bytes, sizeof(imul_bytes), &di) == MYBOX64_OK, "Decode IMUL");
    CHECK(mybox64_translate_to_arm64(&di, &blk) == MYBOX64_OK && blk.word_count == 1, "Translate IMUL to ARM64 MUL");
    CHECK(mybox64_decode(jne_bytes, sizeof(jne_bytes), &di) == MYBOX64_OK, "Decode JNE");
    CHECK(mybox64_translate_to_arm64(&di, &blk) == MYBOX64_OK && (blk.code[0] & 0xFF00000Fu) == 0x54000001u,
          "Translate JNE to ARM64 B.NE");

    /* Register dump test */
    char dump[256];
    mybox64_cpu_dump_regs(&cpu, dump, sizeof(dump));
    CHECK(strstr(dump, "RAX=0000000000000024") != NULL, "Register dump reflects RAX=36 (0x24)");

    mybox64_cpu_destroy(&cpu);
    printf("[OK] Phase 2 Extended ISA, Loop Cache, SYSCALL & ARM64 Branch Test\n");
}

static void test_memory(void) {
    MyBox64Memory mem;
    CHECK(mybox64_mem_init(&mem, 1024 * 1024) == MYBOX64_OK, "Mem init");
    CHECK(mybox64_mem_map(&mem, 0x10000ULL, 4096, MEM_PERM_RW) == MYBOX64_OK, "Mem map RW");

    uint64_t val = 0x123456789ABCDEF0ULL, out = 0;
    CHECK(mybox64_mem_write(&mem, 0x10000ULL, &val, 8) == MYBOX64_OK, "Mem write");
    CHECK(mybox64_mem_read(&mem, 0x10000ULL, &out, 8) == MYBOX64_OK && out == val, "Mem read matches");
    CHECK(mybox64_mem_read(&mem, 0x99999ULL, &out, 8) == MYBOX64_ERR_MEM_FAULT, "Unmapped read faults");

    uint8_t exec_buf[4];
    size_t fetched = 0;
    CHECK(mybox64_mem_fetch(&mem, 0x10000ULL, exec_buf, 4, &fetched) == MYBOX64_ERR_MEM_PROT,
          "Non-exec region denies fetch");
    CHECK(mybox64_mem_unmap(&mem, 0x10000ULL) == MYBOX64_OK, "Mem unmap");
    mybox64_mem_destroy(&mem);
    printf("[OK] Memory Test\n");
}

static size_t build_synthetic_pe64(uint8_t *buf, size_t cap) {
    memset(buf, 0, cap);
    wr_u16(buf + 0, PE_DOS_SIGNATURE);
    wr_u32(buf + 0x3C, 0x80);

    uint8_t *pe = buf + 0x80;
    wr_u32(pe, PE_NT_SIGNATURE);
    wr_u16(pe + 4, PE_MACHINE_AMD64);
    wr_u16(pe + 6, 1);
    wr_u16(pe + 20, 240);
    wr_u16(pe + 22, 0x0022);

    uint8_t *opt = pe + 24;
    wr_u16(opt + 0, PE_MAGIC_PE32PLUS);
    wr_u32(opt + 16, 0x1000);
    wr_u64(opt + 24, 0x00400000ULL);
    wr_u32(opt + 56, 0x2000);
    wr_u32(opt + 60, 0x200);
    wr_u32(opt + 108, 16);

    wr_u32(opt + 112 + 8, 0x1100);
    wr_u32(opt + 112 + 12, 40);
    wr_u32(opt + 112 + 40, 0x1200);
    wr_u32(opt + 112 + 44, 12);

    uint8_t *sec = opt + 240;
    memcpy(sec, ".text\0\0\0", 8);
    wr_u32(sec + 8,  0x1000);
    wr_u32(sec + 12, 0x1000);
    wr_u32(sec + 16, 0x0400);
    wr_u32(sec + 20, 0x0200);

    wr_u32(buf + 0x300 + 0,  0x1140);
    wr_u32(buf + 0x300 + 12, 0x1160);
    wr_u32(buf + 0x300 + 16, 0x1140);
    wr_u64(buf + 0x340, 0x1180);
    strcpy((char *)(buf + 0x360), "KERNEL32.DLL");
    wr_u16(buf + 0x380, 1);
    strcpy((char *)(buf + 0x382), "VirtualAlloc");

    wr_u32(buf + 0x400, 0x1000);
    wr_u32(buf + 0x404, 12);
    wr_u16(buf + 0x408, 0xA000);
    wr_u16(buf + 0x40A, 0x0000);

    return 0x600;
}

static void test_pe_and_winapi(void) {
    uint8_t pe_buf[2048];
    size_t pe_size = build_synthetic_pe64(pe_buf, sizeof(pe_buf));

    PeImageInfo info;
    CHECK(mywine_pe_parse_memory(pe_buf, pe_size, &info) == MYWINE_OK, "Parse valid PE32+");
    CHECK(info.is_valid && info.is_64bit, "Detected PE32+ 64-bit");
    CHECK(info.num_sections == 1, "Section count == 1");
    CHECK(info.import_count == 1, "Import count == 1");
    CHECK(strcmp(info.imports[0].dll_name, "KERNEL32.DLL") == 0, "Imported DLL name matches");
    CHECK(strcmp(info.imports[0].func_name, "VirtualAlloc") == 0, "Imported function name matches");
    CHECK(info.reloc_block_count == 1 && info.reloc_entry_count == 2, "Relocation table parsed");

    const uint8_t junk[] = "NOT_AN_EXECUTABLE_FILE_DATA_1234567890_PADDING_0123456789_0123456789";
    CHECK(mywine_pe_parse_memory(junk, sizeof(junk), &info) == MYWINE_ERR_INVALID_DOS, "Reject invalid EXE");

    MyWineProcess proc;
    CHECK(mywine_process_init(&proc, "/tmp", "test.exe --demo", 32 * 1024 * 1024) == MYWINE_OK, "Process init");
    CHECK(strcmp(win_GetCommandLineA(&proc), "test.exe --demo") == 0, "GetCommandLineA");

    uint64_t k32 = win_GetModuleHandleA(&proc, "KERNEL32.DLL");
    CHECK(k32 != 0, "GetModuleHandleA(KERNEL32.DLL)");
    CHECK(win_GetProcAddress(&proc, k32, "VirtualAlloc") != 0, "GetProcAddress(VirtualAlloc)");
    CHECK(win_GetProcAddress(&proc, k32, "NoSuchFunc") == 0 && win_GetLastError(&proc) == WIN_ERROR_PROC_NOT_FOUND,
          "GetProcAddress missing sets GetLastError");

    uint64_t mem_ptr = win_VirtualAlloc(&proc, 0, 8192, WIN_MEM_COMMIT | WIN_MEM_RESERVE, WIN_PAGE_READWRITE);
    CHECK(mem_ptr != 0, "VirtualAlloc");
    CHECK(win_VirtualFree(&proc, mem_ptr, 0, WIN_MEM_RELEASE), "VirtualFree");

    CHECK(win_CreateFileA(&proc, "../escape.txt", WIN_GENERIC_WRITE, WIN_CREATE_ALWAYS) == WIN_INVALID_HANDLE,
          "Block path traversal in CreateFileA");

    uint64_t fh = win_CreateFileA(&proc, "mywinlator_unit_test.tmp", WIN_GENERIC_READ | WIN_GENERIC_WRITE, WIN_CREATE_ALWAYS);
    CHECK(fh != WIN_INVALID_HANDLE, "CreateFileA inside container");
    const char *msg = "MYWINLATOR";
    uint32_t written = 0, read_n = 0;
    CHECK(win_WriteFile(&proc, fh, msg, (uint32_t)strlen(msg), &written) && written == 10, "WriteFile");
    CHECK(win_CloseHandle(&proc, fh), "CloseHandle");

    fh = win_CreateFileA(&proc, "mywinlator_unit_test.tmp", WIN_GENERIC_READ, WIN_OPEN_EXISTING);
    char rbuf[32] = {0};
    CHECK(fh != WIN_INVALID_HANDLE && win_ReadFile(&proc, fh, rbuf, 10, &read_n) && read_n == 10, "ReadFile");
    CHECK(strcmp(rbuf, "MYWINLATOR") == 0, "ReadFile data matches");
    CHECK(win_CloseHandle(&proc, fh), "CloseHandle read");
    remove("/tmp/mywinlator_unit_test.tmp");

    win_ExitProcess(&proc, 7);
    CHECK(proc.exited && proc.exit_code == 7, "ExitProcess");

    mywine_process_destroy(&proc);
    printf("[OK] PE32+ Parser, Invalid EXE, DLL Import & Win32 API Test\n");
}


static size_t build_phase3_executable_pe64(uint8_t *buf, size_t cap) {
    memset(buf, 0, cap);
    wr_u16(buf + 0, PE_DOS_SIGNATURE);
    wr_u32(buf + 0x3C, 0x80);

    uint8_t *pe = buf + 0x80;
    wr_u32(pe, PE_NT_SIGNATURE);
    wr_u16(pe + 4, PE_MACHINE_AMD64);
    wr_u16(pe + 6, 1); /* 1 section: .text */
    wr_u16(pe + 20, 240);
    wr_u16(pe + 22, 0x0022);

    uint8_t *opt = pe + 24;
    wr_u16(opt + 0, PE_MAGIC_PE32PLUS);
    wr_u32(opt + 16, 0x1000);          /* EntryPoint RVA = 0x1000 */
    wr_u64(opt + 24, 0x00400000ULL);   /* Preferred ImageBase */
    wr_u32(opt + 56, 0x2000);          /* SizeOfImage */
    wr_u32(opt + 60, 0x200);           /* SizeOfHeaders */
    wr_u32(opt + 108, 16);

    /* Export Dir (index 0) at RVA 0x1300 */
    wr_u32(opt + 112 + 0, 0x1300);
    wr_u32(opt + 112 + 4, 80);

    /* Import Dir (index 1) at RVA 0x1100 */
    wr_u32(opt + 112 + 8, 0x1100);
    wr_u32(opt + 112 + 12, 40);

    /* Base Reloc Dir (index 5) at RVA 0x1200 */
    wr_u32(opt + 112 + 40, 0x1200);
    wr_u32(opt + 112 + 44, 12);

    /* Section .text: RVA 0x1000, file offset 0x200, size 0x500 */
    uint8_t *sec = opt + 240;
    memcpy(sec, ".text\0\0\0", 8);
    wr_u32(sec + 8,  0x1000);
    wr_u32(sec + 12, 0x1000);
    wr_u32(sec + 16, 0x0500);
    wr_u32(sec + 20, 0x0200);
    wr_u32(sec + 36, PE_SCN_MEM_READ | PE_SCN_MEM_EXECUTE | PE_SCN_MEM_WRITE);

    /* Real x86_64 machine code at EntryPoint RVA 0x1000 (file off 0x200):
     *   B8 15 00 00 00   mov eax, 21
     *   83 C0 15         add eax, 21  -> 42
     *   F4               hlt
     */
    const uint8_t entry_code[] = { 0xB8, 0x15, 0x00, 0x00, 0x00, 0x83, 0xC0, 0x15, 0xF4 };
    memcpy(buf + 0x200, entry_code, sizeof(entry_code));

    /* Import descriptor at RVA 0x1100 (file off 0x300) */
    wr_u32(buf + 0x300 + 0,  0x1140); /* OriginalFirstThunk */
    wr_u32(buf + 0x300 + 12, 0x1160); /* DLL Name RVA */
    wr_u32(buf + 0x300 + 16, 0x1140); /* FirstThunk (IAT) */
    wr_u64(buf + 0x340, 0x1180);      /* Thunk -> Hint/Name */
    strcpy((char *)(buf + 0x360), "KERNEL32.DLL");
    wr_u16(buf + 0x380, 1);
    strcpy((char *)(buf + 0x382), "VirtualAlloc");

    /* Base relocation block at RVA 0x1200 (file off 0x400):
     * Patches DIR64 pointer at RVA 0x1240 (file off 0x440) */
    wr_u32(buf + 0x400, 0x1000); /* Page RVA */
    wr_u32(buf + 0x404, 12);     /* SizeOfBlock */
    wr_u16(buf + 0x408, (uint16_t)((PE_REL_BASED_DIR64 << 12) | 0x0240u));
    wr_u16(buf + 0x40A, 0x0000); /* PAD */
    wr_u64(buf + 0x440, 0x00401000ULL); /* Original preferred pointer */

    /* Export Directory at RVA 0x1300 (file off 0x500) */
    wr_u32(buf + 0x500 + 16, 1);      /* OrdinalBase */
    wr_u32(buf + 0x500 + 20, 1);      /* NumberOfFunctions */
    wr_u32(buf + 0x500 + 24, 1);      /* NumberOfNames */
    wr_u32(buf + 0x500 + 28, 0x1330); /* AddressOfFunctions */
    wr_u32(buf + 0x500 + 32, 0x1334); /* AddressOfNames */
    wr_u32(buf + 0x500 + 36, 0x1338); /* AddressOfNameOrdinals */
    wr_u32(buf + 0x530, 0x1000);      /* Export fn RVA = 0x1000 */
    wr_u32(buf + 0x534, 0x1340);      /* Export name RVA */
    wr_u16(buf + 0x538, 0);           /* Ordinal index 0 */
    strcpy((char *)(buf + 0x540), "MyExportedFn");

    return 0x700;
}

static void test_phase3_loader_reloc_iat(void) {
    uint8_t pe_buf[2048];
    size_t pe_size = build_phase3_executable_pe64(pe_buf, sizeof(pe_buf));
    const char *exe_path = "/tmp/mywinlator_phase3_demo.exe";
    FILE *fp = fopen(exe_path, "wb");
    CHECK(fp != NULL, "Write synthetic Phase 3 EXE");
    fwrite(pe_buf, 1, pe_size, fp);
    fclose(fp);

    MyWineProcess proc;
    CHECK(mywine_process_init(&proc, "/tmp", "demo.exe", 32 * 1024 * 1024) == MYWINE_OK, "Phase3 process init");

    /* Load at relocated base 0x00600000 (delta = +0x00200000) */
    const uint64_t new_base = 0x00600000ULL;
    CHECK(mywine_process_load_exe_at(&proc, exe_path, new_base) == MYWINE_OK, "Load PE32+ at relocated base");
    CHECK(proc.main_image.loaded_base == new_base, "loaded_base updated to 0x600000");

    /* Verify DIR64 relocation fixup */
    CHECK(proc.main_image.relocs_applied == 1, "Applied 1 DIR64 relocation");
    uint64_t patched_ptr = 0;
    CHECK(mybox64_mem_read(&proc.cpu.mem, new_base + 0x1240, &patched_ptr, 8) == MYBOX64_OK, "Read relocated pointer");
    CHECK(patched_ptr == 0x00601000ULL, "Relocated pointer updated 0x401000 -> 0x601000");

    /* Verify IAT import binding */
    CHECK(proc.main_image.imports_bound == 1 && proc.main_image.imports_unresolved == 0, "Bound 1 IAT import");
    uint64_t bound_addr = 0;
    uint64_t expected_va = win_GetProcAddress(&proc, win_GetModuleHandleA(&proc, "KERNEL32.DLL"), "VirtualAlloc");
    CHECK(mybox64_mem_read(&proc.cpu.mem, new_base + 0x1140, &bound_addr, 8) == MYBOX64_OK, "Read IAT slot");
    CHECK(bound_addr == expected_va && bound_addr != 0, "IAT slot bound to KERNEL32.DLL!VirtualAlloc");

    /* Verify Export Table lookup */
    CHECK(mywine_pe_find_export_rva(&proc.main_image, "MyExportedFn") == 0x1000, "Export lookup returns RVA 0x1000");

    /* Execute real x86_64 code from relocated entry point */
    CHECK(proc.cpu.regs.rip == new_base + 0x1000, "RIP set to relocated entry point");
    CHECK(mybox64_cpu_run(&proc.cpu, 16) == MYBOX64_OK, "Executed loaded EXE cleanly to HLT");
    CHECK(proc.cpu.regs.gpr[REG_RAX] == 42, "Loaded EXE computed 21 + 21 == 42");

    mywine_process_destroy(&proc);
    remove(exe_path);
    printf("[OK] Phase 3 PE32+ Relocations, IAT Binding, Exports & Execution Test\n");
}


static void emit_mov_imm64(uint8_t *code, size_t *p, uint8_t reg, uint64_t val) {
    /* 48/49 B8+r imm64 */
    code[(*p)++] = (reg >= 8) ? 0x49 : 0x48;
    code[(*p)++] = (uint8_t)(0xB8 + (reg & 7));
    memcpy(code + *p, &val, 8);
    *p += 8;
}

static void emit_call_rax(uint8_t *code, size_t *p) {
    code[(*p)++] = 0xFF;
    code[(*p)++] = 0xD0;
}

static void test_phase4_winapi_trampolines(void) {
    MyWineProcess proc;
    CHECK(mywine_process_init(&proc, "/tmp", "guest.exe --p4", 32 * 1024 * 1024) == MYWINE_OK, "Phase4 proc init");

    uint64_t k32 = win_GetModuleHandleA(&proc, "KERNEL32.DLL");
    uint64_t u32 = win_GetModuleHandleA(&proc, "USER32.DLL");
    uint64_t fn_valloc  = win_GetProcAddress(&proc, k32, "VirtualAlloc");
    uint64_t fn_vfree   = win_GetProcAddress(&proc, k32, "VirtualFree");
    uint64_t fn_exit    = win_GetProcAddress(&proc, k32, "ExitProcess");
    uint64_t fn_sysmet  = win_GetProcAddress(&proc, u32, "GetSystemMetrics");
    uint64_t fn_msgbox  = win_GetProcAddress(&proc, u32, "MessageBoxA");
    CHECK(fn_valloc && fn_vfree && fn_exit && fn_sysmet && fn_msgbox, "Resolved KERNEL32 & USER32 trampolines");

    /* Put null-terminated MessageBox strings in guest data page */
    uint64_t data_va = 0x00500000ULL;
    CHECK(mybox64_mem_map(&proc.cpu.mem, data_va, 4096, MEM_PERM_RW) == MYBOX64_OK, "Map guest data page");
    const char *caption = "MYWinlator";
    const char *body = "Hello from Guest!";
    mybox64_mem_write(&proc.cpu.mem, data_va, caption, strlen(caption) + 1);
    mybox64_mem_write(&proc.cpu.mem, data_va + 64, body, strlen(body) + 1);

    /* Build real guest x86_64 program calling Win32 APIs via MOV RAX, imm64; CALL RAX */
    uint8_t code[256];
    size_t p = 0;

    /* 1. VirtualAlloc(0, 4096, MEM_COMMIT|MEM_RESERVE, PAGE_READWRITE) -> saves ptr in RBX */
    emit_mov_imm64(code, &p, REG_RCX, 0);
    emit_mov_imm64(code, &p, REG_RDX, 4096);
    emit_mov_imm64(code, &p, REG_R8,  WIN_MEM_COMMIT | WIN_MEM_RESERVE);
    emit_mov_imm64(code, &p, REG_R9,  WIN_PAGE_READWRITE);
    emit_mov_imm64(code, &p, REG_RAX, fn_valloc);
    emit_call_rax(code, &p);
    /* mov rbx, rax (48 89 C3) */
    code[p++] = 0x48; code[p++] = 0x89; code[p++] = 0xC3;

    /* 2. VirtualFree(rbx, 0, MEM_RELEASE) -> RAX == 1 */
    /* mov rcx, rbx (48 89 D9) */
    code[p++] = 0x48; code[p++] = 0x89; code[p++] = 0xD9;
    emit_mov_imm64(code, &p, REG_RDX, 0);
    emit_mov_imm64(code, &p, REG_R8,  WIN_MEM_RELEASE);
    emit_mov_imm64(code, &p, REG_RAX, fn_vfree);
    emit_call_rax(code, &p);
    /* mov r12, rax (49 89 C4) */
    code[p++] = 0x49; code[p++] = 0x89; code[p++] = 0xC4;

    /* 3. GetSystemMetrics(0) -> width 1280 in R13 */
    emit_mov_imm64(code, &p, REG_RCX, 0);
    emit_mov_imm64(code, &p, REG_RAX, fn_sysmet);
    emit_call_rax(code, &p);
    /* mov r13, rax (49 89 C5) */
    code[p++] = 0x49; code[p++] = 0x89; code[p++] = 0xC5;

    /* 4. MessageBoxA(0, body, caption, 0) -> returns IDOK (1) */
    emit_mov_imm64(code, &p, REG_RCX, 0);
    emit_mov_imm64(code, &p, REG_RDX, data_va + 64);
    emit_mov_imm64(code, &p, REG_R8,  data_va);
    emit_mov_imm64(code, &p, REG_R9,  0);
    emit_mov_imm64(code, &p, REG_RAX, fn_msgbox);
    emit_call_rax(code, &p);

    /* 5. ExitProcess(42) */
    emit_mov_imm64(code, &p, REG_RCX, 42);
    emit_mov_imm64(code, &p, REG_RAX, fn_exit);
    emit_call_rax(code, &p);

    CHECK(mybox64_cpu_load_code(&proc.cpu, 0x00400000ULL, code, p) == MYBOX64_OK, "Load Phase4 guest code");
    CHECK(mywine_process_run(&proc, 128) == MYBOX64_OK, "Run Phase4 guest program via trampoline dispatcher");

    CHECK(proc.cpu.regs.gpr[REG_RBX] != 0, "Guest VirtualAlloc returned non-zero VA in RAX->RBX");
    CHECK(proc.cpu.regs.gpr[REG_R12] == 1, "Guest VirtualFree returned TRUE (1)");
    CHECK(proc.cpu.regs.gpr[REG_R13] == 1280, "Guest GetSystemMetrics(0) returned 1280");
    CHECK(strcmp(proc.last_message_box, "MYWinlator: Hello from Guest!") == 0, "Guest MessageBoxA read guest strings");
    CHECK(proc.exited && proc.exit_code == 42, "Guest ExitProcess(42) exited cleanly");
    CHECK(proc.api_calls_dispatched == 5, "Dispatched exactly 5 Win32 API calls from guest CPU");

    /* Verify CreateFileA Win64 stack arg (arg5 = CREATE_ALWAYS) through trampoline */
    uint64_t fn_cf = win_GetProcAddress(&proc, k32, "CreateFileA");
    uint64_t fn_ch = win_GetProcAddress(&proc, k32, "CloseHandle");
    const char *fname = "mywinlator_p4_guest.tmp";
    mybox64_mem_write(&proc.cpu.mem, data_va + 128, fname, strlen(fname) + 1);
    proc.exited = false;
    proc.cpu.halted = false;

    uint64_t disp = WIN_CREATE_ALWAYS;
    uint64_t ret_dummy = 0x00400100ULL;
    proc.cpu.regs.gpr[REG_RSP] -= 48; /* room for ret + 32-byte shadow + arg5 */
    mybox64_mem_write(&proc.cpu.mem, proc.cpu.regs.gpr[REG_RSP], &ret_dummy, 8);
    mybox64_mem_write(&proc.cpu.mem, proc.cpu.regs.gpr[REG_RSP] + 0x28, &disp, 8);
    proc.cpu.regs.gpr[REG_RCX] = data_va + 128;
    proc.cpu.regs.gpr[REG_RDX] = WIN_GENERIC_READ | WIN_GENERIC_WRITE;
    CHECK(mywine_dispatch_trampoline(&proc, fn_cf), "Dispatch CreateFileA with stack arg5");
    uint64_t gh = proc.cpu.regs.gpr[REG_RAX];
    CHECK(gh != WIN_INVALID_HANDLE && gh >= 100, "Guest CreateFileA returned valid handle");
    /* Cleanly close handle via CloseHandle trampoline */
    proc.cpu.regs.gpr[REG_RSP] -= 8;
    mybox64_mem_write(&proc.cpu.mem, proc.cpu.regs.gpr[REG_RSP], &ret_dummy, 8);
    proc.cpu.regs.gpr[REG_RCX] = gh;
    CHECK(mywine_dispatch_trampoline(&proc, fn_ch) && proc.cpu.regs.gpr[REG_RAX] == 1, "Dispatch CloseHandle");
    remove("/tmp/mywinlator_p4_guest.tmp");

    mywine_process_destroy(&proc);
    printf("[OK] Phase 4 Win32 API Dispatch & IAT Trampoline Test\n");
}

int main(void) {
    printf("=== MY Winlator V1 (Phase 1-4) Native Test Suite ===\n");
    test_registers();
    test_mov_add_sub_alu();
    test_phase2_cpu_extensions();
    test_memory();
    test_pe_and_winapi();
    test_phase3_loader_reloc_iat();
    test_phase4_winapi_trampolines();
    printf("Result: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}

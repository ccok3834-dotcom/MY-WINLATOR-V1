#include "mywine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t rd_u16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd_u32(const uint8_t *p) {
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static uint64_t rd_u64(const uint8_t *p) {
    return (uint64_t)rd_u32(p) | ((uint64_t)rd_u32(p + 4) << 32);
}

uint32_t mywine_pe_rva_to_offset(const PeImageInfo *info, uint32_t rva) {
    if (!info) return 0;
    for (uint16_t i = 0; i < info->num_sections && i < PE_MAX_SECTIONS; i++) {
        const PeSectionInfo *s = &info->sections[i];
        uint32_t span = s->virtual_size > s->raw_size ? s->virtual_size : s->raw_size;
        if (rva >= s->virtual_address && rva < s->virtual_address + span) {
            return s->raw_pointer + (rva - s->virtual_address);
        }
    }
    if (rva < info->size_of_headers) return rva;
    return 0;
}

uint32_t mywine_pe_find_export_rva(const PeImageInfo *info, const char *func_name) {
    if (!info || !info->is_valid || !func_name) return 0;
    for (uint32_t i = 0; i < info->export_count; i++) {
        if (strcmp(info->exports[i].func_name, func_name) == 0) {
            return info->exports[i].rva;
        }
    }
    return 0;
}

static void parse_exports(const uint8_t *data, size_t size, PeImageInfo *info) {
    uint32_t exp_rva = info->dirs[PE_DIR_EXPORT].virtual_address;
    if (exp_rva == 0) return;

    uint32_t off = mywine_pe_rva_to_offset(info, exp_rva);
    if (off == 0 || off + 40 > size) return;

    uint32_t num_funcs = rd_u32(data + off + 20);
    uint32_t num_names = rd_u32(data + off + 24);
    uint32_t addr_funcs_rva = rd_u32(data + off + 28);
    uint32_t addr_names_rva = rd_u32(data + off + 32);
    uint32_t addr_ords_rva  = rd_u32(data + off + 36);
    uint32_t ordinal_base   = rd_u32(data + off + 16);

    uint32_t funcs_off = mywine_pe_rva_to_offset(info, addr_funcs_rva);
    uint32_t names_off = mywine_pe_rva_to_offset(info, addr_names_rva);
    uint32_t ords_off  = mywine_pe_rva_to_offset(info, addr_ords_rva);
    if (funcs_off == 0 || names_off == 0 || ords_off == 0) return;

    uint32_t limit = num_names < PE_MAX_EXPORTS ? num_names : PE_MAX_EXPORTS;
    for (uint32_t i = 0; i < limit; i++) {
        if (names_off + i * 4 + 4 > size || ords_off + i * 2 + 2 > size) break;
        uint32_t name_rva = rd_u32(data + names_off + i * 4);
        uint16_t ord_idx  = rd_u16(data + ords_off + i * 2);
        if (ord_idx >= num_funcs || funcs_off + ord_idx * 4 + 4 > size) continue;
        uint32_t fn_rva = rd_u32(data + funcs_off + ord_idx * 4);
        uint32_t name_off = mywine_pe_rva_to_offset(info, name_rva);
        if (name_off == 0 || name_off >= size) continue;

        PeExportEntry *e = &info->exports[info->export_count++];
        strncpy(e->func_name, (const char *)(data + name_off), sizeof(e->func_name) - 1);
        e->func_name[sizeof(e->func_name) - 1] = '\0';
        e->rva = fn_rva;
        e->ordinal = (uint16_t)(ordinal_base + ord_idx);
    }
}

static void parse_imports(const uint8_t *data, size_t size, PeImageInfo *info) {
    uint32_t imp_rva = info->dirs[PE_DIR_IMPORT].virtual_address;
    if (imp_rva == 0) return;

    uint32_t off = mywine_pe_rva_to_offset(info, imp_rva);
    if (off == 0) return;

    while (off + 20 <= size && info->import_count < PE_MAX_IMPORTS) {
        uint32_t orig_first_thunk = rd_u32(data + off);
        uint32_t name_rva         = rd_u32(data + off + 12);
        uint32_t first_thunk      = rd_u32(data + off + 16);
        if (orig_first_thunk == 0 && name_rva == 0 && first_thunk == 0) break;

        uint32_t dll_off = mywine_pe_rva_to_offset(info, name_rva);
        char dll_name[64] = "unknown.dll";
        if (dll_off != 0 && dll_off < size) {
            strncpy(dll_name, (const char *)(data + dll_off), sizeof(dll_name) - 1);
            dll_name[sizeof(dll_name) - 1] = '\0';
        }

        uint32_t thunk_rva = orig_first_thunk != 0 ? orig_first_thunk : first_thunk;
        uint32_t iat_base_rva = first_thunk != 0 ? first_thunk : orig_first_thunk;
        uint32_t thunk_off = mywine_pe_rva_to_offset(info, thunk_rva);
        if (thunk_off != 0) {
            uint32_t entry_size = info->is_64bit ? 8u : 4u;
            uint32_t idx = 0;
            while (thunk_off + entry_size <= size && info->import_count < PE_MAX_IMPORTS) {
                uint64_t val = info->is_64bit ? rd_u64(data + thunk_off) : rd_u32(data + thunk_off);
                if (val == 0) break;

                PeImportEntry *imp = &info->imports[info->import_count++];
                strncpy(imp->dll_name, dll_name, sizeof(imp->dll_name) - 1);
                imp->dll_name[sizeof(imp->dll_name) - 1] = '\0';
                imp->iat_rva = iat_base_rva + idx * entry_size;
                imp->resolved_address = 0;

                uint64_t ord_flag = info->is_64bit ? (1ULL << 63) : (1ULL << 31);
                if (val & ord_flag) {
                    imp->by_ordinal = true;
                    imp->ordinal = (uint16_t)(val & 0xFFFFu);
                    snprintf(imp->func_name, sizeof(imp->func_name), "ord#%u", imp->ordinal);
                } else {
                    imp->by_ordinal = false;
                    uint32_t hint_off = mywine_pe_rva_to_offset(info, (uint32_t)(val & 0x7FFFFFFFu));
                    if (hint_off != 0 && hint_off + 2 < size) {
                        imp->ordinal = rd_u16(data + hint_off);
                        strncpy(imp->func_name, (const char *)(data + hint_off + 2), sizeof(imp->func_name) - 1);
                        imp->func_name[sizeof(imp->func_name) - 1] = '\0';
                    }
                }
                thunk_off += entry_size;
                idx++;
            }
        }
        off += 20;
    }
}

static void parse_relocations(const uint8_t *data, size_t size, PeImageInfo *info) {
    uint32_t reloc_rva  = info->dirs[PE_DIR_BASERELOC].virtual_address;
    uint32_t reloc_size = info->dirs[PE_DIR_BASERELOC].size;
    if (reloc_rva == 0 || reloc_size == 0) return;

    uint32_t off = mywine_pe_rva_to_offset(info, reloc_rva);
    if (off == 0) return;

    uint32_t consumed = 0;
    while (consumed + 8 <= reloc_size && off + consumed + 8 <= size) {
        uint32_t block_size = rd_u32(data + off + consumed + 4);
        if (block_size < 8 || consumed + block_size > reloc_size) break;
        info->reloc_block_count++;
        info->reloc_entry_count += (block_size - 8) / 2;
        consumed += block_size;
    }
}

MyWineStatus mywine_pe_parse_memory(const uint8_t *data, size_t size, PeImageInfo *out) {
    if (!data || !out) return MYWINE_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));

    if (size < 64) {
        snprintf(out->error_msg, sizeof(out->error_msg), "File too small for DOS header (%zu bytes)", size);
        return MYWINE_ERR_INVALID_DOS;
    }

    uint16_t dos_sig = rd_u16(data);
    if (dos_sig != PE_DOS_SIGNATURE) {
        snprintf(out->error_msg, sizeof(out->error_msg), "Invalid DOS signature: 0x%04X (expected MZ)", dos_sig);
        return MYWINE_ERR_INVALID_DOS;
    }

    uint32_t pe_off = rd_u32(data + 0x3C);
    if (pe_off + 24 > size) {
        snprintf(out->error_msg, sizeof(out->error_msg), "PE header offset 0x%X out of bounds", pe_off);
        return MYWINE_ERR_INVALID_PE;
    }

    uint32_t pe_sig = rd_u32(data + pe_off);
    if (pe_sig != PE_NT_SIGNATURE) {
        snprintf(out->error_msg, sizeof(out->error_msg), "Invalid PE signature: 0x%08X", pe_sig);
        return MYWINE_ERR_INVALID_PE;
    }

    const uint8_t *coff = data + pe_off + 4;
    out->machine = rd_u16(coff + 0);
    out->num_sections = rd_u16(coff + 2);
    uint16_t opt_size = rd_u16(coff + 16);
    out->characteristics = rd_u16(coff + 18);

    if (out->machine != PE_MACHINE_I386 && out->machine != PE_MACHINE_AMD64) {
        snprintf(out->error_msg, sizeof(out->error_msg), "Unsupported machine type: 0x%04X", out->machine);
        return MYWINE_ERR_UNSUPPORTED_ARCH;
    }

    const uint8_t *opt = coff + 20;
    if ((size_t)(opt - data) + opt_size > size || opt_size < 2) {
        snprintf(out->error_msg, sizeof(out->error_msg), "Optional header truncated");
        return MYWINE_ERR_INVALID_PE;
    }

    uint16_t magic = rd_u16(opt);
    uint32_t dir_off = 0;
    uint32_t num_dirs = 0;

    if (magic == PE_MAGIC_PE32PLUS && opt_size >= 112) {
        out->is_64bit = true;
        out->entry_point_rva = rd_u32(opt + 16);
        out->image_base = rd_u64(opt + 24);
        out->size_of_image = rd_u32(opt + 56);
        out->size_of_headers = rd_u32(opt + 60);
        num_dirs = rd_u32(opt + 108);
        dir_off = 112;
    } else if (magic == PE_MAGIC_PE32 && opt_size >= 96) {
        out->is_64bit = false;
        out->entry_point_rva = rd_u32(opt + 16);
        out->image_base = rd_u32(opt + 28);
        out->size_of_image = rd_u32(opt + 56);
        out->size_of_headers = rd_u32(opt + 60);
        num_dirs = rd_u32(opt + 92);
        dir_off = 96;
    } else {
        snprintf(out->error_msg, sizeof(out->error_msg), "Invalid optional header magic: 0x%04X", magic);
        return MYWINE_ERR_INVALID_PE;
    }

    uint32_t max_dirs = num_dirs < PE_NUM_DIRS ? num_dirs : PE_NUM_DIRS;
    for (uint32_t i = 0; i < max_dirs; i++) {
        if (dir_off + i * 8 + 8 <= opt_size) {
            out->dirs[i].virtual_address = rd_u32(opt + dir_off + i * 8);
            out->dirs[i].size = rd_u32(opt + dir_off + i * 8 + 4);
        }
    }

    const uint8_t *sec_ptr = opt + opt_size;
    uint16_t sec_count = out->num_sections < PE_MAX_SECTIONS ? out->num_sections : PE_MAX_SECTIONS;
    for (uint16_t i = 0; i < sec_count; i++) {
        if ((size_t)(sec_ptr - data) + (i + 1) * 40 > size) break;
        const uint8_t *s = sec_ptr + i * 40;
        memcpy(out->sections[i].name, s, 8);
        out->sections[i].name[8] = '\0';
        out->sections[i].virtual_size    = rd_u32(s + 8);
        out->sections[i].virtual_address = rd_u32(s + 12);
        out->sections[i].raw_size        = rd_u32(s + 16);
        out->sections[i].raw_pointer     = rd_u32(s + 20);
        out->sections[i].characteristics = rd_u32(s + 36);
    }

    parse_exports(data, size, out);
    parse_imports(data, size, out);
    parse_relocations(data, size, out);

    out->is_valid = true;
    return MYWINE_OK;
}

MyWineStatus mywine_pe_parse_file(const char *path, PeImageInfo *out) {
    if (!path || !out) return MYWINE_ERR_INVALID_ARG;
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        memset(out, 0, sizeof(*out));
        snprintf(out->error_msg, sizeof(out->error_msg), "Cannot open file: %s", path);
        return MYWINE_ERR_IO;
    }

    fseek(fp, 0, SEEK_END);
    long fsize = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (fsize <= 0 || fsize > 128L * 1024L * 1024L) {
        fclose(fp);
        memset(out, 0, sizeof(*out));
        snprintf(out->error_msg, sizeof(out->error_msg), "Invalid file size: %ld", fsize);
        return MYWINE_ERR_IO;
    }

    uint8_t *buf = (uint8_t *)malloc((size_t)fsize);
    if (!buf) {
        fclose(fp);
        return MYWINE_ERR_OUT_OF_MEMORY;
    }

    size_t read_n = fread(buf, 1, (size_t)fsize, fp);
    fclose(fp);
    if (read_n != (size_t)fsize) {
        free(buf);
        return MYWINE_ERR_IO;
    }

    MyWineStatus st = mywine_pe_parse_memory(buf, read_n, out);
    free(buf);
    return st;
}

const char *mywine_pe_arch_name(const PeImageInfo *info) {
    if (!info || !info->is_valid) return "Unknown";
    if (info->machine == PE_MACHINE_AMD64) return "x86_64 (64-bit)";
    if (info->machine == PE_MACHINE_I386)  return "x86 (32-bit)";
    return "Unsupported";
}

MyWineStatus mywine_pe_map_at_base(const uint8_t *data, size_t size, PeImageInfo *info, MyBox64Cpu *cpu, uint64_t loaded_base) {
    if (!data || !info || !info->is_valid || !cpu) return MYWINE_ERR_INVALID_ARG;
    uint64_t target_base = loaded_base != 0 ? loaded_base : info->image_base;
    size_t img_size = (info->size_of_image + 0xFFFULL) & ~0xFFFULL;
    if (img_size == 0) img_size = 0x10000;

    MyBox64Status st = mybox64_mem_map(&cpu->mem, target_base, img_size, MEM_PERM_RWX);
    if (st != MYBOX64_OK) return MYWINE_ERR_OUT_OF_MEMORY;

    size_t hdr_copy = info->size_of_headers < size ? info->size_of_headers : size;
    if (hdr_copy > img_size) hdr_copy = img_size;
    if (hdr_copy > 0) {
        mybox64_mem_write(&cpu->mem, target_base, data, hdr_copy);
    }

    for (uint16_t i = 0; i < info->num_sections && i < PE_MAX_SECTIONS; i++) {
        const PeSectionInfo *s = &info->sections[i];
        if (s->raw_size == 0 || s->raw_pointer >= size) continue;
        size_t copy_n = s->raw_size;
        if (s->raw_pointer + copy_n > size) copy_n = size - s->raw_pointer;
        if (s->virtual_address + copy_n > img_size) continue;
        mybox64_mem_write(&cpu->mem, target_base + s->virtual_address, data + s->raw_pointer, copy_n);
    }

    info->loaded_base = target_base;
    cpu->regs.rip = target_base + info->entry_point_rva;
    return MYWINE_OK;
}

MyWineStatus mywine_pe_map_to_cpu(const uint8_t *data, size_t size, const PeImageInfo *info, MyBox64Cpu *cpu) {
    PeImageInfo copy = *info;
    return mywine_pe_map_at_base(data, size, &copy, cpu, info->image_base);
}

MyWineStatus mywine_pe_apply_relocations(const uint8_t *data, size_t size, PeImageInfo *info, MyBox64Cpu *cpu, uint64_t loaded_base) {
    if (!data || !info || !info->is_valid || !cpu) return MYWINE_ERR_INVALID_ARG;
    info->relocs_applied = 0;

    int64_t delta = (int64_t)(loaded_base - info->image_base);
    if (delta == 0) return MYWINE_OK;

    uint32_t reloc_rva  = info->dirs[PE_DIR_BASERELOC].virtual_address;
    uint32_t reloc_size = info->dirs[PE_DIR_BASERELOC].size;
    if (reloc_rva == 0 || reloc_size == 0) return MYWINE_OK;

    uint32_t off = mywine_pe_rva_to_offset(info, reloc_rva);
    if (off == 0) return MYWINE_ERR_INVALID_PE;

    uint32_t consumed = 0;
    while (consumed + 8 <= reloc_size && off + consumed + 8 <= size) {
        uint32_t page_rva   = rd_u32(data + off + consumed + 0);
        uint32_t block_size = rd_u32(data + off + consumed + 4);
        if (block_size < 8 || consumed + block_size > reloc_size) break;

        uint32_t entries = (block_size - 8) / 2;
        for (uint32_t i = 0; i < entries; i++) {
            uint16_t raw = rd_u16(data + off + consumed + 8 + i * 2);
            uint16_t type = (raw >> 12) & 0xFu;
            uint16_t page_off = raw & 0x0FFFu;
            uint64_t patch_addr = loaded_base + page_rva + page_off;

            if (type == PE_REL_BASED_ABSOLUTE) {
                continue;
            } else if (type == PE_REL_BASED_DIR64) {
                uint64_t cur = 0;
                if (mybox64_mem_read(&cpu->mem, patch_addr, &cur, 8) == MYBOX64_OK) {
                    cur = (uint64_t)((int64_t)cur + delta);
                    mybox64_mem_write(&cpu->mem, patch_addr, &cur, 8);
                    info->relocs_applied++;
                }
            } else if (type == PE_REL_BASED_HIGHLOW) {
                uint32_t cur = 0;
                if (mybox64_mem_read(&cpu->mem, patch_addr, &cur, 4) == MYBOX64_OK) {
                    cur = (uint32_t)((int32_t)cur + (int32_t)delta);
                    mybox64_mem_write(&cpu->mem, patch_addr, &cur, 4);
                    info->relocs_applied++;
                }
            }
        }
        consumed += block_size;
    }
    return MYWINE_OK;
}

MyWineStatus mywine_pe_bind_imports(const uint8_t *data, size_t size, PeImageInfo *info, MyWineProcess *proc, uint64_t loaded_base) {
    (void)data;
    (void)size;
    if (!info || !info->is_valid || !proc) return MYWINE_ERR_INVALID_ARG;

    info->imports_bound = 0;
    info->imports_unresolved = 0;

    for (uint32_t i = 0; i < info->import_count; i++) {
        PeImportEntry *imp = &info->imports[i];
        uint64_t resolved = mywine_dll_resolve(proc, imp->dll_name, imp->func_name);
        if (resolved != 0) {
            imp->resolved_address = resolved;
            uint64_t slot_addr = loaded_base + imp->iat_rva;
            if (info->is_64bit) {
                mybox64_mem_write(&proc->cpu.mem, slot_addr, &resolved, 8);
            } else {
                uint32_t addr32 = (uint32_t)(resolved & 0xFFFFFFFFULL);
                mybox64_mem_write(&proc->cpu.mem, slot_addr, &addr32, 4);
            }
            info->imports_bound++;
        } else {
            imp->resolved_address = 0;
            info->imports_unresolved++;
        }
    }
    return MYWINE_OK;
}

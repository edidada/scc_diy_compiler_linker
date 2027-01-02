// Linux x86_64 ELF64 可重定位目标文件输出（复用 gencode_macho 的 x86-64 代码生成）

#include "scc.h"

DynArray array_dll;
DynArray array_lib;
char *lib_path;
short subsystem;
char *entry_symbol;

char *get_lib_path(void)
{
    char *p = (char *)malloc(2);
    if (p) { p[0] = '.'; p[1] = 0; }
    return p;
}

int load_obj_file(char *fname)
{
    (void)fname;
    return 0;
}

int pe_output_file(char *filename)
{
    (void)filename;
    error("ELF 构建不支持 Windows PE 输出");
    return 1;
}

int macho_output_file(char *filename)
{
    (void)filename;
    error("ELF 构建未启用 Mach-O 可执行输出");
    return 1;
}

int macho_output_object(char *filename)
{
    (void)filename;
    error("ELF 构建未启用 Mach-O 对象输出");
    return 1;
}

typedef struct ElfRel {
    unsigned long long off;
    unsigned long long info;
    long long addend;
} ElfRel;

typedef struct ElfRelVec {
    ElfRel *items;
    int count;
    int cap;
} ElfRelVec;

typedef struct ElfSym {
    int src_idx;
    unsigned int name;
    unsigned char info;
    unsigned short shndx;
    unsigned long long value;
} ElfSym;

static void e_put16(unsigned char *p, unsigned int v)
{
    p[0] = (unsigned char)(v & 0xff);
    p[1] = (unsigned char)((v >> 8) & 0xff);
}

static void e_put32(unsigned char *p, unsigned int v)
{
    p[0] = (unsigned char)(v & 0xff);
    p[1] = (unsigned char)((v >> 8) & 0xff);
    p[2] = (unsigned char)((v >> 16) & 0xff);
    p[3] = (unsigned char)((v >> 24) & 0xff);
}

static void e_put64(unsigned char *p, unsigned long long v)
{
    int i;
    for (i = 0; i < 8; i++)
        p[i] = (unsigned char)((v >> (i * 8)) & 0xff);
}

static unsigned long long e_align(unsigned long long v, unsigned long long a)
{
    return (v + a - 1) & ~(a - 1);
}

static void rv_push(ElfRelVec *rv, unsigned long long off,
                    unsigned int sym, unsigned int type, long long addend)
{
    if (rv->count == rv->cap) {
        rv->cap = rv->cap ? rv->cap * 2 : 16;
        rv->items = (ElfRel *)realloc(rv->items, sizeof(ElfRel) * rv->cap);
        if (!rv->items)
            error("ELF 重定位分配失败");
    }
    rv->items[rv->count].off = off;
    rv->items[rv->count].info = ((unsigned long long)sym << 32) | (type & 0xffffffffu);
    rv->items[rv->count].addend = addend;
    rv->count++;
}

/* 原始 COFF 节号 -> 输出 ELF 节号：1=.text, 2=.rodata, 3=.data, 4=.bss */
static int elf_sec_for_coff(int coff_sec)
{
    if (coff_sec == sec_text->index) return 1;
    if (coff_sec == sec_rdata->index) return 2;
    if (coff_sec == sec_data->index) return 3;
    if (coff_sec == sec_bss->index) return 4;
    return 0;
}

static int elf_sec_for_name(const char *name)
{
    if (!strcmp(name, ".text")) return 1;
    if (!strcmp(name, ".rdata") || !strcmp(name, ".rodata")) return 2;
    if (!strcmp(name, ".data")) return 3;
    if (!strcmp(name, ".bss")) return 4;
    return 0;
}

static int is_skipped_coff_section(int idx)
{
    return idx == sec_idata->index || idx == sec_rel->index ||
           idx == sec_symtab->index || idx == sec_dynsymtab->index ||
           (sec_symtab->link && idx == sec_symtab->link->index) ||
           (sec_dynsymtab->link && idx == sec_dynsymtab->link->index);
}

int elf_output_object(char *filename)
{
    static const char *sec_names[11] = {
        "", ".text", ".rodata", ".data", ".bss", ".rela.text",
        ".rela.rodata", ".rela.data", ".symtab", ".strtab", ".shstrtab"
    };
    const unsigned int sec_types[11] = {
        0, 1, 1, 1, 8, 4, 4, 4, 2, 3, 3
    };
    const unsigned long long sec_flags[11] = {
        0ULL, 0x6ULL, 0x2ULL, 0x3ULL, 0x3ULL,
        0x40ULL, 0x40ULL, 0x40ULL, 0ULL, 0ULL, 0ULL
    };
    unsigned int sec_align[11] = {
        0, 16, 16, 8, 8, 8, 8, 8, 8, 1, 1
    };
    int nsrc, i, j, nglob = 0, nsyms = 0, nlocal_syms = 0;
    CoffSym *cfsyms;
    char *strtab;
    unsigned char *shstr = NULL;
    int shstrlen = 1;
    unsigned char *strbuf = NULL;
    int strpos = 1;
    ElfSym *syms = NULL;
    int *sym_map = NULL;
    ElfRelVec rv[4];
    unsigned int text_size, rodata_size, data_size, bss_size;
    unsigned long long off, text_off, rodata_off, data_off, rela_off[4];
    unsigned long long symtab_off, str_off, shstr_off, shoff, total;
    unsigned char *buf, *p;
    unsigned int sh_name[11];
    int nrela = 0;

    if (!sec_symtab || !sec_symtab->link)
        error("ELF 目标文件：符号表未初始化");
    nsrc = sec_symtab->data_offset / (int)sizeof(CoffSym);
    cfsyms = (CoffSym *)sec_symtab->data;
    strtab = sec_symtab->link->data;

    memset(rv, 0, sizeof(rv));
    sym_map = (int *)malloc(sizeof(int) * (nsrc > 0 ? nsrc : 1));
    for (i = 0; i < nsrc; i++)
        sym_map[i] = -1;
    syms = (ElfSym *)mallocz(sizeof(ElfSym) * (nsrc + 8));
    nsyms = 1; /* 0 为保留的空符号 */

    /* 1..4：节符号（局部，STB_LOCAL | STT_SECTION） */
    for (i = 1; i <= 4; i++) {
        syms[nsyms].src_idx = -1;
        syms[nsyms].name = 0;
        syms[nsyms].info = 3;
        syms[nsyms].shndx = (unsigned short)i;
        syms[nsyms].value = 0;
        nsyms++;
    }
    /* 再收集符号：STB_LOCAL 必须排在 STB_GLOBAL 前 */
    {
        int pass;
        nlocal_syms = nsyms;
        for (pass = 0; pass < 2; pass++) {
            for (i = 1; i < nsrc; i++) {
                CoffSym *cs = &cfsyms[i];
                const char *name = strtab + cs->Name;
                int out_sec = 0;
                int is_local;
                if (!name || !name[0] || name[0] == '.')
                    continue;
                if (cs->StorageClass == IMAGE_SYM_CLASS_NULL)
                    continue;
                is_local = (cs->StorageClass == IMAGE_SYM_CLASS_STATIC) &&
                           cs->Section > 0;
                if (is_local != (pass == 0))
                    continue;
                if (cs->Section > 0) {
                    out_sec = elf_sec_for_coff(cs->Section);
                    if (!out_sec)
                        continue;
                } else if (cs->Section == IMAGE_SYM_UNDEFINED) {
                    if (cs->StorageClass != IMAGE_SYM_CLASS_EXTERNAL)
                        continue;
                    out_sec = 0;
                } else {
                    continue;
                }
                sym_map[i] = nsyms;
                syms[nsyms].src_idx = i;
                {
                    unsigned int bind = is_local ? 0u :
                        ((cs->StorageClass == IMAGE_SYM_CLASS_WEAK_EXTERNAL) ? 2u : 1u);
                    syms[nsyms].info = (unsigned char)((bind << 4) |
                                      (cs->Type == CST_FUNC ? 2u : 1u));
                }
                syms[nsyms].shndx = (unsigned short)out_sec;
                syms[nsyms].value = out_sec ? (unsigned long long)cs->Value : 0;
                nsyms++;
                if (is_local)
                    nlocal_syms++;
                if (out_sec == 0)
                    nglob++;
            }
        }
    }
    /* 字符串表 */
    {
        int need = 1;
        for (i = 0; i < nsyms; i++) {
            if (syms[i].src_idx < 0) continue;
            need += (int)strlen(strtab + cfsyms[syms[i].src_idx].Name) + 1;
        }
        strbuf = (unsigned char *)mallocz(need);
        strbuf[0] = 0;
        strpos = 1;
        for (i = 0; i < nsyms; i++) {
            const char *n;
            if (syms[i].src_idx < 0) continue;
            n = strtab + cfsyms[syms[i].src_idx].Name;
            syms[i].name = (unsigned int)strpos;
            while (*n)
                strbuf[strpos++] = (unsigned char)*n++;
            strbuf[strpos++] = 0;
        }
    }

    /* 重定位 */
    if (sec_rel && sec_rel->data_offset > 0) {
        CoffReloc *rel = (CoffReloc *)sec_rel->data;
        CoffReloc *rel_end = (CoffReloc *)(sec_rel->data + sec_rel->data_offset);
        for (; rel < rel_end; rel++) {
            int ridx = elf_sec_for_coff((int)rel->section);
            int ni;
            unsigned int etype;
            long long addend;
            if (ridx < 1 || ridx > 3)
                continue;
            if ((int)rel->cfsym < 0 || (int)rel->cfsym >= nsrc)
                continue;
            {
                CoffSym *ts = &cfsyms[rel->cfsym];
                const char *tname = strtab + ts->Name;
                if (tname && tname[0] == '.') {
                    ni = elf_sec_for_name(tname);
                    if (!ni)
                        ni = elf_sec_for_coff(ts->Section);
                } else {
                    ni = sym_map[rel->cfsym];
                    if (ni < 0) {
                        int found = coffsym_search(sec_symtab, (char *)tname);
                        if (found > 0 && found < nsrc)
                            ni = sym_map[found];
                    }
                }
            }
            if (ni <= 0)
                error("ELF 目标文件：重定位引用了未知符号");
            switch (rel->type) {
            case SCC_RELOC_PCREL32:
                etype = 4; /* R_X86_64_PLT32 */
                addend = (long long)rel->addend - 4;
                break;
            case SCC_RELOC_GOTPCREL:
                etype = 9; /* R_X86_64_GOTPCREL */
                addend = (long long)rel->addend - 4;
                break;
            case SCC_RELOC_ABS64:
                etype = 1; /* R_X86_64_64 */
                addend = rel->addend;
                break;
            default:
                continue;
            }
            rv_push(&rv[ridx], (unsigned long long)rel->offset, (unsigned int)ni, etype, addend);
        }
    }
    for (i = 1; i <= 3; i++)
        if (rv[i].count > 0) nrela++;

    /* 节名表 */
    for (i = 1; i <= 10; i++)
        shstrlen += (int)strlen(sec_names[i]) + 1;
    shstr = (unsigned char *)mallocz(shstrlen);
    sh_name[0] = 0;
    {
        int pos = 1;
        for (i = 1; i <= 10; i++) {
            const char *n = sec_names[i];
            sh_name[i] = (unsigned int)pos;
            while (*n)
                shstr[pos++] = (unsigned char)*n++;
            shstr[pos++] = 0;
        }
    }

    text_size = sec_text->data_offset;
    rodata_size = sec_rdata->data_offset;
    data_size = sec_data->data_offset;
    bss_size = sec_bss->data_offset;
    if (sec_text->align > (int)sec_align[1]) sec_align[1] = sec_text->align;
    if (sec_rdata->align > (int)sec_align[2]) sec_align[2] = sec_rdata->align;
    if (sec_data->align > (int)sec_align[3]) sec_align[3] = sec_data->align;
    if (sec_bss->align > (int)sec_align[4]) sec_align[4] = sec_bss->align;

    off = 64; /* ELF header */
    text_off = e_align(off, sec_align[1]); off = e_align(text_off + text_size, 16);
    rodata_off = e_align(off, sec_align[2]); off = e_align(rodata_off + rodata_size, 16);
    data_off = e_align(off, sec_align[3]); off = e_align(data_off + data_size, 8);
    for (i = 1; i <= 3; i++) {
        rela_off[i] = 0;
        if (rv[i].count) {
            off = e_align(off, 8);
            rela_off[i] = off;
            off += (unsigned long long)rv[i].count * 24;
        }
    }
    symtab_off = e_align(off, 8);
    off = symtab_off + (unsigned long long)nsyms * 24;
    str_off = off;
    off = e_align(off + strpos, 8);
    shstr_off = off;
    off = e_align(off + shstrlen, 8);
    shoff = off;
    total = shoff + 11ULL * 64ULL;
    buf = (unsigned char *)mallocz((int)total);

    /* ELF header */
    memcpy(buf, "\x7f" "ELF", 4);
    buf[4] = 2; /* ELFCLASS64 */
    buf[5] = 1; /* ELFDATA2LSB */
    buf[6] = 1; /* EV_CURRENT */
    buf[7] = 0;
    e_put16(buf + 16, 1);  /* ET_REL */
    e_put16(buf + 18, 62); /* EM_X86_64 */
    e_put32(buf + 20, 1);
    e_put64(buf + 24, 0);
    e_put64(buf + 32, 0);
    e_put64(buf + 40, shoff);
    e_put32(buf + 48, 0);
    e_put16(buf + 52, 64);
    e_put16(buf + 54, 0);
    e_put16(buf + 56, 0);
    e_put16(buf + 58, 64);
    e_put16(buf + 60, 11);
    e_put16(buf + 62, 10);

    if (text_size) memcpy(buf + text_off, sec_text->data, text_size);
    if (rodata_size) memcpy(buf + rodata_off, sec_rdata->data, rodata_size);
    if (data_size) memcpy(buf + data_off, sec_data->data, data_size);
    /* .bss NOBITS 不写文件内容 */

    /* rela sections */
    for (i = 1; i <= 3; i++) {
        p = buf + rela_off[i];
        for (j = 0; j < rv[i].count; j++) {
            e_put64(p, rv[i].items[j].off);
            e_put64(p + 8, rv[i].items[j].info);
            e_put64(p + 16, (unsigned long long)rv[i].items[j].addend);
            p += 24;
        }
    }
    /* symtab */
    p = buf + symtab_off;
    for (i = 0; i < nsyms; i++) {
        e_put32(p, syms[i].name);
        p[4] = syms[i].info;
        p[5] = 0;
        e_put16(p + 6, syms[i].shndx);
        e_put64(p + 8, syms[i].value);
        e_put64(p + 16, 0);
        p += 24;
    }
    if (strpos) memcpy(buf + str_off, strbuf, strpos);
    if (shstrlen) memcpy(buf + shstr_off, shstr, shstrlen);

    /* section headers */
    p = buf + shoff;
    memset(p, 0, 64);
    p += 64;
    for (i = 1; i <= 10; i++) {
        unsigned long long so = 0, ss = 0;
        unsigned int type = sec_types[i], link = 0, info = 0;
        unsigned long long flags = sec_flags[i], al = sec_align[i], entsize = 0;
        if (i == 1) { so = text_off; ss = text_size; }
        else if (i == 2) { so = rodata_off; ss = rodata_size; }
        else if (i == 3) { so = data_off; ss = data_size; }
        else if (i == 4) { so = e_align(data_off + data_size, sec_align[4]); ss = bss_size; }
        else if (i >= 5 && i <= 7) {
            int ri = i - 4;
            if (rv[ri].count) { so = rela_off[ri]; ss = (unsigned long long)rv[ri].count * 24; }
            else { so = 0; ss = 0; }
            link = 8;
            info = (unsigned int)ri;
            entsize = 24;
        } else if (i == 8) {
            so = symtab_off; ss = (unsigned long long)nsyms * 24;
            link = 9;
            info = (unsigned int)nlocal_syms;
            entsize = 24;
        } else if (i == 9) {
            so = str_off; ss = (unsigned long long)strpos;
        } else if (i == 10) {
            so = shstr_off; ss = (unsigned long long)shstrlen;
        }
        /* 空的 rela 节改为 PROGBITS flags=0 避免多余空 rela */
        e_put32(p, sh_name[i]);
        e_put32(p + 4, type);
        e_put64(p + 8, flags);
        e_put64(p + 16, 0);
        e_put64(p + 24, so);
        e_put64(p + 32, ss);
        e_put32(p + 40, link);
        e_put32(p + 44, info);
        e_put64(p + 48, al);
        e_put64(p + 56, entsize);
        p += 64;
    }

    {
        FILE *fp = fopen(filename, "wb");
        if (!fp)
            error("无法写入 %s", filename);
        fwrite(buf, 1, (size_t)total, fp);
        fclose(fp);
    }
    for (i = 1; i <= 3; i++)
        if (rv[i].items) free(rv[i].items);
    free(syms);
    free(sym_map);
    free(strbuf);
    free(shstr);
    free(buf);
    (void)nglob; (void)nrela;
    return 0;
}

int elf_output_file(char *filename)
{
    (void)filename;
    error("ELF 后端当前只支持 scc -c 输出 .o，再使用系统链接器链接");
    return 1;
}

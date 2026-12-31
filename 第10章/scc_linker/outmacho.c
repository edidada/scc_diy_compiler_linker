// 《自己动手写编译器、链接器》配套源代码
// macOS x86_64 Mach-O 可执行文件输出（方案二，非 PIE）

#include "scc.h"
#include <sys/stat.h>

#define PAGE_SIZE 0x1000
#define BASE_VMADDR 0x100000000ULL

DynArray array_dll;
DynArray array_lib;
char *lib_path;
short subsystem;
char *entry_symbol;

char *get_lib_path(void)
{
    char *p = (char *)malloc(2);
    if (p) {
        p[0] = '.';
        p[1] = 0;
    }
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
    error("Mach-O 构建不支持 Windows PE 输出");
    return 1;
}

static void put16(unsigned char *p, unsigned int v)
{
    p[0] = (unsigned char)(v & 0xff);
    p[1] = (unsigned char)((v >> 8) & 0xff);
}

static void put32(unsigned char *p, unsigned int v)
{
    p[0] = (unsigned char)(v & 0xff);
    p[1] = (unsigned char)((v >> 8) & 0xff);
    p[2] = (unsigned char)((v >> 16) & 0xff);
    p[3] = (unsigned char)((v >> 24) & 0xff);
}

static void put64(unsigned char *p, unsigned long long v)
{
    int i;
    for (i = 0; i < 8; i++)
        p[i] = (unsigned char)((v >> (i * 8)) & 0xff);
}

static unsigned long long align_up(unsigned long long v, unsigned long long a)
{
    return (v + a - 1) & ~(a - 1);
}

static void put_name16(unsigned char *p, const char *s)
{
    memset(p, 0, 16);
    strncpy((char *)p, s, 16);
}

static int uleb_size(unsigned int v)
{
    int n = 1;
    while (v >= 0x80) {
        v >>= 7;
        n++;
    }
    return n;
}

static int append_uleb(unsigned char *p, unsigned int v)
{
    int n = 0;
    do {
        unsigned char b = (unsigned char)(v & 0x7f);
        v >>= 7;
        if (v)
            b |= 0x80;
        p[n++] = b;
    } while (v);
    return n;
}

typedef struct {
    char name[16];
    unsigned long long addr;
    unsigned long long size;
    unsigned int offset;
    unsigned int align;
    unsigned int flags;
} SecDesc;

static int header_size_for(int rdata_size, int bss_size)
{
    int nsects_text = 1 + (rdata_size > 0 ? 1 : 0);
    int nsects_data = 2 + (bss_size > 0 ? 1 : 0);
    int size = 32; /* mach_header_64 */
    size += 72;                      /* __PAGEZERO */
    size += 72 + 80 * nsects_text;   /* __TEXT */
    size += 72 + 80 * nsects_data;   /* __DATA */
    size += 72;                      /* __LINKEDIT */
    size += 48;                      /* LC_DYLD_INFO_ONLY */
    size += 32;                      /* LC_LOAD_DYLINKER */
    size += 56;                      /* LC_LOAD_DYLIB */
    size += 24;                      /* LC_MAIN */
    size += 24;                      /* LC_BUILD_VERSION */
    return size;
}

static unsigned char *write_segment(unsigned char *p, const char *segname,
    unsigned long long vmaddr, unsigned long long vmsize,
    unsigned long long fileoff, unsigned long long filesize,
    unsigned int maxprot, unsigned int initprot,
    SecDesc *secs, int nsecs)
{
    unsigned char *start = p;
    put32(p, 0x19); /* LC_SEGMENT_64 */
    put32(p + 4, 72 + 80 * nsecs);
    put_name16(p + 8, segname);
    put64(p + 24, vmaddr);
    put64(p + 32, vmsize);
    put64(p + 40, fileoff);
    put64(p + 48, filesize);
    put32(p + 56, maxprot);
    put32(p + 60, initprot);
    put32(p + 64, nsecs);
    put32(p + 68, 0);
    p += 72;
    for (int i = 0; i < nsecs; i++) {
        put_name16(p, secs[i].name);
        put_name16(p + 16, segname);
        put64(p + 32, secs[i].addr);
        put64(p + 40, secs[i].size);
        put32(p + 48, secs[i].offset);
        put32(p + 52, secs[i].align);
        put32(p + 56, 0);
        put32(p + 60, 0);
        put32(p + 64, secs[i].flags);
        put32(p + 68, 0);
        put32(p + 72, 0);
        put32(p + 76, 0);
        p += 80;
    }
    return start + (72 + 80 * nsecs);
}

static void patch_reloc32(unsigned char *file, int fileoff, long long val)
{
    put32(file + fileoff, (unsigned int)(val & 0xffffffff));
}

static void patch_reloc64(unsigned char *file, int fileoff, unsigned long long val)
{
    put64(file + fileoff, val);
}

int macho_output_file(char *filename)
{
    int nsyms, i;
    int rdata_size, data_size, bss_size, code_size;
    int got_count = 0;
    int *got_index = NULL;
    int hdr_size, text_fileoff, rdata_fileoff, text_end, stub_offset, stub_len;
    int text_section_size, text_vmsize;
    int data_fileoff, data_filesize, data_vmsize, got_size;
    int linkedit_fileoff, bind_len, bind_size;
    unsigned long long text_vmaddr, rdata_vmaddr, data_vmaddr, got_vmaddr, bss_vmaddr;
    unsigned long long linkedit_vmaddr, entryoff, stub_vmaddr;
    unsigned char *filebuf, *bindbuf, *p;
    int total_file_size;
    int main_idx;
    int exit_sym_idx;
    CoffSym *cs;
    SecDesc text_secs[2], data_secs[3];
    int ntext_secs, ndata_secs;
    int ncmds;
    unsigned int sizeofcmds;

    if (!sec_symtab)
        error("Mach-O 输出：符号表未初始化");

    /* 入口桩通过 libc exit 结束进程，确保 stdio 缓冲区被刷新 */
    exit_sym_idx = coffsym_search(sec_symtab, "exit");
    if (exit_sym_idx == 0) {
        exit_sym_idx = coffsym_add(sec_symtab, "exit", 0, IMAGE_SYM_UNDEFINED,
                                   CST_FUNC, IMAGE_SYM_CLASS_EXTERNAL);
    }
    nsyms = sec_symtab->data_offset / (int)sizeof(CoffSym);

    code_size = sec_text->data_offset;
    rdata_size = sec_rdata ? sec_rdata->data_offset : 0;
    data_size = sec_data ? sec_data->data_offset : 0;
    bss_size = sec_bss ? sec_bss->data_offset : 0;

    /* 统计 GOT 槽：文本中所有 GOTPCREL 重定位目标符号 */
    if (nsyms > 0)
        got_index = (int *)mallocz(sizeof(int) * nsyms);
    if (sec_rel && sec_rel->data_offset > 0) {
        CoffReloc *rel = (CoffReloc *)sec_rel->data;
        CoffReloc *rel_end = (CoffReloc *)(sec_rel->data + sec_rel->data_offset);
        while (rel < rel_end) {
            if (rel->type == SCC_RELOC_GOTPCREL) {
                int si = (int)rel->cfsym;
                if (si >= 0 && si < nsyms && got_index[si] == 0) {
                    got_index[si] = ++got_count;
                }
            }
            rel++;
        }
    }
    if (exit_sym_idx > 0 && exit_sym_idx < nsyms && got_index[exit_sym_idx] == 0) {
        got_index[exit_sym_idx] = ++got_count;
    }

    stub_offset = (int)align_up(code_size, 16);
    stub_len = 37;
    text_section_size = stub_offset + stub_len;

    hdr_size = header_size_for(rdata_size, bss_size);
    text_fileoff = (int)align_up(hdr_size, 16);
    rdata_fileoff = (int)align_up(text_fileoff + text_section_size, 8);
    text_end = rdata_fileoff + rdata_size;
    text_vmsize = (int)align_up(text_end, PAGE_SIZE);

    data_fileoff = text_vmsize;
    got_size = got_count * 8;
    data_filesize = data_size + got_size;
    data_vmsize = (int)align_up(data_filesize + bss_size, PAGE_SIZE);
    linkedit_fileoff = data_fileoff + data_vmsize;

    text_vmaddr = BASE_VMADDR + text_fileoff;
    rdata_vmaddr = BASE_VMADDR + rdata_fileoff;
    data_vmaddr = BASE_VMADDR + data_fileoff;
    got_vmaddr = data_vmaddr + data_size;
    bss_vmaddr = data_vmaddr + data_filesize;
    linkedit_vmaddr = BASE_VMADDR + linkedit_fileoff;

    main_idx = coffsym_search(sec_symtab, "main");
    if (main_idx == 0) {
        error("Mach-O 输出：找不到 main 符号");
    }
    cs = &((CoffSym *)sec_symtab->data)[main_idx];
    if (cs->Section != sec_text->index)
        error("Mach-O 输出：main 不是代码符号");
    entryoff = (unsigned long long)(text_fileoff + stub_offset);
    stub_vmaddr = text_vmaddr + stub_offset;

    /* 生成 dyld non-lazy bind opcode 流 */
    bind_size = 0;
    if (got_count > 0) {
        bindbuf = (unsigned char *)mallocz(nsyms * 512 + 64);
        p = bindbuf;
        for (i = 0; i < nsyms; i++) {
            if (got_index && got_index[i] > 0) {
                CoffSym *s = &((CoffSym *)sec_symtab->data)[i];
                char *name = sec_symtab->link->data + s->Name;
                unsigned int seg_off = (unsigned int)(data_size + (got_index[i] - 1) * 8);
                *p++ = 0x10 | 1; /* SET_DYLIB_ORDINAL_IMM, libSystem ordinal 1 */
                *p++ = 0x40;     /* SET_SYMBOL_TRAILING_FLAGS_IMM */
                *p++ = '_';
                while (*name)
                    *p++ = (unsigned char)*name++;
                *p++ = 0;
                *p++ = 0x50 | 1; /* SET_TYPE_IMM, pointer */
                *p++ = 0x70 | 2; /* SET_SEGMENT_AND_OFFSET_ULEB, __DATA index 2 */
                p += append_uleb(p, seg_off);
                *p++ = 0x90;     /* DO_BIND */
            }
        }
        *p++ = 0x00; /* DONE */
        bind_size = (int)(p - bindbuf);
    } else {
        bindbuf = (unsigned char *)mallocz(8);
    }
    bind_len = bind_size;

    total_file_size = linkedit_fileoff + align_up(bind_len > 0 ? bind_len : 8, 8);
    filebuf = (unsigned char *)mallocz(total_file_size);

    /* Mach header */
    p = filebuf;
    put32(p, 0xfeedfacf);
    put32(p + 4, 0x01000007); /* CPU_TYPE_X86_64 */
    put32(p + 8, 3);
    put32(p + 12, 2);         /* MH_EXECUTE */
    put32(p + 24, 0x85);      /* MH_NOUNDEFS | MH_DYLDLINK | MH_TWOLEVEL */
    p += 32;

    /* 段/节描述 */
    ntext_secs = 0;
    memset(text_secs, 0, sizeof(text_secs));
    strcpy(text_secs[ntext_secs].name, "__text");
    text_secs[ntext_secs].addr = text_vmaddr;
    text_secs[ntext_secs].size = text_section_size;
    text_secs[ntext_secs].offset = text_fileoff;
    text_secs[ntext_secs].align = 4;
    text_secs[ntext_secs].flags = 0x80000400;
    ntext_secs++;
    if (rdata_size > 0) {
        strcpy(text_secs[ntext_secs].name, "__cstring");
        text_secs[ntext_secs].addr = rdata_vmaddr;
        text_secs[ntext_secs].size = rdata_size;
        text_secs[ntext_secs].offset = rdata_fileoff;
        text_secs[ntext_secs].align = 0;
        text_secs[ntext_secs].flags = 0x2;
        ntext_secs++;
    }

    ndata_secs = 0;
    memset(data_secs, 0, sizeof(data_secs));
    strcpy(data_secs[ndata_secs].name, "__data");
    data_secs[ndata_secs].addr = data_vmaddr;
    data_secs[ndata_secs].size = data_size;
    data_secs[ndata_secs].offset = data_fileoff;
    data_secs[ndata_secs].align = 3;
    data_secs[ndata_secs].flags = 0;
    ndata_secs++;
    strcpy(data_secs[ndata_secs].name, "__got");
    data_secs[ndata_secs].addr = got_vmaddr;
    data_secs[ndata_secs].size = got_size;
    data_secs[ndata_secs].offset = data_fileoff + data_size;
    data_secs[ndata_secs].align = 3;
    data_secs[ndata_secs].flags = 0;
    ndata_secs++;
    if (bss_size > 0) {
        strcpy(data_secs[ndata_secs].name, "__bss");
        data_secs[ndata_secs].addr = bss_vmaddr;
        data_secs[ndata_secs].size = bss_size;
        data_secs[ndata_secs].offset = data_fileoff + data_filesize;
        data_secs[ndata_secs].align = 3;
        data_secs[ndata_secs].flags = 0x1; /* S_ZEROFILL */
        ndata_secs++;
    }

    /* Load commands */
    {
        int cmds_start = (int)(p - filebuf);
        unsigned char *q = p;
        SecDesc zero_secs[1];

        /* __PAGEZERO */
        q = write_segment(q, "__PAGEZERO", 0, BASE_VMADDR, 0, 0, 0, 0, zero_secs, 0);
        /* __TEXT */
        q = write_segment(q, "__TEXT", BASE_VMADDR, text_vmsize, 0, text_end, 5, 5,
                          text_secs, ntext_secs);
        /* __DATA */
        q = write_segment(q, "__DATA", data_vmaddr, data_vmsize, data_fileoff,
                          data_filesize, 3, 3, data_secs, ndata_secs);
        /* __LINKEDIT */
        q = write_segment(q, "__LINKEDIT", linkedit_vmaddr,
                          PAGE_SIZE,
                          linkedit_fileoff, bind_len > 0 ? bind_len : 8, 1, 1, zero_secs, 0);

        /* LC_DYLD_INFO_ONLY */
        put32(q, 0x80000022); put32(q + 4, 48);
        put32(q + 8, 0); put32(q + 12, 0);             /* rebase */
        put32(q + 16, linkedit_fileoff); put32(q + 20, bind_len); /* bind */
        put32(q + 24, 0); put32(q + 28, 0);            /* weak bind */
        put32(q + 32, 0); put32(q + 36, 0);            /* lazy bind */
        put32(q + 40, 0); put32(q + 44, 0);            /* export */
        q += 48;

        /* LC_LOAD_DYLINKER */
        {
            const char *dylinker = "/usr/lib/dyld";
            int slen = (int)strlen(dylinker) + 1;
            int cmdsize = (int)align_up(12 + slen, 8);
            put32(q, 0x0e); put32(q + 4, cmdsize);
            put32(q + 8, 12);
            strcpy((char *)q + 12, dylinker);
            q += cmdsize;
        }

        /* LC_LOAD_DYLIB */
        {
            const char *dylib = "/usr/lib/libSystem.B.dylib";
            int slen = (int)strlen(dylib) + 1;
            int cmdsize = (int)align_up(24 + slen, 8);
            put32(q, 0x0c); put32(q + 4, cmdsize);
            put32(q + 8, 24);  /* name offset */
            put32(q + 12, 2);  /* timestamp */
            put32(q + 16, 0x00010000); /* current version */
            put32(q + 20, 0x00010000); /* compatibility version */
            strcpy((char *)q + 24, dylib);
            q += cmdsize;
        }

        /* LC_MAIN */
        put32(q, 0x80000028); put32(q + 4, 24);
        put64(q + 8, entryoff);
        put64(q + 16, 0);
        q += 24;

        /* LC_BUILD_VERSION */
        put32(q, 0x32); put32(q + 4, 24);
        put32(q + 8, 1);          /* platform macOS */
        put32(q + 12, 0x000a0f00);/* minos 10.15 */
        put32(q + 16, 0x000b0000);/* sdk 11.0 */
        put32(q + 20, 0);
        q += 24;

        ncmds = 9;
        sizeofcmds = (unsigned int)(q - (filebuf + cmds_start));
        put32(filebuf + 16, ncmds);
        put32(filebuf + 20, sizeofcmds);
    }

    /* 拷贝各节内容 */
    if (code_size > 0)
        memcpy(filebuf + text_fileoff, sec_text->data, code_size);
    if (rdata_size > 0)
        memcpy(filebuf + rdata_fileoff, sec_rdata->data, rdata_size);
    if (data_size > 0)
        memcpy(filebuf + data_fileoff, sec_data->data, data_size);
    if (bind_len > 0)
        memcpy(filebuf + linkedit_fileoff, bindbuf, bind_len);

    /* 入口桩 */
    {
        unsigned char *s = filebuf + text_fileoff + stub_offset;
        long long disp;
        /* mov rdi, [rsp] */
        s[0] = 0x48; s[1] = 0x8B; s[2] = 0x3C; s[3] = 0x24;
        /* lea rsi, [rsp+8] */
        s[4] = 0x48; s[5] = 0x8D; s[6] = 0x74; s[7] = 0x24; s[8] = 0x08;
        /* and rsp, -16 */
        s[9] = 0x48; s[10] = 0x83; s[11] = 0xE4; s[12] = 0xF0;
        /* call main */
        s[13] = 0xE8;
        disp = (long long)(text_vmaddr + cs->Value) - (long long)(stub_vmaddr + 18);
        put32(s + 14, (unsigned int)(disp & 0xffffffff));
        /* mov rdi, rax */
        s[18] = 0x48; s[19] = 0x89; s[20] = 0xC7;
        /* call qword ptr [rip+disp32] -> __got exit */
        s[21] = 0xFF; s[22] = 0x15;
        {
            int gi = got_index[exit_sym_idx];
            unsigned long long slot_addr = got_vmaddr + (gi - 1) * 8;
            long long edisp = (long long)slot_addr - (long long)(stub_vmaddr + 27);
            put32(s + 23, (unsigned int)(edisp & 0xffffffff));
        }
        /* fallback: mov rax, 0x2000001; syscall; hlt */
        s[27] = 0x48; s[28] = 0xC7; s[29] = 0xC0;
        s[30] = 0x01; s[31] = 0x00; s[32] = 0x00; s[33] = 0x02;
        s[34] = 0x0F; s[35] = 0x05; s[36] = 0xF4;
    }

    /* 应用重定位 */
    if (sec_rel && sec_rel->data_offset > 0) {
        CoffReloc *rel = (CoffReloc *)sec_rel->data;
        CoffReloc *rel_end = (CoffReloc *)(sec_rel->data + sec_rel->data_offset);
        for (; rel < rel_end; rel++) {
            CoffSym *s;
            unsigned long long sym_addr = 0;
            int defined = 0;
            if ((int)rel->cfsym < 0 || (int)rel->cfsym >= nsyms)
                continue;
            s = &((CoffSym *)sec_symtab->data)[rel->cfsym];
            if (s->Section == sec_text->index) {
                sym_addr = text_vmaddr + s->Value;
                defined = 1;
            } else if (s->Section == sec_data->index) {
                sym_addr = data_vmaddr + s->Value;
                defined = 1;
            } else if (s->Section == sec_rdata->index) {
                sym_addr = rdata_vmaddr + s->Value;
                defined = 1;
            } else if (s->Section == sec_bss->index) {
                sym_addr = bss_vmaddr + s->Value;
                defined = 1;
            }
            if (rel->section == sec_text->index) {
                unsigned long long field_vm = text_vmaddr + rel->offset;
                int fileoff = text_fileoff + rel->offset;
                if (rel->type == SCC_RELOC_PCREL32) {
                    long long disp = (long long)(sym_addr + rel->addend) - (long long)(field_vm + 4);
                    patch_reloc32(filebuf, fileoff, disp);
                } else if (rel->type == SCC_RELOC_GOTPCREL) {
                    int gi = got_index ? got_index[rel->cfsym] : 0;
                    unsigned long long slot_addr = got_vmaddr + (gi - 1) * 8;
                    long long disp = (long long)slot_addr - (long long)(field_vm + 4);
                    patch_reloc32(filebuf, fileoff, disp);
                } else if (rel->type == SCC_RELOC_ABS64) {
                    if (!defined)
                        error("Mach-O 输出：未定义的全局符号 %s",
                              (char *)sec_symtab->link->data + s->Name);
                    patch_reloc64(filebuf, fileoff, sym_addr + rel->addend);
                }
            } else if (rel->section == sec_data->index) {
                if (rel->type == SCC_RELOC_ABS64) {
                    if (!defined)
                        error("Mach-O 输出：未定义的数据符号 %s",
                              (char *)sec_symtab->link->data + s->Name);
                    patch_reloc64(filebuf, data_fileoff + rel->offset, sym_addr + rel->addend);
                }
            } else if (rel->section == sec_rdata->index) {
                if (rel->type == SCC_RELOC_ABS64) {
                    if (!defined)
                        error("Mach-O 输出：未定义的只读符号 %s",
                              (char *)sec_symtab->link->data + s->Name);
                    patch_reloc64(filebuf, rdata_fileoff + rel->offset, sym_addr + rel->addend);
                }
            }
        }
    }

    {
        FILE *fp = fopen(filename, "wb");
        if (!fp) {
            error("无法写入 %s", filename);
        }
        fwrite(filebuf, 1, total_file_size, fp);
        fclose(fp);
        chmod(filename, 0755);
    }

    free(filebuf);
    free(bindbuf);
    if (got_index)
        free(got_index);
    return 0;
}

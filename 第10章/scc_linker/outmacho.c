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

static unsigned int align_log2(int a)
{
    unsigned int p = 0;
    if (a < 1) a = 1;
    while ((1ULL << p) < (unsigned long long)a && p < 30)
        p++;
    return p;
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


/* ===================== Mach-O MH_OBJECT (-c) ===================== */

typedef struct {
    int src_idx;
    int defined;
    int sect;              /* Mach-O section number (1-based) */
    unsigned long long value;
    const char *name;
    unsigned int strx;
} ObjSym;

typedef struct {
    unsigned int addr;
    unsigned int info;
} MachReloc;

typedef struct {
    MachReloc *items;
    int count;
    int cap;
} RelVec;

static void relvec_push(RelVec *rv, unsigned int addr, unsigned int info)
{
    if (rv->count == rv->cap) {
        rv->cap = rv->cap ? rv->cap * 2 : 16;
        rv->items = (MachReloc *)realloc(rv->items, sizeof(MachReloc) * rv->cap);
        if (!rv->items)
            error("Mach-O 目标文件：重定位表内存分配失败");
    }
    rv->items[rv->count].addr = addr;
    rv->items[rv->count].info = info;
    rv->count++;
}

static int cmp_reloc_desc(const void *a, const void *b)
{
    const MachReloc *ra = (const MachReloc *)a;
    const MachReloc *rb = (const MachReloc *)b;
    if (ra->addr < rb->addr)
        return 1;
    if (ra->addr > rb->addr)
        return -1;
    return 0;
}

static int macho_section_number_for_coff(int coff_sec)
{
    if (sec_text && coff_sec == sec_text->index) return 1;
    if (sec_rdata && coff_sec == sec_rdata->index) return 2;
    if (sec_data && coff_sec == sec_data->index) return 3;
    if (sec_bss && coff_sec == sec_bss->index) return 4;
    return 0;
}

static int macho_coff_section_for_output(int rel_section, int *ridx)
{
    if (sec_text && rel_section == sec_text->index) { *ridx = 0; return 1; }
    if (sec_rdata && rel_section == sec_rdata->index) { *ridx = 1; return 1; }
    if (sec_data && rel_section == sec_data->index) { *ridx = 2; return 1; }
    if (sec_bss && rel_section == sec_bss->index) { *ridx = 3; return 1; }
    return 0;
}

int macho_output_object(char *filename)
{
    int nsrc, i;
    CoffSym *cfsyms;
    char *strtab;
    ObjSym *objsyms = NULL;
    int nobj = 0, def_count = 0, undef_count = 0;
    int *src_to_nobj;
    int text_size, cstr_size, data_size, bss_size;
    RelVec rv[4];
    int text_fileoff, cstr_fileoff, data_fileoff, bss_off;
    int rel_off[4], rel_count[4];
    unsigned long long text_addr, cstr_addr, data_addr, bss_addr;
    int seg_fileoff, seg_filesize;
    unsigned long long seg_vmsize;
    int symoff, stroff, strsize, total_size;
    int header_size, ncmds;
    unsigned int sizeofcmds;
    unsigned char *filebuf, *p;
    unsigned char *symbuf = NULL;
    unsigned char *strbuf = NULL;
    int strpos = 1;
    int nlist_index;
    int j;

    if (!sec_symtab)
        error("Mach-O 目标文件：符号表未初始化");

    nsrc = sec_symtab->data_offset / (int)sizeof(CoffSym);
    cfsyms = (CoffSym *)sec_symtab->data;
    strtab = sec_symtab->link ? sec_symtab->link->data : NULL;
    if (!strtab)
        error("Mach-O 目标文件：字符串表未初始化");

    memset(rv, 0, sizeof(rv));
    src_to_nobj = (int *)malloc(sizeof(int) * (nsrc > 0 ? nsrc : 1));
    for (i = 0; i < nsrc; i++)
        src_to_nobj[i] = -1;
    if (nsrc > 0)
        objsyms = (ObjSym *)mallocz(sizeof(ObjSym) * nsrc);

    /* 收集已定义符号 */
    for (i = 1; i < nsrc; i++) {
        CoffSym *cs = &cfsyms[i];
        const char *name = strtab + cs->Name;
        int ms;
        if (!name || !name[0] || name[0] == '.')
            continue;
        if (cs->StorageClass == IMAGE_SYM_CLASS_NULL)
            continue;
        if (cs->Section <= 0)
            continue;
        ms = macho_section_number_for_coff(cs->Section);
        if (ms == 0)
            continue;
        objsyms[nobj].src_idx = i;
        objsyms[nobj].defined = 1;
        objsyms[nobj].sect = ms;
        objsyms[nobj].value = cs->Value;
        objsyms[nobj].name = name;
        src_to_nobj[i] = nobj;
        nobj++;
        def_count++;
    }

    /* 收集未定义外部符号 */
    for (i = 1; i < nsrc; i++) {
        CoffSym *cs = &cfsyms[i];
        const char *name = strtab + cs->Name;
        if (!name || !name[0] || name[0] == '.')
            continue;
        if (cs->Section != IMAGE_SYM_UNDEFINED)
            continue;
        if (cs->StorageClass != IMAGE_SYM_CLASS_EXTERNAL)
            continue;
        objsyms[nobj].src_idx = i;
        objsyms[nobj].defined = 0;
        objsyms[nobj].sect = 0;
        objsyms[nobj].value = 0;
        objsyms[nobj].name = name;
        src_to_nobj[i] = nobj;
        nobj++;
        undef_count++;
    }

    /* 建立字符串表（符号名加 _ 前缀） */
    {
        int names_bytes = 1;
        for (i = 0; i < nobj; i++)
            names_bytes += (int)strlen(objsyms[i].name) + 2;
        strbuf = (unsigned char *)mallocz(names_bytes);
        strbuf[0] = 0;
        strpos = 1;
        for (i = 0; i < nobj; i++) {
            const char *n = objsyms[i].name;
            objsyms[i].strx = (unsigned int)strpos;
            strbuf[strpos++] = '_';
            while (*n)
                strbuf[strpos++] = (unsigned char)*n++;
            strbuf[strpos++] = 0;
        }
    }
    strsize = strpos;

    /* 收集并映射重定位 */
    if (sec_rel && sec_rel->data_offset > 0) {
        CoffReloc *rel = (CoffReloc *)sec_rel->data;
        CoffReloc *rel_end = (CoffReloc *)(sec_rel->data + sec_rel->data_offset);
        for (; rel < rel_end; rel++) {
            int ridx = -1;
            CoffSym *ts;
            const char *tname;
            int is_secsym;
            int symnum, extern_bit, pcrel, len, mtype;
            unsigned int info;
            if (!macho_coff_section_for_output((int)rel->section, &ridx))
                continue;
            if (ridx == 3)
                continue; /* bss 无重定位 */
            if ((int)rel->cfsym < 0 || (int)rel->cfsym >= nsrc)
                continue;
            ts = &cfsyms[rel->cfsym];
            tname = strtab + ts->Name;
            is_secsym = (tname && tname[0] == '.');
            if (!is_secsym && src_to_nobj[rel->cfsym] < 0) {
                /* 尝试用符号名再次在主符号表中定位 */
                int found = coffsym_search(sec_symtab, (char *)tname);
                if (found > 0 && found < nsrc)
                    src_to_nobj[rel->cfsym] = src_to_nobj[found];
            }
            if (is_secsym) {
                int ms = macho_section_number_for_coff(ts->Section);
                if (ms == 0) {
                    error("Mach-O 目标文件：无法映射节符号 %s", tname ? tname : "");
                }
                symnum = ms;
                extern_bit = 0;
            } else {
                int ni = src_to_nobj[rel->cfsym];
                if (ni < 0)
                    ni = src_to_nobj[coffsym_search(sec_symtab, (char *)tname)];
                if (ni < 0)
                    error("Mach-O 目标文件：重定位引用了未知符号 %s", tname ? tname : "");
                symnum = ni;
                extern_bit = 1;
            }
            switch (rel->type) {
            case SCC_RELOC_PCREL32:
                mtype = 2; /* X86_64_RELOC_BRANCH */
                pcrel = 1;
                len = 2;
                break;
            case SCC_RELOC_GOTPCREL:
                mtype = 4; /* X86_64_RELOC_GOT */
                pcrel = 1;
                len = 2;
                break;
            case SCC_RELOC_ABS64:
                mtype = 0; /* X86_64_RELOC_UNSIGNED */
                pcrel = 0;
                len = 3;
                break;
            default:
                continue;
            }
            info = ((unsigned int)symnum & 0xffffffu)
                 | ((unsigned int)pcrel << 24)
                 | ((unsigned int)len << 25)
                 | ((unsigned int)extern_bit << 27)
                 | ((unsigned int)mtype << 28);
            relvec_push(&rv[ridx], rel->offset, info);
        }
    }
    for (i = 0; i < 4; i++) {
        if (rv[i].count > 1)
            qsort(rv[i].items, rv[i].count, sizeof(MachReloc), cmp_reloc_desc);
    }

    text_size = sec_text ? sec_text->data_offset : 0;
    cstr_size = sec_rdata ? sec_rdata->data_offset : 0;
    data_size = sec_data ? sec_data->data_offset : 0;
    bss_size = sec_bss ? sec_bss->data_offset : 0;

    /* 计算头部与节布局 */
    {
        int text_al = (sec_text && sec_text->align > 16) ? sec_text->align : 16;
        int rdata_al = (sec_rdata && sec_rdata->align > 1) ? sec_rdata->align : 1;
        int data_al = (sec_data && sec_data->align > 8) ? sec_data->align : 8;
        int bss_al = (sec_bss && sec_bss->align > 8) ? sec_bss->align : 8;
        int max_al = text_al;
        if (rdata_al > max_al) max_al = rdata_al;
        if (data_al > max_al) max_al = data_al;
        if (bss_al > max_al) max_al = bss_al;
        header_size = 32 + (72 + 80 * 4) + 24 + 24 + 80; /* 552 */
        text_fileoff = (int)align_up(header_size, max_al);
        text_addr = 0;
        cstr_addr = align_up((unsigned long long)text_size, rdata_al);
        cstr_fileoff = text_fileoff + (int)cstr_addr;
        data_addr = align_up(cstr_addr + cstr_size, data_al);
        data_fileoff = text_fileoff + (int)data_addr;
        bss_addr = align_up(data_addr + data_size, bss_al);
        bss_off = text_fileoff + (int)bss_addr;
    }

    seg_fileoff = text_fileoff;
    seg_filesize = (data_fileoff + data_size) - text_fileoff;
    seg_vmsize = align_up(bss_addr + bss_size, 8);

    {
        int cur = (int)align_up(data_fileoff + data_size, 8);
        for (i = 0; i < 4; i++) {
            cur = (int)align_up(cur, 8);
            rel_off[i] = rv[i].count ? cur : 0;
            rel_count[i] = rv[i].count;
            cur += rv[i].count * 8;
        }
        symoff = (int)align_up(cur, 8);
        stroff = (int)align_up(symoff + nobj * 16, 8);
        total_size = (int)align_up(stroff + strsize, 8);
    }

    filebuf = (unsigned char *)mallocz(total_size);

    /* mach_header_64 */
    p = filebuf;
    put32(p, 0xfeedfacf);
    put32(p + 4, 0x01000007); /* CPU_TYPE_X86_64 */
    put32(p + 8, 3);
    put32(p + 12, 1);         /* MH_OBJECT */
    put32(p + 16, 4);         /* ncmds: SEGMENT_64, BUILD_VERSION, SYMTAB, DYSYMTAB */
    put32(p + 20, 0);         /* filled below */
    put32(p + 24, 0);         /* flags */
    put32(p + 28, 0);
    p += 32;

    /* LC_SEGMENT_64（MH_OBJECT 单段） */
    {
        unsigned char *seg = p;
        put32(p, 0x19);
        put32(p + 4, 72 + 80 * 4);
        memset(p + 8, 0, 16);
        put64(p + 24, 0);
        put64(p + 32, seg_vmsize);
        put64(p + 40, seg_fileoff);
        put64(p + 48, seg_filesize);
        put32(p + 56, 7);
        put32(p + 60, 7);
        put32(p + 64, 4);
        put32(p + 68, 0);
        p += 72;
        for (i = 0; i < 4; i++) {
            const char *sname;
            const char *gname;
            unsigned long long addr, size;
            unsigned int offset, align, flags, relo, nrel;
            if (i == 0) { sname = "__text"; gname = "__TEXT"; addr = text_addr; size = text_size; offset = text_fileoff; align = align_log2(16); flags = 0x80000400; }
            else if (i == 1) { sname = "__cstring"; gname = "__TEXT"; addr = cstr_addr; size = cstr_size; offset = cstr_fileoff; align = align_log2(sec_rdata ? sec_rdata->align : 1); flags = 0x2; }
            else if (i == 2) { sname = "__data"; gname = "__DATA"; addr = data_addr; size = data_size; offset = data_fileoff; align = align_log2(sec_data ? sec_data->align : 8); flags = 0; }
            else { sname = "__bss"; gname = "__DATA"; addr = bss_addr; size = bss_size; offset = 0; align = align_log2(sec_bss ? sec_bss->align : 8); flags = 0x1; }
            put_name16(p, sname);
            put_name16(p + 16, gname);
            put64(p + 32, addr);
            put64(p + 40, size);
            put32(p + 48, offset);
            put32(p + 52, align);
            put32(p + 56, rel_off[i]);
            put32(p + 60, (unsigned int)rel_count[i]);
            put32(p + 64, flags);
            put32(p + 68, 0);
            put32(p + 72, 0);
            put32(p + 76, 0);
            p += 80;
        }
        (void)seg;
    }
    /* LC_BUILD_VERSION */
    put32(p, 0x32); put32(p + 4, 24);
    put32(p + 8, 1);
    put32(p + 12, 0x000a0f00);
    put32(p + 16, 0x000b0000);
    put32(p + 20, 0);
    p += 24;
    /* LC_SYMTAB */
    put32(p, 0x02); put32(p + 4, 24);
    put32(p + 8, symoff); put32(p + 12, nobj);
    put32(p + 16, stroff); put32(p + 20, strsize);
    p += 24;
    /* LC_DYSYMTAB */
    put32(p, 0x0b); put32(p + 4, 80);
    put32(p + 8, 0); put32(p + 12, 0);                     /* ilocalsym, nlocalsym */
    put32(p + 16, 0); put32(p + 20, def_count);            /* iextdefsym, nextdefsym */
    put32(p + 24, def_count); put32(p + 28, undef_count);  /* iundefsym, nundefsym */
    for (j = 0; j < 12; j++)
        put32(p + 32 + j * 4, 0);
    p += 80;

    sizeofcmds = (unsigned int)(p - (filebuf + 32));
    put32(filebuf + 20, sizeofcmds);

    /* 写入节内容 */
    if (text_size > 0) memcpy(filebuf + text_fileoff, sec_text->data, text_size);
    if (cstr_size > 0) memcpy(filebuf + cstr_fileoff, sec_rdata->data, cstr_size);
    if (data_size > 0) memcpy(filebuf + data_fileoff, sec_data->data, data_size);

    /* 写入重定位条目及 ABS64 字段内的 addend */
    if (sec_rel && sec_rel->data_offset > 0) {
        CoffReloc *rel = (CoffReloc *)sec_rel->data;
        CoffReloc *rel_end = (CoffReloc *)(sec_rel->data + sec_rel->data_offset);
        for (; rel < rel_end; rel++) {
            int ridx = -1;
            int baseoff = 0;
            if (rel->type != SCC_RELOC_ABS64)
                continue;
            if (!macho_coff_section_for_output((int)rel->section, &ridx))
                continue;
            if (ridx == 0) baseoff = text_fileoff;
            else if (ridx == 1) baseoff = cstr_fileoff;
            else if (ridx == 2) baseoff = data_fileoff;
            else continue;
            {
                unsigned long long fieldval = (unsigned long long)(long long)rel->addend;
                if ((int)rel->cfsym >= 0 && (int)rel->cfsym < nsrc) {
                    CoffSym *ts = &cfsyms[rel->cfsym];
                    const char *tname = strtab + ts->Name;
                    if (tname && tname[0] == '.') {
                        /* 非 extern 的节重定位字段保存目标节在目标文件内的地址 + addend */
                        int tms = macho_section_number_for_coff(ts->Section);
                        if (tms == 1) fieldval += text_addr;
                        else if (tms == 2) fieldval += cstr_addr;
                        else if (tms == 3) fieldval += data_addr;
                        else if (tms == 4) fieldval += bss_addr;
                        put64(filebuf + baseoff + rel->offset, fieldval);
                        continue;
                    }
                }
                put64(filebuf + baseoff + rel->offset, fieldval);
            }
        }
    }
    for (i = 0; i < 4; i++) {
        if (rv[i].count == 0)
            continue;
        p = filebuf + rel_off[i];
        for (j = 0; j < rv[i].count; j++) {
            put32(p, rv[i].items[j].addr);
            put32(p + 4, rv[i].items[j].info);
            p += 8;
        }
    }

    /* nlist_64 */
    symbuf = filebuf + symoff;
    for (i = 0; i < nobj; i++) {
        unsigned char *n = symbuf + i * 16;
        put32(n, objsyms[i].strx);
        if (objsyms[i].defined) {
            unsigned long long sval = objsyms[i].value;
            n[4] = 0x0f; /* N_SECT | N_EXT */
            n[5] = (unsigned char)objsyms[i].sect;
            if (objsyms[i].sect == 1) sval += text_addr;
            else if (objsyms[i].sect == 2) sval += cstr_addr;
            else if (objsyms[i].sect == 3) sval += data_addr;
            else if (objsyms[i].sect == 4) sval += bss_addr;
            put64(n + 8, sval);
        } else {
            n[4] = 0x01; /* N_UNDF | N_EXT */
            n[5] = 0;
            put64(n + 8, 0);
        }
        put16(n + 6, 0);
    }
    if (strsize > 0)
        memcpy(filebuf + stroff, strbuf, strsize);

    {
        FILE *fp = fopen(filename, "wb");
        if (!fp)
            error("无法写入 %s", filename);
        fwrite(filebuf, 1, total_size, fp);
        fclose(fp);
    }

    for (i = 0; i < 4; i++)
        if (rv[i].items) free(rv[i].items);
    if (objsyms) free(objsyms);
    if (src_to_nobj) free(src_to_nobj);
    if (strbuf) free(strbuf);
    free(filebuf);
    (void)nlist_index;
    return 0;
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
    stub_len = 29;
    text_section_size = stub_offset + stub_len;

    {
        int text_al = (sec_text && sec_text->align > 16) ? sec_text->align : 16;
        int rdata_al = (sec_rdata && sec_rdata->align > 8) ? sec_rdata->align : 8;
        int data_al = (sec_data && sec_data->align > 8) ? sec_data->align : 8;
        int bss_al = (sec_bss && sec_bss->align > 8) ? sec_bss->align : 8;
        hdr_size = header_size_for(rdata_size, bss_size);
        text_fileoff = (int)align_up(hdr_size, text_al);
        rdata_fileoff = (int)align_up(text_fileoff + text_section_size, rdata_al);
        text_end = rdata_fileoff + rdata_size;
        text_vmsize = (int)align_up(text_end, PAGE_SIZE);

        data_fileoff = (int)align_up(text_vmsize, data_al > PAGE_SIZE ? data_al : PAGE_SIZE);
        got_size = got_count * 8;
        data_filesize = data_size + got_size;
        bss_vmaddr = align_up((unsigned long long)data_fileoff + data_filesize, bss_al);
        data_filesize = (int)(bss_vmaddr - (unsigned long long)data_fileoff);
        data_vmsize = (int)align_up(data_filesize + bss_size, PAGE_SIZE);
        linkedit_fileoff = data_fileoff + data_vmsize;

        text_vmaddr = BASE_VMADDR + text_fileoff;
        rdata_vmaddr = BASE_VMADDR + rdata_fileoff;
        data_vmaddr = BASE_VMADDR + data_fileoff;
        got_vmaddr = data_vmaddr + data_size;
        bss_vmaddr = BASE_VMADDR + bss_vmaddr;
        linkedit_vmaddr = BASE_VMADDR + linkedit_fileoff;
    }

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
        int nrel = (sec_rel && sec_rel->data_offset > 0)
                 ? sec_rel->data_offset / (int)sizeof(CoffReloc) : 0;
        bindbuf = (unsigned char *)mallocz((nsyms + nrel + 4) * 512 + 64);
        p = bindbuf;
        for (i = 0; i < nsyms; i++) {
            if (got_index && got_index[i] > 0) {
                CoffSym *s = &((CoffSym *)sec_symtab->data)[i];
                char *name = sec_symtab->link->data + s->Name;
                unsigned int seg_off = (unsigned int)(data_size + (got_index[i] - 1) * 8);
                /* Windows CRT 启动辅助函数仅出现在不可达的 _entry 中，macOS 入口桩不调用它 */
                if (strcmp(name, "__getmainargs") == 0)
                    continue;
                /* 已在当前目标内定义的符号直接静态填入 GOT，不交给 dyld 绑定 */
                if (s->Section == sec_text->index ||
                    s->Section == sec_data->index ||
                    s->Section == sec_rdata->index ||
                    s->Section == sec_bss->index)
                    continue;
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
        /* 全局指针初始化器指向外部函数/数据时，直接绑定 __data 中的字段 */
        if (sec_rel && sec_rel->data_offset > 0) {
            CoffReloc *rel = (CoffReloc *)sec_rel->data;
            CoffReloc *rel_end = (CoffReloc *)(sec_rel->data + sec_rel->data_offset);
            for (; rel < rel_end; rel++) {
                CoffSym *s;
                char *name;
                if (rel->type != SCC_RELOC_ABS64 ||
                    rel->section != sec_data->index || rel->addend != 0)
                    continue;
                if ((int)rel->cfsym < 0 || (int)rel->cfsym >= nsyms)
                    continue;
                s = &((CoffSym *)sec_symtab->data)[rel->cfsym];
                if (s->Section != IMAGE_SYM_UNDEFINED ||
                    s->StorageClass != IMAGE_SYM_CLASS_EXTERNAL)
                    continue;
                name = sec_symtab->link->data + s->Name;
                if (!name || !name[0] || name[0] == '.' ||
                    strcmp(name, "__getmainargs") == 0)
                    continue;
                *p++ = 0x10 | 1;
                *p++ = 0x40;
                *p++ = '_';
                while (*name)
                    *p++ = (unsigned char)*name++;
                *p++ = 0;
                *p++ = 0x50 | 1;
                *p++ = 0x70 | 2;
                p += append_uleb(p, (unsigned int)rel->offset);
                *p++ = 0x90;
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
    text_secs[ntext_secs].align = align_log2((sec_text && sec_text->align > 16) ? sec_text->align : 16);
    text_secs[ntext_secs].flags = 0x80000400;
    ntext_secs++;
    if (rdata_size > 0) {
        strcpy(text_secs[ntext_secs].name, "__cstring");
        text_secs[ntext_secs].addr = rdata_vmaddr;
        text_secs[ntext_secs].size = rdata_size;
        text_secs[ntext_secs].offset = rdata_fileoff;
        text_secs[ntext_secs].align = align_log2((sec_rdata && sec_rdata->align > 8) ? sec_rdata->align : 8);
        text_secs[ntext_secs].flags = 0x2;
        ntext_secs++;
    }

    ndata_secs = 0;
    memset(data_secs, 0, sizeof(data_secs));
    strcpy(data_secs[ndata_secs].name, "__data");
    data_secs[ndata_secs].addr = data_vmaddr;
    data_secs[ndata_secs].size = data_size;
    data_secs[ndata_secs].offset = data_fileoff;
    data_secs[ndata_secs].align = align_log2((sec_data && sec_data->align > 8) ? sec_data->align : 8);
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
        data_secs[ndata_secs].align = align_log2((sec_bss && sec_bss->align > 8) ? sec_bss->align : 8);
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
    /* 已定义符号经由本文件内 GOT 槽访问时，直接写入解析后的地址 */
    for (i = 0; i < nsyms; i++) {
        CoffSym *s;
        unsigned long long sym_addr = 0;
        int defined = 0;
        if (!got_index || got_index[i] <= 0)
            continue;
        s = &((CoffSym *)sec_symtab->data)[i];
        if (s->Section == sec_text->index) {
            sym_addr = text_vmaddr + s->Value; defined = 1;
        } else if (s->Section == sec_data->index) {
            sym_addr = data_vmaddr + s->Value; defined = 1;
        } else if (s->Section == sec_rdata->index) {
            sym_addr = rdata_vmaddr + s->Value; defined = 1;
        } else if (s->Section == sec_bss->index) {
            sym_addr = bss_vmaddr + s->Value; defined = 1;
        }
        if (defined) {
            unsigned long long slot_off = data_fileoff + data_size + (got_index[i] - 1) * 8;
            put64(filebuf + slot_off, sym_addr);
        }
    }
    if (bind_len > 0)
        memcpy(filebuf + linkedit_fileoff, bindbuf, bind_len);

    /* 入口桩：LC_MAIN 进入时 dyld 已按 SysV 约定在 rdi/rsi/rdx 传入 argc/argv/envp */
    {
        unsigned char *s = filebuf + text_fileoff + stub_offset;
        long long disp;
        /* and rsp, -16 */
        s[0] = 0x48; s[1] = 0x83; s[2] = 0xE4; s[3] = 0xF0;
        /* call main */
        s[4] = 0xE8;
        disp = (long long)(text_vmaddr + cs->Value) - (long long)(stub_vmaddr + 9);
        put32(s + 5, (unsigned int)(disp & 0xffffffff));
        /* mov rdi, rax */
        s[9] = 0x48; s[10] = 0x89; s[11] = 0xC7;
        /* call qword ptr [rip+disp32] -> __got exit */
        s[12] = 0xFF; s[13] = 0x15;
        {
            int gi = got_index[exit_sym_idx];
            unsigned long long slot_addr = got_vmaddr + (gi - 1) * 8;
            long long edisp = (long long)slot_addr - (long long)(stub_vmaddr + 18);
            put32(s + 14, (unsigned int)(edisp & 0xffffffff));
        }
        /* fallback: mov rax, 0x2000001; syscall; hlt */
        s[18] = 0x48; s[19] = 0xC7; s[20] = 0xC0;
        s[21] = 0x01; s[22] = 0x00; s[23] = 0x00; s[24] = 0x02;
        s[25] = 0x0F; s[26] = 0x05; s[27] = 0xF4;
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
                    if (!defined) {
                        if (rel->addend == 0 &&
                            s->Section == IMAGE_SYM_UNDEFINED &&
                            s->StorageClass == IMAGE_SYM_CLASS_EXTERNAL)
                            continue; /* 由 dyld bind 填充 */
                        error("Mach-O 输出：未定义的数据符号 %s",
                              (char *)sec_symtab->link->data + s->Name);
                    }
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

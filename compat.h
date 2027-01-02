#ifndef SCC_BUILD_COMPAT_H
#define SCC_BUILD_COMPAT_H

struct Section;

/*
 * The book sources target Windows and include <windows.h> for the PE/COFF
 * structure definitions and a few Win32 helpers.  On non-Windows hosts
 * (macOS/Linux) the compiler itself is still able to build and emit PE32
 * files, so provide the minimal Win32/PE declarations here.  Windows builds
 * keep using the real <windows.h> and skip everything below.
 */
#ifndef _WIN32

#include <ctype.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

#ifndef MAX_PATH
#define MAX_PATH 4096
#endif

typedef void *HANDLE;

#define STD_OUTPUT_HANDLE ((uint32_t)-11)
#define FOREGROUND_BLUE      0x0001
#define FOREGROUND_GREEN     0x0002
#define FOREGROUND_RED       0x0004
#define FOREGROUND_INTENSITY 0x0008

#define IMAGE_FILE_MACHINE_I386          0x014c
#define IMAGE_NT_SIGNATURE               0x00004550
#define IMAGE_SUBSYSTEM_WINDOWS_GUI      2
#define IMAGE_SUBSYSTEM_WINDOWS_CUI      3
#define IMAGE_NUMBEROF_DIRECTORY_ENTRIES 16

#define IMAGE_DIRECTORY_ENTRY_IMPORT     1
#define IMAGE_DIRECTORY_ENTRY_IAT        12

#define IMAGE_SCN_CNT_CODE               0x00000020
#define IMAGE_SCN_CNT_INITIALIZED_DATA   0x00000040
#define IMAGE_SCN_CNT_UNINITIALIZED_DATA 0x00000080
#define IMAGE_SCN_LNK_REMOVE             0x00000800
#define IMAGE_SCN_LNK_NRELOC_OVFL        0x01000000
#define IMAGE_SCN_MEM_EXECUTE            0x20000000
#define IMAGE_SCN_MEM_READ               0x40000000
#define IMAGE_SCN_MEM_WRITE              0x80000000

#define IMAGE_SYM_UNDEFINED              0
#define IMAGE_SYM_CLASS_NULL             0
#define IMAGE_SYM_CLASS_EXTERNAL         2
#define IMAGE_SYM_CLASS_STATIC           3
#define IMAGE_SYM_CLASS_WEAK_EXTERNAL    105

#define IMAGE_REL_I386_DIR32             0x0006
#define IMAGE_REL_I386_REL32             0x0014

#pragma pack(push, 1)
typedef struct _IMAGE_DOS_HEADER {
    uint16_t e_magic;
    uint16_t e_cblp;
    uint16_t e_cp;
    uint16_t e_crlc;
    uint16_t e_cparhdr;
    uint16_t e_minalloc;
    uint16_t e_maxalloc;
    uint16_t e_ss;
    uint16_t e_sp;
    uint16_t e_csum;
    uint16_t e_ip;
    uint16_t e_cs;
    uint16_t e_lfarlc;
    uint16_t e_ovno;
    uint16_t e_res[4];
    uint16_t e_oemid;
    uint16_t e_oeminfo;
    uint16_t e_res2[10];
    uint32_t e_lfanew;
} IMAGE_DOS_HEADER;

typedef struct _IMAGE_FILE_HEADER {
    uint16_t Machine;
    uint16_t NumberOfSections;
    uint32_t TimeDateStamp;
    uint32_t PointerToSymbolTable;
    uint32_t NumberOfSymbols;
    uint16_t SizeOfOptionalHeader;
    uint16_t Characteristics;
} IMAGE_FILE_HEADER;

typedef struct _IMAGE_DATA_DIRECTORY {
    uint32_t VirtualAddress;
    uint32_t Size;
} IMAGE_DATA_DIRECTORY;

typedef struct _IMAGE_OPTIONAL_HEADER32 {
    uint16_t Magic;
    uint8_t  MajorLinkerVersion;
    uint8_t  MinorLinkerVersion;
    uint32_t SizeOfCode;
    uint32_t SizeOfInitializedData;
    uint32_t SizeOfUninitializedData;
    uint32_t AddressOfEntryPoint;
    uint32_t BaseOfCode;
    uint32_t BaseOfData;
    uint32_t ImageBase;
    uint32_t SectionAlignment;
    uint32_t FileAlignment;
    uint16_t MajorOperatingSystemVersion;
    uint16_t MinorOperatingSystemVersion;
    uint16_t MajorImageVersion;
    uint16_t MinorImageVersion;
    uint16_t MajorSubsystemVersion;
    uint16_t MinorSubsystemVersion;
    uint32_t Win32VersionValue;
    uint32_t SizeOfImage;
    uint32_t SizeOfHeaders;
    uint32_t CheckSum;
    uint16_t Subsystem;
    uint16_t DllCharacteristics;
    uint32_t SizeOfStackReserve;
    uint32_t SizeOfStackCommit;
    uint32_t SizeOfHeapReserve;
    uint32_t SizeOfHeapCommit;
    uint32_t LoaderFlags;
    uint32_t NumberOfRvaAndSizes;
    IMAGE_DATA_DIRECTORY DataDirectory[IMAGE_NUMBEROF_DIRECTORY_ENTRIES];
} IMAGE_OPTIONAL_HEADER32;

typedef struct _IMAGE_NT_HEADERS32 {
    uint32_t Signature;
    IMAGE_FILE_HEADER FileHeader;
    IMAGE_OPTIONAL_HEADER32 OptionalHeader;
} IMAGE_NT_HEADERS32;

typedef struct _IMAGE_SECTION_HEADER {
    uint8_t  Name[8];
    union {
        uint32_t PhysicalAddress;
        uint32_t VirtualSize;
    } Misc;
    uint32_t VirtualAddress;
    uint32_t SizeOfRawData;
    uint32_t PointerToRawData;
    uint32_t PointerToRelocations;
    uint32_t PointerToLinenumbers;
    uint16_t NumberOfRelocations;
    uint16_t NumberOfLinenumbers;
    uint32_t Characteristics;
} IMAGE_SECTION_HEADER;

typedef struct _IMAGE_IMPORT_BY_NAME {
    uint16_t Hint;
    uint8_t  Name[1];
} IMAGE_IMPORT_BY_NAME;

typedef struct _IMAGE_IMPORT_DESCRIPTOR {
    union {
        uint32_t Characteristics;
        uint32_t OriginalFirstThunk;
    };
    uint32_t TimeDateStamp;
    uint32_t ForwarderChain;
    uint32_t Name;
    uint32_t FirstThunk;
} IMAGE_IMPORT_DESCRIPTOR;
#pragma pack(pop)

static inline __attribute__((unused)) HANDLE
GetStdHandle(uint32_t nStdHandle)
{
    (void)nStdHandle;
    return (HANDLE)0;
}

static inline __attribute__((unused)) int
SetConsoleTextAttribute(HANDLE hConsoleOutput, int wAttributes)
{
    (void)hConsoleOutput;
    (void)wAttributes;
    return 1;
}

/*
 * Minimal GetModuleFileNameA replacement used by get_lib_path(): returns the
 * absolute path of the running scc binary so it can find the lib/ directory
 * copied next to it by CMake.
 */
static inline __attribute__((unused)) uint32_t
GetModuleFileNameA(void *hModule, char *lpFilename, uint32_t nSize)
{
    (void)hModule;
    if (lpFilename == NULL || nSize == 0)
        return 0;

#if defined(__APPLE__)
    {
        uint32_t size = nSize;
        char resolved[PATH_MAX];
        if (_NSGetExecutablePath(lpFilename, &size) != 0 || size > nSize)
        {
            lpFilename[0] = '\0';
            return 0;
        }
        if (realpath(lpFilename, resolved) != NULL)
        {
            if (strlen(resolved) + 1 > nSize)
            {
                lpFilename[0] = '\0';
                return 0;
            }
            strcpy(lpFilename, resolved);
        }
        return (uint32_t)strlen(lpFilename);
    }
#elif defined(__linux__)
    {
        ssize_t len = readlink("/proc/self/exe", lpFilename, nSize - 1);
        if (len < 0)
        {
            lpFilename[0] = '\0';
            return 0;
        }
        lpFilename[len] = '\0';
        return (uint32_t)len;
    }
#else
    lpFilename[0] = '\0';
    return 0;
#endif
}

#endif /* !_WIN32 */

#endif /* SCC_BUILD_COMPAT_H */

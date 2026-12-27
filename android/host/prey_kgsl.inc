/* Priority of the game's GPU context on Qualcomm's KGSL kernel driver (Turnip only).
 *
 * Turnip creates its context without a priority; the kernel then uses 8, which is ring buffer 2
 * (ring buffer = priority / 4). SurfaceFlinger's context sits in ring buffer 0, so the kernel interrupts
 * the game in the middle of a frame whenever the compositor draws. On the Adreno 650 the GPU hangs of this
 * port follow such an interruption. In ring buffer 0 both contexts are served one after the other and
 * nothing is interrupted. KGSL takes the priority from the flags of the context and needs no permission.
 *
 * Turnip has no setting for it, so the driver's import of ioctl is replaced in its GOT, after the driver is
 * loaded and before the game's device (and with it the context) is created.
 * debug.prey.kgsl_priority: 0 = leave the driver alone, 1..15 = this priority. */
#include <elf.h>
#include <link.h>

#define PREY_KGSL_DRAWCTXT_CREATE 0xC0080913u /* _IOWR(0x09, 0x13, struct { unsigned flags, id; }) */
#define PREY_KGSL_PRIORITY_SHIFT 12
#define PREY_KGSL_PRIORITY_MASK 0xF000u

/* Adreno 6xx only: measured on the 650 (about one hang in 530 s of teleport tour without it, none in 2044 s with it).
 * 3 is the last place in SurfaceFlinger's ring buffer, so its work still goes first when both wait. The price is that the
 * compositor waits for the rest of our frame; the pre-rotated swapchain (rdvk_prerotate) keeps it out of ordinary frames. */
#define PREY_KGSL_PRIORITY_DEFAULT(model) ((model) >= 600 && (model) < 700 ? 3u : 0u)

typedef int (*prey_ioctl_fn)(int fd, unsigned long request, void *argument);
static prey_ioctl_fn prey_kgsl_next;
static unsigned prey_kgsl_priority;

static int prey_kgsl_ioctl(int fd, unsigned long request, void *argument) {
    if ((uint32_t)request != PREY_KGSL_DRAWCTXT_CREATE || !argument) return prey_kgsl_next(fd, request, argument);
    uint32_t *create = argument;
    const uint32_t flags = create[0];
    if (flags & PREY_KGSL_PRIORITY_MASK) return prey_kgsl_next(fd, request, argument);
    create[0] = flags | prey_kgsl_priority << PREY_KGSL_PRIORITY_SHIFT;
    int result = prey_kgsl_next(fd, request, argument);
    if (result < 0) { /* a kernel that refuses the priority: the driver's own request */
        fprintf(stderr, "PREY_KGSL event=priority_refused priority=%u errno=%d\n", prey_kgsl_priority, errno);
        create[0] = flags;
        return prey_kgsl_next(fd, request, argument);
    }
    fprintf(stderr, "PREY_KGSL event=context priority=%u flags=0x%x id=%u\n", prey_kgsl_priority, flags, create[1]);
    return result;
}

struct prey_kgsl_search { const char *path; int slots; };

static int prey_kgsl_patch(struct dl_phdr_info *info, size_t size, void *user) {
    (void)size;
    struct prey_kgsl_search *search = user;
    const char *name = info->dlpi_name, *base = name ? strrchr(name, '/') : NULL, *wanted = strrchr(search->path, '/');
    base = base ? base + 1 : name;
    wanted = wanted ? wanted + 1 : search->path;
    if (!base || strcmp(base, wanted)) return 0;
    const size_t page = (size_t)sysconf(_SC_PAGESIZE);
    const ElfW(Dyn) *dynamic = NULL;
    uintptr_t relro = 0, relro_end = 0; /* the pages the linker made read-only after it had bound the imports */
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const ElfW(Phdr) *p = &info->dlpi_phdr[i];
        if (p->p_type == PT_DYNAMIC) dynamic = (const void *)(info->dlpi_addr + p->p_vaddr);
        if (p->p_type != PT_GNU_RELRO) continue;
        relro = (info->dlpi_addr + p->p_vaddr) & ~(uintptr_t)(page - 1);
        relro_end = (info->dlpi_addr + p->p_vaddr + p->p_memsz + page - 1) & ~(uintptr_t)(page - 1);
    }
    if (!dynamic) return 0;
    const ElfW(Sym) *symbols = NULL;
    const char *strings = NULL;
    const ElfW(Rela) *tables[2] = {NULL, NULL};
    size_t counts[2] = {0, 0};
    for (; dynamic->d_tag != DT_NULL; ++dynamic) {
        const ElfW(Addr) at = info->dlpi_addr + dynamic->d_un.d_ptr;
        switch (dynamic->d_tag) {
        case DT_SYMTAB: symbols = (const void *)at; break;
        case DT_STRTAB: strings = (const char *)at; break;
        case DT_JMPREL: tables[0] = (const void *)at; break;
        case DT_PLTRELSZ: counts[0] = dynamic->d_un.d_val / sizeof(ElfW(Rela)); break;
        case DT_RELA: tables[1] = (const void *)at; break;
        case DT_RELASZ: counts[1] = dynamic->d_un.d_val / sizeof(ElfW(Rela)); break;
        default: break;
        }
    }
    if (!symbols || !strings) return 0;
    for (int t = 0; t < 2; ++t) {
        for (size_t i = 0; tables[t] && i < counts[t]; ++i) {
            const uint32_t type = (uint32_t)ELF64_R_TYPE(tables[t][i].r_info), symbol = (uint32_t)ELF64_R_SYM(tables[t][i].r_info);
            if ((type != R_AARCH64_JUMP_SLOT && type != R_AARCH64_GLOB_DAT) || !symbol ||
                strcmp(strings + symbols[symbol].st_name, "ioctl")) continue;
            void **slot = (void **)(info->dlpi_addr + tables[t][i].r_offset);
            void *start = (void *)((uintptr_t)slot & ~(uintptr_t)(page - 1));
            if (*slot == (void *)prey_kgsl_ioctl) { ++search->slots; continue; }
            /* Outside of it (a player's driver built without full RELRO) the page is writable anyway and stays so. */
            const int read_only = (uintptr_t)slot >= relro && (uintptr_t)slot < relro_end;
            if (read_only && mprotect(start, page, PROT_READ | PROT_WRITE)) {
                fprintf(stderr, "PREY_KGSL event=hook_failed errno=%d\n", errno);
                continue;
            }
            prey_kgsl_next = (prey_ioctl_fn)*slot;
            __atomic_store_n(slot, (void *)prey_kgsl_ioctl, __ATOMIC_RELEASE);
            if (read_only) mprotect(start, page, PROT_READ);
            ++search->slots;
        }
    }
    return 0;
}

/* model = Adreno number of the loaded Turnip driver (650), 0 = not known. */
static void prey_kgsl_install(const char *driver, int model) {
    char value[PROP_VALUE_MAX] = {0};
    unsigned priority = PREY_KGSL_PRIORITY_DEFAULT(model);
    if (__system_property_get("debug.prey.kgsl_priority", value) > 0) priority = (unsigned)strtoul(value, NULL, 10);
    if (!priority || priority > 15) {
        fprintf(stderr, "PREY_KGSL event=off model=%d\n", model);
        return;
    }
    prey_kgsl_priority = priority;
    struct prey_kgsl_search search = {driver, 0};
    dl_iterate_phdr(prey_kgsl_patch, &search);
    fprintf(stderr, "PREY_KGSL event=hook model=%d priority=%u slots=%d\n", model, priority, search.slots);
}

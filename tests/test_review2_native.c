#include <assert.h>
#include "../android/host/prey_edition.c"
#include "../android/editions/profile.c"

static char profile_name[800];
static int snapshot, fail_write;
void __llvm_profile_set_filename(const char *name) { snprintf(profile_name, sizeof profile_name, "%s", name); }
int __llvm_profile_write_file(void) {
    FILE *f = fopen(profile_name, "ab");
    assert(f);
    fprintf(f, "%d", ++snapshot);
    fclose(f);
    return fail_write;
}
static void guest(CPU *c) { (void)c; }
static PreyGuestFn lookup(uint64_t va) { (void)va; return guest; }
static void self_test(void) {}
int main(int argc, char **argv) {
    assert(argc == 2);
    PreyDispatchEntry entries[] = {{0x180000010ull, guest}, {0x180000020ull, guest}};
    PreyImport imports[] = {{0x180000030ull, "kernel32", "ExitProcess"}};
    unsigned char prologue[] = {0x40};
    PreyEditionDesc valid = {.abi=PREY_EDITION_ABI, .struct_bytes=sizeof(valid), .id="base",
        .dll_sha256="0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
        .image_base=0x180000000ull, .image_bytes=0x1000, .entry_main=0x180000010ull,
        .entry_prologue=prologue, .entry_prologue_bytes=1, .dispatch_table=entries, .dispatch_count=2,
        .imports=imports, .import_count=1, .lookup_original=lookup, .native_block=lookup,
        .switch_block=lookup, .extra_block=lookup, .switch_self_test=self_test};
    assert(descriptor_valid(&valid, "base"));
#define REJECT(field, value) do { PreyEditionDesc bad=valid; bad.field=(value); assert(!descriptor_valid(&bad,"base")); } while (0)
    REJECT(id, NULL); REJECT(dispatch_count, 0); REJECT(switch_self_test, NULL);
    REJECT(dispatch_table, NULL); REJECT(imports, NULL); REJECT(native_block, NULL);
    REJECT(lookup_original, NULL); REJECT(switch_block, NULL); REJECT(extra_block, NULL);
    REJECT(hosted_count, 1); REJECT(entry_prologue, NULL); REJECT(entry_prologue_bytes, 0x1000);
    REJECT(image_bytes, 0); REJECT(entry_main, 0x180001000ull); REJECT(import_count, 4097);
    REJECT(dll_sha256, "bad"); REJECT(struct_bytes, 0); REJECT(abi, 0);
    entries[1].va=entries[0].va; assert(!descriptor_valid(&valid,"base")); entries[1].va++;
    entries[0].fn=NULL; assert(!descriptor_valid(&valid,"base")); entries[0].fn=guest;
    imports[0].slot=0x180000FF9ull; assert(!descriptor_valid(&valid,"base"));
    assert(!prey_active_edition);
    assert(!profile_snapshot(argv[1]));
    assert(!profile_snapshot(argv[1]));
    FILE *f=fopen(argv[1],"rb"); assert(f && fgetc(f)=='2' && fgetc(f)==EOF); fclose(f);
    fail_write=1; assert(profile_snapshot(argv[1]));
    f=fopen(argv[1],"rb"); assert(f && fgetc(f)=='2' && fgetc(f)==EOF); fclose(f);
    puts("REVIEW2_NATIVE_OK");
    return 0;
}

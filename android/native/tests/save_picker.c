// Compile as a separate executable with ps4_common_dialog.c. Exercise the same
// state machine and result pointers as the APK without opening any save files.
#include "../ps4_null_dialog.c"
#define CHECK(test) do { if (!(test)) { fprintf(stderr, "Failed: %s\n", #test); exit(1); } } while (0)

static unsigned char memory[8192];
static GuestContext guest;
static char *const returned_dir = (char *)memory + 1024;
static Ps4SaveDataParam *const returned_param = (Ps4SaveDataParam *)(memory + 2048);

// Fixture for the metadata read at Open, including one missing directory.
bool ps4_savedata_read_dir_info(int32_t user, const char *dir, Ps4SaveDataParam *out, uint64_t *bytes) {
    if (user != 1 || (strcmp(dir, "alpha") && strcmp(dir, "beta"))) return false;
    snprintf(out->subTitle, sizeof(out->subTitle), "slot %s", dir);
    out->mtime = !strcmp(dir, "alpha") ? 20 : 10;
    *bytes = sizeof(*out);
    return true;
}

static uint64_t open_list(OrbisSaveDataDialogType type, uint32_t count) {
    SddItems *items = (SddItems *)(memory + 128);
    *items = (SddItems){.userId = 1, .dirName = 256, .dirNameNum = count, .newItem = 512,
                        .focusPos = SDD_FOCUS_DATALATEST};
    OrbisSaveDataDialogParam p = {.mode = ORBIS_SAVE_DATA_DIALOG_MODE_LIST,
                                  .dispType = type, .items = (void *)128};
    CHECK(sdd_open(&guest, &p) == 0);
    for (int i = 0; i < 100; ++i)
        CHECK(sceSaveDataDialogUpdateStatus() == ORBIS_COMMON_DIALOG_STATUS_RUNNING);
    return g_sdd_generation;
}

static void result(OrbisCommonDialogResult status, const char *dir) {
    OrbisSaveDataDialogResult r = {.dirName = (void *)1024, .param = (void *)2048};
    memset(returned_dir, '!', SDD_DIRNAME_SIZE);
    CHECK(sdd_get_result(&guest, &r) == 0);
    CHECK(r.result == status && strcmp(returned_dir, dir) == 0);
    CHECK(r.dirName == (void *)1024 && r.param == (void *)2048);
}

int main(void) {
    guest.mem_base = memory;
    guest.mem_size = sizeof(memory);
    strcpy((char *)memory + 256, "alpha");
    strcpy((char *)memory + 288, "missing");
    strcpy((char *)memory + 320, "beta");
    CHECK(sceCommonDialogInitialize() == 0);
    CHECK(sceSaveDataDialogInitialize() == 0);
    ps4_android_enable_save_picker();
    uint64_t first = open_list(ORBIS_SAVE_DATA_DIALOG_TYPE_SAVE, 3);
    CHECK(g_sdd_spec.entry_count == 3 && g_sdd_spec.entries[0].is_new);
    CHECK(!sdd_choose_locked(first, 3, true));
    CHECK(!sdd_choose_locked(first, 2, false));
    CHECK(sceSaveDataDialogGetStatus() == ORBIS_COMMON_DIALOG_STATUS_RUNNING);
    CHECK(sdd_choose_locked(first, 2, true));
    CHECK(!sdd_choose_locked(first, 0, false));
    result(ORBIS_COMMON_DIALOG_RESULT_OK, "beta");
    CHECK(!strcmp(returned_param->subTitle, "slot beta"));

    uint64_t second = open_list(ORBIS_SAVE_DATA_DIALOG_TYPE_SAVE, 3);
    CHECK(!sdd_choose_locked(first, 1, true));
    CHECK(sdd_choose_locked(second, 0, false));
    result(ORBIS_COMMON_DIALOG_RESULT_OK, "");

    uint64_t load = open_list(ORBIS_SAVE_DATA_DIALOG_TYPE_LOAD, 3);
    CHECK(g_sdd_spec.entry_count == 2 && !g_sdd_spec.entries[0].is_new);
    CHECK(sdd_choose_locked(load, 1, false));
    result(ORBIS_COMMON_DIALOG_RESULT_OK, "beta");
    uint64_t empty = open_list(ORBIS_SAVE_DATA_DIALOG_TYPE_LOAD, 0);
    CHECK(!sdd_choose_locked(empty, 0, false));
    CHECK(sdd_choose_locked(empty, -1, false));
    result(ORBIS_COMMON_DIALOG_RESULT_USER_CANCELED, "");
    open_list(ORBIS_SAVE_DATA_DIALOG_TYPE_SAVE, 3);
    CHECK(sceSaveDataDialogClose(NULL) == 0);
    result(ORBIS_COMMON_DIALOG_RESULT_USER_CANCELED, "");
    CHECK(sceSaveDataDialogTerminate() == 0);
    puts("Save picker checks passed");
}

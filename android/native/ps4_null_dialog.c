// SPDX-License-Identifier: GPL-2.0-or-later
//
// Android libSceSaveDataDialog runtime with an interactive save/load picker.
// Mirrors the validated host state machine in pkg/runtime/modules/libSceSaveDataDialog/ps4_savedata_dialog.m
// without AppKit/Cocoa UI: preserves caller guest pointers in OrbisSaveDataDialogResult,
// distinguishes waits-for-Close dialogs (PROGRESS_BAR / SYS_PROGRESS / BTN_NONE), returns
// FINISHED from Close(), handles pre-SDK-4.50 dialog result conventions, and serializes
// SaveDataDialog access via libSceCommonDialog.

#include "ps4_savedata_dialog.h"
#include "ps4_common_dialog.h"
#include "ps4_savedata.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __ANDROID__
#include <android/log.h>
#include <jni.h>
#endif

#define SDD_DIRNAME_SIZE 32
#define SDD_MAX_ITEMS 256

// Guest structures (PS4 SysV LP64 layout, shared with ARM64 Android LP64).
typedef struct SddItems {
    int32_t userId;
    int32_t _pad0;
    uint64_t titleId;
    uint64_t dirName;
    uint32_t dirNameNum;
    int32_t _pad1;
    uint64_t newItem;
    uint32_t focusPos;
    int32_t _pad2;
    uint64_t focusPosDirName;
    uint32_t itemStyle;
    uint8_t _reserved[32];
} SddItems;

typedef struct SddNewItem {
    uint64_t title;
    uint64_t iconBuf;
    uint64_t iconSize;
    uint8_t _reserved[32];
} SddNewItem;

typedef struct SddUserMsg {
    uint32_t buttonType;
    uint32_t msgType;
    uint64_t msg;
    uint8_t _reserved[32];
} SddUserMsg;

typedef struct SddSystemMsg {
    uint32_t msgType;
    int32_t _pad0;
    uint64_t value;
    uint8_t _reserved[32];
} SddSystemMsg;

typedef struct SddProgressBar {
    uint32_t barType;
    int32_t _pad0;
    uint64_t msg;
    uint32_t sysMsgType;
    uint8_t _reserved[28];
} SddProgressBar;

enum {
    SDD_FOCUS_LISTHEAD   = 0,
    SDD_FOCUS_LISTTAIL   = 1,
    SDD_FOCUS_DATAHEAD   = 2,
    SDD_FOCUS_DATATAIL   = 3,
    SDD_FOCUS_DATALATEST = 4,
    SDD_FOCUS_DATAOLDEST = 5,
    SDD_FOCUS_DIRNAME    = 6,
};

enum { SDD_BUTTON_INVALID = 0, SDD_BUTTON_OK = 1, SDD_BUTTON_YES = 1, SDD_BUTTON_NO = 2 };
enum { SDD_BTN_OK = 0, SDD_BTN_YESNO = 1, SDD_BTN_NONE = 2, SDD_BTN_OKCANCEL = 3 };
#define SDD_PROGRESS_BAR_TARGET_DEFAULT 0u

enum {
    SDD_SYS_NODATA                = 1,
    SDD_SYS_CONFIRM               = 2,
    SDD_SYS_OVERWRITE             = 3,
    SDD_SYS_NOSPACE               = 4,
    SDD_SYS_PROGRESS              = 5,
    SDD_SYS_FILE_CORRUPTED        = 6,
    SDD_SYS_FINISHED              = 7,
    SDD_SYS_NOSPACE_CONTINUABLE   = 8,
    SDD_SYS_CORRUPTED_AND_DELETED = 10,
    SDD_SYS_CORRUPTED_AND_CREATED = 11,
    SDD_SYS_CORRUPTED_AND_RESTORE = 13,
    SDD_SYS_TOTAL_SIZE_EXCEEDED   = 14,
};

#define SDD_SDK_450 0x4500000u

typedef struct SddEntry {
    char dir[SDD_DIRNAME_SIZE]; // "" represents the "new saved data" row
    bool is_new;
    Ps4SaveDataParam param;
    uint64_t bytes;
} SddEntry;

typedef struct SddSpec {
    OrbisSaveDataDialogMode mode;
    OrbisSaveDataDialogType type;
    bool back_enabled;
    SddEntry *entries;
    int entry_count;
    int focus;
    uint32_t focus_pos;
    int first_save;
    uint32_t sys_type;
    uint64_t sys_value;
    uint32_t user_btn;
    char *msg;
    uint32_t bar_sys_type;
    uint32_t progress;
    uint32_t error_code;
} SddSpec;

static pthread_mutex_t g_sdd_mutex = PTHREAD_MUTEX_INITIALIZER;
static OrbisCommonDialogStatus g_sdd_status = ORBIS_COMMON_DIALOG_STATUS_NONE;
static OrbisSaveDataDialogParam g_sdd_param;
static OrbisSaveDataDialogResult g_sdd_result;
static SddSpec g_sdd_spec;
static uint64_t g_sdd_generation;
static char g_sdd_sel_dir[SDD_DIRNAME_SIZE];
static bool g_sdd_sel_has_param;
static Ps4SaveDataParam g_sdd_sel_param;
static uint32_t g_sdd_sdk_version;
static uint32_t g_sdd_lists_answered;

static void sdd_log(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    fprintf(stderr, "[ps4-savedata-dialog] %s\n", buf);
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_INFO, "PS4Recomp", "[ps4-savedata-dialog] %s", buf);
#endif
}

static void sdd_spec_free(SddSpec *s) {
    free(s->entries);
    free(s->msg);
    memset(s, 0, sizeof(*s));
}

static void *sdd_guest(const GuestContext *ctx, uint64_t gaddr, size_t bytes) {
    if (!ctx || !ctx->mem_base || gaddr == 0) return NULL;
    uintptr_t base = (uintptr_t)ctx->mem_base;
    if (gaddr >= base && gaddr - base <= ctx->mem_size &&
        bytes <= ctx->mem_size - (size_t)(gaddr - base)) {
        return (void *)(uintptr_t)gaddr;
    }
    if (gaddr <= ctx->mem_size && bytes <= ctx->mem_size - (size_t)gaddr) {
        return ctx->mem_base + gaddr;
    }
    return NULL;
}

static char *sdd_guest_strdup(const GuestContext *ctx, uint64_t gaddr, size_t max_len) {
    const char *s = (const char *)sdd_guest(ctx, gaddr, 1);
    if (!s || !ctx) return NULL;
    // sdd_guest accepts absolute addresses as well as arena-relative offsets.
    // Derive the range from its normalized result, not the original guest value.
    const size_t offset = (size_t)((uintptr_t)s - (uintptr_t)ctx->mem_base);
    const size_t avail = ctx->mem_size - offset;
    if (max_len > avail) max_len = avail;
    size_t n = strnlen(s, max_len);
    char *r = (char *)malloc(n + 1);
    if (!r) return NULL;
    memcpy(r, s, n);
    r[n] = '\0';
    return r;
}

static uint32_t sdd_read_sdk_version(const GuestContext *ctx) {
    if (!ctx) return 0;
    uint64_t pp = ctx->proc_param_addr;
    if (!pp && ctx->process_ctx) pp = ctx->process_ctx->proc_param_addr;
    const uint8_t *p = (const uint8_t *)sdd_guest(ctx, pp, 0x18);
    if (!p || *(const uint64_t *)p < 0x18) return 0;
    return *(const uint32_t *)(p + 0x10);
}

static void sdd_build_spec(const GuestContext *ctx, const OrbisSaveDataDialogParam *param, SddSpec *s) {
    memset(s, 0, sizeof(*s));
    s->mode = param->mode;
    s->type = param->dispType;
    s->first_save = -1;
    s->back_enabled = true;

    const uint32_t *opt = (const uint32_t *)sdd_guest(ctx, (uint64_t)(uintptr_t)param->optionParam, 4);
    if (opt) s->back_enabled = (*opt == 0);

    const SddItems *items = (const SddItems *)sdd_guest(ctx, (uint64_t)(uintptr_t)param->items, sizeof(SddItems));
    if (items) {
        uint32_t n = items->dirNameNum < SDD_MAX_ITEMS ? items->dirNameNum : SDD_MAX_ITEMS;
        const char *names = (const char *)sdd_guest(ctx, items->dirName, (size_t)n * SDD_DIRNAME_SIZE);
        if (!names) n = 0;
        const SddNewItem *nitem = (const SddNewItem *)sdd_guest(ctx, items->newItem, sizeof(SddNewItem));
        bool with_new = nitem && s->type == ORBIS_SAVE_DATA_DIALOG_TYPE_SAVE;
        s->entries = (SddEntry *)calloc((size_t)n + 1, sizeof(SddEntry));
        if (s->entries) {
            if (with_new) {
                SddEntry *e = &s->entries[s->entry_count++];
                e->is_new = true;
                char *title = sdd_guest_strdup(ctx, nitem->title, sizeof(e->param.title) - 1);
                if (title) {
                    snprintf(e->param.title, sizeof(e->param.title), "%s", title);
                    free(title);
                }
            }
            for (uint32_t i = 0; i < n; i++) {
                char dir[SDD_DIRNAME_SIZE] = {0};
                memcpy(dir, names + (size_t)i * SDD_DIRNAME_SIZE, SDD_DIRNAME_SIZE - 1);
                if (!dir[0]) continue;
                SddEntry *e = &s->entries[s->entry_count];
                if (!ps4_savedata_read_dir_info(items->userId, dir, &e->param, &e->bytes)) continue;
                snprintf(e->dir, sizeof(e->dir), "%s", dir);
                if (s->first_save < 0) s->first_save = s->entry_count;
                s->entry_count++;
            }
        }
        s->focus_pos = items->focusPos;
        int last = s->entry_count - 1;
        switch (items->focusPos) {
        case SDD_FOCUS_LISTTAIL: s->focus = last; break;
        case SDD_FOCUS_DATAHEAD: s->focus = s->first_save; break;
        case SDD_FOCUS_DATATAIL: s->focus = s->first_save >= 0 ? last : -1; break;
        case SDD_FOCUS_DATALATEST:
        case SDD_FOCUS_DATAOLDEST: {
            int best = -1;
            for (int i = 0; i < s->entry_count; i++) {
                if (s->entries[i].is_new) continue;
                int64_t t = s->entries[i].param.mtime;
                if (best < 0 || (items->focusPos == SDD_FOCUS_DATALATEST ? t > s->entries[best].param.mtime
                                                                         : t < s->entries[best].param.mtime)) {
                    best = i;
                }
            }
            s->focus = best;
            break;
        }
        case SDD_FOCUS_DIRNAME: {
            s->focus = -1;
            const char *fd = (const char *)sdd_guest(ctx, items->focusPosDirName, SDD_DIRNAME_SIZE);
            for (int i = 0; fd && i < s->entry_count; i++) {
                if (strncmp(s->entries[i].dir, fd, SDD_DIRNAME_SIZE - 1) == 0) {
                    s->focus = i;
                }
            }
            break;
        }
        default: s->focus = 0; break;
        }
        if (s->focus < 0 || s->focus >= s->entry_count) s->focus = 0;
    }

    const SddSystemMsg *sys =
        (const SddSystemMsg *)sdd_guest(ctx, (uint64_t)(uintptr_t)param->sysMsgParam, sizeof(SddSystemMsg));
    if (sys) {
        s->sys_type = sys->msgType;
        s->sys_value = sys->value;
    }
    const SddUserMsg *user =
        (const SddUserMsg *)sdd_guest(ctx, (uint64_t)(uintptr_t)param->userMsgParam, sizeof(SddUserMsg));
    if (user) {
        s->user_btn = user->buttonType;
        s->msg = sdd_guest_strdup(ctx, user->msg, 4096);
    }
    const uint32_t *err =
        (const uint32_t *)sdd_guest(ctx, (uint64_t)(uintptr_t)param->errorCodeParam, sizeof(uint32_t));
    if (err) s->error_code = *err;

    const SddProgressBar *bar =
        (const SddProgressBar *)sdd_guest(ctx, (uint64_t)(uintptr_t)param->progressBarParam, sizeof(SddProgressBar));
    if (bar && !s->msg) {
        s->msg = sdd_guest_strdup(ctx, bar->msg, 4096);
        s->bar_sys_type = bar->sysMsgType;
    }
}

static bool sdd_waits_for_close(const SddSpec *s) {
    switch (s->mode) {
    case ORBIS_SAVE_DATA_DIALOG_MODE_PROGRESS_BAR: return true;
    case ORBIS_SAVE_DATA_DIALOG_MODE_SYSTEM_MSG:   return s->sys_type == SDD_SYS_PROGRESS;
    case ORBIS_SAVE_DATA_DIALOG_MODE_USER_MSG:     return s->user_btn == SDD_BTN_NONE;
    default:                                       return false;
    }
}

static bool sdd_sys_returns_cancel(uint32_t t) {
    return t == SDD_SYS_NODATA || t == SDD_SYS_NOSPACE || t == SDD_SYS_FILE_CORRUPTED ||
           t == SDD_SYS_FINISHED || t == SDD_SYS_NOSPACE_CONTINUABLE;
}

static bool sdd_old_sdk(void) {
    return g_sdd_sdk_version != 0 && g_sdd_sdk_version < SDD_SDK_450;
}

static void sdd_finish_locked(OrbisCommonDialogResult r, int32_t button, int sel) {
    g_sdd_result.mode = g_sdd_spec.mode;
    g_sdd_result.result = r;
    g_sdd_result.buttonId = button;
    memset(g_sdd_sel_dir, 0, sizeof(g_sdd_sel_dir));
    g_sdd_sel_has_param = false;
    if (sel >= 0 && sel < g_sdd_spec.entry_count) {
        const SddEntry *e = &g_sdd_spec.entries[sel];
        snprintf(g_sdd_sel_dir, sizeof(g_sdd_sel_dir), "%s", e->dir);
        if (!e->is_new) {
            g_sdd_sel_param = e->param;
            g_sdd_sel_has_param = true;
        }
    }
    g_sdd_status = ORBIS_COMMON_DIALOG_STATUS_FINISHED;
    sdd_log("finished: mode=%d result=%d button=%d dir='%s'",
            (int)g_sdd_result.mode, (int)r, (int)button, g_sdd_sel_dir);
}

static void sdd_answer_locked(bool affirmative, bool cancel) {
    const SddSpec *s = &g_sdd_spec;
    int sel = s->first_save >= 0 ? s->first_save : -1;
    if (cancel) {
        sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_USER_CANCELED, SDD_BUTTON_INVALID, sel);
        return;
    }
    bool old = sdd_old_sdk();
    switch (s->mode) {
    case ORBIS_SAVE_DATA_DIALOG_MODE_SYSTEM_MSG:
        if (affirmative) {
            if (sdd_sys_returns_cancel(s->sys_type) && old) {
                sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_USER_CANCELED, SDD_BUTTON_INVALID, sel);
            } else {
                sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_OK, SDD_BUTTON_YES, sel);
            }
        } else if (old) {
            sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_USER_CANCELED, SDD_BUTTON_INVALID, sel);
        } else {
            sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_OK, SDD_BUTTON_NO, sel);
        }
        break;
    case ORBIS_SAVE_DATA_DIALOG_MODE_USER_MSG:
        if (s->user_btn == SDD_BTN_YESNO) {
            if (affirmative) sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_OK, SDD_BUTTON_YES, sel);
            else if (old) sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_USER_CANCELED, SDD_BUTTON_INVALID, sel);
            else sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_OK, SDD_BUTTON_NO, sel);
        } else if (s->user_btn == SDD_BTN_OK && old) {
            sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_USER_CANCELED, SDD_BUTTON_INVALID, sel);
        } else {
            sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_OK, SDD_BUTTON_OK, sel);
        }
        break;
    case ORBIS_SAVE_DATA_DIALOG_MODE_ERROR_CODE:
        if (old) sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_USER_CANCELED, SDD_BUTTON_INVALID, sel);
        else sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_OK, SDD_BUTTON_OK, sel);
        break;
    default:
        sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_OK, SDD_BUTTON_OK, sel);
        break;
    }
}

static void sdd_pick_choice(uint32_t index, char *out, size_t out_size) {
    out[0] = '\0';
    const char *seq = getenv("PS4_SAVEDATA_DIALOG_PICK");
    if (!seq) return;
    const char *item = seq;
    for (uint32_t i = 0; i < index; i++) {
        const char *comma = strchr(item, ',');
        if (!comma) break;
        item = comma + 1;
    }
    size_t n = strcspn(item, ",");
    if (n >= out_size) n = out_size - 1;
    memcpy(out, item, n);
    out[n] = '\0';
}

static int sdd_auto_pick(const SddSpec *s) {
    char choice[SDD_DIRNAME_SIZE + 8];
    sdd_pick_choice(g_sdd_lists_answered++, choice, sizeof(choice));
    if (s->entry_count == 0) return -1;
    const char *pick = choice;
    if (!*pick) {
        if (s->type == ORBIS_SAVE_DATA_DIALOG_TYPE_DELETE) return -1;
        if (s->type == ORBIS_SAVE_DATA_DIALOG_TYPE_SAVE && s->entries[0].is_new) return 0;
        if (s->type == ORBIS_SAVE_DATA_DIALOG_TYPE_LOAD && !s->entries[s->focus].is_new) return s->focus;
        return s->first_save >= 0 ? s->first_save : 0;
    }
    if (strcmp(pick, "new") == 0) {
        return s->entries[0].is_new ? 0 : s->first_save;
    }
    if (strcmp(pick, "latest") == 0) {
        int best = -1;
        for (int i = 0; i < s->entry_count; i++) {
            if (!s->entries[i].is_new &&
                (best < 0 || s->entries[i].param.mtime > s->entries[best].param.mtime)) {
                best = i;
            }
        }
        return best >= 0 ? best : 0;
    }
    if (strcmp(pick, "first") != 0) {
        for (int i = 0; i < s->entry_count; i++) {
            if (strcmp(s->entries[i].dir, pick) == 0) return i;
        }
    }
    return s->first_save >= 0 ? s->first_save : 0;
}

// The interactive SDL app owns LIST dialogs. CLI tests retain their scripted choices.
// All selection and generation checks use the same lock as Open/Close/Terminate.
static bool g_sdd_interactive;

void ps4_android_enable_save_picker(void) {
    pthread_mutex_lock(&g_sdd_mutex);
    g_sdd_interactive = true;
    pthread_mutex_unlock(&g_sdd_mutex);
}

static bool sdd_is_picker_locked(void) {
    return g_sdd_interactive && g_sdd_status == ORBIS_COMMON_DIALOG_STATUS_RUNNING &&
           g_sdd_spec.mode == ORBIS_SAVE_DATA_DIALOG_MODE_LIST &&
           (g_sdd_spec.type == ORBIS_SAVE_DATA_DIALOG_TYPE_SAVE ||
            g_sdd_spec.type == ORBIS_SAVE_DATA_DIALOG_TYPE_LOAD);
}

static bool sdd_choose_locked(uint64_t generation, int index, bool confirmed) {
    if (!sdd_is_picker_locked() || generation != g_sdd_generation) return false;
    if (index == -1) {
        sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_USER_CANCELED, SDD_BUTTON_INVALID, -1);
        return true;
    }
    if (index < 0 || index >= g_sdd_spec.entry_count) return false;
    const bool is_new = g_sdd_spec.entries[index].is_new;
    if (g_sdd_spec.type == ORBIS_SAVE_DATA_DIALOG_TYPE_SAVE && !is_new && !confirmed) return false;
    if (g_sdd_spec.type == ORBIS_SAVE_DATA_DIALOG_TYPE_LOAD && is_new) return false;
    sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_OK, SDD_BUTTON_INVALID, index);
    return true;
}

#ifdef __ANDROID__
JNIEXPORT jlong JNICALL Java_dev_wie_ps4recomp_SavePicker_pending(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    pthread_mutex_lock(&g_sdd_mutex);
    jlong generation = sdd_is_picker_locked() ? (jlong)g_sdd_generation : 0;
    pthread_mutex_unlock(&g_sdd_mutex);
    return generation;
}

// Pass bounded UTF-8 bytes to Java. Game metadata is not JNI modified UTF-8.
static bool sdd_put(JNIEnv *env, jobjectArray array, int index, const char *data, size_t size) {
    jbyteArray bytes = (*env)->NewByteArray(env, (jsize)size);
    if (!bytes) return false;
    (*env)->SetByteArrayRegion(env, bytes, 0, (jsize)size, (const jbyte *)data);
    if (!(*env)->ExceptionCheck(env)) (*env)->SetObjectArrayElement(env, array, index, bytes);
    (*env)->DeleteLocalRef(env, bytes);
    return !(*env)->ExceptionCheck(env);
}

JNIEXPORT jobjectArray JNICALL Java_dev_wie_ps4recomp_SavePicker_snapshot(
    JNIEnv *env, jclass cls, jlong generation) {
    (void)cls;
    jclass bytes = (*env)->FindClass(env, "[B");
    if (!bytes) return NULL;
    jobjectArray rows = NULL;
    pthread_mutex_lock(&g_sdd_mutex);
    if (sdd_is_picker_locked() && (uint64_t)generation == g_sdd_generation) {
        const SddSpec *s = &g_sdd_spec;
        // Header = type, focus (0..255). Each item keeps its original result index.
        const char header[] = {(char)s->type, (char)s->focus};
        rows = (*env)->NewObjectArray(env, 1 + s->entry_count * 3, bytes, NULL);
        if (rows && sdd_put(env, rows, 0, header, sizeof(header))) {
            for (int i = 0; i < s->entry_count; ++i) {
                const SddEntry *entry = &s->entries[i];
                if (entry->is_new) continue; // null timestamp distinguishes new from time zero
                const Ps4SaveDataParam *p = &entry->param;
                char time[32];
                snprintf(time, sizeof(time), "%lld", (long long)p->mtime);
                const char *title = p->subTitle[0] ? p->subTitle : p->title;
                int j = 1 + 3 * i;
                if (!sdd_put(env, rows, j, time, strlen(time)) ||
                    !sdd_put(env, rows, j + 1, title, strnlen(title, sizeof(p->title))) ||
                    !sdd_put(env, rows, j + 2, p->detail, strnlen(p->detail, sizeof(p->detail)))) break;
            }
        }
    }
    pthread_mutex_unlock(&g_sdd_mutex);
    return rows;
}

JNIEXPORT jboolean JNICALL Java_dev_wie_ps4recomp_SavePicker_choose(
    JNIEnv *env, jclass cls, jlong generation, jint index, jboolean confirmed) {
    (void)env; (void)cls;
    pthread_mutex_lock(&g_sdd_mutex);
    bool accepted = sdd_choose_locked((uint64_t)generation, index, confirmed);
    pthread_mutex_unlock(&g_sdd_mutex);
    return accepted ? JNI_TRUE : JNI_FALSE;
}
#endif

static bool sdd_close_locked(void) {
    if (g_sdd_status != ORBIS_COMMON_DIALOG_STATUS_RUNNING) return false;
    if (sdd_is_picker_locked()) {
        sdd_choose_locked(g_sdd_generation, -1, false);
        g_sdd_generation++;
        return true;
    }
    g_sdd_generation++;
    int sel = g_sdd_spec.mode != ORBIS_SAVE_DATA_DIALOG_MODE_LIST && g_sdd_spec.first_save >= 0
                  ? g_sdd_spec.first_save : -1;
    sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_OK, SDD_BUTTON_INVALID, sel);
    return true;
}

int32_t sceSaveDataDialogInitialize(void) {
    if (!ps4_common_dialog_system_initialized()) {
        sdd_log("Initialize -> NOT_SYSTEM_INITIALIZED");
        return ORBIS_COMMON_DIALOG_ERROR_NOT_SYSTEM_INITIALIZED;
    }
    pthread_mutex_lock(&g_sdd_mutex);
    int32_t rc = 0;
    if (g_sdd_status != ORBIS_COMMON_DIALOG_STATUS_NONE) {
        rc = ORBIS_COMMON_DIALOG_ERROR_ALREADY_INITIALIZED;
    } else if (!ps4_common_dialog_acquire()) {
        rc = ORBIS_COMMON_DIALOG_ERROR_BUSY;
    } else {
        g_sdd_status = ORBIS_COMMON_DIALOG_STATUS_INITIALIZED;
        memset(&g_sdd_result, 0, sizeof(g_sdd_result));
        memset(&g_sdd_param, 0, sizeof(g_sdd_param));
    }
    pthread_mutex_unlock(&g_sdd_mutex);
    sdd_log("Initialize -> 0x%x", (unsigned)rc);
    return rc;
}

static int32_t sdd_open(const GuestContext *ctx, const OrbisSaveDataDialogParam *param) {
    pthread_mutex_lock(&g_sdd_mutex);
    const bool openable = g_sdd_status == ORBIS_COMMON_DIALOG_STATUS_INITIALIZED ||
                          g_sdd_status == ORBIS_COMMON_DIALOG_STATUS_FINISHED;
    pthread_mutex_unlock(&g_sdd_mutex);
    if (!openable) {
        sdd_log("Open -> INVALID_STATE (status=%d)", (int)g_sdd_status);
        return ORBIS_COMMON_DIALOG_ERROR_INVALID_STATE;
    }
    if (!param) {
        sdd_log("Open -> ARG_NULL");
        return ORBIS_COMMON_DIALOG_ERROR_ARG_NULL;
    }
    if (param->mode < ORBIS_SAVE_DATA_DIALOG_MODE_LIST ||
        param->mode > ORBIS_SAVE_DATA_DIALOG_MODE_PROGRESS_BAR) {
        sdd_log("Open -> PARAM_INVALID (mode=%d)", (int)param->mode);
        return ORBIS_COMMON_DIALOG_ERROR_PARAM_INVALID;
    }

    SddSpec spec;
    sdd_build_spec(ctx, param, &spec);

    pthread_mutex_lock(&g_sdd_mutex);
    if (g_sdd_status != ORBIS_COMMON_DIALOG_STATUS_INITIALIZED &&
        g_sdd_status != ORBIS_COMMON_DIALOG_STATUS_FINISHED) {
        pthread_mutex_unlock(&g_sdd_mutex);
        sdd_spec_free(&spec);
        return ORBIS_COMMON_DIALOG_ERROR_INVALID_STATE;
    }
    if (!g_sdd_sdk_version) g_sdd_sdk_version = sdd_read_sdk_version(ctx);
    sdd_spec_free(&g_sdd_spec);
    g_sdd_spec = spec;
    g_sdd_param = *param;
    memset(&g_sdd_result, 0, sizeof(g_sdd_result));
    g_sdd_result.mode = param->mode;
    memset(g_sdd_sel_dir, 0, sizeof(g_sdd_sel_dir));
    g_sdd_sel_has_param = false;
    g_sdd_status = ORBIS_COMMON_DIALOG_STATUS_RUNNING;
    g_sdd_generation++;
    bool until_close = sdd_waits_for_close(&spec);

    sdd_log("Open: mode=%d dispType=%d entries=%d focus=%d(pos %u) sys=%u user_btn=%u err=0x%x sdk=0x%x %s",
            (int)param->mode, (int)param->dispType, spec.entry_count, spec.focus, spec.focus_pos,
            spec.sys_type, spec.user_btn, spec.error_code, g_sdd_sdk_version,
            until_close ? "(until close)" : sdd_is_picker_locked() ? "(picker)" : "(auto)");
    if (spec.msg) {
        sdd_log("  msg: %.200s", spec.msg);
    }
    for (int i = 0; i < spec.entry_count && i < 8; i++) {
        sdd_log("  [%d] %s '%s'", i, spec.entries[i].is_new ? "new" : "dir", spec.entries[i].dir);
    }
    pthread_mutex_unlock(&g_sdd_mutex);
    return 0;
}

int32_t sceSaveDataDialogOpen(const OrbisSaveDataDialogParam *param) {
    return sdd_open(NULL, param);
}

OrbisCommonDialogStatus sceSaveDataDialogGetStatus(void) {
    pthread_mutex_lock(&g_sdd_mutex);
    OrbisCommonDialogStatus st = g_sdd_status;
    pthread_mutex_unlock(&g_sdd_mutex);
    return st;
}

OrbisCommonDialogStatus sceSaveDataDialogUpdateStatus(void) {
    pthread_mutex_lock(&g_sdd_mutex);
    if (g_sdd_status == ORBIS_COMMON_DIALOG_STATUS_RUNNING && !sdd_is_picker_locked() &&
        !sdd_waits_for_close(&g_sdd_spec)) {
        if (g_sdd_spec.mode == ORBIS_SAVE_DATA_DIALOG_MODE_LIST) {
            int sel = sdd_auto_pick(&g_sdd_spec);
            if (sel >= 0) {
                sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_OK, SDD_BUTTON_INVALID, sel);
            } else {
                sdd_finish_locked(ORBIS_COMMON_DIALOG_RESULT_USER_CANCELED, SDD_BUTTON_INVALID, -1);
            }
        } else {
            sdd_answer_locked(true, false);
        }
    }
    OrbisCommonDialogStatus st = g_sdd_status;
    pthread_mutex_unlock(&g_sdd_mutex);
    return st;
}

static int32_t sdd_get_result(const GuestContext *ctx, OrbisSaveDataDialogResult *result) {
    pthread_mutex_lock(&g_sdd_mutex);
    if (g_sdd_status != ORBIS_COMMON_DIALOG_STATUS_FINISHED) {
        pthread_mutex_unlock(&g_sdd_mutex);
        return ORBIS_COMMON_DIALOG_ERROR_NOT_FINISHED;
    }
    if (!result) {
        pthread_mutex_unlock(&g_sdd_mutex);
        return ORBIS_COMMON_DIALOG_ERROR_ARG_NULL;
    }
    // Preserve caller-owned guest dirName/param pointers; write into their buffers instead.
    result->mode = g_sdd_result.mode;
    result->result = g_sdd_result.result;
    result->buttonId = g_sdd_result.buttonId;
    result->userData = g_sdd_param.userData;
    if (ctx) {
        char *dir = (char *)sdd_guest(ctx, (uint64_t)(uintptr_t)result->dirName, SDD_DIRNAME_SIZE);
        if (dir && (g_sdd_result.mode == ORBIS_SAVE_DATA_DIALOG_MODE_LIST || g_sdd_sel_dir[0])) {
            memcpy(dir, g_sdd_sel_dir, SDD_DIRNAME_SIZE);
        }
        Ps4SaveDataParam *p =
            (Ps4SaveDataParam *)sdd_guest(ctx, (uint64_t)(uintptr_t)result->param, sizeof(Ps4SaveDataParam));
        if (p && g_sdd_sel_has_param) {
            *p = g_sdd_sel_param;
        }
    }
    sdd_log("GetResult -> mode=%d res=%d btn=%d dir='%s' has_param=%d",
            (int)result->mode, (int)result->result, (int)result->buttonId,
            g_sdd_sel_dir, g_sdd_sel_has_param ? 1 : 0);
    pthread_mutex_unlock(&g_sdd_mutex);
    return 0;
}

int32_t sceSaveDataDialogGetResult(OrbisSaveDataDialogResult *result) {
    return sdd_get_result(NULL, result);
}

int32_t sceSaveDataDialogTerminate(void) {
    pthread_mutex_lock(&g_sdd_mutex);
    sdd_close_locked();
    int32_t rc = 0;
    if (g_sdd_status == ORBIS_COMMON_DIALOG_STATUS_NONE) {
        rc = ORBIS_COMMON_DIALOG_ERROR_NOT_INITIALIZED;
    } else {
        g_sdd_status = ORBIS_COMMON_DIALOG_STATUS_NONE;
        g_sdd_generation++;
        memset(&g_sdd_result, 0, sizeof(g_sdd_result));
        memset(&g_sdd_param, 0, sizeof(g_sdd_param));
        sdd_spec_free(&g_sdd_spec);
    }
    pthread_mutex_unlock(&g_sdd_mutex);
    if (rc == 0) ps4_common_dialog_release();
    sdd_log("Terminate -> 0x%x", (unsigned)rc);
    return rc;
}

int32_t sceSaveDataDialogClose(const void *param) {
    (void)param;
    pthread_mutex_lock(&g_sdd_mutex);
    const bool was_running = sdd_close_locked();
    pthread_mutex_unlock(&g_sdd_mutex);
    if (!was_running) return ORBIS_COMMON_DIALOG_ERROR_NOT_RUNNING;
    sdd_log("Close -> FINISHED");
    return 0;
}

int32_t sceSaveDataDialogIsReadyToDisplay(void) { return 1; }

static int32_t sdd_lock_progress_bar(uint32_t target) {
    pthread_mutex_lock(&g_sdd_mutex);
    int32_t rc = 0;
    if (g_sdd_status != ORBIS_COMMON_DIALOG_STATUS_RUNNING) {
        rc = ORBIS_COMMON_DIALOG_ERROR_NOT_RUNNING;
    } else if (g_sdd_spec.mode != ORBIS_SAVE_DATA_DIALOG_MODE_PROGRESS_BAR) {
        rc = ORBIS_COMMON_DIALOG_ERROR_NOT_SUPPORTED;
    } else if (target != SDD_PROGRESS_BAR_TARGET_DEFAULT) {
        rc = ORBIS_COMMON_DIALOG_ERROR_PARAM_INVALID;
    }
    if (rc != 0) pthread_mutex_unlock(&g_sdd_mutex);
    return rc;
}

int32_t sceSaveDataDialogProgressBarInc(uint32_t target, uint32_t delta) {
    int32_t rc = sdd_lock_progress_bar(target);
    if (rc != 0) return rc;
    g_sdd_spec.progress += delta;
    pthread_mutex_unlock(&g_sdd_mutex);
    return 0;
}

int32_t sceSaveDataDialogProgressBarSetValue(uint32_t target, uint32_t rate) {
    int32_t rc = sdd_lock_progress_bar(target);
    if (rc != 0) return rc;
    g_sdd_spec.progress = rate;
    pthread_mutex_unlock(&g_sdd_mutex);
    return 0;
}

uint32_t ps4_savedata_dialog_progress(void) {
    pthread_mutex_lock(&g_sdd_mutex);
    const uint32_t v = g_sdd_spec.progress;
    pthread_mutex_unlock(&g_sdd_mutex);
    return v;
}

// Guest shims
void shim_sceSaveDataDialogInitialize(GuestContext *ctx) {
    ctx->rax = (uint64_t)(int64_t)sceSaveDataDialogInitialize();
    SHIM_RETURN();
}
void shim_sceSaveDataDialogOpen(GuestContext *ctx) {
    const OrbisSaveDataDialogParam *p =
        (const OrbisSaveDataDialogParam *)sdd_guest(ctx, ctx->rdi, sizeof(OrbisSaveDataDialogParam));
    ctx->rax = (uint64_t)(int64_t)sdd_open(ctx, p);
    SHIM_RETURN();
}
void shim_sceSaveDataDialogUpdateStatus(GuestContext *ctx) {
    ctx->rax = (uint64_t)(int64_t)sceSaveDataDialogUpdateStatus();
    SHIM_RETURN();
}
void shim_sceSaveDataDialogGetStatus(GuestContext *ctx) {
    ctx->rax = (uint64_t)(int64_t)sceSaveDataDialogGetStatus();
    SHIM_RETURN();
}
void shim_sceSaveDataDialogGetResult(GuestContext *ctx) {
    OrbisSaveDataDialogResult *r =
        (OrbisSaveDataDialogResult *)sdd_guest(ctx, ctx->rdi, sizeof(OrbisSaveDataDialogResult));
    ctx->rax = (uint64_t)(int64_t)sdd_get_result(ctx, r);
    SHIM_RETURN();
}
void shim_sceSaveDataDialogTerminate(GuestContext *ctx) {
    ctx->rax = (uint64_t)(int64_t)sceSaveDataDialogTerminate();
    SHIM_RETURN();
}
void shim_sceSaveDataDialogClose(GuestContext *ctx) {
    ctx->rax = (uint64_t)(int64_t)sceSaveDataDialogClose(sdd_guest(ctx, ctx->rdi, 1));
    SHIM_RETURN();
}
void shim_sceSaveDataDialogIsReadyToDisplay(GuestContext *ctx) {
    ctx->rax = (uint64_t)(int64_t)sceSaveDataDialogIsReadyToDisplay();
    SHIM_RETURN();
}
void shim_sceSaveDataDialogProgressBarSetValue(GuestContext *ctx) {
    ctx->rax = (uint64_t)(int64_t)sceSaveDataDialogProgressBarSetValue((uint32_t)ctx->rdi, (uint32_t)ctx->rsi);
    SHIM_RETURN();
}
void shim_sceSaveDataDialogProgressBarInc(GuestContext *ctx) {
    ctx->rax = (uint64_t)(int64_t)sceSaveDataDialogProgressBarInc((uint32_t)ctx->rdi, (uint32_t)ctx->rsi);
    SHIM_RETURN();
}

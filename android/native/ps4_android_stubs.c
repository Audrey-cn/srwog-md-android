// Minimal Android M0 stubs for desktop backends excluded from the build.
#include <stdbool.h>
#include <stdint.h>
#include "recomp_context.h"
#include "ps4_ime_ui.h"
#include "ps4_game_custom_data_dialog.h"
#include "ps4_np_commerce.h"
#include "ps4_np_profile_dialog.h"
#include "ps4_msg_dialog.h"
#include "ps4_error_dialog.h"
#include "ps4_invitation_dialog.h"
#include "ps4_ime_dialog_ui.h"

// libSceSystemService/ps4_settings.m provides this on macOS; M0 uses the system default.
int ps4_host_choose_language(void) {
    return 0;
}

// libSceMusicPlayerService is excluded for M0; no BGM is playing.
bool ps4_music_player_is_bgm_playing(void) {
    return false;
}

// AppKit IME UI is not built for M0; report unavailable.
bool ps4_ime_ui_show(const ImeView *view) {
    (void)view;
    return false;
}
void ps4_ime_ui_set_text(uint32_t serial, const uint16_t *text, uint32_t len, uint32_t caret) {
    (void)serial; (void)text; (void)len; (void)caret;
}
void ps4_ime_ui_set_caret(uint32_t serial, uint32_t caret) {
    (void)serial; (void)caret;
}
void ps4_ime_ui_dismiss(void) {
}

// AppKit game-custom-data dialog UI is not built for M0.
bool ps4_gcdd_ui_show(const GcddView *view) {
    (void)view;
    return false;
}
void ps4_gcdd_ui_dismiss(void) {
}

// PS Store / profile dialogs are AppKit-only; M0 reports them unavailable.
bool ps4_np_commerce_ui_show(const NpCommerceView *view) {
    (void)view;
    return false;
}
void ps4_np_commerce_ui_dismiss(void) {
}
void ps4_np_commerce_ui_icon(bool shown, int32_t pos, int32_t layout) {
    (void)shown; (void)pos; (void)layout;
}
bool ps4_np_profile_dialog_ui_show(const NpProfileDialogView *view) {
    (void)view;
    return false;
}
void ps4_np_profile_dialog_ui_dismiss(void) {
}

// System message dialog is AppKit-only for M0; report it unavailable.
bool ps4_msg_dialog_ui_show(const MsgDialogView *view) {
    (void)view;
    return false;
}
void ps4_msg_dialog_ui_dismiss(void) {
}
void ps4_msg_dialog_ui_progress(uint32_t serial, const char *msg, uint32_t value) {
    (void)serial; (void)msg; (void)value;
}

// System error / invitation / IME dialogs are AppKit-only for M0.
bool ps4_error_dialog_ui_show(uint32_t serial, const char *message) {
    (void)serial; (void)message;
    return false;
}
void ps4_error_dialog_ui_dismiss(void) {
}
bool ps4_invitation_dialog_ui_show(const InvitationDialogView *view) {
    (void)view;
    return false;
}
void ps4_invitation_dialog_ui_dismiss(void) {
}
bool ps4_ime_dialog_ui_show(const ImeDialogView *view) {
    (void)view;
    return false;
}
void ps4_ime_dialog_ui_set_text(uint32_t serial, const uint16_t *text, uint32_t len, uint32_t caret) {
    (void)serial; (void)text; (void)len; (void)caret;
}
void ps4_ime_dialog_ui_dismiss(void) {
}

// libSceVideoRecording is excluded for M0; the game only sets recording info once at boot.
void shim_sceVideoRecordingSetInfo(GuestContext *ctx) {
    ctx->rax = 0;
    SHIM_RETURN();
}

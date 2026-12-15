/*
 * M0 null media backend for libSceAvPlayer on Android.
 *
 * FFmpeg is not part of the Android M0 build (the desktop AvPlayer is FFmpeg-based and links
 * libavcodec). Every shim here reports "no stream" instead of writing into guest structs, so a
 * title that probes video sees zero streams and continues. M1 links a static FFmpeg for
 * arm64-v8a and drops this file (CMake option PS4RECOMP_ENABLE_FFMPEG).
 */
#include "recomp_runtime.h"

#define AV_RET(v) do { ctx->rax = (uint64_t)(int64_t)(uint32_t)(v); SHIM_RETURN(); } while (0)
#define AV_OK AV_RET(0)
#define AV_FAIL AV_RET(0x806A0002u) /* ORBIS_AVPLAYER_ERROR_OPERATION_FAILED */

void shim_sceAvPlayerInit(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerInitEx(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerPostInit(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerAddSource(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerAddSourceEx(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerStreamCount(GuestContext *ctx) { AV_RET(0); }
void shim_sceAvPlayerGetStreamInfo(GuestContext *ctx) { AV_FAIL; }
void shim_sceAvPlayerEnableStream(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerDisableStream(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerChangeStream(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerStart(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerStop(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerPause(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerResume(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerSetLooping(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerCurrentTime(GuestContext *ctx) { AV_RET(0); }
void shim_sceAvPlayerIsActive(GuestContext *ctx) { AV_RET(0); }
void shim_sceAvPlayerGetAudioData(GuestContext *ctx) { AV_FAIL; }
void shim_sceAvPlayerGetVideoData(GuestContext *ctx) { AV_FAIL; }
void shim_sceAvPlayerGetVideoDataEx(GuestContext *ctx) { AV_FAIL; }
void shim_sceAvPlayerClose(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerSetAvSyncMode(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerSetLogCallback(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerJumpToTime(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerSetTrickSpeed(GuestContext *ctx) { AV_OK; }
void shim_sceAvPlayerPrintf(GuestContext *ctx) { AV_RET(0); }
void shim_sceAvPlayerVprintf(GuestContext *ctx) { AV_RET(0); }

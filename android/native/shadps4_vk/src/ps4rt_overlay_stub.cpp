// Android no-op replacement for shim/ps4rt_overlay.cpp.
//
// The real overlay is a Dear ImGui PC HUD/settings menu (shim/ps4rt_overlay.h:1-4);
// it is deliberately NOT ported to Android for M1 (总工程师 裁剪红线: no PC HUD).
// Every declared entry point is stubbed so presenter/ps4rtgpu link cleanly:
//   Visible()          -> false  (nothing is drawn; game frame only)
//   CapturesInput()    -> false  (game keeps its input; M1a input path unchanged)
//   HandleEvent()      -> false  (no event consumed)
//   PollChoice()       -> -2     (cancelled) so a save-list prompt cannot hang
//   everything else    -> no-op
// TODO(evidence): M1d+ — if an in-game settings menu is wanted on Android, port the
// menu as a native touch UI instead of ImGui (needs product decision).

#include <string>
#include <vector>

#include "ps4rt_overlay.h"
#include "video_core/renderer_vulkan/vk_common.h"

namespace Ps4RtOverlay {

void Init(const Vulkan::Instance& instance, vk::Format format, u32 image_count) {
    (void)instance;
    (void)format;
    (void)image_count;
}

bool HandleEvent(const SDL_Event& event) {
    (void)event;
    return false;
}

void UpdateTextInput(SDL_Window* window) {
    (void)window;
}

void UpdateCursor(SDL_Window* window) {
    (void)window;
}

void SetLoading(bool active, u32 done, u32 total) {
    (void)active;
    (void)done;
    (void)total;
}

void SetBackgroundLoading(u32 done, u32 total) {
    (void)done;
    (void)total;
}

bool Visible() {
    return false;
}

void ShowNotice(const std::string& text, int milliseconds) {
    (void)text;
    (void)milliseconds;
}

void RequestScreenshot(const std::string& custom_path) {
    (void)custom_path;
}

bool TakePendingScreenshotPath(std::string& out_path) {
    (void)out_path;
    return false;
}

void Render(vk::CommandBuffer cmdbuf, vk::ImageView view, vk::Extent2D extent, bool title_screen,
            unsigned reconstruction_state) {
    (void)cmdbuf;
    (void)view;
    (void)extent;
    (void)title_screen;
    (void)reconstruction_state;
}

bool CapturesInput() {
    return false;
}

void SetTextEntry(bool active, const std::string& prompt, const std::string& text) {
    (void)active;
    (void)prompt;
    (void)text;
}

void BeginChoice(const std::string& title, const std::vector<std::string>& items,
                 std::vector<Ps4RtPng::Image> pictures, int focus) {
    (void)title;
    (void)items;
    (void)pictures;
    (void)focus;
}

int PollChoice() {
    return -2; // cancelled — matches the header's contract for "closed without choosing"
}

} // namespace Ps4RtOverlay

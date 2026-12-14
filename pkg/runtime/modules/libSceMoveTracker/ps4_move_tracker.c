// SPDX-License-Identifier: GPL-2.0-or-later

// libSceMoveTracker. Tracking (camera calibration, per-controller state) needs a PlayStation
// Camera and Move controllers, which a desktop host does not have. shadPS4 binds these imports
// to its generic stub, and SRWOGMDRecomp maps every unresolved import of that library to a
// no-op (src/runtime_services.c); the game runs without tracker data.

#include "ps4_hle_stub.h"

PS4_HLE_STUB(sceMoveTrackerControllersUpdate)
PS4_HLE_STUB(sceMoveTrackerTerm)
PS4_HLE_STUB(sceMoveTrackerCameraUpdate)
PS4_HLE_STUB(sceMoveTrackerInit)
PS4_HLE_STUB(sceMoveTrackerCalibrateReset)
PS4_HLE_STUB(sceMoveTrackerGetState)
PS4_HLE_STUB(sceMoveTrackerGetWorkingMemorySize)

// SPDX-License-Identifier: GPL-2.0-or-later

// libScePadTracker. Tracking a DualShock 4 through a camera (calibration, per-pad state) needs
// hardware a desktop host does not have. shadPS4 binds these imports to its generic stub, and
// SRWOGMDRecomp maps every unresolved import of that library to a no-op
// (src/runtime_services.c); the game runs without tracker data.

#include "ps4_hle_stub.h"

PS4_HLE_STUB(scePadTrackerGetWorkingMemorySize)
PS4_HLE_STUB(scePadTrackerTerm)
PS4_HLE_STUB(scePadTrackerCalibrate)
PS4_HLE_STUB(scePadTrackerInit)
PS4_HLE_STUB(scePadTrackerReadState)
PS4_HLE_STUB(scePadTrackerUpdate)

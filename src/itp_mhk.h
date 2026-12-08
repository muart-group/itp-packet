#pragma once

#include <cmath>

namespace itp_packet {

/// A struct that represents the connected MHK's state for management and synchronization purposes.
struct MHKState {
  float cool_setpoint = NAN;
  float heat_setpoint = NAN;
};

float mhk_temp_from_actual(float actual_c);
float mhk_temp_to_actual(float mhk_c);

/// Decides which target temperature goes to the equipment when an MHK in enhanced mode sends a settings request.
///
/// The MHK only learns of a setpoint changed elsewhere from a state download, and takes some time to adopt it. Until
/// it does, its settings requests still carry the setpoint it last uploaded, which would undo the change. A request
/// that only repeats that superseded setpoint gets the adapter's setpoint instead; anything else is passed through.
/// All temperatures are actual degrees C. `mhk` holds what the MHK last uploaded.
float mhk_resolve_target_temp(float requested, const MHKState &mhk, float adapter_heat, float adapter_cool);

}  // namespace itp_packet

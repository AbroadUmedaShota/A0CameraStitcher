// Input of the source checks of the product camera path (tests/wpd_camera_agent_source_tests.cmake). This file is never compiled or linked:
// the build preprocesses it with the definitions and include paths of the Agent target, and the check reads what comes out. It includes
// the headers in the order that a host of the product camera uses (the core and the product camera go inside the anonymous namespace,
// after the headers they need), so the check sees the product camera and everything it pulls in, whether or not the Agent's main file
// includes it yet. It does not include phase0.hpp or wpd_transport.hpp: the Agent does not read them.
#include "a0/phase0/experimental/d810_level_average.hpp"
#include "a0/phase0/experimental/d810_live_frame.hpp"
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include "a0/phase0/experimental/preview_shutdown.hpp"
#include "a0/phase0/experimental/preview_lifecycle.hpp"
#include "a0/phase0/hardware_process_lease.hpp"
#include "a0/phase0/experimental/wpd_product_live_gate.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
// The focus press: the folder of the build (off: an empty header; on: the focus turn and the session's focus entrance).
#include "a0/phase0/agent_live_focus/wpd_agent_live_focus_scope.hpp"
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace a0::phase0;
using namespace a0::phase0::experimental;
using Microsoft::WRL::ComPtr;
namespace {
#include "a0/phase0/experimental/wpd_live_camera_core.hpp"
// The product camera of the build: wpd_product_live_camera.hpp, or the same camera with its focus turn.
#include "a0/phase0/agent_live_focus/wpd_agent_live_focus_camera.hpp"
}

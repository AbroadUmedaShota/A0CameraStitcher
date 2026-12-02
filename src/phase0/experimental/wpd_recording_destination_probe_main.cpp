// Development-only recording destination diagnostic. The command line opens
// the confirmation window. Only the confirmed window can start the diagnostic.
#include "a0/phase0/experimental/d810_level_average.hpp"
#include "a0/phase0/experimental/d810_live_frame.hpp"
#include "a0/phase0/experimental/preview_lifecycle.hpp"
#include "a0/phase0/experimental/preview_shutdown.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include "a0/phase0/experimental/wpd_recording_destination_camera_access.hpp"
#include "a0/phase0/experimental/wpd_recording_destination_probe_port.hpp"
#include "a0/phase0/hardware_process_lease.hpp"
#include "a0/phase0/wpd_identity.hpp"

#include <windows.h>
#include <objbase.h>
#include <wincodec.h>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace a0::phase0;
using namespace a0::phase0::experimental;
using Microsoft::WRL::ComPtr;

void Log(const std::string& line) {
    std::fprintf(stderr, "%s\n", line.c_str());
    std::fflush(stderr);
}

#include "a0/phase0/experimental/wpd_live_camera_core.hpp"

class ComScope final {
public:
    ComScope() {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
            throw std::runtime_error("COM initialization failed");
    }
    ~ComScope() { CoUninitialize(); }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
};

std::array<std::wstring, 2> DiscoverProbeCameras(const std::filesystem::path& map_path) {
    auto cameras = DiscoverRegistered(map_path);
    if (cameras.size() != 2 || cameras[0].alias != "CAM-A" || cameras[1].alias != "CAM-B")
        throw std::runtime_error("exactly two registered cameras in left-right order required");
    return {std::move(cameras[0].id), std::move(cameras[1].id)};
}

#include "wpd_recording_destination_probe_ui.hpp"

} // namespace

int main(int argc, char** argv) {
    if (argc != 2 || std::string_view(argv[1]) != "--recording-destination-probe-ui") {
        Log("recording_destination_probe=1 requires --recording-destination-probe-ui");
        return 2;
    }
    return RunRecordingDestinationProbeUi();
}

// Writes evidence with the public API of the Phase 0 evidence writer in a set of fixed situations and prints what was written: every
// file with its relative path, size and SHA-256, and every line of events.jsonl without its timestamp. The text does not depend on
// the folder, the clock or the run, so the same program built against two versions of the library gives two texts that can be
// compared line by line.
//
// It only uses what is declared in phase0.hpp and what existed before the capture record store (EvidenceWriter, PersistSingleIdentityV3),
// so it builds against both. Usage: a0_evidence_output_dump <empty folder to write into>

#include "a0/phase0/phase0.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace a0::phase0;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

fs::path g_out;

std::vector<unsigned char> Jpeg(std::size_t middle, unsigned char seed) {
    std::vector<unsigned char> bytes{0xFF, 0xD8};
    for (std::size_t index = 0; index < middle; ++index) {
        bytes.push_back(static_cast<unsigned char>(seed + index * 7));
    }
    bytes.push_back(0xFF);
    bytes.push_back(0xD9);
    return bytes;
}

ImageCandidate Candidate(std::string name, std::vector<unsigned char> bytes, bool attributable = true) {
    ImageCandidate candidate;
    candidate.source_name = std::move(name);
    candidate.bytes = std::move(bytes);
    candidate.attributable = attributable;
    return candidate;
}

std::string Relative(const fs::path& path) {
    if (path.empty()) return "";
    return path.lexically_relative(g_out).generic_string();
}

std::string Scrub(std::string text) {
    const std::string root = g_out.string();
    for (std::size_t at = text.find(root); at != std::string::npos; at = text.find(root, at)) {
        text.replace(at, root.size(), "<out>");
    }
    return text;
}

std::vector<unsigned char> ReadAll(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::vector<unsigned char>(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

void PrintTree(const fs::path& folder) {
    std::map<std::string, fs::path> files;
    std::error_code error;
    for (fs::recursive_directory_iterator iterator(folder, error), end; !error && iterator != end; iterator.increment(error)) {
        const std::string relative = iterator->path().lexically_relative(g_out).generic_string();
        std::error_code type_error;
        if (iterator->is_directory(type_error)) {
            files[relative + "/"] = iterator->path();
        } else {
            files[relative] = iterator->path();
        }
    }
    const std::regex timestamp(R"("timestamp":"[^"]*",?)");
    for (const auto& [relative, path] : files) {
        if (relative.back() == '/') {
            std::cout << "  dir  " << relative << '\n';
            continue;
        }
        if (path.filename() == "events.jsonl") {
            std::cout << "  file " << relative << " (lines, timestamp removed)\n";
            std::ifstream input(path);
            std::string line;
            while (std::getline(input, line)) {
                std::cout << "    " << Scrub(std::regex_replace(line, timestamp, "")) << '\n';
            }
            continue;
        }
        const auto bytes = ReadAll(path);
        std::cout << "  file " << relative << ' ' << bytes.size() << ' ' << Sha256Hex(bytes) << '\n';
    }
}

void PrintFrame(const FrameEvidence& frame) {
    std::cout << "  frame success=" << frame.success << " alias=" << frame.camera_alias << " path=" << Relative(frame.path)
              << " bytes=" << frame.bytes << " sha256=" << frame.sha256 << " category=" << frame.error_category
              << " detail=" << frame.error_detail << '\n';
}

struct SteppedClock {
    Clock::time_point start;
    int expire_at;
    int calls{0};
    Clock::time_point operator()() {
        ++calls;
        return calls >= expire_at ? start + std::chrono::seconds(20) : start;
    }
};

// Runs one situation in its own run folder and prints the outcome and the tree.
template <typename Body>
void Scenario(const std::string& name, Body&& body) {
    std::cout << "== " << name << '\n';
    const std::string run_id = "run-" + name;
    try {
        EvidenceWriter evidence(g_out / "artifacts", run_id, "test");
        try {
            body(evidence);
        } catch (const std::exception& error) {
            std::cout << "  threw: " << Scrub(error.what()) << '\n';
        }
    } catch (const std::exception& error) {
        std::cout << "  constructor threw: " << Scrub(error.what()) << '\n';
    }
    PrintTree(g_out / "artifacts" / run_id);
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: a0_evidence_output_dump <empty folder>\n";
        return 2;
    }
    g_out = fs::absolute(argv[1]).lexically_normal();
    fs::create_directories(g_out);
    if (!fs::is_empty(g_out)) {
        std::cerr << "the folder is not empty\n";
        return 2;
    }

    const auto jpeg = Jpeg(1000, 0x11);
    const auto garbage = std::vector<unsigned char>{'n', 'o', 't', ' ', 'a', ' ', 'j', 'p', 'e', 'g'};

    Scenario("success", [&](EvidenceWriter& evidence) {
        PrintFrame(evidence.PersistExactlyOne("tx-1", "CAM-A", {Candidate("camera-original.jpg", jpeg)}));
        PrintFrame(evidence.PersistExactlyOne("tx-1", "CAM-B", {Candidate("camera-original.jpg", Jpeg(300, 0x22))}));
    });
    Scenario("no-candidate", [&](EvidenceWriter& evidence) {
        PrintFrame(evidence.PersistExactlyOne("tx-1", "CAM-A", {}));
    });
    Scenario("two-candidates", [&](EvidenceWriter& evidence) {
        PrintFrame(evidence.PersistExactlyOne("tx-1", "CAM-A", {Candidate("a.jpg", jpeg), Candidate("b.jpg", Jpeg(50, 0x33))}));
    });
    Scenario("late-candidate", [&](EvidenceWriter& evidence) {
        PrintFrame(evidence.PersistExactlyOne("tx-1", "CAM-A", {Candidate("late.jpg", jpeg, false)}));
    });
    Scenario("not-a-jpeg", [&](EvidenceWriter& evidence) {
        PrintFrame(evidence.PersistExactlyOne("tx-1", "CAM-A", {Candidate("bad name/..\\x", garbage)}));
    });
    for (int expire_at = 1; expire_at <= 6; ++expire_at) {
        Scenario("deadline-" + std::to_string(expire_at), [&](EvidenceWriter& evidence) {
            SteppedClock clock{Clock::now(), expire_at};
            int renames = 0;
            PrintFrame(evidence.PersistExactlyOne(
                "tx-1", "CAM-A", {Candidate("camera-original.jpg", jpeg)}, clock.start + std::chrono::seconds(10),
                [&] { ++renames; }, [&] { return clock(); }));
            std::cout << "  before-rename hook calls=" << renames << '\n';
        });
    }
    Scenario("final-exists", [&](EvidenceWriter& evidence) {
        fs::create_directories(g_out / "artifacts" / "run-final-exists" / "tx-1" / "CAM-A");
        {
            std::ofstream existing(g_out / "artifacts" / "run-final-exists" / "tx-1" / "CAM-A" / "original.jpg", std::ios::binary);
            existing << "OLD";
        }
        PrintFrame(evidence.PersistExactlyOne("tx-1", "CAM-A", {Candidate("camera-original.jpg", jpeg)}));
    });
    Scenario("final-appears-before-rename", [&](EvidenceWriter& evidence) {
        PrintFrame(evidence.PersistExactlyOne("tx-1", "CAM-A", {Candidate("camera-original.jpg", jpeg)}, std::nullopt, [&] {
            std::ofstream appears(g_out / "artifacts" / "run-final-appears-before-rename" / "tx-1" / "CAM-A" / "original.jpg",
                std::ios::binary);
            appears << "RACE";
        }));
    });
    Scenario("partial-exists", [&](EvidenceWriter& evidence) {
        fs::create_directories(g_out / "artifacts" / "run-partial-exists" / "tx-1" / "CAM-A");
        {
            std::ofstream existing(g_out / "artifacts" / "run-partial-exists" / "tx-1" / "CAM-A" / "original.jpg.partial", std::ios::binary);
            existing << "OLD";
        }
        PrintFrame(evidence.PersistExactlyOne("tx-1", "CAM-A", {Candidate("camera-original.jpg", jpeg)}));
    });
    Scenario("quarantine-unconfirmed", [&](EvidenceWriter& evidence) {
        PrintFrame(evidence.QuarantineUnconfirmed("tx-2", "CAM-A", {Candidate("one.jpg", jpeg), Candidate("two", garbage)}, "dispatch detail"));
        PrintFrame(evidence.QuarantineUnconfirmed("tx-3", "CAM-B", {Candidate("only.jpg", jpeg)}, ""));
        PrintFrame(evidence.QuarantineUnconfirmed("tx-4", "CAM-A", {}, "nothing found"));
    });
    Scenario("states-and-result", [&](EvidenceWriter& evidence) {
        evidence.RecordCamera("CAM-A", "firmware-1");
        evidence.RecordState("tx-1", "Started", "CAM-A");
        evidence.RecordState("tx-1", "Failed", "CAM-A", "some \"quoted\" detail");
    });

    // The run folder must stay inside the artifacts folder.
    std::cout << "== escaping-run-id\n";
    try {
        EvidenceWriter evidence(g_out / "artifacts", "..\\escaped-run-id", "test");
        std::cout << "  accepted\n";
    } catch (const std::exception& error) {
        std::cout << "  threw: " << Scrub(error.what()) << '\n';
    }
    std::cout << "  escaped folder exists=" << fs::exists(g_out / "escaped-run-id") << '\n';

    // The identity file of the single camera mode.
    std::cout << "== single-identity-v3\n";
    {
        CameraInfo sdk;
        sdk.model = "Nikon D810";
        CameraInfo wpd;
        wpd.model = "Nikon D810";
        wpd.stable_identity = std::string(64, 'a');
        const fs::path path = g_out / "identity" / "single-identity-v3.json";
        try {
            PersistSingleIdentityV3(path, "CAM-A", {sdk}, {wpd});
            std::cout << "  written\n";
            PersistSingleIdentityV3(path, "CAM-A", {sdk}, {wpd});
            std::cout << "  written again\n";
        } catch (const std::exception& error) {
            std::cout << "  threw: " << Scrub(error.what()) << '\n';
        }
        PrintTree(g_out / "identity");
    }
    return 0;
}

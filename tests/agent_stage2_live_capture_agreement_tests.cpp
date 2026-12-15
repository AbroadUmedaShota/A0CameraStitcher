// The composite C of the stage 2 Camera Agent and the JPEG of a capture put every point of the page on the same pixel of each camera, with an S
// that is not the nominal one. The Agent is driven as in agent_stage2_agreement_tests.cpp (the real stage 2 dispatcher and session, fake cameras, a
// settings folder with a condition v3 made by the development tool, 640 x 424 frames); this file is built twice from one source:
//  - with the made-up S (the synthetic folder of the build folder; a0_agent_stage2_live_capture_agreement_tests): the table that the Agent baked for
//    P, read from the plan of the picture that is on the pipe (nothing is baked again here), puts every sampled point of C's grid, for camera B and
//    for camera A, on the pixel that the JPEG's maker (RegisteredDocumentOutputToCamera, and the lens projection of A) gives for that point once
//    the made-up S of that camera is applied (written out here: scale, offset, and the flip of a turned mount after them), within 1e-6 live pixels;
//    for the condition's position and after hand steps, in both mount orientations, and at the edge of the range in the normal one; the same in
//    drawing millimetres at the seam column and at the last column, against the line of the capture agreement test (0.113 mm); and the pixels of
//    the picture that was drawn with that plan are the shared drawing function's drawing of that plan from the same frames; The log says where S came
//    from (measured, a label of "synthetic"), the first row of the band stays "unconfirmed", and a canary run (a made-up S with numbers that no
//    other text could hold) finds none of the eight numbers, in any notation, in anything that leaves the Agent;
//  - with the nominal S (a0_agent_stage2_live_capture_agreement_control_tests): the same comparison against the same made-up S is outside the line.
//    Agreement of two nominal paths with each other is not agreement with a made-up S, so this one must fail the comparison.
// The agreement with the JPEG is checked on the baked tables, not on picture contents: this host gives no entrance of the estimate, so the table that C is
// drawn from (plan.mapped) is compared with the JPEG maker's mapping with S applied, within 1e-6 live pixels, and the picture is compared per
// (frame, plan) with the shared drawing function. What remains is that function, which the window shares.
// Argument 1 is the repository root, argument 2 the shared rig profile v2 fixture folder.
#include "agent_stage2_harness.hpp"

#include "a0/m2/experimental/fixed_composite_maps.hpp"
#include "a0/phase0/experimental/wpd_agent_log_line.hpp"

#include <charconv>
#include <cmath>
#include <iomanip>
#include <map>

namespace render = a0::m2::render;
namespace cr = a0::m2::experimental::content_registration;

namespace {
// The line of the capture agreement test: the stretch across the width between two mappings, in drawing mm.
constexpr double kStretchLineMm = 0.113;
// C's pixel against the JPEG maker's pixel at the same drawing point, in live pixels.
constexpr double kLiveConventionLinePx = 1e-6;

bool BuildHasMadeUpS() { return std::string(kLiveViewMapProvenance) == "synthetic"; }

// How far the tables of a plan are from the JPEG maker's mapping with S applied (the expected value is written here, in the order that the mapping
// is defined in: the lens, then S, then the flip of a turned mount, in the frame of the whole live view; the product's LiveViewOfRaw is not called).
struct Gap {
    double worst_a_px{}, worst_b_px{};
    int count_a{}, count_b{};
    double seam_mm{}, last_mm{};      // the largest distance in drawing mm over the rows of the seam column and of the last column, A and B
    double pitch_mm{};
    bool grid_is_the_conditions{false};
};
Gap GapOf(const FixedPreviewPlan& plan, const m2::RegisteredMapping& position, const m2::LoadedFixedCompositeConditionV3& loaded, bool turned, const LiveViewMaps& s) {
    Gap gap;
    const auto& parameters = loaded.profile.parameters;
    const auto& raster = loaded.condition.raster;
    const cr::PoseModel model(parameters.camera_b);
    auto mapping = position;
    mapping.parallax.reset();
    const auto jpeg = m2::RegisteredDocumentOutputToCamera(raster, parameters.camera_a, parameters.camera_b, model, mapping, loaded.condition.seam.column);
    const auto& grid = plan.live->grid;
    const double pitch_jpeg = 25.4 / raster.dpi, left = raster.region_um.left / 1000.0, top = raster.region_um.top / 1000.0;
    gap.pitch_mm = grid.pitch_mm;
    gap.grid_is_the_conditions = std::abs(grid.left_mm - left) < 1e-9 && std::abs(grid.top_mm - top) < 1e-9 &&
        std::abs(grid.pitch_mm - pitch_jpeg / plan.scale_x) < 1e-9;
    const double vw = plan.view_width, vh = plan.view_height;
    const auto expected = [&](const a0::m2::experimental::StillToLiveMapping& map, render::Point raw) {
        render::Point want{raw.x * map.scale_x + map.offset_x, raw.y * map.scale_y + map.offset_y};
        if (turned) want = {(vw - 1.0) - want.x, (vh - 1.0) - want.y};
        return want;
    };
    const auto visit = [&](std::uint32_t x, std::uint32_t y) {
        const render::Point drawing{grid.left_mm + (x + .5) * grid.pitch_mm, grid.top_mm + (y + .5) * grid.pitch_mm};
        const render::Point at{(drawing.x - left) / pitch_jpeg - .5, (drawing.y - top) / pitch_jpeg - .5};
        render::Point raw_b{}, seen_b{}, raw_a{}, seen_a{};
        if (jpeg(at, raw_b) && plan.mapped->camera_b({double(x), double(y)}, seen_b)) {
            const auto want = expected(s.camera_b, raw_b);
            const double distance = std::hypot(want.x - seen_b.x, want.y - seen_b.y);
            gap.worst_b_px = std::max(gap.worst_b_px, distance);
            ++gap.count_b;
        }
        if (render::TryProjectDocument(parameters.camera_a, drawing, raw_a) && plan.mapped->camera_a({double(x), double(y)}, seen_a)) {
            const auto want = expected(s.camera_a, raw_a);
            gap.worst_a_px = std::max(gap.worst_a_px, std::hypot(want.x - seen_a.x, want.y - seen_a.y));
            ++gap.count_a;
        }
    };
    for (std::uint32_t y = 0; y < grid.height; y += 3)
        for (std::uint32_t x = 0; x < grid.width; x += 3) visit(x, y);
    // The seam column and the last column, every row, in drawing millimetres.
    const auto column_mm = [&](std::uint32_t x) {
        double worst = 0;
        for (std::uint32_t y = 0; y < grid.height; ++y) {
            const render::Point drawing{grid.left_mm + (x + .5) * grid.pitch_mm, grid.top_mm + (y + .5) * grid.pitch_mm};
            const render::Point at{(drawing.x - left) / pitch_jpeg - .5, (drawing.y - top) / pitch_jpeg - .5};
            render::Point raw_b{}, seen_b{}, raw_a{}, seen_a{};
            if (jpeg(at, raw_b) && plan.mapped->camera_b({double(x), double(y)}, seen_b)) {
                const auto want = expected(s.camera_b, raw_b);
                worst = std::max(worst, std::hypot(want.x - seen_b.x, want.y - seen_b.y) * grid.pitch_mm);
            }
            if (render::TryProjectDocument(parameters.camera_a, drawing, raw_a) && plan.mapped->camera_a({double(x), double(y)}, seen_a)) {
                const auto want = expected(s.camera_a, raw_a);
                worst = std::max(worst, std::hypot(want.x - seen_a.x, want.y - seen_a.y) * grid.pitch_mm);
            }
        }
        return worst;
    };
    gap.seam_mm = column_mm(plan.view.seam_column);
    gap.last_mm = column_mm(grid.width - 1);
    return gap;
}

// The band of the joined picture (#454) against the JPEG maker's mapping with S applied. The rows that C was kept with are the columns that both
// of C's tables cover inside the reduced live frame (view_width x view_height). The same columns are found here from the maker's mapping (written
// out as in GapOf: the lens, then S, then the flip of a turned mount), with the same bounds of the live frame, for every `stride`-th row of C's
// grid and every column of it. Compared: the first and the end of each row, in columns of C. The bounds are the live frame's, not the JPEG's: the
// JPEG of a capture is bounded by the whole frame of the still camera, which S maps to other places of the live frame.
struct BandGap {
    int rows{}, skipped{};
    double worst_first_px{}, worst_end_px{};
};
BandGap BandGapOf(const FixedPreviewPlan& plan, const LiveCompositeOverlapRows& kept, const m2::RegisteredMapping& position,
    const m2::LoadedFixedCompositeConditionV3& loaded, bool turned, const LiveViewMaps& s, std::uint32_t stride) {
    BandGap gap;
    const auto& parameters = loaded.profile.parameters;
    const auto& raster = loaded.condition.raster;
    const cr::PoseModel model(parameters.camera_b);
    auto mapping = position;
    mapping.parallax.reset();
    const auto jpeg = m2::RegisteredDocumentOutputToCamera(raster, parameters.camera_a, parameters.camera_b, model, mapping, loaded.condition.seam.column);
    const auto& grid = plan.live->grid;
    const double pitch_jpeg = 25.4 / raster.dpi, left = raster.region_um.left / 1000.0, top = raster.region_um.top / 1000.0;
    const double vw = plan.view_width, vh = plan.view_height;
    const auto expected = [&](const a0::m2::experimental::StillToLiveMapping& map, render::Point raw) {
        render::Point want{raw.x * map.scale_x + map.offset_x, raw.y * map.scale_y + map.offset_y};
        if (turned) want = {(vw - 1.0) - want.x, (vh - 1.0) - want.y};
        return want;
    };
    const auto inside = [&](const render::Point& point) { return point.x >= 0.0 && point.y >= 0.0 && point.x < vw && point.y < vh; };
    if (kept.size() != grid.height) {
        gap.worst_first_px = gap.worst_end_px = 1e9;
        return gap;
    }
    for (std::uint32_t y = 0; y < grid.height; y += stride) {
        bool any = false, one_run = true;
        std::uint32_t first = 0, end = 0;
        for (std::uint32_t x = 0; x < grid.width; ++x) {
            const render::Point drawing{grid.left_mm + (x + .5) * grid.pitch_mm, grid.top_mm + (y + .5) * grid.pitch_mm};
            const render::Point at{(drawing.x - left) / pitch_jpeg - .5, (drawing.y - top) / pitch_jpeg - .5};
            render::Point raw_b{}, raw_a{};
            const bool covered_b = jpeg(at, raw_b) && inside(expected(s.camera_b, raw_b));
            const bool covered_a = render::TryProjectDocument(parameters.camera_a, drawing, raw_a) && inside(expected(s.camera_a, raw_a));
            if (!(covered_a && covered_b)) continue;
            if (!any) {
                any = true;
                first = x;
                end = x + 1;
            } else if (x == end) {
                end = x + 1;
            } else {
                one_run = false;
            }
        }
        if (!any || !one_run) {
            ++gap.skipped;
            continue;
        }
        ++gap.rows;
        gap.worst_first_px = std::max(gap.worst_first_px, std::abs(double(first) - double(kept[y].first)));
        gap.worst_end_px = std::max(gap.worst_end_px, std::abs(double(end) - double(kept[y].end)));
    }
    return gap;
}
bool SameBandRows(const LiveCompositeOverlapRows& a, const LiveCompositeOverlapRows& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t y = 0; y < a.size(); ++y) {
        if (a[y].first != b[y].first || a[y].end != b[y].end) return false;
    }
    return true;
}

// A position P of the Agent: the machine's own P, the picture that was drawn with it, and the plan of that picture.
struct Drawn {
    m2::RegisteredMapping position;
    std::shared_ptr<const FixedPreviewPlan> plan;
    LiveFramePixels pixels;
    std::uint32_t serial{};
    bool ok{false};
};
Drawn DrawnOf(Agent& agent) {
    Drawn drawn;
    const auto settled = SettledNow(agent);
    const auto picture = agent.session.LastPicture();
    const auto runtime = agent.session.PositionRuntime();
    if (!settled || !picture || !picture->plan || !runtime) return drawn;
    drawn.position = runtime->Status().placement.mapping;
    drawn.plan = picture->plan;
    drawn.pixels = picture->pixels;
    drawn.serial = picture->placement_serial;
    drawn.ok = picture->placement_serial == runtime->Status().placement.serial && picture->plan->live != nullptr && picture->plan->mapped != nullptr;
    return drawn;
}

std::optional<m2::LoadedFixedCompositeConditionV3> Loaded(const fs::path& folder) {
    const auto source = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
    return source.loaded_v3;
}

// The three positions of one session: the condition's, after hand steps, and the last one before the edge of the range (normal mount only: a walk
// to the edge is a long run of checks).
void ComparePositions(const fs::path& folder, bool turned, bool edge, const LiveViewMaps& s, bool agree) {
    const std::string mount = turned ? "rotated" : "normal";
    const auto loaded = Loaded(folder);
    Expect(loaded.has_value(), "the condition is read: " + mount);
    if (!loaded) return;
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    std::vector<LiveCompositeOverlapRows> bands;   // the band of each look, in order
    const auto look = [&](const std::string& where) {
        const std::string label = mount + ", " + where;
        const auto drawn = DrawnOf(agent);
        Expect(drawn.ok, "a picture of P: " + label);
        if (!drawn.ok) return;
        // The table was baked for this P, not for another one.
        Expect(SameMappingBits(drawn.plan->live->baked, drawn.position), "the baked table is P's: " + label);
        // The contents are the drawing of this plan: the picture's pixels against the shared drawing function given the plan the picture carries.
        const auto of_plan = PictureOfPlan(*drawn.plan, turned ? m2::MountOrientation::rotated_180 : m2::MountOrientation::normal);
        Expect(!of_plan.bytes.empty() && drawn.pixels.bytes == of_plan.bytes, "the pixels are the drawing of the plan they were drawn with: " + label);
        const auto gap = GapOf(*drawn.plan, drawn.position, *loaded, turned, s);
        Expect(gap.grid_is_the_conditions, "C's grid is the condition's raster at C's scale: " + label);
        std::cerr << "  " << label << ": largest difference B " << std::setprecision(6) << gap.worst_b_px << " live px (" << gap.count_b << " points), A "
                  << gap.worst_a_px << " live px (" << gap.count_a << " points); seam column " << gap.seam_mm << " mm, last column " << gap.last_mm << " mm" << std::endl;
        Expect(gap.count_b > 100 && gap.count_a > 100, "enough points were compared: " + label);
        if (agree) {
            Expect(gap.worst_b_px < kLiveConventionLinePx, "camera B: C's pixel is the maker's pixel with S, within 1e-6 live px: " + label);
            Expect(gap.worst_a_px < kLiveConventionLinePx, "camera A: C's pixel is the maker's pixel with S, within 1e-6 live px: " + label);
            Expect(gap.seam_mm <= kStretchLineMm && gap.last_mm <= kStretchLineMm, "seam column and last column are inside the line: " + label);
            // The comparison sees S: against the nominal S the same tables are outside the line, in B and in A.
            const auto nominal = synthetic_live_view_maps::NominalD810Maps(kFrameWidth, kFrameHeight);
            const auto against_nominal = GapOf(*drawn.plan, drawn.position, *loaded, turned, nominal);
            Expect(against_nominal.worst_b_px > 0.5 && against_nominal.worst_a_px > 0.5, "the same tables against the nominal S are not the same: " + label);
            Expect(std::max(against_nominal.seam_mm, against_nominal.last_mm) > kStretchLineMm, "against the nominal S the columns are outside the line: " + label);
        } else {
            // The control: tables of the nominal S against the made-up S are outside the line at the seam column or the last column, and the
            // largest difference of each camera is over half a live pixel.
            Expect(gap.worst_b_px > 0.5 && gap.worst_a_px > 0.5, "the nominal tables are not the made-up S's: " + label);
            Expect(std::max(gap.seam_mm, gap.last_mm) > kStretchLineMm, "the nominal tables leave the line at the seam or the last column: " + label);
        }
        // The band (#454): the picture was kept with the rows of its plan, and those rows are the ones that the JPEG maker's mapping with S applied
        // gives, within one column of C, for the sampled rows. The control (the nominal tables against the made-up S) only reports how far they are.
        const auto shown = agent.session.LastPicture();
        Expect(shown && shown->plan == drawn.plan && shown->overlap != nullptr, "the picture has the band of its plan: " + label);
        if (!shown || shown->plan != drawn.plan || !shown->overlap) return;
        const auto searched = LiveCompositeOverlapOf(*drawn.plan);
        Expect(searched && SameBandRows(*shown->overlap, *searched), "the band is the search of the plan the picture carries: " + label);
        bands.push_back(*shown->overlap);
        const auto band_gap = BandGapOf(*drawn.plan, *shown->overlap, drawn.position, *loaded, turned, s, 1);
        std::cerr << "  " << label << ": band, " << band_gap.rows << " rows compared (" << band_gap.skipped << " skipped), largest difference of the first column "
                  << band_gap.worst_first_px << " and of the end " << band_gap.worst_end_px << " columns" << std::endl;
        Expect(band_gap.rows > 20, "enough rows of the band were compared: " + label);
        if (agree) {
            Expect(band_gap.worst_first_px <= 1.0 && band_gap.worst_end_px <= 1.0, "the band is the maker's band with S, within one column: " + label);
        }
    };
    look("condition's position");
    // Hand steps: right (coarse), up (fine) and a turn (coarse), one at a time against the picture on the screen.
    for (const auto& [direction, size] : std::vector<std::pair<WpdAgentV2Direction, WpdAgentV2StepSize>>{{WpdAgentV2Direction::Right, WpdAgentV2StepSize::Coarse},
             {WpdAgentV2Direction::Up, WpdAgentV2StepSize::Fine}, {WpdAgentV2Direction::RotateCw, WpdAgentV2StepSize::Coarse}}) {
        const auto serial = State(agent).placement.serial;
        Expect(Step(agent, direction, serial, size) == "PressAccepted", "a hand step is accepted: " + mount);
        Expect(SettledNow(agent).has_value(), "the step settles: " + mount);
    }
    Expect(State(agent).placement.source == WpdAgentV2PlacementSource::Manual, "P is a hand position: " + mount);
    look("after hand steps");
    // A band was kept for each look. The hand steps of these conditions move camera B by a fraction of a column of C, so the rows of the two looks
    // need not differ; that the rows move with B's tables, by the same amount, is checked on the function (preview_live_composite_point_contracts).
    Expect(bands.size() == 2U, "a band was kept for each look: " + mount);
    if (edge) {
        // On to the edge of the range: the last position that was taken is the one before the first refusal.
        for (int index = 0; index < 120; ++index) {
            const auto before = agent.session.PositionRuntime()->Status().placement;
            Expect(Step(agent, WpdAgentV2Direction::Left, static_cast<std::uint32_t>(before.serial)) == "PressAccepted", "walk to the edge: accepted");
            Expect(SettledNow(agent).has_value(), "walk to the edge: settles");
            const auto after = agent.session.PositionRuntime()->Status().placement;
            if (after.serial == before.serial) break;
        }
        const auto notice = HandNotice(State(agent));
        Expect(notice.rfind("範囲の端です", 0) == 0 || notice.rfind("この位置では", 0) == 0, "the edge of the range was reached: " + notice);
        look("at the edge of the range");
    }
    StopAndWait(agent);
}

// The log and the band: where S came from. The made-up S is the build's own (a header of the synthetic folder).
void WhereSComesFrom(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    const auto state = State(agent);
    bool plan_line = false;
    for (const auto& line : LogCopy()) {
        if (line.find("C agent_composite_plan") == std::string::npos) continue;
        plan_line = true;
        Expect(line.find("live_view_map=measured live_view_map_id=synthetic") != std::string::npos, "the plan line says S is a made-up one: " + line);
        Expect(line.find("live_view_map_given=1") == std::string::npos, "the build's S is not a given one: " + line);
        Expect(line.find("quality_accepted=0") != std::string::npos, "the plan line is not an acceptance: " + line);
    }
    Expect(plan_line, "the plan line is in the log");
    // The label is the word of the made-up values and nothing else (the values are never in a line).
    for (const auto& line : LogCopy()) {
        const auto at = line.find("live_view_map_id=");
        if (at == std::string::npos) continue;
        const auto value = line.substr(at + 17, line.find(' ', at) == std::string::npos ? std::string::npos : line.find(' ', at) - at - 17);
        Expect(value == "synthetic", "the label is the made-up label: " + value);
    }
    // A made-up S is S, and S is not a confirmation: the first row of the band is still "unconfirmed".
    Expect(!state.composite.rows.empty() && state.composite.rows[0].kind == "unconfirmed" && state.composite.rows[0].text == AgentUnconfirmedRowText(),
        "the first row of the band is unconfirmed with a made-up S");
    const auto picture = agent.session.LastPicture();
    Expect(picture && picture->plan && picture->plan->view_maps.source == LiveViewMapSource::measured, "the plan holds the measured-kind S of the header");
    // The band says that the numbers are the made-up values of a test (the build's own S, not a given one).
    Expect(RowText(state, "viewMap") == AgentViewMapRowText(true), "a build with the made-up S says so in the band: " + RowText(state, "viewMap"));
    StopAndWait(agent);
}

// ---------------------------------------------------------------------------------------------------------------------
// The canary: a made-up S with numbers that no other text can hold, and a body identifier and a folder name of the same kind. Everything that
// leaves the Agent (every answer of the pipe, every line of the log) is searched for each number in each notation.
// ---------------------------------------------------------------------------------------------------------------------
std::vector<std::string> Spellings(double value) {
    std::vector<std::string> out;
    const double magnitude = std::abs(value);
    char buffer[64];
    const auto shortest = std::to_chars(buffer, buffer + sizeof buffer, magnitude);
    const std::string round_trip(buffer, shortest.ptr);
    if (round_trip.size() >= 6) out.push_back(round_trip);
    // Cut short (not rounded), as far as six characters.
    for (std::size_t length = round_trip.size(); length >= 6; --length) out.push_back(round_trip.substr(0, length));
    for (int digits = 4; digits <= 10; ++digits) {
        std::ostringstream fixed, scientific;
        fixed.imbue(std::locale::classic());
        scientific.imbue(std::locale::classic());
        fixed << std::fixed << std::setprecision(digits) << magnitude;
        out.push_back(fixed.str());
        scientific << std::scientific << std::setprecision(digits - 1) << magnitude;
        out.push_back(scientific.str());
    }
    return out;
}
std::string Lower(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}
// A text that the canary searches, with the name of its kind (an answer on the pipe, a row of the screen, a log line). A hit names the kind;
// the text itself and the folder it may hold are never printed.
struct SearchedText {
    std::string kind;
    std::string text;
};
void FindNone(const std::string& where, const std::vector<double>& numbers, const std::vector<SearchedText>& texts, const std::vector<std::string>& other_needles) {
    for (const auto& searched : texts) {
        const auto lower = Lower(searched.text);
        for (const double value : numbers) {
            for (const auto& spelling : Spellings(value)) {
                // A one-digit "0.3000" can be a coincidence of an unrelated amount; the numbers of the canary have no such short spelling.
                Expect(lower.find(Lower(spelling)) == std::string::npos,
                    where + ": a number of S is in a text (" + searched.kind + "): " + spelling);
            }
        }
        for (const auto& needle : other_needles) {
            Expect(lower.find(Lower(needle)) == std::string::npos, where + ": a needle is in a text (" + searched.kind + "): " + needle);
        }
    }
}
// True when `text` holds a run of `length` or more hexadecimal digits.
bool HasHexRun(const std::string& text, std::size_t length) {
    std::size_t run = 0;
    for (const char c : text) {
        run = std::isxdigit(static_cast<unsigned char>(c)) != 0 ? run + 1 : 0;
        if (run >= length) return true;
    }
    return false;
}
std::string where_now(bool given) { return given ? "canary with a given S" : "canary with the build's S"; }

// The net of a log line, as the Agent's main has it: a line of the stage 2 lanes is shortened (AgentShortHashes) and given to the host's Log,
// which writes AgentLogLine of it. A line with a whole SHA-256 comes out with its first eight digits; a line with a path is withheld.
void LogNet() {
    const std::string sha(64, 'a');
    const auto shortened = AgentLogLine(AgentShortHashes("C agent_condition=read condition_sha256=" + sha));
    Expect(shortened.find(sha.substr(0, 9)) == std::string::npos && shortened.find("condition_sha256=aaaaaaaa") != std::string::npos,
        "a hash of a lane line is written as eight digits");
    Expect(AgentLogLine("C settings_folder=C:\\Users\\zq7needleuser\\x") == kAgentLogWithheldLine, "a line with a path is withheld");
    Expect(AgentLogLine("C settings_folder=/home/zq7needleuser/x") == kAgentLogWithheldLine, "a line with a slash is withheld");
}

void Canary(const fs::path& folder_without_needle) {
    // The numbers: nothing like the made-up S of the tests, and far from the nominal one (inside the 1 percent and 3 pixel bounds).
    const double nominal_x = 640.0 / 7360.0, nominal_y = 424.0 / 4912.0;
    LiveViewMaps canary;
    canary.source = LiveViewMapSource::measured;
    canary.camera_a = a0::m2::experimental::StillToLiveMapping{{7360, 4912}, {kFrameWidth, kFrameHeight}, nominal_x * 1.0057319, nominal_y * 0.9941873, -1.7319285, 2.4417761};
    canary.camera_b = a0::m2::experimental::StillToLiveMapping{{7360, 4912}, {kFrameWidth, kFrameHeight}, nominal_x * 0.9962741, nominal_y * 1.0083129, 2.1928374, -0.7364913};
    CHECK(LiveViewMapIsPlausible(canary.camera_a) && LiveViewMapIsPlausible(canary.camera_b));
    std::vector<double> numbers;
    for (const auto* map : {&canary.camera_a, &canary.camera_b}) numbers.insert(numbers.end(), {map->scale_x, map->scale_y, map->offset_x, map->offset_y});
    // The numbers of the build's own made-up S too (the Agent without a given S draws with them).
    // They are read through LiveViewMapsFor, the one reader of the generated numbers.
    const LiveViewMaps build_maps = LiveViewMapsFor(kFrameWidth, kFrameHeight);
    for (const auto* map : {&build_maps.camera_a, &build_maps.camera_b}) numbers.insert(numbers.end(), {map->scale_x, map->scale_y, map->offset_x, map->offset_y});
    // A body identifier, and the folder the settings are read from, of the same kind: both must stay inside.
    const std::string body_a = "ZQ7CANARYBODYAAA", body_b = "ZQ7CANARYBODYBBB", needle = "zq7needleuser";
    world.body_a = std::wstring(body_a.begin(), body_a.end());
    world.body_b = std::wstring(body_b.begin(), body_b.end());
    const auto root = NewFolder(needle + "-canary");
    CopyFolder(folder_without_needle, root);
    {
        std::lock_guard lock(world.mutex);
        world.level_a = D810LevelSample{D810LevelAngleOf(65536U), D810LevelAngleOf(358U * 65536U), D810LevelAngleOf(0xffffffffU)};
        world.level_b = D810LevelSample{D810LevelAngleOf(5U * 65536U), D810LevelAngleOf(0xffffffffU), D810LevelAngleOf(0xffffffffU)};
    }
    const std::string digest_a = m2::FixedCompositeBytesSha256(std::vector<unsigned char>(body_a.begin(), body_a.end())).substr(0, 16);
    const std::string digest_b = m2::FixedCompositeBytesSha256(std::vector<unsigned char>(body_b.begin(), body_b.end())).substr(0, 16);
    for (const bool given : {false, true}) {
        ClearLog();
        answers_seen.clear();
        std::vector<SearchedText> texts;
        Agent agent(Boundaries(root, given ? std::optional<LiveViewMaps>(canary) : std::nullopt));
        std::string raw_hello;
        (void)Hello(agent, &raw_hello);
        texts.push_back({"the answer to hello", raw_hello});
        std::string raw_state;
        (void)State(agent, &raw_state);
        texts.push_back({"the answer to state before Live", raw_state});
        CHECK(StartAndDraw(agent).has_value());
        // A press, a stale press, a press that is not allowed, a camera that cannot move, a frame, a composite, and a few seconds of level rows.
        const auto serial = State(agent).placement.serial;
        CHECK(Step(agent, WpdAgentV2Direction::Right, serial) == "PressAccepted");
        CHECK(SettledNow(agent).has_value());
        CHECK(Step(agent, WpdAgentV2Direction::Right, serial) == "PressAccepted");   // stale now
        CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressNotAllowed");
        CHECK(Press(agent, WpdAgentV2Press::StepPosition, "CAM-A", WpdAgentV2Direction::Right, WpdAgentV2StepSize::Coarse, 1) == "CameraNotMovable");
        Expect(PumpUntil(agent, [&] {
            const auto state = State(agent);
            return state.level[0].mark == WpdAgentV2LevelMark::BodyUnverified;
        }, 10000), where_now(given) + ": the level row of CAM-A is shown");
        std::string raw_after;
        const auto state = State(agent, &raw_after);
        texts.push_back({"the answer to state with Live", raw_after});
        for (const auto& row : state.composite.rows) texts.push_back({"a row of the composite on the screen", row.text});
        for (const auto& entry : state.level) texts.push_back({"a row of the level on the screen", entry.text});
        {
            WpdAgentV2Request request;
            request.request_id = NextId();
            request.operation = WpdAgentV2Operation::Frame;
            request.camera_alias = "CAM-A";
            texts.push_back({"the answer to frame", agent.dispatcher.Handle(BuildWpdAgentV2Request(request))});
        }
        {
            WpdAgentV2Request request;
            request.request_id = NextId();
            request.operation = WpdAgentV2Operation::CompositeFrame;
            texts.push_back({"the answer to compositeFrame", agent.dispatcher.Handle(BuildWpdAgentV2Request(request))});
        }
        StopAndWait(agent);
        (void)agent.dispatcher.Shutdown();
        for (const auto& answer : answers_seen) texts.push_back({"an answer on the pipe", answer});
        // The lines as the Agent writes them: through its own filter (AgentLogLine), as the main's Log does. The lines before the filter are
        // searched too (stricter).
        for (const auto& line : LogCopy()) {
            texts.push_back({"a log line before the filter", line});
            const auto written = AgentLogLine(line);
            texts.push_back({"a log line as written", written});
            Expect(!HasHexRun(written, 64), where_now(given) + ": a written line holds no whole SHA-256");
            Expect(written.find('/') == std::string::npos && written.find('\\') == std::string::npos, where_now(given) + ": a written line holds no path");
        }
        const std::string where = where_now(given);
        Expect(texts.size() > 20, where + ": there is something to search: " + std::to_string(texts.size()));
        FindNone(where, numbers, texts, {needle, body_a, body_b, digest_a, digest_b});
        // The label of S in a line is eight hexadecimal digits, "none" or "synthetic": nothing else (and never a number).
        for (const auto& line : LogCopy()) {
            const auto at = line.find("live_view_map_id=");
            if (at == std::string::npos) continue;
            auto end = line.find(' ', at);
            const auto value = line.substr(at + 17, end == std::string::npos ? std::string::npos : end - at - 17);
            const bool hex8 = value.size() == 8 && std::all_of(value.begin(), value.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
            Expect(hex8 || value == "none" || value == "synthetic", where + ": the label of S in the log: " + value);
        }
        // The log says that S was given and nothing more of it.
        if (given) Expect(LogHas("live_view_map_given=1"), where + ": the log says that S was given");
        // The picture of a given S is a picture (the canary is drawn through the real path).
        Expect(encoder_calls.load() > 0, where + ": the encoder was called");
    }
    {
        std::lock_guard lock(world.mutex);
        world.level_a.reset();
        world.level_b.reset();
    }
    world.body_a = L"body-a";
    world.body_b = L"body-b";
    RemoveAll(root);
}
}  // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc != 4) throw std::invalid_argument("expected the repository root, the shared rig profile v2 fixture folder and the kind of S of this program");
        const fs::path fixtures = argv[2];
        profile_path = fixtures / "calibrated-draft.json";
        if (ReadAll(profile_path).empty()) throw std::runtime_error("fixture profile is missing");
        const auto step = [](const char* name) { std::cerr << "[" << name << "]" << std::endl; };
        const bool made_up = BuildHasMadeUpS();
        // The third argument is the kind of S the test registration gave this program (synthetic or nominal): the branch that runs is the one
        // the registration meant, not only the one the build happens to have.
        const std::string kind = argv[3];
        Expect(kind == "synthetic" || kind == "nominal", "the kind of S is synthetic or nominal");
        Expect(made_up == (kind == "synthetic"), "this program's S is the kind its registration names");
        std::cerr << "this build's S is " << kLiveViewMapProvenance << " (label " << kLiveViewMapBuildLabel << ")" << std::endl;
        const LiveViewMaps s = synthetic_live_view_maps::SyntheticD810Maps(kFrameWidth, kFrameHeight);
        const auto normal = MakeSettings("normal", false, kRegion);
        const auto rotated = MakeSettings("rotated", true, kRegion);
        step(made_up ? "tables against the maker's mapping with S" : "control: the nominal tables against the made-up S");
        ComparePositions(normal, false, made_up, s, made_up);
        ComparePositions(rotated, true, false, s, made_up);
        if (made_up) {
            step("where S comes from");
            WhereSComesFrom(normal);
            step("the net of a log line");
            LogNet();
            step("canary");
            Canary(normal);
        } else {
            Expect(std::string(kLiveViewMapBuildLabel) == "none" && !kLiveViewMapMeasuredBuild, "the control build has no values");
            step("where S comes from (nominal)");
            ClearLog();
            Agent agent(Boundaries(normal));
            CHECK(StartAndDraw(agent).has_value());
            CHECK(LogHas("live_view_map=nominal") && !LogHas("live_view_map_id="));
            const auto state = State(agent);
            Expect(RowText(state, "viewMap") == AgentViewMapRowText(false), "a nominal S says so in the band");
            Expect(!state.composite.rows.empty() && state.composite.rows[0].text == AgentUnconfirmedRowText(), "unconfirmed stays");
            StopAndWait(agent);
        }
        for (const auto& folder : {normal, rotated}) RemoveAll(folder);
    } catch (const std::exception& e) {
        ++failures;
        std::cerr << "unexpected exception: " << e.what() << '\n';
    }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}

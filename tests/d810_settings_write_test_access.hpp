#pragma once
// The tests' way into the camera settings write controller and screen (#416 stage B, ADR-0038, ADR-0041).
//
// D810SettingsWriteTestAccess is declared in wpd_settings_write.hpp and named a friend there and in
// d810_settings_write_screen.hpp; this file is its only definition. It is read by the contract tests
// (tests/d810_settings_write_tests.cpp) and by the confirmation test build of the development preview
// (a0_preview_settings_write_confirm_tests, which defines A0_SETTINGS_WRITE_TEST_TABLES). The preview itself and
// the camera agent never read it, so in them no controller takes a table other than kD810ProductWriteTable and no
// read, plan or run reaches the screen except through a camera.
//
// It replaces the earlier `#if defined(A0_SETTINGS_WRITE_TEST_TABLES)` parts of the two shared headers, which the
// camera agent cannot read (it reads only files without conditional compilation). What it reaches is what those
// parts reached, and nothing more.
#include "a0/phase0/experimental/d810_settings_write_screen.hpp"
#include <memory>

namespace a0::phase0::experimental {
struct D810SettingsWriteTestAccess {
    // A controller over a table of the test's own (the ADR-0041 paths included); the product rules are not applied
    // to it, as before for the test-table constructor.
    static D810SettingsWriteController Controller(const D810WriteTable& table, D810SettingsJournal& journal, D810CameraOwnership& owner) {
        return D810SettingsWriteController(D810SettingsWriteController::AnyTable{}, table, journal, owner, true);
    }
    static std::unique_ptr<D810SettingsWriteController> MakeController(const D810WriteTable& table, D810SettingsJournal& journal,
        D810CameraOwnership& owner) {
        return std::unique_ptr<D810SettingsWriteController>(
            new D810SettingsWriteController(D810SettingsWriteController::AnyTable{}, table, journal, owner, true));
    }
    // A read made without a camera becomes the controller's last read (numbered by it), as ReadForPlan would leave it.
    static void AcceptRead(D810SettingsWriteController& controller, D810PlanRead& read) { controller.AcceptReadForTest(read); }

    // The screen takes a read made without a camera as the worker's result, so a confirmation can be put up.
    static void TakePlanRead(D810SettingsWriteScreen& screen, const D810PlanRead& read) { screen.ApplyRead(read); }
    // The same for the panel: a read made without a camera becomes the panel's model.
    static void TakePanelRead(D810SettingsWriteScreen& screen, const D810PlanRead& read) { screen.ApplyPanelRead(read); }
    // The read made for "N 件を書き込む…" without a camera, from the picks now in the draft: the plan and its confirmation.
    static void TakeChosenRead(D810SettingsWriteScreen& screen, const D810PlanRead& read) {
        auto taken = read;
        AcceptRead(screen.controller_, taken); // the read the plan is made from is the one the controller holds
        screen.choices_ = screen.draft_.Choices();
        screen.ApplyChosenRead(taken);
    }
    // The plan the screen holds (the confirmation that is up, or the one a run is going from); empty when there is none. Read only.
    static const std::optional<D810WritePlan>& Plan(const D810SettingsWriteScreen& screen) { return screen.plan_; }
    // A finished run of a plan of `source` as the worker would hand it back.
    static void TakeRun(D810SettingsWriteScreen& screen, const D810WriteRun& run, D810PlanSource source) {
        screen.run_source_ = source;
        screen.ApplyRun(run);
    }
};
} // namespace a0::phase0::experimental

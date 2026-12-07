#pragma once
// The development preview's one way to the camera settings write path (#416 stage B, ADR-0038, ADR-0041).
//
// The shared parts of the write path (d810_settings_choice.hpp, d810_settings_plan_chosen.hpp, wpd_settings_write.hpp,
// d810_settings_write_screen.hpp and wpd_settings_write_camera_access.hpp) have no conditional compilation, so that the
// camera agent, which reads only files without it, can call the same functions. The guard that kept them out of a
// preview built without the option stands here instead: this header refuses to compile without
// A0_ENABLE_WPD_SETTINGS_WRITE (the CMake option A0_BUILD_WPD_SETTINGS_WRITE, OFF by default), and the preview reads the
// shared parts through this header alone (wpd_dual_preview_main.cpp includes it in its A0_ENABLE_WPD_SETTINGS_WRITE branch;
// the source check preview_settings_write_entry_source_contracts keeps it that way).
#if !defined(A0_ENABLE_WPD_SETTINGS_WRITE)
#error "wpd_settings_write_preview_entry.hpp is only for targets built with A0_BUILD_WPD_SETTINGS_WRITE"
#endif
#include "a0/phase0/experimental/d810_settings_write_screen.hpp"
#include "a0/phase0/experimental/wpd_settings_write_camera_access.hpp"

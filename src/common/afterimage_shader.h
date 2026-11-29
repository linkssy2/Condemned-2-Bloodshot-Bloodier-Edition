#pragma once

namespace condemned2 {
struct GpsPromptSnapshot;
// Install the title's exact-motion floating history and high-FPS timing extension.
void InstallAfterimageShader(GpsPromptSnapshot (*snapshot_reader)() = nullptr, int (*ao_quality_reader)() = nullptr);
}


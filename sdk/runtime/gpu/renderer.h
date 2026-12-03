#pragma once
#include "app/app.h"
#include "gpu/backend.h"
#include <string>
namespace gpu {
bool Supported(app::Renderer renderer);
app::Renderer ActiveRenderer();
void RequestRenderer(app::Renderer renderer);
std::string RendererFailure();
std::unique_ptr<Backend> InitializeRenderer(uint32_t width, uint32_t height);
// Called under the title graphics lock, immediately before a queued present.
bool ApplyRenderer(Backend& backend);
}

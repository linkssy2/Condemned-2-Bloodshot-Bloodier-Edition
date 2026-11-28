#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace condemned2 {
namespace gfx { class Movie; }
bool RefreshNativeSaveCatalog(gfx::Movie& movie, std::string& error);
int NativeSaveMission(gfx::Movie& movie, std::string_view key);
bool BeginNativeArchiveLoad(gfx::Movie& movie, const std::string& key, std::string& error);
bool BeginNativeMenuArchiveLoad(gfx::Movie& movie, const std::string& key, std::string& error);
bool BeginNativeCheckpointLoad(gfx::Movie& movie, std::string& error);
bool BeginNativeMenuCheckpointLoad(gfx::Movie& movie, std::string& error);
bool BeginNativeLatestLoad(gfx::Movie& movie, std::string& error);
bool NativeSaveAllowed(gfx::Movie& movie);
bool BeginNativeSaveCurrent(gfx::Movie& movie, std::string& error);
bool NativeArchiveLoadPending();
std::string TakeNativeArchiveLoadError();
}

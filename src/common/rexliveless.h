#pragma once
#include <cstdint>
#include <filesystem>
namespace input { struct Pad; }
namespace condemned2 {
void RexLivelessWindow(void* window);
void InitializeRexLiveless(const std::filesystem::path& data_dir);
bool RexLivelessMessage(void* window, uint32_t message, uintptr_t key, intptr_t flags, intptr_t* result);
void DrawRexLiveless(double fps);
void RexLivelessPad(int port, input::Pad& pad);
void ShutdownRexLiveless();
bool RexLivelessInputHeld();
bool RexLivelessOnline();
}

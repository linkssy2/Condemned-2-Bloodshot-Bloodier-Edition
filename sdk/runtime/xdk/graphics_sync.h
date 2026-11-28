#pragma once
namespace d3d {
// Wait for recorded rendering commands to consume their guest-memory resources.
void DrainGuestReads();
}

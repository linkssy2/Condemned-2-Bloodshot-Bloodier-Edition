#pragma once
#include <string>

namespace condemned2 {
namespace gfx { class Movie; }
// Runs the original Options teardown/settings write. Success means the movie
// accepted teardown, not that asynchronous profile storage has completed.
// Its one-shot quiet intent follows this Options lifetime for at most 10 seconds.
bool CloseNativeOptionsForLoad(gfx::Movie& movie, bool main, std::string& error);
// Cancel a pending load teardown on failure, selection change, or timeout.
// Original settings writes still run; cancellation restores their normal notice.
void CancelNativeOptionsLoadExit();
// False is an unavailable/invalid native writer; a valid busy writer returns
// true with ready=false. No polling, storage writes or movie queries occur here.
bool NativeProfileSaveReady(gfx::Movie& movie, bool& ready, std::string& error);
}

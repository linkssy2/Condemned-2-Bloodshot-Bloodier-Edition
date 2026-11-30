# Version 0.3.1

Maintenance update to 0.3. Back up saves and settings before updating.

- Corrects the stale weapon icon and ammo count when an empty firearm becomes its melee variant. This preserves the original empty-gun behavior.
- Enumerates save packages beyond the original 30-entry page so older checkpoints remain available in larger save collections.
- Fixes shader-source inspection in deeply nested Windows installation folders. Failed inspections now identify the path and Windows error code while retaining reparse-point protections.
- Corrects ultrawide Fit-mode movie rendering so drawing the black bars no longer clears the movie's texture bindings.
- Hides two unused navigation-counter placeholders exposed by ultrawide HUD scaling, preserving active markers.
- Flushes cancelled XMA decoder state before voice reuse and resets end-of-stream tracking, preventing cancelled audio from leaking into the next sound or losing its delayed tail.
- Adds opt-in performance summaries to diagnostic runs: mean/worst UI frame interval, frames over the cap's budget with 10% tolerance, and intervals over 25/50 ms. Records active graphics settings and subsequent changes, display dimensions, focus and menu state, even with the FPS overlay hidden.

## Reporting performance problems

Enable **Diagnostic run** in the launcher, reproduce the affected location, then close the game. Attach both `runtime.log` and `engine.log` from that run's folder under `launcher/diagnostics`. Include the location, approximate time of the slowdown, GPU, and whether an external FPS limiter or overlay was active. Settings are logged when applied; startup settings alone no longer describe the entire run.

Performance records summarize roughly one second at a time throughout the run. Alongside UI frame intervals, they include renderer draw/resolve/clear counts, texture upload counts and bytes, upload-ring bytes, and shader/pipeline creation counts. CPU timing separates draw preparation, texture uploads, shader/pipeline lookup/build work, host frame pacing, presentation, hashing, fence waits and readbacks. Nested renderer CPU timings overlap and exclude asynchronous worker time. No GPU synchronization or texture readbacks are added for these summaries.

These measurements help distinguish upload/compiler pressure, CPU work and presentation waits, but are not GPU execution times. A lighting/shadow-specific diagnosis may still require a GPU capture. Diagnostics remain off by default.

## Validation limits

The ultrawide fixes pass focused tests and Windows/Linux builds; in-game visual acceptance is pending.

The shotgun/HUD fix and both reported first-level audio scenes were tested on Windows. The cancelled-voice fix also passed focused regression tests and PCM comparisons against fresh decoders. Those checks do not prove the earlier intermittent scene-audio reports had that exact cause. The reported sustained 85 FPS slowdown was not reproduced locally and is not claimed fixed.

Linux remains experimental. Native builds and package checks are separate from Linux gameplay acceptance; broad hardware and full-campaign coverage remain outstanding. All 0.3 features, acknowledgements and third-party licensing terms remain included; see [0.3 notes](RELEASE_NOTES_0.3.md) and [integration credits](INTEGRATION_CREDITS.md).

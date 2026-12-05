// Self-update of the AppImage from the GitHub releases of RedVorteX-TV/VorteX-2077.
//
// At start the latest release is read from the GitHub API (curl, a few seconds at most; silent when offline). When it
// is newer than this build the user is asked; on "update" the new AppImage is downloaded next to the running one,
// checked (AppImage header, size, SHA-256 when GitHub gives it), put in its place under the same name (one atomic
// rename) and started with the same arguments. Outside an AppImage it only says where to download.
//
// The restart is an execv() of the new file in the same process (Steam / gamescope keep tracking the same game), so
// the process must look like a fresh start: it runs before SDL_Init (no audio, controller or window state), the
// descriptors this process opened are closed on exec, and the signal mask it started with is restored. Every step is
// written to <log dir>/update.log, and the restarted process notes that it came from an update.
#pragma once

#include <string>

namespace cyport::lnx {

// First thing in main(): remembers the descriptors and the signal mask the process was started with.
void note_startup_state();

// Returns normally when there is nothing to do, the user said no, or anything failed; does not return when the
// new version was installed and started.
void check_for_update(int argc, char** argv, const std::string& log_dir);

}  // namespace cyport::lnx

// Self-update of the AppImage from the GitHub releases of RedVorteX-TV/VorteX-2077.
//
// At start the latest release is read from the GitHub API (curl, a few seconds at most; silent when offline). When it
// is newer than this build the user is asked; on "update" the new AppImage is downloaded next to the running one,
// checked (AppImage header, size, SHA-256 when GitHub gives it), put in its place under the same name (one atomic
// rename) and started with the same arguments. Outside an AppImage it only says where to download.
#pragma once

namespace cyport::lnx {

// Returns normally when there is nothing to do, the user said no, or anything failed; does not return when the
// new version was installed and started.
void check_for_update(int argc, char** argv);

}  // namespace cyport::lnx

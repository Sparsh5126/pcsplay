// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// pcsplay: mouse capture for keyboard & mouse play. While captured, the cursor is hidden and held
// at the centre of the stream window, and on Windows relative movement is read from raw input,
// which bypasses pointer acceleration ("Enhance pointer precision").

#ifndef PCSPLAY_MOUSECAPTURE_H
#define PCSPLAY_MOUSECAPTURE_H

#include <QWindow>

// Starts (or refreshes, after the window moved or resized) holding the cursor at the window's
// centre. Returns true if raw input deltas will arrive through PcsMouseRawDelta; false means the
// caller must derive movement from cursor positions itself.
bool PcsMouseCaptureBegin(QWindow *window);

// Lets the cursor move freely again.
void PcsMouseCaptureEnd();

// For QWindow::nativeEvent: if message is a raw mouse movement, stores it and returns true.
bool PcsMouseRawDelta(void *message, int *dx, int *dy);

#endif // PCSPLAY_MOUSECAPTURE_H

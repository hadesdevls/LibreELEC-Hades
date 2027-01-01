#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Build a translation unit from the browser, listing and history code. Only
# the waits use a virtual clock. No server or live display is involved.
import sys
from pathlib import Path

root = Path(sys.argv[1]) / "xbmc"
window = (root / "windows/GUIMediaWindow.cpp").read_text()
account = (root / "PasswordManager.cpp").read_text()
smb = (root / "platform/posix/filesystem/SMBDirectory.cpp").read_text()
listing = (root / "filesystem/VirtualDirectory.cpp").read_text()
history = (root / "filesystem/DirectoryHistory.cpp").read_text()


def part(code, start, stop=None):
    if code.count(start) != 1:
        raise ValueError(f"Expected a unique source anchor: {start}")
    first = code.index(start)
    return code[first:] if stop is None else code[first:code.index(stop, first)]


def body(code, start):
    return part(code, start, "\n}\n") + "\n}\n"


def message(init):
    # Use the no-argument return path. Explicit folder activation stays in Kodi.
    head = part(init, "bool CGUIMediaWindow::OnMessage(", "  case GUI_MSG_CLICKED:")
    begin = part(init, "  case GUI_MSG_WINDOW_INIT:", "      if (m_vecItems->GetPath() == ")
    late = part(init[init.index(begin):],
                "      if (g_application.IsStopping())", "\n}\n")
    return head + begin + late + "\n}\n"


def directory(code):
    # The test has no library node to redirect the request to, and no excludes.
    load = part(code, "bool CGUIMediaWindow::GetDirectory(", "  CLog::Log(LOGDEBUG, "
                '"CGUIMediaWindow::GetDirectory (')
    load += part(code, "  // see if we can load", "    auto start = ")
    load += "    CFileItemList dirItems, nodeItems; bool viaNode = false;\n"
    load += part(code, "    if (!viaNode && !GetDirectoryItems(pathToUrl,",
                 "    // took over a second") + "\n  }\n"
    load += "  bool bHideParent = items.GetPath().empty();\n"
    load += part(code, "  if (!bHideParent)", "  int iWindow = GetID();")
    load += part(code, '  SetProperty("filter", useListing', "\n}\n") + "\n}\n"
    return load


def update(code):
    # Selection is restored after filtering. Skip icons, view states and sorting.
    load = part(code, "bool CGUIMediaWindow::Update(", "  if (URIUtils::IsLibraryFolder(")
    load += "  (void)updateFilterPath;\n"
    load += part(code, "  // if we're getting the root source", "  int iWindow = GetID();")
    load += part(code, "  // Filter and group the items if necessary", "\n}\n") + "\n}\n"
    return load


def generate():
    fixture = Path(__file__).with_name("video_share_test.cpp").read_text()
    bits = {
        "opening": part((root / "windows/GUIMediaWindow.h").read_text(),
                        "  int64_t m_mediaOpening", "  std::unique_ptr<CGUIViewState>"),
        "revision": part((root / "PasswordManager.h").read_text(), "  struct SmbVideoAccount;", "\n\nprivate:"),
        "account": part(account, "struct CPasswordManager::SmbVideoAccount", "bool CPasswordManager::IsURLSupported(") +
                   body(account, "void CPasswordManager::Clear()") +
                   body(account, "std::string CPasswordManager::GetLookupPath(") +
                   body(account, "std::string CPasswordManager::GetServerLookup("),
        "retry": part((root / "filesystem/IDirectory.h").read_text(),
                      "  bool CanRetryListing()", "\n  }") + "\n  }",
        "error": part(smb, "  smb.Call(context,\n           [&](SMBCCTX* c)\n           {\n             errno = 0;",
                      "\n  if (!dir)\n  {\n    // write error"),
        "listing": part(listing, "  // the listing owns all it uses:", "\n}\n"),
        "history": part(history, "const std::string& CDirectoryHistory::CPathHistoryItem::GetPath(",
                        "bool CDirectoryHistory::IsMusicSearchUrl(") +
                   body(history, "std::string CDirectoryHistory::preparePath("),
        "browser": body(window, "bool SameNavigationPath(")
                   + part(window, "struct CGUIMediaWindow::VideoShare", "CGUIMediaWindow::CGUIMediaWindow(")
                   + message(window) + directory(window) + update(window)
                   + body(window, "void CGUIMediaWindow::OnInitWindow(")
                   + body(window, "bool CGUIMediaWindow::GetDirectoryItems(")
                   + body(window, "void CGUIMediaWindow::ResendDeferredPathUpdates(")
                   + body(window, "bool CGUIMediaWindow::Refresh(")
                   + body(window, "void CGUIMediaWindow::SaveSelectedItemInHistory(")
                   + body(window, "void CGUIMediaWindow::RestoreSelectedItemFromHistory(")
                   + body(window, "int CGUIMediaWindow::GetFirstItemIndex("),
    }
    for key, source in bits.items():
        marker = "// @" + key + "@"
        if not source.strip() or fixture.count(marker) != 1:
            raise ValueError(f"Invalid test section: {key}")
        fixture = fixture.replace(marker, source.replace("std::chrono::steady_clock::now()", "Clock::now()"))
    sys.stdout.write(fixture)


if __name__ == "__main__":
    generate()

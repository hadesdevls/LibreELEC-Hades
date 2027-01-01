# SPDX-License-Identifier: GPL-2.0-or-later
"""What selecting and queueing a film of several versions does, taken from the source."""
import sys
from pathlib import Path


def piece(source, start, end="\n}\n"):
    assert source.count(start) == 1, start
    a = source.index(start)
    return source[a : source.index(end, a) + len(end)] + "\n"


def generate(kodi, out):
    def read(name):
        return (kodi / "xbmc" / name).read_text()

    classify = read("video/VideoFileItemClassify.cpp")
    select = read("video/guilib/VideoSelectActionProcessor.cpp")
    utils = read("video/guilib/VideoGUIUtils.cpp")
    (out / "classify.inc").write_text(
        piece(classify, "bool IsBrowsableFolder(") + piece(classify, "bool IsFilmOfVersions("))
    (out / "select.inc").write_text(
        piece(select, "Action CVideoSelectActionProcessor::GetDefaultAction()")
        + piece(select, "bool CVideoSelectActionProcessor::IsFor(")
        + piece(select, "Action CVideoSelectActionProcessor::ActionOfSettings()")
        + piece(select, "bool CVideoSelectActionProcessor::Process("))
    (out / "library.inc").write_text(piece(read("video/windows/GUIWindowVideoBase.cpp"),
                                           "bool CGUIWindowVideoBase::OnSelect("))
    (out / "rows.inc").write_text(piece(read("guilib/listproviders/DirectoryProvider.cpp"),
                                        "bool CDirectoryProvider::OnClick("))
    # its last part: the first half reads what the favourite does
    favourites = piece(read("favourites/GUIWindowFavourites.cpp"),
                       "  // video select action setting is for files and films", "\n  return FAVOURITES_UTILS")
    (out / "favourites.inc").write_text(favourites[: favourites.rindex("\n  // exec")])
    (out / "queue.inc").write_text(piece(utils, "void CAsyncGetItemsForPlaylist::GetItemsForPlaylist("))


if __name__ == "__main__":
    generate(Path(sys.argv[1]), Path(sys.argv[2]))

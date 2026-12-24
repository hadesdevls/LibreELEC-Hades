// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// kodi-log-finish <log>: Kodi has ended, and the last lines that it said may not be in its log yet, if it crashed or
// was killed while the disk was slow. They are in memory (LogQueue.h of Kodi, which this is built with), and this puts
// them at the end of the log. kodi.sh runs it before it makes the crash report, and kodi.service when Kodi has
// stopped. Kodi does the same when it starts again. Nothing happens if there are none, or if Kodi is still there.
#include "platform/linux/LogQueue.h"

int main(int count, char* words[])
{
  if (count != 2)
    return 2;
  CLogQueue::Finish(words[1]);
  return 0;
}

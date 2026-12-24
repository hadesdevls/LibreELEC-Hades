// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What WebRoom.cpp and WebSpeakers.cpp ask of Kodi, for sound_test.cpp
#pragma once

#include "application/ApplicationComponents.h"
#include "jobs/JobManager.h"

class CServiceBroker
{
public:
  static CJobManager* GetJobManager()
  {
    static CJobManager jobs;
    return &jobs;
  }
  static CApplicationComponents& GetAppComponents()
  {
    static CApplicationComponents components;
    return components;
  }
};

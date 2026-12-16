// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the job manager and of the loader of the GUI's large images (jobs/): the services they take
#include <memory>
class CJobManager;
class CGUIComponent;
class CTextureCache;
class CSettingsComponent;
class CWinSystemBase;
class CServiceBroker
{
public:
  static std::shared_ptr<CJobManager>& Jobs()
  {
    static std::shared_ptr<CJobManager> jobs;
    return jobs;
  }
  static void RegisterJobManager(std::shared_ptr<CJobManager> jobs) { Jobs() = std::move(jobs); }
  static void UnregisterJobManager() { Jobs().reset(); }
  static std::shared_ptr<CJobManager> GetJobManager() { return Jobs(); }
  static CGUIComponent* GetGUI();
  static std::shared_ptr<CTextureCache> GetTextureCache();
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent();
  static CWinSystemBase* GetWinSystem();
};

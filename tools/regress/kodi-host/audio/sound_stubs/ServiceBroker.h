// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// For sound_copy.cpp: what HadesSound.cpp calls of Kodi
#pragma once
namespace ActiveAE
{
class CActiveAE;
}
class CDataCacheCore;
extern ActiveAE::CActiveAE g_engine;
extern CDataCacheCore g_data;
struct CServiceBroker
{
  static ActiveAE::CActiveAE* GetActiveAE() { return &g_engine; }
  static CDataCacheCore& GetDataCacheCore() { return g_data; }
};

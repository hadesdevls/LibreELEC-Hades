// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// libcec_claim_test.cpp: a client of libCEC as Kodi sets it up (a recording device that makes itself the active
// source) on the adapter of fakecec.c, for a few seconds; then the logical address libCEC uses and the keys of the
// TV's remote that reached the client.
// usage: libcec_claim_test <libCEC log> <seconds>
// Output: "RESULT primary=<hex> keys=<n> open=<0|1>"
#include <libcec/cec.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

using namespace CEC;

static FILE *g_log;
static std::atomic<int> g_keys{0};

static void OnLog(void *, const cec_log_message *message)
{
  if (g_log)
  {
    fprintf(g_log, "%lld %d %s\n", (long long)message->time, (int)message->level, message->message);
    fflush(g_log);
  }
}

static void OnKey(void *, const cec_keypress *key)
{
  // a press is reported with no duration, its release with one
  if (key->keycode == CEC_USER_CONTROL_CODE_UP && key->duration == 0)
    g_keys++;
}

int main(int argc, char **argv)
{
  if (argc != 3)
  {
    fprintf(stderr, "usage: %s <libCEC log> <seconds>\n", argv[0]);
    return 2;
  }
  g_log = fopen(argv[1], "w");
  const int seconds = atoi(argv[2]);

  ICECCallbacks callbacks;
  callbacks.Clear();
  callbacks.logMessage = OnLog;
  callbacks.keyPress = OnKey;

  libcec_configuration configuration;
  configuration.Clear();
  configuration.clientVersion = LIBCEC_VERSION_CURRENT;
  snprintf(configuration.strDeviceName, sizeof(configuration.strDeviceName), "Kodi");
  configuration.deviceTypes.Add(CEC_DEVICE_TYPE_RECORDING_DEVICE);
  configuration.bActivateSource = 1;
  configuration.callbacks = &callbacks;

  ICECAdapter *adapter = CECInitialise(&configuration);
  if (!adapter)
  {
    printf("RESULT primary=F keys=0 open=0 (no libCEC)\n");
    return 1;
  }
  const bool open = adapter->Open("/dev/cec0", 5000);
  if (open)
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
  const cec_logical_addresses addresses = adapter->GetLogicalAddresses();
  printf("RESULT primary=%X keys=%d open=%d\n", (unsigned)addresses.primary, g_keys.load(), open ? 1 : 0);
  fflush(stdout);
  adapter->Close();
  CECDestroy(adapter);
  if (g_log)
    fclose(g_log);
  return open ? 0 : 1;
}

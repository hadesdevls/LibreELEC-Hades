// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// kodi_delay_test.cpp: Kodi's KODI::PYTHON::SetResolutionDelay() (xbmc/interfaces/python/HadesResolutionDelay.h) in the
// Python of the recipe embedded as Kodi embeds it: an interpreter of its own for each add-on (Py_NewInterpreter), the
// delay set as it starts, before the add-on runs. What is checked is the delay that socket.getaddrinfo() reads: the
// attribute of the module whose getaddrinfo() it calls (socket._socket.getaddrinfo.__self__, the _socket of that
// interpreter), as the socket module that an add-on imports afterwards has it. With "Fast name lookups for add-ons"
// on, Kodi sets nothing: 50, the default of Python3-9927; off, 0, and only in that interpreter. run-python.sh builds it
// into the build folder of Python and runs it by its whole path, which Python is told as the program's name: it then
// finds the library of that build as ./python does. Prints "ok:"/"FAIL:" lines and "<n> failed".
#include "HadesResolutionDelay.h"

#include <cstdio>

namespace
{
int failures = 0;

void Check(bool ok, const char* what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
  failures += ok ? 0 : 1;
}

// the delay that socket.getaddrinfo() of the interpreter of this thread reads, or -1
long Seen()
{
  PyObject* globals = PyDict_New();
  PyObject* value = nullptr;
  if (globals && PyDict_SetItemString(globals, "__builtins__", PyEval_GetBuiltins()) == 0)
  {
    PyObject* imported = PyRun_String("import socket", Py_file_input, globals, globals);
    if (imported)
      value = PyRun_String("socket._socket.getaddrinfo.__self__._hades_resolution_delay", Py_eval_input,
                           globals, globals);
    Py_XDECREF(imported);
  }
  long delay = value && PyLong_Check(value) ? PyLong_AsLong(value) : -1;
  if (!value)
    PyErr_Print();
  Py_XDECREF(value);
  Py_XDECREF(globals);
  return delay;
}
} // namespace

int main(int argc, char** argv)
{
  PyConfig config;
  PyConfig_InitPythonConfig(&config);
  config.install_signal_handlers = 0;
  const PyStatus named = argc > 0 ? PyConfig_SetBytesString(&config, &config.program_name, argv[0])
                                  : PyStatus_Error("no program name");
  const PyStatus started = PyStatus_Exception(named) ? named : Py_InitializeFromConfig(&config);
  PyConfig_Clear(&config);
  if (PyStatus_Exception(started))
  {
    std::printf("FAIL: Python does not start: %s\n1 failed\n", started.err_msg ? started.err_msg : "?");
    return 1;
  }
  PyThreadState* const mainState = PyThreadState_Get();
  Check(Seen() == 50, "Kodi's own interpreter: 50, the default of Python3-9927");

  // an add-on started with the setting on: Kodi sets nothing
  PyThreadState* const on = Py_NewInterpreter();
  Check(on && Seen() == 50, "an add-on started with the setting on: 50");

  // an add-on started with the setting off: 0 as its interpreter starts, before the add-on imports socket
  PyThreadState* const off = Py_NewInterpreter();
  Check(off && KODI::PYTHON::SetResolutionDelay(0), "the setting off: SetResolutionDelay(0) as the interpreter starts");
  Check(Seen() == 0, "... the socket module that the add-on imports afterwards: 0, the lookup before");

  PyThreadState_Swap(on);
  Check(Seen() == 50, "the add-on started before it with the setting on: still 50");
  PyThreadState* const later = Py_NewInterpreter();
  Check(later && Seen() == 50, "an add-on started after it with the setting on: 50");
  PyThreadState_Swap(mainState);
  Check(Seen() == 50, "Kodi's own interpreter: still 50");

  PyThreadState_Swap(off);
  Check(KODI::PYTHON::SetResolutionDelay(50) && Seen() == 50, "SetResolutionDelay(50): 50 again");
  Check(!PyErr_Occurred(), "no Python error left");

  PyThreadState_Swap(later);
  Py_EndInterpreter(later);
  PyThreadState_Swap(off);
  Py_EndInterpreter(off);
  PyThreadState_Swap(on);
  Py_EndInterpreter(on);
  PyThreadState_Swap(mainState);
  Check(Py_FinalizeEx() == 0, "Python ends");
  std::printf("%d failed\n", failures);
  return failures ? 1 : 0;
}

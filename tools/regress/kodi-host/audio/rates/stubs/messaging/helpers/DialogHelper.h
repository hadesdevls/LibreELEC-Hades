// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
#pragma once
#include "utils/Variant.h"

#include <cstdint>
namespace KODI::MESSAGING::HELPERS
{
enum class DialogResponse : int
{
  CHOICE_CANCELLED,
  CHOICE_YES,
  CHOICE_NO,
  CHOICE_CUSTOM,
};
DialogResponse ShowYesNoDialogText(
    CVariant heading, CVariant text, CVariant noLabel, CVariant yesLabel, uint32_t autoCloseTimeout);
} // namespace KODI::MESSAGING::HELPERS

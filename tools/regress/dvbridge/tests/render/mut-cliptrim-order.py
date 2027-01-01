# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# The previous clip selection, whose tie detection depended on the order of level 8 blocks.
PAIRS = [
  [
    "    unsigned below_target = 0, above_target = 0;\n    unsigned below_next = 0, above_next = 0;\n    bool unknown = false;",
    "    unsigned below_target = 0, above_target = 0;\n    bool unknown = false, below_twice = false, above_twice = false;"
  ],
  [
    "        } else if (target < want) {\n            if (!below || target > below_target) {\n                below = e;\n                below_l10 = target_l10;\n                below_next = below_target;\n                below_target = target;\n            } else if (target > below_next) {\n                below_next = target;\n            }\n        } else if (!above || target < above_target) {\n            above = e;\n            above_l10 = target_l10;\n            above_next = above_target;\n            above_target = target;\n        } else if (!above_next || target < above_next) {\n            above_next = target;\n        }",
    "        } else if (target < want) {\n            if (!below || target > below_target + 1) {\n                below = e;\n                below_l10 = target_l10;\n                below_target = target;\n                below_twice = false;\n            } else if (target + 1 >= below_target) {\n                below_twice = true;\n            }\n        } else if (!above || target + 1 < above_target) {\n            above = e;\n            above_l10 = target_l10;\n            above_target = target;\n            above_twice = false;\n        } else if (target <= above_target + 1) {\n            above_twice = true;\n        }"
  ],
  [
    "    /* The second nearest block on each side is enough to detect a tie to\n     * within one PQ code. Compare them only once the nearest is known. */\n    const bool below_twice = below_next && below_target - below_next <= 1;\n    const bool above_twice = above_next && above_next - above_target <= 1;\n    if (unknown || below_twice || above_twice)",
    "    if (unknown || below_twice || above_twice)"
  ]
]

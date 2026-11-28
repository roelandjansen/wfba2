// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where wfba2 keeps its settings and finds the rig files.
//

#pragma once

#include <stddef.h>

#define PATHS_MAX	512

//
// Settings
//

// $WFBA2_CONFIG_DIR, else $XDG_CONFIG_HOME/wfba2, else ~/.config/wfba2; created (0700)
int paths_config_dir(char *out, size_t size);
int paths_connections_file(char *out, size_t size);

//
// Rig files
//

// $WFBA2_RIG_DIR, else <exe>/../share/wfba2/rigs, else the source tree's
// third_party/libx6100_app/rigs next to build/; the first that has IC-7610.rig
int paths_rig_dir(char *out, size_t size);

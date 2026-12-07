// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where wfba2 keeps its settings and finds the rig files.
//

#include "app/paths.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

//
// mkdir -p for one directory and its parents, mode 0700
//

static int make_dirs(const char *path)
{
	char tmp[PATHS_MAX];
	size_t i;

	if (snprintf(tmp, sizeof(tmp), "%s", path) >= (int)sizeof(tmp))
		return -1;
	for (i = 1; tmp[i] != '\0'; i++) {
		if (tmp[i] != '/')
			continue;
		tmp[i] = '\0';
		if (mkdir(tmp, 0700) != 0 && errno != EEXIST)
			return -1;
		tmp[i] = '/';
	}
	if (mkdir(tmp, 0700) != 0 && errno != EEXIST)
		return -1;
	return 0;
}

int paths_config_dir(char *out, size_t size)
{
	const char *env = getenv("WFBA2_CONFIG_DIR");
	const char *xdg = getenv("XDG_CONFIG_HOME");
	const char *home = getenv("HOME");
	int n;

	if (env != NULL && env[0] != '\0')
		n = snprintf(out, size, "%s", env);
	else if (xdg != NULL && xdg[0] == '/')
		n = snprintf(out, size, "%s/wfba2", xdg);
	else if (home != NULL && home[0] != '\0')
		n = snprintf(out, size, "%s/.config/wfba2", home);
	else
		return -1;
	if (n < 0 || (size_t)n >= size)
		return -1;
	return make_dirs(out);
}

int paths_connections_file(char *out, size_t size)
{
	char dir[PATHS_MAX];
	int n;

	if (paths_config_dir(dir, sizeof(dir)) != 0)
		return -1;
	n = snprintf(out, size, "%s/connections.conf", dir);
	return (n < 0 || (size_t)n >= size) ? -1 : 0;
}

//
// The path of the running program (/proc/self/exe on Linux, _NSGetExecutablePath
// on macOS, which has no /proc)
//

static ssize_t exe_path(char *out, size_t size)
{
#ifdef __APPLE__
	uint32_t len = (uint32_t)size;

	if (_NSGetExecutablePath(out, &len) != 0)
		return -1;	/* buffer too small */
	return (ssize_t)strlen(out);
#else
	return readlink("/proc/self/exe", out, size - 1);
#endif
}

//
// The directory of the running program
//

static int exe_dir(char *out, size_t size)
{
	ssize_t n;
	char *slash;

	if (size < 2)
		return -1;
	n = exe_path(out, size - 1);
	if (n <= 0)
		return -1;
	out[n] = '\0';
	slash = strrchr(out, '/');
	if (slash == NULL)
		return -1;
	*slash = '\0';
	return 0;
}

static int has_rig_files(const char *dir)
{
	char probe[PATHS_MAX + 16];

	if (snprintf(probe, sizeof(probe), "%s/IC-7610.rig", dir) >= (int)sizeof(probe))
		return 0;
	return access(probe, R_OK) == 0;
}

int paths_rig_dir(char *out, size_t size)
{
	static const char *const C_CANDIDATES[] = {
		"%s/../share/wfba2/rigs",
		"%s/../../third_party/libx6100_app/rigs",	/* build/<variant>/wfba2 in the source tree */
	};
	const char *env = getenv("WFBA2_RIG_DIR");
	char dir[PATHS_MAX];
	size_t i;

	if (env != NULL && env[0] != '\0') {
		if (snprintf(out, size, "%s", env) >= (int)size)
			return -1;
		return has_rig_files(out) ? 0 : -1;
	}
	if (exe_dir(dir, sizeof(dir)) != 0)
		return -1;
	for (i = 0; i < sizeof(C_CANDIDATES) / sizeof(C_CANDIDATES[0]); i++) {
		int n = snprintf(out, size, C_CANDIDATES[i], dir);

		if (n > 0 && (size_t)n < size && has_rig_files(out))
			return 0;
	}
	return -1;
}

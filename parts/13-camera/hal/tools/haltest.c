// SPDX-License-Identifier: GPL-3.0-or-later
// Load the libcamera camera3 HAL like the provider does, and print its cameras.
#include <dlfcn.h>
#include <stdio.h>
#include <hardware/camera_common.h>

int main(int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : "libcamera-hal.so";
	void *h = dlopen(path, RTLD_NOW);
	if (!h) { printf("dlopen: %s\n", dlerror()); return 1; }
	camera_module_t *m = dlsym(h, HAL_MODULE_INFO_SYM_AS_STR);
	if (!m) { printf("no HMI\n"); return 1; }
	printf("module %s by %s, api 0x%x\n", m->common.name, m->common.author, m->common.module_api_version);
	if (m->init) printf("init: %d\n", m->init());
	int n = m->get_number_of_cameras();
	printf("cameras: %d\n", n);
	for (int i = 0; i < n; i++) {
		struct camera_info info = { 0 };
		int r = m->get_camera_info(i, &info);
		printf("camera %d: ret %d facing %d orientation %d device_version 0x%x\n", i, r, info.facing,
		       info.orientation, info.device_version);
	}
	return 0;
}

/* SPDX-License-Identifier: Apache-2.0 */
/* Minimal rild for the Passport: the same steps as hardware/ril/rild/rild.c (LineageOS 19.1) without the
 * multi-SIM and capability parts. Loads vendor.rild.libpath, starts libril's event loop, calls RIL_Init with
 * vendor.rild.libargs, registers the IRadio slot1 service, then
 * serves it from libril's HIDL thread pool (rilc_thread_pool, as rild.c does). Runs as user radio (init rc). */
#define RIL_SHLIB 1
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/system_properties.h>
#include <log/log.h>
#include <telephony/ril.h>

extern void RIL_startEventLoop(void);
extern void RIL_register(const RIL_RadioFunctions *callbacks);
extern void RIL_onRequestComplete(RIL_Token t, RIL_Errno e, void *response, size_t responselen);
extern void RIL_onUnsolicitedResponse(int unsolResponse, const void *data, size_t datalen);
extern void RIL_requestTimedCallback(RIL_TimedCallback callback, void *param, const struct timeval *relativeTime);
extern void RIL_onRequestAck(RIL_Token t);
extern void rilc_thread_pool(void);	/* libril: joins the HIDL thread pool that serves IRadio */

static struct RIL_Env s_env = {
	RIL_onRequestComplete,
	RIL_onUnsolicitedResponse,
	RIL_requestTimedCallback,
	RIL_onRequestAck,
};

int main(void)
{
	char lib[PROP_VALUE_MAX] = "", args[PROP_VALUE_MAX] = "";
	char *argv[32], *p, *save = NULL;
	int argc = 0;
	void *h;
	const RIL_RadioFunctions *(*init)(const struct RIL_Env *, int, char **);
	const RIL_RadioFunctions *funcs;

	__system_property_get("vendor.rild.libpath", lib);
	__system_property_get("vendor.rild.libargs", args);
	if (!lib[0]) {
		ALOGE("rild: vendor.rild.libpath not set");
		for (;;)
			sleep(0x7fffffff);
	}
	h = dlopen(lib, RTLD_NOW);
	if (!h) {
		ALOGE("rild: dlopen %s: %s", lib, dlerror());
		return 1;
	}
	RIL_startEventLoop();
	init = (const RIL_RadioFunctions *(*)(const struct RIL_Env *, int, char **))dlsym(h, "RIL_Init");
	if (!init) {
		ALOGE("rild: no RIL_Init in %s", lib);
		return 1;
	}
	argv[argc++] = "rild";
	for (p = strtok_r(args, " ", &save); p && argc < 31; p = strtok_r(NULL, " ", &save))
		argv[argc++] = p;
	argv[argc] = NULL;
	funcs = init(&s_env, argc, argv);
	ALOGI("rild: RIL_Init returned %p", funcs);
	if (!funcs)
		return 1;
	RIL_register(funcs);
	ALOGI("rild: RIL_register done, joining the HIDL thread pool");
	rilc_thread_pool();
	for (;;)
		sleep(0x7fffffff);
}

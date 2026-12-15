// SPDX-License-Identifier: GPL-3.0-or-later
// Minimal camera3 client: open camera 0 of a HAL module, stream YCbCr_420_888 into dma-heap buffers,
// save the last frame (NV12, planes back to back) to a file.
// Usage: cam3test HAL.so WIDTH HEIGHT FRAMES OUTFILE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <linux/dma-heap.h>
#include <hardware/camera3.h>

#define NBUF 4
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int done[1024];
static int bufStatus[1024];
static int notifyErrors;

static void on_result(const struct camera3_callback_ops *ops, const camera3_capture_result_t *r)
{
	(void)ops;
	pthread_mutex_lock(&mu);
	if (r->num_output_buffers > 0 && r->frame_number < 1024) {
		done[r->frame_number] = 1;
		bufStatus[r->frame_number] = r->output_buffers[0].status;
	}
	pthread_cond_broadcast(&cv);
	pthread_mutex_unlock(&mu);
}

static void on_notify(const struct camera3_callback_ops *ops, const camera3_notify_msg_t *m)
{
	(void)ops;
	if (m->type == CAMERA3_MSG_ERROR) {
		printf("notify error: frame %u code %d\n", m->message.error.frame_number, m->message.error.error_code);
		notifyErrors++;
	}
}

static const camera3_callback_ops_t cbs = { .process_capture_result = on_result, .notify = on_notify };

static void dev_status(const struct camera_module_callbacks *c, int id, int st) { (void)c; printf("device %d status %d\n", id, st); }
static void torch_status(const struct camera_module_callbacks *c, const char *id, int st) { (void)c; (void)id; (void)st; }
static const camera_module_callbacks_t mcbs = { .camera_device_status_change = dev_status,
						 .torch_mode_status_change = torch_status };

static double now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc < 6) { printf("usage: %s HAL.so W H FRAMES OUT\n", argv[0]); return 2; }
	unsigned w = atoi(argv[2]), h = atoi(argv[3]), frames = atoi(argv[4]);
	if (frames > 1000) frames = 1000;
	void *lib = dlopen(argv[1], RTLD_NOW);
	if (!lib) { printf("dlopen: %s\n", dlerror()); return 1; }
	camera_module_t *m = dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR);
	if (m->init) m->init();
	if (m->set_callbacks) m->set_callbacks(&mcbs);
	printf("cameras: %d\n", m->get_number_of_cameras());

	hw_device_t *hw = NULL;
	int ret = m->common.methods->open(&m->common, "0", &hw);
	if (ret || !hw) { printf("open: %d\n", ret); return 1; }
	camera3_device_t *d = (camera3_device_t *)hw;
	ret = d->ops->initialize(d, &cbs);
	printf("initialize: %d\n", ret);

	camera3_stream_t st = { .stream_type = CAMERA3_STREAM_OUTPUT, .width = w, .height = h,
				.format = HAL_PIXEL_FORMAT_YCbCr_420_888, .usage = GRALLOC_USAGE_SW_READ_OFTEN };
	camera3_stream_t *sts[1] = { &st };
	camera3_stream_configuration_t sc = { .num_streams = 1, .streams = sts, .operation_mode = 0 };
	ret = d->ops->configure_streams(d, &sc);
	printf("configure_streams %ux%u: %d (max_buffers %u usage 0x%x)\n", w, h, ret, st.max_buffers, st.usage);
	if (ret) return 1;

	const camera_metadata_t *settings = d->ops->construct_default_request_settings(d, CAMERA3_TEMPLATE_PREVIEW);
	printf("default settings: %p\n", (void *)settings);

	int heap = open("/dev/dma_heap/system", O_RDONLY | O_CLOEXEC);
	if (heap < 0) { printf("dma_heap: %s\n", strerror(errno)); return 1; }
	size_t len = (size_t)w * h * 3 / 2;
	len = (len + 4095) & ~4095UL;
	int fds[NBUF];
	native_handle_t *nh[NBUF];
	buffer_handle_t bh[NBUF];
	for (int i = 0; i < NBUF; i++) {
		struct dma_heap_allocation_data a = { .len = len, .fd_flags = O_RDWR | O_CLOEXEC };
		if (ioctl(heap, DMA_HEAP_IOCTL_ALLOC, &a)) { printf("alloc: %s\n", strerror(errno)); return 1; }
		fds[i] = a.fd;
		nh[i] = calloc(1, sizeof(native_handle_t) + sizeof(int));
		nh[i]->version = sizeof(native_handle_t);
		nh[i]->numFds = 1;
		nh[i]->numInts = 0;
		nh[i]->data[0] = fds[i];
		bh[i] = nh[i];
	}

	double t0 = now(), tFirst = 0;
	unsigned ok = 0;
	for (unsigned f = 0; f < frames; f++) {
		camera3_stream_buffer_t ob = { .stream = &st, .buffer = &bh[f % NBUF], .status = 0,
					       .acquire_fence = -1, .release_fence = -1 };
		camera3_capture_request_t rq = { .frame_number = f, .settings = f == 0 ? settings : NULL,
						 .num_output_buffers = 1, .output_buffers = &ob };
		ret = d->ops->process_capture_request(d, &rq);
		if (ret) { printf("request %u: %d\n", f, ret); break; }
		pthread_mutex_lock(&mu);
		struct timespec dl;
		clock_gettime(CLOCK_REALTIME, &dl);
		dl.tv_sec += 5;
		while (!done[f] && pthread_cond_timedwait(&cv, &mu, &dl) == 0)
			;
		int got = done[f], status = bufStatus[f];
		pthread_mutex_unlock(&mu);
		if (!got) { printf("frame %u: timeout\n", f); break; }
		if (f == 0) tFirst = now() - t0;
		if (status == CAMERA3_BUFFER_STATUS_OK) ok++;
		if (status == CAMERA3_BUFFER_STATUS_OK && (f % 10 == 9 || f < 3)) {
			uint8_t *p = mmap(NULL, len, PROT_READ, MAP_SHARED, fds[f % NBUF], 0);
			if (p != MAP_FAILED) {
				unsigned long sum = 0, n = 0;
				for (size_t i = 0; i < (size_t)w * h; i += 97, n++) sum += p[i];
				printf("frame %u: mean Y %.1f\n", f, sum / (double)n);
				munmap(p, len);
			}
		}
		else printf("frame %u: buffer status %d\n", f, status);
	}
	double t = now() - t0;
	printf("frames ok %u of %u, first after %.2f s, %.1f fps after it, notify errors %d\n", ok, frames, tFirst,
	       frames > 1 ? (frames - 1) / (t - tFirst) : 0.0, notifyErrors);

	if (ok) {
		int last = (frames - 1) % NBUF;
		uint8_t *p = mmap(NULL, len, PROT_READ, MAP_SHARED, fds[last], 0);
		if (p != MAP_FAILED) {
			FILE *o = fopen(argv[5], "wb");
			fwrite(p, 1, (size_t)w * h * 3 / 2, o);
			fclose(o);
			unsigned long sum = 0;
			for (size_t i = 0; i < (size_t)w * h; i += 97) sum += p[i];
			printf("saved %s, mean Y %.1f\n", argv[5], sum / (double)((size_t)w * h / 97 + 1));
			munmap(p, len);
		}
	}
	d->common.close(&d->common);
	return 0;
}

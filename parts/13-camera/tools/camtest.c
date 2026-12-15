/* Passport camera test: media links sensor -> csiphy0 -> csid0 -> ispif0 -> vfe0_rdi0, 2096x1560 SRGGB10 on every
 * pad, sensor test pattern, capture N frames from msm_vfe0_video0 (RDI, packed RAW10 'pRAA'), save the last one.
 * Usage: camtest PATTERN FRAMES OUTFILE [EXPOSURE_LINES [GAIN_CODE [VBLANK_LINES]]]   (PATTERN 0 off, 2 colour bars)
 * Prints the 10-bit mean and 1/50/99 percentiles of the saved frame. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <linux/media.h>
#include <linux/v4l2-subdev.h>
#include <linux/videodev2.h>
#include <linux/media-bus-format.h>

#define W 2096
#define H 1560
static int mfd;
struct ent { unsigned id; char name[32]; };
static struct ent ents[64]; static int nents;

static unsigned ent_id(const char *pfx)
{
	for (int i = 0; i < nents; i++) if (!strncmp(ents[i].name, pfx, strlen(pfx))) return ents[i].id;
	printf("entity %s not found\n", pfx); exit(2);
}
static int node_open(const char *name)	/* /dev/v4l-subdevN or /dev/videoN by sysfs name */
{
	static const char *const kind[] = { "v4l-subdev", "video" };
	char p[128], n[64];
	for (int k = 0; k < 2; k++)
		for (int i = 0; i < 64; i++) {
			snprintf(p, sizeof p, "/sys/class/video4linux/%s%d/name", kind[k], i);
			int fd = open(p, O_RDONLY);
			if (fd < 0) continue;
			int r = read(fd, n, sizeof n - 1); close(fd);
			if (r <= 0) continue;
			n[r] = 0; n[strcspn(n, "\n")] = 0;
			if (strncmp(n, name, strlen(name))) continue;
			snprintf(p, sizeof p, "/dev/%s%d", kind[k], i);
			fd = open(p, O_RDWR);
			if (fd < 0) { perror(p); exit(2); }
			return fd;
		}
	printf("node %s not found\n", name); exit(2);
}
static void mlink(const char *a, int ap, const char *b, int bp)
{
	struct media_link_desc l = { 0 };
	l.source.entity = ent_id(a); l.source.index = ap; l.sink.entity = ent_id(b); l.sink.index = bp;
	l.flags = MEDIA_LNK_FL_ENABLED;
	int r = ioctl(mfd, MEDIA_IOC_SETUP_LINK, &l);
	printf("link %s:%d -> %s:%d %s\n", a, ap, b, bp, r ? strerror(errno) : "ok");
}
static void sfmt(const char *name, int pad)
{
	int fd = node_open(name);
	struct v4l2_subdev_format f = { .which = V4L2_SUBDEV_FORMAT_ACTIVE, .pad = pad };
	f.format.width = W; f.format.height = H; f.format.code = MEDIA_BUS_FMT_SRGGB10_1X10; f.format.field = V4L2_FIELD_NONE;
	int r = ioctl(fd, VIDIOC_SUBDEV_S_FMT, &f);
	printf("fmt %s:%d %s -> %ux%u code %#x\n", name, pad, r ? strerror(errno) : "ok", f.format.width, f.format.height, f.format.code);
	close(fd);
}
int main(int ac, char **av)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	int pat = ac > 1 ? atoi(av[1]) : 2, nfr = ac > 2 ? atoi(av[2]) : 5;
	const char *out = ac > 3 ? av[3] : "/data/local/tmp/cam/frame.raw";
	mfd = open("/dev/media0", O_RDWR); if (mfd < 0) { perror("media0"); return 1; }
	struct media_entity_desc e = { 0 };
	for (e.id = MEDIA_ENT_ID_FLAG_NEXT; !ioctl(mfd, MEDIA_IOC_ENUM_ENTITIES, &e) && nents < 64; e.id |= MEDIA_ENT_ID_FLAG_NEXT) {
		ents[nents].id = e.id; snprintf(ents[nents].name, 32, "%s", e.name); nents++;
	}
	printf("%d entities; sensor id %u\n", nents, ent_id("imx135"));
	mlink("msm_csiphy0", 1, "msm_csid0", 0);
	mlink("msm_csid0", 1, "msm_ispif0", 0);
	mlink("msm_ispif0", 1, "msm_vfe0_rdi0", 0);
	sfmt("imx135", 0); sfmt("msm_csiphy0", 0); sfmt("msm_csid0", 0); sfmt("msm_ispif0", 0); sfmt("msm_vfe0_rdi0", 0);
	int sfd = node_open("imx135");
	struct v4l2_control c = { .id = V4L2_CID_TEST_PATTERN, .value = pat };
	printf("test pattern %d: %s\n", pat, ioctl(sfd, VIDIOC_S_CTRL, &c) ? strerror(errno) : "ok");
	if (ac > 6) {	/* vertical blanking first: it sets the exposure limit */
		struct v4l2_control x = { .id = V4L2_CID_VBLANK, .value = atoi(av[6]) };
		printf("vblank %d: %s\n", x.value, ioctl(sfd, VIDIOC_S_CTRL, &x) ? strerror(errno) : "ok");
	}
	if (ac > 4) {
		struct v4l2_control x = { .id = V4L2_CID_EXPOSURE, .value = atoi(av[4]) };
		printf("exposure %d: %s\n", x.value, ioctl(sfd, VIDIOC_S_CTRL, &x) ? strerror(errno) : "ok");
	}
	if (ac > 5) {
		struct v4l2_control x = { .id = V4L2_CID_ANALOGUE_GAIN, .value = atoi(av[5]) };
		printf("gain %d: %s\n", x.value, ioctl(sfd, VIDIOC_S_CTRL, &x) ? strerror(errno) : "ok");
	}
	int vfd = node_open("msm_vfe0_video0");
	struct v4l2_format f = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE };
	f.fmt.pix_mp.width = W; f.fmt.pix_mp.height = H; f.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_SRGGB10P;
	f.fmt.pix_mp.num_planes = 1; f.fmt.pix_mp.field = V4L2_FIELD_NONE;
	if (ioctl(vfd, VIDIOC_S_FMT, &f)) { printf("S_FMT %s\n", strerror(errno)); return 1; }
	printf("video fmt %ux%u stride %u size %u\n", f.fmt.pix_mp.width, f.fmt.pix_mp.height,
	       f.fmt.pix_mp.plane_fmt[0].bytesperline, f.fmt.pix_mp.plane_fmt[0].sizeimage);
	struct v4l2_requestbuffers rb = { .count = 3, .type = f.type, .memory = V4L2_MEMORY_MMAP };
	if (ioctl(vfd, VIDIOC_REQBUFS, &rb)) { printf("REQBUFS %s\n", strerror(errno)); return 1; }
	void *mem[8]; unsigned len[8];
	for (unsigned i = 0; i < rb.count; i++) {
		struct v4l2_plane pl[1] = { 0 }; struct v4l2_buffer b = { .index = i, .type = f.type, .memory = V4L2_MEMORY_MMAP, .length = 1, .m.planes = pl };
		if (ioctl(vfd, VIDIOC_QUERYBUF, &b)) { printf("QUERYBUF %s\n", strerror(errno)); return 1; }
		len[i] = pl[0].length; mem[i] = mmap(0, len[i], PROT_READ, MAP_SHARED, vfd, pl[0].m.mem_offset);
		if (mem[i] == MAP_FAILED) { perror("mmap"); return 1; }
		if (ioctl(vfd, VIDIOC_QBUF, &b)) { printf("QBUF %s\n", strerror(errno)); return 1; }
	}
	int t = f.type;
	if (ioctl(vfd, VIDIOC_STREAMON, &t)) { printf("STREAMON %s\n", strerror(errno)); return 1; }
	printf("streaming, %u buffers\n", rb.count);
	int got = 0;
	for (int k = 0; k < nfr; k++) {
		struct pollfd p = { .fd = vfd, .events = POLLIN };
		if (poll(&p, 1, 3000) <= 0) { printf("frame %d: timeout\n", k); break; }
		struct v4l2_plane pl[1] = { 0 }; struct v4l2_buffer b = { .type = f.type, .memory = V4L2_MEMORY_MMAP, .length = 1, .m.planes = pl };
		if (ioctl(vfd, VIDIOC_DQBUF, &b)) { printf("DQBUF %s\n", strerror(errno)); break; }
		printf("frame %d: buf %u seq %u bytes %u\n", k, b.index, b.sequence, pl[0].bytesused);
		if (k == nfr - 1) {
			const unsigned char *m = mem[b.index];
			unsigned int hist[1024] = { 0 }, n = 0, i, acc = 0, p1 = 0, p50 = 0, p99 = 0;
			unsigned long long sum = 0;
			int o = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0644);

			write(o, m, pl[0].bytesused); close(o); got = 1;
			for (unsigned int y = 0; y < H; y += 3)	/* every 3rd line, every 7th RAW10 group, all 4 pixels */
				for (unsigned int g = 0; g < W / 4; g += 7)
					for (unsigned int k = 0; k < 4; k++) {
						const unsigned char *q = m + y * f.fmt.pix_mp.plane_fmt[0].bytesperline + g * 5;
						unsigned int v = q[k] << 2 | ((q[4] >> (2 * k)) & 3);

						hist[v]++; sum += v; n++;
					}
			for (i = 0; i < 1024 && n; i++) {
				acc += hist[i];
				if (!p1 && acc >= n / 100) p1 = i ? i : 1;
				if (!p50 && acc >= n / 2) p50 = i;
				if (!p99 && acc >= n - n / 100) p99 = i;
			}
			printf("stats: mean %llu p1 %u p50 %u p99 %u (of 1023)\n", n ? sum / n : 0, p1, p50, p99);
		}
		ioctl(vfd, VIDIOC_QBUF, &b);
	}
	ioctl(vfd, VIDIOC_STREAMOFF, &t);
	c.value = 0; ioctl(sfd, VIDIOC_S_CTRL, &c);
	printf(got ? "saved %s\n" : "no frame saved\n", out);
	return !got;
}
__attribute__((visibility("default"))) void __libc_init(void *, void (*)(void), int (*)(int, char **, char **), void *);
static void *arr[8];
void start_c(void *sp) { arr[0]=arr[1]=arr[2]=0; struct { void *a, *b, *c, *d; } st = { arr, arr, arr, 0 }; __libc_init(sp, 0, (int (*)(int, char **, char **))main, &st); }
__asm__(".globl _start\n.thumb_func\n_start: mov r0,sp\n bl start_c\n");

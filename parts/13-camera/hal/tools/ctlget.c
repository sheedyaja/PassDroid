/* Print EXPOSURE, ANALOGUE_GAIN, VBLANK (value and range) of a V4L2 subdev. */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <linux/videodev2.h>
int main(int argc, char **argv)
{
	unsigned ids[] = { V4L2_CID_EXPOSURE, V4L2_CID_ANALOGUE_GAIN, V4L2_CID_VBLANK };
	const char *names[] = { "exposure", "gain", "vblank" };
	int fd = open(argv[1], O_RDWR);
	if (fd < 0) { perror("open"); return 1; }
	for (int i = 0; i < 3; i++) {
		struct v4l2_queryctrl q = { .id = ids[i] };
		struct v4l2_control c = { .id = ids[i] };
		if (ioctl(fd, VIDIOC_QUERYCTRL, &q) || ioctl(fd, VIDIOC_G_CTRL, &c)) { printf("%s: none\n", names[i]); continue; }
		printf("%s: %d [%d..%d]\n", names[i], c.value, q.minimum, q.maximum);
	}
	return 0;
}

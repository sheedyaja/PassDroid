#!/bin/bash
bash /h/mkcross.sh
cd /h/src && rm -rf /b/build && meson setup /b/build --cross-file /h/cross.ini --wrap-mode=nodownload \
  -Dandroid=enabled -Dandroid_platform=generic -Dpipelines=simple -Dipas=softisp \
  -Dv4l2=false -Dcam=disabled -Dqcam=disabled -Dgstreamer=disabled -Dpycamera=disabled -Dlc-compliance=disabled \
  -Dtest=false -Ddocumentation=disabled -Dudev=disabled -Dtracing=disabled -Dwerror=false \
  -Dbuildtype=release -Db_ndebug=true -Dprefix=/vendor -Dlibdir=lib "$@"

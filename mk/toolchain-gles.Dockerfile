# The launcher's toolchain image (bullseye, GCC 10, glibc 2.31) plus what Flycastrophe's build needs on top
# (mk/build-flycastrophe-core.sh): cmake 3.22 or newer (bullseye has 3.18), and the Khronos GLES/EGL headers. Headers
# only, copied out to /opt/gles so the cross compiler sees them and nothing else of the host's /usr/include; the core
# links no GL library, it calls what Diatom's context hands it.
FROM localhost/tortos-toolchain
RUN apt-get -o Acquire::Check-Valid-Until=false update \
 && apt-get install -y --no-install-recommends python3 python3-pip python3-setuptools ninja-build libgles-dev libegl-dev \
 && mkdir -p /opt/gles/include && cp -r /usr/include/GLES2 /usr/include/GLES3 /usr/include/EGL /usr/include/KHR /opt/gles/include/ \
 && rm -rf /var/lib/apt/lists/* && pip3 install --no-cache-dir 'cmake==3.27.9'

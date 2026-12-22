# The launcher's toolchain image with the GLES headers and cmake (mk/toolchain-gles.Dockerfile) plus what the video
# player's libraries need on top (mk/build-video-libs.sh): meson for six of them, and a host compiler, nasm, SDL2 and
# ALSA for the desktop build of the same player that the tests run.
FROM localhost/tortos-toolchain-gles
RUN apt-get -o Acquire::Check-Valid-Until=false update \
 && apt-get install -y --no-install-recommends pkg-config xz-utils bzip2 patch file gcc g++ nasm \
      libsdl2-dev libasound2-dev \
 && rm -rf /var/lib/apt/lists/* \
 && pip3 install --no-cache-dir meson==1.8.5 jinja2==3.1.6 markupsafe==3.0.2

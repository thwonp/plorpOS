# The launcher's toolchain image (bullseye, GCC 10, glibc 2.31, apt from a fixed snapshot) plus what arqN64's build
# needs on top (mk/build-arqn64-core.sh): a host C/C++ compiler, because the build compiles its own shader tools
# (glslang, arqulators-spirv) and runs them. The core is cross-compiled with the image's aarch64 GCC.
FROM localhost/tortos-toolchain
RUN apt-get -o Acquire::Check-Valid-Until=false update \
 && apt-get install -y --no-install-recommends g++ libc6-dev \
 && rm -rf /var/lib/apt/lists/*

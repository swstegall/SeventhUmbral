# Windows XP cross build environment for the launcher (i686 mingw-w64, msvcrt).
# The digest is the multi-arch index, so it resolves on amd64 and arm64 hosts.
FROM debian:bookworm-slim@sha256:e67eeead736ff7bbe258ef088bff683635c561b1fcfefad0806c1df4ab49ce0e

RUN apt-get update \
	&& apt-get install -y --no-install-recommends \
		binutils-mingw-w64-i686 \
		ca-certificates \
		cmake \
		g++-mingw-w64-i686-posix \
		gcc-mingw-w64-i686-posix \
		ninja-build \
		nsis \
		patch \
		python3 \
		zip \
	&& rm -rf /var/lib/apt/lists/*

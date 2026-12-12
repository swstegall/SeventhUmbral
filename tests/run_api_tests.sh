#!/usr/bin/env bash
# Builds launcher/api against mbedTLS in a Linux container and runs its tests.
#
#   tests/run_api_tests.sh                   unit, mock HTTP and TLS server tests
#   tests/run_api_tests.sh e2e <apiUrl>      against a freshly started Bahamut auth server
#   tests/run_api_tests.sh get <url> [args]  one GET through the client transport
#
# DOCKER_ARGS adds "docker run" options, such as --network container:<name> so that
# 127.0.0.1 reaches a server in another container.
set -euo pipefail

MBEDTLS_VERSION=2.28.10
MBEDTLS_SHA256=19e5b81fdac0fe22009b9e2bdcd52d7dcafbf62bc67fc59cf0a76b5b5540d149
IMAGE=debian:bookworm-slim@sha256:e67eeead736ff7bbe258ef088bff683635c561b1fcfefad0806c1df4ab49ce0e

if [ "${API_TESTS_IN_CONTAINER:-}" != 1 ]; then
	root=$(cd "$(dirname "$0")/.." && pwd)
	# shellcheck disable=SC2086
	exec docker run --rm ${DOCKER_ARGS:-} -e API_TESTS_IN_CONTAINER=1 \
		-v "$root":/src:ro "$IMAGE" bash /src/tests/run_api_tests.sh "$@"
fi

mode=${1:-all}
[ $# -gt 0 ] && shift
work=/tmp/api-tests
mkdir -p "$work"

quiet() {
	"$@" >"$work/step.log" 2>&1 || { cat "$work/step.log"; exit 1; }
}

export DEBIAN_FRONTEND=noninteractive
# A stalled mirror connection otherwise hangs apt for a very long time.
apt="apt-get -o Acquire::Retries=5 -o Acquire::http::Timeout=20"
quiet $apt update
quiet $apt install -y --no-install-recommends \
	g++ cmake make curl bzip2 ca-certificates openssl python3 faketime

cd "$work"
quiet curl -fsSL -o mbedtls.tar.bz2 \
	"https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-$MBEDTLS_VERSION/mbedtls-$MBEDTLS_VERSION.tar.bz2"
echo "$MBEDTLS_SHA256  mbedtls.tar.bz2" | sha256sum -c -
tar -xjf mbedtls.tar.bz2
quiet cmake -S "mbedtls-$MBEDTLS_VERSION" -B mbedtls-build \
	-DCMAKE_BUILD_TYPE=Release -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF
quiet cmake --build mbedtls-build -j"$(nproc)"

g++ -std=c++11 -O1 -g -Wall -Wextra -Werror \
	-fsanitize=address,undefined -fno-sanitize-recover=all \
	-I/src/launcher/api -I"mbedtls-$MBEDTLS_VERSION/include" \
	/src/launcher/api/*.cpp /src/tests/api_tests.cpp \
	mbedtls-build/library/libmbedtls.a mbedtls-build/library/libmbedx509.a \
	mbedtls-build/library/libmbedcrypto.a \
	-o "$work/api_tests"

case "$mode" in
e2e | get)
	exec ./api_tests "$mode" "$@"
	;;
all) ;;
*)
	echo "unknown mode: $mode" >&2
	exit 2
	;;
esac

certs=$work/certs
mkdir -p "$certs" trusted
cd "$certs"

make_ca() {
	openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes \
		-keyout "$1.key" -out "$1.pem" -days 30 -subj "/CN=$2" \
		-addext basicConstraints=critical,CA:TRUE -addext keyUsage=critical,keyCertSign 2>/dev/null
}

# make_leaf <name> <dns name> <not before> <not after>
make_leaf() {
	openssl req -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes \
		-keyout "$1.key" -out "$1.csr" -subj "/CN=$2" 2>/dev/null
	mkdir -p "ca-$1"
	: >"ca-$1/index.txt"
	cat >"ca-$1/ca.cnf" <<-EOF
		[ca]
		default_ca = test
		[test]
		database = ca-$1/index.txt
		new_certs_dir = ca-$1
		certificate = ca.pem
		private_key = ca.key
		default_md = sha256
		rand_serial = yes
		policy = any
		x509_extensions = leaf
		[any]
		commonName = supplied
		[leaf]
		basicConstraints = CA:FALSE
		subjectAltName = DNS:$2
	EOF
	openssl ca -batch -notext -config "ca-$1/ca.cnf" -startdate "$3" -enddate "$4" \
		-in "$1.csr" -out "$1.pem" 2>/dev/null
}

stamp() {
	date -u -d "$1" +%Y%m%d%H%M%SZ
}

make_ca ca "api test root"
make_leaf good localhost "$(stamp '-1 day')" "$(stamp '+20 days')"
make_leaf expired localhost "$(stamp '-20 days')" "$(stamp '-1 day')"
make_leaf wrongname wrong.test "$(stamp '-1 day')" "$(stamp '+20 days')"
cd "$work"
cp api_tests certs/ca.pem trusted/
mv trusted/ca.pem trusted/cacert.pem

python3 -I /src/tests/mock_server.py "$certs" >mock.log 2>&1 &
mock=$!
trap 'kill $mock 2>/dev/null || true' EXIT
for _ in $(seq 50); do
	grep -q ready mock.log && break
	sleep 0.1
done
grep -q ready mock.log || { cat mock.log; exit 1; }

# Proves the TLS 1.1 listener works, so the client refusing it means something.
openssl s_client -connect 127.0.0.1:18446 -tls1_1 -cipher DEFAULT:@SECLEVEL=0 </dev/null 2>/dev/null |
	grep -q -E "Protocol *: TLSv1.1" || { echo "TLS 1.1 listener is not working" >&2; exit 1; }

status=0
./api_tests unit || status=1
./trusted/api_tests mock-trusted || status=1
./api_tests mock-untrusted || status=1
FAKETIME_DONT_FAKE_MONOTONIC=1 ASAN_OPTIONS=verify_asan_link_order=0 \
	faketime '2001-01-01 00:00:00' ./trusted/api_tests mock-clock || status=1
exit $status

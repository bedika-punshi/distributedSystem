#!/usr/bin/env bash
# Creates a private CA and one server certificate for development.
#   scripts/gen_dev_certs.sh [output directory, default ./certs] [extra DNS names...]
# Do not use these files in production.
set -euo pipefail
out="${1:-$(cd "$(dirname "$0")/.." && pwd)/certs}"
shift || true
mkdir -p "$out"
cd "$out"

names="DNS:localhost,IP:127.0.0.1,DNS:grpc_server,DNS:node1,DNS:node2,DNS:node3,DNS:node4,DNS:node5"
for name in "$@"; do names="$names,DNS:$name"; done

openssl req -x509 -newkey rsa:2048 -nodes -days 365 -subj "/CN=blobstore dev CA" \
  -keyout ca.key -out ca.pem \
  -addext "basicConstraints=critical,CA:TRUE" 2>/dev/null
openssl req -newkey rsa:2048 -nodes -subj "/CN=blobstore" \
  -keyout server.key -out server.csr 2>/dev/null
printf 'subjectAltName=%s\nbasicConstraints=CA:FALSE\n' "$names" > server.ext
openssl x509 -req -in server.csr -CA ca.pem -CAkey ca.key -CAcreateserial \
  -days 365 -extfile server.ext -out server.pem 2>/dev/null
rm -f server.csr server.ext ca.srl
chmod 600 ca.key server.key
echo "wrote ca.pem, server.pem and server.key to $out"

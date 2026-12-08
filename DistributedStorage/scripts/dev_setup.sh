#!/usr/bin/env bash
# Creates .env with random tokens and a development certificate, once.
set -euo pipefail
cd "$(dirname "$0")/.."
if [ -f .env ]; then
  echo ".env already exists, leaving it alone"
else
  (umask 077
   sed -e "s/^AUTH_TOKEN=.*/AUTH_TOKEN=$(openssl rand -hex 32)/" \
       -e "s/^NODE_AUTH_TOKEN=.*/NODE_AUTH_TOKEN=$(openssl rand -hex 32)/" \
       .env.example > .env)
  echo "wrote .env"
fi
[ -f certs/server.pem ] || scripts/gen_dev_certs.sh

#!/usr/bin/env bash
# The rooted BlackBerry over SSH (docs/ROOT-LEAP.md): BB10's OpenSSH 6.2 needs the old algorithms.
#
#   tools/bb10-ssh.sh <command>            run it on the phone as root
#   tools/bb10-ssh.sh scp <local> <remote> copy a file to the phone
#
#   MEGLER_BB10_HOST  the phone's address (192.168.31.169)
#   MEGLER_BB10_KEY   the root key (C:/Users/User/megler-bb10-root/autoroot/id_rsa4x; copied with mode 600 where ssh
#                     wants it, build/bb10-key)
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
HOST="${MEGLER_BB10_HOST:-192.168.31.169}"
SRC_KEY="${MEGLER_BB10_KEY:-C:/Users/User/megler-bb10-root/autoroot/id_rsa4x}"
KEY="$ROOT/build/bb10-key"
mkdir -p "$ROOT/build"
[ -f "$KEY" ] || { cp "$SRC_KEY" "$KEY" && chmod 600 "$KEY"; }
O=(-i "$KEY" -o KexAlgorithms=diffie-hellman-group14-sha1 -o Ciphers=aes128-ctr -o MACs=hmac-sha1 -o HostKeyAlgorithms=+ssh-rsa
   -o PubkeyAcceptedAlgorithms=+ssh-rsa -o StrictHostKeyChecking=accept-new -o UserKnownHostsFile="$ROOT/build/bb10-known_hosts" -o ConnectTimeout=15)
if [ "${1:-}" = scp ]; then
  scp -q "${O[@]}" "$2" "root@$HOST:$3"
else
  ssh "${O[@]}" "root@$HOST" "$@"
fi

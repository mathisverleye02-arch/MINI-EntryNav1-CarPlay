#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
bin=$(mktemp)
trap 'rm -f -- "$bin"' EXIT
cc -std=c11 -O2 -Wall -Wextra -Werror test-carplay.c entrynav.c -o "$bin"
"$bin"
cc -std=c11 -O2 -Wall -Wextra -Werror test-wired.c entrynav.c -o "$bin"
"$bin"
cc -std=c11 -O2 -Wall -Wextra -Werror test-iap2.c entrynav.c -o "$bin"
"$bin"
cc -std=c11 -O2 -Wall -Wextra -Werror test-identify.c -o "$bin"
"$bin"
cc -std=c11 -O2 -Wall -Wextra -Werror test-rtsp-stream.c -o "$bin"
"$bin"

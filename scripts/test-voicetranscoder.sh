#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
# Builds tests/voicetranscoder with the Sailfish SDK (i486) and runs it there (sb2, no device): the
# voice messages' AAC step with the SDK's own encoder in place of the phone's droidaenc, and its
# Opus fallback. GStreamer's plugins are installed into the target for the test only.
set -eu
SFOS=${SFOS_VERSION:-5.1.0.11}
IMAGE=harbour-threesea-sdk:$SFOS
ROOT=$(cd "$(dirname "$0")/.." && pwd)
docker run --rm -i -e SFOS="$SFOS" -v "$ROOT:/src:ro" "$IMAGE" sh -euc '
    T=SailfishOS-$SFOS-i486
    sb2 -t $T -m sdk-install -R zypper --non-interactive in -y gstreamer1.0-devel \
        gstreamer1.0-plugins-base-devel gstreamer1.0-plugins-base gstreamer1.0-plugins-good >&2
    B=$HOME/build; mkdir -p $B/tests $B/bridge
    cp -r /src/tests/voicetranscoder $B/tests/; cp /src/bridge/voicetranscoder.* $B/bridge/
    cd $B/tests/voicetranscoder && sb2 -t $T qmake >/dev/null && sb2 -t $T make -s >/dev/null 2>&1 || sb2 -t $T make
    # A registry of its own, built in-process (no helper to fork under sb2).
    GST_REGISTRY=$B/gst-registry.bin GST_REGISTRY_FORK=no GST_DEBUG=${GST_DEBUG:-1} \
        sb2 -t $T ./voicetranscoder-test'

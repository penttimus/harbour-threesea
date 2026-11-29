# SPDX-License-Identifier: AGPL-3.0-only
# The voice messages' AAC step (Full): the pipeline, its sanity check and the Opus fallback.
# Built and run by scripts/test-voicetranscoder.sh.
TARGET = voicetranscoder-test
QT = core
CONFIG += c++14 link_pkgconfig console
PKGCONFIG += gstreamer-1.0 gstreamer-app-1.0
INCLUDEPATH += ../../bridge
SOURCES += main.cpp ../../bridge/voicetranscoder.cpp
HEADERS += ../../bridge/voicetranscoder.h

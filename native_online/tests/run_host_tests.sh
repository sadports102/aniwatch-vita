#!/bin/sh
set -eu
cc -std=c11 -O2 tests/test_catalogue.c -o /tmp/test_catalogue_stage2
/tmp/test_catalogue_stage2
cc -std=c11 -O2 tests/test_anilight.c -o /tmp/test_anilight_stage2
/tmp/test_anilight_stage2
cc -std=c11 -O2 $(pkg-config --cflags libcurl) tests/test_anilight_api.c $(pkg-config --libs libcurl) -o /tmp/test_anilight_api_stage2
/tmp/test_anilight_api_stage2

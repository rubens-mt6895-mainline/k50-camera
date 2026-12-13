#!/bin/bash
cd /opt/goodixta || exit 1
runuser -u k50 -- ./bin/ta_host.v181 ./ta/goodixfp.ta 2>&1 | head -40

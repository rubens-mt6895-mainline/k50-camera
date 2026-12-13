#!/bin/bash
# deploy v188 + dry auth (no press) to confirm the threshold knob
set -u
scp -O -i /root/.ssh/k50_key -o StrictHostKeyChecking=no \
  /mnt/d/K50-Debian/out/ta_host.v188 \
  root@10.140.181.68:/opt/goodixta/bin/ta_host.v188
ssh -i /root/.ssh/k50_key -o StrictHostKeyChecking=no root@10.140.181.68 'md5sum /opt/goodixta/bin/ta_host.v188'

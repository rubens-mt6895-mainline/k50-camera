#!/bin/bash
cp -a /root/aspbk/asp_template_features_0_7.so /var/lib/goodixta/ 2>/dev/null
cp -a /root/aspbk/asp_template_score_0_7.so /var/lib/goodixta/ 2>/dev/null
chown k50:k50 /var/lib/goodixta/asp_template_* 2>/dev/null
ls -l /var/lib/goodixta | sed 's/  */ /g' | grep -a asp_template

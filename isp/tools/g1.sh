#!/bin/bash
grep -n 'cmd_auth\|cmd_authn\|auth_press\|"auth"' /mnt/d/K50-Debian/src/ta_host_v100_presence.c | head -40

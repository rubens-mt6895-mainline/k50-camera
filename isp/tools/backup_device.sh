set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
OUT=/mnt/d/K50-Debian/out/backup-20261105
mkdir -p "$OUT"
cat > /tmp/mkbk.sh <<'EOS'
#!/bin/bash
set -u
cd /
tar czf /tmp/fp-work.tgz --absolute-names --warning=no-file-changed \
  /opt/goodixta /var/lib/goodixta /data/goodixta /tmp/v5.log /tmp/v6.log /tmp/v7i.log /tmp/v7q.log /tmp/v8.log /tmp/v8dac.log /tmp/v9.log /tmp/v9p.log /tmp/v9q.log /tmp/press1.log /tmp/pt2.log /tmp/pt3.log /tmp/irq2.log /tmp/irq3.log /tmp/mode.log 2>/dev/null || true
ls -l /tmp/fp-work.tgz
EOS
scp $SSHOPTS -O /tmp/mkbk.sh "$DEV:/tmp/mkbk.sh" >/dev/null 2>&1
ssh $SSHOPTS "$DEV" 'chmod +x /tmp/mkbk.sh; /tmp/mkbk.sh' 2>&1 | tail -3
for i in $(seq 1 20); do scp $SSHOPTS -O "$DEV:/tmp/fp-work.tgz" "$OUT/fp-work.tgz" >/dev/null 2>&1 && break; sleep 3; done
ls -l "$OUT/fp-work.tgz"; md5sum "$OUT/fp-work.tgz"

import io

p = "src/ta_host_v100_presence.c"
s = io.open(p, "r", encoding="utf-8", errors="surrogateescape").read()
bad = "(set_mode6=%ld)\n\","
good = "(set_mode6=%ld)\\n\","
n = s.count(bad)
s = s.replace(bad, good)
io.open(p, "w", encoding="utf-8", errors="surrogateescape").write(s)
print("fixed", n)

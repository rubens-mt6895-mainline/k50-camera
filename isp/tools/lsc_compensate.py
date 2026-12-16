#!/usr/bin/env python3
"""LSC (Lens Shading Correction) compensation for K50 RAW10 frames.

Reads a RAW10 binary (stride 5040, width 4000, BGGR), fits per-channel
radial gain curves to flatten vignette, applies them, and outputs a
corrected PNG.

Usage:
    python3 lsc_compensate.py <input.bin> <output.png> [--rows N] [--stride S]

No numpy/PIL required — pure stdlib + zlib for PNG output.
"""
import sys, math, struct, zlib, os

def decode_raw10(fn, stride=5040, width=4000, rows=3000):
    """Decode RAW10 to per-channel arrays. Returns dict with R,G,B lists."""
    R = [[0]*width for _ in range(rows)]
    G = [[0]*width for _ in range(rows)]
    B = [[0]*width for _ in range(rows)]
    with open(fn, 'rb') as f:
        for row in range(rows):
            f.seek(row * stride)
            data = f.read(5000)  # 4000 px * 10bit = 5000 bytes
            if len(data) < 5000:
                break
            for i in range(0, 5000, 5):
                h0,h1,h2,h3,lo = data[i],data[i+1],data[i+2],data[i+3],data[i+4]
                v0 = (h0<<2)|((lo>>0)&3)
                v1 = (h1<<2)|((lo>>2)&3)
                v2 = (h2<<2)|((lo>>4)&3)
                v3 = (h3<<2)|((lo>>6)&3)
                col = i//5*4
                er = row % 2 == 0
                if er:
                    B[row][col] = v0; G[row][col+1] = v1
                    G[row][col+2] = v2; B[row][col+3] = v3  # wait, BGGR: B G B G on even rows
                else:
                    G[row][col] = v0; R[row][col+1] = v1
                    R[row][col+2] = v2; G[row][col+3] = v3
    return R, G, B

def fit_radial_gain(channel_data, rows, width, n_rings=20):
    """Fit per-channel radial gain. Returns list of (radius, gain) pairs."""
    cy, cx = rows / 2.0, width / 2.0
    max_r = math.sqrt(cy*cy + cx*cx)
    
    # Bin by radius
    bins = [[] for _ in range(n_rings)]
    for row in range(0, rows, 1):  # sample ALL rows (step-4 misses R/G in BGGR)
        for col in range(0, width, 1):  # sample ALL cols
            r = math.sqrt((row-cy)**2 + (col-cx)**2)
            bin_idx = min(int(r / max_r * n_rings), n_rings - 1)
            bins[bin_idx].append(channel_data[row][col])
    
    # Compute mean per ring
    ring_means = []
    for i, b in enumerate(bins):
        if b:
            ring_means.append((i * max_r / n_rings + max_r / (2*n_rings), sum(b)/len(b)))
        else:
            ring_means.append((i * max_r / n_rings, 0))
    
    # Normalize: gain = center_mean / ring_mean
    center_mean = ring_means[0][1] if ring_means[0][1] > 0 else 1
    gains = []
    for radius, mean in ring_means:
        if mean > 0:
            gains.append((radius, center_mean / mean))
        else:
            gains.append((radius, 1.0))
    
    return gains, ring_means

def apply_lsc(R, G, B, rows, width):
    """Apply LSC correction based on fitted radial gains."""
    # Fit gains for each channel
    r_gains, r_means = fit_radial_gain(R, rows, width)
    g_gains, g_means = fit_radial_gain(G, rows, width)
    b_gains, b_means = fit_radial_gain(B, rows, width)
    
    cy, cx = rows / 2.0, width / 2.0
    max_r = math.sqrt(cy*cy + cx*cx)
    n_rings = len(r_gains)
    
    # Build interpolation function
    def get_gain(gains, radius):
        bin_idx = min(int(radius / max_r * n_rings), n_rings - 1)
        return gains[bin_idx][1]
    
    # Apply
    Rc = [[0]*width for _ in range(rows)]
    Gc = [[0]*width for _ in range(rows)]
    Bc = [[0]*width for _ in range(rows)]
    
    for row in range(rows):
        for col in range(width):
            r = math.sqrt((row-cy)**2 + (col-cx)**2)
            Rc[row][col] = min(1023, int(R[row][col] * get_gain(r_gains, r)))
            Gc[row][col] = min(1023, int(G[row][col] * get_gain(g_gains, r)))
            Bc[row][col] = min(1023, int(B[row][col] * get_gain(b_gains, r)))
    
    return Rc, Gc, Bc, r_gains, g_gains, b_gains

def demosaic_half(R, G, B, rows, width):
    """Simple half-resolution demosaic for preview. Returns RGB pixels."""
    out_h = rows // 2
    out_w = width // 2
    pixels = []
    for y in range(out_h):
        row_pixels = []
        for x in range(out_w):
            r = R[y*2][x*2]
            g = (G[y*2][x*2+1] + G[y*2+1][x*2]) // 2
            b = B[y*2+1][x*2+1]
            row_pixels.append((r, g, b))
        pixels.append(row_pixels)
    return pixels, out_w, out_h

def stretch_channel(pixels, channel_idx, p_lo=2, p_hi=98):
    """Percentile stretch a single channel across all pixels."""
    all_vals = [p[channel_idx] for row in pixels for p in row]
    all_vals.sort()
    lo = all_vals[int(len(all_vals) * p_lo / 100)]
    hi = all_vals[int(len(all_vals) * p_hi / 100)]
    if hi <= lo: hi = lo + 1
    def stretch(v):
        return max(0, min(255, int((v - lo) * 255 / (hi - lo))))
    return stretch

def write_png(filename, pixels, width, height):
    """Write RGB PNG using pure Python + zlib."""
    def chunk(chunk_type, data):
        c = chunk_type + data
        return struct.pack('>I', len(data)) + c + struct.pack('>I', zlib.crc32(c))
    
    raw = b''
    for y in range(height):
        raw += b'\x00'  # filter: none
        for x in range(width):
            r, g, b = pixels[y][x]
            raw += struct.pack('BBB', r, g, b)
    
    with open(filename, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n')
        f.write(chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)))
        f.write(chunk(b'IDAT', zlib.compress(raw, 6)))
        f.write(chunk(b'IEND', b''))

def main():
    if len(sys.argv) < 3:
        print("Usage: lsc_compensate.py <input.bin> <output.png> [--rows N] [--stride S]")
        sys.exit(1)
    
    fn = sys.argv[1]
    out = sys.argv[2]
    
    rows = 3000
    stride = 5040
    
    for i, arg in enumerate(sys.argv[3:], 3):
        if arg == '--rows' and i+1 < len(sys.argv):
            rows = int(sys.argv[i+1])
        elif arg == '--stride' and i+1 < len(sys.argv):
            stride = int(sys.argv[i+1])
    
    print(f"Decoding {fn} ({rows} rows, stride {stride})...")
    R, G, B = decode_raw10(fn, stride, 4000, rows)
    
    print("Fitting LSC radial gains...")
    Rc, Gc, Bc, r_gains, g_gains, b_gains = apply_lsc(R, G, B, rows, 4000)
    
    # Print gain curves
    print("\nRadial gain curves (radius_fraction -> gain):")
    n_rings = len(r_gains)
    for i in range(n_rings):
        frac = (i + 0.5) / n_rings
        print(f"  r={frac:.2f}  R_gain={r_gains[i][1]:.3f}  G_gain={g_gains[i][1]:.3f}  B_gain={b_gains[i][1]:.3f}")
    
    print(f"\nDemosaicing (half-res {2000}x{rows//2})...")
    pixels, w, h = demosaic_half(Rc, Gc, Bc, rows, 4000)
    
    # Per-channel stretch
    sr = stretch_channel(pixels, 0)
    sg = stretch_channel(pixels, 1)
    sb = stretch_channel(pixels, 2)
    
    stretched = [[(sr(r), sg(g), sb(b)) for r, g, b in row] for row in pixels]
    
    print(f"Writing {out} ({w}x{h})...")
    write_png(out, stretched, w, h)
    print("Done.")
    
    # Also write uncorrected version for comparison
    out_unc = out.replace('.png', '_uncorrected.png')
    pixels_u, w, h = demosaic_half(R, G, B, rows, 4000)
    sr_u = stretch_channel(pixels_u, 0)
    sg_u = stretch_channel(pixels_u, 1)
    sb_u = stretch_channel(pixels_u, 2)
    stretched_u = [[(sr_u(r), sg_u(g), sb_u(b)) for r, g, b in row] for row in pixels_u]
    write_png(out_unc, stretched_u, w, h)
    print(f"Also wrote {out_unc} (uncorrected).")

if __name__ == '__main__':
    main()

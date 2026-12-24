#!/bin/bash
# Checks kernel/ed25519.c against Go's: good signatures pass, everything broken fails
cd "$(dirname "$0")/.." || exit 1; T=$(mktemp -d); trap 'rm -r "$T"' EXIT
cat > "$T/m.go" <<'G'
package main
import ("bufio";"crypto/ed25519";"crypto/rand";"fmt";"math/big";mr "math/rand";"os")
func main() {
	w := bufio.NewWriter(os.Stdout); defer w.Flush(); r := mr.New(mr.NewSource(7)); L, _ := new(big.Int).SetString("7237005577332262213973186563042994240857116359379907606001950938285454250989", 10)
	out := func(ok int, p, s, m []byte) { fmt.Fprintf(w, "%d %x %x %x\n", ok, p, s, append([]byte{0}, m...)) }
	for i := 0; i < 400; i++ {
		p, k, _ := ed25519.GenerateKey(rand.Reader); m := make([]byte, r.Intn(400)); rand.Read(m); s := ed25519.Sign(k, m); out(1, p, s, m)
		b := append([]byte{}, s...); b[r.Intn(64)] ^= 1 << r.Intn(8); out(0, p, b, m)
		q := append([]byte{}, p...); q[r.Intn(32)] ^= 1 << r.Intn(8); if !ed25519.Verify(q, m, s) { out(0, q, s, m) }
		if len(m) > 0 { n := append([]byte{}, m...); n[r.Intn(len(n))] ^= 1 << r.Intn(8); out(0, p, s, n) }; out(0, p, s, append(m, 0))
		v := new(big.Int); t := make([]byte, 32); for j := range t { t[j] = s[63-j] }; v.SetBytes(t); v.Add(v, L); if v.BitLen() <= 256 { v.FillBytes(t); c := append([]byte{}, s...); for j := range t { c[63-j] = t[j] }; out(0, p, c, m) }
	}
}
G
cat > "$T/t.c" <<'C'
#include <stdio.h>
#include <string.h>
int ed25519_ok(const unsigned char *, const unsigned char *, const unsigned char *, unsigned);
static int hx(const char *s, unsigned char *o) { int n = 0; unsigned v; while (sscanf(s, "%2x", &v) == 1) { o[n++] = v; s += 2; } return n; }
int main(void) { static char p[99], s[199], m[2000]; unsigned char a[64], b[99], c[1000]; int ok, n = 0, bad = 0, good = 0; while (scanf("%d %98s %198s %1999s", &ok, p, s, m) == 4) { hx(p, a); hx(s, b); int l = hx(m, c); int r = ed25519_ok(a, b, c + 1, l - 1); n++; good += r; bad += r != ok; } printf("%d signatures, %d good, %d judged wrongly\n", n, good, bad); return bad || n < 1000; }
C
(cd "$T" && GOFLAGS= GO111MODULE=off go run m.go > v.txt) && cc -O2 -w -fno-builtin -fsanitize=address,undefined -DTANDEM_VERSION='"x"' -Ikernel -o "$T/t" kernel/ed25519.c "$T/t.c" && "$T/t" < "$T/v.txt"

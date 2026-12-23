// Makes the package list for the website and signs it: go run ./tools/poj KEYFILE OUTDIR FILE.TAP...   ("new KEYFILE" makes a key and prints the public half)
// The key stays on the computer that makes the packages: never in the repository, never on the server.
package main

import (
	"crypto/ed25519"
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"fmt"
	"os"
	"path/filepath"
	"strings"
)

func must(err error) {
	if err != nil {
		fmt.Fprintln(os.Stderr, "poj:", err)
		os.Exit(1)
	}
}
func manifest(b []byte) map[string]string {
	m := map[string]string{}
	i := strings.Index(string(b[:min(len(b), 4096)]), "id=")
	if i < 0 {
		return m
	}
	for _, l := range strings.Split(string(b[i:min(len(b), i+1200)]), "\n") {
		k, v, ok := strings.Cut(l, "=")
		if !ok || len(k) > 12 {
			break
		}
		m[k] = strings.ReplaceAll(strings.TrimSpace(v), "|", "/")
	}
	return m
}
func main() {
	_ = binary.LittleEndian
	if len(os.Args) == 3 && os.Args[1] == "new" {
		_, err := os.Stat(os.Args[2])
		if err == nil {
			must(fmt.Errorf("%s exists already", os.Args[2]))
		}
		pub, key, err := ed25519.GenerateKey(nil)
		must(err)
		must(os.WriteFile(os.Args[2], []byte(hex.EncodeToString(key.Seed())), 0o600))
		fmt.Println(hex.EncodeToString(pub))
		return
	}
	s, err := os.ReadFile(os.Args[1])
	must(err)
	seed, err := hex.DecodeString(strings.TrimSpace(string(s)))
	must(err)
	key, out, list := ed25519.NewKeyFromSeed(seed), os.Args[2], "poj 1\n"
	must(os.MkdirAll(out, 0o755))
	for _, f := range os.Args[3:] {
		b, err := os.ReadFile(f)
		must(err)
		m := manifest(b)
		if m["id"] == "" || m["version"] == "" {
			must(fmt.Errorf("%s: no id or version", f))
		}
		h := sha256.Sum256(b)
		list += fmt.Sprintf("%s|%s|%s|%d|%x|%s\n", m["id"], m["name"], m["version"], len(b), h, m["description"])
		must(os.WriteFile(filepath.Join(out, m["id"]+"-"+m["version"]+".tap"), b, 0o644))
	}
	must(os.WriteFile(filepath.Join(out, "index.txt"), []byte(list), 0o644))
	must(os.WriteFile(filepath.Join(out, "index.sig"), []byte(hex.EncodeToString(ed25519.Sign(key, []byte(list)))+"\n"), 0o644))
	fmt.Print(list)
}

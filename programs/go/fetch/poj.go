package main

import (
	"crypto/ed25519"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"
)

// poj, Tandem's package installer: this part talks to the package server. The list of packages is signed with a key that isn't on the
// server, so whoever breaks into the website still can't make Tandem accept a package. The kernel checks the fingerprint once more and installs.
var (
	pojurl = "https://tandem-os.jdj212223.workers.dev/poj/"
	pojkey = "683d91313692bb134bd48dd475f2ba6dd262f6e9281a6ab9e3c81552cb2be9c8"
)

const maxTap = 60 << 20

type pkg struct{ id, name, ver, hash, desc string; size int64 }

func load(url string, max int64, part func(n int64)) ([]byte, error) {
	r, err := get(client(), url, "*/*")
	if err != nil {
		return nil, errors.New(explain(err))
	}
	defer r.Body.Close()
	if r.StatusCode != 200 {
		return nil, fmt.Errorf("the package server says %s", r.Status)
	}
	var b []byte
	buf := make([]byte, 64<<10)
	for {
		n, err := r.Body.Read(buf)
		b = append(b, buf[:n]...)
		if int64(len(b)) > max {
			return nil, errors.New("the server sent too much")
		}
		if part != nil {
			part(int64(len(b)))
		}
		if err == io.EOF {
			return b, nil
		}
		if err != nil {
			return nil, errors.New(explain(err))
		}
	}
}

// parse checks the signature, then reads lines of id|name|version|bytes|sha256|description
func parse(list, sig []byte) ([]pkg, error) {
	key, err := hex.DecodeString(pojkey)
	if err != nil || len(key) != ed25519.PublicKeySize {
		return nil, errors.New("this Tandem has no package key")
	}
	s, err := hex.DecodeString(strings.TrimSpace(string(sig)))
	if err != nil || !ed25519.Verify(key, list, s) {
		return nil, errors.New("the package list isn't signed by Tandem. Nothing was installed.")
	}
	lines := strings.Split(strings.TrimSpace(string(list)), "\n")
	if lines[0] != "poj 1" {
		return nil, errors.New("this package list needs a newer Tandem")
	}
	var out []pkg
	for _, l := range lines[1:] {
		f := strings.Split(l, "|")
		if len(f) != 6 {
			return nil, errors.New("the package list is damaged")
		}
		n, err := strconv.ParseInt(f[3], 10, 64)
		if err != nil || n < 8 || n > maxTap || len(f[4]) != 64 || !good(f[0]) {
			return nil, errors.New("the package list is damaged")
		}
		out = append(out, pkg{f[0], f[1], f[2], f[4], f[5], n})
	}
	return out, nil
}

func good(id string) bool {
	for _, c := range id {
		if (c < 'a' || c > 'z') && (c < '0' || c > '9') && c != '-' {
			return false
		}
	}
	return id != "" && len(id) < 24
}

func poj(a []string) error {
	if len(a) == 0 {
		a = []string{"list"}
	}
	list, err := load(pojurl+"index.txt", 1<<20, nil)
	if err != nil {
		return err
	}
	sig, err := load(pojurl+"index.sig", 4096, nil)
	if err != nil {
		return err
	}
	ps, err := parse(list, sig)
	if err != nil {
		return err
	}
	switch a[0] {
	case "list", "search":
		q, n := "", 0
		if len(a) > 1 {
			q = strings.ToLower(strings.Join(a[1:], " "))
		}
		for _, p := range ps {
			if q == "" || strings.Contains(strings.ToLower(p.id+" "+p.name+" "+p.desc), q) {
				fmt.Printf("  %-12s %-7s %6.1f KB  %s\n", p.id, p.ver, float64(p.size)/1000, p.desc)
				n++
			}
		}
		if n == 0 {
			fmt.Println("Nothing found.")
		} else {
			fmt.Println("To install one: poj install NAME")
		}
		return nil
	case "get":
		for _, p := range ps {
			if len(a) < 2 || p.id != a[1] {
				continue
			}
			fmt.Printf("%s %s, %.1f KB\n", p.name, p.ver, float64(p.size)/1000)
			last := int64(-1)
			b, err := load(pojurl+p.id+"-"+p.ver+".tap", p.size, func(n int64) {
				if q := n * 10 / p.size; q != last && p.size > 500000 {
					last = q
					fmt.Printf("%d%% ", q*10)
				}
			})
			if last >= 0 {
				fmt.Println()
			}
			if err != nil {
				return err
			}
			h := sha256.Sum256(b)
			if int64(len(b)) != p.size || hex.EncodeToString(h[:]) != p.hash {
				return errors.New("the download doesn't match its fingerprint. Nothing was installed.")
			}
			if err := os.WriteFile("/tmp/poj.tap", b, 0o644); err != nil {
				return err
			}
			fmt.Printf("\x02%s %s\n", p.id, p.hash) // read by the kernel, not shown
			return nil
		}
		return errors.New("there is no package called that. See: poj list")
	}
	return errors.New("unknown command")
}

package main

import (
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"
)

// Set when building (programs/build.sh). The address can only be changed there, not on a running system.
var (
	version = "0"
	api     = "https://api.github.com/repos/tandemos/tandem-os/releases/latest"
)

const maxISO = 512 << 20 // up to 9.8.5 this was 200 << 20: a release has to stay below that for as long as people update from older ones (tools/release.sh)

type release struct {
	Tag    string `json:"tag_name"`
	Assets []struct {
		Name, Digest string
		Size         int64
		URL          string `json:"browser_download_url"`
	}
}

// newer compares versions like 1.10 and 1.9.2 number by number
func newer(a, b string) bool {
	x, y := strings.Split(a, "."), strings.Split(b, ".")
	for i := 0; i < len(x) || i < len(y); i++ {
		var p, q int
		if i < len(x) {
			p, _ = strconv.Atoi(x[i])
		}
		if i < len(y) {
			q, _ = strconv.Atoi(y[i])
		}
		if p != q {
			return p > q
		}
	}
	return false
}

// update talks to Settings (kernel/update.c) in lines: "none V", "new V bytes", "part percent", "done V" or "err why".
// With a file name it also downloads the new disc there, and says done only if it is complete and matches its checksum.
func update(file string) error {
	c := client()
	r, err := get(c, api, "application/vnd.github+json")
	if err != nil {
		return errors.New(explain(err))
	}
	defer r.Body.Close()
	if r.StatusCode == 403 || r.StatusCode == 429 {
		return errors.New("GitHub is busy. Try again in an hour.")
	}
	if r.StatusCode != 200 {
		return fmt.Errorf("GitHub answered %s.", r.Status)
	}
	var rel release
	if err := json.NewDecoder(io.LimitReader(r.Body, 4<<20)).Decode(&rel); err != nil {
		return errors.New("GitHub's answer made no sense.")
	}
	v := strings.TrimPrefix(rel.Tag, "v")
	if v == "" || len(v) > 15 || strings.Trim(v, "0123456789.") != "" {
		return errors.New("The newest version has a strange number.")
	}
	if !newer(v, version) {
		fmt.Println("none", v)
		return nil
	}
	for _, a := range rel.Assets {
		if a.Name != "tandem.iso" {
			continue
		}
		sum, ok := strings.CutPrefix(a.Digest, "sha256:")
		if !ok || len(sum) != 64 || a.Size < 1<<20 || a.Size > maxISO || strings.HasPrefix(api, "https:") && !strings.HasPrefix(a.URL, "https://github.com/tandemos/tandem-os/") {
			return errors.New("The new version can't be checked, so it isn't used.")
		}
		fmt.Println("new", v, a.Size)
		if file == "" {
			return nil
		}
		return download(a.URL, file, v, sum, a.Size)
	}
	return errors.New("The new version has no download yet.")
}

func download(url, file, v, sum string, size int64) error {
	c := client()
	c.Timeout = 0
	r, err := get(c, url, "*/*")
	if err != nil {
		return errors.New(explain(err))
	}
	defer r.Body.Close()
	if r.StatusCode != 200 {
		return fmt.Errorf("The download answered %s.", r.Status)
	}
	if strings.HasPrefix(api, "https:") && r.Request.URL.Scheme != "https" {
		return errors.New("The download wasn't secure, so it was stopped.")
	}
	f, err := os.Create(file)
	if err != nil {
		return err
	}
	h, buf, n, last := sha256.New(), make([]byte, 64<<10), int64(0), int64(-1)
	for {
		k, err := r.Body.Read(buf)
		if n += int64(k); n > size {
			break
		}
		h.Write(buf[:k])
		if _, e := f.Write(buf[:k]); e != nil {
			f.Close()
			os.Remove(file)
			return errors.New("There isn't enough memory for the download.")
		}
		if p := n * 100 / size; p != last {
			last = p
			fmt.Println("part", p)
		}
		if err == io.EOF {
			break
		}
		if err != nil {
			f.Close()
			os.Remove(file)
			return errors.New("The connection was lost. Try again.")
		}
	}
	if err := f.Close(); err != nil || n != size || hex.EncodeToString(h.Sum(nil)) != sum {
		os.Remove(file)
		return errors.New("The download was damaged, so it was thrown away. Try again.")
	}
	fmt.Println("done", v)
	return nil
}

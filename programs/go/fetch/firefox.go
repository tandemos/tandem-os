package main

import (
	"errors"
	"os"
)

// The files the Firefox app needs (kernel/efi/fox.c), too big for Tandem's own disc. They have a release of their own on GitHub, and what they
// must be is written here, so nobody can swap them on the way or on the server. They stay in memory: after a restart they are fetched again.
var foxurl = "https://github.com/tandemos/tandem-os/releases/download/firefox-1/"

var foxfiles = []struct {
	name, file, sum string
	size            int64
}{
	{"VMLINUZ", "vmlinuz", "d451c18382697c9c004c51b47f3123ad74c3c3cac9eb381768262f6e08bde413", 13533696},
	{"INITRD.GZ", "initrd.gz", "93ce6adc46749fbecad8b31c6518e27e20e20d96cf3638d5338039722ad0ea64", 2830117},
	{"ROOT.SQF", "root.sqf", "0676e45bcd0358efd315d8f49897a6e3185fbd5beb262f40961d302f4c290126", 245903360},
}

// firefox talks to its window in lines, like update: "part percent" and "done file" for each file, "err why"
func firefox() error {
	if err := os.MkdirAll("/tmp/fox", 0o755); err != nil {
		return errors.New("There is no room for the download.")
	}
	for _, f := range foxfiles {
		if err := download(foxurl+f.name, "/tmp/fox/"+f.file, f.file, f.sum, f.size); err != nil {
			return err
		}
	}
	return nil
}

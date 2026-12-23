package main

import "testing"

func TestNewer(t *testing.T) {
	for _, c := range []struct {
		a, b string
		want bool
	}{{"1.1", "1.0", true}, {"1.10", "1.9", true}, {"1.1", "1.1", false}, {"1.0", "1.1", false}, {"1.1.1", "1.1", true}, {"1.1", "1.1.0", false}, {"2", "1.99", true}} {
		if newer(c.a, c.b) != c.want {
			t.Errorf("newer(%s, %s) isn't %v", c.a, c.b, c.want)
		}
	}
}

// One source file, built for Linux, Windows and macOS. All three builds run on Tandem OS.
package main

import (
	"bufio"
	"fmt"
	"os"
	"runtime"
	"sort"
	"strings"
	"time"
)

func primes(n int, out chan<- int) {
	c := 0
	for i := 2; i < n; i++ {
		ok := true
		for j := 2; j*j <= i; j++ {
			if i%j == 0 {
				ok = false
				break
			}
		}
		if ok {
			c++
		}
	}
	out <- c
}

func main() {
	names := map[string]string{"linux": "Linux", "windows": "Windows", "darwin": "macOS"}
	fmt.Printf("Hello from a real %s program (%s, %s)!\n", names[runtime.GOOS], runtime.GOARCH, runtime.Version())
	t := time.Now()
	ch := make(chan int)
	for i := 1; i <= 4; i++ {
		go primes(i*5000, ch)
	}
	var r []int
	for i := 0; i < 4; i++ {
		r = append(r, <-ch)
	}
	sort.Ints(r)
	fmt.Println("primes counted by 4 goroutines:", r, "in", time.Since(t).Round(time.Millisecond))
	if d, err := os.ReadDir("/Programs"); err == nil {
		var n []string
		for _, e := range d {
			n = append(n, e.Name())
		}
		fmt.Println("/Programs has:", strings.Join(n, ", "))
	}
	fmt.Print("What's your name? ")
	s, _ := bufio.NewReader(os.Stdin).ReadString('\n')
	if s = strings.TrimSpace(s); s == "" {
		s = "stranger"
	}
	fmt.Printf("Nice to meet you, %s.\n", s)
}

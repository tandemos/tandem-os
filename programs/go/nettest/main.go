// nettest checks sockets on whichever system it was built for. Test tool, not shipped.
package main

import (
	"crypto/sha256"
	"fmt"
	"io"
	"net"
	"net/http"
	"os"
	"sync"
	"time"
)

var bad int

func check(n string, err error) {
	if err != nil {
		bad++
		fmt.Println("FAIL", n, err)
	} else {
		fmt.Println("PASS", n)
	}
}
func echo() error {
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		return err
	}
	defer l.Close()
	go func() {
		for {
			c, err := l.Accept()
			if err != nil {
				return
			}
			go func() { io.Copy(c, c); c.Close() }()
		}
	}()
	var wg sync.WaitGroup
	errs := make(chan error, 8)
	for i := 0; i < 6; i++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			c, err := net.Dial("tcp", l.Addr().String())
			if err != nil {
				errs <- err
				return
			}
			defer c.Close()
			b := make([]byte, 200000)
			for k := range b {
				b[k] = byte(k*7 + i)
			}
			go func() { c.Write(b); c.(*net.TCPConn).CloseWrite() }()
			r, err := io.ReadAll(c)
			if err != nil {
				errs <- err
			} else if sha256.Sum256(r) != sha256.Sum256(b) {
				errs <- fmt.Errorf("data came back wrong (%d bytes)", len(r))
			}
		}()
	}
	wg.Wait()
	select {
	case e := <-errs:
		return e
	default:
		return nil
	}
}
func udp() error {
	a, err := net.ListenPacket("udp", "127.0.0.1:0")
	if err != nil {
		return err
	}
	defer a.Close()
	c, err := net.Dial("udp", a.LocalAddr().String())
	if err != nil {
		return err
	}
	defer c.Close()
	c.Write([]byte("hello"))
	b := make([]byte, 99)
	a.SetReadDeadline(time.Now().Add(3 * time.Second))
	n, from, err := a.ReadFrom(b)
	if err != nil {
		return err
	}
	a.WriteTo(b[:n], from)
	c.SetReadDeadline(time.Now().Add(3 * time.Second))
	n, err = c.Read(b)
	if err == nil && string(b[:n]) != "hello" {
		err = fmt.Errorf("got %q", b[:n])
	}
	return err
}
func main() {
	check("6 connections echo 200 KB each", echo())
	check("UDP both ways", udp())
	_, err := net.DialTimeout("tcp", "127.0.0.1:9", 3*time.Second)
	if err == nil {
		check("closed port is refused", fmt.Errorf("it connected"))
	} else {
		fmt.Println("PASS closed port is refused:", err)
	}
	l, _ := net.Listen("tcp", "127.0.0.1:0")
	c, err := net.Dial("tcp", l.Addr().String())
	if err == nil {
		c.SetReadDeadline(time.Now().Add(200 * time.Millisecond))
		_, err = c.Read(make([]byte, 1))
		if ne, ok := err.(net.Error); ok && ne.Timeout() {
			err = nil
		}
	}
	check("read deadline fires", err)
	for _, u := range os.Args[1:] {
		t := time.Now()
		r, err := http.Get(u)
		h, n := sha256.New(), int64(0)
		if err == nil {
			n, err = io.Copy(h, r.Body)
			r.Body.Close()
		}
		if err == nil && r.Header.Get("X-Sum") != "" && r.Header.Get("X-Sum") != fmt.Sprintf("%x", h.Sum(nil)) {
			err = fmt.Errorf("checksum differs after %d bytes", n)
		}
		check(fmt.Sprintf("download %d KB (%.1f MB/s)", n>>10, float64(n)/1e6/time.Since(t).Seconds()), err)
	}
	if bad > 0 {
		os.Exit(1)
	}
}

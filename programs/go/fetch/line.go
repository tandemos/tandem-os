package main

// The connection of a Tandem app: HTTPS requests and one WebSocket, both only to the address in the app's manifest.
// The kernel starts "fetch -line ADDRESS" and writes one order a line; line breaks inside an order are written as ~.
//   post PATH ~ KEY ~ BODY     ws PATH ~ KEY     send TEXT     close
// Answers, one a line as well: "R 200 body", "O " (the WebSocket is open), "M text", "C " (it is closed).

import (
	"bufio"
	"crypto/rand"
	"crypto/sha1"
	"crypto/tls"
	"encoding/base64"
	"encoding/binary"
	"errors"
	"io"
	"net"
	"net/http"
	"os"
	"strconv"
	"strings"
	"sync"
	"time"
)

type wire struct {
	c  net.Conn
	r  *bufio.Reader
	mu sync.Mutex
}

func (w *wire) frame(op byte, b []byte) error {
	w.mu.Lock()
	defer w.mu.Unlock()
	h := []byte{0x80 | op, 0x80}
	switch n := len(b); {
	case n < 126:
		h[1] |= byte(n)
	case n < 65536:
		h[1] |= 126
		h = binary.BigEndian.AppendUint16(h, uint16(n))
	default:
		return errors.New("too long")
	}
	var k [4]byte
	rand.Read(k[:])
	h = append(h, k[:]...)
	for i, x := range b {
		h = append(h, x^k[i&3])
	}
	w.c.SetWriteDeadline(time.Now().Add(20 * time.Second))
	_, err := w.c.Write(h)
	return err
}

// The next whole text message.
func (w *wire) read() (string, error) {
	var all []byte
	for {
		var h [2]byte
		w.c.SetReadDeadline(time.Now().Add(90 * time.Second))
		if _, err := io.ReadFull(w.r, h[:]); err != nil {
			return "", err
		}
		n := uint64(h[1] & 127)
		if h[1]&128 != 0 || h[0]&0x70 != 0 {
			return "", errors.New("bad frame")
		}
		if n == 126 {
			var b [2]byte
			if _, err := io.ReadFull(w.r, b[:]); err != nil {
				return "", err
			}
			n = uint64(binary.BigEndian.Uint16(b[:]))
		} else if n == 127 {
			return "", errors.New("too long")
		}
		b := make([]byte, n)
		if _, err := io.ReadFull(w.r, b); err != nil {
			return "", err
		}
		switch h[0] & 15 {
		case 8:
			return "", io.EOF
		case 9:
			w.frame(10, b)
		case 10:
		case 0, 1:
			if all = append(all, b...); len(all) > 65535 {
				return "", errors.New("too long")
			}
			if h[0]&128 != 0 {
				return string(all), nil
			}
		default:
			return "", errors.New("not text")
		}
	}
}

func dialWire(addr, path, key string, plain bool) (*wire, error) {
	host, full := addr, addr
	if h, _, err := net.SplitHostPort(addr); err == nil {
		host = h
	} else if plain {
		full += ":80"
	} else {
		full += ":443"
	}
	c, err := net.DialTimeout("tcp", full, 20*time.Second)
	if err != nil {
		return nil, err
	}
	if !plain {
		t := tls.Client(c, &tls.Config{ServerName: host})
		c.SetDeadline(time.Now().Add(40 * time.Second))
		if err := t.Handshake(); err != nil {
			c.Close()
			return nil, err
		}
		c = t
	}
	var n [16]byte
	rand.Read(n[:])
	k := base64.StdEncoding.EncodeToString(n[:])
	q := "GET " + path + " HTTP/1.1\r\nHost: " + addr + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: " + k + "\r\n"
	if key != "" {
		q += "Authorization: Bearer " + key + "\r\n"
	}
	c.SetDeadline(time.Now().Add(40 * time.Second))
	if _, err := io.WriteString(c, q+"\r\n"); err != nil {
		c.Close()
		return nil, err
	}
	r := bufio.NewReader(c)
	a, err := http.ReadResponse(r, nil)
	if err != nil {
		c.Close()
		return nil, err
	}
	x := sha1.Sum([]byte(k + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"))
	if a.StatusCode != 101 || a.Header.Get("Sec-WebSocket-Accept") != base64.StdEncoding.EncodeToString(x[:]) {
		c.Close()
		return nil, errors.New("refused: " + a.Status)
	}
	c.SetDeadline(time.Time{})
	return &wire{c: c, r: r}, nil
}

func appLine(addr string) {
	plain := strings.HasPrefix(addr, "http:") // for tests on a private network only
	addr = strings.TrimPrefix(addr, "http:")
	if plain {
		h, _, _ := net.SplitHostPort(addr)
		if ip := net.ParseIP(h); ip == nil || !(ip.IsPrivate() || ip.IsLoopback()) {
			return
		}
	}
	scheme := "https://"
	if plain {
		scheme = "http://"
	}
	var out, mu sync.Mutex
	var now *wire
	say := func(k, t string) {
		t = strings.NewReplacer("\n", " ", "\r", " ").Replace(t)
		out.Lock()
		os.Stdout.WriteString(k + " " + t + "\n")
		out.Unlock()
	}
	bad := func(s string) bool { return strings.ContainsAny(s, " \r\n\t") || strings.Contains(s, "\x00") }
	c := &http.Client{Timeout: 40 * time.Second, CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse }}
	in := bufio.NewScanner(os.Stdin)
	in.Buffer(make([]byte, 8192), 8192)
	for in.Scan() {
		op, rest, _ := strings.Cut(in.Text(), " ")
		p := strings.SplitN(rest, "~", 3)
		for len(p) < 3 {
			p = append(p, "")
		}
		switch op {
		case "post":
			if !strings.HasPrefix(p[0], "/") || bad(p[0]) || bad(p[1]) {
				say("R", "0 {}")
				break
			}
			go func() {
				if p[2] == "" {
					p[2] = "{}"
				}
				q, err := http.NewRequest("POST", scheme+addr+p[0], strings.NewReader(p[2]))
				if err != nil {
					say("R", "0 {}")
					return
				}
				q.Header.Set("User-Agent", "Tandem OS")
				if p[1] != "" {
					q.Header.Set("Authorization", "Bearer "+p[1])
				}
				a, err := c.Do(q)
				if err != nil {
					say("R", "0 {}")
					return
				}
				b, _ := io.ReadAll(io.LimitReader(a.Body, 6000))
				a.Body.Close()
				say("R", strconv.Itoa(a.StatusCode)+" "+string(b))
			}()
		case "ws":
			if !strings.HasPrefix(p[0], "/") || bad(p[0]) || bad(p[1]) {
				say("C", "")
				break
			}
			mu.Lock()
			if now != nil {
				now.c.Close()
				now = nil
			}
			mu.Unlock()
			go func() {
				w, err := dialWire(addr, p[0], p[1], plain)
				if err != nil {
					say("C", "")
					return
				}
				mu.Lock()
				now = w
				mu.Unlock()
				say("O", "")
				for {
					t, err := w.read()
					mu.Lock()
					mine := now == w
					if err != nil && mine {
						now = nil
					}
					mu.Unlock()
					if err != nil {
						w.c.Close()
						if mine {
							say("C", "")
						}
						return
					}
					if mine {
						say("M", t)
					}
				}
			}()
		case "send":
			mu.Lock()
			w := now
			mu.Unlock()
			if w != nil && w.frame(1, []byte(rest)) != nil {
				w.c.Close()
			}
		case "close":
			mu.Lock()
			w := now
			now = nil
			mu.Unlock()
			if w != nil {
				w.frame(8, nil)
				w.c.Close()
			}
		}
	}
}

// fetch gets things from the web over HTTP and HTTPS, and can serve a folder to other computers.
// The Web app runs it as "fetch -browse": one address per line in, one framed page out.
package main

import (
	"bufio"
	"context"
	"crypto/tls"
	"crypto/x509"
	"errors"
	"flag"
	"fmt"
	"html"
	"io"
	"net"
	"net/http"
	"os"
	"path"
	"strconv"
	"strings"
	"sync"
	"time"
)

const agent = "Mozilla/5.0 (compatible; TandemWeb/1.1; text browser)"

func client() *http.Client {
	conf := &tls.Config{}
	if pem, err := os.ReadFile("/etc/ssl/cert.pem"); err == nil {
		conf.RootCAs = x509.NewCertPool()
		conf.RootCAs.AppendCertsFromPEM(pem)
	}
	return &http.Client{Timeout: 60 * time.Second, Transport: &http.Transport{
		TLSClientConfig:       conf,
		DialContext:           (&net.Dialer{Timeout: 15 * time.Second}).DialContext,
		TLSHandshakeTimeout:   30 * time.Second,
		ResponseHeaderTimeout: 30 * time.Second,
		IdleConnTimeout:       60 * time.Second,
		MaxIdleConnsPerHost:   6,
		TLSNextProto:          map[string]func(string, *tls.Conn) http.RoundTripper{}, // HTTP/1.1 keeps it light
	}}
}

// what the page looks like matters: ask for the page that other browsers get. Set by -rich
const richAgent = "Mozilla/5.0 (X11; Tandem x86_64; rv:140.0) Gecko/20100101 TandemWeb/2.0"

var (
	rich  bool
	outMu sync.Mutex
	kept  = map[string][]byte{} // pictures and styles of the last pages, so a page that its scripts changed doesn't load them again
	keptN int
	slots = make(chan struct{}, 6)
)

// sub gets something a page needs: "sub:NUMBER address" in, a frame of the kind "res_" with the number out
func sub(c *http.Client, out *bufio.Writer, id, url string) {
	outMu.Lock()
	b, ok := kept[url]
	outMu.Unlock()
	code := 200
	if !ok {
		slots <- struct{}{}
		r, err := get(c, url, "image/png,image/jpeg,image/gif,image/webp,image/svg+xml,text/css,*/*;q=0.8")
		if err != nil {
			code = 0
		} else {
			b, _ = io.ReadAll(io.LimitReader(r.Body, 8<<20))
			r.Body.Close()
			code = r.StatusCode
		}
		<-slots
	}
	outMu.Lock()
	if code == 200 && !ok {
		if keptN += len(b); keptN > 40<<20 {
			kept, keptN = map[string][]byte{}, len(b)
		}
		kept[url] = b
	}
	if code != 200 {
		b = nil
	}
	fmt.Fprintf(out, "%03d %d res_ %s\n", code, len(b), id)
	out.Write(b)
	out.Flush()
	outMu.Unlock()
}

func get(c *http.Client, url, accept string) (*http.Response, error) {
	r, err := http.NewRequestWithContext(context.Background(), "GET", url, nil)
	if err != nil {
		return nil, err
	}
	if rich {
		r.Header.Set("User-Agent", richAgent)
	} else {
		r.Header.Set("User-Agent", agent)
	}
	r.Header.Set("Accept", accept)
	r.Header.Set("Accept-Language", "en")
	return c.Do(r)
}

func explain(err error) string {
	var dns *net.DNSError
	var unknown x509.UnknownAuthorityError
	var host x509.HostnameError
	var bad x509.CertificateInvalidError
	switch {
	case errors.As(err, &dns):
		return "The name " + dns.Name + " could not be found."
	case errors.As(err, &unknown), errors.As(err, &host), errors.As(err, &bad):
		return "This site's security certificate isn't valid, so it might not be the real site. The page was not loaded. (" + err.Error() + ")"
	}
	return err.Error()
}

func frame(w *bufio.Writer, code int, kind, url string, body []byte) {
	outMu.Lock()
	defer outMu.Unlock()
	fmt.Fprintf(w, "%03d %d %s %s\n", code, len(body), kind, url)
	w.Write(body)
	w.Flush()
}

func browse() {
	c := client()
	in, out := bufio.NewScanner(os.Stdin), bufio.NewWriterSize(os.Stdout, 65536)
	var pg *page // the page that is open, if it has scripts
	pages := make(chan string, 16)
	go func() { // what pages need is loaded while scripts run
		for in.Scan() {
			l := strings.TrimSpace(in.Text())
			if s, ok := strings.CutPrefix(l, "sub:"); ok {
				id, u, _ := strings.Cut(s, " ")
				go sub(c, out, id, u)
				continue
			}
			pages <- l
		}
		close(pages)
	}()
	for url := range pages {
		if url == "" {
			continue
		}
		if n, ok := strings.CutPrefix(url, "js:"); ok { // a click on something a script looks after
			i, _ := strconv.Atoi(n)
			if pg == nil || i < 1 {
				continue
			}
			to := pg.click(i)
			if !strings.HasPrefix(to, "http://") && !strings.HasPrefix(to, "https://") {
				frame(out, 200, "html", pg.url.String(), pg.render())
				continue
			}
			url = to
		}
		pg = nil
		fail := func(err error) {
			frame(out, 0, "html", url, []byte("<title>Can't open page</title><h1>Can't open this page</h1><p>"+html.EscapeString(explain(err))+"<p><small>"+html.EscapeString(url)+"</small>"))
		}
		r, err := get(c, url, "text/html,text/plain;q=0.9,*/*;q=0.5")
		if err != nil {
			fail(err)
			continue
		}
		body, err := io.ReadAll(io.LimitReader(r.Body, 3<<20))
		r.Body.Close()
		if err != nil && len(body) == 0 {
			fail(err)
			continue
		}
		ct := strings.ToLower(r.Header.Get("Content-Type"))
		if ct == "" {
			ct = http.DetectContentType(body)
		}
		kind := "text"
		switch {
		case strings.Contains(ct, "html"):
			kind = "html"
		case strings.HasPrefix(ct, "text/"), strings.Contains(ct, "json"), strings.Contains(ct, "xml"), strings.Contains(ct, "javascript"):
		default:
			kind = "html"
			body = []byte(fmt.Sprintf("<h2>This isn't a text page</h2><p>It is %s, %d bytes. In the Terminal you can save it with:<pre>fetch -o %s %s</pre>", html.EscapeString(ct), len(body), html.EscapeString(path.Base(r.Request.URL.Path)), html.EscapeString(url)))
		}
		if strings.Contains(ct, "8859-1") || strings.Contains(ct, "windows-1252") {
			u := make([]rune, len(body))
			for i, b := range body {
				u[i] = rune(b)
			}
			body = []byte(string(u))
		}
		if rich && kind == "html" && strings.Contains(ct, "html") && scripted(body) { // first the page as it came, then again when its scripts are done
			frame(out, r.StatusCode, kind, r.Request.URL.String(), body)
			if pg = newPage(c, r.Request.URL, body); pg != nil {
				frame(out, r.StatusCode, "scr_", r.Request.URL.String(), pg.render())
			}
			continue
		}
		if kind == "html" && strings.Contains(ct, "html") && scripted(body) {
			if pg = newPage(c, r.Request.URL, body); pg != nil {
				body = pg.render()
				if os.Getenv("JSLOG") != "" {
					for _, e := range pg.errs {
						fmt.Fprintln(os.Stderr, "js:", e)
					}
				}
			}
		}
		frame(out, r.StatusCode, kind, r.Request.URL.String(), body)
	}
}

func main() {
	br := flag.Bool("browse", false, "used by the Web app")
	flag.BoolVar(&rich, "rich", false, "used by the Web app: pages for the engine that draws them")
	head := flag.Bool("i", false, "show the answer's headers")
	file := flag.String("o", "", "save to this file")
	serve := flag.String("serve", "", "share a folder on this port instead, for example -serve 8080 Documents")
	upd := flag.Bool("update", false, "used by Settings")
	pj := flag.Bool("poj", false, "used by poj")
	fox := flag.Bool("firefox", false, "used by Firefox")
	ln := flag.String("line", "", "used by apps: keeps a connection to this one address")
	flag.Usage = func() {
		fmt.Fprintln(os.Stderr, "usage: fetch [-i] [-o file] address\n       fetch -serve port [folder]")
	}
	flag.Parse()
	if *ln != "" {
		appLine(*ln)
		return
	}
	if *upd {
		if err := update(*file); err != nil {
			fmt.Println("err", err)
		}
		return
	}
	if *fox {
		if err := firefox(); err != nil {
			fmt.Println("err", err)
		}
		return
	}
	if *pj {
		if err := poj(flag.Args()); err != nil {
			fmt.Println("poj:", err)
			os.Exit(1)
		}
		return
	}
	if *br {
		browse()
		return
	}
	if *serve != "" {
		dir := "."
		if flag.NArg() > 0 {
			dir = flag.Arg(0)
		}
		fmt.Printf("Sharing %s on port %s. Press Ctrl+C to stop.\n", dir, *serve)
		h := http.FileServer(http.Dir(dir))
		err := http.ListenAndServe(":"+*serve, http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			host, _, _ := net.SplitHostPort(r.RemoteAddr)
			fmt.Println(host, r.Method, r.URL.Path)
			h.ServeHTTP(w, r)
		}))
		fmt.Fprintln(os.Stderr, "fetch:", err)
		os.Exit(1)
	}
	if flag.NArg() != 1 {
		flag.Usage()
		os.Exit(2)
	}
	url := flag.Arg(0)
	if !strings.Contains(url, "://") {
		url = "https://" + url
	}
	r, err := get(client(), url, "*/*")
	if err != nil {
		fmt.Fprintln(os.Stderr, "fetch:", explain(err))
		os.Exit(1)
	}
	defer r.Body.Close()
	if *head {
		fmt.Println(r.Proto, r.Status)
		r.Header.Write(os.Stdout)
		if r.TLS != nil {
			fmt.Println("TLS:", tls.VersionName(r.TLS.Version), tls.CipherSuiteName(r.TLS.CipherSuite), "certificate:", r.TLS.PeerCertificates[0].Subject.CommonName)
		}
		fmt.Println()
	}
	var w io.Writer = os.Stdout
	if *file != "" {
		f, err := os.Create(*file)
		if err != nil {
			fmt.Fprintln(os.Stderr, "fetch:", err)
			os.Exit(1)
		}
		defer f.Close()
		w = f
	}
	t := time.Now()
	n, err := io.Copy(w, r.Body)
	if err != nil {
		fmt.Fprintln(os.Stderr, "fetch:", err)
		os.Exit(1)
	}
	if *file != "" {
		fmt.Printf("saved %d bytes to %s in %v\n", n, *file, time.Since(t).Round(time.Millisecond))
	}
	if r.StatusCode >= 400 {
		os.Exit(1)
	}
}

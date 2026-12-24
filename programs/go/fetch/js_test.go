package main

import (
	"io"
	"net/http"
	"net/http/httptest"
	neturl "net/url"
	"regexp"
	"strings"
	"testing"
	"time"
)

const demo = `<!doctype html><title>Old</title><body><h1 id=t>Hi</h1><ul id=l></ul><button id=b>Add</button><p id=n>0</p><p id=f></p><p id=w></p><a id=a href="/two">two</a><input type=checkbox id=c>
<div style="display:none">secret</div><script>
document.title = "New"; document.getElementById("t").textContent = "Changed <b>";
let n = 0; class Counter { #x = 0; up() { return ++this.#x; } } const k = new Counter();
document.querySelector("#b").addEventListener("click", () => { const li = document.createElement("li"); li.className = "item"; li.innerHTML = "<b>item " + k.up() + "</b>"; l.append(li); document.getElementById("n").innerText = document.querySelectorAll("li.item").length; });
setTimeout(() => { document.getElementById("w").textContent = "waited"; }, 1500);
(async () => { const r = await fetch("/data.json"); const j = await r.json(); document.getElementById("f").textContent = [...j.list].map((x) => x * 2).join(","); })();
fetch("https://example.com/").catch((e) => document.body.insertAdjacentHTML("beforeend", "<i>blocked</i>"));
document.getElementById("a").onclick = (e) => { e.preventDefault(); location.href = "/three"; };
c.onchange = () => { document.title = "checked " + c.checked; };
document.write("<em>written</em>"); var l = document.getElementById("l");
</script><script>throw new Error("one bad script")</script><script src="/more.js"></script></body>`

func open_(t *testing.T, body string) (*page, *httptest.Server) {
	s := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		switch r.URL.Path {
		case "/data.json":
			io.WriteString(w, `{"list":[1,2,3]}`)
		case "/more.js":
			io.WriteString(w, `document.body.dataset.more = "yes"; document.body.style.backgroundColor = "red";`)
		}
	}))
	u, _ := neturl.Parse(s.URL + "/page")
	return newPage(s.Client(), u, []byte(body)), s
}
func link(t *testing.T, h, label string) int {
	m := regexp.MustCompile(`href="js:(\d+)"[^>]*>` + regexp.QuoteMeta(label)).FindStringSubmatch(h)
	if m == nil {
		t.Fatalf("no %q to click in %s", label, h)
	}
	n := 0
	for _, c := range m[1] {
		n = n*10 + int(c-'0')
	}
	return n
}
func has(t *testing.T, h string, all ...string) {
	for _, s := range all {
		if !strings.Contains(h, s) {
			t.Errorf("missing %q in\n%s", s, h)
		}
	}
}

func TestPage(t *testing.T) {
	p, s := open_(t, demo)
	defer s.Close()
	h := string(p.render())
	has(t, h, "<title>New</title>", "Changed &lt;b&gt;", "waited", ">2,4,6<", "blocked", "<em>written</em>", `data-more="yes"`, "background-color:red")
	if strings.Contains(h, "secret") || strings.Contains(h, "<script") {
		t.Error("hidden things are shown")
	}
	if len(p.errs) != 1 || !strings.Contains(p.errs[0], "one bad script") {
		t.Error("errors:", p.errs)
	}
	for i := 1; i < 3; i++ {
		if to := p.click(link(t, h, "[ Add")); to != "" {
			t.Error("went to", to)
		}
	}
	h = string(p.render())
	has(t, h, "<b>item 1</b>", "<b>item 2</b>", `<p id="n">2</p>`)
	p.click(link(t, h, "[ ]"))
	h = string(p.render())
	has(t, h, "<title>checked true</title>", "[x]")
	if to := p.click(link(t, h, "two")); to != s.URL+"/three" {
		t.Error("the script's address:", to)
	}
}

func TestHostile(t *testing.T) {
	for _, b := range []string{`<script>while(true){}</script>`, `<script>function f(){f()} f()</script>`, `<script>setInterval(()=>{for(var i=0;i<1e9;i++);},1)</script>`,
		`<script>var a=document.body;a.appendChild(a)</script>`, `<script>__put(1,99999,0)</script>`, `<script>__sethtml(-5,"x")</script>`, `<script>document.querySelector("((")</script>`,
		`<script>(async()=>{while(true)await 0})()</script>`} {
		t0 := time.Now()
		p, s := open_(t, "<body><p>still here</p>"+b)
		h := string(p.render())
		s.Close()
		if !strings.Contains(h, "still here") {
			t.Error(b, h)
		}
		if d := time.Since(t0); d > jsTime+4*time.Second {
			t.Error(b, "took", d)
		}
	}
}

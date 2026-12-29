package main

import (
	_ "embed"
	"fmt"
	"io"
	"net/http"
	neturl "net/url"
	"strconv"
	"strings"
	"time"

	"github.com/andybalholm/cascadia"
	"github.com/dop251/goja"
	"golang.org/x/net/html"
	"golang.org/x/net/html/atom"
)

// JavaScript for Tandem's browser. The engine is goja (MIT). This file gives scripts a page they can read and change; prelude.js builds the
// usual document, window and element objects on top. There is no layout: scripts that ask where something is on the screen get zeros.
//
//go:embed prelude.js
var prelude string

const (
	jsTime    = 12 * time.Second // for everything a page wants to do before it is shown, or after a click
	jsScripts = 40
	jsSource  = 3 << 20
	jsFetches = 30
)

type page struct {
	vm      *goja.Runtime
	doc     *html.Node
	url     *neturl.URL
	c       *http.Client
	nodes   []*html.Node
	ids     map[*html.Node]int
	current *html.Node // the script that is running, for document.write
	fetches int
	errs    []string
}

func (p *page) id(n *html.Node) int {
	if n == nil {
		return 0
	}
	if i, ok := p.ids[n]; ok {
		return i
	}
	p.nodes = append(p.nodes, n)
	p.ids[n] = len(p.nodes)
	return len(p.nodes)
}
func (p *page) node(i int) *html.Node {
	if i < 1 || i > len(p.nodes) {
		panic(p.vm.NewTypeError("no such element"))
	}
	return p.nodes[i-1]
}
func attrOf(n *html.Node, k string) (string, bool) {
	for _, a := range n.Attr {
		if a.Key == k {
			return a.Val, true
		}
	}
	return "", false
}
func setAttr(n *html.Node, k, v string) {
	for i := range n.Attr {
		if n.Attr[i].Key == k {
			n.Attr[i].Val = v
			return
		}
	}
	n.Attr = append(n.Attr, html.Attribute{Key: k, Val: v})
}
func textOf(n *html.Node, b *strings.Builder) {
	if n.Type == html.TextNode {
		b.WriteString(n.Data)
	}
	for c := n.FirstChild; c != nil; c = c.NextSibling {
		textOf(c, b)
	}
}
func clear(n *html.Node) {
	for n.FirstChild != nil {
		n.RemoveChild(n.FirstChild)
	}
}
func inside(n, in *html.Node) bool {
	for ; n != nil; n = n.Parent {
		if n == in {
			return true
		}
	}
	return false
}
func (p *page) fragment(s string, ctx *html.Node) []*html.Node {
	if ctx == nil || ctx.Type != html.ElementNode {
		ctx = &html.Node{Type: html.ElementNode, Data: "body"}
	}
	l, _ := html.ParseFragment(strings.NewReader(s), &html.Node{Type: html.ElementNode, Data: ctx.Data, DataAtom: atom.Lookup([]byte(ctx.Data))})
	return l
}

func (p *page) natives() {
	set := func(n string, f any) { p.vm.Set(n, f) }
	set("__root", func() int { return p.id(p.doc) })
	set("__kind", func(i int) int { return int(p.node(i).Type) })
	set("__tag", func(i int) string { return p.node(i).Data })
	set("__get", func(i int, k string) any {
		if v, ok := attrOf(p.node(i), strings.ToLower(k)); ok {
			return v
		}
		return nil
	})
	set("__set", func(i int, k, v string) { setAttr(p.node(i), strings.ToLower(k), v) })
	set("__del", func(i int, k string) {
		n := p.node(i)
		for j := range n.Attr {
			if n.Attr[j].Key == strings.ToLower(k) {
				n.Attr = append(n.Attr[:j], n.Attr[j+1:]...)
				return
			}
		}
	})
	set("__attrs", func(i int) []string {
		o := []string{}
		for _, a := range p.node(i).Attr {
			o = append(o, a.Key)
		}
		return o
	})
	set("__text", func(i int) string { var b strings.Builder; textOf(p.node(i), &b); return b.String() })
	set("__settext", func(i int, s string) {
		n := p.node(i)
		if n.Type != html.ElementNode {
			n.Data = s
			return
		}
		clear(n)
		n.AppendChild(&html.Node{Type: html.TextNode, Data: s})
	})
	set("__html", func(i int, outer bool) string {
		var b strings.Builder
		if outer {
			html.Render(&b, p.node(i))
			return b.String()
		}
		for c := p.node(i).FirstChild; c != nil; c = c.NextSibling {
			html.Render(&b, c)
		}
		return b.String()
	})
	set("__sethtml", func(i int, s string) {
		n := p.node(i)
		clear(n)
		for _, c := range p.fragment(s, n) {
			n.AppendChild(c)
		}
	})
	set("__parse", func(s string, i int) []int {
		o := []int{}
		for _, c := range p.fragment(s, p.node(i)) {
			o = append(o, p.id(c))
		}
		return o
	})
	set("__kids", func(i int) []int {
		o := []int{}
		for c := p.node(i).FirstChild; c != nil; c = c.NextSibling {
			o = append(o, p.id(c))
		}
		return o
	})
	set("__parent", func(i int) int { return p.id(p.node(i).Parent) })
	set("__next", func(i int) int { return p.id(p.node(i).NextSibling) })
	set("__prev", func(i int) int { return p.id(p.node(i).PrevSibling) })
	set("__make", func(kind int, s string) int {
		n := &html.Node{Type: html.NodeType(kind), Data: s}
		if kind == int(html.ElementNode) {
			n.DataAtom = atom.Lookup([]byte(s))
		}
		return p.id(n)
	})
	set("__clone", func(i int, deep bool) int {
		var cp func(n *html.Node) *html.Node
		cp = func(n *html.Node) *html.Node {
			m := &html.Node{Type: n.Type, Data: n.Data, DataAtom: n.DataAtom, Attr: append([]html.Attribute{}, n.Attr...)}
			if deep {
				for c := n.FirstChild; c != nil; c = c.NextSibling {
					m.AppendChild(cp(c))
				}
			}
			return m
		}
		return p.id(cp(p.node(i)))
	})
	set("__put", func(parent, child, before int) {
		a, c := p.node(parent), p.node(child)
		if inside(a, c) {
			panic(p.vm.NewTypeError("an element can't go into itself"))
		}
		var b *html.Node
		if before > 0 {
			if b = p.node(before); b.Parent != a {
				panic(p.vm.NewTypeError("the element to put it before isn't there"))
			}
			if b == c {
				return
			}
		}
		if c.Parent != nil {
			c.Parent.RemoveChild(c)
		}
		a.InsertBefore(c, b)
	})
	set("__drop", func(i int) {
		if n := p.node(i); n.Parent != nil {
			n.Parent.RemoveChild(n)
		}
	})
	set("__find", func(i int, sel string, all bool) []int {
		s, err := cascadia.ParseGroup(sel)
		if err != nil {
			panic(p.vm.NewTypeError("this selector isn't understood: " + sel))
		}
		o := []int{}
		if all {
			for _, n := range cascadia.QueryAll(p.node(i), s) {
				o = append(o, p.id(n))
			}
		} else if n := cascadia.Query(p.node(i), s); n != nil {
			o = append(o, p.id(n))
		}
		return o
	})
	set("__is", func(i int, sel string) bool {
		s, err := cascadia.ParseGroup(sel)
		return err == nil && p.node(i).Type == html.ElementNode && s.Match(p.node(i))
	})
	set("__write", func(s string) {
		at := p.current
		if at == nil || at.Parent == nil {
			return
		}
		next := at.NextSibling
		for _, c := range p.fragment(s, at.Parent) {
			at.Parent.InsertBefore(c, next)
		}
	})
	set("__log", func(s string) {
		if len(p.errs) < 20 {
			p.errs = append(p.errs, s)
		}
	})
	set("__url", func(s string) string {
		if u, err := p.url.Parse(s); err == nil {
			return u.String()
		}
		return s
	})
	// Pages may only read answers from the site they came from. (Real browsers also let other sites opt in; that isn't here yet.)
	set("__fetch", func(method, to, body, kind string) map[string]any {
		u, err := p.url.Parse(to)
		if err != nil || u.Scheme != p.url.Scheme || u.Host != p.url.Host {
			return map[string]any{"error": "Tandem's browser only lets a page load data from its own site"}
		}
		if p.fetches++; p.fetches > jsFetches {
			return map[string]any{"error": "too many requests"}
		}
		r, err := http.NewRequest(method, u.String(), strings.NewReader(body))
		if err != nil {
			return map[string]any{"error": err.Error()}
		}
		r.Header.Set("User-Agent", agent)
		if kind != "" {
			r.Header.Set("Content-Type", kind)
		}
		q, err := p.c.Do(r)
		if err != nil {
			return map[string]any{"error": explain(err)}
		}
		defer q.Body.Close()
		if q.Request.URL.Host != p.url.Host {
			return map[string]any{"error": "the answer came from another site"}
		}
		b, _ := io.ReadAll(io.LimitReader(q.Body, 3<<20))
		return map[string]any{"status": q.StatusCode, "text": string(b), "url": q.Request.URL.String(), "type": q.Header.Get("Content-Type")}
	})
}

// limited runs f, and interrupts it when the time for this page is over
func (p *page) limited(d time.Duration, f func()) {
	p.vm.ClearInterrupt()
	t := time.AfterFunc(d, func() { p.vm.Interrupt("time") })
	defer t.Stop()
	defer func() {
		if e := recover(); e != nil && len(p.errs) < 20 {
			p.errs = append(p.errs, fmt.Sprint(e))
		}
	}()
	f()
}
func (p *page) run(name, src string) {
	if _, err := p.vm.RunScript(name, src); err != nil && len(p.errs) < 20 {
		s := err.Error()
		if len(s) > 200 {
			s = s[:200]
		}
		p.errs = append(p.errs, s)
	}
}

func scripts(n *html.Node, o *[]*html.Node) {
	if n.Type == html.ElementNode && n.Data == "script" {
		*o = append(*o, n)
	}
	for c := n.FirstChild; c != nil; c = c.NextSibling {
		scripts(c, o)
	}
}

// scripted tells whether a page has anything for the engine to do
func scripted(b []byte) bool {
	s := strings.ToLower(string(b))
	return strings.Contains(s, "<script") || strings.Contains(s, " onclick=")
}

func newPage(c *http.Client, at *neturl.URL, body []byte) *page {
	doc, err := html.Parse(strings.NewReader(string(body)))
	if err != nil {
		return nil
	}
	var l []*html.Node
	scripts(doc, &l)
	p := &page{vm: goja.New(), doc: doc, url: at, c: c, ids: map[*html.Node]int{}}
	p.vm.SetMaxCallStackSize(400)
	p.natives()
	p.vm.Set("__here", at.String())
	p.limited(jsTime, func() {
		p.run("prelude", prelude)
		var late []*html.Node
		total := 0
		do := func(s *html.Node) {
			var src string
			if u, ok := attrOf(s, "src"); ok {
				q, err := at.Parse(u)
				if err != nil || (q.Scheme != "http" && q.Scheme != "https") {
					return
				}
				r, err := get(c, q.String(), "*/*")
				if err != nil {
					return
				}
				b, _ := io.ReadAll(io.LimitReader(r.Body, 1<<20))
				r.Body.Close()
				if r.StatusCode != 200 {
					return
				}
				src = string(b)
			} else {
				var b strings.Builder
				textOf(s, &b)
				src = b.String()
			}
			if total += len(src); total > jsSource {
				return
			}
			p.run("names", "__names()")
			p.current = s
			p.run("script", src)
			p.current = nil
		}
		for i, s := range l {
			t, _ := attrOf(s, "type")
			if t = strings.ToLower(t); i >= jsScripts || (t != "" && t != "text/javascript" && t != "application/javascript") {
				continue // modules aren't supported yet
			}
			_, d := attrOf(s, "defer")
			_, src := attrOf(s, "src")
			if d && src {
				late = append(late, s)
			} else {
				do(s)
			}
		}
		for _, s := range late {
			do(s)
		}
		p.run("ready", "__ready()")
		p.settle(4000)
	})
	return p
}

// settle lets the timers of the next few seconds happen, one by one
func (p *page) settle(ms int64) {
	v, err := p.vm.RunString("__clock()")
	if err != nil {
		return
	}
	step, _ := goja.AssertFunction(p.vm.Get("__step"))
	for i := 0; i < 3000 && step != nil; i++ {
		if v, err := step(goja.Undefined(), p.vm.ToValue(v.ToInteger()+ms)); err != nil || !v.ToBoolean() {
			return
		}
	}
}

// render gives the page as it is now. Whatever reacts to a click becomes a link to js:NUMBER.
func (p *page) render() []byte {
	hot := map[*html.Node]int{}
	p.limited(2*time.Second, func() {
		if v, err := p.vm.RunString("__hot()"); err == nil {
			var ids []int
			if p.vm.ExportTo(v, &ids) == nil {
				for _, i := range ids {
					hot[p.node(i)] = i
				}
			}
		}
	})
	var cp func(n *html.Node, in bool) *html.Node
	cp = func(n *html.Node, in bool) *html.Node {
		m := &html.Node{Type: n.Type, Data: n.Data, DataAtom: n.DataAtom, Attr: append([]html.Attribute{}, n.Attr...)}
		if n.Type == html.ElementNode {
			if n.Data == "script" || (rich && n.Data == "noscript") {
				return nil
			}
			if i, ok := hot[n]; ok && rich && n.Data != "body" && n.Data != "html" {
				m.Attr = append(m.Attr, html.Attribute{Key: "data-tandem-js", Val: strconv.Itoa(i)})
			}
			if rich {
				for k := n.FirstChild; k != nil; k = k.NextSibling {
					if q := cp(k, in); q != nil {
						m.AppendChild(q)
					}
				}
				return m
			}
			if s, ok := attrOf(n, "style"); ok && strings.Contains(strings.ReplaceAll(s, " ", ""), "display:none") {
				return nil
			}
			if _, ok := attrOf(n, "hidden"); ok {
				return nil
			}
		}
		i, h := hot[n]
		if v, ok := attrOf(n, "href"); !h && ok && n.Data == "a" && strings.HasPrefix(strings.ToLower(v), "javascript:") {
			i, h = p.id(n), true
		}
		to := m
		if h && !in {
			ref := fmt.Sprintf("js:%d", i)
			if n.Data == "a" {
				setAttr(m, "href", ref)
			} else {
				a := &html.Node{Type: html.ElementNode, Data: "a", Attr: []html.Attribute{{Key: "href", Val: ref}}}
				if n.Data == "input" {
					v, _ := attrOf(n, "value")
					if t, _ := attrOf(n, "type"); t == "checkbox" || t == "radio" {
						v = "[ ]"
						if _, on := attrOf(n, "checked"); on {
							v = "[x]"
						}
					}
					a.AppendChild(&html.Node{Type: html.TextNode, Data: v})
					return a
				}
				m.AppendChild(a)
				to = a
			}
			in = true
		}
		if n.Data == "button" && n.Type == html.ElementNode {
			to.AppendChild(&html.Node{Type: html.TextNode, Data: "[ "})
		}
		for c := n.FirstChild; c != nil; c = c.NextSibling {
			if q := cp(c, in || n.Data == "a"); q != nil {
				to.AppendChild(q)
			}
		}
		if n.Data == "button" && n.Type == html.ElementNode {
			to.AppendChild(&html.Node{Type: html.TextNode, Data: " ] "})
		}
		return m
	}
	var b strings.Builder
	html.Render(&b, cp(p.doc, false))
	return []byte(b.String())
}

// click tells the page about a click. It returns where to go, if the click leads to another page.
func (p *page) click(i int) (to string) {
	p.fetches = 0
	p.limited(jsTime, func() {
		p.vm.Set("__clicked", i)
		p.run("click", "__click(__clicked)")
		p.settle(2000)
		if v, err := p.vm.RunString("__go()"); err == nil {
			to = v.String()
		}
	})
	return to
}

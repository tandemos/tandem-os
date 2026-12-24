// The objects a page expects, on top of the few functions js.go gives. Written for Tandem.
var window = this, self = this, globalThis = this, top = this, parent = this;
(function () {
  "use strict";
  var wrap = new Map(), G = window, on = new Map(), timers = [], clock = 0, tid = 0, go = "";
  class Node {
    constructor(id) { Object.defineProperty(this, "_", { value: id }); }
    get nodeType() { return { 1: 3, 2: 9, 3: 1, 4: 8, 5: 10 }[__kind(this._)] || 11; }
    get nodeName() { return this.nodeType === 1 ? this.tagName : this.nodeType === 3 ? "#text" : this.nodeType === 9 ? "#document" : "#comment"; }
    get parentNode() { return node(__parent(this._)); } get parentElement() { var p = this.parentNode; return p && p.nodeType === 1 ? p : null; }
    get childNodes() { return list(__kids(this._)); } get firstChild() { return this.childNodes[0] || null; } get lastChild() { var c = this.childNodes; return c[c.length - 1] || null; }
    get nextSibling() { return node(__next(this._)); } get previousSibling() { return node(__prev(this._)); }
    get textContent() { return __text(this._); } set textContent(v) { __settext(this._, v == null ? "" : String(v)); }
    get nodeValue() { return this.nodeType === 3 ? __text(this._) : null; } set nodeValue(v) { __settext(this._, String(v)); }
    get data() { return this.nodeValue; } set data(v) { this.nodeValue = v; }
    get ownerDocument() { return document; } get isConnected() { return document.contains(this); }
    hasChildNodes() { return __kids(this._).length > 0; }
    contains(n) { for (; n; n = n.parentNode) if (n === this) return true; return false; }
    appendChild(c) { return this.insertBefore(c, null); }
    insertBefore(c, b) { if (c instanceof Fragment) { c.childNodes.forEach((k) => __put(this._, k._, b ? b._ : 0)); return c; } __put(this._, c._, b ? b._ : 0); return c; }
    removeChild(c) { __drop(c._); return c; }
    replaceChild(n, o) { this.insertBefore(n, o); __drop(o._); return o; }
    cloneNode(deep) { return node(__clone(this._, !!deep)); }
    append(...a) { a.forEach((x) => this.appendChild(asNode(x))); } prepend(...a) { var f = this.firstChild; a.forEach((x) => this.insertBefore(asNode(x), f)); }
    remove() { __drop(this._); }
    before(...a) { a.forEach((x) => this.parentNode.insertBefore(asNode(x), this)); } after(...a) { var n = this.nextSibling; a.forEach((x) => this.parentNode.insertBefore(asNode(x), n)); }
    replaceWith(...a) { this.before(...a); this.remove(); } replaceChildren(...a) { this.textContent = ""; this.append(...a); }
    querySelector(s) { return node(__find(this._, String(s), false)[0]); } querySelectorAll(s) { return list(__find(this._, String(s), true)); }
    getElementsByTagName(s) { return this.querySelectorAll(s); } getElementsByClassName(s) { return this.querySelectorAll(s.trim().split(/\s+/).map((c) => "." + c).join("")); }
    addEventListener(t, f) { listen(this, t, f); } removeEventListener(t, f) { var m = on.get(this); if (m && m[t]) m[t] = m[t].filter((g) => g !== f); }
    dispatchEvent(e) { return fire(this, e); }
  }
  class Element extends Node {
    get tagName() { return __tag(this._).toUpperCase(); } get localName() { return __tag(this._); }
    get children() { return this.childNodes.filter((n) => n.nodeType === 1); } get childElementCount() { return this.children.length; }
    get firstElementChild() { return this.children[0] || null; } get lastElementChild() { var c = this.children; return c[c.length - 1] || null; }
    get nextElementSibling() { var n = this.nextSibling; while (n && n.nodeType !== 1) n = n.nextSibling; return n; } get previousElementSibling() { var n = this.previousSibling; while (n && n.nodeType !== 1) n = n.previousSibling; return n; }
    get innerHTML() { return __html(this._, false); } set innerHTML(v) { __sethtml(this._, v == null ? "" : String(v)); }
    get outerHTML() { return __html(this._, true); } get innerText() { return this.textContent; } set innerText(v) { this.textContent = v; }
    getAttribute(k) { return __get(this._, k); } setAttribute(k, v) { __set(this._, k, String(v)); } removeAttribute(k) { __del(this._, k); } hasAttribute(k) { return __get(this._, k) !== null; }
    getAttributeNames() { return __attrs(this._); } toggleAttribute(k, f) { var h = this.hasAttribute(k); if (f === undefined) f = !h; if (f) this.setAttribute(k, ""); else this.removeAttribute(k); return f; }
    insertAdjacentHTML(w, h) { var up = w === "beforebegin" || w === "afterend", at = w === "beforebegin" ? this : w === "afterend" ? this.nextSibling : w === "afterbegin" ? this.firstChild : null, p = up ? this.parentNode : this; __parse(String(h), p._).forEach((i) => __put(p._, i, at ? at._ : 0)); }
    insertAdjacentElement(w, e) { w === "beforebegin" ? this.before(e) : w === "afterend" ? this.after(e) : w === "afterbegin" ? this.prepend(e) : this.append(e); return e; }
    matches(s) { return __is(this._, s); } closest(s) { for (var n = this; n && n.nodeType === 1; n = n.parentNode) if (n.matches(s)) return n; return null; }
    get classList() { var e = this, get = () => e.className.split(/\s+/).filter(Boolean), put = (l) => { e.className = l.join(" "); }; return { add: (...a) => put([...new Set([...get(), ...a])]), remove: (...a) => put(get().filter((c) => !a.includes(c))), contains: (c) => get().includes(c), toggle: (c, f) => { var h = get().includes(c); if (f === undefined) f = !h; put(f ? [...new Set([...get(), c])] : get().filter((x) => x !== c)); return f; }, replace: (a, b) => put(get().map((c) => (c === a ? b : c))), forEach: (f) => get().forEach(f), get length() { return get().length; }, toString: () => e.className }; }
    get style() { var e = this; return new Proxy({}, { get(_, k) { var r = {}; (e.getAttribute("style") || "").split(";").forEach((d) => { var i = d.indexOf(":"); if (i > 0) r[d.slice(0, i).trim()] = d.slice(i + 1).trim(); }); if (k === "setProperty") return (a, v) => { e.style[a] = v; }; if (k === "removeProperty") return (a) => { e.style[a] = ""; }; if (k === "getPropertyValue") return (a) => r[a] || ""; if (k === "cssText") return e.getAttribute("style") || ""; return typeof k === "string" ? r[dash(k)] || "" : undefined; }, set(_, k, v) { if (k === "cssText") { e.setAttribute("style", v); return true; } var o = (e.getAttribute("style") || "").split(";").filter((d) => d.trim() && d.split(":")[0].trim() !== dash(k)); if (v !== "" && v != null) o.push(dash(k) + ":" + v); e.setAttribute("style", o.join(";")); return true; } }); }
    get dataset() { var e = this; return new Proxy({}, { get: (_, k) => { var v = typeof k === "string" ? e.getAttribute("data-" + dash(k)) : null; return v === null ? undefined : v; }, set: (_, k, v) => { e.setAttribute("data-" + dash(k), v); return true; }, has: (_, k) => e.hasAttribute("data-" + dash(k)) }); }
    get value() { if (this.localName === "textarea") return this.textContent; if (this.localName === "select") { var o = this.querySelector("option[selected]") || this.querySelector("option"); return o ? o.getAttribute("value") || o.textContent : ""; } return this.getAttribute("value") || ""; } set value(v) { if (this.localName === "textarea") this.textContent = v; else this.setAttribute("value", v); }
    get content() { return this.localName === "template" ? this : this.getAttribute("content"); }
    getBoundingClientRect() { return { x: 0, y: 0, top: 0, left: 0, right: 0, bottom: 0, width: 0, height: 0 }; } getClientRects() { return []; }
    focus() {} blur() {} scrollIntoView() {} scrollTo() {} animate() { return { finished: Promise.resolve(), cancel() {} }; } attachShadow() { return this; }
    click() { fire(this, new Event("click", { bubbles: true, cancelable: true })); }
    getContext() { return null; } submit() {}
    get attributes() { return this.getAttributeNames().map((n) => ({ name: n, value: this.getAttribute(n) })); }
  }
  class Fragment extends Node { getElementById(i) { return this.querySelector("#" + i); } get children() { return this.childNodes.filter((n) => n.nodeType === 1); } }
  ["id", "className:class", "title", "lang", "name", "type", "placeholder", "alt", "rel", "target", "htmlFor:for", "role", "width", "height", "method"].forEach((p) => { var [k, a] = p.split(":"); a = a || k; Object.defineProperty(Element.prototype, k, { get() { return this.getAttribute(a) || ""; }, set(v) { this.setAttribute(a, v); }, configurable: true }); });
  ["href", "src", "action"].forEach((k) => Object.defineProperty(Element.prototype, k, { get() { var v = this.getAttribute(k); return v === null ? "" : __url(v); }, set(v) { this.setAttribute(k, v); }, configurable: true }));
  ["hidden", "checked", "disabled", "selected", "open", "async", "defer"].forEach((k) => Object.defineProperty(Element.prototype, k, { get() { return this.hasAttribute(k); }, set(v) { this.toggleAttribute(k, !!v); }, configurable: true }));
  ["offsetWidth", "offsetHeight", "offsetTop", "offsetLeft", "clientWidth", "clientHeight", "scrollTop", "scrollLeft", "scrollWidth", "scrollHeight"].forEach((k) => Object.defineProperty(Element.prototype, k, { get() { return 0; }, set() {}, configurable: true }));
  function dash(k) { return k.replace(/[A-Z]/g, (c) => "-" + c.toLowerCase()); }
  function node(id) { if (!id) return null; var w = wrap.get(id); if (!w) { var k = __kind(id); w = k === 3 ? new Element(id) : k === 2 ? document : new Node(id); wrap.set(id, w); } return w; }
  function list(ids) { var l = ids.map(node); l.item = (i) => l[i] || null; return l; }
  function asNode(x) { return x instanceof Node ? x : document.createTextNode(String(x)); }
  function listen(o, t, f) { if (!f) return; var m = on.get(o); if (!m) on.set(o, (m = {})); (m[t] = m[t] || []).includes(f) || m[t].push(f); }
  function attrFn(n, t) { if (!(n instanceof Element)) return null; if (typeof n["on" + t] === "function") return n["on" + t]; var s = n.getAttribute("on" + t); return s ? new Function("event", s) : null; }
  function fire(o, e) {
    e.target = e.target || o; var stop = false; e.stopPropagation = () => { stop = true; }; e.stopImmediatePropagation = () => { stop = true; }; e.preventDefault = () => { e.defaultPrevented = true; };
    for (var n = o; n && !stop; n = e.bubbles ? (n === document ? G : n === G ? null : n.parentNode) : null) {
      e.currentTarget = n; var h = n === G || n === document ? (typeof n["on" + e.type] === "function" ? n["on" + e.type] : null) : attrFn(n, e.type);
      if (h && guard(() => h.call(n, e)) === false) e.preventDefault();
      ((on.get(n) || {})[e.type] || []).slice().forEach((f) => { if (!stop) guard(() => (typeof f === "function" ? f.call(n, e) : f.handleEvent(e))); });
    }
    return !e.defaultPrevented;
  }
  function guard(f) { try { return f(); } catch (x) { __log(String((x && x.stack) || x)); } }
  class Event { constructor(t, o) { this.type = t; Object.assign(this, { bubbles: false, cancelable: false, defaultPrevented: false, timeStamp: clock, detail: null }, o || {}); } composedPath() { return [this.target]; } }
  class EventTarget { addEventListener(t, f) { listen(this, t, f); } removeEventListener(t, f) { Node.prototype.removeEventListener.call(this, t, f); } dispatchEvent(e) { return fire(this, e); } }
  class Doc extends Node {
    get documentElement() { return this.querySelector("html"); } get body() { return this.querySelector("body"); } get head() { return this.querySelector("head"); }
    getElementById(i) { return node(__find(this._, '[id="' + String(i).replace(/["\\]/g, "\\$&") + '"]', false)[0]); } getElementsByName(n) { return this.querySelectorAll('[name="' + n + '"]'); }
    createElement(t) { return node(__make(3, String(t).toLowerCase())); } createElementNS(_, t) { return this.createElement(t); } createTextNode(s) { return node(__make(1, String(s))); } createComment(s) { return node(__make(4, String(s))); }
    createDocumentFragment() { var i = __make(3, "template"), f = new Fragment(i); wrap.set(i, f); return f; } createEvent() { return { initEvent(t, b) { Object.assign(this, new Event(t, { bubbles: b })); } }; }
    get title() { var t = this.querySelector("title"); return t ? t.textContent : ""; } set title(v) { var t = this.querySelector("title"); if (!t) { t = this.createElement("title"); (this.head || this.documentElement).appendChild(t); } t.textContent = v; }
    write(...a) { __write(a.join("")); } writeln(...a) { __write(a.join("") + "\n"); } open() {} close() {} execCommand() { return false; } hasFocus() { return true; }
    get scripts() { return this.querySelectorAll("script"); } get links() { return this.querySelectorAll("a[href]"); } get forms() { return this.querySelectorAll("form"); } get images() { return this.querySelectorAll("img"); }
    get activeElement() { return this.body; } get defaultView() { return G; } get location() { return G.location; } set location(v) { G.location = v; } importNode(n, d) { return n.cloneNode(d); } adoptNode(n) { return n; }
  }
  var document = new Doc(__root()); wrap.set(__root(), document); G.document = document; document.readyState = "loading"; document.cookie = ""; document.referrer = ""; document.visibilityState = "visible"; document.hidden = false; document.compatMode = "CSS1Compat"; document.characterSet = "UTF-8"; document.fonts = { ready: Promise.resolve(), load: () => Promise.resolve([]) };
  class URLSearchParams {
    constructor(s) { this.l = []; if (typeof s === "string") s.replace(/^\?/, "").split("&").filter(Boolean).forEach((p) => { var i = p.indexOf("="), d = (x) => decodeURIComponent(x.replace(/\+/g, " ")); this.l.push(i < 0 ? [d(p), ""] : [d(p.slice(0, i)), d(p.slice(i + 1))]); }); else if (s) for (var k in s) this.l.push([k, String(s[k])]); }
    get(k) { var e = this.l.find((p) => p[0] === k); return e ? e[1] : null; } getAll(k) { return this.l.filter((p) => p[0] === k).map((p) => p[1]); } has(k) { return this.get(k) !== null; } delete(k) { this.l = this.l.filter((p) => p[0] !== k); } append(k, v) { this.l.push([k, String(v)]); } set(k, v) { this.delete(k); this.append(k, v); } forEach(f) { this.l.forEach((p) => f(p[1], p[0])); } [Symbol.iterator]() { return this.l[Symbol.iterator](); } toString() { return this.l.map((p) => encodeURIComponent(p[0]) + "=" + encodeURIComponent(p[1])).join("&"); }
  }
  class URL {
    constructor(u, b) { if (b && !/^[a-z][a-z0-9+.-]*:/i.test(u)) { b = new URL(b); u = u.startsWith("//") ? b.protocol + u : u.startsWith("/") ? b.origin + u : /^[?#]/.test(u) ? b.origin + b.pathname + u : b.origin + b.pathname.replace(/[^/]*$/, "") + u; } var m = /^([a-z][a-z0-9+.-]*:)(?:\/\/([^/?#]*))?([^?#]*)(\?[^#]*)?(#.*)?$/i.exec(u); if (!m) throw new TypeError("Invalid URL: " + u); this.protocol = m[1]; this.host = m[2] || ""; this.pathname = m[3] || "/"; this.search = m[4] || ""; this.hash = m[5] || ""; this.hostname = this.host.replace(/:\d+$/, ""); this.port = (/:(\d+)$/.exec(this.host) || [])[1] || ""; this.searchParams = new URLSearchParams(this.search); }
    get origin() { return this.protocol + "//" + this.host; } get href() { return this.origin + this.pathname + this.search + this.hash; } toString() { return this.href; }
  }
  var here = new URL(__here), loc = { assign: (u) => { go = __url(String(u)); }, replace: (u) => { go = __url(String(u)); }, reload() {}, toString: () => here.href };
  ["protocol", "host", "hostname", "port", "pathname", "search", "origin"].forEach((k) => Object.defineProperty(loc, k, { get: () => here[k], set() {} })); Object.defineProperty(loc, "hash", { get: () => here.hash, set: (v) => { here.hash = String(v).startsWith("#") ? v : "#" + v; timers.push({ id: ++tid, at: clock, f: () => fire(G, new Event("hashchange")) }); } }); Object.defineProperty(loc, "href", { get: () => here.href, set: (u) => { go = __url(String(u)); } });
  Object.defineProperty(G, "location", { get: () => loc, set: (u) => { go = __url(String(u)); } });
  function store() { var m = new Map(); return { getItem: (k) => (m.has(String(k)) ? m.get(String(k)) : null), setItem: (k, v) => void m.set(String(k), String(v)), removeItem: (k) => void m.delete(String(k)), clear: () => m.clear(), key: (i) => [...m.keys()][i] || null, get length() { return m.size; } }; }
  class Headers { constructor(o) { this.m = {}; for (var k in o || {}) this.m[k.toLowerCase()] = String(o[k]); } get(k) { return this.m[k.toLowerCase()] || null; } set(k, v) { this.m[k.toLowerCase()] = String(v); } has(k) { return k.toLowerCase() in this.m; } }
  function request(m, u, body, h) { return __fetch(m || "GET", String(u), body == null ? "" : String(body), new Headers(h).get("content-type") || ""); }
  class XMLHttpRequest extends EventTarget { open(m, u) { this.m = m; this.u = u; this.h = {}; this.readyState = 1; } setRequestHeader(k, v) { this.h[k] = v; } getResponseHeader() { return this.t || null; } getAllResponseHeaders() { return ""; } abort() {} overrideMimeType() {} send(b) { var x = this; G.setTimeout(() => { var r = request(x.m, x.u, b, x.h); x.readyState = 4; x.status = r.error ? 0 : r.status; x.responseText = r.text || ""; x.t = r.type; x.response = x.responseType === "json" ? guard(() => JSON.parse(x.responseText)) : x.responseText; if (x.onreadystatechange) guard(() => x.onreadystatechange()); var t = r.error ? "error" : "load"; if (x["on" + t]) guard(() => x["on" + t](new Event(t))); fire(x, new Event(t)); }, 0); } }
  class Observer { constructor() {} observe() {} unobserve() {} disconnect() {} takeRecords() { return []; } }
  Object.assign(G, {
    Node, Element, HTMLElement: Element, DocumentFragment: Fragment, Event, CustomEvent: Event, MouseEvent: Event, KeyboardEvent: Event, EventTarget, URL, URLSearchParams, Headers, XMLHttpRequest, MutationObserver: Observer, IntersectionObserver: Observer, ResizeObserver: Observer, PerformanceObserver: Observer,
    addEventListener: (t, f) => listen(G, t, f), removeEventListener: (t, f) => Node.prototype.removeEventListener.call(G, t, f), dispatchEvent: (e) => fire(G, e),
    setTimeout: (f, d, ...a) => { timers.push({ id: ++tid, at: clock + Math.max(0, +d || 0), f: typeof f === "function" ? () => f(...a) : new Function(String(f)) }); return tid; }, setInterval: (f, d, ...a) => { timers.push({ id: ++tid, at: clock + Math.max(10, +d || 0), every: Math.max(10, +d || 0), f: typeof f === "function" ? () => f(...a) : new Function(String(f)) }); return tid; },
    clearTimeout: (i) => { timers = timers.filter((t) => t.id !== i); }, clearInterval: (i) => { timers = timers.filter((t) => t.id !== i); }, requestAnimationFrame: (f) => G.setTimeout(() => f(clock), 16), cancelAnimationFrame: (i) => G.clearTimeout(i), requestIdleCallback: (f) => G.setTimeout(() => f({ didTimeout: false, timeRemaining: () => 10 }), 1), queueMicrotask: (f) => void Promise.resolve().then(f),
    fetch: (u, o) => { o = o || {}; var r = request(o.method, u && u.url ? u.url : u, o.body, o.headers); return r.error ? Promise.reject(new TypeError(r.error)) : Promise.resolve({ ok: r.status >= 200 && r.status < 300, status: r.status, statusText: "", url: r.url, headers: new Headers({ "content-type": r.type }), text: () => Promise.resolve(r.text), json: () => new Promise((y) => y(JSON.parse(r.text))), clone() { return this; } }); },
    localStorage: store(), sessionStorage: store(), navigator: { userAgent: "Mozilla/5.0 (compatible; TandemWeb/2.0)", language: "en", languages: ["en"], platform: "Tandem", onLine: true, cookieEnabled: false, hardwareConcurrency: 1, maxTouchPoints: 0, sendBeacon: () => false, clipboard: {} }, history: { pushState() {}, replaceState() {}, back() {}, forward() {}, go() {}, length: 1, state: null }, screen: { width: 1024, height: 768 }, innerWidth: 1000, innerHeight: 700, outerWidth: 1000, outerHeight: 700, devicePixelRatio: 1, scrollX: 0, scrollY: 0, pageXOffset: 0, pageYOffset: 0,
    performance: { now: () => clock, mark() {}, measure() {}, getEntriesByType: () => [], timing: {} }, matchMedia: () => ({ matches: false, addListener() {}, addEventListener() {}, removeEventListener() {} }), getComputedStyle: (e) => e.style, scrollTo() {}, scrollBy() {}, scroll() {}, alert: (s) => __log("alert: " + s), confirm: () => false, prompt: () => null, open: () => null, close() {}, focus() {}, print() {}, getSelection: () => null, postMessage() {},
    atob: (s) => { var a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/", o = "", b = 0, n = 0; for (var c of String(s).replace(/[=\s]/g, "")) { b = (b << 6) | a.indexOf(c); n += 6; if (n >= 8) { n -= 8; o += String.fromCharCode((b >> n) & 255); } } return o; }, btoa: (s) => { var a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/", o = ""; s = String(s); for (var i = 0; i < s.length; i += 3) { var x = (s.charCodeAt(i) << 16) | ((s.charCodeAt(i + 1) || 0) << 8) | (s.charCodeAt(i + 2) || 0); o += a[x >> 18] + a[(x >> 12) & 63] + (i + 1 < s.length ? a[(x >> 6) & 63] : "=") + (i + 2 < s.length ? a[x & 63] : "="); } return o; },
  });
  var say = (...a) => __log(a.map((x) => { try { return typeof x === "object" && x && !(x instanceof Node) ? (x.stack ? String(x) : JSON.stringify(x)) : String(x); } catch (e) { return "?"; } }).join(" "));
  G.console = { log: say, info: say, warn: say, error: say, debug() {}, trace() {}, group() {}, groupCollapsed() {}, groupEnd() {}, table: say, time() {}, timeEnd() {}, assert() {}, count() {} };
  // Time on a page runs ahead: up to four seconds of its timers happen before the page is shown
  // one timer a call, so that promises get their turn in between
  G.__step = (end) => { if (!timers.length || go) return false; timers.sort((a, b) => a.at - b.at || a.id - b.id); var t = timers[0]; if (t.at > end) return false; clock = Math.max(clock, t.at); if (t.every) t.at = clock + t.every; else timers.shift(); guard(t.f); return true; };
  // an element with id="menu" is also the variable menu, unless the page has one of its own
  G.__names = () => { document.querySelectorAll("[id]").forEach((e) => { var i = e.id; if (/^[A-Za-z_$][\w$]*$/.test(i) && !(i in G)) Object.defineProperty(G, i, { get: () => document.getElementById(i) || undefined, set: (v) => { Object.defineProperty(G, i, { value: v, writable: true, configurable: true }); }, configurable: true }); }); };
  G.__clock = () => clock; G.__go = () => go;
  G.__ready = () => { document.readyState = "interactive"; fire(document, new Event("DOMContentLoaded", { bubbles: true })); G.setTimeout(() => { document.readyState = "complete"; fire(document, new Event("readystatechange")); fire(G, new Event("load")); }, 0); return ""; };
  G.__hot = () => { var o = new Set(); on.forEach((m, n) => { if (n instanceof Element && ((m.click && m.click.length) || (m.mousedown && m.mousedown.length)) && !["HTML", "BODY", "MAIN"].includes(n.tagName)) o.add(n._); }); document.querySelectorAll("button, [onclick], input[type=button], input[type=submit], input[type=checkbox], input[type=radio], summary, [role=button]").forEach((n) => o.add(n._)); wrap.forEach((n) => { if (n instanceof Element && typeof n.onclick === "function") o.add(n._); }); return [...o]; };
  G.__click = (id) => { go = ""; var n = node(id), t = n.getAttribute("type"); if (n.localName === "input" && t === "checkbox") n.checked = !n.checked; if (n.localName === "input" && t === "radio") { document.querySelectorAll('input[type=radio][name="' + n.name + '"]').forEach((r) => (r.checked = false)); n.checked = true; } ["mousedown", "mouseup"].forEach((k) => fire(n, new Event(k, { bubbles: true, button: 0 }))); var ok = fire(n, new Event("click", { bubbles: true, cancelable: true, button: 0 })); if (n.localName === "input") ["input", "change"].forEach((k) => fire(n, new Event(k, { bubbles: true }))); if (n.localName === "summary") { var d = n.closest("details"); if (d) d.open = !d.open; } var h = n.localName === "a" && ok && !go ? n.getAttribute("href") : null; if (h) { if (/^javascript:/i.test(h)) guard(new Function(h.slice(11))); else if (!h.startsWith("#")) go = __url(h); } return go; };
})();

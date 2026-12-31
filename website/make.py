#!/usr/bin/env python3
"""Puts every page in pages/ into the shared layout and writes it to public/. Run it after a release, with the new numbers below."""
import os, re
VERSION, DATE, SIZE, MACSIZE = "9.8.10", "30 December 2026", "205 MB", "165 MB"
SHA = "dc3ba497fc4c84d28d26f9d871315c5fff3da07a299bb122b31a6cc1fe81d4f9"
MACSHA = "f3cdc36783f1807f61c1bd5db157434f1a56831c7731d07ccd3b5981867c59c6"
SITE = "https://tandem-os.jdj212223.workers.dev"
GH = "https://github.com/tandemos/tandem-os"
os.chdir(os.path.dirname(os.path.abspath(__file__)))
NAV = [("/#platform", "Platform", ""), ("/release", "What's new", "release"), ("/packages", "Packages", "packages"), ("/docs", "Documentation", "docs"), ("/source", "GitHub", "")]
def page(name, title, desc, body):
    nav = "".join(f'<a href="{h}"{" aria-current=page" if name == k and k else ""}>{t}</a>' for h, t, k in NAV)
    path = "/" if name == "index" else "/" + name
    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title}</title>
<meta name="description" content="{desc}">
<meta name="theme-color" content="#ffffff">
<meta property="og:type" content="website">
<meta property="og:title" content="{title}">
<meta property="og:description" content="{desc}">
<meta property="og:url" content="{SITE}{path}">
<meta property="og:image" content="{SITE}/img/share.png">
<meta name="twitter:card" content="summary_large_image">
<link rel="canonical" href="{SITE}{path}">
<link rel="icon" href="/favicon.svg" type="image/svg+xml">
<link rel="preload" href="/fonts/geist.woff2" as="font" type="font/woff2" crossorigin>
<link rel="stylesheet" href="/style.css">
<script src="/app.js" defer></script>{'<script src="/player.js" defer></script>' if name in ("prop-hunt", "snow-world") else ""}
</head>
<body>
<a class="skip" href="#main">Skip to content</a>
<p class="ann"><a href="/release">Tandem {VERSION} is available: four kernels, DOS, and Macs with Apple silicon</a></p>
<header class="bar"><div class="wrap">
  <a class="brand" href="/"><img src="/favicon.svg" alt="" width="28" height="28">Tandem OS</a>
  <button class="menu" aria-expanded="false" aria-controls="nav">Menu</button>
  <nav id="nav" aria-label="Main">{nav}<a class="btn small" href="/download"{" aria-current=page" if name == "download" else ""}>Download</a></nav>
</div></header>
<main id="main">
{body}
</main>
<footer><div class="wrap">
  <div class="foot">
    <p class="brand"><img src="/favicon.svg" alt="" width="28" height="28">Tandem OS</p>
    <div><h2>Platform</h2><a href="/#platform">Architecture</a><a href="/release">What's new in {VERSION}</a><a href="/#quality">Test results</a><a href="/download">Download</a><a href="/packages">Packages</a><a href="{GH}/releases">All versions</a></div>
    <div><h2>Help</h2><a href="/docs">Documentation</a><a href="{GH}/blob/main/docs/REAL-HARDWARE.md">Hardware guide</a><a href="{GH}/issues">Report a problem</a></div>
    <div><h2>Project</h2><a href="/source">Source code</a><a href="{GH}/blob/main/LICENSE">MIT License</a><a href="https://github.com/jdj212223-ctrl/hollow-hours">Hollow Hours</a></div>
  </div>
  <p class="legal">Tandem OS is an independent hobby project, not a company. It isn't affiliated with or endorsed by Anthropic, Apple, Microsoft, Canonical, GNOME or KDE. Their names and marks belong to them. Clawd is Anthropic's mascot. This site uses no cookies or trackers.</p>
</div></footer>
</body>
</html>
"""
for f in sorted(os.listdir("pages")):
    s = open("pages/" + f).read(); head, body = s.split("\n---\n", 1); title, desc = head.strip().split("\n")
    for k, v in (("VERSION", VERSION), ("DATE", DATE), ("SIZE", SIZE), ("MACSIZE", MACSIZE), ("SHA", SHA), ("MACSHA", MACSHA), ("GH", GH)): body = body.replace("{{" + k + "}}", v)
    assert "{{" not in body, f
    open("public/" + f, "w").write(page(f[:-5], title, desc, body.strip())); print(f)

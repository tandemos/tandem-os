//! Tandem's web engine: Blitz (Stylo, the style engine of Firefox; html5ever; Taffy; Parley; Vello) behind a small C interface.
//! It never touches the network itself: it says what it wants, and somebody else gets it.
use anyrender::ImageRenderer;
use anyrender_vello_cpu::VelloCpuImageRenderer;
use blitz_dom::{BaseDocument, DocumentConfig, FontContext, LocalName};
use blitz_html::HtmlDocument;
use blitz_traits::net::{Bytes, NetHandler, NetProvider, Request};
use blitz_traits::shell::{ColorScheme, Viewport};
use parley::fontique::{Blob, GenericFamily};
use std::sync::{Arc, Mutex};

pub struct Want { pub id: u32, pub url: String, handler: Box<dyn NetHandler> }
#[derive(Default)] struct Queue { next: u32, new: Vec<Want>, out: Vec<Want> }
struct Net(Arc<Mutex<Queue>>);
impl NetProvider for Net {
    fn fetch(&self, _doc: usize, r: Request, handler: Box<dyn NetHandler>) {
        if r.url.scheme() == "data" { let u = r.url.to_string(); match data_url(&u) { Some(b) => handler.bytes(u, Bytes::from(b)), None => handler.error(u, "bad data".into()) } return; }
        let mut q = self.0.lock().unwrap(); q.next += 1; let id = q.next; q.new.push(Want { id, url: r.url.to_string(), handler });
    }
}
fn data_url(u: &str) -> Option<Vec<u8>> {
    let (head, body) = u.strip_prefix("data:")?.split_once(',')?; let mut raw = Vec::with_capacity(body.len()); let b = body.as_bytes(); let mut i = 0;
    while i < b.len() { if b[i] == b'%' && i + 2 < b.len() { if let Ok(v) = u8::from_str_radix(core::str::from_utf8(&b[i + 1..i + 3]).ok()?, 16) { raw.push(v); i += 3; continue; } } raw.push(b[i]); i += 1; }
    if !head.ends_with(";base64") { return Some(raw); }
    let mut o = Vec::new(); let (mut a, mut n) = (0u32, 0); for c in raw { let v = match c { b'A'..=b'Z' => c - b'A', b'a'..=b'z' => c - b'a' + 26, b'0'..=b'9' => c - b'0' + 52, b'+' | b'-' => 62, b'/' | b'_' => 63, _ => continue }; a = a << 6 | v as u32; n += 6; if n >= 8 { n -= 8; o.push((a >> n) as u8); } } Some(o)
}
pub struct Fonts(FontContext);
impl Fonts {
    pub fn new(files: Vec<(Vec<u8>, char)>) -> Fonts {                         // s: like Arial, t: like Times, m: every letter as wide
        let mut f = FontContext::new(); let mut fam: [Vec<_>; 3] = Default::default();
        for (d, k) in files { let ids: Vec<_> = f.collection.register_fonts(Blob::new(Arc::new(d)), None).iter().map(|x| x.0).collect(); fam[match k { 't' => 1, 'm' => 2, _ => 0 }].extend(ids); }
        for g in [GenericFamily::SansSerif, GenericFamily::SystemUi, GenericFamily::UiSansSerif] { f.collection.set_generic_families(g, fam[0].iter().copied()); }
        for g in [GenericFamily::Serif, GenericFamily::UiSerif] { f.collection.set_generic_families(g, fam[1].iter().copied()); }
        for g in [GenericFamily::Monospace, GenericFamily::UiMonospace] { f.collection.set_generic_families(g, fam[2].iter().copied()); } Fonts(f)
    }
}
pub struct Page { doc: BaseDocument, q: Arc<Mutex<Queue>>, r: VelloCpuImageRenderer, w: u32, h: u32, first: bool }
impl Page {
    pub fn new(html: &str, url: &str, w: u32, h: u32, fonts: &Fonts) -> Page {
        let q = Arc::new(Mutex::new(Queue::default()));
        let doc: BaseDocument = HtmlDocument::from_html(html, DocumentConfig { viewport: Some(Viewport::new(w, h, 1.0, ColorScheme::Light)), base_url: Some(url.into()), net_provider: Some(Arc::new(Net(q.clone()))), font_ctx: Some(fonts.0.clone()), ..Default::default() }).into();
        Page { doc, q, r: VelloCpuImageRenderer::new(w, h), w, h, first: true }
    }
    pub fn wants(&mut self) -> Option<(u32, String)> { let mut q = self.q.lock().unwrap(); if q.new.is_empty() { return None; } let w = q.new.remove(0); let r = (w.id, w.url.clone()); q.out.push(w); Some(r) }
    pub fn give(&mut self, id: u32, data: Option<&[u8]>) { let w = { let mut q = self.q.lock().unwrap(); match q.out.iter().position(|w| w.id == id) { Some(i) => q.out.remove(i), None => return } }; match data { Some(d) => w.handler.bytes(w.url, Bytes::copy_from_slice(d)), None => w.handler.error(w.url, "not found".into()) } }
    pub fn waiting(&self) -> usize { let q = self.q.lock().unwrap(); q.new.len() + q.out.len() }
    pub fn layout(&mut self) { if self.first { self.first = false; self.doc.resolve_at_time_origin(); } else { self.doc.resolve_at_frame_time(); } }
    pub fn height(&self) -> f32 { self.doc.root_element().final_layout().size.height.max(self.doc.root_element().final_layout().scrollable_overflow_rect.bottom()) }
    pub fn scroll(&mut self, y: f64) { let mut p = self.doc.viewport_scroll(); p.y = y.max(0.0).min((self.height() as f64 - self.h as f64).max(0.0)); self.doc.set_viewport_scroll(p); }
    pub fn scrolled(&self) -> f64 { self.doc.viewport_scroll().y }
    pub fn size(&mut self, w: u32, h: u32) { self.w = w; self.h = h; self.r.resize(w, h); self.doc.set_viewport(Viewport::new(w, h, 1.0, ColorScheme::Light)); }
    pub fn paint(&mut self, out: &mut [u8]) { let (w, h) = (self.w, self.h); let d = &mut self.doc; self.r.reset(); self.r.render(|s| { use anyrender::PaintScene; let _ = &s; blitz_paint::paint_scene(s, d, 1.0, w, h, 0, 0) }, out); }
    pub fn title(&self) -> String { self.doc.find_title_node().map(|n| n.text_content()).unwrap_or_default() }
    pub fn link(&self, x: f32, y: f32) -> Option<String> { let mut n = Some(self.doc.hit(x, y + 0.0)?.node_id); while let Some(i) = n { let e = self.doc.get_node(i)?; if let Some(j) = e.attr(LocalName::from("data-tandem-js")) { return Some(format!("js:{j}")); } if let Some(h) = e.attr(LocalName::from("href")) { return Some(h.to_string()); } n = e.parent; } None }
}

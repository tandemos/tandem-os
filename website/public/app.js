// The desktop style switcher and the copy buttons
const names = { tandem: "Tandem", gnome: "GNOME", kde: "KDE", mac: "Mac", windows: "Windows" };
const tabs = [...document.querySelectorAll('[role="tab"]')], shot = document.getElementById("shot"), panel = document.getElementById("screen");
function pick(tab, focus) {
  const key = tab.id.slice(2);
  for (const t of tabs) { t.setAttribute("aria-selected", t === tab); t.tabIndex = t === tab ? 0 : -1; }
  shot.src = `/img/${key}.png`;
  shot.alt = `The Tandem desktop in ${names[key]} style, with Terminal and Files open`;
  panel.setAttribute("aria-labelledby", tab.id);
  if (focus) tab.focus();
}
tabs.forEach((tab, i) => {
  tab.addEventListener("click", () => pick(tab));
  tab.addEventListener("keydown", (e) => {
    const to = { ArrowRight: i + 1, ArrowLeft: i - 1, Home: 0, End: tabs.length - 1 }[e.key];
    if (to === undefined) return;
    e.preventDefault();
    pick(tabs[(to + tabs.length) % tabs.length], true);
  });
});
addEventListener("load", () => { for (const k in names) new Image().src = `/img/${k}.png`; });
for (const b of document.querySelectorAll("[data-copy]")) b.addEventListener("click", async () => {
  const code = document.getElementById(b.dataset.copy);
  try { await navigator.clipboard.writeText(code.textContent); b.textContent = "Copied"; }
  catch { getSelection().selectAllChildren(code); b.textContent = "Selected"; }
  setTimeout(() => (b.textContent = "Copy"), 1800);
});

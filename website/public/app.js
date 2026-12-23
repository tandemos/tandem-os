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
if (shot) addEventListener("load", () => { for (const k in names) new Image().src = `/img/${k}.png`; });
for (const b of document.querySelectorAll("[data-copy]")) b.addEventListener("click", async () => {
  const code = document.getElementById(b.dataset.copy);
  try { await navigator.clipboard.writeText(code.textContent); b.textContent = "Copied"; }
  catch { getSelection().selectAllChildren(code); b.textContent = "Selected"; }
  setTimeout(() => (b.textContent = "Copy"), 1800);
});

// The menu on small screens
const menu = document.querySelector(".menu"), nav = document.getElementById("nav");
menu?.addEventListener("click", () => menu.setAttribute("aria-expanded", nav.classList.toggle("open")));
nav?.addEventListener("click", (e) => { if (e.target.closest("a")) { nav.classList.remove("open"); menu.setAttribute("aria-expanded", false); } });
// The packages page reads the same signed list as Tandem does
const list = document.querySelector("#pkgs tbody");
if (list) fetch("/poj/index.txt").then((r) => (r.ok ? r.text() : Promise.reject())).then((text) => {
  list.replaceChildren(...text.trim().split("\n").slice(1).map((line) => {
    const [id, name, version, bytes, , about] = line.split("|"), row = document.createElement("tr"), size = bytes > 1e6 ? `${(bytes / 1e6).toFixed(1)} MB` : `${Math.ceil(bytes / 1e3)} KB`;
    [name, about, version, size, `poj install ${id}`].forEach((t, i) => {
      const cell = document.createElement(i ? "td" : "th");
      if (i === 4) { const c = document.createElement("code"); c.textContent = t; cell.append(c); } else cell.textContent = t;
      if (!i) cell.scope = "row";
      row.append(cell);
    });
    return row;
  }));
}).catch(() => { list.firstElementChild.firstElementChild.textContent = "The list couldn't be loaded. Try again in a moment."; });

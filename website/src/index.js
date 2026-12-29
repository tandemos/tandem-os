// Everything in public/ is served directly. Only paths that aren't files get here.
const REPO = "https://github.com/tandemos/tandem-os";
const GO = {
  "/download/tandem.iso": `${REPO}/releases/latest/download/tandem.iso`,
  "/download/mac": `${REPO}/releases/latest/download/Tandem-OS-Mac.zip`,
  "/checksum": `${REPO}/releases/latest/download/SHA256SUMS`,
  "/source": REPO,
};

export default {
  async fetch(request, env) {
    const to = GO[new URL(request.url).pathname.replace(/\/$/, "")];
    return to ? Response.redirect(to, 302) : env.ASSETS.fetch(request);
  },
};

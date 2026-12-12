const http = require("node:http");

// Chromium's loopback bypass must be explicitly disabled by the caller.
async function boundary(origin) {
  const allowed = new URL(origin);
  if (allowed.protocol !== "http:" || allowed.origin !== origin || allowed.hostname !== "127.0.0.1") {
    throw new Error("Boundary only permits an exact HTTP loopback origin");
  }
  const seen = [], blocked = [], redirects = [], captures = [], captureErrors = [];
  const server = http.createServer((request, response) => {
    let url;
    try { url = new URL(request.url); } catch { blocked.push(`invalid ${request.url}`); response.writeHead(400).end(); return; }
    seen.push(`${request.method} ${url.href}`);
    const names = request.rawHeaders.filter((_, index) => index % 2 === 0).map(name => name.toLowerCase());
    const ambiguous = new Set(names).size !== names.length ||
      ["content-length", "transfer-encoding", "trailer", "expect", "upgrade", "proxy-authorization"].some(name => names.includes(name));
    if (url.origin !== origin || url.username || url.password || url.hash || request.method !== "GET" ||
        request.headers.host !== allowed.host || ambiguous) {
      blocked.push(`${request.method} ${url.href}`);
      response.writeHead(403).end();
      return;
    }
    const upstream = http.request(url, { method: "GET", headers: { ...request.headers, host: allowed.host } }, incoming => {
      if (incoming.statusCode >= 300 && incoming.statusCode < 400) {
        redirects.push({ url: url.href, status: incoming.statusCode, location: incoming.headers.location || null });
        incoming.destroy();
        response.writeHead(502, { "content-type": "text/plain" }).end("Redirect blocked by test boundary");
        return;
      }
      if (!url.pathname.startsWith("/api/")) {
        const chunks = [];
        let size = 0, tooLarge = false;
        incoming.on("data", chunk => {
          size += chunk.length;
          if (size > 8 * 1024 * 1024) { tooLarge = true; chunks.length = 0; }
          else if (!tooLarge) chunks.push(chunk);
        });
        incoming.on("end", () => {
          if (tooLarge) captureErrors.push(`Response too large: ${url.href}`);
          else captures.push({ url: url.href, encoding: incoming.headers["content-encoding"], body: Buffer.concat(chunks) });
        });
      }
      response.writeHead(incoming.statusCode, incoming.headers);
      incoming.pipe(response);
      incoming.on("error", () => response.destroy());
    });
    upstream.on("error", () => { if (!response.headersSent) response.writeHead(502); response.end(); });
    response.on("close", () => upstream.destroy());
    upstream.end();
  });
  for (const event of ["checkContinue", "checkExpectation"]) {
    server.on(event, (request, response) => { blocked.push(`${event} ${request.url}`); response.writeHead(403).end(); });
  }
  server.on("connect", (request, socket) => { blocked.push(`CONNECT ${request.url}`); socket.destroy(); });
  server.on("upgrade", (request, socket) => { blocked.push(`UPGRADE ${request.url}`); socket.destroy(); });
  await new Promise(resolve => server.listen(0, "127.0.0.1", resolve));
  return {
    seen, blocked, redirects, captures, captureErrors,
    proxy: { server: `http://127.0.0.1:${server.address().port}`, bypass: "<-loopback>" },
    close: () => new Promise(resolve => { server.close(resolve); server.closeAllConnections(); }),
  };
}

module.exports = { boundary };

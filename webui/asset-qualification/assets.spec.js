const { test, expect } = require("@playwright/test");
const fs = require("node:fs");
const path = require("node:path");
const http = require("node:http");
const net = require("node:net");
const { boundary } = require("./boundary.cjs");

function rawGzip(url) {
  return new Promise((resolve, reject) => {
    const request = http.get(url, { headers: { "accept-encoding": "gzip" } }, response => {
      const chunks = [];
      let size = 0;
      response.on("data", chunk => {
        size += chunk.length;
        if (size > 8 * 1024 * 1024) response.destroy(new Error("Compressed asset exceeds test limit"));
        else chunks.push(chunk);
      });
      response.on("error", reject);
      response.on("end", () => resolve({ status: response.statusCode, headers: response.headers, body: Buffer.concat(chunks) }));
    });
    request.setTimeout(3000, () => request.destroy(new Error("Raw gzip request timed out")));
    request.on("error", reject);
  });
}

async function beforeDeadline(promise, deadline) {
  let timer;
  try {
    return await Promise.race([promise, new Promise((_, reject) => {
      timer = setTimeout(() => reject(new Error("Asset validation exceeded observation deadline")), Math.max(0, deadline - Date.now()));
    })]);
  } finally { clearTimeout(timer); }
}

const mime = {
  ".html": /^text\/html\b/i, ".css": /^text\/css\b/i,
  ".js": /^(?:application|text)\/(?:javascript|x-javascript)\b/i,
  ".mjs": /^(?:application|text)\/(?:javascript|x-javascript)\b/i,
  ".svg": /^image\/svg\+xml\b/i, ".png": /^image\/png\b/i,
  ".jpg": /^image\/jpeg\b/i, ".jpeg": /^image\/jpeg\b/i,
  ".gif": /^image\/gif\b/i, ".webp": /^image\/webp\b/i,
  ".ico": /^image\/(?:x-icon|vnd\.microsoft\.icon)\b/i,
  ".woff": /^font\/woff\b/i, ".woff2": /^font\/woff2\b/i,
  ".ttf": /^font\/ttf\b/i, ".otf": /^font\/otf\b/i,
  ".wasm": /^application\/wasm\b/i, ".json": /^application\/json\b/i,
};

test("boundary blocks a same-origin redirect before an external endpoint is reached", async ({ browser }) => {
  let hits = 0;
  const target = http.createServer((request, response) => { hits++; response.end("unexpected"); });
  await new Promise(resolve => target.listen(0, "127.0.0.1", resolve));
  const destination = `http://127.0.0.1:${target.address().port}/outside`;
  const source = http.createServer((request, response) => {
    const status = Number(request.url.slice(1));
    response.writeHead(status, { location: status === 301 ? "/same-origin" : destination }).end();
  });
  await new Promise(resolve => source.listen(0, "127.0.0.1", resolve));
  const origin = `http://127.0.0.1:${source.address().port}`;
  const guard = await boundary(origin);
  const context = await browser.newContext({ serviceWorkers: "block", proxy: guard.proxy });
  try {
    expect((await rawGzip(destination)).status, "Synthetic destination must be reachable directly").toBe(200);
    expect(hits).toBe(1);
    hits = 0;
    const observed = [];
    context.on("request", request => observed.push(request.url()));
    const page = await context.newPage();
    for (const status of [301, 302, 303, 307, 308]) {
      const response = await page.goto(origin + "/" + status);
      expect(response.status()).toBe(502);
    }
    const direct = await page.goto(destination);
    expect(direct.status()).toBe(403);
    await page.waitForTimeout(500);
    for (const status of [301, 302, 303, 307, 308]) {
      expect(guard.redirects).toContainEqual({ url: `${origin}/${status}`, status, location: status === 301 ? "/same-origin" : destination });
    }
    expect(guard.blocked).toContain(`GET ${destination}`);
    expect(observed).not.toContain(origin + "/same-origin");
    expect(observed.filter(url => url === destination)).toHaveLength(1);
    expect(hits, "Redirect destination must never receive a request").toBe(0);
  } finally {
    await context.close();
    await guard.close();
    await Promise.all([source, target].map(server => new Promise(resolve => { server.close(resolve); server.closeAllConnections(); })));
  }
});

test("boundary rejects ambiguous authority, methods and body framing before upstream", async () => {
  let hits = 0;
  const source = http.createServer((request, response) => { hits++; response.end("ok"); });
  await new Promise(resolve => source.listen(0, "127.0.0.1", resolve));
  const origin = `http://127.0.0.1:${source.address().port}`;
  const authority = new URL(origin).host;
  const guard = await boundary(origin);
  const proxy = new URL(guard.proxy.server);
  const send = wire => new Promise((resolve, reject) => {
    const socket = net.connect(Number(proxy.port), proxy.hostname, () => socket.write(wire));
    let response = "";
    socket.setTimeout(3000, () => socket.destroy(new Error("Proxy test timed out")));
    socket.on("data", chunk => { response += chunk.toString("latin1"); });
    socket.on("end", () => resolve(response));
    socket.on("error", reject);
  });
  try {
    const valid = await send(`GET ${origin}/ HTTP/1.1\r\nHost: ${authority}\r\nConnection: close\r\n\r\n`);
    expect(valid).toMatch(/^HTTP\/1\.1 200\b/);
    expect(valid).toMatch(/\r\n\r\nok$/);
    expect(hits, "Valid GET must reach the upstream through this guard").toBe(1);
    hits = 0;
    const cases = [
      `GET ${origin}/ HTTP/1.1\r\nHost: wrong.example\r\nConnection: close\r\n\r\n`,
      `GET ${origin}/ HTTP/1.1\r\nHost: ${authority}\r\nHost: ${authority}\r\nConnection: close\r\n\r\n`,
      `GET ${origin}/ HTTP/1.1\r\nHost: ${authority}\r\nX-Test: a\r\nX-Test: b\r\nConnection: close\r\n\r\n`,
      `GET http://user:pass@${authority}/ HTTP/1.1\r\nHost: ${authority}\r\nConnection: close\r\n\r\n`,
      `GET http://localhost:${source.address().port}/ HTTP/1.1\r\nHost: localhost:${source.address().port}\r\nConnection: close\r\n\r\n`,
      `GET https://${authority}/ HTTP/1.1\r\nHost: ${authority}\r\nConnection: close\r\n\r\n`,
      `HEAD ${origin}/ HTTP/1.1\r\nHost: ${authority}\r\nConnection: close\r\n\r\n`,
      `POST ${origin}/ HTTP/1.1\r\nHost: ${authority}\r\nContent-Length: 1\r\nConnection: close\r\n\r\nx`,
      `GET ${origin}/ HTTP/1.1\r\nHost: ${authority}\r\nContent-Length: 1\r\nConnection: close\r\n\r\nx`,
      `GET ${origin}/ HTTP/1.1\r\nHost: ${authority}\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n1\r\nx\r\n0\r\n\r\n`,
      `GET ${origin}/ HTTP/1.1\r\nHost: ${authority}\r\nContent-Length: 1\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n0\r\n\r\n`,
    ];
    for (const request of cases) expect(await send(request)).toMatch(/^HTTP\/1\.1 (?:400|403)\b/);
    expect(await send(`CONNECT ${authority} HTTP/1.1\r\nHost: ${authority}\r\n\r\n`)).toBe("");
    expect(await send(`GET ${origin}/ HTTP/1.1\r\nHost: ${authority}\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n\r\n`)).toBe("");
    expect(guard.blocked).toContain(`CONNECT ${authority}`);
    expect(guard.blocked).toContain(`UPGRADE ${origin}/`);
    expect(hits, "Rejected traffic must not reach the allowed upstream").toBe(0);
  } finally {
    await guard.close();
    await new Promise(resolve => { source.close(resolve); source.closeAllConnections(); });
  }
});

test("fresh browser loads staged assets without external requests or writes", async ({ browser, baseURL }, testInfo) => {
  const dist = process.env.WEBUI_ASSET_DIST;
  expect(dist, "Set WEBUI_ASSET_DIST to the minified staged webui_dist directory").toBeTruthy();
  const root = fs.realpathSync(dist);
  const origin = new URL(baseURL).origin;
  const historyURL = baseURL + "/api/v1/history/events?limit=5";
  const streamURL = baseURL + "/api/v1/events";
  const guard = await boundary(origin);
  const context = await browser.newContext({ serviceWorkers: "block", proxy: guard.proxy });
  const external = [], mutations = [], failures = [], errors = [], badResponses = [];
  const historyResponses = [], historyConsole = [], responses = [], assetJobs = [], evidence = [], browserRequests = [];
  const pending = new Set();
  let lastActivity = Date.now(), closing = false;
  const isStream = request => request.method() === "GET" && request.url() === streamURL && request.resourceType() === "eventsource";
  const activity = request => { if (!isStream(request)) lastActivity = Date.now(); };
  try {
    context.on("request", request => {
      pending.add(request); activity(request);
      browserRequests.push(`${request.method()} ${request.url()}`);
      if (new URL(request.url()).origin !== origin) external.push(`observed ${request.method()} ${request.url()}`);
      if (request.method() !== "GET" || request.postDataBuffer() !== null) mutations.push(`observed ${request.method()} ${request.url()}`);
      if (request.redirectedFrom()) external.push(`unexpected redirect ${request.redirectedFrom().url()} -> ${request.url()}`);
    });
    context.on("requestfinished", request => { pending.delete(request); activity(request); });
    context.on("requestfailed", request => {
      pending.delete(request);
      activity(request);
      if (!closing) failures.push(`${request.method()} ${request.url()}: ${request.failure()?.errorText}`);
    });
    context.on("console", message => {
      if (message.type() !== "error" || closing) return;
      lastActivity = Date.now();
      const location = message.location().url;
      const text = message.text();
      if (location === historyURL && text === "Failed to load resource: the server responded with a status of 503 (Service Unavailable)") {
        historyConsole.push(message.page());
      } else errors.push(`${location}: ${text}`);
    });
    context.on("weberror", error => { if (!closing) errors.push(error.error().stack || error.error().message); });
    context.on("response", response => {
      const request = response.request();
      activity(request);
      responses.push(response);
      if (response.status() === 503 && request.method() === "GET" && request.url() === historyURL) {
        historyResponses.push(request.frame().page());
      } else if (response.status() >= 400) badResponses.push(`${response.status()} ${request.url()}`);
      const url = new URL(request.url());
      const staticType = ["document", "stylesheet", "script", "image", "font", "media"].includes(request.resourceType());
      if (url.origin !== origin || (url.pathname.startsWith("/api/") && !staticType)) return;
      assetJobs.push((async () => {
        const relative = url.pathname === "/" ? "index.html" : decodeURIComponent(url.pathname.slice(1));
        const file = path.resolve(root, relative);
        expect(file.startsWith(root + path.sep), `Asset escapes dist: ${request.url()}`).toBe(true);
        expect(fs.realpathSync(file).startsWith(root + path.sep), `Asset symlink escapes dist: ${request.url()}`).toBe(true);
        expect(response.status(), request.url()).toBe(200);
        const expectedMime = mime[path.extname(relative).toLowerCase()];
        expect(expectedMime, `Unsupported static asset MIME: ${relative}`).toBeTruthy();
        const headers = await response.allHeaders();
        expect(headers["content-type"], request.url()).toMatch(expectedMime);
        expect(headers["content-encoding"], request.url()).toBe("gzip");
        expect(await response.body(), `Decoded browser response differs from staged file: ${relative}`).toEqual(fs.readFileSync(file));
        evidence.push({ url: request.url(), type: request.resourceType(), contentType: headers["content-type"], contentEncoding: headers["content-encoding"] });
      })());
      // Attach rejection handling immediately; the test checks all results after observation.
      assetJobs[assetJobs.length - 1].catch(() => {});
    });
    await context.route("**/*", async route => {
      const request = route.request();
      const outside = new URL(request.url()).origin !== origin;
      const mutation = request.method() !== "GET" || request.postDataBuffer() !== null;
      if (outside) external.push(`${request.method()} ${request.url()}`);
      if (mutation) mutations.push(`${request.method()} ${request.url()}`);
      if (outside || mutation) return route.abort("blockedbyclient");
      return route.continue();
    });
    await context.routeWebSocket("**/*", socket => {
      external.push(`WebSocket blocked: ${socket.url()}`);
      socket.close();
    });

    const page = await context.newPage();
    await page.goto(baseURL + "/", { waitUntil: "load" });
    await expect(page.locator("#dashboard")).toBeVisible();
    await expect(page.locator("#status-card")).not.toBeEmpty();
    await expect(page.locator("#safety-controls button").first()).toBeVisible();
    await expect(page.locator("#status-line")).toHaveText(/^(Connected|Snapshot received; refreshing)$/, { timeout: 10000 });
    const declared = await page.evaluate(() => [
      ...Array.from(document.querySelectorAll('script[src]'), el => el.src),
      ...Array.from(document.querySelectorAll('link[rel="stylesheet"][href]'), el => el.href),
    ]);
    expect(declared.some(url => url.endsWith(".js"))).toBe(true);
    expect(declared.some(url => url.endsWith(".css"))).toBe(true);

    // Cover two 2-second SSE reconnect intervals, then require 500 ms without
    // non-stream activity. Never wait indefinitely for a persistent stream.
    const started = Date.now(), deadline = started + 10000;
    let settled = false;
    while (Date.now() < deadline) {
      const ordinary = [...pending].filter(request => !isStream(request));
      if (Date.now() - started >= 4500 && ordinary.length === 0 && Date.now() - lastActivity >= 500) {
        const count = assetJobs.length;
        await beforeDeadline(Promise.all(assetJobs), deadline);
        if (count === assetJobs.length && [...pending].every(isStream) && Date.now() - lastActivity >= 500) {
          settled = true;
          break;
        }
      }
      await new Promise(resolve => setTimeout(resolve, 50));
    }
    expect(settled, "Non-stream network and asset validation did not quiesce within the deadline").toBe(true);
    expect([...pending].filter(request => !isStream(request)).map(request => request.url()), "Outstanding non-stream requests").toEqual([]);
    expect(Date.now() - lastActivity, "Non-stream network activity did not quiesce within the deadline").toBeGreaterThanOrEqual(500);
    expect(responses.some(response => response.url() === streamURL && response.status() === 200), "Startup snapshot stream response").toBe(true);
    for (const url of [baseURL + "/", ...declared]) {
      expect(responses.some(response => response.url() === url), `Missing browser response: ${url}`).toBe(true);
    }
    // Closing ends the observation window; ignore cancellation events caused by teardown.
    closing = true;
    await context.close();
    expect(historyResponses.length, "Expected fixture history 503 for the console exception").toBeGreaterThan(0);
    expect(historyConsole.length, "Each exact history 503 must have a matching browser console error").toBe(historyResponses.length);
    for (const responsePage of new Set(historyResponses)) {
      expect(historyConsole.filter(page => page === responsePage).length, "History console errors must match responses on the same page")
        .toBe(historyResponses.filter(page => page === responsePage).length);
    }
    expect(external, "External requests or WebSockets were blocked").toEqual([]);
    expect(mutations, "Mutating requests were blocked").toEqual([]);
    expect(guard.seen, "Document must traverse the proxy, not bypass loopback").toContain(`GET ${baseURL}/`);
    // URL/method counts detect missing proxy traffic, but do not identify individual
    // requests when several identical requests are in flight.
    for (const request of new Set(browserRequests)) {
      expect(guard.seen.filter(item => item === request).length, `Browser request bypassed proxy: ${request}`)
        .toBeGreaterThanOrEqual(browserRequests.filter(item => item === request).length);
    }
    expect(guard.blocked, "Proxy blocked unexpected transport or request").toEqual([]);
    expect(guard.redirects, "Proxy blocked a redirect before it could be followed").toEqual([]);
    expect(guard.captureErrors, "Proxy raw response capture errors").toEqual([]);
    expect(failures, "Browser request failures").toEqual([]);
    expect(badResponses, "Unexpected HTTP error responses").toEqual([]);
    expect(errors, "Unexpected console errors and uncaught exceptions").toEqual([]);
    await beforeDeadline((async () => {
      for (const asset of evidence) {
        const pathname = new URL(asset.url).pathname;
        const relative = pathname === "/" ? "index.html" : decodeURIComponent(pathname.slice(1));
        const captures = guard.captures.filter(item => item.url === asset.url);
        expect(captures.length, `Missing proxied raw capture: ${asset.url}`)
          .toBe(evidence.filter(item => item.url === asset.url).length);
        for (const capture of captures) {
          expect(capture.encoding, asset.url).toBe("gzip");
          expect(capture.body, `Proxied browser gzip differs from staged sibling: ${relative}`).toEqual(fs.readFileSync(path.join(root, relative) + ".gz"));
        }
        const wire = await rawGzip(asset.url);
        expect(wire.status, asset.url).toBe(200);
        expect(wire.headers["content-encoding"], asset.url).toBe("gzip");
        expect(wire.body, `Raw HTTP gzip differs from staged sibling: ${relative}`).toEqual(fs.readFileSync(path.join(root, relative) + ".gz"));
      }
    })(), deadline);
    await testInfo.attach("asset-response-evidence.json", { body: JSON.stringify(evidence, null, 2), contentType: "application/json" });
    console.log("Asset response evidence:", JSON.stringify(evidence));
    console.log("Exact fixture history 503 responses / console messages:", historyResponses.length, historyConsole.length);
  } catch (error) {
    console.log("Startup diagnostics:", JSON.stringify({ external, mutations, failures, errors, badResponses, proxyBlocked: guard.blocked, redirects: guard.redirects, proxySeen: guard.seen }));
    throw error;
  } finally {
    closing = true;
    await context.close();
    await guard.close();
  }
});

const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { execFileSync } = require("node:child_process");

const ROOT = path.join(__dirname, "..", "..");
const UIS = ["webui", "testui"];
const NETWORK_TAGS = new Set([
  "script", "link", "img", "source", "video", "audio", "object", "iframe", "embed", "track"
]);
const URL_ATTRS = ["src", "href", "poster", "data", "srcset"];

function htmlReferences(html) {
  const refs = [];
  const tagRe = /<([a-zA-Z][\w-]*)\b([^>]*)>/g;
  let tagMatch;
  while ((tagMatch = tagRe.exec(html)) !== null) {
    const tag = tagMatch[1].toLowerCase();
    if (!NETWORK_TAGS.has(tag)) continue;
    for (const attr of URL_ATTRS) {
      const attrRe = new RegExp("\\b" + attr + "\\s*=\\s*([\"'])(.*?)\\1", "gi");
      let attrMatch;
      while ((attrMatch = attrRe.exec(tagMatch[2])) !== null) {
        if (attr === "srcset") {
          for (const part of attrMatch[2].split(",")) {
            const candidate = part.trim().split(/\s+/)[0];
            if (candidate) refs.push(candidate);
          }
        } else {
          refs.push(attrMatch[2]);
        }
      }
    }
  }
  return refs;
}

function cssReferences(css) {
  const text = css.replace(/\/\*[\s\S]*?\*\//g, "");
  const refs = [];
  const urlRe = /url\(\s*(?:(["'])(.*?)\1|([^)'"]*))\s*\)/gi;
  let urlMatch;
  while ((urlMatch = urlRe.exec(text)) !== null) {
    const ref = (urlMatch[2] !== undefined ? urlMatch[2] : urlMatch[3] || "").trim();
    if (ref) refs.push(ref);
  }
  const importRe = /@import\s+(?:url\(\s*)?(["'])(.*?)\1/gi;
  let importMatch;
  while ((importMatch = importRe.exec(text)) !== null) {
    const ref = importMatch[2].trim();
    if (ref) refs.push(ref);
  }
  return refs;
}

function jsDynamicReferences(source) {
  const refs = [];
  const re = /\b(?:fetch|importScripts|sendBeacon)\s*\(\s*(["'`])([^"'`]+)\1|\bnew\s+(?:Worker|EventSource|WebSocket)\s*\(\s*(["'`])([^"'`]+)\3|\bimport\s*\(\s*(["'`])([^"'`]+)\5/gi;
  let match;
  while ((match = re.exec(source)) !== null) {
    refs.push(match[2] || match[4] || match[6]);
  }
  return refs;
}

function externalReason(ref) {
  if (ref.startsWith("//")) return "protocol-relative URL";
  if (/^[a-zA-Z][a-zA-Z0-9+.-]*:/.test(ref) && !ref.startsWith("data:")) return "absolute URL";
  return null;
}

function isNonNetwork(ref) {
  return ref.startsWith("data:") || ref.startsWith("#");
}

function relativeFile(base, ref) {
  return path.resolve(base, ref.split(/[?#]/, 1)[0]);
}

function localReferences(base, refs) {
  const local = new Set();
  for (const raw of refs) {
    const ref = raw.trim();
    if (!ref || isNonNetwork(ref)) continue;
    const reason = externalReason(ref);
    assert.equal(reason, null, `external asset reference "${ref}" (${reason})`);
    local.add(relativeFile(base, ref));
  }
  return local;
}

function packageUi(ui) {
  const out = fs.mkdtempSync(path.join(os.tmpdir(), "wui-assets-"));
  const python = process.env.PYTHON || "python3";
  execFileSync(python, [
    path.join(ROOT, "tools", "minify.py"),
    "--in", path.join(ROOT, ui),
    "--out", out,
    "--gzip"
  ], { stdio: "pipe" });
  return out;
}

function walkJs(dir) {
  const files = [];
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const target = path.join(dir, entry.name);
    if (entry.isDirectory()) files.push(...walkJs(target));
    else if (entry.name.endsWith(".js")) files.push(target);
  }
  return files;
}

for (const ui of UIS) {
  const uiDir = path.join(ROOT, ui);

  test(`${ui} has no external network asset references`, () => {
    const html = fs.readFileSync(path.join(uiDir, "index.html"), "utf8");
    localReferences(uiDir, htmlReferences(html));

    for (const name of fs.readdirSync(uiDir)) {
      if (!name.endsWith(".css")) continue;
      const cssPath = path.join(uiDir, name);
      localReferences(path.dirname(cssPath), cssReferences(fs.readFileSync(cssPath, "utf8")));
    }

    for (const jsPath of walkJs(path.join(uiDir, "js"))) {
      for (const ref of jsDynamicReferences(fs.readFileSync(jsPath, "utf8"))) {
        if (!ref || isNonNetwork(ref)) continue;
        const reason = externalReason(ref);
        assert.equal(reason, null, `external script/API reference "${ref}" (${reason})`);
      }
    }
  });

  test(`${ui} referenced assets are packaged with gzip siblings`, () => {
    const htmlPath = path.join(uiDir, "index.html");
    const refs = new Set([path.join(uiDir, "index.html")]);
    for (const ref of localReferences(uiDir, htmlReferences(fs.readFileSync(htmlPath, "utf8")))) {
      refs.add(ref);
    }
    for (const name of fs.readdirSync(uiDir)) {
      if (!name.endsWith(".css")) continue;
      const cssPath = path.join(uiDir, name);
      for (const ref of localReferences(path.dirname(cssPath), cssReferences(fs.readFileSync(cssPath, "utf8")))) {
        refs.add(ref);
      }
    }

    const out = packageUi(ui);
    try {
      for (const ref of refs) {
        const rel = path.relative(uiDir, ref);
        assert.ok(!rel.startsWith(".."), `referenced asset escapes ${ui}: ${ref}`);
        const packaged = path.join(out, rel);
        assert.ok(fs.existsSync(packaged), `referenced asset is not packaged: ${rel}`);
        assert.ok(fs.existsSync(packaged + ".gz"), `referenced asset has no gzip sibling: ${rel}`);
      }
      assert.ok(fs.existsSync(path.join(out, "index.html")));
      assert.ok(fs.existsSync(path.join(out, "index.html.gz")));
    } finally {
      fs.rmSync(out, { recursive: true, force: true });
    }
  });
}

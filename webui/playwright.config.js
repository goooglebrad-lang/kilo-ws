const { defineConfig } = require("@playwright/test");
const path = require("node:path");

const isolated = !!process.env.WEBUI_ISOLATED_TESTS;
const wcPort = process.env.WEBUI_WC_PORT || "18080";
const simPort = process.env.WEBUI_SIM_PORT || "18081";
for (const port of [wcPort, simPort]) {
  if (!/^[1-9][0-9]*$/.test(port) || Number(port) > 65535) throw new Error("Invalid Web UI test port: " + port);
}
if (wcPort === simPort) throw new Error("WC and simulator test ports must differ");
const baseURL = "http://127.0.0.1:" + (isolated ? "8080" : wcPort);
const server = path.resolve(process.env.WEBUI_SERVER_BINARY || process.env.WATERING_SERVER ||
  path.join(__dirname, "../build/host/bin/sim_wc_server"));
const launch = `
  const fs = require("node:fs");
  const os = require("node:os");
  const path = require("node:path");
  const { spawn } = require("node:child_process");
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), "webui-playwright-"));
  const child = spawn(process.argv[1], process.argv.slice(2), { cwd: directory, stdio: "inherit" });
  const cleanup = () => fs.rmSync(directory, { recursive: true, force: true });
  child.once("error", error => { console.error(error); cleanup(); process.exitCode = 1; });
  child.once("exit", code => { cleanup(); process.exitCode = code === null ? 1 : code; });
  for (const signal of ["SIGINT", "SIGTERM"]) process.once(signal, () => child.kill(signal));
`;
const quote = value => "'" + value.replace(/'/g, "'\\''") + "'";

module.exports = defineConfig({
  testDir: "./tests",
  testIgnore: ["owner*.spec.js"],
  timeout: 30000,
  use: {
    baseURL,
    headless: true,
    viewport: { width: 1280, height: 800 },
  },
  projects: [{ name: "chromium", use: { browserName: "chromium" } }],
  webServer: isolated ? undefined : {
    command: [process.execPath, "-e", launch, server, "--ephemeral", "--wc-port", wcPort,
      "--sim-port", simPort, "--fixture", path.join(__dirname, "../configs/simui_topology.json")].map(quote).join(" "),
    url: baseURL + "/api/v1/status",
    reuseExistingServer: false,
    timeout: 10000,
  },
});

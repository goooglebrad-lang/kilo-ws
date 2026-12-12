const { defineConfig } = require("@playwright/test");
const path = require("node:path");
const owner = require("./playwright.owner-active.config.js");

// Persistent owner storage is confined to a fresh temporary directory, removed
// when the simulator exits; this is not the server's --ephemeral mode.
const launch = `
  const fs = require('node:fs'), os = require('node:os'), path = require('node:path');
  const { spawn } = require('node:child_process');
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'webui-owner-export-'));
  const stateDir = path.join(directory, 'state'); fs.mkdirSync(stateDir);
  const profile = JSON.parse(fs.readFileSync(process.argv[2], 'utf8'));
  profile.devices.push({ role: 'vc', serial: 2, address: 2 });
  profile.zones.push({ ...profile.zones[0], zone_id: '2', destination: 1, vc_serial: 2, soil_serial: 2 });
  const profilePath = path.join(directory, 'profile.json'); fs.writeFileSync(profilePath, JSON.stringify(profile));
  const child = spawn(process.argv[1], ['--state-dir', stateDir, '--control-profile', profilePath,
    '--provision-control', ...process.argv.slice(3)], { cwd: directory, stdio: 'inherit' });
  const cleanup = () => fs.rmSync(directory, { recursive: true, force: true });
  child.once('error', error => { console.error(error); cleanup(); process.exitCode = 1; });
  child.once('exit', code => { cleanup(); process.exitCode = code === null ? 1 : code; });
  for (const signal of ['SIGINT', 'SIGTERM']) process.once(signal, () => child.kill(signal));
`;
const quote = value => "'" + value.replace(/'/g, "'\\''") + "'";
const server = path.resolve(process.env.WEBUI_SERVER_BINARY || process.env.WATERING_SERVER ||
  path.join(__dirname, "../build/host/bin/sim_wc_server"));
const args = [process.execPath, "-e", launch, server,
  path.join(__dirname, "../configs/host-control.flow-observation.json"),
  "--fixture", path.join(__dirname, "../configs/simui_topology.json"),
  "--wc-port", process.env.WEBUI_WC_PORT || "18080", "--sim-port", process.env.WEBUI_SIM_PORT || "18081"];
module.exports = defineConfig({ ...owner, testMatch: ["owner-export.spec.js"], timeout: 90000,
  workers: 1, webServer: { ...owner.webServer, command: args.map(quote).join(" ") } });

const { defineConfig } = require("@playwright/test");

module.exports = defineConfig({
  testDir: "./tests",
  timeout: 30000,
  use: {
    baseURL: "http://127.0.0.1:8080",
    headless: true,
    viewport: { width: 1280, height: 800 },
  },
  projects: [{ name: "chromium", use: { browserName: "chromium" } }],
  webServer: {
    command: "../../build/host/bin/wc_server 8080",
    url: "http://127.0.0.1:8080/api/v1/status",
    reuseExistingServer: true,
    timeout: 10000,
  },
});

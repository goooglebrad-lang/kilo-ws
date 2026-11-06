const { defineConfig } = require("@playwright/test");

module.exports = defineConfig({
  testDir: "./tests",
  testMatch: "boundary.spec.js",
  use: { headless: true, browserName: "chromium" },
});

const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

/* WUI-06 missing-translation guard: every t() key in the web UI must resolve in
 * both dictionaries, and the fallback must never throw. */

function loadI18N() {
  const ctx = vm.createContext({});
  vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", "i18n.js"), "utf8"), ctx);
  return ctx;
}

test("canonical event translation blocks have unique keys and localized entity labels", () => {
  const source = fs.readFileSync(path.join(__dirname, "..", "js", "i18n.js"), "utf8");
  for (const locale of ["en", "ru"]) {
    const blocks = [...source.matchAll(new RegExp("Object\\.assign\\(I18N\\." + locale + ", \\{([\\s\\S]*?)\\n\\}\\);", "g"))];
    const block = blocks.find(match => /\blog_view_events\s*:/.test(match[1]));
    assert.ok(block, `missing ${locale} canonical event block`);
    const keys = [...block[1].matchAll(/^\s*([a-z0-9_]+)\s*:/gm)].map(match => match[1]);
    assert.equal(new Set(keys).size, keys.length, `duplicate key in ${locale} canonical event block`);
  }
  const ctx = loadI18N();
  assert.equal(vm.runInContext("I18N.en.log_events_link", ctx), "Entity link");
  assert.equal(vm.runInContext("I18N.ru.log_events_link", ctx), "Связь с объектом");
});

test("canonical event copy describes loaded scope and all event types in both locales", () => {
  const ctx = loadI18N();
  const en = vm.runInContext("I18N.en", ctx), ru = vm.runInContext("I18N.ru", ctx);
  assert.equal(en.log_events_empty, "No canonical events loaded in this view.");
  assert.equal(ru.log_events_empty, "В этом просмотре нет загруженных канонических событий.");
  assert.match(en.log_events_notice, /retained canonical events/);
  assert.match(en.log_events_notice, /Acknowledgement events.*do not hide or clear a fault/);
  assert.match(ru.log_events_notice, /Сохранённые канонические события/);
  assert.match(ru.log_events_notice, /События подтверждения.*не скрывают и не сбрасывают отказ/);
});

test("EN and RU dictionaries cover every t() key", () => {
  const ctx = loadI18N();
  const en = new Set(Object.keys(vm.runInContext("I18N.en", ctx)));
  const ru = new Set(Object.keys(vm.runInContext("I18N.ru", ctx)));
  const used = new Set();
  const walk = dir => {
    for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
      const p = path.join(dir, entry.name);
      if (entry.isDirectory()) walk(p);
      else if (entry.name.endsWith(".js") && entry.name !== "i18n.js") {
        const text = fs.readFileSync(p, "utf8");
        for (const m of text.matchAll(/\bt\(["']([a-z0-9_]+)["']\)/g)) used.add(m[1]);
      }
    }
  };
  walk(path.join(__dirname, "..", "js"));
  assert.ok(used.size > 0, "expected t() keys to be discoverable");
  for (const key of used) {
    assert.ok(en.has(key), 'missing en translation for t("' + key + '")');
    assert.ok(ru.has(key), 'missing ru translation for t("' + key + '")');
  }
});

test("schedule labels distinguish controller-local recurrence from UTC preview in both locales", () => {
  const ctx = loadI18N();
  for (const locale of ["en", "ru"]) {
    const strings = vm.runInContext("I18N." + locale, ctx);
    assert.equal(strings.watering_policy_field_weekday_mask, locale === "en" ?
      "Weekday mask (Monday=1, Tuesday=2, ... Sunday=64)" :
      "Маска дней недели (понедельник=1, вторник=2, ... воскресенье=64)");
    const local = locale === "en" ? /controller-local/ : /местно[ей]/;
    assert.match(strings.watering_policy_recurrence, local);
    assert.doesNotMatch(strings.watering_policy_recurrence, /UTC/);
    assert.match(strings.watering_policy_field_anchor_epoch, local);
    assert.match(strings.watering_policy_field_anchor_epoch, locale === "en" ? /not UTC/ : /не UTC/);
    for (const name of ["hour", "minute", "extra_hour_1", "extra_minute_1", "extra_hour_2",
      "extra_minute_2", "extra_hour_3", "extra_minute_3"]) {
      assert.match(strings["watering_policy_field_" + name], local);
      assert.doesNotMatch(strings["watering_policy_field_" + name], /UTC/);
    }
    for (const key of ["watering_policy_preview_notice", "watering_policy_next", "watering_policy_close"]) {
      assert.match(strings[key], /UTC/);
    }
  }
});

test("contextual help has distinct, substantive translations", () => {
  const ctx = loadI18N();
  for (const locale of ["en", "ru"]) {
    const strings = vm.runInContext("I18N." + locale, ctx);
    for (const scope of ["legacy_mode", "legacy_schedule", "legacy_line", "owner_policy", "owner_recurrence"]) {
      assert.ok(strings["help_" + scope + "_name"].length >= 10);
      assert.ok(strings["help_" + scope + "_text"].length > 100);
    }
    assert.match(strings.help_owner_policy_text, locale === "en" ? /per plant/i : /на растение/i);
    assert.match(strings.help_owner_recurrence_text, locale === "en" ? /eligibility/ : /допустимости/);
  }
});

test("t() falls back to English, then the key, and never throws", () => {
  const ctx = loadI18N();
  vm.runInContext('currentLocale = "en"', ctx);
  assert.equal(vm.runInContext('t("log_title")', ctx), "Log");
  vm.runInContext('currentLocale = "ru"', ctx);
  assert.equal(vm.runInContext('t("log_title")', ctx), "Журнал");
  vm.runInContext('currentLocale = "xx"', ctx);
  assert.equal(vm.runInContext('t("log_title")', ctx), "Log");
  assert.equal(vm.runInContext('t("nonexistent_key_xyz")', ctx), "nonexistent_key_xyz");
});

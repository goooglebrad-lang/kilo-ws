/* LogList: scalar evidence, not delivery outcomes, with cursor paging. */

function renderLogList(el, entries, opts) {
  const nextCursor = opts && opts.nextCursor;
  const onMore = opts && opts.onMore;

  el.innerHTML = "";

  const title = document.createElement("h3");
  title.textContent = t("log_title");
  el.appendChild(title);

  const wrap = document.createElement("div");
  wrap.className = "scroll";
  const table = document.createElement("table");
  const thead = document.createElement("thead");
  const hr = document.createElement("tr");
  for (const k of ["log_timestamp", "log_channel", "log_scalar_value", "log_time_quality", "log_sample_quality", "log_outcome"]) {
    const th = document.createElement("th");
    th.textContent = t(k);
    hr.appendChild(th);
  }
  thead.appendChild(hr);
  table.appendChild(thead);

  const tbody = document.createElement("tbody");
  if (!entries || entries.length === 0) {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 6;
    td.textContent = t("log_no_entries");
    tr.appendChild(td);
    tbody.appendChild(tr);
  } else {
    for (const e of entries) {
      tbody.appendChild(logRow(e));
    }
  }
  table.appendChild(tbody);
  wrap.appendChild(table);
  el.appendChild(wrap);

  if (nextCursor != null && onMore) {
    const more = document.createElement("button");
    more.type = "button";
    more.className = "show-more";
    more.textContent = t("log_show_more");
    more.addEventListener("click", onMore);
    el.appendChild(more);
  }
}

function logRow(e) {
  const tr = document.createElement("tr");
  const timeValid = e.time_valid === true && typeof e.ts_epoch === "number" &&
    Number.isFinite(e.ts_epoch) && Number.isFinite(new Date(e.ts_epoch * 1000).getTime());
  tr.appendChild(tdText(timeValid ? formatTs(e.ts_epoch) : "\u2014"));
  tr.appendChild(tdText(e.channel == null ? "\u2014" : String(e.channel)));
  tr.appendChild(tdText(typeof e.value === "number" && Number.isFinite(e.value) ? String(e.value) : t("status_unknown")));
  tr.appendChild(tdText(t(timeValid ? "log_time_valid" : e.time_valid === false ? "log_time_invalid" : "status_unknown")));
  tr.appendChild(tdText(t(e.sample_valid === true ? "log_sample_valid" :
    e.sample_valid === false ? "log_sample_invalid" : "status_unknown")));
  // Neither scalar sample validity nor timestamp validity establishes delivery success.
  tr.appendChild(tdText(t("status_unknown")));
  return tr;
}

function tdText(text) {
  const td = document.createElement("td");
  td.textContent = text;
  return td;
}

function formatTs(epoch) {
  if (epoch == null) {
    return "\u2014";
  }
  const d = new Date(epoch * 1000);
  const dd = pad2(d.getDate());
  const mm = pad2(d.getMonth() + 1);
  const yy = String(d.getFullYear()).slice(-2);
  const hh = pad2(d.getHours());
  const mi = pad2(d.getMinutes());
  return dd + "/" + mm + "/" + yy + " " + hh + ":" + mi;
}

function pad2(n) {
  return (n < 10 ? "0" : "") + n;
}

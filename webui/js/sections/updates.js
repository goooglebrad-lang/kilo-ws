/* Updates section: role picker, firmware file upload, progress, hash, activate. */

const updateRoles = {
  wc: 2, /* WC_CCU */
  pc: 0,
  vc: 1,
};

let updateState = {
  role: "wc",
  file: null,
  version: 1,
  received: 0,
  length: 0,
};

async function loadUpdates() {
  renderUpdates(document.getElementById("updates-content"));
}

function renderUpdates(el) {
  el.innerHTML = "";

  const card = document.createElement("div");
  card.className = "config-card";

  const title = document.createElement("h3");
  title.textContent = t("updates_title");
  card.appendChild(title);

  /* Role picker. */
  const roleRow = document.createElement("div");
  roleRow.className = "field";
  const roleLabel = document.createElement("span");
  roleLabel.textContent = t("updates_role");
  const roleSel = document.createElement("select");
  for (const [key, label] of [["wc", "WC"], ["pc", "PC"], ["vc", "VC"]]) {
    const opt = document.createElement("option");
    opt.value = key;
    opt.textContent = label;
    roleSel.appendChild(opt);
  }
  roleSel.value = updateState.role;
  roleSel.addEventListener("change", () => { updateState.role = roleSel.value; });
  roleRow.appendChild(roleLabel);
  roleRow.appendChild(roleSel);
  card.appendChild(roleRow);

  /* Version. */
  const verRow = document.createElement("label");
  verRow.className = "field";
  const verLabel = document.createElement("span");
  verLabel.textContent = t("updates_version");
  const verInput = document.createElement("input");
  verInput.type = "number";
  verInput.min = "1";
  verInput.value = String(updateState.version);
  verInput.addEventListener("change", () => {
    updateState.version = parseInt(verInput.value, 10) || 1;
  });
  verRow.appendChild(verLabel);
  verRow.appendChild(verInput);
  card.appendChild(verRow);

  /* File input. */
  const fileRow = document.createElement("label");
  fileRow.className = "field";
  const fileLabel = document.createElement("span");
  fileLabel.textContent = t("updates_file");
  const fileInput = document.createElement("input");
  fileInput.type = "file";
  fileInput.addEventListener("change", () => {
    updateState.file = fileInput.files && fileInput.files[0] ? fileInput.files[0] : null;
  });
  fileRow.appendChild(fileLabel);
  fileRow.appendChild(fileInput);
  card.appendChild(fileRow);

  /* Progress. */
  const progress = document.createElement("div");
  progress.className = "bar";
  const fill = document.createElement("div");
  fill.className = "bar-fill";
  fill.style.width = "0%";
  progress.appendChild(fill);
  card.appendChild(progress);

  const statusLine = document.createElement("p");
  statusLine.className = "update-status";
  card.appendChild(statusLine);

  /* Actions. */
  const actions = document.createElement("div");
  actions.className = "debug-actions";
  const uploadBtn = document.createElement("button");
  uploadBtn.type = "button";
  uploadBtn.className = "primary";
  uploadBtn.textContent = t("updates_upload");
  const activateBtn = document.createElement("button");
  activateBtn.type = "button";
  activateBtn.textContent = t("updates_activate");
  const cancelBtn = document.createElement("button");
  cancelBtn.type = "button";
  cancelBtn.textContent = t("diagnostics_cancel");
  actions.appendChild(uploadBtn);
  actions.appendChild(activateBtn);
  actions.appendChild(cancelBtn);
  card.appendChild(actions);

  uploadBtn.addEventListener("click", () => runUpload(fill, statusLine));
  activateBtn.addEventListener("click", () => runActivate(statusLine));
  cancelBtn.addEventListener("click", () => resetUpdate(fill, statusLine));

  el.appendChild(card);
}

async function runUpload(fill, statusLine) {
  if (!updateState.file) {
    statusLine.textContent = t("updates_no_file");
    return;
  }
  try {
    const bytes = new Uint8Array(await updateState.file.arrayBuffer());
    const hash = crc32(bytes);
    updateState.length = bytes.length;

    const begin = await postJson("/updates/begin", {
      role: updateRoles[updateState.role] || 2,
      version: updateState.version,
      length: bytes.length,
      hash: hash,
    });
    statusLine.textContent = JSON.stringify(begin);

    /* Send the image in bounded chunks so progress is visible. */
    const CHUNK = 32768;
    for (let off = 0; off < bytes.length; off += CHUNK) {
      const slice = bytes.subarray(off, Math.min(off + CHUNK, bytes.length));
      await postRaw("/updates/chunk", slice);
      updateState.received = Math.min(off + CHUNK, bytes.length);
      fill.style.width = Math.round(updateState.received / bytes.length * 100) + "%";
      statusLine.textContent = t("updates_progress") + ": "
        + updateState.received + "/" + bytes.length + " B";
    }
    statusLine.textContent = t("updates_staged");
  } catch (e) {
    statusLine.textContent = t("status_unreachable") + ": " + e.message;
  }
}

async function runActivate(statusLine) {
  try {
    const r = await postJson("/updates/activate", {});
    statusLine.textContent = JSON.stringify(r);
  } catch (e) {
    statusLine.textContent = t("status_unreachable") + ": " + e.message;
  }
}

function resetUpdate(fill, statusLine) {
  updateState = { role: updateState.role, file: null, version: 1, received: 0, length: 0 };
  fill.style.width = "0%";
  statusLine.textContent = "";
}

/* POST raw bytes (non-JSON body). */
async function postRaw(path, bytes) {
  const r = await fetch(API + path, {
    method: "POST",
    headers: { "Content-Type": "application/octet-stream" },
    body: bytes,
  });
  if (!r.ok) {
    throw new Error("HTTP " + r.status + " " + (r.statusText || ""));
  }
  return r.json();
}

/* CRC-32 (IEEE 802.3, reflected, poly 0xEDB88320) matching shared/comm/hash.c. */
function crc32(bytes) {
  let crc = 0xFFFFFFFF;
  for (let i = 0; i < bytes.length; i++) {
    crc ^= bytes[i];
    for (let k = 0; k < 8; k++) {
      crc = (crc >>> 1) ^ (0xEDB88320 & -(crc & 1));
    }
  }
  return (crc ^ 0xFFFFFFFF) >>> 0;
}

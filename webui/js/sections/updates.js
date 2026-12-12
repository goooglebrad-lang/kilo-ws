/* The current HTTP API exposes a WC-CCU host recovery model, not a bootloader. */

const updateRoles = {
  wc: 2, /* WC_CCU */
  pc: 0,
  vc: 1,
  psu: 3,
};

/* Fixed backend contracts, not negotiated capabilities: wc_api.h and http.h. */
const updateStageLimit = 256;
const updateChunkLimit = 4096;
const updateFormat = (key, values) => t(key).replace(/\{(\w+)\}/g,
  (_, name) => String(values[name] ?? ""));
let updateView = null;
let updateState = {
  role: "wc",
  file: null,
  version: 1,
  received: 0,
  length: 0,
  phase: "idle",
  reviewed: false,
  activationReviewed: false,
  message: "",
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
  const notice = document.createElement("p");
  notice.textContent = t("updates_notice");
  card.appendChild(notice);
  const roleRow = document.createElement("label");
  roleRow.className = "field";
  const roleLabel = document.createElement("span");
  roleLabel.textContent = t("updates_role");
  const roleSel = document.createElement("select");
  for (const key of ["wc", "pc", "vc", "psu"]) {
    const opt = document.createElement("option");
    opt.value = key;
    opt.textContent = t("updates_role_" + key);
    opt.disabled = key !== "wc";
    roleSel.appendChild(opt);
  }
  roleSel.value = updateState.role;
  roleSel.addEventListener("change", () => {
    if (updateState.phase !== "idle") return;
    updateState.role = roleSel.value;
    updateState.reviewed = false;
    syncUpdateView();
  });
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
  verInput.max = "4294967295";
  verInput.step = "1";
  verInput.value = String(updateState.version);
  verInput.addEventListener("change", () => {
    if (updateState.phase !== "idle") return;
    updateState.version = Number(verInput.value);
    updateState.reviewed = false;
    syncUpdateView();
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
    if (updateState.phase !== "idle") return;
    updateState.file = fileInput.files && fileInput.files[0] ? fileInput.files[0] : null;
    updateState.reviewed = false;
    syncUpdateView();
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
  statusLine.setAttribute("role", "status");
  card.appendChild(statusLine);

  const summary = document.createElement("p");
  card.appendChild(summary);
  const reviewRow = document.createElement("label");
  const review = document.createElement("input");
  review.type = "checkbox";
  review.addEventListener("change", () => {
    updateState.reviewed = review.checked;
    syncUpdateView();
  });
  reviewRow.appendChild(review);
  const reviewText = document.createElement("span");
  reviewText.textContent = t("updates_review_ack");
  reviewRow.appendChild(reviewText);
  card.appendChild(reviewRow);
  const activationRow = document.createElement("label");
  const activationReview = document.createElement("input");
  activationReview.type = "checkbox";
  activationReview.addEventListener("change", () => {
    updateState.activationReviewed = activationReview.checked;
    syncUpdateView();
  });
  activationRow.appendChild(activationReview);
  const activationText = document.createElement("span");
  activationText.textContent = t("updates_activation_ack");
  activationRow.appendChild(activationText);
  card.appendChild(activationRow);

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
  cancelBtn.disabled = true;
  const cancellation = document.createElement("p");
  cancellation.textContent = t("updates_cancellation");
  card.appendChild(cancellation);
  actions.appendChild(uploadBtn);
  actions.appendChild(activateBtn);
  actions.appendChild(cancelBtn);
  card.appendChild(actions);

  uploadBtn.addEventListener("click", () => runUpload());
  activateBtn.addEventListener("click", () => runActivate());

  el.appendChild(card);
  updateView = { roleSel, verInput, fileInput, fill, statusLine, summary,
    review, activationReview, uploadBtn, activateBtn };
  syncUpdateView();
}

function updateInputError() {
  if (!Object.hasOwn(updateRoles, updateState.role)) return t("updates_error_role_unknown");
  if (updateState.role !== "wc") return t("updates_error_target_unsupported");
  if (!Number.isInteger(updateState.version) || updateState.version < 1 || updateState.version > 0xFFFFFFFF)
    return t("updates_error_version");
  if (!updateState.file) return t("updates_no_file");
  if (!Number.isInteger(updateState.file.size) || updateState.file.size < 1 || updateState.file.size > updateStageLimit)
    return t("updates_error_image_size");
  return "";
}

function syncUpdateView() {
  if (!updateView) return;
  const v = updateView, s = updateState, locked = s.phase !== "idle";
  v.roleSel.disabled = v.verInput.disabled = v.fileInput.disabled = locked;
  v.review.disabled = locked;
  v.review.checked = s.reviewed;
  v.activationReview.disabled = s.phase !== "staged";
  v.activationReview.checked = s.activationReviewed;
  v.uploadBtn.disabled = locked || !s.reviewed || !!updateInputError();
  v.activateBtn.disabled = s.phase !== "staged" || !s.activationReviewed;
  v.fill.style.width = (s.length ? Math.round(s.received / s.length * 100) : 0) + "%";
  v.statusLine.textContent = s.message;
  v.summary.textContent = updateFormat("updates_summary", {
    role: s.role, code: updateRoles[s.role],
    file: s.file ? s.file.name + "; bytes: " + s.file.size : t("updates_none"),
    version: s.version, hash: s.hash === undefined ? "" : "; CRC-32: " + s.hash,
    phase: s.phase, error: s.phase === "idle" ? updateInputError() : "",
  });
}

async function runUpload() {
  if (updateState.phase !== "idle") return;
  const error = updateInputError();
  if (error || !updateState.reviewed) {
    updateState.message = error || t("updates_review_required");
    syncUpdateView();
    return;
  }
  updateState.phase = "reading";
  updateState.received = 0;
  updateState.length = updateState.file.size;
  updateState.message = t("updates_reading");
  syncUpdateView();
  let dispatched = false;
  try {
    const bytes = new Uint8Array(await updateState.file.arrayBuffer());
    if (bytes.length !== updateState.length) throw new Error(t("updates_image_changed"));
    const hash = crc32(bytes);
    updateState.hash = hash;
    updateState.phase = "uploading";
    syncUpdateView();

    dispatched = true;
    const begin = await postJson("/updates/begin", {
      role: updateRoles[updateState.role],
      version: updateState.version,
      length: bytes.length,
      hash: hash,
    });
    if (!begin || begin.status !== "staging") throw new Error(t("updates_begin_unexpected"));

    const CHUNK = Math.min(updateChunkLimit, updateStageLimit);
    for (let off = 0; off < bytes.length; off += CHUNK) {
      const slice = bytes.subarray(off, Math.min(off + CHUNK, bytes.length));
      const ack = await postRaw("/updates/chunk", slice);
      const expected = off + slice.length;
      if (!ack || ack.received !== expected) throw new Error(t("updates_received_unexpected"));
      updateState.received = expected;
      updateState.message = t("updates_progress") + ": "
        + updateState.received + "/" + bytes.length + " B";
      syncUpdateView();
    }
    updateState.phase = "staged";
    updateState.message = t("updates_staging_acknowledged");
  } catch (e) {
    updateState.phase = dispatched ? "uncertain" : "idle";
    updateState.reviewed = false;
    updateState.message = e.message + (dispatched
      ? " " + t("updates_dispatch_changed") : " " + t("updates_not_sent"));
  }
  syncUpdateView();
}

async function runActivate() {
  if (updateState.phase !== "staged" || !updateState.activationReviewed) return;
  updateState.phase = "activating";
  updateState.activationReviewed = false;
  updateState.message = t("updates_activation_requested");
  syncUpdateView();
  try {
    const r = await postJson("/updates/activate", {});
    if (!r || r.status !== "active") throw new Error(t("updates_activation_unexpected"));
    updateState.phase = "acknowledged";
    updateState.message = t("updates_activation_acknowledged");
  } catch (e) {
    updateState.phase = "uncertain";
    updateState.message = e.message + " " + t("updates_activation_unknown");
  }
  syncUpdateView();
}

/* POST raw bytes (non-JSON body). */
async function postRaw(path, bytes) {
  if (!bytes.length || bytes.length > updateChunkLimit) throw new Error(t("updates_chunk_invalid"));
  const r = await fetch(API + path, {
    method: "POST",
    headers: { "Content-Type": "application/octet-stream" },
    body: bytes,
  });
  return apiResult(r);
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

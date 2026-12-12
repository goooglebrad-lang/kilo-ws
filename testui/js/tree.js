/* Device tree (left panel): renders WC -> PCs -> lines -> VCs. */

const expanded = new Set(["wc"]);

function nodeKey(desc) {
  if (desc.kind === "wc") return "wc";
  if (desc.kind === "pc") return "pc:" + desc.pc;
  if (desc.kind === "line") return "line:" + desc.pc + ":" + desc.line;
  return "vc:" + desc.pc + ":" + desc.line + ":" + desc.vc;
}

function sameDesc(a, b) {
  return !!a && !!b && nodeKey(a) === nodeKey(b);
}

function select(desc) {
  store.selection = desc;
  renderProperties();
}

function buildRow(desc, title, meta, hasChildren, actions) {
  const li = document.createElement("li");
  const row = document.createElement("div");
  row.className = "row";

  const twist = document.createElement("button");
  twist.type = "button";
  twist.className = "twist";
  if (hasChildren) {
    const key = nodeKey(desc);
    const isExpanded = expanded.has(key);
    twist.textContent = isExpanded ? "\u25be" : "\u25b8";
    twist.setAttribute("aria-expanded", String(isExpanded));
    li.classList.toggle("collapsed", !isExpanded);
    twist.addEventListener("click", () => {
      const now = !expanded.has(key);
      if (now) {
        expanded.add(key);
      } else {
        expanded.delete(key);
      }
      li.classList.toggle("collapsed", !now);
      twist.textContent = now ? "\u25be" : "\u25b8";
      twist.setAttribute("aria-expanded", String(now));
    });
  } else {
    twist.classList.add("leaf");
    twist.disabled = true;
    twist.setAttribute("aria-hidden", "true");
  }

  const label = document.createElement("button");
  label.type = "button";
  label.className = "node-label";
  for (const k of Object.keys(desc)) {
    label.setAttribute("data-" + k, String(desc[k]));
  }
  const titleSpan = document.createElement("span");
  titleSpan.className = "title";
  titleSpan.textContent = title;
  label.appendChild(titleSpan);
  if (meta) {
    const metaSpan = document.createElement("span");
    metaSpan.className = "meta";
    metaSpan.textContent = meta;
    label.appendChild(metaSpan);
  }
  if (sameDesc(desc, store.selection)) {
    label.classList.add("selected");
  }
  label.addEventListener("click", () => select(desc));

  row.appendChild(twist);
  row.appendChild(label);
  if (actions) {
    for (const a of actions) {
      row.appendChild(a);
    }
  }
  li.appendChild(row);
  return li;
}

function actionButton(text, onClick) {
  const b = document.createElement("button");
  b.type = "button";
  b.className = "mini";
  b.textContent = text;
  b.addEventListener("click", onClick);
  return b;
}

async function addVc(pcId, lineId) {
  try {
    await postJson("/topology/vc/add", { pc: pcId, line: lineId });
    refresh();
  } catch (e) {
    setStatus("add VC failed: " + e.message);
    report(e);
  }
}

async function removeVc(pcId, lineId, vcId) {
  try {
    await postJson("/topology/vc/remove", { pc: pcId, line: lineId, vc: vcId });
    refresh();
  } catch (e) {
    setStatus("remove VC failed: " + e.message);
    report(e);
  }
}

function renderTree(topology) {
  const tree = document.getElementById("tree");
  const old = tree.querySelector("ul.tree");
  if (old) {
    old.remove();
  }

  const ul = document.createElement("ul");
  ul.className = "tree";

  const wc = buildRow({ kind: "wc" }, "WC " + topology.wc.serial,
    "irrigation controller", true, null);
  ul.appendChild(wc);
  const wcUl = document.createElement("ul");
  wc.appendChild(wcUl);

  for (const pc of topology.pcs) {
    const pcLi = buildRow({ kind: "pc", pc: pc.id }, "PC " + pc.serial,
      "pump controller \u00b7 addr " + pc.address, true, null);
    wcUl.appendChild(pcLi);
    const pcUl = document.createElement("ul");
    pcLi.appendChild(pcUl);

    for (const line of pc.lines) {
      const count = line.vcs.length;
      const addBtn = actionButton("+VC", () => addVc(pc.id, line.id));
      const removeBtn = actionButton("\u2212VC",
        () => removeVc(pc.id, line.id, line.vcs[count - 1].id));
      removeBtn.disabled = count === 0;
      addBtn.disabled = count >= 30;

      const lineLi = buildRow(
        { kind: "line", pc: pc.id, line: line.id },
        "Line " + line.id,
        count + " VC" + (count === 1 ? "" : "s"),
        true, [addBtn, removeBtn]);
      pcUl.appendChild(lineLi);
      const lineUl = document.createElement("ul");
      lineLi.appendChild(lineUl);

      for (const vc of line.vcs) {
        const vcLi = buildRow(
          { kind: "vc", pc: pc.id, line: line.id, vc: vc.id },
          "VC " + vc.serial, "valve controller \u00b7 addr " + vc.address,
          false, null);
        lineUl.appendChild(vcLi);
      }
    }
  }

  tree.appendChild(ul);
  syncFixtureControls();
}

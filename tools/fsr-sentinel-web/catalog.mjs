import {
  atlasFirmwareValues,
  editableConfig,
  FAMILY_PARAM_LABELS,
  FRONTENDS,
} from "./catalog-core.mjs";

const PAGE_SIZE = 50;
const FINAL_RUN = "../../fsr-recordings/2026-08-07-scan-215949/analysis/clean-slate/runs/2026-08-08-0751-development";
const DEFAULT_SOURCES = [
  { label: "Atlas v3 broad", url: `${FINAL_RUN}/broad-full-development.csv` },
  { label: "Atlas v3 local", url: `${FINAL_RUN}/local-full-development.csv` },
];

const worker = new Worker(new URL("./catalog-worker.mjs", import.meta.url), { type: "module" });
const elements = {
  load: document.getElementById("catalog-load"),
  files: document.getElementById("catalog-files"),
  status: document.getElementById("catalog-status"),
  summary: document.getElementById("catalog-summary"),
  filters: document.getElementById("catalog-filters"),
  id: document.getElementById("catalog-id"),
  family: document.getElementById("catalog-family"),
  frontend: document.getElementById("catalog-frontend"),
  sort: document.getElementById("catalog-sort"),
  fullGate: document.getElementById("catalog-full-gate"),
  body: document.getElementById("catalog-body"),
  page: document.getElementById("catalog-page"),
  previous: document.getElementById("catalog-previous"),
  next: document.getElementById("catalog-next"),
  editor: document.getElementById("catalog-editor"),
  editorTitle: document.getElementById("catalog-editor-title"),
  editorFields: document.getElementById("catalog-editor-fields"),
  editorNote: document.getElementById("catalog-editor-note"),
  reset: document.getElementById("catalog-reset"),
  apply: document.getElementById("catalog-apply"),
  copy: document.getElementById("catalog-copy"),
  download: document.getElementById("catalog-download"),
};

let loaded = false;
let page = 0;
let total = 0;
let selected = null;
let edited = null;

function status(text, error = false) {
  elements.status.textContent = text;
  elements.status.classList.toggle("error-text", error);
}

function filters() {
  return {
    id: elements.id.value.trim(),
    family: elements.family.value,
    frontend: elements.frontend.value,
    onlyFullGate: elements.fullGate.checked,
  };
}

function query(resetPage = false) {
  if (!loaded) return;
  if (resetPage) page = 0;
  worker.postMessage({
    type: "query",
    filters: filters(),
    page,
    pageSize: PAGE_SIZE,
    sort: elements.sort.value,
  });
}

function option(value, label = value) {
  const item = document.createElement("option");
  item.value = value;
  item.textContent = label.replaceAll("_", " ");
  return item;
}

function populateFilters(familyCounts, frontends) {
  elements.family.replaceChildren(option("", "All families"));
  for (const [family, count] of Object.entries(familyCounts).sort()) {
    elements.family.append(option(family, `${family.replaceAll("_", " ")} (${count.toLocaleString()})`));
  }
  elements.frontend.replaceChildren(option("", "All frontends"));
  for (const frontend of frontends) elements.frontend.append(option(frontend));
}

function metricCell(value) {
  const cell = document.createElement("td");
  cell.textContent = String(value);
  return cell;
}

function renderRows(rows) {
  elements.body.replaceChildren();
  for (const candidate of rows) {
    const row = document.createElement("tr");
    const selectCell = document.createElement("td");
    const select = document.createElement("button");
    select.type = "button";
    select.className = "candidate-button";
    select.textContent = `#${candidate.id}`;
    select.addEventListener("click", () => selectCandidate(candidate));
    selectCell.append(select);
    const family = document.createElement("td");
    family.textContent = candidate.family.replaceAll("_", " ");
    const frontend = document.createElement("td");
    frontend.textContent = candidate.frontend.replaceAll("_", " ");
    row.append(
      selectCell,
      family,
      frontend,
      metricCell(candidate.metrics.touchCoverage),
      metricCell(candidate.metrics.releaseCoverage),
      metricCell(candidate.metrics.contactRecall),
      metricCell(candidate.metrics.releaseRecall),
      metricCell(candidate.metrics.precision),
    );
    elements.body.append(row);
  }
}

function renderPage(rows) {
  renderRows(rows);
  const pages = Math.max(1, Math.ceil(total / PAGE_SIZE));
  elements.page.textContent = `${total.toLocaleString()} matches - page ${page + 1} of ${pages}`;
  elements.previous.disabled = page === 0;
  elements.next.disabled = page + 1 >= pages;
}

function numericField(name, label, value, onChange, options = {}) {
  const wrapper = document.createElement("label");
  wrapper.className = "editor-field";
  const title = document.createElement("span");
  title.textContent = label;
  const key = document.createElement("span");
  key.className = "key";
  key.textContent = name;
  const input = document.createElement("input");
  input.type = "number";
  input.id = `catalog-editor-${name}`;
  input.name = name;
  input.step = "1";
  if (options.min !== undefined) input.min = String(options.min);
  if (options.max !== undefined) input.max = String(options.max);
  input.value = String(value);
  input.addEventListener("input", () => onChange(Number(input.value)));
  wrapper.append(title, key, input);
  return wrapper;
}

function selectField(name, label, value, values, onChange) {
  const wrapper = document.createElement("label");
  wrapper.className = "editor-field";
  const title = document.createElement("span");
  title.textContent = label;
  const key = document.createElement("span");
  key.className = "key";
  key.textContent = name;
  const select = document.createElement("select");
  select.id = `catalog-editor-${name}`;
  select.name = name;
  for (const item of values) select.append(option(item));
  select.value = value;
  select.addEventListener("change", () => onChange(select.value));
  wrapper.append(title, key, select);
  return wrapper;
}

function renderEditor() {
  if (!selected || !edited) return;
  elements.editor.hidden = false;
  elements.editorTitle.textContent = `Candidate #${selected.id}`;
  elements.editorFields.replaceChildren();
  const families = Object.keys(FAMILY_PARAM_LABELS);
  elements.editorFields.append(
    selectField("family", "Detector family", edited.family, families, (value) => {
      edited.family = value;
      renderEditor();
    }),
    selectField("frontend", "Signal front end", edited.frontend, FRONTENDS, (value) => {
      edited.frontend = value;
    }),
    numericField("frontend_param", "Front-end parameter", edited.frontendParam, (value) => {
      edited.frontendParam = value;
    }, { min: 1 }),
    numericField("cadence_ms", "Detector cadence (ms)", edited.cadenceMs, (value) => {
      edited.cadenceMs = value;
    }, { min: 1, max: 20 }),
    numericField("gap_ms", "Gap reset (ms)", edited.gapMs, (value) => {
      edited.gapMs = value;
    }, { min: 20 }),
    numericField("motion_mode", "Motion mode", edited.motionMode, (value) => {
      edited.motionMode = value;
    }, { min: 0, max: 3 }),
    numericField("motion_window_ms", "Motion evidence window (ms)", edited.motionWindowMs, (value) => {
      edited.motionWindowMs = value;
    }, { min: 0 }),
    numericField("motion_force_floor", "Minimum force with motion", edited.motionForceFloor, (value) => {
      edited.motionForceFloor = value;
    }, { min: 0 }),
    numericField("motion_threshold", "Motion threshold", edited.motionThreshold, (value) => {
      edited.motionThreshold = value;
    }, { min: 0 }),
  );
  const labels = FAMILY_PARAM_LABELS[edited.family] ?? [];
  edited.p.forEach((value, index) => {
    const used = index < labels.length;
    const field = numericField(`p${index}`, labels[index] ?? `Unused parameter ${index}`, value, (next) => {
      edited.p[index] = next;
    });
    field.classList.toggle("unused", !used);
    elements.editorFields.append(field);
  });
  elements.editorNote.textContent = selected.metrics.nonDegenerate
    ? "This source row passed the frozen full gate. Edits are unvalidated until replayed."
    : "This source row did not pass the frozen full gate. Editing does not make it validated.";
  elements.apply.disabled = edited.family !== "bidirectional_excursion_latch";
  elements.apply.title = elements.apply.disabled
    ? "Only bidirectional excursion latch configs map exactly to Atlas Phase v1"
    : "Validate and apply all 17 fields to the connected keyboard";
}

function selectCandidate(candidate) {
  selected = structuredClone(candidate);
  edited = editableConfig(selected);
  renderEditor();
  elements.editor.scrollIntoView({ behavior: "smooth", block: "start" });
}

function editedJson() {
  return `${JSON.stringify({
    schema: "fsr-atlas-editable-config-v1",
    sourceMetrics: selected?.metrics,
    config: edited,
  }, null, 2)}\n`;
}

function beginLoad(message) {
  loaded = false;
  page = 0;
  total = 0;
  selected = null;
  edited = null;
  elements.filters.disabled = true;
  elements.id.value = "";
  elements.fullGate.checked = false;
  elements.body.replaceChildren();
  elements.summary.textContent = "";
  elements.page.textContent = "Loading catalogue...";
  elements.previous.disabled = true;
  elements.next.disabled = true;
  elements.editor.hidden = true;
  status(message);
}

function loadDefault() {
  beginLoad("Loading all 344,076 final Atlas v3 configurations...");
  const sources = DEFAULT_SOURCES.map((source) => ({
    ...source,
    url: new URL(source.url, import.meta.url).href,
  }));
  worker.postMessage({
    type: "load",
    sources,
    meta: { distinctOutputs: 308881, frozenFinalRun: true },
  });
}

function loadFiles() {
  const files = [...elements.files.files];
  if (!files.length) return;
  beginLoad(`Loading ${files.length} selected CSV file${files.length === 1 ? "" : "s"}...`);
  worker.postMessage({
    type: "load",
    sources: files.map((file) => ({ label: file.name, file })),
    meta: { frozenFinalRun: false },
  });
}

worker.addEventListener("message", (event) => {
  const message = event.data;
  if (message.type === "progress") {
    status(`Loaded ${message.count.toLocaleString()} rows from ${message.label}...`);
  } else if (message.type === "sourceLoaded") {
    status(`${message.label}: ${message.count.toLocaleString()} rows loaded.`);
  } else if (message.type === "loaded") {
    loaded = true;
    elements.filters.disabled = false;
    populateFilters(message.familyCounts, message.frontends);
    const outputSummary = message.distinctOutputs === undefined
      ? "imported run"
      : `${message.distinctOutputs.toLocaleString()} distinct outputs in the frozen final run`;
    elements.summary.textContent = `${message.count.toLocaleString()} selectable configurations - ${Object.keys(message.familyCounts).length} families - ${outputSummary}`;
    status("Catalogue ready. Every row is selectable and every config field is editable.");
    query(true);
  } else if (message.type === "results") {
    total = message.total;
    page = message.page;
    renderPage(message.rows);
  } else if (message.type === "error") {
    loaded = false;
    elements.filters.disabled = true;
    status(`${message.message}. Serve the repository root or choose CSV files manually.`, true);
  }
});

let filterTimer = 0;
elements.filters.addEventListener("input", () => {
  clearTimeout(filterTimer);
  filterTimer = setTimeout(() => query(true), 120);
});
elements.load.addEventListener("click", loadDefault);
elements.files.addEventListener("change", loadFiles);
elements.previous.addEventListener("click", () => {
  page = Math.max(0, page - 1);
  query();
});
elements.next.addEventListener("click", () => {
  const lastPage = Math.max(0, Math.ceil(total / PAGE_SIZE) - 1);
  page = Math.min(lastPage, page + 1);
  query();
});
elements.reset.addEventListener("click", () => {
  if (!selected) return;
  edited = editableConfig(selected);
  renderEditor();
});
elements.apply.addEventListener("click", async () => {
  try {
    const values = atlasFirmwareValues(edited);
    const apply = window.fsrSentinel?.applyAtlasConfig;
    if (!apply) throw new Error("Live firmware controls are unavailable");
    status(`Applying edited candidate #${selected.id} to Atlas Phase v1...`);
    await apply(values);
    status(`Applied all 17 fields from candidate #${selected.id}. Selection is RAM-only.`);
  } catch (error) {
    status(error.message, true);
  }
});
elements.copy.addEventListener("click", async () => {
  await navigator.clipboard.writeText(editedJson());
  status(`Copied edited candidate #${selected.id} as JSON.`);
});
elements.download.addEventListener("click", () => {
  const url = URL.createObjectURL(new Blob([editedJson()], { type: "application/json" }));
  const link = document.createElement("a");
  link.href = url;
  link.download = `fsr-candidate-${selected.id}-edited.json`;
  link.click();
  URL.revokeObjectURL(url);
});

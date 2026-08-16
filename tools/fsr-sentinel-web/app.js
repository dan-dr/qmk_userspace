import {
  ALGORITHM_HELP,
  PARAM_TITLES,
  enumOptionsFor,
  frontendParamHelpFor,
  paramHelpFor,
} from "./param-help.mjs";
import { feelAxesFor, feelNudgeKeys, planFeelNudge, symptomsForParam } from "./feel.mjs";

const FSR_PREFIX = 0x91;
const CMD = {
  GET_INFO: 0x01,
  GET_PARAM: 0x02,
  SET_PARAM: 0x03,
  GET_ALL: 0x04,
  RESET_DEFAULTS: 0x05,
  GET_ALGORITHM: 0x06,
  SET_ALGORITHM: 0x07,
  GET_DEBUG: 0x09,
  SET_DEBUG: 0x0A,
  DEBUG_SAMPLE: 0x10,
};
const REPORT_SIZE = 32;
const FILTERS = [{ vendorId: 0xa8f8, usagePage: 0xff60, usage: 0x61 }];
const STATE_NAMES = ["idle", "touched", "recovery"];
const CONSOLE_LIMIT = 400;

const els = {
  connect: document.getElementById("connect"),
  refresh: document.getElementById("refresh"),
  reset: document.getElementById("reset"),
  algorithm: document.getElementById("algorithm"),
  algorithmHelp: document.getElementById("algorithm-help"),
  status: document.getElementById("status"),
  meta: document.getElementById("meta"),
  metaVersion: document.getElementById("meta-version"),
  metaCount: document.getElementById("meta-count"),
  metaDevice: document.getElementById("meta-device"),
  installedCount: document.getElementById("installed-count"),
  feel: document.getElementById("feel"),
  feelAxes: document.getElementById("feel-axes"),
  paramsHeading: document.getElementById("params-heading"),
  params: document.getElementById("params"),
  debug: document.getElementById("debug"),
  debugDrawerToggle: document.getElementById("debug-drawer-toggle"),
  debugClose: document.getElementById("debug-close"),
  debugEnable: document.getElementById("debug-enable"),
  debugHelp: document.getElementById("debug-help"),
  debugHud: document.getElementById("debug-hud"),
  hudReading: document.getElementById("hud-reading"),
  hudTouch: document.getElementById("hud-touch"),
  hudState: document.getElementById("hud-state"),
  hudMotion: document.getElementById("hud-motion"),
  debugPause: document.getElementById("debug-pause"),
  debugClear: document.getElementById("debug-clear"),
  debugRate: document.getElementById("debug-rate"),
  consoleLog: document.getElementById("console-log"),
};

/** @type {HIDDevice | null} */
let device = null;
/** @type {Map<number, {id: number, key: string, paramCount: number}>} */
let algorithms = new Map();
/** @type {Map<number, object>} */
let schema = new Map();
let activeAlgorithm = 1;
let inflight = Promise.resolve();
let debugEnabled = false;
let debugPaused = false;
let debugSupported = false;
let sampleCount = 0;
let sampleWindowStart = 0;
const consoleLines = [];

function setStatus(text) {
  if (els.status) els.status.textContent = text;
}

function setConnected(connected) {
  if (els.refresh) els.refresh.disabled = !connected;
  if (els.reset) els.reset.disabled = !connected;
  if (els.algorithm) els.algorithm.disabled = !connected;
  if (els.connect) els.connect.textContent = connected ? "Disconnect" : "Connect";
  if (els.debugEnable) els.debugEnable.disabled = !connected;
  if (els.debugPause) els.debugPause.disabled = !connected;
  if (els.debugClear) els.debugClear.disabled = !connected;
  if (!connected) {
    document.body.classList.remove("feel-open");
    setDebugOpen(false);
    if (els.feel) els.feel.hidden = true;
    if (els.paramsHeading) els.paramsHeading.hidden = true;
    if (els.debugHud) els.debugHud.hidden = true;
    debugEnabled = false;
    debugSupported = false;
    if (els.debugEnable) els.debugEnable.checked = false;
  }
}

function setFeelOpen(open) {
  document.body.classList.toggle("feel-open", open);
  if (els.feel) els.feel.hidden = !open;
}

function setDebugOpen(open) {
  document.body.classList.toggle("debug-open", open);
  if (els.debug) els.debug.hidden = !open;
  if (els.debugDrawerToggle) {
    els.debugDrawerToggle.setAttribute("aria-expanded", open ? "true" : "false");
  }
}

function readU32(bytes, offset) {
  return (
    bytes[offset] +
    bytes[offset + 1] * 256 +
    bytes[offset + 2] * 65536 +
    bytes[offset + 3] * 16777216
  ) >>> 0;
}

function readI16(bytes, offset) {
  return (bytes[offset] | (bytes[offset + 1] << 8)) << 16 >> 16;
}

function writeI16(bytes, offset, value) {
  bytes[offset] = value & 0xff;
  bytes[offset + 1] = (value >> 8) & 0xff;
}

function onHidReport(event) {
  const bytes = new Uint8Array(event.data.buffer);
  if (bytes[0] !== FSR_PREFIX || bytes[1] !== CMD.DEBUG_SAMPLE) return;
  ingestSample(bytes);
}

function ingestSample(bytes) {
  const sample = {
    scan: readU32(bytes, 2),
    tMs: readU32(bytes, 6),
    reading: readI16(bytes, 10),
    filtered: readI16(bytes, 12),
    mx: readI16(bytes, 14),
    my: readI16(bytes, 16),
    witness: readI16(bytes, 18),
    touch: bytes[20] === 1,
    state: STATE_NAMES[bytes[21]] ?? String(bytes[21]),
    alg: bytes[22],
    gen: bytes[23] | (bytes[24] << 8),
  };
  if (els.debugHud) {
    els.debugHud.hidden = false;
    els.debugHud.classList.toggle("touched", sample.touch);
  }
  if (els.hudReading) els.hudReading.textContent = `r ${sample.reading}`;
  if (els.hudTouch) els.hudTouch.textContent = sample.touch ? "touch on" : "touch off";
  if (els.hudState) els.hudState.textContent = sample.state;
  if (els.hudMotion) els.hudMotion.textContent = `m ${sample.mx}, ${sample.my}`;
  const now = performance.now();
  if (sampleWindowStart === 0) sampleWindowStart = now;
  sampleCount += 1;
  if (now - sampleWindowStart >= 1000) {
    if (els.debugRate) els.debugRate.textContent = `${sampleCount} Hz`;
    sampleCount = 0;
    sampleWindowStart = now;
  }
  if (debugPaused) return;
  const line = [
    String(sample.tMs).padStart(8),
    `r:${sample.reading}`,
    sample.touch ? "T" : ".",
    sample.state.padEnd(8),
    `m:${sample.mx},${sample.my}`,
    `alg:${sample.alg}`,
  ].join("  ");
  consoleLines.push(line);
  if (consoleLines.length > CONSOLE_LIMIT) consoleLines.splice(0, consoleLines.length - CONSOLE_LIMIT);
  renderConsole();
}

function renderConsole() {
  if (!els.consoleLog) return;
  const atBottom =
    els.consoleLog.scrollHeight - els.consoleLog.scrollTop - els.consoleLog.clientHeight < 24;
  els.consoleLog.textContent = consoleLines.length
    ? consoleLines.join("\n")
    : "No samples yet.";
  if (atBottom) els.consoleLog.scrollTop = els.consoleLog.scrollHeight;
}

function applyDebugState(enabled, { compact, intervalMs } = {}) {
  debugEnabled = Boolean(enabled);
  debugSupported = true;
  els.debugEnable.checked = debugEnabled;
  els.debugEnable.disabled = false;
  const extras = [];
  if (compact) extras.push("compact USB CSV");
  if (intervalMs) extras.push(`HID ${intervalMs} ms`);
  if (els.debugHelp) {
    els.debugHelp.textContent = extras.length
      ? `Same flag as DB_TOGG. ${extras.join(" · ")}. USB serial capture is unchanged.`
      : "Toggles the same flag as DB_TOGG. Samples stream here over Raw HID.";
  }
  if (debugEnabled) setDebugOpen(true);
}

async function refreshDebug() {
  try {
    const reply = await sendCommand(CMD.GET_DEBUG, [], 400);
    applyDebugState(reply[2] === 1, {
      compact: reply[3] === 1,
      intervalMs: readI16(reply, 4),
    });
  } catch {
    debugSupported = false;
    els.debugEnable.disabled = true;
    if (els.debugHelp) {
      els.debugHelp.textContent =
        "Connected firmware has no debug HID yet. Flash this checkout to toggle debug and stream the console here.";
    }
  }
}

async function toggleDebug() {
  if (!debugSupported) {
    els.debugEnable.checked = false;
    return;
  }
  const wanted = els.debugEnable.checked;
  try {
    const reply = await sendCommand(CMD.SET_DEBUG, [wanted ? 1 : 0]);
    applyDebugState(reply[2] === 1, {
      compact: reply[3] === 1,
      intervalMs: readI16(reply, 4),
    });
    setStatus(debugEnabled ? "FSR debug on. Streaming samples to the console." : "FSR debug off.");
  } catch (error) {
    els.debugEnable.checked = debugEnabled;
    setStatus(error.message);
  }
}

function readCString(bytes, offset) {
  let end = offset;
  while (end < bytes.length && bytes[end] !== 0) end += 1;
  return new TextDecoder().decode(bytes.subarray(offset, end));
}

function queue(task) {
  inflight = inflight.then(task, task);
  return inflight;
}

function sendCommand(command, payload = [], timeoutMs = 1500) {
  return queue(async () => {
    if (!device?.opened) throw new Error("Not connected");
    const request = new Uint8Array(REPORT_SIZE);
    request[0] = FSR_PREFIX;
    request[1] = command;
    request.set(payload, 2);
    const response = new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        device.removeEventListener("inputreport", onReport);
        reject(new Error("Timed out waiting for HID reply"));
      }, timeoutMs);
      function onReport(event) {
        const bytes = new Uint8Array(event.data.buffer);
        if (bytes[0] !== FSR_PREFIX || bytes[1] !== command) return;
        clearTimeout(timer);
        device.removeEventListener("inputreport", onReport);
        resolve(bytes);
      }
      device.addEventListener("inputreport", onReport);
    });
    await device.sendReport(0, request);
    return response;
  });
}

function parseParam(bytes) {
  return {
    algorithm: bytes[2],
    index: bytes[3],
    ok: bytes[4] === 1,
    min: readI16(bytes, 5),
    max: readI16(bytes, 7),
    defaultValue: readI16(bytes, 9),
    value: readI16(bytes, 11),
    key: readCString(bytes, 13),
  };
}

async function loadAlgorithms(count) {
  algorithms = new Map();
  els.algorithm.replaceChildren();
  for (let index = 0; index < count; index += 1) {
    const bytes = await sendCommand(CMD.GET_ALGORITHM, [index]);
    if (bytes[3] !== 1) throw new Error(`Algorithm ${index} unavailable`);
    const item = {
      id: bytes[4],
      paramCount: bytes[5],
      key: readCString(bytes, 6),
    };
    algorithms.set(item.id, item);
    const option = document.createElement("option");
    option.value = String(item.id);
    option.textContent = item.key.replaceAll("_", " ");
    els.algorithm.append(option);
  }
}

async function loadSchema(algorithm, count) {
  schema = await fetchSchema(algorithm, count);
}

async function fetchSchema(algorithm, count) {
  const result = new Map();
  for (let index = 0; index < count; index += 1) {
    const reply = parseParam(
      await sendCommand(CMD.GET_PARAM, [algorithm, index]),
    );
    if (!reply.ok) throw new Error(`Parameter ${index} unavailable`);
    result.set(index, reply);
  }
  return result;
}

function renderAlgorithmHelp(algorithmKey) {
  if (!els.algorithmHelp) return;
  const text = ALGORITHM_HELP[algorithmKey] ?? "";
  els.algorithmHelp.textContent = text;
  els.algorithmHelp.hidden = !text;
}

function liveParamState() {
  const values = {};
  const bounds = {};
  const rows = {};
  for (const [index, meta] of schema) {
    const input = document.getElementById(`live-param-${meta.key}`);
    values[meta.key] = Number(input?.value ?? meta.value);
    bounds[meta.key] = { min: meta.min, max: meta.max, index };
    rows[meta.key] = { index, input, row: input?.closest(".param") };
  }
  return { values, bounds, rows };
}

function renderFeel(algorithmKey) {
  if (!els.feel || !els.feelAxes) return;
  const axes = feelAxesFor(algorithmKey);
  els.feelAxes.replaceChildren();
  setFeelOpen(axes.length > 0);
  if (els.paramsHeading) els.paramsHeading.hidden = schema.size === 0;
  for (const axis of axes) {
    const card = document.createElement("article");
    card.className = "feel-axis";
    card.title = axis.summary;
    const title = document.createElement("h3");
    title.textContent = axis.title;
    const summary = document.createElement("p");
    summary.className = "summary";
    summary.textContent = axis.summary;
    const keys = document.createElement("p");
    keys.className = "keys";
    keys.textContent = feelNudgeKeys(algorithmKey, axis.id).join(" · ");
    const stepper = document.createElement("div");
    stepper.className = "feel-stepper";
    const less = document.createElement("button");
    less.type = "button";
    less.textContent = `− ${axis.less}`;
    less.addEventListener("click", () => {
      void applyFeel(axis.id, -1);
    });
    const more = document.createElement("button");
    more.type = "button";
    more.textContent = `+ ${axis.more}`;
    more.addEventListener("click", () => {
      void applyFeel(axis.id, 1);
    });
    stepper.append(less, more);
    card.append(title, summary, keys, stepper);
    els.feelAxes.append(card);
  }
}

function liveFrontendValue() {
  const input = document.getElementById("live-param-frontend");
  const raw = Number(input?.value);
  return Number.isFinite(raw) ? raw : 0;
}

function renderParamEffects(row, algorithmKey, paramKey, help) {
  const symptoms = [
    ...new Set([
      ...(symptomsForParam(algorithmKey, paramKey) ?? []),
      ...(help?.symptoms ?? []),
    ]),
  ];
  if (symptoms.length) {
    const tags = document.createElement("p");
    tags.className = "param-symptoms";
    tags.textContent = symptoms.join(" · ");
    row.append(tags);
  }
  const options = enumOptionsFor(paramKey);
  if (options) {
    const input = row.querySelector("select, input");
    const chosen = options.find((item) => item.value === Number(input?.value));
    const blurb = document.createElement("p");
    blurb.className = "param-enum-detail";
    blurb.textContent = chosen?.detail ?? "";
    row.append(blurb);
    row.title = chosen ? `${chosen.label}. ${chosen.detail}` : paramKey;
    return;
  }
  if (help) {
    const effects = document.createElement("p");
    effects.className = "param-effects";
    const raise = document.createElement("span");
    raise.className = "effect raise";
    raise.textContent = `↑ ${help.raise}`;
    const lower = document.createElement("span");
    lower.className = "effect lower";
    lower.textContent = `↓ ${help.lower}`;
    effects.append(raise, lower);
    row.append(effects);
    row.title = `${symptoms.join(" · ")}\n↑ ${help.raise}\n↓ ${help.lower}`;
  }
}

function renderParams(values) {
  const algorithmKey = algorithms.get(activeAlgorithm)?.key;
  renderAlgorithmHelp(algorithmKey);
  renderFeel(algorithmKey);
  els.params.replaceChildren();
  for (const [index, meta] of schema) {
    const row = document.createElement("div");
    row.className = "param";
    const label = document.createElement("label");
    label.htmlFor = `live-param-${meta.key}`;
    const title = document.createElement("span");
    title.textContent = PARAM_TITLES[meta.key] ?? meta.key.replaceAll("_", " ");
    const key = document.createElement("span");
    key.className = "key";
    key.textContent = meta.key;
    label.append(title, key);
    const options = enumOptionsFor(meta.key)?.filter(
      (item) => item.value >= meta.min && item.value <= meta.max,
    );
    const input = options?.length
      ? document.createElement("select")
      : document.createElement("input");
    input.id = `live-param-${meta.key}`;
    input.name = meta.key;
    if (input instanceof HTMLSelectElement && options) {
      for (const option of options) {
        const item = document.createElement("option");
        item.value = String(option.value);
        item.textContent = option.label;
        input.append(item);
      }
    } else {
      input.type = "number";
      input.min = String(meta.min);
      input.max = String(meta.max);
      input.step = "1";
    }
    input.value = String(values[index] ?? meta.value);
    input.addEventListener("change", () => {
      void applyParam(index, Number(input.value), row, input).then(() => {
        if (meta.key === "frontend") renderParams(liveValues());
      });
    });
    const range = document.createElement("span");
    range.className = "range";
    range.textContent = options
      ? "Named choice"
      : `${meta.min}…${meta.max}`;
    const controls = document.createElement("div");
    controls.className = "param-controls";
    controls.append(input, range);
    row.append(label, controls);
    const help = meta.key === "frontend_param"
      ? { ...paramHelpFor(algorithmKey, meta.key), ...frontendParamHelpFor(liveFrontendValue()) }
      : paramHelpFor(algorithmKey, meta.key);
    renderParamEffects(row, algorithmKey, meta.key, help);
    els.params.append(row);
  }
}

function liveValues() {
  return [...schema.values()].map((meta) => {
    const input = document.getElementById(`live-param-${meta.key}`);
    const value = Number(input?.value ?? meta.value);
    return Number.isFinite(value) ? value : meta.value;
  });
}

async function applyParam(index, value, row, input) {
  row?.classList.remove("error", "dirty");
  try {
    const payload = new Uint8Array(4);
    payload[0] = activeAlgorithm;
    payload[1] = index;
    writeI16(payload, 2, value);
    const reply = parseParam(await sendCommand(CMD.SET_PARAM, payload));
    if (!reply.ok) throw new Error(`Rejected ${schema.get(index)?.key}`);
    if (input) input.value = String(reply.value);
    row?.classList.add("dirty");
    setStatus(`Set ${reply.key} = ${reply.value}. Detector reset; EEPROM save in ~0.5s.`);
    return reply;
  } catch (error) {
    row?.classList.add("error");
    setStatus(error.message);
    return null;
  }
}

async function applyFeel(axisId, direction) {
  const algorithmKey = algorithms.get(activeAlgorithm)?.key;
  const { values, bounds, rows } = liveParamState();
  const plan = planFeelNudge({ algorithmKey, axisId, direction, values, bounds });
  if (plan.unavailable) {
    setStatus("This feel control is not available on the selected algorithm.");
    return;
  }
  if (plan.changes.length === 0) {
    setStatus("Already at the limit for this feel.");
    return;
  }
  const applied = [];
  for (const change of plan.changes) {
    const target = rows[change.key];
    if (!target) {
      setStatus(`Missing live control for ${change.key}`);
      return;
    }
    const reply = await applyParam(target.index, change.to, target.row, target.input);
    if (!reply) return;
    applied.push(`${reply.key} ${change.from}→${reply.value}`);
  }
  setStatus(`Feel nudge: ${applied.join(", ")}. Detector reset; EEPROM save in ~0.5s.`);
}

async function refreshAll() {
  const info = await sendCommand(CMD.GET_INFO);
  const version = info[2];
  const algorithmCount = info[3];
  activeAlgorithm = info[4];
  if (algorithms.size !== algorithmCount) await loadAlgorithms(algorithmCount);
  const active = algorithms.get(activeAlgorithm);
  if (!active) throw new Error(`Unknown active algorithm ${activeAlgorithm}`);
  if (schema.size !== active.paramCount || schema.get(0)?.algorithm !== activeAlgorithm) {
    await loadSchema(activeAlgorithm, active.paramCount);
  }
  const values = [...schema.values()].map((meta) => meta.value);
  els.algorithm.value = String(activeAlgorithm);
  els.meta.hidden = false;
  els.metaVersion.textContent = `schema v${version}`;
  els.metaCount.textContent = `${active.paramCount} parameters`;
  els.installedCount.textContent = `${algorithmCount} installed`;
  els.metaDevice.textContent = device
    ? `${device.productName || "keyboard"} (${device.vendorId.toString(16)}:${device.productId.toString(16)})`
    : "";
  renderParams(values);
  await refreshDebug();
  setStatus(`Synced ${active.key}`);
}

async function changeAlgorithm() {
  const selected = Number(els.algorithm.value);
  try {
    const reply = await sendCommand(CMD.SET_ALGORITHM, [selected]);
    if (reply[3] !== 1) throw new Error(`Rejected algorithm ${selected}`);
    activeAlgorithm = reply[2];
    schema = new Map();
    await refreshAll();
    setStatus(`Selected ${algorithms.get(activeAlgorithm)?.key}. Touch released; EEPROM save in ~0.5s.`);
  } catch (error) {
    setStatus(error.message);
  }
}

async function connect() {
  if (!("hid" in navigator)) {
    setStatus("WebHID unavailable. Use Chrome or Edge on http://127.0.0.1 (not file://).");
    return;
  }
  if (device) {
    device.removeEventListener("inputreport", onHidReport);
    await device.close();
    device = null;
    setConnected(false);
    setStatus("Disconnected");
    return;
  }
  try {
    setStatus("Choose the FSR / trackball half…");
    const devices = await navigator.hid.requestDevice({ filters: FILTERS });
    if (!devices.length) {
      setStatus("No device chosen. Click Connect and pick the FSR half.");
      return;
    }
    device = devices[0];
    await device.open();
    device.addEventListener("inputreport", onHidReport);
    setConnected(true);
    setStatus("Connected. Reading parameters…");
    await refreshAll();
  } catch (error) {
    if (device) device.removeEventListener("inputreport", onHidReport);
    device = null;
    setConnected(false);
    setStatus(error.message || "Connect failed");
  }
}

async function resetDefaults() {
  await sendCommand(CMD.RESET_DEFAULTS, [activeAlgorithm]);
  schema = new Map();
  await refreshAll();
  setStatus("Defaults restored. Detector reset; EEPROM save in ~0.5s.");
}

try {
  if (!els.connect) throw new Error("Connect button missing from the page");
  els.connect.addEventListener("click", () => void connect());
  els.refresh?.addEventListener("click", () => void refreshAll());
  els.reset?.addEventListener("click", () => void resetDefaults());
  els.algorithm?.addEventListener("change", () => void changeAlgorithm());
  els.debugDrawerToggle?.addEventListener("click", () => {
    setDebugOpen(Boolean(els.debug?.hidden));
  });
  els.debugClose?.addEventListener("click", () => setDebugOpen(false));
  els.debugEnable?.addEventListener("change", () => void toggleDebug());
  els.debugPause?.addEventListener("click", () => {
    debugPaused = !debugPaused;
    if (els.debugPause) els.debugPause.textContent = debugPaused ? "Resume" : "Pause";
  });
  els.debugClear?.addEventListener("click", () => {
    consoleLines.length = 0;
    renderConsole();
  });
  setConnected(false);
} catch (error) {
  setStatus(`UI failed to start: ${error.message}`);
  console.error(error);
}

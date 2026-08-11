import {
  headerMap,
  jointCoverage,
  jointRecall,
  parseCandidate,
  validateCandidateLine,
  validateHeader,
} from "./catalog-core.mjs";

let candidates = [];
let byId = new Map();
let loadToken = 0;

async function readLines(source, onLine) {
  const response = source.url ? await fetch(source.url) : null;
  if (response && !response.ok) {
    throw new Error(`${response.status} loading ${source.label}`);
  }
  const stream = response?.body ?? source.file?.stream();
  if (!stream) throw new Error(`No readable data for ${source.label}`);
  const reader = stream.pipeThrough(new TextDecoderStream()).getReader();
  let pending = "";
  while (true) {
    const { value, done } = await reader.read();
    if (done) break;
    pending += value;
    let newline = pending.indexOf("\n");
    while (newline >= 0) {
      const line = pending.slice(0, newline).replace(/\r$/, "");
      pending = pending.slice(newline + 1);
      if (line) onLine(line);
      newline = pending.indexOf("\n");
    }
  }
  const last = pending.replace(/\r$/, "");
  if (last) onLine(last);
}

async function loadSources(sources, token, meta = {}) {
  const nextCandidates = [];
  const nextById = new Map();
  for (const source of sources) {
    let columns = null;
    let sourceRows = 0;
    await readLines(source, (line) => {
      if (token !== loadToken) return;
      if (!columns) {
        columns = headerMap(line);
        validateHeader(columns);
        return;
      }
      try {
        validateCandidateLine(line, columns);
      } catch (error) {
        throw new Error(`${source.label} row ${sourceRows + 2}: ${error.message}`);
      }
      const candidate = parseCandidate(line, columns);
      if (nextById.has(candidate.id)) {
        throw new Error(`${source.label} row ${sourceRows + 2}: duplicate candidate_id ${candidate.id}`);
      }
      const index = nextCandidates.length;
      nextCandidates.push(candidate);
      nextById.set(candidate.id, index);
      sourceRows += 1;
      if (nextCandidates.length % 20000 === 0) {
        postMessage({ type: "progress", count: nextCandidates.length, label: source.label });
      }
    });
    if (token !== loadToken) return;
    postMessage({ type: "sourceLoaded", label: source.label, count: sourceRows });
  }
  if (token !== loadToken) return;
  candidates = nextCandidates;
  byId = nextById;
  const familyCounts = {};
  const frontends = new Set();
  for (const candidate of candidates) {
    familyCounts[candidate.family] = (familyCounts[candidate.family] ?? 0) + 1;
    frontends.add(candidate.frontend);
  }
  postMessage({
    type: "loaded",
    count: candidates.length,
    familyCounts,
    frontends: [...frontends].sort(),
    ...meta,
  });
}

function matches(candidate, filters) {
  if (filters.family && candidate.family !== filters.family) return false;
  if (filters.frontend && candidate.frontend !== filters.frontend) return false;
  if (filters.onlyFullGate && !candidate.metrics.nonDegenerate) return false;
  if (filters.id) return candidate.id === Number(filters.id);
  return true;
}

function compare(sort) {
  if (sort === "jointRecall") {
    return (left, right) => jointRecall(right) - jointRecall(left) || left.id - right.id;
  }
  if (sort === "jointCoverage") {
    return (left, right) => jointCoverage(right) - jointCoverage(left) || left.id - right.id;
  }
  if (sort === "precision") {
    return (left, right) => right.metrics.precision - left.metrics.precision || left.id - right.id;
  }
  return (left, right) => left.id - right.id;
}

function query(filters, page, pageSize, sort) {
  let matchesList;
  if (filters.id && byId.has(Number(filters.id))) {
    matchesList = [candidates[byId.get(Number(filters.id))]];
    if (!matches(matchesList[0], filters)) matchesList = [];
  } else {
    matchesList = candidates.filter((candidate) => matches(candidate, filters));
  }
  matchesList.sort(compare(sort));
  const pages = Math.max(1, Math.ceil(matchesList.length / pageSize));
  const safePage = Math.min(Math.max(0, page), pages - 1);
  const start = safePage * pageSize;
  postMessage({
    type: "results",
    total: matchesList.length,
    page: safePage,
    pageSize,
    rows: matchesList.slice(start, start + pageSize),
  });
}

self.addEventListener("message", (event) => {
  const message = event.data;
  if (message.type === "load") {
    loadToken += 1;
    const token = loadToken;
    void loadSources(message.sources, token, message.meta).catch((error) => {
      if (token === loadToken) {
        postMessage({ type: "error", message: error.message });
      }
    });
  } else if (message.type === "query") {
    query(message.filters, message.page, message.pageSize, message.sort);
  }
});

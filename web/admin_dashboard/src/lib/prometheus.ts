// Prometheus text exposition (format 0.0.4), as metric families of samples.

export interface MetricSample {
  name: string;
  labels: Record<string, string>;
  value: number;
}

export interface MetricFamily {
  name: string;
  type: string;
  help: string;
  samples: MetricSample[];
}

// The sample suffixes of a histogram or summary family.
const SUFFIXES = ['_bucket', '_sum', '_count'];

function number(text: string): number {
  if (text === '+Inf' || text === 'Inf') return Infinity;
  if (text === '-Inf') return -Infinity;
  return Number(text);
}

function unescape(text: string): string {
  return text.replace(/\\(.)/gu, (_, character: string) => (character === 'n' ? '\n' : character));
}

// The labels of a sample, undefined if malformed.
function parseLabels(text: string): Record<string, string> | undefined {
  const labels: Record<string, string> = {};
  const pattern = /\s*([a-zA-Z_][a-zA-Z0-9_]*)\s*=\s*"((?:[^"\\]|\\.)*)"\s*(,|$)/gy;
  let consumed = 0;
  for (let match = pattern.exec(text); match; match = pattern.exec(text)) {
    labels[match[1]] = unescape(match[2]);
    consumed = pattern.lastIndex;
    if (match[3] === '') break;
  }
  return consumed === text.length || text.trim() === '' ? labels : undefined;
}

// A sample line: name, optional labels, value and optional timestamp.
function parseSample(line: string): MetricSample | undefined {
  const match = /^([a-zA-Z_:][a-zA-Z0-9_:]*)(?:\{(.*)\})?\s+(\S+)(?:\s+-?\d+)?\s*$/u.exec(line);
  if (!match) return undefined;
  const labels = parseLabels(match[2] ?? '');
  const value = number(match[3]);
  if (!labels || (Number.isNaN(value) && match[3] !== 'NaN')) return undefined;
  return { name: match[1], labels, value };
}

// The families of the text in order of appearance, malformed lines skipped.
export function parseMetrics(text: string): MetricFamily[] {
  const families = new Map<string, MetricFamily>();
  const family = (name: string) => {
    let value = families.get(name);
    if (!value) {
      value = { name, type: 'untyped', help: '', samples: [] };
      families.set(name, value);
    }
    return value;
  };

  for (const raw of text.split('\n')) {
    const line = raw.trim();
    if (line === '') continue;
    const comment = /^#\s*(HELP|TYPE)\s+(\S+)\s*(.*)$/u.exec(line);
    if (comment) {
      if (comment[1] === 'TYPE') family(comment[2]).type = comment[3];
      else family(comment[2]).help = unescape(comment[3]);
      continue;
    }
    if (line.startsWith('#')) continue;

    const sample = parseSample(line);
    if (!sample) continue;
    const base = SUFFIXES.map((suffix) => sample.name.slice(0, -suffix.length)).find(
      (name, index) => sample.name.endsWith(SUFFIXES[index]) && families.has(name)
    );
    family(base ?? sample.name).samples.push(sample);
  }

  return [...families.values()].filter((value) => value.samples.length > 0);
}

// The identity of a sample within its family: its name and labels.
export function sampleKey(sample: MetricSample): string {
  const labels = Object.entries(sample.labels)
    .map(([key, value]) => `${key}="${value}"`)
    .join(',');
  return `${sample.name}{${labels}}`;
}

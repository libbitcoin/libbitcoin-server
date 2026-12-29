export const STREAM_WINDOW_LIMIT = 40;
export const STREAM_REFRESH_MS = 100;

// Keep the requested page full when the retained history shrinks or a
// filter changes. For the common unfiltered view only copy the visible rows.
export function streamWindow<T>(items: readonly T[], position: number, accepts?: (item: T) => boolean) {
  const matches = accepts ? items.filter((item) => accepts(item)) : items;
  const requested = Number.isFinite(position) ? Math.max(0, Math.floor(position)) : 0;
  const offset = Math.min(requested, Math.max(0, matches.length - STREAM_WINDOW_LIMIT));
  return {
    rows: matches.slice(offset, offset + STREAM_WINDOW_LIMIT),
    retained: items.length,
    matched: matches.length,
    offset,
  };
}

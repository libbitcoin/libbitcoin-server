import { useSyncExternalStore } from 'react';
import { formatRelativeTime, formatShortRelativeTime } from '@/lib/utils/format';

const listeners = new Set<() => void>();
let now = Date.now();
let timer: ReturnType<typeof setInterval> | undefined;

// One clock for every relative time, running while any is shown.
function subscribe(listener: () => void) {
  if (listeners.size === 0) {
    now = Date.now();
    timer = setInterval(() => {
      now = Date.now();
      listeners.forEach((notify) => {
        notify();
      });
    }, 1_000);
  }
  listeners.add(listener);
  return () => {
    listeners.delete(listener);
    if (listeners.size === 0) clearInterval(timer);
  };
}

function snapshot() {
  return now;
}

/** The time from a timestamp in seconds to now, kept current. A present
 * label replaces the time of a timestamp not yet past. */
export function RelativeTime({
  timestamp,
  short = false,
  present,
}: {
  timestamp?: number | null;
  short?: boolean;
  present?: string;
}) {
  const current = useSyncExternalStore(subscribe, snapshot);
  if (present !== undefined && timestamp && timestamp * 1000 >= current) return present;
  return short ? formatShortRelativeTime(timestamp, current) : formatRelativeTime(timestamp, current);
}

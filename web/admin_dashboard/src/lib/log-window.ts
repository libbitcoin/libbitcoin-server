import { getLogLevel, includesLogLevel } from './admin-contract';
import type { RecentLog } from './live-metrics';
import { streamWindow } from './stream-window';

export interface LogQuery {
  search: string;
  filter: number;
  offset: number;
}

export interface LogWindow {
  logs: readonly RecentLog[];
  retained: number;
  matched: number;
  offset: number;
}

export function selectLogWindow(logs: readonly RecentLog[], query: LogQuery): LogWindow {
  const search = query.search.trim().toLowerCase();
  const { rows, ...window } = streamWindow(logs, query.offset, (log) =>
    includesLogLevel(query.filter, log.level) &&
    (!search ||
      log.message.toLowerCase().includes(search) ||
      getLogLevel(log.level).name.includes(search))
  );
  return { logs: rows, ...window };
}

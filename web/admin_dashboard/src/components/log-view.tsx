import { memo, useCallback } from 'react';
import {
  ALL_LOG_FILTER,
  LOG_LEVELS,
  getLogLevel,
  includesLogLevel,
} from '@/lib/admin-contract';
import { formatIsoTimestamp, formatTimestamp } from '@/lib/format';
import type { RecentLog } from '@/lib/live-metrics';
import type { WorkerMetricsStore } from '@/lib/worker-metrics-store';
import { HEADER_ACTION } from '@/lib/styles';
import { ROW_HEIGHT, StreamHistory, useStreamHistory } from './stream-history';

const COLUMNS =
  'grid grid-cols-[5.5rem_4.5rem_minmax(0,1fr)] items-center gap-2 px-4 sm:grid-cols-[7.5rem_7.5rem_minmax(0,1fr)]';

interface LogViewProps {
  metrics: Pick<WorkerMetricsStore, 'getLogWindow' | 'subscribeLogs' | 'setLogQuery'>;
  logFilter: number;
  paused: boolean;
  onLogFilterChange: (filter: number) => void;
  onPausedChange: (paused: boolean) => void;
  onClear: () => void;
  faults: number;
  clearedFaultSequence: number;
  onClearFaults: () => void;
}

// The fault log level.
const FAULT_LEVEL = 6;

const levelStyles: Record<number, string> = {
  0: 'bg-sky-500/15 text-sky-300',
  1: 'bg-emerald-500/15 text-emerald-300',
  2: 'bg-violet-500/15 text-violet-300',
  3: 'bg-cyan-500/15 text-cyan-300',
  4: 'bg-indigo-500/15 text-indigo-300',
  5: 'bg-blue-500/15 text-blue-300',
  6: 'bg-red-500/20 text-red-300',
  7: 'bg-orange-500/20 text-orange-300',
  8: 'bg-slate-500/20 text-slate-300',
  9: 'bg-zinc-500/20 text-zinc-300',
};

export function LogView({
  metrics,
  logFilter,
  paused,
  onLogFilterChange,
  onPausedChange,
  onClear,
  faults,
  clearedFaultSequence,
  onClearFaults,
}: LogViewProps) {
  const setQuery = useCallback(
    (search: string, offset: number) => {
      metrics.setLogQuery({ search, filter: logFilter, offset });
    },
    [metrics, logFilter]
  );
  const history = useStreamHistory(metrics.subscribeLogs, metrics.getLogWindow, logFilter, setQuery);
  const { window } = history;

  return (
    <section className="space-y-8">
      <StreamHistory
        stream="logs"
        history={history}
        columns={COLUMNS}
        paused={paused}
        onPausedChange={onPausedChange}
        onClear={onClear}
        noLevels={logFilter === 0}
        extraAction={
          faults > 0 && (
            <button type="button" onClick={onClearFaults} className={HEADER_ACTION}>
              Clear faults
            </button>
          )
        }
        filters={
          <fieldset>
            <legend className="sr-only">Log levels</legend>
            <div className="flex flex-wrap gap-x-5 gap-y-3">
              {LOG_LEVELS.map((item) => (
                <label
                  key={item.id}
                  className={`text-textPrimary flex items-center gap-2 text-sm ${item.disabled ? 'opacity-50' : ''}`}
                >
                  <input
                    type="checkbox"
                    checked={includesLogLevel(logFilter, item.id)}
                    disabled={item.disabled}
                    onChange={() => {
                      onLogFilterChange((logFilter ^ (1 << item.id)) & ALL_LOG_FILTER);
                    }}
                    className="border-accent/35 bg-background text-accent focus:ring-accent rounded disabled:cursor-not-allowed"
                  />
                  {item.label}
                </label>
              ))}
            </div>
          </fieldset>
        }
      >
        {window.logs.map((log, index) => (
          <LogRow
            key={log.id}
            log={log}
            index={window.offset + index}
            total={window.matched}
            uncleared={log.level === FAULT_LEVEL && log.id > clearedFaultSequence}
          />
        ))}
      </StreamHistory>
    </section>
  );
}

const LogRow = memo(function LogRow({
  log,
  index,
  total,
  uncleared,
}: {
  log: RecentLog;
  index: number;
  total: number;
  uncleared: boolean;
}) {
  return (
    <li
      aria-setsize={total}
      aria-posinset={index + 1}
      className={`border-accentSecondary/20 absolute inset-x-0 border-b ${uncleared ? 'border-l-2 border-l-red-400 bg-red-500/10' : ''}`}
      style={{ top: index * ROW_HEIGHT, height: ROW_HEIGHT }}
    >
      <div className={`${COLUMNS} h-full w-full text-left text-xs`}>
        <time
          dateTime={formatIsoTimestamp(log.time)}
          className="text-textMuted font-mono tabular-nums"
        >
          {formatTimestamp(log.time, false)}
        </time>
        <span
          className={`w-fit rounded px-2 py-0.5 font-medium ${levelStyles[log.level] ?? levelStyles[8]}`}
        >
          {getLogLevel(log.level).name}
        </span>
        <span className="text-textPrimary min-w-0 truncate font-mono">
          {log.message.trimEnd().replaceAll('\n', ' ↵ ')}
        </span>
      </div>
    </li>
  );
});


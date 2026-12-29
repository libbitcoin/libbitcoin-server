import { memo, useCallback, useState } from 'react';
import { EVENT_DEFINITIONS, type EventCategory, getEventDefinition } from '@/lib/admin-contract';
import { formatEventValue, formatIsoTimestamp, formatTimestamp } from '@/lib/format';
import type { RecentEvent } from '@/lib/live-metrics';
import type { WorkerMetricsStore } from '@/lib/worker-metrics-store';
import { ROW_HEIGHT, StreamHistory, useStreamHistory } from './stream-history';

const COLUMNS = 'grid grid-cols-[8.5rem_10rem_minmax(0,1fr)] items-center gap-2 px-4';

interface EventViewProps {
  metrics: Pick<WorkerMetricsStore, 'getEventWindow' | 'subscribeEvents' | 'setEventQuery'>;
  paused: boolean;
  onPausedChange: (paused: boolean) => void;
  onClear: () => void;
}

const categories: Array<{ value: EventCategory | 'all'; label: string }> = [
  { value: 'all', label: 'All categories' },
  { value: 'headers', label: 'Headers' },
  { value: 'blocks', label: 'Blocks' },
  { value: 'transactions', label: 'Transactions' },
  { value: 'chain', label: 'Confirmed chain' },
  { value: 'mining', label: 'Mining' },
  { value: 'timing', label: 'Timing' },
  { value: 'pool', label: 'Pool' },
  { value: 'peers', label: 'Peers' },
];

const categoryStyles: Record<EventCategory, string> = {
  headers: 'bg-violet-500/15 text-violet-300',
  blocks: 'bg-accent/15 text-accent',
  transactions: 'bg-sky-500/15 text-sky-300',
  chain: 'bg-emerald-500/15 text-emerald-300',
  mining: 'bg-amber-500/15 text-amber-300',
  timing: 'bg-cyan-500/15 text-cyan-300',
  pool: 'bg-fuchsia-500/15 text-fuchsia-300',
  peers: 'bg-rose-500/15 text-rose-300',
};

export function EventView({ metrics, paused, onPausedChange, onClear }: EventViewProps) {
  const [category, setCategory] = useState<EventCategory | 'all'>('all');
  const setQuery = useCallback(
    (search: string, offset: number) => {
      metrics.setEventQuery({ search, category, offset });
    },
    [metrics, category]
  );
  const history = useStreamHistory(metrics.subscribeEvents, metrics.getEventWindow, category, setQuery);
  const { window } = history;

  return (
    <section className="space-y-8">
      <StreamHistory
        stream="events"
        history={history}
        columns={COLUMNS}
        paused={paused}
        onPausedChange={onPausedChange}
        onClear={onClear}
        filters={
          <label>
            <span className="sr-only">Filter event category</span>
            <select
              value={category}
              onChange={(event) => {
                setCategory(event.target.value as EventCategory | 'all');
              }}
              className="border-accent/40 bg-background text-textPrimary focus:border-accent rounded-md border px-3 py-2 text-sm focus:ring-0"
            >
              {categories.map((item) => (
                <option key={item.value} value={item.value}>
                  {item.label}
                </option>
              ))}
            </select>
          </label>
        }
      >
        {window.events.map((event, index) => (
          <EventRow
            key={event.id}
            event={event}
            index={window.offset + index}
            total={window.matched}
          />
        ))}
      </StreamHistory>
      <EventContract />
    </section>
  );
}

const EventContract = memo(function EventContract() {
  return (
    <details className="border-accent/30 bg-surface/80 rounded-2xl border">
      <summary className="text-textMuted hover:text-accent cursor-pointer px-4 py-3 text-sm">
        Event contract ({String(EVENT_DEFINITIONS.length)} identifiers)
      </summary>
      <div className="border-accentSecondary/20 grid gap-2 border-t p-4 sm:grid-cols-2 lg:grid-cols-3">
        {EVENT_DEFINITIONS.map((definition) => (
          <div key={definition.id} className="text-xs">
            <span className="text-textMuted font-mono">
              {String(definition.id).padStart(2, '0')}
            </span>
            <span className="text-textPrimary ml-2">{definition.name}</span>
          </div>
        ))}
      </div>
    </details>
  );
});

const EventRow = memo(function EventRow({
  event,
  index,
  total,
}: {
  event: RecentEvent;
  index: number;
  total: number;
}) {
  const definition = getEventDefinition(event.event);
  return (
    <li
      aria-setsize={total}
      aria-posinset={index + 1}
      className={`${COLUMNS} border-accentSecondary/20 absolute inset-x-0 border-b text-xs`}
      style={{ top: index * ROW_HEIGHT, height: ROW_HEIGHT }}
    >
      <time
        dateTime={formatIsoTimestamp(event.time)}
        className="text-textMuted font-mono tabular-nums"
      >
        {formatTimestamp(event.time)}
      </time>
      <span
        className={`w-fit rounded px-2 py-0.5 font-medium ${categoryStyles[definition.category]}`}
      >
        {definition.name}
      </span>
      <span className="text-textPrimary font-mono tabular-nums">
        {formatEventValue(event.event, event.value)}
      </span>
    </li>
  );
});

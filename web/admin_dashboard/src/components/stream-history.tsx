import { useEffect, useRef, useState, useSyncExternalStore, type ReactNode } from 'react';
import { HEADER_ACTION, PAGE_SUBTITLE, PAGE_TITLE, TABLE_HEADER } from '@/lib/styles';

export const ROW_HEIGHT = 32;

interface HistoryWindow {
  matched: number;
  retained: number;
}

// Keep the scroll anchor tied to the query that produced it. A new search
// or filter must start at offset zero before the scroll event arrives.
export function useStreamHistory<Window extends HistoryWindow>(
  subscribe: (listener: () => void) => () => void,
  getWindow: () => Window,
  filter: number | string,
  setQuery: (search: string, offset: number) => void
) {
  const [search, setSearch] = useState('');
  const [scroll, setScroll] = useState({ offset: 0, search, filter });
  const offset = scroll.search === search && scroll.filter === filter ? scroll.offset : 0;
  const viewport = useRef<HTMLDivElement>(null);
  const window = useSyncExternalStore(subscribe, getWindow, getWindow);

  useEffect(() => {
    // eslint-disable-next-line react-you-might-not-need-an-effect/no-pass-live-state-to-parent -- Synchronize the worker query when the visible window changes.
    setQuery(search, offset);
  }, [setQuery, search, offset]);

  useEffect(() => {
    if (viewport.current) viewport.current.scrollTop = 0;
  }, [search, filter]);

  function jumpToLatest() {
    if (viewport.current) viewport.current.scrollTop = 0;
    setScroll({ offset: 0, search, filter });
  }

  function onScroll(top: number) {
    const next = Math.max(0, Math.floor(top / ROW_HEIGHT) - 8);
    setScroll((current) =>
      current.offset === next && current.search === search && current.filter === filter
        ? current
        : { offset: next, search, filter }
    );
  }

  return { window, search, setSearch, offset, viewport, jumpToLatest, onScroll };
}

interface StreamHistoryProps {
  stream: 'logs' | 'events';
  history: ReturnType<typeof useStreamHistory>;
  paused: boolean;
  onPausedChange: (paused: boolean) => void;
  onClear: () => void;
  extraAction?: ReactNode;
  noLevels?: boolean;
  filters: ReactNode;
  columns: string;
  children: ReactNode;
}

export function StreamHistory({
  stream,
  history,
  paused,
  onPausedChange,
  onClear,
  extraAction,
  noLevels,
  filters,
  columns,
  children,
}: StreamHistoryProps) {
  const logs = stream === 'logs';
  const { window, search, setSearch, offset, viewport, jumpToLatest, onScroll } = history;
  const position = offset > 0 ? (logs ? 'Older messages' : 'Older events') : 'Newest first';
  const minWidth = logs ? '' : ' min-w-[32rem]';

  return (
    <>
      <header className="flex flex-wrap items-end justify-between gap-4">
        <div>
          <h1 className={PAGE_TITLE}>{logs ? 'Logs' : 'Events'}</h1>
          <p className={PAGE_SUBTITLE}>
            {logs
              ? "The node's log messages at the levels selected."
              : "The node's events as they occur."}
          </p>
        </div>
        <div className="flex gap-2">
          {extraAction}
          <button
            type="button"
            onClick={() => {
              if (paused) jumpToLatest();
              onPausedChange(!paused);
            }}
            className={HEADER_ACTION}
          >
            {paused ? 'Resume' : 'Pause'}
          </button>
          <button type="button" onClick={onClear} className={HEADER_ACTION}>
            Clear
          </button>
        </div>
      </header>

      {logs && filters}
      <div className="flex flex-wrap gap-3">
        <label className="min-w-56 flex-1">
          <span className="sr-only">Search {stream}</span>
          <input
            type="search"
            value={search}
            onChange={(event) => {
              setSearch(event.target.value);
            }}
            placeholder={logs ? 'Search messages…' : 'Search events…'}
            className="bg-surface/80 text-textPrimary placeholder:text-textMuted/60 w-full rounded-md border-0 px-3 py-2 text-sm focus:ring-0"
          />
        </label>
        {!logs && filters}
      </div>

      <div className="border-accent/30 bg-surface/80 overflow-hidden rounded-xl border">
        <div className="border-accentSecondary/30 text-textMuted flex justify-between border-b px-4 py-3 text-xs">
          <span>{paused ? 'Paused' : noLevels ? 'No levels selected' : position}</span>
          <span>
            {String(window.matched)} matching · {String(window.retained)} retained
          </span>
        </div>
        <div
          ref={viewport}
          role="region"
          aria-label={logs ? 'Scrollable log history' : 'Scrollable event history'}
          tabIndex={0}
          className="h-[min(60vh,32rem)] min-h-32 overflow-auto"
          style={{ overflowAnchor: 'none' }}
          onScroll={(event) => {
            onScroll(event.currentTarget.scrollTop);
          }}
        >
          {window.matched === 0 ? (
            <p className="text-textMuted px-4 py-12 text-center text-sm">
              {logs ? 'No matching log messages.' : 'No matching events.'}
            </p>
          ) : (
            <>
              <div className={`bg-surface sticky top-0 z-10${minWidth}`}>
                <div className={`${TABLE_HEADER} ${columns} py-2`}>
                  <span>Time</span>
                  <span>{logs ? 'Level' : 'Event'}</span>
                  <span>{logs ? 'Message' : 'Value'}</span>
                </div>
              </div>
              <ol
                aria-label={`Received ${stream}`}
                className={`relative${minWidth}`}
                style={{ height: window.matched * ROW_HEIGHT }}
              >
                {children}
              </ol>
            </>
          )}
        </div>
      </div>

      {(logs || !paused) && (
        <div
          className={
            logs ? 'flex items-center justify-end gap-3 text-xs' : 'flex justify-end text-xs'
          }
        >
          {!paused && (
            <button
              type="button"
              className="text-accent hover:text-accentSecondary"
              onClick={jumpToLatest}
            >
              Jump to latest
            </button>
          )}
        </div>
      )}
    </>
  );
}

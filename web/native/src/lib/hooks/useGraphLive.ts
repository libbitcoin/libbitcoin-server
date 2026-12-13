import { useEffect, useLayoutEffect, useRef, useState } from 'react';
import type { BlockchainClient } from '../api/client';
import { openOutputFeed, outputNotice, type OutputState } from '../output-feed';
import type { GraphPoint } from '../api/transaction-graph';

export interface GraphActivity {
  id: number;
  time: number;
  title: string;
  body: string;
}

/** Watch a bounded set and retain archive reads: output feeds omit unconfirmable competitors. */
export function useGraphLive(
  client: Pick<BlockchainClient, 'subscribeToEvents' | 'openChannel'>,
  points: GraphPoint[],
  enabled: boolean,
  refresh: (options?: { confirmed?: boolean }) => void
) {
  const [activity, setActivity] = useState<GraphActivity[]>([]);
  const [connected, setConnected] = useState(0);
  const sequence = useRef(0);
  const latestRefresh = useRef(refresh);
  useLayoutEffect(() => {
    latestRefresh.current = refresh;
  }, [refresh]);
  const key = [...new Set(points.map((point) => `${point.hash}:${String(point.index)}`))]
    .slice(0, 24)
    .sort()
    .join(',');
  useEffect(() => {
    setConnected(0);
    if (!enabled) return;
    let disposed = false;
    let refreshTimer: ReturnType<typeof setTimeout> | undefined;
    let reorganized = false;
    const ready = new Set<string>();
    // Confirmed txs are refreshed only where the chain changed.
    const schedule = (changed = false) => {
      reorganized ||= changed;
      if (refreshTimer !== undefined) return;
      refreshTimer = setTimeout(() => {
        refreshTimer = undefined;
        const confirmed = reorganized;
        reorganized = false;
        if (!disposed) latestRefresh.current(confirmed ? undefined : { confirmed: false });
      }, 750);
    };
    const add = (title: string, body: string) => {
      setActivity((current) =>
        [{ id: ++sequence.current, time: Date.now(), title, body }, ...current].slice(0, 100)
      );
    };
    const leaveEvents = client.subscribeToEvents((event) => {
      if (disposed || event.type !== 'block.new') return;
      add(
        event.contiguous ? 'Chain advanced' : 'Chain changed',
        'Refreshing transaction confirmations and known spenders.'
      );
      schedule(!event.contiguous);
    });
    const leaves = client.openChannel
      ? key
          .split(',')
          .filter(Boolean)
          .map((pointKey) => {
            const [hash, rawIndex] = pointKey.split(':');
            let previous: OutputState | undefined;
            let leave: (() => void) | undefined;
            let retry: ReturnType<typeof setTimeout> | undefined;
            const start = () => {
              if (disposed) return;
              leave = openOutputFeed(
                client,
                hash,
                Number(rawIndex),
                (frame) => {
                  if (disposed || frame.kind === 'none') return;
                  const next = frame.kind === 'output' ? frame.output : undefined;
                  const notice = outputNotice(
                    previous,
                    next,
                    frame.kind === 'removed' ? frame.reason : undefined
                  );
                  if (notice) {
                    add(notice.title, notice.body);
                    schedule();
                  }
                  previous = next;
                  if (frame.kind === 'removed' && retry === undefined) {
                    // Removal ends this server subscription; periodically retry while polling continues.
                    ready.delete(pointKey);
                    setConnected(ready.size);
                    retry = setTimeout(() => {
                      retry = undefined;
                      leave?.();
                      start();
                    }, 30_000);
                  } else if (frame.kind === 'output') {
                    ready.add(pointKey);
                    setConnected(ready.size);
                  }
                },
                (phase) => {
                  if (phase !== 'connected') {
                    ready.delete(pointKey);
                    if (!disposed) setConnected(ready.size);
                  }
                }
              );
            };
            start();
            return () => {
              if (retry !== undefined) clearTimeout(retry);
              leave?.();
            };
          })
      : [];
    return () => {
      disposed = true;
      if (refreshTimer !== undefined) clearTimeout(refreshTimer);
      leaveEvents();
      for (const leave of leaves) leave();
    };
  }, [client, key, enabled]);
  return {
    activity,
    connected,
    watched: key ? key.split(',').length : 0,
    clearActivity: () => {
      setActivity([]);
    },
  };
}
